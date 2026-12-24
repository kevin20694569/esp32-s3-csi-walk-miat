/* 由 tools/synth.py 依 model/g2.toml 合成，請勿手動修改。 */

#pragma once

#include <stdbool.h>

typedef struct {
    bool X20;  /* 等待首窗 */
    bool X21;  /* 靜止 */
    bool X22;  /* 走動 */
    bool X23;  /* 感測中斷 */
    bool entry;  /* 剛進入目前步驟 */
    struct {
        bool quiet;
        bool hit;
        bool lost;
        bool quiet_limit;
    } R;
} g2_t;

void g2_init(g2_t *g);
/* 執行目前步驟的 Action。 */
void g2_action(g2_t *g, void *ctx);
/* 依轉移條件更新步驟，有轉移時回傳 true。 */
bool g2_grafcet(g2_t *g, void *ctx);
/* 反覆執行，直到沒有轉移成立。 */
void g2_run(g2_t *g, void *ctx);
int g2_active(const g2_t *g);

/* 各步驟的 Action，由功能模組實作。 */
void g2_x20(g2_t *g, void *ctx);
void g2_x21(g2_t *g, void *ctx);
void g2_x22(g2_t *g, void *ctx);
void g2_x23(g2_t *g, void *ctx);

/* 轉移附帶的事件，由功能模組實作。 */
void g2_started(void *ctx);
void g2_stopped(void *ctx);
void g2_sensing_lost(void *ctx);
void g2_sensing_restored(void *ctx);
