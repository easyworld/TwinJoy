// SPDX-License-Identifier: GPL-3.0-only
// ESP32-C3/S3/C6 port of desktopsetup/XD2Joy 38e3a59, dual Joy-Con 2, Dec 2026.
#include <stdio.h>
#if (CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32C6) && CONFIG_ESP_CONSOLE_UART_DEFAULT
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#define TWINJOY_UART 1
#endif
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include <string.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "aes/esp_aes.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "protocol.h"
#include "XData_right.h"
#include "motion.h"

#include "os/os_mempool.h"
// Reserve the small-packet pool for setup and command responses.
static bool report_room(void){
    struct os_mempool_info info;
    struct os_mempool *it=NULL;
    while((it=os_mempool_info_get_next(it,&info))){
        if(strcmp(info.omi_name,"msys_1")==0)
            return info.omi_num_free+5>info.omi_num_blocks;
    }
    return os_msys_num_free()>=CONFIG_BT_NIMBLE_MSYS_2_BLOCK_COUNT+8;
}

#include "XData_left.h"
#include "shell.h"
#include "edges.h"
static shell_t shell;
static const uint8_t left_cfg3[]={0x35,0xdc,0xdf,0xec,0xfc,0x92,0xee,0x19};
typedef struct {
    bool left,enabled,setup_query;
    const char *name;
    uint8_t local[6];
    struct {ble_addr_t peer;uint8_t key[16];} bond;
    uint16_t conn;
    bool bonded,encrypted,pending,subscribed,have_key,streaming;
    uint8_t candidate[16],retry[128];
    int retry_len;
    unsigned skipped,seq,reports,dropped,interval,shell_wait;
    int64_t next_us,release_us,connected_at,grip_after;
    edges_t edges;
    int dx,dy;
} side_t;
static side_t pad[2]={
    {.name="right",.enabled=true,.conn=BLE_HS_CONN_HANDLE_NONE},
    {.name="left",.left=true,.enabled=true,.conn=BLE_HS_CONN_HANDLE_NONE}
};
static void clear_input(side_t *j){
    edges_reset(&j->edges);
    j->dx=j->dy=0;
    j->release_us=0;
}
#define ONLINE(j) ((j)->conn!=BLE_HS_CONN_HANDLE_NONE)
static side_t *by_handle(uint16_t h){
    for(int i=0;i<2;i++) if(ONLINE(&pad[i]) && pad[i].conn==h)return &pad[i];
    return NULL;
}
void ble_store_config_init(void);
static struct ble_npl_callout tick;
static uint16_t hid,rsp,cmd,cfg2;
static nvs_handle_t nv;
#include "amiibo_control.h"
static int gap(struct ble_gap_event *e,void *arg);
static int adv=-1,prefer=0;
static bool host_paused,wake_timeout,fast_pair_adv;
static int64_t wake_until;
static int64_t rotate_at,restart_at,grip_resume_at;
#include "controller_identity.h"
#include "grip.h"
static grip_t grip={.selected=GRIP_BOTH};
static uint8_t saved_grip=GRIP_BOTH;
static const char *const grip_names[]={"NONE","RIGHT","LEFT","BOTH"};
// One opportunity per full setup session, even with saved bonds.
// Never infer a grip request from an ordinary 5 ms game reconnect.
static bool setup_used,auto_a=true;
static bool grip_screen(void){
    for(unsigned i=0;i<2;i++){
        if((grip.selected&(1u<<i)) && (!ONLINE(&pad[i]) || pad[i].interval!=12))
            return false;
    }
    return grip.selected!=0;
}
static bool grip_initialized(void){
    for(unsigned i=0;i<2;i++)
        if((grip.selected&(1u<<i)) && !pad[i].setup_query)return false;
    return true;
}
static const char *grip_phase(void){
    if(grip.feedback_until)return "feedback";
    if(grip.confirm_at)return "confirming";
    if(grip.a_until)return "pressing_a";
    return grip.deadline?"waiting":grip.release_at?"holding":grip.retry_at?"retry":"idle";
}
static void grip_status(void){
    printf("GRIP %s saved=%s state=%s attempt=%u feedback=%u auto_a=%u a_sent=%u rebuilt=%u\n",
        grip_names[grip.selected],grip_names[saved_grip],
        grip_phase(),grip.attempt,grip.feedback,auto_a,grip.a_sent,grip.rebuilt);
}
static void cancel_grip(void){
    if(!grip_active(&grip))return;
    grip_stop(&grip);
    grip_status();
}
// Releasing a horizontal assignment requires both links to go down.
// Offer the left identity first, retaining the normal rotation fallback.
static void restart_pair(int64_t now){
    prefer=1;
    grip_resume_at=grip_resume_time(&grip,now);
    if(adv>=0 && ble_gap_adv_active() && !ble_gap_adv_stop())
        adv=advertising_side=-1;
    for(int i=0;i<2;i++)
        if(ONLINE(&pad[i]))ble_gap_terminate(pad[i].conn,BLE_ERR_REM_USER_CONN_TERM);
}
static void service_grip(int64_t now){
    if(now<grip_resume_at || !grip_active(&grip))return;
    uint8_t connected=0,ready=0;
    for(unsigned i=0;i<2;i++){
        const side_t *j=&pad[i];
        if(ONLINE(j))connected|=1u<<i;
        if(j->enabled && j->encrypted && j->streaming && j->subscribed && j->reports
            && (!j->retry_len || grip.attempt) && now>=j->grip_after)
            ready|=1u<<i;
    }
    if(connected==grip.selected && !grip_screen()){
        if(grip.attempt || ready==grip.selected || now>=grip.deadline)cancel_grip();
        return;
    }
    bool initialized=grip_initialized();
    bool waiting=grip_wait_setup(&grip,initialized);
    bool missing=waiting && ready==GRIP_BOTH && grip_screen() && grip_setup_timeout(&grip,now);
    if(missing || (grip_rebuild_due(&grip,now) &&
       (!grip.attempt || (ready==GRIP_BOTH && grip_screen() && initialized)))){
        printf("REBUILD BOTH %s\n",missing?"SETUP_TIMEOUT":grip.attempt?"NO_FEEDBACK":"LINK_TIMEOUT");
        grip_rebuild(&grip);
        restart_pair(now);
        grip_status();
        return;
    }
    const char *prev=grip_phase();
    // The grip screen is inferred, not readable. Require a late setup
    // query from each selected controller before allowing a single automatic A.
    bool allow_a=auto_a && grip_screen() && initialized;
    if(grip_tick(&grip,connected,waiting?0:ready,now,allow_a)){
        setup_used=true;
        printf("CHORD %s\n",grip_names[grip.selected]);
        grip_status();
    }else if(strcmp(prev,grip_phase()))grip_status();
}
static int install_key(ble_addr_t peer,const uint8_t *ltk){
    struct ble_store_value_sec sec={.peer_addr=peer,.key_size=16,
        .ltk_present=1,.authenticated=1,.sc=1};
    memcpy(sec.ltk,ltk,16);
    return ble_store_write_our_sec(&sec);
}


