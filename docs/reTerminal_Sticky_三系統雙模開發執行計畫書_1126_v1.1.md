# reTerminal Sticky 三系統雙模極簡電子紙與 AI 語音終端開發執行計畫書

> **適用裝置**：Seeed Studio reTerminal Sticky（ESP32-S3R8, 512KB SRAM / 8MB Octal PSRAM, 32MB QSPI Flash `W25Q256JVEIQ`/`ZB25Q256A`, 3.97" 800×480 SSD1677/SSD2677 4 灰階電子紙, GT911 電容觸控, LSM6DS3TR-C 6 軸 IMU, 750mAh 電池, CH343P USB-UART0）
> **版本狀態**：`FINAL-v2.1`（已完成原廠 `2026-06-05 Rev 01` 電路圖與實作對齊；統一採用 `DIO / 80MHz` Flash 模式、已完成三分區實機編譯燒錄與 Home Assistant 雙向整合驗證，詳見 [README.md](../README.md) 與 [02_階段四優化評估與問題排查紀錄.md](./02_%E9%9A%8E%E6%AE%B5%E5%9B%9B%E5%84%AA%E5%8C%96%E8%A9%95%E4%BC%B0%E8%88%87%E5%95%8F%E9%A1%8C%E6%8E%92%E6%9F%A5%E7%B4%80%E9%8C%84.md)）
> **安全聲明**：本計畫書與版本庫嚴禁寫入任何明文密碼、Wi-Fi 金鑰、API Token 或私鑰；所有實機敏感參數一律透過 `.env`、`secrets.yaml`、`sticky_wifi_secrets.h`（皆列入 `.gitignore`）與裝置內部 NVS 注入。

---

## 1. 專案概述與核心目標

本專案將 **Seeed Studio reTerminal Sticky** 深度客製化，並與既有 **Raspberry Pi（執行 Home Assistant、OpenClaw AI Agent、Caddy HTTPS 反代與股票／BLE／Webhook 服務）** 整合，打造一台兼具極致省電、高擴充性、零死鎖切換與流暢手感的隨身多模態電子紙終端：

1. **BLE 省電看板 ＋ CH343P USB 副屏雙模（`ota_0`，預設開機，`4.00 MB`）**：

* **看板模式**：100% 滿版時鐘、SHT40 室內溫濕度（含插電充電熱補償）、最新通知／AI 書摘摘要，以及個人化 12 檔台股 3 頁輪播（`13:38` 收盤全刷定格、夜間依美東時區自動切換美股／匯率；開盤外出失聯 BLE 時啟動 Burst Wi-Fi 補抓報價）。支援 **LSM6DS3TR-C (`GPIO7`) 輕敲機身兩下喚醒**（插電模式或手動設定開啟）與**短按 `GPIO4` 零刷新直通 `ota_1` 語音收音（Fast-PTT）**。
* **USB 副屏模式**：透過板載 CH343P 連接電腦／樹莓派並於 `UART0` (`921600 bps`) 收到有效 `"STKY"` 封包時，自動暫停看板並切換為 `800×480`（1-bit 黑白 / 4 灰階 zlib 壓縮）外接副屏，同步回傳觸控、按鍵與 **IMU 橫直向重力方向**；拔線或逾時無串流即自動恢復看板或深睡。

2. **Wi-Fi 即時 AI 語音與家電控制終端（`ota_1`，`4.81 MB`）**：

* 基於 **ESPHome `2026.7+`**（實測 `2026.11.1`），啟用 `seeed-reterminal-sticky-gray4` 搭配 `monochrome_partial_updates: true` 混合局刷。接收 `ota_0` 的 Fast-PTT 意圖時，開機連上 HA 即雙短嗶直接啟動收音（STT → OpenClaw → TTS），由家中喇叭播報並透過 `show_followup` 局刷文字摘要；同時提供家電 2×3 即時控制頁與設備狀態頁。

3. **繁體中文電子書 ＋ 離線佇列 AI 讀書筆記（`ota_2`，`7.00 MB`）**：

* 鎖定 CJK 排版優化之 **`0x1abin/crossmux`**（CrossPoint 分支）為基底，搭配預轉檔 **`.cpfont`** 繁中字庫達成極速翻頁，平時無線全關閱讀 `.epub` / `.txt` / `.xtc` / `.xtch`。短按 `GPIO4`（或**雙擊**右上熱區防誤觸）透過 **8MB PSRAM** 零阻塞錄音（最長 60 秒 ≈ 1.92MB，夜間自動靜音改用視覺進度條），錄畢連同書名／章節／當頁文字透過 **HTTPS** 批次上傳至 OpenClaw／Nextcloud Webhook，離線則落盤至 SD 卡 `/notes/queue/`，成功後歸檔至 `/notes/archive/` 並更新摘要給 `ota_0`。

> **分區架構設計原則**：將原輕量 USB 副屏併入 `ota_0`，採 **Tri-Boot 非對稱 3 分區（`4.00MB + 4.81MB + 7.00MB`）**。所有 App 分區與 `coredump` **100% 嚴格落於前 16MB（`0x000000..0x1000000`）內**，徹底消除跨 16MB 4-byte SPI 定址迴繞風險，同時給予 ESPHome 語音字庫（`4.81MB`）與電子書系統（`7.00MB`）充裕成長空間；後半段 16MB 獨立作為 `storage` LittleFS 資料區。

---

## 2. 已驗證硬體規格與腳位基準（單一真理來源：`sticky_board.h`）

