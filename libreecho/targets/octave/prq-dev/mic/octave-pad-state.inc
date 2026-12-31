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
/* Separate ABI for PRQ. GPIO1 and UART RX34 share IES bit 2. */
static ssize_t octave_radio_bias_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	struct mtk_pinctrl *p = dev_get_drvdata(dev);
	unsigned int en, sel, rxen, rxsel, ies;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	if (!p || !p->devdata || p->devdata->npins != 125 ||
	    p->devdata->pullen_offset != 0x500 || p->devdata->pullsel_offset != 0x600)
		return -ENODEV;
	/* MT8167 ordinary pulls, port 0 and port 2; never read SET/CLR aliases. */
	if (regmap_read(p->regmap1, 0x500, &en) ||
	    regmap_read(p->regmap1, 0x600, &sel) ||
	    regmap_read(p->regmap1, 0x520, &rxen) ||
	    regmap_read(p->regmap1, 0x620, &rxsel) ||
	    regmap_read(p->regmap1, 0x900, &ies))
		return -EIO;
	return sysfs_emit(buf,
		"pin=1 pull_en=%u pull_sel=%u ies=%u\n"
		"pin=13 pull_en=%u pull_sel=%u ies=%u\n"
		"pin=34 pull_en=%u pull_sel=%u ies=%u\n",
		!!(en & BIT(1)), !!(sel & BIT(1)), !!(ies & BIT(2)),
		!!(en & BIT(13)), !!(sel & BIT(13)), !!(ies & BIT(12)),
		!!(rxen & BIT(2)), !!(rxsel & BIT(2)), !!(ies & BIT(2)));
}
static DEVICE_ATTR(octave_radio_bias, 0400, octave_radio_bias_show, NULL);
static struct attribute *octave_attrs[] = {
	&dev_attr_octave_pads.attr, &dev_attr_octave_radio_bias.attr, NULL
};
static const struct attribute_group octave_pad_group = { .attrs = octave_attrs };
