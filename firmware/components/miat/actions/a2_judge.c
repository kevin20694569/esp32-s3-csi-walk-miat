#include "a2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- A21 計算分數 ---- */

static double rssi_change(const window_t *w)
{
    int sum = 0, pairs = 0;
    for (int i = 1; i < BINS; i++) {
        if ((w->mask >> (i - 1) & 3u) == 3u) {
            sum += abs(window_bin(w, i)->rssi - window_bin(w, i - 1)->rssi);
            pairs++;
        }
    }
    return pairs ? (double)sum / pairs : 0;
}

/* 子載波 k 在 mask 各格的平均振幅，依時間排列。 */
static int averages(const window_t *w, uint32_t mask, int k, float out[BINS])
{
    int count = 0;
    for (int i = 0; i < BINS; i++) {
        if (mask >> i & 1u) {
            const bin_t *bin = window_bin(w, i);
            out[count++] = bin->amplitude[k] / bin->packets;
        }
    }
    return count;
}

static double csi_change(const window_t *w, uint32_t mask)
{
    float total = 0;
    for (int k = 0; k < SUBCARRIERS; k++) {
        float a[BINS], mean = 0, squares = 0;
        int count = averages(w, mask, k, a);
        for (int i = 0; i < count; i++) {
            mean += a[i];
        }
        mean /= count;
        for (int i = 0; i < count; i++) {
            squares += (a[i] - mean) * (a[i] - mean);
        }
        total += squares / count;
    }
    return sqrtf(total);
}

