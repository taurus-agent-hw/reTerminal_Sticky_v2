#!/usr/bin/env bash
# One-click Raspberry Pi setup for reTerminal Sticky v2.9.0 services
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export STICKY_HOME_DIR="$ROOT_DIR"

echo "=== reTerminal Sticky v2.9.0 Raspberry Pi Setup ==="
echo "Project directory: $ROOT_DIR"

if [ ! -d "$ROOT_DIR/.venv" ]; then
  echo "[1/4] Creating Python virtualenv at $ROOT_DIR/.venv ..."
  python3 -m venv "$ROOT_DIR/.venv"
fi

echo "[2/4] Installing Python dependencies from requirements.txt ..."
"$ROOT_DIR/.venv/bin/pip" install --upgrade pip
"$ROOT_DIR/.venv/bin/pip" install -r "$ROOT_DIR/requirements.txt"

echo "[3/4] Initializing zero-secret templates (non-destructive) ..."
if [ ! -f "$ROOT_DIR/pi_services/.env" ]; then
  cp "$ROOT_DIR/pi_services/.env.example" "$ROOT_DIR/pi_services/.env"
  chmod 600 "$ROOT_DIR/pi_services/.env"
  echo "  Created pi_services/.env — please edit with your timezone/tokens."
fi
if [ ! -f "$ROOT_DIR/config/stocks.json" ]; then
  cp "$ROOT_DIR/config/stocks.example.json" "$ROOT_DIR/config/stocks.json"
  echo "  Created config/stocks.json from example."
fi

echo "[4/4] Installing systemd --user services ..."
mkdir -p "$HOME/.config/systemd/user"
envsubst < "$ROOT_DIR/systemd/sticky-ble-publisher.service" > "$HOME/.config/systemd/user/sticky-ble-publisher.service"
envsubst < "$ROOT_DIR/systemd/sticky-notes-webhook.service" > "$HOME/.config/systemd/user/sticky-notes-webhook.service"
systemctl --user daemon-reload
systemctl --user enable sticky-ble-publisher.service sticky-notes-webhook.service

echo ""
echo "Setup complete! Next steps:"
echo "  1. Edit pi_services/.env and config/stocks.json"
echo "  2. Start services: systemctl --user restart sticky-ble-publisher.service sticky-notes-webhook.service"
echo "  3. Pair BLE (if needed): bash pi_services/pair_sticky_ble.sh <STICKY_MAC>"
