# reTerminal Sticky 後續優化評估與 GitHub 參考路線圖

> **文件狀態**：Batch A、Batch B、Batch C 與 **Batch D（v2.5 互動體驗、自動翻轉、本機零重編設定與極速反應優化）** 全數功能已落地並於 Windows 工具鏈完成三系統實機編譯與 `COM3` 燒錄驗證（`2026-11-27`）。

---

## 一、GitHub 同類開源專案參考與採納決策

| 領域 | 參考專案（GitHub） | 採納決策與落地方式 |
| :--- | :--- | :--- |
| **Seeed / HA 面板設計** | `Seeed-Projects/OSHW-reTerminal-Sticky`<br>`Seeed-Projects/esphome-reterminal-e1003-workspace`<br>`allenbina/reTerminal_E1001_homeassistant` | **採納**：去重框、增加留白比例、統一三系統選單視覺；HA 狀態感測器補上同步時間與失敗原因（Batch A）；行事曆／待辦整合納入 Batch C。 |
| **極致省電與防無效刷屏** | `usetrmnl/trmnl-firmware`<br>`ZinggJM/GxEPD2`（Discussion #126）<br>`CtrlAltcouk/inkpanel` | **修正採納**：深睡會清空 EPD 控制器舊幀，不強改全快刷；優先透過 **三檔省電預設**、**夜間停刷** 與 **`BootIntent::IdleReturnSleep`（消除雙重逾時）** 降耗，再依實機量測微調清殘影週期 `N`。 |
| **時段排程與農曆萬年曆** | `fatihak/InkyPi`<br>`xiaolu1990/ESP_Calendar`<br>`85916131/InkCalendar` | **修正採納**：無外框萬年日曆內建離線農曆查表；**台灣國定假日不寫死韌體**，改由 Pi 每年抓取公開行事曆並下發當月 31-bit 遮罩至共享 NVS；天氣預報附時間戳，超過 12 小時自動隱藏（Batch B）。 |
| **ESP32-S3 語音互動** | `78/xiaozhi-esp32`<br>`esphome/home-assistant-voice-pe`<br>`microsoft/opus-vad` | **修正採納**：暫不做非標準 ADPCM（瓶頸在 Wi-Fi 連線而非 1.9MB 傳輸）；端側 VAD 僅預設開啟「**裁剪頭尾靜音**」，「靜音自動結束」設為選配（預設關，避免思考停頓被截斷）（Batch C）。 |
| **免環境 Web 燒錄** | `frankynov/sticky`（Sticky Remote） | **延後**：維持現有高速 `build_all.sh` / `flash_all.sh` 工具鏈，Web Serial 列為遠期選配。 |

---

## 二、已拍板之核心架構契約（v2.5 優化基準）

### 1. 跨三系統物理按鍵與操作契約
- **深睡喚醒保護**：由深睡按 `OK` (`GPIO4`) 喚醒時**僅點亮畫面**，不直接執行短按動作（防口袋／包包誤錄，且避免喚醒當下無法分辨短按與長按起手）。
- **統一兩段式長按時間軸**（[sticky_multiboot.h](../firmware/common/sticky_multiboot.h)）：
  - **`800 ms`**：短嗶 1 聲 → 放開展開 `•••` 系統選單（由 `600ms` 拉寬防誤觸）。
  - **`3000 ms`**：連嗶 3 聲預警 → **`4200 ms`** 才執行安全深睡（保留 1.2 秒放手緩衝，並維持 50ms 放鍵防彈跳）。
- **短按 `OK`（各頁主要動作）與防誤觸**：
  - **`ota_0`（桌面看板）**：
    - 頁 0（純時鐘）：短按 `OK` 立即短嗶 → 進入備忘錄並啟動錄音（取消時自動退回純時鐘）。
    - 頁 0（備忘錄頁）：底部固定兩鍵原地切換狀態——待機為 **`[ ● 錄製備忘 ]`** ＋ **`[ ← 返回時鐘 ]`**；錄製中原地反轉為 **`[ ■ 錄製中 · 完成 ]`**（點擊或短按 `OK` 儲存上傳）＋ **`[ ✕ 取消 ]`**（點擊或按 `UP` 丟棄零落盤）。嚴格遵守先完成按鈕刷屏並等待 `EPD_BUSY` 閒置再啟用 `GPIO38 (PDM_EN)` 之零 SPI2 原則。
    - 頁 1–3（行情頁）：短按 `OK` 返回頁 0 時鐘，避免看盤誤開錄音。
  - **`ota_1`（語音助理）**：
    - 頁 0：短按 `OK` 或點擊底部按鈕切換錄音；錄音中底部拆為 **`[ ✕ 取消 ]`**（點擊或按 `UP` 設 `va_discard_reply` 旗標並靜音丟棄回覆）與 **`[ ■ 停止並送出 ]`**。
    - 頁 1–2（家控／狀態）：短按 `OK` 返回頁 0，不再誤開麥克風。
  - **`ota_2`（書櫃）**：
    - 閱讀頁短按 `OK` 或雙擊右上角開錄；錄音中 `UP` / `Back` 取消丟棄、`OK` / `■` 停止儲存。
    - `•••` 選單將「**補傳離線筆記 (N)**」提升為可由實體鍵與觸控雙向選取的正式選單列，並明確回報失敗原因（未設網址／Wi-Fi 連線失敗／HTTP 錯誤碼）。
