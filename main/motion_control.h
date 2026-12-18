#pragma once
// Persist only on explicit request. The older NVS keys remain untouched.
typedef struct {
    uint16_t version,mode,mgain,ggain,sensitivity,flags;
} motion_settings_t;
// Capture the one persisted boot profile, distinct from live adjustments.
static motion_settings_t startup;
static uint8_t startup_binds[INPUTS];
static motion_settings_t motion_current(void){
    return (motion_settings_t){1,mode,mouse_gain,jm_gain,gain,
        accel_on|(invert_x<<1)|(invert_y<<2)|(swap_mouse<<3)};
}
static void profile_capture(void){
    startup=motion_current();
    memcpy(startup_binds,binds,sizeof binds);
}
static void profile_status(void){
    char hex[2*INPUTS+1];
    for(unsigned i=0;i<INPUTS;i++)snprintf(hex+2*i,3,"%02x",startup_binds[i]);
    printf("PROFILE mode=%u mg=%u gg=%u gain=%u flags=%u bind=%s\n",
        startup.mode,startup.mgain,startup.ggain,startup.sensitivity,startup.flags,hex);
}
static void motion_status(void){
    printf("MOTION mode=%d mouse=%u gyro=%d accel=%d ix=%d iy=%d swap=%d moves=%u pointer=%u desk=%u rotation=%u x=%d y=%d vx=%d vy=%d\n",
        mode,mouse_gain,jm_gain,accel_on,invert_x,invert_y,swap_mouse,
        moves,mouse_frames,desk_frames,gyro_frames,last_x,last_y,last_rate_x,last_rate_y);
}
static void motion_set(int m){
    mode=m;
    motion_reset();
    pad[0].dx=pad[0].dy=0;
    dev[0].link.until=dev[1].link.until=0;
    motion_status();
}
static void motion_load(void){
    size_t size=sizeof binds;
    // Keep prior NVS keys intact. Newly appended map entries default to zero.
    if(nvs_get_blob(nv,"twinbind15",binds,&size)!=ESP_OK || size!=INPUTS){
        memset(binds,0,sizeof binds);
        size=RAIL_INPUTS;
        if(nvs_get_blob(nv,"twinbind11",binds,&size)!=ESP_OK || size!=RAIL_INPUTS){
            memset(binds,0,sizeof binds);
            size=LEGACY_INPUTS;
            if(nvs_get_blob(nv,"twinbind",binds,&size)!=ESP_OK || size!=LEGACY_INPUTS)
                memset(binds,0,sizeof binds);
        }
    }
    for(unsigned i=0;i<sizeof binds;i++)if(binds[i]>BACK_R)binds[i]=0;
    motion_settings_t cfg;
    size_t n=sizeof cfg;
    mouse_gain=420;accel_on=true;swap_mouse=true;
    if(nvs_get_blob(nv,"motion",&cfg,&n)==ESP_OK && n==sizeof cfg &&
        cfg.version==1 && cfg.mode<=2 && cfg.mgain>=10 && cfg.mgain<=1000 &&
        cfg.ggain>=1 && cfg.ggain<=800 && cfg.sensitivity>=1 && cfg.sensitivity<=150){
        mouse_gain=cfg.mgain;jm_gain=cfg.ggain;gain=cfg.sensitivity;
        mode=cfg.mode;accel_on=cfg.flags&1;invert_x=cfg.flags&2;
        invert_y=cfg.flags&4;swap_mouse=cfg.flags&8;
    }
    motion_reset();
    profile_capture();
}
static bool motion_line(const char *line){
    int m,x,y;
    if(!strcmp(line,"PROFILE"))profile_status();
    else if(!strcmp(line,"MOTION"))motion_status();
    else if(!strcmp(line,"CENTER"))motion_set(mode);
    else if(sscanf(line,"MODE %2d",&m)==1 && m>=0&&m<=2)motion_set(m);
    else if(sscanf(line,"MOVE %6d %6d",&x,&y)==2){
        if(pad[0].streaming && pad[0].subscribed)
            motion_input(rot_clamp16(x),rot_clamp16(y),esp_timer_get_time());
    }else if(sscanf(line,"TUNE %4d %4d %3d",&x,&y,&m)==3 &&
        x>=10 && x<=1000 && y>=1 && y<=800 && m>=0 && m<=15){
        mouse_gain=x;jm_gain=y;accel_on=m&1;invert_x=m&2;invert_y=m&4;swap_mouse=m&8;
        motion_status();
    }else if(!strcmp(line,"SAVE")){
        motion_settings_t cfg=motion_current();
        esp_err_t rc=nvs_set_blob(nv,"motion",&cfg,sizeof cfg);
        if(!rc)rc=nvs_set_blob(nv,"twinbind15",binds,sizeof binds);
        if(!rc)rc=nvs_commit(nv);
        if(!rc){profile_capture();profile_status();}
        printf("MOTION_SAVE %s\n",esp_err_to_name(rc));
    }else return false;
    return true;
}
