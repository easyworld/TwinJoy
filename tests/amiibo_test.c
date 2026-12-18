// SPDX-License-Identifier: GPL-3.0-only
// No user dumps or console required. The synthetic fixture is not a valid signed tag.
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "amiibo.h"

typedef int esp_err_t;
enum { ESP_OK=0, ESP_ERR_NVS_NOT_FOUND=2, nv=1 };
static int64_t now;
static int64_t esp_timer_get_time(void){return now*1000;}
static struct {bool enabled, encrypted, streaming, subscribed;} pad[]={{true,true,true,true}};
static uint8_t flash[AMI_SIZE];
static bool stored, fail;
static int nvs_get_blob(int h,const char *key,void *dst,size_t *n){
    assert(h==nv && !strcmp(key,"amiibo") && *n==sizeof flash);
    if(!stored)return ESP_ERR_NVS_NOT_FOUND;
    memcpy(dst,flash,sizeof flash);
    return 0;
}
static int nvs_set_blob(int h,const char *key,const void *src,size_t n){
    assert(h==nv && !strcmp(key,"amiibo") && n==sizeof flash);
    if(fail)return 1;
    memcpy(flash,src,n);
    stored=true;
    return 0;
}
static int nvs_erase_key(int h,const char *key){
    assert(h==nv && !strcmp(key,"amiibo"));
    if(!stored)return ESP_ERR_NVS_NOT_FOUND;
    stored=false;
    return 0;
}
static int nvs_commit(int h){assert(h==nv);return 0;}
#include "amiibo_control.h"
static uint8_t response[72],tag[AMI_SIZE];
static int request(unsigned sub,const uint8_t *data,unsigned n){
    memset(response,0,sizeof response);
    return ami_command(&ami,sub,data,n,response,now);
}
static void upload(uint32_t sum){
    char line[90];
    snprintf(line,sizeof line," BEGIN %08lx",(unsigned long)sum);
    ami_line(line);
    for(unsigned i=0;i<AMI_SIZE;i+=32){
        int j=snprintf(line,sizeof line," DATA %u ",i);
        for(unsigned k=i;k<i+32 && k<AMI_SIZE;k++)
            j+=snprintf(line+j,sizeof line-j,"%02x",tag[k]);
        ami_line(line);
    }
}
static void transfer(uint32_t sum){
    upload(sum);
    ami_line(" USE");
}
static void next_uid(void){
    tag[1]++;
    tag[3]=0x88^tag[0]^tag[1]^tag[2];
    upload(ami_hash(tag));
}
static void sent(uint8_t sub,const uint8_t *p,unsigned n){
    request(sub,p,n);
    ami_sent(sub,response,now);
}
static void finish_read(void){
    now+=25;
    ami_tick(&ami,now);
    for(unsigned i=0;i<600;i+=69){
        uint8_t off[]={i,i>>8};
        sent(0x15,off,2);
    }
    assert(ami.scan.counted);
}
int main(void){
    ami_load();
    assert(!ami.loaded);
    ami_line(" TAP");
    assert(!ami.scan.tap);
    ami_line(" BEGIN 00000000");ami_line(" DATA 1 10");
    assert(!ami.uploading);
    ami_line(" BEGIN 00000000");ami_line(" DATA 0 3z");
    assert(!ami.uploading);
    ami_line(" BEGIN 00000000");ami_line(" DATA 0 88");ami_line(" USE");
    assert(!ami.loaded);
    transfer(ami_hash(tag));
    assert(!ami.loaded);
    tag[3]=0x88;tag[12]=0xf1;tag[13]=16;tag[14]=255;tag[15]=0xee;tag[16]=0xa5;
    for(int i=20;i<520;i++)tag[i]=(uint8_t)i;
    transfer(ami_hash(tag));
    assert(ami.loaded && !memcmp(ami.data,tag,540));
    tag[80]^=1;
    transfer(ami_hash(tag)^1);
    assert(ami.data[80]!=tag[80]);
    tag[80]^=1;
    fail=true;ami_line(" SAVE");assert(!ami.saved);
    fail=false;ami_line(" SAVE");assert(ami.saved);
    memset(&ami,0,sizeof ami);ami_load();
    assert(ami.saved && ami.loaded && !memcmp(ami.data,tag,540));
    uint8_t window[]={0,0xe8,3};
    assert(request(12,NULL,0)==-1);
    assert(request(3,window,3)==0 && ami_tick(&ami,999)==0 && ami_tick(&ami,1000)==1);
    assert(request(5,NULL,0)==61 && response[0]==7 && response[1]==0x41);
    request(4,NULL,0);
    pad[0].streaming=false;ami_line(" TAP");assert(!ami.scan.tap);
    pad[0].streaming=true;ami_line(" TAP");
    now=2000;request(3,window,3);
    assert(ami_tick(&ami,2299)==0 && ami_tick(&ami,2300)==1);
    assert(request(5,NULL,0)==61 && response[0]==9 && response[8]==7);
    uint8_t read[19]={[10]=1,[12]=134};
    now=2300;
    assert(request(6,read,sizeof read)==0);
    assert(ami_tick(&ami,2499)==1 && ami_tick(&ami,2500)==2);
    uint8_t result[600];
    for(unsigned i=0;i<600;){
        uint8_t off[]={(uint8_t)i,(uint8_t)(i>>8)};
        assert(request(0x15,off,2)==72 && response[1]>0 && response[1]<=69 && i+response[1]<=600);
        memcpy(result+i,response+3,response[1]);
        i+=response[1];
        assert(response[0]==(i==600));
        if(i==600)request(0x15,off,2);
    }
    assert(ami.reads==1 && !ami.scan.tap && !memcmp(result+60,tag,540));
    read[12]=135;assert(request(6,read,sizeof read)==1 && !ami.scan.result_len);
    assert(request(6,read,10)==1 && request(0x15,NULL,0)==1);
    uint8_t w[32]={[2]=28,[21]=0xa5,[26]=6,[27]=4,[28]=8};
    assert(request(0x14,w,7)==1 && response[0]==1);
    w[6]=1;request(0x14,w,32);request(8,NULL,0);
    assert(response[0]==1 && !memcmp(ami.data,tag,540));
    w[6]=0;w[26]=130;request(0x14,w,32);request(8,NULL,0);
    assert(response[0]==1 && !ami.writes);
    w[26]=6;request(0x14,w,32);request(8,NULL,0);
    assert(ami.writes==1 && ami.modified && !ami.saved && ami.data[24]==8 && flash[24]==24);
    assert(ami_tick(&ami,2600)==3);
    request(4,NULL,0);ami_line(" HOLD");request(3,window,3);
    assert(ami.scan.held && ami.scan.present);
    ami_line(" LIFT");assert(!ami.scan.held && !ami.scan.present);
    ami_reset(&ami);ami_line(" CLEAR");ami_load();
    assert(!ami.loaded && !stored);
    transfer(ami_hash(tag));
    upload(ami_hash(tag));ami_line(" RUN");assert(!ami.running);
    next_uid();ami_line(" RUN");assert(ami.running && ami.scan.held);
    next_uid();ami_line(" PREP 9");assert(!ami.queued);
    ami_line(" PREP 0");assert(ami.queued);
    ami_line(" BEGIN 00000000");assert(ami.queued && !ami.uploading);
    sent(3,window,3);sent(4,NULL,0);assert(!ami.generation && ami.queued);
    sent(3,window,3);
    assert(ami_tick(&ami,now+AMI_FAST_DETECT-1)==0 && ami_tick(&ami,now+AMI_FAST_DETECT)==1);
    now+=AMI_FAST_DETECT;read[12]=134;
    sent(6,read,sizeof read);
    uint8_t last[]={0x28,2};
    sent(0x15,last,2);assert(!ami.scan.counted);
    finish_read();
    sent(0x15,last,2);
    assert(!ami.generation && ami.data[1]!=tag[1]);
    request(4,NULL,0);assert(!ami.generation);
    ami_sent(4,response,now);
    assert(ami.generation==1 && ami.scan.held && ami.running && !ami.queued);
    assert(!memcmp(ami.data,tag,540) && !stored);
    sent(4,NULL,0);assert(ami.generation==1);
    now+=1000;sent(3,window,3);assert(!ami.scan.present);
    sent(5,NULL,0);assert(!response[4]);sent(4,NULL,0);
    assert(ami.generation==1);
    sent(3,window,3);assert(!ami.scan.present);
    now+=250;ami_tick(&ami,now);assert(!ami.scan.present);
    now+=AMI_FAST_DETECT;ami_tick(&ami,now);assert(ami.scan.present);
    sent(4,NULL,0);assert(ami.generation==1);
    next_uid();ami_line(" PREP 1");sent(3,window,3);sent(6,read,sizeof read);
    ami_line(" STOP");assert(!ami.running && !ami.queued && !ami.scan.held);
    finish_read();sent(4,NULL,0);assert(ami.generation==1 && ami.data[1]!=tag[1]);
    next_uid();ami_line(" RUN");sent(3,window,3);sent(6,read,sizeof read);
    finish_read();sent(4,NULL,0);assert(!ami.running && !ami.scan.held);
    next_uid();ami_line(" RUN");now+=3500;ami_line(" KEEP");ami_watch(now+900);
    assert(ami.running);ami_watch(now+4001);assert(!ami.running && !ami.scan.held);
    next_uid();ami_line(" RUN");next_uid();ami_line(" PREP 0");sent(3,window,3);
    w[7]=ami.data[1];
    sent(0x14,w,32);assert(!ami.running && !ami.queued && ami.scan.write_len);
    sent(8,NULL,0);assert(ami.modified && ami.writes==2);
    ami_tick(&ami,now+300);sent(4,NULL,0);
    next_uid();ami_line(" RUN");assert(!ami.running && ami.modified);
    puts("PASS amiibo transfer, partial read, stop, generation, heartbeat, queue and write guard");
}
