/* 以模擬硬體執行 G0 至 G4，核對步驟、事件與輸出。 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "a4.h"
#include "fake_hal.h"

static int s_failed, s_checks;
#define CHECK(condition) do { s_checks++; if (!(condition)) { s_failed++; \
    printf("  失敗 %s:%d %s\n", __func__, __LINE__, #condition); } } while (0)

static system_t sys;
static a4_t web;

static void boot(void)
{
    system_init(&sys);
    system_supervise(&sys);
    a4_init(&web, &sys);
}

static void start(void)
{
    fake_reset();
    boot();
}

/* ---- G2 ---- */

static char s_events[64];

static void note_event(void *ctx, const event_t *event)
{
    (void)ctx;
    strcat(s_events, (const char *[]){"始", "停", "斷", "復"}[event->type]);
}

static void test_g2_sequences(void)
{
    static const struct { const char *input; int step; const char *events; } cases[] = {
        {"Q", 21, ""}, {"H", 22, "始"}, {"HHH", 22, "始"},
        {"HQQQQQQQQQQQ", 22, "始"}, {"HQQQQQQQQQQQQ", 21, "始停"},
        {"HQQHQQQQQQQQQQQ", 22, "始"}, {"HGGGGGGGGGGG", 22, "始"},
        {"HGGGGGGGGGGGG", 23, "始停斷"}, {"HTT", 23, "始停斷"},
        {"TQ", 21, "斷復"}, {"TH", 22, "斷復始"}, {"HQQQQQQGQQQQQQ", 21, "始停"},
        {"T", 23, "斷"}, {"QT", 23, "斷"}, {"QH", 22, "始"}, {"GGG", 20, ""},
    };
    settings_t settings = settings_defaults();
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        a2_t a;
        int64_t at = 0;
        a2_init(&a, &settings, note_event, NULL);
        s_events[0] = '\0';
        for (const char *c = cases[i].input; *c; c++, at += WINDOW_US / HOPS) {
            if (*c == 'T') {
                a2_timeout(&a, at);
            } else {
                verdict_t v = {.start_us = at, .symbol = *c == 'H' ? SYMBOL_H : *c == 'Q' ? SYMBOL_Q : SYMBOL_G};
                a2_verdict(&a, &v);
            }
            CHECK(a.g.X20 + a.g.X21 + a.g.X22 + a.g.X23 == 1);
        }
        if (g2_active(&a.g) != cases[i].step || strcmp(s_events, cases[i].events)) {
            printf("  序列 %s：步驟 %d，事件 %s\n", cases[i].input, g2_active(&a.g), s_events);
        }
        CHECK(g2_active(&a.g) == cases[i].step);
        CHECK(!strcmp(s_events, cases[i].events));
    }
}

/* ---- G1 ---- */

static window_t s_seen[64];
static int s_seen_count;

static void note_window(void *ctx, const window_t *w)
{
    (void)ctx;
    s_seen[s_seen_count++ % 64] = *w;
}

static packet_t packet_at(int32_t id, uint32_t timestamp, int rssi)
{
    packet_t p = {.id = id, .timestamp = timestamp, .uptime_us = fake.now_us, .rssi = rssi, .format = {6, 0, 1, 1, 128}};
    for (int i = 0; i < CSI_VALUES; i++) {
        p.csi[i] = (int8_t)(i % 23 + 3);
    }
    return p;
}

