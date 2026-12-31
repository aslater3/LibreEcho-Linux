// SPDX-License-Identifier: GPL-2.0-only
#include <linux/of.h>
/* OCTAVE PRQ: powered-down CS42526 control plane only. DS585F3 6.2,6.3,6.12,6.13. */
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <sound/core.h>
#include <sound/control.h>
struct oct { struct i2c_client *c; struct gpio_desc *reset, *mute, *enable, *fault, *otw; struct mutex lock; };
static void hold_reset(void *p) { gpiod_set_value_cansleep(p, 1); }
static int safe(struct oct *o)
{
 int p = i2c_smbus_read_byte_data(o->c, 2);
 if (gpiod_get_value_cansleep(o->mute) != 1 ||
     gpiod_get_value_cansleep(o->enable) != 0 ||
     p < 0 || !(p & 1) || i2c_smbus_read_byte_data(o->c, 0x0e) != 0x3f)
  return -EIO;
 return 0;
}
static int level(struct oct *o)
{
 int i, v;
 if (safe(o)) return -EIO;
 v = i2c_smbus_read_byte_data(o->c, 15);
 if (v < 154 || v > 254) return -EIO;
 for (i=16; i<=20; i++)
  if (i2c_smbus_read_byte_data(o->c, i) != v) return -EIO;
 return 254-v;
}
static int set_level(struct oct *o, long v)
{
 int i;
 if (v < 0 || v > 100) return -EINVAL;
 if (safe(o)) goto fault;
 for (i=15;i<=20;i++)
  if (i2c_smbus_write_byte_data(o->c,i,254-v)) goto fault;
 if (level(o) == v) return 0;
fault:
 hold_reset(o->reset);
 return -EIO;
}
static int info(struct snd_kcontrol *k, struct snd_ctl_elem_info *i)
{
 i->type=SNDRV_CTL_ELEM_TYPE_INTEGER; i->count=1;
 i->value.integer.min=0; i->value.integer.max=100; return 0;
}
static int get(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 struct oct *o=snd_kcontrol_chip(k);
 int n;
 mutex_lock(&o->lock); n=level(o);
 if (n < 0) hold_reset(o->reset);
 mutex_unlock(&o->lock);
 if(n<0) return n;
 v->value.integer.value[0]=n; return 0;
}
static int put(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 struct oct *o=snd_kcontrol_chip(k);
 int ret;
 mutex_lock(&o->lock); ret=set_level(o,v->value.integer.value[0]); mutex_unlock(&o->lock);
 return ret ? ret : 1;
}
static const struct snd_kcontrol_new volume={.iface=SNDRV_CTL_ELEM_IFACE_MIXER,
 .name="OCTAVE Muted DAC Volume",.info=info,.get=get,.put=put};
/* Passive, active-low inputs. Off-state levels do not prove protection. */
static ssize_t octave_guard_show(struct device *dev, struct device_attribute *attr, char *buf)
{
 struct oct *o = dev_get_drvdata(dev);
 int fault, otw, n;
 mutex_lock(&o->lock);
 n = level(o);
 if (n < 0) hold_reset(o->reset);
 fault = gpiod_get_value_cansleep(o->fault);
 otw = gpiod_get_value_cansleep(o->otw);
 mutex_unlock(&o->lock);
 if (n < 0 || fault < 0 || otw < 0) return -EIO;
 return sysfs_emit(buf, "amp_enabled=0 mute=1 pdn=1 dac_mute=63 level=%d fault_asserted=%d otw_asserted=%d playback=0\n", n, fault, otw);
}
static DEVICE_ATTR_RO(octave_guard);
static struct attribute *octave_attrs[] = { &dev_attr_octave_guard.attr, NULL };
static const struct attribute_group octave_group = { .attrs = octave_attrs };
static int probe(struct i2c_client *c)
{
 struct device *d=&c->dev;
 struct gpio_desc *pin, *mute, *enable;
 struct snd_card *card;
 struct oct *o;
 int id,ret;
 if (!of_machine_is_compatible("amzn,octave-prq") || c->addr!=0x4c) return -ENODEV;
 pin=devm_gpiod_get(d,"amp-mute",GPIOD_OUT_HIGH);
 if(IS_ERR(pin)) return dev_err_probe(d,PTR_ERR(pin),"mute\n");
 if (gpiod_get_value_cansleep(pin) != 1) return dev_err_probe(d,-EIO,"mute readback\n");
 mute=pin;
 pin=devm_gpiod_get(d,"amp-enable",GPIOD_OUT_LOW);
 if(IS_ERR(pin)) return dev_err_probe(d,PTR_ERR(pin),"amp off\n");
 if (gpiod_get_value_cansleep(pin) != 0) return dev_err_probe(d,-EIO,"amp off readback\n");
 enable=pin;
 pin=devm_gpiod_get(d,"reset",GPIOD_OUT_HIGH);
 if(IS_ERR(pin)) return dev_err_probe(d,PTR_ERR(pin),"reset\n");
 ret=devm_add_action_or_reset(d,hold_reset,pin); if(ret) return ret;
 ret=snd_devm_card_new(d,0,"OCTAVE",THIS_MODULE,sizeof(*o),&card); if(ret) return ret;
 o=card->private_data; o->c=c; o->reset=pin; mutex_init(&o->lock);
 o->mute=mute; o->enable=enable;
 o->fault=devm_gpiod_get(d,"woofer-fault",GPIOD_IN);
 if (IS_ERR(o->fault)) return dev_err_probe(d,PTR_ERR(o->fault),"woofer fault input\n");
 o->otw=devm_gpiod_get(d,"woofer-otw",GPIOD_IN);
 if (IS_ERR(o->otw)) return dev_err_probe(d,PTR_ERR(o->otw),"woofer temperature warning input\n");
 i2c_set_clientdata(c,o);
 msleep(10); gpiod_set_value_cansleep(pin,0); msleep(20);
 id=i2c_smbus_read_byte_data(c,1);
 if(id<0 || (id>>4)!=15 || id==255) return dev_err_probe(d,id<0?id:-ENODEV,"CS42526 ID %d\n",id);
 if(i2c_smbus_read_byte_data(c,2)!=0x81 || i2c_smbus_write_byte_data(c,14,63) || set_level(o,0))
  return dev_err_probe(d,-EIO,"CS42526 reset/mute/readback\n");
 strscpy(card->driver,"OctaveCS42526"); strscpy(card->shortname,"OCTAVE CS42526");
 strscpy(card->longname,"OCTAVE CS42526 muted control only");
 ret=snd_ctl_add(card,snd_ctl_new1(&volume,o)); if(ret) return ret;
 ret=devm_device_add_group(d, &octave_group); if (ret) return ret;
 ret=snd_card_register(card);
 if(!ret) dev_info(d,"CS42526 ID=%02x, PDN=1, mute=3f, six DACs verified; no playback\n",id);
 return ret;
}
static const struct of_device_id ids[]={ {.compatible="amzn,octave-cs42526-diag"},{} };
static struct i2c_driver drv={.driver={.name="octave-cs42526",.of_match_table=ids},.probe=probe};
module_i2c_driver(drv);
MODULE_LICENSE("GPL");