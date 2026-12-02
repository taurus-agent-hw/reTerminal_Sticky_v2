<p align="center">
  <img src="./docs/assets/taurus_logo.png" alt="Taurus Logo" width="128" />
</p>

# reTerminal Sticky — 32MB Tri-Boot E-Paper Dashboard, AI Voice Terminal & E-Reader

> **v2.9.0 更新重點**：新增 **4 灰階相框腕錶時鐘**（圓形指針＋可選日月相副盤＋網頁拖拉排版）、**每 10 分鐘十分位數自動 4G 清刷**、**NimBLE 6 碼 Passkey 藍牙配對與 Web Studio `X-Sticky-Pin` 驗證**、**免中樞手機藍牙／電腦 USB 雙向股價同步**（`web_flasher/sync.html` & `start_usb_stock_sync.bat`，統一輸出 `漲跌金額 (百分比%)`）、**`ota_1` 全家電 `!secret ha_*` 去敏抽離**，以及 Windows 根目錄整合工具箱 **`Sticky_Toolbox.bat`** 與保留設定更新工具 **`update_sticky.bat`**。


**Languages**: [繁體中文](./README.md) | [简体中文](./docs/i18n/README.zh-CN.md) | [English](./docs/i18n/README.en.md) | [日本語](./docs/i18n/README.ja.md) | [한국어](./docs/i18n/README.ko.md) | [Español](./docs/i18n/README.es.md) | [Deutsch](./docs/i18n/README.de.md) | [Français](./docs/i18n/README.fr.md)

