/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * The event log on UART0: one line per event, "<seq> <t_R> <EVENT> <id>...". A full ring drops
 * new lines; the next line written is "LOST <n>", and the sequence number has advanced by n.
 */
#ifndef ARM_STOP_CORE_LOG_H_
#define ARM_STOP_CORE_LOG_H_

#include <stdint.h>

typedef enum {
	EV_BOOT,
	EV_HB_RX,
	EV_WD_FIRE,
	EV_STOP_TX,
	EV_ACK_RX,
	EV_CUT_TX,
	EV_REARM,
	EV_OVR
} log_event_t;

/* `second` is written only for the events with two values (BOOT, OVR). Any thread. */
void log_event(log_event_t event, uint64_t t, uint64_t first, uint64_t second);

/* The log drain's thread body. */
void log_drain(void);

#endif /* ARM_STOP_CORE_LOG_H_ */
