/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Allwinner H3 EMAC (datasheet 8.9). DMA uses a linked list of 4-word
 * descriptors, not a Synopsys DesignWare ring. This init gates the EMAC
 * and internal PHY clocks, selects the internal PHY, and soft-resets
 * the MAC before the MDIO and PHY drivers run at the same priority.
 */

#define DT_DRV_COMPAT allwinner_sun8i_h3_emac

#include <errno.h>
#include <string.h>

#include <zephyr/cache.h>
#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/kernel/mm.h>
#include <zephyr/net/ethernet.h>
#include <zephyr/net/net_pkt.h>
#include <zephyr/net/phy.h>
#include <zephyr/sys/barrier.h>
#include <zephyr/sys/sys_io.h>

#include "eth_sun8i_emac_priv.h"

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(sun8i_emac, CONFIG_ETHERNET_LOG_LEVEL);

#define SUN8I_EMAC_TX_DESC 4
#define SUN8I_EMAC_RX_DESC 8
#define SUN8I_EMAC_BUF_SIZE 1536
#define SUN8I_EMAC_TX_TIMEOUT_MS 100
#define SUN8I_EMAC_MIN_FRAME 60
#define SUN8I_EMAC_ETH_LEN_MAX 1500
#define SUN8I_EMAC_RESET_TIMEOUT_US 100000
#define SUN8I_EMAC_RESET_POLL_US    100

#if defined(CONFIG_DCACHE) && (CONFIG_DCACHE_LINE_SIZE > 0)
#define SUN8I_EMAC_DMA_ALIGN CONFIG_DCACHE_LINE_SIZE
#else
#define SUN8I_EMAC_DMA_ALIGN 4
#endif

struct sun8i_emac_desc {
	uint32_t status;
	uint32_t size;
	uint32_t buf;
	uint32_t next;
} __aligned(SUN8I_EMAC_DMA_ALIGN);

BUILD_ASSERT((SUN8I_EMAC_BUF_SIZE % SUN8I_EMAC_DMA_ALIGN) == 0, "buffer spans a cache line");
BUILD_ASSERT(SUN8I_EMAC_BUF_SIZE <= 2047, "buffer size does not fit the descriptor");
BUILD_ASSERT((sizeof(struct sun8i_emac_desc) % SUN8I_EMAC_DMA_ALIGN) == 0,
	     "descriptor is not one cache line");

struct sun8i_emac_config {
	uintptr_t base;
	uintptr_t syscon;
	uintptr_t ccu;
	const struct device *phy;
	uint8_t phy_addr;
	bool leds_active_low;
	struct net_eth_mac_config mac_cfg;
	void (*irq_config)(void);
};

struct sun8i_emac_data {
	struct sun8i_emac_desc tx_desc[SUN8I_EMAC_TX_DESC];
	struct sun8i_emac_desc rx_desc[SUN8I_EMAC_RX_DESC];
	uint8_t tx_buf[SUN8I_EMAC_TX_DESC][SUN8I_EMAC_BUF_SIZE] __aligned(SUN8I_EMAC_DMA_ALIGN);
	uint8_t rx_buf[SUN8I_EMAC_RX_DESC][SUN8I_EMAC_BUF_SIZE] __aligned(SUN8I_EMAC_DMA_ALIGN);

	struct k_spinlock lock;
	struct k_mutex tx_lock;
	struct k_sem tx_sem;
	struct k_sem rx_sem;
	struct k_thread rx_thread;
	K_KERNEL_STACK_MEMBER(rx_stack, CONFIG_ETH_SUN8I_EMAC_RX_THREAD_STACK_SIZE);

	struct net_if *iface;
	uint8_t mac_addr[NET_ETH_ADDR_LEN];
	uint8_t tx_idx;
	uint8_t rx_idx;
	enum phy_link_speed speed;
	bool link_up;
	bool started;
	bool mac_on;
	bool promisc;
};

static void sun8i_wr(uintptr_t base, uint32_t off, uint32_t val)
{
	sys_write32(val, (mm_reg_t)(base + off));
}

static uint32_t sun8i_rd(uintptr_t base, uint32_t off)
{
	return sys_read32((mm_reg_t)(base + off));
}

static void sun8i_emac_flush(void *addr, size_t len)
{
	sys_cache_data_flush_range(addr, len);
	barrier_dsync_fence_full();
}

