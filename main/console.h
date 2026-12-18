// SPDX-License-Identifier: GPL-3.0-only
// Explicit, temporary console link actions. Never change the selected grip.
#pragma once
static bool console_connected(void){
    return ONLINE(&pad[0]) || ONLINE(&pad[1]);
}
static unsigned console_bonds(void){
    return (pad[0].bonded?1u:0u)|(pad[1].bonded?2u:0u);
}
static void console_status(void){
    int64_t left=wake_until-esp_timer_get_time();
    printf("HOST paused=%u wake=%u timeout=%u bonds=%u\n",
           host_paused,(unsigned)(left>0?(left+999999)/1000000:0),
           wake_timeout,console_bonds());
}
static bool console_stop_adv(void){
    if(ble_gap_adv_active() && ble_gap_adv_stop())return false;
    adv=advertising_side=-1;
    return true;
}
static void console_cancel(void){
    if(wake_until)console_stop_adv();
    wake_until=0;wake_timeout=false;
}
static void console_tick(int64_t now){
    if(host_paused && ble_gap_adv_active())console_stop_adv();
    bool ready=ami_online() || (pad[1].encrypted && pad[1].subscribed && pad[1].streaming);
    if(wake_until && (ready || now>=wake_until)){
        if(!console_stop_adv())return;
        wake_until=0;
        wake_timeout=!ready;
        console_status();
    }
    if(ready)wake_timeout=false;
}
static bool console_forget(void){
    // Erase only the two console identities, including NimBLE's cached keys.
    for(unsigned i=0;i<2;i++){
        side_t *j=&pad[i];
        if(!j->bonded)continue;
        int rc=ble_store_util_delete_peer(&j->bond.peer);
        if(rc && rc!=BLE_HS_ENOENT)return false;
        esp_err_t err=nvs_erase_key(nv,j->name);
        if((err && err!=ESP_ERR_NVS_NOT_FOUND) || nvs_commit(nv))return false;
        memset(&j->bond,0,sizeof j->bond);
        j->bonded=false;
    }
    return true;
}
static void console_line(const char *arg){
    if(!*arg){console_status();return;}
    if(!strcmp(arg," WAKE")){
        if(console_connected()){puts("HOST_ERR ONLINE");return;}
        if(!(console_bonds() & grip.selected)){puts("HOST_ERR UNPAIRED");return;}
        if(!wake_until){
            if(!console_stop_adv()){puts("HOST_ERR BUSY");return;}
            host_paused=wake_timeout=false;
            prefer=pad[0].bonded?0:1;
            restart_at=grip_resume_at=hold_until=0;
            wake_until=esp_timer_get_time()+30000000;
        }
    }else if(!strcmp(arg," PAUSE") || !strcmp(arg," CONNECT")){
        bool pause=!strcmp(arg," PAUSE");
        console_cancel();
        host_paused=pause;
        cancel_grip();
        console_stop_adv();
        grip_resume_at=0;
        restart_at=esp_timer_get_time()+(console_connected()?800000:0);
        for(int i=0;i<2;i++){
            side_t *j=&pad[i];
            j->keys=j->dx=j->dy=0;
            if(ONLINE(j))ble_gap_terminate(j->conn,BLE_ERR_REM_USER_CONN_TERM);
        }
    }else if(!strcmp(arg," FORGET CONFIRM")){
        if(!host_paused || console_connected() || !console_stop_adv()){
            puts("HOST_ERR PAUSE");return;
        }
        if(!console_forget()){puts("HOST_ERR STORAGE");console_status();return;}
    }else{puts("HOST_ERR INVALID");return;}
    console_status();
}
