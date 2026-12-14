// SPDX-License-Identifier: GPL-3.0-only
// ESP32-C3 port of desktopsetup/XD2Joy 38e3a59, dual experimental, Dec 2026.
#include <stdio.h>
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
static const uint8_t left_cfg3[]={0x35,0xdc,0xdf,0xec,0xfc,0x92,0xee,0x19};
typedef struct {
    bool left,enabled;
    const char *name;
    uint8_t local[6];
    struct {ble_addr_t peer;uint8_t key[16];} bond;
    uint16_t conn;
    bool bonded,encrypted,pending,subscribed,have_key,streaming;
    uint8_t candidate[16],retry[128];
    int retry_len;
    unsigned skipped,seq,reports,dropped,interval;
    int64_t next_us,release_us,connected_at;
    uint16_t keys;
    int dx,dy;
} side_t;
static side_t pad[2]={
    {.name="right",.enabled=true,.conn=BLE_HS_CONN_HANDLE_NONE},
    {.name="left",.left=true,.enabled=true,.conn=BLE_HS_CONN_HANDLE_NONE}
};
#define ONLINE(j) ((j)->conn!=BLE_HS_CONN_HANDLE_NONE)
static side_t *by_handle(uint16_t h){
    for(int i=0;i<2;i++) if(ONLINE(&pad[i]) && pad[i].conn==h)return &pad[i];
    return NULL;
}
void ble_store_config_init(void);
static struct ble_npl_callout tick;
static uint16_t hid,rsp,cmd,cfg2;
static nvs_handle_t nv;
static int gap(struct ble_gap_event *e,void *arg);
static int adv=-1,prefer=0;
static int64_t rotate_at,restart_at;
// The stock C3 link manager indexes an existing connection by peer alone.
// Match the pair (local controller, peer) for two bonded identities only.
static volatile int advertising_side=-1;
static volatile unsigned same_peer;
extern bool __real_r_llm_is_dev_connected(const uint8_t *addr, uint8_t type);
bool __wrap_r_llm_is_dev_connected(const uint8_t *addr, uint8_t type){
    bool found=__real_r_llm_is_dev_connected(addr,type);
    int i=advertising_side;
    if(found && i>=0 && i<2){
        side_t *other=&pad[1-i],*target=&pad[i];
        if(ONLINE(other) && other->encrypted && other->bonded && !ONLINE(target)
            && target->enabled && ((other->bond.peer.type^type)&1)==0
            && memcmp(other->bond.peer.val,addr,6)==0
            && memcmp(other->local,target->local,6)!=0){
            same_peer++;
            return false;
        }
    }
    return found;
}
static int install_key(ble_addr_t peer,const uint8_t *ltk){
    struct ble_store_value_sec sec={.peer_addr=peer,.key_size=16,
        .ltk_present=1,.authenticated=1,.sc=1};
    memcpy(sec.ltk,ltk,16);
    return ble_store_write_our_sec(&sec);
}


// NimBLE indexes a peripheral LTK by central address. Bring up one link at
// a time and install that side's key before accepting its connection.
#include "esp_idf_version.h"
#if !CONFIG_IDF_TARGET_ESP32C3 || ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(6,1,1)
#error This experimental adapter is specific to C3 IDF 6.1.1
#endif
// C3 IDF 6.1.1 BTDM: HCI Read BD_ADDR returns the six bytes at offset 12.
// Switch one byte only while advertising is stopped. Check the entire
// current identity first. Both the controller state and change are volatile.
extern uint8_t *p_llm_env;
static bool select_identity(side_t *j){
    if(!p_llm_env || ble_gap_adv_active())return false;
    uint8_t *addr=p_llm_env+12;
    if(memcmp(addr,pad[0].local,6) && memcmp(addr,pad[1].local,6))return false;
    addr[0]=j->local[0];
    return true;
}
static void next_ad(int64_t now){
    if(now<restart_at)return;
    for(int i=0;i<2;i++){
        if(ONLINE(&pad[i]) && !pad[i].encrypted && now-pad[i].connected_at<12000000)return;
    }
    bool free0=pad[0].enabled && !ONLINE(&pad[0]);
    bool free1=pad[1].enabled && !ONLINE(&pad[1]);
    if(adv>=0 && !ble_gap_adv_active())return;
    if(ble_gap_adv_active()){
        if(adv>=0 && pad[adv].enabled && (!(free0&&free1) || now<rotate_at))return;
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
    int rc=ble_gap_adv_set_data(raw,sizeof raw);
    if(!rc)rc=ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC,
        NULL,BLE_HS_FOREVER,&p,gap,j);
    printf("%s ADV bond=%d rc=%d\n",j->name,j->bonded,rc);
    if(!rc){advertising_side=idx;adv=idx;prefer=1-idx;rotate_at=now+5000000;}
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
    switch((c<<8)|s){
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
    case 0x0c02: if(!j->left){stream_at=esp_timer_get_time();motion_reset();} j->streaming=j->encrypted; j->next_us=0; len=4; break;
    case 0x0c04: len=4; break;
    case 0x1001: if(j->left) RESPONSE(L_RSP_10_01); else RESPONSE(RSP_10_01);break;
    case 0x0801: RESPONSE(RSP_08_01);break;
    case 0x1103: if(j->left) RESPONSE(L_RSP_11_03); else RESPONSE(RSP_11_03);break;
    case 0x1101: if(j->left) RESPONSE(L_RSP_11_01); else RESPONSE(RSP_11_01);break;
    case 0x010c: if(j->left) RESPONSE(L_RSP_01_0C); else RESPONSE(RSP_01_0C);break;
    case 0x1601: len=24;break;
    case 0x0907: case 0x0802: case 0x0a02: case 0x0a08: len=0; break;
    default: break;
    }
    int rc=send_packet(j,rsp,b,len+8);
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
        uint8_t buf[256];uint16_t len;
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
        if(!ble_gap_conn_find(j->conn,&desc)){
            j->interval=desc.conn_itvl;
            printf("PEER type=%d oui=%02x%02x%02x\n",desc.peer_id_addr.type,desc.peer_id_addr.val[5],desc.peer_id_addr.val[4],desc.peer_id_addr.val[3]);
        }
        j->seq=j->reports=j->dropped=0;
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        printf("%s DISCONNECT reason=%d sent=%u\n",j->name,e->disconnect.reason,j->reports);
        j->conn=BLE_HS_CONN_HANDLE_NONE;
        if(!j->left)motion_reset();
        j->streaming=j->have_key=j->encrypted=j->pending=j->subscribed=false;j->retry_len=0;j->skipped=0;
        memset(j->candidate,0,sizeof j->candidate);
        j->keys=j->dx=j->dy=0;
        restart_at=esp_timer_get_time()+250000;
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
                esp_err_t rc=nvs_set_blob(nv,j->name,&j->bond,sizeof j->bond);
                if(!rc) rc=nvs_commit(nv);
                printf("SAVE %s\n",esp_err_to_name(rc));
            }
        }
        break;
    case BLE_GAP_EVENT_MTU: printf("MTU %d\n",e->mtu.value);break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if(e->subscribe.attr_handle==hid) j->subscribed=e->subscribe.cur_notify;
        printf("SUB %04x=%d\n",e->subscribe.attr_handle,e->subscribe.cur_notify);break;
    default: break;
    }
    return 0;
}


