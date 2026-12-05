/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT eink_ed047tc1

#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#ifdef CONFIG_SOC_SERIES_ESP32
#include <esp_gpio_port.h>
#include <esp_rom_gpio.h>
#include <hal/gpio_ll.h>
#include <soc/i2s_reg.h>
#include <soc/dport_access.h>
#include <soc/dport_reg.h>
#include <soc/gpio_sig_map.h>
#include <soc/i2s_struct.h>
#include <soc/lldesc.h>
#include <soc/rtc.h>
#include <zephyr/drivers/interrupt_controller/intc_esp32.h>
#endif

LOG_MODULE_REGISTER(ed047tc1, CONFIG_DISPLAY_LOG_LEVEL);

/*
 * Temporary bring-up switch:
 * 1 = use ESP32 I2S DMA data path
 * 0 = force GPIO byte-write path (slower, but easier to validate electrically)
 */
#define ED047_USE_ESP32_I2S 0

/*
 * ED047TC1 parallel e-paper (no SPI controller). Control sequence and 2bpp
 * coding follow the LilyGO T5-4.7 ESP32 protocol.
 *
 * On T5-4.7, HV enables and mode bits are latched through a 74HCT4094.
 * Shift order (Q0 first after 8 clocks): OE, MODE, scan, STV, VNEG, VPOS,
 * power_disable, LE. The cfg register, CKV and STH are bit-banged.
 *
 * The 8-bit data bus and CKH are driven per line from two static line
 * buffers. On ESP32 this is I2S1 in LCD mode fed by DMA, with CKH taken
 * from the inverted word select signal and STH raised from the DMA
 * out_done interrupt. Other SoCs bit-bang the bus. Per row the pipeline is:
 * wait for the previous line, latch it through the 4094, pulse CKV, start
 * the next line and switch buffers.
 */

#define ED047TC1_BYTES_PER_LINE(width) ((width) / 4)

/* Parallel 2bpp: 0b01 = dark, 0b10 = white (→ 0x55 / 0xAA when uniform). */
#define ED047_DARK_BYTE  0x55U
#define ED047_CLEAR_BYTE 0xAAU

/* LilyGO clear_area_cycles(4, 50): 4 cycles × 4 frames, CKV high ≈ 50 µs. */
#define ED047_CLEAR_CYCLES     4U
#define ED047_FRAMES_PER_PHASE 4U
#define ED047_CKV_HIGH_US      50U
#define ED047_CKV_LOW_US       5U
/* Extra dark frames for a solid black fill (screen_repair-style). */
#define ED047_DARK_FRAMES      20U
/* Frames when painting a mono framebuffer after a white clear. */
#define ED047_DRAW_FRAMES      16U
/* Redraws after the first image, driving white as well as black. */
#define ED047_QUICK_FRAMES     8U
/* Approximate frame timing progression from LilyGO grayscale waveforms. */
#define ED047_MONO_TIMING_STEPS 15U

/* Largest supported panel width in pixels. */
#define ED047_MAX_WIDTH 960U
/* APLL output clocking I2S1; CKH runs at 1/8 of it. */
#define ED047_APLL_HZ   120000000U
/* Each line carries 32 extra pixels of timing headroom, zero (no-op) coded. */
#define ED047_LINE_PAD_PX 32U
#define ED047_MAX_LINE_BYTES ED047TC1_BYTES_PER_LINE(ED047_MAX_WIDTH + ED047_LINE_PAD_PX)

/*
 * ESP32 I2S LCD data pin order is {D6,D7,D4,D5,D2,D3,D0,D1}: I2S1O_DATA_OUTn
 * drives data[ed047_i2s_data_order[n]]. The GPIO fallback uses the same
 * mapping so line bytes are identical on both paths.
 */
static const uint8_t ed047_i2s_data_order[8] = {6, 7, 4, 5, 2, 3, 0, 1};

struct ed047tc1_config {
	struct gpio_dt_spec cfg_data;
	struct gpio_dt_spec cfg_clock;
	struct gpio_dt_spec cfg_strobe;
	struct gpio_dt_spec ckv;
	struct gpio_dt_spec sth;
	struct gpio_dt_spec ckh;
	struct gpio_dt_spec data[8];
	uint16_t width;
	uint16_t height;
};

struct ed047tc1_cfgreg {
	uint8_t ep_output_enable : 1;
	uint8_t ep_mode : 1;
	uint8_t ep_scan_direction : 1;
	uint8_t ep_stv : 1;
	uint8_t neg_power_enable : 1;
	uint8_t pos_power_enable : 1;
	uint8_t power_disable : 1;
	uint8_t ep_latch_enable : 1;
};

