/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_ICON_H_
#define ZEPHYR_ICON_H_

#include <stdint.h>

#define ZEPHYR_KITE_FRAMES 5U
#define ZEPHYR_KITE_WIDTH  444U
#define ZEPHYR_KITE_HEIGHT 309U
#define ZEPHYR_KITE_STRIDE 56U
#define ZEPHYR_KITE_OX     0U
#define ZEPHYR_KITE_OY     0U

#define ZEPHYR_WORD_WIDTH  390U
#define ZEPHYR_WORD_HEIGHT 111U
#define ZEPHYR_WORD_STRIDE 49U
#define ZEPHYR_WORD_OX     264U
#define ZEPHYR_WORD_OY     285U

#define ZEPHYR_LOGO_WIDTH  654U
#define ZEPHYR_LOGO_HEIGHT 396U

extern const uint8_t
	zephyr_kite_bits[ZEPHYR_KITE_FRAMES][ZEPHYR_KITE_STRIDE * ZEPHYR_KITE_HEIGHT];
extern const uint8_t zephyr_word_bits[ZEPHYR_WORD_STRIDE * ZEPHYR_WORD_HEIGHT];

#endif
