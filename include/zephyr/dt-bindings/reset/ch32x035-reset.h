/*
 * SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_INCLUDE_DT_BINDINGS_RESET_CH32X035_RESET_H_
#define ZEPHYR_INCLUDE_DT_BINDINGS_RESET_CH32X035_RESET_H_

#include "ch32-common.h"

/* RCC_TypeDef: APB2PRSTR at byte 0x0C, APB1PRSTR at byte 0x10. */
#define CH32_RESET_BUS_APB2 0x0C
#define CH32_RESET_BUS_APB1 0x10

#endif /* ZEPHYR_INCLUDE_DT_BINDINGS_RESET_CH32X035_RESET_H_ */