static int by_value(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

/* 去掉離各子載波中位數最遠的幾格，同距離時先去掉較晚的。 */
static uint32_t steadiest(const window_t *w)
{
    float distance[BINS] = {0};
    int position[BINS], count = 0;
    for (int i = 0; i < BINS; i++) {
        if (w->mask >> i & 1u) {
            position[count++] = i;
        }
    }
    for (int k = 0; k < SUBCARRIERS; k++) {
        float a[BINS], sorted[BINS];
        averages(w, w->mask, k, a);
        memcpy(sorted, a, sizeof sorted);
        qsort(sorted, (size_t)count, sizeof *sorted, by_value);
        float median = count % 2 ? sorted[count / 2] : (sorted[count / 2 - 1] + sorted[count / 2]) / 2;
        for (int i = 0; i < count; i++) {
            distance[i] += (a[i] - median) * (a[i] - median);
        }
    }
    uint32_t mask = w->mask;
    for (int n = 0; n < STEADY_LEFT_OUT; n++) {
        int farthest = 0;
        for (int i = 1; i < count; i++) {
            if (distance[i] >= distance[farthest]) {
                farthest = i;
            }
        }
        distance[farthest] = -1;
        mask &= ~(1u << position[farthest]);
    }
    return mask;
}

/* ---- A22 套用規則 ---- */

static bool meets_rule(const settings_t *s, double rssi_score, double csi_score)
{
    bool rssi = rssi_score >= s->rssi_threshold;
    bool csi = csi_score >= s->csi_threshold;
    switch (s->mode) {
    case MODE_EITHER: return rssi || csi;
    case MODE_RSSI: return rssi;
    case MODE_CSI: return csi;
    default: return rssi && csi;
    }
}

verdict_t a2_judge(const window_t *w, const settings_t *s)
{
    verdict_t v = {.start_us = w->start_us, .filled = w->filled, .symbol = SYMBOL_G,
                   .settings_version = s->version};
    if (w->filled < MIN_BINS) {
        return v;
    }
    v.rssi_score = rssi_change(w);
    v.csi_score = csi_change(w, w->mask);
    if (window_aligned(w->start_us)) {
        v.csi_steady = csi_change(w, steadiest(w));
    }
    v.symbol = meets_rule(s, v.rssi_score, v.csi_score) ? SYMBOL_H : SYMBOL_Q;
    return v;
}

/* ---- A23 更新狀態 ---- */

void a2_init(a2_t *a, const settings_t *settings, event_sink_t deliver, void *ctx)
{
    memset(a, 0, sizeof *a);
    a->deliver = deliver;
    a->deliver_ctx = ctx;
    a2_configure(a, settings);
    g2_init(&a->g);
}

void a2_configure(a2_t *a, const settings_t *settings)
{
    a->quiet_limit = settings->quiet_windows * HOPS;
}

void a2_verdict(a2_t *a, const verdict_t *v)
{
    a->symbol = v->symbol;
    a->window_start_us = v->start_us;
    a->time_us = v->start_us + WINDOW_US;
    a->rssi_score = v->rssi_score;
    a->csi_score = v->csi_score;
    g2_run(&a->g, a);
}

void a2_timeout(a2_t *a, int64_t time_us)
{
    a->symbol = SYMBOL_T;
    a->time_us = time_us;
    a->rssi_score = a->csi_score = 0;
    g2_run(&a->g, a);
}

/* 取出一個符號，更新計數並設定轉移條件。符號只用一次。 */
static void take_symbol(g2_t *g, a2_t *a)
{
    symbol_t symbol = a->symbol;
    a->symbol = SYMBOL_NONE;
    switch (symbol) {
    case SYMBOL_H:
        a->missing_count = a->quiet_count = 0;
        a->walk_end_us = a->time_us;
        g->R.hit = true;
        break;
    case SYMBOL_Q:
        a->missing_count = 0;
        a->quiet_count++;
        g->R.quiet = true;
        g->R.quiet_limit = a->quiet_count >= a->quiet_limit;
        break;
    case SYMBOL_G:
        a->missing_count++;
        g->R.lost = a->missing_count >= MISSING_LIMIT;
        break;
    case SYMBOL_T:
        g->R.lost = true;
        break;
    case SYMBOL_NONE:
        break;
    }
}

void g2_x20(g2_t *g, void *ctx) { take_symbol(g, ctx); }
void g2_x21(g2_t *g, void *ctx) { take_symbol(g, ctx); }
void g2_x22(g2_t *g, void *ctx) { take_symbol(g, ctx); }
void g2_x23(g2_t *g, void *ctx) { take_symbol(g, ctx); }

static void deliver(a2_t *a, event_type_t type, int64_t duration_us)
{
    event_t event = {.type = type, .time_us = a->time_us, .rssi_score = a->rssi_score,
                     .csi_score = a->csi_score, .duration_us = duration_us};
    a->deliver(a->deliver_ctx, &event);
}

void g2_started(void *ctx)
{
    a2_t *a = ctx;
    a->walk_start_us = a->window_start_us;
    deliver(a, EVENT_STARTED, 0);
}

void g2_stopped(void *ctx)
{
    a2_t *a = ctx;
    deliver(a, EVENT_STOPPED, a->walk_end_us - a->walk_start_us);
}

void g2_sensing_lost(void *ctx) { deliver(ctx, EVENT_SENSING_LOST, 0); }
void g2_sensing_restored(void *ctx) { deliver(ctx, EVENT_SENSING_RESTORED, 0); }

state_t a2_state(const a2_t *a)
{
    switch (g2_active(&a->g)) {
    case 21: return STATE_IDLE;
    case 22: return STATE_WALKING;
    case 23: return STATE_NO_SENSING;
    default: return STATE_WAITING;
    }
}

/* 恆亮表示正常判定，閃爍表示尚未就緒或故障。走動時不論是否連線都亮紅燈，與觸發腳一致。 */
led_t a2_led(state_t state, bool connected, int64_t uptime_us)
{
    bool slow = uptime_us / 500000 % 2 == 0;
    bool fast = uptime_us / 200000 % 2 == 0;
    if (state == STATE_WALKING) {
        return LED_RED;
    }
    if (!connected) {
        return slow ? LED_BLUE : LED_OFF;
    }
    switch (state) {
    case STATE_WAITING: return slow ? LED_WHITE : LED_OFF;
    case STATE_NO_SENSING: return fast ? LED_YELLOW : LED_OFF;
    default: return LED_GREEN;
    }
}

/* ---- 名稱 ---- */

static const char *const MODES[MODE_COUNT] = {"both", "either", "rssi", "csi"};

const char *mode_name(rule_mode_t mode)
{
    return (unsigned)mode < MODE_COUNT ? MODES[mode] : "unknown";
}

bool mode_parse(const char *name, rule_mode_t *mode)
{
    for (int i = 0; i < MODE_COUNT; i++) {
        if (!strcmp(name, MODES[i])) {
            *mode = (rule_mode_t)i;
            return true;
        }
    }
    return false;
}

const char *state_name(state_t state)
{
    static const char *const names[] = {"waiting", "idle", "walking", "no_sensing"};
    return (unsigned)state < 4 ? names[state] : "unknown";
}

const char *event_name(event_type_t type)
{
    static const char *const names[] = {"walk_started", "walk_stopped", "sensing_lost", "sensing_restored"};
    return (unsigned)type < 4 ? names[type] : "unknown";
}
