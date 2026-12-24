# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
cmake_minimum_required(VERSION 3.8)
project(arm_stop_arm)
find_package(ament_cmake REQUIRED)
find_package(control_msgs REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(std_msgs REQUIRED)
find_package(trajectory_msgs REQUIRED)
foreach(n joint_command_relay trajectory_script keyboard_teleop)
  add_executable(${n} src/${n}.cpp)
  target_compile_features(${n} PRIVATE cxx_std_17)
  target_compile_options(${n} PRIVATE -Wall -Wextra -Werror -O2)
  install(TARGETS ${n} DESTINATION lib/${PROJECT_NAME})
endforeach()
ament_target_dependencies(joint_command_relay rclcpp sensor_msgs std_msgs)
ament_target_dependencies(trajectory_script
  control_msgs rclcpp rclcpp_action sensor_msgs trajectory_msgs)
ament_target_dependencies(keyboard_teleop rclcpp sensor_msgs std_msgs)
install(DIRECTORY config launch urdf worlds DESTINATION share/${PROJECT_NAME})
if(BUILD_TESTING)
  find_package(launch_testing_ament_cmake REQUIRED)
  # Each test has its own ROS domain and Gazebo partition, so they can run at the same time.
  # The timeout only bounds a hang; no check passes or fails on a duration.
  set(domain 50)
  function(arm_test name file)
    # ENV before ARGS: ARGS takes every word after it.
    add_launch_test(test/${file}.py TARGET ${name} TIMEOUT 300
      ENV ROS_DOMAIN_ID=${domain} GZ_PARTITION=${name}
      PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}/test:$ENV{PYTHONPATH}
      ARGS ${ARGN})
    math(EXPR domain "${domain} + 1")
    set(domain ${domain} PARENT_SCOPE)
  endfunction()
  foreach(hardware mock gazebo)
    arm_test(trajectory_${hardware} test_trajectory hardware:=${hardware})
    arm_test(teleop_${hardware} test_teleop hardware:=${hardware})
  endforeach()
  arm_test(correctness test_correctness)
endif()
ament_package()
