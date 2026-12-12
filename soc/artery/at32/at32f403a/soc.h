/*
 * Copyright (c) 2026 The Zephyr Project Contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZEPHYR_SOC_ARTERY_AT32_AT32F403A_SOC_H_
#define ZEPHYR_SOC_ARTERY_AT32_AT32F403A_SOC_H_

#include <zephyr/sys/util.h>

#ifndef _ASMLANGUAGE

/* CMSIS Cortex-M4 configuration for Artery AT32F403A */
#define __CM4_REV              0x0001U
#define __MPU_PRESENT          1U
#define __NVIC_PRIO_BITS       4U
#define __Vendor_SysTickConfig 0U
#define __FPU_PRESENT          1U

typedef enum {
	/* Cortex-M4 processor exceptions */
	NonMaskableInt_IRQn   = -14,
	HardFault_IRQn        = -13,
	MemoryManagement_IRQn = -12,
	BusFault_IRQn         = -11,
	UsageFault_IRQn       = -10,
	SVCall_IRQn           = -5,
	DebugMonitor_IRQn     = -4,
	PendSV_IRQn           = -2,
	SysTick_IRQn          = -1,

	/* AT32F403A peripheral interrupts */
	WWDT_IRQn                = 0,
	PVM_IRQn                 = 1,
	TAMPER_IRQn              = 2,
	RTC_IRQn                 = 3,
	FLASH_IRQn               = 4,
	CRM_IRQn                 = 5,
	EXINT0_IRQn              = 6,
	EXINT1_IRQn              = 7,
	EXINT2_IRQn              = 8,
	EXINT3_IRQn              = 9,
	EXINT4_IRQn              = 10,
	DMA1_Channel1_IRQn       = 11,
	DMA1_Channel2_IRQn       = 12,
	DMA1_Channel3_IRQn       = 13,
	DMA1_Channel4_IRQn       = 14,
	DMA1_Channel5_IRQn       = 15,
	DMA1_Channel6_IRQn       = 16,
	DMA1_Channel7_IRQn       = 17,
	ADC1_2_IRQn              = 18,
	USBFS_H_CAN1_TX_IRQn     = 19,
	USBFS_L_CAN1_RX0_IRQn    = 20,
	CAN1_RX1_IRQn            = 21,
	CAN1_SE_IRQn             = 22,
	EXINT9_5_IRQn            = 23,
	TMR1_BRK_TMR9_IRQn       = 24,
	TMR1_OVF_TMR10_IRQn      = 25,
	TMR1_TRG_HALL_TMR11_IRQn = 26,
	TMR1_CH_IRQn             = 27,
	TMR2_GLOBAL_IRQn         = 28,
	TMR3_GLOBAL_IRQn         = 29,
	TMR4_GLOBAL_IRQn         = 30,
	I2C1_EVT_IRQn            = 31,
	I2C1_ERR_IRQn            = 32,
	I2C2_EVT_IRQn            = 33,
	I2C2_ERR_IRQn            = 34,
	SPI1_IRQn                = 35,
	SPI2_I2S2EXT_IRQn        = 36,
	USART1_IRQn              = 37,
	USART2_IRQn              = 38,
	USART3_IRQn              = 39,
	EXINT15_10_IRQn          = 40,
	RTCAlarm_IRQn            = 41,
	USBFSWakeUp_IRQn         = 42,
	TMR8_BRK_TMR12_IRQn      = 43,
	TMR8_OVF_TMR13_IRQn      = 44,
	TMR8_TRG_HALL_TMR14_IRQn = 45,
	TMR8_CH_IRQn             = 46,
	ADC3_IRQn                = 47,
	XMC_IRQn                 = 48,
	SDIO1_IRQn               = 49,
	TMR5_GLOBAL_IRQn         = 50,
	SPI3_I2S3EXT_IRQn        = 51,
	UART4_IRQn               = 52,
	UART5_IRQn               = 53,
	TMR6_GLOBAL_IRQn         = 54,
	TMR7_GLOBAL_IRQn         = 55,
	DMA2_Channel1_IRQn       = 56,
	DMA2_Channel2_IRQn       = 57,
	DMA2_Channel3_IRQn       = 58,
	DMA2_Channel4_5_IRQn     = 59,
	SDIO2_IRQn               = 60,
	I2C3_EVT_IRQn            = 61,
	I2C3_ERR_IRQn            = 62,
	SPI4_IRQn                = 63,
	CAN2_TX_IRQn             = 68,
	CAN2_RX0_IRQn            = 69,
	CAN2_RX1_IRQn            = 70,
	CAN2_SE_IRQn             = 71,
	ACC_IRQn                 = 72,
	USBFS_MAPH_IRQn          = 73,
	USBFS_MAPL_IRQn          = 74,
	DMA2_Channel6_7_IRQn     = 75,
	USART6_IRQn              = 76,
	UART7_IRQn               = 77,
	UART8_IRQn               = 78,
} IRQn_Type;