// NimBLE indexes a peripheral LTK by central address. Bring up one link at
// a time and install that side's key before accepting its connection.
static void next_ad(int64_t now){
    if(host_paused || now<restart_at || now<grip_resume_at)return;
    if(grip.releasing_single && grip_fast_pair(&grip,now) &&
       (ONLINE(&pad[0]) || ONLINE(&pad[1])))return;
    for(int i=0;i<2;i++){
        if(ONLINE(&pad[i]) && !pad[i].encrypted && now-pad[i].connected_at<12000000)return;
    }
    bool free0=pad[0].enabled && !ONLINE(&pad[0]);
    bool free1=pad[1].enabled && !ONLINE(&pad[1]);
    if(wake_until){
        free0=free0 && pad[0].bonded;
        free1=free1 && pad[1].bonded;
    }
    if(adv>=0 && !ble_gap_adv_active())return;
    bool fast=grip_fast_pair(&grip,now);
    if(ble_gap_adv_active()){
        if(adv>=0 && pad[adv].enabled && fast_pair_adv==fast &&
           (!(free0&&free1) || now<rotate_at))return;
        if(ble_gap_adv_stop())return;
        advertising_side=-1;adv=-1;
    }
    if(!free0 && !free1)return;
    int idx=(free0&&free1)?prefer:free1;
    side_t *j=&pad[idx];
    if(!select_identity(j)){puts("identity mismatch");restart_at=now+2000000;return;}
    if(j->bonded){
        int rc=install_key(j->bond.peer,j->bond.key);
        if(rc)printf("%s key load rc=%d\n",j->name,rc);
    }
    uint8_t raw[31]={2,1,6,27,0xff,0x53,5,1,0,3,0x7e,5,0x66,0x20,0,1,0,0,0,0,0,0,0,15};
    if(j->left)raw[12]=0x67;
    if(j->bonded)memcpy(raw+17,j->bond.peer.val,6);
    struct ble_gap_adv_params p={.conn_mode=BLE_GAP_CONN_MODE_UND,
        .disc_mode=BLE_GAP_DISC_MODE_GEN,.itvl_min=48,.itvl_max=96};
    if(wake_until && j->bonded){
        // XD2Joy ADV_OFF_WAKE = manufacturer-specific data byte 11.
        raw[5+11]=0x81;
        p.itvl_min=p.itvl_max=0x20;
    }else if(fast){
        // Short interval, ordinary payload. Never set the console wake flag.
        p.itvl_min=p.itvl_max=0x20;
    }
    int rc=ble_gap_adv_set_data(raw,sizeof raw);
    if(!rc)rc=ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC,
        NULL,BLE_HS_FOREVER,&p,gap,j);
    printf("%s ADV bond=%d rc=%d\n",j->name,j->bonded,rc);
    if(!rc){advertising_side=idx;adv=idx;prefer=1-idx;rotate_at=now+5000000;fast_pair_adv=fast;}
    else restart_at=now+1000000;
}
static int send_packet(side_t *j,uint16_t handle,const void *buf,int len){
    if(ble_att_mtu(j->conn)<len+3) return BLE_HS_EMSGSIZE;
    struct os_mbuf *om=ble_hs_mbuf_from_flat(buf,len);
    return om?ble_gatts_notify_custom(j->conn,handle,om):BLE_HS_ENOMEM;
}

