// SPDX-License-Identifier: GPL-3.0-only
// HID over GATT central. All state is owned by the NimBLE host task.
#include "host/ble_sm.h"
#include "host/ble_hs_adv.h"
#include "esp_random.h"
#include "hid_map.h"
#define MAX_IN 12
#define MAX_SCAN 24
#define NO_LINK BLE_HS_CONN_HANDLE_NONE
typedef struct {
    uint16_t value,end,ccc,ref;
    uint8_t id,type,buttons,mods,keys[6];
    bool subscribed;
} endpoint_t;
typedef struct {
    uint16_t h,start,end,map;
    bool busy,secured,ready;
    int64_t deadline,battery_at;
    uint8_t battery_plus_one;
    unsigned packets,invalid;
    uint8_t count,cur,nrep,nsub;
    endpoint_t in[MAX_IN];
    struct hm_report desc[HM_REPORTS];
    uint8_t bytes[1024];
    uint16_t used;
    int mx,my,wheel;
    int64_t until,wheel_until;
} link_t;
typedef struct {
    char role;
    const char *store;
    bool saved,manual;
    ble_addr_t peer;
    int64_t retry;
    link_t link;
} peripheral_t;
static peripheral_t dev[2]={
    {.role='K',.store="kbd",.link.h=NO_LINK},
    {.role='M',.store="mouse",.link.h=NO_LINK}
};
typedef struct {ble_addr_t a; char name[38]; int rssi; unsigned appearance; bool hid,listed,named;} scan_t;
static scan_t found[MAX_SCAN];
static int found_n, gain=44;
static bool listing,muted;
static int64_t next_scan,manual_until;
// Start central connections before the console requests 5 ms events.
// If the link manager rejects a new link for lack of scheduler slots,
// postpone both console advertisements until the HID procedure finishes.
static peripheral_t *waiting;
static ble_addr_t waiting_addr;
static bool waiting_manual;
static int64_t resume_at, hold_until, last_release;
static bool saved_peer(peripheral_t *d,const ble_addr_t *a){
    if(!memcmp(a->val,d->peer.val,6) && !((a->type^d->peer.type)&1))return true;
    if(a->type!=BLE_ADDR_RANDOM || (a->val[5]&0xc0)!=0x40)return false;
    struct ble_store_key_sec key={.peer_addr=d->peer};
    struct ble_store_value_sec sec;
    if(ble_store_read_peer_sec(&key,&sec)||!sec.irk_present)return false;
    uint8_t block[16]={0},out[16],k[16];
    for(int i=0;i<16;i++)k[i]=sec.irk[15-i];
    for(int i=0;i<3;i++)block[15-i]=a->val[3+i];
    esp_aes_context ctx;
    esp_aes_init(&ctx);
    int rc=esp_aes_setkey(&ctx,k,128);
    if(!rc)rc=esp_aes_crypt_ecb(&ctx,ESP_AES_ENCRYPT,block,out);
    esp_aes_free(&ctx);
    return !rc && out[15]==a->val[0] && out[14]==a->val[1] && out[13]==a->val[2];
}
static int periph_event(struct ble_gap_event *e,void *arg);
static void report_status(void){
    for(int i=0;i<2;i++){
        peripheral_t *d=dev+i;link_t *l=&d->link;
        printf("HID-%c saved=%d conn=%d enc=%d ready=%d sub=%d rx=%u bad=%u muted=%d gain=%d busy=%d battery=%d\n",
            d->role,d->saved,l->h!=NO_LINK,l->secured,l->ready,l->nsub,l->packets,l->invalid,muted,gain,l->busy,(int)l->battery_plus_one-1);
    }
}
static int bound(int v){return v>1350?1350:v< -1350?-1350:v;}
// Preserve v1.0 wire IDs. 0 = default, 21 = disabled, 22/23 = left SL/SR.
enum { LEGACY_INPUTS=27, RAIL_INPUTS=29, KEY_INPUTS=25, INPUTS=7+KEY_INPUTS,
       LEFT_SL=22, LEFT_SR=23, CAPTURE=24, BACK_L=25, BACK_R=26 };
