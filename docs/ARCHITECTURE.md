# reTerminal Sticky 系統架構與腳本總表 (`v2.9.0` Tri-Boot)

> **適用裝置**：Seeed Studio reTerminal Sticky（`ESP32-S3R8` QFN56 rev v0.2, 32MB QSPI Flash `W25Q256JVEIQ`/`ZB25Q256A` / 8MB Octal PSRAM, 3.97" 800×480 SSD1677/SSD2677 4 灰階電子紙, GT911 觸控, LSM6DS3TR-C 6 軸 IMU, BQ25616 充電管理 + BQ27220 電量計, 750mAh 電池, CH343P USB-UART0）  
> **安全聲明**：本版本庫**不包含任何明文密碼、Token、私鑰或 TLS 憑證實值**；所有機密檔皆為 `.example` 範本。實機執行時，機密檔位於 `firmware/ota_1_voice/secrets.yaml`、`firmware/ota_2_config/sticky_wifi_secrets.h` 與 `pi_services/.env`（建議權限 `chmod 600`）。

---

## 一、硬體關鍵腳位與電源鎖存架構（對齊官方電路圖 `Rev 01`）

| 功能模組 | GPIO / 匯流排 | 強制防坑與深睡隔離規範 |
| :--- | :--- | :--- |
| **系統供電鎖存** | `GPIO45` (`PWR_HOLD`), `GPIO46` (`PWR_LOCK`) | 電池供電須維持 HIGH；深睡必須 `gpio_hold_en` 鎖 HIGH + `gpio_deep_sleep_hold_en()`；開機最早期呼叫 `releaseAllGpioHolds()`。 |
| **充電致能 (BQ25616)** | `GPIO39` (`EN_BAT_CHGn`, active LOW) | 維持 LOW 允許充電；深睡前鎖住 LOW。 |
| **USB 插電偵測 (Dock Mode)** | `GPIO9` (`PWR_IN_VOLT` ADC) | 接 USB 實測約 `2437mV`（`>= 1000mV` 判定插電）；解決滿電 top-off 電流歸零誤判；**嚴禁使用 `if (Serial)`**（CH343P UART0 恆回傳 `true`）。 |
| **實體按鍵與防彈跳深睡** | `GPIO4` (`OK/AI`), `GPIO5` (`UP`), `GPIO6` (`DOWN`) | Active-LOW RTC GPIO；開機同按 `UP+DOWN` 300ms 強制逃生回 `ota_0`；`800ms` 放開即時展開 `•••` 選單、`4200ms` 進深睡；掛載 `EXT1 (ANY_LOW)` 前執行 `waitForWakeButtonsRelease()`（`50ms` 穩定 HIGH + `3s` 逾時保護）。 |
| **電子紙 (SSD1677/2677 SPI2)** | `SCK=13`, `MOSI=14`, `MISO=12`, `CS=15`, `DC=16`, `RST=17`, `BUSY=18`, `EP_PWR_EN=47` | 與 MicroSD 共用 SPI2；`G3=0, G2=1, G1=2, G0=3` 4 灰階硬體線位元對齊；深睡先送 EPD deep sleep，再鎖 `GPIO47=LOW` 與 `GPIO17=LOW` 防止電流反灌。 |
| **MicroSD 卡槽（共用 SPI2）** | `SD_CS=8`, `SD_PWR_EN=10`, `CD_DET=11` | 掛載前先執行 `deselectSpiSlaves()` 拉高 `15/8`；重試斷電再上電採 `150ms–180ms` 延遲確保完全放電；`ota_1` 全程嚴禁開啟 `GPIO10`。 |
| **電容觸控 (GT911)** | `SCL=2`, `SDA=3`, `INT=21`, `RST=41`, `TOUCH_EN=42` (`0x5D`) | 深睡切斷 `GPIO42`；`ota_0` 定時鐘面／報價背景喚醒不開此軌。 |
| **感測器匯流排 (`I2C0`)** | `SCL=0`, `SDA=1`, `IMU_INT=7` (RTC GPIO) | `SHT40(0x44)`（含熱補償偏移）、`PCF8563(0x51)`（三系統統一儲存 UTC）、`BQ27220(0x55)`、`LSM6DS3TR-C(0x6A)`（`H_LACTIVE=1` 低電位脈衝雙擊喚醒與副屏重力旋轉）。 |
| **PDM 麥克風** | `CLK=19`, `DATA=20`, `PDM_EN=38` | 與 CH343P (`TX=43, RX=44`) 完全獨立；`ota_1` 開機與 `ota_2` 錄音前須執行 `release_usb_jtag_pins()` 並拉低 `GPIO38` `150ms` 清潔重置。 |
| **PWM 蜂鳴器** | `GPIO48` | `800ms` 單短音（`2000Hz 20ms`）、`3000ms` 三短音預警、Fast-PTT 低／高雙音、`ota_2` 夜間 `22:00–07:00` 自動靜音。 |

