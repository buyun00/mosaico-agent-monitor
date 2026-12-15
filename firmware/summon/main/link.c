#include "summon.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_cdc_acm.h"
#include <unistd.h>
#include <dirent.h>

enum op { INFO=1, STATE, START, DATA, COMMIT, ACK, READ, REVERT, REBOOT, EVENT, ABORT, SAFE, RELOAD, LIST };
enum target { APP=1, FILE_DATA, FIRMWARE };
typedef struct __attribute__((packed)){ char magic[4];uint8_t op,rc;uint16_t id;uint32_t len; } header_t;
typedef struct {
    int kind;uint32_t size,at,time;
    char dest[PATH_LEN],tmp[PATH_LEN];
    FILE *file;
    const esp_partition_t *slot;
    esp_ota_handle_t ota;
} upload_t;
static upload_t up;
static char usb_serial[30];
static const char *strings[]={(char[]){9,4},"Espressif","Summon Bot Mosaico",usb_serial,"Summon Link"};
static uint8_t input[sizeof(header_t)+FRAME_MAX+1];
static uint8_t output[sizeof(header_t)+FRAME_MAX];
static char *body=(char*)output+sizeof(header_t);
static bool reboot;
static uint32_t u32(const void *p){uint32_t a;memcpy(&a,p,4);return a;}
static void cancel(void){
    if(up.ota)esp_ota_abort(up.ota);
    if(up.file)fclose(up.file);
    if(up.tmp[0])unlink(up.tmp);
    memset(&up,0,sizeof up);
}
static int error(const char *s){snprintf(body,FRAME_MAX,"%s",s);return -1;}
static int describe(void){
    const esp_partition_t *running=esp_ota_get_running_partition();
    const esp_partition_t *next=esp_ota_get_next_update_partition(NULL);
    cJSON *j=cJSON_CreateObject();
    if(!j)return error("memory");
    #define NUM(k,v) cJSON_AddNumberToObject(j,k,v)
    #define BOOL(k,v) cJSON_AddBoolToObject(j,k,v)
    #define TXT(k,v) cJSON_AddStringToObject(j,k,v)
    TXT("fw",esp_app_get_description()->project_name);TXT("version",esp_app_get_description()->version);
    TXT("chip","esp32s31");TXT("usb",usb_serial);NUM("boot",sys.boot);NUM("ms",now_ms());
    TXT("slot",running->label);NUM("capacity",next?next->size:0);BOOL("pending",sys.pending);
    NUM("frame_api",1);BOOL("ready",sys.ready);NUM("stage",sys.stage);NUM("frames",sys.frames);NUM("frame_ms",sys.last_present);
    NUM("seq",sys.seq);NUM("received",sys.received);NUM("rx_age",sys.received?now_ms()-sys.rx_at:0);
    TXT("report",sys.report);BOOL("full_font",sys.full_font);
    TXT("app",sys.app);NUM("script",sys.script);TXT("error",sys.error);
    BOOL("display",sys.display);NUM("lcd_error",sys.lcd_error);BOOL("touch",sys.touch);
    BOOL("imu",sys.imu);BOOL("mag0",sys.mag[0]);BOOL("mag1",sys.mag[1]);BOOL("motor",sys.motor);
    BOOL("gauge",sys.gauge);BOOL("slots",sys.slots);TXT("left",sys.left);TXT("right",sys.right);
    TXT("storage",sys.nand?"nand":sys.fs?"nor":"ram");NUM("nand_error",sys.nand_error);
    NUM("heap",heap_caps_get_free_size(MALLOC_CAP_INTERNAL)); NUM("psram",heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    bool ok=cJSON_PrintPreallocated(j,body,FRAME_MAX,false);cJSON_Delete(j);
    return ok?(int)strlen(body):error("status");
}
static int begin(const uint8_t *p,int n){
    cancel();
    if(n<5||sys.pending||sys.stage<6)return error("not ready");
    up.kind=p[0];up.size=u32(p+1);up.time=now_ms();
    if(!up.size)return error("empty");
    if(up.kind==FIRMWARE){
        up.slot=esp_ota_get_next_update_partition(NULL);
        if(!up.slot||up.slot==esp_ota_get_running_partition()||up.size>up.slot->size||up.size<1024)
            return error("invalid OTA size or slot");
        esp_err_t e=esp_ota_begin(up.slot,OTA_WITH_SEQUENTIAL_WRITES,&up.ota);
        if(e)return error(esp_err_to_name(e));
    }else{
        if(up.kind==APP){
            if(up.size>MAX_SCRIPT||!path_for(up.dest,".candidate",true))return error("script storage or size");
        }else if(up.kind==FILE_DATA){
            if(up.size>MAX_ASSET||strlen((const char*)p+5)!=n-5||!path_for(up.dest,(const char*)p+5,false))
                return error("asset name or size");
        }else return error("unknown target");
        if(!path_for(up.tmp,".incoming",true)||(up.file=fopen(up.tmp,"wb"))==NULL)return error("cannot stage upload");
    }
    return 0;
}
static int chunk(const uint8_t *p,int n){
    if(n<=4||(!up.ota&&!up.file)||u32(p)!=up.at||n-4>up.size-up.at)return error("invalid offset");
    p+=4;n-=4;up.time=now_ms();
    if(up.ota){
        if(!up.at){
            esp_app_desc_t desc;
            if(n<32+sizeof desc||*p!=0xe9)return error("missing app descriptor");
            memcpy(&desc,p+32,sizeof desc);
            if(desc.magic_word!=ESP_APP_DESC_MAGIC_WORD||
               strncmp(desc.project_name,esp_app_get_description()->project_name,sizeof desc.project_name))
                return error("wrong firmware");
        }
        esp_err_t e=esp_ota_write(up.ota,p,n);if(e)return error(esp_err_to_name(e));
    }else if(fwrite(p,1,n,up.file)!=n)return error("write failed");
    up.at+=n;memcpy(body,&up.at,4);return 4;
}
static int finish(void){
    if(!up.kind||up.size!=up.at)return error("incomplete");
    if(up.ota){
        esp_err_t e=esp_ota_end(up.ota);up.ota=0;
        if(e==ESP_OK)e=esp_ota_set_boot_partition(up.slot);
        if(e)return error(esp_err_to_name(e));
        reboot=true;return 0;
    }
    if(!up.file||fflush(up.file)||fsync(fileno(up.file)))return error("flush failed");
    int rc=fclose(up.file);up.file=NULL;
    if(rc||rename(up.tmp,up.dest)!=0)return error("commit failed");
    if(up.kind==APP&&!request_script(1,body,FRAME_MAX))return -1;
    if(up.kind==FILE_DATA&&strstr(up.dest,"/font.bin")&&!request_script(5,body,FRAME_MAX))return -1;
    return 0;
}
static int dispatch(int op,const uint8_t *p,int n){
    switch(op){
    case INFO:return describe();
    case SHOT:case SHOT_PART:case SHOT_END:
        if(up.kind)return error("upload in progress");
        return preview_usb(op,p,n,body);
    case STATE:{
        if(!n)return error("empty message");
        message_t *m=ram(sizeof(*m)+n+1);if(!m)return error("no memory");
        m->len=n;memcpy(m->data,p,n+1);
        if(!xQueueSend(rx_queue,&m,0)){free(m);return error("Lua queue full");}
        sys.received++;sys.rx_at=now_ms();return 0;
    }
    case START:return begin(p,n);
    case DATA:return chunk(p,n);
    case COMMIT:return finish();
    case ACK:
        if(n!=4||u32(p)!=sys.boot||!sys.ready||sys.frames<3||!sys.display||
            now_ms()-sys.last_present>2000||!sys.fs)return error("not healthy");
        if(sys.pending){
            esp_err_t e=esp_ota_mark_app_valid_cancel_rollback();
            if(e)return error(esp_err_to_name(e));
            sys.pending=false;
        }
        return 0;
    case LIST:{
        if(n!=4||!sys.fs)return error("list");
        DIR *d=opendir(root_path);if(!d)return error("open");
        uint32_t skip=u32(p);int bytes=0;
        struct dirent *item;char path[PATH_LEN];
        while((item=readdir(d))){
            if(!path_for(path,item->d_name,false))continue;
            if(skip){skip--;continue;}
            int k=strlen(item->d_name);
            if(bytes+k+1>FRAME_MAX)break;
            memcpy(body+bytes,item->d_name,k);bytes+=k;body[bytes++]='\n';
        }
        closedir(d);return bytes;
    }
    case READ:{
        char path[PATH_LEN];
        if(n<5||!path_for(path,(const char*)p+4,false))return error("name");
        FILE *f=fopen(path,"rb");if(!f)return error("not found");
        if(fseek(f,u32(p),SEEK_SET)){fclose(f);return error("offset");}
        int got=fread(body,1,FRAME_MAX,f);bool ok=!ferror(f);fclose(f);return ok?got:error("read");
    }
    case REVERT:case SAFE:case RELOAD:
        if(up.kind||sys.pending)return error("busy");
        return request_script(op==SAFE?3:op==RELOAD?4:2,body,FRAME_MAX)?0:-1;
    case EVENT:{
        message_t *m;if(!xQueueReceive(tx_queue,&m,0))return 0;
        int len=m->len;memcpy(body,m->data,len);free(m);return len;
    }
    case REBOOT:cancel();reboot=true;return 0;
    case ABORT:cancel();return 0;
    default:return error("unknown op");
    }
}
static void process(header_t h){
    input[sizeof h+h.len]=0;
    int len=dispatch(h.op,input+sizeof h,h.len);
    if(h.op==COMMIT||((h.op==START||h.op==DATA)&&len<0))cancel();
    h.rc=len<0;h.len=len<0?strlen(body):len;
    memcpy(output,&h,sizeof h);
    int total=sizeof h+h.len,sent=0;uint32_t t=now_ms();
    while(sent<total&&now_ms()-t<1000){
        sent+=tinyusb_cdcacm_write_queue(TINYUSB_CDC_ACM_0,output+sent,total-sent);
        tinyusb_cdcacm_write_flush(TINYUSB_CDC_ACM_0,0);
        if(sent<total)vTaskDelay(pdMS_TO_TICKS(1));
    }
    if(reboot){vTaskDelay(pdMS_TO_TICKS(180));esp_restart();}
}
static void reader(void *arg){
    size_t used=0,need=sizeof(header_t);uint32_t last=0;
    for(;;){
        preview_expire();
        if(up.kind&&now_ms()-up.time>15000)cancel();
        if(used&&now_ms()-last>1500){used=0;need=sizeof(header_t);}
        size_t n=0;
        if(tinyusb_cdcacm_read(TINYUSB_CDC_ACM_0,input+used,need-used,&n)!=ESP_OK||!n){
            vTaskDelay(pdMS_TO_TICKS(1));continue;
        }
        used+=n;last=now_ms();
        while(used>=4&&memcmp(input,"SM01",4)){memmove(input,input+1,--used);}
        if(used<sizeof(header_t))continue;
        header_t h;memcpy(&h,input,sizeof h);
        if(h.len>FRAME_MAX||h.rc){used=0;need=sizeof h;continue;}
        need=sizeof h+h.len;
        if(used==need){process(h);used=0;need=sizeof h;}
    }
}
bool start_usb(void){
    uint8_t mac[6];if(esp_read_mac(mac,ESP_MAC_WIFI_STA))return false;
    snprintf(usb_serial,sizeof usb_serial,"SM-%02X%02X%02X%02X%02X%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    tinyusb_config_t cfg=TINYUSB_DEFAULT_CONFIG();
    cfg.descriptor.string=strings;cfg.descriptor.string_count=5;
    const tinyusb_config_cdcacm_t cdc={.cdc_port=TINYUSB_CDC_ACM_0};
    return tinyusb_driver_install(&cfg)==ESP_OK&&tinyusb_cdcacm_init(&cdc)==ESP_OK&&
        xTaskCreatePinnedToCore(reader,"summon_usb",12288,NULL,6,NULL,0)==pdPASS;
}
