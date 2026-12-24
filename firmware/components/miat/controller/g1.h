/* 由 tools/synth.py 依 model/g1.toml 合成，請勿手動修改。 */

#pragma once

#include <stdbool.h>

typedef struct {
    bool X10;  /* 等候封包並檢查格式 */
    bool X11;  /* 更新 100 ms 分格 */
    bool X12;  /* 發布視窗及有效格數 */
    bool X13;  /* 捨棄封包或保留視窗 */
    bool X14;  /* 清空斷流前的分格 */
    bool entry;  /* 剛進入目前步驟 */
    struct {
        bool packet_valid;
        bool packet_rejected;
        bool stream_resumed;
        bool window_due;
        bool sample_stored;
        bool window_delivered;
        bool packet_done;
        bool bins_cleared;
    } R;
} g1_t;

void g1_init(g1_t *g);
/* 執行目前步驟的 Action。 */
void g1_action(g1_t *g, void *ctx);
/* 依轉移條件更新步驟，有轉移時回傳 true。 */
bool g1_grafcet(g1_t *g, void *ctx);
/* 反覆執行，直到沒有轉移成立。 */
void g1_run(g1_t *g, void *ctx);
int g1_active(const g1_t *g);

/* 各步驟的 Action，由功能模組實作。 */
void g1_x10(g1_t *g, void *ctx);
void g1_x11(g1_t *g, void *ctx);
void g1_x12(g1_t *g, void *ctx);
void g1_x13(g1_t *g, void *ctx);
void g1_x14(g1_t *g, void *ctx);
