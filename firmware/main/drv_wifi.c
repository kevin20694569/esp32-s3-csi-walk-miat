/* Wi-Fi 連線、對路由器的 ping，以及 CSI 封包。
 * 連線設定、CSI 設定與 CSI_DATA 輸出格式沿用原型，錄製檔可互相比對。 */
#include <stdio.h>
#include <string.h>

#include "drivers.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/timers.h"
#include "hal.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"
#include "rom/ets_sys.h"
#include "sdkconfig.h"

static const char *TAG = "wifi";

#define PING_HZ 100
#define RETRY_MS 3000

QueueHandle_t g_packets;
static esp_netif_t *s_netif;
static TimerHandle_t s_retry;
static esp_ping_handle_t s_ping;
static volatile bool s_connected;
static volatile uint32_t s_dropped;
static uint8_t s_bssid[6];

/* ---- CSI ---- */

static void print_csi(const wifi_csi_info_t *info, int id)
{
    const wifi_pkt_rx_ctrl_t *rx = &info->rx_ctrl;
    if (!id) {
        ets_printf("type,id,mac,rssi,rate,sig_mode,mcs,bandwidth,smoothing,not_sounding,aggregation,stbc,fec_coding,"
                   "sgi,noise_floor,ampdu_cnt,channel,secondary_channel,local_timestamp,ant,sig_len,rx_format,len,"
                   "first_word,data\n");
    }
    ets_printf("CSI_DATA,%d," MACSTR ",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", id,
               MAC2STR(info->mac), rx->rssi, rx->rate, rx->sig_mode, rx->mcs, rx->cwb, rx->smoothing,
               rx->not_sounding, rx->aggregation, rx->stbc, rx->fec_coding, rx->sgi, rx->noise_floor, rx->ampdu_cnt,
               rx->channel, rx->secondary_channel, rx->timestamp, rx->ant, rx->sig_len, rx->sig_mode);
    ets_printf(",%d,%d,\"[%d", info->len, info->first_word_invalid, info->buf[0]);
    for (int i = 1; i < info->len; i++) {
        ets_printf(",%d", info->buf[i]);
    }
    ets_printf("]\"\n");
}

/* 在 Wi-Fi 執行緒中執行，只複製資料，不計分。 */
static void on_csi(void *ctx, wifi_csi_info_t *info)
{
    static int s_id;
    (void)ctx;
    if (!info || !info->buf || !info->len || memcmp(info->mac, s_bssid, sizeof s_bssid)) {
        return;
    }
    if (g_system.settings.usb_csi) {
        print_csi(info, s_id);
    }
    const wifi_pkt_rx_ctrl_t *rx = &info->rx_ctrl;
    packet_t p = {
        .id = s_id++, .timestamp = rx->timestamp, .uptime_us = esp_timer_get_time(), .rssi = rx->rssi,
        .format = {rx->channel, rx->secondary_channel, rx->sig_mode, rx->cwb, info->len},
    };
    memcpy(p.csi, info->buf, info->len < CSI_VALUES ? info->len : CSI_VALUES);
    if (xQueueSend(g_packets, &p, 0) != pdTRUE) {
        s_dropped++;
    }
}

static esp_err_t enable_csi(void)
{
    wifi_csi_config_t config = {.lltf_en = true, .htltf_en = false, .stbc_htltf2_en = false, .ltf_merge_en = true,
                                .channel_filter_en = true, .manu_scale = true, .shift = true};
    ESP_RETURN_ON_ERROR(esp_wifi_set_csi_config(&config), TAG, "CSI config");
    ESP_RETURN_ON_ERROR(esp_wifi_set_csi_rx_cb(on_csi, NULL), TAG, "CSI callback");
    return esp_wifi_set_csi(true);
}

static void restart_ping(uint32_t gateway)
{
    if (s_ping) {
        esp_ping_stop(s_ping);
        esp_ping_delete_session(s_ping);
        s_ping = NULL;
    }
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.count = 0;
    config.interval_ms = 1000 / PING_HZ;
    config.timeout_ms = 50;                       /* 等候回覆時不會送出下一筆，太長會造成資料缺口 */
    config.task_stack_size = 3072;
    config.data_size = 1;
    config.target_addr.u_addr.ip4.addr = gateway;
    config.target_addr.type = IPADDR_TYPE_V4;
    esp_ping_callbacks_t callbacks = {0};
    if (esp_ping_new_session(&config, &callbacks, &s_ping) == ESP_OK) {
        esp_ping_start(s_ping);
    } else {
        ESP_LOGE(TAG, "cannot start ping");
    }
}

/* ---- 連線 ---- */

static void on_retry(TimerHandle_t timer)
{
    (void)timer;
    esp_wifi_connect();
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    if (id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (id == WIFI_EVENT_STA_CONNECTED) {
        memcpy(s_bssid, ((const wifi_event_sta_connected_t *)data)->bssid, sizeof s_bssid);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        ESP_LOGW(TAG, "disconnected (reason %d)", ((const wifi_event_sta_disconnected_t *)data)->reason);
        xTimerStart(s_retry, 0);
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    static bool s_first = true;
    const ip_event_got_ip_t *event = data;
    (void)arg;
    (void)base;
    (void)id;
    ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
    s_connected = true;
    if (s_first) {
        s_first = false;
        ESP_ERROR_CHECK_WITHOUT_ABORT(enable_csi());
        board_start_clock();
    }
    restart_ping(event->ip_info.gw.addr);
    system_connected(&g_system);
}

esp_err_t wifi_start(void)
{
    s_retry = xTimerCreate("wifi_retry", pdMS_TO_TICKS(RETRY_MS), pdFALSE, NULL, on_retry);
    s_netif = esp_netif_create_default_wifi_sta();
    if (!s_retry || !s_netif) {
        return ESP_ERR_NO_MEM;
    }
    esp_netif_set_hostname(s_netif, CONFIG_WALK_HOSTNAME);
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "init");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_ip, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    wifi_config_t config = {.sta = {.scan_method = WIFI_ALL_CHANNEL_SCAN, .sort_method = WIFI_CONNECT_AP_BY_SIGNAL,
                                    .threshold = {.rssi = -127, .authmode = WIFI_AUTH_OPEN}}};
    strlcpy((char *)config.sta.ssid, CONFIG_WALK_WIFI_SSID, sizeof config.sta.ssid);
    strlcpy((char *)config.sta.password, CONFIG_WALK_WIFI_PASSWORD, sizeof config.sta.password);
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &config), TAG, "config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    return esp_wifi_set_ps(WIFI_PS_NONE);         /* 省電模式會讓路由器延後送出封包 */
}

bool hal_connected(void) { return s_connected; }
uint32_t hal_dropped_packets(void) { return s_dropped; }
const char *hal_hostname(void) { return CONFIG_WALK_HOSTNAME; }

void hal_network(network_t *network)
{
    wifi_ap_record_t ap;
    esp_netif_ip_info_t info = {0};
    *network = (network_t){0};
    if (s_netif) {
        esp_netif_get_ip_info(s_netif, &info);
    }
    snprintf(network->ip, sizeof network->ip, IPSTR, IP2STR(&info.ip));
    if (s_connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        network->connected = true;
        strlcpy(network->ssid, (const char *)ap.ssid, sizeof network->ssid);
        network->rssi = ap.rssi;
        network->channel = ap.primary;
    }
}