- **選單精簡命名**：全面移除 `(ota_0)` / `(ota_1)` / `(ota_2)` 後綴，三系統直白命名為 **`桌面看板`**、**`語音助理`**、**`書櫃`**、**`待機休眠`**（English：`Dashboard`、`Voice AI`、`Bookshelf`、`Sleep`）。

### 2. Wi-Fi 熱點安全（WPA2 ＋ 可選隱藏 SSID ＋ `.env` 管理）
- **絕不開啟無密碼公開熱點**：[sticky_web_studio.h](../firmware/ota_0_ble_board/src/sticky_web_studio.h) 全面強制 `WPA2-PSK`（`>= 8` 碼）。
- **`.env` 單一來源**：於 [pi_services.env.example](../config/pi_services.env.example) 與 [sticky_wifi_secrets.h.example](../config/sticky_wifi_secrets.h.example) 新增：
  - `STICKY_AP_SSID`（預設 `reTerminal-Sticky-Setup`）
  - `STICKY_AP_PASSWORD`（`>= 8` 碼；未設定或不足 8 碼時，裝置啟動熱點自動產生一次性隨機 8 碼 PIN 顯示於電子紙螢幕）
  - `STICKY_AP_HIDDEN`（`0` 公開顯示 / `1` 隱藏 SSID，預設 `0`，可於 `.env` 設 `1` 啟用非公開熱點）
- **安全傳遞與便利連線**：
  - **禁止經由未加密 BLE 傳輸 AP 密碼**；改由 [build_all.sh](../scripts/build_all.sh) 編譯期由 `.env` 注入，或經加密 HTTPS Burst Wi-Fi／SD `/sticky/ota0_config.json` 寫入共享 NVS。
  - 開啟熱點時，於電子紙螢幕繪製標準 **`WIFI:T:WPA;S:<SSID>;P:<PASS>;H:<true|false>;;` 連線 QR Code** 與帳密文字，手機掃碼即可一鍵連入（即使設為隱藏 SSID 亦免手輸）。

### 3. 三檔省電預設與無縫退回休眠
- 以 `STICKY_POWER_PROFILE`（`eco` / `balanced` / `active`，**預設 `balanced`**）取代零散秒數：
  - **`eco`（省電）**：`ota_0` 互動 `30s` 睡、頁 0 時鐘每 `5 分` 更新（夜間 `22:00–07:00` 停更）；`ota_1` 閒置 `45s` 退回。
  - **`balanced`（標準，預設）**：`ota_0` 互動 `45s` 睡、頁 0 時鐘每 `1 分` 更新（夜間 `22:00–07:00` 停更）；`ota_1` 頁 0 `60s`／頁 1–2 `90s` 退回。
  - **`active`（常亮／高響應）**：`ota_0` 互動 `120s` 睡、頁 0 每 `1 分` 全天候更新；`ota_1` 閒置 `180s` 退回。
- 新增 `BootIntent::IdleReturnSleep`：`ota_1` 因閒置切回 `ota_0` 時，`ota_0` 繪製看板一次後直接深睡，徹底消除 `120s + 45s` 雙重耗電。

---

## 三、分批實作規劃與落地狀態（Batch A → B → C 全數完成）

