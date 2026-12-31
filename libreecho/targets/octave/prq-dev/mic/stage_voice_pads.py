# SPDX-License-Identifier: GPL-2.0-only
"""Modify only a disposable, already PRQ-patched pinctrl build tree."""
from pathlib import Path
import sys


def stage(src):
    path = src / 'drivers/pinctrl/mediatek/pinctrl-mtk-common.c'
    table = path.with_name('pinctrl-mtk-mt8167.h').read_text()
    text = path.read_text()
    if (src / '.git').exists() or 'MTK_FUNCTION(0, "GPI87")' not in table or not all(
            key in text for key in ('octave_radio_bias', 'amzn,octave-prq',
                                    'mediatek,mt8167-pinctrl', 'octave_pad_group')):
        raise ValueError('expected disposable PRQ snapshot tree')

    def insert(anchor, code):
        nonlocal text
        if text.count(anchor) != 1 or code in text:
            raise ValueError(anchor)
        text = text.replace(anchor, code + anchor)

    insert('static int mtk_pmx_gpio_set_direction(', r'''static bool octave_privacy_input(struct mtk_pinctrl *pctl, unsigned int offset)
{
	return offset == 87 && of_machine_is_compatible("amzn,octave-prq") &&
		of_device_is_compatible(pctl->dev->of_node, "mediatek,mt8167-pinctrl");
}

''')
    insert('\twhile (func && func->name) {\n\t\tif (!strncmp(func->name, GPIO_MODE_PREFIX,', r'''	/* Mode zero is input-only. Do not widen the generic prefix match. */
	if (octave_privacy_input(pctl, offset) && func && func->name &&
	    !func->muxval && !strcmp(func->name, "GPI87"))
		return 0;
''')
    insert('\treg_addr = mtk_get_port(pctl, offset) + pctl->devdata->dir_offset;',
           '\tif (!input && octave_privacy_input(pctl, offset))\n\t\treturn -EPERM;\n')
    insert('\treg_addr = mtk_get_port(pctl, offset) + pctl->devdata->dout_offset;', r'''	if (octave_privacy_input(pctl, offset))
		return -EPERM;
''')
    insert('static struct attribute *octave_attrs[] = {', r'''/* Inspect the six serial audio muxes without selecting pinctrl states. */
static ssize_t octave_audio_mux_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	static const unsigned int pins[] = {67, 69, 70, 71, 72, 73};
	struct mtk_pinctrl *p = dev_get_drvdata(dev);
	unsigned int i, word, addr, pin, shift;
	int len = 0;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	if (!p || !p->devdata || p->devdata->npins != 125 ||
	    !p->devdata->mode_per_reg || mtk_pmx_find_gpio_mode(p, 87) != 0)
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(pins); i++) {
		pin = pins[i];
		addr = p->devdata->pinmux_offset +
			((pin / p->devdata->mode_per_reg) << p->devdata->port_shf);
		shift = GPIO_MODE_BITS * (pin % p->devdata->mode_per_reg);
		if (regmap_read(mtk_get_regmap(p, pin), addr, &word))
			return -EIO;
		len += sysfs_emit_at(buf, len, "pin=%u mux=%u\n", pin, (word >> shift) & 7);
	}
	return len;
}
static DEVICE_ATTR(octave_audio_mux, 0400, octave_audio_mux_show, NULL);
''')
    insert('\t&dev_attr_octave_pads.attr,', '\t&dev_attr_octave_audio_mux.attr,\n')
    path.write_text(text)


if __name__ == '__main__':
    stage(Path(sys.argv[1]).resolve())
