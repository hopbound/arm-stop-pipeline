<!--
SPDX-License-Identifier: Apache-2.0
Copyright 2026 Lei Zhou
-->

# arm_stop_core

The safety core: Zephyr firmware that watches a heartbeat from the main computer, asks it to stop
the arm when the heartbeat is late, and removes power when the stop is not confirmed in time. It
runs on QEMU (`mps2/an521/cpu0`); no part of it has run on hardware, and nothing timed on it
is a result.

It is a demonstration of a design, not a certified safety function.

## Ports

| UART | Use | Lines |
|---|---|---|
| 0 | event log, out | `<seq> <cycles> <event> <value> [<value>]` |
| 1 | clock exchange | `P <n>` is answered `Q <n> <boot id> <cycles>` |
| 2 | micro-ROS, to the Agent on the main computer | XRCE-DDS frames |
| 3 | power allowed, out | `EN <boot id>` while power is allowed; `CUT <stop id>` once at a cut |
| 4 | operator | `R <n>` clears a stop, and is answered `A <n> <boot id> <state at the request>` |

A line on UART 1 or 4 that is not exactly a request gets no answer. Clearing a stop is possible on
UART 4 only: the main computer, which the core watches, has no way to do it.

Events: `BOOT` (boot id, cycles per second), `HB_RX` (counter), `WD_FIRE` (last counter),
`STOP_TX`, `ACK_RX`, `CUT_TX` (stop id), `REARM` (the operator's number), `OVR` (every 200 periods
of the watchdog thread: its largest lateness in cycles, and how many wake-ups were late by more than
half a period), `LOST` (lines lost since the
last one; their sequence numbers are skipped).

A stop id is `(boot id << 32) + n`. The boot id is kept through a reset, and starts at 1 again after
a power cycle.

## ROS 2 interfaces

Node `arm_stop_core`; every topic is `std_msgs/msg/UInt64`, reliable, volatile, keep last 1.

| Direction | Topic | Value |
|---|---|---|
| subscribes | `/safety/zone_clear` | heartbeat counter |
| publishes | `/safety/stop` | stop id |
| subscribes | `/safety/stop_ack` | stop id |

## Transitions

Every decision is in `src/stop_logic.c`, one pure state machine. `age` is the time since the last
heartbeat, `since` the time since `STOP_TX`; EN is the "power allowed" line on UART 3.
`tests/stop_logic` has one test per row, `row_<#>`, and `make check` fails when a row has no test
or a test no row.

| # | State | Input | Guard | Next | Outputs |
|---|---|---|---|---|---|
| 1 | WAITING | tick | — | WAITING | none; EN off |
| 2 | WAITING | heartbeat k | — | ARMED | `HB_RX k`; EN on |
| 3 | WAITING | ack, session lost | — | WAITING | none |
| 4 | ARMED | heartbeat k | — | ARMED | `HB_RX k` |
| 5 | ARMED | tick | age ≤ hb_timeout | ARMED | none |
| 6 | ARMED | tick | age > hb_timeout | STOPPING | `WD_FIRE k_last`, `STOP_TX s` (new id) |
| 7 | ARMED | session lost | — | STOPPING | as row 6 |
| 8 | ARMED | ack | — | ARMED | none (no stop pending) |
| 9 | STOPPING | ack s | id = s | STOPPED | `ACK_RX s`; EN stays on (servos hold the arm) |
| 10 | STOPPING | ack x | id ≠ s | STOPPING | none |
| 11 | STOPPING | tick | since > cut_timeout | CUT | `CUT_TX s`; EN off |
| 12 | STOPPING | heartbeat k | — | STOPPING | `HB_RX k` (logged, not acted on) |
| 13 | STOPPED or CUT | heartbeat k | — | unchanged | `HB_RX k` (logged, not acted on) |
| 14 | STOPPED or CUT | ack, session lost, tick | — | unchanged | none |
| 15 | STOPPED or CUT | rearm (operator port only) | — | WAITING | `REARM`; EN off until the next first heartbeat (row 2) |
| 16 | WAITING, ARMED or STOPPING | rearm | — | unchanged | none |

`hb_timeout` is `CONFIG_CORE_HB_TIMEOUT_MS` (60 ms) and `cut_timeout` is
`CONFIG_CORE_CUT_TIMEOUT_MS` (500 ms). After a failed stop the arm can move for `cut_timeout`
before power is removed.

If the watchdog thread itself hangs, it no longer feeds the hardware watchdog: the core resets, and
power stays off until a heartbeat arrives after the reset.

## Header

`src/stop_logic.h` declares exactly this (`make check` compares them; comments and layout aside):

```c
#include <stdbool.h>
#include <stdint.h>

typedef enum { SL_WAITING, SL_ARMED, SL_STOPPING, SL_STOPPED, SL_CUT } sl_state_t;

typedef enum { SL_IN_TICK, SL_IN_HEARTBEAT, SL_IN_ACK, SL_IN_SESSION_LOST, SL_IN_REARM } sl_input_kind_t;

typedef struct {
	uint64_t hb_timeout_cycles;
	uint64_t cut_timeout_cycles;
} sl_cfg_t;

typedef struct {
	sl_input_kind_t kind;
	uint64_t value;
	uint64_t t;
} sl_input_t;

typedef struct {
	bool en;
	bool hb_rx, wd_fire, stop_tx, ack_rx, cut_tx, rearm;
	uint64_t value;
} sl_output_t;

typedef struct {
	sl_state_t state;
	uint32_t boot;
	uint32_t stop_n;
	uint64_t last_hb_counter;
	uint64_t last_hb_t;
	uint64_t stop_id;
	uint64_t stop_t;
} sl_ctx_t;

void sl_init(sl_ctx_t *ctx, uint32_t boot);
sl_output_t sl_step(sl_ctx_t *ctx, const sl_cfg_t *cfg, const sl_input_t *in);
```

## Threads

| Thread | Runs | Writes |
|---|---|---|
| T1 watchdog, highest priority | every 5 ms | the state machine, UART 3, the hardware watchdog |
| T2 micro-ROS | on UART 2 traffic | the micro-ROS session; the heartbeat, ack and session records |
| T3 line ports | on a line from UART 1 or 4 | the answers; the rearm record |
| T4 log, lowest priority | on a new event | UART 0 |

What threads share (the records and the log's ring) is behind a spinlock. Every object with static
storage is in `allowlist.txt` with its owner.

## Build and test

From the repository's root: `make core-build` (the firmware and two test builds), `make core-unit`
(the transition tests on the host), `make core-test` (the core on QEMU with the ROS 2 nodes and the
arm on mock hardware; after `make build` and `make core-build`). `west.yml` pins every source;
`patches/` holds the one change to the micro-ROS module: its serial port comes from a devicetree
alias.
