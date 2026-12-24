# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""What the safety core's tests share: the core on QEMU, its five serial lines, the arm.

Every timeout is a limit on waiting, never a result.
"""

import os
import re
import signal
import subprocess
import tempfile
import termios
import time
import tty
from pathlib import Path
from typing import NamedTuple

import rclpy
from controller_manager_msgs.srv import ListControllers, SwitchController
from rcl_interfaces.srv import SetParameters
from rclpy.executors import SingleThreadedExecutor
from rclpy.parameter import Parameter
from rclpy.qos import DurabilityPolicy, QoSProfile, ReliabilityPolicy
from sensor_msgs.msg import JointState
from std_msgs.msg import UInt64

WAIT_S = 60
FIRMWARE = Path("/ws/core/firmware")
MOTION = ("joint_trajectory_controller", "forward_position_controller")
PTYS = 3  # the ports a test talks to; the others go to files
PTS = re.compile(r"redirected to (/dev/pts/\d+) \(label serial(\d)\)")
PROFILE = Path(__file__).parents[1] / "config" / "loopback_udp.xml"
# As safety.launch.py sets it for the safety path's processes.
SAFETY_TRANSPORT = {
    "ROS_AUTOMATIC_DISCOVERY_RANGE": "SYSTEM_DEFAULT",
    "FASTRTPS_DEFAULT_PROFILES_FILE": str(PROFILE),
}
DDS_MEMORY = re.compile(r"/fastrtps_\S+")
SAFETY_QOS = QoSProfile(
    depth=1,
    reliability=ReliabilityPolicy.RELIABLE,
    durability=DurabilityPolicy.VOLATILE,
)


class Event(NamedTuple):
    """One line of the event log."""

    seq: int
    t: int
    name: str
    value: int
    second: int | None


def wait_for(check, what, limit=WAIT_S):
    """The first true value of ``check``; an assertion error after the limit."""
    end = time.monotonic() + limit
    while time.monotonic() < end:
        value = check()
        if value:
            return value
        time.sleep(0.01)
    raise AssertionError(f"timed out waiting for {what}")


def command(*args):
    """Run a command; its output, whatever its exit status."""
    done = subprocess.run(  # noqa: S603 DEV-001
        args, capture_output=True, text=True, timeout=WAIT_S, check=False
    )
    return done.stdout + done.stderr


class Line:
    """A serial port of the core that a test talks to."""

    def __init__(self, device):
        self.fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        tty.setraw(self.fd, termios.TCSANOW)
        self.received = b""

    def send(self, data):
        while data:
            try:
                data = data[os.write(self.fd, data) :]
            except BlockingIOError:
                time.sleep(0.001)

    def lines(self):
        """Every complete line received so far."""
        try:
            while chunk := os.read(self.fd, 4096):
                self.received += chunk
        except BlockingIOError:
            pass
        return self.received.decode("ascii").splitlines()

    def ask(self, request):
        """Send a request line; the next line that comes back."""
        seen = len(self.lines())
        self.send(request.encode("ascii") + b"\n")
        return wait_for(lambda: self.lines()[seen:], f"an answer to {request}")[0]

    def close(self):
        os.close(self.fd)


class Core:
    """The safety core's firmware on QEMU."""

    def __init__(self, build="core"):
        self.folder = Path(tempfile.mkdtemp())
        console = self.folder / "qemu"
        serial = [f"file:{self.folder}/uart0", "pty", "pty"]
        serial += [f"file:{self.folder}/uart3", "pty"]
        args = ["qemu-system-arm", "-M", "mps2-an521", "-display", "none"]
        args += ["-monitor", "none"]
        for port in serial:
            args += ["-serial", port]
        args += ["-kernel", str(FIRMWARE / f"{build}.elf")]
        with console.open("wb") as out:
            self.process = subprocess.Popen(  # noqa: S603 DEV-001
                args, stdout=out, stderr=subprocess.STDOUT
            )
        found = wait_for(
            lambda: len(f := PTS.findall(console.read_text())) == PTYS and f,
            "the core's serial ports",
        )
        ports = {int(number): device for device, number in found}
        self.clock = Line(ports[1])
        self.agent_device = ports[2]
        self.operator = Line(ports[4])

    def log(self):
        """The event log so far, complete lines only."""
        events = []
        text = (self.folder / "uart0").read_text(encoding="ascii")
        for line in text[: text.rfind("\n") + 1].splitlines():
            seq, t, name, *values = line.split()
            second = int(values[1]) if len(values) > 1 else None
            events.append(Event(int(seq), int(t), name, int(values[0]), second))
        return events

    def events(self, *names, since=0):
        """The events of these names, from log line ``since`` on."""
        return [event for event in self.log()[since:] if event.name in names]

    def wait_event(self, name, since=0, limit=WAIT_S):
        """The first event of this name, from log line ``since`` on."""
        return wait_for(lambda: self.events(name, since=since), name, limit)[0]

    def power(self):
        """The power line so far, complete lines only."""
        text = (self.folder / "uart3").read_text(encoding="ascii")
        return text[: text.rfind("\n") + 1].splitlines()

    def rearm(self, seq):
        """The operator's request; the state the core answered with."""
        tag, answered, _, state = self.operator.ask(f"R {seq}").split()
        if (tag, int(answered)) != ("A", seq):
            raise AssertionError(f"answer {tag} {answered} to R {seq}")
        return state

    def close(self):
        self.process.terminate()
        self.process.wait(WAIT_S)
        self.clock.close()
        self.operator.close()


