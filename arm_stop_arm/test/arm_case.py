# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""What the arm's launch tests share. Every timeout is a limit, never a result."""

import os
import re
import subprocess
import time
from pathlib import Path

import rclpy
from ament_index_python.packages import get_package_share_path
from launch.actions import IncludeLaunchDescription
from rclpy.executors import SingleThreadedExecutor
from sensor_msgs.msg import JointState

ARM_JOINTS = (
    "shoulder_pan_joint",
    "shoulder_lift_joint",
    "elbow_flex_joint",
    "wrist_flex_joint",
    "wrist_roll_joint",
)
ALL_JOINTS = (*ARM_JOINTS, "gripper_joint")
TOLERANCE_RAD = 0.02
WAIT_S = 90
WAYPOINTS = 5
FINAL = re.compile(
    r"^final run=(\d+) waypoint=(\d+) joint=(\w+) target=(\S+) position=(\S+)$", re.M
)


def arm(hardware, teleop="false"):
    """The arm's launch file."""
    path = get_package_share_path("arm_stop_arm") / "launch" / "arm.launch.py"
    arguments = {"hardware": hardware, "teleop": teleop}
    return IncludeLaunchDescription(str(path), launch_arguments=arguments.items())


def start(*args, **options):
    """Start a command without waiting for it."""
    return subprocess.Popen(args, **options)  # noqa: S603 DEV-001


def script_command(*parameters):
    """trajectory_script with its installed parameters, then these."""
    share = get_package_share_path("arm_stop_arm")
    config = share / "config" / "trajectory_script.yaml"
    args = ["ros2", "run", "arm_stop_arm", "trajectory_script", "--ros-args"]
    args += ["--params-file", str(config)]
    for parameter in parameters:
        args += ["-p", parameter]
    return args


def command(*args, timeout=WAIT_S):
    """Run a command; its output, whatever its exit status."""
    done = subprocess.run(  # noqa: S603 DEV-001
        args, capture_output=True, text=True, timeout=timeout, check=False
    )
    return done.stdout + done.stderr


def wait_for(check, what):
    """The first true value of ``check``; an assertion error after the limit."""
    end = time.monotonic() + WAIT_S
    while time.monotonic() < end:
        value = check()
        if value:
            return value
        time.sleep(0.05)
    raise AssertionError(f"timed out waiting for {what}")


def wait_controllers(*names):
    """Wait until the controllers are active; the last listing."""

    def listing():
        text = command("ros2", "control", "list_controllers")
        active = [
            line.split()[0] for line in text.splitlines() if line.endswith(" active")
        ]
        return text if set(names) <= set(active) else None

    return wait_for(listing, f"active controllers {names}")


def run_script(*parameters):
    """Run trajectory_script; its output."""
    return command(*script_command(*parameters), timeout=4 * WAIT_S)


def finals(output):
    """{(run, waypoint, joint): (target, position)} of trajectory_script's output."""
    return {
        (int(run), int(waypoint), joint): (float(target), float(position))
        for run, waypoint, joint, target, position in FINAL.findall(output)
    }


def processes():
    """{pid: command line} of this test's own processes (same ROS domain)."""
    mine = f"ROS_DOMAIN_ID={os.environ['ROS_DOMAIN_ID']}".encode()
    found = {}
    for proc in Path("/proc").glob("[0-9]*"):
        try:
            if mine in (proc / "environ").read_bytes().split(b"\0"):
                line = (proc / "cmdline").read_bytes().replace(b"\0", b" ")
                found[int(proc.name)] = line.decode().strip()
        except OSError:
            continue  # the process ended, or is not ours to read
    return found


class Listener:
    """Subscribes to topics and keeps every message."""

    def __init__(self, kind=JointState, **topics):
        self.context = rclpy.Context()
        rclpy.init(context=self.context)
        self.node = rclpy.create_node("arm_test_listener", context=self.context)
        self.executor = SingleThreadedExecutor(context=self.context)
        self.executor.add_node(self.node)
        self.messages = {name: [] for name in topics}
        for name, topic in topics.items():
            self.node.create_subscription(
                kind, topic, self.messages[name].append, 10000
            )

    def spin(self, done, what):
        """Take messages until ``done()``; an assertion error after the limit."""
        end = time.monotonic() + WAIT_S
        while not done():
            if time.monotonic() > end:
                raise AssertionError(f"timed out waiting for {what}")
            self.executor.spin_once(timeout_sec=0.05)

    def spin_for(self, seconds):
        """Take messages for a while."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.executor.spin_once(timeout_sec=0.05)

    def next_positions(self, name):
        """{joint: position} of the next message."""
        seen = len(self.messages[name])
        self.spin(lambda: len(self.messages[name]) > seen, name)
        message = self.messages[name][-1]
        return dict(zip(message.name, message.position, strict=True))

    def close(self):
        """Leave the graph."""
        self.executor.shutdown()
        self.node.destroy_node()
        rclpy.shutdown(context=self.context)
