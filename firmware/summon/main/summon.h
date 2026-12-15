#pragma once
#include "lua_api.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "bsp/esp_mosaico.h"
static inline uint32_t now_ms(void){return (uint32_t)(esp_timer_get_time()/1000);}
static inline void *ram(size_t n){return heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);}
static inline int result(lua_State *L,esp_err_t e){if(e) return fail(L,esp_err_to_name(e));lua_pushboolean(L,1);return 1;}
#define TRY(e) do{esp_err_t _err=(e); if(_err) return result(L,_err);}while(0)
typedef struct {
    uint32_t boot,frames,seq,last_present,rx_at,received,events;
    bool ready,pending,display,touch,imu,motor,mag[2],gauge,slots,nand,fs,v12;
    int lcd_error,nand_error,stage,script,brightness;
    char error[144],app[48],left[24],right[24],report[160];
    bool full_font;
} status_t;
extern status_t sys;
extern char root_path[24];
extern uint16_t *pixels;
extern QueueHandle_t rx_queue,tx_queue;
typedef struct {size_t len; char data[];} message_t;
enum { SHOT=15, SHOT_PART, SHOT_END };
void preview_init(void);
void preview_reset(void);
void preview_touch(lua_State *L,bool physical);
void preview_present(bool lit);
void preview_expire(void);
int preview_usb(int op,const uint8_t *data,int len,char *out);
bool camera_active(void);
bool screen_lit(void);
void board_init(void);
void board_lua(lua_State *L);
void board_release(void);
bool bus_claim_audio(void);
void bus_on_attach(int s);
void bus_release(void);
void expansions_lua(lua_State *L);
void expansions_release(void);
void expansions_poll(void);
void radio_lua(lua_State *L);
void radio_release(void);
void screen_init(void);
void screen_lua(lua_State *L);
void font_reload(void);
void screen_prepare(void);
void font_poll(void);
esp_err_t present(void);
void storage_init(void);
void storage_lua(lua_State *L);
bool path_for(char *out,const char *name,bool internal);
uint8_t *load_file(const char *path,size_t max,size_t *size);
bool save_file(const char *path,const void *data,size_t len);
bool start_usb(void);
void vm_task(void *arg);
bool request_script(int mode,char *err,size_t cap);
void reset_outputs(void);
void push_json(lua_State *L,const cJSON *item,int level);
