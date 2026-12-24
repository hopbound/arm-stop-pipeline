/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "line_parser.h"

#define PREFIX_LEN 2U
#define DECIMAL    10U

bool lp_parse(uint8_t tag, const uint8_t *line, size_t len, uint64_t *seq)
{
	uint64_t value = 0;

	if ((len <= PREFIX_LEN) || (len > LP_LINE_MAX)) {
		return false;
	}
	if ((line[0] != tag) || (line[1] != (uint8_t)' ')) {
		return false;
	}
	for (size_t i = PREFIX_LEN; i < len; i++) {
		if ((line[i] < (uint8_t)'0') || (line[i] > (uint8_t)'9')) {
			return false;
		}

		const uint64_t digit = (uint64_t)line[i] - (uint64_t)'0';

		if (value > ((UINT64_MAX - digit) / DECIMAL)) {
			return false;
		}
		value = (value * DECIMAL) + digit;
	}
	*seq = value;
	return true;
}
