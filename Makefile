# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Every target but `image` runs in the container through docker/run.sh, as your own uid.
# The colcon workspace and the container's home are outside the repository:
#   ARM_STOP_WS (default ~/.cache/arm-stop-pipeline/ws)
# `run` variables: CAMERA_PERIOD_MS, DECISION_PERIOD_MS (launch arguments), SESSION,
# TRACE_DIR (default $(ARM_STOP_WS)/traces), DURATION (seconds; 0 runs until Ctrl-C).
# `arm` variables: HARDWARE (mock or gazebo), SCRIPT (true: run the scripted trajectory),
# DURATION. `teleop`: HARDWARE. `arm-test`: TESTS (a pattern of test names; default all).

IMAGE ?= arm-stop-pipeline:jazzy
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

.PHONY: image build check format run arm teleop arm-test shell

image:
	docker build -t $(IMAGE) docker/

build:
	docker/run.sh build

# Every check of docs/CODING_STANDARD.md; exit non-zero on any FAIL or NOT RUN.
check:
	docker/run.sh check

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

shell:
	docker/run.sh shell
