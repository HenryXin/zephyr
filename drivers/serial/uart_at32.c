/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT artery_at32_usart

#include <errno.h>
#include <stdint.h>

#include <zephyr/arch/cpu.h>
#include <zephyr/device.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/pinctrl.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/irq.h>
#include <zephyr/sys/sys_io.h>
#include <soc.h>

struct uart_at32_config {
	uint32_t base;
	const struct device *clock_dev;
	uint32_t clkid;
	const struct pinctrl_dev_config *pcfg;
	uint32_t baudrate;
#ifdef CONFIG_UART_INTERRUPT_DRIVEN
	uart_irq_config_func_t irq_config_func;
#endif
};

struct uart_at32_data {
#ifdef CONFIG_UART_INTERRUPT_DRIVEN
	uart_irq_callback_user_data_t callback;
	void *cb_data;
#endif
};

static int uart_at32_poll_in(const struct device *dev, unsigned char *c)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t sts = sys_read32(cfg->base + AT32_USART_STS_OFFSET);

	if ((sts & AT32_USART_STS_RDBF) == 0U) {
		return -1;
	}

	*c = (unsigned char)(sys_read32(cfg->base + AT32_USART_DT_OFFSET) & 0xFFU);

	return 0;
}

static void uart_at32_poll_out(const struct device *dev, unsigned char c)
{
	const struct uart_at32_config *cfg = dev->config;

	while ((sys_read32(cfg->base + AT32_USART_STS_OFFSET) & AT32_USART_STS_TDBE) == 0U) {
	}

	sys_write32((uint32_t)c, cfg->base + AT32_USART_DT_OFFSET);
}

static int uart_at32_err_check(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t sts = sys_read32(cfg->base + AT32_USART_STS_OFFSET);
	int err = 0;

	if ((sts & AT32_USART_STS_ROERR) != 0U) {
		err |= UART_ERROR_OVERRUN;
	}
	if ((sts & AT32_USART_STS_PERR) != 0U) {
		err |= UART_ERROR_PARITY;
	}
	if ((sts & AT32_USART_STS_FERR) != 0U) {
		err |= UART_ERROR_FRAMING;
	}
	if ((sts & AT32_USART_STS_NERR) != 0U) {
		err |= UART_ERROR_NOISE;
	}

	if (err != 0) {
		(void)sys_read32(cfg->base + AT32_USART_DT_OFFSET);
	}

	return err;
}

#ifdef CONFIG_UART_INTERRUPT_DRIVEN
static int uart_at32_fifo_fill(const struct device *dev, const uint8_t *tx_data, int size)
{
	const struct uart_at32_config *cfg = dev->config;
	int num_tx = 0;

	while ((num_tx < size) &&
	       ((sys_read32(cfg->base + AT32_USART_STS_OFFSET) & AT32_USART_STS_TDBE) != 0U)) {
		sys_write32((uint32_t)tx_data[num_tx], cfg->base + AT32_USART_DT_OFFSET);
		num_tx++;
	}

	return num_tx;
}

static int uart_at32_fifo_read(const struct device *dev, uint8_t *rx_data, const int size)
{
	const struct uart_at32_config *cfg = dev->config;
	int num_rx = 0;

	while ((num_rx < size) &&
	       ((sys_read32(cfg->base + AT32_USART_STS_OFFSET) & AT32_USART_STS_RDBF) != 0U)) {
		rx_data[num_rx] = (uint8_t)(sys_read32(cfg->base + AT32_USART_DT_OFFSET) & 0xFFU);
		num_rx++;
	}

	return num_rx;
}

static void uart_at32_irq_tx_enable(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	ctrl1 |= AT32_USART_CTRL1_TDBEIEN;
	sys_write32(ctrl1, cfg->base + AT32_USART_CTRL1_OFFSET);
}

static void uart_at32_irq_tx_disable(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	ctrl1 &= ~AT32_USART_CTRL1_TDBEIEN;
	sys_write32(ctrl1, cfg->base + AT32_USART_CTRL1_OFFSET);
}

