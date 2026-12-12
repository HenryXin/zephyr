/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_INCLUDE_DT_BINDINGS_PINCTRL_AT32F403A_PINCTRL_H_
#define ZEPHYR_INCLUDE_DT_BINDINGS_PINCTRL_AT32F403A_PINCTRL_H_

/* Port indices */
#define AT32_PORT_A 0U
#define AT32_PORT_B 1U
#define AT32_PORT_C 2U
#define AT32_PORT_D 3U
#define AT32_PORT_E 4U

/* Pin function modes */
#define AT32_MODE_ANALOG 0U
#define AT32_MODE_INPUT  1U
#define AT32_MODE_MUX    2U

/* Bitfield layout in a 32-bit pinmux cell */
#define AT32_PIN_POS        0U
#define AT32_PIN_MSK        0xFU
#define AT32_PORT_POS       4U
#define AT32_PORT_MSK       0xFU
#define AT32_MODE_POS       8U
#define AT32_MODE_MSK       0x3U
#define AT32_REMAP_REG_POS  10U
#define AT32_REMAP_REG_MSK  0x3FU
#define AT32_REMAP_BIT_POS  16U
#define AT32_REMAP_BIT_MSK  0x1FU
#define AT32_REMAP_LEN_POS  21U
#define AT32_REMAP_LEN_MSK  0x3U
#define AT32_REMAP_VAL_POS  23U
#define AT32_REMAP_VAL_MSK  0xFU

#define AT32_PINMUX_IOMUX(port, pin, mode, remap_reg, remap_bit, remap_len, remap_val) \
	((((pin) & AT32_PIN_MSK) << AT32_PIN_POS) |                                    \
	 (((port) & AT32_PORT_MSK) << AT32_PORT_POS) |                                 \
	 (((mode) & AT32_MODE_MSK) << AT32_MODE_POS) |                                 \
	 (((remap_reg) & AT32_REMAP_REG_MSK) << AT32_REMAP_REG_POS) |                  \
	 (((remap_bit) & AT32_REMAP_BIT_MSK) << AT32_REMAP_BIT_POS) |                  \
	 (((remap_len) & AT32_REMAP_LEN_MSK) << AT32_REMAP_LEN_POS) |                  \
	 (((remap_val) & AT32_REMAP_VAL_MSK) << AT32_REMAP_VAL_POS))

#define AT32_PINMUX(port, pin, mode) AT32_PINMUX_IOMUX(port, pin, mode, 0U, 0U, 0U, 0U)

/* Common USART pinmux definitions (default mapping, no remap) */
#define USART1_TX_PA9  AT32_PINMUX(AT32_PORT_A, 9U, AT32_MODE_MUX)
#define USART1_RX_PA10 AT32_PINMUX(AT32_PORT_A, 10U, AT32_MODE_INPUT)

#define USART2_TX_PA2  AT32_PINMUX(AT32_PORT_A, 2U, AT32_MODE_MUX)
#define USART2_RX_PA3  AT32_PINMUX(AT32_PORT_A, 3U, AT32_MODE_INPUT)

#define USART3_TX_PB10 AT32_PINMUX(AT32_PORT_B, 10U, AT32_MODE_MUX)
#define USART3_RX_PB11 AT32_PINMUX(AT32_PORT_B, 11U, AT32_MODE_INPUT)

/* USART1 remapped to PB6/PB7 (IOMUX_REMAP offset 0x04 -> word 1, bit 2, 1-bit len=0, val=1) */
#define USART1_TX_PB6_REMAP AT32_PINMUX_IOMUX(AT32_PORT_B, 6U, AT32_MODE_MUX, 1U, 2U, 0U, 1U)
#define USART1_RX_PB7_REMAP AT32_PINMUX_IOMUX(AT32_PORT_B, 7U, AT32_MODE_INPUT, 1U, 2U, 0U, 1U)

#endif /* ZEPHYR_INCLUDE_DT_BINDINGS_PINCTRL_AT32F403A_PINCTRL_H_ */
