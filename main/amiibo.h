// SPDX-License-Identifier: GPL-3.0-only
// Right-hand NFC protocol adapted from desktopsetup/XD2Joy 38e3a59.
// Called only on the BLE host task. All timestamps in milliseconds.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
enum { AMI_SIZE=540, AMI_BLOCK=32, AMI_PIECE=69, AMI_FAST_DETECT=20, AMI_FAST_READ=20 };
typedef struct {
    bool polling, present, tap, held, counted, accepted;
    uint8_t state, status;
    int64_t tag_at, read_at, write_at, empty_at, deadline;
    unsigned result_len, write_len, delivered;
    uint8_t result[60+AMI_SIZE], write[600];
} ami_scan_t;
typedef struct {
    uint8_t data[AMI_SIZE], staging[AMI_SIZE];
    bool loaded, saved, modified, uploading;
    unsigned received, reads, writes;
    uint32_t expected;
    // Only the BLE host task mutates these fields. No flash writes on rotation.
    bool running, queued, write_seen, fast_hold;
    unsigned generation, session;
    int64_t lease,removed_until;
    ami_scan_t scan;
} ami_t;

static uint32_t ami_hash(const uint8_t *data){
    uint32_t h=2166136261u;
    for(int i=0;i<AMI_SIZE;i++)h=(h^data[i])*16777619u;
    return h;
}
static bool ami_valid(const uint8_t *t){
    return t[3]==(0x88^t[0]^t[1]^t[2]) && t[8]==(t[4]^t[5]^t[6]^t[7]) &&
           t[12]==0xf1 && t[13]==0x10 && t[14]==0xff && t[15]==0xee && t[16]==0xa5;
}
static void ami_uid(const ami_t *a,uint8_t *uid){
    memcpy(uid,a->data,3);
    memcpy(uid+3,a->data+4,4);
}
static void ami_reset(ami_t *a){
    memset(&a->scan,0,sizeof a->scan);
}
static void ami_trigger(ami_t *a,bool hold,int64_t now){
    ami_scan_t *s=&a->scan;
    a->fast_hold=false;
    s->held=hold;
    s->tap=!hold;
    if(s->polling && !s->state && !s->tag_at){
        s->empty_at=0;
        s->tag_at=now+300;
    }
}
static void ami_lift(ami_t *a){
    ami_scan_t *s=&a->scan;
    a->fast_hold=false;
    a->removed_until=0;
    s->held=s->tap=false;
    if(s->polling && !s->result_len && !s->write_len && !s->write_at){
        s->state=0;
        s->tag_at=0;
        s->present=false;
        s->status=1;
        s->empty_at=s->deadline;
    }
}
static uint8_t ami_tick(ami_t *a,int64_t now){
    ami_scan_t *s=&a->scan;
    if(a->running && a->removed_until && now>=a->removed_until){
        a->removed_until=0;
        if(s->held && s->polling && !s->present && (!s->deadline || now<s->deadline)){
            s->empty_at=0;s->tag_at=now+AMI_FAST_DETECT;
        }
    }
    if(s->tag_at && now>=s->tag_at){
        s->tag_at=0;s->state=1;s->status=9;s->present=true;
    }
    if(s->read_at && now>=s->read_at){
        s->read_at=0;s->state=2;s->status=4;
    }
    if(s->write_at && now>=s->write_at){
        s->write_at=0;s->state=3;s->status=5;
    }
    if(s->empty_at && now>=s->empty_at){
        s->empty_at=0;s->state=1;s->status=7;
    }
    return s->state;
}
static bool ami_build(ami_t *a,const uint8_t *p,unsigned n){
    ami_scan_t *s=&a->scan;
    s->result_len=0;
    if(n<11 || p[10]>4 || n<11u+2u*p[10])return false;
    uint8_t *out=s->result;
    memset(out,0,60);
    out[0]=4;out[4]=1;out[5]=2;out[7]=7;
    ami_uid(a,out+8);
    if(n>=19)memcpy(out+51,p+10,9);
    unsigned used=60;
    for(unsigned i=0;i<p[10];i++){
        unsigned first=p[11+2*i],last=p[12+2*i];
        if(last<first || last>=AMI_SIZE/4)return false;
        unsigned size=4*(last-first+1);
        if(used+size>sizeof s->result)return false;
        memcpy(out+used,a->data+4*first,size);
        used+=size;
    }
    s->result_len=used;
    s->delivered=0;s->counted=s->accepted=false;
    return true;
}
// Validate every block before modifying RAM. The user explicitly saves or exports.
static bool ami_apply(ami_t *a){
    ami_scan_t *s=&a->scan;
    uint8_t uid[7],*w=s->write;
    unsigned n=s->write_len,i;
    s->write_len=0;
    ami_uid(a,uid);
    if(n<24 || memcmp(uid,w+2,7) || w[17]!=0xa5)return false;
    for(i=22;i+1<n && w[i] && w[i+1];i+=2+w[i+1]){
        if(w[i]<4 || 4u*w[i]+w[i+1]>520 || i+2+w[i+1]>n)return false;
    }
    if(i+1==n && w[i])return false;
    for(i=22;i+1<n && w[i] && w[i+1];i+=2+w[i+1])
        memcpy(a->data+4*w[i],w+i+2,w[i+1]);
    memcpy(a->data+16,w+17,4);
    a->modified=true;
    a->saved=false;
    a->writes++;
    return true;
}
// Payload length or -1 for unrelated commands. v is pre-zeroed by the caller.
static int ami_command(ami_t *a,uint8_t sub,const uint8_t *p,unsigned n,uint8_t *v,int64_t now){
    ami_scan_t *s=&a->scan;
    switch(sub){
    case 3:{
        a->session++;
        bool held=s->held,tap=s->tap;
        unsigned window=n>=3?p[1]+256u*p[2]:0;
        ami_reset(a);
        s->held=held;s->tap=tap;
        s->polling=true;
        s->deadline=window?now+window:0;
        s->present=a->loaded && (held||tap);
        s->status=s->present?9:1;
        // The console may check for removal ~1 s after a successful read.
        // Keep that short poll empty rather than exposing the next UID early.
        if(a->running && now<a->removed_until){
            s->present=false;s->status=1;
            s->empty_at=s->deadline;
        }else if(s->present)s->tag_at=now+((a->running || a->fast_hold)?AMI_FAST_DETECT:300);
        else s->empty_at=s->deadline;
        return 0;
    }
    case 4:
        s->polling=false;s->empty_at=0;
        if(s->tag_at){s->tag_at=0;s->present=false;}
        if(!s->present)s->status=0;
        return 0;
    case 5:
        v[0]=s->status;
        if(s->present && a->loaded){
            v[4]=1;v[5]=1;v[6]=2;v[8]=7;
            ami_uid(a,v+9);
        }else if(s->status==7)v[1]=0x41;
        return 61;
    case 6:
        if(!s->present || !a->loaded || !ami_build(a,p,n))break;
        s->tag_at=0;s->read_at=now+((a->running || a->fast_hold)?AMI_FAST_READ:200);
        return 0;
    case 0x15:{
        if(n<2 || !s->result_len)break;
        unsigned off=p[0]+256u*p[1];
        if(off>=s->result_len)break;
        unsigned len=s->result_len-off;
        if(len>AMI_PIECE)len=AMI_PIECE;
        v[0]=off+len==s->result_len;
        v[1]=len;
        memcpy(v+3,s->result+off,len);
        // A last-block request alone is not evidence of a complete transfer.
        if(off<=s->delivered && off+len>s->delivered)s->delivered=off+len;
        if(v[0] && s->delivered==s->result_len && !s->counted){
            s->counted=true;s->tap=false;
            a->reads++;
        }
        return 3+AMI_PIECE;
    }
    case 0x14:{
        a->write_seen=true;
        if(!a->loaded || !s->present || n<4)break;
        unsigned off=p[0]+256u*p[1],len=p[2]+256u*p[3];
        if(!off)s->write_len=0;
        if(!len || off!=s->write_len || len>n-4 || off+len>sizeof s->write){
            s->write_len=0;break;
        }
        memcpy(s->write+off,p+4,len);
        s->write_len+=len;
        s->status=3;
        return 1;
    }
    case 8:
        if(!a->loaded || !s->present || !ami_apply(a))break;
        s->tag_at=0;s->write_at=now+300;
        return 1;
    default:return -1;
    }
    v[0]=1;
    return 1;
}