struct ed047tc1_data {
	struct ed047tc1_cfgreg cfg;
	bool powered;
	bool blanking_on;
	bool content_drawn;
	uint8_t cur_line;
};

/* Double-buffered line data; one buffer is filled while the other is sent. */
static uint8_t ed047_line_buf[2][ED047_MAX_LINE_BYTES] __aligned(4);

/*
 * Row pulse timing sequence (us), darkest-to-lightest progression.
 * This is a mono approximation based on LilyGO's grayscale timing ladders.
 */
static const uint16_t ed047_mono_row_time_us[ED047_MONO_TIMING_STEPS] = {
	30U, 30U, 20U, 20U, 30U, 30U, 30U, 40U, 40U, 50U, 50U, 50U, 100U, 200U, 300U,
};

#ifdef CONFIG_SOC_SERIES_ESP32
static bool ed047_gpio_is_port1(const struct gpio_dt_spec *spec)
{
	return spec->port == DEVICE_DT_GET(DT_NODELABEL(gpio1));
}
#endif

static void ed047_gpio_write(const struct gpio_dt_spec *spec, int value)
{
#ifdef CONFIG_SOC_SERIES_ESP32
	/* gpio_pin_set_dt() is too slow for per-row cfg/CKV toggling. */
	const uint32_t bit = BIT(spec->pin);
	const bool high = (value != 0) != ((spec->dt_flags & GPIO_ACTIVE_LOW) != 0U);

	if (ed047_gpio_is_port1(spec)) {
		if (high) {
			GPIO.out1_w1ts.val = bit;
		} else {
			GPIO.out1_w1tc.val = bit;
		}
	} else {
		if (high) {
			GPIO.out_w1ts = bit;
		} else {
			GPIO.out_w1tc = bit;
		}
	}
#else
	(void)gpio_pin_set_dt(spec, value);
#endif
}

static void ed047_push_cfg_bit(const struct ed047tc1_config *config, bool bit)
{
	ed047_gpio_write(&config->cfg_clock, 0);
	ed047_gpio_write(&config->cfg_data, bit ? 1 : 0);
	ed047_gpio_write(&config->cfg_clock, 1);
}

static void ed047_push_cfg(const struct device *dev)
{
	const struct ed047tc1_config *config = dev->config;
	const struct ed047tc1_data *data = dev->data;
	const struct ed047tc1_cfgreg *cfg = &data->cfg;

	ed047_gpio_write(&config->cfg_strobe, 0);

	/* Reverse of QP0..QP7: OE .. LE (last bit shifted lands on QP0). */
	ed047_push_cfg_bit(config, cfg->ep_output_enable);
	ed047_push_cfg_bit(config, cfg->ep_mode);
	ed047_push_cfg_bit(config, cfg->ep_scan_direction);
	ed047_push_cfg_bit(config, cfg->ep_stv);
	ed047_push_cfg_bit(config, cfg->neg_power_enable);
	ed047_push_cfg_bit(config, cfg->pos_power_enable);
	ed047_push_cfg_bit(config, cfg->power_disable);
	ed047_push_cfg_bit(config, cfg->ep_latch_enable);

	ed047_gpio_write(&config->cfg_strobe, 1);
}

static void ed047_ckv_pulse(const struct ed047tc1_config *config, uint32_t high_us,
			    uint32_t low_us)
{
	ed047_gpio_write(&config->ckv, 1);
	if (high_us > 0U) {
		k_busy_wait(high_us);
	}
	ed047_gpio_write(&config->ckv, 0);
	if (low_us > 0U) {
		k_busy_wait(low_us);
	}
}

static void ed047_latch_row(const struct device *dev)
{
	struct ed047tc1_data *data = dev->data;

	data->cfg.ep_latch_enable = 1;
	ed047_push_cfg(dev);
	data->cfg.ep_latch_enable = 0;
	ed047_push_cfg(dev);
}

#if defined(CONFIG_SOC_SERIES_ESP32) && ED047_USE_ESP32_I2S

struct ed047_i2s_state {
	lldesc_t desc[2];
	intr_handle_t intr;
	uint32_t sth_pad;
	volatile bool done;
};

static struct ed047_i2s_state ed047_i2s __aligned(4);

static uint32_t ed047_gpio_pad(const struct gpio_dt_spec *spec)
{
	const uint32_t port = (spec->port == DEVICE_DT_GET(DT_NODELABEL(gpio1))) ? 1U : 0U;

	return esp_gpio_port_pad(port, spec->pin);
}

static void ed047_route_out(uint32_t pad, uint32_t signal, bool invert)
{
	gpio_ll_func_sel(&GPIO, pad, PIN_FUNC_GPIO);
	gpio_ll_output_enable(&GPIO, pad);
	esp_rom_gpio_connect_out_signal(pad, signal, invert, false);
}

