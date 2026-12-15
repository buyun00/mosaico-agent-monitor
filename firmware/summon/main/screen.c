#include "summon.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_cache.h"
#include "driver/jpeg_decode.h"

static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t idle;
static bool lit=true;
bool screen_lit(void){return lit;}
uint16_t *pixels;
static const uint8_t builtin[] __attribute__((aligned(4)))={
#include "font.inc"
};
#include "render.inc"
static uint8_t *external;
typedef struct { uint8_t *buf; size_t len; } loaded_font_t;
static QueueHandle_t font_queue;
static bool loading,reload_again;
static bool IRAM_ATTR flushed(esp_lcd_panel_io_handle_t io,esp_lcd_panel_io_event_data_t *ev,void *ctx)
{
    BaseType_t w=pdFALSE;xSemaphoreGiveFromISR(idle,&w);return w;
}
void screen_init(void){
    pixels=heap_caps_aligned_calloc(64,W*H,2,MALLOC_CAP_SPIRAM|MALLOC_CAP_DMA|MALLOC_CAP_8BIT);
    idle=xSemaphoreCreateBinary();
    if(!idle||!pixels){sys.lcd_error=ESP_ERR_NO_MEM;return;}
    sys.lcd_error=bsp_display_new(NULL,&panel);
    if(sys.lcd_error)return;
    esp_lcd_panel_io_callbacks_t cbs={.on_color_trans_done=flushed};
    sys.lcd_error=esp_lcd_panel_io_register_event_callbacks(bsp_display_get_panel_io(),&cbs,NULL);
    if(!sys.lcd_error){sys.display=true;sys.brightness=56;bsp_display_brightness_set(sys.brightness);}
}
esp_err_t present(void){
    if(!lit)return ESP_OK;
    // The CO5300 needs wire-order pixels. The BSP splits one window into DMA descriptors.
    esp_err_t e=esp_lcd_panel_draw_bitmap(panel,0,0,W,H,pixels);
    if(e)return e;
    return xSemaphoreTake(idle,pdMS_TO_TICKS(280))?ESP_OK:ESP_ERR_TIMEOUT;
}
void screen_prepare(void){
    if(!sys.display)return;
    if(!lit){bsp_display_on();lit=true;}
    if(bsp_display_get_rotation()!=0)bsp_display_set_rotation(BSP_DISPLAY_ROTATE_0);
    if(sys.brightness!=56)bsp_display_brightness_set(56);
    sys.brightness=56;
}
static void adopt_font(uint8_t *buf,size_t n){
    free(external);external=buf;
    render_font(external?external:builtin,external?n:sizeof builtin);
    sys.full_font=external!=NULL;
}
static void font_worker(void *unused){
    loaded_font_t f={0};char path[PATH_LEN];
    // Keep the first frame and the OTA deadline independent of a large optional asset.
    while(sys.pending||!sys.ready)vTaskDelay(pdMS_TO_TICKS(100));
    if(path_for(path,"font.bin",false)){
        FILE *in=fopen(path,"rb");
        if(in){
            if(!fseek(in,0,SEEK_END)){
                long n=ftell(in);
                if(n>16&&n<=3500000&&!fseek(in,0,SEEK_SET)&&(f.buf=ram(n))){
                    while(f.len<n){
                        int want=limit(n-f.len,1,16384);
                        size_t got=fread(f.buf+f.len,1,want,in);
                        if(got!=want)break;
                        f.len+=got;vTaskDelay(1);
                    }
                    uint32_t entries=0;
                    if(f.len>=4)memcpy(&entries,f.buf,4);
                    if(f.len!=n||entries<95||entries>9000||4+entries*8>=f.len){
                        free(f.buf);f.buf=NULL;
                    }
                }
            }
            fclose(in);
        }
    }
    xQueueSend(font_queue,&f,portMAX_DELAY);vTaskDelete(NULL);
}
void font_reload(void){
    if(!glyphs)adopt_font(NULL,0);
    if(!sys.fs)return;
    if(loading){reload_again=true;return;}
    if(!font_queue)font_queue=xQueueCreate(1,sizeof(loaded_font_t));
    if(font_queue)loading=xTaskCreatePinnedToCore(font_worker,"font",6144,NULL,2,NULL,0)==pdPASS;
}
void font_poll(void){
    loaded_font_t f;
    if(font_queue&&xQueueReceive(font_queue,&f,0)){
        loading=false;
        if(f.buf)adopt_font(f.buf,f.len);
        if(reload_again){reload_again=false;font_reload();}
    }
}
static int brightness(lua_State *L){
    int b=arg(L,1,0,100);if(!sys.display)return fail(L,"no panel");
    TRY(bsp_display_brightness_set(b));sys.brightness=b;return result(L,ESP_OK);
}
static int power(lua_State *L){
    bool on=lua_toboolean(L,1);if(!sys.display)return fail(L,"no panel");
    if(on!=lit){TRY(on?bsp_display_on():bsp_display_off());lit=on;}
    return result(L,ESP_OK);
}
static int rotate(lua_State *L){
    int r=arg(L,1,0,270);if(r%90)return fail(L,"right angles only");
    return result(L,bsp_display_set_rotation(r));
}
static int decode_jpeg(lua_State *L){
    int side=val(L,2,480,16,480);
    char path[PATH_LEN];size_t n=0;
    if(!path_for(path,luaL_checkstring(L,1),false))return fail(L,"filename");
    // Allocate the Lua result before borrowing DMA buffers. A Lua out-of-memory error cannot leak them.
    luaL_Buffer buffer;uint8_t *dst=(uint8_t*)luaL_buffinitsize(L,&buffer,side*side*2);
    uint8_t *src=load_file(path,1536*1024,&n);
    if(!src){luaL_pushresultsize(&buffer,0);lua_pop(L,1);return fail(L,"JPEG not found or too large");}
    jpeg_decode_picture_info_t info={0};
    esp_err_t e=jpeg_decoder_get_info(src,n,&info);
    if(!e&&(!info.width||!info.height||info.width>1600||info.height>1600))e=ESP_ERR_INVALID_SIZE;
    jpeg_decoder_handle_t h=NULL;
    jpeg_decode_engine_cfg_t engine={.timeout_ms=550};
    if(!e)e=jpeg_new_decoder_engine(&engine,&h);
    int w=0,b=0;uint32_t got=0;
    if(!e){
        size_t capacity;
        jpeg_decode_memory_alloc_cfg_t alloc={.buffer_direction=JPEG_DEC_ALLOC_OUTPUT_BUFFER};
        jpeg_decode_cfg_t cfg={.output_format=JPEG_DECODE_OUT_FORMAT_RGB565,
            .rgb_order=JPEG_DEC_RGB_ELEMENT_ORDER_BGR,.conv_std=JPEG_YUV_RGB_CONV_STD_BT601};
        int stride=(info.width+15)&~15,rows=(info.height+15)&~15;
        uint8_t *out=jpeg_alloc_decoder_mem(stride*rows*2,&alloc,&capacity);
        if(!out)e=ESP_ERR_NO_MEM;
        else e=jpeg_decoder_process(h,&cfg,src,n,out,capacity,&got);
        if(!e){
            if(info.sample_method==JPEG_DOWN_SAMPLING_YUV444||info.sample_method==JPEG_DOWN_SAMPLING_GRAY)
                stride=(info.width+7)&~7;
            if(got<stride*info.height*2)e=ESP_ERR_INVALID_SIZE;
        }
        if(!e){
            int longest=info.width>info.height?info.width:info.height;
            w=limit(info.width*side/longest,1,side);b=limit(info.height*side/longest,1,side);
            for(int y=0;y<b;y++){
                uint8_t *line=out+(y*info.height/b)*stride*2;
                for(int x=0;x<w;x++)memcpy(dst+(y*w+x)*2,line+(x*info.width/w)*2,2);
            }
        }
        free(out);jpeg_del_decoder_engine(h);
    }
    free(src);
    luaL_pushresultsize(&buffer,w*b*2);
    if(e){lua_pop(L,1);return result(L,e);}
    lua_pushinteger(L,w);lua_pushinteger(L,b);return 3;
}
