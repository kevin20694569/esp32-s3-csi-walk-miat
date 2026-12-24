#include "a3.h"

#include <stdlib.h>
#include <string.h>

#include "hal.h"

void a3_init(a3_t *a, snapshot_t snapshot, void *ctx)
{
    memset(a, 0, sizeof *a);
    a->snapshot = snapshot;
    a->snapshot_ctx = ctx;
    g3_init(&a->g);
}

void a3_run(a3_t *a)
{
    g3_run(&a->g, a);
}

/* ---- A31 排定拍攝 ---- */

static photo_request_t *logged(a3_t *a, uint32_t id)
{
    for (int i = 0; i < PHOTO_LOG; i++) {
        if (id && a->log[i].id == id) {
            return &a->log[i];
        }
    }
    return NULL;
}

/* 下一個可覆寫的紀錄，略過還沒有結果的請求。 */
static photo_request_t *next_log(a3_t *a)
{
    photo_request_t *r;
    do {
        r = &a->log[a->log_next];
        a->log_next = (a->log_next + 1) % PHOTO_LOG;
    } while (r->id && r->status == PHOTO_QUEUED);
    return r;
}

uint32_t a3_request(a3_t *a, photo_reason_t reason, uint32_t walk)
{
    /* 沒有相機時，只有手動請求會重試啟動相機。 */
    bool no_camera = reason == PHOTO_WALK && !hal_camera_ready();
    int64_t now = hal_now_us();
    hal_lock(LOCK_REQUEST, HAL_FOREVER);
    photo_request_t *r = next_log(a);
    *r = (photo_request_t){.id = ++a->last_id, .reason = reason, .walk = walk, .asked_us = now};
    r->status = a->stopping ? PHOTO_STOPPING : no_camera ? PHOTO_NO_CAMERA
              : a->queued == PHOTO_QUEUE ? PHOTO_BUSY : PHOTO_QUEUED;
    bool accepted = r->status == PHOTO_QUEUED;
    if (accepted) {
        a->queue[a->queued++] = r->id;
    } else {
        r->done_us = now;
        a->refused++;
    }
    uint32_t id = r->id;
    hal_unlock(LOCK_REQUEST);
    if (accepted) {
        hal_photo_wake();
    }
    return id;
}

void a3_plan(a3_t *a, bool walking, uint32_t walk, bool enabled, int64_t now_us)
{
    if (!walking) {
        return;
    }
    if (walk != a->plan_walk) {
        a->plan_walk = walk;
        a->plan_taken = 0;
    }
    if (!enabled || a->plan_taken >= WALK_PHOTO_LIMIT ||
        (a->plan_taken && now_us - a->plan_last_us < WALK_PHOTO_INTERVAL_US)) {
        return;
    }
    a->plan_taken++;
    a->plan_last_us = now_us;
    a3_request(a, PHOTO_WALK, walk);
}

bool a3_result(a3_t *a, uint32_t id, photo_request_t *result)
{
    hal_lock(LOCK_REQUEST, HAL_FOREVER);
    const photo_request_t *r = logged(a, id);
    if (r) {
        *result = *r;
    }
    hal_unlock(LOCK_REQUEST);
    return r != NULL;
}

bool a3_stop(a3_t *a)
{
    hal_lock(LOCK_REQUEST, HAL_FOREVER);
    a->stopping = true;
    bool idle = !a->working;
    hal_unlock(LOCK_REQUEST);
    return idle;
}

static bool take_request(a3_t *a)
{
    hal_lock(LOCK_REQUEST, HAL_FOREVER);
    a->working = a->queued > 0 && !a->stopping;
    if (a->working) {
        a->current = *logged(a, a->queue[0]);
        a->queued--;
        memmove(a->queue, a->queue + 1, (size_t)a->queued * sizeof *a->queue);
    }
    hal_unlock(LOCK_REQUEST);
    return a->working;
}

/* 依編號記下結果並歸還緩衝。 */
static void finish(a3_t *a, photo_status_t status, uint32_t seq)
{
    free(a->jpeg);
    a->jpeg = NULL;
    hal_lock(LOCK_REQUEST, HAL_FOREVER);
    photo_request_t *r = logged(a, a->current.id);
    r->status = status;
    r->seq = seq;
    r->done_us = hal_now_us();
    a->working = false;
    hal_unlock(LOCK_REQUEST);
}

void g3_x30(g3_t *g, void *ctx)
{
    a3_t *a = ctx;
    if (!take_request(a)) {
        return;
    }
    bool ready = hal_camera_ready() || (a->current.reason == PHOTO_MANUAL && hal_camera_start());
    a->failure = PHOTO_NO_CAMERA;
    g->R.request_accepted = ready;
    g->R.request_refused = !ready;
}

/* ---- A32 取像壓縮 ---- */

static photo_status_t capture(a3_t *a)
{
    a->jpeg = malloc(PHOTO_MAX_BYTES);
    if (!a->jpeg) {
        return PHOTO_NO_MEMORY;
    }
    memset(&a->info, 0, sizeof a->info);
    a->info.reason = (uint8_t)a->current.reason;
    a->snapshot(a->snapshot_ctx, &a->info);
    int64_t start = hal_now_us();
    photo_status_t status = hal_capture(a->jpeg, PHOTO_MAX_BYTES, &a->length, &a->info.width, &a->info.height);
    if (status != PHOTO_SAVED) {
        return status;
    }
    if (hal_now_us() - start > CAPTURE_LIMIT_US) {
        return PHOTO_CAMERA_TIMEOUT;
    }
    return a->length && a->length <= PHOTO_MAX_BYTES ? PHOTO_SAVED : PHOTO_BAD_LENGTH;
}

void g3_x31(g3_t *g, void *ctx)
{
    a3_t *a = ctx;
    a->failure = capture(a);
    g->R.image_ready = a->failure == PHOTO_SAVED;
    g->R.capture_failed = !g->R.image_ready;
}

/* ---- A33 提交照片 ---- */

void g3_x32(g3_t *g, void *ctx)
{
    a3_t *a = ctx;
    int64_t deadline = hal_now_us() + SAVE_LIMIT_US;
    hal_lock(LOCK_STORE, HAL_FOREVER);
    a->failure = store_add(&a->store, &a->info, a->jpeg, a->length, deadline);
    hal_unlock(LOCK_STORE);
    g->R.photo_verified = a->failure == PHOTO_SAVED;
    g->R.save_failed = !g->R.photo_verified;
}

void g3_x33(g3_t *g, void *ctx)
{
    a3_t *a = ctx;
    finish(a, PHOTO_SAVED, a->info.seq);
    g->R.result_reported = true;
}

void g3_x34(g3_t *g, void *ctx)
{
    a3_t *a = ctx;
    finish(a, a->failure, 0);
    g->R.failure_reported = true;
}

const char *photo_status_name(photo_status_t status)
{
    static const char *const names[] = {
        [PHOTO_QUEUED] = "queued", [PHOTO_SAVED] = "saved", [PHOTO_BUSY] = "photo queue full",
        [PHOTO_NO_CAMERA] = "no camera", [PHOTO_CAMERA_ERROR] = "camera error",
        [PHOTO_CAMERA_TIMEOUT] = "camera timeout", [PHOTO_BAD_LENGTH] = "bad photo size",
        [PHOTO_NO_MEMORY] = "out of memory", [PHOTO_SAVE_ERROR] = "cannot save photo",
        [PHOTO_SAVE_TIMEOUT] = "save timeout", [PHOTO_STOPPING] = "restarting",
    };
    return (size_t)status < sizeof names / sizeof *names ? names[status] : "unknown";
}
