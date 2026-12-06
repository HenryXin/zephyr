/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT nxp_lpc111x_gpio

#include <zephyr/arch/cpu.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_utils.h>
#include <zephyr/irq.h>
#include <zephyr/sys/sys_io.h>

/*
 * UM10398 Rev. 12.4, chapter 12. Register offsets are from the port base
 * (port 0 at 0x50000000, then one port every 0x10000).
 */
#define LPC111X_GPIO_DATA_ALL 0x3FFCU
#define LPC111X_GPIO_DIR      0x8000U
#define LPC111X_GPIO_IS       0x8004U
#define LPC111X_GPIO_IBE      0x8008U
#define LPC111X_GPIO_IEV      0x800CU
#define LPC111X_GPIO_IE       0x8010U
#define LPC111X_GPIO_MIS      0x8018U
#define LPC111X_GPIO_IC       0x801CU

/* UM10398 Table 21. SYSAHBCLKCTRL at SYSCON + 0x080. */
#define LPC111X_SYSCON_AHBCLKCTRL 0x080U
#define LPC111X_AHB_GPIO          BIT(6)
#define LPC111X_AHB_IOCON         BIT(16)

/* UM10398 chapter 7. FUNC is bits 2:0, MODE is bits 4:3, OD is bit 10. */
#define LPC111X_IOCON_FUNC_MASK 0x7U
#define LPC111X_IOCON_MODE_SHIFT 3U
#define LPC111X_IOCON_MODE_MASK (0x3U << LPC111X_IOCON_MODE_SHIFT)
#define LPC111X_IOCON_OD        BIT(10)
#define LPC111X_IOCON_I2CMODE_SHIFT 8U
#define LPC111X_IOCON_I2C_STANDARD_IO 0x1U

/*
 * UM10398 Table 56, LPC1100L IOCON offsets. 0xFFFF marks a pin that the
 * LQFP48 map does not implement.
 */
static const uint16_t lpc111x_iocon_off[4][12] = {
	{ 0x00CU, 0x010U, 0x01CU, 0x02CU, 0x030U, 0x034U,
	  0x04CU, 0x050U, 0x060U, 0x064U, 0x068U, 0x074U },
	{ 0x078U, 0x07CU, 0x080U, 0x090U, 0x094U, 0x0A0U,
	  0x0A4U, 0x0A8U, 0x014U, 0x038U, 0x06CU, 0x098U },
	{ 0x008U, 0x028U, 0x05CU, 0x08CU, 0x040U, 0x044U,
	  0x000U, 0x020U, 0x024U, 0x054U, 0x058U, 0x070U },
	{ 0x084U, 0x088U, 0x09CU, 0x0ACU, 0x03CU, 0x048U,
	  0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU },
};

struct gpio_lpc111x_config {
	struct gpio_driver_config common;
	uintptr_t base;
	uintptr_t syscon;
	uintptr_t iocon;
	uint8_t port;
	uint8_t ngpios;
};

struct gpio_lpc111x_data {
	struct gpio_driver_data common;
	sys_slist_t callbacks;
	uint32_t edge_mask;
};

static void lpc111x_ahb_enable(uintptr_t syscon, uint32_t mask)
{
	uint32_t val = sys_read32(syscon + LPC111X_SYSCON_AHBCLKCTRL);

	sys_write32(val | mask, syscon + LPC111X_SYSCON_AHBCLKCTRL);
}

static void lpc111x_gpio_masked_write(uintptr_t base, uint32_t mask, uint32_t value)
{
	/*
	 * UM10398 12.4.1: address bits 13:2 are the write mask. A pin is
	 * updated only when its mask bit is set.
	 */
	sys_write32(value, base + ((mask & 0xFFFU) << 2));
}

static int lpc111x_iocon_offset(const struct gpio_lpc111x_config *config, gpio_pin_t pin,
				uint16_t *offset)
{
	if (pin >= config->ngpios || config->port > 3U) {
		return -EINVAL;
	}

	*offset = lpc111x_iocon_off[config->port][pin];
	if (*offset == 0xFFFFU) {
		return -EINVAL;
	}

	return 0;
}

