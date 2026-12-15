#include "summon.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "mosaico_module_mgr.h"
#include "esp_codec_dev.h"

static esp_lcd_touch_handle_t pad;
static esp_timer_handle_t motor_off;
static esp_codec_dev_handle_t mic,spk;
static int level=28,gain=24;
static void stop_motor(void *unused){bsp_motor_set_strength(0);}
static QueueHandle_t latest_battery;
static void gauge_task(void *unused){
    if(bsp_battery_init()!=ESP_OK){vTaskDelete(NULL);return;}
    // A complete BQ27220 sample spans many I2C calls. Don't stall the render task for it.
    for(;;){
        bsp_battery_status_t sample={0};
        sys.gauge=bsp_battery_read(&sample)==ESP_OK;
        if(sys.gauge)xQueueOverwrite(latest_battery,&sample);
        vTaskDelay(pdMS_TO_TICKS(15000));
    }
}
void board_init(void)
{
    bsp_board_variant_t v;
    if(bsp_board_variant_get(&v)||bsp_power_init()||bsp_power_set_vcc_3v3(true)||bsp_i2c_init()){
        strcpy(sys.error,"Board power/I2C");return;
    }
    sys.v12=v==BSP_BOARD_VARIANT_V1_2;
    gpio_config_t buttons={.pin_bit_mask=BIT64(BSP_BUTTON_AI_GPIO)|BIT64(BSP_BUTTON_BOOT_GPIO),
        .mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_ENABLE};
    gpio_config(&buttons);
    const esp_timer_create_args_t timer={.callback=stop_motor,.name="vibration"};
    sys.motor=bsp_motor_init()==ESP_OK&&esp_timer_create(&timer,&motor_off)==ESP_OK;
    sys.touch=bsp_touch_new(BSP_DISPLAY_ROTATE_0,&pad)==ESP_OK;
    sys.imu=bsp_imu_init()==ESP_OK&&bsp_imu_start(NULL)==ESP_OK;
    for(int i=0;i<2;i++)sys.mag[i]=bsp_magnetometer_init(i)==ESP_OK;
    sys.slots=mosaico_module_mgr_init(NULL)==ESP_OK;
    latest_battery=xQueueCreate(1,sizeof(bsp_battery_status_t));
    if(latest_battery)xTaskCreate(gauge_task,"battery",6144,NULL,3,NULL);
}
static int board_info(lua_State *L){
    lua_newtable(L);
    integer(L,"brightness",sys.brightness);str(L,"board",sys.v12?"V1.2":"V1.0");integer(L,"ms",now_ms());integer(L,"frames",sys.frames);
    integer(L,"heap",heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    integer(L,"psram",heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    boolean(L,"pending",sys.pending);boolean(L,"imu",sys.imu);boolean(L,"touch",sys.touch);
    boolean(L,"mag0",sys.mag[0]);boolean(L,"mag1",sys.mag[1]);boolean(L,"gauge",sys.gauge);
    boolean(L,"motor",sys.motor);boolean(L,"nand",sys.nand);boolean(L,"display",sys.display);
    str(L,"left",sys.left);str(L,"right",sys.right);
    return 1;
}
static int buttons(lua_State *L){
    lua_newtable(L);boolean(L,"ai",!gpio_get_level(BSP_BUTTON_AI_GPIO));
    boolean(L,"boot",!gpio_get_level(BSP_BUTTON_BOOT_GPIO));return 1;
}
static int touch(lua_State *L){
    esp_lcd_touch_point_data_t p[5];uint8_t n=0;
    bool interactive=lua_isboolean(L,1)&&lua_toboolean(L,1);
    esp_err_t e=sys.touch?esp_lcd_touch_read_data(pad):ESP_ERR_INVALID_STATE;
    // An ACK-only CST9220 report means the last decoded touch state still applies.
    if(e==ESP_OK||e==ESP_ERR_NOT_FINISHED)e=esp_lcd_touch_get_data(pad,p,&n,5);
    if(e&&!interactive)return result(L,e);
    if(e)n=0;
    lua_newtable(L);
    preview_touch(L,n>0);
    for(int i=0;i<n;i++){
        lua_newtable(L);integer(L,"x",p[i].x);integer(L,"y",p[i].y);integer(L,"strength",p[i].strength);
        lua_rawseti(L,-2,i+1);
    }
    return 1;
}
static int imu(lua_State *L){
    if(!sys.imu)return fail(L,"no IMU");
    float x,y,z,a,b,c;TRY(bsp_imu_get_accel(&x,&y,&z));TRY(bsp_imu_get_gyro(&a,&b,&c));
    lua_newtable(L);number(L,"x",x);number(L,"y",y);number(L,"z",z);
    number(L,"gx",a);number(L,"gy",b);number(L,"gz",c);return 1;
}
static int mag(lua_State *L){
    int id=arg(L,1,0,1);struct bmm150_mag_data data;
    if(!sys.mag[id])return fail(L,"no BMM150");
    TRY(bsp_magnetometer_read(id,&data));lua_newtable(L);
    number(L,"x",data.x);number(L,"y",data.y);number(L,"z",data.z);return 1;
}
static int battery(lua_State *L){
    if(!sys.gauge)return fail(L,"no gauge");
    bsp_battery_status_t s;
    if(!latest_battery||!xQueuePeek(latest_battery,&s,0))return fail(L,"no battery sample");
    lua_newtable(L);
    #define FIELD(k) number(L,#k,s.k)
    FIELD(voltage_mv);FIELD(current_ma);FIELD(temperature_c);FIELD(state_of_charge);
    FIELD(state_of_health);FIELD(remaining_capacity_mah);FIELD(full_charge_capacity_mah);
    FIELD(cycle_count);FIELD(average_current_ma);FIELD(average_power_mw);FIELD(max_load_current_ma);
    FIELD(standby_current_ma);FIELD(status_flags);FIELD(time_to_empty_min);FIELD(time_to_full_min);
    return 1;
}
static int buzz(lua_State *L){
    int ms=val(L,1,28,0,1200),percent=val(L,2,60,0,100);
    if(!sys.motor)return fail(L,"no motor");
    esp_timer_stop(motor_off);TRY(bsp_motor_set_strength(ms?percent:0));
    if(ms&&esp_timer_start_once(motor_off,ms*1000)!=ESP_OK){stop_motor(NULL);return fail(L,"timer");}
    return result(L,ESP_OK);
}
static int led(lua_State *L){
    if(sys.v12)return fail(L,"V1.2 has no onboard LED");
    TRY(bsp_led_init());return result(L,bsp_led_set(lua_toboolean(L,1)));
}
static esp_err_t codec(bool input){
    esp_codec_dev_handle_t *dev=input?&mic:&spk;
    if(*dev)return ESP_OK;
    if(!bus_claim_audio())return ESP_ERR_INVALID_STATE;
    esp_codec_dev_handle_t h=input?bsp_audio_codec_microphone_init():bsp_audio_codec_speaker_init();
    esp_codec_dev_sample_info_t format={.sample_rate=48000,.bits_per_sample=16,.channel=2};
    if(!h||esp_codec_dev_open(h,&format)!=ESP_CODEC_DEV_OK)return ESP_FAIL;
    *dev=h;return input?esp_codec_dev_set_in_gain(h,gain):esp_codec_dev_set_out_vol(h,level);
}
static int audio_level(lua_State *L){
    level=val(L,1,level,0,100);gain=val(L,2,gain,0,42);
    if(spk){TRY(esp_codec_dev_set_out_vol(spk,level));}
    if(mic){TRY(esp_codec_dev_set_in_gain(mic,gain));}
    return result(L,ESP_OK);
}
static int record(lua_State *L){
    int n=val(L,1,960,32,12000)*4;TRY(codec(true));
    luaL_Buffer b;char *p=luaL_buffinitsize(L,&b,n);
    int e=esp_codec_dev_read(mic,p,n);luaL_pushresultsize(&b,e?0:n);
    if(e)return result(L,e);
    return 1;
}
static int play(lua_State *L){
    size_t n;const char *p=luaL_checklstring(L,1,&n);
    if(!n||n%4||n>96000)return fail(L,"48 kHz stereo PCM16, 1-24000 frames");
    TRY(codec(false));
    void *copy=ram(n);if(!copy)return fail(L,"memory");memcpy(copy,p,n);
    esp_err_t e=esp_codec_dev_write(spk,copy,n);free(copy);return result(L,e);
}
static int tone(lua_State *L){
    int hz=arg(L,1,45,12000),frames=val(L,2,60,1,400)*48;
    TRY(codec(false));int16_t buffer[480];
    for(int pos=0;pos<frames;){
        int n=limit(frames-pos,1,240);
        for(int i=0;i<n;i++,pos++){
            int edge=limit(pos<frames-pos?pos:frames-pos,0,240);
            buffer[i*2]=buffer[i*2+1]=(int16_t)(7000*sinf((float)pos*hz*(6.2831853f/48000))*edge/240);
        }
        TRY(esp_codec_dev_write(spk,buffer,n*4));
    }
    return result(L,ESP_OK);
}
static int audio_close(lua_State *L){
    if(mic){esp_codec_dev_close(mic);mic=NULL;}
    if(spk){esp_codec_dev_close(spk);spk=NULL;}
    return 0;
}
static int sleep_for(lua_State *L){
    int sec=arg(L,1,1,86400);
    if(sys.pending)return fail(L,"trial firmware");
    TRY(esp_sleep_enable_timer_wakeup((uint64_t)sec*1000000));
    reset_outputs();bsp_power_enter_deep_sleep();
}
static int power_down(lua_State *L){
    if(sys.pending||!lua_toboolean(L,1))return fail(L,"confirm shutdown");
    reset_outputs();TRY(bsp_power_prepare_sleep());return result(L,bsp_power_set_shutdown(true));
}
void board_release(void){
    if(sys.motor){esp_timer_stop(motor_off);stop_motor(NULL);}
    audio_close(NULL);
}
void board_lua(lua_State *L){
    MODULE("board",{"info",board_info},{"buttons",buttons},{"touch",touch},{"battery",battery},
        {"led",led},{"sleep",sleep_for},{"poweroff",power_down});
    MODULE("imu",{"read",imu},{"mag",mag});
    MODULE("haptic",{"buzz",buzz});
    MODULE("audio",{"level",audio_level},{"read",record},{"play",play},{"tone",tone},{"close",audio_close});
}
