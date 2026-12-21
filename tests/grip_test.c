// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include "grip.h"

static void test_confirm(unsigned target){
    grip_t g;
    grip_arm(&g,target,0);
    grip_tick(&g,target,target,100000,true);
    assert(grip_tick(&g,target,target,500000,true));
    grip_feedback(&g,0);grip_feedback(&g,1);
    assert(!g.feedback); // no chord delivered yet
    grip_submitted(&g,1,grip_buttons(&g,1,510000),510000);
    if(target==GRIP_BOTH){
        assert(grip_buttons(&g,0,500000)==0x10);
        assert(grip_buttons(&g,0,600000)==0x10);
    }
    grip_submitted(&g,0,grip_buttons(&g,0,600000),600000);
    assert(g.submitted==target);
    if(target!=GRIP_BOTH){
        grip_tick(&g,target,target,950000,true);
        assert(g.feedback_until && !g.release_at);
        grip_t late=g;
        grip_tick(&late,target,target,1800000,true);
        grip_feedback(&late,target==GRIP_LEFT);
        assert(!grip_active(&late) && !late.feedback);
    }
    grip_feedback(&g,0);grip_feedback(&g,1);
    assert(g.feedback==target);
    grip_t blocked=g;
    blocked.suppress_a=true;
    grip_tick(&blocked,target,target,1000000,true);
    assert(!grip_active(&blocked));
    grip_tick(&g,target,target,1000000,true);
    assert(g.confirm_at==1500000 && !g.release_at);
    blocked=g;
    grip_tick(&blocked,target,target,1500000,true);
    assert(!blocked.a_until); // no accepted neutral report
    grip_tick(&blocked,target,target,1700001,true);
    assert(!grip_active(&blocked));
    for(unsigned i=0;i<2;i++){
        assert(!grip_buttons(&g,i,1000000));
        grip_submitted(&g,i,0,1010000);
    }
    blocked=g;
    grip_tick(&blocked,target,target,1500000,false);
    assert(!grip_active(&blocked));
    blocked=g;
    grip_tick(&blocked,0,0,1500000,true);
    assert(!grip_active(&blocked));
    grip_tick(&g,target,target,1499999,true);
    assert(!g.a_until);
    grip_tick(&g,target,target,1500000,true);
    assert(g.a_until && !g.a_sent);
    for(unsigned i=0;i<2;i++){
        unsigned expected=i ? (target==2?1:0) : (target==3?2:target==1?8:0);
        assert(grip_buttons(&g,i,1500000)==expected);
        assert(grip_buttons(&g,i,1679999)==expected);
        assert(!grip_buttons(&g,i,1680000));
        grip_submitted(&g,i,expected,1500000);
    }
    assert(g.a_sent);
    grip_tick(&g,target,target,1680000,true);
    grip_feedback(&g,0);grip_feedback(&g,1);
    grip_tick(&g,target,target,2000000,true);
    assert(!grip_active(&g));
    grip_arm(&g,target,2100000);
    assert(!g.a_sent && !g.suppress_a && !g.feedback);
}

static void test_pair_timing(void){
    grip_t g;
    const int64_t start=10000000000LL;
    grip_arm(&g,GRIP_BOTH,start);
    assert(!grip_fast_pair(&g,start));
    assert(grip_setup_delay(&g,false,true,start)==400000);
    assert(grip_setup_delay(&g,true,true,start)==400000);

    grip_begin_pair(&g,start);
    assert(grip_fast_pair(&g,start));
    assert(grip_fast_pair(&g,start+9999999));
    assert(!grip_fast_pair(&g,start+10000000));
    assert(grip_setup_delay(&g,false,false,start)==400000);
    assert(grip_setup_delay(&g,true,false,start)==400000);
    assert(grip_setup_delay(&g,false,true,start)==850000);
    assert(grip_setup_delay(&g,true,true,start)==1400000);
    assert(grip_setup_delay(&g,false,true,start+10000000)==400000);
    grip_t end=g;
    grip_stop(&end);
    assert(!grip_fast_pair(&end,start+1));
    end=g;
    grip_rebuild(&end);
    assert(!grip_fast_pair(&end,start+1));
    assert(grip_setup_delay(&end,false,true,start+1)==400000);
    assert(grip_setup_delay(&end,true,true,start+1)==1400000);

    // The fast window must close on the first chord, even before ten seconds.
    assert(!grip_tick(&g,3,3,start+5000000,false));
    assert(grip_tick(&g,3,3,start+5400000,false));
    assert(!grip_fast_pair(&g,start+5400000));
}

