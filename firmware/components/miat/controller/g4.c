/* 由 tools/synth.py 依 model/g4.toml 合成，請勿手動修改。 */

#include "g4.h"

void g4_init(g4_t *g)
{
    *g = (g4_t){.X40 = true, .entry = true};
}

void g4_action(g4_t *g, void *ctx)
{
    if (g->X40) g4_x40(g, ctx);
    if (g->X41) g4_x41(g, ctx);
    if (g->X42) g4_x42(g, ctx);
    if (g->X43) g4_x43(g, ctx);
}

bool g4_grafcet(g4_t *g, void *ctx)
{
    /* 成立的轉移 */
    const bool t0 = g->X40 && g->R.request_valid;  /* 格式正確且參數合法 */
    const bool t1 = g->X40 && g->R.request_invalid && !t0;  /* 參數錯誤 */
    const bool t2 = g->X41 && g->R.result_ready;  /* 取得結果且未逾時 */
    const bool t3 = g->X41 && g->R.command_failed && !t2;  /* 失敗或逾時 */
    const bool t4 = g->X42 && g->R.reply_finished;  /* 回覆完成或連線中斷 */
    const bool t5 = g->X43 && g->R.error_sent;  /* 回傳錯誤後復歸 */

    /* 關閉來源步驟 */
    if (t0) g->X40 = false;
    if (t1) g->X40 = false;
    if (t2) g->X41 = false;
    if (t3) g->X41 = false;
    if (t4) g->X42 = false;
    if (t5) g->X43 = false;
    /* 啟動目的步驟 */
    if (t0) g->X41 = true;
    if (t1) g->X43 = true;
    if (t2) g->X42 = true;
    if (t3) g->X43 = true;
    if (t4) g->X40 = true;
    if (t5) g->X40 = true;

    g->R = (__typeof__(g->R)){0};
    g->entry = t0 || t1 || t2 || t3 || t4 || t5;
    (void)ctx;
    return g->entry;
}

void g4_run(g4_t *g, void *ctx)
{
    do {
        g4_action(g, ctx);
    } while (g4_grafcet(g, ctx));
}

int g4_active(const g4_t *g)
{
    if (g->X40) return 40;
    if (g->X41) return 41;
    if (g->X42) return 42;
    if (g->X43) return 43;
    return -1;
}
