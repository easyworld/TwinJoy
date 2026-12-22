// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Bit order follows pad[]: right = bit 0, left = bit 1.
enum { GRIP_RIGHT=1, GRIP_LEFT=2, GRIP_BOTH=3, GRIP_LIMIT=3, GRIP_BURST_LIMIT=6 };
typedef struct {
    uint8_t selected, attempt, feedback, submitted, neutral;
    bool a_sent, suppress_a;
    bool from_single, rebuilt, releasing_single;
    uint8_t link_timeouts;
    bool previous_pair;
    uint8_t pair_hint;
    int64_t pair_hint_at;
    int64_t switch_deadline, fast_pair_until;
    int64_t submitted_at[2];
    int64_t feedback_until, confirm_at, a_until;
    int64_t deadline, stable_at, release_at, retry_at;
} grip_t;

static void grip_arm(grip_t *g, uint8_t selected, int64_t now) {
    *g=(grip_t){.selected=selected, .deadline=now+90000000};
}
// Only an explicit horizontal -> paired switch can recycle both links.
// Preserve the original time budget and allow at most one rebuild.
static void grip_begin_pair(grip_t *g, int64_t now) {
    grip_arm(g,GRIP_BOTH,now);
    g->from_single=true;
    g->releasing_single=true;
    g->switch_deadline=g->deadline;
    g->fast_pair_until=now+10000000;
}
// Only accelerate advertising during the initial switch from a horizontal
// controller. Leave ordinary reconnects and the recovery attempt unchanged.
static bool grip_fast_pair(const grip_t *g, int64_t now) {
    return g->deadline && now < g->fast_pair_until;
}
// The short guard starts at mode selection. A late disconnect must still
// finish before either identity can advertise again.
static int64_t grip_resume_time(const grip_t *g, int64_t now) {
    return now+(grip_fast_pair(g,now)?150000:1400000);
}
static int64_t grip_setup_delay(const grip_t *g, bool left, bool other_ready) {
    if(!g->from_single || !g->deadline)return 400000;
    // The short burst only applies to the first link set of a paired switch.
    // grip_tick still requires 400 ms of uninterrupted readiness.
    if(g->rebuilt)return left && other_ready ? 1400000 : 400000;
    return 0;
}
static bool grip_can_rebuild(const grip_t *g) {
    return g->from_single && !g->rebuilt && g->selected==GRIP_BOTH;
}
static bool grip_pace_idle(const grip_t *g, bool initialized, bool setup_screen,
                           uint16_t mask, bool card_active) {
    return grip_can_rebuild(g) && g->deadline && !initialized && setup_screen &&
           !mask && !card_active;
}
// Streaming alone becomes eligible after 5 s on ordinary reconnects. During
// a grip change it must not start a chord before the last 01/0c arrives.
static bool grip_wait_setup(const grip_t *g, bool initialized) {
    return g->from_single && g->deadline && !initialized;
}
static bool grip_setup_timeout(const grip_t *g, int64_t now) {
    return grip_can_rebuild(g) && g->deadline && now<g->switch_deadline &&
           now>=g->fast_pair_until+5000000;
}
static unsigned grip_limit(const grip_t *g) {
    return grip_can_rebuild(g) ? GRIP_BURST_LIMIT : GRIP_LIMIT;
}
static bool grip_rebuild_due(const grip_t *g, int64_t now) {
    if(!grip_can_rebuild(g) || now>=g->switch_deadline)return false;
    if(g->deadline)return g->link_timeouts>=2;
    return g->attempt==grip_limit(g) && g->feedback_until &&
           now>=g->feedback_until && !g->feedback && g->submitted==GRIP_BOTH;
}
static void grip_rebuild(grip_t *g) {
    *g=(grip_t){.selected=GRIP_BOTH, .from_single=true, .rebuilt=true,
                .deadline=g->switch_deadline, .switch_deadline=g->switch_deadline,
                .suppress_a=g->suppress_a};
}
static bool grip_active(const grip_t *g) {
    return g->deadline || g->release_at || g->retry_at || g->feedback_until || g->confirm_at || g->a_until;
}
static void grip_stop(grip_t *g) {
    g->releasing_single=false;
    g->deadline=g->stable_at=g->release_at=g->retry_at=0;
    g->feedback_until=g->confirm_at=g->a_until=0;
}

