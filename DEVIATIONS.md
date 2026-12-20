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