static int gpio_lpc111x_pin_configure(const struct device *port, gpio_pin_t pin,
				      gpio_flags_t flags)
{
	const struct gpio_lpc111x_config *config = port->config;
	uint16_t offset;
	uint32_t reg;
	uint32_t mode;
	uint32_t dir;
	int ret;

	ret = lpc111x_iocon_offset(config, pin, &offset);
	if (ret != 0) {
		return ret;
	}

	if ((flags & GPIO_SINGLE_ENDED) != 0U && (flags & GPIO_LINE_OPEN_DRAIN) == 0U) {
		return -ENOTSUP;
	}

	lpc111x_ahb_enable(config->syscon, LPC111X_AHB_GPIO | LPC111X_AHB_IOCON);

	/* PIO0_4 and PIO0_5 are I2C pins. UM10398 Tables 68 and 69. */
	if (config->port == 0U && (pin == 4U || pin == 5U)) {
		if ((flags & (GPIO_PULL_UP | GPIO_PULL_DOWN)) != 0U) {
			return -ENOTSUP;
		}

		reg = LPC111X_IOCON_I2C_STANDARD_IO << LPC111X_IOCON_I2CMODE_SHIFT;
		sys_write32(reg, config->iocon + offset);
	} else {
		if ((flags & GPIO_PULL_UP) != 0U) {
			mode = 0x2U;
		} else if ((flags & GPIO_PULL_DOWN) != 0U) {
			mode = 0x1U;
		} else {
			mode = 0x0U;
		}

		reg = sys_read32(config->iocon + offset);
		reg &= ~LPC111X_IOCON_FUNC_MASK;
		reg &= ~LPC111X_IOCON_MODE_MASK;
		reg |= mode << LPC111X_IOCON_MODE_SHIFT;
		if ((flags & GPIO_LINE_OPEN_DRAIN) != 0U) {
			reg |= LPC111X_IOCON_OD;
		} else {
			reg &= ~LPC111X_IOCON_OD;
		}
		sys_write32(reg, config->iocon + offset);
	}

	if ((flags & GPIO_OUTPUT) != 0U) {
		if ((flags & GPIO_OUTPUT_INIT_HIGH) != 0U) {
			lpc111x_gpio_masked_write(config->base, BIT(pin), BIT(pin));
		} else if ((flags & GPIO_OUTPUT_INIT_LOW) != 0U) {
			lpc111x_gpio_masked_write(config->base, BIT(pin), 0U);
		}

		dir = sys_read32(config->base + LPC111X_GPIO_DIR);
		dir |= BIT(pin);
		sys_write32(dir, config->base + LPC111X_GPIO_DIR);
	} else if ((flags & GPIO_INPUT) != 0U) {
		dir = sys_read32(config->base + LPC111X_GPIO_DIR);
		dir &= ~BIT(pin);
		sys_write32(dir, config->base + LPC111X_GPIO_DIR);
	}

	return 0;
}

static int gpio_lpc111x_port_get_raw(const struct device *port, gpio_port_value_t *value)
{
	const struct gpio_lpc111x_config *config = port->config;

	*value = sys_read32(config->base + LPC111X_GPIO_DATA_ALL) & 0xFFFU;

	return 0;
}

static int gpio_lpc111x_port_set_masked_raw(const struct device *port, gpio_port_pins_t mask,
					    gpio_port_value_t value)
{
	const struct gpio_lpc111x_config *config = port->config;

	lpc111x_gpio_masked_write(config->base, mask, value & mask);

	return 0;
}

static int gpio_lpc111x_port_set_bits_raw(const struct device *port, gpio_port_pins_t pins)
{
	const struct gpio_lpc111x_config *config = port->config;

	lpc111x_gpio_masked_write(config->base, pins, pins);

	return 0;
}

static int gpio_lpc111x_port_clear_bits_raw(const struct device *port, gpio_port_pins_t pins)
{
	const struct gpio_lpc111x_config *config = port->config;

	lpc111x_gpio_masked_write(config->base, pins, 0U);

	return 0;
}

static int gpio_lpc111x_port_toggle_bits(const struct device *port, gpio_port_pins_t pins)
{
	const struct gpio_lpc111x_config *config = port->config;
	uint32_t value;

	value = sys_read32(config->base + LPC111X_GPIO_DATA_ALL);
	value ^= pins;
	lpc111x_gpio_masked_write(config->base, pins, value);

	return 0;
}

static void lpc111x_gpio_rmw(uintptr_t addr, uint32_t mask, bool set)
{
	uint32_t val = sys_read32(addr);

	if (set) {
		val |= mask;
	} else {
		val &= ~mask;
	}

	sys_write32(val, addr);
}

static int gpio_lpc111x_pin_interrupt_configure(const struct device *port, gpio_pin_t pin,
						enum gpio_int_mode mode, enum gpio_int_trig trig)
{
	const struct gpio_lpc111x_config *config = port->config;
	struct gpio_lpc111x_data *data = port->data;
	uint32_t bit = BIT(pin);

	if (pin >= config->ngpios) {
		return -EINVAL;
	}

	if ((trig & GPIO_INT_TRIG_WAKE) != 0U) {
		return -ENOTSUP;
	}

	if (mode == GPIO_INT_MODE_DISABLED) {
		lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IE, bit, false);
		data->edge_mask &= ~bit;
		return 0;
	}

#if defined(CONFIG_GPIO_ENABLE_DISABLE_INTERRUPT)
	if (mode == GPIO_INT_MODE_DISABLE_ONLY) {
		lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IE, bit, false);
		return 0;
	}

	if (mode == GPIO_INT_MODE_ENABLE_ONLY) {
		lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IE, bit, true);
		return 0;
	}