static void sun8i_emac_invd(void *addr, size_t len)
{
	sys_cache_data_invd_range(addr, len);
	barrier_dsync_fence_full();
}

static bool sun8i_emac_desc_owned(struct sun8i_emac_desc *desc)
{
	sun8i_emac_invd(desc, sizeof(*desc));
	return (desc->status & SUN8I_DESC_OWN) != 0U;
}

static void sun8i_emac_write_addr(uintptr_t base, const uint8_t *addr)
{
	uint32_t hi;
	uint32_t lo;

	hi = ((uint32_t)addr[5] << 8) | addr[4];
	lo = ((uint32_t)addr[3] << 24) | ((uint32_t)addr[2] << 16) | ((uint32_t)addr[1] << 8) |
	     addr[0];
	sun8i_wr(base, SUN8I_EMAC_ADDR_HI(0), hi);
	sun8i_wr(base, SUN8I_EMAC_ADDR_LO(0), lo);
}

static uint32_t sun8i_emac_basic_ctl0(enum phy_link_speed speed)
{
	uint32_t ctl = 0U;

	if ((PHY_LINK_IS_FULL_DUPLEX(speed)) != 0) {
		ctl |= SUN8I_EMAC_DUPLEX_FULL;
	}

	if ((PHY_LINK_IS_SPEED_1000M(speed)) != 0) {
		ctl |= SUN8I_EMAC_SPEED_1000;
	} else if ((PHY_LINK_IS_SPEED_10M(speed)) != 0) {
		ctl |= SUN8I_EMAC_SPEED_10;
	} else {
		ctl |= SUN8I_EMAC_SPEED_100;
	}

	return ctl;
}

static void sun8i_emac_kick_tx(uintptr_t base)
{
	uint32_t val = sun8i_rd(base, SUN8I_EMAC_TX_CTL1);

	val |= SUN8I_EMAC_TX_DMA_EN | SUN8I_EMAC_TX_DMA_START | SUN8I_EMAC_TX_MD |
	       SUN8I_EMAC_TX_NEXT_FRM;
	sun8i_wr(base, SUN8I_EMAC_TX_CTL1, val);
}

static void sun8i_emac_kick_rx(uintptr_t base)
{
	uint32_t val = sun8i_rd(base, SUN8I_EMAC_RX_CTL1);

	val |= SUN8I_EMAC_RX_DMA_EN | SUN8I_EMAC_RX_DMA_START | SUN8I_EMAC_RX_MD;
	sun8i_wr(base, SUN8I_EMAC_RX_CTL1, val);
}

/* Caller holds data->lock. */
static void sun8i_emac_apply_locked(struct sun8i_emac_data *data, uintptr_t base, bool on)
{
	uint32_t tx = sun8i_rd(base, SUN8I_EMAC_TX_CTL0);
	uint32_t rx = sun8i_rd(base, SUN8I_EMAC_RX_CTL0);
	uint32_t tx1 = sun8i_rd(base, SUN8I_EMAC_TX_CTL1);
	uint32_t rx1 = sun8i_rd(base, SUN8I_EMAC_RX_CTL1);
	uint32_t filt = SUN8I_EMAC_FLT_NORMAL;

	data->mac_on = on;

	if (data->promisc) {
		filt = SUN8I_EMAC_FLT_PROM;
	}
	sun8i_wr(base, SUN8I_EMAC_RX_FRM_FLT, filt);

	if (on) {
		sun8i_wr(base, SUN8I_EMAC_BASIC_CTL0, sun8i_emac_basic_ctl0(data->speed));
		tx |= SUN8I_EMAC_TX_EN;
		rx |= SUN8I_EMAC_RX_EN | SUN8I_EMAC_RX_STRIP_FCS;
		tx1 |= SUN8I_EMAC_TX_DMA_EN | SUN8I_EMAC_TX_DMA_START | SUN8I_EMAC_TX_MD |
		       SUN8I_EMAC_TX_NEXT_FRM;
		rx1 |= SUN8I_EMAC_RX_DMA_EN | SUN8I_EMAC_RX_DMA_START | SUN8I_EMAC_RX_MD;
	} else {
		tx &= ~SUN8I_EMAC_TX_EN;
		rx &= ~SUN8I_EMAC_RX_EN;
		tx1 &= ~SUN8I_EMAC_TX_DMA_EN;
		rx1 &= ~SUN8I_EMAC_RX_DMA_EN;
	}

	sun8i_wr(base, SUN8I_EMAC_TX_CTL0, tx);
	sun8i_wr(base, SUN8I_EMAC_RX_CTL0, rx);
	sun8i_wr(base, SUN8I_EMAC_TX_CTL1, tx1);
	sun8i_wr(base, SUN8I_EMAC_RX_CTL1, rx1);
}

