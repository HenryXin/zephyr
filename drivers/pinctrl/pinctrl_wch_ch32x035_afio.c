/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT wch_ch32x035_afio

#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/pinctrl.h>
#include <zephyr/sys/util.h>
#include <zephyr/dt-bindings/pinctrl/ch32x035-pinctrl.h>

#include <hal_ch32fun.h>

static GPIO_TypeDef *const wch_afio_pinctrl_regs[] = {
	(GPIO_TypeDef *)DT_REG_ADDR(DT_NODELABEL(gpioa)),
	(GPIO_TypeDef *)DT_REG_ADDR(DT_NODELABEL(gpiob)),
	(GPIO_TypeDef *)DT_REG_ADDR(DT_NODELABEL(gpioc)),
};

static void wch_afio_write_cfg(GPIO_TypeDef *regs, uint8_t pin, uint8_t cfg)
{
	if (pin < 8U) {
		regs->CFGLR = (regs->CFGLR & ~(0x0FU << (pin * 4U))) | ((uint32_t)cfg << (pin * 4U));
	} else if (pin < 16U) {
		uint8_t shift = (pin - 8U) * 4U;

		regs->CFGHR = (regs->CFGHR & ~(0x0FU << shift)) | ((uint32_t)cfg << shift);
	} else {
		uint8_t shift = (pin - 16U) * 4U;

		regs->CFGXR = (regs->CFGXR & ~(0x0FU << shift)) | ((uint32_t)cfg << shift);
	}
}

static void wch_afio_write_level(GPIO_TypeDef *regs, uint8_t pin, bool high)
{
	if (pin < 16U) {
		if (high) {
			regs->BSHR = BIT(pin);
		} else {
			regs->BCR = BIT(pin);
		}
	} else if (high) {
		regs->BSXR = BIT(pin - 16U);
	} else {
		regs->BCR = BIT(pin);
	}
}

int pinctrl_configure_pins(const pinctrl_soc_pin_t *pins, uint8_t pin_cnt, uintptr_t reg)
{
	int i;

	ARG_UNUSED(reg);

	for (i = 0; i < pin_cnt; i++, pins++) {
		uint8_t port = FIELD_GET(CH32X035_PINCTRL_PORT_MASK, pins->config);
		uint8_t pin = FIELD_GET(CH32X035_PINCTRL_PIN_MASK, pins->config);
		GPIO_TypeDef *regs = wch_afio_pinctrl_regs[port];
		uint8_t cfg;

		if (pins->output_high || pins->output_low) {
			cfg = pins->slew_rate + 1U;
			if (pins->drive_open_drain) {
				cfg |= BIT(2);
			}
			/* Alternate-function output. */
			cfg |= BIT(3);
		} else if (pins->bias_pull_up || pins->bias_pull_down) {
			cfg = GPIO_CFGLR_IN_PUPD;
		} else {
			cfg = GPIO_CFGLR_IN_FLOAT;
		}

		wch_afio_write_cfg(regs, pin, cfg);

		if (pins->output_high) {
			wch_afio_write_level(regs, pin, true);
		} else if (pins->output_low) {
			wch_afio_write_level(regs, pin, false);
		} else if (pins->bias_pull_up) {
			wch_afio_write_level(regs, pin, true);
		} else if (pins->bias_pull_down) {
			wch_afio_write_level(regs, pin, false);
		}
	}

	return 0;
}

static int pinctrl_clock_init(void)
{
	const struct device *clock_dev = DEVICE_DT_GET(DT_INST_CLOCKS_CTLR(0));
	uint8_t clock_id = DT_INST_CLOCKS_CELL(0, id);

	return clock_control_on(clock_dev, (clock_control_subsys_t *)(uintptr_t)clock_id);
}

SYS_INIT(pinctrl_clock_init, PRE_KERNEL_1, 0);
