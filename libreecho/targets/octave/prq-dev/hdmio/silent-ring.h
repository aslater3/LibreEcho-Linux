/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_SILENT_RING_H
#define OCT_SILENT_RING_H
#include <linux/dma-mapping.h>
#include "contract.h"

/* Caller serializes in process context and owns a zero-initialized ring.
 * Use the actual AFE device, never the I2C codec. No devres auto-free:
 * after handoff memory must outlive every possible outstanding bus read.
 */
struct oct_ring {
	struct device *dev;
	void *cpu;
	dma_addr_t addr;
	bool pinned;
};

static inline int oct_ring_discard(struct oct_ring *r)
{
	if (!r->cpu || r->pinned)
		return -EBUSY;
	dma_free_coherent(r->dev, OCT_BYTES, r->cpu, r->addr);
	put_device(r->dev);
	*r = (struct oct_ring){};
	return 0;
}

static inline int oct_ring_alloc(struct oct_ring *r, struct device *dev)
{
	if (r->cpu || r->pinned)
		return -EBUSY;
	if (!dev || !dev->dma_mask || *dev->dma_mask != DMA_BIT_MASK(32) ||
	    dev->coherent_dma_mask != DMA_BIT_MASK(32))
		return -EINVAL;
	r->cpu = dma_alloc_coherent(dev, OCT_BYTES, &r->addr, GFP_KERNEL);
	if (!r->cpu)
		return -ENOMEM;
	r->dev = get_device(dev);
	memset(r->cpu, 0, OCT_BYTES);
	if (!r->addr || oct_ring_valid(r->cpu, OCT_BYTES, r->addr)) {
		oct_ring_discard(r);
		return -ERANGE;
	}
	return 0;
}

/* Pin before exposing BASE/END. No unpin until a hardware drain fence
 * exists. The one-shot owner must survive until reset, including on error.
 * This only prepares memory; it cannot enable the engine. */
static inline int oct_ring_pin(struct oct_ring *r, struct oct_layout *layout,
			       unsigned long mclk, unsigned long bclk, unsigned long rate)
{
	int rc;

	if (!layout)
		return -EINVAL;
	*layout = (struct oct_layout){};
	if (!r->cpu || r->pinned)
		return -EBUSY;
	rc = oct_silent_layout(layout, r->cpu, OCT_BYTES, r->addr, mclk, bclk, rate);
	if (rc)
		return rc;
	dma_wmb();
	r->pinned = true;
	return 0;
}
#endif
