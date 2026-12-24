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
| DEV-001 | `arm_stop_arm/test/` | ruff `S603` (subprocess call) | the tests start fixed ROS 2 and Gazebo command-line tools found through the sourced environment; no argument is outside input |
| DEV-002 | `arm_stop_arm/test/test_correctness.py` | ruff `S314`, `S405` (standard XML parser) | parses the robot description this repository's own launch file generated |