class Group:
    """A command in its own process group, stopped as Ctrl-C would, output in a file."""

    def __init__(self, name, *args, extra=None):
        # The Agent puts the core in this domain.
        environment = {**os.environ, **(extra or {})}
        environment["XRCE_DOMAIN_ID_OVERRIDE"] = environment["ROS_DOMAIN_ID"]
        self.log = Path(tempfile.mkdtemp()) / name
        with self.log.open("wb") as out:
            self.process = subprocess.Popen(  # noqa: S603 DEV-001
                args,
                stdout=out,
                stderr=subprocess.STDOUT,
                start_new_session=True,
                env=environment,
            )

    def text(self):
        return self.log.read_text(encoding="utf-8", errors="replace")

    def dds_shared_memory(self):
        """The DDS shared-memory files that the group's processes have mapped."""
        files = set()
        for process in Path("/proc").glob("[0-9]*"):
            try:
                if os.getpgid(int(process.name)) != self.process.pid:
                    continue
                maps = (process / "maps").read_text(encoding="utf-8")
            except (ProcessLookupError, FileNotFoundError):
                continue  # it ended meanwhile
            files |= set(DDS_MEMORY.findall(maps))
        return files

    def kill(self):
        """At once, as a dead computer would."""
        os.killpg(self.process.pid, signal.SIGKILL)
        self.process.wait(WAIT_S)

    def close(self):
        if self.process.poll() is not None:
            return
        os.killpg(self.process.pid, signal.SIGINT)
        try:
            self.process.wait(WAIT_S)
        except subprocess.TimeoutExpired:
            self.kill()


