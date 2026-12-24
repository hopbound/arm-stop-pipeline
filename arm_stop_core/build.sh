#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Builds the safety core, inside its container (`make core-build` -> docker/run.sh core-build).
#
#   build.sh sources            fetch the pinned sources of west.yml, prepare the micro-ROS module
#   build.sh firmware           build the firmware: $CORE_WS/firmware/core.elf
#   build.sh test-firmware      the two test builds (a log ring that overflows, a watchdog thread
#                               that hangs): $CORE_WS/firmware/{log-burst,block-t1}.elf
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

# build NAME [CMAKE_ARG...]. Every build uses the same folder: the micro-ROS library is compiled
# with paths into it, and is built again when they change.
build() {
  local name=$1
  shift
  cd "$CORE_WS"
  # From scratch: a changed configuration file is otherwise not always seen.
  west build -p always -b "$BOARD" -d build/core "$APP" -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    "-DZEPHYR_EXTRA_MODULES=$MICROROS" "$@"
  mkdir -p firmware
  cp build/core/zephyr/zephyr.elf "firmware/$name.elf"
}

test_firmware() {
  build log-burst -DCONFIG_CORE_LOG_LINES=4 -DCONFIG_CORE_TEST_LOG_BURST=y
  build block-t1 -DCONFIG_CORE_TEST_BLOCK_T1=y
}

unit() {
  cd "$CORE_WS"
  west build -p always -b native_sim -d build/unit "$APP/tests/stop_logic"
  # Zephyr builds with -fsanitize-recover: without this a finding is printed and the run passes.
  UBSAN_OPTIONS=halt_on_error=1 build/unit/zephyr/zephyr.exe
}

case "${1:-}" in
  sources) sources ;;
  firmware) build core ;;
  test-firmware) test_firmware ;;
  unit) unit ;;
  *)
    echo "usage: build.sh sources | firmware | test-firmware | unit" >&2
    exit 2
    ;;
esac
