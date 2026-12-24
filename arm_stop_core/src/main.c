/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * The safety core: it watches the main computer's heartbeat, asks for a stop when the heartbeat
 * is late, and removes power when the stop is not confirmed in time. The decisions are in
 * stop_logic.c; the threads here only move data in and out of it.
 *
 *   T1 watchdog      5 ms, highest priority: the only caller of stop_logic
 *   T2 micro-ROS     heartbeat and ack in, stop out (ros.c)
 *   T3 line responder  clock port and operator port (clock.c)
 *   T4 log drain     event ring to UART0, lowest priority (log.c)
 */
#include <stdbool.h>
#include <stdint.h>

#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/linker/section_tags.h>

#include "clock.h"
#include "log.h"
#include "power.h"
#include "ros.h"
#include "shared.h"
#include "stop_logic.h"

#define T1_PERIOD_MS       5
#define KEEP_ALIVE_PERIODS (50 / T1_PERIOD_MS)
#define LATENESS_PERIODS   200U
#define LATENESS_BUDGET_US (T1_PERIOD_MS * 1000 / 2)
#define HW_WATCHDOG_MS     100U /* first miss raises an interrupt, the second one resets */
#define BOOT_RECORD_MAGIC  0x424F4F54U
#define T1_PRIORITY        0
#define T2_PRIORITY        2
#define T3_PRIORITY        1
#define T4_PRIORITY        10
#define SMALL_STACK        2048
#define ROS_STACK          16384

static const struct device *const hw_watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));

/* Kept over a reset (not over a power cycle), so that every boot has its own number. */
static __noinit struct {
	uint32_t magic;
	uint32_t boot_id;
	uint32_t check; /* boot_id inverted */
} boot_record;

static sl_ctx_t logic;

K_THREAD_STACK_DEFINE(t1_stack, SMALL_STACK);
K_THREAD_STACK_DEFINE(t2_stack, ROS_STACK);
K_THREAD_STACK_DEFINE(t3_stack, SMALL_STACK);
K_THREAD_STACK_DEFINE(t4_stack, SMALL_STACK);
static struct k_thread t1;
static struct k_thread t2;
static struct k_thread t3;
static struct k_thread t4;
K_TIMER_DEFINE(t1_timer, NULL, NULL);

static uint32_t next_boot_id(void)
{
	const bool kept = (boot_record.magic == BOOT_RECORD_MAGIC) &&
			  (boot_record.check == ~boot_record.boot_id);

	boot_record.boot_id = kept ? (boot_record.boot_id + 1U) : 1U;
	boot_record.check = ~boot_record.boot_id;
	boot_record.magic = BOOT_RECORD_MAGIC;
	return boot_record.boot_id;
}

/* The actions of one step. */
static void act(const sl_output_t *out, uint64_t t, uint64_t rearm_seq)
{
	if (out->hb_rx) {
		log_event(EV_HB_RX, t, out->value, 0);
	}
	if (out->wd_fire) {
		log_event(EV_WD_FIRE, t, logic.last_hb_counter, 0);
	}
	if (out->stop_tx) {
		log_event(EV_STOP_TX, t, out->value, 0);
		shared_post_stop(out->value);
	}
	if (out->ack_rx) {
		log_event(EV_ACK_RX, t, out->value, 0);
	}
	if (out->cut_tx) {
		power_cut(out->value);
		log_event(EV_CUT_TX, t, out->value, 0);
	}
	if (out->rearm) {
		log_event(EV_REARM, t, rearm_seq, 0);
	}
}

/* One input; true while power is allowed. */
static bool feed(const sl_cfg_t *cfg, sl_input_kind_t kind, const slot_t *slot)
{
	const bool has_value = (kind == SL_IN_HEARTBEAT) || (kind == SL_IN_ACK);
	const sl_input_t in = {
		.kind = kind,
		.value = has_value ? slot->value : 0U,
		.t = slot->t,
	};
	const sl_output_t out = sl_step(&logic, cfg, &in);

	act(&out, slot->t, slot->value);
	return out.en;
}

/* What arrived since the last period, then the tick. */
static bool run_logic(const sl_cfg_t *cfg)
{
	const inbox_t inbox = shared_take_inbox();

	if (inbox.heartbeat.fresh) {
		(void)feed(cfg, SL_IN_HEARTBEAT, &inbox.heartbeat);
	}
	if (inbox.ack.fresh) {
		(void)feed(cfg, SL_IN_ACK, &inbox.ack);
	}
	if (inbox.session_lost.fresh) {
		(void)feed(cfg, SL_IN_SESSION_LOST, &inbox.session_lost);
	}
	if (inbox.rearm.fresh) {
		(void)feed(cfg, SL_IN_REARM, &inbox.rearm);
	}

	const slot_t tick = {.t = k_cycle_get_64()};
	const bool en = feed(cfg, SL_IN_TICK, &tick);

	shared_set_state(logic.state);
	return en;
}

