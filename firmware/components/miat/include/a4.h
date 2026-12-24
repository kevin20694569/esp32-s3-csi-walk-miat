/* A4 提供監控服務，由 G4 控制。一次處理一個請求。 */
#pragma once

#include "g4.h"
#include "system.h"

#define QUERY_LIMIT_MS 2000
#define MANUAL_PHOTO_LIMIT_US 12000000
#define PHOTO_PAGE 12
#define SEND_PART 1024
#define REPLY_BYTES 13312                /* 容得下最長的狀態回覆 */

typedef struct a4 a4_t;

typedef struct {
    bool post;
    const char *path;
    const char *(*parse)(a4_t *a);       /* A41：回傳錯誤原因，沒有錯誤時為 NULL */
    const char *(*execute)(a4_t *a);     /* A42：同上 */
} route_t;

struct a4 {
    g4_t g;
    system_t *sys;
    const web_request_t *request;
    void *client;
    const route_t *route;

    /* 命令 */
    settings_t settings;
    uint32_t seq;
    bool all;
    int64_t time;

    /* 結果 */
    const char *error;
    int status;
    const char *type;
    char buffer[REPLY_BYTES];            /* 固定配置，拍照時也不會搶不到記憶體 */
    const char *data;
    size_t length;
    uint32_t photo;                      /* 不為 0 時改送這張照片 */
    bool sent;
};

void a4_init(a4_t *a, system_t *sys);
/* 回覆中斷時回傳 false，呼叫端應關閉連線。 */
bool a4_request(a4_t *a, const web_request_t *request);
