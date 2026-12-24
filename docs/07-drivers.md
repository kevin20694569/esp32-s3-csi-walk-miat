# 步驟 7　周邊模組驅動

驅動程式位於 [`firmware/main/`](../firmware/main)，實作 [`hal.h`](../firmware/components/miat/include/hal.h) 定義的介面。功能模組不直接使用 ESP-IDF。

| 檔案 | 周邊 | 主要設定 |
| --- | --- | --- |
| [`drv_wifi.c`](../firmware/main/drv_wifi.c) | Wi-Fi、ping、CSI | 關閉省電，每 10 ms 對路由器 ping 一次，只收已連線基地台的封包。斷線後每 3 秒重試 |
| [`drv_camera.c`](../firmware/main/drv_camera.c) | OV7725 | XCLK 10 MHz，QVGA 灰階，JPEG 品質由 80 逐級降到 20，直到放得下 |
| [`drv_flash.c`](../firmware/main/drv_flash.c) | 照片區、NVS | 每次擦除 4 KB 後讓出時間。設定存成整數與版本號 |
| [`drv_board.c`](../firmware/main/drv_board.c) | 觸發腳、RGB 燈、時鐘、互斥鎖 | WS2812，只在顏色改變時更新。故障原因保留到重置後 |
| [`drv_http.c`](../firmware/main/drv_http.c) | HTTP 伺服器 | 所有請求交給 G4，表單最長 255 位元組 |

Wi-Fi、CSI 與相機的設定值，以及監控網頁，沿用[原型專案](https://github.com/RavenJiaSin/esp32-s3-wifi-csi-human-presence-detection)。

## 記憶體

開發板沒有 PSRAM，相機、Wi-Fi、網頁與照片共用內部記憶體。拍照需要一塊 16 KB 的連續空間，相簿又會同時開多條連線，因此在 [`sdkconfig.defaults`](../firmware/sdkconfig.defaults) 調整三項設定。

| 設定 | 作用 | 代價 |
| --- | --- | --- |
| `ESP_WIFI_IRAM_OPT`、`ESP_WIFI_RX_IRAM_OPT` 關閉 | Wi-Fi 程式碼改由 Flash 執行，增加固定可用的記憶體 | Wi-Fi 最高傳輸量降低 |
| `CAMERA_DMA_BUFFER_SIZE_MAX` 16,384 | 相機的 DMA 暫存減為一半，增加固定可用的記憶體 | 取像時每 12 行就要搬一次資料 |
| `LWIP_TCP_SND_BUF_DEFAULT` 2,880 | 每條連線最多暫存 2,880 位元組，是原預設值的一半 | 單一連線的下載較慢 |

## 腳位

開發板為 ESP32-S3-DevKitM-1（8 MB Flash，無 PSRAM），相機為 OV7725 模組。

| 相機 | GPIO | 方向 | 用途 |
| --- | --- | --- | --- |
| 3V3、GND | 3V3、GND | | 供電與共地 |
| SIOD、SIOC | 1、2 | 雙向、輸出 | 相機設定 |
| PWDN、RESET | 38、47 | 輸出 | 休眠與重置 |
| XCLK | 16 | 輸出 | 相機時鐘 |
| PCLK | 17 | 輸入 | 像素時鐘 |
| VSYNC、HREF | 18、21 | 輸入 | 影格與行同步 |
| D2 至 D9 | 4、5、6、7、8、9、14、15 | 輸入 | 影像資料位元 0 至 7 |

| 輸出 | GPIO | 說明 |
| --- | --- | --- |
| 觸發 | 33 | 走動時為高電位，3.3 V |
| 狀態燈 | 48 | 板載 RGB 燈 |

| 燈號 | 意義 |
| --- | --- |
| 藍色閃爍 | 連線中 |
| 白色閃爍 | 等待第一筆判定 |
| 綠色 | 靜止 |
| 紅色 | 走動 |
| 黃色閃爍 | 感測中斷 |

## 錯誤處理

- 沒有相機、燈號或照片區時，走動判定仍繼續。手動拍照會再啟動一次相機。
- OV7725 不支援重複起始讀取，因此以連結器的 `--wrap=SCCB_Read` 換成先停止再讀取。
- 封包佇列滿時捨棄新封包並計數，數量顯示在網頁上。
