/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT nxp_lpc111x_uart

#include <zephyr/arch/cpu.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/util.h>

/*
 * UM10398 Rev. 12.4, chapter 13. The UART is the 550-style block at
 * 0x40008000. On LPC1100L, RXD is PIO1_6 function 1 and TXD is PIO1_7
 * function 1 (Tables 97 and 98).
 */
#define LPC111X_UART_RBR  0x000U
#define LPC111X_UART_THR  0x000U
#define LPC111X_UART_DLL  0x000U
#define LPC111X_UART_DLM  0x004U
#define LPC111X_UART_FCR  0x008U
#define LPC111X_UART_LCR  0x00CU
#define LPC111X_UART_LSR  0x014U
#define LPC111X_UART_FDR  0x028U
#define LPC111X_UART_TER  0x030U

#define LPC111X_UART_LCR_WLS_5  0x0U
#define LPC111X_UART_LCR_WLS_6  0x1U
#define LPC111X_UART_LCR_WLS_7  0x2U
#define LPC111X_UART_LCR_WLS_8  0x3U
#define LPC111X_UART_LCR_SBS    BIT(2)
#define LPC111X_UART_LCR_PE     BIT(3)
#define LPC111X_UART_LCR_PS_ODD 0x0U
#define LPC111X_UART_LCR_PS_EVEN BIT(4)
#define LPC111X_UART_LCR_DLAB   BIT(7)

#define LPC111X_UART_LSR_RDR  BIT(0)
#define LPC111X_UART_LSR_OE   BIT(1)
#define LPC111X_UART_LSR_PE   BIT(2)
#define LPC111X_UART_LSR_FE   BIT(3)
#define LPC111X_UART_LSR_BI   BIT(4)
#define LPC111X_UART_LSR_THRE BIT(5)

#define LPC111X_UART_FCR_FIFOEN    BIT(0)
#define LPC111X_UART_FCR_RXFIFORES BIT(1)
#define LPC111X_UART_FCR_TXFIFORES BIT(2)
#define LPC111X_UART_TER_TXEN      BIT(7)

#define LPC111X_SYSCON_AHBCLKCTRL 0x080U
#define LPC111X_SYSCON_UARTCLKDIV 0x098U
#define LPC111X_AHB_UART          BIT(12)
#define LPC111X_AHB_IOCON         BIT(16)

#define LPC111X_IOCON_PIO1_6 0x0A4U
#define LPC111X_IOCON_PIO1_7 0x0A8U
#define LPC111X_IOCON_FUNC_RXD 0x1U
#define LPC111X_IOCON_FUNC_TXD 0x1U
#define LPC111X_IOCON_FUNC_MASK 0x7U

struct uart_lpc111x_config {
	uintptr_t base;
	uintptr_t syscon;
	uintptr_t iocon;
	uint32_t pclk;
	uint32_t baud;
};

struct uart_lpc111x_data {
	struct uart_config cfg;
};

struct lpc111x_fr {
	uint16_t millis;
	uint8_t divadd;
	uint8_t mul;
};

