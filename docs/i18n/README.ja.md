# reTerminal Sticky — 32MB トライブート電子ペーパーダッシュボード・AI音声端末・電子書籍リーダー

**Languages**: [繁體中文](../../README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

**Seeed Studio reTerminal Sticky**（ESP32-S3R8、32MB QSPI Flash、8MB Octal PSRAM、3.97インチ 800×480 4階調電子ペーパー）向けの **Tri-Boot（v2.9.0）カスタムファームウェア**、Raspberry Pi 連携バックエンド、およびブラウザベース UI エディタ／シミュレータ **StickyUI Studio** の統合プロジェクトです。

## Tri-Boot パーティション構成（32MB Flash）
| スロット | オフセット / 容量 | 役割と主な機能 |
| :--- | :--- | :--- |
| `ota_0`（既定） | `0x020000` · 4.00 MB | BLE 省電力時計・天気・株価ダッシュボード ＋ CH343P USB サブディスプレイ ＋ 本体 AP Web 設定 |
| `ota_1` | `0x420000` · 4.81 MB | ESPHome AI 音声アシスタント（Gemini 連携）＋ Home Assistant 2階層家電コントロール |
| `ota_2` | `0x8F0000` · 7.00 MB | CrossMux 電子書籍リーダー（EPUB/TXT/XTCH）＋ 60秒 PSRAM 音声メモ録音 |

## ブラウザシミュレータ & Web USB フラッシャー（GitHub Pages）
- **StickyUI Studio**：`stickyui_studio/` に同梱（詳細は [stickyui_studio/README.md](../../stickyui_studio/README.md)）。GitHub Pages（Source: GitHub Actions）を有効にすると、ブラウザ上で実機 UI をそのままシミュレーションできます。
- **Web USB フラッシャー**：`web_flasher/`（ESP Web Tools / WebSerial）により、デスクトップ版 Chrome / Edge から USB-C 接続のみで汎用ファームウェアを直接書き込み可能です。

## クイックスタート
```bash
# 1. 設定テンプレートをコピー（機密情報・パスワードはリポジトリに含まれません）
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env
cp config/stocks.example.json config/stocks.json
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 2. ファームウェアのビルドと書き込み（Linux / Raspberry Pi）
bash scripts/build_all.sh --slot all
bash scripts/flash_all.sh /dev/ttyACM0

# 3. StickyUI Studio のビルド（Node.js 20.19+ 必須）
cd stickyui_studio && npm install && npm run build
```

## セキュリティとプライバシー
すべての Home Assistant サンプルエンティティは汎用名（`light.living_desk_lamp`、`fan.smart_air_circulator` 等）に統一されており、API キー、Wi-Fi パスワード、実機のシリアル番号は一切含まれていません。詳細は [README.en.md](./README.en.md) をご参照ください。

## 開発者を支援する (Support)
このプロジェクトが役に立ったら、コーヒー一杯で開発を応援していただけると嬉しいです：

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
