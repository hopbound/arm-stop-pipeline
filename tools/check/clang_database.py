# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""A compile database for clang-tidy out of the firmware's, which is GCC's.

Keeps the entries of the given folder's sources, drops the options clang does not know,
and adds the target and the C library's headers.

Usage: python3 tools/check/clang_database.py <compile_commands.json> <source folder>
"""

import json
import shlex
import subprocess
import sys
from pathlib import Path

UNKNOWN = {
    "-fno-reorder-functions",
    "-fno-defer-pop",
    "-mfp16-format=ieee",
    "-mabi=aapcs",
    "--param=min-pagesize=0",
}


def include_folders(compiler: str) -> list[str]:
    """The compiler's own header folders: its builtins', then the C library's."""
    done = subprocess.run(  # noqa: S603 DEV-004
        [compiler, "-xc", "-E", "-v", "/dev/null"],
        capture_output=True,
        text=True,
        check=True,
    )
    listed = done.stderr.split("#include <...> search starts here:\n")[1]
    return [line.strip() for line in listed.split("End of search")[0].splitlines()]


def main(argv: list[str]) -> int:
    """Print the database; 1 when it has no entry for the folder."""
    folder = Path(argv[2]).resolve()
    entries = []
    for entry in json.loads(Path(argv[1]).read_text(encoding="utf-8")):
        if not Path(entry["file"]).is_relative_to(folder):
            continue
        compiler, *rest = shlex.split(entry["command"])
        options = [option for option in rest if option not in UNKNOWN]
        options += ["-Wno-unknown-warning-option", "-Wno-unused-command-line-argument"]
        for include in include_folders(compiler):
            options += ["-idirafter", include]
        arguments = ["clang", "--target=arm-none-eabi", *options]
        entries.append(
            {
                "directory": entry["directory"],
                "file": entry["file"],
                "arguments": arguments,
            }
        )
    print(json.dumps(entries, indent=1))
    return 0 if entries else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