static void test_pair_recovery(void){
    grip_t g;
    // Ordinary reconnects and manual regroup requests must never tear down links.
    grip_arm(&g,GRIP_BOTH,0);
    g.link_timeouts=2;
    assert(!grip_rebuild_due(&g,2000000));
    grip_begin_pair(&g,100);
    g.link_timeouts=1;
    assert(!grip_rebuild_due(&g,2000000));
    g.link_timeouts++;
    assert(grip_rebuild_due(&g,3000000));
    assert(!grip_rebuild_due(&g,90000100));
    g.suppress_a=true;
    grip_rebuild(&g);
    assert(g.deadline==90000100 && g.rebuilt && g.suppress_a && !g.link_timeouts);
    g.link_timeouts=2;
    assert(!grip_rebuild_due(&g,5000000));
    grip_stop(&g);
    assert(!grip_rebuild_due(&g,6000000));

    for(int auto_a=0;auto_a<2;auto_a++){
        grip_begin_pair(&g,0);
        int64_t t=500000;
        grip_tick(&g,3,3,100000,auto_a);
        for(int count=1;count<=GRIP_LIMIT;count++){
            assert(grip_tick(&g,3,3,t,auto_a));
            assert(g.attempt==count);
            assert(!g.submitted_at[0] && !g.submitted_at[1]);
            assert(grip_buttons(&g,0,t)==16 && grip_buttons(&g,1,t)==16);
            assert(g.release_at==t+(count==3?2000000:1100000));
            unsigned first=count%2;
            grip_submitted(&g,first,16,t+30);
            grip_submitted(&g,first,16,t+60);
            grip_submitted(&g,!first,16,t+95);
            assert(g.submitted_at[first]==t+30 && g.submitted_at[!first]==t+95);
            t=g.release_at;
            grip_tick(&g,3,3,t,auto_a);
            if(count<GRIP_LIMIT)t=g.retry_at;
        }
        assert(g.feedback_until==t+850000);
        assert(!grip_rebuild_due(&g,t+849999));
        grip_tick(&g,3,3,t+500000,auto_a);
        assert(grip_rebuild_due(&g,t+850000));
        grip_t late=g;
        grip_feedback(&late,0);
        assert(!grip_rebuild_due(&late,t+850000));
        grip_feedback(&late,1);
        grip_tick(&late,3,3,t+750000,auto_a);
        assert(!grip_rebuild_due(&late,t+850000));
        assert(auto_a ? late.confirm_at!=0 : !grip_active(&late));
        grip_t canceled=g;
        grip_stop(&canceled);
        assert(!grip_rebuild_due(&canceled,t+850000));
        grip_rebuild(&g);
        assert(!g.feedback && !g.submitted && !g.attempt && !g.a_until);
        assert(!grip_rebuild_due(&g,t+900000));
        grip_tick(&g,3,3,t+1000000,auto_a);
        assert(grip_tick(&g,3,3,t+1400000,auto_a));
        grip_submitted(&g,1,16,t+1400000);
        grip_submitted(&g,0,16,t+1490000);
        grip_feedback(&g,0);grip_feedback(&g,1);
        grip_tick(&g,3,3,t+2000000,auto_a);
        assert(auto_a ? g.confirm_at!=0 : !grip_active(&g));
        grip_arm(&g,GRIP_LEFT,t+2100000);
        assert(!g.rebuilt && !g.from_single && !g.switch_deadline);
    }
}