static int challenge(side_t *j,const uint8_t *in,uint8_t *out){
    uint8_t k[16],block[16];
    for(int i=0;i<16;i++){k[i]=j->candidate[15-i];block[i]=in[15-i];}
    esp_aes_context aes;
    esp_aes_init(&aes);
    int rc=esp_aes_setkey(&aes,k,128);
    if(!rc) rc=esp_aes_crypt_ecb(&aes,ESP_AES_ENCRYPT,block,out);
    esp_aes_free(&aes);
    memset(k,0,sizeof k);
    return rc;
}

static void command(side_t *j,const uint8_t *d,int size){
    if(size<25) return;
    const uint8_t *p=d+25;
    int n=size-25;
    uint8_t c=d[17],s=d[20],b[128]={c,1,1,s,0x10,0x78},*v=b+8;
    unsigned len=1;
    #define RESPONSE(data) do {len=sizeof(data);memcpy(v,data,len);} while(0)
    int nfc=-1;
    if(!j->left && j->encrypted && c==1)
        nfc=ami_command(&ami,s,p,n,v,esp_timer_get_time()/1000);
    if(nfc>=0)len=nfc;
    else switch((c<<8)|s){
    case 0x0204:
        if(n>=7){
            uint32_t a=p[4]|(p[5]<<8)|(p[6]<<16);
            len=40; v[0]=p[0];
            #define GET_REGION(table) do { for(unsigned i=0;i<sizeof(table)/sizeof *(table);i++){  \
                if(table[i].addr==a && table[i].len<=120){ \
                    len=table[i].len; \
                    memcpy(v,table[i].data,len); \
                    break; \
                } \
            } } while(0)
            if(j->left) GET_REGION(L_SPI_REGIONS); else GET_REGION(SPI_REGIONS);
            shell_patch(&shell,j->left,a,v,len);
            if(a==0x013000)printf("%s COLORS requested\n",j->name);
        }
        break;
    case 0x1501:
        v[0]=1; v[1]=4; v[2]=1; memcpy(v+3,j->local,6); len=9; break;
    case 0x1504:
        if(n>=17){
            for(int i=0;i<16;i++) j->candidate[i]=p[1+i]^CONTROLLER_PUBKEY[i];
            j->have_key=true;
            v[0]=1;memcpy(v+1,CONTROLLER_PUBKEY,16);len=17;
        }
        break;
    case 0x1502:
        if(n>=17 && j->have_key && !challenge(j,p+1,v+1)){v[0]=1;len=17;}
        break;
    case 0x1503:{
        struct ble_gap_conn_desc desc;
        if(j->have_key && !ble_gap_conn_find(j->conn,&desc)){
            int rc=install_key(desc.peer_id_addr,j->candidate);
            printf("KEY install rc=%d\n",rc);
            if(!rc){j->pending=true;v[0]=1;}
        }
        break;
    }
    case 0x0c02:
        if(!j->left){stream_at=esp_timer_get_time();motion_reset();}
        // Reports start before the console finishes setting up the grip.
        // Use a bounded fallback for hosts that omit the late 01/0c query.
        if(!j->streaming)j->grip_after=esp_timer_get_time()+5000000;
        j->streaming=j->encrypted; j->next_us=0; len=4; break;
    case 0x0c04: len=4; break;
    case 0x1001: if(j->left) RESPONSE(L_RSP_10_01); else RESPONSE(RSP_10_01);break;
    case 0x0801: RESPONSE(RSP_08_01);break;
    case 0x1103: if(j->left) RESPONSE(L_RSP_11_03); else RESPONSE(RSP_11_03);break;
    case 0x1101: if(j->left) RESPONSE(L_RSP_11_01); else RESPONSE(RSP_11_01);break;
    case 0x010c:
        // A second controller can report before the grip screen accepts L+R.
        // Delay only the newly initialized link, never a later manual retry.
        if(j->streaming && !j->setup_query){
            j->setup_query=true;
            // Resume normal reports on both links without waiting out an idle slot.
            if(grip_can_rebuild(&grip) && grip.deadline && grip_initialized())
                pad[0].next_us=pad[1].next_us=0;
            j->shell_wait=SHELL_DELAY;
            int64_t now=esp_timer_get_time();
            j->grip_after=now+grip_setup_delay(&grip,j->left,pad[!j->left].setup_query);
            if(!host_paused && !setup_used && j->enabled && grip_screen() && grip_initialized()){
                setup_used=true;
                if(!grip_active(&grip))grip_arm(&grip,grip.selected,esp_timer_get_time());
            }
        }
        if(j->left) RESPONSE(L_RSP_01_0C); else RESPONSE(RSP_01_0C);break;
    case 0x1601: len=24;break;
    case 0x0a02:
        if(n==4)grip_feedback(&grip,j->left,esp_timer_get_time());
        len=0;break;
    case 0x0907: case 0x0802: case 0x0a08: len=0; break;
    default: break;
    }
    int rc=send_packet(j,rsp,b,len+8);
    if(!rc && nfc>=0)ami_sent(s,v,esp_timer_get_time()/1000);
    if(rc==BLE_HS_ENOMEM && !j->retry_len){j->retry_len=len+8;memcpy(j->retry,b,j->retry_len);}
    printf("%s CMD %02x/%02x in=%d out=%u rc=%d\n",j->name,c,s,n,len,rc);
}

