# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Header conformance: a C header declares exactly what the design's code block does.

The two are compared token by token, without comments, layout and the include guard. The
design's block is the ``c`` block that holds the named function.

Usage: python3 tools/check/header.py <design.md> <header> <function>
"""

import re
import sys
from pathlib import Path

COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
GUARD = re.compile(r"\A\s*#ifndef (\w+)\s*\n#define \1\s*\n(.*)\n#endif\s*\Z", re.S)
TOKEN = re.compile(r"#include <[^>]+>|\w+|[^\w\s]")


def tokens(code: str) -> list[str]:
    """The tokens of C code, without comments and include guard."""
    code = COMMENT.sub(" ", code)
    if match := GUARD.match(code):
        code = match[2]
    return TOKEN.findall(code)


def main(argv: list[str]) -> int:
    """Compare; 0 when they are the same."""
    blocks = re.findall(
        r"^```c\n(.*?)^```", Path(argv[1]).read_text(encoding="utf-8"), re.S | re.M
    )
    blocks = [block for block in blocks if re.search(rf"\b{argv[3]}\b", block)]
    if len(blocks) != 1:
        print(f"{argv[1]}: {len(blocks)} code blocks with {argv[3]}, expected 1")
        return 1
    design = tokens(blocks[0])
    header = tokens(Path(argv[2]).read_text(encoding="utf-8"))
    if design == header:
        print(f"{len(header)} tokens, no difference")
        return 0
    at = next(
        (
            n
            for n, pair in enumerate(zip(design, header, strict=False))
            if len(set(pair)) > 1
        ),
        min(len(design), len(header)),
    )
    print(f"{argv[2]} differs from {argv[1]}:")
    print("  design: ", " ".join(design[max(at - 6, 0) : at + 6]))
    print("  header: ", " ".join(header[max(at - 6, 0) : at + 6]))
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
