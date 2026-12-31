/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCTAVE_SEQUENCE_H
#define OCTAVE_SEQUENCE_H
/* Callback returns zero on success except DONE and REV which return data. */
enum oct_action { HOLD, SELECT_LOW, RELEASE, SELECT_HIGH, DONE, SELECT_SPI,
                  DOWNLOAD, WAIT_ONE, SETTLE, REV, PRE_CLOCKS, POST_CLOCKS };
static int oct_identify(void *ctx, int (*step)(void *, enum oct_action))
{
	int i, ret, cleanup;
#define DO(x) do { ret = step(ctx, x); if (ret < 0) goto stop; } while (0)
	DO(HOLD);
	DO(SELECT_HIGH);
	DO(PRE_CLOCKS); /* establish mode-3 idle high while reset is asserted */
	DO(SELECT_LOW);
	DO(SETTLE);
	DO(DONE);
	if (ret) { ret = -EIO; goto stop; }
	DO(RELEASE);
	DO(SETTLE);
	DO(SELECT_HIGH);
	DO(DONE);
	if (ret) { ret = -EIO; goto stop; }
	DO(PRE_CLOCKS);
	DO(SELECT_LOW); /* pin 48 stays GPIO-low across all DMA bursts */
	DO(DOWNLOAD);
	DO(SELECT_HIGH);
	for (i = 0; i < 5; i++) {
		DO(DONE);
		if (ret)
			break;
		DO(WAIT_ONE);
	}
	if (i == 5) { ret = -ETIMEDOUT; goto stop; }
	DO(POST_CLOCKS);
	DO(SELECT_SPI);
	DO(SETTLE);
	DO(DONE);
	if (!ret) { ret = -EIO; goto stop; }
	DO(REV);
	if (ret != 209)
		ret = -ENODEV;
stop:
	cleanup = step(ctx, HOLD);
	if (cleanup < 0)
		return cleanup;
	cleanup = step(ctx, SELECT_SPI);
	return cleanup < 0 ? cleanup : ret;
#undef DO
}
#endif
