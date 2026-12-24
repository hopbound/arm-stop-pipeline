#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Builds the safety core, inside its container (`make core-build` -> docker/run.sh core-build).
#
#   build.sh sources            fetch the pinned sources of west.yml, prepare the micro-ROS module
#   build.sh firmware [NAME [CMAKE_ARG...]]
#                               build the firmware into $CORE_WS/build/NAME (default: core)
#   build.sh unit               build and run the stop_logic tests on native_sim, with UBSan
#
# Everything is written to $CORE_WS (/ws/core), outside the repository.
set -euo pipefail

APP=$(cd "$(dirname "$0")" && pwd)
CORE_WS=${CORE_WS:-/ws/core}
BOARD=mps2/an521/cpu0
MODULE=$CORE_WS/modules/micro_ros
MICROROS=$MODULE/modules/libmicroros

export ZEPHYR_BASE=$CORE_WS/zephyr
export ZEPHYR_TOOLCHAIN_VARIANT=zephyr
export CCACHE_DIR=$CORE_WS/ccache

# The packages the module's own makefile leaves out of its library.
IGNORED=(
  ros2_tracing/test_tracetools ros2_tracing/lttngpy
  rosidl/rosidl_typesupport_introspection_cpp rclc/rclc_examples
  common_interfaces/actionlib_msgs common_interfaces/std_srvs rcl/rcl_yaml_param_parser
  rcl_logging/rcl_logging_spdlog rcl_interfaces/test_msgs
)

sources() {
  local stamp patch dir
  stamp=$(cat "$APP/west.yml" "$APP"/patches/*.patch | sha256sum)
  if [[ -f $CORE_WS/sources.stamp && $(<"$CORE_WS/sources.stamp") == "$stamp" ]]; then
    return
  fi
  mkdir -p "$CORE_WS/manifest"
  cp "$APP/west.yml" "$CORE_WS/manifest/west.yml"
  cd "$CORE_WS"
  [[ -d .west ]] || west init -l manifest
  if [[ -d $MODULE/.git ]]; then
    git -C "$MODULE" checkout -q -- .
  fi
  west update --narrow
  for patch in "$APP"/patches/*.patch; do
    git -C "$MODULE" apply "$patch"
  done
  for dir in "${IGNORED[@]}"; do
    touch "$MICROROS/micro_ros_src/src/$dir/COLCON_IGNORE"
  done
  # The module's makefile skips this build when it finds its result.
  cd "$MICROROS/micro_ros_dev"
  colcon build --cmake-args -DBUILD_TESTING=OFF
  printf '%s' "$stamp" >"$CORE_WS/sources.stamp"
}

firmware() {
  local name=${1:-core}
  shift || true
  cd "$CORE_WS"
  # From scratch: a changed configuration file is otherwise not always seen.
  west build -p always -b "$BOARD" -d "build/$name" "$APP" -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    "-DZEPHYR_EXTRA_MODULES=$MICROROS" "$@"
}

unit() {
  cd "$CORE_WS"
  west build -p always -b native_sim -d build/unit "$APP/tests/stop_logic"
  build/unit/zephyr/zephyr.exe
}

case "${1:-}" in
  sources) sources ;;
  firmware)
    shift
    firmware "$@"
    ;;
  unit) unit ;;
  *)
    echo "usage: build.sh sources | firmware [NAME [CMAKE_ARG...]] | unit" >&2
    exit 2
    ;;
esac
