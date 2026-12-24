<!--
SPDX-License-Identifier: Apache-2.0
Copyright 2026 Lei Zhou
-->

# arm-stop-pipeline

A small ROS 2 (Jazzy) pipeline that stands in for a robot arm's stop path, traced with
[ros2_tracing](https://github.com/ros2/ros2_tracing) (LTTng userspace events), and a simulated
SO-101 arm behind ros2_control, watched by a safety core. The traced chain is not connected to the
other two yet.

- `arm_stop_chain`: the traced chain, camera to stop decision.
- `arm_stop_arm`: the arm, on mock hardware or in Gazebo.
- `arm_stop_core`: the safety core, Zephyr firmware on QEMU.
- `arm_stop_safety`: the main computer's side of the safety stop.

## The chain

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
make image                           # both images: docker/ and docker/core/
make build                           # colcon build, outside this repository
make run DURATION=10                 # the traced chain for 10 s (DURATION=0: until Ctrl-C)
make arm HARDWARE=gazebo SCRIPT=true # the simulated arm runs a scripted trajectory
make teleop HARDWARE=mock            # the simulated arm, moved with the keyboard
make arm-test                        # the arm's launch tests, mock and gazebo
make core-build                      # the safety core's firmware
make core-unit                       # the safety core's transition tests, on the host
make core-test                       # the safety core on QEMU with the simulated arm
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
[ros2_so_arm](https://github.com/ros-physical-ai/ros2_so_arm), and the
[micro-ROS Agent](https://github.com/micro-ROS/micro-ROS-Agent) with its messages. The firmware's
sources are pinned in `arm_stop_core/west.yml`; the first `make core-build` or `make check`
fetches them. The firmware's image is large: it is built on the Zephyr project's own.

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

## The simulated arm

The arm is `so_arm101_description` from ros2_so_arm, unmodified, with that package's own
controller file (ros2_controllers.yaml). `HARDWARE` selects what stands behind ros2_control:

- `mock` (default): `mock_components`, no physics.
- `gazebo`: a headless Gazebo server. The controllers stay in `controller_manager`, outside the
  simulator: the joint state topic hardware interface, `joint_command_relay` and `ros_gz_bridge`
  carry commands and states over topics.

Every node runs on wall time. `make arm` runs until Ctrl-C, or for `DURATION` seconds;
`SCRIPT=true` sends the waypoints of `arm_stop_arm/config/trajectory_script.yaml` to the joint
trajectory controller. `make teleop` uses the forward position controller: 1 to 5 select a
joint, + and - move it, q quits. `make arm-test` takes `TESTS`, a pattern of test names.

Two limits of the Gazebo mode: its joint servos follow their targets almost exactly, which says
nothing about how real servos follow; and a joint commanded past its lower position limit can
stay there until the simulation is restarted.

## The safety core

```
 main computer                                         safety core (QEMU)
 heartbeat_publisher --/safety/zone_clear--> Agent ==UART2==> late? -> stop
 stop_applier       <--/safety/stop--------- Agent <==UART2==          |
   deactivates the motion controllers,                                 |
   waits until the arm stands still                                    |
                    ---/safety/stop_ack----> Agent ==UART2==> confirmed: power stays on
                                                              not in time: power off (UART3)
 operator --------------------------------------------UART4==> clears a stop
```

`heartbeat_publisher` stands in for the monitor that says the arm's zone is clear. When its
heartbeat is late, the core publishes a stop; `stop_applier` deactivates the active motion
controller and acknowledges once every joint has stood still for ten joint states. Without that
acknowledgement in time the core stops allowing power. A stop stays until the operator clears it at
the core, and clearing it moves nothing: the operator then activates a controller. States, limits
and line formats are in [arm_stop_core/README.md](arm_stop_core/README.md).

`ros2 launch arm_stop_safety safety.launch.py device:=<serial device of the core's UART2>` starts
the main computer's side. Its processes use UDP on the loopback interface and not shared memory: with
shared memory, a node that joins can hold up a heartbeat longer than the core allows.

This shows a design in simulation. It is not a certified safety function, and nothing timed here is
a result.

## Licence

Apache-2.0 (see `LICENSE`).

## Provenance

Code and documentation in this repository were written with AI assistance and reviewed and committed by the
author.
