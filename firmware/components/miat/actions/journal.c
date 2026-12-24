#include "journal.h"

#include <string.h>

static activity_t *activity_at(journal_t *j, int64_t uptime_us)
{
    int64_t bin = uptime_us / 1000000 / ACTIVITY_BIN_S;
    if (bin - j->newest_bin >= ACTIVITY_BINS) {
        memset(j->activity, 0, sizeof j->activity);
        j->newest_bin = bin;
    }
    while (j->newest_bin < bin) {
        j->newest_bin++;
        j->activity[j->newest_bin % ACTIVITY_BINS] = (activity_t){0};
    }
    return &j->activity[bin % ACTIVITY_BINS];
}

static void add_one(uint16_t *count)
{
    if (*count < UINT16_MAX) {
        ++*count;
    }
}

void journal_window(journal_t *j, const verdict_t *v, state_t state, int64_t uptime_us)
{
    j->live = *v;
    j->has_live = true;
    j->hit |= v->symbol == SYMBOL_H;
    if (window_aligned(v->start_us)) {
        j->windows[j->window_count++ % JOURNAL_WINDOWS] = (window_record_t){*v, j->hit};
        j->hit = false;
    }
    activity_t *a = activity_at(j, uptime_us);
    if (state == STATE_WALKING) {
        add_one(&a->walking);
    }
    if (state == STATE_WALKING || state == STATE_IDLE) {
        add_one(&a->sensed);
    }
}

void journal_event(journal_t *j, const event_t *event, int64_t uptime_us, int64_t time)
{
    event_record_t *r = &j->events[j->event_count++ % JOURNAL_EVENTS];
    *r = (event_record_t){.seq = j->event_count, .event = *event, .uptime_us = uptime_us, .time = time};
    if (event->type == EVENT_STARTED) {
        add_one(&activity_at(j, uptime_us)->starts);
    }
}

activity_t journal_activity(const journal_t *j, int64_t bin)
{
    bool known = bin >= 0 && bin <= j->newest_bin && j->newest_bin - bin < ACTIVITY_BINS;
    return known ? j->activity[bin % ACTIVITY_BINS] : (activity_t){0};
}
