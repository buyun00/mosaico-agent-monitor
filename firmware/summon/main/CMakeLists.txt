idf_component_register(SRCS "main.c" "link.c" "storage.c" "vm.c" "board.c" "screen.c" "expansion.c" "radio.c" "bus.c" "preview.c" INCLUDE_DIRS "."
 REQUIRES esp-mosaico-bsp mosaico_module_mgr mosaico_module_camera mosaico_module_interact
 mosaico_module_joystick mosaico_network mosaico_interaction mosaico_peer_link esp_driver_gpio esp_driver_jpeg esp_driver_spi esp_lcd
 esp_timer esp_wifi esp_event esp_netif esp_http_client nvs_flash esp_partition app_update
 bt ieee802154 fatfs spiffs esp_driver_ppa esp_driver_uart esp_adc esp_driver_ledc esp_driver_ana_cmpr espressif__touch_sensor_lowlevel)


