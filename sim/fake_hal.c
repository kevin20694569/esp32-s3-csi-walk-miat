#include "fake_hal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

fake_t fake;

void fake_reset(void)
{
    memset(&fake, 0, sizeof fake);
    memset(fake.flash, 0xFF, sizeof fake.flash);
    fake.now_us = 1000000;
    fake.connected = fake.camera = fake.self_test = true;
    fake.services = SERVICE_READY;
    fake.capture_result = PHOTO_SAVED;
    fake.capture_length = 11500;
    fake.capture_us = 150000;
    fake.writes_left = fake.sends_left = fake.busy_lock = -1;
}

int64_t hal_now_us(void) { return fake.now_us; }
int64_t hal_wall_time(void) { return fake.wall; }

bool hal_set_wall_time(int64_t time)
{
    if (fake.wall) {
        return false;
    }
    fake.wall = time;
    return true;
}

void hal_sleep_ms(int ms)
{
    fake.now_us += ms * 1000LL;
    if (fake.while_sleeping) {
        fake.while_sleeping();
    }
}

/* 檢查取鎖順序：只允許在持有 SENSE 時再取 REQUEST。 */
bool hal_lock(hal_lock_t lock, int timeout_ms)
{
    if (timeout_ms != HAL_FOREVER && fake.busy_lock == (int)lock) {
        fake.now_us += timeout_ms * 1000LL;
        return false;
    }
    for (int i = 0; i < LOCK_COUNT; i++) {
        if (fake.held[i] && !(i == LOCK_SENSE && lock == LOCK_REQUEST)) {
            fprintf(stderr, "取鎖順序錯誤：持有 %d 時取 %d\n", i, lock);
            abort();
        }
    }
    fake.held[lock]++;
    return true;
}

void hal_unlock(hal_lock_t lock)
{
    if (fake.held[lock]-- != 1) {
        fprintf(stderr, "釋放未持有的鎖 %d\n", lock);
        abort();
    }
}

void hal_output(bool trigger, led_t led)
{
    fake.trigger = trigger;
    fake.led = led;
}

bool hal_camera_ready(void) { return fake.camera; }

bool hal_camera_start(void)
{
    fake.camera = fake.camera_starts;
    return fake.camera;
}

photo_status_t hal_capture(uint8_t *jpeg, size_t size, size_t *length, uint16_t *width, uint16_t *height)
{
    fake.captures++;
    fake.now_us += fake.capture_us;
    *length = fake.capture_length;
    *width = 320;
    *height = 240;
    for (size_t i = 0; i < *length && i < size; i++) {
        jpeg[i] = (uint8_t)(i * 7 + fake.captures);
    }
    return fake.capture_result;
}

void hal_photo_wake(void) { fake.wakes++; }

uint32_t hal_flash_size(void) { return sizeof fake.flash; }

bool hal_flash_read(uint32_t offset, void *data, size_t length)
{
    if (offset + length > sizeof fake.flash) {
        return false;
    }
    memcpy(data, fake.flash + offset, length);
    return true;
}

/* 與實際 Flash 相同，寫入只能把 1 變成 0。 */
bool hal_flash_write(uint32_t offset, const void *data, size_t length)
{
    fake.now_us += fake.write_us;
    if (!fake.writes_left || offset + length > sizeof fake.flash) {
        return false;
    }
    if (fake.writes_left > 0) {
        fake.writes_left--;
    }
    for (size_t i = 0; i < length; i++) {
        fake.flash[offset + i] &= ((const uint8_t *)data)[i];
    }
    if (fake.corrupt_writes) {
        fake.flash[offset + length / 2] ^= 0x10;
    }
    return true;
}

bool hal_flash_erase(uint32_t offset, size_t length)
{
    fake.erases++;
    if (offset % 4096 || length % 4096 || offset + length > sizeof fake.flash) {
        return false;
    }
    memset(fake.flash + offset, 0xFF, length);
    return true;
}

bool hal_settings_load(settings_t *settings)
{
    if (fake.settings_saved) {
        *settings = fake.settings;
    }
    return fake.settings_saved;
}

bool hal_settings_save(const settings_t *settings)
{
    if (fake.settings_fail) {
        return false;
    }
    fake.settings = *settings;
    fake.settings_saved = true;
    return true;
}

bool hal_connected(void) { return fake.connected; }

void hal_network(network_t *network)
{
    *network = (network_t){.connected = fake.connected, .ip = "192.168.100.100",
                           .ssid = "\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\\"\\", .rssi = -50, .channel = 11};
}

const char *hal_hostname(void) { return "csi-walk"; }
int hal_trigger_pin(void) { return 33; }
uint32_t hal_dropped_packets(void) { return 0; }
void hal_heap(uint32_t *free_bytes, uint32_t *lowest) { *free_bytes = *lowest = 65536; }

const char *hal_page(size_t *length)
{
    *length = 6;
    return "<html>";
}

bool hal_reply(void *client, int status, const char *type, bool cache)
{
    (void)client;
    (void)cache;
    fake.status = status;
    snprintf(fake.type, sizeof fake.type, "%s", type);
    fake.reply_length = 0;
    fake.reply[0] = '\0';
    fake.finished = false;
    return true;
}

bool hal_send(void *client, const void *data, size_t length)
{
    (void)client;
    if (!fake.sends_left) {
        return false;
    }
    if (fake.sends_left > 0) {
        fake.sends_left--;
    }
    if (!length) {
        fake.finished = true;
        return true;
    }
    if (fake.reply_length + length >= sizeof fake.reply) {
        abort();
    }
    memcpy(fake.reply + fake.reply_length, data, length);
    fake.reply_length += length;
    fake.reply[fake.reply_length] = '\0';
    return true;
}

bool hal_self_test(void) { return fake.self_test; }
void hal_services_begin(void) { fake.begun++; }
service_t hal_services_state(void) { return fake.services; }
void hal_save_fault(const char *reason) { snprintf(fake.fault, sizeof fake.fault, "%s", reason); }
const char *hal_last_fault(void) { return fake.fault; }
void hal_restart(void) { fake.restarts++; }
