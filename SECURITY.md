# Security Policy

## Zero-Secret Repository Policy
This repository strictly excludes all real credentials, Wi-Fi passwords, API tokens, Home Assistant entity IDs tied to hardware serials, and TLS private keys. All runtime secrets must stay in gitignored local files copied from `.example` templates:
- `pi_services/.env` (from `pi_services/.env.example`, `chmod 600`)
- `firmware/ota_1_voice/secrets.yaml` (from `firmware/ota_1_voice/secrets.yaml.example`, `chmod 600`)
- `firmware/ota_2_config/sticky_wifi_secrets.h` (from `config/sticky_wifi_secrets.h.example`, `chmod 600`)
- `config/stocks.json` (from `config/stocks.example.json`)

## Device Security Highlights (v2.9.0)
- **BLE Security**: `ota_0` enforces NimBLE 6-digit Passkey authentication (`KeyboardDisplay`).
- **Web Studio Admin Auth**: Write/upload/OTA routes on LAN (`STA` mode) require the `X-Sticky-Pin` header; `/api/ota-flash` verifies authorization before erasing flash and checks the `0xE9` ESP32 image magic byte.
- **Generic Web USB Firmware Note**: Cloud-built generic `ota_1` images disable ESPHome API Noise encryption to simplify out-of-box Home Assistant onboarding. For production LAN use, compile locally with your own 32-byte Base64 `api_encryption_key` in `firmware/ota_1_voice/secrets.yaml`.

## Reporting a Vulnerability
If you discover a security issue (e.g., credential leakage, auth bypass, or unsafe flash write), please open a private security advisory on GitHub or contact the maintainer before public disclosure.
