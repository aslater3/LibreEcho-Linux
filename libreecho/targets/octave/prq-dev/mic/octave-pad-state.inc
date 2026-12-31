// SPDX-License-Identifier: GPL-2.0-only
/* Lab-only MT8167 PRQ snapshot. No pin requests or pad configuration. */
static ssize_t octave_pads_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	static const unsigned int pins[] = {1, 2, 13, 14, 15, 34, 87};
	struct mtk_pinctrl *p = dev_get_drvdata(dev);
	const struct mtk_pinctrl_devdata *d = p->devdata;
	unsigned int i, mode, dir, out, in, port, mask, addr;
	int len = 0;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	for (i = 0; i < ARRAY_SIZE(pins); i++) {
		unsigned int pin = pins[i];

		port = mtk_get_port(p, pin);
		mask = BIT(pin & d->mode_mask);
		addr = d->pinmux_offset + ((pin / d->mode_per_reg) << d->port_shf);
		if (regmap_read(mtk_get_regmap(p, pin), addr, &mode) ||
		    regmap_read(p->regmap1, port + d->dir_offset, &dir) ||
		    regmap_read(p->regmap1, port + d->dout_offset, &out) ||
		    regmap_read(p->regmap1, port + d->din_offset, &in))
			return -EIO;
		mode >>= GPIO_MODE_BITS * (pin % d->mode_per_reg);
		len += sysfs_emit_at(buf, len, "pin=%u mux=%u output=%u latch=%u input=%u\n",
				     pin, mode & 7, !!(dir & mask), !!(out & mask), !!(in & mask));
	}
	return len;
}
static DEVICE_ATTR(octave_pads, 0400, octave_pads_show, NULL);
static struct attribute *octave_attrs[] = { &dev_attr_octave_pads.attr, NULL };
static const struct attribute_group octave_pad_group = { .attrs = octave_attrs };