int main(void){
    test_pair_timing();
    test_pair_recovery();
    for(unsigned target=1;target<=3;target++){
        test_confirm(target);
        grip_t g={.selected=target};
        // Restoring a saved mode is not an instruction to press buttons.
        assert(!grip_tick(&g,target,target,10,false));
        grip_arm(&g,target,100);
        assert(!grip_tick(&g,target,0,101,false));
        assert(!grip_tick(&g,3,target,102,false));
        assert(!grip_tick(&g,target,0,110000,false));
        assert(!grip_tick(&g,target,target,200000,false));
        assert(!grip_tick(&g,target,target,599999,false));
        assert(grip_tick(&g,target,target,600000,false));
        if(target==GRIP_BOTH){
            assert(grip_buttons(&g,0,600000)==0x10);
            assert(grip_buttons(&g,1,600000)==0x10);
            grip_submitted(&g,1,0x10,691000);
            assert(grip_buttons(&g,0,691000)==0x10);
        }
        int64_t release=target==GRIP_BOTH?1700000:1050000;
        for(unsigned side=0;side<2;side++){
            unsigned expected=(target&(1u<<side))?(target==3?0x10:0xc000):0;
            assert(grip_buttons(&g,side,781000)==expected);
            assert(grip_buttons(&g,side,release-1)==expected);
            assert(!grip_buttons(&g,side,release));
        }
        assert(!grip_tick(&g,0,0,800000,false));
        assert(!grip_buttons(&g,0,810000)&&!grip_buttons(&g,1,810000));
        assert(!grip_tick(&g,target,target,820000,false));
        assert(!grip_tick(&g,target,target,2900000,false));
        grip_arm(&g,target,3000000);
        assert(!grip_tick(&g,target,target,93000000,false));
        assert(!g.deadline);
    }
    grip_t g={0};
    grip_arm(&g,GRIP_BOTH,0);
    grip_feedback(&g,0);grip_feedback(&g,1); // setup traffic
    assert(!g.feedback);
    assert(!grip_tick(&g,3,3,100000,false));
    assert(grip_tick(&g,3,3,500000,false) && g.attempt==1);
    assert(!grip_tick(&g,3,3,1600000,false));
    assert(!grip_buttons(&g,0,1700000) && !grip_buttons(&g,1,1700000));
    assert(!grip_tick(&g,3,3,2149999,false));
    assert(grip_tick(&g,3,3,2150000,false) && g.attempt==2);
    assert(grip_buttons(&g,0,2150000)==0x10 && grip_buttons(&g,1,2150000)==0x10);
    assert(!grip_tick(&g,3,3,3250000,false));
    assert(grip_tick(&g,3,3,3800000,false) && g.attempt==3);
    assert(grip_buttons(&g,0,3800000)==0x10 && grip_buttons(&g,1,3800000)==0x10);
    assert(grip_buttons(&g,1,5799999)==0x10);
    assert(!grip_tick(&g,3,3,5800000,false) && !grip_active(&g));
    assert(!grip_tick(&g,3,3,9000000,false));

    // One side is insufficient. Two replies stop even between attempts.
    for(unsigned phase=0;phase<2;phase++){
        grip_arm(&g,3,0);
        grip_tick(&g,3,3,100000,false);
        assert(grip_tick(&g,3,3,500000,false));
        grip_submitted(&g,1,0x10,500000);grip_submitted(&g,0,0x10,590000);
        grip_feedback(&g,1);
        assert(!grip_tick(&g,3,3,600000,false) && grip_active(&g));
        if(phase)grip_tick(&g,3,3,1690000,false);
        grip_feedback(&g,0);
        grip_tick(&g,3,3,phase?1800000:700000,false);
        assert(!grip_active(&g) && !grip_buttons(&g,0,1800000));
        assert(!grip_tick(&g,3,3,2400000,false));
    }
    grip_arm(&g,3,0);
    grip_tick(&g,3,3,100000,false);
    grip_tick(&g,3,3,500000,false);
    grip_tick(&g,3,3,1690000,false);
    grip_tick(&g,1,1,1700000,false);
    assert(!grip_tick(&g,3,3,2300000,false) && !grip_active(&g));
    return 0;
}
