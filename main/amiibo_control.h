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
    printf("AMI id=%s hash=%08lx saved=%d dirty=%d poll=%d state=%u tap=%d held=%d reads=%u writes=%u loop=%d queued=%d gen=%u session=%u\n",
           id,(unsigned long)(ami.loaded?ami_hash(ami.data):0),ami.saved,ami.modified,
           s->polling,s->state,s->tap,s->held,ami.reads,ami.writes,ami.running,ami.queued,ami.generation,ami.session);
}
static bool ami_online(void){
    return pad[0].enabled && pad[0].encrypted && pad[0].streaming && pad[0].subscribed;
}
static void ami_event(const char *name,int64_t ms){
    printf("NFC %s %u %u %lld\n",name,ami.session,ami.generation,(long long)ms);
}
static void ami_discard(void){
    ami.queued=ami.uploading=false;
    ami.received=0;
    memset(ami.staging,0,AMI_SIZE);
}
static void ami_stop(const char *reason,int64_t ms){
    ami.running=false;
    ami_discard();
    // Leave the result and write buffers intact for an in-flight command.
    ami_lift(&ami);
    ami_event(reason,ms);
}
static void ami_watch(int64_t ms){
    if(ami.running && (ms>=ami.lease || !ami_online()))
        ami_stop(ms>=ami.lease?"EXPIRED":"OFFLINE",ms);
}
static bool ami_busy(void){
    ami_scan_t *s=&ami.scan;
    return s->read_at || s->write_at || s->write_len ||
           (s->polling && (s->present || s->result_len));
}
static bool ami_complete_upload(void){
    return ami.uploading && ami.received==AMI_SIZE && ami_hash(ami.staging)==ami.expected &&
           ami_valid(ami.staging);
}
static void ami_activate(void){
    memcpy(ami.data,ami.staging,AMI_SIZE);
    ami.loaded=true;
    ami.saved=ami_saved_hash && ami_saved_hash==ami.expected;
    ami_discard();
    ami_reset(&ami);
    ami.fast_hold=false;
    ami.scan.held=true;
}
// Called only after the BLE stack accepts the command response, including retries.
static void ami_sent(uint8_t sub,const uint8_t *v,int64_t ms){
    ami_scan_t *s=&ami.scan;
    if(sub==3)ami_event("POLL",ms);
    if(sub==6 && s->read_at)ami_event("READ",ms);
    if(sub==0x15 && v[0] && v[1] && s->counted && !s->accepted){
        s->accepted=true;
        ami_event("LAST",ms);
    }
    if(ami.running && (ami.modified || ami.write_seen)){
        ami_stop("WRITE",ms);
        return;
    }
    if(sub!=4)return;
    ami_event("END",ms);
    // The console can probe and stop several times before it actually reads.
    if(!ami.running || !s->accepted || !s->result_len || s->polling || ami_busy())return;
    if(!ami.queued || ms>=ami.lease){
        ami_stop(ami.queued?"EXPIRED":"EMPTY",ms);
        return;
    }
    ami_activate();
    ami.generation++;
    ami.removed_until=ms+1250;
    ami_event("READY",esp_timer_get_time()/1000);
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
    int64_t ms=esp_timer_get_time()/1000;
    ami_watch(ms);
    if(!strcmp(p," STOP")){
        ami_stop("STOP",ms);puts("AMI OK");ami_status();return;
    }
    if(!strcmp(p," KEEP")){
        if(ami.running)ami.lease=ms+4000;
        ami_status();return;
    }
    unsigned gen=0;
    if(!strcmp(p," RUN") || (sscanf(p," PREP %u%n",&gen,&used)==1 && used && !p[used])){
        bool start=p[1]=='R';
        if(!ami_online()){puts("AMI ERR OFFLINE");return;}
        if(ami.modified){puts("AMI ERR DIRTY");return;}
        if(start?(ami.running || ami_busy() || ami.scan.polling || ami.scan.held || ami.scan.tap):
                  (!ami.running || ami.queued || gen!=ami.generation)){
            puts("AMI ERR BUSY");return;
        }
        if(!ami.loaded || !ami_complete_upload() ||
           memcmp(ami.staging+84,ami.data+84,8) || !memcmp(ami.staging,ami.data,8))goto invalid;
        if(start){
            ami_activate();
            ami.write_seen=false;
            ami.generation=0;
            ami.running=true;
            ami.lease=ms+4000;
            ami_event("START",ms);
        }else{
            ami.uploading=false;ami.queued=true;
            ami_event("STAGED",ms);
        }
        puts("AMI OK");ami_status();return;
    }
    if(ami.running && (ami.queued || (strncmp(p," BEGIN ",7) && strncmp(p," DATA ",6)))){
        puts("AMI ERR BUSY");return;
    }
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
        if(ami_busy()){
            puts("AMI ERR BUSY");return;
        }
        bool polling=ami.scan.polling;
        int64_t deadline=ami.scan.deadline;
        if(!strcmp(p," USE")){
            if(!ami_complete_upload())goto invalid;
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
    }else if(!strcmp(p," TAP") || !strcmp(p," HOLD") || !strcmp(p," HOLD FAST")){
        if(!ami_online()){
            puts("AMI ERR OFFLINE");return;
        }
        ami_trigger(&ami,p[1]=='H',ms);
        ami.fast_hold=!strcmp(p," HOLD FAST");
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