#include <core_cm4.h>

#endif /* !_ASMLANGUAGE */

/* Base addresses */
#define AT32_CRM_BASE   0x40021000U
#define AT32_IOMUX_BASE 0x40010000U
#define AT32_GPIOA_BASE 0x40010800U
#define AT32_GPIO_STEP  0x0400U

/* CRM register offsets */
#define AT32_CRM_CTRL_OFFSET    0x00U
#define AT32_CRM_CFG_OFFSET     0x04U
#define AT32_CRM_CLKINT_OFFSET  0x08U
#define AT32_CRM_APB2RST_OFFSET 0x0CU
#define AT32_CRM_APB1RST_OFFSET 0x10U
#define AT32_CRM_AHBEN_OFFSET   0x14U
#define AT32_CRM_APB2EN_OFFSET  0x18U
#define AT32_CRM_APB1EN_OFFSET  0x1CU
#define AT32_CRM_BPDC_OFFSET    0x20U
#define AT32_CRM_CTRLSTS_OFFSET 0x24U
#define AT32_CRM_MISC1_OFFSET   0x30U
#define AT32_CRM_MISC2_OFFSET   0x50U
#define AT32_CRM_MISC3_OFFSET   0x54U

/* CRM_CTRL bits */
#define AT32_CRM_CTRL_HICKEN   BIT(0)
#define AT32_CRM_CTRL_HICKSTBL BIT(1)
#define AT32_CRM_CTRL_HEXTEN   BIT(16)
#define AT32_CRM_CTRL_HEXTSTBL BIT(17)
#define AT32_CRM_CTRL_HEXTBYPS BIT(18)
#define AT32_CRM_CTRL_CFDEN    BIT(19)
#define AT32_CRM_CTRL_PLLEN    BIT(24)
#define AT32_CRM_CTRL_PLLSTBL  BIT(25)

/* CRM_CFG bits */
#define AT32_CRM_CFG_SCLKSEL_POS    0U
#define AT32_CRM_CFG_SCLKSEL_MSK    (0x3U << AT32_CRM_CFG_SCLKSEL_POS)
#define AT32_CRM_CFG_SCLKSTS_POS    2U
#define AT32_CRM_CFG_SCLKSTS_MSK    (0x3U << AT32_CRM_CFG_SCLKSTS_POS)
#define AT32_CRM_CFG_AHBDIV_POS     4U
#define AT32_CRM_CFG_AHBDIV_MSK     (0xFU << AT32_CRM_CFG_AHBDIV_POS)
#define AT32_CRM_CFG_APB1DIV_POS    8U
#define AT32_CRM_CFG_APB1DIV_MSK    (0x7U << AT32_CRM_CFG_APB1DIV_POS)
#define AT32_CRM_CFG_APB2DIV_POS    11U
#define AT32_CRM_CFG_APB2DIV_MSK    (0x7U << AT32_CRM_CFG_APB2DIV_POS)
#define AT32_CRM_CFG_PLLRCS         BIT(16)
#define AT32_CRM_CFG_PLLHEXTDIV     BIT(17)
#define AT32_CRM_CFG_PLLMULT_L_POS  18U
#define AT32_CRM_CFG_PLLMULT_L_MSK  (0xFU << AT32_CRM_CFG_PLLMULT_L_POS)
#define AT32_CRM_CFG_PLLMULT_H_POS  29U
#define AT32_CRM_CFG_PLLMULT_H_MSK  (0x3U << AT32_CRM_CFG_PLLMULT_H_POS)
#define AT32_CRM_CFG_PLLRANGE       BIT(31)

