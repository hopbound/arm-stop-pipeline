/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "power.h"

#include <inttypes.h>
#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>

#define POWER_LINE_MAX 32

static const struct device *const power_uart = DEVICE_DT_GET(DT_ALIAS(power_uart));

static void put_line(const char *line)
{
	for (const char *c = line; *c != '\0'; c++) {
		uart_poll_out(power_uart, (unsigned char)*c);
	}
}

void power_keep_alive(uint32_t boot_id)
{
	char line[POWER_LINE_MAX];

	(void)snprintf(line, sizeof(line), "EN %" PRIu32 "\n", boot_id);
	put_line(line);
}

void power_cut(uint64_t stop_id)
{
	char line[POWER_LINE_MAX];

	(void)snprintf(line, sizeof(line), "CUT %" PRIu64 "\n", stop_id);
	put_line(line);
}
