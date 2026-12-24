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

| `arm_stop_core` (Zephyr firmware) | safety | C (C11; Zephyr's C library and kernel) | `make check` |
| `arm_stop_safety` (ROS 2 nodes, launch file) | performance | C++17, Python (launch file, tests) | `make check` |

## Rules

- Every source file carries an SPDX licence header (`Apache-2.0`).
- C++17, `-Wall -Wextra -Werror` on every target.
- C in `arm_stop_core/src/`: `-Wall -Wextra -Wshadow -Wundef -Wconversion -Wsign-conversion
  -Wdouble-promotion -Wformat=2 -Wstrict-prototypes -Wmissing-prototypes -Werror`; every decision in
  one pure function without kernel calls; no recursion; no heap calls of its own (the micro-ROS
  library allocates when it creates a session).
- An object with static storage that is not `const` needs an `allowlist.txt` line
  (`<symbol> <file> <reason>`, file relative to the repository root).
- A suppression (`NOLINT`, `noqa`, `shellcheck disable`) cites a `DEVIATIONS.md` ID on the same
  line. Every ID in `DEVIATIONS.md` is cited by at least one suppression.
- No placeholder markers (to-do or fix-me notes) in source files.
- Nothing is built inside the repository; build output, the container's home and traces live in
  `ARM_STOP_WS` (see `README.md`).
- `make format` applies the formatters; `make check` never changes a file.

## Checks

`make check` runs every check below, over the files git would commit (tracked, and untracked but
not ignored). Those whose name starts with `core-` run in the firmware's container, the others in the
ROS 2 container, both at the same time. Each container builds first. It prints one line per check: `PASS`, `FAIL`
(with the tool's output above it) or `NOT RUN <tool>` when a tool is missing. Any `FAIL` or
`NOT RUN` makes it exit non-zero. Every check is tier B: it blocks a commit through the
pre-commit hook (`git config core.hooksPath .githooks`) and runs in CI
(`.github/workflows/check.yml`) on every push and pull request.

| Check | Tool | Threshold | Negative control (fails the check) |
|---|---|---|---|
| `format` | `clang-format --dry-run -Werror` (C++, `.clang-format`: ROS 2 style; C, `arm_stop_core/.clang-format`: kernel style); `ruff format --check` (Python, ruff defaults) | no difference | a misindented line |
| `warnings` | `colcon build` with `-Wall -Wextra -Werror` (each package's `CMakeLists.txt`) | no warning | `uint8_t c{i};` with `int i` (narrowing) |
| `static-analysis` | `clang-tidy -p <build>` (`.clang-tidy`: `bugprone-*`, `cert-*`, `clang-analyzer-*`, `cppcoreguidelines-*`, `misc-no-recursion`, warnings as errors; static storage excluded, next row); `cppcheck --enable=warning,style,performance --error-exitcode=1` (C++, and the C of `arm_stop_core/src/`) | no finding | `int *q = nullptr; return *q;`; a function that calls itself |
| `static-storage` | `clang-tidy` with only `cppcoreguidelines-avoid-non-const-global-variables`, its output filtered by `tools/check/allowlist.py` | every finding has an `allowlist.txt` line; every line matches a finding | a file-scope `static int` not allowlisted; an allowlist line that matches nothing |
| `forbidden-calls` | clang-tidy `cert-*` (above) and a grep for `strcpy`, `sprintf`, `system(`, `popen(` in C++ files | no match | a `strcpy` call |
| `python` | `ruff check --select E,F,W,B,S,UP,PL` | no finding | a `%`-format with fewer arguments than placeholders (F507) |
| `shell` | `shellcheck -S style` on `*.sh` and `.githooks/*` | no finding | unquoted `$var` in `rm` |
| `suppressions` | `tools/check/suppressions.py` | every suppression cites a ledger ID; every ledger ID is cited; no placeholder marker | a `// NOLINT` with no ID; a ledger ID cited by no code; `return 0;` with a to-do note |
| `secrets` | `detect-secrets-hook` (detect-secrets) | no finding | a dummy key |
| `core-warnings` | the firmware's build with the flags above, on `arm_stop_core/src/` only | no warning | an implicit `int` to `uint8_t` |
| `core-hardening` | the firmware's configuration | stack canaries and the MPU stack guard on | `CONFIG_HW_STACK_PROTECTION=n` |
| `core-static-analysis` | `clang-tidy` on `arm_stop_core/src/` (`arm_stop_core/.clang-tidy`: `bugprone-*`, `cert-*`, `clang-analyzer-*`, `misc-no-recursion`) with the firmware's compile database | no finding | a null dereference; a function that calls itself |
| `core-static-storage` | `readelf` on the component's object files, `tools/check/core_storage.py` | every writable object has an `allowlist.txt` line that names its owner; every line matches an object | a file-scope `static int` not allowlisted; a stale line |
| `core-forbidden-calls` | `nm -u` on the component's object files | no `strcpy`, `sprintf`, `malloc`, `free`, `k_malloc`, `k_free` | a `k_malloc` call |
| `core-unit` | the transition tests on `native_sim`, with UBSan | every test passes | a signed overflow; row 4's transition removed |
| `core-fuzz` | libFuzzer with ASan and UBSan on the parser of both line ports, for a fixed time | no finding | an off-by-one on the length |
| `core-design` | `tools/check/transitions.py` and `header.py` | the tests are the rows of the table in `arm_stop_core/README.md`; `stop_logic.h` is its code block | a test removed; `sl_step` renamed |
| checker present | `make check` itself | every tool found | a renamed tool binary (`NOT RUN <tool>`) |

Tool versions: the image's (`docker/Dockerfile`): clang-format, clang-tidy, cppcheck and
shellcheck from the Ubuntu 24.04 archive; ruff and detect-secrets pinned with hashes in
`docker/checkers-requirements.txt`, installed in `/opt/checkers`.

The firmware's tools are its image's (`docker/core/Dockerfile`): the Zephyr SDK's compiler and binary
tools, clang 16 with libFuzzer.

`make core-test` is not part of `make check`. Its `interfaces` test holds the safety path's ROS 2
endpoints to a list; its negative control is a topic renamed in the launch file.

Not adopted: position-independent code and RELRO for the firmware (bare metal; the stack checks of
`core-hardening` take their place).

## Ledgers

- `DEVIATIONS.md`: one row per suppression reason (`DEV-<nnn>`).
- `allowlist.txt`: one line per non-const object with static storage.