static void ed047_i2s_isr(void *arg)
{
	const uint32_t status = I2S1.int_st.val;

	ARG_UNUSED(arg);

	I2S1.int_clr.val = status;
	if ((status & I2S_OUT_DONE_INT_ST) != 0U) {
		gpio_ll_set_level(&GPIO, ed047_i2s.sth_pad, 1);
		ed047_i2s.done = true;
	}
}

static int ed047_i2s_init(const struct ed047tc1_config *config)
{
	i2s_dev_t *dev = &I2S1;
	const uint16_t bytes = ED047TC1_BYTES_PER_LINE(config->width + ED047_LINE_PAD_PX);
	uint32_t o_div;
	uint32_t sdm0;
	uint32_t sdm1;
	uint32_t sdm2;
	int ret;

	ed047_i2s.sth_pad = ed047_gpio_pad(&config->sth);
	if (ed047_i2s.sth_pad >= 32U) {
		return -EINVAL;
	}

	for (uint32_t i = 0; i < 8U; i++) {
		ed047_route_out(ed047_gpio_pad(&config->data[ed047_i2s_data_order[i]]),
				I2S1O_DATA_OUT0_IDX + i, false);
	}
	/* CKH idles high and falls once per byte: inverted word select. */
	ed047_route_out(ed047_gpio_pad(&config->ckh), I2S1O_WS_OUT_IDX, true);

	DPORT_SET_PERI_REG_MASK(DPORT_PERIP_CLK_EN_REG, DPORT_I2S1_CLK_EN);
	DPORT_SET_PERI_REG_MASK(DPORT_PERIP_RST_EN_REG, DPORT_I2S1_RST);
	DPORT_CLEAR_PERI_REG_MASK(DPORT_PERIP_RST_EN_REG, DPORT_I2S1_RST);

	/* APLL 120 MHz feeds the I2S module clock. */
	if (rtc_clk_apll_coeff_calc(ED047_APLL_HZ, &o_div, &sdm0, &sdm1, &sdm2) == 0U) {
		return -EIO;
	}
	rtc_clk_apll_enable(true);
	rtc_clk_apll_coeff_set(o_div, sdm0, sdm1, sdm2);

	dev->conf.tx_reset = 1;
	dev->conf.tx_reset = 0;
	dev->lc_conf.in_rst = 1;
	dev->lc_conf.in_rst = 0;
	dev->lc_conf.out_rst = 1;
	dev->lc_conf.out_rst = 0;

	/* LCD mode, WR clock at half the bit clock (frame 1 mode). */
	dev->conf2.val = 0;
	dev->conf2.lcd_en = 1;
	dev->conf2.lcd_tx_wrx2_en = 1;
	dev->conf2.lcd_tx_sdx2_en = 0;

	dev->sample_rate_conf.val = 0;
	dev->sample_rate_conf.tx_bits_mod = 8;
	dev->sample_rate_conf.tx_bck_div_num = 2;

	dev->clkm_conf.val = 0;
	dev->clkm_conf.clka_en = 1;
	dev->clkm_conf.clkm_div_a = 1;
	dev->clkm_conf.clkm_div_b = 0;
	dev->clkm_conf.clkm_div_num = 2;

	dev->fifo_conf.val = 0;
	dev->fifo_conf.tx_fifo_mod_force_en = 1;
	dev->fifo_conf.tx_fifo_mod = 1;
	dev->fifo_conf.tx_data_num = 32;
	dev->fifo_conf.dscr_en = 1;

	dev->conf1.val = 0;
	dev->conf1.tx_stop_en = 1;
	dev->conf1.tx_pcm_bypass = 1;

	dev->conf_chan.val = 0;
	dev->conf_chan.tx_chan_mod = 1;
	dev->conf.tx_right_first = 1;
	dev->timing.val = 0;

	for (uint32_t i = 0; i < 2U; i++) {
		lldesc_t *desc = &ed047_i2s.desc[i];

		memset(desc, 0, sizeof(*desc));
		desc->size = bytes;
		desc->length = bytes;
		desc->buf = ed047_line_buf[i];
		desc->eof = 1;
		desc->sosf = 1;
		desc->owner = 1;
	}

	ed047_i2s.done = true;
	dev->int_clr.val = UINT32_MAX;
	dev->int_ena.val = 0;
	dev->int_ena.out_done = 1;
	ret = esp_intr_alloc(ETS_I2S1_INTR_SOURCE, 0, ed047_i2s_isr, NULL, &ed047_i2s.intr);
	if (ret != 0) {
		return ret;
	}

	dev->lc_conf.in_rst = 1;
	dev->lc_conf.out_rst = 1;
	dev->lc_conf.ahbm_rst = 1;
	dev->lc_conf.ahbm_fifo_rst = 1;
	dev->lc_conf.in_rst = 0;
	dev->lc_conf.out_rst = 0;
	dev->lc_conf.ahbm_rst = 0;
	dev->lc_conf.ahbm_fifo_rst = 0;
	dev->conf.tx_reset = 1;
	dev->conf.tx_fifo_reset = 1;
	dev->conf.rx_fifo_reset = 1;
	dev->conf.tx_reset = 0;
	dev->conf.tx_fifo_reset = 0;
	dev->conf.rx_fifo_reset = 0;

	dev->lc_conf.val = 0;
	dev->lc_conf.out_data_burst_en = 1;
	dev->lc_conf.outdscr_burst_en = 1;
	dev->conf.tx_start = 0;

	return 0;
}

