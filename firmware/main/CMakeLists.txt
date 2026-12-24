idf_component_register(SRCS "app_main.c" "drv_board.c" "drv_wifi.c" "drv_camera.c" "drv_flash.c" "drv_http.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES miat esp_wifi esp_netif esp_event nvs_flash esp_http_server esp_driver_gpio
                                     esp_driver_i2c esp_partition esp_timer lwip
                       EMBED_TXTFILES "index.html")
# OV7725 不支援相機驅動的重複起始讀取，改用 drv_camera.c 的 __wrap_SCCB_Read。
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=SCCB_Read")
