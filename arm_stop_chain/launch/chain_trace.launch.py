# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Start an LTTng userspace session (ros2:* tracepoints), then the three nodes.

Each node is its own process (no composition), so the trace's procname tells the
roles apart. Kernel events are off: the container cannot load lttng-modules.
The trace is written under ``base_path`` (the run directory), in
``<base_path>/<session>``.
"""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from tracetools_launch.action import Trace


def _setup(context):
    session = LaunchConfiguration("session").perform(context)
    base_path = LaunchConfiguration("base_path").perform(context)
    camera_ms = int(LaunchConfiguration("camera_period_ms").perform(context))
    decision_ms = int(LaunchConfiguration("decision_period_ms").perform(context))
    return [
        Trace(
            session_name=session,
            append_timestamp=False,
            base_path=base_path,
            events_ust=["ros2:*"],
            events_kernel=[],
            context_fields={"kernel": [], "userspace": ["vpid", "vtid", "procname"]},
        ),
        Node(
            package="arm_stop_chain",
            executable="camera_node",
            name="camera",
            parameters=[{"period_ms": camera_ms}],
        ),
        Node(package="arm_stop_chain", executable="detector_node", name="detector"),
        Node(
            package="arm_stop_chain",
            executable="decision_node",
            name="stop_decision",
            parameters=[{"period_ms": decision_ms}],
        ),
    ]


def generate_launch_description():
    return LaunchDescription(
        [
            DeclareLaunchArgument("session", default_value="arm-stop-chain"),
            DeclareLaunchArgument("base_path", default_value="/ws/results/traces"),
            DeclareLaunchArgument("camera_period_ms", default_value="100"),
            DeclareLaunchArgument("decision_period_ms", default_value="100"),
            OpaqueFunction(function=_setup),
        ]
    )