static int access_cb(uint16_t ch,uint16_t ah,struct ble_gatt_access_ctxt *ctx,void *arg){
    side_t *j=by_handle(ch);
    if(!j)return BLE_ATT_ERR_UNLIKELY;
    static unsigned reads;
    if(reads++<80)printf("ATT op=%d h=%04x len=%u\n",ctx->op,ah,OS_MBUF_PKTLEN(ctx->om));
    if(ctx->op==BLE_GATT_ACCESS_OP_READ_CHR){
        const uint8_t cfg[]={cfg2-1,0,cfg2,0,1,1,0};
        int rc=0;
        if(arg==(void*)1) rc=os_mbuf_append(ctx->om,cfg,sizeof cfg);
        if(arg==(void*)3) rc=os_mbuf_append(ctx->om,j->left?left_cfg3:cfg3_value,sizeof cfg3_value);
        if(rc) return BLE_ATT_ERR_INSUFFICIENT_RES;
    }else if(ctx->op==BLE_GATT_ACCESS_OP_WRITE_CHR && ah==cmd && ch==j->conn){
        static uint8_t buf[512];uint16_t len;
        if(ble_hs_mbuf_to_flat(ctx->om,buf,sizeof buf,&len)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        command(j,buf,len);
    }
    return 0;
}
#define DESC(id) { { .uuid=&id.u,.att_flags=BLE_ATT_F_READ|BLE_ATT_F_WRITE,.access_cb=access_cb },{0} }
static struct ble_gatt_dsc_def d1[]=DESC(UUID_DESC_VENDOR),d2[]=DESC(UUID_DESC_VENDOR2);
#define R BLE_GATT_CHR_F_READ
#define W BLE_GATT_CHR_F_WRITE_NO_RSP
#define N BLE_GATT_CHR_F_NOTIFY
#define CH(id,f,h,d,a) {.uuid=&UUID_##id.u,.flags=(f),.access_cb=access_cb,.val_handle=h,.descriptors=d,.arg=(void*)(a)}
static const struct ble_gatt_chr_def config_chars[]={
    CH(CFG1,R,NULL,NULL,1),CH(CFG2,BLE_GATT_CHR_F_WRITE,&cfg2,NULL,0),CH(CFG3,R,NULL,NULL,3),{0}
};
static const struct ble_gatt_chr_def main_chars[]={
    CH(N000A,N|R,NULL,d1,0),CH(RPTHID,N|R,&hid,d1,0),
    CH(W0012,W,NULL,NULL,0),CH(W0014,W,NULL,NULL,0),CH(W0016,W,&cmd,NULL,0),
    CH(W0018,W,NULL,NULL,0),CH(CMDRSP,N,&rsp,d2,0),CH(N001E,N,NULL,d2,0),
    CH(N0022,N,NULL,d2,0),CH(N0026,N|R,NULL,d1,0),CH(W002A,W,NULL,NULL,0),{0}
};
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&UUID_SVC_CFG.u,.characteristics=config_chars},
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&UUID_SVC_MAIN.u,.characteristics=main_chars},{0}
};
#undef R
#undef W
#undef N

