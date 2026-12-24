/* 建立執行緒，並由 G0 監督整個系統。 */
#include "drivers.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/task.h"
#include "hal.h"
#include "mdns.h"
#include "sdkconfig.h"

static const char *TAG = "main";

system_t g_system;
static TaskHandle_t s_photo_task;
static volatile bool s_sensing, s_photos;
static esp_err_t s_started = ESP_FAIL;

/* ---- 執行緒 ---- */

static void sense_task(void *arg)
{
    static packet_t s_packet;
    (void)arg;
    for (;;) {
        bool received = xQueueReceive(g_packets, &s_packet, pdMS_TO_TICKS(50)) == pdTRUE;
        system_sense(&g_system, received ? &s_packet : NULL);
        s_sensing = true;
    }
}

static void photo_task(void *arg)
{
    (void)arg;
    s_photos = true;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        a3_run(&g_system.a3);
    }
}

void hal_photo_wake(void) { xTaskNotifyGive(s_photo_task); }

/* ---- G0 的硬體操作 ---- */

bool hal_self_test(void)
{
    if (!g_packets) {
        g_packets = xQueueCreate(PACKET_QUEUE, sizeof(packet_t));
    }
    return g_packets && flash_init() == ESP_OK && esp_netif_init() == ESP_OK &&
           esp_event_loop_create_default() == ESP_OK;
}

static void start_mdns(void)
{
    if (mdns_init() != ESP_OK) {
        ESP_LOGW(TAG, "mDNS unavailable, use the IP address");
        return;
    }
    mdns_hostname_set(CONFIG_WALK_HOSTNAME);
    mdns_instance_name_set("CSI walk monitor");
    mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
}

static esp_err_t start_services(void)
{
    /* 相機先啟動，此時才有足夠大的連續記憶體。沒有相機時仍繼續。 */
    camera_start();
    /* 拍照的優先權低於感測，並固定在另一個核心。 */
    ESP_RETURN_ON_FALSE(xTaskCreatePinnedToCore(photo_task, "photo", 10240, NULL, 2, &s_photo_task, 1) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "photo task");
    ESP_RETURN_ON_FALSE(xTaskCreate(sense_task, "sense", 5120, NULL, 5, NULL) == pdPASS, ESP_ERR_NO_MEM, TAG,
                        "sense task");
    ESP_RETURN_ON_ERROR(wifi_start(), TAG, "wifi");
    start_mdns();
    return http_start();
}

void hal_services_begin(void) { s_started = start_services(); }

service_t hal_services_state(void)
{
    if (s_started != ESP_OK) {
        return SERVICE_FAILED;
    }
    return s_sensing && s_photos ? SERVICE_READY : SERVICE_PENDING;
}

void app_main(void)
{
    ESP_ERROR_CHECK(board_init());
    system_init(&g_system);
    int step = -1;
    int64_t report_us = 0;
    for (;;) {
        system_supervise(&g_system);
        if (g0_active(&g_system.g) != step) {
            step = g0_active(&g_system.g);
            ESP_LOGI(TAG, "G0 step %d", step);
        }
        if (hal_now_us() >= report_us) {
            report_us = hal_now_us() + 60000000;
            ESP_LOGI(TAG, "heap free %u, lowest %u, largest block %u",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