static void test_g1_windows(void)
{
    static a1_t a;
    a1_init(&a, note_window, NULL);
    s_seen_count = 0;
    uint32_t t = 0xFFF00000u;                       /* 途中會繞回 */
    for (int i = 0; i < 99; i++) {
        packet_t p = packet_at(i, t + (uint32_t)i * 10000, -40);
        a1_packet(&a, &p);
    }
    CHECK(!a.locked && s_seen_count == 0);          /* 第 100 筆才選定格式 */
    for (int i = 99; i < 200; i++) {
        packet_t p = packet_at(i, t + (uint32_t)i * 10000, -40);
        a1_packet(&a, &p);
    }
    CHECK(a.locked && s_seen_count == 0 && !a.warmup);   /* 用完即釋放 */
    packet_t next = packet_at(200, t + 2000000, -40);
    a1_packet(&a, &next);
    CHECK(s_seen_count == 1 && s_seen[0].start_us == 0 && s_seen[0].filled == 20 && s_seen[0].mask == 0xFFFFF);

    packet_t repeated = packet_at(200, t + 2010000, -40), backwards = packet_at(201, t + 1000, -40);
    a1_packet(&a, &repeated);
    a1_packet(&a, &backwards);
    CHECK(g1_active(&a.g) == 10 && s_seen_count == 1);

    /* 中斷 3 秒後恢復，一次發布多個視窗，資料逐漸變少。 */
    packet_t late = packet_at(202, t + 1000 + 3000000, -40);
    a1_packet(&a, &late);
    CHECK(s_seen_count == 7);
    CHECK(s_seen[1].filled == 16 && s_seen[2].filled == 11 && s_seen[6].filled == 0);
    CHECK(a.g.X10 && !a.g.X11 && !a.g.X12 && !a.g.X13);
}

static void test_g1_relock(void)
{
    static a1_t a;
    a1_init(&a, note_window, NULL);
    int id = 0;
    for (; id < 100; id++) {
        packet_t p = packet_at(id, (uint32_t)id * 10000, -40);
        a1_packet(&a, &p);
    }
    CHECK(a.locked && a.format.channel == 6);
    for (int i = 0; i < 398; i++, id++) {          /* 第 300 筆解除，並算進新的 100 筆 */
        packet_t p = packet_at(id, (uint32_t)id * 10000, -40);
        p.format.channel = 11;
        a1_packet(&a, &p);
        CHECK(a.locked == (i < 299));
    }
    packet_t p = packet_at(id, (uint32_t)id * 10000, -40);
    p.format.channel = 11;
    a1_packet(&a, &p);
    CHECK(a.locked && a.format.channel == 11 && !a.warmup);
}

/* ---- A21、A22 ---- */

static void test_scores(void)
{
    static bin_t bins[BINS];
    for (int i = 0; i < BINS; i++) {
        bins[i].packets = 2;
        bins[i].rssi = i >= 1 && i <= 8 ? -40 - i % 2 : -40;
        for (int k = 0; k < SUBCARRIERS; k++) {
            bins[i].amplitude[k] = 0.2f;
        }
        bins[i].amplitude[3] = i % 2 ? 0.3f : 0.1f;  /* 平均 0.15 與 0.05，變異數 0.0025 */
    }
    settings_t s = settings_defaults();
    window_t w = {.mask = 0xFFFFF, .filled = 20, .ring = bins};
    verdict_t v = a2_judge(&w, &s);
    CHECK(fabs(v.rssi_score - 8.0 / 19) < 1e-12);    /* 19 對中有 8 對相差 1 dB */
    CHECK(fabs(v.csi_score - 0.05) < 1e-6);
    CHECK(v.symbol == SYMBOL_H);

    static const struct { rule_mode_t mode; double rssi, csi; symbol_t symbol; } rules[] = {
        {MODE_BOTH, 0.4, 0.06, SYMBOL_Q}, {MODE_EITHER, 0.4, 0.06, SYMBOL_H}, {MODE_RSSI, 0.4, 0.06, SYMBOL_H},
        {MODE_CSI, 0.4, 0.06, SYMBOL_Q}, {MODE_BOTH, 0.5, 0.04, SYMBOL_Q}, {MODE_EITHER, 0.5, 0.04, SYMBOL_H},
        {MODE_RSSI, 0.5, 0.04, SYMBOL_Q}, {MODE_CSI, 0.5, 0.04, SYMBOL_H}, {MODE_RSSI, 8.0 / 19, 0.04, SYMBOL_H},
    };
    for (size_t i = 0; i < sizeof rules / sizeof *rules; i++) {
        s.mode = rules[i].mode;
        s.rssi_threshold = rules[i].rssi;
        s.csi_threshold = rules[i].csi;
        CHECK(a2_judge(&w, &s).symbol == rules[i].symbol);
    }
    w.filled = 15;
    w.mask = 0x7FFF;
    CHECK(a2_judge(&w, &s).symbol == SYMBOL_G);
    w.filled = 16;
    w.mask = 0xFFFF;
    CHECK(a2_judge(&w, &s).symbol != SYMBOL_G);
}

