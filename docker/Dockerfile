# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# ROS 2 Jazzy + ros2_tracing (LTTng userspace) + babeltrace2, for the arm_stop_chain package;
# ros2_control, Gazebo (ros_gz) and what so_arm101_description needs at run time, for the
# arm_stop_arm package; plus the checkers that `make check` runs (docs/CODING_STANDARD.md).
# QEMU, for the safety core's board, is the Zephyr SDK's, from the image of docker/core: build that
# image first (`make image` does).
# The host is Ubuntu 22.04; Jazzy binaries target 24.04, hence the container.
# Base image pinned by digest (ros:jazzy-ros-base, read 2026-12-20).
ARG CORE_IMAGE=arm-stop-pipeline-core:jazzy
FROM ${CORE_IMAGE} AS core

FROM ros:jazzy-ros-base@sha256:72ddfbf080e5aa3f12270626523dbfd8f38a2becb494ef19d40850196bf33adb
RUN apt-get update && apt-get install -y --no-install-recommends \
      ros-jazzy-ros2trace ros-jazzy-tracetools-trace ros-jazzy-tracetools-launch \
      lttng-tools liblttng-ust-dev python3-lttng \
      babeltrace2 python3-bt2 \
      build-essential python3-colcon-common-extensions procps \
      clang-format clang-tidy cppcheck shellcheck python3-venv \
    && rm -rf /var/lib/apt/lists/*
# The simulated arm. The second group is the exec dependencies of so_arm101_description
# (source, pinned in deps.repos) that the first does not name.
RUN apt-get update && apt-get install -y --no-install-recommends \
      ros-jazzy-ros2-control ros-jazzy-ros2-controllers \
      ros-jazzy-joint-state-topic-hardware-interface ros-jazzy-ros-gz \
      ros-jazzy-xacro ros-jazzy-robot-state-publisher \
      ros-jazzy-feetech-ros2-driver ros-jazzy-nav2-common \
      ros-jazzy-rqt-joint-trajectory-controller ros-jazzy-rviz2 \
      ros-jazzy-parallel-gripper-controller ros-jazzy-position-controllers \
      ros-jazzy-joint-trajectory-controller \
    && rm -rf /var/lib/apt/lists/*
# ruff and detect-secrets: pinned with hashes, in their own virtual environment.
COPY checkers-requirements.txt /opt/checkers-requirements.txt
RUN python3 -m venv /opt/checkers \
    && /opt/checkers/bin/pip install --no-cache-dir --require-hashes --only-binary=:all: \
       -r /opt/checkers-requirements.txt
# At its original path: its loader and libraries are found by absolute path.
COPY --from=core \
  /opt/toolchains/zephyr-sdk-0.17.0/sysroots /opt/toolchains/zephyr-sdk-0.17.0/sysroots
RUN ln -s /opt/toolchains/zephyr-sdk-0.17.0/sysroots/x86_64-pokysdk-linux/usr/bin/qemu-system-arm \
      /usr/local/bin/qemu-system-arm && qemu-system-arm --version
ENV RMW_IMPLEMENTATION=rmw_fastrtps_cpp
WORKDIR /ws