static bool ed047_line_idle(void)
{
	return ed047_i2s.done && (I2S1.state.tx_idle != 0U);
}

/* FIFO consumes 32-bit words with the two half-words exchanged. */
static void ed047_line_finish(uint8_t *line, uint16_t bytes)
{
	uint32_t *words = (uint32_t *)line;

	for (uint16_t i = 0; i < (bytes / 4U); i++) {
		words[i] = (words[i] >> 16) | (words[i] << 16);
	}
}

static void ed047_line_send(const struct ed047tc1_config *config, uint8_t idx)
{
	i2s_dev_t *dev = &I2S1;

	ARG_UNUSED(config);

	ed047_i2s.done = false;

	dev->conf.tx_start = 0;
	dev->conf.tx_reset = 1;
	dev->conf.tx_fifo_reset = 1;
	dev->conf.rx_fifo_reset = 1;
	dev->conf.tx_reset = 0;
	dev->conf.tx_fifo_reset = 0;
	dev->conf.rx_fifo_reset = 0;

	dev->out_link.start = 0;
	dev->out_link.addr = (uint32_t)&ed047_i2s.desc[idx] & 0xFFFFFU;
	dev->out_link.start = 1;

	/* STH goes high again from the out_done interrupt. */
	gpio_ll_set_level(&GPIO, ed047_i2s.sth_pad, 0);
	dev->conf.tx_start = 1;
}

#else /* !ESP32 I2S DMA path */

#ifdef CONFIG_SOC_SERIES_ESP32

/* GPIO out register bits of line byte bit n, per port, in ed047_i2s_data_order. */
static uint32_t ed047_lane_mask[8][2];
static uint32_t ed047_lane_all[2];
static uint8_t ed047_lane_invert;

static int ed047_i2s_init(const struct ed047tc1_config *config)
{
	for (uint8_t i = 0; i < 8U; i++) {
		const struct gpio_dt_spec *spec = &config->data[ed047_i2s_data_order[i]];
		const uint8_t port = ed047_gpio_is_port1(spec) ? 1U : 0U;

		ed047_lane_mask[i][port] = BIT(spec->pin);
		ed047_lane_all[port] |= BIT(spec->pin);
		if ((spec->dt_flags & GPIO_ACTIVE_LOW) != 0U) {
			ed047_lane_invert |= BIT(i);
		}
	}

	return 0;
}

static void ed047_line_send(const struct ed047tc1_config *config, uint8_t idx)
{
	const uint8_t *line = ed047_line_buf[idx];
	const uint16_t bytes = ED047TC1_BYTES_PER_LINE(config->width + ED047_LINE_PAD_PX);

	ed047_gpio_write(&config->sth, 0);
	for (uint16_t i = 0; i < bytes; i++) {
		const uint8_t value = line[i] ^ ed047_lane_invert;
		uint32_t set0 = 0U;
		uint32_t set1 = 0U;

		for (uint8_t b = 0; b < 8U; b++) {
			if ((value & BIT(b)) != 0U) {
				set0 |= ed047_lane_mask[b][0];
				set1 |= ed047_lane_mask[b][1];
			}
		}
		GPIO.out_w1ts = set0;
		GPIO.out_w1tc = ed047_lane_all[0] & ~set0;
		GPIO.out1_w1ts.val = set1;
		GPIO.out1_w1tc.val = ed047_lane_all[1] & ~set1;

		ed047_gpio_write(&config->ckh, 0);
		ed047_gpio_write(&config->ckh, 1);
	}
	ed047_gpio_write(&config->sth, 1);
}

#else /* !CONFIG_SOC_SERIES_ESP32 */

static int ed047_i2s_init(const struct ed047tc1_config *config)
{
	ARG_UNUSED(config);

	return 0;
}

