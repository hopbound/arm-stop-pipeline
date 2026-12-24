/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * libFuzzer target of the parser behind both line ports. Beyond memory errors it checks the
 * result: a request is accepted exactly when printing the number it holds can give the line back.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "line_parser.h"

#define UNTOUCHED 0xA5A5A5A5A5A5A5A5U
#define BASE      10U

/* The rule once more, by another method: the digits, without leading zeros, against UINT64_MAX. */
static int is_request(const uint8_t *line, size_t len, uint8_t tag)
{
	static const char largest[] = "18446744073709551615";
	const size_t most = sizeof(largest) - 1U;
	size_t i = 2U;

	if (len < 3U || len > 2U + most || line[0] != tag || line[1] != (uint8_t)0x20) {
		return 0;
	}
	for (size_t j = 2U; j < len; j++) {
		if (line[j] < 0x30U || line[j] > 0x39U) {
			return 0;
		}
	}
	while (i < len && line[i] == 0x30U) {
		i++;
	}
	return (len - i) < most || memcmp(&line[i], largest, most) <= 0;
}

static void check(const uint8_t *line, size_t len, uint8_t tag)
{
	uint64_t seq = UNTOUCHED;
	const int accepted = lp_parse(tag, line, len, &seq) ? 1 : 0;

	if (accepted != is_request(line, len, tag)) {
		abort();
	}
	if (accepted == 0) {
		if (seq != UNTOUCHED) {
			abort();
		}
		return;
	}
	for (size_t i = len; i > 2U; i--) {
		if ((uint64_t)line[i - 1U] - 0x30U != seq % BASE) {
			abort();
		}
		seq /= BASE;
	}
	if (seq != 0U) {
		abort();
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	check(data, size, (uint8_t)0x50); /* P: the clock port */
	check(data, size, (uint8_t)0x52); /* R: the operator port */
	return 0;
}
