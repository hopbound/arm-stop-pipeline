#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# The checks of docs/CODING_STANDARD.md on the safety core's firmware. Runs inside the core's
# container (`make check` -> docker/run.sh core-check); reports as check.sh does.
#
# The firmware is built first: most checks read its objects, configuration or compile database.
set -uo pipefail

cd "$(dirname "$0")/../.." || exit 1
# shellcheck source=/dev/null
source tools/check/lib.sh

APP=arm_stop_core
BUILD=/ws/core/build/core
OBJECTS=$BUILD/CMakeFiles/app.dir/src
FUZZ_SECONDS=15
BIN=$(echo /opt/toolchains/zephyr-sdk-*/arm-zephyr-eabi/bin)/arm-zephyr-eabi

check_warnings() {
  "$APP/build.sh" sources && "$APP/build.sh" firmware
}

check_hardening() {
  local option rc=0
  for option in CONFIG_STACK_CANARIES CONFIG_HW_STACK_PROTECTION CONFIG_MPU_STACK_GUARD; do
    grep -x "$option=y" "$BUILD/zephyr/.config" || {
      echo "$option is off"
      rc=1
    }
  done
  return "$rc"
}

# The compile database is GCC's: python drops what clang does not know.
check_static_analysis() {
  python3 tools/check/clang_database.py "$BUILD/compile_commands.json" "$APP/src" \
    >"$OUT/compile_commands.json" &&
    find "$APP/src" -name '*.c' -print0 | sort -z |
    xargs -0 -P 4 -n 1 clang-tidy-16 --quiet -p "$OUT"
}

check_static_storage() {
  python3 tools/check/core_storage.py allowlist.txt "$APP" "$OBJECTS" "$BIN-readelf"
}

check_forbidden_calls() {
  local undefined
  undefined=$("$BIN-nm" -u -A "$OBJECTS"/*.obj) || return 1
  [[ -n $undefined ]] || return 1
  ! grep -E ' U (strcpy|sprintf|malloc|free|k_malloc|k_free)$' <<<"$undefined"
}

check_unit() {
  "$APP/build.sh" unit
}

# Not position-independent: where the kernel randomises 32 bits, a position-independent program can
# land in the range that this ASan's allocator needs, and crashes at its start.
check_fuzz() {
  clang-16 -g -O1 -std=c11 -fno-pie -no-pie -Wall -Wextra -Werror -fsanitize=fuzzer,address,undefined \
    -fno-sanitize-recover=all -I"$APP/src" "$APP/tests/fuzz/fuzz_line_parser.c" \
    "$APP/src/line_parser.c" -o "$OUT/fuzz" &&
    mkdir "$OUT/corpus" && printf 'P 0' >"$OUT/corpus/clock" &&
    printf 'R 18446744073709551615' >"$OUT/corpus/operator" &&
    "$OUT/fuzz" -seed=1 -max_len=64 -max_total_time="$FUZZ_SECONDS" -print_final_stats=1 \
      -artifact_prefix="$OUT/" "$OUT/corpus"
}

check_design() {
  python3 tools/check/transitions.py "$APP/README.md" "$APP/tests/stop_logic/src/main.c" &&
    python3 tools/check/header.py "$APP/README.md" "$APP/src/stop_logic.h" sl_step
}

run_check() {
  case "$1" in
    core-hardening) check_hardening ;;
    core-static-analysis) check_static_analysis ;;
    core-static-storage) check_static_storage ;;
    core-forbidden-calls) check_forbidden_calls ;;
    core-unit) check_unit ;;
    core-fuzz) check_fuzz ;;
    core-design) check_design ;;
    *) false ;;
  esac
}

if have core-warnings west; then
  out=$(check_warnings 2>&1)
  report core-warnings "$?" "$out"
fi
have core-hardening grep && start core-hardening
have core-static-analysis clang-tidy-16 python3 && start core-static-analysis
have core-static-storage python3 "$BIN-readelf" && start core-static-storage
have core-forbidden-calls "$BIN-nm" && start core-forbidden-calls
have core-unit west && start core-unit
have core-fuzz clang-16 && start core-fuzz
have core-design python3 && start core-design
finish
verdict core-check
