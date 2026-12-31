// SPDX-License-Identifier: GPL-2.0-only
/* No network listener, no shell execution and no automatic reboot. */
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
#define SIZE ((16U<<20)+80+384)
int main(int argc,char **argv)
{
    unsigned char t[80];
    int fd=open("/dev/octave-update",O_RDWR|O_CLOEXEC);
    if(fd<0 || read(fd,t,sizeof(t))!=sizeof(t)){perror("ticket");return 1;}
    if(argc==2 && !strcmp(argv[1],"ticket")) {
        for(unsigned i=0;i<sizeof(t);i++) printf("%02x",t[i]);
        puts("");return 0;
    }
    if(argc!=3 || strcmp(argv[1],"install-boot-a"))return 2;
    struct stat st;
    int in=open(argv[2],O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    if(in<0 || fstat(in,&st) || !S_ISREG(st.st_mode) || st.st_size!=SIZE) return 3;
    unsigned char *buf=malloc(SIZE);
    if(!buf)return 4;
    for(size_t i=0;i<SIZE;) {
        ssize_t n=read(in,buf+i,SIZE-i);
        if(n<=0)return 5;
        i+=n;
    }
    if(memcmp(buf,t,sizeof(t)))return 6;
    if(write(fd,buf,SIZE)!=SIZE){perror("install refused or failed; do not reboot");return 7;}
    puts("boot_a flushed and verified; no reboot");
    return 0;
}
