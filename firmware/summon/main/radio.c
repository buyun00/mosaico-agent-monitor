#include "summon.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_ieee802154.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gap_bt_api.h"
#include "esp_spp_api.h"
#include "mosaico_network.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <unistd.h>

static esp_netif_t *sta;
static bool wifi_on,now_on,low_on;
static int udp_fd=-1;
static mosaico_network_handle_t mesh;
static QueueHandle_t packets;
typedef struct {char name[12];uint8_t addr[8];int rssi,size;uint16_t service;uint8_t payload[256];} packet_t;
static void enqueue(const char *kind,const void *addr,int alen,int rssi,const void *p,int n,int service){
    if(!packets)return;
    packet_t ev={.rssi=rssi,.size=limit(n,0,256),.service=service};
    strlcpy(ev.name,kind,sizeof ev.name);
    if(alen)memcpy(ev.addr,addr,alen);
    if(ev.size)memcpy(ev.payload,p,ev.size);
    xQueueSend(packets,&ev,0);
}
static int read_event(lua_State *L){
    packet_t p;if(!packets||!xQueueReceive(packets,&p,0))return 0;
    lua_newtable(L);str(L,"kind",p.name);integer(L,"rssi",p.rssi);integer(L,"service",p.service);
    lua_pushlstring(L,(char*)p.addr,8);lua_setfield(L,-2,"id");
    lua_pushlstring(L,(char*)p.payload,p.size);lua_setfield(L,-2,"data");return 1;
}
static esp_err_t start_wifi(void){
    if(mesh||low_on)return ESP_ERR_INVALID_STATE;
    if(wifi_on)return ESP_OK;
    if(!sta)sta=esp_netif_create_default_wifi_sta();
    if(!sta)return ESP_ERR_NO_MEM;
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();cfg.nvs_enable=0;
    esp_err_t e=esp_wifi_init(&cfg);if(e)return e;
    e=esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if(!e)e=esp_wifi_set_mode(WIFI_MODE_STA);
    if(!e)e=esp_wifi_start();
    if(e){esp_wifi_deinit();return e;}
    wifi_on=true;return ESP_OK;
}
static void stop_wifi(void){
    if(udp_fd>=0){close(udp_fd);udp_fd=-1;}
    if(now_on){esp_now_deinit();now_on=false;}
    if(wifi_on){esp_wifi_disconnect();esp_wifi_stop();esp_wifi_deinit();wifi_on=false;}
}
static int wifi_connect(lua_State *L){
    size_t n,k;const char *ssid=luaL_checklstring(L,1,&n),*pass=luaL_optlstring(L,2,"",&k);
    if(n>32||!n||k>63||now_on)return fail(L,"credentials or channel");
    TRY(start_wifi());wifi_config_t cfg={0};memcpy(cfg.sta.ssid,ssid,n);memcpy(cfg.sta.password,pass,k);
    esp_wifi_disconnect();TRY(esp_wifi_set_config(WIFI_IF_STA,&cfg));return result(L,esp_wifi_connect());
}
static int wifi_status(lua_State *L){
    esp_netif_ip_info_t ip;wifi_ap_record_t ap;
    if(!wifi_on||esp_wifi_sta_get_ap_info(&ap)||esp_netif_get_ip_info(sta,&ip)||!ip.ip.addr)return fail(L,"offline");
    char buf[24];snprintf(buf,sizeof buf,IPSTR,IP2STR(&ip.ip));lua_newtable(L);
    str(L,"ip",buf);integer(L,"rssi",ap.rssi);integer(L,"channel",ap.primary);return 1;
}
static int wifi_scan(lua_State *L){
    if(now_on)return fail(L,"ESP-NOW active");
    TRY(start_wifi());wifi_scan_config_t opts={.scan_time.active={.min=20,.max=90}};
    TRY(esp_wifi_scan_start(&opts,true));
    uint16_t n=14;wifi_ap_record_t ap[14];TRY(esp_wifi_scan_get_ap_records(&n,ap));lua_newtable(L);
    for(int i=0;i<n;i++){
        lua_newtable(L);str(L,"ssid",(char*)ap[i].ssid);integer(L,"rssi",ap[i].rssi);
        integer(L,"channel",ap[i].primary);integer(L,"auth",ap[i].authmode);lua_rawseti(L,-2,i+1);
    }
    return 1;
}
static int udp_open(lua_State *L){
    if(!wifi_on)return fail(L,"wifi off");
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(val(L,1,0,0,65535)),.sin_addr.s_addr=INADDR_ANY};
    if(udp_fd>=0)close(udp_fd);
    udp_fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(udp_fd<0)return fail(L,"socket");
    if(bind(udp_fd,(struct sockaddr*)&a,sizeof a)<0){close(udp_fd);udp_fd=-1;return fail(L,"bind");}
    return result(L,ESP_OK);
}
static int udp_send(lua_State *L){
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(arg(L,2,1,65535))};
    size_t n;const char *p=luaL_checklstring(L,3,&n);
    if(n>1400||udp_fd<0||inet_pton(AF_INET,luaL_checkstring(L,1),&a.sin_addr)!=1)return fail(L,"udp target");
    return result(L,sendto(udp_fd,p,n,0,(struct sockaddr*)&a,sizeof a)==n?ESP_OK:ESP_FAIL);
}
static int udp_recv(lua_State *L){
    if(udp_fd<0)return fail(L,"closed");
    struct sockaddr_in a;socklen_t len=sizeof a;char buf[1400],ip[20];
    int n=recvfrom(udp_fd,buf,sizeof buf,MSG_DONTWAIT,(struct sockaddr*)&a,&len);
    if(n<0)return 0;
    lua_pushlstring(L,buf,n);lua_pushstring(L,inet_ntop(AF_INET,&a.sin_addr,ip,sizeof ip));
    lua_pushinteger(L,ntohs(a.sin_port));return 3;
}
static void now_receive(const esp_now_recv_info_t *i,const uint8_t *p,int n){
    enqueue("now",i->src_addr,6,i->rx_ctrl->rssi,p,n,0);
}
static int now_open(lua_State *L){
    int ch=val(L,1,1,1,13);TRY(start_wifi());
    wifi_ap_record_t ap;
    if(!esp_wifi_sta_get_ap_info(&ap)){if(ap.primary!=ch)return fail(L,"WiFi channel conflict");}
    else {TRY(esp_wifi_set_channel(ch,WIFI_SECOND_CHAN_NONE));}
    if(!now_on){TRY(esp_now_init());now_on=true;TRY(esp_now_register_recv_cb(now_receive));}
    uint8_t mac[6];TRY(esp_wifi_get_mac(WIFI_IF_STA,mac));lua_pushlstring(L,(char*)mac,6);return 1;
}
static int now_send(lua_State *L){
    if(!now_on)return fail(L,"ESP-NOW off");
    size_t n;const char *p=luaL_checklstring(L,1,&n);if(n>250)return fail(L,"payload");
    esp_now_peer_info_t peer={.ifidx=WIFI_IF_STA};memset(peer.peer_addr,255,6);
    if(!lua_isnoneornil(L,2)){
        size_t z;const char *mac=luaL_checklstring(L,2,&z);if(z!=6&&z!=8)return fail(L,"MAC bytes");
        memcpy(peer.peer_addr,mac,6);
    }
    if(!esp_now_is_peer_exist(peer.peer_addr)){TRY(esp_now_add_peer(&peer));}
    return result(L,esp_now_send(peer.peer_addr,(const uint8_t*)p,n));
}
static void mesh_event(const mosaico_network_event_t *e,void *ctx){
    if(e->type==MOSAICO_NETWORK_EVENT_MESSAGE_RECEIVED){
        const mosaico_network_message_t *m=&e->data.message;
        enqueue("mesh",&m->source_id,8,0,m->payload,m->payload_len,m->service_id);
    }else enqueue("topology",&e->snapshot.device_id,8,0,NULL,0,e->type);
}
static int mesh_open(lua_State *L){
    if(wifi_on||low_on||mesh)return fail(L,"radio busy");
    mosaico_network_config_t cfg=MOSAICO_NETWORK_CONFIG_DEFAULT();
    cfg.channel=val(L,1,1,1,13);cfg.event_cb=mesh_event;
    if(!lua_isnoneornil(L,2))cfg.network_id=luaL_checkinteger(L,2);
    return result(L,mosaico_network_start(&cfg,&mesh));
}
static int mesh_info(lua_State *L){
    if(!mesh)return fail(L,"mesh off");
    mosaico_network_snapshot_t snap;TRY(mosaico_network_get_snapshot(mesh,&snap));
    lua_newtable(L);integer(L,"id",snap.device_id);integer(L,"root",snap.root_id);
    integer(L,"conflicts",snap.conflict_flags);integer(L,"topology",snap.topology_id);
    mosaico_network_node_t nodes[16];int n=mosaico_network_get_nodes(mesh,nodes,16);
    for(int i=0;i<n;i++){
        lua_newtable(L);integer(L,"id",nodes[i].device_id);integer(L,"x",nodes[i].x);
        integer(L,"y",nodes[i].y);integer(L,"rotation",nodes[i].rotation_degrees);lua_rawseti(L,-2,i+1);
    }
    return 1;
}
static int contact(lua_State *L){
    if(!mesh)return fail(L,"mesh off");
    return result(L,mosaico_network_set_contact(mesh,arg(L,1,1,4),lua_toboolean(L,2),now_ms()));
}
static int mesh_send(lua_State *L){
    size_t n;int service=arg(L,1,0,65535);const char *p=luaL_checklstring(L,2,&n);
    if(!mesh||n>64)return fail(L,"mesh or size");
    return result(L,lua_isnoneornil(L,3)?mosaico_network_broadcast(mesh,service,p,n):
        mosaico_network_send(mesh,luaL_checkinteger(L,3),service,p,n));
}
static uint8_t outbound[128];
static volatile bool transmitting;
static QueueHandle_t lr_rx;
typedef struct{uint8_t n;uint8_t data[125];} lr_packet_t;
void IRAM_ATTR esp_ieee802154_receive_done(uint8_t *p,esp_ieee802154_frame_info_t *info){
    if(lr_rx&&p[0]>=3&&p[0]<=127){
        lr_packet_t m={.n=p[0]-2};memcpy(m.data,p+1,m.n);xQueueSendFromISR(lr_rx,&m,NULL);
    }
    esp_ieee802154_receive_handle_done(p);
}
void IRAM_ATTR esp_ieee802154_transmit_done(const uint8_t *p,const uint8_t *ack,esp_ieee802154_frame_info_t *info){
    if(ack)esp_ieee802154_receive_handle_done(ack);
    transmitting=false;
}
void IRAM_ATTR esp_ieee802154_transmit_failed(const uint8_t *p,esp_ieee802154_tx_error_t err){transmitting=false;}
static int lr_open(lua_State *L){
    if(wifi_on||mesh||low_on||esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_ENABLED)return fail(L,"radio busy");
    int channel=arg(L,1,11,26),pan=arg(L,2,0,65535),addr=arg(L,3,0,65535);
    if(!lr_rx)lr_rx=xQueueCreate(8,sizeof(lr_packet_t));
    if(!lr_rx)return fail(L,"queue");
    TRY(esp_ieee802154_enable());low_on=true;
    TRY(esp_ieee802154_set_channel(channel));TRY(esp_ieee802154_set_panid(pan));TRY(esp_ieee802154_set_short_address(addr));
    TRY(esp_ieee802154_set_rx_when_idle(true));return result(L,esp_ieee802154_receive());
}
static int lr_read(lua_State *L){
    lr_packet_t m;if(!low_on||!xQueueReceive(lr_rx,&m,0))return 0;
    lua_pushlstring(L,(char*)m.data,m.n);return 1;
}
static int lr_write(lua_State *L){
    size_t n;const char *p=luaL_checklstring(L,1,&n);
    if(!low_on||transmitting||n<3||n>125)return fail(L,"radio or size");
    outbound[0]=n+2;memcpy(outbound+1,p,n);transmitting=true;
    esp_err_t e=esp_ieee802154_transmit(outbound,true);if(e)transmitting=false;return result(L,e);
}
static bool ble_adv,bt_on,spp_on;
static int scan_sec;
static uint32_t spp_conn;
static void gap(esp_gap_ble_cb_event_t evt,esp_ble_gap_cb_param_t *p){
    if(evt==ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT&&scan_sec)esp_ble_gap_start_scanning(scan_sec);
    if(evt==ESP_GAP_BLE_SCAN_RESULT_EVT&&p->scan_rst.search_evt==ESP_GAP_SEARCH_INQ_RES_EVT)
        enqueue("ble",p->scan_rst.bda,6,p->scan_rst.rssi,p->scan_rst.ble_adv,p->scan_rst.adv_data_len,0);
    if(evt==ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT&&ble_adv){
        esp_ble_adv_params_t cfg={.adv_int_min=160,.adv_int_max=240,.adv_type=ADV_TYPE_NONCONN_IND,
            .own_addr_type=BLE_ADDR_TYPE_PUBLIC,.channel_map=ADV_CHNL_ALL,.adv_filter_policy=ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY};
        esp_ble_gap_start_advertising(&cfg);
    }
}
static void spp_event(esp_spp_cb_event_t event,esp_spp_cb_param_t *p){
    if(event==ESP_SPP_INIT_EVT&&spp_on)esp_spp_start_srv(ESP_SPP_SEC_AUTHENTICATE,ESP_SPP_ROLE_SLAVE,0,"Summon");
    if(event==ESP_SPP_START_EVT&&spp_on){
        esp_bt_gap_set_device_name("Summon Bot");esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE,ESP_BT_GENERAL_DISCOVERABLE);
    }
    if(event==ESP_SPP_SRV_OPEN_EVT)spp_conn=p->srv_open.handle;
    if(event==ESP_SPP_CLOSE_EVT)spp_conn=0;
    if(event==ESP_SPP_DATA_IND_EVT)for(int i=0;i<p->data_ind.len;i+=256)
        enqueue("spp",NULL,0,0,p->data_ind.data+i,p->data_ind.len-i,0);
}
static esp_err_t start_bt(void){
    if(low_on)return ESP_ERR_INVALID_STATE;
    if(bt_on)return ESP_OK;
    esp_bt_controller_config_t cfg=BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_bluedroid_config_t b=BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    esp_err_t e=ESP_OK;
    if(esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_IDLE)e=esp_bt_controller_init(&cfg);
    if(!e&&esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_INITED)e=esp_bt_controller_enable(ESP_BT_MODE_BTDM);
    if(!e&&esp_bluedroid_get_status()==ESP_BLUEDROID_STATUS_UNINITIALIZED)e=esp_bluedroid_init_with_cfg(&b);
    if(!e&&esp_bluedroid_get_status()==ESP_BLUEDROID_STATUS_INITIALIZED)e=esp_bluedroid_enable();
    if(!e)e=esp_ble_gap_register_callback(gap);
    bt_on=!e;return e;
}
static int ble_advertise(lua_State *L){
    size_t n;const char *s=luaL_checklstring(L,1,&n);if(n>26)return fail(L,"26 byte name");
    TRY(start_bt());if(ble_adv)esp_ble_gap_stop_advertising();
    uint8_t data[31]={2,1,6,n+1,9};memcpy(data+5,s,n);ble_adv=true;
    return result(L,esp_ble_gap_config_adv_data_raw(data,n+5));
}
static int ble_scan(lua_State *L){
    TRY(start_bt());scan_sec=val(L,1,4,1,60);
    esp_ble_scan_params_t p={.scan_type=BLE_SCAN_TYPE_PASSIVE,.own_addr_type=BLE_ADDR_TYPE_PUBLIC,
        .scan_filter_policy=BLE_SCAN_FILTER_ALLOW_ALL,.scan_interval=0x50,.scan_window=0x30,
        .scan_duplicate=BLE_SCAN_DUPLICATE_ENABLE};
    return result(L,esp_ble_gap_set_scan_params(&p));
}
static int spp_start(lua_State *L){
    TRY(start_bt());if(spp_on)return result(L,ESP_OK);
    TRY(esp_spp_register_callback(spp_event));
    esp_spp_cfg_t cfg={.mode=ESP_SPP_MODE_CB,.enable_l2cap_ertm=true};
    spp_on=true;esp_err_t e=esp_spp_enhanced_init(&cfg);if(e)spp_on=false;return result(L,e);
}
static int spp_write(lua_State *L){
    size_t n;const char *s=luaL_checklstring(L,1,&n);
    if(!spp_conn||n>512)return fail(L,"no RFCOMM client or length");
    return result(L,esp_spp_write(spp_conn,n,(uint8_t*)s));
}
void radio_release(void){
    if(mesh&&!mosaico_network_stop(mesh))mesh=NULL;
    stop_wifi();
    if(low_on){esp_ieee802154_sleep();esp_ieee802154_disable();low_on=false;transmitting=false;xQueueReset(lr_rx);}
    if(bt_on){
        ble_adv=false;scan_sec=0;esp_ble_gap_stop_advertising();esp_ble_gap_stop_scanning();
        if(spp_on){spp_on=false;spp_conn=0;esp_spp_deinit();vTaskDelay(pdMS_TO_TICKS(100));}
        esp_bluedroid_disable();esp_bluedroid_deinit();esp_bt_controller_disable();esp_bt_controller_deinit();bt_on=false;
    }
    if(packets)xQueueReset(packets);
}
static int stop(lua_State *L){radio_release();return 0;}
void radio_lua(lua_State *L){
    if(!packets)packets=xQueueCreate(12,sizeof(packet_t));
    MODULE("radio",{"read",read_event},{"close",stop});
    MODULE("wifi",{"scan",wifi_scan},{"connect",wifi_connect},{"status",wifi_status},
        {"udp",udp_open},{"send",udp_send},{"recv",udp_recv});
    MODULE("espnow",{"open",now_open},{"send",now_send});
    MODULE("mesh",{"open",mesh_open},{"contact",contact},{"send",mesh_send},{"info",mesh_info});
    MODULE("wpan",{"open",lr_open},{"send",lr_write},{"read",lr_read});
    MODULE("bluetooth",{"advertise",ble_advertise},{"scan",ble_scan},{"spp",spp_start},{"send",spp_write});
}
