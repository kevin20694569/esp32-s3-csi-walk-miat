/* 寫入固定大小的緩衝，放不下時設定 overflow 並停止寫入。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char *buffer;
    size_t size;
    size_t length;
    bool overflow;
} json_t;

void json_put(json_t *j, const char *format, ...) __attribute__((format(printf, 2, 3)));
void json_string(json_t *j, const char *text);
static inline const char *json_bool(bool value) { return value ? "true" : "false"; }
