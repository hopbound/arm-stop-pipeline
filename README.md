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

```bash
docker build -t arm-stop-pipeline:jazzy docker/
./docker/run.sh                      # interactive shell, this repository at /ws, your uid
# inside the container:
cd /ws/ros2_ws
source /opt/ros/jazzy/setup.bash
colcon build
source install/setup.bash
ros2 run tracetools status          # expect: Tracing enabled
lttng-sessiond --daemonize
ros2 launch arm_stop_chain chain_trace.launch.py base_path:=/ws/results/traces
```

Launch arguments: `session`, `base_path` (where the trace directory is written),
`camera_period_ms`, `decision_period_ms`. The trace is CTF, readable with babeltrace2.

The middleware is `rmw_fastrtps_cpp` (set in the image). Kernel events are not recorded: the
container cannot load LTTng's kernel modules.

## Licence

Apache-2.0 (see `LICENSE`).
