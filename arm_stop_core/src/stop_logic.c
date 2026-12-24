/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "stop_logic.h"

#define STOP_ID_BOOT_SHIFT 32U

/* Time since `then`; 0 when `then` is not in the past. */
static uint64_t elapsed(uint64_t now, uint64_t then)
{
	return (now > then) ? (now - then) : 0U;
}

/* Power is allowed from the first heartbeat until a cut or a rearm. */
static bool power_allowed(sl_state_t state)
{
	return (state == SL_ARMED) || (state == SL_STOPPING) || (state == SL_STOPPED);
}

static void record_heartbeat(sl_ctx_t *ctx, const sl_input_t *in, sl_output_t *out)
{
	ctx->last_hb_counter = in->value;
	ctx->last_hb_t = in->t;
	out->hb_rx = true;
	out->value = in->value;
}

static void begin_stop(sl_ctx_t *ctx, uint64_t t, sl_output_t *out)
{
	ctx->stop_n++;
	ctx->stop_id = ((uint64_t)ctx->boot << STOP_ID_BOOT_SHIFT) | ctx->stop_n;
	ctx->stop_t = t;
	ctx->state = SL_STOPPING;
	out->wd_fire = true;
	out->stop_tx = true;
	out->value = ctx->stop_id;
}

/* Rows 1 to 3, 16. */
static void step_waiting(sl_ctx_t *ctx, const sl_input_t *in, sl_output_t *out)
{
	if (in->kind == SL_IN_HEARTBEAT) {
		record_heartbeat(ctx, in, out);
		ctx->state = SL_ARMED;
	}
}

/* Rows 4 to 8, 16. */
static void step_armed(sl_ctx_t *ctx, const sl_cfg_t *cfg, const sl_input_t *in, sl_output_t *out)
{
	const bool late = (in->kind == SL_IN_TICK) &&
			  (elapsed(in->t, ctx->last_hb_t) > cfg->hb_timeout_cycles);

	if (in->kind == SL_IN_HEARTBEAT) {
		record_heartbeat(ctx, in, out);
	} else if (late || (in->kind == SL_IN_SESSION_LOST)) {
		begin_stop(ctx, in->t, out);
	} else {
		/* Rows 5, 8 and 16: nothing. */
	}
}

/* Rows 9 to 12, 16. */
static void step_stopping(sl_ctx_t *ctx, const sl_cfg_t *cfg, const sl_input_t *in,
			  sl_output_t *out)
{
	if ((in->kind == SL_IN_ACK) && (in->value == ctx->stop_id)) {
		ctx->state = SL_STOPPED;
		out->ack_rx = true;
		out->value = ctx->stop_id;
	} else if ((in->kind == SL_IN_TICK) &&
		   (elapsed(in->t, ctx->stop_t) > cfg->cut_timeout_cycles)) {
		ctx->state = SL_CUT;
		out->cut_tx = true;
		out->value = ctx->stop_id;
	} else if (in->kind == SL_IN_HEARTBEAT) {
		record_heartbeat(ctx, in, out);
	} else {
		/* Rows 10 and 16: nothing. */
	}
}

/* Rows 13 to 15: STOPPED and CUT are latched; only the operator's rearm leaves them. */
static void step_latched(sl_ctx_t *ctx, const sl_input_t *in, sl_output_t *out)
{
	if (in->kind == SL_IN_HEARTBEAT) {
		record_heartbeat(ctx, in, out);
	} else if (in->kind == SL_IN_REARM) {
		ctx->state = SL_WAITING;
		out->rearm = true;
	} else {
		/* Row 14: nothing. */
	}
}

void sl_init(sl_ctx_t *ctx, uint32_t boot)
{
	*ctx = (sl_ctx_t){.state = SL_WAITING, .boot = boot};
}

sl_output_t sl_step(sl_ctx_t *ctx, const sl_cfg_t *cfg, const sl_input_t *in)
{
	sl_output_t out = {0};

	switch (ctx->state) {
	case SL_WAITING:
		step_waiting(ctx, in, &out);
		break;
	case SL_ARMED:
		step_armed(ctx, cfg, in, &out);
		break;
	case SL_STOPPING:
		step_stopping(ctx, cfg, in, &out);
		break;
	case SL_STOPPED:
	case SL_CUT:
		step_latched(ctx, in, &out);
		break;
	default:
		/* Not a state: treat it as a failed stop, power off until a rearm. */
		ctx->state = SL_CUT;
		out.cut_tx = true;
		out.value = ctx->stop_id;
		break;
	}
	out.en = power_allowed(ctx->state);
	return out;
}
