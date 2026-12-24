# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Transition coverage: every row of the design's transition table has a test.

And every test a row. Rows are the numbered lines of the table whose header starts
``| # | State |``; tests are ``ZTEST(stop_logic, row_<n>)``.

Usage: python3 tools/check/transitions.py <design.md> <test source>
"""

import re
import sys
from pathlib import Path

HEADER = "| # | State |"
ROW = re.compile(r"^\| (\d+) \|")
TEST = re.compile(r"^ZTEST\(stop_logic, (\w+)\)", re.M)


def table_rows(design: str) -> list[str]:
    """The row numbers of the transition table, in order."""
    lines = iter(design.splitlines())
    for line in lines:
        if line.startswith(HEADER):
            break
    rows = []
    for line in lines:
        if not line.startswith("|"):
            break
        if match := ROW.match(line):
            rows.append(match[1])
    return rows


def main(argv: list[str]) -> int:
    """Compare the two lists; 0 when they match."""
    rows = [f"row_{n}" for n in table_rows(Path(argv[1]).read_text(encoding="utf-8"))]
    tests = TEST.findall(Path(argv[2]).read_text(encoding="utf-8"))
    errors = [] if rows else [f"{argv[1]}: no transition table"]
    for what, names in (("table row", rows), ("test", tests)):
        errors += [f"{n}: {what} twice" for n in set(names) if names.count(n) > 1]
    errors += [
        f"{name}: a table row without a test" for name in rows if name not in tests
    ]
    errors += [
        f"{name}: a test without a table row" for name in tests if name not in rows
    ]
    for error in errors:
        print(error)
    if not errors:
        print(f"{len(rows)} rows, {len(tests)} tests")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
