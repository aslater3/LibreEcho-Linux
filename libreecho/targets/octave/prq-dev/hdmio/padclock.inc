/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/ktime.h>
#include "padclock.h"

/* Called synchronously in process context with a bound pinctrl device,
 * stable pinmux and external shutdown timer. No remux or input enable. */
static int oct_pad_config(struct mtk_pinctrl *p, unsigned int *ies)
{
	static const unsigned int pins[] = {67, 69, 70, 71, 72, 73};
	static const unsigned int bits[] = {6, 1, 6, 5, 4, 3};
	unsigned int i, pin, addr, word, a, b;

	if (regmap_read(p->regmap1, 0x910, &a) || regmap_read(p->regmap1, 0x930, &b))
		return -EIO;
	*ies = 0;
	for (i = 0; i < ARRAY_SIZE(pins); i++) {
		pin = pins[i];
		addr = 0x300 + ((pin / 5) << 4);
		if (regmap_read(p->regmap1, addr, &word))
			return -EIO;
		if (((word >> (GPIO_MODE_BITS * (pin % 5))) & 7) != (i ? 2 : 3))
			return -EBUSY;
		if ((i ? b : a) & BIT(bits[i]))
			*ies |= BIT(pin & 15);
	}
	return 0;
}

int octave_sample_pads(struct device *dev, struct oct_pad_stats *s, bool quiet)
{
	struct mtk_pinctrl *p;
	unsigned long long before;
	unsigned int word, final_ies;
	int rc;

	if (!dev || !s || !of_device_is_compatible(dev->of_node, "mediatek,mt8167-pinctrl"))
		return -ENODEV;
	p = dev_get_drvdata(dev);
	if (!p || !p->devdata || p->devdata->npins != 125 || !p->regmap1 ||
	    mtk_get_port(p, 72) + p->devdata->din_offset != 0x240)
		return -ENODEV;
	*s = (struct oct_pad_stats){ .quiet = quiet };
	rc = oct_pad_config(p, &s->ies);
	if (rc || !(s->ies & OCT_LR))
		return rc ? rc : -ENODATA;
	s->start = s->last = ktime_get_ns();
	do {
		before = ktime_get_ns();
		if (regmap_read(p->regmap1, 0x240, &word)) {
			rc = -EIO;
			break;
		}
		rc = oct_pad_feed(s, word & s->ies, before, ktime_get_ns());
	} while (!rc);
	s->previous = 0;
	if (oct_pad_config(p, &final_ies) || final_ies != s->ies)
		return -EIO;
	return rc == 1 ? 0 : rc;
}