/* UM10398 Table 201. FR is 1 + DivAddVal/MulVal, stored in thousandths. */
static const struct lpc111x_fr lpc111x_fr_table[] = {
	{ 1000U, 0U, 1U },  { 1067U, 1U, 15U }, { 1071U, 1U, 14U }, { 1077U, 1U, 13U },
	{ 1083U, 1U, 12U }, { 1091U, 1U, 11U }, { 1100U, 1U, 10U }, { 1111U, 1U, 9U },
	{ 1125U, 1U, 8U },  { 1133U, 2U, 15U }, { 1143U, 1U, 7U },  { 1154U, 2U, 13U },
	{ 1167U, 1U, 6U },  { 1182U, 2U, 11U }, { 1200U, 1U, 5U },  { 1214U, 3U, 14U },
	{ 1222U, 2U, 9U },  { 1231U, 3U, 13U }, { 1250U, 1U, 4U },  { 1267U, 4U, 15U },
	{ 1273U, 3U, 11U }, { 1286U, 2U, 7U },  { 1300U, 3U, 10U }, { 1308U, 4U, 13U },
	{ 1333U, 1U, 3U },  { 1357U, 5U, 14U }, { 1364U, 4U, 11U }, { 1375U, 3U, 8U },
	{ 1385U, 5U, 13U }, { 1400U, 2U, 5U },  { 1417U, 5U, 12U }, { 1429U, 3U, 7U },
	{ 1444U, 4U, 9U },  { 1455U, 5U, 11U }, { 1462U, 6U, 13U }, { 1467U, 7U, 15U },
	{ 1500U, 1U, 2U },  { 1533U, 8U, 15U }, { 1538U, 7U, 13U }, { 1545U, 6U, 11U },
	{ 1556U, 5U, 9U },  { 1571U, 4U, 7U },  { 1583U, 7U, 12U }, { 1600U, 3U, 5U },
	{ 1615U, 8U, 13U }, { 1625U, 5U, 8U },  { 1636U, 7U, 11U }, { 1643U, 9U, 14U },
	{ 1667U, 2U, 3U },  { 1692U, 9U, 13U }, { 1700U, 7U, 10U }, { 1714U, 5U, 7U },
	{ 1727U, 8U, 11U }, { 1733U, 11U, 15U }, { 1750U, 3U, 4U }, { 1769U, 10U, 13U },
	{ 1778U, 7U, 9U },  { 1786U, 11U, 14U }, { 1800U, 4U, 5U }, { 1818U, 9U, 11U },
	{ 1833U, 5U, 6U },  { 1846U, 11U, 13U }, { 1857U, 6U, 7U }, { 1867U, 13U, 15U },
	{ 1875U, 7U, 8U },  { 1889U, 8U, 9U },  { 1900U, 9U, 10U }, { 1909U, 10U, 11U },
	{ 1917U, 11U, 12U }, { 1923U, 12U, 13U }, { 1929U, 13U, 14U }, { 1933U, 14U, 15U },
};

static void lpc111x_ahb_enable(uintptr_t syscon, uint32_t mask)
{
	uint32_t val = sys_read32(syscon + LPC111X_SYSCON_AHBCLKCTRL);

	sys_write32(val | mask, syscon + LPC111X_SYSCON_AHBCLKCTRL);
}

static void lpc111x_pin_func(uintptr_t iocon, uint16_t offset, uint32_t func)
{
	uint32_t reg = sys_read32(iocon + offset);

	reg = (reg & ~LPC111X_IOCON_FUNC_MASK) | (func & LPC111X_IOCON_FUNC_MASK);
	sys_write32(reg, iocon + offset);
}

static int lpc111x_baud_dividers(uint32_t pclk, uint32_t baud, uint16_t *dl_out, uint8_t *divadd,
				 uint8_t *mul)
{
	uint32_t best_err = UINT32_MAX;
	uint16_t best_dl = 0U;
	uint8_t best_divadd = 0U;
	uint8_t best_mul = 1U;
	uint32_t denom;

	if (baud == 0U || pclk == 0U) {
		return -EINVAL;
	}

	denom = 16U * baud;
	if ((pclk % denom) == 0U) {
		uint32_t dl = pclk / denom;

		if (dl >= 1U && dl <= 0xFFFFU) {
			*dl_out = (uint16_t)dl;
			*divadd = 0U;
			*mul = 1U;
			return 0;
		}
	}

	for (size_t i = 0U; i < ARRAY_SIZE(lpc111x_fr_table); i++) {
		uint32_t divadd_i = lpc111x_fr_table[i].divadd;
		uint32_t mul_i = lpc111x_fr_table[i].mul;
		uint32_t dl;
		uint64_t actual;
		uint32_t err;

		dl = (uint32_t)(((uint64_t)pclk * mul_i) /
				 (16ULL * baud * (mul_i + divadd_i)));
		if (dl < 1U || dl > 0xFFFFU) {
			continue;
		}

		/* UM10398 13.5.15: DIVADDVAL > 0 and DLM = 0 requires DLL >= 3. */
		if (divadd_i > 0U && dl < 256U && dl < 3U) {
			continue;
		}

		actual = ((uint64_t)pclk * mul_i) / (16ULL * dl * (mul_i + divadd_i));
		err = (actual > baud) ? (uint32_t)(actual - baud) : (uint32_t)(baud - actual);
		if (err < best_err) {
			best_err = err;
			best_dl = (uint16_t)dl;
			best_divadd = (uint8_t)divadd_i;
			best_mul = (uint8_t)mul_i;
		}
	}

	if (best_dl == 0U) {
		return -EINVAL;
	}

	/* UM10398 13.5.15.1: keep the relative error under 1.1 percent. */
	if (((uint64_t)best_err * 1000U) / baud > 11U) {
		return -EINVAL;
	}

	*dl_out = best_dl;
	*divadd = best_divadd;
	*mul = best_mul;

	return 0;
}

