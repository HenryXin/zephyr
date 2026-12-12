/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <stdint.h>

#include <zephyr/arch/cpu.h>
#include <zephyr/drivers/pinctrl.h>
#include <zephyr/sys/sys_io.h>
#include <soc.h>

static void pinctrl_at32_configure_pin(pinctrl_soc_pin_t pin_cfg)
{
	uint32_t pin = (pin_cfg >> AT32_PIN_POS) & AT32_PIN_MSK;
	uint32_t port = (pin_cfg >> AT32_PORT_POS) & AT32_PORT_MSK;
	uint32_t mode = (pin_cfg >> AT32_MODE_POS) & AT32_MODE_MSK;
	uint32_t remap_reg = (pin_cfg >> AT32_REMAP_REG_POS) & AT32_REMAP_REG_MSK;
	uint32_t gpio_base = AT32_GPIOA_BASE + (port * AT32_GPIO_STEP);
	uint32_t cfg_reg;
	uint32_t shift;
	uint32_t nibble;
	uint32_t val;

	/* Enable IOMUX and GPIO port clocks in CRM_APB2EN */
	val = sys_read32(AT32_CRM_BASE + AT32_CRM_APB2EN_OFFSET);
	val |= BIT(0) | BIT(port + 2U);
	sys_write32(val, AT32_CRM_BASE + AT32_CRM_APB2EN_OFFSET);

	/* Apply IOMUX remap if requested */
	if (remap_reg != 0U) {
		uint32_t remap_bit = (pin_cfg >> AT32_REMAP_BIT_POS) & AT32_REMAP_BIT_MSK;
		uint32_t remap_len = (pin_cfg >> AT32_REMAP_LEN_POS) & AT32_REMAP_LEN_MSK;
		uint32_t remap_val = (pin_cfg >> AT32_REMAP_VAL_POS) & AT32_REMAP_VAL_MSK;
		uint32_t mask = (BIT(remap_len + 1U) - 1U) << remap_bit;
		uint32_t reg_addr = AT32_IOMUX_BASE + (remap_reg * 4U);

		val = sys_read32(reg_addr);
		val = (val & ~mask) | ((remap_val << remap_bit) & mask);
		sys_write32(val, reg_addr);
	}

	if (mode == AT32_MODE_ANALOG) {
		nibble = 0x0U;
	} else if (mode == AT32_MODE_INPUT) {
		uint32_t pupd = AT32_PINCFG_PUPD_GET(pin_cfg);

		if (pupd == AT32_PUPD_PULLUP) {
			nibble = 0x8U;
			sys_write32(BIT(pin), gpio_base + AT32_GPIO_SCR_OFFSET);
		} else if (pupd == AT32_PUPD_PULLDOWN) {
			nibble = 0x8U;
			sys_write32(BIT(pin), gpio_base + AT32_GPIO_CLR_OFFSET);
		} else {
			nibble = 0x4U;
		}
	} else {
		/* AT32_MODE_MUX: bit3=1 (MUX), bit2=OD, bits[1:0]=drive (1=stronger, 2=moderate) */
		uint32_t drv = (AT32_PINCFG_DRV_GET(pin_cfg) != 0U) ? 0x1U : 0x2U;
		uint32_t od = (AT32_PINCFG_OD_GET(pin_cfg) != 0U) ? 0x4U : 0x0U;

		nibble = 0x8U | od | drv;
	}

	if (pin < 8U) {
		cfg_reg = gpio_base + AT32_GPIO_CFGLR_OFFSET;
		shift = pin * 4U;
	} else {
		cfg_reg = gpio_base + AT32_GPIO_CFGHR_OFFSET;
		shift = (pin - 8U) * 4U;
	}

	val = sys_read32(cfg_reg);
	val &= ~(0xFU << shift);
	val |= (nibble << shift);
	sys_write32(val, cfg_reg);
}

int pinctrl_configure_pins(const pinctrl_soc_pin_t *pins, uint8_t pin_cnt, uintptr_t reg)
{
	ARG_UNUSED(reg);

	for (uint8_t i = 0U; i < pin_cnt; i++) {
		pinctrl_at32_configure_pin(pins[i]);
	}

	return 0;
}
