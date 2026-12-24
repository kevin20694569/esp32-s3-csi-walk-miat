#include "a4.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "json.h"

#define STATUS_BYTES 13312
#define ACTIVITY_BYTES 3072
#define PHOTO_BYTES 512                  /* 一張照片的說明 */
#define REQUESTS_SHOWN 5

static const char BUSY[] = "busy";
static const char JSON[] = "application/json";

/* ---- A41 解析請求 ---- */

typedef enum { FIELD_ABSENT, FIELD_VALID, FIELD_INVALID } field_t;

/* 在 a=1&b=2 形式的文字中取出一個欄位。本系統的欄位只有數字與模式名稱，不需要解碼。 */
static field_t form_text(const char *form, const char *key, char *out, size_t size)
{
    size_t key_length = strlen(key);
    while (*form) {
        size_t part = strcspn(form, "&");
        if (part > key_length && form[key_length] == '=' && !strncmp(form, key, key_length)) {
            size_t length = part - key_length - 1;
            if (length >= size) {
                return FIELD_INVALID;
            }
            memcpy(out, form + key_length + 1, length);
            out[length] = '\0';
            return FIELD_VALID;
        }
        form += part + (form[part] == '&');
    }
    return FIELD_ABSENT;
}

static field_t form_number(const char *form, const char *key, double *value)
{
    char text[24], *end;
    field_t field = form_text(form, key, text, sizeof text);
    if (field != FIELD_VALID) {
        return field;
    }
    double number = strtod(text, &end);
    if (end == text || *end || !isfinite(number)) {
        return FIELD_INVALID;
    }
    *value = number;
    return FIELD_VALID;
}

static uint32_t form_seq(const char *form, const char *key)
{
    double value;
    return form_number(form, key, &value) == FIELD_VALID && value >= 1 && value <= UINT32_MAX ? (uint32_t)value : 0;
}

static bool form_switch(const char *form, const char *key, bool *value)
{
    double number;
    field_t field = form_number(form, key, &number);
    if (field == FIELD_VALID) {
        *value = number != 0;
    }
    return field != FIELD_INVALID;
}

static const char *parse_none(a4_t *a)
{
    (void)a;
    return NULL;
}

