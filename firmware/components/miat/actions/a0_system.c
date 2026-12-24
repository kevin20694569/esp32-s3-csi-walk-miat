#include "system.h"

#include <math.h>
#include <string.h>

#include "hal.h"

/* ---- 設定（C1、C2） ---- */

settings_t settings_defaults(void)
{
    return (settings_t){.mode = MODE_BOTH, .rssi_threshold = 0.4, .csi_threshold = 0.025, .quiet_windows = 3,
                        .trigger_enabled = true, .usb_csi = true, .auto_photo = true, .version = 1};
}

bool settings_valid(const settings_t *s)
{
    return (unsigned)s->mode < MODE_COUNT &&
           isfinite(s->rssi_threshold) && s->rssi_threshold >= RSSI_THRESHOLD_MIN &&
           s->rssi_threshold <= RSSI_THRESHOLD_MAX &&
           isfinite(s->csi_threshold) && s->csi_threshold >= CSI_THRESHOLD_MIN &&
           s->csi_threshold <= CSI_THRESHOLD_MAX &&
           s->quiet_windows >= QUIET_WINDOWS_MIN && s->quiet_windows <= QUIET_WINDOWS_MAX;
}

void system_apply(system_t *s, const settings_t *settings)
{
    s->settings = *settings;
    a2_configure(&s->a2, settings);
}

/* ---- 感測：G1 的視窗交給 G2，G2 的事件交給紀錄 ---- */

static void on_event(void *ctx, const event_t *event)
{
    system_t *s = ctx;
    if (event->type == EVENT_STARTED) {
        s->walks++;
    }
    journal_event(&s->journal, event, hal_now_us(), hal_wall_time());
}

static void on_window(void *ctx, const window_t *window)
{
    system_t *s = ctx;
    verdict_t v = a2_judge(window, &s->settings);
    a2_verdict(&s->a2, &v);
    journal_window(&s->journal, &v, a2_state(&s->a2), hal_now_us());
}

static void on_snapshot(void *ctx, photo_info_t *info)
{
    system_t *s = ctx;
    hal_lock(LOCK_SENSE, HAL_FOREVER);
    const verdict_t *live = &s->journal.live;
    info->time = hal_wall_time();
    info->uptime_ms = hal_now_us() / 1000;
    info->state = (uint8_t)a2_state(&s->a2);
    info->mode = (uint8_t)s->settings.mode;
    info->rssi_threshold = (float)s->settings.rssi_threshold;
    info->csi_threshold = (float)s->settings.csi_threshold;
    info->rssi = (int8_t)s->last_rssi;
    info->packets_per_s = (uint16_t)s->packets_per_s;
    info->has_window = s->journal.has_live && live->symbol != SYMBOL_G;
    if (info->has_window) {
        info->rssi_score = (float)live->rssi_score;
        info->csi_score = (float)live->csi_score;
        info->walking = live->symbol == SYMBOL_H;
    }
    hal_unlock(LOCK_SENSE);
}

void system_sense(system_t *s, const packet_t *packet)
{
    hal_lock(LOCK_SENSE, HAL_FOREVER);
    int64_t now = hal_now_us();
    s->beat_us = now;
    /* 先處理已到達的封包，再檢查斷流。 */
    if (packet) {
        s->packets++;
        s->last_packet_us = packet->uptime_us;
        s->last_rssi = packet->rssi;
        a1_packet(&s->a1, packet);
        s->last_device_us = (int64_t)s->a1.elapsed_us;
    }
    int64_t silence = now - s->last_packet_us;
    if (s->last_packet_us >= 0 && silence > SILENCE_LIMIT_US) {
        a1_interrupt(&s->a1);
        a2_timeout(&s->a2, s->last_device_us + silence);
    }
    if (now - s->rate_start_us >= 1000000) {
        s->packets_per_s = s->packets;
        s->packets = 0;
        s->rate_start_us = now;
    }
    state_t state = a2_state(&s->a2);
    bool walking = state == STATE_WALKING;
    s->trigger = walking && s->settings.trigger_enabled && !s->stopping;
    hal_output(s->trigger, s->stopping ? LED_OFF : a2_led(state, hal_connected(), now));
    a3_plan(&s->a3, walking, s->walks, s->settings.auto_photo, now);
    hal_unlock(LOCK_SENSE);
}

void system_connected(system_t *s)
{
    hal_lock(LOCK_SENSE, HAL_FOREVER);
    if (s->last_packet_us < 0) {
        s->last_packet_us = hal_now_us();
    }
    hal_unlock(LOCK_SENSE);
}

/* ---- G0 主控制器 ---- */

void system_init(system_t *s)
{
    memset(s, 0, sizeof *s);
    g0_init(&s->g);
}

void system_supervise(system_t *s)
{
    g0_run(&s->g, s);
}

static bool over_limit(const system_t *s, int64_t limit_us)
{
    return hal_now_us() - s->entered_us > limit_us;
}

void g0_x0(g0_t *g, void *ctx)
{
    system_t *s = ctx;
    s->entered_us = hal_now_us();
    hal_output(false, LED_OFF);
    bool passed = hal_self_test();

    settings_t settings = settings_defaults(), saved;
    if (passed && hal_settings_load(&saved) && settings_valid(&saved)) {
        settings = saved;
    }
    s->stopping = s->trigger = false;
    s->walks = 0;
    s->last_packet_us = -1;
    s->rate_start_us = s->beat_us = hal_now_us();
    a1_init(&s->a1, on_window, s);
    a2_init(&s->a2, &settings, on_event, s);
    system_apply(s, &settings);
    memset(&s->journal, 0, sizeof s->journal);
    a3_init(&s->a3, on_snapshot, s);
    if (passed) {
        store_open(&s->a3.store);
    }
    s->fault = "self test";
    g->R.self_test_ok = passed && !over_limit(s, STEP_LIMIT_US);
    g->R.self_test_failed = !g->R.self_test_ok;
}

void g0_x1(g0_t *g, void *ctx)
{
    system_t *s = ctx;
    if (g->entry) {
        s->entered_us = hal_now_us();
        hal_services_begin();
    }
    service_t state = hal_services_state();
    s->fault = "start";
    g->R.services_ready = state == SERVICE_READY;
    g->R.start_failed = state == SERVICE_FAILED || (state == SERVICE_PENDING && over_limit(s, STEP_LIMIT_US));
}

void g0_x2(g0_t *g, void *ctx)
{
    system_t *s = ctx;
    bool alive = hal_lock(LOCK_SENSE, 1000);
    if (alive) {
        alive = hal_now_us() - s->beat_us <= STEP_LIMIT_US;
        hal_unlock(LOCK_SENSE);
    }
    s->fault = "sensing";
    g->R.core_fault = !alive;
}

void g0_x9(g0_t *g, void *ctx)
{
    system_t *s = ctx;
    if (g->entry) {
        s->entered_us = hal_now_us();
        s->stopping = true;
        hal_output(false, LED_OFF);
        hal_save_fault(s->fault);
    }
    if (a3_stop(&s->a3) || over_limit(s, RELEASE_LIMIT_US)) {
        hal_restart();
        g->R.reset = true;
    }
}
