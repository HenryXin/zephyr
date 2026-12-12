/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT artery_at32_crm

#include <errno.h>
#include <stdint.h>

#include <zephyr/arch/cpu.h>
#include <zephyr/device.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/dt-bindings/clock/at32f403a-clocks.h>
#include <zephyr/sys/sys_io.h>
#include <soc.h>

#define AT32_HICK_DEFAULT_FREQ 8000000U

struct clock_control_at32_config {
	uint32_t base;
	uint32_t hext_freq;
};

static uint32_t at32_crm_get_sclk_freq(const struct clock_control_at32_config *cfg)
{
	uint32_t crm_cfg = sys_read32(cfg->base + AT32_CRM_CFG_OFFSET);
	uint32_t sclk_sts = (crm_cfg & AT32_CRM_CFG_SCLKSTS_MSK) >> AT32_CRM_CFG_SCLKSTS_POS;

	if (sclk_sts == AT32_CRM_SCLK_HICK) {
		uint32_t misc1 = sys_read32(cfg->base + AT32_CRM_MISC1_OFFSET);
		uint32_t misc3 = sys_read32(cfg->base + AT32_CRM_MISC3_OFFSET);

		if (((misc3 & AT32_CRM_MISC3_HICK_TO_SCLK) != 0U) &&
		    ((misc1 & AT32_CRM_MISC1_HICKDIV) != 0U)) {
			return AT32_HICK_DEFAULT_FREQ * 6U;
		}
		return AT32_HICK_DEFAULT_FREQ;
	}

	if (sclk_sts == AT32_CRM_SCLK_HEXT) {
		return cfg->hext_freq;
	}

	if (sclk_sts == AT32_CRM_SCLK_PLL) {
		uint32_t mult_l =
			(crm_cfg & AT32_CRM_CFG_PLLMULT_L_MSK) >> AT32_CRM_CFG_PLLMULT_L_POS;
		uint32_t mult_h =
			(crm_cfg & AT32_CRM_CFG_PLLMULT_H_MSK) >> AT32_CRM_CFG_PLLMULT_H_POS;
		uint32_t mult;

		if ((mult_h != 0U) || (mult_l == 15U)) {
			mult = mult_l + (16U * mult_h) + 1U;
		} else {
			mult = mult_l + 2U;
		}

		if ((crm_cfg & AT32_CRM_CFG_PLLRCS) == 0U) {
			return (AT32_HICK_DEFAULT_FREQ >> 1U) * mult;
		}

		if ((crm_cfg & AT32_CRM_CFG_PLLHEXTDIV) != 0U) {
			uint32_t misc3 = sys_read32(cfg->base + AT32_CRM_MISC3_OFFSET);
			uint32_t hext_prediv = (misc3 & AT32_CRM_MISC3_HEXTDIV_MSK) >>
					       AT32_CRM_MISC3_HEXTDIV_POS;

			return (cfg->hext_freq / (hext_prediv + 2U)) * mult;
		}

		return cfg->hext_freq * mult;
	}

	return AT32_HICK_DEFAULT_FREQ;
}

static int clock_control_at32_on(const struct device *dev, clock_control_subsys_t sys)
{
	const struct clock_control_at32_config *cfg = dev->config;
	uint32_t clkid = *(const uint32_t *)sys;
	uint32_t reg_off = (clkid >> 6U) & 0xFFU;
	uint32_t bit = clkid & 0x3FU;
	uint32_t val;

	if ((reg_off != AT32_CRM_AHBEN_OFFSET) && (reg_off != AT32_CRM_APB2EN_OFFSET) &&
	    (reg_off != AT32_CRM_APB1EN_OFFSET)) {
		return -EINVAL;
	}

	val = sys_read32(cfg->base + reg_off);
	val |= BIT(bit);
	sys_write32(val, cfg->base + reg_off);

	return 0;
}

static int clock_control_at32_off(const struct device *dev, clock_control_subsys_t sys)
{
	const struct clock_control_at32_config *cfg = dev->config;
	uint32_t clkid = *(const uint32_t *)sys;
	uint32_t reg_off = (clkid >> 6U) & 0xFFU;
	uint32_t bit = clkid & 0x3FU;
	uint32_t val;

	if ((reg_off != AT32_CRM_AHBEN_OFFSET) && (reg_off != AT32_CRM_APB2EN_OFFSET) &&
	    (reg_off != AT32_CRM_APB1EN_OFFSET)) {
		return -EINVAL;
	}

	val = sys_read32(cfg->base + reg_off);
	val &= ~BIT(bit);
	sys_write32(val, cfg->base + reg_off);

	return 0;
}

static int clock_control_at32_get_rate(const struct device *dev, clock_control_subsys_t sys,
				       uint32_t *rate)
{
	static const uint8_t ahb_div_shift[16] = {
		0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 2U, 3U, 4U, 6U, 7U, 8U, 9U
	};
	static const uint8_t apb_div_shift[8] = { 0U, 0U, 0U, 0U, 1U, 2U, 3U, 4U };

	const struct clock_control_at32_config *cfg = dev->config;
	uint32_t clkid = *(const uint32_t *)sys;
	uint32_t reg_off = (clkid >> 6U) & 0xFFU;
	uint32_t crm_cfg = sys_read32(cfg->base + AT32_CRM_CFG_OFFSET);
	uint32_t sclk = at32_crm_get_sclk_freq(cfg);
	uint32_t ahb_div = (crm_cfg & AT32_CRM_CFG_AHBDIV_MSK) >> AT32_CRM_CFG_AHBDIV_POS;
	uint32_t ahb_freq = sclk >> ahb_div_shift[ahb_div];

	if (rate == NULL) {
		return -EINVAL;
	}

	if (reg_off == AT32_CRM_AHBEN_OFFSET) {
		*rate = ahb_freq;
		return 0;
	}

	if (reg_off == AT32_CRM_APB2EN_OFFSET) {
		uint32_t apb2_div =
			(crm_cfg & AT32_CRM_CFG_APB2DIV_MSK) >> AT32_CRM_CFG_APB2DIV_POS;

		*rate = ahb_freq >> apb_div_shift[apb2_div];
		return 0;
	}

	if (reg_off == AT32_CRM_APB1EN_OFFSET) {
		uint32_t apb1_div =
			(crm_cfg & AT32_CRM_CFG_APB1DIV_MSK) >> AT32_CRM_CFG_APB1DIV_POS;

		*rate = ahb_freq >> apb_div_shift[apb1_div];
		return 0;
	}

	return -EINVAL;
}

static DEVICE_API(clock_control, clock_control_at32_api) = {
	.on = clock_control_at32_on,
	.off = clock_control_at32_off,
	.get_rate = clock_control_at32_get_rate,
};

static const struct clock_control_at32_config clock_control_at32_cfg = {
	.base = DT_INST_REG_ADDR(0),
	.hext_freq = DT_INST_PROP(0, hext_frequency),
};

DEVICE_DT_INST_DEFINE(0, NULL, NULL, NULL, &clock_control_at32_cfg, PRE_KERNEL_1,
		      CONFIG_CLOCK_CONTROL_INIT_PRIORITY, &clock_control_at32_api);
