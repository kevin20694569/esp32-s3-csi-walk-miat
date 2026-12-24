/* 照片區。等大的格子依序循環使用，標頭最後才寫，所以中途斷電的照片不會存在。 */
#pragma once

#include "types.h"

#define FLASH_SECTOR 4096
#define SLOT_BYTES (4 * FLASH_SECTOR)
#define IMAGE_OFFSET 256
#define PHOTO_MAX_BYTES (SLOT_BYTES - IMAGE_OFFSET)
#define MAX_SLOTS 512

typedef struct {
    int slots;
    int next;
    int count;
    uint32_t last_seq;
    uint32_t boot_seq;            /* 這次開機後的第一張 */
    uint32_t seqs[MAX_SLOTS];     /* 每格的照片序號，0 表示沒有 */
} store_t;

void store_open(store_t *s);
/* 寫入、回讀比對，再寫標頭。成功時填入 info 的 seq 與 length。
 * 超過 deadline_us 仍未寫標頭時放棄。 */
photo_status_t store_add(store_t *s, photo_info_t *info, const uint8_t *jpeg, size_t length, int64_t deadline_us);
bool store_info(const store_t *s, uint32_t seq, photo_info_t *info);
bool store_read(const store_t *s, uint32_t seq, size_t offset, void *data, size_t length);
bool store_delete(store_t *s, uint32_t seq);
bool store_clear(store_t *s);
/* 比 before 早的最新一張，before 為 0 時取最新。沒有時回傳 0。 */
uint32_t store_previous(const store_t *s, uint32_t before);
