# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The main computer's side of the safety stop.

``device`` is the serial device of the safety core's micro-ROS port; the Agent on it
puts the core on the ROS 2 graph, in this launch's domain. Every node runs on wall time.

The three processes use UDP on the loopback interface; config/loopback_udp.xml has why.
The ROS 2 layer sets up transports of its own for a discovery range of LOCALHOST, so
theirs is the system default, which leaves the choice to the profile.
"""

import os

from ament_index_python.packages import get_package_share_path
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    profile = get_package_share_path("arm_stop_safety") / "config" / "loopback_udp.xml"
    transport = {
        "ROS_AUTOMATIC_DISCOVERY_RANGE": "SYSTEM_DEFAULT",
        "FASTRTPS_DEFAULT_PROFILES_FILE": str(profile),
    }

    def safety_node(name):
        return Node(
            package="arm_stop_safety",
            executable=name,
            parameters=[{"use_sim_time": False}],
            additional_env=transport,
            output="both",
        )

    agent = Node(
        package="micro_ros_agent",
        executable="micro_ros_agent",
        arguments=["serial", "--dev", LaunchConfiguration("device")],
        additional_env={
            **transport,
            "XRCE_DOMAIN_ID_OVERRIDE": os.environ.get("ROS_DOMAIN_ID", "0"),
        },
        output="both",
    )
    return LaunchDescription(
        [
            DeclareLaunchArgument("device"),
            agent,
            safety_node("stop_applier"),
            safety_node("heartbeat_publisher"),
        ]
    )
