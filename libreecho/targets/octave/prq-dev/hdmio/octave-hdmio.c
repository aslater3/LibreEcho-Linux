// SPDX-License-Identifier: GPL-2.0-only
/* OCTAVE PRQ silent HDMIO diagnostic, quarantined offline revision.
 * Intentionally has NO register, GPIO, pinctrl, clock or DMA activation API.
 * A platform driver can select a default pinctrl state before probe; therefore
 * this revision refuses module initialization, before driver registration.
 */
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/module.h>
#include "contract.h"

static int __init octave_hdmio_init(void)
{
	pr_err("octave-hdmio: DISABLED: PRQ safety/clock/stop proof absent; no hardware touched\n");
	return oct_activation_gate();
}
static void __exit octave_hdmio_exit(void) { }
module_init(octave_hdmio_init);
module_exit(octave_hdmio_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("OCTAVE PRQ silent HDMIO diagnostic (activation blocked)");
