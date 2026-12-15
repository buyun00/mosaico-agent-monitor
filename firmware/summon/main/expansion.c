#include "summon.h"
#include "mosaico_module_camera.h"
#include "mosaico_module_interact.h"
#include "mosaico_module_joystick.h"
#include "driver/jpeg_encode.h"
#include "esp_cache.h"
#include <sys/stat.h>
#include "driver/ppa.h"

static ppa_client_handle_t ppa;
static uint16_t *view;
static void release_view(void){
    free(view);view=NULL;
    if(ppa){ppa_unregister_client(ppa);ppa=NULL;}
}

static mosaico_camera_handle_t cam;
bool camera_active(void){return cam!=NULL;}
static mosaico_interact_handle_t panel[2];
static mosaico_joystick_handle_t stick[2];
static uint32_t started[2];
static int get_slot(lua_State *L){
    const char *s=luaL_checkstring(L,1);
    if(!strcmp(s,"left"))return 0;
    if(!strcmp(s,"right"))return 1;
    return luaL_argerror(L,1,"left or right");
}
static esp_err_t close_slot(int s){
    esp_err_t e=ESP_OK;
    if(panel[s]){
        mosaico_interact_led_clear(panel[s]);
        e=mosaico_interact_close(panel[s]);if(!e)panel[s]=NULL;
    }
    if(stick[s]){e=mosaico_joystick_del(stick[s]);if(!e)stick[s]=NULL;}
    if(!s&&cam){e=mosaico_camera_del(cam);if(!e)cam=NULL;release_view();}
    return e;
}
void bus_lua(lua_State *L);
void expansions_release(void){close_slot(0);close_slot(1);bus_release();}
static int close_module(lua_State *L){return result(L,close_slot(get_slot(L)));}
void expansions_poll(void){
    if(!sys.slots)return;
    for(int s=0;s<2;s++){
        mosaico_module_mgr_info_t i={0};
        if(mosaico_module_mgr_get_info(s,&i))continue;
        if(i.presence!=MOSAICO_MODULE_PRESENCE_ABSENT)bus_on_attach(s);
        const char *name="unknown";
        if(i.presence==MOSAICO_MODULE_PRESENCE_ABSENT){
            close_slot(s);name="empty";
        }else if(i.descriptor_state==MOSAICO_MODULE_DESCRIPTOR_VALID){
            switch(i.eeprom.board_type){
                case MOSAICO_BOARD_TYPE_INTERACT:name="interact";break;
                case MOSAICO_BOARD_TYPE_HANDLE:name="joystick";break;
                case MOSAICO_BOARD_TYPE_CAMERA:name="camera";break;
                default:name=mosaico_module_mgr_type_to_name(i.eeprom.board_type);break;
            }
        }
        strlcpy(s?sys.right:sys.left,name?name:"unknown",24);
    }
}
static int slot_info(lua_State *L){
    int s=get_slot(L);mosaico_module_mgr_info_t i={0};
    TRY(mosaico_module_mgr_get_info(s,&i));
    lua_newtable(L);integer(L,"presence",i.presence);integer(L,"descriptor",i.descriptor_state);
    integer(L,"owner",i.owner_state);integer(L,"address",i.eeprom_addr);integer(L,"generation",i.generation);
    str(L,"kind",s?sys.right:sys.left);
    if(i.descriptor_state==MOSAICO_MODULE_DESCRIPTOR_VALID){
        integer(L,"type",i.eeprom.board_type);integer(L,"id",i.eeprom.board_id);
        integer(L,"hw",i.eeprom.hw_version);integer(L,"sw",i.eeprom.sw_version);
        integer(L,"vendor",i.eeprom.vendor_id);integer(L,"flags",i.eeprom.board_flags);
        lua_pushlstring(L,i.eeprom.board_name,strnlen(i.eeprom.board_name,32));lua_setfield(L,-2,"name");
        lua_pushlstring(L,(char*)i.eeprom.param_data,limit(i.eeprom.param_length,0,64));lua_setfield(L,-2,"params");
    }
    return 1;
}
static int scan(lua_State *L){return result(L,mosaico_module_mgr_request_rescan(get_slot(L)));}
static int panel_open(lua_State *L){
    int s=get_slot(L);const char *mode=luaL_optstring(L,2,"auto");
    mosaico_interact_config_t cfg=MOSAICO_INTERACT_DEFAULT_CONFIG();
    cfg.slot=s;cfg.discovery_timeout_ms=250;cfg.led_brightness=val(L,3,42,0,255);
    if(!strcmp(mode,"key"))cfg.button_mode=MOSAICO_INTERACT_BUTTON_MODE_GPIO;
    else if(!strcmp(mode,"touch"))cfg.button_mode=MOSAICO_INTERACT_BUTTON_MODE_TOUCH;
    else if(strcmp(mode,"auto"))return fail(L,"mode");
    if(panel[s]){TRY(close_slot(s));}
    bus_on_attach(s);
    TRY(mosaico_interact_open(&cfg,&panel[s]));started[s]=now_ms();
    mosaico_interact_info_t info;TRY(mosaico_interact_get_info(panel[s],&info));
    lua_pushstring(L,info.button_mode==MOSAICO_INTERACT_BUTTON_MODE_TOUCH?"touch":"key");return 1;
}
static int panel_read(lua_State *L){
    int s=get_slot(L);if(!panel[s])return fail(L,"not open");
    mosaico_interact_inputs_t i;
    TRY(mosaico_interact_read_inputs(panel[s],&i));
    lua_newtable(L);boolean(L,"left",i.left_pressed);boolean(L,"right",i.right_pressed);
    integer(L,"light",i.light_level);integer(L,"raw",i.light_raw);
    boolean(L,"warm",now_ms()-started[s]>=60000);boolean(L,"motion",i.motion_detected);return 1;
}
static mosaico_interact_rgb_t rgb24(int c){return (mosaico_interact_rgb_t){c>>16,c>>8,c};}
static int panel_led(lua_State *L){
    int s=get_slot(L);if(!panel[s])return fail(L,"not open");
    if(lua_istable(L,2)){
        mosaico_interact_rgb_t colors[6];
        for(int i=0;i<6;i++){lua_rawgeti(L,2,i+1);colors[i]=rgb24(arg(L,-1,0,0xffffff));lua_pop(L,1);}
        return result(L,mosaico_interact_led_write(panel[s],colors,6));
    }
    int c=arg(L,2,0,0xffffff);
    if(!lua_isnoneornil(L,3))return result(L,mosaico_interact_led_set(panel[s],arg(L,3,1,6)-1,rgb24(c)));
    return result(L,c?mosaico_interact_led_fill(panel[s],rgb24(c)):mosaico_interact_led_clear(panel[s]));
}
static int panel_ir(lua_State *L){
    int s=get_slot(L);if(!panel[s])return fail(L,"not open");
    return result(L,mosaico_interact_ir_send_nec(panel[s],arg(L,2,0,255),arg(L,3,0,255)));
}
static int joystick_open(lua_State *L){
    int s=get_slot(L);if(stick[s])return result(L,ESP_OK);
    mosaico_joystick_config_t cfg=MOSAICO_JOYSTICK_DEFAULT_CONFIG();
    cfg.slot=s;cfg.discovery_timeout_ms=250;cfg.deadzone=val(L,2,8,0,45)/100.f;
    bus_on_attach(s);
    return result(L,mosaico_joystick_new(&cfg,&stick[s]));
}
static int joystick_read(lua_State *L){
    int s=get_slot(L);if(!stick[s])return fail(L,"not open");
    mosaico_joystick_data_t j;TRY(mosaico_joystick_read(stick[s],&j));lua_newtable(L);
    number(L,"x",j.x);number(L,"y",j.y);integer(L,"raw_x",j.raw_x);integer(L,"raw_y",j.raw_y);
    integer(L,"state",j.state);boolean(L,"ready",j.state==MOSAICO_JOYSTICK_READY);
    integer(L,"center_x",j.calibration.center_x);integer(L,"center_y",j.calibration.center_y);
    lua_newtable(L);for(int i=0;i<5;i++){lua_pushboolean(L,j.buttons[i]);lua_rawseti(L,-2,i+1);}
    lua_setfield(L,-2,"keys");return 1;
}
static int joystick_cal(lua_State *L){
    int s=get_slot(L);return result(L,stick[s]?mosaico_joystick_recalibrate(stick[s]):ESP_ERR_INVALID_STATE);
}
static int camera_info(lua_State *L){
    if(!cam)return fail(L,"closed");
    mosaico_camera_info_t i;mosaico_camera_pipeline_stats_t p;
    TRY(mosaico_camera_get_info(cam,&i));TRY(mosaico_camera_get_pipeline_stats(cam,&p));
    lua_newtable(L);integer(L,"width",i.width);integer(L,"height",i.height);integer(L,"fps",i.frame_rate);
    integer(L,"stride",i.bytes_per_line?i.bytes_per_line:i.width*2);integer(L,"buffers",i.buffer_count);
    integer(L,"frame_size",i.frame_buffer_size);boolean(L,"streaming",p.streaming);boolean(L,"sleeping",p.power_down);
    integer(L,"outstanding",p.outstanding_count);str(L,"format","UYVY");return 1;
}
static int camera_open(lua_State *L){
    if(cam)return camera_info(L);
    mosaico_camera_config_t cfg=MOSAICO_CAMERA_DEFAULT_CONFIG();
    cfg.slot=MOSAICO_MODULE_MGR_SLOT_LEFT;cfg.discovery_timeout_ms=380;cfg.frame_timeout_ms=350;
    cfg.width=val(L,1,0,0,1280);cfg.height=val(L,2,0,0,768);
    bus_on_attach(0);
    TRY(mosaico_camera_new(&cfg,&cam));esp_err_t e=mosaico_camera_open(cam);
    if(!e)e=mosaico_camera_start_stream(cam);
    if(e){if(!mosaico_camera_del(cam))cam=NULL;return result(L,e);}
    return camera_info(L);
}
static int camera_close(lua_State *L){
    if(cam){TRY(mosaico_camera_del(cam));cam=NULL;release_view();}
    return result(L,ESP_OK);
}
static int camera_sleep(lua_State *L){
    if(!cam)return fail(L,"closed");
    return result(L,mosaico_camera_set_power_down(cam,lua_toboolean(L,1)));
}
static int camera_restart(lua_State *L){
    return result(L,cam?mosaico_camera_restart(cam):ESP_ERR_INVALID_STATE);
}
static int exposure(lua_State *L){
    if(!cam)return fail(L,"closed");
    if(!lua_isnoneornil(L,1))return result(L,mosaico_camera_set_exposure(cam,arg(L,1,0,65535)));
    int32_t v;TRY(mosaico_camera_get_exposure(cam,&v));lua_pushinteger(L,v);return 1;
}
static int flash(lua_State *L){
    if(!cam)return fail(L,"closed");
    int ms=val(L,1,36,1,100);bool strobe=lua_toboolean(L,2);
    TRY(strobe?mosaico_camera_strobe_trigger(cam):mosaico_camera_flash_trigger(cam));
    vTaskDelay(pdMS_TO_TICKS(ms));
    return result(L,strobe?mosaico_camera_strobe_stop(cam):mosaico_camera_flash_stop(cam));
}
static int live_stream(lua_State *L){
    if(!cam)return fail(L,"closed");
    return result(L,lua_toboolean(L,1)?mosaico_camera_start_stream(cam):mosaico_camera_stop_stream(cam));
}
static int skip_frames(lua_State *L){
    if(!cam)return fail(L,"closed");
    return result(L,mosaico_camera_discard_frames(cam,arg(L,1,1,4)));
}
static bool valid_frame(mosaico_camera_frame_t *f){
    if(!f->bytes_per_line)f->bytes_per_line=f->width*2;
    return f->data&&f->pixel_format==V4L2_PIX_FMT_UYVY&&f->height>=480&&f->height<=1024&&f->width<=1600&&
        f->width>=f->height&&!(f->bytes_per_line&1)&&f->bytes_per_line>=f->width*2&&
        f->bytes_per_line<=4096&&f->size>=f->bytes_per_line*f->height;
}
// PPA conversion follows the official upright left-slot view. Keep full resolution for photos.
static esp_err_t convert(mosaico_camera_frame_t *f,uint16_t *out,bool square,bool mirror){
    if(!valid_frame(f))return ESP_ERR_INVALID_RESPONSE;
    if(!ppa){
        ppa_client_config_t cfg={.oper_type=PPA_OPERATION_SRM,.max_pending_trans_num=1};
        esp_err_t e=ppa_register_client(&cfg,&ppa);if(e)return e;
    }
    unsigned crop=f->height>=640?640:480;
    unsigned w=square?crop:f->width,h=square?crop:f->height;
    unsigned ow=square?W:h,oh=square?H:w,bytes=ow*oh*2;
    float scale=square?(float)W/crop:1;
    const int inv=ESP_CACHE_MSYNC_FLAG_DIR_M2C|ESP_CACHE_MSYNC_FLAG_INVALIDATE;
    esp_err_t e=esp_cache_msync((void*)f->data,f->size,inv);
    if(!e)e=esp_cache_msync(out,bytes,ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    if(e)return e;
    ppa_srm_oper_config_t op={
        .in={.buffer=f->data,.pic_w=f->bytes_per_line/2,.pic_h=f->height,
            .block_w=w,.block_h=h,.block_offset_x=((f->width-w)/2)&~1u,.block_offset_y=((f->height-h)/2)&~1u,
            .srm_cm=PPA_SRM_COLOR_MODE_YUV422_UYVY,.yuv_range=PPA_COLOR_RANGE_LIMIT,
            .yuv_std=PPA_COLOR_CONV_STD_RGB_YUV_BT601},
        .out={.buffer=out,.buffer_size=bytes,.pic_w=ow,.pic_h=oh,.srm_cm=PPA_SRM_COLOR_MODE_RGB565},
        .scale_x=scale,.scale_y=scale,.rotation_angle=PPA_SRM_ROTATION_ANGLE_270,.mirror_x=mirror,.mirror_y=true,
        .mode=PPA_TRANS_MODE_BLOCKING};
    e=ppa_do_scale_rotate_mirror(ppa,&op);
    return e?e:esp_cache_msync(out,bytes,inv);
}
static esp_err_t read_preview(bool mirror){
    if(!cam)return ESP_ERR_INVALID_STATE;
    if(!view)view=heap_caps_aligned_calloc(128,W*H,2,MALLOC_CAP_SPIRAM|MALLOC_CAP_DMA|MALLOC_CAP_8BIT);
    if(!view)return ESP_ERR_NO_MEM;
    mosaico_camera_frame_t f;
    esp_err_t e=mosaico_camera_get_frame(cam,&f);if(e)return e;
    e=convert(&f,view,true,mirror);
    esp_err_t release=mosaico_camera_return_frame(cam,&f);
    return e?e:release;
}
static int read_pixels(lua_State *L){
    TRY(read_preview(lua_toboolean(L,1)));
    lua_pushlstring(L,(const char*)view,W*H*2);
    return 1;
}
static int preview(lua_State *L){
    if(!cam||!pixels)return fail(L,"closed");
    int size=val(L,1,480,40,480),x0=val(L,2,(480-size)/2,0,480-size),y0=val(L,3,(480-size)/2,0,480-size);
    TRY(read_preview(lua_toboolean(L,4)));
    for(int y=0;y<size;y++){
        uint16_t *line=view+(y*H/size)*W;
        for(int x=0;x<size;x++)pixels[(y+y0)*W+x+x0]=__builtin_bswap16(line[x*W/size]);
    }
    return result(L,ESP_OK);
}
static esp_err_t encode(mosaico_camera_frame_t *f,const char *path,int q,int *bytes){
    size_t out_sz;uint32_t written=0;
    jpeg_encode_memory_alloc_cfg_t mem={.buffer_direction=JPEG_ENC_ALLOC_OUTPUT_BUFFER};
    uint16_t *in=heap_caps_aligned_calloc(128,f->width*f->height,2,MALLOC_CAP_SPIRAM|MALLOC_CAP_DMA|MALLOC_CAP_8BIT);
    uint8_t *out=jpeg_alloc_encoder_mem(1024*1024,&mem,&out_sz);
    if(!in||!out){free(in);free(out);return ESP_ERR_NO_MEM;}
    esp_err_t e=convert(f,in,false,false);
    jpeg_encoder_handle_t h=NULL;
    jpeg_encode_engine_cfg_t cfg={.timeout_ms=700};
    if(!e)e=jpeg_new_encoder_engine(&cfg,&h);
    if(!e){
        jpeg_encode_cfg_t p={.width=f->height,.height=f->width,.image_quality=q,
            .src_type=JPEG_ENCODE_IN_FORMAT_RGB565,.sub_sample=JPEG_DOWN_SAMPLING_YUV422};
        e=jpeg_encoder_process(h,&p,(uint8_t*)in,f->width*f->height*2,out,out_sz,&written);
        jpeg_del_encoder_engine(h);
    }
    if(!e&&(!written||written>out_sz||!save_file(path,out,written)))e=ESP_FAIL;
    *bytes=written;free(in);free(out);return e;
}
static int capture(lua_State *L){
    if(!cam)return fail(L,"closed");
    char path[PATH_LEN];if(!path_for(path,luaL_checkstring(L,1),false))return fail(L,"filename");
    struct stat existing;
    if(!lua_toboolean(L,4)&&!stat(path,&existing))return fail(L,"file exists");
    int quality=val(L,2,85,0,98),bytes=0;bool use_flash=lua_toboolean(L,3);
    mosaico_camera_flash_state_t state={0};mosaico_camera_frame_t f;
    esp_err_t e=ESP_OK;
    if(use_flash){
        e=mosaico_camera_prepare_flash_capture(cam,&state);
        if(!e)e=mosaico_camera_flash_trigger(cam);
    }
    if(!e)e=mosaico_camera_get_frame(cam,&f);
    if(use_flash){mosaico_camera_flash_stop(cam);mosaico_camera_restore_flash_capture(cam,&state);}
    if(e)return result(L,e);
    if(!valid_frame(&f))e=ESP_ERR_INVALID_RESPONSE;
    else if(quality)e=encode(&f,path,quality,&bytes);
    else{bytes=f.size;e=esp_cache_msync((void*)f.data,bytes,ESP_CACHE_MSYNC_FLAG_DIR_M2C|ESP_CACHE_MSYNC_FLAG_INVALIDATE);
        if(!e&&!save_file(path,f.data,bytes))e=ESP_FAIL;}
    esp_err_t release=mosaico_camera_return_frame(cam,&f);
    if(e||release)return result(L,e?e:release);
    lua_pushinteger(L,bytes);return 1;
}
void expansions_lua(lua_State *L){
    MODULE("slot",{"info",slot_info},{"rescan",scan},{"close",close_module});
    MODULE("interact",{"open",panel_open},{"read",panel_read},{"led",panel_led},{"ir",panel_ir},{"close",close_module});
    MODULE("joystick",{"open",joystick_open},{"read",joystick_read},{"calibrate",joystick_cal},{"close",close_module});
    MODULE("camera",{"open",camera_open},{"close",camera_close},{"info",camera_info},{"preview",preview},
        {"read",read_pixels},{"stream",live_stream},{"discard",skip_frames},{"capture",capture},{"exposure",exposure},{"flash",flash},{"sleep",camera_sleep},{"restart",camera_restart});
    bus_lua(L);
}