static void ed047_write_data_byte(const struct ed047tc1_config *config, uint8_t value)
{
	for (uint8_t i = 0; i < 8U; i++) {
		ed047_gpio_write(&config->data[ed047_i2s_data_order[i]], (value >> i) & 0x1);
	}

	ed047_gpio_write(&config->ckh, 0);
	ed047_gpio_write(&config->ckh, 1);
}

static void ed047_line_send(const struct ed047tc1_config *config, uint8_t idx)
{
	const uint8_t *line = ed047_line_buf[idx];
	const uint16_t bytes = ED047TC1_BYTES_PER_LINE(config->width + ED047_LINE_PAD_PX);

	ed047_gpio_write(&config->sth, 0);
	for (uint16_t i = 0; i < bytes; i++) {
		ed047_write_data_byte(config, line[i]);
	}
	ed047_gpio_write(&config->sth, 1);
}

#endif /* CONFIG_SOC_SERIES_ESP32 */

static bool ed047_line_idle(void)
{
	return true;
}

static void ed047_line_finish(uint8_t *line, uint16_t bytes)
{
	ARG_UNUSED(line);
	ARG_UNUSED(bytes);
}

#endif /* ESP32 I2S DMA path */

static void ed047_line_wait(void)
{
	while (!ed047_line_idle()) {
	}
}

/*
 * Pipeline step: finish the previous line, latch it, then shift the next line
 * while CKV is high. Rows must stay short: slow frames let undriven (no-op)
 * pixels drift towards white.
 */
static void ed047_output_row_timed(const struct device *dev, uint16_t ckv_high_us)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;
	uint32_t start;

	ed047_line_wait();
	ed047_latch_row(dev);
	ed047_gpio_write(&config->ckv, 1);
	start = k_cycle_get_32();
	ed047_line_send(config, data->cur_line);
	while (k_cyc_to_us_floor32(k_cycle_get_32() - start) < ckv_high_us) {
	}
	ed047_gpio_write(&config->ckv, 0);
	k_busy_wait(ED047_CKV_LOW_US);
	data->cur_line ^= 1U;
}

/* Latch and clock out the last line without starting another. */
static void ed047_flush_row_timed(const struct device *dev, uint16_t ckv_high_us)
{
	const struct ed047tc1_config *config = dev->config;

	ed047_line_wait();
	ed047_latch_row(dev);
	ed047_ckv_pulse(config, ckv_high_us, ED047_CKV_LOW_US);
}

static void ed047_start_frame(const struct device *dev)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;

	ed047_line_wait();
	data->cfg.ep_mode = 1;
	ed047_push_cfg(dev);
	ed047_ckv_pulse(config, 1, 1);

	/*
	 * Vertical start (STV/SPV). SPV hold time is at most twH - 100 ns: STV
	 * must return high before this CKV pulse falls, otherwise the gate
	 * driver does not scan rows and every row shows the same source data.
	 */
	data->cfg.ep_stv = 0;
	ed047_push_cfg(dev);
	k_busy_wait(1);
	ed047_gpio_write(&config->ckv, 1);
	data->cfg.ep_stv = 1;
	ed047_push_cfg(dev);
	k_busy_wait(10);
	ed047_gpio_write(&config->ckv, 0);
	k_busy_wait(10);

	/* LilyGO pulse_ckv_us(0, 10): RMT encodes it as a 10 µs high pulse. */
	ed047_ckv_pulse(config, 10, 0);

	data->cfg.ep_output_enable = 1;
	ed047_push_cfg(dev);
	ed047_ckv_pulse(config, 1, 1);
}

static void ed047_end_frame(const struct device *dev)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;

	data->cfg.ep_output_enable = 0;
	ed047_push_cfg(dev);
	data->cfg.ep_mode = 0;
	ed047_push_cfg(dev);
	ed047_ckv_pulse(config, 1, 1);
	ed047_ckv_pulse(config, 1, 1);
}

static void ed047_output_frame_fill(const struct device *dev, uint8_t fill_byte, uint16_t row_time_us)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;
	const uint16_t line_bytes = ED047TC1_BYTES_PER_LINE(config->width);
	const uint16_t tx_bytes = ED047TC1_BYTES_PER_LINE(config->width + ED047_LINE_PAD_PX);

	ed047_start_frame(dev);

	for (uint16_t row = 0; row < config->height; row++) {
		uint8_t *line = ed047_line_buf[data->cur_line];

		memset(line, 0, tx_bytes);
		memset(line, fill_byte, line_bytes);
		ed047_line_finish(line, tx_bytes);
		ed047_output_row_timed(dev, row_time_us);

		if ((row & 0x3FU) == 0U) {
			k_yield();
		}
	}

	ed047_flush_row_timed(dev, row_time_us);
	ed047_end_frame(dev);
}