static void sun8i_emac_refresh(const struct device *dev)
{
	struct sun8i_emac_data *data = dev->data;
	const struct sun8i_emac_config *cfg = dev->config;
	k_spinlock_key_t key;
	bool on;

	key = k_spin_lock(&data->lock);
	on = data->started && data->link_up;
	sun8i_emac_apply_locked(data, cfg->base, on);
	k_spin_unlock(&data->lock, key);
}

static void sun8i_emac_phy_cb(const struct device *phy, struct phy_link_state *state,
			      void *user_data)
{
	const struct device *dev = user_data;
	struct sun8i_emac_data *data = dev->data;
	k_spinlock_key_t key;

	ARG_UNUSED(phy);

	key = k_spin_lock(&data->lock);
	data->link_up = state->is_up;
	data->speed = state->speed;
	k_spin_unlock(&data->lock, key);

	if (data->iface != NULL) {
		net_eth_carrier_set(data->iface, state->is_up);
	}

	sun8i_emac_refresh(dev);
}

static int sun8i_emac_send(const struct device *dev, struct net_pkt *pkt)
{
	struct sun8i_emac_data *data = dev->data;
	const struct sun8i_emac_config *cfg = dev->config;
	struct sun8i_emac_desc *desc;
	uint8_t *buf;
	k_timepoint_t end;
	k_spinlock_key_t key;
	size_t len;
	int ret;

	len = net_pkt_get_len(pkt);
	if ((len == 0U) || (len > SUN8I_EMAC_BUF_SIZE)) {
		return -EMSGSIZE;
	}

	if (!data->started || !data->link_up) {
		return -EIO;
	}

	k_mutex_lock(&data->tx_lock, K_FOREVER);

	desc = &data->tx_desc[data->tx_idx];
	buf = data->tx_buf[data->tx_idx];
	end = sys_timepoint_calc(K_MSEC(SUN8I_EMAC_TX_TIMEOUT_MS));

	while (sun8i_emac_desc_owned(desc)) {
		if (sys_timepoint_expired(end)) {
			k_mutex_unlock(&data->tx_lock);
			LOG_ERR("TX timeout");
			return -ETIMEDOUT;
		}

		(void)k_sem_take(&data->tx_sem, K_MSEC(10));
	}

	ret = net_pkt_read(pkt, buf, len);
	if (ret != 0) {
		k_mutex_unlock(&data->tx_lock);
		return ret;
	}

	if (len < SUN8I_EMAC_MIN_FRAME) {
		memset(&buf[len], 0, SUN8I_EMAC_MIN_FRAME - len);
		len = SUN8I_EMAC_MIN_FRAME;
	}

	sun8i_emac_flush(buf, SUN8I_EMAC_BUF_SIZE);

	desc->size = SUN8I_TX_FIR | SUN8I_TX_LAST | SUN8I_TX_INT | (uint32_t)len;
	barrier_dmem_fence_full();
	desc->status = SUN8I_DESC_OWN;
	sun8i_emac_flush(desc, sizeof(*desc));

	data->tx_idx = (data->tx_idx + 1U) % SUN8I_EMAC_TX_DESC;

	key = k_spin_lock(&data->lock);
	if (data->mac_on) {
		sun8i_emac_kick_tx(cfg->base);
	}
	k_spin_unlock(&data->lock, key);

	k_mutex_unlock(&data->tx_lock);
	return 0;
}

static void sun8i_emac_rx_rearm(struct sun8i_emac_desc *desc)
{
	desc->size = SUN8I_EMAC_BUF_SIZE;
	barrier_dmem_fence_full();
	desc->status = SUN8I_DESC_OWN;
	sun8i_emac_flush(desc, sizeof(*desc));
}