static const char *parse_settings(a4_t *a)
{
    const char *form = a->request->body;
    if (!form) {
        return "form too long or incomplete";
    }
    if (!hal_lock(LOCK_SENSE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    settings_t s = a->sys->settings;
    hal_unlock(LOCK_SENSE);

    char mode[16];
    double quiet = s.quiet_windows;
    field_t mode_field = form_text(form, "mode", mode, sizeof mode);
    bool ok = mode_field == FIELD_ABSENT || (mode_field == FIELD_VALID && mode_parse(mode, &s.mode));
    ok &= form_number(form, "threshold", &s.rssi_threshold) != FIELD_INVALID;
    ok &= form_number(form, "csi_threshold", &s.csi_threshold) != FIELD_INVALID;
    ok &= form_number(form, "quiet", &quiet) != FIELD_INVALID;
    ok &= quiet >= QUIET_WINDOWS_MIN && quiet <= QUIET_WINDOWS_MAX && quiet == floor(quiet);
    ok &= form_switch(form, "trigger", &s.trigger_enabled);
    ok &= form_switch(form, "usb_csi", &s.usb_csi);
    ok &= form_switch(form, "auto_photo", &s.auto_photo);
    if (ok) {
        s.quiet_windows = (int)quiet;
    }
    if (!ok || !settings_valid(&s)) {
        return "setting out of range";
    }
    s.version++;
    a->settings = s;
    return NULL;
}

static const char *parse_time(a4_t *a)
{
    double now;
    const char *form = a->request->body;
    if (!form || form_number(form, "time", &now) != FIELD_VALID || now < 0 || now >= 1e11) {
        return "need time";
    }
    a->time = (int64_t)now;
    return NULL;
}

static const char *parse_delete(a4_t *a)
{
    double all = 0;
    const char *form = a->request->body;
    if (!form) {
        return "form too long or incomplete";
    }
    a->seq = form_seq(form, "seq");
    a->all = !a->seq && form_number(form, "all", &all) == FIELD_VALID && all == 1;
    return a->seq || a->all ? NULL : "need seq or all=1";
}

static const char *parse_before(a4_t *a)
{
    a->seq = form_seq(a->request->query, "before");
    return NULL;
}

static const char *parse_photo(a4_t *a)
{
    a->seq = form_seq(a->request->query, "seq");
    return a->seq ? NULL : "no such photo";
}

/* ---- A42 讀寫資料 ---- */

static bool open_json(a4_t *a, json_t *j, size_t size)
{
    a->buffer = malloc(size);
    *j = (json_t){.buffer = a->buffer, .size = size};
    return a->buffer != NULL;
}

static const char *close_json(a4_t *a, const json_t *j)
{
    if (j->overflow) {
        return "reply too large";
    }
    a->data = j->buffer;
    a->length = j->length;
    return NULL;
}

static const char *empty_reply(a4_t *a)
{
    a->data = "{}";
    a->length = 2;
    return NULL;
}

static const char *get_page(a4_t *a)
{
    a->type = "text/html; charset=utf-8";
    a->data = hal_page(&a->length);
    return NULL;
}

static void put_verdict(json_t *j, const verdict_t *v)
{
    if (v->symbol == SYMBOL_G) {
        json_put(j, "\"score\":null,\"csi\":null,\"walking\":null");
    } else {
        json_put(j, "\"score\":%.4f,\"csi\":%.6f,\"walking\":%s", v->rssi_score, v->csi_score,
                 json_bool(v->symbol == SYMBOL_H));
    }
}

static void put_sensing(json_t *j, const system_t *s)
{
    const settings_t *c = &s->settings;
    const packet_format_t *f = &s->a1.format;
    const journal_t *log = &s->journal;
    json_put(j, "\"state\":\"%s\",\"trigger\":{\"active\":%s,\"gpio\":%d},", state_name(a2_state(&s->a2)),
             json_bool(s->trigger), hal_trigger_pin());
    json_put(j, "\"settings\":{\"mode\":\"%s\",\"threshold_db\":%.6g,\"csi_threshold\":%.6g,\"quiet_windows\":%d,"
             "\"trigger_enabled\":%s,\"usb_csi\":%s,\"auto_photo\":%s,\"version\":%" PRIu32 "},",
             mode_name(c->mode), c->rssi_threshold, c->csi_threshold, c->quiet_windows,
             json_bool(c->trigger_enabled), json_bool(c->usb_csi), json_bool(c->auto_photo), c->version);
    json_put(j, "\"sensing\":{\"packets_per_s\":%d,\"last_rssi\":%d,\"dropped\":%" PRIu32 ",\"device_s\":%.3f,"
             "\"format_locked\":%s,\"format\":[%d,%d,%d,%d,%d]},",
             s->packets_per_s, s->last_rssi, hal_dropped_packets(), s->last_device_us / 1e6,
             json_bool(s->a1.locked), f->channel, f->secondary_channel, f->sig_mode, f->bandwidth, f->len);
    json_put(j, "\"live\":");
    if (log->has_live && log->live.symbol != SYMBOL_G) {
        json_put(j, "{");
        put_verdict(j, &log->live);
        json_put(j, "},");
    } else {
        json_put(j, "null,");
    }
    json_put(j, "\"windows\":[");
    int first = log->window_count > JOURNAL_WINDOWS ? log->window_count - JOURNAL_WINDOWS : 0;
    for (int i = first; i < log->window_count; i++) {
        const window_record_t *w = &log->windows[i % JOURNAL_WINDOWS];
        json_put(j, "%s{\"t\":%.1f,\"bins\":%d,", i > first ? "," : "", w->verdict.start_us / 1e6, w->verdict.filled);
        put_verdict(j, &w->verdict);
        if (w->verdict.symbol == SYMBOL_G) {
            json_put(j, ",\"steady\":null}");
        } else {
            json_put(j, ",\"steady\":%.6f,\"hit\":%s}", w->verdict.csi_steady, json_bool(w->hit));
        }
    }
    json_put(j, "],\"events\":[");
    uint32_t oldest = log->event_count > JOURNAL_EVENTS ? log->event_count - JOURNAL_EVENTS : 0;
    for (uint32_t i = log->event_count; i > oldest; i--) {
        const event_record_t *r = &log->events[(i - 1) % JOURNAL_EVENTS];
        const event_t *e = &r->event;
        json_put(j, "%s{\"seq\":%" PRIu32 ",\"type\":\"%s\",\"uptime_s\":%.1f,\"time\":%" PRId64 ",\"device_s\":%.1f,"
                 "\"score\":%.4f,\"csi\":%.6f,\"duration_s\":%.1f}", i < log->event_count ? "," : "", r->seq,
                 event_name(e->type), r->uptime_us / 1e6, r->time, e->time_us / 1e6, e->rssi_score, e->csi_score,
                 e->duration_us / 1e6);
    }
    json_put(j, "]}");
}

/* 最近幾筆拍照請求，新的在前。 */
static void put_requests(json_t *j, a3_t *a3)
{
    photo_request_t recent[REQUESTS_SHOWN] = {0};
    hal_lock(LOCK_REQUEST, HAL_FOREVER);
    uint32_t refused = a3->refused;
    for (int i = 0; i < PHOTO_LOG; i++) {
        uint32_t age = a3->last_id - a3->log[i].id;
        if (a3->log[i].id && age < REQUESTS_SHOWN) {
            recent[age] = a3->log[i];
        }
    }
    hal_unlock(LOCK_REQUEST);
    json_put(j, "\"requests\":{\"refused\":%" PRIu32 ",\"recent\":[", refused);
    const char *comma = "";
    for (int i = 0; i < REQUESTS_SHOWN; i++) {
        const photo_request_t *r = &recent[i];
        if (r->id) {
            json_put(j, "%s{\"id\":%" PRIu32 ",\"reason\":\"%s\",\"walk\":%" PRIu32 ",\"status\":\"%s\",\"photo\":%"
                     PRIu32 "}", comma, r->id, r->reason == PHOTO_WALK ? "walk" : "manual", r->walk,
                     photo_status_name(r->status), r->seq);
            comma = ",";
        }
    }
    json_put(j, "]},");
}

static const char *get_status(a4_t *a)
{
    json_t j;
    network_t net;
    uint32_t heap, lowest;
    store_t *store = &a->sys->a3.store;
    if (!hal_lock(LOCK_STORE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    int count = store->count, slots = store->slots;
    uint32_t latest = store_previous(store, 0);
    hal_unlock(LOCK_STORE);
    if (!open_json(a, &j, STATUS_BYTES)) {
        return "out of memory";
    }
    hal_network(&net);
    hal_heap(&heap, &lowest);
    json_put(&j, "{\"wifi\":{\"connected\":%s,\"ip\":\"%s\",\"ssid\":", json_bool(net.connected), net.ip);
    json_string(&j, net.ssid);
    json_put(&j, ",\"ap_rssi\":%d,\"channel\":%d},\"hostname\":\"%s\",\"uptime_s\":%" PRId64 ",\"time\":%" PRId64 ",",
             net.rssi, net.channel, hal_hostname(), hal_now_us() / 1000000, hal_wall_time());
    json_put(&j, "\"heap\":{\"free\":%" PRIu32 ",\"low\":%" PRIu32 "},\"fault\":\"%s\",", heap, lowest, hal_last_fault());
    json_put(&j, "\"photos\":{\"camera\":%s,\"count\":%d,\"capacity\":%d,\"latest\":%" PRIu32 "},",
             json_bool(hal_camera_ready()), count, slots, latest);
    put_requests(&j, &a->sys->a3);
    if (!hal_lock(LOCK_SENSE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    put_sensing(&j, a->sys);
    hal_unlock(LOCK_SENSE);
    return close_json(a, &j);
}

static const char *get_activity(a4_t *a)
{
    json_t j;
    if (!open_json(a, &j, ACTIVITY_BYTES)) {
        return "out of memory";
    }
    int64_t uptime = hal_now_us() / 1000000;
    int64_t last = uptime / ACTIVITY_BIN_S;
    int64_t first = last < ACTIVITY_BINS ? 0 : last - ACTIVITY_BINS + 1;
    json_put(&j, "{\"uptime_s\":%" PRId64 ",\"time\":%" PRId64 ",\"bin_s\":%d,\"first\":%" PRId64, uptime,
             hal_wall_time(), ACTIVITY_BIN_S, first);
    if (!hal_lock(LOCK_SENSE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    static const char *const names[] = {"walking_s", "sensed_s", "starts"};
    for (int k = 0; k < 3; k++) {
        json_put(&j, ",\"%s\":[", names[k]);
        for (int64_t bin = first; bin <= last; bin++) {
            activity_t t = journal_activity(&a->sys->journal, bin);
            int value = k == 0 ? t.walking / 2 : k == 1 ? t.sensed / 2 : t.starts;
            json_put(&j, bin > first ? ",%d" : "%d", value);
        }
        json_put(&j, "]");
    }
    hal_unlock(LOCK_SENSE);
    json_put(&j, "}");
    return close_json(a, &j);
}

static const char *post_settings(a4_t *a)
{
    if (!hal_settings_save(&a->settings)) {
        return "cannot save settings";
    }
    /* 已存入，必須套用，因此不設等候上限。 */
    hal_lock(LOCK_SENSE, HAL_FOREVER);
    system_apply(a->sys, &a->settings);
    hal_unlock(LOCK_SENSE);
    return get_status(a);
}

static const char *post_time(a4_t *a)
{
    hal_set_wall_time(a->time);
    return empty_reply(a);
}

/* 校時前拍的照片，校時後以開機時間推算，僅限這次開機後的照片。 */
static int64_t photo_time(const store_t *store, const photo_info_t *p)
{
    int64_t now = hal_wall_time();
    if (p->time || !now || p->seq < store->boot_seq) {
        return p->time;
    }
    return now - (hal_now_us() / 1000 - p->uptime_ms) / 1000;
}

static void put_photo(json_t *j, const store_t *store, const photo_info_t *p)
{
    json_put(j, "{\"seq\":%" PRIu32 ",\"time\":%" PRId64 ",\"uptime_s\":%.1f,\"reason\":\"%s\",\"state\":\"%s\","
             "\"bytes\":%" PRIu32 ",\"width\":%u,\"height\":%u,\"rssi\":%d,\"packets_per_s\":%u,", p->seq,
             photo_time(store, p), p->uptime_ms / 1e3, p->reason == PHOTO_WALK ? "walk" : "manual",
             state_name((state_t)p->state), p->length, p->width, p->height, p->rssi, p->packets_per_s);
    json_put(j, "\"mode\":\"%s\",\"threshold_db\":%.6g,\"csi_threshold\":%.6g,", mode_name((rule_mode_t)p->mode),
             p->rssi_threshold, p->csi_threshold);
    verdict_t v = {.symbol = !p->has_window ? SYMBOL_G : p->walking ? SYMBOL_H : SYMBOL_Q,
                   .rssi_score = p->rssi_score, .csi_score = p->csi_score};
    put_verdict(j, &v);
    json_put(j, "}");
}

static const char *get_photos(a4_t *a)
{
    json_t j;
    const store_t *store = &a->sys->a3.store;
    if (!open_json(a, &j, PHOTO_PAGE * PHOTO_BYTES)) {
        return "out of memory";
    }
    if (!hal_lock(LOCK_STORE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    json_put(&j, "{\"count\":%d,\"capacity\":%d,\"photos\":[", store->count, store->slots);
    uint32_t seq = store_previous(store, a->seq);
    for (int listed = 0; seq && listed < PHOTO_PAGE; seq = store_previous(store, seq)) {
        photo_info_t info;
        if (store_info(store, seq, &info)) {
            json_put(&j, "%s", listed++ ? "," : "");
            put_photo(&j, store, &info);
        }
    }
    hal_unlock(LOCK_STORE);
    json_put(&j, "],\"more\":%s}", json_bool(seq != 0));
    return close_json(a, &j);
}

/* 送出手動請求，等到同一編號有結果為止。 */
static const char *post_photo(a4_t *a)
{
    a3_t *a3 = &a->sys->a3;
    int64_t start = hal_now_us();
    uint32_t id = a3_request(a3, PHOTO_MANUAL, 0);
    photo_request_t r;
    for (;;) {
        if (!a3_result(a3, id, &r)) {
            return "photo result lost";
        }
        if (r.status != PHOTO_QUEUED) {
            break;
        }
        if (hal_now_us() - start >= MANUAL_PHOTO_LIMIT_US) {
            return "camera timeout";
        }
        hal_sleep_ms(50);
    }
    if (r.status != PHOTO_SAVED) {
        a->status = r.status == PHOTO_BUSY || r.status == PHOTO_STOPPING ? 503 : 500;
        return photo_status_name(r.status);
    }
    json_t j;
    photo_info_t info;
    if (!open_json(a, &j, PHOTO_BYTES)) {
        return "out of memory";
    }
    if (!hal_lock(LOCK_STORE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    bool found = store_info(&a3->store, r.seq, &info);
    if (found) {
        put_photo(&j, &a3->store, &info);
    }
    hal_unlock(LOCK_STORE);
    return found ? close_json(a, &j) : "cannot save photo";
}

static const char *post_delete(a4_t *a)
{
    store_t *store = &a->sys->a3.store;
    if (!hal_lock(LOCK_STORE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    photo_info_t info;
    bool ok;
    if (a->all) {
        ok = store_clear(store);
    } else {                                     /* 已經不在的照片視為刪除成功 */
        ok = !store_info(store, a->seq, &info) || store_delete(store, a->seq);
    }
    hal_unlock(LOCK_STORE);
    return ok ? empty_reply(a) : "cannot delete photo";
}

static const char *get_photo(a4_t *a)
{
    photo_info_t info;
    if (!hal_lock(LOCK_STORE, QUERY_LIMIT_MS)) {
        return BUSY;
    }
    bool found = store_info(&a->sys->a3.store, a->seq, &info);
    hal_unlock(LOCK_STORE);
    if (!found) {
        a->status = 404;
        return "no such photo";
    }
    a->type = "image/jpeg";
    a->photo = a->seq;
    a->length = info.length;
    return NULL;
}

static const route_t ROUTES[] = {
    {false, "/", parse_none, get_page},
    {false, "/api/status", parse_none, get_status},
    {false, "/api/activity", parse_none, get_activity},
    {true, "/api/settings", parse_settings, post_settings},
    {false, "/api/photos", parse_before, get_photos},
    {true, "/api/photos/take", parse_none, post_photo},
    {true, "/api/photos/delete", parse_delete, post_delete},
    {true, "/api/time", parse_time, post_time},
    {false, "/photo", parse_photo, get_photo},
};

/* ---- G4 ---- */

void a4_init(a4_t *a, system_t *sys)
{
    memset(a, 0, sizeof *a);
    a->sys = sys;
    g4_init(&a->g);
}

bool a4_request(a4_t *a, const web_request_t *request)
{
    a->request = request;
    g4_run(&a->g, a);
    return a->sent;
}

void g4_x40(g4_t *g, void *ctx)
{
    a4_t *a = ctx;
    const web_request_t *r = a->request;
    if (!r) {
        return;
    }
    a->client = r->client;
    a->route = NULL;
    a->type = JSON;
    a->status = 404;
    a->error = "not found";
    a->photo = 0;
    a->sent = false;
    for (size_t i = 0; i < sizeof ROUTES / sizeof *ROUTES && !a->route; i++) {
        if (r->post == ROUTES[i].post && !strcmp(r->path, ROUTES[i].path)) {
            a->route = &ROUTES[i];
        }
    }
    if (a->route) {
        a->error = a->route->parse(a);
        a->status = a->error == BUSY ? 503 : 400;
    }
    a->request = NULL;
    g->R.request_valid = !a->error;
    g->R.request_invalid = a->error;
}

void g4_x41(g4_t *g, void *ctx)
{
    a4_t *a = ctx;
    a->status = 500;
    a->error = a->route->execute(a);
    if (a->error == BUSY) {
        a->status = 503;
    }
    g->R.result_ready = !a->error;
    g->R.command_failed = a->error;
}

/* ---- A43 回覆網頁 ---- */

static bool send_photo(a4_t *a)
{
    uint8_t part[SEND_PART];
    for (size_t done = 0; done < a->length; done += sizeof part) {
        size_t n = a->length - done < sizeof part ? a->length - done : sizeof part;
        /* 每段各自取得鎖，送出期間不影響拍照。照片已被覆寫時中斷連線，避免混到別張。 */
        if (!hal_lock(LOCK_STORE, QUERY_LIMIT_MS)) {
            return false;
        }
        bool read = store_read(&a->sys->a3.store, a->photo, done, part, n);
        hal_unlock(LOCK_STORE);
        if (!read || !hal_send(a->client, part, n)) {
            return false;
        }
    }
    return true;
}

void g4_x42(g4_t *g, void *ctx)
{
    a4_t *a = ctx;
    a->sent = hal_reply(a->client, 200, a->type, a->photo != 0) &&
              (a->photo ? send_photo(a) : hal_send(a->client, a->data, a->length)) && hal_send(a->client, NULL, 0);
    free(a->buffer);
    a->buffer = NULL;
    g->R.reply_finished = true;
}

void g4_x43(g4_t *g, void *ctx)
{
    a4_t *a = ctx;
    a->sent = hal_reply(a->client, a->status, "text/plain", false) &&
              hal_send(a->client, a->error, strlen(a->error)) && hal_send(a->client, NULL, 0);
    free(a->buffer);
    a->buffer = NULL;
    g->R.error_sent = true;
}
