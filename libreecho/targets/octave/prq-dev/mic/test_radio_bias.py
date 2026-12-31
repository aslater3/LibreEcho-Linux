# SPDX-License-Identifier: GPL-2.0-only
"""Compile the actual read-only sysfs callback with fake MT8167 registers."""
from pathlib import Path
import subprocess
import tempfile

src = Path(__file__).with_name('octave-pad-state.inc').read_text()
start = src.index('static ssize_t octave_radio_bias_show')
end = src.index('static DEVICE_ATTR(octave_radio_bias', start)
assert 'DEVICE_ATTR(octave_radio_bias, 0400, octave_radio_bias_show, NULL)' in src
with tempfile.TemporaryDirectory() as tmp:
    code = Path(tmp) / 'test.c'
    code.write_text(r"""
#include <stdio.h>
#include <errno.h>
#include <assert.h>
#include <string.h>
#include <sys/types.h>
struct device { int unused; }; struct device_attribute { int unused; };
struct data { int npins, pullen_offset, pullsel_offset; } d={125,0x500,0x600};
struct mtk_pinctrl {struct data *devdata; int regmap1;} ctrl={&d,1};
static int allow, reads, fail;
#define capable(x) allow
#define dev_get_drvdata(x) (&ctrl)
#define BIT(n) (1U<<(n))
#define sysfs_emit sprintf
static int regmap_read(int map, int offset, unsigned *out) {
    assert(map==1);
    switch(offset) {
    case 0x500:*out=2;break;
    case 0x600:*out=8192;break;
    case 0x520:case 0x620:case 0x900:*out=4;break;
    default:assert(0);
    }
    return ++reads==fail;
}
""" + src[start:end] + r"""
int main(void) {
    char b[256]={0};
    assert(octave_radio_bias_show(NULL,NULL,b)==-EPERM && !reads);
    allow=1;d.npins=124;
    assert(octave_radio_bias_show(NULL,NULL,b)==-ENODEV && !reads);
    d.npins=125;
    for(fail=1;fail<=5;fail++) {
        reads=0;
        assert(octave_radio_bias_show(NULL,NULL,b)==-EIO && !b[0] && reads==fail);
    }
    reads=0;fail=0;
    assert(octave_radio_bias_show(NULL,NULL,b)>0 && reads==5);
    assert(!strcmp(b,"pin=1 pull_en=1 pull_sel=0 ies=1\npin=13 pull_en=0 pull_sel=1 ies=0\npin=34 pull_en=1 pull_sel=1 ies=1\n"));
    puts("PASS bias snapshot: privilege, geometry, ports, shared IES and five read failures");
}
""")
    subprocess.run(['cc','-Wall','-Werror','-UNDEBUG',code,'-o',code.with_suffix('')],check=True)
    subprocess.run([code.with_suffix('')],check=True)
