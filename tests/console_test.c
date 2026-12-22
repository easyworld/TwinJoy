// SPDX-License-Identifier: GPL-3.0-only
// Hardware-free console timer, disconnect and storage boundary tests.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef struct {
    bool bonded, encrypted,streaming,subscribed;
    struct {int peer;} bond;
    const char *name;
    int conn,keys,dx,dy;
} side_t;
typedef int esp_err_t;
static side_t pad[2]={{.name="right"},{.name="left"}};
static struct {unsigned selected;} grip;
static int64_t now,wake_until,grip_resume_at,restart_at,hold_until;
static bool host_paused,wake_timeout,advertising,fail;
static int adv,advertising_side,prefer,cleared,commits,terminations;
enum {nv=1, BLE_HS_ENOENT=2,ESP_ERR_NVS_NOT_FOUND=3,BLE_ERR_REM_USER_CONN_TERM=4};
#define ONLINE(j) ((j)->conn!=0)
static int64_t esp_timer_get_time(void){return now;}
static bool ami_online(void){return pad[0].encrypted&&pad[0].streaming&&pad[0].subscribed;}
static bool ble_gap_adv_active(void){return advertising;}
static int ble_gap_adv_stop(void){advertising=false;return 0;}
static int ble_store_util_delete_peer(int *peer){
    assert(*peer==7);
    return 0;
}
static void cancel_grip(void){}
static void ble_gap_terminate(int h,int reason){
    assert(h==1&&reason==BLE_ERR_REM_USER_CONN_TERM);terminations++;
}
static esp_err_t nvs_erase_key(int h,const char *name){
    assert(h==nv && (!strcmp(name,"left") || !strcmp(name,"right")));
    if(fail)return -1;
    cleared++;
    return 0;
}
static int nvs_commit(int h){assert(h==nv);commits++;return 0;}
static void clear_input(side_t *j){j->keys=j->dx=j->dy=0;}
#include "console.h"

int main(void){
    grip.selected=3;
    console_tick(0);console_line(" WAKE");assert(!wake_until);
    pad[1].bonded=true;pad[1].bond.peer=7;
    grip.selected=1;
    console_line(" WAKE");assert(!wake_until);
    grip.selected=2;advertising=true;
    console_line(" WAKE");assert(!advertising && wake_until==30000000);
    now=29000000;
    console_line(" WAKE");assert(wake_until==30000000);
    console_tick(wake_until);assert(!wake_until && wake_timeout);
    console_line(" WAKE");assert(wake_until && !wake_timeout);
    pad[1].conn=1;pad[1].encrypted=pad[1].streaming=pad[1].subscribed=true;
    console_tick(now);assert(!wake_until && !wake_timeout);
    console_line(" WAKE");assert(!wake_until);
    console_line(" FORGET CONFIRM");assert(!cleared);
    console_line(" PAUSE");assert(host_paused && terminations==1);
    console_line(" FORGET CONFIRM");assert(!cleared);
    pad[1].conn=0;pad[1].streaming=false;
    console_line(" CONNECT");assert(!host_paused && !wake_until);
    pad[0].bonded=true;pad[0].bond.peer=7;
    console_line(" PAUSE");console_line(" FORGET");assert(!cleared);
    fail=true;console_line(" FORGET CONFIRM");assert(console_bonds()==3);
    fail=false;console_line(" FORGET CONFIRM");
    assert(cleared==2 && commits==2 && !console_bonds() && host_paused);
    console_line(" WAKE");assert(!wake_until && host_paused);
    puts("PASS console wake, timeout, single sides, pause, reconnect, selective clear");
}
