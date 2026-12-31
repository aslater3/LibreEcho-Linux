// SPDX-License-Identifier: GPL-2.0-only
/* Built-in OCTAVE PRQ only. Probe never clocks the bus or touches MMIO. */
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include "silent-ring.h"
#include "prepare.h"

static DEFINE_MUTEX(owner_lock);
static struct platform_device *owner;
static void __iomem *base;
static struct clk *bus;
static struct oct_ring ring;
static bool used;

static unsigned int oct_read(void *ctx, unsigned int off)
{
	return readl(base + off);
}
static void oct_write(void *ctx, unsigned int off, unsigned int val)
{
	writel(val, base + off);
}

int octave_afe_prepare_only(void);
int octave_afe_prepare_only(void)
{
	const struct oct_mmio io = { NULL, oct_read, oct_write };
	struct oct_layout l;
	int rc;

	guard(mutex)(&owner_lock);
	if (!owner || used || __clk_is_enabled(bus) ||
	    clk_hw_is_prepared(__clk_get_hw(bus)) || clk_get_rate(bus) != 26000000)
		return -EBUSY;
	used = true;
	rc = oct_ring_alloc(&ring, &owner->dev);
	if (rc)
		return rc;
	/* Layout targets, not measured serial clocks. */
	rc = oct_ring_pin(&ring, &l, 12288000, 1536000, 48000);
	if (rc) {
		oct_ring_discard(&ring);
		return rc;
	}
	rc = clk_prepare_enable(bus);
	if (rc)
		return rc;
	if (!__clk_is_enabled(bus) || clk_get_rate(bus) != 26000000)
		rc = -EIO;
	else {
		dev_info(&owner->dev, "top=%08x dac=%08x hdmi=%08x tdm=%08x pbuf=%08x\n",
			 oct_read(NULL, 0), oct_read(NULL, 0x10), oct_read(NULL, OCT_HDMI_CON0),
			 oct_read(NULL, OCT_TDM_CON1), oct_read(NULL, OCT_PBUF));
		rc = oct_prepare_cycle(&io, &l);
	}
	clk_disable_unprepare(bus);
	if (__clk_is_enabled(bus) || clk_hw_is_prepared(__clk_get_hw(bus)))
		return -EUCLEAN;
	return rc;
}

static int prq_probe(struct platform_device *pdev)
{
	struct device *d = &pdev->dev;
	struct resource *r = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	int rc;

	if (!of_machine_is_compatible("amzn,octave-prq") || !r ||
	    r->start != 0x11140000 || resource_size(r) != 0x1000 ||
	    of_property_present(d->of_node, "assigned-clocks") ||
	    of_property_present(d->of_node, "pinctrl-0"))
		return -ENODEV;
	guard(mutex)(&owner_lock);
	if (owner || used)
		return -EBUSY;
	rc = dma_set_mask_and_coherent(d, DMA_BIT_MASK(32));
	if (rc)
		return rc;
	bus = devm_clk_get(d, "top_pdn_audio");
	if (IS_ERR(bus))
		return dev_err_probe(d, PTR_ERR(bus), "bus clock\n");
	if (strcmp(__clk_get_name(bus), "audio"))
		return -EINVAL;
	base = devm_ioremap_resource(d, r);
	if (IS_ERR(base))
		return PTR_ERR(base);
	owner = pdev;
	dev_info(d, "PRQ AFE reserved; prepare only, DMA off\n");
	return 0;
}
static void prq_remove(struct platform_device *pdev)
{
	guard(mutex)(&owner_lock);
	owner = NULL;
}
static const struct of_device_id prq_match[] = {
	{ .compatible = "libreecho,octave-prq-afe-prepare" }, {}
};
static struct platform_driver prq_driver = {
	.probe = prq_probe, .remove = prq_remove,
	.driver = { .name = "octave-prq-afe", .of_match_table = prq_match,
		    .suppress_bind_attrs = true },
};
builtin_platform_driver(prq_driver);
