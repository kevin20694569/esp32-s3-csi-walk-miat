/* 由 tools/synth.py 依 model/g2.toml 合成，請勿手動修改。 */

#include "g2.h"

void g2_init(g2_t *g)
{
    *g = (g2_t){.X20 = true, .entry = true};
}

void g2_action(g2_t *g, void *ctx)
{
    if (g->X20) g2_x20(g, ctx);
    if (g->X21) g2_x21(g, ctx);
    if (g->X22) g2_x22(g, ctx);
    if (g->X23) g2_x23(g, ctx);
}

bool g2_grafcet(g2_t *g, void *ctx)
{
    /* 成立的轉移 */
    const bool t0 = g->X20 && g->R.quiet;  /* Q */
    const bool t1 = g->X20 && g->R.hit && !t0;  /* H */
    const bool t2 = g->X20 && g->R.lost && !t0 && !t1;  /* L */
    const bool t3 = g->X21 && g->R.hit;  /* H */
    const bool t4 = g->X21 && g->R.lost && !t3;  /* L */
    const bool t5 = g->X22 && g->R.quiet_limit;  /* Q 達上限 */
    const bool t6 = g->X22 && g->R.lost && !t5;  /* L */
    const bool t7 = g->X23 && g->R.quiet;  /* Q */
    const bool t8 = g->X23 && g->R.hit && !t7;  /* H */

    /* 關閉來源步驟 */
    if (t0) g->X20 = false;
    if (t1) g->X20 = false;
    if (t2) g->X20 = false;
    if (t3) g->X21 = false;
    if (t4) g->X21 = false;
    if (t5) g->X22 = false;
    if (t6) g->X22 = false;
    if (t7) g->X23 = false;
    if (t8) g->X23 = false;
    /* 啟動目的步驟 */
    if (t0) g->X21 = true;
    if (t1) g->X22 = true;
    if (t2) g->X23 = true;
    if (t3) g->X22 = true;
    if (t4) g->X23 = true;
    if (t5) g->X21 = true;
    if (t6) g->X23 = true;
    if (t7) g->X21 = true;
    if (t8) g->X22 = true;

    g->R = (__typeof__(g->R)){0};
    g->entry = t0 || t1 || t2 || t3 || t4 || t5 || t6 || t7 || t8;

    /* 轉移附帶的事件 */
    if (t1) { g2_started(ctx); }
    if (t2) { g2_sensing_lost(ctx); }
    if (t3) { g2_started(ctx); }
    if (t4) { g2_sensing_lost(ctx); }
    if (t5) { g2_stopped(ctx); }
    if (t6) { g2_stopped(ctx); g2_sensing_lost(ctx); }
    if (t7) { g2_sensing_restored(ctx); }
    if (t8) { g2_sensing_restored(ctx); g2_started(ctx); }
    return g->entry;
}

void g2_run(g2_t *g, void *ctx)
{
    do {
        g2_action(g, ctx);
    } while (g2_grafcet(g, ctx));
}

int g2_active(const g2_t *g)
{
    if (g->X20) return 20;
    if (g->X21) return 21;
    if (g->X22) return 22;
    if (g->X23) return 23;
    return -1;
}
