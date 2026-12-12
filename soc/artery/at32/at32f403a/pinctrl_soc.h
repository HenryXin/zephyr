/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_SOC_ARTERY_AT32_AT32F403A_PINCTRL_SOC_H_
#define ZEPHYR_SOC_ARTERY_AT32_AT32F403A_PINCTRL_SOC_H_

#include <zephyr/devicetree.h>
#include <zephyr/dt-bindings/pinctrl/at32f403a-pinctrl.h>
#include <zephyr/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Type for Artery AT32 pin configuration.
 *
 * Bits [26:0]: AT32_PINMUX_IOMUX fields
 * Bit  [27]:   Drive strength (0 = moderate, 1 = stronger)
 * Bit  [28]:   Output type (0 = push-pull, 1 = open-drain)
 * Bits [30:29]: Pull-up/pull-down (0 = none, 1 = pull-up, 2 = pull-down)
 */
typedef uint32_t pinctrl_soc_pin_t;

#define AT32_PINCFG_DRV_POS   27U
#define AT32_PINCFG_DRV_MSK   0x1U
#define AT32_PINCFG_OD_POS    28U
#define AT32_PINCFG_OD_MSK    0x1U
#define AT32_PINCFG_PUPD_POS  29U
#define AT32_PINCFG_PUPD_MSK  0x3U

#define AT32_PUPD_NONE     0U
#define AT32_PUPD_PULLUP   1U
#define AT32_PUPD_PULLDOWN 2U

#define AT32_PINCFG_DRV_GET(pin)  (((pin) >> AT32_PINCFG_DRV_POS) & AT32_PINCFG_DRV_MSK)
#define AT32_PINCFG_OD_GET(pin)   (((pin) >> AT32_PINCFG_OD_POS) & AT32_PINCFG_OD_MSK)
#define AT32_PINCFG_PUPD_GET(pin) (((pin) >> AT32_PINCFG_PUPD_POS) & AT32_PINCFG_PUPD_MSK)

#define Z_PINCTRL_STATE_PIN_INIT(node_id, prop, idx)                                               \
	(DT_PROP_BY_IDX(node_id, prop, idx) |                                                      \
	 (DT_ENUM_IDX(node_id, drive_strength) << AT32_PINCFG_DRV_POS) |                           \
	 (DT_PROP(node_id, drive_open_drain) << AT32_PINCFG_OD_POS) |                              \
	 ((AT32_PUPD_PULLUP * DT_PROP(node_id, bias_pull_up)) << AT32_PINCFG_PUPD_POS) |           \
	 ((AT32_PUPD_PULLDOWN * DT_PROP(node_id, bias_pull_down)) << AT32_PINCFG_PUPD_POS)),

#define Z_PINCTRL_STATE_PINS_INIT(node_id, prop)                                                   \
	{DT_FOREACH_CHILD_VARGS(DT_PHANDLE(node_id, prop), DT_FOREACH_PROP_ELEM, pinmux,           \
				Z_PINCTRL_STATE_PIN_INIT)}

#ifdef __cplusplus
}
#endif

#endif /* ZEPHYR_SOC_ARTERY_AT32_AT32F403A_PINCTRL_SOC_H_ */
