# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Suppression ledger and placeholders.

Every line that suppresses a checker (clang-tidy, ruff, shellcheck) must cite a
``DEV-<nnn>`` ID of the ledger table; every ledger ID must be cited by at least one
suppression. No source line carries a placeholder marker. Markdown files are
documentation and are not scanned.

The markers below are written with a character class so this file does not match
itself.

Usage: python3 tools/check/suppressions.py <DEVIATIONS.md> <file>...
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ID = re.compile(r"\bDEV-\d{3}\b")
LEDGER_ROW = re.compile(r"^\|\s*(DEV-\d{3})\s*\|")
SUPPRESSION = re.compile(
    r"\bN[O]LINT(?:NEXTLINE|BEGIN|END)?\b|\bn[o]qa\b|\bshellcheck\s+d[i]sable\b", re.I
)
PLACEHOLDER = re.compile(r"\b(?:T[O]DO|F[I]XME)\b")


def ledger_ids(path: Path) -> set[str]:
    """The IDs of the ledger table's rows."""
    ids = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        match = LEDGER_ROW.match(line)
        if match:
            ids.add(match[1])
    return ids


def scan(path: Path, ids: set[str], cited: set[str]) -> list[str]:
    """Errors in one file; adds the ledger IDs it cites to ``cited``."""
    errors = []
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except UnicodeDecodeError:
        return [f"{path}: not UTF-8 text"]
    for number, line in enumerate(lines, 1):
        where = f"{path}:{number}"
        if PLACEHOLDER.search(line):
            errors.append(f"{where}: placeholder marker")
        if not SUPPRESSION.search(line):
            continue
        refs = ID.findall(line)
        if not refs:
            errors.append(f"{where}: suppression without a deviation ID")
        for ref in refs:
            if ref in ids:
                cited.add(ref)
            else:
                errors.append(f"{where}: {ref} is not in the ledger")
    return errors


def main(argv: list[str]) -> int:
    """Scan the files; return 0 when clean."""
    ledger = Path(argv[1])
    ids = ledger_ids(ledger)
    cited: set[str] = set()
    errors = []
    for name in argv[2:]:
        path = Path(name)
        if path.suffix == ".md" or not path.is_file():
            continue
        errors.extend(scan(path, ids, cited))
    errors.extend(
        f"{ledger}: {ref} matches no suppression in code" for ref in sorted(ids - cited)
    )
    for error in errors:
        print(error)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