---

## 二、32MB Flash 三系統非對稱分區配置（`../config/partitions.csv`）

所有 App 分區與 `coredump` 嚴格落於前 16MB（`<= 0x1000000`），統一使用 `DIO / 80MHz`：

| 分區標籤 | Type / SubType | Offset | Size | 容量 | 系統角色與建置環境 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `nvs` | `data / nvs` | `0x009000` | `0x006000` | `24 KB` | Wi-Fi 憑證、`sticky_boot`（偏好／時區／語系）、`nimble_bond`、`ota_0` 報價與天氣快取 |
| `otadata` | `data / ota` | `0x00F000` | `0x002000` | `8 KB` | Tri-Boot 開機指標（[gen_otadata.py](../scripts/gen_otadata.py)） |
| `phy_init` | `data / phy` | `0x011000` | `0x001000` | `4 KB` | RF 校準資料 |
| **`ota_0`** | `app / ota_0` | `0x020000` | `0x400000` | **`4.00 MB`** | **BLE 看板（含 4G 相框腕錶）＋ CH343P USB 副屏 ＋ Web Studio**（[ota_0_ble_board/](../firmware/ota_0_ble_board)） |
| **`ota_1`** | `app / ota_1` | `0x420000` | `0x4D0000` | **`4.81 MB`** | **Wi-Fi 即時語音 ＋ 家電控制 2 層面板**（[ota_1_voice.yaml](../firmware/ota_1_voice/ota_1_voice.yaml)） |
| **`ota_2`** | `app / ota_2` | `0x8F0000` | `0x700000` | **`7.00 MB`** | **CrossMux 繁中電子書 ＋ 60s PSRAM 語音筆記**（[ota_2_crosspoint_custom/](../firmware/ota_2_crosspoint_custom)） |
| `coredump` | `data / coredump` | `0xFF0000` | `0x010000` | `64 KB` | 異常傾印區（剛好收斂於 `0x1000000` 16MB 邊界） |
| `storage` | `data / littlefs` | `0x1000000` | `0x1000000` | `16.00 MB` | 後半段獨立 LittleFS 儲存區 |

---

## 三、高速 MicroSD 卡標準化目錄（MBR + FAT32, 32KB 配置單位）