### 2.1 核心規格與後端環境

| 項目                         | 實際硬體與系統配置                                                                                                                                                                     | 專案應用與 Agent 開發強制前提                                                                                                                                      |
| ---------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| **主控與記憶體**       | **ESP32-S3R8**（512KB SRAM / 8MB Octal PSRAM）＋ **32MB QSPI Flash**（`W25Q256JVEIQ` / `ZB25Q256A`）                                                                   | 三系統皆須啟用 Octal PSRAM 與 `32MB` Flash 設定；PSRAM 供字型快取、灰階解壓與 `ota_2` 1.92MB 無斷音錄音緩衝。                                                  |
| **顯示與觸控**         | 3.97 吋 `800×480` 4 灰階電子紙（SSD1677/SSD2677）＋ **GT911 電容觸控**                                                                                                        | 100% 滿版無常駐狀態列；GT911 依框架獨立校正對映至 `480×800` 直向座標（ESPHome：`800 - touch.y`；ESP-IDF：`outX = 479 - phyY, outY = phyX`）。               |
| **USB-C 與除錯通道**   | 獨立 **CH343P** USB 轉 `UART0` 晶片（`1a86:55d3`, `TX:43, RX:44`, DTR#/RTS# 自動下載）                                                                                     | **與 PDM 麥克風（GPIO19/20）硬體完全獨立**；開機最早期釋放 GPIO19/20 不會中斷 USB 燒錄或 `UART0` Log，**禁止**加入開機等待延遲。                     |
| **電源鎖存與插電偵測** | 750mAh 鋰電池、`BQ25616` 充電、`TPS631000` 升降壓、`74AHC1G79GW` 硬體電源鎖存、4 組 `TPS22916` 負載開關                                                                        | **Dock Mode 一律以 `GPIO9 (PWR_IN_VOLT >= 1000mV)` 為主判**（接 USB 實測約 `2437mV`），解決滿電 top-off 充電電流歸零誤判；**嚴禁使用 `if (Serial)**`。 |
| **內建感測器與回饋**   | **PCF8563** RTC（`0x51`）、**BQ27220** 電量計（`0x55`）、**SHT40** 溫濕度（`0x44`）、**LSM6DS3TR-C** IMU（`0x6A`, `INT=7`）、**GPIO48** 蜂鳴器 | RTC 精準喚醒、IMU 硬體雙擊深睡喚醒與副屏旋轉偵測、SHT40 插電溫升補償、長短按分級蜂鳴器聽覺回饋。                                                                   |
| **外部高速儲存**       | 高速 **16GB+ MicroSD 卡**（強制使用 **MBR + FAT32**，配置單位 32KB；禁用 exFAT）                                                                                           | **僅供純 C++ 系統（`ota_0`、`ota_2`）按需安全掛載**；`ota_0` 每分鐘純鐘面喚醒不上電 `GPIO10`；`ota_1` 嚴禁掛載 SD 卡。                             |
| **後端主機**           | Raspberry Pi（Home Assistant、OpenClaw、Python 股票／BLE／Webhook 服務、Caddy HTTPS 反代）                                                                                             | 經 `/dev/ttyACM0` 刷機與串流副屏；內外網統一透過 Caddy `:${STICKY_CADDY_PORT}` 與私有 Root CA 提供 TLS 加密。                                                  |

### 2.2 驗證腳位與 I²C 位址總表

| 功能模組                 | 晶片 / 介面                      | 已驗證 GPIO 與位址                                                                       | 強制防坑與深睡隔離規範                                                                                                                                                                  |
| ------------------------ | -------------------------------- | ---------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **電源鎖存與充電** | `74AHC1G79GW` ＋ `BQ25616`   | `PWR_HOLD=45`, `PWR_LOCK=46`, `EN_BAT_CHGn=39` (LOW 充電), `PWR_IN_VOLT=9` (ADC) | 深睡必須 `gpio_hold_en` 鎖住 `45=HIGH`、`46=HIGH`、`39=LOW`；開機最早期必須呼叫 `releaseAllGpioHolds()`。                                                                     |
| **電子紙面板**     | SSD1677 / SSD2677 (`SPI2`)     | `SCK=13, MOSI=14, MISO=12, CS=15, DC=16, RST=17, BUSY=18, EP_PWR_EN=47`                | 與 MicroSD 共用 SPI2；深睡先送 EPD deep sleep 指令，再鎖 `47=LOW` 與 `17=LOW` 防電流反灌。                                                                                          |
| **MicroSD 卡槽**   | `SPI2` 共用 ＋ `TPS22916`    | `SCK=13, MOSI=14, MISO=12, SD_CS=8, SD_PWR_EN=10, CD_DET=11`                           | 深睡隔離 `GPIO8`、`GPIO11` 並拉低 `GPIO10`；掛載前須先拉高 `EPD_CS=15`（`deselectSpiSlaves()`），寫檔期間禁止刷新電子紙。                                                     |
| **電容觸控**       | GT911 (`I2C1` @ `100kHz`)    | `SCL=2, SDA=3, INT=21, RST=41, TOUCH_EN=42`（位址 `0x5D`）                           | 深睡拉低 `GPIO42` 斷電；`ota_0` 定時鐘面／報價背景喚醒不上電此軌。                                                                                                                  |
| **PDM 麥克風**     | `MSM261DDB020` ＋ `TPS22916` | `CLK=19, DATA=20, PDM_EN=38`                                                           | 深睡醒來 IOMUX 會把 `19/20` 歸還 USB-JTAG；`ota_1` 開機（`priority: 800`）與 `ota_2` 錄音前須呼叫 `release_usb_jtag_pins()` 並將 `GPIO38` 拉低 `150ms` 後再拉高清潔重置。 |
| **感測器匯流排**   | `I2C0` 共用（`400kHz`）      | `SCL=0` (Strapping, 開機保持被動), `SDA=1`, `IMU_INT=7` (RTC GPIO)                 | `SHT40(0x44)` / `PCF8563(0x51)` / `BQ27220(0x55)` / `LSM6DS3TR-C(0x6A)`；`GPIO7` 支援 IMU 低功耗雙擊 `EXT1` 喚醒。                                                          |
| **按鍵與蜂鳴器**   | 實體鍵 ＋ LEDC PWM               | `OK/AI=4, UP=5, DOWN=6, RESET=CHIP_PU, BUZZER=48`                                      | `4/5/6/7` 皆為 RTC GPIO；**開機同時按住 `UP(5)+DOWN(6)` 強制逃生回 `ota_0`**；無外部 `GPIO0` 按鍵。                                                                       |
| **USB 序列埠**     | CH343P 轉 `UART0`              | `TX=43, RX=44`                                                                         | 穩定工作鮑率 **`921600 bps`**（zlib 單幀小於 15KB 約 0.15s，避免 2Mbps 無硬體流控溢位）。                                                                                       |

