/* OV7725。腳位、時脈與讀取暫存器的方式沿用原型已實測的設定。 */
#include <string.h>

#include "driver/i2c_master.h"
#include "drivers.h"
#include "esp_camera.h"
#include "esp_log.h"
#include "hal.h"

static const char *TAG = "camera";
static volatile bool s_ready;

/* 取代相機驅動的 SCCB_Read：OV7725 不支援重複起始，要先停止再讀取。 */
uint8_t __wrap_SCCB_Read(uint8_t address, uint8_t reg)
{
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    i2c_device_config_t device = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = address,
                                  .scl_speed_hz = 100000};
    uint8_t value = 0;
    if (i2c_master_get_bus_handle(CONFIG_SCCB_HARDWARE_I2C_PORT1, &bus) != ESP_OK ||
        i2c_master_bus_add_device(bus, &device, &dev) != ESP_OK) {
        return 0;
    }
    if (i2c_master_transmit(dev, &reg, 1, 100) != ESP_OK || i2c_master_receive(dev, &value, 1, 100) != ESP_OK) {
        value = 0;
    }
    i2c_master_bus_rm_device(dev);
    return value;
}

esp_err_t camera_start(void)
{
    /* 模組的 D2 至 D9 是八個資料位元 */
    camera_config_t config = {
        .pin_pwdn = 38, .pin_reset = 47, .pin_xclk = 16, .pin_sccb_sda = 1, .pin_sccb_scl = 2,
        .pin_d0 = 4, .pin_d1 = 5, .pin_d2 = 6, .pin_d3 = 7, .pin_d4 = 8, .pin_d5 = 9, .pin_d6 = 14, .pin_d7 = 15,
        .pin_vsync = 18, .pin_href = 21, .pin_pclk = 17,
        .xclk_freq_hz = 10000000, .ledc_timer = LEDC_TIMER_0, .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_GRAYSCALE, .frame_size = FRAMESIZE_QVGA,
        .fb_count = 1, .fb_location = CAMERA_FB_IN_DRAM, .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
    };
    esp_err_t err = esp_camera_init(&config);
    s_ready = err == ESP_OK;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "unavailable: %s", esp_err_to_name(err));
    }
    return err;
}

bool hal_camera_ready(void) { return s_ready; }
bool hal_camera_start(void) { return camera_start() == ESP_OK; }

typedef struct {
    uint8_t *data;
    size_t size;
    size_t length;
    bool full;
} output_t;

static size_t append(void *arg, size_t index, const void *data, size_t length)
{
    output_t *out = arg;
    (void)index;
    if (out->full || length > out->size - out->length) {
        out->full = true;
        return 0;
    }
    if (length) {
        memcpy(out->data + out->length, data, length);
        out->length += length;
    }
    return length;
}

photo_status_t hal_capture(uint8_t *jpeg, size_t size, size_t *length, uint16_t *width, uint16_t *height)
{
    /* 等待中的影格是上一張拍照後留下的，先歸還再取新的。驅動每次最多等 4 秒。 */
    camera_fb_t *frame = esp_camera_fb_get();
    if (frame) {
        esp_camera_fb_return(frame);
        frame = esp_camera_fb_get();
    }
    if (!frame) {
        return PHOTO_CAMERA_TIMEOUT;
    }
    static const uint8_t qualities[] = {80, 60, 40, 20};   /* 細節太多時降低品質，直到放得下 */
    photo_status_t status = PHOTO_BAD_LENGTH;
    for (size_t i = 0; i < sizeof qualities && status != PHOTO_SAVED; i++) {
        output_t out = {.data = jpeg, .size = size};
        if (frame2jpg_cb(frame, qualities[i], append, &out) && !out.full && out.length) {
            *length = out.length;
            *width = (uint16_t)frame->width;
            *height = (uint16_t)frame->height;
            status = PHOTO_SAVED;
        }
    }
    esp_camera_fb_return(frame);
    return status;
}
