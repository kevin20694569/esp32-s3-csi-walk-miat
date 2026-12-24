/* 由 tools/synth.py 依 model/g4.toml 合成，請勿手動修改。 */

#pragma once

#include <stdbool.h>

typedef struct {
    bool X40;  /* 等候並解析 HTTP 請求 */
    bool X41;  /* 讀取快照或提交命令 */
    bool X42;  /* 依序回傳資料 */
    bool X43;  /* 回傳錯誤 */
    bool entry;  /* 剛進入目前步驟 */
    struct {
        bool request_valid;
        bool request_invalid;
        bool result_ready;
        bool command_failed;
        bool reply_finished;
        bool error_sent;
    } R;
} g4_t;

void g4_init(g4_t *g);
/* 執行目前步驟的 Action。 */
void g4_action(g4_t *g, void *ctx);
/* 依轉移條件更新步驟，有轉移時回傳 true。 */
bool g4_grafcet(g4_t *g, void *ctx);
/* 反覆執行，直到沒有轉移成立。 */
void g4_run(g4_t *g, void *ctx);
int g4_active(const g4_t *g);

/* 各步驟的 Action，由功能模組實作。 */
void g4_x40(g4_t *g, void *ctx);
void g4_x41(g4_t *g, void *ctx);
void g4_x42(g4_t *g, void *ctx);
void g4_x43(g4_t *g, void *ctx);
