idf_component_register(SRCS "main.cpp" "network.cpp" "../../src/screen.cpp"
    "../../src/fonts/rtl_13.c" "../../src/fonts/rtl_19.c" "../../src/fonts/rtl_27.c"
    "../../src/fonts/dial_13.c" "../../src/fonts/dial_19.c" "../../src/fonts/dial_27.c"
    INCLUDE_DIRS "." "../../src"
    REQUIRES esp_pm lvgl esp_lcd esp_driver_pcnt esp_driver_i2c nvs_flash esp_driver_gpio esp_driver_spi esp_driver_usb_serial_jtag
             esp_wifi esp_http_client mbedtls json esp_netif esp_timer)