static void sun8i_emac_rx(const struct device *dev)
{
	struct sun8i_emac_data *data = dev->data;
	const struct sun8i_emac_config *cfg = dev->config;
	k_spinlock_key_t key;
	bool rearmed = false;

	while (true) {
		struct sun8i_emac_desc *desc = &data->rx_desc[data->rx_idx];
		uint8_t *buf = data->rx_buf[data->rx_idx];
		struct net_pkt *pkt;
		uint32_t status;
		uint32_t len;
		uint16_t lt;
		int ret;

		if (sun8i_emac_desc_owned(desc)) {
			break;
		}

		status = desc->status;
		len = (status >> SUN8I_RX_LEN_SHIFT) & SUN8I_RX_LEN_MASK;

		if (((status & SUN8I_RX_LAST) == 0U) || ((status & SUN8I_RX_DAF_FAIL) != 0U) ||
		    ((status & SUN8I_RX_ERR_MASK) != 0U) || (len < 14U) ||
		    (len > SUN8I_EMAC_BUF_SIZE)) {
			LOG_DBG("drop RX status 0x%08x len %u", status, len);
			sun8i_emac_rx_rearm(desc);
			rearmed = true;
			data->rx_idx = (data->rx_idx + 1U) % SUN8I_EMAC_RX_DESC;
			continue;
		}

		sun8i_emac_invd(buf, SUN8I_EMAC_BUF_SIZE);

		/*
		 * STRIP_FCS removes the FCS only when the Ethernet length
		 * field is <= 1500. Ethernet II frames keep the FCS, so
		 * drop those four bytes before the stack sees the frame.
		 */
		lt = ((uint16_t)buf[12] << 8) | buf[13];
		if (lt > SUN8I_EMAC_ETH_LEN_MAX) {
			if (len < 18U) {
				sun8i_emac_rx_rearm(desc);
				rearmed = true;
				data->rx_idx = (data->rx_idx + 1U) % SUN8I_EMAC_RX_DESC;
				continue;
			}
			len -= 4U;
		}

		pkt = net_pkt_rx_alloc_with_buffer(data->iface, len, NET_AF_UNSPEC, 0, K_NO_WAIT);
		if (pkt == NULL) {
			LOG_ERR("RX buffer alloc failed");
			sun8i_emac_rx_rearm(desc);
			rearmed = true;
			data->rx_idx = (data->rx_idx + 1U) % SUN8I_EMAC_RX_DESC;
			continue;
		}

		if (net_pkt_write(pkt, buf, len) != 0) {
			net_pkt_unref(pkt);
			sun8i_emac_rx_rearm(desc);
			rearmed = true;
			data->rx_idx = (data->rx_idx + 1U) % SUN8I_EMAC_RX_DESC;
			continue;
		}

		ret = net_recv_data(data->iface, pkt);
		if (ret < 0) {
			LOG_ERR("RX enqueue failed (%d)", ret);
			net_pkt_unref(pkt);
		}

		sun8i_emac_rx_rearm(desc);
		rearmed = true;
		data->rx_idx = (data->rx_idx + 1U) % SUN8I_EMAC_RX_DESC;
	}

	if (rearmed) {
		key = k_spin_lock(&data->lock);
		if (data->mac_on) {
			sun8i_emac_kick_rx(cfg->base);
		}
		k_spin_unlock(&data->lock, key);
	}
}

static void sun8i_emac_rx_thread(void *p1, void *p2, void *p3)
{
	const struct device *dev = p1;
	struct sun8i_emac_data *data = dev->data;

	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	while (true) {
		(void)k_sem_take(&data->rx_sem, K_FOREVER);
		if (data->iface == NULL) {
			continue;
		}
		sun8i_emac_rx(dev);
	}
}

static void sun8i_emac_isr(const struct device *dev)
{
	const struct sun8i_emac_config *cfg = dev->config;
	struct sun8i_emac_data *data = dev->data;
	uint32_t sta = sun8i_rd(cfg->base, SUN8I_EMAC_INT_STA);

	if (sta == 0U) {
		return;
	}

	sun8i_wr(cfg->base, SUN8I_EMAC_INT_STA, sta);

	if ((sta & SUN8I_EMAC_INT_TX) != 0U) {
		k_sem_give(&data->tx_sem);
	}

	if ((sta & (SUN8I_EMAC_INT_RX | SUN8I_EMAC_INT_RX_UA)) != 0U) {
		k_sem_give(&data->rx_sem);
	}
}