static uint8_t binds[INPUTS];
static uint16_t observed[2];
static int64_t viewed;
static const uint16_t masks[BACK_R]={8,1,4,2,16,32,64,128,2,1,8,4,16,32,64,128,32768,16384,256,4096,0,0x8000,0x4000,0x100,0x400,0x400};
static const uint8_t usages[KEY_INPUTS]={82,81,80,79,21,0,42,10,13,14,24,12,20,8,40,9,29,27,11,6,25,5,19,17,16}; // V, B, P, N, M
static void mapped(int src,bool left,uint16_t *buttons){
    int dest=binds[src];
    if(!dest){
        if(src<7){
            static const uint8_t defaults[]={14,13,16,10,9,11,12};
            dest=defaults[src];
            if(src<2 && mode==MODE_MOUSE && swap_mouse)dest=13+src;
        }else dest=src-6+(src>=LEGACY_INPUTS);
    }
    if(dest>=1 && dest<=BACK_R && left==(dest<=8 || (dest>=LEFT_SL && dest<=BACK_L)))
        *buttons|=masks[dest-1];
}
static void hid_mix(bool left,uint16_t *buttons,int *x,int *y,int64_t now){
    if(muted)return;
    int a=0,b=0;
    for(int i=0;i<2;i++){
        link_t *l=&dev[i].link;
        if(!l->ready || !l->secured)continue;
        for(int k=0;k<l->count;k++){
            endpoint_t *in=l->in+k;
            if(in->mods&0x22)mapped(12,left,buttons);
            for(int u=0;u<6;u++){
                uint8_t key=in->keys[u];
                if(!key)continue;
                if(left){
                    if(key==26)b+=1200;
                    if(key==22)b-=1200;
                    if(key==4)a-=1200;
                    if(key==7)a+=1200;
                }
                for(int t=0;t<KEY_INPUTS;t++)if(usages[t]==key)mapped(7+t,left,buttons);
            }
            for(int t=0;t<5;t++)if(in->buttons&(1<<t))mapped(t,left,buttons);
        }
        if(!left && mode==MODE_STICK && now<l->until){a+=l->mx;b+=l->my;}
        if(now<l->wheel_until)mapped(l->wheel>0?5:6,left,buttons);
    }
    if(a)*x=bound(a);
    if(b)*y=bound(b);
}
static void bind_status(void){
    char buf[2*INPUTS+1];
    for(int i=0;i<INPUTS;i++)snprintf(buf+2*i,3,"%02x",binds[i]);
    printf("BIND %s\n",buf);
}
static bool twin_line(const char *line){
    if(!strcmp(line,"VIEW")){
        int64_t now=esp_timer_get_time();
        int x[2]={0},y[2]={0};uint16_t key[2]={0};
        for(int i=0;i<2;i++){
            if(now<pad[i].release_us && pad[i].streaming){
                key[i]=pad[i].keys;x[i]=pad[i].dx;y[i]=pad[i].dy;
            }
            hid_mix(i==1,key+i,x+i,y+i,now);
            if(now-viewed<180000)key[i]|=observed[i];
            if(!shell_attached(&shell,grip.selected==GRIP_BOTH,pad[i].setup_query,pad[i].shell_wait))
                key[i]&=~0x0400u;
            key[i]|=grip_buttons(&grip,i,now);
            if(!pad[i].enabled){key[i]=0;x[i]=y[i]=0;}
            observed[i]=0;
        }
        viewed=now;
        bool rot=mode==MODE_GYRO && jm_live;
        printf("VIEW %u %d %d %u %d %d %d %d %d %d %d %d\n",
          key[1],x[1],y[1],key[0],x[0],y[0],
          rot?-last_rate_x:last_x,rot?-last_rate_y:last_y,
          rot?(int)(jm_t[0]>>15):32768,rot?(int)(jm_t[1]>>15):0,
          rot?(int)(jm_t[2]>>15):0,rot?(int)(jm_t[3]>>15):0);
    }else if(!strcmp(line,"BIND"))bind_status();
    else if(!strncmp(line,"BIND ",5)){
        uint8_t tmp[INPUTS];
        size_t len=strlen(line+5);
        if((len!=2*INPUTS && len!=2*RAIL_INPUTS && len!=2*LEGACY_INPUTS) ||
           strspn(line+5,"0123456789abcdefABCDEF")!=len){
            puts("BIND_ERR length");return true;
        }
        memcpy(tmp,binds,sizeof tmp); // Preserve inputs absent from older clients.
        for(size_t i=0;i<len/2;i++){
            unsigned b;
            if(sscanf(line+5+2*i,"%2x",&b)!=1||b>BACK_R){puts("BIND_ERR range");return true;}
            tmp[i]=b;
        }
        memcpy(binds,tmp,sizeof binds);bind_status();
    }else return false;
    return true;
}
static void decode(peripheral_t *d,uint16_t handle,struct os_mbuf *om){
    link_t *l=&d->link;
    if(!l->secured||muted)return;
    endpoint_t *in=NULL;
    for(int i=0;i<l->count;i++)if(l->in[i].value==handle)in=&l->in[i];
    if(!in)return;
    uint8_t raw[96];uint16_t len=0;
    if(ble_hs_mbuf_to_flat(om,raw,sizeof raw,&len)||!len){l->invalid++;return;}
    uint8_t *p=raw;
    struct hm_report *r=NULL;
    for(int i=0;i<l->nrep;i++)if(l->desc[i].id==in->id){r=l->desc+i;break;}
    if(r && len==hm_bytes(r)+1 && raw[0]==r->id){p++;len--;}
    if(!r || hm_bytes(r)!=len){
        unsigned idx=hm_by_len(l->desc,l->nrep,len);
        if(idx!=HM_UNBOUND)r=l->desc+idx;
        else if(r && len<hm_bytes(r))r=NULL;
    }
    bool ok=false;int16_t x=0,y=0;int8_t wheel=0;uint8_t btn=0,flags=0;
    if(r){
        if(hm_has_kbd(r))ok=hm_kbd_decode(r,p,len,&in->mods,in->keys);
        if(hm_has_ptr(r))flags=hm_mouse_decode(r,p,len,&x,&y,&wheel,&btn);
        if(!hm_has_ptr(r)&&!hm_has_kbd(r))return;
    }else if(!l->nrep){
        if(d->role=='K')ok=kbd_decode_len(p,len,&in->mods,in->keys);
        else if(mouse_decode_len(p,len,&x,&y,&wheel,&btn))flags=7;
    }
    if(!ok&&!flags){l->invalid++;return;}
    l->packets++;
    int64_t now=esp_timer_get_time();
    if(flags&HM_BTN)in->buttons=btn;
    if((flags&HM_XY)&&(x||y)){
        if(pad[0].streaming && pad[0].subscribed)motion_input(x,y,now);
        l->mx=bound(x*gain);l->my=bound(-y*gain);l->until=now+24000;
    }
    if((flags&HM_WHEEL)&&wheel){l->wheel=wheel;l->wheel_until=now+65000;}
}
static void failed(peripheral_t *d,const char *stage,int rc){
    link_t *l=&d->link;
    printf("HID %c %s rc=%d\n",d->role,stage,rc);
    d->retry=esp_timer_get_time()+6000000;
    l->ready=false;l->busy=false;
    if(l->h!=NO_LINK)ble_gap_terminate(l->h,BLE_ERR_REM_USER_CONN_TERM);
}
static void next_ep(peripheral_t *d);
static int written(uint16_t h,const struct ble_gatt_error *err,struct ble_gatt_attr *at,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    if(l->h!=h||!l->busy||l->cur>=l->count)return 0;
    endpoint_t *in=&l->in[l->cur++];
    if(!err->status){in->subscribed=true;l->nsub++;}
    printf("HID %c subscribe id=%d value=%d rc=%d\n",d->role,in->id,in->value,err->status);
    next_ep(d);return 0;
}
static void subscribe_ep(peripheral_t *d){
    link_t *l=&d->link;endpoint_t *in=&l->in[l->cur];
    if(in->ccc && (!in->type || in->type==1)){
        uint8_t yes[]={1,0};
        int rc=ble_gattc_write_flat(l->h,in->ccc,yes,2,written,d);
        if(!rc)return;
        printf("HID %c ccc rc=%d\n",d->role,rc);
    }
    l->cur++;next_ep(d);
}
static int ref_read(uint16_t h,const struct ble_gatt_error *e,struct ble_gatt_attr *at,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    if(l->h!=h||!l->busy||l->cur>=l->count)return 0;
    uint8_t v[2];
    if(!e->status&&at&&!os_mbuf_copydata(at->om,0,2,v)){
        l->in[l->cur].id=v[0];l->in[l->cur].type=v[1];
    }
    subscribe_ep(d);return 0;
}
static int dsc_cb(uint16_t h,const struct ble_gatt_error *e,uint16_t value,const struct ble_gatt_dsc *ds,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    if(l->h!=h||!l->busy||l->cur>=l->count)return 0;
    endpoint_t *in=&l->in[l->cur];
    if(!e->status){
        uint16_t uuid=ble_uuid_u16(&ds->uuid.u);
        if(uuid==0x2902)in->ccc=ds->handle;
        if(uuid==0x2908)in->ref=ds->handle;
        return 0;
    }
    if(in->ref && !ble_gattc_read(h,in->ref,ref_read,d))return 0;
    subscribe_ep(d);return 0;
}
static void next_ep(peripheral_t *d){
    link_t *l=&d->link;
    while(l->cur<l->count){
        endpoint_t *in=&l->in[l->cur];
        if(in->end>in->value&&!ble_gattc_disc_all_dscs(l->h,in->value,in->end,dsc_cb,d))return;
        l->cur++;
    }
    if(!l->nsub){failed(d,"no input subscriptions",-1);return;}
    struct ble_gap_conn_desc desc;
    if(!ble_gap_conn_find(l->h,&desc)){
        d->peer=desc.peer_id_addr;
        esp_err_t rc=nvs_set_blob(nv,d->store,&d->peer,sizeof d->peer);
        if(!rc)rc=nvs_commit(nv);
        d->saved=!rc;
    }
    l->ready=true;l->busy=false;
    printf("HID %c READY sub=%u saved=%d\n",d->role,l->nsub,d->saved);
}

