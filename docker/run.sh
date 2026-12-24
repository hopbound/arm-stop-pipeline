#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Run one task of this repository in the container, as your own uid (no root needed).
#
#   docker/run.sh [shell|build|check|core-check|format|run|arm|teleop|arm-test|
#                  core-test|core-build|core-unit|core-shell]
#                                                (the Makefile calls it; default: shell)
#
# The repository is mounted read-only at /ws/src/arm-stop-pipeline; `format` alone mounts it
# read-write. The colcon workspace (build/, install/, log/) and the container's home live
# outside the repository, in $ARM_STOP_WS (default ~/.cache/arm-stop-pipeline/ws), mounted
# at /ws. `run` writes its trace under $TRACE_DIR (default $ARM_STOP_WS/traces), mounted at
# /traces. `build` imports deps.repos into the workspace's src/, never into the repository.
# The core-* tasks run in the safety core's own image (docker/core), workspace /ws/core.
set -euo pipefail

HERE=$(cd "$(dirname "$0")/.." && pwd)
TASK=${1:-shell}
IMAGE=${ARM_STOP_IMAGE:-arm-stop-pipeline:jazzy}
CORE_IMAGE=${ARM_STOP_CORE_IMAGE:-arm-stop-pipeline-core:jazzy}
WS=${ARM_STOP_WS:-$HOME/.cache/arm-stop-pipeline/ws}
SRC=/ws/src/arm-stop-pipeline
ROS=/opt/ros/jazzy/setup.bash
HARDWARE=${HARDWARE:-mock}

if [[ ! $HARDWARE =~ ^(mock|gazebo)$ ]]; then
  echo "run.sh: HARDWARE is mock or gazebo, got '$HARDWARE'" >&2
  exit 2
fi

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
  core-check)
    IMAGE=$CORE_IMAGE
    script="exec $SRC/tools/check/core.sh"
    ;;
  format)
    mode=rw
    script="cd $SRC && git ls-files -z -co --exclude-standard -- '*.cpp' '*.hpp' '*.c' '*.h' | xargs -0 -r clang-format -i \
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
  arm)
    duration=${DURATION:-0}
    if [[ ! $duration =~ ^[0-9]+$ ]]; then
      echo "run.sh: DURATION is a whole number, got '$duration'" >&2
      exit 2
    fi
    if [[ ! ${SCRIPT:-false} =~ ^(true|false)$ ]]; then
      echo "run.sh: SCRIPT is true or false, got '$SCRIPT'" >&2
      exit 2
    fi
    launch="ros2 launch arm_stop_arm arm.launch.py hardware:=$HARDWARE script:=${SCRIPT:-false}"
    if [[ $duration -gt 0 ]]; then
      launch="timeout -s INT -k 20 $duration $launch || [ \$? -eq 124 ]"
    fi
    script="source $ROS && source /ws/install/setup.bash && $launch"
    ;;
  teleop)
    # The arm runs in the background with its output in a file; the keys go to the node.
    # Job control (set -m) because bash otherwise starts a background job with SIGINT ignored,
    # and the launch would never stop.
    script="source $ROS && source /ws/install/setup.bash
set -m
ros2 launch arm_stop_arm arm.launch.py hardware:=$HARDWARE teleop:=true \
  >/ws/home/teleop-launch.log 2>&1 </dev/null &
arm=\$!
ros2 run arm_stop_arm keyboard_teleop
status=\$?
kill -INT \$arm
wait \$arm
exit \$status"
    ;;
  arm-test)
    tests=${TESTS:-.}
    if [[ ! $tests =~ ^[A-Za-z0-9_.|]+$ ]]; then
      echo "run.sh: TESTS is a pattern of test names, got '$tests'" >&2
      exit 2
    fi
    script="source $ROS && source /ws/install/setup.bash && cd /ws \
&& colcon test --packages-select arm_stop_arm --event-handlers console_direct+ \
  --ctest-args -j5 -R '$tests' \
; colcon test-result --test-result-base build/arm_stop_arm --verbose"
    ;;
  core-test)
    tests=${TESTS:-.}
    if [[ ! $tests =~ ^[A-Za-z0-9_.|]+$ ]]; then
      echo "run.sh: TESTS is a pattern of test names, got '$tests'" >&2
      exit 2
    fi
    script="source $ROS && source /ws/install/setup.bash && cd /ws \
&& colcon test --packages-select arm_stop_safety --event-handlers console_direct+ \
  --ctest-args -j4 -R '$tests' \
; colcon test-result --test-result-base build/arm_stop_safety --verbose"
    ;;
  core-build)
    IMAGE=$CORE_IMAGE
    # The test builds first: what stays in the build folder is the firmware itself.
    script="b=$SRC/arm_stop_core/build.sh; \$b sources && \$b test-firmware && \$b firmware"
    ;;
  core-unit)
    IMAGE=$CORE_IMAGE
    script="$SRC/arm_stop_core/build.sh sources && $SRC/arm_stop_core/build.sh unit"
    ;;
  core-shell)
    IMAGE=$CORE_IMAGE
    script="exec bash"
    ;;
  *)
    echo "usage: docker/run.sh [shell|build|check|core-check|format|run|arm|teleop|arm-test|core-test|core-build|core-unit|core-shell]" >&2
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
