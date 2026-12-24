/* 重播 CSI_DATA 錄製檔，輸出每個視窗的判定與事件。
 *
 * 用法：replay 錄製檔 [模式 RSSI門檻 CSI門檻]
 * 輸出：W 起點 有效格數 符號 R C 穩定分數，或 E 事件 時間
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "a1.h"
#include "a2.h"

#define COLUMNS 25                        /* 最後一欄是帶引號的 CSI 陣列 */

static settings_t s_settings = {.mode = MODE_BOTH, .rssi_threshold = 0.4, .csi_threshold = 0.025, .quiet_windows = 3};
static a1_t s_a1;
static a2_t s_a2;

static void on_event(void *ctx, const event_t *e)
{
    (void)ctx;
    printf("E %s %lld\n", event_name(e->type), (long long)e->time_us);
}

static void on_window(void *ctx, const window_t *w)
{
    (void)ctx;
    verdict_t v = a2_judge(w, &s_settings);
    printf("W %lld %d %c %.17g %.17g %.9g\n", (long long)v.start_us, v.filled, "?HQG"[v.symbol], v.rssi_score,
           v.csi_score, v.csi_steady);
    a2_verdict(&s_a2, &v);
}

/* 欄位不齊或數值個數不符的行視為損壞。 */
static bool parse(char *line, packet_t *p)
{
    char *field[COLUMNS];
    int count = 0;
    for (char *at = line; at && count < COLUMNS; count++) {
        field[count] = at;
        at = count < COLUMNS - 1 ? strchr(at, ',') : NULL;
        if (at) {
            *at++ = '\0';
        }
    }
    if (count != COLUMNS || strcmp(field[0], "CSI_DATA") || strncmp(field[24], "\"[", 2)) {
        return false;
    }
    *p = (packet_t){.id = atoi(field[1]), .rssi = atoi(field[3]), .timestamp = (uint32_t)strtoll(field[18], NULL, 10),
                    .format = {atoi(field[16]), atoi(field[17]), atoi(field[5]), atoi(field[7]), atoi(field[22])}};
    char *at = field[24] + 2;
    for (int i = 0; i < p->format.len; i++) {
        char *end;
        long value = strtol(at, &end, 10);
        if (end == at || value < -128 || value > 127 || *end != (i + 1 < p->format.len ? ',' : ']')) {
            return false;
        }
        if (i < CSI_VALUES) {
            p->csi[i] = (int8_t)value;
        }
        at = end + 1;
    }
    return p->format.len > 0 && !strncmp(at, "\"", 1);
}

int main(int argc, char **argv)
{
    FILE *file = argc == 2 || argc == 5 ? fopen(argv[1], "rb") : NULL;
    if (!file || (argc == 5 && !mode_parse(argv[2], &s_settings.mode))) {
        fprintf(stderr, "用法：replay 錄製檔 [both|either|rssi|csi RSSI門檻 CSI門檻]\n");
        return 2;
    }
    if (argc == 5) {
        s_settings.rssi_threshold = atof(argv[3]);
        s_settings.csi_threshold = atof(argv[4]);
    }
    a1_init(&s_a1, on_window, NULL);
    a2_init(&s_a2, &s_settings, on_event, NULL);
    static char line[16384];
    int packets = 0, damaged = 0;
    while (fgets(line, sizeof line, file)) {
        packet_t p;
        if (strncmp(line, "CSI_DATA,", 9) || !strchr(line, '\n')) {
            continue;
        }
        if (parse(line, &p)) {
            packets++;
            a1_packet(&s_a1, &p);
        } else {
            damaged++;
        }
    }
    fclose(file);
    fprintf(stderr, "%d 筆封包，%d 行損壞\n", packets, damaged);
    return 0;
}
