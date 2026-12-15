#include "summon.h"
#include "mosaico_module_mgr.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/uart.h"
#include "driver/ledc.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_rom_sys.h"
#include "driver/ana_cmpr.h"
#include "touch_sensor_lowlevel.h"
#include "esp_private/gpio.h"
#include "soc/dac_struct.h"
#include "soc/lp_peri_clkrst_struct.h"
extern dac_dev_t LP_DAC;
enum { PINS=13 };
static bool used[2][PINS],serial_open,audio_owned,dac_enabled[2];
static int tx=-1,rx=-1,pwm=-1;
static adc_oneshot_unit_handle_t adc[2];
// Header positions 2,4,6,8,12,11,1,3,5,7,9,13,15. EEPROM select and I2C stay with the BSP.
static const int gp[2][PINS]={{53,48,13,12,4,15,55,19,18,17,16,33,34},
                              {46,47,11,10,5,38,49,52,54,37,40,59,58}};
bool bus_claim_audio(void){
    // The BSP keeps the I2S interface allocated even after closing both codecs.
    for(int i=6;i<=10;i++)if(used[1][i])return false;
    audio_owned=true;
    return true;
}
static int which(lua_State *L){
    const char *name=luaL_checkstring(L,1);
    if(!strcmp(name,"left"))return 0;
    if(!strcmp(name,"right"))return 1;
    return luaL_argerror(L,1,"slot");
}
static int pin(lua_State *L,int k){
    int s=which(L),idx=arg(L,k,1,PINS)-1;
    mosaico_module_mgr_info_t i;
    if(mosaico_module_mgr_get_info(s,&i)||i.presence!=MOSAICO_MODULE_PRESENCE_ABSENT||
       i.owner_state!=MOSAICO_MODULE_OWNER_FREE)return luaL_error(L,"expansion slot occupied");
    int p=gp[s][idx];
    if(s && idx>=11)return luaL_error(L,"RX0/TX0 reserved for console");
    if(s&&idx>=6&&audio_owned)return luaL_error(L,"I2S in use");
    if(p==tx||p==rx||p==pwm||(idx==4&&dac_enabled[s]))return luaL_error(L,"pin busy");
    used[s][idx]=true;return p;
}
static int pins(lua_State *L){
    int s=which(L);lua_newtable(L);
    for(int i=0;i<PINS;i++){lua_pushinteger(L,gp[s][i]);lua_rawseti(L,-2,i+1);}return 1;
}
static int digital(lua_State *L){
    int p=pin(L,2);
    if(lua_isnoneornil(L,3)){
        TRY(gpio_set_direction(p,GPIO_MODE_INPUT));TRY(gpio_set_pull_mode(p,lua_toboolean(L,4)?GPIO_PULLUP_ONLY:GPIO_FLOATING));
        lua_pushboolean(L,gpio_get_level(p));return 1;
    }
    TRY(gpio_set_level(p,lua_toboolean(L,3)));return result(L,gpio_set_direction(p,GPIO_MODE_OUTPUT));
}
static int analog(lua_State *L){
    int p=pin(L,2);adc_unit_t unit;adc_channel_t ch;
    TRY(adc_oneshot_io_to_channel(p,&unit,&ch));
    if(unit>=2)return fail(L,"ADC unavailable");
    if(!adc[unit]){adc_oneshot_unit_init_cfg_t init={.unit_id=unit};TRY(adc_oneshot_new_unit(&init,&adc[unit]));}
    adc_oneshot_chan_cfg_t cfg={.atten=ADC_ATTEN_DB_12,.bitwidth=ADC_BITWIDTH_DEFAULT};
    TRY(adc_oneshot_config_channel(adc[unit],ch,&cfg));
    int v;TRY(adc_oneshot_read(adc[unit],ch,&v));lua_pushinteger(L,v);return 1;
}
// This S31 preview SDK predates the public DAC driver. Use only its LP_DAC DC data path.
// The shared 40 MHz XTAL clock is divided to 1 MHz for the two low-speed buffers.
static void dac_stop(int s){
    if(!dac_enabled[s])return;
    if(s){LP_DAC.pad_cfg.xpd_pad_1=0;LP_DAC.pad_cfg.dbuf_ls_pad_1=0;}
    else{LP_DAC.pad_cfg.xpd_pad_0=0;LP_DAC.pad_cfg.dbuf_ls_pad_0=0;}
    dac_enabled[s]=false;
    if(!dac_enabled[1-s]){
        LP_DAC.sintx_timer_cfg.sintx_timer_en=0;
        LP_PERI_CLKRST.dac_ctrl.lp_dac_clk_en=0;
    }
    gpio_reset_pin(gp[s][4]);
}
static int dac_write(lua_State *L){
    int s=which(L);
    if(lua_isnoneornil(L,2)){dac_stop(s);return result(L,ESP_OK);}
    int code=arg(L,2,0,4095);
    if(!dac_enabled[s]){
        lua_pushinteger(L,5);
        int p=pin(L,lua_gettop(L));lua_pop(L,1);
        TRY(gpio_config_as_analog(p));
        if(!dac_enabled[1-s]){
            LP_PERI_CLKRST.dac_ctrl.lp_dac_rst_en=1;
            LP_PERI_CLKRST.dac_ctrl.lp_dac_rst_en=0;
            LP_PERI_CLKRST.dac_ctrl.lp_dac_clk_sel=1;
            LP_PERI_CLKRST.dac_ctrl.lp_dac_div_num=0;
            LP_PERI_CLKRST.dac_ctrl.lp_dac_clk_en=1;
            LP_DAC.pad_cfg.div_num=CONFIG_XTAL_FREQ-1;
            LP_DAC.sintx_cfg.val=0;
            LP_DAC.sintx_timer_cfg.sintx_timer_target=0;
            LP_DAC.sintx_timer_cfg.sintx_timer_en=1;
        }
        dac_enabled[s]=true;
    }
    if(s){
        LP_DAC.sintx_data.dc_2=code;
        LP_DAC.data_output_cfg.pad_1_data_sel=0;LP_DAC.pad_cfg.hs_mode_pad_1=0;
        LP_DAC.pad_cfg.dbuf_range_ls_pad_1=1;LP_DAC.pad_cfg.dbuf_ls_pad_1=1;LP_DAC.pad_cfg.xpd_pad_1=1;
    }else{
        LP_DAC.sintx_data.dc_1=code;
        LP_DAC.data_output_cfg.pad_0_data_sel=0;LP_DAC.pad_cfg.hs_mode_pad_0=0;
        LP_DAC.pad_cfg.dbuf_range_ls_pad_0=1;LP_DAC.pad_cfg.dbuf_ls_pad_0=1;LP_DAC.pad_cfg.xpd_pad_0=1;
    }
    return result(L,ESP_OK);
}
static int compare(lua_State *L){
    int p=pin(L,2),ref=arg(L,3,0,7);
    if(p!=37&&p!=38&&p!=40)return fail(L,"COMP unavailable");
    ana_cmpr_handle_t h;
    ana_cmpr_config_t cfg={.unit=0,.clk_src=ANA_CMPR_CLK_SRC_DEFAULT,.ref_src=ANA_CMPR_REF_SRC_INTERNAL,
        .cross_type=ANA_CMPR_CROSS_ANY,.src_chan0_gpio=p,.resample_limit=1};
    ana_cmpr_internal_ref_config_t r={.ref_volt=ref};
    TRY(ana_cmpr_new_unit(&cfg,&h));
    bool high=false;
    esp_err_t e=ana_cmpr_set_internal_reference(h,&r);
    if(!e)e=ana_cmpr_enable(h);
    if(!e){
        esp_rom_delay_us(100);
        e=ana_cmpr_get_output_level(h,0,&high);
        ana_cmpr_disable(h);
    }
    ana_cmpr_del_unit(h);
    if(e)return result(L,e);
    lua_pushboolean(L,high);return 1;
}
static int sense(lua_State *L){
    int p=pin(L,2);
    if(p<6||p>19)return fail(L,"touch unavailable");
    touch_lowlevel_info_t active;
    if(touch_sensor_lowlevel_get_info(&active)==ESP_OK)return fail(L,"touch controller in use");
    uint32_t ch=p-6,data[SOC_TOUCH_SAMPLE_CFG_NUM]={0};
    touch_lowlevel_config_t cfg={.channel_num=1,.channel_list=&ch};
    TRY(touch_sensor_lowlevel_create(&cfg));
    esp_err_t e=touch_sensor_lowlevel_start();
    if(!e){
        vTaskDelay(pdMS_TO_TICKS(55));
        e=touch_sensor_lowlevel_get_data(ch,data);
        touch_sensor_lowlevel_stop();
    }
    touch_sensor_lowlevel_delete();
    if(e)return result(L,e);
    lua_newtable(L);
    for(int i=0;i<SOC_TOUCH_SAMPLE_CFG_NUM;i++){lua_pushinteger(L,data[i]);lua_rawseti(L,-2,i+1);}
    return 1;
}
static void stop_pwm(void){
    if(pwm>=0){ledc_stop(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_3,0);gpio_reset_pin(pwm);pwm=-1;}
}
static int pulse(lua_State *L){
    stop_pwm();if(lua_gettop(L)==0)return result(L,ESP_OK);
    int p=pin(L,2),freq=arg(L,3,50,30000),duty=arg(L,4,0,1023);
    ledc_timer_config_t t={.speed_mode=LEDC_LOW_SPEED_MODE,.timer_num=LEDC_TIMER_3,
        .freq_hz=freq,.duty_resolution=LEDC_TIMER_10_BIT,.clk_cfg=LEDC_AUTO_CLK};
    ledc_channel_config_t c={.gpio_num=p,.speed_mode=LEDC_LOW_SPEED_MODE,.channel=LEDC_CHANNEL_3,
        .timer_sel=LEDC_TIMER_3,.duty=duty};
    TRY(ledc_timer_config(&t));TRY(ledc_channel_config(&c));pwm=p;return result(L,ESP_OK);
}
static int i2c(lua_State *L){
    int addr=arg(L,1,8,119),n=val(L,3,0,0,512);size_t len;
    const char *s=luaL_optlstring(L,2,"",&len);
    if(!sys.v12||addr==0x50||addr==0x51||len>512)return fail(L,"reserved address, bus or length");
    i2c_master_bus_handle_t bus=bsp_subboard_get_i2c_bus();if(!bus)return fail(L,"I2C");
    if(!len&&!n)return result(L,i2c_master_probe(bus,addr,60));
    i2c_device_config_t cfg={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=addr,.scl_speed_hz=100000};
    i2c_master_dev_handle_t h;TRY(i2c_master_bus_add_device(bus,&cfg,&h));
    uint8_t buf[512];esp_err_t e=!len?i2c_master_receive(h,buf,n,160):
        !n?i2c_master_transmit(h,(const uint8_t*)s,len,160):
        i2c_master_transmit_receive(h,(const uint8_t*)s,len,buf,n,160);
    i2c_master_bus_rm_device(h);if(e||!n)return result(L,e);
    lua_pushlstring(L,(char*)buf,n);return 1;
}
static void serial_close(void){
    if(!serial_open)return;
    uart_driver_delete(UART_NUM_1);gpio_reset_pin(tx);gpio_reset_pin(rx);tx=rx=-1;serial_open=false;
}
static int serial_begin(lua_State *L){
    serial_close();if(!lua_gettop(L))return result(L,ESP_OK);
    int a=pin(L,2),b=pin(L,3);if(a==b)return fail(L,"pin conflict");
    uart_config_t c={.baud_rate=val(L,4,115200,9600,2000000),.data_bits=UART_DATA_8_BITS,
        .parity=UART_PARITY_DISABLE,.stop_bits=UART_STOP_BITS_1,.source_clk=UART_SCLK_DEFAULT};
    TRY(uart_param_config(UART_NUM_1,&c));TRY(uart_set_pin(UART_NUM_1,a,b,-1,-1));
    TRY(uart_driver_install(UART_NUM_1,2048,2048,0,NULL,0));serial_open=true;tx=a;rx=b;return result(L,ESP_OK);
}
static int uart(lua_State *L){
    if(!serial_open)return fail(L,"UART closed");
    size_t len;const char *s=luaL_optlstring(L,1,"",&len);
    if(len>1024||(len&&uart_write_bytes(UART_NUM_1,s,len)!=len))return fail(L,"UART write");
    char buf[1024];int n=uart_read_bytes(UART_NUM_1,buf,sizeof buf,pdMS_TO_TICKS(val(L,2,0,0,160)));
    if(n<0)return fail(L,"UART read");
    lua_pushlstring(L,buf,n);return 1;
}
static int spi(lua_State *L){
    // Both hardware SPI hosts belong to the panel and flash. Mode 0 on four unused header pins.
    int clk=pin(L,2),mosi=pin(L,3),miso=pin(L,4),cs=pin(L,5);
    if(clk==mosi||clk==miso||clk==cs||mosi==miso||mosi==cs||miso==cs)return fail(L,"pin conflict");
    size_t len;const uint8_t *s=(const uint8_t*)luaL_checklstring(L,6,&len);
    if(len>512)return fail(L,"SPI length");
    uint8_t buf[512]={0};gpio_set_level(cs,1);gpio_set_level(clk,0);
    TRY(gpio_set_direction(cs,GPIO_MODE_OUTPUT));TRY(gpio_set_direction(clk,GPIO_MODE_OUTPUT));
    TRY(gpio_set_direction(mosi,GPIO_MODE_OUTPUT));TRY(gpio_set_direction(miso,GPIO_MODE_INPUT));
    gpio_set_level(cs,0);
    for(int i=0;i<len;i++)for(int b=7;b>=0;b--){
        gpio_set_level(mosi,(s[i]>>b)&1);esp_rom_delay_us(2);gpio_set_level(clk,1);
        esp_rom_delay_us(2);buf[i]|=gpio_get_level(miso)<<b;gpio_set_level(clk,0);
    }
    gpio_set_level(cs,1);lua_pushlstring(L,(char*)buf,len);return 1;
}
void bus_release(void){
    serial_close();stop_pwm();
    for(int s=0;s<2;s++){
        dac_stop(s);
        if(adc[s]){adc_oneshot_del_unit(adc[s]);adc[s]=NULL;}
        for(int i=0;i<PINS;i++)if(used[s][i]){gpio_reset_pin(gp[s][i]);used[s][i]=false;}
    }
}
void bus_on_attach(int s){
    for(int i=0;i<PINS;i++)if(used[s][i]){bus_release();return;}
}
static int release(lua_State *L){bus_release();return 0;}
void bus_lua(lua_State *L){
    MODULE("bus",{"pins",pins},{"gpio",digital},{"adc",analog},{"pwm",pulse},{"i2c",i2c},{"spi",spi},
        {"dac",dac_write},{"compare",compare},{"touch",sense},{"uart_open",serial_begin},{"uart",uart},{"close",release});
}
