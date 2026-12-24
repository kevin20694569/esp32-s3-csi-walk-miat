/* 電腦端的模擬硬體，可指定每項操作的結果與耗時。 */
#pragma once

#include "hal.h"

#define FAKE_SLOTS 6

typedef struct {
    int64_t now_us;
    int64_t wall;
    bool connected;

    bool camera;
    bool camera_starts;                 /* 手動請求重試時能否啟動 */
    photo_status_t capture_result;
    size_t capture_length;
    int64_t capture_us;
    int captures;

    uint8_t flash[FAKE_SLOTS * 16384];
    int writes_left;                    /* 之後的寫入全部失敗，-1 表示不限 */
    bool corrupt_writes;
    int64_t write_us;
    int erases;

    bool settings_saved;
    bool settings_fail;
    settings_t settings;

    bool self_test;
    service_t services;
    int begun, restarts, wakes;
    char fault[32];

    bool trigger;
    led_t led;

    int busy_lock;                      /* 這個鎖有期限時取不到，-1 表示沒有 */
    int held[LOCK_COUNT];
    void (*while_sleeping)(void);

    int status;
    char type[32];
    char reply[65536];
    size_t reply_length;
    bool finished;
    int sends_left;                     /* 之後連線中斷，-1 表示不限 */
} fake_t;

extern fake_t fake;
void fake_reset(void);