- **[x] Batch A（核心體驗、操作契約、熱點安全、補傳修復與 HA／美股面板）**：
  1. 跨三系統長按門檻（`800 / 3000 / 4200 ms`）、移除 `(ota_X)` 與更名「書櫃／桌面看板／語音助理」。
  2. `ota_0` 頁 0 原地雙態錄音／取消按鈕、頁 1–3 短按回時鐘、`BootIntent::IdleReturnSleep` 與三檔省電預設。
  3. Wi-Fi 熱點 WPA2 密碼保護、`STICKY_AP_HIDDEN` 支援、無外部依賴 QR Code 繪製與 Web Studio 雙語／DOM 安全跳脫。
  4. `ota_1` 錄音「× 取消」丟棄回覆機制與頁 1–2 防誤錄。
  5. `ota_2` 書櫃補傳離線筆記獨立選單列（實體鍵＋觸控皆可用）與明確失敗診斷提示。
  6. Pi 後端／Web Studio／HA 補齊「夜間美股 (`us_night_page`) 編輯與即時試抓」＋「最後同步狀態與錯誤診斷欄位」。
- **[x] Batch B（日曆美學與進階視覺）**：
  - 無外框雜誌風深睡日曆（[sticky_lunar.h](../firmware/common/sticky_lunar.h) 離線農曆 ＋ Pi 同步台灣國定假日 NVS 31-bit 遮罩 ＋ 附 12h 效期之 Open-Meteo 當天天氣與向量圖示）。
  - `ota_0` [sticky_astro.h](../firmware/common/sticky_astro.h) 機械錶小型日出日落／真實月相半圓視窗（不整面反黑）、圓角細線極簡排版與 180° 手動倒置開關（同步對調觸控與上下鍵）。
  - `ota_1` 頁 0／頁 1／頁 2 與浮動選單圓角卡片極簡介面重塑與 `full_update_every: 20` 調校；`ota_2` 書櫃直白中文化精簡。
- **[x] Batch C（進階語音與智慧助理擴充）**：
  - 端側輕量 RMS VAD（[sticky_voice_note_core.h](../firmware/common/sticky_voice_note_core.h)：預設開啟裁剪頭尾靜音保留 250ms 邊距；`vad_auto_stop` 靜音 2.2 秒自動結束為選配預設關）。
  - HA 今日行事曆／待辦整合至 `ota_0` 時鐘頁預覽與備忘錄分頁、Pi 時段排程切頁引擎、Web Studio／本機備忘錄行內編修與刪除。
- **[x] Batch D（v2.5 介面細節、自動 IMU 0°/180°、本機零重編設定與 9 項加速優化）**：
  - **自動 0°/180° IMU 翻轉（預設 `AutoImu`）**：`ota_0` 與 `ota_1` 均透過 `LSM6DS3TR-C (0x6A)` 進行 2 次連續重力樣本防抖，自動同步翻轉畫面、觸控座標與 `UP/DOWN` 鍵，平放桌面不抖動，並可於本機設定頁切換為「鎖定 0°」或「鎖定 180°」。
  - **介面細節修正**：`ota_0` 左上未上傳徽章正名為 `待傳(N)`（與底部總數 `備忘錄(M)` 區分）、頁 0 補上 NVS 室外天氣顯示、備忘錄支援本機二步確認刪除（同步清除 `/notes/queue/`）；`ota_0` / `ota_1` 底部按鈕統一下移貼齊（`y=730, h=60`）；深睡萬年日曆國定假日改為 **25% 1-bit 淺灰網點圓角底＋白描邊粗體數字**；`ota_1` 語音錄製同步顯示秒數（`● 聆聽中 · 04s`）並提高 `full_update_every: 30`。
  - **本機設定與 Web Studio 零重編**：`ota_0` `•••` 選單拆出 `[設定]`（13 項本機即時開關，含翻轉模式、語系、省電、休眠模式、極速切槽、熱點隱藏與隨機 PIN 重設）與 `[網頁]`（新增 Wi-Fi 清單管理、伺服器 URL/Token 與 `ota_1` 6 格 HA 家電名稱/實體/天氣/音響指令動態寫入 NVS，免重編）。
  - **全系統反應速度優化**：`ota_0` 全程 240MHz 渲染首幀且優先於 BLE 初始化、首幀改 `FAST_REFRESH`、`ScopedSdMount` 巢狀參考計數消除重複掛載、互動 BLE 廣告間隔縮至 `50–100ms`、`-O2` 編譯最佳化；`ota_1` 移除按鍵 900ms 丟鍵改用 60ms 合併重繪、家控按鈕改樂觀即時翻色＋燈具 `transition: "0"`（消除 650ms 延遲）、觸控即時 25ms 短嗶、`wifi: fast_connect: true`、`i2c_touch: 400kHz`；三系統全面支援 `fast_switch` 跳過轉場畫面極速切槽。
