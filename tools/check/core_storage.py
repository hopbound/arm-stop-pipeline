# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Static storage of the safety core, from its object files.

Every writable object that the component's own sources define needs a line in the
allowlist whose reason starts with its owner: ``T1:`` to ``T4:`` for a thread, ``ISR:``
for an interrupt handler, ``shared:`` for what a lock or the kernel guards. A line that
matches no object fails (stale).

Usage: core_storage.py <allowlist> <component> <object folder> <readelf>
"""

import re
import subprocess
import sys
from pathlib import Path

from allowlist import read_reasons

OWNER = re.compile(r"(?:T[1-4]|ISR|shared): \S")
SECTION = re.compile(
    r"^\s*\[\s*(\d+)\]\s.*\s([0-9a-f]{6,})\s+\d+\s+([WAXMSILOGTCxoEDyp]+)\s"
)
SYMBOL_FIELDS = 8  # number, value, size, type, binding, visibility, section, name


def readelf(tool: str, option: str, path: Path) -> list[str]:
    """The lines of one readelf table."""
    done = subprocess.run(  # noqa: S603 DEV-004
        [tool, option, str(path)], capture_output=True, text=True, check=True
    )
    return done.stdout.splitlines()


def writable_objects(tool: str, path: Path) -> set[str]:
    """The names of the writable objects that an object file defines."""
    writable = set()
    for line in readelf(tool, "-SW", path):
        match = SECTION.match(line)
        if match and "W" in match[3] and "A" in match[3]:
            writable.add(match[1])
    names = set()
    for line in readelf(tool, "-sW", path):
        fields = line.split()
        if (
            len(fields) == SYMBOL_FIELDS
            and fields[3] in ("OBJECT", "COMMON", "TLS")
            and (fields[6] in writable or fields[6] == "COM")
        ):
            names.add(re.sub(r"\.\d+$", "", fields[7]))  # a function's static: name.<n>
    return names


def main(argv: list[str]) -> int:
    """Compare objects and allowlist; 0 when every object and line match."""
    allowlist, component, folder = Path(argv[1]), argv[2], Path(argv[3])
    reasons, errors = read_reasons(allowlist)
    ours = {
        key: why for key, why in reasons.items() if key[1].startswith(component + "/")
    }
    objects = sorted(folder.rglob("*.obj"))
    if not objects:
        errors.append(f"{folder}: no object files")
    found = set()
    for path in objects:
        name = path.relative_to(folder).as_posix().removesuffix(".obj")
        source = f"{component}/src/{name}"
        found |= {(name, source) for name in writable_objects(argv[4], path)}
    errors += [
        f"{file}: '{name}' is writable and has no {allowlist} line"
        for name, file in sorted(found - set(ours))
    ]
    errors += [
        f"{allowlist}: '{name} {file}' matches no object (stale entry)"
        for name, file in sorted(set(ours) - found)
    ]
    errors += [
        f"{allowlist}: '{name} {file}': the reason names no owner"
        for (name, file), why in sorted(ours.items())
        if not OWNER.match(why)
    ]
    for error in errors:
        print(error)
    if not errors:
        print(f"{len(found)} writable objects in {len(objects)} object files")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