/*
 * Pack one MONO01 row (MSB first, 0 = black) into ED047 2-bit line bytes.
 * Black is 0x1. White is 0x0 (no-op) unless drive_white is set, in which
 * case white is 0x2 so a later frame can erase pixels that moved. Four
 * pixels per output byte; the low pair is the leftmost pixel.
 */
static void ed047_pack_mono_row(const uint8_t *mono, uint16_t width_px, uint8_t *dst,
				uint16_t dst_bytes, bool drive_white)
{
	memset(dst, 0, dst_bytes);

	for (uint16_t x = 0; x < width_px; x++) {
		const uint8_t bit = mono[x / 8U] & (uint8_t)BIT(7U - (x % 8U));
		uint8_t code = 0x1U;
		const uint16_t byte_i = x / 4U;
		const uint8_t shift = (uint8_t)(2U * (x % 4U));

		if (bit != 0U) {
			code = drive_white ? 0x2U : 0x0U;
		}

		if (byte_i < dst_bytes) {
			dst[byte_i] |= (uint8_t)(code << shift);
		}
	}
}

static void ed047_output_frame_mono(const struct device *dev, const uint8_t *fb,
				    uint16_t row_time_us, bool drive_white)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;
	const uint16_t line_bytes = ED047TC1_BYTES_PER_LINE(config->width);
	const uint16_t tx_bytes = ED047TC1_BYTES_PER_LINE(config->width + ED047_LINE_PAD_PX);
	const uint16_t mono_stride = DIV_ROUND_UP(config->width, 8U);

	ed047_start_frame(dev);

	for (uint16_t y = 0; y < config->height; y++) {
		uint8_t *line = ed047_line_buf[data->cur_line];

		memset(line, 0, tx_bytes);
		ed047_pack_mono_row(fb + ((size_t)y * mono_stride), config->width, line,
				    line_bytes, drive_white);
		ed047_line_finish(line, tx_bytes);
		ed047_output_row_timed(dev, row_time_us);

		if ((y & 0x3FU) == 0U) {
			k_yield();
		}
	}

	ed047_flush_row_timed(dev, row_time_us);
	ed047_end_frame(dev);
}

static int ed047_power_on(const struct device *dev)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;

	if (data->powered) {
		return 0;
	}

	/* LilyGO epd_poweron: VNEG then VPOS, both stay enabled for updates. */
	data->cfg.ep_scan_direction = 1;
	data->cfg.power_disable = 0;
	ed047_push_cfg(dev);
	k_busy_wait(100);

	data->cfg.neg_power_enable = 1;
	ed047_push_cfg(dev);
	k_busy_wait(500);

	data->cfg.pos_power_enable = 1;
	ed047_push_cfg(dev);
	k_busy_wait(100);

	data->cfg.ep_stv = 1;
	ed047_push_cfg(dev);
	ed047_gpio_write(&config->sth, 1);

	data->powered = true;
	return 0;
}

static int ed047_power_off(const struct device *dev)
{
	struct ed047tc1_data *data = dev->data;

	if (!data->powered) {
		return 0;
	}

	data->cfg.pos_power_enable = 0;
	ed047_push_cfg(dev);
	k_busy_wait(10);

	data->cfg.neg_power_enable = 0;
	ed047_push_cfg(dev);
	k_busy_wait(100);

	data->cfg.power_disable = 1;
	data->cfg.ep_stv = 0;
	data->cfg.ep_mode = 0;
	data->cfg.ep_output_enable = 0;
	data->cfg.ep_latch_enable = 0;
	ed047_push_cfg(dev);

	data->powered = false;
	return 0;
}

static int ed047_push_fill(const struct device *dev, uint8_t fill_byte, uint8_t frames)
{
	int ret = ed047_power_on(dev);

	if (ret != 0) {
		return ret;
	}

	for (uint8_t f = 0; f < frames; f++) {
		ed047_output_frame_fill(dev, fill_byte, ED047_CKV_HIGH_US);
	}

	return 0;
}

static int ed047_clear(const struct device *dev, bool to_white)
{
	int ret;

	LOG_INF("clear %s", to_white ? "white" : "black");

	ret = ed047_power_on(dev);
	if (ret != 0) {
		return ret;
	}

	if (to_white) {
		/* LilyGO epd_clear_area_cycles(4, 50): dark then white phases. */
		for (uint8_t c = 0; c < ED047_CLEAR_CYCLES; c++) {
			ret = ed047_push_fill(dev, ED047_DARK_BYTE, ED047_FRAMES_PER_PHASE);
			if (ret != 0) {
				return ret;
			}
			ret = ed047_push_fill(dev, ED047_CLEAR_BYTE, ED047_FRAMES_PER_PHASE);
			if (ret != 0) {
				return ret;
			}
		}
	} else {
		/* screen_repair-style solid dark. */
		ret = ed047_push_fill(dev, ED047_DARK_BYTE, ED047_DARK_FRAMES);
		if (ret != 0) {
			return ret;
		}
	}

	return ed047_power_off(dev);
}