/* ---- 感測整合：G1 → G2 → 輸出 ---- */

static int32_t s_id;

/* 送出一段時間的封包，走動時 RSSI 與 CSI 一起變動。 */
static void feed(double seconds, bool walking)
{
    for (int i = 0; i < seconds * 100; i++) {
        fake.now_us += 10000;
        s_id++;
        packet_t p = packet_at(s_id, (uint32_t)fake.now_us, walking ? -40 - s_id / 10 % 2 * 2 : -40);
        if (walking) {
            for (int k = 0; k < 64; k++) {
                p.csi[k] = (int8_t)(p.csi[k] + s_id / 10 % 2 * 20);
            }
        }
        system_sense(&sys, &p);
    }
}

static void silence(double seconds)
{
    for (int i = 0; i < seconds * 20; i++) {
        fake.now_us += 50000;
        system_sense(&sys, NULL);
    }
}

static void test_sensing(void)
{
    start();
    CHECK(a2_state(&sys.a2) == STATE_WAITING);
    silence(20);
    CHECK(a2_state(&sys.a2) == STATE_WAITING);       /* 尚未連線，不算斷流 */
    feed(4, false);
    CHECK(a2_state(&sys.a2) == STATE_IDLE && !fake.trigger && fake.led == LED_GREEN);
    feed(3, true);
    CHECK(a2_state(&sys.a2) == STATE_WALKING && fake.trigger && fake.led == LED_RED && sys.walks == 1);
    CHECK(sys.packets_per_s >= 99 && sys.packets_per_s <= 101);
    feed(5, false);
    CHECK(a2_state(&sys.a2) == STATE_WALKING);
    feed(4, false);
    CHECK(a2_state(&sys.a2) == STATE_IDLE && !fake.trigger);
    feed(3, true);
    silence(4.9);
    CHECK(a2_state(&sys.a2) == STATE_WALKING);
    silence(0.3);
    CHECK(a2_state(&sys.a2) == STATE_NO_SENSING && !fake.trigger);
    uint32_t events = sys.journal.event_count;
    silence(5);
    CHECK(sys.journal.event_count == events);        /* 重複的 T 不重發 */
    CHECK(sys.journal.events[(events - 1) % JOURNAL_EVENTS].event.type == EVENT_SENSING_LOST);
    CHECK(sys.journal.events[(events - 2) % JOURNAL_EVENTS].event.type == EVENT_STOPPED);
    fake.connected = false;
    silence(1);
    CHECK(fake.led == LED_BLUE || fake.led == LED_OFF);
    CHECK(sys.walks == 2);
}

/* 事件依序以一個字表示，從第 from 個事件開始。 */
static const char *history(uint32_t from)
{
    static char text[64];
    text[0] = '\0';
    for (uint32_t i = from; i < sys.journal.event_count; i++) {
        strcat(text, (const char *[]){"始", "停", "斷", "復"}[sys.journal.events[i % JOURNAL_EVENTS].event.type]);
    }
    return text;
}

/* 斷流前的資料不可用來判定恢復，否則會多出一輪恢復與中斷。 */
static void test_resume(void)
{
    static const double gaps[] = {5.2, 6.05, 7, 7.95, 30, 600};
    for (int walking = 0; walking < 2; walking++) {
        for (size_t i = 0; i < sizeof gaps / sizeof *gaps; i++) {
            start();
            feed(4, false);
            feed(3.3, walking);
            uint32_t before = sys.journal.event_count;
            silence(gaps[i]);
            CHECK(!strcmp(history(before), walking ? "停斷" : "斷"));
            before = sys.journal.event_count;
            feed(1.5, walking);
            CHECK(sys.journal.event_count == before && a2_state(&sys.a2) == STATE_NO_SENSING);
            feed(3, walking);
            CHECK(!strcmp(history(before), walking ? "復始" : "復"));
            CHECK(sys.walks == (walking ? 2u : 0u));
        }
    }
    /* 短暫缺包仍沿用原有資料。缺到連續 12 個視窗時，只中斷與恢復各一次。 */
    start();
    feed(6, false);
    uint32_t before = sys.journal.event_count;
    silence(3);
    feed(4, false);
    CHECK(sys.journal.event_count == before && a2_state(&sys.a2) == STATE_IDLE);
    silence(4.5);
    feed(4, false);
    CHECK(!strcmp(history(before), "斷復") && a2_state(&sys.a2) == STATE_IDLE);
}