/* How late T1's wake-ups are; one OVR line every LATENESS_PERIODS. */
typedef struct {
	uint64_t due;
	uint64_t period;
	uint64_t budget;
	uint64_t max;
	uint32_t over;
	uint32_t periods;
} lateness_t;

/* `expiries` is above 1 when the thread slept through a period: that wake-up is late by the
 * oldest of them, and the next one is due after all of them.
 */
static void track_lateness(lateness_t *l, uint32_t expiries)
{
	const uint64_t now = k_cycle_get_64();
	const uint64_t late = (now > l->due) ? (now - l->due) : 0U;

	l->due += expiries * l->period;
	l->max = MAX(l->max, late);
	l->over += (late > l->budget) ? 1U : 0U;
	l->periods += expiries;
	if (l->periods >= LATENESS_PERIODS) {
		log_event(EV_OVR, now, l->max, l->over);
		l->max = 0;
		l->over = 0;
		l->periods = 0;
	}
}

#ifdef CONFIG_CORE_TEST_BLOCK_T1
/* Test build: T1 hangs once, in the first boot, when the arm has been powered for a second. */
static void test_block(bool en)
{
	static uint32_t powered_periods;

	powered_periods += en ? 1U : 0U;
	while ((powered_periods > LATENESS_PERIODS) && (logic.boot == 1U)) {
	}
}
#endif

#ifdef CONFIG_CORE_TEST_LOG_BURST
/* Test build: more lines at once than the ring holds, once a second. */
static void test_burst(uint32_t periods)
{
	if (periods == 0U) {
		for (uint64_t i = 0; i < (3U * CONFIG_CORE_LOG_LINES); i++) {
			log_event(EV_OVR, k_cycle_get_64(), i, 0);
		}
	}
}
#endif

static void t1_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);
	const sl_cfg_t cfg = {
		.hb_timeout_cycles = k_ms_to_cyc_ceil64(CONFIG_CORE_HB_TIMEOUT_MS),
		.cut_timeout_cycles = k_ms_to_cyc_ceil64(CONFIG_CORE_CUT_TIMEOUT_MS),
	};
	lateness_t lateness = {
		.period = k_ms_to_cyc_ceil64(T1_PERIOD_MS),
		.budget = k_us_to_cyc_ceil64(LATENESS_BUDGET_US),
	};
	uint32_t since_keep_alive = 0;

	k_timer_start(&t1_timer, K_MSEC(T1_PERIOD_MS), K_MSEC(T1_PERIOD_MS));
	lateness.due = k_cycle_get_64() + lateness.period;
	while (true) {
		const uint32_t expiries = k_timer_status_sync(&t1_timer);

		track_lateness(&lateness, expiries);

		const bool en = run_logic(&cfg);

		/* The first keep-alive goes out with the first heartbeat. */
		if (en && (since_keep_alive == 0U)) {
			power_keep_alive(logic.boot);
		}
		since_keep_alive = en ? ((since_keep_alive + 1U) % KEEP_ALIVE_PERIODS) : 0U;
#ifdef CONFIG_CORE_TEST_BLOCK_T1
		test_block(en);
#endif
#ifdef CONFIG_CORE_TEST_LOG_BURST
		test_burst(lateness.periods);
#endif
		(void)wdt_feed(hw_watchdog, 0);
	}
}

static void t2_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);
	ros_run();
}

static void t3_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);
	line_responder(logic.boot);
}

static void t4_entry(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);
	log_drain();
}

static int start_hw_watchdog(void)
{
	const struct wdt_timeout_cfg timeout = {
		.window = {.min = 0, .max = HW_WATCHDOG_MS},
		.flags = WDT_FLAG_RESET_SOC,
	};
	const int channel = wdt_install_timeout(hw_watchdog, &timeout);

	return (channel < 0) ? channel : wdt_setup(hw_watchdog, 0);
}

int main(void)
{
	const uint32_t boot_id = next_boot_id();

	sl_init(&logic, boot_id);
	log_event(EV_BOOT, k_cycle_get_64(), boot_id, sys_clock_hw_cycles_per_sec());
	line_ports_init();

	(void)k_thread_create(&t4, t4_stack, K_THREAD_STACK_SIZEOF(t4_stack), t4_entry, NULL, NULL,
			      NULL, T4_PRIORITY, 0, K_NO_WAIT);
	/* Without its own watchdog the core does not start watching, so power stays off. */
	if (start_hw_watchdog() != 0) {
		return -1;
	}
	(void)k_thread_create(&t1, t1_stack, K_THREAD_STACK_SIZEOF(t1_stack), t1_entry, NULL, NULL,
			      NULL, T1_PRIORITY, 0, K_NO_WAIT);
	(void)k_thread_create(&t2, t2_stack, K_THREAD_STACK_SIZEOF(t2_stack), t2_entry, NULL, NULL,
			      NULL, T2_PRIORITY, 0, K_NO_WAIT);
	(void)k_thread_create(&t3, t3_stack, K_THREAD_STACK_SIZEOF(t3_stack), t3_entry, NULL, NULL,
			      NULL, T3_PRIORITY, 0, K_NO_WAIT);
	return 0;
}
