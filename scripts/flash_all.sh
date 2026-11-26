#!/usr/bin/env bash
# Full Tri-Boot Flash Script (All 3 OTA Apps + DIO/80MHz Bootloader strictly aligned)
# Layout:
#   0x000000 : bootloader.bin (DIO / 80MHz / 32MB)
#   0x008000 : partitions.bin (Tri-Boot <= 16MB app boundary)
#   0x00f000 : otadata_ota0.bin (default boot -> ota_0)
#   0x020000 : ota_0 (4.00 MB max — BLE Dashboard + CH343P USB Secondary Display)
#   0x420000 : ota_1 (4.81 MB max — ESPHome Voice + Home Control)
#   0x8f0000 : ota_2 (7.00 MB max — CrossMux TC Reader + 60s PSRAM Voice Notes)
set -euo pipefail

PORT="${1:-/dev/ttyACM0}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="${STICKY_HOME_DIR:-$(cd "$SCRIPT_DIR/.." && pwd)}"

if [[ -n "${STICKY_VENV_PYTHON:-}" && -x "${STICKY_VENV_PYTHON}" ]]; then
  PY="${STICKY_VENV_PYTHON}"
  ESPTOOL="${STICKY_VENV_PYTHON%/*}/esptool"
elif [[ -x "$ROOT/.venv/bin/esptool" ]]; then
  PY="$ROOT/.venv/bin/python"
  ESPTOOL="$ROOT/.venv/bin/esptool"
else
  PY="$(command -v python3 || command -v python)"
  ESPTOOL="$(command -v esptool || command -v esptool.py)"
fi

BOOTLOADER="${STICKY_BOOTLOADER_BIN:-$ROOT/firmware/ota_1_voice/.esphome/build/reterminal-sticky/build/bootloader/bootloader.bin}"
if [[ ! -f "$BOOTLOADER" && -f "$ROOT/firmware/ota_0_ble_board/.pio/build/sticky/bootloader.bin" ]]; then
  BOOTLOADER="$ROOT/firmware/ota_0_ble_board/.pio/build/sticky/bootloader.bin"
fi
PARTITIONS="${STICKY_PARTITIONS_BIN:-$ROOT/firmware/partitions.bin}"
if [[ ! -f "$PARTITIONS" && -f "$ROOT/config/partitions.bin" ]]; then
  PARTITIONS="$ROOT/config/partitions.bin"
fi
if [[ ! -f "$ROOT/firmware/otadata_ota0.bin" ]]; then
  "$PY" "$SCRIPT_DIR/gen_otadata.py"
fi
OTADATA="$ROOT/firmware/otadata_ota0.bin"
OTA0="$ROOT/firmware/ota_0_ble_board/.pio/build/sticky/firmware.bin"
OTA1="$ROOT/firmware/ota_1_voice/.esphome/build/reterminal-sticky/build/reterminal-sticky.bin"
OTA2="${STICKY_CROSSPOINT_DIR:-$ROOT/repos/crosspoint-reader}/.pio/build/sticky/firmware.bin"

for f in "$BOOTLOADER" "$PARTITIONS" "$OTADATA" "$OTA0" "$OTA1" "$OTA2"; do
  if [[ ! -f "$f" ]]; then
    echo "Missing binary: $f" >&2
    exit 1
  fi
  ls -lh "$f"
done

"$PY" - "$BOOTLOADER" "$OTA0" "$OTA1" "$OTA2" <<'PYEOF'
import sys
from pathlib import Path

boot_p, ota0_p, ota1_p, ota2_p = [Path(x) for x in sys.argv[1:5]]
limits = [
    (ota0_p, 0x400000, "ota_0 (4.00MB)"),
    (ota1_p, 0x4D0000, "ota_1 (4.81MB)"),
    (ota2_p, 0x700000, "ota_2 (7.00MB)"),
]
b_hdr = boot_p.read_bytes()[:8]
if len(b_hdr) < 4 or b_hdr[0] != 0xE9 or b_hdr[2] != 0x02:
    raise SystemExit(f"Bootloader {boot_p} is not DIO mode (spi_mode=0x{b_hdr[2]:02x})!")
for p, max_sz, label in limits:
    sz = p.stat().st_size
    if sz > max_sz:
        raise SystemExit(f"{label} exceeds partition limit: {sz} > {max_sz} bytes")
    print(f"[OK] {label}: {sz:,} / {max_sz:,} bytes ({sz * 100.0 / max_sz:.1f}%)")
PYEOF

"$ESPTOOL" --chip esp32s3 --port "$PORT" --baud 921600 --before default-reset --after hard-reset write-flash -z \
  --flash-mode dio --flash-freq 80m --flash-size 32MB \
  0x0       "$BOOTLOADER" \
  0x8000    "$PARTITIONS" \
  0xf000    "$OTADATA" \
  0x20000   "$OTA0" \
  0x420000  "$OTA1" \
  0x8f0000  "$OTA2"
