# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Keyboard teleoperation (launch argument ``hardware``): keys on stdin."""

import subprocess
import unittest

import arm_case
import launch_testing
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration

KEYS = 10
STEP_RAD = 0.05
PAN = "shoulder_pan_joint"


def generate_test_description():
    return LaunchDescription(
        [
            DeclareLaunchArgument("hardware"),
            arm_case.arm(LaunchConfiguration("hardware"), teleop="true"),
            launch_testing.actions.ReadyToTest(),
        ]
    )


class TestTeleop(unittest.TestCase):
    def test_keys(self, test_args):
        print(f"## {test_args['hardware']}")
        print(
            arm_case.wait_controllers(
                "joint_state_broadcaster", "forward_position_controller"
            )
        )
        listener = arm_case.Listener(states="/joint_states")
        self.addCleanup(listener.close)
        start = listener.next_positions("states")
        teleop = arm_case.start(
            *("ros2", "run", "arm_stop_arm", "keyboard_teleop"), stdin=subprocess.PIPE
        )
        self.addCleanup(teleop.kill)

        for keys, offset in (("+" * KEYS, KEYS * STEP_RAD), ("-" * KEYS, 0.0)):
            teleop.stdin.write(keys.encode())
            teleop.stdin.flush()
            goal = {**start, PAN: start[PAN] + offset}
            seen = len(listener.messages["states"])
            listener.spin(
                lambda goal=goal: self.at(listener, goal), f"{PAN} after {keys}"
            )
            listener.spin_for(1.0)
            end = listener.next_positions("states")
            print(f"keys {keys}")
            for joint in arm_case.ALL_JOINTS:
                print(f"  {joint}: start {start[joint]:.6f} now {end[joint]:.6f}")
                self.assertLessEqual(
                    abs(end[joint] - goal[joint]), arm_case.TOLERANCE_RAD
                )
            # The other joints stayed put all the way, not only at the end.
            for message in listener.messages["states"][seen:]:
                for joint, position in zip(message.name, message.position, strict=True):
                    if joint != PAN:
                        moved = abs(position - start[joint])
                        self.assertLessEqual(moved, arm_case.TOLERANCE_RAD, joint)
        teleop.stdin.close()
        self.assertEqual(teleop.wait(arm_case.WAIT_S), 0)

    @staticmethod
    def at(listener, goal):
        now = listener.next_positions("states")
        return abs(now[PAN] - goal[PAN]) <= arm_case.TOLERANCE_RAD
