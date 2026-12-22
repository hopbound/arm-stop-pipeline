<!--
SPDX-License-Identifier: Apache-2.0
Copyright 2026 Lei Zhou
-->

# arm-stop-pipeline

A small ROS 2 (Jazzy) pipeline that stands in for a robot arm's stop path, traced with
[ros2_tracing](https://github.com/ros2/ros2_tracing) (LTTng userspace events).

```
 camera_node              detector_node              decision_node
 wall timer period_ms     sub /frames                sub /detections -> cache latest
 busy work_us  --/frames--> busy work_us --/detections--> wall timer period_ms: if new -> busy work_us
                                                          --/cmd-->
```

Each node runs in its own process with a single-threaded executor; QoS depth 1. The stop
decision's subscription only caches the latest detection; its timer consumes it later (sampling).

## Build and run

Everything runs in a container (ROS 2 Jazzy on Ubuntu 24.04), as your own uid, through `make`:

```bash
make image                           # docker build of docker/Dockerfile
make build                           # colcon build, outside this repository
make run DURATION=10                 # the traced chain for 10 s (DURATION=0: until Ctrl-C)
make check                           # every check of docs/CODING_STANDARD.md
make format                          # apply clang-format and ruff format
make shell                           # interactive shell in the container
```

This repository is a set of ROS packages, not a colcon workspace. The container mounts it
read-only at `/ws/src/arm-stop-pipeline` (`make format` alone mounts it read-write). The
workspace (`build/`, `install/`, `log/`) and the container's home live outside it, in
`ARM_STOP_WS` (default `~/.cache/arm-stop-pipeline/ws`), mounted at `/ws`. Nothing is built
inside the repository.

`make build` also imports the pinned source dependencies of `deps.repos` into the workspace's
`src/`: the SO-101 arm's description from
[ros2_so_arm](https://github.com/ros-physical-ai/ros2_so_arm).

`make run` checks `ros2 run tracetools status` (expect: Tracing enabled), starts an LTTng
session daemon and launches `arm_stop_chain chain_trace.launch.py`. Its variables:
`CAMERA_PERIOD_MS` and `DECISION_PERIOD_MS` (launch arguments `camera_period_ms`,
`decision_period_ms`), `SESSION` (trace session name) and `TRACE_DIR` (default
`$ARM_STOP_WS/traces`; the trace directory is `TRACE_DIR/SESSION`). The trace is CTF,
readable with babeltrace2.

`make check` runs the checks of [docs/CODING_STANDARD.md](docs/CODING_STANDARD.md); enable
the pre-commit hook that runs it with `git config core.hooksPath .githooks`.

The middleware is `rmw_fastrtps_cpp` (set in the image). Kernel events are not recorded: the
container cannot load LTTng's kernel modules.

## Licence

Apache-2.0 (see `LICENSE`).