---

## 3. 32MB Flash 三系統非對稱分區架構與共用狀態交接

### 3.1 系統分流總覽

| 系統分區                       | 容量              | 技術基底                              | 無線／通訊策略                                                                             | SD 卡掛載                                  | 核心任務與省電機制                                                                                                                                                                       |
| ------------------------------ | ----------------- | ------------------------------------- | ------------------------------------------------------------------------------------------ | ------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **`ota_0`** *(預設)* | **4.00 MB** | ESP-IDF / FreeInk + NimBLE + UART0    | 看板：**BLE Peripheral** ＋ 開盤失聯 Burst Wi-Fi；副屏：**UART0 (`921600`)** | 按需短暫掛載（60s 鐘面喚醒不上電）         | 滿版時鐘、SHT40（含熱補償）、12 檔台股 3 頁（夜間美股替換）、IMU 雙擊喚醒、Fast-PTT 直通 `ota_1`；收 `"STKY"` 切副屏並回傳觸控／旋轉。                                               |
| **`ota_1`**            | **4.81 MB** | ESPHome `2026.7+` (`2026.11.1`)   | 2.4GHz Wi-Fi（Noise 加密 API ＋ 多組熱點 ＋ 可逆式 Captive Portal）                        | **否（嚴禁掛載）**                   | 支援 Fast-PTT 開機即錄音 → HA Assist → 家中喇叭播音 ＋ `show_followup` 混合局刷摘要；頁 1 家電 2×3 控制；頁 2 狀態與釘選；純電池閒置自動退回 `ota_0`。                            |
| **`ota_2`**            | **7.00 MB** | `0x1abin/crossmux` (CrossPoint CJK) | 平時全關；傳筆記暫開 Wi-Fi 走 **HTTPS**（私有 Root CA 鎖定）                         | **是（主儲存，`.cpfont` 與佇列）** | 閱讀 EPUB / TXT / `.xtc` / `.xtch`；短按 `GPIO4` 或雙擊右上啟動 **PSRAM 60s 錄音**（夜間自動靜音），攜帶書名章節上下文上傳或存 `/notes/queue/`，成功歸檔並同步 `ota_0`。 |

### 3.2 最佳化分割表（`config/partitions.csv`）

所有 App 分區與 `coredump` 均採 64KB (`0x10000`) 對齊，且**完全收斂於前 16MB (`0x000000..0x1000000`) 內**；後半段 16MB 完整配置給 `storage`：

```csv
# Seeed Studio reTerminal Sticky (ESP32-S3R8, 32MB QSPI Flash + 8MB Octal PSRAM)
# Final Tri-Boot Asymmetric Partition Table (All Apps + Coredump strictly <= 16MB)
# Name,   Type, SubType,  Offset,     Size,       Flags
nvs,      data, nvs,      0x9000,     0x6000,
otadata,  data, ota,      0xf000,     0x2000,
phy_init, data, phy,      0x11000,    0x1000,
ota_0,    app,  ota_0,    0x20000,    0x400000,
ota_1,    app,  ota_1,    0x420000,   0x4D0000,
ota_2,    app,  ota_2,    0x8F0000,   0x700000,
coredump, data, coredump, 0xFF0000,   0x10000,
storage,  data, littlefs, 0x1000000,  0x1000000,
```

### 3.3 三系統編譯期 Flash／PSRAM 強制設定與跨分區意圖交接（`sticky_multiboot.h`）

1. **三系統統一硬體參數**：

* **ESP-IDF (`ota_0`) / PlatformIO (`ota_2`)**：與原廠 `ESP-IDF v5.4` Bootloader 及 `ota_1` 一致，統一設定 `flash_size = 32MB`、`flash_mode = dio`（**禁止混用 `QIO`，避免與 `DIO` Bootloader 衝突**）、`80MHz`、`Octal PSRAM 8MB (dio_opi)`。
* **ESPHome (`ota_1`)**：`esp32:` 區塊指定 `flash_size: 32MB`、`flash_mode: dio`，載入自訂 `partitions.csv`，並設定 `psram: { mode: octal, speed: 80MHz }`。

