/* 各模組之間交接的資料。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- A1 擷取與分格 ---- */

#define BIN_US 100000
#define BINS 20          /* 一個視窗 2 秒 */
#define HOP_BINS 5       /* 每 0.5 秒輸出一次 */
#define HOPS (BINS / HOP_BINS)
#define WINDOW_US (BINS * BIN_US)
#define MIN_BINS 16
#define CSI_VALUES 128
#define CSI_SKIP 4
#define SUBCARRIERS ((CSI_VALUES - CSI_SKIP) / 2)

typedef struct {
    int channel;
    int secondary_channel;
    int sig_mode;
    int bandwidth;
    int len;
} packet_format_t;

typedef struct {
    int32_t id;
    uint32_t timestamp;   /* 接收端的微秒計數，會繞回 */
    int64_t uptime_us;    /* 收到封包時的開機時間 */
    int rssi;
    packet_format_t format;
    int8_t csi[CSI_VALUES];
} packet_t;

typedef struct {
    int rssi;             /* 格內最後一筆 */
    int packets;
    float amplitude[SUBCARRIERS];  /* 格內總和 */
} bin_t;

/* A13 的輸出。只在交付期間有效。 */
typedef struct {
    int64_t start_us;
    uint32_t mask;        /* 第 i 位元：依時間第 i 格有資料 */
    int filled;
    const bin_t *ring;
    int first;
} window_t;

static inline const bin_t *window_bin(const window_t *w, int i)
{
    return &w->ring[(w->first + i) % BINS];
}

/* 每 2 秒一個、互不重疊的視窗 */
static inline bool window_aligned(int64_t start_us)
{
    return start_us % WINDOW_US == 0;
}

/* ---- A2 判定走動 ---- */

typedef enum { MODE_BOTH, MODE_EITHER, MODE_RSSI, MODE_CSI, MODE_COUNT } rule_mode_t;

typedef struct {
    rule_mode_t mode;
    double rssi_threshold;   /* dB */
    double csi_threshold;
    int quiet_windows;       /* 以 2 秒視窗計 */
    bool trigger_enabled;
    bool usb_csi;
    bool auto_photo;
    uint32_t version;        /* 每次修改加一 */
} settings_t;

typedef enum { SYMBOL_NONE, SYMBOL_H, SYMBOL_Q, SYMBOL_G, SYMBOL_T } symbol_t;

typedef struct {
    int64_t start_us;
    int filled;
    symbol_t symbol;         /* H、Q 或 G */
    double rssi_score;
    double csi_score;
    double csi_steady;       /* 去掉最遠 5 格的分數，只在不重疊的視窗計算 */
    uint32_t settings_version;
} verdict_t;

/* 數值會存入照片標頭，不可改動順序。 */
typedef enum { STATE_WAITING, STATE_IDLE, STATE_WALKING, STATE_NO_SENSING } state_t;

typedef enum { EVENT_STARTED, EVENT_STOPPED, EVENT_SENSING_LOST, EVENT_SENSING_RESTORED } event_type_t;

typedef struct {
    event_type_t type;
    int64_t time_us;
    double rssi_score;
    double csi_score;
    int64_t duration_us;
} event_t;

typedef enum { LED_OFF, LED_BLUE, LED_WHITE, LED_GREEN, LED_RED, LED_YELLOW } led_t;

/* ---- A3 保存照片 ---- */

typedef enum { PHOTO_MANUAL, PHOTO_WALK } photo_reason_t;

typedef enum {
    PHOTO_QUEUED,
    PHOTO_SAVED,
    PHOTO_BUSY,
    PHOTO_NO_CAMERA,
    PHOTO_CAMERA_ERROR,
    PHOTO_CAMERA_TIMEOUT,
    PHOTO_BAD_LENGTH,
    PHOTO_NO_MEMORY,
    PHOTO_SAVE_ERROR,
    PHOTO_SAVE_TIMEOUT,
    PHOTO_STOPPING,
} photo_status_t;

/* 拍攝當下的狀態，連同照片存入 Flash。改動欄位時要換標頭識別碼。 */
typedef struct {
    uint32_t seq;
    uint32_t length;
    int64_t time;            /* Unix 時間，未校時為 0 */
    int64_t uptime_ms;
    float rssi_score;
    float csi_score;
    float rssi_threshold;
    float csi_threshold;
    uint16_t width;
    uint16_t height;
    uint16_t packets_per_s;
    int8_t rssi;
    uint8_t reason;
    uint8_t state;
    uint8_t mode;
    uint8_t has_window;
    uint8_t walking;
} photo_info_t;

/* ---- A4 提供監控服務 ---- */

typedef struct {
    bool connected;
    char ip[16];
    char ssid[33];
    int rssi;
    int channel;
} network_t;

typedef struct {
    bool post;
    const char *path;
    const char *query;       /* 沒有時為空字串 */
    const char *body;        /* 過長或接收不全時為 NULL */
    void *client;            /* 交給 hal_reply 與 hal_send */
} web_request_t;
