// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
#include <stdbool.h>

// Queue only transitions. Sticks, motion, and repeated held samples stay live.
#define EDGE_CAP 32
#define EDGE_MIN_US 32000
#define EDGE_STALL_US 300000
typedef struct {
    uint16_t pending[EDGE_CAP], active, requested;
    unsigned head, count, samples;
    bool inflight;
    int64_t since, progress;
    unsigned queued, submitted, overflow, aborted;
} edges_t;

static inline void edges_reset(edges_t *q){
    q->aborted+=q->count+q->inflight;
    q->inflight=false;
    q->count=q->samples=q->head=q->requested=q->active=0;
    q->since=q->progress=0;
}
static inline bool edges_add(edges_t *q,uint16_t value,int64_t now){
    if(value==q->requested)return true;
    if(q->count==EDGE_CAP){
        ++q->overflow;
        edges_reset(q); // fail neutral, never discard just the release
        return false;
    }
    if(!q->count && !q->inflight)q->progress=now;
    q->pending[(q->head+q->count++)%EDGE_CAP]=value;
    q->requested=value;
    ++q->queued;
    return true;
}
static inline void edges_tick(edges_t *q,int64_t now){
    if((q->count || q->inflight) && now-q->progress>=EDGE_STALL_US){
        edges_reset(q);return;
    }
    if(!q->count)return;
    if(q->samples<2 || now-q->since<EDGE_MIN_US)return;
    q->active=q->pending[q->head];
    q->head=(q->head+1)%EDGE_CAP;
    q->count--;
    q->samples=0;
    q->inflight=true;
    q->progress=now;
}
// The first transition can use an already idle link immediately.
static inline void edges_sent(edges_t *q,int64_t now){
    if(!q->samples){
        q->since=now;
        if(q->inflight){++q->submitted;q->inflight=false;}
    }
    if(q->samples<2)++q->samples;
}

// Exactly two hexadecimal masks. Avoid treating a single overlong field
// as two separate buttons, or accepting signed masks.
static inline bool tap_masks(const char *arg,unsigned bits[2]){
    for(int i=1;i>=0;i--){
        while(*arg==' ')arg++;
        unsigned v=0,n=0;
        while(*arg && *arg!=' '){
            char c=*arg++;
            if(++n>4)return false;
            v<<=4;
            if(c>='0' && c<='9')v+=c-'0';
            else if(c>='a' && c<='f')v+=10+c-'a';
            else if(c>='A' && c<='F')v+=10+c-'A';
            else return false;
        }
        if(!n)return false;
        bits[i]=v;
    }
    while(*arg==' ')arg++;
    return !*arg && (bits[0]|bits[1]) && !(bits[0]&~0xd5ffu) && !(bits[1]&~0xc5ffu);
}