static void sun8i_ccu_update(uintptr_t ccu, uint32_t off, uint32_t mask, bool set)
{
	uint32_t val = sun8i_rd(ccu, off);

	if (set) {
		val |= mask;
	} else {
		val &= ~mask;
	}

	sun8i_wr(ccu, off, val);
}

static int sun8i_emac_soft_reset(uintptr_t base)
{
	uint32_t val;
	int i;

	val = sun8i_rd(base, SUN8I_EMAC_BASIC_CTL1);
	sun8i_wr(base, SUN8I_EMAC_BASIC_CTL1, val | SUN8I_EMAC_SOFT_RST);

	/* 1000 * 100 us = 100 ms. Boards with no cable need the long poll. */
	for (i = 0; i < (SUN8I_EMAC_RESET_TIMEOUT_US / SUN8I_EMAC_RESET_POLL_US); i++) {
		val = sun8i_rd(base, SUN8I_EMAC_BASIC_CTL1);
		if ((val & SUN8I_EMAC_SOFT_RST) == 0U) {
			return 0;
		}

		k_usleep(SUN8I_EMAC_RESET_POLL_US);
	}

	return -ETIMEDOUT;
}

/* Clocks and the internal PHY must be up before the soft reset can finish. */
static int sun8i_emac_hw_up(const struct sun8i_emac_config *cfg)
{
	uint32_t syscon;
	int ret;

	syscon = SUN8I_SYSCON_CLK_24M | SUN8I_SYSCON_SELECT;
	syscon |= ((uint32_t)cfg->phy_addr << SUN8I_SYSCON_PHY_ADDR_SHIFT);
	if (cfg->leds_active_low) {
		syscon |= SUN8I_SYSCON_LED_POL;
	}

	/* Whole register, so a previous RGMII or shutdown setting is gone. */
	sun8i_wr(cfg->syscon, SUN8I_SYSCON_EMAC_CLK, syscon);

	sun8i_ccu_update(cfg->ccu, SUN8I_CCU_GATE0, SUN8I_CCU_EMAC_BIT, true);
	sun8i_ccu_update(cfg->ccu, SUN8I_CCU_RST0, SUN8I_CCU_EMAC_BIT, true);

	sun8i_ccu_update(cfg->ccu, SUN8I_CCU_GATE4, SUN8I_CCU_EPHY_BIT, true);
	/* Pulse the EPHY reset. U-Boot may have left it deasserted. */
	sun8i_ccu_update(cfg->ccu, SUN8I_CCU_RST2, SUN8I_CCU_EPHY_RST, false);
	k_busy_wait(100);
	sun8i_ccu_update(cfg->ccu, SUN8I_CCU_RST2, SUN8I_CCU_EPHY_RST, true);
	k_msleep(1);

	barrier_dsync_fence_full();

	ret = sun8i_emac_soft_reset(cfg->base);
	if (ret != 0) {
		LOG_ERR("EMAC soft reset timed out");
	}

	return ret;
}

static void sun8i_emac_chain(struct sun8i_emac_desc *desc, uint8_t count,
			     uint8_t buf[][SUN8I_EMAC_BUF_SIZE], bool rx)
{
	uint8_t i;

	for (i = 0U; i < count; i++) {
		uint8_t next = (i + 1U) % count;

		desc[i].buf = (uint32_t)k_mem_phys_addr(buf[i]);
		desc[i].next = (uint32_t)k_mem_phys_addr(&desc[next]);
		if (rx) {
			desc[i].size = SUN8I_EMAC_BUF_SIZE;
			desc[i].status = SUN8I_DESC_OWN;
		} else {
			desc[i].size = 0U;
			desc[i].status = 0U;
		}
		sun8i_emac_flush(&desc[i], sizeof(desc[i]));
	}
}

