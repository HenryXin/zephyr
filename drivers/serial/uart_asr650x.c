/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Polling SCB UART for the ASR6501 console used by Heltec CubeCell.
 *
 * Addresses and pin mux are taken from the PSoC Creator output shipped in
 * Heltec CubeCell-Arduino (cores/asr650x/projects/PSoC4):
 *   cydevice_trm.h  SCB1 0x40250000, GPIO port 3, HSIOM port 3, divider 4
 *   cyfitter.h      UART_1 on SCB1, IRQ 8, TX P3.1, RX P3.0, HSIOM select 9
 *   UART_1.h        CTRL / FIFO bit positions
 *   cypins.h        GPIO drive modes
 *   cm0plusgcc.ld   not used here; memory map is in the SoC devicetree
 *
 * The peripheral divider is programmed for the requested baud from the
 * devicetree HFCLK. This driver does not trim the IMO. The CubeCell design
 * frequency is 48 MHz (CYDEV_BCLK__SYSCLK__HZ). A chip that is still at the
 * reset IMO frequency will not produce that baud.
 */

#define DT_DRV_COMPAT asrmicro_scb_uart

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/util.h>

#define ASR_SCB_CTRL           0x000U
#define ASR_SCB_UART_CTRL      0x040U
#define ASR_SCB_UART_TX_CTRL   0x044U
#define ASR_SCB_UART_RX_CTRL   0x048U
#define ASR_SCB_TX_CTRL        0x200U
#define ASR_SCB_TX_FIFO_CTRL   0x204U
#define ASR_SCB_TX_FIFO_STATUS 0x208U
#define ASR_SCB_TX_FIFO_WR     0x240U
#define ASR_SCB_RX_CTRL        0x300U
#define ASR_SCB_RX_FIFO_CTRL   0x304U
#define ASR_SCB_RX_FIFO_STATUS 0x308U
#define ASR_SCB_RX_FIFO_RD     0x340U

#define ASR_SCB_CTRL_OVS_8        7U
#define ASR_SCB_CTRL_BYTE_MODE    BIT(11)
#define ASR_SCB_CTRL_MODE_UART    (2U << 24)
#define ASR_SCB_CTRL_ENABLED      BIT(31)
#define ASR_SCB_FIFO_CLEAR        BIT(16)
#define ASR_SCB_FIFO_USED_MASK    0x1FU
#define ASR_SCB_FIFO_DEPTH        8U
#define ASR_SCB_ONE_STOP          0x1U
#define ASR_SCB_DATA_WIDTH_8      7U
#define ASR_SCB_OVS               8U

/* UART_1 fixed resources in the CubeCell design. */
#define ASR_HSIOM_PORT_SEL3       0x40020300U
#define ASR_GPIO_PRT3             0x40040300U
#define ASR_GPIO_PC               0x08U
#define ASR_PERI_DIV_CMD          0x40010000U
#define ASR_PERI_PCLK_CTL1        0x40010104U
#define ASR_PERI_DIV_16_CTL4      0x40010310U
#define ASR_UART1_DIV_ID          0x44U
#define ASR_HSIOM_UART            9U
#define ASR_PIN_RX                0U
#define ASR_PIN_TX                1U
#define ASR_DM_DIG_HIZ            0x1U
#define ASR_DM_STRONG             0x6U
#define ASR_DIV_INT_SHIFT         8U
#define ASR_CMD_ENABLE            BIT(31)
#define ASR_CMD_PHASE_NONE        (0xFFU << 8)

struct uart_asr650x_config {
	uintptr_t base;
	uint32_t baud;
	uint32_t hfclk;
};

static uint32_t asr_read(uint32_t addr)
{
	return *(volatile uint32_t *)addr;
}

static void asr_write(uint32_t addr, uint32_t val)
{
	*(volatile uint32_t *)addr = val;
}

static void asr_pin_hsiom(uint32_t pin, uint32_t sel)
{
	uint32_t shift = pin * 4U;
	uint32_t reg = asr_read(ASR_HSIOM_PORT_SEL3);

	reg &= ~(0xFU << shift);
	reg |= (sel << shift);
	asr_write(ASR_HSIOM_PORT_SEL3, reg);
}

static void asr_pin_drive(uint32_t pin, uint32_t drive)
{
	uint32_t shift = pin * 3U;
	uint32_t addr = ASR_GPIO_PRT3 + ASR_GPIO_PC;
	uint32_t reg = asr_read(addr);

	reg &= ~(0x7U << shift);
	reg |= (drive << shift);
	asr_write(addr, reg);
}

