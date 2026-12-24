/* 由 tools/synth.py 依 model/g3.toml 合成，請勿手動修改。 */

#include "g3.h"

void g3_init(g3_t *g)
{
    *g = (g3_t){.X30 = true, .entry = true};
}

void g3_action(g3_t *g, void *ctx)
{
    if (g->X30) g3_x30(g, ctx);
    if (g->X31) g3_x31(g, ctx);
    if (g->X32) g3_x32(g, ctx);
    if (g->X33) g3_x33(g, ctx);
    if (g->X34) g3_x34(g, ctx);
}

bool g3_grafcet(g3_t *g, void *ctx)
{
    /* 成立的轉移 */
    const bool t0 = g->X30 && g->R.request_accepted;  /* 請求獲准且相機可用 */
    const bool t1 = g->X30 && g->R.request_refused && !t0;  /* 拒絕請求 */
    const bool t2 = g->X31 && g->R.image_ready;  /* 取像完成且長度合法 */
    const bool t3 = g->X31 && g->R.capture_failed && !t2;  /* 失敗或逾時 */
    const bool t4 = g->X32 && g->R.photo_verified;  /* 寫入及標頭驗證成功 */
    const bool t5 = g->X32 && g->R.save_failed && !t4;  /* 失敗或逾時 */
    const bool t6 = g->X33 && g->R.result_reported;  /* 結果已交付 */
    const bool t7 = g->X34 && g->R.failure_reported;  /* 清理及回報完成 */

    /* 關閉來源步驟 */
    if (t0) g->X30 = false;
    if (t1) g->X30 = false;
    if (t2) g->X31 = false;
    if (t3) g->X31 = false;
    if (t4) g->X32 = false;
    if (t5) g->X32 = false;
    if (t6) g->X33 = false;
    if (t7) g->X34 = false;
    /* 啟動目的步驟 */
    if (t0) g->X31 = true;
    if (t1) g->X34 = true;
    if (t2) g->X32 = true;
    if (t3) g->X34 = true;
    if (t4) g->X33 = true;
    if (t5) g->X34 = true;
    if (t6) g->X30 = true;
    if (t7) g->X30 = true;

    g->R = (__typeof__(g->R)){0};
    g->entry = t0 || t1 || t2 || t3 || t4 || t5 || t6 || t7;
    (void)ctx;
    return g->entry;
}

void g3_run(g3_t *g, void *ctx)
{
    do {
        g3_action(g, ctx);
    } while (g3_grafcet(g, ctx));
}

int g3_active(const g3_t *g)
{
    if (g->X30) return 30;
    if (g->X31) return 31;
    if (g->X32) return 32;
    if (g->X33) return 33;
    if (g->X34) return 34;
    return -1;
}
