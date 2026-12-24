/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * One test per row of the transition table (arm_stop_core/README.md), named row_<n>, through
 * sl_step() with a fake clock. tools/check/transitions.py holds the names to the table.
 */
#include <zephyr/ztest.h>

#include "stop_logic.h"

#define HB_TIMEOUT  60U
#define CUT_TIMEOUT 200U
#define BOOT        7U
#define T0          1000U

static const sl_cfg_t cfg = {.hb_timeout_cycles = HB_TIMEOUT, .cut_timeout_cycles = CUT_TIMEOUT};

static sl_output_t step(sl_ctx_t *ctx, sl_input_kind_t kind, uint64_t value, uint64_t t)
{
	const sl_input_t in = {.kind = kind, .value = value, .t = t};

	return sl_step(ctx, &cfg, &in);
}

/* The events of an output, one bit each, so that a test names every event it expects. */
enum { NONE = 0, HB_RX = 1, WD_FIRE = 2, STOP_TX = 4, ACK_RX = 8, CUT_TX = 16, REARM = 32 };

static int events(sl_output_t out)
{
	return (out.hb_rx ? HB_RX : 0) | (out.wd_fire ? WD_FIRE : 0) | (out.stop_tx ? STOP_TX : 0) |
	       (out.ack_rx ? ACK_RX : 0) | (out.cut_tx ? CUT_TX : 0) | (out.rearm ? REARM : 0);
}

#define EXPECT(out, want_events, want_en)                                                          \
	do {                                                                                       \
		const sl_output_t o = (out);                                                       \
		zassert_equal(events(o), (want_events), "events %d", events(o));                   \
		zassert_equal(o.en, (want_en), "en %d", o.en);                                     \
	} while (0)

static sl_ctx_t waiting(void)
{
	sl_ctx_t ctx;

	sl_init(&ctx, BOOT);
	return ctx;
}

/* Heartbeat 5 at T0. */
static sl_ctx_t armed(void)
{
	sl_ctx_t ctx = waiting();

	(void)step(&ctx, SL_IN_HEARTBEAT, 5, T0);
	zassert_equal(ctx.state, SL_ARMED);
	return ctx;
}

/* Stop requested at T0 + HB_TIMEOUT + 1. */
#define T_STOP (T0 + HB_TIMEOUT + 1U)
static sl_ctx_t stopping(void)
{
	sl_ctx_t ctx = armed();

	(void)step(&ctx, SL_IN_TICK, 0, T_STOP);
	zassert_equal(ctx.state, SL_STOPPING);
	return ctx;
}

static sl_ctx_t stopped(void)
{
	sl_ctx_t ctx = stopping();

	(void)step(&ctx, SL_IN_ACK, ctx.stop_id, T_STOP + 1U);
	zassert_equal(ctx.state, SL_STOPPED);
	return ctx;
}

static sl_ctx_t cut(void)
{
	sl_ctx_t ctx = stopping();

	(void)step(&ctx, SL_IN_TICK, 0, T_STOP + CUT_TIMEOUT + 1U);
	zassert_equal(ctx.state, SL_CUT);
	return ctx;
}

ZTEST(stop_logic, row_1)
{
	sl_ctx_t ctx = waiting();

	EXPECT(step(&ctx, SL_IN_TICK, 0, T0), NONE, false);
	EXPECT(step(&ctx, SL_IN_TICK, 0, UINT64_MAX), NONE, false);
	zassert_equal(ctx.state, SL_WAITING);
}

ZTEST(stop_logic, row_2)
{
	sl_ctx_t ctx = waiting();
	const sl_output_t out = step(&ctx, SL_IN_HEARTBEAT, 42, T0);

	EXPECT(out, HB_RX, true);
	zassert_equal(out.value, 42);
	zassert_equal(ctx.state, SL_ARMED);
}

ZTEST(stop_logic, row_3)
{
	sl_ctx_t ctx = waiting();

	EXPECT(step(&ctx, SL_IN_ACK, 1, T0), NONE, false);
	EXPECT(step(&ctx, SL_IN_ACK, 0, T0), NONE, false);
	EXPECT(step(&ctx, SL_IN_SESSION_LOST, 0, T0), NONE, false);
	zassert_equal(ctx.state, SL_WAITING);
}

ZTEST(stop_logic, row_4)
{
	sl_ctx_t ctx = armed();
	const sl_output_t out = step(&ctx, SL_IN_HEARTBEAT, 6, T0 + HB_TIMEOUT);

	EXPECT(out, HB_RX, true);
	zassert_equal(out.value, 6);
	zassert_equal(ctx.state, SL_ARMED);
	/* It restarts the age: a tick that the first heartbeat alone would have failed. */
	EXPECT(step(&ctx, SL_IN_TICK, 0, T0 + (2U * HB_TIMEOUT)), NONE, true);
	zassert_equal(ctx.state, SL_ARMED);
}

ZTEST(stop_logic, row_5)
{
	sl_ctx_t ctx = armed();

	EXPECT(step(&ctx, SL_IN_TICK, 0, T0 + 1U), NONE, true);
	EXPECT(step(&ctx, SL_IN_TICK, 0, T0 + HB_TIMEOUT), NONE, true);
	/* A tick stamped before the heartbeat is not a huge age. */
	EXPECT(step(&ctx, SL_IN_TICK, 0, T0 - 1U), NONE, true);
	zassert_equal(ctx.state, SL_ARMED);
}

ZTEST(stop_logic, row_6)
{
	sl_ctx_t ctx = armed();
	const sl_output_t out = step(&ctx, SL_IN_TICK, 0, T0 + HB_TIMEOUT + 1U);

	EXPECT(out, WD_FIRE | STOP_TX, true);
	zassert_equal(out.value, ((uint64_t)BOOT << 32) + 1U);
	zassert_equal(ctx.stop_id, out.value);
	zassert_equal(ctx.last_hb_counter, 5);
	zassert_equal(ctx.state, SL_STOPPING);
}

