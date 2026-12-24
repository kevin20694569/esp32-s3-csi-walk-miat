/* 照片區與設定。 */
#include <math.h>

#include "drivers.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/task.h"
#include "hal.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "flash";
static const char *NAMESPACE = "walk";
static const esp_partition_t *s_photos;

esp_err_t flash_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "erase settings");
        err = nvs_flash_init();
    }
    s_photos = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "photos");
    if (!s_photos) {
        ESP_LOGE(TAG, "no photo partition");      /* 不影響走動判定 */
    }
    return err;
}

/* ---- 照片區 ---- */

uint32_t hal_flash_size(void) { return s_photos ? s_photos->size : 0; }

bool hal_flash_read(uint32_t offset, void *data, size_t length)
{
    return esp_partition_read(s_photos, offset, data, length) == ESP_OK;
}

bool hal_flash_write(uint32_t offset, const void *data, size_t length)
{
    return esp_partition_write(s_photos, offset, data, length) == ESP_OK;
}

/* 擦除時感測會暫停，所以一次只擦一個區段，中間讓出時間。 */
bool hal_flash_erase(uint32_t offset, size_t length)
{
    for (size_t done = 0; done < length; done += FLASH_SECTOR) {
        if (esp_partition_erase_range(s_photos, offset + done, FLASH_SECTOR) != ESP_OK) {
            return false;
        }
        vTaskDelay(1);
    }
    return true;
}

/* ---- 設定 ---- */

/* 門檻以百萬分之一為單位存成整數。鍵名與原型相同，更換韌體時設定不會遺失。 */
bool hal_settings_load(settings_t *s)
{
    nvs_handle_t nvs;
    if (nvs_open(NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return false;
    }
    uint32_t rssi, csi, version;
    uint8_t mode, quiet, trigger, usb, photo;
    bool found = nvs_get_u32(nvs, "threshold_udb", &rssi) == ESP_OK &&
                 nvs_get_u32(nvs, "csi_amp_thr_e6", &csi) == ESP_OK && nvs_get_u8(nvs, "mode", &mode) == ESP_OK &&
                 nvs_get_u8(nvs, "quiet", &quiet) == ESP_OK && nvs_get_u8(nvs, "trigger", &trigger) == ESP_OK &&
                 nvs_get_u8(nvs, "usb_csi", &usb) == ESP_OK && nvs_get_u8(nvs, "auto_photo", &photo) == ESP_OK;
    if (nvs_get_u32(nvs, "version", &version) != ESP_OK) {
        version = 1;
    }
    nvs_close(nvs);
    if (found) {
        *s = (settings_t){.mode = (rule_mode_t)mode, .rssi_threshold = rssi / 1e6, .csi_threshold = csi / 1e6,
                          .quiet_windows = quiet, .trigger_enabled = trigger, .usb_csi = usb, .auto_photo = photo,
                          .version = version};
    }
    return found;
}

bool hal_settings_save(const settings_t *s)
{
    nvs_handle_t nvs;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) {
        return false;
    }
    bool saved = nvs_set_u32(nvs, "threshold_udb", (uint32_t)llround(s->rssi_threshold * 1e6)) == ESP_OK &&
                 nvs_set_u32(nvs, "csi_amp_thr_e6", (uint32_t)llround(s->csi_threshold * 1e6)) == ESP_OK &&
                 nvs_set_u8(nvs, "mode", (uint8_t)s->mode) == ESP_OK &&
                 nvs_set_u8(nvs, "quiet", (uint8_t)s->quiet_windows) == ESP_OK &&
                 nvs_set_u8(nvs, "trigger", s->trigger_enabled) == ESP_OK &&
                 nvs_set_u8(nvs, "usb_csi", s->usb_csi) == ESP_OK &&
                 nvs_set_u8(nvs, "auto_photo", s->auto_photo) == ESP_OK &&
                 nvs_set_u32(nvs, "version", s->version) == ESP_OK && nvs_commit(nvs) == ESP_OK;
    nvs_close(nvs);
    return saved;
}
