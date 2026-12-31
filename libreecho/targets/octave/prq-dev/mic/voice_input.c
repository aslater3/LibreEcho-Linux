// SPDX-License-Identifier: GPL-2.0-only
/* Manual PRQ input-only comparison, not an authorization for ADC power. */
#include <fcntl.h>
#include <linux/gpio.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/utsname.h>
#include <unistd.h>
#define PRQ_CTRL "/sys/bus/platform/devices/1000b000.pinctrl/"

static int snapshot(void)
{
    char b[512];
    int fd = open(PRQ_CTRL "octave_pads", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t n = read(fd, b, sizeof(b));
    close(fd);
    if (n <= 0 || (size_t)n >= sizeof(b) || memchr(b, 0, n)) return -1;
    b[n] = 0;
    if (!strstr(b, "\npin=2 mux=0 output=1 latch=0 input=0\n") ||
        !strstr(b, "\npin=15 mux=0 output=1 latch=1 input=1\n")) return -1;
    const char *last = strstr(b, "\npin=87 mux=0 output=0 latch=0 input=");
    if (!last || strlen(last) != sizeof("\npin=87 mux=0 output=0 latch=0 input=0\n")-1 ||
        b[n-1] != '\n' || (b[n-2] != '0' && b[n-2] != '1')) return -1;
    return b[n-2]-'0';
}

static int observe(int chip)
{
    struct gpiochip_info info = {0};
    struct gpio_v2_line_info line = {.offset = 87};
    struct gpio_v2_line_request req = {
        .offsets = {87}, .consumer = "octave-input-test", .num_lines = 1,
        .config.flags = GPIO_V2_LINE_FLAG_INPUT,
    };
    if (ioctl(chip, GPIO_GET_CHIPINFO_IOCTL, &info) || info.lines != 125 ||
        strcmp(info.label, "1000b000.pinctrl") ||
        ioctl(chip, GPIO_V2_GET_LINEINFO_IOCTL, &line) ||
        (line.flags & (GPIO_V2_LINE_FLAG_USED | GPIO_V2_LINE_FLAG_OUTPUT)) ||
        snapshot() < 0 || ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req)) return 1;
    int prev = -1, rc = 0;
    for (int i = 0; i < 1500; ++i) {
        struct gpio_v2_line_values v = {.mask = 1};
        int before = snapshot();
        if (before < 0 || ioctl(req.fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &v) ||
            v.bits != (unsigned)before || snapshot() != before) {
            rc = 1;
            break;
        }
        if (prev != before) {
            printf("sample=%d raw87=%d\n", i, before);
            fflush(stdout);
            prev = before;
        }
        if (usleep(40000)) { rc = 1; break; }
    }
    if (close(req.fd) || snapshot() < 0) return 1;
    return rc;
}

int main(int argc, char **argv)
{
    struct utsname u;
    if (argc != 2 || strcmp(argv[1], "--observe-prq-input") || uname(&u) ||
        strcmp(u.release, "6.18.65-octave-usb-v14-id") || access(PRQ_CTRL "octave_audio_mux", R_OK))
        return 2;
    int chip = open("/dev/gpiochip0", O_RDONLY | O_CLOEXEC);
    if (chip < 0) return 1;
    int rc = observe(chip);
    close(chip);
    return rc;
}