static void asr_enable_divider(uint32_t hfclk, uint32_t baud)
{
	uint32_t div;
	uint32_t spins = 1000U;

	div = hfclk / (baud * ASR_SCB_OVS);
	if (div == 0U) {
		div = 1U;
	}

	/* Integer field is (divider - 1). Fractional divider is left at 0. */
	asr_write(ASR_PERI_DIV_16_CTL4, (div - 1U) << ASR_DIV_INT_SHIFT);

	while ((asr_read(ASR_PERI_DIV_CMD) & ASR_CMD_ENABLE) != 0U) {
		if (spins == 0U) {
			break;
		}
		spins--;
	}

	asr_write(ASR_PERI_DIV_CMD,
		  ASR_UART1_DIV_ID | ASR_CMD_PHASE_NONE | ASR_CMD_ENABLE);
	asr_write(ASR_PERI_PCLK_CTL1, ASR_UART1_DIV_ID);
}

static int uart_asr650x_init(const struct device *dev)
{
	const struct uart_asr650x_config *cfg = dev->config;
	uint32_t base = (uint32_t)cfg->base;

	if ((cfg->baud == 0U) || (cfg->hfclk == 0U)) {
		return -EINVAL;
	}

	asr_pin_hsiom(ASR_PIN_RX, ASR_HSIOM_UART);
	asr_pin_hsiom(ASR_PIN_TX, ASR_HSIOM_UART);
	asr_pin_drive(ASR_PIN_RX, ASR_DM_DIG_HIZ);
	asr_pin_drive(ASR_PIN_TX, ASR_DM_STRONG);

	asr_enable_divider(cfg->hfclk, cfg->baud);

	asr_write(base + ASR_SCB_CTRL, 0U);
	asr_write(base + ASR_SCB_TX_FIFO_CTRL, ASR_SCB_FIFO_CLEAR);
	asr_write(base + ASR_SCB_TX_FIFO_CTRL, 0U);
	asr_write(base + ASR_SCB_RX_FIFO_CTRL, ASR_SCB_FIFO_CLEAR);
	asr_write(base + ASR_SCB_RX_FIFO_CTRL, 0U);
	asr_write(base + ASR_SCB_TX_CTRL, ASR_SCB_DATA_WIDTH_8);
	asr_write(base + ASR_SCB_RX_CTRL, ASR_SCB_DATA_WIDTH_8);
	asr_write(base + ASR_SCB_UART_TX_CTRL, ASR_SCB_ONE_STOP);
	asr_write(base + ASR_SCB_UART_RX_CTRL, ASR_SCB_ONE_STOP);
	asr_write(base + ASR_SCB_UART_CTRL, 0U);
	asr_write(base + ASR_SCB_CTRL,
		  ASR_SCB_CTRL_OVS_8 | ASR_SCB_CTRL_BYTE_MODE |
		  ASR_SCB_CTRL_MODE_UART | ASR_SCB_CTRL_ENABLED);

	return 0;
}

static void uart_asr650x_poll_out(const struct device *dev, unsigned char c)
{
	const struct uart_asr650x_config *cfg = dev->config;
	uint32_t base = (uint32_t)cfg->base;
	uint32_t spins = 100000U;

	while ((asr_read(base + ASR_SCB_TX_FIFO_STATUS) &
		ASR_SCB_FIFO_USED_MASK) >= ASR_SCB_FIFO_DEPTH) {
		if (spins == 0U) {
			return;
		}
		spins--;
	}

	asr_write(base + ASR_SCB_TX_FIFO_WR, c);
}

static int uart_asr650x_poll_in(const struct device *dev, unsigned char *c)
{
	const struct uart_asr650x_config *cfg = dev->config;
	uint32_t base = (uint32_t)cfg->base;

	if ((asr_read(base + ASR_SCB_RX_FIFO_STATUS) &
	     ASR_SCB_FIFO_USED_MASK) == 0U) {
		return -1;
	}

	*c = (unsigned char)asr_read(base + ASR_SCB_RX_FIFO_RD);
	return 0;
}

static DEVICE_API(uart, uart_asr650x_api) = {
	.poll_in = uart_asr650x_poll_in,
	.poll_out = uart_asr650x_poll_out,
};

#define UART_ASR650X_INIT(inst)							\
	static const struct uart_asr650x_config uart_asr650x_cfg_##inst = {	\
		.base = DT_INST_REG_ADDR(inst),					\
		.baud = DT_INST_PROP(inst, current_speed),			\
		.hfclk = DT_INST_PROP(inst, clock_frequency),			\
	};									\
										\
	DEVICE_DT_INST_DEFINE(inst, uart_asr650x_init, NULL, NULL,		\
			      &uart_asr650x_cfg_##inst, PRE_KERNEL_1,		\
			      CONFIG_SERIAL_INIT_PRIORITY, &uart_asr650x_api);

DT_INST_FOREACH_STATUS_OKAY(UART_ASR650X_INIT)