static int uart_lpc111x_apply(const struct device *dev, const struct uart_config *cfg)
{
	const struct uart_lpc111x_config *config = dev->config;
	struct uart_lpc111x_data *data = dev->data;
	uint32_t lcr = 0U;
	uint16_t dl;
	uint8_t divadd;
	uint8_t mul;
	int ret;

	switch (cfg->data_bits) {
	case UART_CFG_DATA_BITS_5:
		lcr |= LPC111X_UART_LCR_WLS_5;
		break;
	case UART_CFG_DATA_BITS_6:
		lcr |= LPC111X_UART_LCR_WLS_6;
		break;
	case UART_CFG_DATA_BITS_7:
		lcr |= LPC111X_UART_LCR_WLS_7;
		break;
	case UART_CFG_DATA_BITS_8:
		lcr |= LPC111X_UART_LCR_WLS_8;
		break;
	default:
		return -ENOTSUP;
	}

	if (cfg->stop_bits == UART_CFG_STOP_BITS_1) {
		/* One stop bit is the reset value of SBS. */
	} else if (cfg->stop_bits == UART_CFG_STOP_BITS_2) {
		lcr |= LPC111X_UART_LCR_SBS;
	} else {
		return -ENOTSUP;
	}

	if (cfg->parity == UART_CFG_PARITY_NONE) {
		/* Parity stays disabled. */
	} else if (cfg->parity == UART_CFG_PARITY_ODD) {
		lcr |= LPC111X_UART_LCR_PE | LPC111X_UART_LCR_PS_ODD;
	} else if (cfg->parity == UART_CFG_PARITY_EVEN) {
		lcr |= LPC111X_UART_LCR_PE | LPC111X_UART_LCR_PS_EVEN;
	} else {
		return -ENOTSUP;
	}

	if (cfg->flow_ctrl != UART_CFG_FLOW_CTRL_NONE) {
		return -ENOTSUP;
	}

	ret = lpc111x_baud_dividers(config->pclk, cfg->baudrate, &dl, &divadd, &mul);
	if (ret != 0) {
		return ret;
	}

	sys_write32(lcr | LPC111X_UART_LCR_DLAB, config->base + LPC111X_UART_LCR);
	sys_write32(dl & 0xFFU, config->base + LPC111X_UART_DLL);
	sys_write32((dl >> 8) & 0xFFU, config->base + LPC111X_UART_DLM);
	sys_write32(lcr, config->base + LPC111X_UART_LCR);
	sys_write32(((uint32_t)mul << 4) | divadd, config->base + LPC111X_UART_FDR);
	sys_write32(LPC111X_UART_FCR_FIFOEN | LPC111X_UART_FCR_RXFIFORES |
			    LPC111X_UART_FCR_TXFIFORES,
		    config->base + LPC111X_UART_FCR);
	sys_write32(LPC111X_UART_TER_TXEN, config->base + LPC111X_UART_TER);

	data->cfg = *cfg;

	return 0;
}

static int uart_lpc111x_poll_in(const struct device *dev, unsigned char *c)
{
	const struct uart_lpc111x_config *config = dev->config;
	uint32_t lsr = sys_read32(config->base + LPC111X_UART_LSR);

	if ((lsr & LPC111X_UART_LSR_RDR) == 0U) {
		return -1;
	}

	*c = (unsigned char)sys_read32(config->base + LPC111X_UART_RBR);

	return 0;
}

static void uart_lpc111x_poll_out(const struct device *dev, unsigned char c)
{
	const struct uart_lpc111x_config *config = dev->config;

	while ((sys_read32(config->base + LPC111X_UART_LSR) & LPC111X_UART_LSR_THRE) == 0U) {
	}

	sys_write32(c, config->base + LPC111X_UART_THR);
}

