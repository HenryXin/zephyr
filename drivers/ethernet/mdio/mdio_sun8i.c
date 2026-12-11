/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * MDIO for the Allwinner H3 EMAC. The MAC driver gates the clocks,
 * selects the internal PHY, and soft-resets the MAC before this device
 * initializes. Devicetree order at the shared priority provides that.
 */

#define DT_DRV_COMPAT allwinner_sun8i_h3_mdio

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/drivers/mdio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/sys_io.h>

#include "../eth_sun8i_emac_priv.h"

LOG_MODULE_REGISTER(mdio_sun8i, CONFIG_MDIO_LOG_LEVEL);

#define SUN8I_MDIO_TIMEOUT_US 100000
#define SUN8I_MDIO_POLL_US    100

struct mdio_sun8i_config {
	uintptr_t base;
	const struct device *mac;
};

struct mdio_sun8i_data {
	struct k_mutex lock;
	bool ready;
};

static void sun8i_wr(uintptr_t base, uint32_t off, uint32_t val)
{
	sys_write32(val, (mm_reg_t)(base + off));
}

static uint32_t sun8i_rd(uintptr_t base, uint32_t off)
{
	return sys_read32((mm_reg_t)(base + off));
}

static int mdio_sun8i_init(const struct device *dev)
{
	const struct mdio_sun8i_config *cfg = dev->config;
	struct mdio_sun8i_data *data = dev->data;

	if (!device_is_ready(cfg->mac)) {
		LOG_ERR("EMAC device not ready");
		return -ENODEV;
	}

	k_mutex_init(&data->lock);
	data->ready = true;
	return 0;
}

static int mdio_sun8i_transfer(const struct device *dev, uint8_t prtad, uint8_t regad,
			       uint16_t *data, bool write)
{
	const struct mdio_sun8i_config *cfg = dev->config;
	struct mdio_sun8i_data *dev_data = dev->data;
	uint32_t cmd;
	int i;
	int ret;

	if (!dev_data->ready) {
		return -ENODEV;
	}

	k_mutex_lock(&dev_data->lock, K_FOREVER);

	if (write) {
		sun8i_wr(cfg->base, SUN8I_EMAC_MII_DATA, *data);
	}

	cmd = SUN8I_EMAC_MDC_DIV_128;
	cmd |= ((uint32_t)(prtad & 0x1fU) << 12);
	cmd |= ((uint32_t)(regad & 0x1fU) << 4);
	if (write) {
		cmd |= SUN8I_EMAC_MII_WR;
	}
	cmd |= SUN8I_EMAC_MII_BUSY;
	sun8i_wr(cfg->base, SUN8I_EMAC_MII_CMD, cmd);

	ret = -ETIMEDOUT;
	for (i = 0; i < (SUN8I_MDIO_TIMEOUT_US / SUN8I_MDIO_POLL_US); i++) {
		cmd = sun8i_rd(cfg->base, SUN8I_EMAC_MII_CMD);
		if ((cmd & SUN8I_EMAC_MII_BUSY) == 0U) {
			ret = 0;
			break;
		}

		k_usleep(SUN8I_MDIO_POLL_US);
	}

	if (ret != 0) {
		LOG_ERR("MDIO timeout phy %u reg %u", prtad, regad);
	} else if (!write) {
		*data = (uint16_t)sun8i_rd(cfg->base, SUN8I_EMAC_MII_DATA);
	}

	k_mutex_unlock(&dev_data->lock);
	return ret;
}

static int mdio_sun8i_read(const struct device *dev, uint8_t prtad, uint8_t regad,
			   uint16_t *data)
{
	return mdio_sun8i_transfer(dev, prtad, regad, data, false);
}

static int mdio_sun8i_write(const struct device *dev, uint8_t prtad, uint8_t regad,
			    uint16_t data)
{
	return mdio_sun8i_transfer(dev, prtad, regad, &data, true);
}

static DEVICE_API(mdio, mdio_sun8i_api) = {
	.read = mdio_sun8i_read,
	.write = mdio_sun8i_write,
};

#define SUN8I_MDIO_DEVICE(inst)                                                                    \
	static struct mdio_sun8i_data mdio_sun8i_data_##inst;                                      \
	static const struct mdio_sun8i_config mdio_sun8i_cfg_##inst = {                            \
		.base = DT_REG_ADDR(DT_INST_PARENT(inst)),                                         \
		.mac = DEVICE_DT_GET(DT_INST_PARENT(inst)),                                        \
	};                                                                                         \
	DEVICE_DT_INST_DEFINE(inst, mdio_sun8i_init, NULL, &mdio_sun8i_data_##inst,                \
			      &mdio_sun8i_cfg_##inst, POST_KERNEL,                                 \
			      CONFIG_MDIO_SUN8I_EMAC_INIT_PRIORITY, &mdio_sun8i_api);

DT_INST_FOREACH_STATUS_OKAY(SUN8I_MDIO_DEVICE)
