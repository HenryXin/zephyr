/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Allwinner H3 EMAC register map (datasheet 8.9.4). This is not the
 * Synopsys DesignWare MAC register map.
 */

#ifndef ZEPHYR_DRIVERS_ETHERNET_ETH_SUN8I_EMAC_PRIV_H_
#define ZEPHYR_DRIVERS_ETHERNET_ETH_SUN8I_EMAC_PRIV_H_

#include <stdint.h>

#include <zephyr/sys/util.h>

#define SUN8I_EMAC_BASIC_CTL0   0x00
#define SUN8I_EMAC_BASIC_CTL1   0x04
#define SUN8I_EMAC_INT_STA      0x08
#define SUN8I_EMAC_INT_EN       0x0c
#define SUN8I_EMAC_TX_CTL0      0x10
#define SUN8I_EMAC_TX_CTL1      0x14
#define SUN8I_EMAC_TX_DESC_LIST 0x20
#define SUN8I_EMAC_RX_CTL0      0x24
#define SUN8I_EMAC_RX_CTL1      0x28
#define SUN8I_EMAC_RX_DESC_LIST 0x34
#define SUN8I_EMAC_RX_FRM_FLT   0x38
#define SUN8I_EMAC_MII_CMD      0x48
#define SUN8I_EMAC_MII_DATA     0x4c
#define SUN8I_EMAC_ADDR_HI(n)   (0x50U + (8U * (n)))
#define SUN8I_EMAC_ADDR_LO(n)   (0x54U + (8U * (n)))

/* BASIC_CTL0: SPEED in bits 3:2, DUPLEX in bit 0. */
#define SUN8I_EMAC_SPEED_1000 0U
#define SUN8I_EMAC_SPEED_100  (0x3U << 2)
#define SUN8I_EMAC_SPEED_10   (0x2U << 2)
#define SUN8I_EMAC_DUPLEX_FULL BIT(0)

/* BASIC_CTL1 */
#define SUN8I_EMAC_BURST_LEN_SHIFT 24
#define SUN8I_EMAC_SOFT_RST        BIT(0)

/* INT_STA / INT_EN */
#define SUN8I_EMAC_INT_TX    BIT(0)
#define SUN8I_EMAC_INT_RX    BIT(8)
#define SUN8I_EMAC_INT_RX_UA BIT(9)

/* TX_CTL0 / RX_CTL0 */
#define SUN8I_EMAC_TX_EN     BIT(31)
#define SUN8I_EMAC_RX_EN     BIT(31)
#define SUN8I_EMAC_RX_STRIP_FCS BIT(28)

/* TX_CTL1. Bit 2 is reserved in the manual; it lets the DMA move to the
 * next frame while store-and-forward is still finishing the current one.
 */
#define SUN8I_EMAC_TX_DMA_START BIT(31)
#define SUN8I_EMAC_TX_DMA_EN    BIT(30)
#define SUN8I_EMAC_TX_NEXT_FRM  BIT(2)
#define SUN8I_EMAC_TX_MD        BIT(1)

/* RX_CTL1 */
#define SUN8I_EMAC_RX_DMA_START BIT(31)
#define SUN8I_EMAC_RX_DMA_EN    BIT(30)
#define SUN8I_EMAC_RX_MD        BIT(1)

/* RX_FRM_FLT: bit 13 selects "receive all control frames". */
#define SUN8I_EMAC_FLT_ALLMULTI BIT(16)
#define SUN8I_EMAC_FLT_CTL      BIT(13)
#define SUN8I_EMAC_FLT_PROM     BIT(31)
#define SUN8I_EMAC_FLT_NORMAL   (SUN8I_EMAC_FLT_ALLMULTI | SUN8I_EMAC_FLT_CTL)

/* MII_CMD */
#define SUN8I_EMAC_MDC_DIV_128 (0x3U << 20)
#define SUN8I_EMAC_MII_WR      BIT(1)
#define SUN8I_EMAC_MII_BUSY    BIT(0)

/* Descriptor word 0 ownership. Set by the CPU, cleared by the DMA. */
#define SUN8I_DESC_OWN BIT(31)

/* TX descriptor word 1 */
#define SUN8I_TX_INT  BIT(31)
#define SUN8I_TX_LAST BIT(30)
#define SUN8I_TX_FIR  BIT(29)

/* RX descriptor word 0 */
#define SUN8I_RX_LEN_SHIFT 16
#define SUN8I_RX_LEN_MASK  0x3fffU
#define SUN8I_RX_LAST      BIT(8)
#define SUN8I_RX_DAF_FAIL  BIT(30)
#define SUN8I_RX_ERR_MASK  (BIT(14) | BIT(11) | BIT(6) | BIT(4) | BIT(3) | BIT(1))

/* System control EMAC_EPHY_CLK_REG, datasheet 4.5.3.2. */
#define SUN8I_SYSCON_EMAC_CLK 0x30
#define SUN8I_SYSCON_CLK_24M  BIT(18)
#define SUN8I_SYSCON_LED_POL  BIT(17)
#define SUN8I_SYSCON_SELECT   BIT(15)
#define SUN8I_SYSCON_PHY_ADDR_SHIFT 20

/* CCU, datasheet 4.3.5. Base 0x01C20000. */
#define SUN8I_CCU_GATE0    0x060
#define SUN8I_CCU_GATE4    0x070
#define SUN8I_CCU_RST0     0x2c0
#define SUN8I_CCU_RST2     0x2c8
#define SUN8I_CCU_EMAC_BIT BIT(17)
#define SUN8I_CCU_EPHY_BIT BIT(0)
#define SUN8I_CCU_EPHY_RST BIT(2)

#endif /* ZEPHYR_DRIVERS_ETHERNET_ETH_SUN8I_EMAC_PRIV_H_ */