2. **NVS 跨分區啟動意圖交接（Namespace: `sticky_boot`）**：

* `boot_intent` (`uint8_t`)：`0 = NORMAL`（一般切換，開機渲染首頁）、`1 = PTT_FAST_START`（由 `ota_0` 短按 `GPIO4` 觸發，`ota_0` **不刷新電子紙**直接蜂鳴一聲低音 `800Hz 40ms` 重啟進 `ota_1`；`ota_1` 讀取後立即歸零旗標，於 Wi-Fi 與 HA API 連線就緒後發出雙短高音 `1600Hz 40ms×2` 並自動呼叫 `voice_assistant.start`，省去二次按鍵與過場閃爍）。
* **硬體逃生艙（Boot Escape Hatch）**：`ota_1` 與 `ota_2` 在開機最早期檢查若 `GPIO5 (UP) == LOW && GPIO6 (DOWN) == LOW` 持續 `300ms`，無條件呼叫 `esp_ota_set_boot_partition(ota_0)` 並重啟，確保任一子系統設定錯誤或卡死時皆可純硬體救回預設系統。

---

## 4. SD 卡標準化目錄結構（強制 MBR + FAT32, 32KB 配置單位）

```text
SD_ROOT/
├── .crosspoint/                 # [禁止誤刪] CrossMux 系統隱藏快取（EPUB 章節索引、閱讀進度、書籤）
├── sticky/                      # 跨系統共用非機密設定與狀態橋接
│   ├── ota0_config.json         # ota_0 偏好（輪播秒數、預設頁、IMU 雙擊開關、夜間靜音時段）
│   ├── notice_latest.json       # ota_2 AI 筆記摘要同步通知（ota_0 喚醒或切回時讀取顯示）
│   ├── usb_standby.bin          # ota_0 USB 副屏待機自訂 1-bit 畫面 (48000 bytes)
│   └── wifi_profiles.json       # (選用) 額外非主用熱點清單供 Burst Sync 備援
├── notes/
│   ├── queue/                   # 離線待傳語音筆記（note_<epoch>.wav + note_<epoch>.json）
│   └── archive/                 # 已成功上傳之歷史筆記備份（自動保留最近 50 筆，超額自動清理最舊檔）
├── fonts/
│   ├── NotoSansTC/              # FreeType CFF 繁體黑體（NotoSansTC-Regular/Bold.otf）
│   ├── NotoSerifTC/             # FreeType CFF 繁體宋體（NotoSerifTC-Regular/Bold.otf）
│   ├── *.cpfont                 # (選用) 預轉檔點陣字庫（如 NotoSansTC.cpfont / LXGWWenKaiTC.cpfont）
│   └── fallback/                # 罕用字補充字型目錄
├── Books/                       # UTF-8 .epub / .txt 小說與 480×800 .xtch/.xtc 圖文書
└── logs/                        # 僅於手動除錯模式或異常錯誤時寫入之離線日誌
```

---

## 5. 各系統詳細規格與核心設計

### 5.1 `ota_0`（預設系統）：BLE 看板 ＋ CH343P 副屏雙模

