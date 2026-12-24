/* A42 使用的近期紀錄：視窗、事件與 24 小時活動。以 LOCK_SENSE 保護。 */
#pragma once

#include "types.h"

#define JOURNAL_WINDOWS 60               /* 兩分鐘 */
#define JOURNAL_EVENTS 30
#define ACTIVITY_BIN_S 600
#define ACTIVITY_BINS 144                /* 24 小時 */

typedef struct {
    verdict_t verdict;
    bool hit;                            /* 這段期間內任一視窗判為走動 */
} window_record_t;

typedef struct {
    uint32_t seq;
    event_t event;
    int64_t uptime_us;
    int64_t time;
} event_record_t;

typedef struct {
    uint16_t walking;                    /* 單位為半秒 */
    uint16_t sensed;
    uint16_t starts;
} activity_t;

typedef struct {
    bool has_live;
    verdict_t live;                      /* 最近一次判定 */
    bool hit;
    window_record_t windows[JOURNAL_WINDOWS];
    int window_count;
    event_record_t events[JOURNAL_EVENTS];
    uint32_t event_count;
    int64_t newest_bin;
    activity_t activity[ACTIVITY_BINS];
} journal_t;

void journal_window(journal_t *j, const verdict_t *verdict, state_t state, int64_t uptime_us);
void journal_event(journal_t *j, const event_t *event, int64_t uptime_us, int64_t time);
/* 不在最近 24 小時內時為全零。 */
activity_t journal_activity(const journal_t *j, int64_t bin);