static uint16_t grip_confirm_key(uint8_t selected, unsigned side) {
    // Rightmost face button in the selected orientation.
    if(selected==GRIP_LEFT)return side ? 0x0001 : 0; // down
    if(selected==GRIP_RIGHT)return side ? 0 : 0x0008; // X
    return selected==GRIP_BOTH && !side ? 0x0002 : 0; // A
}
// Only count frames accepted by the transport. Require a neutral report
// from each selected side between the chord and the confirmation.
static void grip_submitted(grip_t *g, unsigned side, uint16_t mask, int64_t now) {
    if(!(g->selected&(1u<<side)))return;
    unsigned chord=g->selected==GRIP_BOTH?0x10:0xc000;
    if(g->release_at && (mask&chord)==chord && !(g->submitted&(1u<<side))){
        g->submitted_at[side]=now;
        g->submitted|=1u<<side;
    }
    if(g->confirm_at && !mask)g->neutral|=1u<<side;
    if(g->a_until && (mask&grip_confirm_key(g->selected,side)))g->a_sent=true;
}

// Assigned controllers often receive 0a/02 after assignment. It is a stop hint,
// not a protocol-level acknowledgement. Ignore setup traffic before the chord.
static void grip_feedback(grip_t *g, unsigned side, int64_t now) {
    if(!(g->release_at || g->retry_at || g->feedback_until))return;
    uint8_t bit=1u<<side;
    if(g->submitted&bit)g->feedback|=bit;
    // Pair replies straddling a retry only in this live burst, only after
    // both reports were accepted. Never inherit a lone hint indefinitely.
    if(grip_can_rebuild(g) && (g->previous_pair || g->submitted==GRIP_BOTH)){
        if(g->pair_hint && g->pair_hint!=bit && now>=g->pair_hint_at &&
           now-g->pair_hint_at<=100000 && g->feedback!=GRIP_BOTH){
            g->feedback=GRIP_BOTH;
            return;
        }
        g->pair_hint=bit;
        g->pair_hint_at=now;
    }
}

static bool grip_tick(grip_t *g, uint8_t connected, uint8_t ready, int64_t now, bool allow_a) {
    if(!grip_active(g))return false;
    allow_a=allow_a && !g->suppress_a;
    bool complete=g->selected && connected==g->selected && ready==g->selected;
    if(g->attempt){
        if(!complete){grip_stop(g);return false;}
        if(g->a_until){
            if(!allow_a || now>=g->a_until)grip_stop(g);
            return false;
        }
        if(g->confirm_at){
            if(!allow_a || now>g->confirm_at+200000){grip_stop(g);return false;}
            if(now>=g->confirm_at && g->neutral==g->selected){
                g->confirm_at=0;
                g->a_until=now+(g->selected==GRIP_BOTH ? 200000 : 180000);
            }
            return false;
        }
        if(g->feedback_until && ((!allow_a && !grip_can_rebuild(g)) || now>=g->feedback_until)){
            grip_stop(g);
            return false;
        }
        if(g->feedback==g->selected){
            grip_stop(g);
            if(allow_a)g->confirm_at=now+500000;
            return false;
        }
        if(g->feedback_until)return false;
        if(g->release_at){
            if(now<g->release_at)return false;
            g->release_at=0;
            if(g->selected!=GRIP_BOTH || g->attempt>=grip_limit(g)){
                // A single controller can receive its assignment after SL+SR goes up.
                if(allow_a || grip_can_rebuild(g))g->feedback_until=now+850000;
                return false;
            }
            // Time the neutral interval from actual release, even after a stalled tick.
            g->retry_at=now+(grip_can_rebuild(g)?150000:550000);
            return false;
        }
        if(now<g->retry_at)return false;
    }else{
        if(now>=g->deadline){grip_stop(g);return false;}
        if(!complete){g->stable_at=0;return false;}
        if(!g->stable_at)g->stable_at=now+400000;
        if(now<g->stable_at)return false;
    }
    g->deadline=g->stable_at=g->retry_at=0;
    if(grip_can_rebuild(g) && g->submitted==GRIP_BOTH)g->previous_pair=true;
    g->attempt++;
    g->feedback=g->submitted=g->neutral=0;
    g->submitted_at[0]=g->submitted_at[1]=0;
    // Both buttons become eligible on the same tick. The links have independent schedules.
    int64_t hold=450000;
    if(g->selected==GRIP_BOTH){
        hold=grip_can_rebuild(g) ? 200000 : (g->attempt==GRIP_LIMIT ? 2000000 : 1100000);
    }
    g->release_at=now+hold;
    return true;
}

static uint16_t grip_buttons(const grip_t *g, unsigned side, int64_t now) {
    if(g->a_until && now<g->a_until)return grip_confirm_key(g->selected,side);
    if(now>=g->release_at || !(g->selected & (1u<<side)))return 0;
    return g->selected==GRIP_BOTH ? 0x0010 : 0xc000;
}
