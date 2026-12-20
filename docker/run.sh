#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Start an interactive container with this repository mounted at /ws.
# Runs as your own uid so build outputs stay owned by you.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$HERE/.home"
exec docker run --rm -it --name arm-stop-pipeline-shell \
  --shm-size=1g \
  --cap-add SYS_NICE --ulimit rtprio=99 --ulimit memlock=-1 \
  -u "$(id -u):$(id -g)" -e HOME=/ws/.home \
  -e ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST -e ROS_DOMAIN_ID=42 \
  -v "$HERE":/ws -w /ws \
  arm-stop-pipeline:jazzy bash