static void test_trigger_switch(void)
{
    start();
    sys.settings.trigger_enabled = false;
    feed(6, true);
    CHECK(a2_state(&sys.a2) == STATE_WALKING && !fake.trigger && fake.led == LED_RED);
}

/* ---- G3 ---- */

static photo_status_t status_of(uint32_t id)
{
    photo_request_t r = {0};
    CHECK(a3_result(&sys.a3, id, &r));
    return r.status;
}

static photo_status_t shoot(void)
{
    uint32_t id = a3_request(&sys.a3, PHOTO_MANUAL, 0);
    a3_run(&sys.a3);
    CHECK(g3_active(&sys.a3.g) == 30 && !sys.a3.jpeg && !sys.a3.working);
    return status_of(id);
}

static void test_g3_results(void)
{
    start();
    CHECK(shoot() == PHOTO_SAVED && sys.a3.store.count == 1);
    fake.capture_result = PHOTO_CAMERA_ERROR;
    CHECK(shoot() == PHOTO_CAMERA_ERROR);
    fake.capture_result = PHOTO_SAVED;
    fake.capture_us = CAPTURE_LIMIT_US + 1;
    CHECK(shoot() == PHOTO_CAMERA_TIMEOUT);
    fake.capture_us = 1000;
    int erases = fake.erases;
    fake.capture_length = PHOTO_MAX_BYTES + 1;
    CHECK(shoot() == PHOTO_BAD_LENGTH);
    fake.capture_length = 0;
    CHECK(shoot() == PHOTO_BAD_LENGTH);
    CHECK(fake.erases == erases);                    /* 擦除前就拒絕 */
    fake.capture_length = PHOTO_MAX_BYTES;
    CHECK(shoot() == PHOTO_SAVED);
    fake.write_us = SAVE_LIMIT_US + 1;
    CHECK(shoot() == PHOTO_SAVE_TIMEOUT);
    fake.write_us = 0;
    fake.corrupt_writes = true;
    CHECK(shoot() == PHOTO_SAVE_ERROR);
    fake.corrupt_writes = false;
    CHECK(sys.a3.store.count == 2);
    fake.camera = false;
    CHECK(shoot() == PHOTO_NO_CAMERA);
    fake.camera_starts = true;
    CHECK(shoot() == PHOTO_SAVED);                   /* 手動請求會重試相機 */
}

static void test_g3_queue(void)
{
    start();
    uint32_t a = a3_request(&sys.a3, PHOTO_WALK, 1), b = a3_request(&sys.a3, PHOTO_MANUAL, 0);
    uint32_t c = a3_request(&sys.a3, PHOTO_WALK, 1);
    CHECK(status_of(c) == PHOTO_BUSY && sys.a3.refused == 1);
    for (int i = 0; i < 20; i++) {                   /* 未受理的請求不會擠掉等待中的紀錄 */
        a3_request(&sys.a3, PHOTO_WALK, 1);
    }
    CHECK(status_of(a) == PHOTO_QUEUED && status_of(b) == PHOTO_QUEUED);
    a3_run(&sys.a3);
    photo_request_t ra, rb;
    CHECK(a3_result(&sys.a3, a, &ra) && a3_result(&sys.a3, b, &rb));
    CHECK(ra.status == PHOTO_SAVED && rb.status == PHOTO_SAVED && ra.seq == 1 && rb.seq == 2);
    CHECK(a3_stop(&sys.a3));
    CHECK(status_of(a3_request(&sys.a3, PHOTO_MANUAL, 0)) == PHOTO_STOPPING);
}

