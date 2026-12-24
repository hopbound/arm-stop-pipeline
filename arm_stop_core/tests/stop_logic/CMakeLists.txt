# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(stop_logic_test C)
target_include_directories(app PRIVATE ../../src)
target_sources(app PRIVATE src/main.c ../../src/stop_logic.c)
