# Contributing to reTerminal Sticky

Thank you for contributing to **reTerminal Sticky Tri-Boot**!

## Development Setup
1. Install Python dependencies:
   ```bash
   python3 -m venv .venv && source .venv/bin/activate
   pip install -r requirements.txt
   ```
2. Copy the zero-secret templates locally (never commit real secrets):
   - `cp pi_services/.env.example pi_services/.env`
   - `cp firmware/ota_1_voice/secrets.yaml.example firmware/ota_1_voice/secrets.yaml`
   - `cp config/sticky_wifi_secrets.h.example firmware/ota_2_config/sticky_wifi_secrets.h`
3. For StickyUI Studio frontend changes (`stickyui_studio/`, Node.js 20.19+):
   ```bash
   cd stickyui_studio && npm install && npm run lint && npm run build
   ```

## Pull Request Checklist
- [ ] No real Wi-Fi passwords, API keys, tokens, or personal HA hardware entity IDs are committed.
- [ ] All modified Python scripts pass `python3 -m py_compile`.
- [ ] All modified HTML/JS files in `web_flasher/` pass syntax checks.
- [ ] Any new hardware pin, partition, or module is documented in `docs/ARCHITECTURE.md`.
- [ ] Firmware builds cleanly with `bash scripts/build_all.sh --slot all` (or the affected slot).
