/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT artery_at32_gpio

#include <errno.h>
#include <stdint.h>

#include <zephyr/arch/cpu.h>
#include <zephyr/device.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_utils.h>
#include <zephyr/irq.h>
#include <zephyr/sys/sys_io.h>
#include <soc.h>

struct gpio_at32_config {
	struct gpio_driver_config common;
	uint32_t base;
	const struct device *clock_dev;
	uint32_t clkid;
};

struct gpio_at32_data {
	struct gpio_driver_data common;
};

static int gpio_at32_pin_configure(const struct device *dev, gpio_pin_t pin, gpio_flags_t flags)
{
	const struct gpio_at32_config *cfg = dev->config;
	uint32_t cfg_reg;
	uint32_t shift;
	uint32_t nibble;
	uint32_t val;
	unsigned int key;

	if (pin >= 16U) {
		return -EINVAL;
	}

	if ((flags & GPIO_SINGLE_ENDED) != 0U) {
		if ((flags & GPIO_LINE_OPEN_DRAIN) == 0U) {
			return -ENOTSUP;
		}
	}

	if ((flags & GPIO_OUTPUT) != 0U) {
		if ((flags & GPIO_OUTPUT_INIT_HIGH) != 0U) {
			sys_write32(BIT(pin), cfg->base + AT32_GPIO_SCR_OFFSET);
		} else if ((flags & GPIO_OUTPUT_INIT_LOW) != 0U) {
			sys_write32(BIT(pin), cfg->base + AT32_GPIO_CLR_OFFSET);
		}

		if ((flags & GPIO_OPEN_DRAIN) != 0U) {
			nibble = 0x5U;
		} else {
			nibble = 0x1U;
		}
	} else if ((flags & GPIO_INPUT) != 0U) {
		if ((flags & GPIO_PULL_UP) != 0U) {
			nibble = 0x8U;
			sys_write32(BIT(pin), cfg->base + AT32_GPIO_SCR_OFFSET);
		} else if ((flags & GPIO_PULL_DOWN) != 0U) {
			nibble = 0x8U;
			sys_write32(BIT(pin), cfg->base + AT32_GPIO_CLR_OFFSET);
		} else {
			nibble = 0x4U;
		}
	} else {
		nibble = 0x0U;
	}

	if (pin < 8U) {
		cfg_reg = cfg->base + AT32_GPIO_CFGLR_OFFSET;
		shift = pin * 4U;
	} else {
		cfg_reg = cfg->base + AT32_GPIO_CFGHR_OFFSET;
		shift = (pin - 8U) * 4U;
	}

	key = irq_lock();
	val = sys_read32(cfg_reg);
	val &= ~(0xFU << shift);
	val |= (nibble << shift);
	sys_write32(val, cfg_reg);
	irq_unlock(key);

	return 0;
}

static int gpio_at32_port_get_raw(const struct device *dev, gpio_port_value_t *value)
{
	const struct gpio_at32_config *cfg = dev->config;

	*value = (gpio_port_value_t)(sys_read32(cfg->base + AT32_GPIO_IDT_OFFSET) & 0xFFFFU);

	return 0;
}

static int gpio_at32_port_set_masked_raw(const struct device *dev, gpio_port_pins_t mask,
					 gpio_port_value_t value)
{
	const struct gpio_at32_config *cfg = dev->config;
	unsigned int key;
	uint32_t odt;

	key = irq_lock();
	odt = sys_read32(cfg->base + AT32_GPIO_ODT_OFFSET);
	odt = (odt & ~(mask & 0xFFFFU)) | (value & mask & 0xFFFFU);
	sys_write32(odt, cfg->base + AT32_GPIO_ODT_OFFSET);
	irq_unlock(key);

	return 0;
}

static int gpio_at32_port_set_bits_raw(const struct device *dev, gpio_port_pins_t pins)
{
	const struct gpio_at32_config *cfg = dev->config;

	sys_write32(pins & 0xFFFFU, cfg->base + AT32_GPIO_SCR_OFFSET);

	return 0;
}

static int gpio_at32_port_clear_bits_raw(const struct device *dev, gpio_port_pins_t pins)
{
	const struct gpio_at32_config *cfg = dev->config;

	sys_write32(pins & 0xFFFFU, cfg->base + AT32_GPIO_CLR_OFFSET);

	return 0;
}

static int gpio_at32_port_toggle_bits(const struct device *dev, gpio_port_pins_t pins)
{
	const struct gpio_at32_config *cfg = dev->config;
	unsigned int key;
	uint32_t odt;

	key = irq_lock();
	odt = sys_read32(cfg->base + AT32_GPIO_ODT_OFFSET);
	odt ^= (pins & 0xFFFFU);
	sys_write32(odt, cfg->base + AT32_GPIO_ODT_OFFSET);
	irq_unlock(key);

	return 0;
}

static int gpio_at32_pin_interrupt_configure(const struct device *dev, gpio_pin_t pin,
					     enum gpio_int_mode mode, enum gpio_int_trig trig)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(pin);
	ARG_UNUSED(mode);
	ARG_UNUSED(trig);

	return -ENOTSUP;
}

static DEVICE_API(gpio, gpio_at32_api) = {
	.pin_configure = gpio_at32_pin_configure,
	.port_get_raw = gpio_at32_port_get_raw,
	.port_set_masked_raw = gpio_at32_port_set_masked_raw,
	.port_set_bits_raw = gpio_at32_port_set_bits_raw,
	.port_clear_bits_raw = gpio_at32_port_clear_bits_raw,
	.port_toggle_bits = gpio_at32_port_toggle_bits,
	.pin_interrupt_configure = gpio_at32_pin_interrupt_configure,
};

static int gpio_at32_init(const struct device *dev)
{
	const struct gpio_at32_config *cfg = dev->config;

	if (!device_is_ready(cfg->clock_dev)) {
		return -ENODEV;
	}

	return clock_control_on(cfg->clock_dev, (clock_control_subsys_t)&cfg->clkid);
}

#define GPIO_AT32_INIT(n)                                                                          \
	static const struct gpio_at32_config gpio_at32_cfg_##n = {                                 \
		.common = GPIO_COMMON_CONFIG_FROM_DT_INST(n),                                      \
		.base = DT_INST_REG_ADDR(n),                                                       \
		.clock_dev = DEVICE_DT_GET(DT_INST_CLOCKS_CTLR(n)),                                \
		.clkid = DT_INST_CLOCKS_CELL(n, id),                                               \
	};                                                                                         \
	static struct gpio_at32_data gpio_at32_data_##n;                                           \
	DEVICE_DT_INST_DEFINE(n, gpio_at32_init, NULL, &gpio_at32_data_##n, &gpio_at32_cfg_##n,   \
			      PRE_KERNEL_1, CONFIG_GPIO_INIT_PRIORITY, &gpio_at32_api);

DT_INST_FOREACH_STATUS_OKAY(GPIO_AT32_INIT)
