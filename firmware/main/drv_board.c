/* 輸出、互斥、時鐘與故障原因。 */
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "driver/gpio.h"
#include "drivers.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal.h"
#include "led_strip.h"
#include "sdkconfig.h"

static const char *TAG = "board";

#define VALID_TIME 1700000000
#define FAULT_MAGIC 0x4D494154u

static SemaphoreHandle_t s_locks[LOCK_COUNT];
static SemaphoreHandle_t s_led_lock;
static led_strip_handle_t s_led;
static int s_color = -1;

/* 重置後仍保留的記憶體 */
static RTC_NOINIT_ATTR struct {
    uint32_t magic;
    char reason[24];
} s_kept;
static char s_last_fault[24];

static void read_last_fault(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_SW:
        if (s_kept.magic == FAULT_MAGIC) {
            strlcpy(s_last_fault, s_kept.reason, sizeof s_last_fault);
        }
        break;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        strlcpy(s_last_fault, "crash", sizeof s_last_fault);
        break;
    case ESP_RST_BROWNOUT:
        strlcpy(s_last_fault, "brownout", sizeof s_last_fault);
        break;
    default:
        break;
    }
    s_kept.magic = 0;
    if (s_last_fault[0]) {
        ESP_LOGW(TAG, "last fault: %s", s_last_fault);
    }
}

esp_err_t board_init(void)
{
    read_last_fault();
    gpio_config_t trigger = {.pin_bit_mask = 1ULL << CONFIG_WALK_TRIGGER_GPIO, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&trigger), TAG, "trigger pin");
    gpio_set_level(CONFIG_WALK_TRIGGER_GPIO, 0);

    s_led_lock = xSemaphoreCreateMutex();
    bool created = s_led_lock != NULL;
    for (int i = 0; i < LOCK_COUNT; i++) {
        s_locks[i] = xSemaphoreCreateMutex();
        created &= s_locks[i] != NULL;
    }
    led_strip_config_t strip = {
        .strip_gpio_num = CONFIG_WALK_LED_GPIO, .max_leds = 1, .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    led_strip_rmt_config_t rmt = {.clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = 10 * 1000 * 1000};
    if (led_strip_new_rmt_device(&strip, &rmt, &s_led) != ESP_OK) {
        ESP_LOGW(TAG, "RGB LED unavailable");     /* 沒有燈號不影響判定 */
        s_led = NULL;
    }
    return created ? ESP_OK : ESP_ERR_NO_MEM;
}

/* ---- 輸出 ---- */

void hal_output(bool trigger, led_t led)
{
    static const uint8_t rgb[][3] = {
        [LED_OFF] = {0, 0, 0}, [LED_BLUE] = {0, 0, 60}, [LED_WHITE] = {40, 40, 40},
        [LED_GREEN] = {0, 50, 0}, [LED_RED] = {60, 0, 0}, [LED_YELLOW] = {50, 35, 0},
    };
    gpio_set_level(CONFIG_WALK_TRIGGER_GPIO, trigger);
    if (!s_led || xSemaphoreTake(s_led_lock, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    if ((int)led != s_color) {
        s_color = led;
        led_strip_set_pixel(s_led, 0, rgb[led][0], rgb[led][1], rgb[led][2]);
        led_strip_refresh(s_led);
    }
    xSemaphoreGive(s_led_lock);
}

int hal_trigger_pin(void) { return CONFIG_WALK_TRIGGER_GPIO; }

/* ---- 互斥 ---- */

bool hal_lock(hal_lock_t lock, int timeout_ms)
{
    return xSemaphoreTake(s_locks[lock], timeout_ms < 0 ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void hal_unlock(hal_lock_t lock) { xSemaphoreGive(s_locks[lock]); }

/* ---- 時鐘 ---- */

int64_t hal_now_us(void) { return esp_timer_get_time(); }
void hal_sleep_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

int64_t hal_wall_time(void)
{
    time_t now = time(NULL);
    return now > VALID_TIME ? now : 0;
}

bool hal_set_wall_time(int64_t now)
{
    if (hal_wall_time() || now <= VALID_TIME) {
        return false;
    }
    struct timeval clock = {.tv_sec = (time_t)now};
    return settimeofday(&clock, NULL) == 0;
}

void board_start_clock(void)
{
    setenv("TZ", CONFIG_WALK_TIMEZONE, 1);
    tzset();
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sntp);
}

/* ---- 系統 ---- */

void hal_heap(uint32_t *free_bytes, uint32_t *lowest)
{
    *free_bytes = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    *lowest = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
}

void hal_save_fault(const char *reason)
{
    ESP_LOGE(TAG, "core fault: %s", reason);
    strlcpy(s_kept.reason, reason, sizeof s_kept.reason);
    s_kept.magic = FAULT_MAGIC;
}

const char *hal_last_fault(void) { return s_last_fault; }
void hal_restart(void) { esp_restart(); }