ZTEST(stop_logic, row_7)
{
	sl_ctx_t ctx = armed();
	const sl_output_t out = step(&ctx, SL_IN_SESSION_LOST, 0, T0 + 1U);

	EXPECT(out, WD_FIRE | STOP_TX, true);
	zassert_equal(out.value, ((uint64_t)BOOT << 32) + 1U);
	zassert_equal(ctx.state, SL_STOPPING);
}

ZTEST(stop_logic, row_8)
{
	sl_ctx_t ctx = armed();

	EXPECT(step(&ctx, SL_IN_ACK, 0, T0 + 1U), NONE, true);
	EXPECT(step(&ctx, SL_IN_ACK, ((uint64_t)BOOT << 32) + 1U, T0 + 1U), NONE, true);
	zassert_equal(ctx.state, SL_ARMED);
}

ZTEST(stop_logic, row_9)
{
	sl_ctx_t ctx = stopping();
	const sl_output_t out = step(&ctx, SL_IN_ACK, ctx.stop_id, T_STOP + 1U);

	EXPECT(out, ACK_RX, true);
	zassert_equal(out.value, ctx.stop_id);
	zassert_equal(ctx.state, SL_STOPPED);
}

ZTEST(stop_logic, row_10)
{
	sl_ctx_t ctx = stopping();

	EXPECT(step(&ctx, SL_IN_ACK, ctx.stop_id + 1U, T_STOP + 1U), NONE, true);
	EXPECT(step(&ctx, SL_IN_ACK, ctx.stop_id - 1U, T_STOP + 1U), NONE, true);
	EXPECT(step(&ctx, SL_IN_ACK, 1, T_STOP + 1U), NONE, true); /* the number, not the boot */
	zassert_equal(ctx.state, SL_STOPPING);
}

ZTEST(stop_logic, row_11)
{
	sl_ctx_t ctx = stopping();

	EXPECT(step(&ctx, SL_IN_TICK, 0, T_STOP + CUT_TIMEOUT), NONE, true);
	zassert_equal(ctx.state, SL_STOPPING);

	const sl_output_t out = step(&ctx, SL_IN_TICK, 0, T_STOP + CUT_TIMEOUT + 1U);

	EXPECT(out, CUT_TX, false);
	zassert_equal(out.value, ctx.stop_id);
	zassert_equal(ctx.state, SL_CUT);
}

ZTEST(stop_logic, row_12)
{
	sl_ctx_t ctx = stopping();
	const sl_output_t out = step(&ctx, SL_IN_HEARTBEAT, 9, T_STOP + 1U);

	EXPECT(out, HB_RX, true);
	zassert_equal(out.value, 9);
	zassert_equal(ctx.state, SL_STOPPING);
	/* It does not delay the cut. */
	EXPECT(step(&ctx, SL_IN_TICK, 0, T_STOP + CUT_TIMEOUT + 1U), CUT_TX, false);
}

ZTEST(stop_logic, row_13)
{
	sl_ctx_t ctx = stopped();

	EXPECT(step(&ctx, SL_IN_HEARTBEAT, 9, T_STOP + 2U), HB_RX, true);
	zassert_equal(ctx.state, SL_STOPPED);
	ctx = cut();
	EXPECT(step(&ctx, SL_IN_HEARTBEAT, 9, T_STOP + 1000U), HB_RX, false);
	zassert_equal(ctx.state, SL_CUT);
}

ZTEST(stop_logic, row_14)
{
	static const sl_input_kind_t kinds[] = {SL_IN_TICK, SL_IN_ACK, SL_IN_SESSION_LOST};

	ARRAY_FOR_EACH(kinds, i)
	{
		sl_ctx_t ctx = stopped();

		EXPECT(step(&ctx, kinds[i], ctx.stop_id, UINT64_MAX), NONE, true);
		zassert_equal(ctx.state, SL_STOPPED);
		ctx = cut();
		EXPECT(step(&ctx, kinds[i], ctx.stop_id, UINT64_MAX), NONE, false);
		zassert_equal(ctx.state, SL_CUT);
	}
}

ZTEST(stop_logic, row_15)
{
	sl_ctx_t from[] = {stopped(), cut()};

	ARRAY_FOR_EACH(from, i)
	{
		sl_ctx_t ctx = from[i];
		const uint64_t first = ctx.stop_id;

		EXPECT(step(&ctx, SL_IN_REARM, 0, 5000), REARM, false);
		zassert_equal(ctx.state, SL_WAITING);
		EXPECT(step(&ctx, SL_IN_TICK, 0, 5001), NONE, false);
		EXPECT(step(&ctx, SL_IN_HEARTBEAT, 10, 5002), HB_RX, true);
		/* The next stop has the next id. */
		EXPECT(step(&ctx, SL_IN_TICK, 0, 5003U + HB_TIMEOUT), WD_FIRE | STOP_TX, true);
		zassert_equal(ctx.stop_id, first + 1U);
	}
}

ZTEST(stop_logic, row_16)
{
	sl_ctx_t from[] = {waiting(), armed(), stopping()};

	ARRAY_FOR_EACH(from, i)
	{
		sl_ctx_t ctx = from[i];

		EXPECT(step(&ctx, SL_IN_REARM, 0, T_STOP), NONE, from[i].state != SL_WAITING);
		zassert_mem_equal(&ctx, &from[i], sizeof(ctx));
	}
}

ZTEST_SUITE(stop_logic, NULL, NULL, NULL, NULL, NULL);