static int gap(struct ble_gap_event *e,void *arg){
    side_t *j=arg;
    if(!j)return 0;
    struct ble_gap_conn_desc desc;
    switch(e->type){
    case BLE_GAP_EVENT_CONNECT:
        advertising_side=-1;adv=-1;
        restart_at=esp_timer_get_time()+250000;
        printf("%s CONNECT h=%d rc=%d\n",j->name,e->connect.conn_handle,e->connect.status);
        if(e->connect.status)break;
        j->connected_at=esp_timer_get_time();
        j->conn=e->connect.conn_handle;
        if(host_paused || !j->enabled){ble_gap_terminate(j->conn,BLE_ERR_REM_USER_CONN_TERM);break;}
        if(!ble_gap_conn_find(j->conn,&desc)){
            j->interval=desc.conn_itvl;
            printf("PEER type=%d oui=%02x%02x%02x\n",desc.peer_id_addr.type,desc.peer_id_addr.val[5],desc.peer_id_addr.val[4],desc.peer_id_addr.val[3]);
        }
        j->seq=j->reports=j->dropped=0;
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if(grip_can_rebuild(&grip) && grip.deadline && j->interval==12 &&
           e->disconnect.reason==BLE_HS_HCI_ERR(BLE_ERR_CONN_SPVN_TMO))
            grip.link_timeouts++;
        printf("%s DISCONNECT reason=%d sent=%u\n",j->name,e->disconnect.reason,j->reports);
        j->conn=BLE_HS_CONN_HANDLE_NONE;
        j->grip_after=0;j->setup_query=false;
        if(!ONLINE(&pad[0]) && !ONLINE(&pad[1]))setup_used=false;
        if(grip.attempt)cancel_grip();
        if(!j->left){
            motion_reset();
            if(ami.running)ami_stop("OFFLINE",esp_timer_get_time()/1000);
            ami_reset(&ami);
        }
        j->streaming=j->have_key=j->encrypted=j->pending=j->subscribed=false;j->retry_len=0;j->skipped=0;
        memset(j->candidate,0,sizeof j->candidate);
        clear_input(j);
        restart_at=esp_timer_get_time()+250000;
        if(grip.releasing_single && !ONLINE(&pad[0]) && !ONLINE(&pad[1])){
            if(grip_fast_pair(&grip,esp_timer_get_time()))restart_at=grip_resume_at;
            grip.releasing_single=false;
        }
        break;
    case BLE_GAP_EVENT_CONN_UPDATE:
        if(!ble_gap_conn_find(j->conn,&desc)){
            j->interval=desc.conn_itvl;
            printf("PEER type=%d oui=%02x%02x%02x\n",desc.peer_id_addr.type,desc.peer_id_addr.val[5],desc.peer_id_addr.val[4],desc.peer_id_addr.val[3]);
        }
        printf("INTERVAL %u us rc=%d\n",j->interval*1250,e->conn_update.status);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if(!ble_gap_conn_find(j->conn,&desc)){
            j->encrypted=desc.sec_state.encrypted;
            printf("%s ENCRYPTED %d rc=%d\n",j->name,j->encrypted,e->enc_change.status);
            if(j->encrypted && j->pending){
                j->bond.peer=desc.peer_id_addr;
                memcpy(j->bond.key,j->candidate,16);
                j->bonded=true;j->pending=false;
                if(!host_paused && j->enabled)grip_arm(&grip,grip.selected,esp_timer_get_time());
                esp_err_t rc=nvs_set_blob(nv,j->name,&j->bond,sizeof j->bond);
                if(!rc) rc=nvs_commit(nv);
                printf("SAVE %s\n",esp_err_to_name(rc));
            }
        }
        break;
    case BLE_GAP_EVENT_MTU: printf("MTU %d\n",e->mtu.value);break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if(e->subscribe.attr_handle==hid){
            j->subscribed=e->subscribe.cur_notify;
            if(!j->subscribed)clear_input(j);
        }
        printf("SUB %04x=%d\n",e->subscribe.attr_handle,e->subscribe.cur_notify);break;
    default: break;
    }
    return 0;
}