| SD 卡路徑 | 使用系統 | 用途與跨系統共用機制 |
| :--- | :--- | :--- |
| `/.crosspoint/` | `ota_2` | CrossMux 閱讀進度、書籤與章節索引快取 |
| `/sticky/ota0_config.json` | `ota_0` / `ota_2` | 跨系統偏好鏡像（輪播秒數、預設頁、`imu_tap_wake`、電源模式、夜間靜音） |
| `/sticky/notice_latest.json` | `ota_2` → `ota_0` | `ota_2` 錄音歸檔後寫入 AI 摘要，`ota_0` 喚醒／切回時顯示於看板通知卡 |
| `/sticky/usb_standby.bin` | `ota_0` | 選用自訂 `48,000B` 1-bit 副屏畫面（可由 `usb_display_host.py --export-standby` 匯出） |
| `/sticky/wifi_profiles.json` | `ota_2` → `ota_0` | 跨系統備援 Wi-Fi 熱點清單（供外出 Burst Sync 與筆記補傳共用） |
| `/sticky/sleep_custom.bin` | `ota_0` / `ota_1` / `ota_2` | 自訂 480×800 休眠圖檔（Web Studio 或 `set_sleep_image.py` 寫入） |
| `/sticky/photos/` | `ota_0` | 4 灰階相框腕錶相簿圖檔與輪播索引 |
| `/notes/queue/` | `ota_2` | 離線待傳語音筆記（`note_<epoch>_<ms>.wav` + `.json`，錄畢優先落盤防遺失） |
| `/notes/archive/` | `ota_2` | 已獲 `HTTP 200` 歸檔之歷史筆記備份（保留最近 50 筆） |
| `/fonts/` | `ota_2` | 預轉 `.cpfont` 及 [prepare_sd_card.py](../scripts/prepare_sd_card.py) 萃取之 `NotoSansTC/*.otf`、`NotoSerifTC/*.otf`、`/fonts/fallback/` |
| `/Books/` | `ota_2` | UTF-8 `.epub` / `.txt` 與 `480×800` `.xtch` / `.xtc` 圖文書 |

---

## 四、全專案腳本、後端服務與韌體模組總表

### 1. 主機端工具與燒錄腳本（`scripts/` ＋ 根目錄啟動器）

| 檔案 | 功能說明 |
| :--- | :--- |
| [Sticky_Toolbox.bat](../Sticky_Toolbox.bat) / [Sticky_Toolbox.sh](../Sticky_Toolbox.sh) | **跨平台整合工具箱入口**（呼叫 [sticky_toolbox.py](../scripts/sticky_toolbox.py)）：↑/↓ 鍵選單整合 USB 股票同步、副屏鏡像、休眠圖設定與韌體更新。 |
| [update_sticky.bat](../update_sticky.bat) / [update_sticky.sh](../update_sticky.sh) | **一鍵保留設定韌體更新器**（呼叫 [update_sticky.py](../scripts/update_sticky.py)）：支援保留 NVS 偏好之 USB 單槽／全機更新。 |
| [start_usb_stock_sync.bat](../start_usb_stock_sync.bat) / [usb_stock_sync.py](../scripts/usb_stock_sync.py) | **免中樞電腦 USB 股價同步**：抓取台美股並統一格式化為 `"漲跌金額 (百分比%)"`，透過 CH343P `STKY` 22-byte 協定寫入 `ota_0`。 |
| [build_all.sh](../scripts/build_all.sh) / [build_and_flash.ps1](../scripts/build_and_flash.ps1) | 三系統隔離建置腳本（Linux / Windows PowerShell）；`build_all.sh` 內建 `.sticky_sdk_patch_sha256` 檢查以自動重套更新的 `freeink-sdk.patch`。 |
| [flash_phase1_init.sh](../scripts/flash_phase1_init.sh) / [flash_all.sh](../scripts/flash_all.sh) | Phase 1 `DIO (0x02)` Bootloader + 分區表 + `otadata` 初始化，以及三系統全機／單槽（`--slot` / `--wifi`）高速燒錄。 |
| [gen_otadata.py](../scripts/gen_otadata.py) | 產生 `otadata_initial.bin` 與 `otadata_ota0.bin`～`otadata_ota2.bin`（8KB CRC32 驗證映像）。 |
| [prepare_sd_card.py](../scripts/prepare_sd_card.py) | 建立標準 SD 目錄樹、萃取 Noto CJK 繁中 `.otf` 字型、依 SHA-256 去重，並轉檔 `.xtch` / `.epub`。 |
| [set_sleep_image.py](../scripts/set_sleep_image.py) | 圖片轉 480×800 抖動休眠圖並寫入 Flash/SD（支援 `--usb` / `--sd-root` / `--clear`）。 |
| [gen_sticky_fonts.py](../scripts/gen_sticky_fonts.py) / [gen_sticky_calendar_font.py](../scripts/gen_sticky_calendar_font.py) / [gen_sticky_note_font.py](../scripts/gen_sticky_note_font.py) | 產生 `ota_0` 主介面點陣字庫、Style-2 萬年日曆字庫與 `ota_2` 錄音橫幅輕量字庫。 |

