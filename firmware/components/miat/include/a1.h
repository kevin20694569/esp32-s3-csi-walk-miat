/* A1 擷取與分格，由 G1 控制。 */
#pragma once

#include "g1.h"
#include "types.h"

#define WARMUP_PACKETS 100
#define RELOCK_PACKETS 300

typedef struct {
    bool valid;
    uint64_t time_us;
    packet_format_t format;
    int rssi;
    int energy;
    int count;                         /* 採用的 I、Q 數值個數 */
    int8_t iq[CSI_VALUES - CSI_SKIP];
} sample_t;

typedef void (*window_sink_t)(void *ctx, const window_t *window);

typedef struct {
    g1_t g;
    window_sink_t deliver;
    void *deliver_ctx;

    /* A11 */
    const packet_t *packet;            /* 尚未處理的封包 */
    sample_t sample;
    bool clock_started;
    int32_t last_id;
    uint32_t last_timestamp;
    uint64_t elapsed_us;               /* 從第一筆封包起算 */
    bool locked;
    packet_format_t format;
    int other_formats;
    int warmup_count;
    int replay, replay_count;          /* 選定格式後重新送出的樣本 */
    sample_t *warmup;                  /* 只在選定格式期間配置，約 17 KB */

    /* A12 */
    bool open;
    bool oldest_pending;               /* 進入新格後，最舊一格待清除 */
    bool interrupted;                  /* 已斷流，現有分格不可再用 */
    int64_t first_bin;
    int64_t bin;
    uint32_t filled;                   /* 以環狀位置標記 */
    bin_t bins[BINS];
} a1_t;

void a1_init(a1_t *a, window_sink_t deliver, void *ctx);
void a1_packet(a1_t *a, const packet_t *packet);
/* 通知斷流。可重複呼叫，下一筆有效封包會先清空分格。 */
void a1_interrupt(a1_t *a);