#include "hid_host.h"
#include "motion_control.h"
#include "console.h"
static void shell_status(void){
    char rgb[2][25];
    for(int i=0;i<2;i++)
        for(int k=0;k<SHELL_PALETTE;k++)
            snprintf(rgb[i]+k*2,3,"%02x",shell.palette[i][k]);
    printf("SHELL charging=%u left=%s right=%s\n",shell.charging,rgb[0],rgb[1]);
}
static void shell_set(const char *arg){
    shell_t next;
    if(!shell_parse(&next,arg)){puts("SHELL_ERR INVALID");return;}
    if(memcmp(&shell,&next,sizeof next)){
        esp_err_t rc=nvs_set_blob(nv,"shell15",&next,sizeof next);
        if(!rc)rc=nvs_commit(nv);
        if(rc){printf("SHELL_ERR %s\n",esp_err_to_name(rc));return;}
        shell=next;
        // The console caches the SPI palette and grip state at connection time.
        if(ONLINE(&pad[0]) || ONLINE(&pad[1])){
            cancel_grip();
            restart_pair(esp_timer_get_time());
        }
    }
    puts("SHELL_OK");
    shell_status();
}
static void edge_status(void){
    for(int i=0;i<2;i++){
        edges_t *q=&pad[i].edges;
        printf("KEYS %c depth=%u queued=%u sent=%u overflow=%u aborted=%u active=%x\n",
            i?'L':'R',q->count+q->inflight,q->queued,q->submitted,q->overflow,q->aborted,q->active);
    }
}
static void status(void){
    edge_status();
    console_status();
    profile_status();
    grip_status();
    bind_status();
    motion_status();
    report_status();
    for(int i=0;i<2;i++){
        side_t *j=&pad[i];
        printf(TWINJOY_MODEL "-%c " TWINJOY_VERSION " adv=%d bond=%d conn=%d h=%d enc=%d stream=%d us=%u sent=%u drop=%u sub=%d paced=%u enabled=%d dual=%u\n",
            i?'L':'R',adv==i && ble_gap_adv_active(),j->bonded,ONLINE(j),j->conn,
            j->encrypted,j->streaming,j->interval*1250,j->reports,j->dropped,j->subscribed,j->skipped,j->enabled,same_peer);
    }
    shell_status();
}
static void input(side_t *j,unsigned buttons,int x,int y,int ms){
    if(!j->streaming || !j->encrypted || !j->subscribed)return;
    if(buttons && j->enabled)cancel_grip();
    if(!j->enabled || host_paused)return;
    if(!edges_add(&j->edges,buttons,esp_timer_get_time()))puts("KEYS_ERR OVERFLOW");
    j->dx=x;j->dy=y;
    j->release_us=esp_timer_get_time()+ms*1000;
}
static void select_grip(uint8_t target,bool persist){
    if(persist && saved_grip!=target){
        esp_err_t rc=nvs_set_u8(nv,"grip",target);
        if(!rc)rc=nvs_commit(nv);
        if(rc){printf("GRIP_ERR %s\n",esp_err_to_name(rc));return;}
        saved_grip=target;
    }
    if(grip.selected!=target){
        console_cancel();
        // A horizontal player assignment can survive L+R while that link
        // stays up. Release the old assignment before advertising the pair.
        bool regroup=persist && target==GRIP_BOTH && grip.selected &&
                     (ONLINE(&pad[0]) || ONLINE(&pad[1]));
        int64_t now=esp_timer_get_time();
        bool pairing=regroup && grip_screen() && pad[0].bonded && pad[1].bonded;
        grip_resume_at=0;
        grip=(grip_t){.selected=target};
        if(pairing)grip_begin_pair(&grip,now);
        else if(persist)grip_arm(&grip,target,now);
        for(int i=0;i<2;i++){
            side_t *j=&pad[i];
            j->enabled=!!(target&(1u<<i));
            clear_input(j);
            observed[i]=0;
            if(!j->enabled && ONLINE(j))ble_gap_terminate(j->conn,BLE_ERR_REM_USER_CONN_TERM);
        }
        if(regroup)restart_pair(now);
        else if(adv>=0 && !pad[adv].enabled && ble_gap_adv_active() && !ble_gap_adv_stop())
            adv=advertising_side=-1;
        restart_at=0;
    }
    grip_status();
}
// TAP uses a single controller snapshot. Validate both sides before enqueueing.
static void tap_command(const char *arg){
    unsigned bits[2];
    if(!tap_masks(arg,bits)){
        puts("TAP_ERR INVALID");return;
    }
    for(int i=0;i<2;i++)if(bits[i]){
        side_t *j=&pad[i];
        if(host_paused || !j->enabled || !j->streaming || !j->encrypted || !j->subscribed){
            puts("TAP_ERR OFFLINE");return;
        }
        if(j->edges.requested || j->edges.count>EDGE_CAP-2){puts("TAP_ERR BUSY");return;}
    }
    cancel_grip();
    int64_t now=esp_timer_get_time();
    for(int i=0;i<2;i++)if(bits[i]){
        edges_add(&pad[i].edges,bits[i],now);
        edges_add(&pad[i].edges,0,now);
    }
    puts("TAP_OK");
}
static void serial_line(const char *line){
    if(!strcmp(line,"KEYS")){edge_status();return;}
    if(!strcmp(line,"KEYS STOP")){
        for(int i=0;i<2;i++){clear_input(&pad[i]);observed[i]=0;}
        return;
    }
    if(!strncmp(line,"TAP",3) && (!line[3] || line[3]==' ')){tap_command(line+3);return;}
    if(!strncmp(line,"HOST",4) && (!line[4] || line[4]==' ')){console_line(line+4);return;}
    if(!strcmp(line,"SHELL")){shell_status();return;}
    if(!strncmp(line,"SHELL ",6)){shell_set(line+6);return;}
    if(!strncmp(line,"AMI",3) && (!line[3] || line[3]==' ')){ami_line(line+3);return;}
    if(!strncmp(line,"AUTO_A ",7)){
        if(strcmp(line+7,"0") && strcmp(line+7,"1")){puts("AUTO_A_ERR INVALID");return;}
        bool on=line[7]=='1';
        if(!on && (grip.confirm_at || grip.a_until || (grip.feedback_until && !grip_can_rebuild(&grip))))cancel_grip();
        if(on!=auto_a){
            esp_err_t rc=nvs_set_u8(nv,"auto_a",on);
            if(!rc)rc=nvs_commit(nv);
            if(rc){printf("AUTO_A_ERR %s\n",esp_err_to_name(rc));grip_status();return;}
            // Enabling during a reconnect must not confirm the old grip.
            if(grip_active(&grip))grip.suppress_a=true;
            auto_a=on;
        }
        printf("AUTO_A_OK %u\n",auto_a);
        grip_status();
        return;
    }
    if(!strncmp(line,"GRIP ",5)){
        for(unsigned i=1;i<=GRIP_BOTH;i++){
            if(!strcmp(line+5,grip_names[i])){select_grip(i,true);return;}
        }
        puts("GRIP_ERR INVALID");return;
    }
    if(!strcmp(line,"REGROUP")){
        if(grip.selected && !grip_active(&grip)){
            grip_arm(&grip,grip.selected,esp_timer_get_time());
            grip_status();
        }
        return;
    }
    if(twin_line(line)||motion_line(line)||hid_line(line))return;
    if(!strcmp(line,"?")){status();return;}
    if(!strcmp(line,"LR")){
        if(pad[0].subscribed && pad[1].subscribed){
            for(int i=0;i<2;i++)input(&pad[i],0x10,0,0,450);
        }else puts("WAIT BOTH");
        return;
    }
    if(!strcmp(line,"SLR") || !strcmp(line,"SLL")){
        input(&pad[line[2]=='L'],0xc000,0,0,450);return;
    }
    // Compatibility commands remain temporary and do not inject buttons.
    const char *legacy[]={"NONE","ONLYR","ONLYL","BOTH"};
    for(unsigned i=0;i<4;i++){
        if(!strcmp(line,legacy[i])){select_grip(i,false);return;}
    }
    unsigned l,r;int lx,ly,rx,ry;
    if(sscanf(line,"D %4x %5d %5d %4x %5d %5d",&l,&lx,&ly,&r,&rx,&ry)==6
        &&abs(lx)<=1500&&abs(ly)<=1500&&abs(rx)<=1500&&abs(ry)<=1500){
        input(&pad[1],l,lx,ly,150);
        input(&pad[0],r,rx,ry,150);
    }else if(sscanf(line,"I %4x %5d %5d",&r,&rx,&ry)==3 && abs(rx)<=1500 && abs(ry)<=1500){
        input(&pad[0],r,rx,ry,150);
    }
}
static void service_side(side_t *j,int64_t now){
    if(j->release_us && now>=j->release_us){
        j->dx=j->dy=0;j->release_us=0;
        if(!edges_add(&j->edges,0,now))puts("KEYS_ERR OVERFLOW");
    }
    edges_tick(&j->edges,now);
    if(j->retry_len && !send_packet(j,rsp,j->retry,j->retry_len)){
        if(!j->left && j->retry[0]==1)ami_sent(j->retry[3],j->retry+8,now/1000);
        j->retry_len=0;
    }
    if(j->streaming && j->encrypted && now>=j->next_us && !j->retry_len){
        if(!report_room()){
            j->skipped++;

            return;
        }
        uint8_t r[63];
        if(j->left){
            memcpy(r,L_REAL_REPORTS[j->seq%L_REPORT_COUNT],sizeof r);
            memcpy(r+14,LEFT_HELD,LEFT_HELD_LEN);
        }else memcpy(r,REAL_REPORTS[mode==MODE_STICK?12+j->seq%(REPORT_COUNT-12):25+j->seq%13],sizeof r);
        int x=j->dx,y=j->dy;uint16_t mask=j->edges.active;
        hid_mix(j->left,&mask,&x,&y,now);
        bool attached=shell_attached(&shell,grip.selected==GRIP_BOTH,j->setup_query,j->shell_wait);
        if(!attached)mask&=~0x0400u;
        if(mask && j->enabled)cancel_grip();
        mask|=grip_buttons(&grip,j->left,now);
        if(!j->enabled){mask=0;x=y=0;}
        if(now-viewed<180000)observed[j->left]|=mask;
        r[0]=j->seq++;r[1]=0x20;r[2]=mask;r[3]=mask>>8;r[4]=attached?1:7;
        uint32_t stick=((j->left?2081:2124)+x)|(((j->left?2088:1960)+y)<<12);
        r[5]=stick;r[6]=stick>>8;r[7]=stick>>16;
        if(j->left||mode==MODE_STICK){
            memset(r+9,0,4);r[13]=0xff;if(!j->left)r[14]=0;
        }else motion_report(r,now);
        uint8_t prev_nfc=ami.scan.state;
        if(!j->left)r[14]=ami_tick(&ami,now/1000);
        int rc=send_packet(j,hid,r,sizeof r);
        if(rc){if(!j->dropped++) printf("REPORT rc=%d\n",rc);}else{
            if(grip_active(&grip)){
                uint8_t prev=grip.submitted;
                // Timestamp each accepted report independently, not the shared tick.
                grip_submitted(&grip,j->left,mask,esp_timer_get_time());
                if(prev!=GRIP_BOTH && grip.submitted==GRIP_BOTH)
                    printf("CHORD_US attempt=%u r_minus_l=%lld\n",grip.attempt,
                        (long long)(grip.submitted_at[0]-grip.submitted_at[1]));
            }
            edges_sent(&j->edges,esp_timer_get_time());
            j->reports++;
            if(!j->left && r[14]!=prev_nfc && r[14]==1 && ami.scan.present)
                ami_event("FOUND",now/1000);
            if(j->setup_query && j->shell_wait)j->shell_wait--;
        }
        unsigned period=j->interval*1250;
        // Reduce only idle HID traffic while the host is still setting up.
        // The BLE connection interval and command replies are unchanged.
        if(grip_pace_idle(&grip,grip_initialized(),grip_screen(),mask,ami.running))
            period=90000;
        j->next_us+=period;
        if(j->next_us<=now)j->next_us=now+period;
    }
}
// Keep partial commands separate if both serial connectors are present.
typedef struct {char line[96];unsigned pos;} serial_input_t;
static void parse_serial(serial_input_t *in,const uint8_t *buf,int count){
    char *line=in->line;
    unsigned pos=in->pos;
    for(int i=0;i<count;i++){
        if(buf[i]=='\n'||buf[i]=='\r'){
            line[pos]=0;
            if(pos) serial_line(line);
            pos=0;
        }else if(pos<sizeof(in->line)-1) line[pos++]=buf[i];
    }
    in->pos=pos;
}
static void input_tick(struct ble_npl_event *ev){
    uint8_t buf[64];
    static serial_input_t usb_input;
    int count=usb_serial_jtag_read_bytes(buf,sizeof buf,0);
    if(count>0)parse_serial(&usb_input,buf,count);
#if TWINJOY_UART
    static serial_input_t uart_input;
    count=uart_read_bytes(UART_NUM_0,buf,sizeof buf,0);
    if(count>0)parse_serial(&uart_input,buf,count);
#endif
    int64_t now=esp_timer_get_time();

    console_tick(now);
    ami_watch(now/1000);
    hid_poll(now);
    service_grip(now);
    static unsigned first;
    first^=1;
    service_side(&pad[first],now);
    service_side(&pad[1-first],now);
    if((!ONLINE(&pad[0]) || !ONLINE(&pad[1])) && now>=hold_until && !hid_busy())next_ad(now);
    ble_npl_callout_reset(&tick,pad[0].streaming||pad[1].streaming?1:10);
}
static void sync_cb(void){
    ESP_ERROR_CHECK(ble_hs_id_copy_addr(BLE_ADDR_PUBLIC,pad[0].local,NULL));
    memcpy(pad[1].local,pad[0].local,6);
    prefer=1;
    pad[1].local[0]^=0x40;

    motion_load();
    ami_load();
    hid_init();
    // Give the first USB setup a head start on a fresh board.
    restart_at=(!pad[0].bonded && !pad[1].bonded)?esp_timer_get_time()+6000000:0;
    if(!hold_until)next_ad(esp_timer_get_time());
    status();
    ble_npl_callout_reset(&tick,10);
}
static void host_task(void *arg){
    nimble_port_run();
    nimble_port_freertos_deinit();
}
void app_main(void){
    setvbuf(stdout,NULL,_IONBF,0);
#if TWINJOY_UART
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0,1024,4096,0,NULL,0));
    uart_vfs_dev_use_driver(UART_NUM_0);
