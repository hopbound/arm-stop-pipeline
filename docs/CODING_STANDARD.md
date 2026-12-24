<!--
SPDX-License-Identifier: Apache-2.0
Copyright 2026 Lei Zhou
-->

# Coding standard

## Profile

| Component | Driver | Languages | Check target |
|---|---|---|---|
| `arm_stop_chain` (ROS 2 nodes, launch files) | performance | C++17, Python (launch files, `tools/`) | `make check` |
| `arm_stop_arm` (ROS 2 nodes, robot description, launch files) | performance | C++17, Python (launch files, tests) | `make check` |

The stop path becomes a safety-driven component when it moves to a microcontroller; it then gets
its own top-level folder and its own profile line.

## Rules

- Every source file carries an SPDX licence header (`Apache-2.0`).
- C++17, `-Wall -Wextra -Werror` on every target.
- An object with static storage that is not `const` needs an `allowlist.txt` line
  (`<symbol> <file> <reason>`, file relative to the repository root).
- A suppression (`NOLINT`, `noqa`, `shellcheck disable`) cites a `DEVIATIONS.md` ID on the same
  line. Every ID in `DEVIATIONS.md` is cited by at least one suppression.
- No placeholder markers (to-do or fix-me notes) in source files.
- Nothing is built inside the repository; build output, the container's home and traces live in
  `ARM_STOP_WS` (see `README.md`).
- `make format` applies the formatters; `make check` never changes a file.

## Checks

`make check` runs every check below in the container, in this order, over the files git would
commit (tracked, and untracked but not ignored). It prints one line per check: `PASS`, `FAIL`
(with the tool's output above it) or `NOT RUN <tool>` when a tool is missing. Any `FAIL` or
`NOT RUN` makes it exit non-zero. Every check is tier B: it blocks a commit through the
pre-commit hook (`git config core.hooksPath .githooks`) and runs in CI
(`.github/workflows/check.yml`) on every push and pull request.

| Check | Tool | Threshold | Negative control (fails the check) |
|---|---|---|---|
| `format` | `clang-format --dry-run -Werror` (C++, `.clang-format`: ROS 2 style); `ruff format --check` (Python, ruff defaults) | no difference | a misindented line |
| `warnings` | `colcon build` with `-Wall -Wextra -Werror` (each package's `CMakeLists.txt`) | no warning | `uint8_t c{i};` with `int i` (narrowing) |
| `static-analysis` | `clang-tidy -p <build>` (`.clang-tidy`: `bugprone-*`, `cert-*`, `clang-analyzer-*`, `cppcoreguidelines-*`, `misc-no-recursion`, warnings as errors; static storage excluded, next row); `cppcheck --enable=warning,style,performance --error-exitcode=1` | no finding | `int *q = nullptr; return *q;`; a function that calls itself |
| `static-storage` | `clang-tidy` with only `cppcoreguidelines-avoid-non-const-global-variables`, its output filtered by `tools/check/allowlist.py` | every finding has an `allowlist.txt` line; every line matches a finding | a file-scope `static int` not allowlisted; an allowlist line that matches nothing |
| `forbidden-calls` | clang-tidy `cert-*` (above) and a grep for `strcpy`, `sprintf`, `system(`, `popen(` in C++ files | no match | a `strcpy` call |
| `python` | `ruff check --select E,F,W,B,S,UP,PL` | no finding | a `%`-format with fewer arguments than placeholders (F507) |
| `shell` | `shellcheck -S style` on `*.sh` and `.githooks/*` | no finding | unquoted `$var` in `rm` |
| `suppressions` | `tools/check/suppressions.py` | every suppression cites a ledger ID; every ledger ID is cited; no placeholder marker | a `// NOLINT` with no ID; a ledger ID cited by no code; `return 0;` with a to-do note |
| `secrets` | `detect-secrets-hook` (detect-secrets) | no finding | a dummy key |
| checker present | `make check` itself | every tool found | a renamed tool binary (`NOT RUN <tool>`) |

Tool versions: the image's (`docker/Dockerfile`): clang-format, clang-tidy, cppcheck and
shellcheck from the Ubuntu 24.04 archive; ruff and detect-secrets pinned with hashes in
`docker/checkers-requirements.txt`, installed in `/opt/checkers`.

Not adopted: sanitizers and fuzzing (no component parses external input yet).

## Ledgers

- `DEVIATIONS.md`: one row per suppression reason (`DEV-<nnn>`), empty at start.
- `allowlist.txt`: one line per non-const object with static storage, empty at start.
