/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * Every decision of the safety core, as one pure state machine: no kernel calls, no storage of
 * its own, time only as an input. The transition numbers in stop_logic.c are those of the
 * table in arm_stop_core/README.md.
 */
#ifndef ARM_STOP_CORE_STOP_LOGIC_H_
#define ARM_STOP_CORE_STOP_LOGIC_H_

#include <stdbool.h>
#include <stdint.h>

typedef enum { SL_WAITING, SL_ARMED, SL_STOPPING, SL_STOPPED, SL_CUT } sl_state_t;

typedef enum {
	SL_IN_TICK,
	SL_IN_HEARTBEAT,
	SL_IN_ACK,
	SL_IN_SESSION_LOST,
	SL_IN_REARM
} sl_input_kind_t;

typedef struct {
	uint64_t hb_timeout_cycles;
	uint64_t cut_timeout_cycles;
} sl_cfg_t;

typedef struct {
	sl_input_kind_t kind;
	uint64_t value; /* heartbeat counter or ack stop id; 0 otherwise */
	uint64_t t;     /* core cycles */
} sl_input_t;

/* A step that both fires the watchdog and requests a stop carries the stop id; the last
 * heartbeat counter is in the context.
 */
typedef struct {
	bool en; /* keep-alive allowed */
	bool hb_rx, wd_fire, stop_tx, ack_rx, cut_tx, rearm;
	uint64_t value; /* counter or stop id of the event */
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

#endif /* ARM_STOP_CORE_STOP_LOGIC_H_ */
