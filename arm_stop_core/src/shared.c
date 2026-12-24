/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "shared.h"

#include <zephyr/kernel.h>

static struct {
	struct k_spinlock lock;
	inbox_t inbox;
	slot_t stop;
	sl_state_t state;
} shared;

static void post(slot_t *slot, uint64_t value, uint64_t t)
{
	const k_spinlock_key_t key = k_spin_lock(&shared.lock);

	*slot = (slot_t){.fresh = true, .value = value, .t = t};
	k_spin_unlock(&shared.lock, key);
}

void shared_post_heartbeat(uint64_t counter, uint64_t t)
{
	post(&shared.inbox.heartbeat, counter, t);
}

void shared_post_ack(uint64_t stop_id, uint64_t t)
{
	post(&shared.inbox.ack, stop_id, t);
}

void shared_post_session_lost(uint64_t t)
{
	post(&shared.inbox.session_lost, 0, t);
}

void shared_post_rearm(uint64_t seq, uint64_t t)
{
	post(&shared.inbox.rearm, seq, t);
}

void shared_post_stop(uint64_t stop_id)
{
	post(&shared.stop, stop_id, 0);
}

bool shared_take_stop(uint64_t *stop_id)
{
	const k_spinlock_key_t key = k_spin_lock(&shared.lock);
	const bool fresh = shared.stop.fresh;

	if (fresh) {
		*stop_id = shared.stop.value;
		shared.stop.fresh = false;
	}
	k_spin_unlock(&shared.lock, key);
	return fresh;
}

inbox_t shared_take_inbox(void)
{
	const k_spinlock_key_t key = k_spin_lock(&shared.lock);
	const inbox_t inbox = shared.inbox;

	shared.inbox = (inbox_t){0};
	k_spin_unlock(&shared.lock, key);
	return inbox;
}

void shared_set_state(sl_state_t state)
{
	const k_spinlock_key_t key = k_spin_lock(&shared.lock);

	shared.state = state;
	k_spin_unlock(&shared.lock, key);
}

sl_state_t shared_state(void)
{
	const k_spinlock_key_t key = k_spin_lock(&shared.lock);
	const sl_state_t state = shared.state;

	k_spin_unlock(&shared.lock, key);
	return state;
}