static void test_store(void)
{
    start();
    for (int i = 0; i < FAKE_SLOTS + 2; i++) {
        CHECK(shoot() == PHOTO_SAVED);
    }
    store_t *s = &sys.a3.store;
    CHECK(s->count == FAKE_SLOTS && store_previous(s, 0) == FAKE_SLOTS + 2);
    photo_info_t info;
    CHECK(!store_info(s, 2, &info) && store_info(s, 3, &info));   /* 覆寫最舊的 */

    /* 寫標頭前斷電：重新開啟後看不到這張，其他照片不受影響。 */
    fake.writes_left = 1;
    CHECK(shoot() == PHOTO_SAVE_ERROR);
    fake.writes_left = -1;
    static store_t again;
    store_open(&again);
    CHECK(again.count == FAKE_SLOTS - 1 && again.last_seq == FAKE_SLOTS + 2 && again.next == s->next);

    CHECK(store_delete(s, FAKE_SLOTS + 2));
    store_open(&again);
    CHECK(again.count == FAKE_SLOTS - 2 && again.last_seq == FAKE_SLOTS + 2);
    CHECK(shoot() == PHOTO_SAVED && store_previous(s, 0) == FAKE_SLOTS + 3);
    CHECK(store_clear(s) && s->count == 0);
}

static void test_photo_plan(void)
{
    start();
    fake.while_sleeping = NULL;
    feed(5, true);
    a3_run(&sys.a3);
    CHECK(sys.a3.last_id == 1);
    for (int i = 0; i < 70; i++) {
        feed(1, true);
        a3_run(&sys.a3);
    }
    CHECK(sys.a3.last_id == WALK_PHOTO_LIMIT && sys.a3.store.count == WALK_PHOTO_LIMIT);
    feed(10, false);
    feed(4, true);
    a3_run(&sys.a3);
    CHECK(sys.a3.last_id == WALK_PHOTO_LIMIT + 1);   /* 新事件重新計算額度 */

    start();                                         /* 沒有相機時仍判定走動，並記下原因 */
    fake.camera = false;
    feed(5, true);
    a3_run(&sys.a3);
    CHECK(a2_state(&sys.a2) == STATE_WALKING && status_of(1) == PHOTO_NO_CAMERA && fake.captures == 0);

    start();
    sys.settings.auto_photo = false;
    feed(5, true);
    CHECK(sys.a3.last_id == 0 && sys.walks == 1);
}

/* ---- G4 ---- */

static int request(bool post, const char *path, const char *query, const char *body)
{
    web_request_t r = {.post = post, .path = path, .query = query, .body = body};
    a4_request(&web, &r);
    CHECK(g4_active(&web.g) == 40);
    return fake.status;
}

static void run_photos(void) { a3_run(&sys.a3); }

static void test_g4_settings(void)
{
    start();
    CHECK(request(true, "/api/settings", "", "mode=either&threshold=0.7&csi_threshold=0.03&quiet=5&trigger=0") == 200);
    CHECK(sys.settings.mode == MODE_EITHER && sys.settings.rssi_threshold == 0.7 && sys.settings.quiet_windows == 5);
    CHECK(!sys.settings.trigger_enabled && sys.settings.usb_csi && sys.settings.version == 2 && sys.a2.quiet_limit == 20);
    static const char *const bad[] = {"threshold=9", "threshold=nan", "threshold=0.5x", "threshold=", "quiet=0",
                                      "quiet=2.5", "quiet=1e300", "mode=none", "csi_threshold=0", "trigger=on",
                                      "threshold=0.5&quiet=31", "threshold=00000000000000000000000000001"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(request(true, "/api/settings", "", bad[i]) == 400);
    }
    CHECK(request(true, "/api/settings", "", NULL) == 400);
    fake.settings_fail = true;
    CHECK(request(true, "/api/settings", "", "threshold=0.9") == 500);
    CHECK(sys.settings.rssi_threshold == 0.7 && sys.settings.version == 2);   /* 舊設定保留 */
    boot();                                          /* 重新開機後仍保留 */
    CHECK(sys.settings.rssi_threshold == 0.7 && sys.settings.mode == MODE_EITHER);
    fake.settings.quiet_windows = 99;
    boot();
    CHECK(sys.settings.rssi_threshold == 0.4);       /* 存檔不合法時用預設值 */
}

