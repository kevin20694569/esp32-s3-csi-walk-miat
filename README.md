# 會議室非使用時段安全監測系統

以 **MIAT 方法論 2.0 + LLM 協作**設計的 ESP32-S3 Wi-Fi CSI 走動監控。開發板依 Wi-Fi 訊號的變化判斷會議室是否有人走動，記錄事件、驅動觸發腳與燈號、拍照存入 Flash，並提供區網監控網頁。

## MIAT 八步驟

| 步驟 | 產物 |
| --- | --- |
| 1 功能模組原理 | [docs/01-principle.md](docs/01-principle.md) |
| 2 IDEF0 系統架構 | [docs/02-idef0.md](docs/02-idef0.md) |
| 3 功能方塊圖 | [docs/03-function-blocks.md](docs/03-function-blocks.md) |
| 4 離散事件建模 | [docs/04-grafcet.md](docs/04-grafcet.md)、[model/](model) |
| 5 系統程式合成 | [docs/05-synthesis.md](docs/05-synthesis.md)、[tools/synth.py](tools/synth.py)、[firmware/components/miat/](firmware/components/miat) |
| 6 系統程式驗證 | [docs/06-simulation.md](docs/06-simulation.md)、[sim/](sim) |
| 7 周邊模組驅動 | [docs/07-drivers.md](docs/07-drivers.md)、[firmware/main/](firmware/main) |
| 8 軟硬體整合 | [docs/08-integration.md](docs/08-integration.md) |

## 使用

```
python tools/grafcet.py      由模型產生步驟與轉移表，並核對圖是否一致
python tools/synth.py        由模型合成控制器
python sim/run.py            在電腦上模擬並驗證
cd firmware && idf.py build  編譯韌體
```

修改控制流程時先改 `model/` 與 [`docs/figures/figures.pptx`](docs/figures/figures.pptx) 的圖，再依序執行以上命令。接線見[步驟 7](docs/07-drivers.md)，燒錄見[步驟 8](docs/08-integration.md)。
