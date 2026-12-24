# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Builds and checks the safety core's firmware (arm_stop_core): the Zephyr project's CI image,
# with its SDK, west, clang and QEMU, plus what the micro-ROS library build needs.
# v0.27.4, the version Zephyr v4.1.0's own CI uses; pinned by digest (read 2026-12-24).
FROM ghcr.io/zephyrproject-rtos/ci@sha256:ce62e219b1e836d0c767afa8fea65d29ac3f75f14d220caf537705e3ccda1afa
COPY requirements.txt /opt/core-requirements.txt
RUN pip install --no-cache-dir --no-deps --require-hashes -r /opt/core-requirements.txt
# The image registers its SDK for root only.
ENV ZEPHYR_SDK_INSTALL_DIR=/opt/toolchains/zephyr-sdk-0.17.0
WORKDIR /ws