class Bench:
    """Core, Agent, arm in mock mode, heartbeat_publisher and stop_applier."""

    def __init__(self, build="core", heartbeat=True):
        self.parts = []
        self.core = self.add(Core(build))
        self.arm = self.add(
            Group(
                "arm",
                "ros2",
                "launch",
                "arm_stop_arm",
                "arm.launch.py",
                "hardware:=mock",
            )
        )
        self.agent = self.add(
            Group(
                "agent",
                *("ros2", "run", "micro_ros_agent", "micro_ros_agent", "serial"),
                *("--dev", self.core.agent_device),
                extra=SAFETY_TRANSPORT,
            )
        )
        self.applier = self.add(self.node("stop_applier"))
        self.context = rclpy.Context()
        rclpy.init(context=self.context)
        self.ros = rclpy.create_node("core_test", context=self.context)
        self.executor = SingleThreadedExecutor(context=self.context)
        self.executor.add_node(self.ros)
        self.states = []
        self.stops = []
        self.ros.create_subscription(
            JointState, "/joint_states", self.states.append, 1000
        )
        self.ros.create_subscription(UInt64, "/safety/stop", self.on_stop, SAFETY_QOS)
        self.lister = self.ros.create_client(
            ListControllers, "/controller_manager/list_controllers"
        )
        self.switcher = self.ros.create_client(
            SwitchController, "/controller_manager/switch_controller"
        )
        self.setter = self.ros.create_client(
            SetParameters, "/heartbeat_publisher/set_parameters"
        )
        self.wait_controllers()
        self.heartbeat = None
        if heartbeat:
            self.start_heartbeat()

    def add(self, part):
        self.parts.append(part)
        return part

    @staticmethod
    def node(name, *args):
        return Group(
            name,
            *("ros2", "run", "arm_stop_safety", name, *args),
            extra=SAFETY_TRANSPORT,
        )

    def start_heartbeat(self):
        """Heartbeats; returns once the core is armed."""
        since = len(self.core.log())
        wait_for(lambda: "arm_stop_core" in self.names(), "the core on the graph")
        self.heartbeat = self.add(self.node("heartbeat_publisher"))
        self.core.wait_event("HB_RX", since)

    def names(self):
        self.executor.spin_once(timeout_sec=0.05)
        return self.ros.get_node_names()

    def on_stop(self, message):
        self.stops.append(message.data)

    def spin(self, done, what, limit=WAIT_S):
        """Take messages until ``done()``."""
        end = time.monotonic() + limit
        while not done():
            if time.monotonic() > end:
                raise AssertionError(f"timed out waiting for {what}")
            self.executor.spin_once(timeout_sec=0.02)

    def wait_controllers(self):
        """The arm is up, with both motion controllers loaded, one of them active."""
        wait_for(
            lambda: MOTION[0] in self.controllers("active"), "the trajectory controller"
        )
        command(
            *("ros2", "run", "controller_manager", "spawner", MOTION[1], "--inactive")
        )
        wait_for(lambda: MOTION[1] in self.controllers("inactive"), MOTION[1])

    def call(self, client, request):
        """Call a service; its reply."""
        self.spin(client.service_is_ready, client.srv_name)
        future = client.call_async(request)
        self.spin(future.done, client.srv_name)
        return future.result()

    def controllers(self, state):
        """The names of the controllers in this state."""
        reply = self.call(self.lister, ListControllers.Request())
        return [each.name for each in reply.controller if each.state == state]

    def activate(self, name):
        """What the operator does to resume."""
        request = SwitchController.Request()
        request.activate_controllers = [name]
        request.strictness = SwitchController.Request.STRICT
        if not self.call(self.switcher, request).ok:
            raise AssertionError(f"{name} was not activated")

    def set_heartbeat(self, name, value):
        """Set a parameter of heartbeat_publisher."""
        request = SetParameters.Request()
        request.parameters = [Parameter(name, value=value).to_parameter_msg()]
        reply = self.call(self.setter, request)
        if not reply.results[0].successful:
            raise AssertionError(reply.results[0].reason)

    def positions(self, samples):
        """The next joint states, each {joint: position}."""
        seen = len(self.states)
        self.spin(lambda: len(self.states) >= seen + samples, "joint states")
        return [
            dict(zip(state.name, state.position, strict=True))
            for state in self.states[seen : seen + samples]
        ]

    def rearm_and_resume_heartbeat(self, seq):
        """Clear the latched stop; heartbeats on; returns the state that was cleared."""
        since = len(self.core.log())
        state = self.core.rearm(seq)
        self.core.wait_event("REARM", since)
        self.set_heartbeat("skip_from", -1)
        self.core.wait_event("HB_RX", since)
        return state

    def close(self):
        self.executor.shutdown()
        self.ros.destroy_node()
        rclpy.shutdown(context=self.context)
        for part in reversed(self.parts):
            part.close()
