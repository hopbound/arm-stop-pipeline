# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The scripted trajectory, twice from a clean start (launch argument ``hardware``)."""

import hashlib
import unittest
from concurrent.futures import ThreadPoolExecutor

import arm_case
import launch_testing
from ament_index_python.packages import get_package_share_path
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration

RUNS = 10
SEGMENT_S = 0.5


@launch_testing.parametrize("start", [1, 2])
def generate_test_description(start):
    return LaunchDescription(
        [
            DeclareLaunchArgument("hardware"),
            arm_case.arm(LaunchConfiguration("hardware")),
            launch_testing.actions.ReadyToTest(),
        ]
    )


class TestTrajectory(unittest.TestCase):
    def test_arm(self, start, test_args, proc_output):
        hardware = test_args["hardware"]
        print(f"## {hardware}, clean start {start}")
        self.check_controllers()
        self.check_wall_time()
        self.check_runs()
        if hardware == "gazebo":
            self.check_outside_simulator(proc_output)

    def check_controllers(self):
        """The description's own controller file, and its controllers active."""
        print(
            arm_case.wait_controllers(
                "joint_state_broadcaster", "joint_trajectory_controller"
            )
        )
        share = get_package_share_path("so_arm101_description")
        path = share / "control" / "ros2_controllers.yaml"
        print(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path}")

    def check_wall_time(self):
        """use_sim_time is false on every node, and there is no /clock."""

        def listing():
            nodes = set(arm_case.command("ros2", "node", "list").split())
            return sorted(nodes) if "/controller_manager" in nodes else None

        nodes = arm_case.wait_for(listing, "the node list")

        def sim_time(node):
            return arm_case.command(
                "ros2", "param", "get", node, "use_sim_time"
            ).strip()

        with ThreadPoolExecutor(4) as pool:
            values = dict(zip(nodes, pool.map(sim_time, nodes), strict=True))
        for node, value in values.items():
            print(f"{node} use_sim_time: {value}")
        self.assertEqual(set(values.values()), {"Boolean value is: False"})
        self.assertNotIn("/clock", arm_case.command("ros2", "topic", "list").split())
        print("no /clock topic")

    def check_runs(self):
        """Every goal SUCCEEDED, and every joint at its target after it."""
        output = arm_case.run_script(f"runs:={RUNS}", f"segment_s:={SEGMENT_S}")
        print(output)
        self.assertEqual(
            output.count(": SUCCEEDED, every joint within tolerance"), RUNS
        )
        finals = arm_case.finals(output)
        self.assertEqual(len(finals), RUNS * len(arm_case.ARM_JOINTS))
        for key, (target, position) in finals.items():
            self.assertLessEqual(abs(position - target), arm_case.TOLERANCE_RAD, key)

    def check_outside_simulator(self, proc_output):
        """controller_manager and the simulator are different processes."""
        found = arm_case.processes()
        manager = [pid for pid, line in found.items() if "/ros2_control_node " in line]
        simulator = [pid for pid, line in found.items() if line.startswith("gz sim ")]
        for pid in manager + simulator:
            print(pid, found[pid])
        self.assertEqual((len(manager), len(simulator)), (1, 1))
        self.assertNotEqual(manager, simulator)
        log = b"".join(io.text for io in proc_output).decode(errors="replace")
        loaded = [line for line in log.splitlines() if "Loaded system" in line]
        self.assertTrue(loaded, "the simulator's log lists the systems it loaded")
        print("\n".join(loaded))
        self.assertNotIn("gz_ros2_control", log)
        print("no gz_ros2_control in the log")
