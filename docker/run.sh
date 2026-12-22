#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Run one task of this repository in the container, as your own uid (no root needed).
#
#   docker/run.sh [shell|build|check|format|run]      (the Makefile calls it; default: shell)
#
# The repository is mounted read-only at /ws/src/arm-stop-pipeline; `format` alone mounts it
# read-write. The colcon workspace (build/, install/, log/) and the container's home live
# outside the repository, in $ARM_STOP_WS (default ~/.cache/arm-stop-pipeline/ws), mounted
# at /ws. `run` writes its trace under $TRACE_DIR (default $ARM_STOP_WS/traces), mounted at
# /traces. `build` imports deps.repos into the workspace's src/, never into the repository.
set -euo pipefail

HERE=$(cd "$(dirname "$0")/.." && pwd)
TASK=${1:-shell}
IMAGE=${ARM_STOP_IMAGE:-arm-stop-pipeline:jazzy}
WS=${ARM_STOP_WS:-$HOME/.cache/arm-stop-pipeline/ws}
SRC=/ws/src/arm-stop-pipeline
ROS=/opt/ros/jazzy/setup.bash

mode=ro
extra=()
case "$TASK" in
  shell)
    script="exec bash"
    ;;
  build)
    # Of ros2_so_arm only the two packages the arm needs are built; the others are ignored in
    # the workspace's copy.
    script="set -e; vcs import /ws/src < $SRC/deps.repos
for dir in /ws/src/ros2_so_arm/*/; do
  case \$(basename \"\$dir\") in
    so_arm101_description | so_arm_utils) ;;
    *) touch \"\$dir/COLCON_IGNORE\" ;;
  esac
done
source $ROS && cd /ws && colcon build --base-paths /ws/src \
--cmake-args -DCMAKE_EXPORT_COMPILE_COMMANDS=ON"
    ;;
  check)
    script="exec $SRC/tools/check/check.sh"
    ;;
  format)
    mode=rw
    script="cd $SRC && git ls-files -z -co --exclude-standard -- '*.cpp' '*.hpp' | xargs -0 -r clang-format -i \
&& git ls-files -z -co --exclude-standard -- '*.py' | xargs -0 -r /opt/checkers/bin/ruff format --no-cache"
    ;;
  run)
    camera=${CAMERA_PERIOD_MS:-100}
    decision=${DECISION_PERIOD_MS:-100}
    session=${SESSION:-arm-stop-chain}
    duration=${DURATION:-0}
    traces=${TRACE_DIR:-$WS/traces}
    for value in "$camera" "$decision" "$duration"; do
      if [[ ! $value =~ ^[0-9]+$ ]]; then
        echo "run.sh: periods and DURATION are whole numbers, got '$value'" >&2
        exit 2
      fi
    done
    if [[ ! $session =~ ^[A-Za-z0-9_-]+$ ]]; then
      echo "run.sh: SESSION is letters, digits, '_' and '-', got '$session'" >&2
      exit 2
    fi
    mkdir -p "$traces"
    extra=(-v "$traces":/traces)
    launch="ros2 launch arm_stop_chain chain_trace.launch.py session:=$session \
base_path:=/traces camera_period_ms:=$camera decision_period_ms:=$decision"
    if [[ $duration -gt 0 ]]; then
      # SIGINT stops the launch as Ctrl-C does, so the trace session is closed; 124 is the
      # timeout's normal end.
      launch="timeout -s INT -k 20 $duration $launch || [ \$? -eq 124 ]"
    fi
    script="source $ROS && source /ws/install/setup.bash && lttng-sessiond --daemonize \
&& ros2 run tracetools status && $launch"
    ;;
  *)
    echo "usage: docker/run.sh [shell|build|check|format|run]" >&2
    exit 2
    ;;
esac

# Created as the user before docker would create them as root.
mkdir -p "$WS/home" "$WS/src/arm-stop-pipeline"

tty=(-i)
if [[ -t 0 && -t 1 ]]; then
  tty+=(-t)
fi

exec docker run --rm "${tty[@]}" --name "arm-stop-pipeline-$TASK" \
  --shm-size=1g \
  --cap-add SYS_NICE --ulimit rtprio=99 --ulimit memlock=-1 \
  -u "$(id -u):$(id -g)" -e HOME=/ws/home -e PYTHONDONTWRITEBYTECODE=1 \
  -e ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST -e ROS_DOMAIN_ID=42 \
  -v "$WS":/ws -v "$HERE":"$SRC":"$mode" "${extra[@]}" -w "$SRC" \
  "$IMAGE" bash -c "$script"
