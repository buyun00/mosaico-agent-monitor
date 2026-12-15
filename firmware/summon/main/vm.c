#include "summon.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_attr.h"
#include <unistd.h>

static const char safe[]=
    "return {name='Summon Rescue',frame=function(t) screen.clear(0x060c14) "
    "screen.avatar(240,195,92,0x597c91,'idle',t,0,0,0) "
    "screen.text(240,336,'Summon Bot',0xe5f2ff,32,'center') "
    "screen.text(240,392,'USB  /  LUA READY',0x79d4c8,20,'center') return 75 end}";
static QueueHandle_t commands;
static SemaphoreHandle_t done;
static char response[152];
static bool accepted;
static int budget;
static uint32_t deadline;
static volatile bool vm_busy;
static RTC_NOINIT_ATTR uint32_t crash_guard;
typedef struct {lua_State *L;size_t bytes;char name[48];} vm_t;
static vm_t *current;
static int active=-1;
static const char *filename(int slot){return slot==0?".a.lua":".b.lua";}
static void *alloc_lua(void *ctx,void *ptr,size_t old,size_t n)
{
    vm_t *v=ctx;
    if(!ptr)old=0;
    if(!n){free(ptr);v->bytes-=old;return NULL;}
    if(n>3*1024*1024||v->bytes-old+n>3*1024*1024)return NULL;
    void *p=heap_caps_realloc(ptr,n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(p)v->bytes=v->bytes-old+n;
    return p;
}
static void hook(lua_State *L,lua_Debug *ignored)
{
    if(--budget<=0||(int32_t)(now_ms()-deadline)>0)luaL_error(L,"frame budget exceeded");
}
#include "runtime.inc"
static int usb_report(lua_State *L){
    size_t len;const char *s=luaL_checklstring(L,1,&len);
    if(len>=sizeof sys.report)return fail(L,"report >159 bytes");
    strlcpy(sys.report,s,sizeof sys.report);return 0;
}
static int usb_recv(lua_State *L){
    message_t *m;if(!xQueueReceive(rx_queue,&m,0))return 0;
    lua_pushlstring(L,m->data,m->len);free(m);return 1;
}
static int usb_send(lua_State *L){
    size_t n;const char *s=luaL_checklstring(L,1,&n);
    if(n>FRAME_MAX||!n)return fail(L,"invalid length");
    message_t *m=ram(sizeof(*m)+n);if(!m)return fail(L,"memory");
    memcpy(m->data,s,n);m->len=n;
    if(!xQueueSend(tx_queue,&m,0)){free(m);return fail(L,"queue full");}
    sys.events++;lua_pushboolean(L,1);return 1;
}
static int init_libs(lua_State *L)
{
    open_runtime(L);
    MODULE("usb",{"recv",usb_recv},{"send",usb_send},{"status",usb_report});
    board_lua(L);screen_lua(L);expansions_lua(L);storage_lua(L);radio_lua(L);return 0;
}
static void destroy(vm_t *v){if(v){if(v->L)lua_close(v->L);free(v);}}
static vm_t *prepare(int slot,char *err)
{
    size_t len=sizeof safe-1;uint8_t *buf=NULL;
    if(slot!=-1){
        char path[PATH_LEN];
        if(!path_for(path,slot==2?".candidate":filename(slot),true)||!(buf=load_file(path,MAX_SCRIPT,&len))){
            strcpy(err,"no saved script");return NULL;
        }
    }
    vm_t *v=calloc(1,sizeof(*v));
    if(!v||!(v->L=lua_newstate(alloc_lua,v,esp_random()))){
        free(buf);free(v);strcpy(err,"VM memory");return NULL;
    }
    lua_State *L=v->L;
    lua_pushcfunction(L,init_libs);
    int rc=lua_pcall(L,0,0,0);
    if(rc==LUA_OK)rc=luaL_loadbufferx(L,buf?(char*)buf:safe,len,"@main.lua","t");
    free(buf);
    budget=180;deadline=now_ms()+2500;lua_sethook(L,hook,LUA_MASKCOUNT,2000);
    if(rc==LUA_OK)rc=lua_pcall(L,0,1,0);
    if(rc!=LUA_OK||!lua_istable(L,-1)){
        strlcpy(err,lua_tostring(L,-1)?lua_tostring(L,-1):"expected application table",152);destroy(v);return NULL;
    }
    lua_getfield(L,-1,"name");strlcpy(v->name,lua_tostring(L,-1)?lua_tostring(L,-1):"Lua",sizeof v->name);lua_pop(L,1);
    lua_getfield(L,-1,"frame");
    if(!lua_isfunction(L,-1)){strcpy(err,"missing frame(t,dt)");destroy(v);return NULL;}
    lua_remove(L,-2);return v;
}
static int frame(vm_t *v,uint32_t dt,char *err)
{
    lua_State *L=v->L;
    uint32_t t=now_ms();budget=200;deadline=t+2500;
    lua_pushvalue(L,1);lua_pushinteger(L,t);lua_pushinteger(L,dt);
    if(lua_pcall(L,2,1,0)!=LUA_OK){
        const char *why=lua_tostring(L,-1);strlcpy(err,why?why:"frame failed",152);lua_pop(L,1);return -1;
    }
    int wait=limit((int)lua_tointeger(L,-1),16,500);lua_pop(L,1);
    if(sys.display){
        esp_err_t e=present();
        if(e){sys.lcd_error=e;strcpy(err,"panel flush");return -1;}
        sys.frames++;sys.last_present=now_ms();
        preview_present(screen_lit());
    }
    return wait;
}
static bool select_slot(int slot){
    char path[PATH_LEN];char c=(char)('0'+slot);
    return !sys.fs?slot==-1:path_for(path,".active",true)&&save_file(path,&c,1);
}
static bool swap_vm(int slot,bool persist,char *err)
{
    vm_t *candidate=prepare(slot,err);
    if(!candidate)return false;
    reset_outputs();
    screen_prepare();sys.report[0]=0;
    if(frame(candidate,0,err)<0){destroy(candidate);reset_outputs();return false;}
    if(slot==2){
        slot=active==0?1:0;char tmp[PATH_LEN],dst[PATH_LEN];
        if(!path_for(tmp,".candidate",true)||!path_for(dst,filename(slot),true)||rename(tmp,dst)){
            destroy(candidate);strcpy(err,"cannot publish script");return false;
        }
    }
    if(persist&&!select_slot(slot)){destroy(candidate);strcpy(err,"cannot save startup selection");return false;}
    destroy(current);current=candidate;
    active=slot;sys.script=slot;sys.seq++;strlcpy(sys.app,current->name,sizeof sys.app);
    sys.ready=true;return true;
}
bool request_script(int mode,char *err,size_t cap)
{
    if(!commands||!done||vm_busy){strlcpy(err,"VM busy",cap);return false;}
    xSemaphoreTake(done,0);vm_busy=true;
    if(!xQueueSend(commands,&mode,0)){vm_busy=false;strlcpy(err,"queue",cap);return false;}
    if(!xSemaphoreTake(done,pdMS_TO_TICKS(7500))){strlcpy(err,"script timeout",cap);return false;}
    if(!accepted)strlcpy(err,response,cap);
    return accepted;
}
void vm_task(void *arg)
{
    commands=xQueueCreate(1,sizeof(int));done=xSemaphoreCreateBinary();
    if(!commands||!done){strcpy(sys.error,"VM queue");vTaskDelete(NULL);return;}
    int slot=-1;char path[PATH_LEN];size_t n;
    if(path_for(path,".active",true)){
        uint8_t *b=load_file(path,1,&n);
        if(b&&n==1&&(*b=='0'||*b=='1'))slot=*b-'0';
        free(b);
    }
    esp_reset_reason_t reset=esp_reset_reason();
    if(crash_guard==0x534d564d&&(reset==ESP_RST_PANIC||reset==ESP_RST_TASK_WDT||
        reset==ESP_RST_INT_WDT||reset==ESP_RST_WDT))slot=-1;
    crash_guard=0x534d564d;
    char why[152]={0};
    if(!swap_vm(slot,false,why)){
        strlcpy(sys.error,why,sizeof sys.error);
        swap_vm(-1,false,why);
    }
    sys.stage=7;
    uint32_t last=now_ms(),last_scan=0;
    bool recovering=false;
    for(;;){
        uint32_t t=now_ms();int delay=70,mode=0;
        crash_guard=0x534d564d;
        font_poll();
        if(t-last_scan>500){expansions_poll();last_scan=t;}
        if(xQueueReceive(commands,&mode,0)){
            response[0]=0;
            int target=mode==1?2:mode==2?(active==0?1:0):mode==3?-1:active;
            if(mode==5){font_reload();accepted=true;}
            else {
                accepted=swap_vm(target,mode!=4,response);
                if(accepted)recovering=false;
                else if(current){
                    // A rejected first frame may already have taken over hardware from the previous app.
                    if(!swap_vm(active,false,why))swap_vm(-1,false,why);
                }
            }
            strlcpy(sys.error,accepted?"":response,sizeof sys.error);
            vm_busy=false;xSemaphoreGive(done);
        }else if(current){
            delay=frame(current,t-last,why);
            if(delay<0){
                strlcpy(sys.error,why,sizeof sys.error);sys.ready=false;
                if(active<0||recovering||!swap_vm(1-active,true,why))swap_vm(-1,true,why);
                recovering=true;
                delay=100;
            }
        }
        crash_guard=0;last=t;
        int wait=delay-(int)(now_ms()-t);
        vTaskDelay(pdMS_TO_TICKS(wait>0?wait:1));
    }
}

