/* 由 tools/synth.py 依 model/g1.toml 合成，請勿手動修改。 */

#include "g1.h"

void g1_init(g1_t *g)
{
    *g = (g1_t){.X10 = true, .entry = true};
}

void g1_action(g1_t *g, void *ctx)
{
    if (g->X10) g1_x10(g, ctx);
    if (g->X11) g1_x11(g, ctx);
    if (g->X12) g1_x12(g, ctx);
    if (g->X13) g1_x13(g, ctx);
    if (g->X14) g1_x14(g, ctx);
}

bool g1_grafcet(g1_t *g, void *ctx)
{
    /* 成立的轉移 */
    const bool t0 = g->X10 && g->R.packet_valid;  /* 封包有效且時間遞增 */
    const bool t1 = g->X10 && g->R.packet_rejected && !t0;  /* 無效、過期或保留中 */
    const bool t2 = g->X10 && g->R.stream_resumed && !t0 && !t1;  /* 斷流後的第一筆有效封包 */
    const bool t3 = g->X11 && g->R.window_due;  /* 滿 2 秒且到步進點 */
    const bool t4 = g->X11 && g->R.sample_stored && !t3;  /* 樣本已放入 */
    const bool t5 = g->X12 && g->R.window_delivered;  /* 視窗已交付 */
    const bool t6 = g->X13 && g->R.packet_done;  /* 分格處理完畢 */
    const bool t7 = g->X14 && g->R.bins_cleared;  /* 分格已清空 */

    /* 關閉來源步驟 */
    if (t0) g->X10 = false;
    if (t1) g->X10 = false;
    if (t2) g->X10 = false;
    if (t3) g->X11 = false;
    if (t4) g->X11 = false;
    if (t5) g->X12 = false;
    if (t6) g->X13 = false;
    if (t7) g->X14 = false;
    /* 啟動目的步驟 */
    if (t0) g->X11 = true;
    if (t1) g->X13 = true;
    if (t2) g->X14 = true;
    if (t3) g->X12 = true;
    if (t4) g->X13 = true;
    if (t5) g->X11 = true;
    if (t6) g->X10 = true;
    if (t7) g->X11 = true;

    g->R = (__typeof__(g->R)){0};
    g->entry = t0 || t1 || t2 || t3 || t4 || t5 || t6 || t7;
    (void)ctx;
    return g->entry;
}

void g1_run(g1_t *g, void *ctx)
{
    do {
        g1_action(g, ctx);
    } while (g1_grafcet(g, ctx));
}

int g1_active(const g1_t *g)
{
    if (g->X10) return 10;
    if (g->X11) return 11;
    if (g->X12) return 12;
    if (g->X13) return 13;
    if (g->X14) return 14;
    return -1;
}