### 2. 樹莓派後端服務、HA 套件、網頁工具與設定範本

| 檔案 | 重點設計 |
| :--- | :--- |
| [sticky_stock_feed.py](../pi_services/sticky_stock_feed.py) | 整合 TWSE MIS + Yahoo Finance（讀取 `config/stocks.json` 或退回 [stocks.example.json](../config/stocks.example.json)）、統一 `"漲跌金額 (百分比%)"` 格式、台股開盤、`13:38` 定格與美股夜盤自動切換。 |
| [sticky_ble_publisher.py](../pi_services/sticky_ble_publisher.py) | 被動 `BleakScanner` 偵測 `reTerminal-Sticky` 廣播並支援 NimBLE Passkey 加密連線，推送時間、行情、通知與一次性 `{"t":"page"}` 翻頁控制。 |
| [pair_sticky_ble.sh](../pi_services/pair_sticky_ble.sh) | 樹莓派單一 PTY `bluetoothctl`（`KeyboardDisplay`）6 碼 Passkey 配對輔助腳本，並自動暫停／重啟 `sticky-ble-publisher.service`（`--user`）。 |
| [sticky_notes_webhook.py](../pi_services/sticky_notes_webhook.py) / [sticky_studio_html.py](../pi_services/sticky_studio_html.py) | `POST /reading-note`、外出 Burst Wi-Fi `GET /sticky-ble-sync`、HA 端點 `/sticky-ha-state` / `/sticky-ha-control`，以及 `/studio` 網頁控制台。 |
| [usb_display_host.py](../pi_services/usb_display_host.py) | 驅動 `ota_0` 雙模 USB 副屏（`921600` bps `STKY/EVNT`），支援 1-bit / 4 灰階 zlib、螢幕即時鏡像與 `EVT_ORIENTATION`。 |
| [web_flasher/](../web_flasher) | 瀏覽器 Web USB 一鍵刷機（`index.html`）與免中樞手機藍牙／電腦 WebSerial 股價同步工具（`sync.html`）。 |
| [stickyui_studio/](../stickyui_studio) | 跨三系統瀏覽器視覺化 UI 編輯器與互動模擬器（支援 GitHub Pages 自動部署與匯出休眠圖）。 |
| [.env.example](../pi_services/.env.example) / [secrets.yaml.example](../firmware/ota_1_voice/secrets.yaml.example) / [sticky_wifi_secrets.h.example](../config/sticky_wifi_secrets.h.example) | 單一權威去敏設定範本（含 18 項 `ha_*` 實體與 `STICKY_HA_*` 對應變數）；搭配 [ha_sticky_package.yaml](../config/ha_sticky_package.yaml) 與 [caddy_sticky.snippet](../systemd/caddy_sticky.snippet)。 |

### 3. 共用底層標頭與三系統韌體（`firmware/`）

