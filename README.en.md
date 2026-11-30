# reTerminal Sticky — 32MB Tri-Boot E-Paper Dashboard, AI Voice Terminal & E-Reader

**Languages**: [繁體中文](./README.md) | [简体中文](./README.zh-CN.md) | [English](./README.en.md) | [日本語](./README.ja.md) | [한국어](./README.ko.md) | [Español](./README.es.md) | [Deutsch](./README.de.md) | [Français](./README.fr.md)

[![StickyUI Studio Simulator](https://img.shields.io/badge/Live_Simulator-StickyUI_Studio-8A2BE2?logo=github)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/)
[![Web USB Flasher](https://img.shields.io/badge/Web_Flasher-USB_One--Click-ff6f00?logo=espressif)](https://taurus-agent-hw.github.io/reTerminal_Sticky_v2/flash/)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

[![Target Hardware](https://img.shields.io/badge/Hardware-Seeed%20reTerminal%20Sticky%20(ESP32--S3R8)-2ea44f)](https://www.seeedstudio.com/sticky/docs/zh/device-guide/hardware-overview/)
[![Flash Layout](https://img.shields.io/badge/Flash-32MB%20DIO%20%40%2080MHz%20(Tri--Boot)-blue)](./config/partitions.csv)
[![PSRAM](https://img.shields.io/badge/PSRAM-8MB%20Octal%20PSRAM-orange)](./docs/03_%E7%B3%BB%E7%B5%B1%E6%9E%B6%E6%A7%8B%E8%88%87%E8%85%B3%E6%9C%AC%E7%B8%BD%E8%A1%A8.md)

A custom **Tri-Boot (`v2.7`)** firmware suite and **Raspberry Pi (Home Assistant / Gemini / OpenClaw AI / Caddy HTTPS / BLE)** full-stack integration for the **Seeed Studio reTerminal Sticky** (`ESP32-S3R8`, 512KB SRAM / 8MB Octal PSRAM, 32MB QSPI Flash, 3.97" 800×480 4-grayscale e-paper display, GT911 capacitive touch, LSM6DS3TR-C IMU, CH343P USB-UART0, 750mAh battery).

---

## Core Features & Tri-Boot Architecture

All application partitions and `coredump` are 64KB-aligned and **strictly constrained within the first 16MB (`<= 0x1000000`)**, unified on `DIO / 80MHz / 32MB` Flash with 8MB Octal PSRAM:

| Partition (`Offset` / Size) | System Role | Wireless & Power Strategy | Display Mode | Key Capabilities & Interactions |
| :--- | :--- | :--- | :--- | :--- |
| **`ota_0`** *(Default)*<br>`0x020000` · `4.00 MB` | **BLE Dashboard + CH343P USB Secondary Display (Dual-Mode)** | BLE Peripheral (`WRITE_NR` + `TX_CHAR` BQ27220/EPD/wakeup telemetry) + market-hours Burst Wi-Fi; auto-switches to USB display on `UART0 @ 921600` `"STKY"` header | 8px-aligned `displayWindow` partial updates (scrim removed + deferred Flash cache save); Mode B 4-grayscale for stocks | **Time-First Minimalist Dashboard**: no-`%` top-left battery (`!` alert `<=20%`, bolt overlay on USB/charging) + single top-right `≡` menu + bottom-centered `▬ • • •` capsule; **layered Celestial + Weather Arch** (non-overlapping upper sun/moon & horizon clouds, `↑`/`↓` horizon times, zero captions); **`156px` (Portrait) / `168px` (Landscape 55%/45%)** clock + `MM/DD [W] 農 M/D` weekday pill; **Nordic house** indoor/outdoor temp & conditional rain; unboxed 3-slot **`44px` hourly forecast** (night-aware crescent moon) |
| **`ota_1`**<br>`0x420000` · `4.81 MB` | **Wi-Fi Real-Time AI Voice & Smart Home Terminal** (ESPHome) | 2.4GHz Wi-Fi (`fast_connect`) + Noise-encrypted API + reversible Captive Portal; direct Pi `gemini-2.5-flash-lite` (zero-thinking, compact code schema) voice router + **Home Lock** dedicated panel sleep | `seeed-reterminal-sticky-gray4` **`20MHz` SPI** + no-scrim `monochrome_partial_updates` + `15ms` deduplication | Page 0: live recording timer + "Text-only reply" toggle; Page 1: **4 large tiles per page** (`1/2 ▶`), dynamic NVS HA entities, optimistic instant inversion & Layer 2 sliders; unified `≡` + `▬ • •` shell; HA `Awake Seconds` / `EPD Refresh` / `Home Lock` diagnostic sensors |
| **`ota_2`**<br>`0x8F0000` · `7.00 MB` | **CrossMux E-Reader + 60s Voice Reading Notes** | Radios off by default; temporary Wi-Fi burst via private Root CA HTTPS to upload notes; queues to `/notes/queue/`, moves to `/notes/archive/` (retains 50), and syncs summaries to `ota_0` / `sticky_memos.json` | 4-grayscale anti-aliased text (CFF `.otf`) + 4-grayscale `.xtch` | Built-in **`en,ZH_TW` bilingual UI** (`674` Traditional Chinese strings); reads `.epub` / `.txt` / `.xtch`; **short-press `OK` or double-tap top-right** for **60s PSRAM chunked (`30 × 64 KB`) zero-SPI2 recording**; `≡` menu supports queue flush & `fast_switch` |

> **v2.7 StickyUI Studio, Web USB Flasher & Multilingual Docs Upgrade**:
> - **StickyUI Studio & GitHub Pages Simulator**: Added [`stickyui_studio/`](./stickyui_studio/README.md) — WYSIWYG atomic UI editor, 1:1 `ota_0..2` firmware simulator, 235 PPI UX linter, 6-framework code generator, and Pi `/ui-studio/` hosting & cloud project sync.
> - **Web USB One-Click Flasher & Zero-Secret CI**: Added [`web_flasher/`](./web_flasher/index.html) (ESP Web Tools) and GitHub Actions workflows for automated generic Tri-Boot firmware builds & GitHub Pages deployment.
> - **Firmware Polish & Flash Longevity**: Updated `OK` long-press thresholds to `800ms / 3000ms / 4200ms` (with `ota_1` on-screen feedback pill), converted `sticky_frame_cache.h` invalidation to O(1) single-tombstone writes, added `ota_0` RTC BSSID/channel fast Wi-Fi reconnect & `15dBm` TxPower surge cap, consolidated USB sub-display into `ota_0` (removing standalone `ota_3_usb_display`), and added 8-language README navigation.

> **v2.6 Responsiveness & Power Telemetry Overhaul**:
> - **Zero-Stall E-Ink UX**: Eliminated full-screen dot scrims across modals, deferred 48KB Flash frame cache writes until deep sleep, maintained `160–240 MHz` interactive CPU windows on `ota_0`, raised `ota_1` `epaper_spi` clock to `20MHz`, and deduplicated HA state repaints.
> - **Zero-Wake-Overhead Telemetry**: `ota_0` collects `BQ27220` (`mV`/`mA`/`mAh`) + `RTC_DATA_ATTR` wakeup/awake/EPD counts piggybacked on existing BLE pushes into `pi_services/data/sticky_metrics.jsonl`; `/studio` adds a **Telemetry & Battery** tab (`/api/studio/metrics`) tracking `%/hr` drain and Gemini/HA pipeline latencies.
> - **Perpetual Calendar Sleep & Local Preferences**: Style-2 borderless magazine perpetual calendar on manual deep sleep plus on-device, AP Web Studio, and Pi `/studio` preference sync.

### Hardware Safety & Unified Cross-System Gestures
- **Two-Stage `GPIO4 (OK/AI)` Long Press & Release Debounce**:
  1. Hold **`800ms`** → single short beep (`2000Hz 20ms`) → release between `800ms–4199ms` to open the 4-row `•••` system menu.
  2. Hold to **`3000ms`** → triple warning beep → at **`4200ms`** enters safe deep sleep; runs `waitForWakeButtonsRelease()` (`GPIO4` stable `HIGH` for `50ms`, `3s` timeout) before arming `EXT1 (ANY_LOW)` to prevent instant accidental wakeups.
- **Boot Escape Hatch**: Hold **`UP (GPIO5)` + `DOWN (GPIO6)` for `300ms`** at boot/reset to force-switch back to `ota_0`.
- **Conditional IMU Double-Tap Wake**: `LSM6DS3TR-C (GPIO7)` wake is enabled only on USB power (Dock Mode) or when explicitly enabled in `/sticky/ota0_config.json`, preserving microamp-level battery standby.

---

## Repository Structure

```text
reTerminal_Sticky/
├── README.md                          # Traditional Chinese overview & quickstart (plus README.*.md translations)
├── README.en.md                       # English overview & quickstart
├── LICENSE                            # GNU AGPL-3.0 License
├── .gitignore                         # Excludes real credentials, personal stocks, runtime caches, build artifacts
├── .github/
│   ├── FUNDING.yml                    # GitHub Sponsor metadata
│   └── workflows/                     # CI generic firmware builds & GitHub Pages deployment
├── config/
│   ├── partitions.csv                 # 32MB Tri-Boot asymmetric partition table (App + Coredump <= 16MB)
│   ├── stocks.example.json            # Watchlist template (copy to config/stocks.json, gitignored)
│   ├── ha_sticky_package.yaml         # Home Assistant bidirectional dashboard, notifications & page-control package
│   ├── pi_services.env.example        # Raspberry Pi services, MicroSD scripts & Caddy TLS env template
│   ├── secrets.yaml.example           # ESPHome Wi-Fi / API encryption key template
│   └── sticky_wifi_secrets.h.example  # ota_0 / ota_2 compile-time Wi-Fi & TLS CA template
├── docs/                              # Architecture, planning, troubleshooting & roadmap docs (ZH-TW)
├── firmware/
│   ├── common/                        # Shared HAL, IMU, MultiBoot, calendar sleep, chunked audio, prefs, SD bridge & fonts
│   ├── ota_0_ble_board/               # ota_0: BLE dashboard + USB secondary display + AP/STA Web Studio (PlatformIO)
│   ├── ota_1_voice/                   # ota_1: ESPHome voice & HA Layer 2 control YAML, helpers & CJK glyph table
│   ├── ota_2_crosspoint_custom/       # ota_2: CrossMux i18n/patches & 60s PSRAM chunked voice-note module
│   ├── partitions.bin                 # Compiled partition table binary (3,072 B)
│   └── otadata_*.bin                  # OTA boot slot pointer images (otadata_initial / ota0..2)
├── pi_services/
│   ├── sticky_stock_feed.py           # TWSE/YF quotes, US after-hours, 13:38 freeze, prefs & memo state machine
│   ├── sticky_ble_publisher.py        # Passive BLE scanner & dynamic dashboard advertiser daemon
│   ├── sticky_notes_webhook.py        # Voice-note webhook, Sticky Studio web UI, Burst Wi-Fi & HA control endpoints
│   ├── sticky_studio_html.py          # Sticky Studio single-page web console HTML/Canvas dithering module
│   └── usb_display_host.py            # CH343P USB secondary display host driver (921600 baud STKY/EVNT)
├── scripts/
│   ├── build_all.sh                   # Linux/Pi isolated Tri-Boot build script (supports --slot & --flash)
│   ├── build_and_flash.ps1            # Windows PowerShell Tri-Boot build & 2Mbps flash script
│   ├── flash_phase1_init.sh           # Phase 1 flash: DIO Bootloader + partition table + otadata
│   ├── flash_all.sh                   # High-speed Tri-Boot flasher (2M baud with 921600 fallback, --slot / --wifi)
│   ├── gen_otadata.py                 # Generate 8KB otadata images
│   ├── prepare_sd_card.py             # MicroSD setup, CJK font extraction, SHA-256 dedup & EPUB/XTCH conversion
│   ├── set_sleep_image.py             # Convert image to 480x800 dithered sleep wallpaper (--usb / --sd-root / --clear)
│   ├── gen_sticky_calendar_font.py    # Generate Style-2 perpetual calendar bitmap font header
│   ├── gen_sticky_fonts.py            # Generate ota_0 20/26/28/30/36/42/88/120/142/156/168px bitmap font headers
│   └── gen_sticky_note_font.py        # Generate ota_2 20px voice-banner font subset
├── stickyui_studio/                   # StickyUI Studio visual UI editor & Tri-Boot simulator (React + Vite)
├── web_flasher/                       # Browser Web USB flasher page & manifest.json (ESP Web Tools)
└── systemd/
    ├── caddy_sticky.snippet           # Caddy HTTPS/WSS reverse proxy snippet
    ├── sticky-ble-publisher.service
    └── sticky-notes-webhook.service
```

---

## Security & Configuration Templates (Required Before Deployment)

This repository **contains no plaintext passwords, personal watchlists, book lists, personal HA entity IDs, API tokens, or private keys**. Copy the templates below before deploying (real files are gitignored):

```bash
# 1. Backend environment variables & STICKY_TIMEZONE (chmod 600)
cp config/pi_services.env.example pi_services/.env && chmod 600 pi_services/.env

# 2. Stock watchlist (falls back to stocks.example.json if omitted)
cp config/stocks.example.json config/stocks.json

# 3. ESPHome secrets (placed alongside firmware/ota_1_voice/ for !secret)
cp config/secrets.yaml.example firmware/ota_1_voice/secrets.yaml && chmod 600 firmware/ota_1_voice/secrets.yaml

# 4. C++ firmware timezone, Wi-Fi & optional private Root CA (for ota_0 Burst Wi-Fi & ota_2 note uploads)
mkdir -p firmware/ota_2_config
cp config/sticky_wifi_secrets.h.example firmware/ota_2_config/sticky_wifi_secrets.h
chmod 600 firmware/ota_2_config/sticky_wifi_secrets.h
```

---

## Quick Start (Build, Flash & Operate)

### 1. MicroSD Card & Build Fonts (FAT32 MBR, 32KB cluster)
```bash
${STICKY_VENV_PYTHON} scripts/prepare_sd_card.py --ebook-src /path/to/ebooks --sd-root /mnt/sticky_sd

# Or prepare only the ESPHome compile font without mounting an SD card:
${STICKY_VENV_PYTHON} scripts/prepare_sd_card.py --build-fonts-only
```

### 2. Isolated Tri-Boot Firmware Build
```bash
# Build all three slots (isolates ota_0 in ~/.platformio-ota0 to avoid framework collisions)
bash scripts/build_all.sh --slot all

# Rebuild a single slot and flash at 2,000,000 baud
bash scripts/build_all.sh --slot 0 --flash /dev/ttyACM0
```

### 3. Flash Initialization & High-Speed Flashing (`/dev/ttyACM0`)
```bash
# Phase 1: Flash DIO/80MHz Bootloader (0x0) + partition table (0x8000) + otadata_initial (0xf000)
bash scripts/flash_phase1_init.sh /dev/ttyACM0

# Full Tri-Boot flash (2,000,000 baud default, auto-fallback to 921600)
bash scripts/flash_all.sh /dev/ttyACM0

# Fast single-slot flash
bash scripts/flash_all.sh --slot 0
bash scripts/flash_all.sh --slot 2
bash scripts/flash_all.sh --slot 1 --wifi <DEVICE_IP>
```

### 4. Deploy Raspberry Pi Services & Home Assistant
```bash
export STICKY_HOME_DIR=/path/to/reterminal-sticky
envsubst < systemd/sticky-ble-publisher.service > ~/.config/systemd/user/sticky-ble-publisher.service
envsubst < systemd/sticky-notes-webhook.service > ~/.config/systemd/user/sticky-notes-webhook.service
systemctl --user daemon-reload && systemctl --user enable --now sticky-ble-publisher.service sticky-notes-webhook.service
```
- **Home Assistant**: Import [config/ha_sticky_package.yaml](./config/ha_sticky_package.yaml) into HA `packages/` and set `sticky_sync_auth: "Bearer <YOUR_STICKY_SYNC_TOKEN>"` in HA `secrets.yaml`.
- **Caddy HTTPS**: See [systemd/caddy_sticky.snippet](./systemd/caddy_sticky.snippet) and inject `${STICKY_DOMAIN}`, `${STICKY_CADDY_PORT}`, `${STICKY_WEBHOOK_PORT}`, `${STICKY_TLS_CERT}`, and `${STICKY_TLS_KEY}`.


## References & Acknowledgments

This project draws architectural and design inspiration from the following open-source projects and community discussions:

- **Hardware & Home Assistant Dashboard Design**:
  - [Seeed-Projects/OSHW-reTerminal-Sticky](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky)
  - [Seeed-Projects/esphome-reterminal-e1003-workspace](https://github.com/Seeed-Projects/esphome-reterminal-e1003-workspace)
  - [allenbina/reTerminal_E1001_homeassistant](https://github.com/allenbina/reTerminal_E1001_homeassistant)
- **E-Paper Drivers & Ultra-Low Power**:
  - [usetrmnl/trmnl-firmware](https://github.com/usetrmnl/trmnl-firmware)
  - [ZinggJM/GxEPD2](https://github.com/ZinggJM/GxEPD2)
  - [CtrlAltcouk/inkpanel](https://github.com/CtrlAltcouk/inkpanel)
- **Scheduling & Perpetual Calendar**:
  - [fatihak/InkyPi](https://github.com/fatihak/InkyPi)
  - [xiaolu1990/ESP_Calendar](https://github.com/xiaolu1990/ESP_Calendar)
  - [85916131/InkCalendar](https://github.com/85916131/InkCalendar)
- **ESP32-S3 Voice Interaction & VAD**:
  - [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32)
  - [esphome/home-assistant-voice-pe](https://github.com/esphome/home-assistant-voice-pe)
  - [microsoft/opus-vad](https://github.com/microsoft/opus-vad)

## License

This project is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** — see the [LICENSE](./LICENSE) file for details.

## Support This Project

If you find this project helpful, consider buying me a coffee to support ongoing development:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-taurus.lhw-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/taurus.lhw)

## StickyUI Studio — Browser UI Designer & v2 Firmware Simulator
- Full trilingual documentation: [stickyui_studio/README.md](./stickyui_studio/README.md)
- **Live Browser Simulation (GitHub Pages)**: Includes [`.github/workflows/deploy-stickyui-pages.yml`](./.github/workflows/deploy-stickyui-pages.yml) to publish the interactive Tri-Boot simulator automatically on GitHub Pages.
- **Local / Raspberry Pi Hosting** (Node.js 20.19+): Run `cd stickyui_studio && npm install && npm run build`, then open `/ui-studio/` on your Pi webhook server.

## Browser Web USB Flasher (ESP Web Tools)
- Pre-configured [`web_flasher/index.html`](./web_flasher/index.html) and [`web_flasher/manifest.json`](./web_flasher/manifest.json) published automatically to `/flash/` via GitHub Pages.
- Plug in via USB-C using desktop Chrome/Edge to flash generic Tri-Boot binaries without installing local toolchains, then configure Wi-Fi via `ota_0` Web Studio AP or `ota_1` Improv Serial.
