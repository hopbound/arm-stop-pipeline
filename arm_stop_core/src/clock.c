/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "clock.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>

#include "line_parser.h"
#include "shared.h"

#define ANSWER_MAX    80
#define REQUEST_QUEUE 8

/* A received line; len is LP_LINE_MAX + 1 for one that was too long. */
struct request {
	uint64_t t;
	size_t len;
	bool operator_port;
	uint8_t bytes[LP_LINE_MAX];
};

struct port {
	const struct device *uart;
	struct request line; /* the line being received: interrupt handler only */
};

static struct port clock_port = {.uart = DEVICE_DT_GET(DT_ALIAS(clock_uart))};
static struct port operator_port = {
	.uart = DEVICE_DT_GET(DT_ALIAS(operator_uart)),
	.line = {.operator_port = true},
};

K_MSGQ_DEFINE(requests, sizeof(struct request), REQUEST_QUEUE, 8);

static void on_byte(struct request *line, uint8_t byte)
{
	if (byte == (uint8_t)'\n') {
		line->t = k_cycle_get_64();
		/* A full queue drops the request: it goes unanswered, as a malformed one does. */
		(void)k_msgq_put(&requests, line, K_NO_WAIT);
		line->len = 0;
	} else if (line->len < LP_LINE_MAX) {
		line->bytes[line->len] = byte;
		line->len++;
	} else {
		line->len = LP_LINE_MAX + 1U;
	}
}

static void on_uart(const struct device *dev, void *user_data)
{
	struct port *port = user_data;
	uint8_t byte;

	while ((uart_irq_update(dev) != 0) && (uart_irq_rx_ready(dev) > 0)) {
		if (uart_fifo_read(dev, &byte, 1) != 1) {
			break;
		}
		on_byte(&port->line, byte);
	}
}

void line_ports_init(void)
{
	(void)uart_irq_callback_user_data_set(clock_port.uart, on_uart, &clock_port);
	(void)uart_irq_callback_user_data_set(operator_port.uart, on_uart, &operator_port);
	uart_irq_rx_enable(clock_port.uart);
	uart_irq_rx_enable(operator_port.uart);
}

static const char *state_name(sl_state_t state)
{
	switch (state) {
	case SL_WAITING:
		return "WAITING";
	case SL_ARMED:
		return "ARMED";
	case SL_STOPPING:
		return "STOPPING";
	case SL_STOPPED:
		return "STOPPED";
	case SL_CUT:
		return "CUT";
	default:
		return "UNKNOWN";
	}
}

static void answer(const struct device *uart, const char *line)
{
	for (const char *c = line; *c != '\0'; c++) {
		uart_poll_out(uart, (unsigned char)*c);
	}
}

static void on_clock_request(const struct request *r, uint32_t boot_id)
{
	uint64_t seq;

	if (lp_parse((uint8_t)'P', r->bytes, r->len, &seq)) {
		char line[ANSWER_MAX];

		(void)snprintf(line, sizeof(line), "Q %" PRIu64 " %" PRIu32 " %" PRIu64 "\n", seq,
			       boot_id, r->t);
		answer(clock_port.uart, line);
	}
}

static void on_operator_request(const struct request *r, uint32_t boot_id)
{
	uint64_t seq;

	if (lp_parse((uint8_t)'R', r->bytes, r->len, &seq)) {
		char line[ANSWER_MAX];

		(void)snprintf(line, sizeof(line), "A %" PRIu64 " %" PRIu32 " %s\n", seq, boot_id,
			       state_name(shared_state()));
		shared_post_rearm(seq, r->t);
		answer(operator_port.uart, line);
	}
}

void line_responder(uint32_t boot_id)
{
	struct request r;

	while (true) {
		(void)k_msgq_get(&requests, &r, K_FOREVER);
		if (r.operator_port) {
			on_operator_request(&r, boot_id);
		} else {
			on_clock_request(&r, boot_id);
		}
	}
}
