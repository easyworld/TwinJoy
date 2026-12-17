// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <stdio.h>
#include "shell.h"

int main(void){
    shell_t s;
    const char *arg="1 0123456789ABCDEF000000FF 9876543210abcdef10203040";
    assert(shell_parse(&s,arg));
    assert(s.charging==1 && s.palette[0][11]==0xff && s.palette[1][0]==0x98);
    shell_t saved=s;
    assert(!shell_parse(&s,arg+1));
    assert(!shell_parse(&s,"2 0123456789ABCDEF000000FF 9876543210abcdef10203040"));
    assert(!shell_parse(&s,"0 0123456789ABCDEF000000FF 9876543210abcdef1020304g"));
    assert(!memcmp(&s,&saved,sizeof s));
    uint8_t buf[46]={0};
    shell_patch(&s,true,0x13000,buf,44);
    shell_patch(&s,true,0x13001,buf,46);
    for(int i=0;i<46;i++)assert(!buf[i]);
    for(int i=0;i<2;i++){
        shell_patch(&s,i==0,0x13000,buf,45);
        assert(!buf[32] && !buf[45] && !memcmp(buf+33,s.palette[i],12));
    }
    assert(!shell_attached(&s,false,true,0));
    assert(!shell_attached(&s,true,false,0));
    for(unsigned n=SHELL_DELAY;n>0;n--)assert(!shell_attached(&s,true,true,n));
    assert(shell_attached(&s,true,true,0));
    s.charging=0;
    assert(!shell_attached(&s,true,true,0));
    puts("PASS appearance validation, SPI boundaries and charging grip gates");
}
