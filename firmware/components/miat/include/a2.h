/* A2 判定走動，由 G2 控制。 */
#pragma once

#include "g2.h"
#include "types.h"

#define MISSING_LIMIT 12          /* 連續缺樣視窗數 */
#define STEADY_LEFT_OUT 5

typedef void (*event_sink_t)(void *ctx, const event_t *event);

typedef struct {
    g2_t g;
    event_sink_t deliver;
    void *deliver_ctx;
    int quiet_limit;

    /* 本次輸入 */
    symbol_t symbol;
    int64_t time_us;
    double rssi_score, csi_score;

    int quiet_count;
    int missing_count;
    int64_t window_start_us;
    int64_t walk_start_us;
    int64_t walk_end_us;
} a2_t;

void a2_init(a2_t *a, const settings_t *settings, event_sink_t deliver, void *ctx);
void a2_configure(a2_t *a, const settings_t *settings);

/* A21、A22：計算分數並轉成符號 H、Q 或 G。 */
verdict_t a2_judge(const window_t *window, const settings_t *settings);
/* A23：送入一筆判定，或在斷流時送入 T。 */
void a2_verdict(a2_t *a, const verdict_t *verdict);
void a2_timeout(a2_t *a, int64_t time_us);

state_t a2_state(const a2_t *a);
led_t a2_led(state_t state, bool connected, int64_t uptime_us);

const char *mode_name(rule_mode_t mode);
bool mode_parse(const char *name, rule_mode_t *mode);
const char *state_name(state_t state);
const char *event_name(event_type_t type);
