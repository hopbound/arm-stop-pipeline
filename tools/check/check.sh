#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# Every check of docs/CODING_STANDARD.md, in order. Runs inside the container
# (`make check` -> docker/run.sh check), with the repository read-only at the current
# directory and the colcon workspace at /ws.
#
# One line per check: "<check>: PASS", "<check>: FAIL" or "<check>: NOT RUN <tool>"; a failing
# check's tool output is printed above its line. Exit 1 on any FAIL or NOT RUN.
set -uo pipefail

cd "$(dirname "$0")/../.." || exit 1
ROOT=$PWD
WS=/ws
ROS=/opt/ros/jazzy/setup.bash
RUFF=/opt/checkers/bin/ruff
SECRETS=/opt/checkers/bin/detect-secrets-hook
RUFF_RULES=E,F,W,B,S,UP,PL
STORAGE_CHECK=cppcoreguidelines-avoid-non-const-global-variables

# Files git would commit: tracked, and untracked but not ignored.
files() {
  git ls-files -z -co --exclude-standard -- "$@"
}
mapfile -d '' ALL < <(files)
mapfile -d '' CXX < <(files '*.cpp' '*.hpp')
mapfile -d '' CXX_SRC < <(files '*.cpp')
mapfile -d '' PY < <(files '*.py')
mapfile -d '' SH < <(files '*.sh' '.githooks/*')

status=0

# have <check> <tool>...: true when every tool is found; otherwise prints NOT RUN.
have() {
  local name=$1 tool
  shift
  for tool in "$@"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
      echo "$name: NOT RUN $tool"
      status=1
      return 1
    fi
  done
}

# report <check> <exit status> <output>
report() {
  if [[ $2 -eq 0 ]]; then
    echo "$1: PASS"
  else
    printf '%s\n' "$3"
    echo "$1: FAIL"
    status=1
  fi
}

check_format() {
  clang-format --dry-run -Werror "${CXX[@]}" && "$RUFF" format --check --no-cache "${PY[@]}"
}

# -Wall -Wextra -Werror are set per target in each package's CMakeLists.txt.
check_warnings() {
  set +u
  # shellcheck source=/dev/null
  source "$ROS" || return 1
  set -u
  cd "$WS" && colcon build --base-paths "$WS/src" \
    --cmake-args -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
}

# Each top-level folder is one package; its compile database is in $WS/build/<folder>.
# tidy <extra clang-tidy arguments>...
tidy() {
  local src pkg rc=0
  for src in "${CXX_SRC[@]}"; do
    pkg=${src%%/*}
    clang-tidy --quiet -p "$WS/build/$pkg" "$@" "$src" || rc=1
  done
  return "$rc"
}

include_dirs() {
  local dir
  for dir in */include; do
    [[ -d $dir ]] && printf -- '-I\0%s\0' "$dir"
  done
}

check_static_analysis() {
  local rc=0 inc
  mapfile -d '' inc < <(include_dirs)
  tidy || rc=1
  cppcheck --error-exitcode=1 --enable=warning,style,performance --std=c++17 \
    --language=c++ --quiet "${inc[@]}" "${CXX_SRC[@]}" || rc=1
  return "$rc"
}

check_static_storage() {
  local out
  out=$(tidy "--checks=-*,$STORAGE_CHECK" "--warnings-as-errors=-*") || {
    printf '%s\n' "$out"
    return 1
  }
  printf '%s\n' "$out" | python3 tools/check/allowlist.py "$ROOT" allowlist.txt "$STORAGE_CHECK"
}

check_forbidden_calls() {
  if grep -nE '\b(strcpy|sprintf)\b|\b(system|popen)[[:space:]]*\(' "${CXX[@]}"; then
    return 1
  fi
  return 0
}

check_python() {
  "$RUFF" check --no-cache --select "$RUFF_RULES" "${PY[@]}"
}

check_shell() {
  shellcheck -S style "${SH[@]}"
}

check_suppressions() {
  python3 tools/check/suppressions.py DEVIATIONS.md "${ALL[@]}"
}

check_secrets() {
  "$SECRETS" "${ALL[@]}"
}

if have format clang-format "$RUFF"; then
  out=$(check_format 2>&1)
  report format "$?" "$out"
fi
if have warnings colcon; then
  out=$(check_warnings 2>&1)
  report warnings "$?" "$out"
fi
if have static-analysis clang-tidy cppcheck; then
  out=$(check_static_analysis 2>&1)
  report static-analysis "$?" "$out"
fi
if have static-storage clang-tidy python3; then
  out=$(check_static_storage 2>&1)
  report static-storage "$?" "$out"
fi
if have forbidden-calls grep; then
  out=$(check_forbidden_calls 2>&1)
  report forbidden-calls "$?" "$out"
fi
if have python "$RUFF"; then
  out=$(check_python 2>&1)
  report python "$?" "$out"
fi
if have shell shellcheck; then
  out=$(check_shell 2>&1)
  report shell "$?" "$out"
fi
if have suppressions python3; then
  out=$(check_suppressions 2>&1)
  report suppressions "$?" "$out"
fi
if have secrets "$SECRETS"; then
  out=$(check_secrets 2>&1)
  report secrets "$?" "$out"
fi

if [[ $status -eq 0 ]]; then
  echo "check: PASS"
else
  echo "check: FAIL"
fi
exit "$status"