| 路徑 | 用途說明 |
| :--- | :--- |
| [sticky_board.h](../firmware/common/sticky_board.h) | 全機 GPIO / I²C 位址單一真理來源、`kQuietHourStart=22` / `kQuietHourEnd=7`、`isVbusAdcPresent()`、`deselectSpiSlaves()`。 |
| [sticky_preferences.h](../firmware/common/sticky_preferences.h) | 跨系統 NVS（`sticky_boot`）偏好持久化（預設頁、輪播秒數、12H/24H、溫度單位、熱補償、覆蓋休眠、低電量門檻、IMU 雙擊喚醒）。 |
| [sticky_ui_theme.h](../firmware/common/sticky_ui_theme.h) / [sticky_gfx.h](../firmware/common/sticky_gfx.h) | 4 灰階線位元映射（`G3=0, G2=1, G1=2, G0=3`）與純整數 4G 走勢圖繪製工具。 |
| [sticky_astro.h](../firmware/common/sticky_astro.h) / [sticky_lunar.h](../firmware/common/sticky_lunar.h) / [sticky_time.h](../firmware/common/sticky_time.h) | 離線 NOAA 日出日落與月相、萬年農曆，以及 `PCF8563` UTC + IANA/POSIX 時區引擎。 |
| [sticky_brand_logo.h](../firmware/common/sticky_brand_logo.h) | 內建 `288×264` 1-bit PROGMEM Taurus 幾何公牛品牌圖騰（冷開機快閃畫面與預設休眠圖保底）。 |
| [sticky_photo_clock.h](../firmware/common/sticky_photo_clock.h) / [sticky_sleep_calendar.h](../firmware/common/sticky_sleep_calendar.h) / [sticky_sleep_image.h](../firmware/common/sticky_sleep_image.h) | 4 灰階相框腕錶相簿管理、Style-2 萬年日曆深睡畫面與自訂休眠圖解碼。 |
| [sticky_battery_care.h](../firmware/common/sticky_battery_care.h) / [sticky_imu.h](../firmware/common/sticky_imu.h) / [sticky_multiboot.h](../firmware/common/sticky_multiboot.h) | 電池保護策略、`LSM6DS3TR-C` 雙擊與重力旋轉、`ota_0..2` 切換、`OkHoldTracker` 與 `waitForWakeButtonsRelease()`。 |
| [sticky_sd_bridge.h](../firmware/common/sticky_sd_bridge.h) / [sticky_menu.h](../firmware/common/sticky_menu.h) / [sticky_i18n.h](../firmware/common/sticky_i18n.h) / [sticky_utf8.h](../firmware/common/sticky_utf8.h) / [usb_jtag_release.h](../firmware/common/usb_jtag_release.h) | `ScopedSdMount` 安全掛載與錯誤計數、Tri-Boot 選單、繁中/英文雙語字典、UTF-8 截斷與 PDM 麥克風腳位釋放。 |
| [main.cpp](../firmware/ota_0_ble_board/src/main.cpp) / [sticky_web_studio.h](../firmware/ota_0_ble_board/src/sticky_web_studio.h) | `ota_0` 雙模主程式（4G 相框腕錶、Bayer 天窗、10 分鐘清刷、NimBLE Passkey、USB `STKY` 副屏）與 `X-Sticky-Pin` 驗證 Web Studio（含 `0xE9` OTA 標頭檢查與分塊進度上傳）。 |
| [ota_1_voice.yaml](../firmware/ota_1_voice/ota_1_voice.yaml) / [sticky_ha_helpers.h](../firmware/ota_1_voice/sticky_ha_helpers.h) | `ota_1` ESPHome `2026.11+` 語音／家電 2 層控制（`full_update_every: 24`、`esp_http_client` OTA 進度條、`!secret ha_*` 全去敏注入）。 |
| [StickyVoiceNote.cpp](../firmware/ota_2_crosspoint_custom/StickyVoiceNote.cpp) / [StickySystemMenuActivity.cpp](../firmware/ota_2_crosspoint_custom/StickySystemMenuActivity.cpp) / [crosspoint-reader.patch](../firmware/ota_2_crosspoint_custom/crosspoint-reader.patch) / [freeink-sdk.patch](../firmware/ota_2_crosspoint_custom/freeink-sdk.patch) | `ota_2` 60s PSRAM 錄音、Powerbank 防凍結自動補傳、`NotoSansTC` 破損安全退回英文介面，以及 `180ms` SD 上電重置補丁。 |

---

## 五、編譯與單分區更新快速指令

```bash
# 1. 一鍵隔離編譯三系統（自動處理 ota_0 隔離環境與 freeink-sdk.patch SHA-256 校驗）
bash scripts/build_all.sh --slot all

# 2. 只重編並燒錄單一分區（例如只改 ota_0）
bash scripts/build_all.sh --slot 0 --flash /dev/ttyACM0

# 3. 單獨編譯 ota_1 (ESPHome)
.venv/bin/esphome compile firmware/ota_1_voice/ota_1_voice.yaml

# 4. Windows 使用者可直接雙擊根目錄啟動器
#    - Sticky_Toolbox.bat（整合工具箱）
#    - update_sticky.bat（保留設定韌體更新）
#    - start_usb_stock_sync.bat（USB 股價同步）
```
