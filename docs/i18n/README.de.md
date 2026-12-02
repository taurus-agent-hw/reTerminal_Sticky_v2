# reTerminal Sticky — 32MB Tri-Boot E-Paper Dashboard, KI-Sprachterminal & E-Reader

**Languages**: [繁體中文](../../README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

Vollständige **Tri-Boot (v2.8.2)**-Firmware- und Raspberry-Pi-Plattform für **Seeed Studio reTerminal Sticky** (ESP32-S3R8, 32MB QSPI Flash, 8MB Octal PSRAM, 3,97" 800×480 4-Graustufen-E-Paper) inklusive des browserbasierten UI-Designers & Simulators **StickyUI Studio**.

## Tri-Boot-Partitionierung (32MB Flash)
| Partition | Offset / Größe | Funktion |
| :--- | :--- | :--- |
| `ota_0` (Standard) | `0x020000` · 4.00 MB | BLE-Energiespar-Dashboard (Uhr, Wetter, Aktien) + CH343P USB-Zweitdisplay + lokales AP Web Studio |
| `ota_1` | `0x420000` · 4.81 MB | ESPHome KI-Sprachassistent (Gemini) + 2-stufige Home-Assistant-Gerätesteuerung |
| `ota_2` | `0x8F0000` · 7.00 MB | CrossMux E-Book-Reader (EPUB/TXT/XTCH) + 60s PSRAM-Sprachnotizen |

## Online-Simulator & Browser-USB-Flasher (GitHub Pages)
- **StickyUI Studio**: In `stickyui_studio/` enthalten (Details in [stickyui_studio/README.md](../../stickyui_studio/README.md)). Mit aktiviertem GitHub Pages (Source: GitHub Actions) läuft der Simulator direkt im Browser.
- **Web USB Flasher**: Über `web_flasher/` (**ESP Web Tools / WebSerial**) lässt sich generische Firmware per USB-C direkt in Chrome/Edge flashen.

## Schnellstart
```bash
# 1. Konfigurationsvorlagen kopieren (keine Passwörter oder API-Schlüssel im Repo)
cp pi_services/.env.example pi_services/.env && chmod 600 pi_services/.env
cp config/stocks.example.json config/stocks.json
cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 2. Firmware kompilieren & flashen (Linux / Raspberry Pi)
bash scripts/build_all.sh --slot all
bash scripts/flash_all.sh /dev/ttyACM0

# 3. StickyUI Studio bauen (Node.js 20.19+ erforderlich)
cd stickyui_studio && npm install && npm run build
```

## Sicherheit & Datenschutz
Alle Home-Assistant-Beispielentitäten sind anonymisiert (`light.living_desk_lamp`, `fan.smart_air_circulator`, `media_player.smart_voice_speaker`) und enthalten keine Seriennummern oder Zugangsdaten. Vollständige Dokumentation: [README.en.md](./README.en.md).

## Projekt unterstützen (Support)
Wenn dir dieses Projekt hilft, kannst du den Entwickler gerne mit einem Kaffee unterstützen:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)
