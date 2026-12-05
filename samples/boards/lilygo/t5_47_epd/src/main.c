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

/*
 * MONO01 framebuffer: 0 = black, 1 = white, MSB first.
 * Pattern mirrors a minimal LilyGO demo (clear, then draw geometry).
 */
static uint8_t fb[DIV_ROUND_UP(960, 8) * 540];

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

static void fb_fill_rect(uint16_t w, uint16_t h, uint16_t x0, uint16_t y0, uint16_t rw,
			 uint16_t rh, bool black)
{
	uint16_t x1 = MIN((uint16_t)(x0 + rw), w);
	uint16_t y1 = MIN((uint16_t)(y0 + rh), h);

	for (uint16_t y = y0; y < y1; y++) {
		for (uint16_t x = x0; x < x1; x++) {
			fb_set_pixel(w, x, y, black);
		}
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

static void fb_draw_demo(uint16_t w, uint16_t h)
{
	fb_clear_white(w, h);

	/* Border */
	fb_hline(w, h, 0, 0, w, true);
	fb_hline(w, h, 0, h - 1U, w, true);
	fb_vline(w, h, 0, 0, h, true);
	fb_vline(w, h, w - 1U, 0, h, true);

	/* Corner boxes */
	fb_fill_rect(w, h, 20, 20, 80, 80, true);
	fb_fill_rect(w, h, w - 100U, 20, 80, 80, true);
	fb_fill_rect(w, h, 20, h - 100U, 80, 80, true);
	fb_fill_rect(w, h, w - 100U, h - 100U, 80, 80, true);

	/* Crosshair */
	fb_hline(w, h, 0, h / 2U, w, true);
	fb_vline(w, h, w / 2U, 0, h, true);

	/* Horizontal bars */
	for (uint16_t i = 0; i < 8U; i++) {
		fb_fill_rect(w, h, 200, (uint16_t)(120U + i * 30U), 560, 16, true);
	}
}

static void fb_draw_checkerboard(uint16_t w, uint16_t h, uint16_t cell)
{
	fb_clear_white(w, h);

	for (uint16_t y = 0; y < h; y++) {
		for (uint16_t x = 0; x < w; x++) {
			bool black = (((x / cell) + (y / cell)) & 0x1U) == 0U;

			fb_set_pixel(w, x, y, black);
		}
	}
}

static void fb_draw_diagonals(uint16_t w, uint16_t h)
{
	fb_clear_white(w, h);

	for (uint16_t y = 0; y < h; y++) {
		uint16_t x1 = (uint16_t)(((uint32_t)y * w) / h);
		uint16_t x2 = (uint16_t)(w - 1U - x1);

		fb_set_pixel(w, x1, y, true);
		fb_set_pixel(w, x2, y, true);
	}

	/* frame border */
	fb_hline(w, h, 0, 0, w, true);
	fb_hline(w, h, 0, h - 1U, w, true);
	fb_vline(w, h, 0, 0, h, true);
	fb_vline(w, h, w - 1U, 0, h, true);
}

static void fb_invert(uint16_t w, uint16_t h)
{
	size_t nbytes = DIV_ROUND_UP(w, 8U) * (size_t)h;

	for (size_t i = 0; i < nbytes; i++) {
		fb[i] = (uint8_t)~fb[i];
	}
}

int main(void)
{
	const struct device *disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	struct display_capabilities caps;
	struct display_buffer_descriptor desc;
	size_t nbytes;
	int ret;

	if (!device_is_ready(disp)) {
		printk("display not ready\n");
		return 0;
	}

	display_get_capabilities(disp, &caps);
	printk("ED047 %ux%u\n", caps.x_resolution, caps.y_resolution);

	nbytes = DIV_ROUND_UP(caps.x_resolution, 8U) * caps.y_resolution;
	desc.buf_size = nbytes;
	desc.width = caps.x_resolution;
	desc.height = caps.y_resolution;
	desc.pitch = caps.x_resolution;

	(void)display_blanking_off(disp);

	printk("1) white clear...\n");
	fb_clear_white(caps.x_resolution, caps.y_resolution);
	ret = display_write(disp, 0, 0, &desc, fb);
	if (ret != 0) {
		printk("white failed: %d\n", ret);
		return 0;
	}

	printk("2) draw demo pattern...\n");
	fb_draw_demo(caps.x_resolution, caps.y_resolution);
	ret = display_write(disp, 0, 0, &desc, fb);
	if (ret != 0) {
		printk("draw failed: %d\n", ret);
		return 0;
	}

	k_sleep(K_SECONDS(3));

	printk("3) checkerboard...\n");
	fb_draw_checkerboard(caps.x_resolution, caps.y_resolution, 16U);
	ret = display_write(disp, 0, 0, &desc, fb);
	if (ret != 0) {
		printk("checkerboard failed: %d\n", ret);
		return 0;
	}

	k_sleep(K_SECONDS(3));

	printk("4) diagonals...\n");
	fb_draw_diagonals(caps.x_resolution, caps.y_resolution);
	ret = display_write(disp, 0, 0, &desc, fb);
	if (ret != 0) {
		printk("diagonals failed: %d\n", ret);
		return 0;
	}

	k_sleep(K_SECONDS(2));

	printk("5) invert blink...\n");
	for (uint8_t i = 0U; i < 3U; i++) {
		fb_invert(caps.x_resolution, caps.y_resolution);
		ret = display_write(disp, 0, 0, &desc, fb);
		if (ret != 0) {
			printk("invert failed: %d\n", ret);
			return 0;
		}
		k_sleep(K_SECONDS(1));
	}

	printk("ED047 extended demo done\n");
	return 0;
}