#endif
    usb_serial_jtag_driver_config_t usb={.tx_buffer_size=4096,.rx_buffer_size=1024};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
    usb_serial_jtag_vfs_use_driver();
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_open("xd2joy",NVS_READWRITE,&nv));
    size_t shell_size=sizeof shell;
    if(nvs_get_blob(nv,"shell15",&shell,&shell_size)!=ESP_OK ||
       shell_size!=sizeof shell || shell.charging>1){
        shell.charging=0;
        memcpy(shell.palette[0],L_SPI_013000+SHELL_COLOR_OFFSET,SHELL_PALETTE);
        memcpy(shell.palette[1],SPI_013000+SHELL_COLOR_OFFSET,SHELL_PALETTE);
    }
    uint8_t stored;
    if(nvs_get_u8(nv,"auto_a",&stored)==ESP_OK)auto_a=stored==1;
    if(nvs_get_u8(nv,"grip",&stored)==ESP_OK && stored>=1 && stored<=GRIP_BOTH)
        grip.selected=saved_grip=stored;
    for(int i=0;i<2;i++){
        pad[i].enabled=!!(saved_grip&(1u<<i));
        side_t *j=&pad[i]; size_t n=sizeof j->bond;
        j->bonded=nvs_get_blob(nv,j->name,&j->bond,&n)==ESP_OK && n==sizeof j->bond;
    }
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac,ESP_MAC_BT));
    mac[0]=0xb8;mac[1]=0x68;mac[2]=0x70;
    ESP_ERROR_CHECK(esp_iface_mac_addr_set(mac,ESP_MAC_BT));
    ESP_ERROR_CHECK(nimble_port_init());
    printf("MTU pref rc=%d\n",ble_att_set_preferred_mtu(512));
    ble_hs_cfg.sync_cb=sync_cb;
    ble_hs_cfg.sm_bonding=1;
    ble_hs_cfg.sm_sc=1;
    ble_hs_cfg.sm_our_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb=ble_store_util_status_rr;
    ble_store_config_init();
    ESP_ERROR_CHECK(ble_gatts_count_cfg(services));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(services));
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_npl_callout_init(&tick,nimble_port_get_dflt_eventq(),input_tick,NULL);
    nimble_port_freertos_init(host_task);
}