#define AT32_CRM_SCLK_HICK 0x0U
#define AT32_CRM_SCLK_HEXT 0x1U
#define AT32_CRM_SCLK_PLL  0x2U

/* CRM_MISC1 bits */
#define AT32_CRM_MISC1_HICKDIV BIT(25)

/* CRM_MISC3 bits */
#define AT32_CRM_MISC3_AUTO_STEP_POS 4U
#define AT32_CRM_MISC3_AUTO_STEP_MSK (0x3U << AT32_CRM_MISC3_AUTO_STEP_POS)
#define AT32_CRM_MISC3_HICK_TO_SCLK  BIT(9)
#define AT32_CRM_MISC3_HEXTDIV_POS   12U
#define AT32_CRM_MISC3_HEXTDIV_MSK   (0x3U << AT32_CRM_MISC3_HEXTDIV_POS)

/* GPIO register offsets */
#define AT32_GPIO_CFGLR_OFFSET 0x00U
#define AT32_GPIO_CFGHR_OFFSET 0x04U
#define AT32_GPIO_IDT_OFFSET   0x08U
#define AT32_GPIO_ODT_OFFSET   0x0CU
#define AT32_GPIO_SCR_OFFSET   0x10U
#define AT32_GPIO_CLR_OFFSET   0x14U
#define AT32_GPIO_WPR_OFFSET   0x18U
#define AT32_GPIO_HDRV_OFFSET  0x3CU

/* USART register offsets */
#define AT32_USART_STS_OFFSET   0x00U
#define AT32_USART_DT_OFFSET    0x04U
#define AT32_USART_BAUDR_OFFSET 0x08U
#define AT32_USART_CTRL1_OFFSET 0x0CU
#define AT32_USART_CTRL2_OFFSET 0x10U
#define AT32_USART_CTRL3_OFFSET 0x14U
#define AT32_USART_GDIV_OFFSET  0x18U

/* USART_STS bits */
#define AT32_USART_STS_PERR  BIT(0)
#define AT32_USART_STS_FERR  BIT(1)
#define AT32_USART_STS_NERR  BIT(2)
#define AT32_USART_STS_ROERR BIT(3)
#define AT32_USART_STS_RDBF  BIT(5)
#define AT32_USART_STS_TDC   BIT(6)
#define AT32_USART_STS_TDBE  BIT(7)

/* USART_CTRL1 bits */
#define AT32_USART_CTRL1_REN     BIT(2)
#define AT32_USART_CTRL1_TEN     BIT(3)
#define AT32_USART_CTRL1_RDBFIEN BIT(5)
#define AT32_USART_CTRL1_TDCIEN  BIT(6)
#define AT32_USART_CTRL1_TDBEIEN BIT(7)
#define AT32_USART_CTRL1_PERRIEN BIT(8)
#define AT32_USART_CTRL1_PSEL    BIT(9)
#define AT32_USART_CTRL1_PEN     BIT(10)
#define AT32_USART_CTRL1_DBN     BIT(12)
#define AT32_USART_CTRL1_UEN     BIT(13)

/* USART_CTRL2 bits */
#define AT32_USART_CTRL2_STOPBN_POS 12U
#define AT32_USART_CTRL2_STOPBN_MSK (0x3U << AT32_USART_CTRL2_STOPBN_POS)

/* USART_CTRL3 bits */
#define AT32_USART_CTRL3_RTSEN BIT(8)
#define AT32_USART_CTRL3_CTSEN BIT(9)

#endif /* ZEPHYR_SOC_ARTERY_AT32_AT32F403A_SOC_H_ */
