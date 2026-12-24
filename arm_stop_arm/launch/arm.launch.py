# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The simulated SO-101 arm behind ros2_control.

``hardware:=mock`` uses mock_components (no physics); ``hardware:=gazebo`` drives a
headless Gazebo server over topics. The controllers run in controller_manager in both
modes, with so_arm101_description's own controller file, and every node runs on wall
time.

``script:=true`` runs trajectory_script once the controllers are active.
``teleop:=true`` activates the forward position controller in place of the trajectory
controller.
"""

from pathlib import Path

import xacro
from ament_index_python.packages import get_package_share_path
from launch import LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    ExecuteProcess,
    OpaqueFunction,
    RegisterEventHandler,
    Shutdown,
)
from launch.event_handlers import OnProcessExit, OnProcessIO
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from nav2_common.launch import ReplaceString

WALL_TIME = {"use_sim_time": False}
HARDWARE = "SO_ARM101"  # the ros2_control block's name


def _controllers(teleop, script, gazebo):
    """controller_manager; the controllers' spawner, then the scripted trajectory."""
    # The file is the description's, by path. Its <robot_namespace> placeholders are
    # filled (empty: no namespace) at launch, as the description's own launch file does.
    share = get_package_share_path("so_arm101_description")
    controllers = ReplaceString(
        source_file=str(share / "control" / "ros2_controllers.yaml"),
        replacements={"<robot_namespace>": ""},
    )
    motion = "forward_position_controller" if teleop else "joint_trajectory_controller"
    # With Gazebo the hardware is only loaded here; _gazebo activates it once connected.
    waiting = {"hardware_components_initial_state.unconfigured": [HARDWARE]}
    manager = Node(
        package="controller_manager",
        executable="ros2_control_node",
        parameters=[WALL_TIME, controllers, *([waiting] if gazebo else [])],
        output="both",
    )
    spawner = Node(
        package="controller_manager",
        executable="spawner",
        arguments=["joint_state_broadcaster", motion, "gripper_controller"],
        parameters=[WALL_TIME],
    )
    start = [spawner]
    if script:
        config = get_package_share_path("arm_stop_arm") / "config"
        trajectory = Node(
            package="arm_stop_arm",
            executable="trajectory_script",
            parameters=[str(config / "trajectory_script.yaml")],
            output="screen",
        )
        start.append(_after(spawner, [trajectory]))
    return manager, start


def _after(process, actions):
    """Start ``actions`` when ``process`` has ended."""
    return RegisterEventHandler(OnProcessExit(target_action=process, on_exit=actions))


def _on_word(process, word, actions):
    """Start ``actions`` when ``process`` first prints a line ending in ``word``."""
    started = []

    def on_output(event):
        lines = event.text.decode(errors="replace").splitlines()
        if started or not any(line.endswith(f": {word}") for line in lines):
            return None
        started.append(word)
        return actions

    return RegisterEventHandler(
        OnProcessIO(target_action=process, on_stdout=on_output, on_stderr=on_output)
    )


def _gazebo(share, description, manager, start):
    """Gazebo and its bridge, then controller_manager, the hardware, the controllers."""
    # Server only, running, with the loaded systems in the log. Started without a shell
    # in between (ros_gz_sim's launch file uses one), so stopping the launch stops it.
    server = ExecuteProcess(
        cmd=["gz", "sim", "-s", "-r", "-v", "4", str(share / "worlds" / "arm.sdf")],
        output="both",
        on_exit=Shutdown(),
    )
    bridge = Node(
        package="ros_gz_bridge",
        executable="parameter_bridge",
        parameters=[WALL_TIME, {"config_file": str(share / "config/gz_bridge.yaml")}],
        output="both",
    )
    spawn = Node(
        package="ros_gz_sim",
        executable="create",
        arguments=["-world", "arm", "-name", "so_arm101", "-string", description],
        parameters=[WALL_TIME],
        output="both",
    )
    relay = Node(
        package="arm_stop_arm",
        executable="joint_command_relay",
        parameters=[WALL_TIME],
        output="both",
    )
    hardware = Node(
        package="controller_manager",
        executable="hardware_spawner",
        arguments=[HARDWARE, "--activate"],
        parameters=[WALL_TIME],
    )
    return [
        server,
        bridge,
        spawn,
        _after(spawn, [relay]),
        _on_word(relay, "ready", [manager]),
        _on_word(relay, "connected", [hardware]),
        _after(hardware, start),
    ]


def _setup(context):
    def argument(name):
        return LaunchConfiguration(name).perform(context)

    gazebo = argument("hardware") == "gazebo"
    share = Path(get_package_share_path("arm_stop_arm"))
    if gazebo:
        model = share / "urdf" / "so_arm101_gz.urdf.xacro"
    else:
        model = (
            get_package_share_path("so_arm101_description")
            / "urdf"
            / "so_arm101.urdf.xacro"
        )
    description = xacro.process_file(str(model)).toxml()
    manager, start = _controllers(
        argument("teleop") == "true", argument("script") == "true", gazebo
    )
    state_publisher = Node(
        package="robot_state_publisher",
        executable="robot_state_publisher",
        parameters=[WALL_TIME, {"robot_description": description}],
    )
    if gazebo:
        return [state_publisher, *_gazebo(share, description, manager, start)]
    return [state_publisher, manager, *start]


def generate_launch_description():
    boolean = ["true", "false"]
    return LaunchDescription(
        [
            DeclareLaunchArgument(
                "hardware", default_value="mock", choices=["mock", "gazebo"]
            ),
            DeclareLaunchArgument("script", default_value="false", choices=boolean),
            DeclareLaunchArgument("teleop", default_value="false", choices=boolean),
            OpaqueFunction(function=_setup),
        ]
    )
