# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
cmake_minimum_required(VERSION 3.8)
project(arm_stop_safety)
find_package(ament_cmake REQUIRED)
find_package(controller_manager_msgs REQUIRED)
find_package(rcl_interfaces REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(std_msgs REQUIRED)
foreach(n heartbeat_publisher stop_applier)
  add_executable(${n} src/${n}.cpp)
  target_compile_features(${n} PRIVATE cxx_std_17)
  target_compile_options(${n} PRIVATE -Wall -Wextra -Werror -O2)
  install(TARGETS ${n} DESTINATION lib/${PROJECT_NAME})
endforeach()
ament_target_dependencies(heartbeat_publisher rcl_interfaces rclcpp std_msgs)
ament_target_dependencies(stop_applier controller_manager_msgs rclcpp sensor_msgs std_msgs)
install(DIRECTORY config launch DESTINATION share/${PROJECT_NAME})
if(BUILD_TESTING)
  # Each test has its own core on QEMU and its own ROS domain, so they can run at the same time.
  # They need the firmware (`make core-build`). The timeout only bounds a hang.
  set(domain 60)
  foreach(name interfaces on_time stop main_dead operator late lines log_loss core_hang)
    ament_add_test(${name} GENERATE_RESULT_FOR_RETURN_CODE_ZERO TIMEOUT 240
      ENV ROS_DOMAIN_ID=${domain} PYTHONUNBUFFERED=1
      COMMAND python3 -B ${CMAKE_CURRENT_SOURCE_DIR}/test/test_${name}.py -v)
    math(EXPR domain "${domain} + 1")
  endforeach()
endif()
ament_package()
