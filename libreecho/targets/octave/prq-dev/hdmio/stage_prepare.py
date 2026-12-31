# SPDX-License-Identifier: GPL-2.0-only
"""Only for a disposable copy of the OCTAVE wifi1-ring kernel tree."""
from pathlib import Path
import hashlib, shutil, subprocess as sp, sys
here=Path(__file__).resolve().parent
work=Path(sys.argv[1]).resolve()
sound=work/'src/sound'
codec=sound/'drivers/octave-cs42526.c'
dt=work/'octave.dtb'
node='/soc/audio-controller@11140000'
make=sound/'octavepcm/Makefile'
s=codec.read_text()
if hashlib.sha256(codec.read_bytes()).hexdigest()!='169d40f0601c6e439b0b1ce23c0f97e16b999b144bac9ea9671aac8e4cf911c0' or (work/'octave-usb-v14-id.img').exists():
    sys.exit('require clean disposable copy without packaged image')
if sp.check_output(['fdtget','-ts',dt,node,'status'],text=True).strip()!='disabled':
    sys.exit('unexpected active AFE')
for key in ['assigned-clocks','assigned-clock-parents','assigned-clock-rates']:
    sp.run(['fdtput','-d',dt,node,key],check=True)
for key,value in [('compatible','libreecho,octave-prq-afe-prepare'),('status','okay')]:
    sp.run(['fdtput','-ts',dt,node,key,value],check=True)
for item in ['prepare.h','prq-afe.c']:
    shutil.copyfile(here/item,make.parent/item)
make.write_text(make.read_text()+'\nobj-y += prq-afe.o\n')
# Keep the existing privileged one-shot and codec mutex. No clock test entry.
s=s.replace('#define OCT_CLOCK_OUTPUT_TEST\n#include "clock-trial.inc"', '''extern int octave_afe_prepare_only(void);
static bool oct_trial_used;
static ssize_t octave_afe_trial_store(struct device *dev, struct device_attribute *attr,
                                      const char *buf, size_t count)
{
 struct oct *o = dev_get_drvdata(dev);
 int rc = -EPERM;
 if (!capable(CAP_SYS_RAWIO) || !sysfs_streq(buf, "prepare-silent-ring"))
  return -EPERM;
 mutex_lock(&o->lock);
 if (!oct_trial_used && level(o) == 0 && !safe(o) &&
     !gpiod_get_value_cansleep(o->fault) && !gpiod_get_value_cansleep(o->otw)) {
  oct_trial_used = true;
  rc = octave_afe_prepare_only();
  if (level(o) != 0 || safe(o) || gpiod_get_value_cansleep(o->fault) ||
      gpiod_get_value_cansleep(o->otw)) {
   hold_reset(o->reset);
   rc = -EUCLEAN;
  }
  dev_info(dev, "prepare-silent-ring rc=%d playback=0\\n", rc);
 }
 mutex_unlock(&o->lock);
 if (rc) return rc;
 return count;
}
static DEVICE_ATTR_WO(octave_afe_trial);''').replace('&dev_attr_octave_clock_trial', '&dev_attr_octave_afe_trial')
if 'extern int octave_afe_prepare_only' not in s: sys.exit('unexpected codec')
codec.write_text(s)
