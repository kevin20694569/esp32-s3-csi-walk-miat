/* A3 保存照片，由 G3 控制。 */
#pragma once

#include "g3.h"
#include "store.h"
#include "types.h"

#define PHOTO_QUEUE 2
#define PHOTO_LOG 8                       /* 要大於排隊數加執行中的一筆 */
#define WALK_PHOTO_LIMIT 5
#define WALK_PHOTO_INTERVAL_US 10000000
#define CAPTURE_LIMIT_US 9000000
#define SAVE_LIMIT_US 2000000

typedef struct {
    uint32_t id;                          /* 從 1 起算，0 表示空的 */
    photo_reason_t reason;
    uint32_t walk;                        /* 走動事件編號，手動時為 0 */
    int64_t asked_us;
    int64_t done_us;
    photo_status_t status;
    uint32_t seq;                         /* 成功時的照片序號 */
} photo_request_t;

typedef void (*snapshot_t)(void *ctx, photo_info_t *info);

typedef struct {
    g3_t g;
    snapshot_t snapshot;
    void *snapshot_ctx;

    /* A31，以 LOCK_REQUEST 保護 */
    uint32_t last_id;
    photo_request_t log[PHOTO_LOG];
    int log_next;
    uint32_t queue[PHOTO_QUEUE];
    int queued;
    uint32_t refused;                     /* 未受理次數 */
    bool stopping;
    bool working;

    /* 自動拍照額度，只由感測執行緒使用 */
    uint32_t plan_walk;
    int plan_taken;
    int64_t plan_last_us;

    /* 執行中的請求 */
    photo_request_t current;
    photo_status_t failure;
    uint8_t *jpeg;
    size_t length;
    photo_info_t info;

    store_t store;                        /* 以 LOCK_STORE 保護 */
} a3_t;

void a3_init(a3_t *a, snapshot_t snapshot, void *ctx);
/* A31：登記一筆請求並回傳編號。未受理時立即記下原因。 */
uint32_t a3_request(a3_t *a, photo_reason_t reason, uint32_t walk);
/* A31：走動期間依間隔與額度提出自動請求。 */
void a3_plan(a3_t *a, bool walking, uint32_t walk, bool enabled, int64_t now_us);
/* 依編號查詢結果，已不在紀錄中時回傳 false。 */
bool a3_result(a3_t *a, uint32_t id, photo_request_t *result);
/* 處理所有排隊中的請求。 */
void a3_run(a3_t *a);
/* 停止接受新請求。沒有請求在執行時回傳 true。 */
bool a3_stop(a3_t *a);
const char *photo_status_name(photo_status_t status);
