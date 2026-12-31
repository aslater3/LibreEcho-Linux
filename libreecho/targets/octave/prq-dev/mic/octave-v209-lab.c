// SPDX-License-Identifier: GPL-2.0-only
/* PRQ lab only. A single volatile configuration and status read, never stream. */
#include <linux/capability.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/spi/spi.h>
#include <crypto/sha2.h>
#include "octave_v209.h"
#include "v209_sequence.h"

#define FW_PATH "octave/i2s_to_spi_v209.bin"
#define EXPECTED "11320873b268a3e4bf2d69ae244a57527474de1e1605ce0a36a8f6a42cd30f0b"
struct oct_lab {
	struct spi_device *spi;
	struct gpio_desc *rst, *done;
	struct pinctrl *pins;
	struct pinctrl_state *low, *high, *bus;
	atomic_t attempted;
	u8 *tx, *rx;
};

static int oct_step(void *ctx, enum oct_action action)
{
	struct oct_lab *lab = ctx;
	struct spi_transfer xf = { .tx_buf = lab->tx, .bits_per_word = 8,
				   .speed_hz = 12000000 };
	struct spi_message msg;
	int ret;

	switch (action) {
	case HOLD:
	case RELEASE:
		return gpiod_direction_output(lab->rst, action == HOLD);
	case SELECT_LOW: return pinctrl_select_state(lab->pins, lab->low);
	case SELECT_HIGH: return pinctrl_select_state(lab->pins, lab->high);
	case SELECT_SPI: return pinctrl_select_state(lab->pins, lab->bus);
	case DONE: return gpiod_get_value_cansleep(lab->done);
	case WAIT_ONE: usleep_range(1000, 1500); return 0;
	case SETTLE: usleep_range(2000, 2500); return 0;
	case PRE_CLOCKS:
	case POST_CLOCKS:
		/* CS is muxed to GPIO-high; use separate DMA-safe dummy bytes. */
		xf.tx_buf = lab->rx;
		xf.len = action == PRE_CLOCKS ? 1 : 8;
		break;
	case DOWNLOAD:
		xf.len = OCT_FW_TRANSFER;
		break;
	case REV:
		memset(lab->tx, 0, OCT_PACKET);
		memset(lab->rx, 0xa5, OCT_PACKET);
		xf.rx_buf = lab->rx;
		xf.len = OCT_PACKET;
		break;
	default: return -EINVAL;
	}
	spi_message_init_with_transfers(&msg, &xf, 1);
	ret = spi_sync(lab->spi, &msg);
	if (ret)
		return ret;
	if (msg.actual_length != xf.len)
		return -EIO;
	dev_info(&lab->spi->dev, "v209 action=%d completed=%u requested_hz=%u\n",
		 action, msg.actual_length, xf.speed_hz);
	return action == REV ? lab->rx[26] : 0;
}

static ssize_t identify_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct oct_lab *lab = dev_get_drvdata(dev);
	const struct firmware *fw;
	u8 actual[32], expected[32];
	int ret;

	if (!capable(CAP_SYS_RAWIO) || !sysfs_streq(buf, "identify-v209-12mhz"))
		return -EPERM;
	if (atomic_cmpxchg(&lab->attempted, 0, 1))
		return -EALREADY;
	ret = request_firmware_direct(&fw, FW_PATH, dev);
	if (ret)
		return ret;
	ret = -EINVAL;
	if (fw->size != OCT_FW_BYTES || hex2bin(expected, EXPECTED, sizeof(expected)))
		goto out;
	sha256(fw->data, fw->size, actual);
	if (memcmp(expected, actual, sizeof(actual))) {
		ret = -EBADMSG;
		goto out;
	}
	lab->tx = kzalloc(OCT_FW_TRANSFER, GFP_KERNEL);
	lab->rx = kzalloc(OCT_PACKET, GFP_KERNEL);
	ret = -ENOMEM;
	if (!lab->tx || !lab->rx)
		goto out;
	ret = oct_pad_fw(lab->tx, OCT_FW_TRANSFER, fw->data, fw->size);
	if (!ret) {
		ret = oct_identify(lab, oct_step);
		if (ret != 209)
			dev_err(dev, "v209 identification failed: %d\n", ret);
	}
out:
	kfree_sensitive(lab->rx);
	kfree_sensitive(lab->tx);
	lab->rx = lab->tx = NULL;
	release_firmware(fw);
	if (ret != 209)
		return ret < 0 ? ret : -EIO;
	dev_info(dev, "PRQ CDONE confirmed, revision 209; reset asserted, capture disabled\n");
	return count;
}
static DEVICE_ATTR_WO(identify);
static struct attribute *oct_attrs[] = { &dev_attr_identify.attr, NULL };
static const struct attribute_group oct_group = { .attrs = oct_attrs };

static int oct_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct oct_lab *lab;

	if (!of_machine_is_compatible("amzn,octave-prq") ||
	    spi_get_chipselect(spi, 0) || spi->mode != SPI_MODE_3 ||
	    spi->max_speed_hz != 100000000 || spi->bits_per_word != 8 ||
	    spi_max_transfer_size(spi) < OCT_FW_TRANSFER)
		return -EINVAL;
	lab = devm_kzalloc(dev, sizeof(*lab), GFP_KERNEL);
	if (!lab)
		return -ENOMEM;
	lab->spi = spi;
	lab->pins = devm_pinctrl_get(dev);
	if (IS_ERR(lab->pins))
		return PTR_ERR(lab->pins);
	lab->low = pinctrl_lookup_state(lab->pins, "select-low");
	lab->high = pinctrl_lookup_state(lab->pins, "select-high");
	lab->bus = pinctrl_lookup_state(lab->pins, "spi-bus");
	if (IS_ERR(lab->low) || IS_ERR(lab->high) || IS_ERR(lab->bus))
		return -EINVAL;
	lab->done = devm_gpiod_get(dev, "cdone", GPIOD_IN);
	if (IS_ERR(lab->done))
		return PTR_ERR(lab->done);
	lab->rst = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(lab->rst))
		return PTR_ERR(lab->rst);
	if (!gpiod_is_active_low(lab->rst) || gpiod_is_active_low(lab->done))
		return -EINVAL;
	spi_set_drvdata(spi, lab);
	dev_info(dev, "v209 lab: manual CS configuration, 12 MHz ceiling, passive\n");
	return devm_device_add_group(dev, &oct_group);
}
static const struct of_device_id oct_ids[] = {
	{ .compatible = "libreecho,octave-v209-lab" }, {}
};
static struct spi_driver oct_driver = {
	.driver = { .name = "octave-v209-lab", .of_match_table = oct_ids },
	.probe = oct_probe,
};
module_spi_driver(oct_driver);
MODULE_LICENSE("GPL");
