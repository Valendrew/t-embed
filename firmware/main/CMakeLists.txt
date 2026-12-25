idf_component_register(SRCS "main.cpp" "../system/power.cpp" "../apps/agents/reader.cpp" "../apps/spotify/network.cpp" "../apps/spotify/screen.cpp"
    "../ui/fonts/rtl_13.c" "../ui/fonts/rtl_19.c" "../ui/fonts/rtl_27.c"
    "../ui/fonts/dial_13.c" "../ui/fonts/dial_19.c" "../ui/fonts/dial_27.c"
    INCLUDE_DIRS "." "../apps/spotify"
    REQUIRES esp_pm lvgl esp_lcd esp_driver_pcnt esp_driver_i2c nvs_flash esp_driver_gpio esp_driver_spi esp_driver_usb_serial_jtag
             esp_wifi esp_http_client mbedtls json esp_netif esp_timer)
