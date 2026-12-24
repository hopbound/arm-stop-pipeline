# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(arm_stop_core C)
target_sources(app PRIVATE src/main.c src/stop_logic.c src/line_parser.c src/log.c src/shared.c
  src/clock.c src/power.c src/ros.c)
# This component's own sources only: the kernel and micro-ROS keep their projects' flags.
target_compile_options(app PRIVATE -Wall -Wextra -Wshadow -Wundef -Wconversion -Wsign-conversion
  -Wdouble-promotion -Wformat=2 -Wstrict-prototypes -Wmissing-prototypes -Werror)
# Their headers as system headers, so that these warnings are about this component only.
get_target_property(microros_includes microros INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(app SYSTEM PRIVATE ${ZEPHYR_BASE}/include ${microros_includes}
  ${ZEPHYR_LIBMICROROS_MODULE_DIR}/microros_transports/serial)
