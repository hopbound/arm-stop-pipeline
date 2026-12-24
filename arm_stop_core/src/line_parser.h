/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * The request format of the clock port and the operator port: one tag letter, one space, a
 * decimal number of at most 20 digits that fits 64 bits. Nothing else is a request.
 */
#ifndef ARM_STOP_CORE_LINE_PARSER_H_
#define ARM_STOP_CORE_LINE_PARSER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Tag, space and the 20 digits of the largest 64-bit number; without the line end. */
#define LP_LINE_MAX 22U

/* `line` holds `len` bytes, without the line end. True, and *seq set, for a request. */
bool lp_parse(uint8_t tag, const uint8_t *line, size_t len, uint64_t *seq);

#endif /* ARM_STOP_CORE_LINE_PARSER_H_ */
