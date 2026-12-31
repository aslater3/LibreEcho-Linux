// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdarg.h>
#include <sys/ioctl.h>
int mock_ioctl(int, unsigned long, ...);
#define main voice_main
#define ioctl mock_ioctl
#define open mock_open
#define read mock_read
#define close mock_close
#define usleep mock_sleep
#include "voice_input.c"
#undef main
#ifdef NDEBUG
#error enable assertions
#endif
static int requests, releases, samples, fault;
int mock_open(const char *path, int flags, ...)
{
    assert(!strcmp(path, PRQ_CTRL "octave_pads") && flags == (O_RDONLY|O_CLOEXEC));
    return 6;
}
int mock_close(int fd)
{
    assert(fd == 6 || fd == 9);
    releases += fd == 9;
    return 0;
}
ssize_t mock_read(int fd, void *buf, size_t n)
{
    assert(fd == 6);
    return snprintf(buf, n, "\npin=2 mux=0 output=1 latch=0 input=%d\n"
                    "pin=15 mux=0 output=1 latch=1 input=1\n"
                    "pin=87 mux=0 output=0 latch=0 input=%d\n",
                    fault == 1, samples >= 500);
}
int mock_sleep(useconds_t us)
{
    assert(us == 40000);
    samples++;
    return 0;
}
int mock_ioctl(int fd, unsigned long cmd, ...)
{
    va_list ap;
    va_start(ap, cmd);
    if (cmd == GPIO_GET_CHIPINFO_IOCTL) {
        struct gpiochip_info *i = va_arg(ap, struct gpiochip_info *);
        i->lines = 125;
        strcpy(i->label, fault == 2 ? "other" : "1000b000.pinctrl");
    } else if (cmd == GPIO_V2_GET_LINEINFO_IOCTL) {
        struct gpio_v2_line_info *l = va_arg(ap, struct gpio_v2_line_info *);
        assert(l->offset == 87);
        if (fault == 3) l->flags = GPIO_V2_LINE_FLAG_USED;
    } else if (cmd == GPIO_V2_GET_LINE_IOCTL) {
        struct gpio_v2_line_request *r = va_arg(ap, struct gpio_v2_line_request *);
        assert(fd == 5 && r->num_lines == 1 && r->offsets[0] == 87);
        assert(r->config.flags == GPIO_V2_LINE_FLAG_INPUT && !r->config.num_attrs);
        requests++;
        r->fd = 9;
    } else {
        struct gpio_v2_line_values *v = va_arg(ap, struct gpio_v2_line_values *);
        assert(fd == 9 && cmd == GPIO_V2_LINE_GET_VALUES_IOCTL && v->mask == 1);
        v->bits = samples >= 500 || fault == 4;
    }
    va_end(ap);
    return 0;
}
int main(void)
{
    for (fault = 0; fault <= 4; fault++) {
        requests = releases = samples = 0;
        assert(observe(5) == !!fault);
        assert(requests == (!fault || fault == 4) && requests == releases);
        assert(samples == (fault ? 0 : 1500));
    }
    puts("PASS mock only: pin 87 input, transition, vetoes, release");
}
