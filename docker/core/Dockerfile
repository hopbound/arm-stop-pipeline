# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Builds and checks the safety core's firmware (arm_stop_core): the Zephyr SDK's Arm toolchain and
# QEMU, clang 16 with libFuzzer, and west with what the Zephyr and micro-ROS builds need.
# Base image pinned by digest (ubuntu:24.04, read 2026-12-24).
FROM ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09 AS base
RUN apt-get update && apt-get install -y --no-install-recommends \
      clang-16 clang-tidy-16 libclang-rt-16-dev \
      cmake ninja-build gperf device-tree-compiler ccache \
      gcc-multilib g++-multilib make git ca-certificates xz-utils \
      python3 python3-venv \
    && rm -rf /var/lib/apt/lists/*

# Zephyr SDK 0.17.0: its minimal bundle, which holds the host tools (QEMU), and the Arm toolchain.
# Each archive is checked against the release's own list, and the list against the hash here.
FROM base AS sdk
# The host tools' installer needs it.
RUN apt-get update && apt-get install -y --no-install-recommends file
ARG SDK_RELEASE=https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v0.17.0
WORKDIR /sdk
ARG LIST_SHA256=01239ece6cd1dcf4f8dae7ae49b0858efb1cca497d750e0367b6e2572605a461
ADD ${SDK_RELEASE}/sha256.sum ./
ADD ${SDK_RELEASE}/zephyr-sdk-0.17.0_linux-x86_64_minimal.tar.xz \
  ${SDK_RELEASE}/toolchain_linux-x86_64_arm-zephyr-eabi.tar.xz ./
# The host tools' installer writes its final path into them. setup.sh is not used: it needs wget,
# and only registers the SDK for the user who runs it.
RUN echo "$LIST_SHA256  sha256.sum" | sha256sum -c \
    && for archive in *.tar.xz; do grep " $archive\$" sha256.sum; done >expected.sum \
    && [ "$(wc -l <expected.sum)" -eq 2 ] && sha256sum -c expected.sum \
    && mkdir /opt/toolchains \
    && tar -xf zephyr-sdk-0.17.0_linux-x86_64_minimal.tar.xz -C /opt/toolchains \
    && tar -xf toolchain_linux-x86_64_arm-zephyr-eabi.tar.xz -C /opt/toolchains/zephyr-sdk-0.17.0 \
    && cd /opt/toolchains/zephyr-sdk-0.17.0 \
    && ./zephyr-sdk-x86_64-hosttools-standalone-0.9.sh -y -d . \
    && rm zephyr-sdk-x86_64-hosttools-standalone-0.9.sh

FROM base
COPY --from=sdk /opt/toolchains /opt/toolchains
COPY requirements.txt /opt/core-requirements.txt
RUN python3 -m venv /opt/python \
    && /opt/python/bin/pip install --no-cache-dir --require-hashes -r /opt/core-requirements.txt
ENV PATH=/opt/python/bin:$PATH
ENV ZEPHYR_SDK_INSTALL_DIR=/opt/toolchains/zephyr-sdk-0.17.0
WORKDIR /ws
