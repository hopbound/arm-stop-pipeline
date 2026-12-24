/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * The line responder. Clock port, UART1: "P <seq>" is answered "Q <seq> <boot_id> <c>", c being
 * the cycle counter read when the request's line end arrived. Operator port, UART4: "R <seq>" is
 * answered "A <seq> <boot_id> <state>" with the state at the request; it clears a latched stop
 * and changes nothing in any other state. Any other input is ignored.
 */
#ifndef ARM_STOP_CORE_CLOCK_H_
#define ARM_STOP_CORE_CLOCK_H_

#include <stdint.h>

/* Starts reception on both ports; before the thread. */
void line_ports_init(void);

/* The line responder's thread body. */
void line_responder(uint32_t boot_id);

#endif /* ARM_STOP_CORE_CLOCK_H_ */
