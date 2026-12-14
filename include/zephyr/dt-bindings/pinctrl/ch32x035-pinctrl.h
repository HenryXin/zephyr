/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_INCLUDE_DT_BINDINGS_PINCTRL_CH32X035_PINCTRL_H_
#define ZEPHYR_INCLUDE_DT_BINDINGS_PINCTRL_CH32X035_PINCTRL_H_

#define CH32X035_PINMUX_PORT_PA 0
#define CH32X035_PINMUX_PORT_PB 1
#define CH32X035_PINMUX_PORT_PC 2

#define CH32X035_PINCTRL_PORT_SHIFT 0
#define CH32X035_PINCTRL_PORT_MASK  GENMASK(1, 0)
#define CH32X035_PINCTRL_PIN_SHIFT  8
#define CH32X035_PINCTRL_PIN_MASK   GENMASK(12, 8)

/* Default alternate function (AFIO remap field left at reset). */
#define CH32X035_PINMUX(port, pin)                                                                 \
	((CH32X035_PINMUX_PORT_##port << CH32X035_PINCTRL_PORT_SHIFT) |                            \
	 ((pin) << CH32X035_PINCTRL_PIN_SHIFT))

/* Datasheet pin names: PA2/TX2 is USART2_TX, PA3/RX2 is USART2_RX. */
#define USART2_TX_PA2 CH32X035_PINMUX(PA, 2)
#define USART2_RX_PA3 CH32X035_PINMUX(PA, 3)

#endif /* ZEPHYR_INCLUDE_DT_BINDINGS_PINCTRL_CH32X035_PINCTRL_H_ */
