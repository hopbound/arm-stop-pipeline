/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "log.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>

#define LOG_LINE_MAX 96

struct entry {
	uint64_t seq;
	uint64_t t;
	uint64_t first;
	uint64_t second;
	uint64_t lost_before; /* lines dropped just before this one */
	log_event_t event;
};

static const struct device *const log_uart = DEVICE_DT_GET(DT_ALIAS(event_log_uart));

static struct {
	struct k_spinlock lock;
	struct entry entries[CONFIG_CORE_LOG_LINES];
	uint32_t head;
	uint32_t count;
	uint64_t next_seq;
	uint64_t lost;
} ring;

static K_SEM_DEFINE(ring_filled, 0, 1);

static const char *event_name(log_event_t event)
{
	switch (event) {
	case EV_BOOT:
		return "BOOT";
	case EV_HB_RX:
		return "HB_RX";
	case EV_WD_FIRE:
		return "WD_FIRE";
	case EV_STOP_TX:
		return "STOP_TX";
	case EV_ACK_RX:
		return "ACK_RX";
	case EV_CUT_TX:
		return "CUT_TX";
	case EV_REARM:
		return "REARM";
	case EV_OVR:
		return "OVR";
	default:
		return "UNKNOWN";
	}
}

void log_event(log_event_t event, uint64_t t, uint64_t first, uint64_t second)
{
	const k_spinlock_key_t key = k_spin_lock(&ring.lock);
	const uint64_t seq = ring.next_seq;

	ring.next_seq++;
	if (ring.count >= CONFIG_CORE_LOG_LINES) {
		ring.lost++;
	} else {
		ring.entries[(ring.head + ring.count) % CONFIG_CORE_LOG_LINES] = (struct entry){
			.seq = seq,
			.t = t,
			.first = first,
			.second = second,
			.lost_before = ring.lost,
			.event = event,
		};
		ring.count++;
		ring.lost = 0;
	}
	k_spin_unlock(&ring.lock, key);
	k_sem_give(&ring_filled);
}

static bool take(struct entry *out)
{
	const k_spinlock_key_t key = k_spin_lock(&ring.lock);
	const bool some = ring.count > 0U;

	if (some) {
		*out = ring.entries[ring.head];
		ring.head = (ring.head + 1U) % CONFIG_CORE_LOG_LINES;
		ring.count--;
	}
	k_spin_unlock(&ring.lock, key);
	return some;
}

static void put_line(const char *line)
{
	for (const char *c = line; *c != '\0'; c++) {
		uart_poll_out(log_uart, (unsigned char)*c);
	}
}

static void write_entry(const struct entry *e)
{
	char line[LOG_LINE_MAX];

	if (e->lost_before > 0U) {
		(void)snprintf(line, sizeof(line), "%" PRIu64 " %" PRIu64 " LOST %" PRIu64 "\n",
			       e->seq - 1U, e->t, e->lost_before);
		put_line(line);
	}
	if ((e->event == EV_BOOT) || (e->event == EV_OVR)) {
		(void)snprintf(line, sizeof(line),
			       "%" PRIu64 " %" PRIu64 " %s %" PRIu64 " %" PRIu64 "\n", e->seq, e->t,
			       event_name(e->event), e->first, e->second);
	} else {
		(void)snprintf(line, sizeof(line), "%" PRIu64 " %" PRIu64 " %s %" PRIu64 "\n",
			       e->seq, e->t, event_name(e->event), e->first);
	}
	put_line(line);
}

void log_drain(void)
{
	struct entry e;

	while (true) {
		(void)k_sem_take(&ring_filled, K_FOREVER);
		while (take(&e)) {
			write_entry(&e);
		}
	}
}
