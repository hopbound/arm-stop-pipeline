# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Static-storage filter: clang-tidy findings of one check against ``allowlist.txt``.

Reads clang-tidy output on standard input. A finding of the named check whose
symbol and file (relative to the repository root) match an allowlist line
``<symbol> <file> <reason>`` passes; any other finding fails, and an allowlist line
that matches no finding fails (stale entry). Blank lines and lines starting with
``#`` are comments. Lines of the safety core are core_storage.py's.

Usage: clang-tidy ... | python3 tools/check/allowlist.py <root> <allowlist> <check name>
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

FIELDS = 3  # symbol, file, reason
CORE = "arm_stop_core/"


def read_reasons(path: Path) -> tuple[dict[tuple[str, str], str], list[str]]:
    """{(symbol, file): reason} of the allowlist, and errors of malformed lines."""
    entries: dict[tuple[str, str], str] = {}
    errors = []
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        text = line.strip()
        if not text or text.startswith("#"):
            continue
        parts = text.split(maxsplit=FIELDS - 1)
        if len(parts) < FIELDS:
            errors.append(f"{path}:{number}: needs <symbol> <file> <reason>")
            continue
        entries[(parts[0], parts[1])] = parts[2]
    return entries, errors


def read_findings(text: str, root: Path, check: str) -> set[tuple[str, str, str]]:
    """The (symbol, file, location) of each ``check`` finding in clang-tidy output."""
    pattern = re.compile(
        r"^(?P<file>[^:\s]+):(?P<line>\d+):\d+: (?:warning|error): "
        r"variable '(?P<symbol>[^']+)'.*\[" + re.escape(check) + r"(?:,[^\]]*)?\]$"
    )
    findings = set()
    for line in text.splitlines():
        match = pattern.match(line.strip())
        if not match:
            continue
        file = Path(match["file"])
        if file.is_absolute() and file.is_relative_to(root):
            file = file.relative_to(root)
        findings.add(
            (match["symbol"], file.as_posix(), f"{file.as_posix()}:{match['line']}")
        )
    return findings


def main(argv: list[str]) -> int:
    """Compare findings and allowlist; return 0 when every finding and entry match."""
    root, allowlist, check = Path(argv[1]).resolve(), Path(argv[2]), argv[3]
    reasons, errors = read_reasons(allowlist)
    entries = {key for key in reasons if not key[1].startswith(CORE)}
    findings = read_findings(sys.stdin.read(), root, check)
    matched = set()
    for symbol, file, where in sorted(findings):
        if (symbol, file) in entries:
            matched.add((symbol, file))
        else:
            errors.append(
                f"{where}: '{symbol}' has static storage and no {allowlist} line"
            )
    errors.extend(
        f"{allowlist}: '{symbol} {file}' matches no finding (stale entry)"
        for symbol, file in sorted(entries - matched)
    )
    for error in errors:
        print(error)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
