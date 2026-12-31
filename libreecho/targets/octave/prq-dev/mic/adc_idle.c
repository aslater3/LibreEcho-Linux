// SPDX-License-Identifier: GPL-2.0-only
/* OCTAVE PRQ: no register data writes, GPIO requests or sample reads. */
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/utsname.h>
#include <unistd.h>

static int matches(const char *path, const char *expected)
{
	char buf[256];
	int fd = open(path, O_RDONLY);
	if (fd < 0) return 0;
	ssize_t n = read(fd, buf, sizeof(buf));
	close(fd);
	return n == (ssize_t)strlen(expected) && !memcmp(buf, expected, n);
}

/* A snapshot can veto a read, never authorize power or capture. Require
 * the complete fixed PRQ ABI; a changed format needs another review. */
static int pads_ready(void)
{
	static const unsigned pins[] = {1, 2, 13, 14, 15, 34, 87};
	char buf[512], row[80];
	FILE *f = fopen("/sys/bus/platform/devices/1000b000.pinctrl/octave_pads", "re");
	if (!f) return 0;
	size_t n = fread(buf, 1, sizeof(buf), f);
	int complete = feof(f) && !ferror(f);
	if (fclose(f) || !complete || !n || n == sizeof(buf)) return 0;
	buf[n] = 0;
	size_t pos = 0;
	for (unsigned i = 0; i < sizeof(pins)/sizeof(*pins); ++i) {
		unsigned pin, mux, out, latch, in;
		if (sscanf(buf + pos, "pin=%2u mux=%1u output=%1u latch=%1u input=%1u",
			   &pin, &mux, &out, &latch, &in) != 5 || pin != pins[i] ||
		    mux > 7 || out > 1 || latch > 1 || in > 1) return 0;
		int len = snprintf(row, sizeof(row), "pin=%u mux=%u output=%u latch=%u input=%u\n",
				   pin, mux, out, latch, in);
		if (len <= 0 || (size_t)len > n-pos || (size_t)len >= sizeof(row) ||
		    memcmp(buf+pos, row, len)) return 0;
		pos += len;
		if ((pin == 2 || pin == 15) && (mux || !out || !latch || !in)) return 0;
		if (pin == 87 && (mux || out || latch || !in)) return 0;
	}
	return pos == n;
}

static int inspect(unsigned addr)
{
	static const unsigned char regs[] = {0, 2, 0x15, 0x73, 0x74, 0x75, 0x76, 0x77};
	if (!pads_ready()) return 1;
	int fd = open("/dev/i2c-0", O_RDONLY);
	if (fd < 0) return 1;
	int rc = 1;
	printf("i2c0:%02x", addr);
	if (ioctl(fd, I2C_SLAVE, addr)) { perror("address unavailable"); goto out; }
	for (size_t i = 0; i < sizeof(regs); ++i) {
		unsigned char reg = regs[i], val = 0;
		struct i2c_msg msgs[] = {{addr, 0, 1, &reg}, {addr, I2C_M_RD, 1, &val}};
		struct i2c_rdwr_ioctl_data data = {msgs, 2};
		if (!pads_ready()) goto out;
		int n = ioctl(fd, I2C_RDWR, &data);
		if (n != 2) {
			if (n < 0) perror("register read");
			printf(" incomplete@%02x", reg);
			goto out;
		}
		printf(" %02x=%02x", reg, val);
		if (!i && val) goto out; /* Never change the selected page. */
	}
	rc = 0;
out:
	puts("");
	close(fd);
	return rc;
}

int main(int argc, char **argv)
{
	struct utsname u;
	char path[4096];
	const char board[] = "amzn,octave-prq\0amzn,octave\0mediatek,mt8167";
	char dt[128];
	int fd = open("/proc/device-tree/compatible", O_RDONLY);
	if (fd < 0 || read(fd, dt, sizeof(dt)) != sizeof(board) || memcmp(dt, board, sizeof(board))) return 2;
	close(fd);
	if (argc != 2 || strcmp(argv[1], "--idle") || uname(&u) ||
	    strcmp(u.release, "6.18.65-octave-usb-v14-id") ||
	    !realpath("/sys/bus/i2c/devices/i2c-0", path) ||
	    strcmp(path, "/sys/devices/platform/soc/11009000.i2c/i2c-0") ||
	    !matches("/sys/bus/i2c/devices/1-004c/octave_guard",
		"amp_enabled=0 mute=1 pdn=1 dac_mute=63 level=0 fault_asserted=0 otw_asserted=0 playback=0\n")) return 2;
	fd = open("/dev/gpiochip0", O_RDONLY);
	if (fd < 0) return 3;
	const unsigned pins[] = {2, 14, 15, 87};
	for (unsigned i = 0; i < sizeof(pins)/sizeof(*pins); ++i) {
		struct gpio_v2_line_info line = {.offset = pins[i]};
		if (ioctl(fd, GPIO_V2_GET_LINEINFO_IOCTL, &line)) return 3;
		printf("GPIO%u used=%d consumer=%.32s direction=%s\n", pins[i],
		       !!(line.flags & GPIO_V2_LINE_FLAG_USED), line.consumer,
		       line.flags & GPIO_V2_LINE_FLAG_OUTPUT ? "out" : "in");
	}
	close(fd);
	if (!pads_ready()) {
		fputs("HOLD: ADC supply/privacy pad state unsafe or unknown; no bus access\n", stderr);
		return 4;
	}
	int rc = inspect(0x4c);
	return rc ? rc : inspect(0x4d);
}
