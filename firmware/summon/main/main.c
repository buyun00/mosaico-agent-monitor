#include "summon.h"
#include "esp_random.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "esp_ota_ops.h"
#include "nvs_flash.h"
#include "esp_event.h"
#include "esp_netif.h"

static RTC_NOINIT_ATTR uint32_t bringup;
status_t sys={.script=-1};
QueueHandle_t rx_queue,tx_queue;
void reset_outputs(void){
    preview_reset();
    expansions_release();
    board_release();
    radio_release();
}
static void trial_guard(void *unused)
{
    vTaskDelay(pdMS_TO_TICKS(20000));
    if(sys.pending){
        if(esp_ota_mark_app_invalid_rollback_and_reboot()!=ESP_OK)esp_restart();
    }
    vTaskDelete(NULL);
}
void app_main(void)
{
    sys.boot=esp_random();
    esp_ota_img_states_t state;
    sys.pending=esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)==ESP_OK
        &&state==ESP_OTA_IMG_PENDING_VERIFY;
    if(sys.pending&&xTaskCreate(trial_guard,"rollback",5120,NULL,9,NULL)!=pdPASS)esp_restart();
    preview_init();
    rx_queue=xQueueCreate(6,sizeof(message_t*));tx_queue=xQueueCreate(8,sizeof(message_t*));
    if(!rx_queue||!tx_queue||!start_usb()){vTaskDelay(pdMS_TO_TICKS(1000));esp_restart();}
    // If a board driver faults during cold start, keep only the USB updater available on the next reset.
    if(bringup==0x4252494e && esp_reset_reason()!=ESP_RST_POWERON && !sys.pending){
        bringup=0;sys.stage=8;strcpy(sys.error,"Peripheral startup interrupted. USB firmware recovery available.");return;
    }
    bringup=0x4252494e;
    sys.stage=1;
    esp_netif_init();esp_event_loop_create_default();
    // Never erase a pre-existing NVS partition on startup.
    nvs_flash_init();
    sys.stage=2;board_init();
    sys.stage=3;screen_init();
    sys.stage=4;storage_init();
    sys.stage=5;font_reload();
    sys.stage=6;
    if(xTaskCreatePinnedToCore(vm_task,"summon_lua",32768,NULL,4,NULL,1)!=pdPASS)
        strcpy(sys.error,"Lua task unavailable");
    else {
        for(int i=0;i<150&&!sys.frames;i++)vTaskDelay(pdMS_TO_TICKS(50));
        if(sys.frames)bringup=0;
    }
}

