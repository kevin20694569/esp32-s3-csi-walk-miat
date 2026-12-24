#include "a1.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void a1_init(a1_t *a, window_sink_t deliver, void *ctx)
{
    memset(a, 0, sizeof *a);
    a->deliver = deliver;
    a->deliver_ctx = ctx;
    g1_init(&a->g);
}

void a1_packet(a1_t *a, const packet_t *packet)
{
    a->packet = packet;
    g1_run(&a->g, a);
}

void a1_interrupt(a1_t *a)
{
    a->interrupted = true;
}

/* ---- A11 驗證封包 ---- */

/* 序號要遞增，時間差以 2^32 取模後要小於一半。不合格時仍以這筆作為下次比較的基準。 */
static bool advance_clock(a1_t *a, const packet_t *p)
{
    uint32_t step = p->timestamp - a->last_timestamp;
    bool first = !a->clock_started;
    bool valid = first || (p->id > a->last_id && step < 0x80000000u);
    if (!first && valid) {
        a->elapsed_us += step;
    }
    a->clock_started = true;
    a->last_id = p->id;
    a->last_timestamp = p->timestamp;
    return valid;
}

static void read_sample(a1_t *a, const packet_t *p, sample_t *s)
{
    int end = p->format.len < CSI_VALUES ? p->format.len : CSI_VALUES;
    *s = (sample_t){.format = p->format, .rssi = p->rssi};
    for (int i = CSI_SKIP; i < end; i++) {
        s->iq[s->count++] = p->csi[i];
        s->energy += p->csi[i] * p->csi[i];
    }
    s->valid = advance_clock(a, p) && s->energy > 0;
    s->time_us = a->elapsed_us;
}

static bool same_format(const packet_format_t *a, const packet_format_t *b)
{
    return a->channel == b->channel && a->secondary_channel == b->secondary_channel &&
           a->sig_mode == b->sig_mode && a->bandwidth == b->bandwidth && a->len == b->len;
}

/* 出現最多次的格式，同數時取先出現的。 */
static packet_format_t most_common_format(const sample_t *samples, int count)
{
    int best = 0, best_count = 0;
    for (int i = 0; i < count; i++) {
        int n = 0;
        for (int j = 0; j < count; j++) {
            n += same_format(&samples[i].format, &samples[j].format);
        }
        if (n > best_count) {
            best = i;
            best_count = n;
        }
    }
    return samples[best].format;
}

/* 樣本可直接使用時回傳 true。選定格式前先保留樣本，選定後從頭重新送出。 */
static bool settle_format(a1_t *a)
{
    if (a->locked) {
        bool other = a->sample.valid && !same_format(&a->sample.format, &a->format);
        a->other_formats = other ? a->other_formats + 1 : 0;
        if (a->other_formats < RELOCK_PACKETS) {
            return true;
        }
        a->locked = false;
        a->other_formats = 0;
    }
    if (!a->warmup) {
        a->warmup = malloc(WARMUP_PACKETS * sizeof *a->warmup);
        if (!a->warmup) {
            return false;                /* 捨棄這筆，下一筆再試 */
        }
    }
    a->warmup[a->warmup_count++] = a->sample;
    if (a->warmup_count == WARMUP_PACKETS) {
        a->format = most_common_format(a->warmup, WARMUP_PACKETS);
        a->locked = true;
        a->warmup_count = 0;
        a->replay = 0;
        a->replay_count = WARMUP_PACKETS;
    }
    return false;
}

void g1_x10(g1_t *g, void *ctx)
{
    a1_t *a = ctx;
    bool usable = true;
    if (a->replay < a->replay_count) {
        a->sample = a->warmup[a->replay++];
        if (a->replay == a->replay_count) {
            free(a->warmup);
            a->warmup = NULL;
        }
    } else if (a->packet) {
        read_sample(a, a->packet, &a->sample);
        a->packet = NULL;
        usable = settle_format(a);
    } else {
        return;
    }
    bool valid = usable && a->sample.valid && same_format(&a->sample.format, &a->format);
    g->R.packet_valid = valid && !a->interrupted;
    g->R.packet_rejected = !valid;
    g->R.stream_resumed = valid && a->interrupted;
}

/* ---- A12 彙整分格 ---- */

static void store_sample(a1_t *a)
{
    const sample_t *s = &a->sample;
    int slot = (int)(a->bin % BINS);
    bin_t *bin = &a->bins[slot];
    if (!(a->filled & 1u << slot)) {
        a->filled |= 1u << slot;
        memset(bin, 0, sizeof *bin);
    }
    bin->rssi = s->rssi;
    bin->packets++;
    for (int k = 0; k < s->count / 2; k++) {
        int i = s->iq[2 * k], q = s->iq[2 * k + 1];
        bin->amplitude[k] += sqrtf((float)(i * i + q * q) / s->energy);
    }
}

void g1_x11(g1_t *g, void *ctx)
{
    a1_t *a = ctx;
    int64_t target = (int64_t)(a->sample.time_us / BIN_US);
    if (!a->open) {
        a->open = true;
        a->first_bin = target - target % BINS;
        a->bin = target;
    }
    for (;;) {
        if (a->oldest_pending) {
            a->filled &= ~(1u << a->bin % BINS);
            a->oldest_pending = false;
        }
        if (a->bin >= target) {
            store_sample(a);
            g->R.sample_stored = true;
            return;
        }
        a->bin++;
        a->oldest_pending = true;
        if (a->bin % HOP_BINS == 0 && a->bin - BINS >= a->first_bin) {
            g->R.window_due = true;
            return;
        }
    }
}

void g1_x14(g1_t *g, void *ctx)
{
    a1_t *a = ctx;
    a->filled = 0;
    a->interrupted = false;
    g->R.bins_cleared = true;
}

/* ---- A13 輸出視窗 ---- */

void g1_x12(g1_t *g, void *ctx)
{
    a1_t *a = ctx;
    int64_t start = a->bin - BINS;
    window_t w = {.start_us = start * BIN_US, .ring = a->bins, .first = (int)(start % BINS)};
    for (int i = 0; i < BINS; i++) {
        if (a->filled & 1u << (w.first + i) % BINS) {
            w.mask |= 1u << i;
            w.filled++;
        }
    }
    a->deliver(a->deliver_ctx, &w);
    g->R.window_delivered = true;
}

void g1_x13(g1_t *g, void *ctx)
{
    (void)ctx;
    g->R.packet_done = true;
}
