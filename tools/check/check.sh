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
#
# The build comes first, because clang-tidy reads its compile database; the other checks then
# run at the same time, and are reported in order.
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

# Half the processors, for the checks that work file by file.
JOBS=$((($(nproc) + 1) / 2))
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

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
# tidy <name> <extra clang-tidy arguments>...: the files at the same time, output in file order.
tidy() {
  local dir=$OUT/tidy-$1 src pkg rc=0 i=0
  shift
  mkdir -p "$dir"
  for src in "${CXX_SRC[@]}"; do
    pkg=${src%%/*}
    while (($(jobs -rp | wc -l) >= JOBS)); do
      wait -n
    done
    {
      clang-tidy --quiet -p "$WS/build/$pkg" "$@" "$src" >"$dir/$i.out" 2>&1
      echo "$?" >"$dir/$i.rc"
    } &
    i=$((i + 1))
  done
  wait
  while ((i > 0)); do
    i=$((i - 1))
    [[ $(cat "$dir/$i.rc" 2>/dev/null) == 0 ]] || rc=1
  done
  cat "$dir"/*.out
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
  tidy analysis || rc=1
  cppcheck --error-exitcode=1 --enable=warning,style,performance --std=c++17 \
    --language=c++ --quiet "${inc[@]}" "${CXX_SRC[@]}" || rc=1
  return "$rc"
}

check_static_storage() {
  local out
  out=$(tidy storage "--checks=-*,$STORAGE_CHECK" "--warnings-as-errors=-*") || {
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

# west.yml pins its sources by commit: there, and only there, a bare 40-digit hexadecimal
# string is no secret.
check_secrets() {
  local file rc=0 rest=()
  for file in "${ALL[@]}"; do
    if [[ $file == arm_stop_core/west.yml ]]; then
      "$SECRETS" --exclude-secrets '^[0-9a-f]{40}$' "$file" || rc=1
    else
      rest+=("$file")
    fi
  done
  "$SECRETS" "${rest[@]}" || rc=1
  return "$rc"
}

# start <check>: runs it in the background, its output and exit status in $OUT.
STARTED=()
start() {
  STARTED+=("$1")
  {
    case "$1" in
      format) check_format ;;
      static-analysis) check_static_analysis ;;
      static-storage) check_static_storage ;;
      forbidden-calls) check_forbidden_calls ;;
      python) check_python ;;
      shell) check_shell ;;
      suppressions) check_suppressions ;;
      secrets) check_secrets ;;
      *) false ;;
    esac >"$OUT/$1.out" 2>&1
    echo "$?" >"$OUT/$1.rc"
  } &
}

# finish: reports every started check, in the order started. A check with no status failed.
finish() {
  local name
  wait
  for name in "${STARTED[@]}"; do
    report "$name" "$(cat "$OUT/$name.rc" 2>/dev/null || echo 1)" "$(cat "$OUT/$name.out")"
  done
}

if have warnings colcon; then
  out=$(check_warnings 2>&1)
  report warnings "$?" "$out"
fi
have format clang-format "$RUFF" && start format
have static-analysis clang-tidy cppcheck && start static-analysis
have static-storage clang-tidy python3 && start static-storage
have forbidden-calls grep && start forbidden-calls
have python "$RUFF" && start python
have shell shellcheck && start shell
have suppressions python3 && start suppressions
have secrets "$SECRETS" && start secrets
finish

if [[ $status -eq 0 ]]; then
  echo "check: PASS"
else
  echo "check: FAIL"
fi
exit "$status"
