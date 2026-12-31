// SPDX-License-Identifier: GPL-2.0-only
/* Host-only: fake pad file and count attempts to open the bus. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
static char sample[512];
static unsigned opens, snapshots, change_at, transfers, closes;
static int emulate;
static int fake_open(const char *path, int flags, ...)
{
    assert(!strcmp(path, "/dev/i2c-0") && flags == O_RDONLY);
    ++opens;
    return emulate ? 42 : -1;
}
static int fake_close(int fd) { assert(fd==42); ++closes; return 0; }
static int fake_ioctl(int fd, unsigned long req, ...)
{
    assert(fd==42);
    if (req==I2C_SLAVE) return 0;
    assert(req==I2C_RDWR);
    va_list args;
    va_start(args,req);
    struct i2c_rdwr_ioctl_data *data=va_arg(args,struct i2c_rdwr_ioctl_data *);
    va_end(args);
    assert(data->nmsgs==2 && data->msgs[1].len==1);
    *data->msgs[1].buf=0;
    ++transfers;
    return 2;
}
static FILE *fake_fopen(const char *path, const char *mode)
{
    assert(!strcmp(path, "/sys/bus/platform/devices/1000b000.pinctrl/octave_pads"));
    assert(!strcmp(mode, "re"));
    if (++snapshots == change_at) return NULL;
    return fmemopen(sample, strlen(sample), "r");
}
#define close fake_close
#define ioctl fake_ioctl
#define open fake_open
#define fopen fake_fopen
#define main unused_main
#include "adc_idle.c"
#undef main
#undef fopen
#undef open
#undef ioctl
#undef close

static void held(void)
{
    opens=0;
    assert(inspect(0x4c)!=0 && inspect(0x4d)!=0 && !opens);
}
int main(int argc, char **argv)
{
    if (argc==2) {
        FILE *f=fopen(argv[1],"rb");
        assert(f && fread(sample,1,sizeof(sample),f)>0 && feof(f));
        fclose(f);
        held();
        puts("PASS snapshot replay: both ADC bus opens blocked");
        return 0;
    }
    const unsigned pins[]={1,2,13,14,15,34,87};
    for (unsigned bits=0;bits<512;bits++) {
        size_t n=0;
        for (unsigned j=0;j<7;j++) {
            unsigned pin=pins[j];
            unsigned v=bits>>(pin==2 ? 0 : pin==15 ? 3 : 6);
            n+=snprintf(sample+n,sizeof(sample)-n,"pin=%u mux=0 output=%u latch=%u input=%u\n",
                        pin,v>>2&1,v>>1&1,v&1);
        }
        if ((bits&63)==63 && (bits>>6)==1) {
            opens=0;
            assert(inspect(0x4c)!=0 && opens==1);
            change_at=snapshots+1;
            assert(inspect(0x4d)!=0 && opens==1);
            emulate=1;
            for(unsigned j=0;j<=8;j++) {
                snapshots=transfers=closes=0;
                change_at=j+2;
                assert(inspect(0x4c)==(j<8));
                assert(transfers==j && closes==1);
            }
            emulate=0;
            change_at=0;
            strcat(sample,"extra\n"); held();
            sample[n-1]=0; held();
            sample[n-1]='\n';sample[n]=0;
            strstr(sample,"pin=87 mux=0")[11]='1'; held();
        } else held();
    }
    puts("PASS 512 pin combinations, read failure, trailing data, truncation and wrong mux");
}
