/* 由 tools/synth.py 依 model/g3.toml 合成，請勿手動修改。 */

#pragma once

#include <stdbool.h>

typedef struct {
    bool X30;  /* 等候手動或自動拍照請求 */
    bool X31;  /* 取得灰階影格並壓縮 */
    bool X32;  /* 擦除、寫入、回讀驗證 */
    bool X33;  /* 登錄成功與釋放資源 */
    bool X34;  /* 清理並回報失敗 */
    bool entry;  /* 剛進入目前步驟 */
    struct {
        bool request_accepted;
        bool request_refused;
        bool image_ready;
        bool capture_failed;
        bool photo_verified;
        bool save_failed;
        bool result_reported;
        bool failure_reported;
    } R;
} g3_t;

void g3_init(g3_t *g);
/* 執行目前步驟的 Action。 */
void g3_action(g3_t *g, void *ctx);
/* 依轉移條件更新步驟，有轉移時回傳 true。 */
bool g3_grafcet(g3_t *g, void *ctx);
/* 反覆執行，直到沒有轉移成立。 */
void g3_run(g3_t *g, void *ctx);
int g3_active(const g3_t *g);

/* 各步驟的 Action，由功能模組實作。 */
void g3_x30(g3_t *g, void *ctx);
void g3_x31(g3_t *g, void *ctx);
void g3_x32(g3_t *g, void *ctx);
void g3_x33(g3_t *g, void *ctx);
void g3_x34(g3_t *g, void *ctx);