* **硬體初始化、IMU 雙擊喚醒與 SHT40 熱補償**：
* 開機最早期執行 `checkBootRecovery()`（解除所有 GPIO Hold、拉高 `EPD_CS=15` 與 `SD_CS=8` 釋放 SPI2）。
* 以 `GPIO9` ADC（`>= 1000mV`）判定 USB 插電（Dock Mode）；透過 `BQ27220 (0x55)` 監控電壓／電流／百分比（低於 `15%` 顯示低電量圖示並停用自動 Wi-Fi 同步）。
* **SHT40 充電溫升補償**：當 `GPIO9 >= 1000mV` 或 `BQ27220` 充電電流大於 `50mA` 持續超過 3 分鐘時，UI 溫度旁顯示微小插電標記 `⚡`，並依實測曲線套用 `-1.8°C` 軟體線性補償（原始值同步保留於內部結構）。
* **IMU 輕敲兩下喚醒（Double-Tap Wake，省電條件式啟用）**：由於 `LSM6DS3TR-C (0x6A)` 在 `416Hz` 雙擊偵測模式下本身耗電約數百 µA～1.2mA（高於深睡本體數十 µA），且強力磁鐵吸附桌面時易誤觸；因此**僅在 `GPIO9` 插電（Dock Mode）或使用者於 `ota0_config.json` 明確開啟 `imu_tap_wake: true` 時**，才將 IMU 設為 `416Hz` 雙擊中斷路由至 `INT1 (GPIO7)` 並納入 `EXT1` 喚醒；**純電池日常預設關閉以確保微安培級極致續航**。
* **BLE 被動同步 ＋ 外出 Burst Wi-Fi 備援**：
* Sticky 作為 **BLE Peripheral** 廣播 Service UUID 與 `"reTerminal-Sticky"`；樹莓派 `sticky_ble_publisher.py`（`bleak`）偵測喚醒後於 6 秒內寫入時間、台股／美股報價與通知，最後送出 `{"t":"sync_done"}` 讓板端立即進入深睡。
* **外出 Burst Wi-Fi**：僅於 **台股交易日 `08:55–13:40**` 且超過 15 分鐘未收到 BLE 同步時，短暫開啟 Wi-Fi 呼叫 `GET https://${STICKY_DOMAIN}:${STICKY_CADDY_PORT}/sticky-ble-sync`（指數退避 `15m → 30m → 60m`）取回報價後即刻關閉 Wi-Fi。
* **自訂 3 頁股票看板 ＋ `13:38` 收盤全刷定格 ＋ 美東時區夜間切換**：
* 清單集中管理於 `config/stocks.json`（預設提供 [stocks.example.json](../config/stocks.example.json) 公開基準範例：**第 1 頁大盤核心指數／ETF**、**第 2 頁大型權值與金融股**、**第 3 頁全球焦點指標**），開發者無須重編韌體即可自由替換標的。
* **收盤乾淨定格**：交易日 **`13:38`** 執行當日最後一次收盤同步（涵蓋 `13:33–13:35` 最後一盤撮合與加權指數修正），強制以 **`FULL_REFRESH` 全刷消除殘影並定格於第 1 頁**。
* **夜間美股／匯率動態切換**：後端 `sticky_stock_feed.py` 以 `zoneinfo("America/New_York")` 自動判斷美股夏令／冬令開盤時段及台股盤前 `08:30–08:55`，動態替換第 3 頁為 `us_night_page`（預設 **NVDA**、**USD/TWD**、**TSM**、**QQQ**）。
* **盤中抗殘影策略**：插電（`GPIO9`）時依設定自動輪播，每累計 20 次局刷穿插 1 次 `HALF_REFRESH`；純電池時不自動頻繁翻頁（每 5 分鐘喚醒更新當頁數值，手動按 `UP/DOWN` 或輕敲兩下喚頁）。
* **CH343P 高速 UART0 副屏雙模狀態機**：
* 插電或互動待機期間開啟 `UART0 @ 921600 bps` 監聽 `"STKY"` 魔術幀頭：
* 收到 `CMD_PING` / `CMD_BW_ZLIB` / `CMD_GRAY4_ZLIB` 立即切入 **USB 副屏活躍態**（暫停看板排程、拉升 CPU 至 `240MHz` 解壓渲染，透過 `EVNT` 封包即時回傳觸控座標、實體鍵與 **IMU 橫直向方向碼 `0/90/180/270**`）。
* 15 秒無幀封包自動降頻 `80MHz` 節能；逾 30 秒無心跳或收到 `CMD_EXIT` 自動恢復看板畫面；拔線（`GPIO9 < 1000mV`）滿 5 分鐘無操作自動深睡。

### 5.2 `ota_1`：Wi-Fi 即時語音與家控終端（ESPHome `4.81 MB`）

* **純淨無 SD 卡、混合局刷抗閃爍**：
* 不掛載 SD 卡（`GPIO10` 保持 LOW、`GPIO8` 拉高隔離）；顯示驅動採用 `model: seeed-reterminal-sticky-gray4`，**強制加上 `monochrome_partial_updates: true` 與 `full_update_every: 30`**（已通過 ESPHome `2026.11.1` `esphome config` 與實機編譯驗證），確保語音狀態更新與家電開關切換皆為毫秒級無黑閃局刷，僅每 30 次更新執行一次灰階全刷清殘影。
* **開機零延遲麥克風釋放與 Fast-PTT 接棒**：
* `on_boot (priority: 800)` 執行 `release_usb_jtag_pins()` 並將 `GPIO38` 拉低 `150ms` 清潔重置；`priority: 600` 拉高 `PWR_HOLD(45)`、`PWR_LOCK(46)`、`TOUCH_EN(42)` 與 `PDM_EN(38)`。
* 當 HA API 連線就緒且檢查到 NVS `boot_intent == PTT_FAST_START` 時，清除旗標、蜂鳴器發出雙短高音提示，**不等待螢幕刷新即直接啟動 `voice_assistant.start`**，達成跨系統無縫開口對話。
* **3 分頁極簡家控介面**：
* **頁 0（語音對話）**：HA Assist 狀態、UTF-8 安全截斷雙向字幕、`show_followup` 長文摘要（支援 `UP/DOWN` 捲動）、計時器防休眠帳本（有倒數計時器時阻止退回深睡，到期連嗶三聲）。
* **頁 1（2×3 家電控制）**：6 宮格常用燈具／空調／風扇卡片，透過防抖 `on_value` 局刷同步真實狀態。
* **頁 2（環境與系統維護）**：`GPIO9` 插電狀態、`BQ27220` 電量／電流、`SHT40` 溫濕度、戶外天氣、`stay_awake` 遠端 OTA 釘選狀態與可逆式 Captive Portal 配網開關。
* **智慧退回保護**：純電池且非通話／非計時器／非 `stay_awake` 釘選／非 AP 配網下，頁 0 閒置 `60s`、頁 1/2 閒置 `120s`（電量低於 `15%` 縮短為 `30s`）自動設定下次開機為 `ota_0` 並重啟歸位；插電（`GPIO9`）期間常駐不退回。

### 5.3 `ota_2`：繁中電子書 ＋ PSRAM 錄音／SD 佇列 AI 筆記（`7.00 MB`）

* **CrossMux 繁中排版與字型效能**：
* 以 `0x1abin/crossmux` Sticky 目標分支編譯，預設載入 `/fonts/NotoSansTC.cpfont` 或 `LXGWWenKaiTC.cpfont`，將 PSRAM 峰值佔用壓低，確保保留連續 **2MB 以上 PSRAM** 供語音筆記緩衝。
* **防誤觸、夜間靜音與零 SPI 衝突錄音流程**：

