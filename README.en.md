# reTerminal Sticky — 32MB Tri-Boot E-Paper Dashboard, AI Voice Terminal & E-Reader

[繁體中文](./README.md) | **English**

[![Target Hardware](https://img.shields.io/badge/Hardware-Seeed%20reTerminal%20Sticky%20(ESP32--S3R8)-2ea44f)](https://www.seeedstudio.com/sticky/docs/zh/device-guide/hardware-overview/)
[![Flash Layout](https://img.shields.io/badge/Flash-32MB%20DIO%20%40%2080MHz%20(Tri--Boot)-blue)](./config/partitions.csv)
[![PSRAM](https://img.shields.io/badge/PSRAM-8MB%20Octal%20PSRAM-orange)](./docs/03_%E7%B3%BB%E7%B5%B1%E6%9E%B6%E6%A7%8B%E8%88%87%E8%85%B3%E6%9C%AC%E7%B8%BD%E8%A1%A8.md)

A custom **Tri-Boot (`v2.5`)** firmware suite and **Raspberry Pi (Home Assistant / OpenClaw AI / Caddy HTTPS / BLE)** full-stack integration for the **Seeed Studio reTerminal Sticky** (`ESP32-S3R8`, 512KB SRAM / 8MB Octal PSRAM, 32MB QSPI Flash, 3.97" 800×480 4-grayscale e-paper display, GT911 capacitive touch, LSM6DS3TR-C IMU, CH343P USB-UART0, 750mAh battery).

---

## Core Features & Tri-Boot Architecture

All application partitions and `coredump` are 64KB-aligned and **strictly constrained within the first 16MB (`<= 0x1000000`)**, unified on `DIO / 80MHz / 32MB` Flash with 8MB Octal PSRAM:

| Partition (`Offset` / Size) | System Role | Wireless & Power Strategy | Display Mode | Key Capabilities & Interactions |
| :--- | :--- | :--- | :--- | :--- |
| **`ota_0`** *(Default)*<br>`0x020000` · `4.00 MB` | **BLE Dashboard + CH343P USB Secondary Display (Dual-Mode)** | BLE Peripheral (`50–100ms` fast interactive advertising) + market-hours disconnect Burst Wi-Fi; auto-switches to USB display on `UART0 @ 921600` `"STKY"` frame header (supports Windows/Pi screen mirroring) | 1-bit `FAST_REFRESH` for dashboard; **1-bit + 4-grayscale zlib** for USB display | Page 0: **Designer clock (`kFont120`) + mechanical day/night moon phase + SHT40 indoor temp/humidity + NVS outdoor weather / Memo list (local confirm-delete, separate `Pending(N)` & total count)**; default **auto IMU 0°/180° rotation**; `•••` menu with **13 on-device quick settings** (PC-free) & **Web Studio** (dynamic HA devices, Wi-Fi list, cloud endpoints); bottom-aligned touch targets |
| **`ota_1`**<br>`0x420000` · `4.81 MB` | **Wi-Fi Real-Time AI Voice & Smart Home Terminal** (ESPHome) | 2.4GHz Wi-Fi (`fast_connect`) + Noise-encrypted API + reversible Captive Portal; **no SD card mounting**; auto-reverts to `ota_0` after `60s/120s` idle on battery (stays active when USB `GPIO9` powered) | `seeed-reterminal-sticky-gray4` + `monochrome_partial_updates: true` (`full_update_every: 30`) | Page 0: **Live recording timer (`● Listening · 04s`)** + "Text-only reply" mute toggle + bottom-aligned large buttons; Page 1: **Dynamic NVS HA device names/entities (no recompile) + optimistic instant inversion feedback (zero 650ms lag, `transition: "0"`) + Layer 2 sliders & scenes**; auto IMU 0°/180° rotation, coalesced key queue, 400kHz touch I²C & instant touch beep |
| **`ota_2`**<br>`0x8F0000` · `7.00 MB` | **CrossMux E-Reader + 60s Voice Reading Notes** | Radios off by default; temporary Wi-Fi burst via private Root CA HTTPS to upload notes; queues to `/notes/queue/`, moves to `/notes/archive/` (retains 50) on success, and syncs summaries to `ota_0` / `sticky_memos.json` | 4-grayscale anti-aliased text (CFF `.otf`) + 4-grayscale `.xtch` | Built-in **`en,ZH_TW` bilingual UI** (`674` Traditional Chinese strings); reads `.epub` / `.txt` / `.xtch`; **short-press `OK` or double-tap top-right** for **60s PSRAM non-contiguous 64KB chunked (`30 × 64 KB`) zero-SPI2 recording**; `•••` menu supports one-tap queue flush & `fast_switch` |

> **v2.5 Perpetual Calendar Deep Sleep & Zero-Recompile Local Preferences (`sticky_sleep_calendar.h` / `sticky_preferences.h`)**: Manual deep sleep defaults to **Style-2 borderless magazine-style perpetual calendar** with **25% 1-bit light-gray halftone pill badges** for national holidays (distinct from inverted today and bold weekends), waking automatically at `00:00:30` local time to flip the date. Rotation, locale, power-saving, sleep mode, hotspot hide/PIN, and fast-switch can all be toggled directly on `ota_0`, while the 6 HA device tiles, Wi-Fi list, and server endpoints can be updated via Web Studio into SD & shared NVS without reflashing.

### Hardware Safety & Unified Cross-System Gestures
- **Two-Stage `GPIO4 (OK/AI)` Long Press & Release Debounce**:
  1. Hold **`600ms`** → single short beep (`2000Hz 20ms`) → release between `600ms–3499ms` to open the 4-row `•••` system menu.
  2. Hold to **`3000ms`** → triple warning beep → at **`3500ms`** enters safe deep sleep; runs `waitForWakeButtonsRelease()` (`GPIO4` stable `HIGH` for `50ms`, `3s` timeout) before arming `EXT1 (ANY_LOW)` to prevent instant accidental wakeups.
- **Boot Escape Hatch**: Hold **`UP (GPIO5)` + `DOWN (GPIO6)` for `300ms`** at boot/reset to force-switch back to `ota_0`.
- **Conditional IMU Double-Tap Wake**: `LSM6DS3TR-C (GPIO7)` wake is enabled only on USB power (Dock Mode) or when explicitly enabled in `/sticky/ota0_config.json`, preserving microamp-level battery standby.

---

## Repository Structure

```text
reTerminal_Sticky/
├── README.md                          # Traditional Chinese overview & quickstart
├── README.en.md                       # English overview & quickstart
├── .gitignore                         # Excludes real credentials, personal stocks, runtime caches, build artifacts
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
│   ├── ota_3_usb_display/             # Standalone USB display firmware (PlatformIO)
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
│   ├── gen_sticky_fonts.py            # Generate ota_0 20/26/88/120px bitmap font headers
│   └── gen_sticky_note_font.py        # Generate ota_2 20px voice-banner font subset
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