static int uart_at32_irq_tx_ready(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t sts = sys_read32(cfg->base + AT32_USART_STS_OFFSET);
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	return (((sts & AT32_USART_STS_TDBE) != 0U) && ((ctrl1 & AT32_USART_CTRL1_TDBEIEN) != 0U))
		       ? 1
		       : 0;
}

static int uart_at32_irq_tx_complete(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t sts = sys_read32(cfg->base + AT32_USART_STS_OFFSET);

	return ((sts & AT32_USART_STS_TDC) != 0U) ? 1 : 0;
}

static void uart_at32_irq_rx_enable(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	ctrl1 |= AT32_USART_CTRL1_RDBFIEN;
	sys_write32(ctrl1, cfg->base + AT32_USART_CTRL1_OFFSET);
}

static void uart_at32_irq_rx_disable(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	ctrl1 &= ~AT32_USART_CTRL1_RDBFIEN;
	sys_write32(ctrl1, cfg->base + AT32_USART_CTRL1_OFFSET);
}

static int uart_at32_irq_rx_ready(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t sts = sys_read32(cfg->base + AT32_USART_STS_OFFSET);
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	return (((sts & AT32_USART_STS_RDBF) != 0U) && ((ctrl1 & AT32_USART_CTRL1_RDBFIEN) != 0U))
		       ? 1
		       : 0;
}

static void uart_at32_irq_err_enable(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	ctrl1 |= AT32_USART_CTRL1_PERRIEN;
	sys_write32(ctrl1, cfg->base + AT32_USART_CTRL1_OFFSET);
}

static void uart_at32_irq_err_disable(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t ctrl1 = sys_read32(cfg->base + AT32_USART_CTRL1_OFFSET);

	ctrl1 &= ~AT32_USART_CTRL1_PERRIEN;
	sys_write32(ctrl1, cfg->base + AT32_USART_CTRL1_OFFSET);
}

static int uart_at32_irq_is_pending(const struct device *dev)
{
	return ((uart_at32_irq_tx_ready(dev) != 0) || (uart_at32_irq_rx_ready(dev) != 0)) ? 1 : 0;
}

static void uart_at32_irq_update(const struct device *dev)
{
	ARG_UNUSED(dev);
}

static void uart_at32_irq_callback_set(const struct device *dev, uart_irq_callback_user_data_t cb,
				       void *user_data)
{
	struct uart_at32_data *data = dev->data;

	data->callback = cb;
	data->cb_data = user_data;
}

static void uart_at32_isr(const struct device *dev)
{
	struct uart_at32_data *data = dev->data;

	if (data->callback != NULL) {
		data->callback(dev, data->cb_data);
	}
}
#endif /* CONFIG_UART_INTERRUPT_DRIVEN */

static DEVICE_API(uart, uart_at32_api) = {
	.poll_in = uart_at32_poll_in,
	.poll_out = uart_at32_poll_out,
	.err_check = uart_at32_err_check,
#ifdef CONFIG_UART_INTERRUPT_DRIVEN
	.fifo_fill = uart_at32_fifo_fill,
	.fifo_read = uart_at32_fifo_read,
	.irq_tx_enable = uart_at32_irq_tx_enable,
	.irq_tx_disable = uart_at32_irq_tx_disable,
	.irq_tx_ready = uart_at32_irq_tx_ready,
	.irq_tx_complete = uart_at32_irq_tx_complete,
	.irq_rx_enable = uart_at32_irq_rx_enable,
	.irq_rx_disable = uart_at32_irq_rx_disable,
	.irq_rx_ready = uart_at32_irq_rx_ready,
	.irq_err_enable = uart_at32_irq_err_enable,
	.irq_err_disable = uart_at32_irq_err_disable,
	.irq_is_pending = uart_at32_irq_is_pending,
	.irq_update = uart_at32_irq_update,
	.irq_callback_set = uart_at32_irq_callback_set,
#endif
};