1. **啟動錄音**：閱讀頁**短按實體鍵 `GPIO4**`（或**雙擊右上角 `[376..479, 0..88]**`，避免單手持握大拇指單擊誤觸）。
2. **回饋與預刷**：若非夜間靜音時段（預設 `22:00–07:00` 或選單手動靜音），`GPIO48` 短嗶一聲；先完成頂部 28px 狀態條局刷 `● 錄音中 00:60 [點右上 ■ 或按 OK 結束]`（靜音模式加繪 6px 反黑進度外框），等待 `EP_BUSY(18)` 閒置後鎖定畫面不重繪。
3. **PSRAM 純記憶體收音**：呼叫 `release_usb_jtag_pins()` 並清潔重置 `GPIO38`，以 `16kHz / 16-bit / Mono` 全程寫入預配置的 **PSRAM 緩衝區（上限 60 秒 = `1,920,000 bytes` + 44 bytes WAV Header）**，錄音期間 **100% 不存取 SPI2（電子紙與 SD 卡全靜止）**，徹底根絕寫卡電流突波造成的破音與花屏。
4. **結束與帶上下文封裝**：再短按 `GPIO4` 或**單擊**右上 `■ 結束` 停止錄音（非靜音模式短嗶兩聲），關閉 `GPIO38` 麥克風電源。連同當前閱讀上下文封裝 Metadata JSON：

```json
{
  "note_id": "note_1795670400",
  "recorded_at": "2026-11-26T13:20:00+08:00",
  "duration_sec": 18.4,
  "book_file": "Books/原子習慣.epub",
  "book_title": "原子習慣",
  "chapter_title": "第 4 章：那個看起來不對勁的男人",
  "reading_progress_pct": 34.5,
  "current_page_text": "行為改變的過程始於覺察..."
}
```

*（註：若閱讀 `.xtc` / `.xtch` 純圖文書，`current_page_text` 填為 `null`，其餘書名與頁碼進度照常附帶。）*
5. **落盤佇列與 HTTPS 歸檔閉環**：優先透過 `ScopedSdMount` 安全寫入 `/notes/queue/note_<epoch>.wav` 與 `.json` 確保資料零遺失；若使用者開啟「錄畢即傳」或於 `•••` 選單點擊「一鍵補傳（顯示待傳 N 筆）」，暫開 Wi-Fi 以 **HTTPS（鎖定私有 Root CA + Bearer Token）** POST 至 OpenClaw Webhook，收到 `HTTP 200` 與 AI 摘要回傳後，將原檔移入 `/notes/archive/`（超過 50 筆自動淘汰最舊檔）並寫入 `/sticky/notice_latest.json` 供 `ota_0` 看板顯示。

---

## 6. 極簡 UI/UX 與跨系統互動規範

1. **100% 滿版無常駐狀態列**：三系統全面禁止常駐頂部狀態列或底部導覽列；電量百分比、Wi-Fi／BLE 狀態、待傳筆記筆數僅於展開 `•••` 系統選單時呈現。
2. **分級長按聽覺回饋（防止電子紙延遲導致誤斷電）**：

* 由於電子紙局刷需 `300ms–600ms` 顯影，**按住 `GPIO4` 滿 `600ms` 的當下（不必等放開）**，蜂鳴器必須立即發出 **`20ms` 清脆短音（`2000Hz`）**，提示「已達選單門檻」：**於 `600ms–3499ms` 內放開**才執行並鎖定展開 `•••` 選單；**若持續按住不放**，於 `3000ms` 連嗶三聲預警，滿 **`>= 3500ms`** 則直接升級為安全關機／深睡（不先重繪選單），徹底防止長按過頭或兩段狀態互撞。

3. **無衝突實體按鍵、IMU 與觸控映射總表**：

| 操作方式                                       | `ota_0`（BLE 看板 / USB 副屏）                                    | `ota_1`（Wi-Fi 語音與家控）                                       | `ota_2`（CrossMux 繁中電子書）                                                |
| ---------------------------------------------- | ------------------------------------------------------------------- | ------------------------------------------------------------------- | ------------------------------------------------------------------------------- |
| **`UP (5)` / `DOWN (6)`**            | 切換時鐘與台股 1～3 頁（副屏模式回傳按鍵碼）                        | 捲動長回覆／邊界切換頁 0↔1↔2                                      | 上一頁 / 下一頁（零誤觸主力翻頁）                                               |
| **短按 `OK/AI (4)`**                   | **Fast-PTT**：寫入意圖、不刷屏直通 `ota_1` 立即收音         | 啟動／取消語音收音                                                  | **開始／結束 PSRAM AI 語音筆記**                                          |
| **按住 `OK/AI (4)` 達 `600ms` 放開** | **即刻短嗶 1 聲 → 放開展開 `•••` 三系統切換與休眠選單** | **即刻短嗶 1 聲 → 放開展開 `•••` 三系統切換與休眠選單** | **即刻短嗶 1 聲 → 放開展開 `•••` 選單（含分區切換與待傳筆記補傳）** |
| **持續按住 `OK/AI (4)` 達 `3500ms`** | `3000ms` 連嗶 3 聲預警 → 滿 `3500ms` 直接儲存狀態並安全深睡    | `3000ms` 連嗶 3 聲預警 → 滿 `3500ms` 退回 `ota_0` 並安全深睡 | `3000ms` 連嗶 3 聲預警 → 滿 `3500ms` 儲存進度並安全深睡                    |
| **開機同按 `UP(5) + DOWN(6)`**         | 保持 `ota_0` 並重置副屏狀態                                       | **硬體逃生艙**：強制切回 `ota_0` 重啟                       | **硬體逃生艙**：強制切回 `ota_0` 重啟                                   |
| **機身輕敲兩下 (`IMU GPIO7`)**         | 深睡喚醒並切換下一頁看板／刷新報價（插電或手動開啟時啟用）          | （停用，避免收音震動干擾）                                          | （選用）傾斜或輕敲翻頁                                                          |
| **觸控熱區 (`480×800`)**              | 點時間戳手動同步；右上開選單（副屏模式**三擊右上**開選單）    | 底部語音大鈕／家電 2×3 卡片／右上 `•••`                       | 左右翻頁／**雙擊右上開始錄音**、單擊右上 `■` 結束／首頁右上 `•••` |

