/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/arch/cpu.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/sys_io.h>
#include <soc.h>

#define AT32_CRM_REG(off) (AT32_CRM_BASE + (off))

#define AT32_HEXT_STARTUP_TIMEOUT 0x3000U
#define AT32_PLL_STARTUP_TIMEOUT  0x10000U

/* PLL multiplication factor 60 is encoded as 59 (0x3B): mult_h=0x3, mult_l=0xB */
#define AT32_PLL_MULT_60 59U

static void at32_crm_reset(void)
{
	uint32_t val;

	/* Ensure HICK is enabled and stable before switching SCLK */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));
	val |= AT32_CRM_CTRL_HICKEN;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));

	while ((sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET)) & AT32_CRM_CTRL_HICKSTBL) == 0U) {
	}

	/* Switch SCLK back to HICK */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_CFG_OFFSET));
	val &= ~AT32_CRM_CFG_SCLKSEL_MSK;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CFG_OFFSET));

	while ((sys_read32(AT32_CRM_REG(AT32_CRM_CFG_OFFSET)) & AT32_CRM_CFG_SCLKSTS_MSK) != 0U) {
	}

	/* Clear HEXTEN, HEXTBYPS, CFDEN, PLLEN */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));
	val &= ~(AT32_CRM_CTRL_HEXTEN | AT32_CRM_CTRL_HEXTBYPS | AT32_CRM_CTRL_CFDEN |
		 AT32_CRM_CTRL_PLLEN);
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));

	/* Reset CFG, MISC1, and clear clock interrupts */
	sys_write32(0U, AT32_CRM_REG(AT32_CRM_CFG_OFFSET));
	sys_write32(0U, AT32_CRM_REG(AT32_CRM_MISC1_OFFSET));
	sys_write32(0x009F0000U, AT32_CRM_REG(AT32_CRM_CLKINT_OFFSET));
}

static void at32_system_clock_init(void)
{
	uint32_t timeout;
	uint32_t val;

	at32_crm_reset();

	/* Enable 8 MHz HEXT */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));
	val |= AT32_CRM_CTRL_HEXTEN;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));

	timeout = AT32_HEXT_STARTUP_TIMEOUT;
	while (((sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET)) & AT32_CRM_CTRL_HEXTSTBL) == 0U) &&
	       (timeout > 0U)) {
		timeout--;
	}

	if ((sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET)) & AT32_CRM_CTRL_HEXTSTBL) == 0U) {
		/* HEXT failed to stabilize; stay on default 8 MHz HICK */
		return;
	}

	/*
	 * Configure PLL: (HEXT / 2) * 60 = 4 MHz * 60 = 240 MHz
	 * AHB = SCLK / 1 = 240 MHz
	 * APB2 = AHB / 2 = 120 MHz (max 120 MHz)
	 * APB1 = AHB / 2 = 120 MHz (max 120 MHz)
	 */
	val = AT32_CRM_CFG_PLLRCS | AT32_CRM_CFG_PLLHEXTDIV | AT32_CRM_CFG_PLLRANGE |
	      (((AT32_PLL_MULT_60 & 0x0FU) << AT32_CRM_CFG_PLLMULT_L_POS) &
	       AT32_CRM_CFG_PLLMULT_L_MSK) |
	      ((((AT32_PLL_MULT_60 >> 4U) & 0x03U) << AT32_CRM_CFG_PLLMULT_H_POS) &
	       AT32_CRM_CFG_PLLMULT_H_MSK) |
	      (0x4U << AT32_CRM_CFG_APB2DIV_POS) | (0x4U << AT32_CRM_CFG_APB1DIV_POS);
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CFG_OFFSET));

	/* Ensure HEXT divider in MISC3 is div-by-2 (0x0) */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_MISC3_OFFSET));
	val &= ~AT32_CRM_MISC3_HEXTDIV_MSK;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_MISC3_OFFSET));

	/* Enable PLL and wait until stable */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));
	val |= AT32_CRM_CTRL_PLLEN;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CTRL_OFFSET));

	timeout = AT32_PLL_STARTUP_TIMEOUT;
	while (((sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET)) & AT32_CRM_CTRL_PLLSTBL) == 0U) &&
	       (timeout > 0U)) {
		timeout--;
	}

	if ((sys_read32(AT32_CRM_REG(AT32_CRM_CTRL_OFFSET)) & AT32_CRM_CTRL_PLLSTBL) == 0U) {
		return;
	}

	/* Enable Artery auto-step mode before switching SCLK above 108 MHz */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_MISC3_OFFSET));
	val |= AT32_CRM_MISC3_AUTO_STEP_MSK;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_MISC3_OFFSET));

	/* Switch SCLK to PLL */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_CFG_OFFSET));
	val = (val & ~AT32_CRM_CFG_SCLKSEL_MSK) |
	      (AT32_CRM_SCLK_PLL << AT32_CRM_CFG_SCLKSEL_POS);
	sys_write32(val, AT32_CRM_REG(AT32_CRM_CFG_OFFSET));

	while (((sys_read32(AT32_CRM_REG(AT32_CRM_CFG_OFFSET)) & AT32_CRM_CFG_SCLKSTS_MSK) >>
		AT32_CRM_CFG_SCLKSTS_POS) != AT32_CRM_SCLK_PLL) {
	}

	/* Disable auto-step mode after switch completes */
	val = sys_read32(AT32_CRM_REG(AT32_CRM_MISC3_OFFSET));
	val &= ~AT32_CRM_MISC3_AUTO_STEP_MSK;
	sys_write32(val, AT32_CRM_REG(AT32_CRM_MISC3_OFFSET));
}

void soc_early_init_hook(void)
{
	at32_system_clock_init();
}
