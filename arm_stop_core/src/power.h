/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * The power line on UART3. "EN <boot_id>" while power is allowed; "CUT <stop_id>" once at a cut.
 * Whoever holds the power switch removes power at a CUT, or when the keep-alives stop, so a core
 * that is dead or in reset removes it too. Watchdog thread only.
 */
#ifndef ARM_STOP_CORE_POWER_H_
#define ARM_STOP_CORE_POWER_H_

#include <stdint.h>

void power_keep_alive(uint32_t boot_id);
void power_cut(uint64_t stop_id);

#endif /* ARM_STOP_CORE_POWER_H_ */