---

## 7. Agent 分階段執行與驗收路線圖（Execution Checklist）

Agent 請嚴格依循以下 4 個階段順序執行，每完成一階段須通過對應之驗收基準（DoD）方可進入下一階段：

### Phase 1：共用底層標頭、最佳化分區表與 SD 卡環境建置

* [X] **Task 1.1**：更新 `config/partitions.csv` 為本計畫書 `3.2` 節之 `4.00MB + 4.81MB + 7.00MB`（含 `0xFF0000` `coredump` 與 `0x1000000` `storage`）配置，編譯產出 `partitions.bin` 與預設指向 `ota_0` 之 `otadata_initial.bin`（並於 `scripts/flash_phase1_init.sh` 同步重刷 `0x0` `DIO / 80MHz` `bootloader.bin` 確保與三個 `ota` 分區標頭 100% 對齊）。
* [X] **Task 1.2**：擴充既有 `firmware/common/sticky_board.h`、`sticky_imu.h` 與 `sticky_multiboot.h`（維持單一實作，不重複造函式）：

* 擴充 `releaseAllGpioHolds()`、`enterSafeDeepSleep(wakeupMask, timerUs)`（內建 **`waitForWakeButtonsRelease()` 等待 `GPIO4` 回到 `HIGH` 穩定 `50ms`、附 `3s` 逾時保護**，並可選納入 `GPIO7` IMU 喚醒遮罩），沿用 `isVbusAdcPresent()`（`GPIO9 >= 1000mV`）。
* 保留並強化開機早期 `checkBootRecovery()`（`GPIO5 + GPIO6` 同按 300ms 強制逃生回 `ota_0`）。
* 新增 NVS `sticky_boot` 命名空間之 `boot_intent`（`NORMAL` / `PTT_FAST_START`）讀寫 API，以及 `GPIO4` `600ms / 3000ms / 3500ms` 雙段聽覺提示偵測器 `OkHoldTracker`。

* [X] **Task 1.3**：準備 FAT32（MBR, 32KB cluster）MicroSD 卡目錄結構腳本 `scripts/prepare_sd_card.py`（含 `/.crosspoint/`、`/sticky/`、`/notes/queue/`、`/notes/archive/`、`/fonts/`、`/Books/`、`/logs/`）。

* **驗收基準**：於樹莓派執行 `bash scripts/flash_phase1_init.sh /dev/ttyACM0` 同步刷入 `0x0` `DIO / 80MHz` Bootloader、`0x8000` `partitions.bin` 與 `0xf000` `otadata_initial.bin`，驗證 32MB Flash 讀寫無誤，無任何明文機密進入 Git 追蹤。

### Phase 2：`ota_1`（ESPHome `4.81MB`）與 Fast-PTT 語音家控驗證

* [X] **Task 2.1**：更新 `firmware/ota_1_voice/ota_1_voice.yaml`，指定自訂 `../../config/partitions.csv`、`flash_size: 32MB`、`flash_mode: dio`、Octal PSRAM，顯示模型設為 `seeed-reterminal-sticky-gray4` 並啟用 `monochrome_partial_updates: true` 與 `full_update_every: 30`。
* [X] **Task 2.2**：確認 `on_boot (priority: 800)` 執行 `release_usb_jtag_pins()` 與 `GPIO38` 150ms 低電位重置；加入讀取 `boot_intent == PTT_FAST_START` 後於 HA API 就緒時雙短嗶直接觸發 `voice_assistant.start` 之自動化邏輯，並確保 `GPIO10` 全程為 LOW、`GPIO8` 為 HIGH（不碰 SD 卡）。
* [X] **Task 2.3**：於樹莓派編譯產出 `reterminal-sticky.bin`（實測 `1,985,456 / 5,046,272 B`，`39.3%`）並燒錄至 `0x420000`，完成 `aioesphomeapi` 與 HA `noise_psk` 加密連線驗證。

* **驗收基準**：實測語音收音正常（深睡喚醒後麥克風不失聲）、`show_followup` 與家電 2×3 狀態切換為快速無黑閃局刷、純電池閒置 `60s` 可正確寫入 `otadata` 退回 `ota_0`。

### Phase 3：`ota_2`（CrossMux `7.00MB`）繁中閱讀與 PSRAM 語音筆記佇列驗證

