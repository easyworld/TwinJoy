// SPDX-License-Identifier: GPL-3.0-only
#include "edges.h"
#include <assert.h>
#include <stdio.h>

int main(void){
    unsigned bits[2];
    assert(tap_masks(" 0 2",bits) && bits[0]==2 && bits[1]==0);
    assert(tap_masks("C000 d5FF ",bits) && bits[1]==0xc000 && bits[0]==0xd5ff);
    const char *bad[]={"","0","0 0","0 -1","0 00002","00002","0 2x","0 2 1","0 200","1000 0"};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)assert(!tap_masks(bad[i],bits));
    edges_t q={0};
    edges_sent(&q,0);edges_sent(&q,5000);
    // Two complete clicks arrive in a single serial read.
    for(int i=0;i<2;i++){
        assert(edges_add(&q,2,30000));
        assert(edges_add(&q,2,30001));
        assert(edges_add(&q,0,30002));
    }
    assert(q.count==4 && q.queued==4);
    edges_tick(&q,EDGE_MIN_US);
    assert(q.active==2 && q.inflight);
    // No room or failed send: time alone cannot consume the click.
    edges_tick(&q,131000);
    assert(q.active==2 && q.submitted==0);
    edges_sent(&q,131001);
    edges_tick(&q,131001+EDGE_MIN_US);
    assert(q.active==2 && q.submitted==1);
    edges_sent(&q,164000);
    edges_tick(&q,165000);
    assert(!q.active && q.inflight);
    edges_sent(&q,165001);edges_sent(&q,166001);
    edges_tick(&q,170001);assert(!q.active);
    edges_tick(&q,165001+EDGE_MIN_US);assert(q.active==2);
    edges_reset(&q);
    assert(q.aborted==2 && !q.active && !q.count);
    for(unsigned i=0;i<EDGE_CAP;i++)assert(edges_add(&q,i%2+1,200000));
    assert(!edges_add(&q,0,200000) && q.overflow==1 && !q.active && !q.count);
    edges_add(&q,1,210000);
    edges_tick(&q,210000+EDGE_STALL_US);
    assert(!q.active && q.queued==q.submitted+q.aborted);
    // Repeated reports of the same held combination never autorepeat.
    edges_sent(&q,600000);edges_sent(&q,605000);
    for(int i=0;i<100;i++){
        assert(edges_add(&q,3,650000+i*5000));
        edges_tick(&q,650000+i*5000);
        edges_sent(&q,650000+i*5000);
        assert(q.active==3 && !q.count);
    }
    edges_add(&q,0,1200000);edges_tick(&q,1200000);edges_sent(&q,1200000);
    assert(!q.active && q.queued==q.submitted+q.aborted);
    puts("PASS key edges, duplicate holds, deadlines, cancellation, overflow, TAP masks");
}