static int sun8i_emac_init(const struct device *dev)
{
	const struct sun8i_emac_config *cfg = dev->config;
	struct sun8i_emac_data *data = dev->data;
	uintptr_t base = cfg->base;
	k_tid_t tid;
	int ret;

	ret = sun8i_emac_hw_up(cfg);
	if (ret != 0) {
		return ret;
	}

	k_mutex_init(&data->tx_lock);
	k_sem_init(&data->tx_sem, 0, K_SEM_MAX_LIMIT);
	k_sem_init(&data->rx_sem, 0, K_SEM_MAX_LIMIT);

	sun8i_wr(base, SUN8I_EMAC_INT_EN, 0U);
	sun8i_wr(base, SUN8I_EMAC_BASIC_CTL1, 8U << SUN8I_EMAC_BURST_LEN_SHIFT);
	sun8i_wr(base, SUN8I_EMAC_RX_CTL0, SUN8I_EMAC_RX_STRIP_FCS);
	sun8i_wr(base, SUN8I_EMAC_TX_CTL1, SUN8I_EMAC_TX_MD | SUN8I_EMAC_TX_NEXT_FRM);
	sun8i_wr(base, SUN8I_EMAC_RX_CTL1, SUN8I_EMAC_RX_MD);
	sun8i_wr(base, SUN8I_EMAC_RX_FRM_FLT, SUN8I_EMAC_FLT_NORMAL);

	sun8i_emac_chain(data->tx_desc, SUN8I_EMAC_TX_DESC, data->tx_buf, false);
	sun8i_emac_chain(data->rx_desc, SUN8I_EMAC_RX_DESC, data->rx_buf, true);

	sun8i_wr(base, SUN8I_EMAC_TX_DESC_LIST, (uint32_t)k_mem_phys_addr(&data->tx_desc[0]));
	sun8i_wr(base, SUN8I_EMAC_RX_DESC_LIST, (uint32_t)k_mem_phys_addr(&data->rx_desc[0]));

	sun8i_wr(base, SUN8I_EMAC_INT_STA, 0x01ffffffU);

	cfg->irq_config();

	sun8i_wr(base, SUN8I_EMAC_INT_EN, SUN8I_EMAC_INT_TX | SUN8I_EMAC_INT_RX);

	tid = k_thread_create(&data->rx_thread, data->rx_stack,
			      CONFIG_ETH_SUN8I_EMAC_RX_THREAD_STACK_SIZE,
			      sun8i_emac_rx_thread, (void *)dev, NULL, NULL,
			      K_PRIO_PREEMPT(CONFIG_ETH_SUN8I_EMAC_RX_THREAD_PRIO),
			      0, K_NO_WAIT);
	(void)k_thread_name_set(tid, "sun8i-emac");

	return 0;
}

static void sun8i_emac_iface_init(struct net_if *iface)
{
	const struct device *dev = net_if_get_device(iface);
	struct sun8i_emac_data *data = dev->data;
	const struct sun8i_emac_config *cfg = dev->config;
	int ret;

	ethernet_init(iface);

	ret = net_eth_mac_load(&cfg->mac_cfg, data->mac_addr);
	if (ret != 0) {
		LOG_ERR("MAC address load failed (%d)", ret);
		return;
	}

	net_if_set_link_addr(iface, data->mac_addr, sizeof(data->mac_addr), NET_LINK_ETHERNET);
	sun8i_emac_write_addr(cfg->base, data->mac_addr);

	net_if_carrier_off(iface);
	data->iface = iface;

	if (!device_is_ready(cfg->phy)) {
		LOG_ERR("PHY device not ready");
		return;
	}

	phy_link_callback_set(cfg->phy, sun8i_emac_phy_cb, (void *)dev);
}

static int sun8i_emac_start(const struct device *dev, struct net_if *iface)
{
	struct sun8i_emac_data *data = dev->data;
	k_spinlock_key_t key;

	ARG_UNUSED(iface);

	key = k_spin_lock(&data->lock);
	data->started = true;
	k_spin_unlock(&data->lock, key);

	sun8i_emac_refresh(dev);
	return 0;
}

static int sun8i_emac_stop(const struct device *dev, struct net_if *iface)
{
	struct sun8i_emac_data *data = dev->data;
	k_spinlock_key_t key;

	ARG_UNUSED(iface);

	key = k_spin_lock(&data->lock);
	data->started = false;
	k_spin_unlock(&data->lock, key);

	sun8i_emac_refresh(dev);
	return 0;
}

static enum ethernet_hw_caps sun8i_emac_caps(const struct device *dev, struct net_if *iface)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(iface);

	return ETHERNET_LINK_10BASE | ETHERNET_LINK_100BASE
#ifdef CONFIG_NET_PROMISCUOUS_MODE
	       | ETHERNET_PROMISC_MODE