static int ed047_draw_mono_quick(const struct device *dev, const uint8_t *fb)
{
	int ret;

	LOG_INF("draw mono framebuffer (quick)");

	ret = ed047_power_on(dev);
	if (ret != 0) {
		return ret;
	}

	for (uint8_t f = 0U; f < ED047_QUICK_FRAMES; f++) {
		ed047_output_frame_mono(dev, fb, ED047_CKV_HIGH_US, true);
	}

	return ed047_power_off(dev);
}

static int ed047_draw_mono(const struct device *dev, const uint8_t *fb)
{
	struct ed047tc1_data *data = dev->data;
	int ret;

	if (IS_ENABLED(CONFIG_ED047TC1_QUICK_REDRAW) && data->content_drawn) {
		return ed047_draw_mono_quick(dev, fb);
	}

	LOG_INF("draw mono framebuffer");

	ret = ed047_power_on(dev);
	if (ret != 0) {
		return ret;
	}

	/*
	 * Stabilize the panel to a known white background first, then drive
	 * mono content with a varying row-time sequence.
	 */
	for (uint8_t c = 0U; c < ED047_CLEAR_CYCLES; c++) {
		ret = ed047_push_fill(dev, ED047_DARK_BYTE, ED047_FRAMES_PER_PHASE);
		if (ret != 0) {
			return ret;
		}
		ret = ed047_push_fill(dev, ED047_CLEAR_BYTE, ED047_FRAMES_PER_PHASE);
		if (ret != 0) {
			return ret;
		}
	}

	for (uint8_t f = 0; f < ED047_MONO_TIMING_STEPS; f++) {
		ed047_output_frame_mono(dev, fb, ed047_mono_row_time_us[f], false);
	}

	/* Keep previous behavior as a fallback settling pass. */
	for (uint8_t f = 0U; f < (ED047_DRAW_FRAMES - ED047_MONO_TIMING_STEPS); f++) {
		ed047_output_frame_mono(dev, fb, ED047_CKV_HIGH_US, false);
	}

	if (IS_ENABLED(CONFIG_ED047TC1_QUICK_REDRAW)) {
		data->content_drawn = true;
	}

	return ed047_power_off(dev);
}

static int ed047_blanking_on(const struct device *dev)
{
	struct ed047tc1_data *data = dev->data;

	data->blanking_on = true;
	return ed047_power_off(dev);
}

static int ed047_blanking_off(const struct device *dev)
{
	struct ed047tc1_data *data = dev->data;
	int ret;

	ret = ed047_power_on(dev);
	if (ret != 0) {
		return ret;
	}

	data->blanking_on = false;
	return 0;
}

static void ed047_get_capabilities(const struct device *dev,
				   struct display_capabilities *caps)
{
	const struct ed047tc1_config *config = dev->config;

	memset(caps, 0, sizeof(*caps));
	caps->x_resolution = config->width;
	caps->y_resolution = config->height;
	caps->supported_pixel_formats = PIXEL_FORMAT_MONO01;
	caps->current_pixel_format = PIXEL_FORMAT_MONO01;
	caps->screen_info = SCREEN_INFO_MONO_MSB_FIRST | SCREEN_INFO_EPD;
}

static int ed047_set_pixel_format(const struct device *dev,
				  const enum display_pixel_format format)
{
	ARG_UNUSED(dev);

	if (format != PIXEL_FORMAT_MONO01) {
		return -ENOTSUP;
	}

	return 0;
}

static int ed047_write(const struct device *dev, const uint16_t x, const uint16_t y,
		       const struct display_buffer_descriptor *desc, const void *buf)
{
	const struct ed047tc1_config *config = dev->config;
	const uint8_t *src = buf;
	bool all_white = true;
	bool all_black = true;
	size_t nbytes;

	if ((desc == NULL) || (buf == NULL)) {
		return -EINVAL;
	}

	if ((x != 0U) || (y != 0U) || (desc->width != config->width) ||
	    (desc->height != config->height)) {
		return -ENOTSUP;
	}

	nbytes = DIV_ROUND_UP(config->width, 8) * config->height;
	for (size_t i = 0; i < nbytes; i++) {
		if (src[i] != 0xFFU) {
			all_white = false;
		}
		if (src[i] != 0x00U) {
			all_black = false;
		}
	}

	if (all_white) {
		return ed047_clear(dev, true);
	}
	if (all_black) {
		return ed047_clear(dev, false);
	}

	return ed047_draw_mono(dev, src);
}