#endif

	if (mode == GPIO_INT_MODE_EDGE) {
		lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IS, bit, false);
		if (trig == GPIO_INT_TRIG_BOTH) {
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IBE, bit, true);
		} else if (trig == GPIO_INT_TRIG_HIGH) {
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IBE, bit, false);
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IEV, bit, true);
		} else if (trig == GPIO_INT_TRIG_LOW) {
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IBE, bit, false);
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IEV, bit, false);
		} else {
			return -ENOTSUP;
		}
		data->edge_mask |= bit;
	} else if (mode == GPIO_INT_MODE_LEVEL) {
		lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IS, bit, true);
		lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IBE, bit, false);
		if (trig == GPIO_INT_TRIG_HIGH) {
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IEV, bit, true);
		} else if (trig == GPIO_INT_TRIG_LOW) {
			lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IEV, bit, false);
		} else {
			return -ENOTSUP;
		}
		data->edge_mask &= ~bit;
	} else {
		return -ENOTSUP;
	}

	/* Clear a stale edge before unmasking. UM10398 Table 182. */
	sys_write32(bit, config->base + LPC111X_GPIO_IC);
	lpc111x_gpio_rmw(config->base + LPC111X_GPIO_IE, bit, true);

	return 0;
}

static int gpio_lpc111x_manage_callback(const struct device *port, struct gpio_callback *cb,
					bool set)
{
	struct gpio_lpc111x_data *data = port->data;

	return gpio_manage_callback(&data->callbacks, cb, set);
}

static uint32_t gpio_lpc111x_get_pending_int(const struct device *port)
{
	const struct gpio_lpc111x_config *config = port->config;

	return sys_read32(config->base + LPC111X_GPIO_MIS);
}

static void gpio_lpc111x_isr(const void *arg)
{
	const struct device *port = arg;
	const struct gpio_lpc111x_config *config = port->config;
	struct gpio_lpc111x_data *data = port->data;
	uint32_t pending = sys_read32(config->base + LPC111X_GPIO_MIS) & 0xFFFU;
	uint32_t edges = pending & data->edge_mask;

	if (edges != 0U) {
		sys_write32(edges, config->base + LPC111X_GPIO_IC);
		/* UM10398 Table 182: two clocks of delay after an edge clear. */
		arch_nop();
		arch_nop();
	}

	gpio_fire_callbacks(&data->callbacks, port, pending);
}

static DEVICE_API(gpio, gpio_lpc111x_api) = {
	.pin_configure = gpio_lpc111x_pin_configure,
	.port_get_raw = gpio_lpc111x_port_get_raw,
	.port_set_masked_raw = gpio_lpc111x_port_set_masked_raw,
	.port_set_bits_raw = gpio_lpc111x_port_set_bits_raw,
	.port_clear_bits_raw = gpio_lpc111x_port_clear_bits_raw,
	.port_toggle_bits = gpio_lpc111x_port_toggle_bits,
	.pin_interrupt_configure = gpio_lpc111x_pin_interrupt_configure,
	.manage_callback = gpio_lpc111x_manage_callback,
	.get_pending_int = gpio_lpc111x_get_pending_int,
};

static int gpio_lpc111x_init(const struct device *port)
{
	const struct gpio_lpc111x_config *config = port->config;

	lpc111x_ahb_enable(config->syscon, LPC111X_AHB_GPIO | LPC111X_AHB_IOCON);

	return 0;
}

#define GPIO_LPC111X_INIT(n)									\
	static const struct gpio_lpc111x_config gpio_lpc111x_config_##n = {			\
		.common = {									\
			.port_pin_mask = GPIO_PORT_PIN_MASK_FROM_DT_INST(n),			\
		},										\
		.base = DT_INST_REG_ADDR(n),							\
		.syscon = DT_REG_ADDR(DT_INST_PHANDLE(n, syscon)),				\
		.iocon = DT_REG_ADDR(DT_INST_PHANDLE(n, iocon)),				\
		.port = (DT_INST_REG_ADDR(n) >> 16) & 0x3U,					\
		.ngpios = DT_INST_PROP(n, ngpios),						\
	};											\
												\
	static struct gpio_lpc111x_data gpio_lpc111x_data_##n;					\
												\
	static int gpio_lpc111x_init_##n(const struct device *port)				\
	{											\
		int ret = gpio_lpc111x_init(port);						\
												\
		if (ret != 0) {									\
			return ret;								\
		}										\
												\
		IRQ_CONNECT(DT_INST_IRQN(n), DT_INST_IRQ(n, priority), gpio_lpc111x_isr,	\
			    DEVICE_DT_INST_GET(n), 0);						\
		irq_enable(DT_INST_IRQN(n));							\
												\
		return 0;									\
	}											\
												\
	DEVICE_DT_INST_DEFINE(n, gpio_lpc111x_init_##n, NULL, &gpio_lpc111x_data_##n,		\
			      &gpio_lpc111x_config_##n, PRE_KERNEL_2,				\
			      CONFIG_GPIO_INIT_PRIORITY, &gpio_lpc111x_api);

DT_INST_FOREACH_STATUS_OKAY(GPIO_LPC111X_INIT)