static void test_g4_photos(void)
{
    start();
    fake.while_sleeping = run_photos;
    CHECK(request(true, "/api/photos/take", "", "") == 200 && strstr(fake.reply, "\"seq\":1,"));
    CHECK(request(false, "/photo", "seq=1", "") == 200 && fake.reply_length == 11500 && fake.finished);
    CHECK((uint8_t)fake.reply[5000] == (uint8_t)(5000 * 7 + 1) && !strcmp(fake.type, "image/jpeg"));
    fake.sends_left = 3;
    web_request_t cut = {.path = "/photo", .query = "seq=1"};
    CHECK(!a4_request(&web, &cut) && g4_active(&web.g) == 40);   /* 連線中斷後復歸 */
    fake.sends_left = -1;
    CHECK(request(false, "/photo", "seq=9", "") == 404);
    CHECK(request(false, "/api/photos", "", "") == 200 && strstr(fake.reply, "\"count\":1,\"capacity\":6"));
    CHECK(request(true, "/api/photos/delete", "", "seq=1") == 200 && sys.a3.store.count == 0);
    CHECK(request(true, "/api/photos/delete", "", "seq=1") == 200);
    CHECK(request(true, "/api/photos/delete", "", "all=2") == 400);

    fake.while_sleeping = NULL;                      /* 拍照執行緒沒有回應 */
    int64_t before = fake.now_us;
    CHECK(request(true, "/api/photos/take", "", "") == 500 && !strcmp(fake.reply, "camera timeout"));
    CHECK(fake.now_us - before >= MANUAL_PHOTO_LIMIT_US && fake.now_us - before < MANUAL_PHOTO_LIMIT_US + 100000);
    a3_request(&sys.a3, PHOTO_WALK, 1);
    CHECK(request(true, "/api/photos/take", "", "") == 503 && !strcmp(fake.reply, "photo queue full"));
    fake.while_sleeping = run_photos;                /* 遲到的結果不會配給新請求 */
    a3_run(&sys.a3);
    uint32_t newest = store_previous(&sys.a3.store, 0);
    char expected[24];
    CHECK(request(true, "/api/photos/take", "", "") == 200);
    snprintf(expected, sizeof expected, "\"seq\":%u,", (unsigned)newest + 1);
    CHECK(strstr(fake.reply, expected) != NULL);
}

static void test_g4_queries(void)
{
    start();
    CHECK(request(false, "/", "", "") == 200 && !strcmp(fake.reply, "<html>"));
    CHECK(request(false, "/none", "", "") == 404 && request(true, "/api/status", "", "") == 404);
    CHECK(request(true, "/api/time", "", "time=1800000000") == 200 && fake.wall == 1800000000);
    CHECK(request(true, "/api/time", "", "time=-1") == 400);
    fake.busy_lock = LOCK_SENSE;
    CHECK(request(false, "/api/status", "", "") == 503 && request(false, "/api/activity", "", "") == 503);
    CHECK(request(true, "/api/settings", "", "quiet=4") == 503);
    fake.busy_lock = LOCK_STORE;
    CHECK(request(false, "/api/photos", "", "") == 503);
    fake.busy_lock = -1;

    /* 內容最長的情況仍放得下：視窗、事件與請求紀錄全滿。 */
    for (int i = 0; i < 40; i++) {
        feed(5, true);
        a3_run(&sys.a3);
        feed(9, false);
    }
    CHECK(request(false, "/api/status", "", "") == 200 && request(false, "/api/activity", "", "") == 200);
    for (int i = 0; i < JOURNAL_EVENTS; i++) {
        event_record_t *r = &sys.journal.events[i];
        r->event.time_us = r->event.duration_us = r->uptime_us = 30000000000000;
        r->event.type = EVENT_SENSING_RESTORED;
        r->event.rssi_score = 10.5;
    }
    for (int i = 0; i < JOURNAL_WINDOWS; i++) {
        sys.journal.windows[i].verdict.start_us = 30000000000000;
    }
    sys.a3.refused = 4000000000u;
    CHECK(request(false, "/api/status", "", "") == 200);
}

