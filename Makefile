# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Every target but `image` runs in the container through docker/run.sh, as your own uid.
# The colcon workspace and the container's home are outside the repository:
#   ARM_STOP_WS (default ~/.cache/arm-stop-pipeline/ws)
# `run` variables: CAMERA_PERIOD_MS, DECISION_PERIOD_MS (launch arguments), SESSION,
# TRACE_DIR (default $(ARM_STOP_WS)/traces), DURATION (seconds; 0 runs until Ctrl-C).
# `arm` variables: HARDWARE (mock or gazebo), SCRIPT (true: run the scripted trajectory),
# DURATION. `teleop`: HARDWARE. `arm-test` and `core-test`: TESTS (a pattern of test names; default all).

IMAGE ?= arm-stop-pipeline:jazzy
CORE_IMAGE ?= arm-stop-pipeline-core:jazzy
ARM_STOP_WS ?= $(HOME)/.cache/arm-stop-pipeline/ws
CAMERA_PERIOD_MS ?= 100
DECISION_PERIOD_MS ?= 100
SESSION ?= arm-stop-chain
TRACE_DIR ?= $(ARM_STOP_WS)/traces
DURATION ?= 0
HARDWARE ?= mock
SCRIPT ?= false
TESTS ?= .

export ARM_STOP_WS CAMERA_PERIOD_MS DECISION_PERIOD_MS SESSION TRACE_DIR DURATION
export HARDWARE SCRIPT TESTS
export ARM_STOP_IMAGE := $(IMAGE)
export ARM_STOP_CORE_IMAGE := $(CORE_IMAGE)

.PHONY: image build check check-ros check-core format run arm teleop arm-test core-test core-build core-unit shell core-shell

# The core's image first: the other takes QEMU from it.
image:
	docker build -t $(CORE_IMAGE) docker/core/
	docker build --build-arg CORE_IMAGE=$(CORE_IMAGE) -t $(IMAGE) docker/

build:
	docker/run.sh build

# Every check of docs/CODING_STANDARD.md; exit non-zero on any FAIL or NOT RUN.
# The firmware's checks run in its own container, at the same time.
check:
	+$(MAKE) --no-print-directory -k -j2 --output-sync=target check-ros check-core

check-ros:
	docker/run.sh check

check-core:
	docker/run.sh core-check

format:
	docker/run.sh format

run:
	docker/run.sh run

# The simulated arm, headless.
arm:
	docker/run.sh arm

# Keyboard teleoperation of the simulated arm.
teleop:
	docker/run.sh teleop

# The arm's launch tests, mock and gazebo.
arm-test:
	docker/run.sh arm-test

# The safety core's firmware, for its QEMU board.
core-build:
	docker/run.sh core-build

# The safety core on QEMU with the Agent, its ROS 2 nodes and the arm on mock hardware. Needs
# `make build` and `make core-build`.
core-test:
	docker/run.sh core-test

# The safety core's decisions, tested on the host.
core-unit:
	docker/run.sh core-unit

shell:
	docker/run.sh shell

core-shell:
	docker/run.sh core-shell
