/* 由 tools/synth.py 依 model/g0.toml 合成，請勿手動修改。 */

#include "g0.h"

void g0_init(g0_t *g)
{
    *g = (g0_t){.X0 = true, .entry = true};
}

void g0_action(g0_t *g, void *ctx)
{
    if (g->X0) g0_x0(g, ctx);
    if (g->X1) g0_x1(g, ctx);
    if (g->X2) g0_x2(g, ctx);
    if (g->X9) g0_x9(g, ctx);
}

bool g0_grafcet(g0_t *g, void *ctx)
{
    /* 成立的轉移 */
    const bool t0 = g->X0 && g->R.self_test_ok;  /* 核心自檢通過 */
    const bool t1 = g->X0 && g->R.self_test_failed && !t0;  /* 自檢失敗或逾時 */
    const bool t2 = g->X1 && g->R.services_ready;  /* 任務就緒 */
    const bool t3 = g->X1 && g->R.start_failed && !t2;  /* 啟動失敗或逾時 */
    const bool t4 = g->X2 && g->R.core_fault;  /* 核心故障 */
    const bool t5 = g->X9 && g->R.reset;  /* 重置 */

    /* 關閉來源步驟 */
    if (t0) g->X0 = false;
    if (t1) g->X0 = false;
    if (t2) g->X1 = false;
    if (t3) g->X1 = false;
    if (t4) g->X2 = false;
    if (t5) g->X9 = false;
    /* 啟動目的步驟 */
    if (t0) g->X1 = true;
    if (t1) g->X9 = true;
    if (t2) g->X2 = true;
    if (t3) g->X9 = true;
    if (t4) g->X9 = true;
    if (t5) g->X0 = true;

    g->R = (__typeof__(g->R)){0};
    g->entry = t0 || t1 || t2 || t3 || t4 || t5;
    (void)ctx;
    return g->entry;
}

void g0_run(g0_t *g, void *ctx)
{
    do {
        g0_action(g, ctx);
    } while (g0_grafcet(g, ctx));
}

int g0_active(const g0_t *g)
{
    if (g->X0) return 0;
    if (g->X1) return 1;
    if (g->X2) return 2;
    if (g->X9) return 9;
    return -1;
}