#include "hid_host.h"
#include "motion_control.h"
static void status(void){
    bind_status();
    motion_status();
    report_status();
    for(int i=0;i<2;i++){
        side_t *j=&pad[i];
        printf("C3-%c v1.1 adv=%d bond=%d conn=%d h=%d enc=%d stream=%d us=%u sent=%u drop=%u sub=%d paced=%u enabled=%d dual=%u\n",
            i?'L':'R',adv==i && ble_gap_adv_active(),j->bonded,ONLINE(j),j->conn,
            j->encrypted,j->streaming,j->interval*1250,j->reports,j->dropped,j->subscribed,j->skipped,j->enabled,same_peer);
    }
}
static void input(side_t *j,unsigned buttons,int x,int y,int ms){
    if(!j->streaming || !j->encrypted || !j->subscribed)return;
    j->keys=buttons;j->dx=x;j->dy=y;
    j->release_us=esp_timer_get_time()+ms*1000;
}
static void serial_line(const char *line){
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
    if(!strcmp(line,"BOTH"))restart_at=0;
    if(!strcmp(line,"ONLYR")||!strcmp(line,"ONLYL")||!strcmp(line,"NONE")||!strcmp(line,"BOTH")){
        for(int i=0;i<2;i++){
            side_t *j=&pad[i];
            j->enabled=line[0]=='B'||(line[0]=='O'&&line[4]==(i?'L':'R'));
            if(!j->enabled && ONLINE(j))ble_gap_terminate(j->conn,BLE_ERR_REM_USER_CONN_TERM);
        }
        return;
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
    if(now>=j->release_us) j->keys=j->dx=j->dy=0;
    if(j->retry_len && !send_packet(j,rsp,j->retry,j->retry_len))j->retry_len=0;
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
        int x=j->dx,y=j->dy;uint16_t mask=j->keys;
        hid_mix(j->left,&mask,&x,&y,now);
        if(now-viewed<180000)observed[j->left]|=mask;
        r[0]=j->seq++;r[1]=0x20;r[2]=mask;r[3]=mask>>8;r[4]=7;
        uint32_t stick=((j->left?2081:2124)+x)|(((j->left?2088:1960)+y)<<12);
        r[5]=stick;r[6]=stick>>8;r[7]=stick>>16;
        if(j->left||mode==MODE_STICK){
            memset(r+9,0,4);r[13]=0xff;if(!j->left)r[14]=0;
        }else motion_report(r,now);
        int rc=send_packet(j,hid,r,sizeof r);
        if(rc){if(!j->dropped++) printf("REPORT rc=%d\n",rc);}else j->reports++;
        unsigned period=j->interval*1250;
        j->next_us+=period;
        if(j->next_us<=now)j->next_us=now+period;
    }
}
static void input_tick(struct ble_npl_event *ev){
    static char line[96];
    static unsigned pos;
    uint8_t buf[64];
    int count=usb_serial_jtag_read_bytes(buf,sizeof buf,0);
    for(int i=0;i<count;i++){
        if(buf[i]=='\n'||buf[i]=='\r'){
            line[pos]=0;
            if(pos) serial_line(line);
            pos=0;
        }else if(pos<sizeof(line)-1) line[pos++]=buf[i];
    }
    int64_t now=esp_timer_get_time();

    hid_poll(now);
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
    hid_init();
    restart_at=0;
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
    usb_serial_jtag_driver_config_t usb={.tx_buffer_size=4096,.rx_buffer_size=1024};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
    usb_serial_jtag_vfs_use_driver();
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_open("xd2joy",NVS_READWRITE,&nv));
    for(int i=0;i<2;i++){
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
