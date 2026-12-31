/* SPDX-License-Identifier: MIT
 * Offline PCM aggregate analyzer. No device/file opens, sample export or audio.
 * Caller must supply a consented, already decoded stream on stdin.
 */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/resource.h>

static unsigned number(const char *s, unsigned lo, unsigned hi)
{
 char *end; unsigned long n;
 errno = 0; n = strtoul(s, &end, 10);
 if (errno || !*s || *end || n < lo || n > hi) return 0;
 return (unsigned)n;
}
int main(int argc, char **argv)
{
 unsigned channels, frames, width, f, c;
 long double sum[16] = {0}, squares[16] = {0};
 uint64_t peak[16] = {0}, clips[16] = {0};
 unsigned char frame[64];
 struct rlimit core = {0, 0};
 if (setrlimit(RLIMIT_CORE, &core)) return 2;
 if (argc != 4 || !(channels = number(argv[1], 1, 16)) ||
     !(frames = number(argv[2], 1024, 480000)) ||
     (strcmp(argv[3], "s16le") && strcmp(argv[3], "s24le") &&
      strcmp(argv[3], "s32le"))) {
  fputs("usage: mic_stats CHANNELS FRAMES {s16le|s24le|s32le}\n", stderr);
  return 2;
 }
 width = !strcmp(argv[3], "s16le") ? 2 : !strcmp(argv[3], "s24le") ? 3 : 4;
 for (f = 0; f < frames; f++) {
  if (fread(frame, 1, channels * width, stdin) != channels * width) {
   memset(frame, 0, sizeof(frame));
   fputs("error: incomplete input; no report\n", stderr); return 1;
  }
  for (c = 0; c < channels; c++) {
   uint32_t u = 0; unsigned b;
   int64_t v; uint64_t magnitude;
   const uint64_t full = UINT64_C(1) << (width * 8 - 1);
   for (b = 0; b < width; b++) u |= (uint32_t)frame[c * width + b] << (8 * b);
   v = (int64_t)u;
   if ((uint64_t)u & full) v -= (int64_t)(full * 2);
   magnitude = v < 0 ? (uint64_t)-v : (uint64_t)v;
   sum[c] += v; squares[c] += (long double)v * v;
   if (magnitude > peak[c]) peak[c] = magnitude;
   if (v == -(int64_t)full || v == (int64_t)full - 1) clips[c]++;
  }
  memset(frame, 0, sizeof(frame));
 }
 /* Stop at the explicit frame bound: never wait for EOF from a producer. */
 printf("{\"schema\":1,\"source\":\"offline-stdin\",\"frames\":%u,\"channels\":[", frames);
 for (c = 0; c < channels; c++) {
  long double full = (long double)(UINT64_C(1) << (width * 8 - 1));
  printf("%s{\"lane\":%u,\"mean_fs\":%.8Lf,\"rms_fs\":%.8Lf,\"peak_fs\":%.8Lf,\"clips\":%llu}",
   c ? "," : "", c, sum[c] / frames / full,
   sqrtl(squares[c] / frames) / full, peak[c] / full,
   (unsigned long long)clips[c]);
 }
 puts("]}");
 return ferror(stdout) ? 1 : 0;
}
