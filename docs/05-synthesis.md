# 步驟 5　系統程式合成

程式分成兩部分。控制器決定何時做，依固定規則由模型轉換；Action 決定怎麼做，由 LLM 依步驟 3 的方塊規格逐一生成。

```
model/g2.toml ──tools/synth.py──▶ controller/g2.c   grafcet()、action()
docs/03 的方塊規格 ────LLM────▶ actions/a2_judge.c   g2_x20() 等
```

![控制器與資料路徑](figures/controller-datapath.png)

控制器送出目前步驟 X。Action 與驅動程式完成工作後，把轉移條件 R 送回控制器。

## 控制器

`python tools/synth.py` 產生 [`controller/`](../firmware/components/miat/controller)。規則如下：

| 圖中的元素 | 合成結果 |
| --- | --- |
| 步驟 | 布林變數 `X`，初始步驟開機時為真 |
| 轉移條件 | 布林變數 `R`，由 Action 設定，用過即清除 |
| 轉移 | 來源步驟與條件都為真才成立。先算出所有成立的轉移，再一起更新步驟 |
| 互斥分支 | 同一步驟只取第一個成立的轉移 |
| 轉移附帶的事件 | 更新步驟後依模型順序呼叫 |
| 一次性工作 | `entry` 只在剛進入步驟時為真 |

每個控制器的執行方式都相同：

```c
void g2_run(g2_t *g, void *ctx)
{
    do {
        g2_action(g, ctx);
    } while (g2_grafcet(g, ctx));
}
```

以 G0 為例，黃色的步驟與轉移合成為控制器，青色的工作對應各步驟的 Action：

![G0 合成架構](figures/g0-synthesis.png)

![G0 與合成出的 C 程式（節錄，省略行尾註解）](figures/g0-code.png)

模型檢查也在這一步執行：初始步驟只能有一個，每個步驟都要能到達且有出口，每個轉移都要有條件。

## Action

Action 只設定轉移條件，不直接改變步驟。

| 控制器 | 檔案 | 步驟與方塊 |
| --- | --- | --- |
| G0 | [`a0_system.c`](../firmware/components/miat/actions/a0_system.c) | 0 自檢、1 啟動、2 監督、9 故障 |
| G1 | [`a1_acquire.c`](../firmware/components/miat/actions/a1_acquire.c) | 10 → A11、11 → A12、12 → A13 |
| G2 | [`a2_judge.c`](../firmware/components/miat/actions/a2_judge.c) | A21 與 A22 產生符號，20 至 23 → A23 |
| G3 | [`a3_photo.c`](../firmware/components/miat/actions/a3_photo.c)、[`store.c`](../firmware/components/miat/actions/store.c) | 30 → A31、31 → A32、32 至 34 → A33 |
| G4 | [`a4_service.c`](../firmware/components/miat/actions/a4_service.c)、[`journal.c`](../firmware/components/miat/actions/journal.c) | 40 → A41、41 → A42、42 與 43 → A43 |

## 執行方式

| 執行緒 | 控制器 | 觸發 |
| --- | --- | --- |
| 感測（優先權高於拍照） | G1、G2 | 封包到達，或每 50 ms |
| 拍照 | G3 | 新的拍照請求 |
| 網頁 | G4 | HTTP 請求 |
| 主程式 | G0 | 每 0.5 秒 |

共用資料用三個互斥鎖保護：感測資料、拍照請求、照片區。感測執行緒不會取用照片區的鎖，因此寫入照片時仍持續判定走動。

所有硬體操作都經由 [`hal.h`](../firmware/components/miat/include/hal.h)，同一份程式可在電腦與開發板上執行。