[![Target Hardware](https://img.shields.io/badge/Hardware-Seeed%20reTerminal%20Sticky%20(ESP32--S3R8)-2ea44f)](https://www.seeedstudio.com/sticky/docs/zh/device-guide/hardware-overview/)
[![Flash Layout](https://img.shields.io/badge/Flash-32MB%20DIO%20%40%2080MHz%20(Tri--Boot)-blue)](./config/partitions.csv)
[![PSRAM](https://img.shields.io/badge/PSRAM-8MB%20Octal%20PSRAM-orange)](./docs/ARCHITECTURE.md)
[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

### 線上免安裝工具（GitHub Pages）
- **Web USB 一鍵刷機**：<https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/>（Chrome / Edge 接上 USB-C 即可刷入通用版 Tri-Boot 韌體）
- **免中樞藍牙 / USB 股價同步**：<https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/sync.html>（手機 Web Bluetooth 或電腦 WebSerial 直接寫入台美股看板）
- **StickyUI Studio 線上模擬器**：<https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/>（瀏覽器互動預覽 `ota_0`～`ota_2` 畫面與匯出休眠圖）

> **首次部署提示**：Push 至 GitHub 後，請至專案 **Settings → Pages → Source** 改為 **`GitHub Actions`**，並推送版本標籤（如 `git tag v2.9.0 && git push origin v2.9.0`）觸發自動編譯與 Release，`/flash/` 頁面即會自動載入最新 `.bin` 韌體。

針對 **Seeed Studio reTerminal Sticky**（`ESP32-S3R8`, 512KB SRAM / 8MB Octal PSRAM, 32MB QSPI Flash, 3.97" 800×480 4 灰階電子紙, GT911 電容觸控, LSM6DS3TR-C IMU, CH343P USB-UART0, 750mAh 電池）打造的 **三系統雙模（Tri-Boot `v2.9.0`）** 客製化韌體與 **Raspberry Pi（Home Assistant / Gemini / OpenClaw AI / Caddy HTTPS / BLE）** 全端整合方案。

---

## 核心功能與 Tri-Boot 架構

所有應用程式分區與 `coredump` 均對齊 64KB 並**嚴格收斂於前 16MB（`<= 0x1000000`）**，統一採用 `DIO / 80MHz / 32MB` Flash 與 8MB Octal PSRAM：

| 分區 (`Offset` / 上限) | 系統角色 | 無線與省電策略 | 顯示模式 | 核心能力與互動方式 |
| :--- | :--- | :--- | :--- | :--- |
| **`ota_0`** *(預設)*<br>`0x020000` · `4.00 MB` | **BLE 看板 ＋ CH343P USB 副屏雙模** | BLE Peripheral（主動 `RX WRITE_NR` ＋ `TX_CHAR` 回傳 BQ27220／EPD／喚醒遙測）＋ 台股開盤失聯 Burst Wi-Fi；接 USB 監聽 `UART0 @ 921600` `"STKY"` 幀頭自動切副屏 | 時鐘頁 8px 對齊 `displayWindow` 局刷（去遮罩＋延後 Flash 快取寫入）；股票頁 Mode B 真 4 灰階 | **時間為主軸極簡看板**：頂部純圖示電池（`<=20%` 才示警／USB 閃電）＋右上單一 `≡` 選單鍵＋底部置中 `▬ • • •` 膠囊；放大版**天象天氣拱窗**（日月軌道與下層雲雨錯位不重疊、地平線 `↑`/`↓` 時間、零文字註解）；直式 **`156px`**／橫式 **`168px`**（上主 55%／下輔 45%）巨型等寬時鐘＋`MM/DD [週X] 農 M/D`（六日實心黑膠囊）；**北歐線條房屋**區分室內溫濕與屋外高低溫＋條件式降雨；無框 3 時段 **`44px` 大圖預報**（夜間自動切換彎月／月雲） |
| **`ota_1`**<br>`0x420000` · `4.81 MB` | **Wi-Fi 即時 AI 語音與家電控制終端** (ESPHome) | 2.4GHz Wi-Fi（`fast_connect`）＋ Noise 加密 API ＋ 可逆式 Captive Portal；直連 Pi 單次 `gemini-2.5-flash-lite`（零思考＋精簡代碼 JSON）分流家電／備忘／問答；支援 **純家電面板鎖定（Home Lock）** | `seeed-reterminal-sticky-gray4` **`20MHz` SPI** ＋ 去遮罩 `monochrome_partial_updates: true` ＋ `15ms` 狀態去重 | 頁 0 錄音即時秒數 ＋「純文字回覆」靜音切換 ＋ 底部語音按鈕；頁 1 **每頁 4 格大字開關**（`1/2 ▶` 翻頁）＋ 動態 NVS 家電實體（免重編）＋ 樂觀即時翻色＋ Layer 2 滑桿；統一右上 `≡` ＋底部 `▬ • •` 頁次；新增 `Awake` / `EPD Refresh` / `Home Lock` 診斷感測器 |
| **`ota_2`**<br>`0x8F0000` · `7.00 MB` | **CrossMux 繁中電子書 ＋ 60s 語音筆記** | 平時無線全關；傳筆記暫開 Wi-Fi 走私有 Root CA HTTPS；佇列優先落盤 `/notes/queue/`，成功搬移 `/notes/archive/`（保留 50 筆）並同步摘要給 `ota_0`／`sticky_memos.json` | 4 灰階文字抗鋸齒 (CFF `.otf`) ＋ 4 灰階 `.xtch` | 內建 **`en,ZH_TW` 雙語**（完整 `674` 個繁中 UI 詞條）；閱讀 `.epub` / `.txt` / `.xtch`；**短按 `OK` 或雙擊右上** 啟動 **60 秒 PSRAM 非連續 64 KB 分塊（`30 × 64 KB`）零 SPI2 錄音**；`≡` 選單支援一鍵補傳與模式快速切換（`fast_switch`） |

> **核心極致響應與電量監控架構**：
> - **零卡頓互動體驗**：移除全螢幕 `drawBackdropScrim1Bit()` 網點遮罩、延後 `ota_0` 48KB 幀快取寫入至休眠前、`ota_0` 互動窗口維持 `160–240 MHz`，並將 `ota_1` 電子紙 SPI 時脈提升至 `20MHz` 與啟用 `Home Control` 狀態指紋去重。
> - **零額外耗電全鏈路遙測**：`ota_0` 透過 `BQ27220`（`mV`/`mA`/`mAh`）與 `RTC_DATA_ATTR` 累計喚醒／清醒／局刷計數，於既有 BLE 推播順便回傳至 `pi_services/data/sticky_metrics.jsonl`；`/studio` 新增「**系統監控與電量**」分頁與 `/api/studio/metrics`，同步統計耗電率 `%/hr` 與 Gemini／HA 語音管線毫秒延遲。
> - **萬年日曆深睡與無電腦偏好設定**：手動深睡預設 **Style-2 無外框雜誌風萬年日曆**，並可在 `ota_0` 本機設定、`AP Web Studio` 或 Pi `/studio` 同步管理偏好與自訂 480×800 休眠圖片。

### 硬體安全與跨系統統一手勢
- **兩段式 `GPIO4 (OK/AI)` 長按與放鍵防彈跳**：
  1. 按滿 **`800ms`** 當下立即短嗶 1 聲（`2000Hz 20ms`）→ 於 `800ms–4199ms` 放開展開 4 列 `•••` 系統選單。
  2. 持續按住於 **`3000ms`** 連嗶 3 聲預警 → 滿 **`4200ms`** 直接安全深睡；掛載 `EXT1 (ANY_LOW)` 前強制執行 `waitForWakeButtonsRelease()`（等待 `GPIO4` 回到 `HIGH` 穩定 **`50ms`**，附 `3s` 逾時保護），杜絕手指未放開導致睡下瞬間秒醒。
- **硬體逃生艙（Boot Escape Hatch）**：開機／重置瞬間同時按住 **`UP (GPIO5)` ＋ `DOWN (GPIO6)` 滿 `300ms`**，強制切回 `ota_0`。
- **條件式 IMU 雙擊喚醒**：`LSM6DS3TR-C (GPIO7)` 僅於 USB 插電（Dock Mode）或 `/sticky/ota0_config.json` 明確開啟時啟用，確保純電池待機維持微安培級續航。

---

## 專案目錄結構

```text
reTerminal_Sticky/
├── README.md                          # 專案入口總覽、快速部署、編譯與燒錄指南
├── .gitignore                         # 排除憑證實值、個人股票檔、執行期快取、編譯產物與備份
├── Sticky_Toolbox.bat / .sh           # 跨平台整合工具箱入口（USB 同步、副屏鏡像、休眠圖、韌體更新）
├── update_sticky.bat / .sh            # 一鍵保留設定更新工具
├── start_usb_stock_sync.bat           # Windows 免中樞 USB 股價同步啟動器
├── config/
│   ├── partitions.csv                 # 32MB Tri-Boot 非對稱分區表 (App + Coredump <= 16MB)
│   ├── stocks.example.json            # 自選股看板範例範本（複製為 config/stocks.json 使用，不進版控）
│   ├── ha_sticky_package.yaml         # Home Assistant 雙向看盤、推播與控頁 Package
│   └── sticky_wifi_secrets.h.example  # ota_0 / ota_2 編譯期 Wi-Fi 與 TLS 憑證範本
├── requirements.txt                   # 樹莓派服務與主機端腳本 Python 相依清單（pip install -r requirements.txt）
├── CHANGELOG.md                       # 版本演進與變更紀錄（v2.6 → v2.9.0）
├── SECURITY.md / CONTRIBUTING.md      # 零機密安全政策與貢獻指南
├── docs/
│   ├── ARCHITECTURE.md                # v2.9.0 硬體腳位、Tri-Boot 分區、SD 結構與全專案模組總表
│   └── i18n/                          # 多語系 README（English / 简体中文 / 日本語 / 한국어 / ES / DE / FR）
├── firmware/
│   ├── common/                        # 三系統共用硬體、IMU、MultiBoot、日曆深睡、分段錄音、偏好、SD 橋接與字庫標頭
│   ├── ota_0_ble_board/               # ota_0：BLE 看板 ＋ USB 副屏雙模 ＋ 本機 AP/STA Web Studio (PlatformIO)
│   ├── ota_1_voice/                   # ota_1：ESPHome 語音與家電 Layer 2 控制 YAML、輔助標頭及繁中字表
│   ├── ota_2_crosspoint_custom/       # ota_2：CrossMux 繁中翻譯/補丁與 60s PSRAM 分塊語音筆記模組
│   ├── partitions.bin                 # 編譯後分區表二進位映像 (3,072 B)
│   └── otadata_*.bin                  # OTA 開機槽位指標映像 (otadata_initial / ota0..2)
├── pi_services/
│   ├── .env.example                   # 樹莓派服務、HA 實體映射、MicroSD 腳本與 Caddy TLS 環境變數範本
│   ├── pair_sticky_ble.sh             # 樹莓派單一 PTY bluetoothctl (KeyboardDisplay) 6 碼配對腳本
│   ├── sticky_stock_feed.py           # TWSE/YF 報價、美股夜盤、13:38 定格、偏好與備忘錄狀態機
│   ├── sticky_ble_publisher.py        # BLE 被動掃描與動態推播守護進程（支援 NimBLE Passkey）
│   ├── sticky_notes_webhook.py        # 筆記/語音備忘錄 Webhook、Sticky Studio 網頁、Burst Wi-Fi 與 HA 控制端點
│   ├── sticky_studio_html.py          # Sticky Studio 單頁式網頁控制台 HTML/Canvas 圖片抖動模組
│   └── usb_display_host.py            # CH343P USB 副屏宿主驅動工具 (921600 baud STKY/EVNT)
├── scripts/
│   ├── build_all.sh                   # Linux/Pi 三系統快速建置腳本（隔離 ota_0/ota_2 PlatformIO 目錄，支援 --slot 與 --flash）
│   ├── build_and_flash.ps1            # Windows PowerShell 三系統建置與 2,000,000 baud 高速燒錄腳本（自動補 DIO 映像與驗證）
│   ├── flash_phase1_init.sh           # Phase 1 同步刷入 DIO Bootloader + 分區表 + otadata（預設 2,000,000 baud）
│   ├── flash_all.sh                   # 三系統高速燒錄腳本（預設 2M baud 含 921600 退回、支援 --slot / --wifi）
│   ├── gen_otadata.py                 # 產生 8KB otadata 映像
│   ├── prepare_sd_card.py             # MicroSD 目錄建立、繁中字型萃取、自動去重與 EPUB/XTCH 轉檔
│   ├── set_sleep_image.py             # 圖片轉 480x800 抖動休眠圖並寫入 Flash/SD（支援 --usb / --sd-root / --clear）
│   ├── gen_sticky_calendar_font.py    # 產生 Style-2 萬年日曆休眠畫面專用點陣字庫 (sticky_calendar_font.h)
│   ├── gen_sticky_fonts.py            # 產生 ota_0 20/26/28/30/36/42/88/120/142/156/168px 點陣字庫
│   └── gen_sticky_note_font.py        # 產生 ota_2 錄音橫幅 20px 輕量字庫
└── systemd/
    ├── caddy_sticky.snippet           # Caddy HTTPS/WSS 反向代理範本
    ├── sticky-ble-publisher.service
    └── sticky-notes-webhook.service
```

---


### 純單機模式（免樹莓派）vs. 完整樹莓派後端對照
透過 **Web USB 刷機頁**刷入通用版韌體後，即使家中沒有架設樹莓派或 Home Assistant，仍可直接使用多數核心功能：

| 功能模組 | 純單機模式（僅靠 Sticky 本機 AP 熱點） | 搭配樹莓派 / Home Assistant 後端 |
| :--- | :--- | :--- |
| **`ota_0` 時鐘與天文氣象** | ✅ 離線萬年農曆、NOAA 日出日落、月相、SHT40 室內溫濕度、本機設定與自訂休眠圖 | ✅ 額外同步外部即時天氣預報、國定假日表與行事曆 |
| **`ota_0` 台美股看板 / USB 副屏** | ✅ USB-C 雙模副屏（`STKY/EVNT` 支援觸控與側鍵反向回傳） | ✅ BLE／Burst Wi-Fi 即時推播 3 頁台美股、夜盤與 13:38 定格 |
| **`ota_1` AI 語音與家電控制** | ⚠️ 僅顯示設備狀態頁與 AP 配網 | ✅ 完整 Fast-PTT Gemini 語音問答與 2 層 HA 家電控制 |
| **`ota_2` 電子書與語音筆記** | ✅ 完整離線閱讀 `.epub`/`.txt`/`.xtch` 與 SD 卡 60 秒錄音佇列 | ✅ 自動上傳錄音並由 Gemini 轉錄摘要回流至 `ota_0` |

---

## 安全與設定範本複製（部署必做）

本版本庫**不含任何明文密碼、個人股票清單、個人書單、個人 HA 家電實體、API Token 或私鑰**。部署前請複製以下範本並依您的環境調整（實值檔案皆已列入 `.gitignore`）：

```bash
# 1. 後端環境變數與使用者時區 STICKY_TIMEZONE（權限 600）
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env

# 2. 自選股設定（未複製時會自動退回讀取 stocks.example.json 基準範例）
cp config/stocks.example.json config/stocks.json

# 3. ESPHome 機密設定（放置於 firmware/ota_1_voice/ 同層供 !secret 讀取）
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 4. C++ 韌體時區、Wi-Fi 與選用私有 Root CA 設定（供 ota_0 Burst Wi-Fi 與 ota_2 上傳筆記使用）
mkdir -p firmware/ota_2_config
cp config/sticky_wifi_secrets.h.example firmware/ota_2_config/sticky_wifi_secrets.h
chmod 600 firmware/ota_2_config/sticky_wifi_secrets.h
```
- **跨系統統一時區與語系（`STICKY_TIMEZONE` ＋ `STICKY_LOCALE`）**：
  - 於 `pi_services/.env`（或 Home Assistant 面板 `script.sticky_apply_preferences`、SD 卡 `/sticky/ota0_config.json`）設定 `STICKY_TIMEZONE`（如 `Asia/Taipei`、`Asia/Tokyo`、`America/New_York`）與 `STICKY_LOCALE`（`zh-TW` 繁體中文預設或 `en-US` 英文），樹莓派會透過 BLE／Burst Wi-Fi 同步寫入共享 NVS（`sticky_boot`），讓 **`ota_0`、`ota_1`（即使不掛載 SD 卡）與 `ota_2` 三系統同步切換介面語系與顯示時區**。
  - 硬體 `PCF8563` RTC 在三系統間統一儲存 **UTC**，切換分區絕不跳時；`ota_2` 已鎖定精簡為 **`custom_i18n_builtin_langs = en,ZH_TW`**（內建 674 詞條 [traditional-chinese.yaml](./firmware/ota_2_crosspoint_custom/traditional-chinese.yaml)）、首次開機自動綁定 `NotoSansTC` 並選擇繁中介面，且自動補齊 `/fonts/fallback/NotoSansTC-Regular.otf` 中英混排備援字型。
- **Sticky Web Studio 設定、休眠日曆與自訂休眠圖片**：
  - 連接 **Pi 端控制台**：執行 [sticky_notes_webhook.py](./pi_services/sticky_notes_webhook.py)（內含 [sticky_studio_html.py](./pi_services/sticky_studio_html.py)）後於瀏覽器開啟 `/studio`，可直接調整休眠模式（Style-2 萬年日曆 / 自訂圖片）、時鐘預設頁（純設計時鐘 / 語音備忘錄）、白天時鐘加入輪播、語系/時區、上傳並瀏覽器端抖動轉換 480×800 休眠圖，以及管理語音備忘錄。
  - 連接 **`ota_0` 本機獨立控制台（免 Pi）**：於 `ota_0` `•••` 選單開啟本機網頁管理（啟動 [sticky_web_studio.h](./firmware/ota_0_ble_board/src/sticky_web_studio.h)，AP 熱點 `reTerminal-Sticky-Setup` @ `192.168.4.1`），可直接寫入 NVS/SD 偏好、上傳抖動休眠圖，並補傳 `/notes/queue/` 離線語音備忘錄。
- **自訂 `ota_1` 時區與家電控制頁（Page 1 + Layer 2）**：所有 Home Assistant 實體均已抽出至 [firmware/ota_1_voice/secrets.yaml.example](./firmware/ota_1_voice/secrets.yaml.example)（`ha_weather_entity`、`ha_dev_0`～`ha_dev_5`、`ha_speaker_*` 等 18 項 `!secret ha_*` 變數），填入 `secrets.yaml` 後無需修改主 YAML 即可部署；若需調整面板名稱或 Layer 2 能力，再編輯 [ota_1_voice.yaml](./firmware/ota_1_voice/ota_1_voice.yaml) 頂端 `substitutions:` 與 [sticky_ha_helpers.h](./firmware/ota_1_voice/sticky_ha_helpers.h)。

---

## 快速開始（樹莓派建置、燒錄與維運）

### 1. MicroSD 卡與建置字型準備（FAT32 MBR, 32KB cluster）
```bash
# 插入並掛載 FAT32 SD 卡後執行：自動萃取繁中字型（含補齊 ota_1 編譯所需 NotoSansTC-Regular.otf）、SHA-256 去重並轉檔 .epub / .xtch
${STICKY_VENV_PYTHON} scripts/prepare_sd_card.py --ebook-src /path/to/ebooks --sd-root /mnt/sticky_sd

# 若尚未掛載 SD 卡、僅需先準備 ota_1 ESPHome 編譯字型：
${STICKY_VENV_PYTHON} scripts/prepare_sd_card.py --build-fonts-only
```

### 2. 編譯三系統韌體（推薦使用隔離建置腳本，避免 `ota_0` / `ota_2` 互踩重裝框架）
```bash
# 一鍵隔離編譯三系統（自動將 ota_0 隔離於 ~/.platformio-ota0）
bash scripts/build_all.sh --slot all

# 只重編單一分區並直接以 2,000,000 baud 燒錄（例如只改 ota_0）
bash scripts/build_all.sh --slot 0 --flash /dev/ttyACM0

# Windows PowerShell 若遇執行原則封鎖，請加上 -ExecutionPolicy Bypass：
# powershell -ExecutionPolicy Bypass -File scripts/build_and_flash.ps1
```

### 3. Flash 初始化與高速燒錄（`/dev/ttyACM0`）
```bash
# Phase 1：同步重刷 DIO/80MHz Bootloader (0x0) + 分區表 (0x8000) + otadata_initial (0xf000)
bash scripts/flash_phase1_init.sh /dev/ttyACM0

# 全機 Tri-Boot 三系統一次完整燒錄（預設 2,000,000 baud，失敗自動退回 921600）
bash scripts/flash_all.sh /dev/ttyACM0

# 只快速單刷有改動的槽位（不重刷 Bootloader 與其他分區）
bash scripts/flash_all.sh --slot 0                  # 只刷 ota_0 (~19.5s)
bash scripts/flash_all.sh --slot 2                  # 只刷 ota_2 (~34-38s)
bash scripts/flash_all.sh --slot 1 --wifi <IP>      # 無線 ESPHome OTA 刷入 ota_1
```

### 4. 部署樹莓派常駐服務與 Home Assistant
```bash
# 方式 A：一鍵安裝依賴與 systemd 服務（推薦）
bash scripts/setup_pi.sh

# 方式 B：手動部署
export STICKY_HOME_DIR=/path/to/reterminal-sticky
envsubst < systemd/sticky-ble-publisher.service > ~/.config/systemd/user/sticky-ble-publisher.service
envsubst < systemd/sticky-notes-webhook.service > ~/.config/systemd/user/sticky-notes-webhook.service
systemctl --user daemon-reload && systemctl --user enable --now sticky-ble-publisher.service sticky-notes-webhook.service
```
- **Home Assistant 整合**：將 [config/ha_sticky_package.yaml](./config/ha_sticky_package.yaml) 匯入 HA `packages/`（並於 HA `secrets.yaml` 填入 `sticky_sync_auth: "Bearer <YOUR_STICKY_SYNC_TOKEN>"`），即可在 HA 介面雙向查看三頁股票、修改個股、推播通知與遠端切換 Sticky 顯示分頁。
- **Caddy HTTPS 反代**：參考 [systemd/caddy_sticky.snippet](./systemd/caddy_sticky.snippet) 透過環境變數注入 `${STICKY_DOMAIN}`、`${STICKY_CADDY_PORT}`、`${STICKY_WEBHOOK_PORT}`、`${STICKY_TLS_CERT}` 與 `${STICKY_TLS_KEY}`（`/sticky-ha-state` 與 `/sticky-ha-control` 僅限本機 `127.0.0.1` 存取）。

### 5. 常用檢查與測試指令
```bash
# 檢查常駐服務與即時日誌
systemctl --user status sticky-notes-webhook.service sticky-ble-publisher.service
journalctl --user -u sticky-notes-webhook.service -u sticky-ble-publisher.service -f

# 驗證抓取 3 頁行情看板（依美東時區自動切換第 3 頁）
${STICKY_VENV_PYTHON} pi_services/sticky_ble_publisher.py --fetch-only

# 測試 ota_0 USB 副屏模式（Windows / Linux 自動偵測 COM 埠、支援電腦螢幕即時鏡像與 4 灰階）
${STICKY_VENV_PYTHON} pi_services/usb_display_host.py --port auto --ping --demo-dashboard --listen 20
${STICKY_VENV_PYTHON} pi_services/usb_display_host.py --port auto --mirror-screen --fps 2 --gray4
${STICKY_VENV_PYTHON} pi_services/usb_display_host.py --port auto --exit

# 設定（或清除）跨 ota_0 / ota_1 / ota_2 共用自訂深度休眠圖片
${STICKY_VENV_PYTHON} scripts/set_sleep_image.py /path/to/wallpaper.jpg --usb /dev/ttyACM0 --preview
${STICKY_VENV_PYTHON} scripts/set_sleep_image.py /path/to/wallpaper.jpg --sd-root /mnt/sticky_sd
${STICKY_VENV_PYTHON} scripts/set_sleep_image.py --clear --usb /dev/ttyACM0
```

---

## 詳細技術文件索引（`docs/`）

| 文件 | 說明 |
| :--- | :--- |
| [ARCHITECTURE.md](./docs/ARCHITECTURE.md) | `v2.9.0` 硬體 GPIO/I²C 對照、Tri-Boot 32MB 分區表、SD 卡共用結構與全專案腳本／程式模組總表 |

## 參考專案與致謝（References & Acknowledgments）

本專案在硬體架構、電子紙極致省電、萬年曆排程與 ESP32-S3 語音互動設計上，參考了以下優秀的開源專案與社群討論：

- **硬體與 Home Assistant 面板設計**：
  - [Seeed-Projects/OSHW-reTerminal-Sticky](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky)
  - [Seeed-Projects/esphome-reterminal-e1003-workspace](https://github.com/Seeed-Projects/esphome-reterminal-e1003-workspace)
  - [allenbina/reTerminal_E1001_homeassistant](https://github.com/allenbina/reTerminal_E1001_homeassistant)
- **電子紙驅動與極致省電**：
  - [usetrmnl/trmnl-firmware](https://github.com/usetrmnl/trmnl-firmware)
  - [ZinggJM/GxEPD2](https://github.com/ZinggJM/GxEPD2)
  - [CtrlAltcouk/inkpanel](https://github.com/CtrlAltcouk/inkpanel)
- **排程與萬年曆設計**：
  - [fatihak/InkyPi](https://github.com/fatihak/InkyPi)
  - [xiaolu1990/ESP_Calendar](https://github.com/xiaolu1990/ESP_Calendar)
- **ESP32-S3 語音互動與 VAD**：
  - [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32)
  - [esphome/home-assistant-voice-pe](https://github.com/esphome/home-assistant-voice-pe)
  - [microsoft/opus-vad](https://github.com/microsoft/opus-vad)

## 授權條款（License）

本專案採用 **GNU Affero General Public License v3.0 (AGPL-3.0)** 授權條款，詳見 [LICENSE](./LICENSE)。

## 支持專案（Support）

如果這個專案對你有幫助，歡迎請我喝杯咖啡，支持持續開發與維護：

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

### 6. StickyUI Studio 視覺化編輯器與三系統模擬器（整合版）
- **完整三語說明**：請見 [stickyui_studio/README.md](./stickyui_studio/README.md)（含繁體中文／简体中文／English、235 PPI 硬體防呆與 6 種框架匯出規格）。
- **線上免安裝模擬（GitHub Pages）**：已內建 [`.github/workflows/deploy-stickyui-pages.yml`](./.github/workflows/deploy-stickyui-pages.yml)，於 GitHub 開啟 **Settings → Pages → Source: GitHub Actions** 後，即可透過 `https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/` 直接在瀏覽器互動模擬 `ota_0`～`ota_2` 三系統畫面。
- **本機建置與樹莓派託管**（需 Node.js 20.19+）：
  ```bash
  cd stickyui_studio && npm install && npm run build
  ```
  建置完成後，啟動 `pi_services/sticky_notes_webhook.py` 即可由 `/ui-studio/` 開啟（或從 `/studio` 導覽列一鍵進入），並在匯出視窗直接推送 480×800 休眠圖（`/api/studio/sleep-image`）或雲端同步專案（`/api/ui-studio/project`）。

### 7. 瀏覽器 Web USB 線上刷機（ESP Web Tools）
- **線上刷機網址**：<https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/>（對應 [`web_flasher/index.html`](./web_flasher/index.html) 與 [`web_flasher/manifest.json`](./web_flasher/manifest.json)）
- **免中樞股價同步頁**：<https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/sync.html>（對應 [`web_flasher/sync.html`](./web_flasher/sync.html)）
- 使用者使用桌面版 Chrome / Edge 接上 USB-C 即可免安裝工具鏈刷入無密碼通用版 Tri-Boot 韌體，再透過 `ota_0` AP 熱點或 `ota_1` Improv Serial 設定個人 Wi-Fi。
