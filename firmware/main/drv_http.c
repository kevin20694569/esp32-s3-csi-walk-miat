/* HTTP 伺服器。所有請求都交給 G4，這裡只轉換格式。 */
#include <string.h>

#include "a4.h"
#include "drivers.h"
#include "esp_http_server.h"
#include "hal.h"

#define FORM_BYTES 256

extern const char index_start[] asm("_binary_index_html_start");
extern const char index_end[] asm("_binary_index_html_end");

static a4_t s_service;

static const char *read_body(httpd_req_t *req, char form[FORM_BYTES])
{
    size_t received = 0;
    if (req->content_len >= FORM_BYTES) {
        return NULL;
    }
    while (received < req->content_len) {
        int n = httpd_req_recv(req, form + received, req->content_len - received);
        if (n <= 0) {
            return NULL;
        }
        received += (size_t)n;
    }
    form[received] = '\0';
    return form;
}

/* 伺服器只有一個執行緒，因此同一時間只有一個請求。 */
static esp_err_t on_request(httpd_req_t *req)
{
    char path[32] = "", query[48] = "", form[FORM_BYTES];
    size_t length = strcspn(req->uri, "?");
    if (length < sizeof path) {
        memcpy(path, req->uri, length);
        path[length] = '\0';
    }
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK) {
        query[0] = '\0';
    }
    web_request_t request = {.post = req->method == HTTP_POST, .path = path, .query = query, .client = req};
    request.body = request.post ? read_body(req, form) : "";
    return a4_request(&s_service, &request) ? ESP_OK : ESP_FAIL;
}

bool hal_reply(void *client, int status, const char *type, bool cache)
{
    const char *line = status == 200 ? "200 OK" : status == 400 ? "400 Bad Request" : status == 404 ? "404 Not Found"
                     : status == 503 ? "503 Service Unavailable" : "500 Internal Server Error";
    return httpd_resp_set_status(client, line) == ESP_OK && httpd_resp_set_type(client, type) == ESP_OK &&
           httpd_resp_set_hdr(client, "Cache-Control", cache ? "private, max-age=86400" : "no-store") == ESP_OK;
}

bool hal_send(void *client, const void *data, size_t length)
{
    return httpd_resp_send_chunk(client, data, (ssize_t)length) == ESP_OK;
}

const char *hal_page(size_t *length)
{
    *length = (size_t)(index_end - index_start) - 1;      /* 不含結尾的 NUL */
    return index_start;
}

esp_err_t http_start(void)
{
    static const httpd_uri_t routes[] = {
        {.uri = "/*", .method = HTTP_GET, .handler = on_request},
        {.uri = "/*", .method = HTTP_POST, .handler = on_request},
    };
    a4_init(&s_service, &g_system);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;
    config.lru_purge_enable = true;                       /* 相簿會同時開多條連線 */
    config.uri_match_fn = httpd_uri_match_wildcard;
    httpd_handle_t server;
    esp_err_t err = httpd_start(&server, &config);
    for (size_t i = 0; err == ESP_OK && i < sizeof routes / sizeof *routes; i++) {
        err = httpd_register_uri_handler(server, &routes[i]);
    }
    return err;
}