* [X] **Task 3.1**：更新 `firmware/ota_2_crosspoint_custom/`（`7.00MB` 上限、`board_build.app_partition_name = ota_2`、`DIO` 模式、`4` 列選單）整合 `sticky_multiboot.h` 與 `GPIO4` `600ms / 3000ms / 3500ms` 兩段式長按（含 `50ms` 放鍵防彈跳深睡）。
* [X] **Task 3.2**：實作 PSRAM 60 秒錄音模組（短按 `GPIO4` 或雙擊右上啟動、夜間時段自動靜音改繪 6px 進度外框、錄音期間零 SPI2 存取），錄畢將 `.wav` 與含書名／章節／當頁文字（`.xtch` 為 `null`）之 `.json` 優先寫入 `/notes/queue/`。
* [X] **Task 3.3**：實作 HTTPS（私有 Root CA + Bearer Token）上傳至 OpenClaw Webhook、成功搬移 `/notes/archive/`（保留最近 50 筆）、更新 `/sticky/notice_latest.json` 與選單「一鍵補傳」功能；編譯燒錄至 `0x8F0000`（實測 `5,554,016 / 7,340,032 B`，`75.7%`）開機驗證通過（實體長時 60s 錄音／斷網補傳實測待人工手持操作驗收）。

* **驗收基準**：連續錄音 60 秒音質清晰無破音且電子紙無花屏；斷網錄音 3 筆後開網點選「一鍵補傳」可全數成功歸檔並寫入最新摘要。

### Phase 4：`ota_0` 雙模整併（BLE 看板 ＋ USB 副屏）、IMU 喚醒與全機聯調

* [X] **Task 4.1**：將 `STKY/EVNT` `921600 bps` 滑動幀頭同步、zlib 解壓與觸控／按鍵／IMU 旋轉回傳模組整併入 `ota_0`（`0x20000`, 實測 `2,466,176 / 4,194,304 B`, `58.8%`），移除舊版獨立分區目錄，完成 `GPIO9` 插拔線與看板 ↔ 副屏自動切換狀態機。
* [X] **Task 4.2**：實作 `ota_0` SHT40 插電 `-1.8°C` 熱補償（`⚡` 標記）、`LSM6DS3TR-C (GPIO7)` 條件式雙擊 `EXT1` 喚醒（預設插電或手動開啟）、短按 `GPIO4` 不刷屏 Fast-PTT 直通 `ota_1`，以及讀取 `/sticky/notice_latest.json` 呈現書摘通知與 HA 遙控換頁。
* [X] **Task 4.3**：更新樹莓派 `pi_services/sticky_stock_feed.py`（`ZoneInfo("America/New_York")` 美股時段與 `13:38` 收盤 `FULL_REFRESH` 旗標）、`sticky_ble_publisher.py`、`sticky_notes_webhook.py`、`usb_display_host.py` 與 `config/ha_sticky_package.yaml`，完成 Caddy HTTPS / HA REST API / BLE 推送驗證（拔線純電池 24 小時續航壓測待上機紀錄）。

* **驗收基準**：`ota_0` 短按 `GPIO4` 至 `ota_1` 連網就緒並雙嗶開錄總延遲 `≤ 6–8` 秒（且零二次按鍵）；條件開啟 IMU 雙擊時深睡可穩定喚醒、預設純電池待機不誤喚；USB 插上跑副屏腳本即切外接螢幕、拔線自動回看板並於閒置後進入微安培級深睡。

---

## 8. 專案檔案結構與參考基準對應

* **分區、設定與 HA 套件**：`config/partitions.csv`、`config/stocks.example.json`、`config/ha_sticky_package.yaml`、`config/pi_services.env.example`、`config/secrets.yaml.example`、`config/sticky_wifi_secrets.h.example`、`firmware/ota_1_voice/ota_1_voice.yaml`、`systemd/caddy_sticky.snippet`
* **共用底層標頭（`firmware/common/`）**：
  * `sticky_board.h`（全機腳位、I²C 位址、夜間靜音預設、`isVbusAdcPresent()`、`deselectSpiSlaves()`、`isTwMarketHours()`）
  * `sticky_imu.h`（`LSM6DS3TR-C` `H_LACTIVE=1` 低電位脈衝雙擊 `EXT1` 喚醒與副屏旋轉碼）
  * `sticky_multiboot.h`（`ota_0/1/2` 分區切換、`releaseAllGpioHolds()`、`waitForWakeButtonsRelease()`、`enterSafeDeepSleep()`、`boot_intent` Fast-PTT 交接、`UP+DOWN` `checkBootRecovery()` 逃生艙、`GPIO4` `600ms / 3000ms / 3500ms` `OkHoldTracker`）
  * `sticky_sd_bridge.h`（`ota_0` 用 `ScopedSdMount` 安全掛載、`/sticky/` 與 `/notes/` 原子讀寫；`ota_2` 使用原生 `HalStorage` 共用同目錄）
  * `usb_jtag_release.h`（`GPIO19/20` IOMUX 脫離原生 USB-JTAG 與 `GPIO38` 麥克風電源清潔重置）
  * `sticky_utf8.h`（繁體中文 UTF-8 邊界安全截斷與解碼）
* **樹莓派後端與腳本（`pi_services/` + `scripts/`）**：`sticky_ble_publisher.py`、`sticky_stock_feed.py`、`usb_display_host.py`、`sticky_notes_webhook.py`、`flash_phase1_init.sh`、`flash_all.sh`、`gen_otadata.py`、`prepare_sd_card.py`
* **官方硬體與開源上游基準**：Seeed Studio reTerminal Sticky Hardware Overview & Schematic (`2026-06-05 Rev 01`)、`sira-fiinikkusu/reterminal-sticky-voice-companion`、`0x1abin/crossmux`、`crosspoint-reader/crosspoint-reader`
