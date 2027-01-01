/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_PAD_CLOCK_H
#define OCT_PAD_CLOCK_H
/* GPIO DIN bits for 67,69,70,71,72,73. No payload or adjacent pins retained. */
#define OCT_DIN_MASK 0x3e8U
#define OCT_LR 0x100U
struct oct_pad_stats {
	unsigned long long start, last, finish, first_edge, last_edge;
	unsigned int reads, changes, edges, previous, max_gap_ns, ies;
	unsigned int quiet, gaps, window_reads, longest_ns, transitions[3];
	unsigned long long window_start, rejected_ns;
};

/* Bracket each read. Reject any interval that could hide a half-cycle.
 * Return 1 for enough edges, not a DAC lock or activation verdict. */
static inline int oct_pad_feed(struct oct_pad_stats *s, unsigned int din,
			       unsigned long long before, unsigned long long after)
{
	unsigned long long gap, span, ideal;
	unsigned int changed;

	if (after < before || before < s->finish || before < s->last ||
	    before < s->start || s->reads >= 32768)
		return -ETIMEDOUT;
	gap = after - s->last;
	din &= OCT_DIN_MASK;
	/* Quiet check is sticky, even across a rejected interval. Never
	 * discard an observed transition just because the worker stalled. */
	if (s->quiet && s->reads && ((s->previous ^ din) & OCT_LR))
		return -EBUSY;
	s->reads++;
	s->last = before;
	s->finish = after;
	if (gap > 4000) {
		if (gap > s->rejected_ns)
			s->rejected_ns = gap;
		s->gaps++;
		s->previous = din;
		s->window_reads = s->edges = s->changes = 0;
		s->first_edge = s->last_edge = 0;
		s->transitions[0] = s->transitions[1] = s->transitions[2] = 0;
	}
	/* Quiet success requires an uninterrupted millisecond in the fixed
	 * observation budget. No post-deadline sample counts as evidence. */
	if (after - s->start >= 2000000)
		return s->quiet && s->longest_ns >= 1000000 && gap <= 4000 ? 1 : -ETIMEDOUT;
	if (gap > 4000)
		return 0;
	if (gap > s->max_gap_ns)
		s->max_gap_ns = gap;
	if (!s->window_reads)
		s->window_start = after;
	else if (before - s->window_start > s->longest_ns)
		s->longest_ns = before - s->window_start;
	changed = s->window_reads ? din ^ s->previous : 0;
	s->previous = din;
	s->window_reads++;
	s->changes |= changed;
	/* DO1..3 are 71, 70, 69. Counts are sampled changes, not bit rates. */
	s->transitions[0] += (changed >> 7) & 1;
	s->transitions[1] += (changed >> 6) & 1;
	s->transitions[2] += (changed >> 5) & 1;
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
int octave_sample_pads(struct device *dev, struct oct_pad_stats *stats, bool quiet);
#endif
#endif