static int map_cb(uint16_t h,const struct ble_gatt_error *e,struct ble_gatt_attr *at,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    if(h!=l->h||!l->busy)return 0;
    if(!e->status&&at){
        unsigned len=OS_MBUF_PKTLEN(at->om);
        if(l->used+len<=sizeof l->bytes && !os_mbuf_copydata(at->om,0,len,l->bytes+l->used))l->used+=len;
        return 0;
    }
    l->nrep=hm_parse(l->bytes,l->used,l->desc,HM_REPORTS);
    printf("HID %c map=%u layouts=%d inputs=%d rc=%d\n",d->role,l->used,l->nrep,l->count,e->status);
    next_ep(d);return 0;
}
static int chr_cb(uint16_t h,const struct ble_gatt_error *e,const struct ble_gatt_chr *ch,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    if(h!=l->h||!l->busy)return 0;
    if(!e->status){
        if(l->count && !l->in[l->count-1].end)l->in[l->count-1].end=ch->def_handle-1;
        uint16_t u=ble_uuid_u16(&ch->uuid.u);
        if(u==0x2a4b)l->map=ch->val_handle;
        if(u==0x2a4d && (ch->properties&0x10) && l->count<MAX_IN)
            l->in[l->count++].value=ch->val_handle;
        return 0;
    }
    if(!l->count){failed(d,"no 2a4d",e->status);return 0;}
    if(!l->in[l->count-1].end)l->in[l->count-1].end=l->end;
    if(l->map && !ble_gattc_read_long(h,l->map,0,map_cb,d))return 0;
    next_ep(d);return 0;
}
static int svc_cb(uint16_t h,const struct ble_gatt_error *e,const struct ble_gatt_svc *sv,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    if(h!=l->h||!l->busy)return 0;
    if(!e->status){if(!l->start){l->start=sv->start_handle;l->end=sv->end_handle;}return 0;}
    if(!l->start){failed(d,"no HID service",e->status);return 0;}
    int rc=ble_gattc_disc_all_chrs(h,l->start,l->end,chr_cb,d);
    if(rc)failed(d,"characteristics",rc);
    return 0;
}
static void discover(peripheral_t *d){
    link_t *l=&d->link;
    if(l->secured)return;
    l->secured=true;
    l->deadline=esp_timer_get_time()+25000000;
    int rc=ble_gattc_disc_svc_by_uuid(l->h,BLE_UUID16_DECLARE(0x1812),svc_cb,d);
    if(rc)failed(d,"discovery",rc);
}
static int periph_event(struct ble_gap_event *e,void *arg){
    peripheral_t *d=arg;link_t *l=&d->link;
    struct ble_gap_conn_desc desc;
    switch(e->type){
    case BLE_GAP_EVENT_CONNECT:{
        printf("HID %c connect rc=%d\n",d->role,e->connect.status);
        if(e->connect.status){failed(d,"link",e->connect.status);break;}
        l->h=e->connect.conn_handle;
        l->deadline=esp_timer_get_time()+45000000;
        int rc=ble_gap_security_initiate(l->h);
        if(rc && rc!=BLE_HS_EALREADY)failed(d,"security",rc);
        break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:{
        struct ble_sm_io io={.action=e->passkey.params.action};
        if(io.action==BLE_SM_IOACT_DISP){
            io.passkey=esp_random()%1000000;
            printf("HID %c PASSKEY %06u\n",d->role,(unsigned)io.passkey);
            int rc=ble_sm_inject_io(l->h,&io);
            if(rc)failed(d,"display",rc);
        }else if(io.action!=BLE_SM_IOACT_NONE)failed(d,"unsupported pairing action",io.action);
        break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        if(d->manual && !ble_gap_conn_find(l->h,&desc)){
            ble_store_util_delete_peer(&desc.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if(e->enc_change.status || ble_gap_conn_find(l->h,&desc) || !desc.sec_state.encrypted)
            failed(d,"encryption",e->enc_change.status);
        else if(l->busy)discover(d);
        break;
    case BLE_GAP_EVENT_NOTIFY_RX:
        if(e->notify_rx.conn_handle==l->h)decode(d,e->notify_rx.attr_handle,e->notify_rx.om);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if(d->role=='M')motion_reset();
        printf("HID %c disconnect reason=%d\n",d->role,e->disconnect.reason);
        memset(l,0,sizeof *l);l->h=NO_LINK;d->manual=false;
        d->retry=esp_timer_get_time()+2000000;
        break;
    default:break;
    }
    return 0;
}
static bool hid_busy(void){
    return waiting || dev[0].link.busy || dev[1].link.busy || ble_gap_conn_active();
}
static void start_link(peripheral_t *d,const ble_addr_t *addr,bool manual){
    if(hid_busy()||d->link.h!=NO_LINK){puts("HID busy");return;}
    if(ble_gap_disc_active())ble_gap_disc_cancel();
    listing=false;
    d->manual=manual;
    memset(&d->link,0,sizeof d->link);
    d->link.h=NO_LINK;
    d->link.busy=true;d->link.deadline=esp_timer_get_time()+16000000;
    ble_hs_cfg.sm_io_cap=d->role=='K'?BLE_SM_IO_CAP_DISP_ONLY:BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_mitm=d->role=='K';
    struct ble_gap_conn_params cp={.scan_itvl=48,.scan_window=32,.itvl_min=12,.itvl_max=24,
        .supervision_timeout=400,.min_ce_len=0,.max_ce_len=0};
    int rc=ble_gap_connect(BLE_OWN_ADDR_RANDOM,addr,10000,&cp,periph_event,d);
    printf("HID %c connecting rc=%d manual=%d\n",d->role,rc,manual);
    if(rc==525 && (ONLINE(&pad[0])||ONLINE(&pad[1])) && (manual || !last_release || esp_timer_get_time()-last_release>60000000)){
        last_release=esp_timer_get_time();
        waiting=d;waiting_addr=*addr;waiting_manual=manual;
        d->link.busy=false;
        resume_at=last_release+400000;
        hold_until=last_release+3000000;
        if(ble_gap_adv_active()){ble_gap_adv_stop();adv=advertising_side=-1;}
        for(int i=0;i<2;i++)if(ONLINE(&pad[i]))ble_gap_terminate(pad[i].conn,BLE_ERR_REM_USER_CONN_TERM);
        puts("HID rescheduling console");
    }else if(rc)failed(d,"init",rc);
}
static int scan_event(struct ble_gap_event *e,void *arg){
    if(e->type==BLE_GAP_EVENT_DISC_COMPLETE){
        if(listing)puts("HID SCAN END");
        listing=false;next_scan=esp_timer_get_time()+3000000;
    }
    if(e->type!=BLE_GAP_EVENT_DISC)return 0;
    ble_addr_t a=e->disc.addr;
    if(!listing){
        for(int i=0;i<2;i++){
            peripheral_t *d=dev+i;
            if(d->saved && d->link.h==NO_LINK && esp_timer_get_time()>=d->retry
                && saved_peer(d,&a)){
                start_link(d,&a,false);break;
            }
        }
        return 0;
    }
    struct ble_hs_adv_fields f={0};
    if(ble_hs_adv_parse_fields(&f,e->disc.data,e->disc.length_data))return 0;
    bool hid_service=false;
    for(int i=0;i<f.num_uuids16;i++)if(f.uuids16[i].value==0x1812)hid_service=true;
    unsigned ap=f.appearance_is_present?f.appearance:0;
    if(!hid_service && !f.name_len && (ap>>6)!=15)return 0;
    int k;
    for(k=0;k<found_n;k++)if(!ble_addr_cmp(&found[k].a,&a))break;
    if(k==MAX_SCAN)return 0;
    if(k==found_n)found_n++;
    scan_t *s=found+k;s->a=a;s->rssi=e->disc.rssi;
    bool before=s->hid;
    s->hid|=hid_service || (ap>>6)==15;
    if(ap)s->appearance=ap;
    bool named=s->named;
    if(f.name_len){
        unsigned n=f.name_len<sizeof s->name-1?f.name_len:sizeof s->name-1;
        for(int i=0;i<n;i++)s->name[i]=f.name[i]<32?' ':f.name[i];
        s->name[n]=0;s->named=true;
    }
    if((!s->listed||before!=s->hid||named!=s->named) && s->hid){
        printf("DEVICE %d %d %u %s\n",k,s->rssi,s->appearance,s->named?s->name:"BLE HID");
        s->listed=true;
    }
    return 0;
}
static void start_scan(bool manual){
    if(hid_busy()){if(manual)puts("HID busy");return;}
    if(ble_gap_disc_active())ble_gap_disc_cancel();
    listing=manual;
    if(manual){memset(found,0,sizeof found);found_n=0;manual_until=esp_timer_get_time()+45000000;}
    struct ble_gap_disc_params p={.itvl=manual?64:160,.window=manual?24:16,
        .passive=0,.filter_duplicates=1};
    int rc=ble_gap_disc(BLE_OWN_ADDR_RANDOM,manual?12000:5000,&p,scan_event,NULL);
    next_scan=esp_timer_get_time()+6000000;
    if(manual||rc)printf("HID SCAN rc=%d\n",rc);
    if(rc)listing=false;
}

static bool hid_line(const char *s){
    if(!strcmp(s,"SCAN")){start_scan(true);return true;}
    if(!strcmp(s,"HID")){report_status();return true;}
    if(!strcmp(s,"MUTE")||!strcmp(s,"PLAY")){
        muted=*s=='M';motion_reset();
        for(int i=0;i<2;i++){
            link_t *l=&dev[i].link;
            l->until=l->wheel_until=0;
            for(int k=0;k<l->count;k++){
                memset(l->in[k].keys,0,6);
                l->in[k].buttons=l->in[k].mods=0;
            }
        }
        report_status();return true;
    }
    int n;char role;
    if(sscanf(s,"GAIN %3d",&n)==1){if(n>=1&&n<=150)gain=n;return true;}
    if(sscanf(s,"LINK %c %2d",&role,&n)==2&&(role=='K'||role=='M')){
        if(n<0||n>=found_n||!found[n].listed)puts("HID scan first");
        else{
            peripheral_t *d=&dev[role=='M'];
            if(d->saved && !saved_peer(d,&found[n].a))puts("HID forget old slot first");
            else start_link(d,&found[n].a,true);
        }
        return true;
    }
    if(sscanf(s,"FORGET %c",&role)==1&&(role=='K'||role=='M')){
        peripheral_t *d=&dev[role=='M'];
        if(d->link.busy){puts("HID busy");return true;}
        if(d->saved){
            d->saved=false;
            nvs_erase_key(nv,d->store);nvs_commit(nv);
            ble_gap_unpair(&d->peer);
        }
        if(d->link.h!=NO_LINK)ble_gap_terminate(d->link.h,BLE_ERR_REM_USER_CONN_TERM);
        report_status();return true;
    }
    return false;
}
// Optional standard Battery Level characteristic. Do not block HID setup or
// derive a percentage from radio signal strength / proprietary input bytes.
static int battery_cb(uint16_t h,const struct ble_gatt_error *e,struct ble_gatt_attr *at,void *arg){
    link_t *l=arg;
    if(l->h==h && l->ready && !e->status && at && OS_MBUF_PKTLEN(at->om)==1){
        uint8_t value;
        if(!os_mbuf_copydata(at->om,0,1,&value) && value<=100)
            l->battery_plus_one=value+1;
    }
    return 0;
}
static void hid_poll(int64_t now){
    if(waiting && now>=resume_at){
        peripheral_t *d=waiting;waiting=NULL;
        start_link(d,&waiting_addr,waiting_manual);
    }
    bool missing=false;
    for(int i=0;i<2;i++){
        peripheral_t *d=&dev[i];link_t *l=&d->link;
        if(l->ready && now>=l->battery_at){
            l->battery_plus_one=0;
            int rc=ble_gattc_read_by_uuid(l->h,1,0xffff,BLE_UUID16_DECLARE(0x2a19),battery_cb,l);
            l->battery_at=now+(rc?10000000:60000000);
        }
        if(l->busy && now>l->deadline){
            if(l->h==NO_LINK)ble_gap_conn_cancel();
            failed(d,"timeout",-1);
        }
        if(d->saved && l->h==NO_LINK && now>d->retry)missing=true;
    }
    if(!missing && !hid_busy())hold_until=0;
    // Keep the radio available while the console initializes the pair.
    // Don't interrupt a user scan, an established link or a pending connection.
    if(missing && grip_fast_pair(&grip,now)){
        if(!listing && ble_gap_disc_active() && !hid_busy())ble_gap_disc_cancel();
    }else if(missing && now>next_scan && now>manual_until && !ble_gap_disc_active() && !hid_busy()){
        start_scan(false);
    }
}
static void hid_init(void){
    uint8_t a[6];memcpy(a,pad[0].local,6);
    a[5]|=0xc0;a[0]^=0xa5;
    ESP_ERROR_CHECK(ble_hs_id_set_rnd(a));
    for(int i=0;i<2;i++){
        peripheral_t *d=dev+i;size_t n=sizeof d->peer;
        d->saved=nvs_get_blob(nv,d->store,&d->peer,&n)==ESP_OK && n==sizeof d->peer;
    }
    next_scan=esp_timer_get_time()+200000;
    if(dev[0].saved||dev[1].saved)hold_until=next_scan+8000000;
}
