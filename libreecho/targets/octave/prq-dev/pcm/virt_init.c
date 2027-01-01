// SPDX-License-Identifier: GPL-2.0-only
#include <sys/mount.h>
#include <sys/utsname.h>
#include <sys/ioctl.h>
#include <sound/asound.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <stdint.h>
#define CHECK(x) do { if (!(x)) {printf("FAIL line %d errno=%d\n",__LINE__,errno);exit(1);} } while (0)
static void exact(struct snd_pcm_hw_params *p, int n, unsigned val)
{
    struct snd_interval *i = &p->intervals[n-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
    i->min=i->max=val; i->integer=1;
}
static void setup(int fd, int rec, int wrong)
{
    struct snd_pcm_hw_params p={0};
    unsigned fmt = rec ? SNDRV_PCM_FORMAT_S24_3LE : SNDRV_PCM_FORMAT_S32_LE;
    p.rmask=UINT_MAX;
    p.masks[SNDRV_PCM_HW_PARAM_ACCESS].bits[0]=1U<<SNDRV_PCM_ACCESS_RW_INTERLEAVED;
    p.masks[SNDRV_PCM_HW_PARAM_FORMAT].bits[fmt/32]=1U<<(fmt%32);
    p.masks[SNDRV_PCM_HW_PARAM_SUBFORMAT].bits[0]=1;
    for(unsigned n=0;n<sizeof(p.intervals)/sizeof(p.intervals[0]);n++) p.intervals[n].max=UINT_MAX;
    exact(&p,SNDRV_PCM_HW_PARAM_CHANNELS,wrong ? 2 : (rec ? 9 : 6));
    exact(&p,SNDRV_PCM_HW_PARAM_RATE,rec ? 16000 : 48000);
    exact(&p,SNDRV_PCM_HW_PARAM_PERIOD_SIZE,rec ? 160 : 128);
    exact(&p,SNDRV_PCM_HW_PARAM_PERIODS,rec ? 8 : 32);
    int rc=ioctl(fd,SNDRV_PCM_IOCTL_HW_PARAMS,&p);
    if(wrong) { CHECK(rc<0 && errno==EINVAL); return; }
    CHECK(!rc);
    CHECK(!ioctl(fd,SNDRV_PCM_IOCTL_PREPARE));
}
static void bad_stream(int overrun)
{
    int play=open("/dev/snd/pcmC0D0p",O_RDWR),cap=open("/dev/snd/pcmC0D0c",O_RDWR);
    static uint32_t bad[256][6];
    struct snd_pcm_status st={0};
    CHECK(play>=0 && cap>=0);
    setup(play,0,0); setup(cap,1,0);
    memset(bad,0,sizeof(bad));
    if(overrun) bad[0][0]=0xdead;
    else bad[127][5]=1;
    CHECK(write(play,bad,sizeof(bad))==sizeof(bad));
    CHECK(!ioctl(cap,SNDRV_PCM_IOCTL_START));
    for(int i=0;i<100;i++) {
        CHECK(!ioctl(overrun ? cap : play,SNDRV_PCM_IOCTL_STATUS,&st));
        if(st.state==SNDRV_PCM_STATE_XRUN) break;
        usleep(5000);
    }
    CHECK(st.state==SNDRV_PCM_STATE_XRUN);
    CHECK(!ioctl(cap,SNDRV_PCM_IOCTL_STATUS,&st) && !st.hw_ptr);
    CHECK(!ioctl(cap,SNDRV_PCM_IOCTL_DROP));
    CHECK(!close(play) && !close(cap));
    puts(overrun ? "overrun stopped capture before publication" : "invalid sixth slot stopped playback before capture");
}
static void trial(int round)
{
    int play=open("/dev/snd/pcmC0D0p",O_RDWR),cap=open("/dev/snd/pcmC0D0c",O_RDWR);
    CHECK(play>=0 && cap>=0);
    setup(play,0,1); setup(cap,1,1); setup(play,0,0); setup(cap,1,0);
    static uint32_t tx[24*128][6];
    for(unsigned i=0;i<24*128;i++) for(unsigned j=0;j<5;j++)
        tx[i][j]=(uint16_t)(round*1301 + i*7919 + j*31);
    CHECK(write(play,tx,sizeof(tx))==sizeof(tx));
    CHECK(!ioctl(cap,SNDRV_PCM_IOCTL_START));
    for(unsigned n=0;n<16;n++) {
        uint8_t rx[160][27];
        CHECK(read(cap,rx,sizeof(rx))==sizeof(rx));
        for(unsigned i=0;i<160;i++) for(unsigned j=0;j<9;j++) {
            unsigned index=n*160+i;
            unsigned want=j<6 ? tx[index][j] : (index%128)+(index/128)*256;
            CHECK(rx[i][j*3]==j);
            CHECK((rx[i][j*3+1]+rx[i][j*3+2]*256U)==want);
        }
    }
    CHECK(!ioctl(play,SNDRV_PCM_IOCTL_DROP));
    CHECK(!ioctl(cap,SNDRV_PCM_IOCTL_DROP));
    CHECK(!close(play) && !close(cap));
    printf("round %d verified 2560 ordered frames\n",round);
}
#include "tone.h"
static void forbidden(unsigned lane)
{
    static uint32_t data[256][6];
    struct snd_pcm_status st={0};
    int fd=open("/dev/snd/pcmC0D1p",O_RDWR);
    CHECK(fd>=0);
    setup(fd,0,0);
    memset(data,0,sizeof(data));
    data[127][lane]=0x80000000U;
    CHECK(write(fd,data,sizeof(data))==sizeof(data));
    for(unsigned n=0;n<100;n++) {
        CHECK(!ioctl(fd,SNDRV_PCM_IOCTL_STATUS,&st));
        if(st.state==SNDRV_PCM_STATE_XRUN) break;
        usleep(5000);
    }
    CHECK(st.state==SNDRV_PCM_STATE_XRUN && !st.hw_ptr);
    CHECK(!close(fd));
    printf("blocked slot %u before advancement\n",lane);
}
static void tone(unsigned slot)
{
    static int32_t data[TONE_FRAMES][6];
    int fd=open("/dev/snd/pcmC0D1p",O_RDWR);
    CHECK(fd>=0);
    setup(fd,0,0);
    for(unsigned i=0;i<TONE_FRAMES;i++) for(unsigned j=0;j<6;j++)
        data[i][j]=tone_word(slot,i,j);
    CHECK(write(fd,data,sizeof(data))==sizeof(data));
    CHECK(!ioctl(fd,SNDRV_PCM_IOCTL_DRAIN));
    CHECK(!close(fd));
}
int main(void)
{
    struct utsname u;
    setbuf(stdout,NULL);
    CHECK(!uname(&u) && strstr(u.release,"-octave-pcm-test-only"));
    CHECK(!mount("devtmpfs","/dev","devtmpfs",0,NULL));
    int fd=open("/dev/snd/controlC0",O_RDONLY);
    struct snd_ctl_card_info info={0};
    CHECK(fd>=0 && !ioctl(fd,SNDRV_CTL_IOCTL_CARD_INFO,&info));
    CHECK(!strcmp((char *)info.driver,"OctaveTest"));
    close(fd);
    CHECK(open("/dev/snd/pcmC0D1c",O_RDONLY)<0 && errno==ENOENT);
    forbidden(0); forbidden(5);
    for(unsigned slot=1;slot<=4;slot++) tone(slot);
    trial(1); bad_stream(0); bad_stream(1); trial(2);
    puts("PASS OCTAVE duplex virtual only");
    for(;;) pause();
}