# StickyUI Studio — reTerminal Sticky E-Paper UI Designer & v2 Firmware Simulator

**Languages / 語言選擇 / 语言选择**: [繁體中文](#繁體中文-traditional-chinese) | [简体中文](#简体中文-simplified-chinese) | [English](#english)

[![Online Simulator (GitHub Pages)](https://img.shields.io/badge/Live_Demo-GitHub_Pages_Simulator-2ea44f?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Node.js](https://img.shields.io/badge/Node.js-%3E%3D20.19.0-339933?logo=nodedotjs)](./package.json)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
[![Parent Project](https://img.shields.io/badge/Parent_Repo-reTerminal__Sticky__v2-blue)](../README.md)

---

<a id="繁體中文-traditional-chinese"></a>

## 繁體中文 (Traditional Chinese)

### 1. 專案簡介
**StickyUI Studio** 是一套專為 **Seeed Studio reTerminal Sticky（3.97 吋、235 PPI 電子紙）** 打造的瀏覽器端「**所見即所得（WYSIWYG）原子化自由畫布 UI 設計器**」、「**`reTerminal_Sticky_v2` 三系統實機韌體模擬器**」與「**多框架程式碼匯出工具**」。

開發電子紙介面時，物理尺寸（9mm 指腹觸控熱區）、1-bit 黑白與 4 階灰階（4G）切換、抗殘影局刷限制（`x`/`w` 8px Byte 對齊）往往需要反覆燒錄實機才能確認。StickyUI Studio 讓你在瀏覽器內就能以小畫家／Figma 般的直覺操作完成排版、即時體驗 100% 還原的 `reTerminal_Sticky_v2` 三系統韌體互動，並一鍵匯出為目標韌體程式碼，或直連樹莓派推送實機休眠圖。

### 2. 核心功能亮點

#### A. `reTerminal_Sticky_v2` 100% 實機韌體模擬器（點擊頂部「模擬」）
完整移植 `reTerminal_Sticky_v2` 核心演算法與三系統分區（Tri-Boot）邏輯：
- **三系統無縫切換與統一浮動選單（`•••` / `sticky_menu.h`）**：
  - **`ota_0`（BLE 省電看板）**：
    - **星象弧時鐘與氣象看板**：1:1 移植 `sticky_astro.h`（NOAA 太陽赤緯日出日落公式＋朔望月相 8 階段）與 `sticky_lunar.h`（2023–2035 農曆位元表＋2026 台灣國定假日／補假），搭配北歐小屋室內 SHT4x 溫濕度、室外氣象與 3 時段預報。
    - **語音備忘錄與今日行程**：支援模擬錄音狀態列、行程清單與時鐘／備忘一鍵切換。
    - **12 檔持股看板（3 頁）**：涵蓋台股與美股大盤／ETF／AI 半導體，支援 `13:38` 收盤凍結標記與走勢折線。
    - **本機快速設定（雙頁 10 項）**：可直接於螢幕上切換「介面語言（繁體中文 ↔ English）」、「首頁模式」、「休眠畫面（萬年曆 ↔ 自訂圖）」、「夜間極簡省電」、「時鐘輪播」、「按鍵蜂鳴器」、「靜音時段」、「語音自動停止」、「敲擊喚醒」與「家電防誤觸鎖」，所有設定自動寫入瀏覽器模擬 NVS（`localStorage`）。
    - **網頁配網與管理熱點（Web Studio AP）**：顯示 `reTerminal-Sticky-Setup` 與 `http://192.168.4.1` QR Code 導引畫面。
  - **`ota_1`（AI 語音與 Home Assistant 智慧家庭）**：
    - **AI 語音對話（Fast-PTT）**：支援右側面板直接輸入語音指令或點擊快捷句（如「打開客廳檯燈」、「關閉全部家電」、「開啟循環扇」、「記一下明天十點開會」），即時連動家電狀態與備忘錄。
    - **Home Assistant 雙層家電控制**：第一層為 6 張大觸控卡（客廳檯燈、餐廳燈、臥室檯燈、房間燈、循環扇、音響）；點擊卡片右上角進入**第二層細調面板**（燈具亮度／色溫 K 值、循環扇 PM2.5／AQI／濾網壽命／1–10 檔風速／自動／夜間／擺頭／定時、智慧音響曲目／音量／靜音／快捷指令）。
    - **系統與硬體狀態頁**：即時檢視電池電壓、SHT4x 溫濕度、Wi-Fi RSSI 與三分區狀態。
  - **`ota_2`（CrossPoint 電子書閱讀器）**：
    - 支援書櫃選書、滿版閱讀翻頁、**橫排／直排即時切換**、閱讀中錄製語音筆記（`StickyVoiceNote` 頂部反白橫幅）與離線佇列同步。
    - **USB Serial 921600 雙模副屏（整合於 `ota_0`）**：模擬 `STKY / EVNT` 921600 baud 高速串列副屏待機與電腦端即時推送系統監控畫面。
- **萬年曆休眠待機（`sticky_sleep_calendar.h` Style 2）**：
  - 完整呈現當月農曆日、節氣、台灣國定假日／補假黑底反白方塊與週末灰底欄位，亦可切換為自訂休眠圖。
- **實體機身與右側三鍵（OK / UP / DOWN）1:1 互動**：
  - 依據實機外觀還原純白／冷灰磨砂外殼、冷白電子紙色階（`#eceeed` / `#cfd4d1` / `#666c68` / `#161817`）、底部 `Taurus x LHW` 銘牌，以及右側由上至下 **OK（灰鍵）、UP（白鍵）、DOWN（白鍵）**。
  - 支援滑鼠點擊、長按 OK 鍵（中按開選單／長按進休眠）與鍵盤快捷鍵（`↑` / `↓` / `Enter` / `M` / `Esc`）。

#### B. 原子化自由畫布 UI 設計器（點擊頂部「設計」）
- **13 個預設系統頁面完全拆解為基礎原子元件**：每一條裝飾線、外框、獨立圖示、文字標籤、數值、進度條、走勢圖皆可獨立選取、雙擊改字、拖曳、縮放與改色。
- **小畫家直覺繪圖工具列**：畫布上方提供「選取 (`V`)」、「畫矩形 (`R`)」、「畫圓形 (`O`)」、「畫直線 (`L`)」、「放文字 (`T`)」與「匯入圖案」。
- **圖片匯入即時轉黑白／4 灰階點陣**：支援上傳 PNG / JPG / SVG，自動縮放並提供 **Floyd-Steinberg / Atkinson / Bayer 4×4 / 雙門檻** 即時點陣抖動（Dithering）與黑白閾值、對比度微調。
- **獨立電子紙圖示庫與可拆解情境套件**：左側提供系統、家電、氣象、閱讀四大分類獨立向量圖示，以及一鍵插入即自動拆散為多個基礎元件的情境套件與自訂複合元件（Prefab）。
- **零干擾設計體驗**：在「設計」模式下編輯或切換頁面時**絕不觸發閃黑洗屏動畫**；僅在切換至「模擬」模式或手動點擊測試按鈕時才模擬電子紙全刷／局刷閃爍。

#### C. 硬體規格防呆（UX Linter）、多框架程式碼匯出與樹莓派實機同步（點擊右上「匯出」）
- **235 PPI 硬體防呆檢查**：自動偵測字級 `< 18px`、觸控熱區 `< 76×76px`、局部刷新 `x`/`w` 未對齊 `8px` 倍數，以及 1-bit 模式下誤用中間灰階，並提供一鍵自動修正。
- **6 大目標格式匯出**：
  1. **Layout JSON IR**（標準化中立介面描述檔，支援專案備份與匯入）
  2. **ESP-IDF C++**（原生 Framebuffer 繪圖與 `GT911` 觸控熱區，支援直向 Y 軸鏡像公式 `y_real = 800 - y_raw`）
  3. **ESPHome Display Lambda**（YAML `display:` 繪圖區段與 `binary_sensor` 觸控區）
  4. **LVGL C Code**（`lv_obj_t` 元件樹與樣式宣告）
  5. **Adafruit_GFX / GxEPD2**（Arduino / PlatformIO 相容繪圖程式碼與 `PROGMEM` 點陣圖）
  6. **AI Agent 實作 Prompt** + **480×800 / 800×480 原生 1:1 PNG 藍圖下載**
- **樹莓派後端直連（`src/utils/piBridge.ts`）**：搭配主專案 `pi_services/sticky_notes_webhook.py`，可直接於 `/ui-studio/` 開啟本工具，並在匯出視窗一鍵推送畫布為實機 480×800 休眠圖（`/api/studio/sleep-image`），或將設計專案雲端備份至樹莓派（`/api/ui-studio/project`）。

### 3. 硬體基準規格（Seeed Studio reTerminal Sticky）
| 項目 | 規格參數 | 編輯器內建對應機制 |
| :--- | :--- | :--- |
| **原生解析度** | 直式 `480 × 800 px` / 橫式 `800 × 480 px` | 畫布座標 100% 對齊原生像素 |
| **螢幕尺寸與密度** | 3.97 吋（`51.88 × 86.47 mm`），`235 PPI`（`1 mm ≈ 9.25 px`） | 支援「實體 1:1」檢視與 `9mm`（`83 px`）指腹圓環檢驗 |
| **機身與實體側鍵** | 右側由上而下：`OK`（灰）、`UP`（白）、`DOWN`（白） | 橫式自動逆時針旋轉 90°（按鍵朝正上方，符合桌面鬧鐘盲操） |
| **觸控控制器** | `GT911` 電容觸控（直向 Y 軸鏡像：`y_real = 800 - y_raw`） | 匯出程式碼時可勾選自動套用 Y 軸鏡像轉換 |
| **局刷記憶體對齊** | 1-bit 局刷區塊 `x` 與 `w` 須為 `8 px`（1 Byte）整數倍 | 內建 8px 網格吸附與 UX 健檢一鍵對齊 |

### 4. 快速啟動、樹莓派託管與 GitHub Pages 線上模擬

> **環境需求**：Node.js **20.19+**（建議使用 Node.js 22 LTS）。

```bash
# 1. 進入目錄並安裝相依套件
cd stickyui_studio
npm install

# 2. 啟動本地開發伺服器 (預設 http://localhost:3000)
npm run dev

# 3. 執行核心演算法與模擬器單元測試 (node:test)
npx tsx --test src/utils/studio.test.ts

# 4. 執行 TypeScript 型別檢查與正式環境打包（產出 dist/ 供樹莓派 /ui-studio/ 或 GitHub Pages 使用）
npm run lint
npm run build
```

- **GitHub Pages 線上免安裝模擬**：本專案已內建 [`.github/workflows/deploy-stickyui-pages.yml`](../.github/workflows/deploy-stickyui-pages.yml)。於 GitHub 倉庫前往 **Settings → Pages → Source** 選擇 **GitHub Actions** 後，每次推送至 `main` 都會自動建置並發布線上模擬器。

### 5. 資安與隱私聲明（GitHub 同步安全檢查）
本倉庫已通過機敏資料清查：
- **零硬編碼金鑰與憑證**：不包含任何 Wi-Fi SSID 密碼、Home Assistant Long-Lived Access Token、Gemini / OpenAI API Key 或個人雲端憑證。
- **設備識別碼去識別化**：模擬器內建之 Home Assistant 實體 ID（如 `light.living_desk_lamp`、`fan.smart_air_circulator`、`media_player.smart_voice_speaker`）均為通用範例名稱，不含任何真實 MAC 位址或裝置序號。
- **配網網址**：`http://192.168.4.1` 為 ESP32 SoftAP 標準預設閘道位址，非私人內網 IP。
- **環境變數隔離**：`.gitignore` 已強制排除所有 `.env*`（僅保留無密鑰之 `.env.example` 範本）、`*.pem`、`*.key` 與本地測試快取目錄（`.playwright-cli/`、`.aistudio/`）。

---

<a id="简体中文-simplified-chinese"></a>

## 简体中文 (Simplified Chinese)

### 1. 项目简介
**StickyUI Studio** 是一套专为 **Seeed Studio reTerminal Sticky（3.97 英寸、235 PPI 墨水屏）** 打造的浏览器端“**所见即所得（WYSIWYG）原子化自由画布 UI 设计器**”、“**`reTerminal_Sticky_v2` 三系统真机固件模拟器**”与“**多框架代码导出工具**”。

在开发电子纸界面时，物理尺寸校准（9mm 指腹触控热区）、1-bit 黑白与 4 阶灰度（4G）切换、抗残影局刷限制（`x`/`w` 8px 字节对齐）往往需要反复烧录硬件才能验证。StickyUI Studio 让你直接在浏览器中以画图工具 / Figma 般的直观操作完成界面排版、实时交互体验 100% 还原的 `reTerminal_Sticky_v2` 三系统固件，并一键导出为多种底层框架代码，或直连树莓派推送真机休眠图。

### 2. 核心功能亮点

#### A. `reTerminal_Sticky_v2` 100% 真机固件模拟器（点击顶部“模擬”）
完整移植 `reTerminal_Sticky_v2` 核心算法与三系统分区（Tri-Boot）逻辑：
- **三系统无缝切换与统一浮动菜单（`•••` / `sticky_menu.h`）**：
  - **`ota_0`（BLE 省电看板）**：
    - **星象弧时钟与气象看板**：1:1 移植 `sticky_astro.h`（NOAA 太阳赤纬日出日落公式 + 朔望月相 8 阶段）与 `sticky_lunar.h`（2023–2035 农历位图数据 + 节假日标记），搭配北欧小屋室内 SHT4x 温湿度、室外天气与 3 时段预报。
    - **语音备忘录与今日日程**：支持模拟录音状态栏、日程列表与时钟/备忘视图一键切换。
    - **12 只自选股看板（3 页）**：涵盖指数、ETF 与科技股，支持 `13:38` 收盘冻结标记与走势折线图。
    - **本机快速设置（双页 10 项）**：可直接在屏幕上切换“界面语言（繁體中文 ↔ English）”、“首页模式”、“休眠画面（万年历 ↔ 自定义图）”、“夜间极简省电”、“时钟轮播”、“按键蜂鸣器”、“静音时段”、“语音自动停止”、“敲击唤醒”与“家电防误触锁”，设置自动持久化至浏览器模拟 NVS（`localStorage`）。
    - **网页配网与管理热点（Web Studio AP）**：展示 `reTerminal-Sticky-Setup` 与 `http://192.168.4.1` 二维码引导页。
  - **`ota_1`（AI 语音与 Home Assistant 智能家居）**：
    - **AI 语音对话（Fast-PTT）**：支持在右侧面板直接输入语音指令或点击快捷词（如“打開客廳檯燈”、“關閉全部家電”、“開啟循環扇”、“記一下明天十點開會”），实时联动家电状态与备忘录。
    - **Home Assistant 双层家电控制**：第一层为 6 张大触控卡（客厅台灯、餐厅灯、卧室台灯、房间灯、循环扇、音响）；点击卡片右上角进入**第二层细调面板**（灯光亮度/色温、循环扇 PM2.5/AQI/滤网寿命/1–10 档风速/自动/夜间/摇头/定时、智能音箱曲目/音量/静音/快捷指令）。
    - **系统与硬件状态页**：实时查看电池电量、SHT4x 温湿度、Wi-Fi 信号强度与三分区状态。
  - **`ota_2`（CrossPoint 电子书阅读器）**：
    - 支持书柜选书、全屏阅读翻页、**横排/竖排实时切换**、阅读中录制语音笔记（`StickyVoiceNote` 顶部反白横幅）及离线队列同步。
    - **USB Serial 921600 双模副屏（整合于 `ota_0`）**：模拟 `STKY / EVNT` 921600 baud 高速串口副屏待机与电脑端推送帧画面。
- **万年历深度休眠待机（`sticky_sleep_calendar.h` Style 2）**：
  - 完整呈现当月农历、节气、节假日反白方块与周末灰底列，也可切换为自定义休眠图。
- **真机外壳与右侧实体三键（OK / UP / DOWN）1:1 交互**：
  - 还原纯白/冷灰磨砂外壳、冷白墨水屏色阶（`#eceeed` / `#cfd4d1` / `#666c68` / `#161817`）、底部 `Taurus x LHW` 铭牌，以及右侧由上至下 **OK（灰键）、UP（白键）、DOWN（白键）**。
  - 支持鼠标点击、长按 OK 键（中按开菜单 / 长按进休眠）及键盘快捷键（`↑` / `↓` / `Enter` / `M` / `Esc`）。

#### B. 原子化自由画布 UI 设计器（点击顶部“設計”）
- **13 个预设系统页面完全拆解为基础原子组件**：每一条装饰线、卡片外框、独立图标、文本标签、数值、进度条、折线图均可独立选中、双击改字、拖拽、缩放与改色。
- **画图工具式直观工具栏**：画布上方提供“选取 (`V`)”、“画矩形 (`R`)”、“画圆形 (`O`)”、“画直线 (`L`)”、“放文字 (`T`)”与“汇入图案”。
- **图片导入实时转黑白 / 4 灰阶点阵**：支持上传 PNG / JPG / SVG，提供 **Floyd-Steinberg / Atkinson / Bayer 4×4 / 双阈值** 实时抖动算法（Dithering）及黑白阈值、对比度微调。
- **零干扰设计体验**：在“設計”模式下编辑或切换页面时**绝不触发闪黑刷屏动画**；仅在进入“模擬”模式或手动点击刷屏测试按钮时才呈现真实的电子纸刷新效果。

#### C. 硬件规范防呆（UX Linter）、多框架代码导出与树莓派同步（点击右上“匯出”）
- **235 PPI 硬件防呆检查**：自动检测字号 `< 18px`、触控热区 `< 76×76px`、局部刷新 `x`/`w` 未对齐 `8px` 倍数，以及 1-bit 模式下误用中间灰阶，支持一键自动修复。
- **支持 6 种导出目标**：`Layout JSON IR`、`ESP-IDF C++`、`ESPHome Display Lambda`、`LVGL C Code`、`Adafruit_GFX / GxEPD2`、`AI Agent 实现 Prompt` 与 `480×800 原生 1:1 PNG 蓝图`。
- **树莓派后端直连**：搭配 `pi_services/sticky_notes_webhook.py` 提供 `/ui-studio/` 静态托管、一键推送休眠图（`/api/studio/sleep-image`）与项目云端同步（`/api/ui-studio/project`）。

### 3. 快速启动与开发命令

> **环境要求**：Node.js **20.19+**（推荐使用 Node.js 22 LTS）。

```bash
# 1. 进入目录并安装依赖
cd stickyui_studio
npm install

# 2. 启动本地开发服务器 (默认 http://localhost:3000)
npm run dev

# 3. 运行核心算法与模拟器单元测试
npx tsx --test src/utils/studio.test.ts

# 4. 运行 TypeScript 类型检查与生产构建
npm run lint
npm run build
```

### 4. 安全与隐私声明（GitHub 同步安全检查）
本仓库已完成敏感信息排查：
- **无硬编码密钥或凭证**：不包含任何真实 Wi-Fi 密码、Home Assistant Token、API Key 或私有云凭证。
- **设备标识符脱敏**：模拟器内置的 Home Assistant 实体 ID 均为通用示例 ID，不含真实设备序列号或 MAC 地址。
- **环境变量隔离**：`.gitignore` 已排除所有 `.env*`（仅保留 `.env.example` 模板）、私钥文件与本地测试缓存目录。

---

<a id="english"></a>

## English

### 1. Overview
**StickyUI Studio** is a browser-based **WYSIWYG Atomic Free-Canvas E-Paper UI Designer**, **100% Interactive `reTerminal_Sticky_v2` Tri-Boot Firmware Simulator**, and **Multi-Framework Code Generator** purpose-built for the **Seeed Studio reTerminal Sticky (3.97-inch, 235 PPI E-Paper display, 480×800 portrait / 800×480 landscape)**.

Designing e-paper interfaces involves strict physical and hardware constraints—9mm finger touch targets, 1-bit monochrome vs. 4-level grayscale (4G) waveform trade-offs, and 8-pixel byte alignment for partial refresh regions. StickyUI Studio lets developers visually compose interfaces with MS Paint / Figma simplicity, test the complete `reTerminal_Sticky_v2` firmware behavior interactively in the browser, export production-ready code for multiple embedded frameworks, and push 480×800 sleep screens directly to a connected Raspberry Pi host.

### 2. Key Features

#### A. 100% Interactive `reTerminal_Sticky_v2` Firmware Simulator (`模擬` Mode)
Faithfully ports the core C/C++ headers and Tri-Boot partition architecture from `reTerminal_Sticky_v2` into TypeScript:
- **Tri-Boot Architecture & Unified `•••` Floating System Menu (`sticky_menu.h`)**:
  - **`ota_0` (BLE Low-Power Dashboard)**:
    - **Sky Arch Clock & Weather Dashboard**: 1:1 port of `sticky_astro.h` (NOAA solar declination sunrise/sunset & 8-stage synodic moon phase) and `sticky_lunar.h` (2023–2035 lunar calendar bitmasks & holidays), paired with the Nordic House indoor SHT4x temperature/humidity graphic and 3-slot forecast.
    - **Voice Memo & Daily Agenda View**: Interactive memo recording states, agenda list, and instant Clock/Memo view toggle.
    - **12-Stock Portfolio (3 Pages)**: 4 stock cards per page with sparklines, price deltas, and `13:38` market-close freeze indicator.
    - **2-Page Local Quick Settings (10 NVS Options)**: Live on-screen toggling for Language (`zh-TW` ↔ `en-US`), Home View, Sleep Screen Style (Perpetual Lunar Calendar vs. Custom Image), Night Saver, Clock Carousel, Key Buzzer, Quiet Hours, VAD Auto-Stop, IMU Tap-to-Wake, and Smart Home Child Lock—persisted in simulated NVS (`localStorage`).
    - **Web Studio AP Setup Screen**: Displays the `reTerminal-Sticky-Setup` SoftAP and `http://192.168.4.1` QR code guide.
  - **`ota_1` (AI Voice Assistant & Home Assistant Smart Home)**:
    - **AI Voice Chat (Fast-PTT)**: Type natural language voice commands or click quick presets in the right hardware deck to control smart home devices or record voice memos live.
    - **2-Layer Home Assistant Control**: Layer 1 renders a 6-card touch grid (4 lights, air circulator fan, smart speaker). Tapping the top-right detail button opens **Layer 2 Fine Control** (Light brightness & color temperature in Kelvin; Fan PM2.5/AQI/Filter life, speed 1–10, Auto/Night/Oscillate/Sleep Timer; Smart Speaker transport, volume, mute, and quick commands).
    - **System & Hardware Status**: Live battery percentage, SHT4x temperature/humidity, Wi-Fi RSSI, and partition overview.
  - **`ota_2` (CrossPoint E-Book Reader)**:
    - Bookshelf browser, full-screen reader with page turns, live **Horizontal / Vertical CJK typography toggle**, in-book voice note recording banner (`StickyVoiceNote.cpp`), and offline queue sync.
    - **USB Serial 921600 Sub-Display Dual-Mode (integrated in `ota_0`)**: Simulates the `STKY / EVNT` 921600 baud USB serial sub-display standby screen and live host frame streaming.
- **Perpetual Lunar Calendar Deep Sleep (`sticky_sleep_calendar.h` Style 2)**:
  - Displays the full monthly calendar with lunar dates, solar terms, highlighted holidays, and shaded weekend columns, or switches to a custom sleep illustration.
- **Authentic Hardware Shell & Right-Edge Physical Side Keys (`OK` / `UP` / `DOWN`)**:
  - Models the matte white/cool-gray shell, cool-white e-paper 4-level grayscale palette (`#eceeed`, `#cfd4d1`, `#666c68`, `#161817`), bottom `Taurus x LHW` badge, and right-edge physical buttons ordered top-to-bottom: **OK (gray) → UP (white) → DOWN (white)**.
  - Supports short press, medium hold on OK (opens `•••` menu), long hold on OK (enters Deep Sleep), and keyboard shortcuts (`ArrowUp`, `ArrowDown`, `Enter`, `M`, `Escape`).

#### B. Atomic Free-Canvas WYSIWYG UI Editor (`設計` Mode)
- **13 Fully Decomposed Preset Pages**: Every border, divider line, standalone vector icon, text label, hero number, progress bar, and sparkline is an independent atomic widget that can be selected, double-clicked to edit text inline, dragged, resized, or grouped.
- **Direct Drawing Toolbar**: Quickly draw rectangles (`R`), circles (`O`), lines (`L`), text (`T`), or upload custom images directly onto the canvas.
- **Live Image-to-E-Paper Quantizer**: Import PNG/JPG/SVG assets and convert them in real time to 1-bit monochrome or 4-level grayscale using **Floyd-Steinberg**, **Atkinson**, **Bayer 4×4**, or **Threshold** dithering with adjustable threshold, contrast, and inversion.
- **Flicker-Free Editing**: E-paper refresh flashing is completely disabled during `設計` (Edit) mode for a smooth design workflow, activating only during `模擬` (Simulation) mode or manual refresh test triggers.

#### C. Hardware UX Linter, Multi-Framework Code Generator & Raspberry Pi Sync (`匯出`)
- **235 PPI UX & Hardware Linter**: Automatically flags fonts `< 18px`, touch targets `< 76×76px`, partial refresh widgets whose `x` or `w` are not multiples of `8px` (1-byte memory alignment), and intermediate grayscale colors used on 1-bit pages—with one-click auto-fix.
- **6 Export Targets**:
  1. **Layout JSON IR** (Full project schema for backup and re-import)
  2. **ESP-IDF C++** (Framebuffer drawing calls + `GT911` touch hit-test with optional `y_real = 800 - y_raw` Y-axis mirroring)
  3. **ESPHome Display Lambda** (`display:` lambda + `binary_sensor:` touch regions)
  4. **LVGL C Code** (`lv_obj_t` hierarchy and style definitions)
  5. **Adafruit_GFX / GxEPD2** (Arduino / PlatformIO drawing code + `PROGMEM` bitmaps)
  6. **AI Agent Implementation Prompt** + **Native 480×800 / 800×480 PNG Blueprint Download**
- **Direct Raspberry Pi Integration (`src/utils/piBridge.ts`)**: Hosted at `/ui-studio/` by `pi_services/sticky_notes_webhook.py`, supporting one-click 480×800 sleep screen push (`/api/studio/sleep-image`) and project backup/restore (`/api/ui-studio/project`).

### 3. Getting Started

> **Prerequisite**: Node.js **20.19+** (Node.js 22 LTS recommended).

```bash
# 1. Enter directory and install dependencies
cd stickyui_studio
npm install

# 2. Start the development server (http://localhost:3000)
npm run dev

# 3. Run unit tests (lunar/astro algorithms, quantizer, linter, exporters, firmware reducer)
npx tsx --test src/utils/studio.test.ts

# 4. Type-check and build for production
npm run lint
npm run build
```

- **Live Online Demo via GitHub Pages**: Enable **Settings → Pages → Source: GitHub Actions** to publish the interactive simulator automatically via [`.github/workflows/deploy-stickyui-pages.yml`](../.github/workflows/deploy-stickyui-pages.yml).

### 4. Security & Privacy Audit (GitHub Sync Ready)
- **Zero Hardcoded Secrets**: Contains no real API keys, Wi-Fi passwords, Home Assistant tokens, or cloud credentials.
- **Sanitized Demo Entities**: All simulated Home Assistant entity IDs (`light.living_desk_lamp`, `fan.smart_air_circulator`, `media_player.smart_voice_speaker`) use generic identifiers with zero personal serial numbers or MAC addresses.
- **Git Hygiene**: `.gitignore` excludes all `.env*` files (except the placeholder `.env.example`), private keys (`*.pem`, `*.key`), and temporary test/browser artifacts (`.playwright-cli/`, `.aistudio/`).

---

### Support the Author / 贊助作者

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

Copyright © 2026 **Taurus x LHW** (Liang). Licensed under [GNU AGPL-3.0](../LICENSE).
