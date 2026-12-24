<!--
SPDX-License-Identifier: Apache-2.0
Copyright 2026 Lei Zhou
-->

# Deviations

The suppression ledger. Every suppression in the code (`NOLINT`, `noqa`, `shellcheck disable`)
cites one ID of this table on the same line; every ID here is cited by at least one
suppression. `tools/check/suppressions.py` enforces both (docs/CODING_STANDARD.md).

| ID | Where | Rule suppressed | Reason |
|---|---|---|---|
| DEV-001 | `arm_stop_arm/test/`, `arm_stop_safety/test/` | ruff `S603` (subprocess call) | the tests start fixed ROS 2, Gazebo and QEMU command-line tools found through the sourced environment; no argument is outside input |
| DEV-002 | `arm_stop_arm/test/test_correctness.py` | ruff `S314`, `S405` (standard XML parser) | parses the robot description this repository's own launch file generated |
| DEV-003 | `arm_stop_safety/test/test_lines.py` | ruff `S311` (standard random generator) | makes malformed test lines from a fixed seed; nothing secret comes from it |
| DEV-004 | `tools/check/` | ruff `S603` (subprocess call) | runs the toolchain's own compiler and readelf on this repository's build; no argument is outside input |