#endif
		;
}

static int sun8i_emac_set_config(const struct device *dev, struct net_if *iface,
				 enum ethernet_config_type type,
				 const struct ethernet_config *config)
{
	struct sun8i_emac_data *data = dev->data;
	const struct sun8i_emac_config *cfg = dev->config;

	switch (type) {
	case ETHERNET_CONFIG_TYPE_MAC_ADDRESS:
		memcpy(data->mac_addr, config->mac_address.addr, sizeof(data->mac_addr));
		net_if_set_link_addr(iface, data->mac_addr, sizeof(data->mac_addr),
				     NET_LINK_ETHERNET);
		sun8i_emac_write_addr(cfg->base, data->mac_addr);
		return 0;
#ifdef CONFIG_NET_PROMISCUOUS_MODE
	case ETHERNET_CONFIG_TYPE_PROMISC_MODE:
		data->promisc = config->promisc_mode;
		sun8i_emac_refresh(dev);
		return 0;
#endif
	default:
		break;
	}

	return -ENOTSUP;
}

static const struct device *sun8i_emac_get_phy(const struct device *dev, struct net_if *iface)
{
	const struct sun8i_emac_config *cfg = dev->config;

	ARG_UNUSED(iface);

	return cfg->phy;
}

static DEVICE_API(ethernet, sun8i_emac_api) = {
	.iface_api.init = sun8i_emac_iface_init,
	.get_capabilities = sun8i_emac_caps,
	.set_config = sun8i_emac_set_config,
	.get_phy = sun8i_emac_get_phy,
	.send = sun8i_emac_send,
	.start = sun8i_emac_start,
	.stop = sun8i_emac_stop,
};

#define SUN8I_EMAC_IRQ(inst)                                                                       \
	static void sun8i_emac_irq_config_##inst(void)                                             \
	{                                                                                          \
		IRQ_CONNECT(DT_INST_IRQN(inst), DT_INST_IRQ(inst, priority), sun8i_emac_isr,       \
			    DEVICE_DT_INST_GET(inst), 0);                                          \
		irq_enable(DT_INST_IRQN(inst));                                                    \
	}

#define SUN8I_EMAC_DEVICE(inst)                                                                    \
	BUILD_ASSERT(DT_INST_ENUM_HAS_VALUE(inst, phy_connection_type, mii),                       \
		     "only MII is supported");                                                     \
	BUILD_ASSERT(DT_NODE_HAS_STATUS(DT_CHILD(DT_DRV_INST(inst), mdio), okay),                  \
		     "sun8i EMAC requires its mdio child");                                        \
	BUILD_ASSERT(DT_REG_ADDR(DT_INST_PHANDLE(inst, phy_handle)) <= 31,                         \
		     "PHY address out of range");                                                  \
	SUN8I_EMAC_IRQ(inst)                                                                       \
	static const struct sun8i_emac_config sun8i_emac_cfg_##inst = {                            \
		.base = DT_REG_ADDR(DT_DRV_INST(inst)),                                            \
		.syscon = DT_REG_ADDR(DT_INST_PHANDLE(inst, syscon)),                              \
		.ccu = DT_REG_ADDR(DT_INST_PHANDLE(inst, ccu)),                                    \
		.phy = DEVICE_DT_GET(DT_INST_PHANDLE(inst, phy_handle)),                           \
		.phy_addr = DT_REG_ADDR(DT_INST_PHANDLE(inst, phy_handle)),                        \
		.leds_active_low = DT_PROP(DT_DRV_INST(inst), allwinner_leds_active_low),          \
		.mac_cfg = NET_ETH_MAC_DT_INST_CONFIG_INIT(inst),                                  \
		.irq_config = sun8i_emac_irq_config_##inst,                                        \
	};                                                                                         \
	static struct sun8i_emac_data sun8i_emac_data_##inst;                                      \
	ETH_NET_DEVICE_DT_INST_DEFINE(inst, sun8i_emac_init, NULL, &sun8i_emac_data_##inst,        \
				      &sun8i_emac_cfg_##inst, CONFIG_ETH_INIT_PRIORITY,            \
				      &sun8i_emac_api, NET_ETH_MTU);

DT_INST_FOREACH_STATUS_OKAY(SUN8I_EMAC_DEVICE)
