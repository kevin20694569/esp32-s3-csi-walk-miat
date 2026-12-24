/* 驅動層之間的介面。功能模組只使用 hal.h。 */
#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "system.h"

#define PACKET_QUEUE 128

extern system_t g_system;

/* drv_board.c：輸出、互斥、時鐘與故障原因 */
esp_err_t board_init(void);
void board_start_clock(void);            /* 連上網路後向 NTP 校時 */

/* drv_wifi.c：連線、ping 與 CSI */
extern QueueHandle_t g_packets;
esp_err_t wifi_start(void);

/* drv_camera.c */
esp_err_t camera_start(void);

/* drv_flash.c：照片區與設定 */
esp_err_t flash_init(void);

/* drv_http.c */
esp_err_t http_start(void);
