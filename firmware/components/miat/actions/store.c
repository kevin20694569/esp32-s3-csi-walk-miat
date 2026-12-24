#include "store.h"

#include <string.h>

#include "hal.h"

#define MAGIC 0x31544850u              /* photo_info_t 改變時要換 */
#define DELETED_OFFSET (IMAGE_OFFSET - 4)
#define KEPT 0xFFFFFFFFu

typedef struct {
    uint32_t magic;
    uint32_t check;
    photo_info_t info;
} header_t;

_Static_assert(sizeof(header_t) <= DELETED_OFFSET, "標頭與刪除標記重疊");

static uint32_t checksum(const photo_info_t *info)
{
    const uint8_t *bytes = (const uint8_t *)info;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof *info; i++) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

static uint32_t address(int slot)
{
    return (uint32_t)slot * SLOT_BYTES;
}

static bool read_header(int slot, header_t *h)
{
    return hal_flash_read(address(slot), h, sizeof *h) && h->magic == MAGIC && h->check == checksum(&h->info) &&
           h->info.seq && h->info.length && h->info.length <= PHOTO_MAX_BYTES;
}

static int slot_of(const store_t *s, uint32_t seq)
{
    for (int i = 0; seq && i < s->slots; i++) {
        if (s->seqs[i] == seq) {
            return i;
        }
    }
    return -1;
}

void store_open(store_t *s)
{
    memset(s, 0, sizeof *s);
    s->slots = (int)(hal_flash_size() / SLOT_BYTES);
    if (s->slots > MAX_SLOTS) {
        s->slots = MAX_SLOTS;
    }
    for (int i = 0; i < s->slots; i++) {
        header_t h;
        uint32_t mark;
        if (!read_header(i, &h)) {
            continue;
        }
        if (h.info.seq > s->last_seq) {     /* 已刪除的照片仍指出下一格的位置 */
            s->last_seq = h.info.seq;
            s->next = (i + 1) % s->slots;
        }
        if (hal_flash_read(address(i) + DELETED_OFFSET, &mark, sizeof mark) && mark == KEPT) {
            s->seqs[i] = h.info.seq;
            s->count++;
        }
    }
    s->boot_seq = s->last_seq + 1;
}

static bool matches(uint32_t at, const uint8_t *data, size_t length)
{
    uint8_t part[256];
    for (size_t done = 0; done < length; done += sizeof part) {
        size_t n = length - done < sizeof part ? length - done : sizeof part;
        if (!hal_flash_read(at + (uint32_t)done, part, n) || memcmp(part, data + done, n)) {
            return false;
        }
    }
    return true;
}

photo_status_t store_add(store_t *s, photo_info_t *info, const uint8_t *jpeg, size_t length, int64_t deadline_us)
{
    if (!length || length > PHOTO_MAX_BYTES) {      /* 擦除前先拒絕 */
        return PHOTO_BAD_LENGTH;
    }
    if (!s->slots) {
        return PHOTO_SAVE_ERROR;
    }
    int slot = s->next;
    uint32_t base = address(slot);
    header_t h;
    memset(&h, 0, sizeof h);                        /* 補齊位元組也計入檢查碼 */
    memcpy(&h.info, info, sizeof *info);
    h.magic = MAGIC;
    h.info.seq = s->last_seq + 1;
    h.info.length = (uint32_t)length;
    h.check = checksum(&h.info);
    if (s->seqs[slot]) {
        s->seqs[slot] = 0;
        s->count--;
    }
    if (!hal_flash_erase(base, SLOT_BYTES) || !hal_flash_write(base + IMAGE_OFFSET, jpeg, length) ||
        !matches(base + IMAGE_OFFSET, jpeg, length)) {
        return PHOTO_SAVE_ERROR;
    }
    if (hal_now_us() > deadline_us) {
        return PHOTO_SAVE_TIMEOUT;
    }
    if (!hal_flash_write(base, &h, sizeof h) || !read_header(slot, &h)) {
        return PHOTO_SAVE_ERROR;
    }
    info->seq = s->last_seq = s->seqs[slot] = h.info.seq;
    info->length = h.info.length;
    s->next = (slot + 1) % s->slots;
    s->count++;
    return PHOTO_SAVED;
}

bool store_info(const store_t *s, uint32_t seq, photo_info_t *info)
{
    header_t h;
    int slot = slot_of(s, seq);
    if (slot < 0 || !read_header(slot, &h)) {
        return false;
    }
    *info = h.info;
    return true;
}

bool store_read(const store_t *s, uint32_t seq, size_t offset, void *data, size_t length)
{
    int slot = slot_of(s, seq);
    return slot >= 0 && offset <= PHOTO_MAX_BYTES && length <= PHOTO_MAX_BYTES - offset &&
           hal_flash_read(address(slot) + IMAGE_OFFSET + (uint32_t)offset, data, length);
}

bool store_delete(store_t *s, uint32_t seq)
{
    static const uint32_t deleted = 0;
    int slot = slot_of(s, seq);
    if (slot < 0 || !hal_flash_write(address(slot) + DELETED_OFFSET, &deleted, sizeof deleted)) {
        return false;
    }
    s->seqs[slot] = 0;
    s->count--;
    return true;
}

bool store_clear(store_t *s)
{
    bool all = true;
    for (int i = 0; i < s->slots; i++) {
        if (s->seqs[i]) {
            all &= store_delete(s, s->seqs[i]);
        }
    }
    return all;
}

uint32_t store_previous(const store_t *s, uint32_t before)
{
    uint32_t best = 0;
    for (int i = 0; i < s->slots; i++) {
        if (s->seqs[i] > best && (!before || s->seqs[i] < before)) {
            best = s->seqs[i];
        }
    }
    return best;
}
