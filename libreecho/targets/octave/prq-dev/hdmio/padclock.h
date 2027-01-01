/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_PAD_CLOCK_H
#define OCT_PAD_CLOCK_H
/* GPIO DIN bits for 67,69,70,71,72,73. No payload or adjacent pins retained. */
#define OCT_DIN_MASK 0x3e8U
#define OCT_LR 0x100U
struct oct_pad_stats {
	unsigned long long start, last, finish, first_edge, last_edge;
	unsigned int reads, changes, edges, previous, max_gap_ns, ies;
};

/* Bracket each read. Reject any interval that could hide a half-cycle.
 * Return 1 for enough edges, not a DAC lock or activation verdict. */
static inline int oct_pad_feed(struct oct_pad_stats *s, unsigned int din,
			       unsigned long long before, unsigned long long after)
{
	unsigned long long gap, span, ideal;
	unsigned int changed;

	if (after < before || before < s->finish || before < s->last || after - s->start >= 2000000 ||
	    s->reads >= 32768)
		return -ETIMEDOUT;
	gap = after - s->last;
	if (gap > 4000)
		return -EAGAIN;
	if (gap > s->max_gap_ns)
		s->max_gap_ns = gap;
	s->last = before;
	s->finish = after;
	din &= OCT_DIN_MASK;
	changed = s->reads ? din ^ s->previous : 0;
	s->previous = din;
	s->reads++;
	s->changes |= changed;
	if (!(changed & OCT_LR))
		return 0;
	if (!s->edges)
		s->first_edge = before;
	s->last_edge = before;
	s->edges++;
	span = before - s->first_edge;
	ideal = (s->edges - 1) * 1000000000ULL / 96000;
	if (span > ideal + 5000 || ideal > span + 5000)
		return -ERANGE;
	return s->edges == 97;
}
#ifdef __KERNEL__
struct device;
int octave_sample_pads(struct device *dev, struct oct_pad_stats *stats);
#endif
#endif
