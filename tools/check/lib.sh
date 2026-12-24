#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
#
# What check.sh and core.sh share: checks run at the same time and are reported in the order
# started, one line each. The sourcing script defines run_check <check>.

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
STARTED=()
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

# start <check>: runs it in the background, its output and exit status in $OUT.
start() {
  STARTED+=("$1")
  {
    run_check "$1" >"$OUT/$1.out" 2>&1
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

# verdict: the last line, and the exit status.
verdict() {
  if [[ $status -eq 0 ]]; then
    echo "$1: PASS"
  else
    echo "$1: FAIL"
  fi
  exit "$status"
}
