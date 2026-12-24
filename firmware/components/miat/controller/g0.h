/* 由 tools/synth.py 依 model/g0.toml 合成，請勿手動修改。 */

#pragma once

#include <stdbool.h>

typedef struct {
    bool X0;  /* 初始化與自檢 */
    bool X1;  /* 啟動感測及服務 */
    bool X2;  /* 監督 G1 至 G4 */
    bool X9;  /* 關閉觸發並記錄故障 */
    bool entry;  /* 剛進入目前步驟 */
    struct {
        bool self_test_ok;
        bool self_test_failed;
        bool services_ready;
        bool start_failed;
        bool core_fault;
        bool reset;
    } R;
} g0_t;

void g0_init(g0_t *g);
/* 執行目前步驟的 Action。 */
void g0_action(g0_t *g, void *ctx);
/* 依轉移條件更新步驟，有轉移時回傳 true。 */
bool g0_grafcet(g0_t *g, void *ctx);
/* 反覆執行，直到沒有轉移成立。 */
void g0_run(g0_t *g, void *ctx);
int g0_active(const g0_t *g);

/* 各步驟的 Action，由功能模組實作。 */
void g0_x0(g0_t *g, void *ctx);
void g0_x1(g0_t *g, void *ctx);
void g0_x2(g0_t *g, void *ctx);
void g0_x9(g0_t *g, void *ctx);
