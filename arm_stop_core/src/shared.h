/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * What the threads share, behind one spinlock: the last heartbeat, the mailboxes to the watchdog
 * thread (ack, session lost, rearm), the stop to publish, and the state the operator port
 * reports. Each post has one writing thread; each take empties the slot.
 */
#ifndef ARM_STOP_CORE_SHARED_H_
#define ARM_STOP_CORE_SHARED_H_

#include <stdbool.h>
#include <stdint.h>

#include "stop_logic.h"

/* A value and when it arrived, in core cycles. */
typedef struct {
	bool fresh;
	uint64_t value;
	uint64_t t;
} slot_t;

typedef struct {
	slot_t heartbeat;
	slot_t ack;
	slot_t session_lost;
	slot_t rearm;
} inbox_t;

/* micro-ROS thread */
void shared_post_heartbeat(uint64_t counter, uint64_t t);
void shared_post_ack(uint64_t stop_id, uint64_t t);
void shared_post_session_lost(uint64_t t);
bool shared_take_stop(uint64_t *stop_id);

/* Line responder thread */
void shared_post_rearm(uint64_t seq, uint64_t t);
sl_state_t shared_state(void);

/* Watchdog thread */
inbox_t shared_take_inbox(void);
void shared_post_stop(uint64_t stop_id);
void shared_set_state(sl_state_t state);

#endif /* ARM_STOP_CORE_SHARED_H_ */