static DEVICE_API(display, ed047tc1_driver_api) = {
	.blanking_on = ed047_blanking_on,
	.blanking_off = ed047_blanking_off,
	.write = ed047_write,
	.get_capabilities = ed047_get_capabilities,
	.set_pixel_format = ed047_set_pixel_format,
};

static int ed047tc1_init(const struct device *dev)
{
	const struct ed047tc1_config *config = dev->config;
	struct ed047tc1_data *data = dev->data;
	int ret;
	const struct gpio_dt_spec *all_gpios[] = {
		&config->cfg_data, &config->cfg_clock, &config->cfg_strobe,
		&config->ckv,      &config->sth,       &config->ckh,
		&config->data[0],  &config->data[1],   &config->data[2],
		&config->data[3],  &config->data[4],   &config->data[5],
		&config->data[6],  &config->data[7],
	};

	if (config->width > ED047_MAX_WIDTH) {
		LOG_ERR("width %u exceeds %u", config->width, ED047_MAX_WIDTH);
		return -EINVAL;
	}

	for (size_t i = 0; i < ARRAY_SIZE(all_gpios); i++) {
		if (!gpio_is_ready_dt(all_gpios[i])) {
			LOG_ERR("GPIO %u not ready", (unsigned int)i);
			return -ENODEV;
		}
	}

	for (size_t i = 0; i < ARRAY_SIZE(all_gpios); i++) {
		ret = gpio_pin_configure_dt(all_gpios[i], GPIO_OUTPUT_INACTIVE);

		if (ret != 0) {
			LOG_ERR("configure GPIO %u failed: %d", (unsigned int)i, ret);
			return ret;
		}
	}

	memset(&data->cfg, 0, sizeof(data->cfg));
	data->cfg.power_disable = 1;
	data->cfg.ep_stv = 1;
	data->cfg.ep_scan_direction = 1;
	data->blanking_on = true;
	data->powered = false;

	ed047_push_cfg(dev);
	ed047_gpio_write(&config->ckh, 1);
	ed047_gpio_write(&config->sth, 1);

	ret = ed047_i2s_init(config);
	if (ret != 0) {
		LOG_ERR("data bus init failed: %d", ret);
		return ret;
	}

	LOG_INF("ED047TC1 %ux%u (%s data bus)", config->width, config->height,
		((IS_ENABLED(CONFIG_SOC_SERIES_ESP32) && ED047_USE_ESP32_I2S) ? "I2S1 DMA" :
										   "GPIO"));
	return 0;
}

#define ED047TC1_DATA_GPIO(n, idx) GPIO_DT_SPEC_INST_GET_BY_IDX(n, data_gpios, idx)

#define ED047TC1_DEFINE(n)                                                                         \
	static const struct ed047tc1_config ed047tc1_cfg_##n = {                                   \
		.cfg_data = GPIO_DT_SPEC_INST_GET(n, cfg_data_gpios),                              \
		.cfg_clock = GPIO_DT_SPEC_INST_GET(n, cfg_clock_gpios),                            \
		.cfg_strobe = GPIO_DT_SPEC_INST_GET(n, cfg_strobe_gpios),                          \
		.ckv = GPIO_DT_SPEC_INST_GET(n, ckv_gpios),                                        \
		.sth = GPIO_DT_SPEC_INST_GET(n, sth_gpios),                                        \
		.ckh = GPIO_DT_SPEC_INST_GET(n, ckh_gpios),                                        \
		.data = {                                                                          \
			ED047TC1_DATA_GPIO(n, 0),                                                  \
			ED047TC1_DATA_GPIO(n, 1),                                                  \
			ED047TC1_DATA_GPIO(n, 2),                                                  \
			ED047TC1_DATA_GPIO(n, 3),                                                  \
			ED047TC1_DATA_GPIO(n, 4),                                                  \
			ED047TC1_DATA_GPIO(n, 5),                                                  \
			ED047TC1_DATA_GPIO(n, 6),                                                  \
			ED047TC1_DATA_GPIO(n, 7),                                                  \
		},                                                                                 \
		.width = DT_INST_PROP(n, width),                                                   \
		.height = DT_INST_PROP(n, height),                                                 \
	};                                                                                         \
	static struct ed047tc1_data ed047tc1_data_##n;                                             \
	DEVICE_DT_INST_DEFINE(n, ed047tc1_init, NULL, &ed047tc1_data_##n, &ed047tc1_cfg_##n,       \
			      POST_KERNEL, CONFIG_DISPLAY_INIT_PRIORITY, &ed047tc1_driver_api);

DT_INST_FOREACH_STATUS_OKAY(ED047TC1_DEFINE)