static int uart_lpc111x_err_check(const struct device *dev)
{
	const struct uart_lpc111x_config *config = dev->config;
	uint32_t lsr = sys_read32(config->base + LPC111X_UART_LSR);
	int err = 0;

	if ((lsr & LPC111X_UART_LSR_OE) != 0U) {
		err |= UART_ERROR_OVERRUN;
	}
	if ((lsr & LPC111X_UART_LSR_PE) != 0U) {
		err |= UART_ERROR_PARITY;
	}
	if ((lsr & LPC111X_UART_LSR_FE) != 0U) {
		err |= UART_ERROR_FRAMING;
	}
	if ((lsr & LPC111X_UART_LSR_BI) != 0U) {
		err |= UART_BREAK;
	}

	return err;
}

#ifdef CONFIG_UART_USE_RUNTIME_CONFIGURE
static int uart_lpc111x_configure(const struct device *dev, const struct uart_config *cfg)
{
	return uart_lpc111x_apply(dev, cfg);
}

static int uart_lpc111x_config_get(const struct device *dev, struct uart_config *cfg)
{
	const struct uart_lpc111x_data *data = dev->data;

	*cfg = data->cfg;

	return 0;
}
#endif

static DEVICE_API(uart, uart_lpc111x_api) = {
	.poll_in = uart_lpc111x_poll_in,
	.poll_out = uart_lpc111x_poll_out,
	.err_check = uart_lpc111x_err_check,
#ifdef CONFIG_UART_USE_RUNTIME_CONFIGURE
	.configure = uart_lpc111x_configure,
	.config_get = uart_lpc111x_config_get,
#endif
};

static int uart_lpc111x_init(const struct device *dev)
{
	const struct uart_lpc111x_config *config = dev->config;
	struct uart_config cfg = {
		.baudrate = config->baud,
		.parity = UART_CFG_PARITY_NONE,
		.stop_bits = UART_CFG_STOP_BITS_1,
		.data_bits = UART_CFG_DATA_BITS_8,
		.flow_ctrl = UART_CFG_FLOW_CTRL_NONE,
	};

	/*
	 * UM10398 13.2. IOCON is programmed before the UART clock. LPC1100L
	 * does not require that order. UARTCLKDIV reset value is 0, which
	 * holds UART_PCLK off, so the divider is set to 1.
	 */
	lpc111x_ahb_enable(config->syscon, LPC111X_AHB_IOCON);
	lpc111x_pin_func(config->iocon, LPC111X_IOCON_PIO1_6, LPC111X_IOCON_FUNC_RXD);
	lpc111x_pin_func(config->iocon, LPC111X_IOCON_PIO1_7, LPC111X_IOCON_FUNC_TXD);
	lpc111x_ahb_enable(config->syscon, LPC111X_AHB_UART);
	sys_write32(1U, config->syscon + LPC111X_SYSCON_UARTCLKDIV);

	return uart_lpc111x_apply(dev, &cfg);
}

#define UART_LPC111X_INIT(n)									\
	static const struct uart_lpc111x_config uart_lpc111x_config_##n = {			\
		.base = DT_INST_REG_ADDR(n),							\
		.syscon = DT_REG_ADDR(DT_INST_PHANDLE(n, syscon)),				\
		.iocon = DT_REG_ADDR(DT_INST_PHANDLE(n, iocon)),				\
		.pclk = DT_PROP(DT_INST_CLOCKS_CTLR(n), clock_frequency),			\
		.baud = DT_INST_PROP(n, current_speed),						\
	};											\
												\
	static struct uart_lpc111x_data uart_lpc111x_data_##n;					\
												\
	DEVICE_DT_INST_DEFINE(n, uart_lpc111x_init, NULL, &uart_lpc111x_data_##n,		\
			      &uart_lpc111x_config_##n, PRE_KERNEL_1,				\
			      CONFIG_SERIAL_INIT_PRIORITY, &uart_lpc111x_api);

DT_INST_FOREACH_STATUS_OKAY(UART_LPC111X_INIT)