/* ---- G0 ---- */

static void test_g0(void)
{
    start();
    CHECK(g0_active(&sys.g) == 2 && fake.begun == 1);
    feed(6, true);
    CHECK(fake.trigger);
    fake.now_us += STEP_LIMIT_US + 1;                /* 感測執行緒停住 */
    fake.services = SERVICE_PENDING;
    system_supervise(&sys);
    CHECK(!fake.trigger && fake.restarts == 1 && !strcmp(fake.fault, "sensing"));
    CHECK(g0_active(&sys.g) == 1 && !sys.stopping);  /* 重置後重新自檢並啟動 */
    fake.now_us += STEP_LIMIT_US;
    system_supervise(&sys);
    CHECK(g0_active(&sys.g) == 1);
    sys.a3.working = true;                           /* 相機使用中，先等它釋放 */
    fake.now_us += 1;
    system_supervise(&sys);
    CHECK(g0_active(&sys.g) == 9 && fake.restarts == 1 && !strcmp(fake.fault, "start"));
    fake.now_us += RELEASE_LIMIT_US + 1;
    fake.services = SERVICE_READY;
    system_supervise(&sys);
    CHECK(fake.restarts == 2 && g0_active(&sys.g) == 2);

    fake.busy_lock = LOCK_SENSE;                     /* 感測鎖取不到也視為故障 */
    fake.self_test = false;
    system_init(&sys);
    fake.services = SERVICE_FAILED;
    sys.g.X0 = false;
    sys.g.X1 = true;
    g0_action(&sys.g, &sys);
    g0_grafcet(&sys.g, &sys);
    CHECK(g0_active(&sys.g) == 9);
    system_init(&sys);
    g0_action(&sys.g, &sys);
    g0_grafcet(&sys.g, &sys);
    CHECK(g0_active(&sys.g) == 9);                   /* 自檢失敗 */
    system_init(&sys);
    sys.g.X0 = false;
    sys.g.X2 = true;
    g0_action(&sys.g, &sys);
    g0_grafcet(&sys.g, &sys);
    CHECK(g0_active(&sys.g) == 9);
}

static void test_leds(void)
{
    CHECK(a2_led(STATE_WALKING, false, 0) == LED_RED && a2_led(STATE_IDLE, true, 0) == LED_GREEN);
    CHECK(a2_led(STATE_IDLE, false, 0) == LED_BLUE && a2_led(STATE_IDLE, false, 500000) == LED_OFF);
    CHECK(a2_led(STATE_WAITING, true, 0) == LED_WHITE && a2_led(STATE_WAITING, true, 500000) == LED_OFF);
    CHECK(a2_led(STATE_NO_SENSING, true, 0) == LED_YELLOW && a2_led(STATE_NO_SENSING, true, 200000) == LED_OFF);
}

int main(void)
{
    static const struct { const char *name; void (*run)(void); } tests[] = {
        {"G0 主控制", test_g0}, {"G1 視窗", test_g1_windows}, {"G1 重新選格式", test_g1_relock},
        {"G2 序列", test_g2_sequences}, {"A21 A22 計分", test_scores}, {"感測整合", test_sensing},
        {"斷流後恢復", test_resume}, {"觸發開關", test_trigger_switch}, {"燈號", test_leds},
        {"G3 結果", test_g3_results}, {"G3 佇列", test_g3_queue}, {"照片區", test_store}, {"自動拍照", test_photo_plan},
        {"G4 設定", test_g4_settings}, {"G4 照片", test_g4_photos}, {"G4 查詢", test_g4_queries},
    };
    for (size_t i = 0; i < sizeof tests / sizeof *tests; i++) {
        int before = s_failed;
        fake_reset();
        tests[i].run();
        printf("%s %s\n", s_failed == before ? "通過" : "失敗", tests[i].name);
    }
    printf("%d 項檢查，%d 項失敗\n", s_checks, s_failed);
    return s_failed != 0;
}
