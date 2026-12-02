# Changelog

All notable changes to **reTerminal Sticky Tri-Boot** are documented in this file.

## [v2.9.0] — 2026-12-02

### Brand Identity & Built-in E-Paper Artwork
- Embedded the geometric Taurus Bull brand emblem directly into firmware (`firmware/common/sticky_brand_logo.h`, 9.5 KB PROGMEM 1-bit bitmap) for both **`ota_0` cold-boot splash** and **default out-of-box sleep screen** across `ota_0` and `ota_1` (plus automatic `/sleep.bmp` export in `prepare_sd_card.py` for `ota_2`).
- Added Taurus brand logo & favicon across `README.md`, `web_flasher/index.html`, `web_flasher/sync.html`, and `stickyui_studio/`.

### Web USB Flasher, Portable Sync Control Center & StickyUI Studio Parity
- **StickyUI Studio 100% Tri-Boot Parity**: Removed legacy `ota_3` row from system menu (exact 4-row Tri-Boot + Sleep), added interactive **4-Grayscale Photo Watch Clock** preview, unified `"amount (pct%)"` stock format, and matched Taurus sleep image preview.
- **Portable Control Center (`web_flasher/sync.html`)**: Upgraded to a full BLE/USB hubless control center with live battery/SHT40 telemetry, remote page switching, 20-item bidirectional preferences form (`get_config` / `CMD_GET_CONFIG`), visual 3-page stock editor with `localStorage` persistence, multi-proxy Yahoo Finance fetcher, GPS/IP/city Open-Meteo weather with `weather_slots` + `lat`/`lon`, Notice/Memo/Agenda push tabs, USB 480×800 Floyd-Steinberg sleep image uploader (with one-click Taurus preset), active Disconnect + USB RTS wake, Screen Wake Lock, and Toast feedback.
- **Web USB Flasher (`web_flasher/index.html`)**: Added live cloud `.bin` readiness indicator, disabled unnecessary 15s Improv wait (`new_install_improv_wait_time: 0`), and added CH343P / Linux `dialout` / `BOOT+RESET` troubleshooting guide.

### Firmware & CI/CD Hardening
- **`ota_0` BLE Keepalive & Disconnect Fix (`main.cpp`)**: Interactive BLE sessions (`get_config`, `get_stocks`, `page`, `prefs`, `keepalive`) now promote out of `timerBleOnlyMode` and refresh activity timers on every chunk so transfers never drop after 2.2s.
- **CI/CD Pipeline**: Pinned Python 3.12, isolated ESPHome via `uv` symlink, pinned `platformio==6.1.19` and `crosspoint-reader` (`fed03d62`), disabled API Noise encryption on generic CI Web USB images for out-of-box HA onboarding, chained `deploy-stickyui-pages.yml` via `workflow_run`, and added fast `ci-lint.yml`.

## [v2.8.2] — 2026-12-01
- Added **4-Grayscale Photo Watch Clock** (`sticky_photo_clock.h`), 10-minute 4G scrub, Bayer twilight sky arch, and `G1`/`G2` hardware wire-bit fix.
- Hardened `ota_0` Web Studio with `X-Sticky-Pin` LAN auth, `0xE9` OTA header guard, atomic `.tmp` SD upload, and NimBLE 6-digit Passkey pairing (`pi_services/pair_sticky_ble.sh`).
- Extracted all 18 `ota_1` Home Assistant entities into `!secret ha_*` (`firmware/ota_1_voice/secrets.yaml.example`) and 7 webhook mappings into `pi_services/.env.example`.
- Unified stock output format to `"amount (pct%)"` across `sticky_stock_feed.py` and `usb_stock_sync.py`.
- Added cross-platform `Sticky_Toolbox.bat/.sh`, `update_sticky.bat/.sh`, SD power-cycle stability fixes, and `ota_2` `NotoSansTC` corruption fallback.

## [v2.6.0] — 2026-11-28
- Zero-stall e-ink UX overhaul (removed backdrop scrims, deferred 48KB frame cache writes, `20MHz` `ota_1` SPI).
- Zero-wake-overhead BQ27220 battery & EPD telemetry pipeline (`sticky_metrics.jsonl` + `/studio` dashboard).
- Style-2 frameless magazine perpetual calendar sleep screen and StickyUI Studio initial integration.
