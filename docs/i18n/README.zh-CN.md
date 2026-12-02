# reTerminal Sticky — 32MB 三系统电子纸看板、AI 语音终端与阅读器

**Languages**: [繁體中文](../../README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

针对 **Seeed Studio reTerminal Sticky**（ESP32-S3R8、32MB QSPI Flash、8MB Octal PSRAM、3.97 英寸 800×480 4 灰阶电子纸）打造的三系统双模（Tri-Boot v2.8.2）定制固件、Raspberry Pi 全栈后端与 **StickyUI Studio** 浏览器可视化编辑器/模拟器。

## 核心架构（Tri-Boot 32MB Flash）
| 分区 | 偏移 / 大小 | 角色与核心能力 |
| :--- | :--- | :--- |
| `ota_0`（默认） | `0x020000` · 4.00 MB | BLE 省电时钟气象/股票看板 ＋ CH343P USB 副屏 ＋ 本机 AP 网页控制台 |
| `ota_1` | `0x420000` · 4.81 MB | ESPHome AI 语音助手（Gemini 分流）＋ Home Assistant 双层家电控制面板 |
| `ota_2` | `0x8F0000` · 7.00 MB | CrossMux 繁中/英文电子书阅读器（EPUB/TXT/XTCH）＋ 60 秒 PSRAM 分块语音笔记 |

## 在线模拟与浏览器 USB 刷机（GitHub Pages）
- **在线模拟器与 UI 编辑器**：内置 `stickyui_studio/`（详见 [stickyui_studio/README.md](../../stickyui_studio/README.md)），开启 GitHub Pages（Source: GitHub Actions）即可在线交互模拟三系统画面。
- **浏览器 USB 一键刷机**：内置 `web_flasher/`（ESP Web Tools / WebSerial），使用桌面版 Chrome / Edge 连接 USB-C 即可免配置环境刷入通用固件。

## 快速开始
```bash
# 1. 复制配置模板（本仓库不含任何明文密码或私有密钥）
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env
cp config/stocks.example.json config/stocks.json
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 2. 编译与烧录三系统（Linux / Raspberry Pi）
bash scripts/build_all.sh --slot all
bash scripts/flash_all.sh /dev/ttyACM0

# 3. 构建 StickyUI Studio 前端（需 Node.js 20.19+）
cd stickyui_studio && npm install && npm run build
```

## 安全与去识别化声明
所有 Home Assistant 示例实体均已去识别化（如 `light.living_desk_lamp`、`fan.smart_air_circulator`、`media_player.smart_voice_speaker`），不包含任何 API Key、Wi-Fi 密码或设备硬件序列号。完整文档请参阅 [繁體中文 README.md](../../README.md) 或 [English README.en.md](./README.en.md)。

## 支持作者
如果本项目对您有帮助，欢迎请作者喝杯咖啡支持持续维护与功能开发：

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
