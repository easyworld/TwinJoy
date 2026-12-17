// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "amiibo.h"
static ami_t ami;
static uint32_t ami_saved_hash;

static void ami_load(void){
    size_t n=AMI_SIZE;
    if(nvs_get_blob(nv,"amiibo",ami.data,&n)==ESP_OK && n==AMI_SIZE && ami_valid(ami.data)){
        ami.loaded=ami.saved=true;
        ami_saved_hash=ami_hash(ami.data);
    }
}
static void ami_status(void){
    char id[17]="-";
    if(ami.loaded){
        for(int i=0;i<8;i++)snprintf(id+2*i,3,"%02X",ami.data[84+i]);
    }
    ami_scan_t *s=&ami.scan;
    printf("AMI id=%s hash=%08lx saved=%d dirty=%d poll=%d state=%u tap=%d held=%d reads=%u writes=%u\n",
           id,(unsigned long)(ami.loaded?ami_hash(ami.data):0),ami.saved,ami.modified,
           s->polling,s->state,s->tap,s->held,ami.reads,ami.writes);
}
static int ami_digit(char c){
    if(c>='0' && c<='9')return c-'0';
    if(c>='a' && c<='f')return c-'a'+10;
    if(c>='A' && c<='F')return c-'A'+10;
    return -1;
}
static void ami_line(const char *p){
    unsigned off;
    int used=0;
    if(!*p){ami_status();return;}
    if(!strncmp(p," BEGIN ",7)){
        ami.uploading=false;
        if(strlen(p+7)!=8)goto invalid;
        ami.expected=0;
        for(int i=7;i<15;i++){
            int v=ami_digit(p[i]);
            if(v<0)goto invalid;
            ami.expected=ami.expected*16+v;
        }
        ami.received=0;ami.uploading=true;
        puts("AMI NEXT 0");
        return;
    }
    if(sscanf(p," DATA %3u%n",&off,&used)==1 && used && p[used]==' '){
        const char *h=p+used+1;
        unsigned n=strlen(h);
        if(!ami.uploading || off!=ami.received || !n || n%2 || n>2*AMI_BLOCK ||
           off+n/2>AMI_SIZE)goto invalid;
        for(unsigned i=0;i<n;i+=2){
            int hi=ami_digit(h[i]),lo=ami_digit(h[i+1]);
            if(hi<0 || lo<0)goto invalid;
            ami.staging[off+i/2]=16*hi+lo;
        }
        ami.received+=n/2;
        printf("AMI NEXT %u\n",ami.received);
        return;
    }
    if(!strcmp(p," USE") || !strcmp(p," CLEAR")){
        if(ami.scan.read_at || ami.scan.write_at || ami.scan.write_len ||
           (ami.scan.polling && ami.scan.present && !ami.scan.counted)){
            puts("AMI ERR BUSY");return;
        }
        bool polling=ami.scan.polling;
        int64_t deadline=ami.scan.deadline;
        if(!strcmp(p," USE")){
            if(!ami.uploading || ami.received!=AMI_SIZE || ami_hash(ami.staging)!=ami.expected ||
               !ami_valid(ami.staging))goto invalid;
            memcpy(ami.data,ami.staging,AMI_SIZE);
            ami.loaded=true;
            ami.saved=ami_saved_hash && ami_saved_hash==ami.expected;
        }else{
            esp_err_t rc=nvs_erase_key(nv,"amiibo");
            if((rc && rc!=ESP_ERR_NVS_NOT_FOUND) || nvs_commit(nv))goto storage;
            memset(ami.data,0,AMI_SIZE);
            ami_saved_hash=0;
            ami.loaded=ami.saved=false;
        }
        ami.uploading=ami.modified=false;
        memset(ami.staging,0,AMI_SIZE);
        ami_reset(&ami);
        if(polling){
            ami.scan.polling=true;ami.scan.status=1;
            ami.scan.empty_at=ami.scan.deadline=deadline;
        }
    }else if(!ami.loaded){
        puts("AMI ERR EMPTY");return;
    }else if(!strcmp(p," TAP") || !strcmp(p," HOLD")){
        if(!pad[0].enabled || !pad[0].encrypted || !pad[0].streaming || !pad[0].subscribed){
            puts("AMI ERR OFFLINE");return;
        }
        ami_trigger(&ami,p[1]=='H',esp_timer_get_time()/1000);
    }else if(!strcmp(p," LIFT")){
        ami_lift(&ami);
    }else if(!strcmp(p," SAVE")){
        if(nvs_set_blob(nv,"amiibo",ami.data,AMI_SIZE) || nvs_commit(nv))goto storage;
        ami_saved_hash=ami_hash(ami.data);
        ami.saved=true;ami.modified=false;
    }else if(sscanf(p," GET %3u%n",&off,&used)==1 && used && !p[used] && off<AMI_SIZE){
        char out[2*AMI_BLOCK+1];
        for(unsigned i=0;i<AMI_BLOCK && i+off<AMI_SIZE;i++)
            snprintf(out+i*2,3,"%02x",ami.data[off+i]);
        printf("AMI BLOCK %u %s\n",off,out);
        return;
    }else goto invalid;
    puts("AMI OK");
    ami_status();
    return;
invalid:
    ami.uploading=false;
    puts("AMI ERR INVALID");
    return;
storage:
    puts("AMI ERR STORAGE");
}
