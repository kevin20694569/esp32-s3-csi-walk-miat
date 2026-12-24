/* 整個系統：A1 至 A4 的資料與主控制器 G0。 */
#pragma once

#include "a1.h"
#include "a2.h"
#include "a3.h"
#include "g0.h"
#include "journal.h"
#include "types.h"

#define SILENCE_LIMIT_US 5000000         /* 超過這段時間沒有封包即為斷流 */
#define STEP_LIMIT_US 10000000           /* G0 步驟 0、1 與感測心跳的上限 */
#define RELEASE_LIMIT_US 2000000

#define RSSI_THRESHOLD_MIN 0.05
#define RSSI_THRESHOLD_MAX 5.0
#define CSI_THRESHOLD_MIN 0.0001
#define CSI_THRESHOLD_MAX 0.5
#define QUIET_WINDOWS_MIN 1
#define QUIET_WINDOWS_MAX 30

typedef struct {
    g0_t g;
    int64_t entered_us;
    const char *fault;

    a3_t a3;

    /* 以下以 LOCK_SENSE 保護 */
    settings_t settings;
    a1_t a1;
    a2_t a2;
    journal_t journal;
    uint32_t walks;                      /* 走動事件編號 */
    int64_t last_packet_us;              /* 尚未連線時為 -1 */
    int64_t last_device_us;
    int last_rssi;
    int packets;                         /* 這一秒的封包數 */
    int packets_per_s;
    int64_t rate_start_us;
    int64_t beat_us;                     /* 感測執行緒最近一次執行 */
    bool trigger;
    bool stopping;
} system_t;

settings_t settings_defaults(void);
bool settings_valid(const settings_t *settings);

/* 主控制器：先呼叫 system_init 一次，之後定期呼叫 system_supervise。 */
void system_init(system_t *s);
void system_supervise(system_t *s);

/* 感測執行緒：有封包時傳入封包，沒有時傳入 NULL。至少每 50 ms 呼叫一次。 */
void system_sense(system_t *s, const packet_t *packet);
/* 每次取得 IP 時呼叫，從第一次連線開始計算斷流時間。 */
void system_connected(system_t *s);
void system_apply(system_t *s, const settings_t *settings);   /* 呼叫前需持有 LOCK_SENSE */
