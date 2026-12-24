# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Correctness of the Gazebo loop: the same waypoints in mock and in gazebo.

Each waypoint is its own goal. The recorders on both sides of the relay start before the
arm, so the comparison covers every command from the first one.
"""

import json
import math
import os
import signal
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET  # noqa: S405 DEV-002
from pathlib import Path

import arm_case
import launch_testing
from launch import LaunchDescription
from std_msgs.msg import Float64

MODES = ("mock", "gazebo")
RESULTS = {}  # mode -> trajectory_script's final positions
NAMES = {}  # mode -> the joint names of /joint_states, in its order


class Recorder:
    """Every command: on the topic plugin's ROS topic, and per joint inside Gazebo."""

    def __init__(self):
        self.folder = Path(tempfile.mkdtemp())
        self.ros = arm_case.Listener(
            commands="/gz_arm/joint_commands", states="/joint_states"
        )
        # The relay's own output, to tell which side of the bridge a difference is on.
        self.relay = arm_case.Listener(
            Float64, **{j: f"/gz_arm/{j}/cmd_pos" for j in arm_case.ALL_JOINTS}
        )
        self.gazebo = []
        for joint in arm_case.ALL_JOINTS:
            with (self.folder / joint).open("wb") as out:
                topic = f"/gz_arm/{joint}/cmd_pos"
                echo = arm_case.start(
                    *("gz", "topic", "-e", "-t", topic, "--json-output"),
                    stdout=out,
                    start_new_session=True,
                )
            self.gazebo.append(echo)

    def gazebo_values(self, joint):
        """The joint's commands Gazebo received (protobuf's JSON omits a 0)."""
        lines = (self.folder / joint).read_text(encoding="utf-8").splitlines()
        return [float(json.loads(line).get("data", 0.0)) for line in lines if line]

    def close(self):
        for echo in self.gazebo:
            os.killpg(echo.pid, signal.SIGKILL)
            echo.wait()
        self.relay.close()
        self.ros.close()


@launch_testing.parametrize("hardware", MODES)
def generate_test_description(hardware):
    recorder = Recorder()
    actions = [arm_case.arm(hardware), launch_testing.actions.ReadyToTest()]
    return LaunchDescription(actions), {"recorder": recorder}


class TestCorrectness(unittest.TestCase):
    def test_1_positions(self, hardware, recorder):
        """(a) Every waypoint is reached, at the same place in both modes."""
        print(f"## {hardware}")
        arm_case.wait_controllers("joint_trajectory_controller", "gripper_controller")
        script = arm_case.start(
            *arm_case.script_command("per_waypoint:=true"),
            stdout=subprocess.PIPE,
            text=True,
        )
        recorder.ros.spin(lambda: script.poll() is not None, "trajectory_script")
        output = script.stdout.read()
        print(output)
        RESULTS[hardware] = arm_case.finals(output)
        self.assertEqual(
            len(RESULTS[hardware]), arm_case.WAYPOINTS * len(arm_case.ARM_JOINTS)
        )
        for key, (target, position) in RESULTS[hardware].items():
            self.assertLessEqual(abs(position - target), arm_case.TOLERANCE_RAD, key)
        if hardware != MODES[-1]:
            return
        worst = 0.0
        for key, (_, position) in RESULTS["gazebo"].items():
            worst = max(worst, abs(position - RESULTS["mock"][key][1]))
        print(f"largest difference between the modes: {worst:.3g} rad")
        self.assertLessEqual(worst, arm_case.TOLERANCE_RAD)

    def test_2_relay(self, hardware, recorder):
        """(b) Gazebo received exactly the published commands, in order."""
        if hardware != "gazebo":
            return
        recorder.ros.spin_for(2.0)  # what is still on its way
        recorder.relay.spin_for(2.0)
        commands = recorder.ros.messages["commands"]
        self.assertTrue(commands)
        for message in commands:
            self.assertEqual(sorted(message.name), sorted(arm_case.ALL_JOINTS))
        same = True
        for joint in arm_case.ALL_JOINTS:
            sent = [m.position[list(m.name).index(joint)] for m in commands]
            relayed = [m.data for m in recorder.relay.messages[joint]]
            received = recorder.gazebo_values(joint)
            equal = sent == received
            same = same and equal and all(math.isfinite(value) for value in sent)
            changes = sum(a != b for a, b in zip(sent, sent[1:], strict=False))
            print(
                f"{joint}: {len(sent)} sent, {len(relayed)} relayed, "
                f"{len(received)} received, "
                f"{changes} value changes, {'equal' if equal else 'DIFFERENT'}"
            )
            if not equal:
                print(f"  sent     {sent[:40]}\n  relayed  {relayed[:40]}")
                print(f"  received {received[:40]}")
        self.assertTrue(same)

    def test_3_names(self, hardware, recorder):
        """(c) /joint_states: the URDF's joints, each once, one order in both modes."""
        recorder.ros.next_positions("states")
        names = list(recorder.ros.messages["states"][-1].name)
        text = arm_case.command(
            "ros2",
            "param",
            "get",
            "--hide-type",
            "/robot_state_publisher",
            "robot_description",
        )
        robot = ET.fromstring(text[text.index("<robot") :])  # noqa: S314 DEV-002
        urdf = [
            j.get("name") for j in robot.findall("joint") if j.get("type") != "fixed"
        ]
        print(f"## {hardware}\nURDF:          {urdf}\n/joint_states: {names}")
        self.assertEqual(sorted(names), sorted(urdf), "names")
        NAMES[hardware] = names
        if hardware == MODES[-1]:
            self.assertEqual(names, NAMES["mock"], "order in the two modes")

    def test_9_close(self, recorder):
        recorder.close()