static int uart_at32_init(const struct device *dev)
{
	const struct uart_at32_config *cfg = dev->config;
	uint32_t apb_clk = 0U;
	uint32_t div;
	int ret;

	if (!device_is_ready(cfg->clock_dev)) {
		return -ENODEV;
	}

	ret = clock_control_on(cfg->clock_dev, (clock_control_subsys_t)&cfg->clkid);
	if (ret != 0) {
		return ret;
	}

	ret = pinctrl_apply_state(cfg->pcfg, PINCTRL_STATE_DEFAULT);
	if (ret != 0) {
		return ret;
	}

	ret = clock_control_get_rate(cfg->clock_dev, (clock_control_subsys_t)&cfg->clkid, &apb_clk);
	if (ret != 0) {
		return ret;
	}

	if ((cfg->baudrate == 0U) || (apb_clk == 0U)) {
		return -EINVAL;
	}

	/* Disable USART while configuring */
	sys_write32(0U, cfg->base + AT32_USART_CTRL1_OFFSET);
	sys_write32(0U, cfg->base + AT32_USART_CTRL2_OFFSET);
	sys_write32(0U, cfg->base + AT32_USART_CTRL3_OFFSET);

	/* Round (apb_clk / baudrate) to nearest integer per Artery AT32F403A RM */
	div = (apb_clk + (cfg->baudrate / 2U)) / cfg->baudrate;
	sys_write32(div & 0xFFFFU, cfg->base + AT32_USART_BAUDR_OFFSET);

	/* Enable 8N1 TX, RX, and USART */
	sys_write32(AT32_USART_CTRL1_UEN | AT32_USART_CTRL1_TEN | AT32_USART_CTRL1_REN,
		    cfg->base + AT32_USART_CTRL1_OFFSET);

#ifdef CONFIG_UART_INTERRUPT_DRIVEN
	cfg->irq_config_func(dev);
#endif

	return 0;
}

#ifdef CONFIG_UART_INTERRUPT_DRIVEN
#define UART_AT32_IRQ_HANDLER_DECL(n)                                                              \
	static void uart_at32_irq_config_##n(const struct device *dev)                             \
	{                                                                                          \
		IRQ_CONNECT(DT_INST_IRQN(n), DT_INST_IRQ(n, priority), uart_at32_isr,              \
			    DEVICE_DT_INST_GET(n), 0);                                             \
		irq_enable(DT_INST_IRQN(n));                                                       \
	}
#define UART_AT32_IRQ_HANDLER_ASSIGN(n) .irq_config_func = uart_at32_irq_config_##n,
#else
#define UART_AT32_IRQ_HANDLER_DECL(n)
#define UART_AT32_IRQ_HANDLER_ASSIGN(n)
#endif

#define UART_AT32_INIT(n)                                                                          \
	PINCTRL_DT_INST_DEFINE(n);                                                                 \
	UART_AT32_IRQ_HANDLER_DECL(n)                                                              \
	static const struct uart_at32_config uart_at32_cfg_##n = {                                 \
		.base = DT_INST_REG_ADDR(n),                                                       \
		.clock_dev = DEVICE_DT_GET(DT_INST_CLOCKS_CTLR(n)),                                \
		.clkid = DT_INST_CLOCKS_CELL(n, id),                                               \
		.pcfg = PINCTRL_DT_INST_DEV_CONFIG_GET(n),                                         \
		.baudrate = DT_INST_PROP(n, current_speed),                                        \
		UART_AT32_IRQ_HANDLER_ASSIGN(n)                                                    \
	};                                                                                         \
	static struct uart_at32_data uart_at32_data_##n;                                           \
	DEVICE_DT_INST_DEFINE(n, uart_at32_init, NULL, &uart_at32_data_##n, &uart_at32_cfg_##n,   \
			      PRE_KERNEL_1, CONFIG_SERIAL_INIT_PRIORITY, &uart_at32_api);

DT_INST_FOREACH_STATUS_OKAY(UART_AT32_INIT)
