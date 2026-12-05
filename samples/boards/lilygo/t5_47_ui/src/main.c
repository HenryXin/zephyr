/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <string.h>

#include "zephyr_icon.h"

/*
 * MONO01 framebuffer: 0 = black, 1 = white, MSB first.
 * Sized for the ED047TC1 panel (960 x 540).
 */
#define PANEL_WIDTH  960U
#define PANEL_HEIGHT 540U

static uint8_t fb[DIV_ROUND_UP(PANEL_WIDTH, 8U) * PANEL_HEIGHT];

static void fb_clear_white(uint16_t w, uint16_t h)
{
	memset(fb, 0xFF, DIV_ROUND_UP(w, 8U) * (size_t)h);
}

static void fb_set_pixel(uint16_t w, uint16_t x, uint16_t y, bool black)
{
	uint8_t *byte = &fb[(size_t)y * DIV_ROUND_UP(w, 8U) + (x / 8U)];
	uint8_t mask = (uint8_t)BIT(7U - (x % 8U));

	if (black) {
		*byte &= (uint8_t)~mask;
	} else {
		*byte |= mask;
	}
}

static void fb_hline(uint16_t w, uint16_t h, uint16_t x0, uint16_t y, uint16_t len, bool black)
{
	uint16_t x1 = MIN((uint16_t)(x0 + len), w);

	if (y >= h) {
		return;
	}

	for (uint16_t x = x0; x < x1; x++) {
		fb_set_pixel(w, x, y, black);
	}
}

static void fb_vline(uint16_t w, uint16_t h, uint16_t x, uint16_t y0, uint16_t len, bool black)
{
	uint16_t y1 = MIN((uint16_t)(y0 + len), h);

	if (x >= w) {
		return;
	}

	for (uint16_t y = y0; y < y1; y++) {
		fb_set_pixel(w, x, y, black);
	}
}

static void fb_draw_border(uint16_t w, uint16_t h, uint16_t thickness)
{
	for (uint16_t i = 0U; i < thickness; i++) {
		fb_hline(w, h, 0, i, w, true);
		fb_hline(w, h, 0, h - 1U - i, w, true);
		fb_vline(w, h, i, 0, h, true);
		fb_vline(w, h, w - 1U - i, 0, h, true);
	}
}

static void fb_blit(uint16_t panel_w, uint16_t panel_h, int16_t x0, int16_t y0,
		    uint16_t bw, uint16_t bh, uint16_t stride, const uint8_t *bits)
{
	for (uint16_t y = 0U; y < bh; y++) {
		int32_t py = (int32_t)y0 + y;

		if ((py < 0) || (py >= panel_h)) {
			continue;
		}

		for (uint16_t x = 0U; x < bw; x++) {
			int32_t px = (int32_t)x0 + x;
			size_t index = (size_t)y * stride + (x / 8U);
			uint8_t mask = (uint8_t)BIT(7U - (x % 8U));
			bool black = (bits[index] & mask) == 0U;

			if ((px < 0) || (px >= panel_w)) {
				continue;
			}

			if (black) {
				fb_set_pixel(panel_w, (uint16_t)px, (uint16_t)py, true);
			}
		}
	}
}

int main(void)
{
	const struct device *disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	struct display_capabilities caps;
	struct display_buffer_descriptor desc;
	int16_t cx;
	int16_t cy;
	size_t nbytes;
	int ret;
	bool reported = false;
	/* Rock about the tail, nose rising and falling. */
	static const uint8_t flutter_frame[] = {0, 1, 2, 3, 4, 3, 2, 1};
	static const int16_t flutter_dy[] = {10, 4, 0, -6, -12, -6, 0, 6};

	if (!device_is_ready(disp)) {
		printk("display not ready\n");
		return 0;
	}

	display_get_capabilities(disp, &caps);
	printk("ED047 %ux%u\n", caps.x_resolution, caps.y_resolution);

	if ((caps.x_resolution > PANEL_WIDTH) || (caps.y_resolution > PANEL_HEIGHT)) {
		printk("panel exceeds framebuffer\n");
		return 0;
	}

	if ((caps.x_resolution < ZEPHYR_LOGO_WIDTH) ||
	    (caps.y_resolution < (ZEPHYR_LOGO_HEIGHT + 24U))) {
		printk("panel too small for logo\n");
		return 0;
	}

	nbytes = DIV_ROUND_UP(caps.x_resolution, 8U) * (size_t)caps.y_resolution;
	desc.buf_size = nbytes;
	desc.width = caps.x_resolution;
	desc.height = caps.y_resolution;
	desc.pitch = caps.x_resolution;
	desc.frame_incomplete = false;

	cx = (int16_t)((caps.x_resolution - ZEPHYR_LOGO_WIDTH) / 2U);
	cy = (int16_t)((caps.y_resolution - ZEPHYR_LOGO_HEIGHT) / 2U);

	(void)display_blanking_off(disp);

	for (;;) {
		for (uint8_t i = 0U; i < ARRAY_SIZE(flutter_frame); i++) {
			const uint8_t frame = flutter_frame[i];
			int16_t kite_y = (int16_t)(cy + (int16_t)ZEPHYR_KITE_OY + flutter_dy[i]);

			fb_clear_white(caps.x_resolution, caps.y_resolution);
			fb_blit(caps.x_resolution, caps.y_resolution,
				(int16_t)(cx + (int16_t)ZEPHYR_WORD_OX),
				(int16_t)(cy + (int16_t)ZEPHYR_WORD_OY), ZEPHYR_WORD_WIDTH,
				ZEPHYR_WORD_HEIGHT, ZEPHYR_WORD_STRIDE, zephyr_word_bits);
			fb_blit(caps.x_resolution, caps.y_resolution,
				(int16_t)(cx + (int16_t)ZEPHYR_KITE_OX), kite_y, ZEPHYR_KITE_WIDTH,
				ZEPHYR_KITE_HEIGHT, ZEPHYR_KITE_STRIDE, zephyr_kite_bits[frame]);
			fb_draw_border(caps.x_resolution, caps.y_resolution, 2U);

			printk("flutter %u\n", frame);
			ret = display_write(disp, 0, 0, &desc, fb);
			if (ret != 0) {
				printk("draw failed: %d\n", ret);
				return 0;
			}
		}

		if (!reported) {
			printk("ED047 UI demo done\n");
			reported = true;
		}
	}
}
