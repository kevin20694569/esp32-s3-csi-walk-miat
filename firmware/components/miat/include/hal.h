/* 硬體抽象層。韌體由 main/ 實作，電腦端模擬由 sim/ 實作。 */
#pragma once

#include "types.h"

/* 時鐘 */
int64_t hal_now_us(void);
int64_t hal_wall_time(void);             /* Unix 時間，未校時為 0 */
bool hal_set_wall_time(int64_t time);    /* 已校時則不動作 */
void hal_sleep_ms(int ms);

/* 互斥。感測可能同時持有 SENSE 與 REQUEST，順序固定為 SENSE 在前。 */
typedef enum { LOCK_SENSE, LOCK_REQUEST, LOCK_STORE, LOCK_COUNT } hal_lock_t;
#define HAL_FOREVER (-1)
bool hal_lock(hal_lock_t lock, int timeout_ms);
void hal_unlock(hal_lock_t lock);

/* 輸出 */
void hal_output(bool trigger, led_t led);

/* 相機。hal_capture 會等到取像完成，失敗時回傳原因。 */
bool hal_camera_ready(void);
bool hal_camera_start(void);
photo_status_t hal_capture(uint8_t *jpeg, size_t size, size_t *length, uint16_t *width, uint16_t *height);
void hal_photo_wake(void);               /* 通知拍照執行緒有新請求 */

/* 照片區，位址從 0 起算 */
uint32_t hal_flash_size(void);
bool hal_flash_read(uint32_t offset, void *data, size_t length);
bool hal_flash_write(uint32_t offset, const void *data, size_t length);
bool hal_flash_erase(uint32_t offset, size_t length);

/* 設定 */
bool hal_settings_load(settings_t *settings);   /* 沒有存過時回傳 false */
bool hal_settings_save(const settings_t *settings);

/* 網路與網頁 */
bool hal_connected(void);
void hal_network(network_t *network);
const char *hal_hostname(void);
int hal_trigger_pin(void);
uint32_t hal_dropped_packets(void);
void hal_heap(uint32_t *free_bytes, uint32_t *lowest);
const char *hal_page(size_t *length);
bool hal_reply(void *client, int status, const char *type, bool cache);
bool hal_send(void *client, const void *data, size_t length);   /* 長度 0 表示結束 */

/* 主控制器 */
typedef enum { SERVICE_PENDING, SERVICE_READY, SERVICE_FAILED } service_t;
bool hal_self_test(void);
void hal_services_begin(void);
service_t hal_services_state(void);
void hal_save_fault(const char *reason);
const char *hal_last_fault(void);        /* 上次重置的原因，沒有時為空字串 */
void hal_restart(void);
