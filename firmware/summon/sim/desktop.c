// stdin is bounded data supplied by the host. This program opens no device, service or window.
#include <io.h>
#include <fcntl.h>
#include "../main/lua_api.h"
#define __builtin_bswap16 _byteswap_ushort
#define ESP_OK 0
static uint16_t pixels[W*H];
static int light=56,turn=0;
static bool enabled=true;
static int result(lua_State *L,int unused){lua_pushboolean(L,1);return 1;}
#include "../main/runtime.inc"
#include "../main/render.inc"

static int brightness(lua_State *L){
    if(lua_gettop(L)==0){lua_pushinteger(L,light);return 1;}
    light=arg(L,1,0,100);return result(L,0);
}
static int power(lua_State *L){enabled=lua_toboolean(L,1);return result(L,0);}
static int rotate(lua_State *L){
    turn=arg(L,1,0,270);
    if(turn%90)return fail(L,"right angles only");
    return result(L,0);
}
static int decode_jpeg(lua_State *L){return fail(L,"device JPEG decoder unavailable");}

static size_t bytes;
static void *allocate(void *ctx,void *p,size_t old,size_t n){
    if(!p)old=0;
    if(!n){bytes-=old;free(p);return NULL;}
    if(n>3*1024*1024||bytes-old+n>3*1024*1024)return NULL;
    void *next=realloc(p,n);if(next)bytes=bytes-old+n;return next;
}
static int budget;
static void hook(lua_State *L,lua_Debug *ignored){
    if(--budget<=0)luaL_error(L,"frame budget exceeded");
}
static char *read_segment(uint32_t n,uint32_t limit){
    if(!n||n>limit)return NULL;
    char *b=malloc(n+1);
    if(!b||fread(b,1,n,stdin)!=n){free(b);return NULL;}
    b[n]=0;return b;
}
static int failure(lua_State *L){
    const char *why=lua_tostring(L,-1);
    fprintf(stderr,"%s\n",why?why:"simulation error");return 2;
}
int main(void){
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
    uint32_t n[4];
    if(fread(n,1,sizeof n,stdin)!=sizeof n)return 1;
    char *shim=read_segment(n[0],65536),*source=read_segment(n[1],MAX_SCRIPT);
    char *options=read_segment(n[2],65536),*font=read_segment(n[3],3500000);
    if(!shim||!source||!options||!font||n[3]<16)return 1;
    uint32_t entries;memcpy(&entries,font,4);
    if(entries<95||entries>9000||4+8*entries>=n[3])return 1;
    render_font((const uint8_t*)font,n[3]);
    cJSON *cfg=cJSON_Parse(options);
    if(!cfg)return 1;
    const cJSON *until=cJSON_GetObjectItemCaseSensitive(cfg,"until");
    if(!cJSON_IsNumber(until)||until->valueint<0||until->valueint>120000)return 1;
    int end=until->valueint;
    lua_State *L=lua_newstate(allocate,NULL,1234);
    if(!L)return 1;
    open_runtime(L);screen_lua(L);
    if(luaL_loadbufferx(L,shim,n[0],"@sim/board.lua","t")||
       luaL_loadbufferx(L,source,n[1],"@main.lua","t"))return failure(L);
    push_json(L,cfg,0);cJSON_Delete(cfg);free(source);free(shim);free(options);
    budget=180;lua_sethook(L,hook,LUA_MASKCOUNT,2000);
    if(lua_pcall(L,2,1,0)!=LUA_OK||!lua_isfunction(L,1))return failure(L);
    int t=0,dt=0,frames=0;
    for(;;){
        budget=200;
        lua_pushvalue(L,1);lua_pushinteger(L,t);lua_pushinteger(L,dt);
        if(lua_pcall(L,2,2,0)!=LUA_OK)return failure(L);
        frames++;
        if(t>=end)break;
        dt=limit((int)lua_tointeger(L,-2),16,500);
        if(t+dt>end)dt=end-t;
        lua_pop(L,2);t+=dt;
    }
    size_t length;
    const char *report=lua_tolstring(L,-1,&length);
    if(!report||length>159){fputs("invalid status text\n",stderr);return 2;}
    uint32_t header[4]={(uint32_t)length,frames,enabled?light:0,turn};
    if(!enabled||!light)memset(pixels,0,sizeof pixels);
    fwrite(header,1,sizeof header,stdout);fwrite(report,1,length,stdout);
    fwrite(pixels,1,sizeof pixels,stdout);lua_close(L);free(font);
    return ferror(stdout)?1:0;
}
