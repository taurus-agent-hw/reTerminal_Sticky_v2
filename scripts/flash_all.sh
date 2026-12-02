#!/usr/bin/env bash
# Accelerated Tri-Boot Flash Script (CH343P 2,000,000 bps default w/ auto fallback + per-slot flashing)
# Layout:
#   0x000000 : bootloader.bin (DIO / 80MHz / 32MB)
#   0x008000 : partitions.bin (Tri-Boot <= 16MB app boundary)
#   0x00f000 : otadata_ota0.bin (default boot -> ota_0)
#   0x020000 : ota_0 (4.00 MB max — BLE Dashboard + CH343P USB Secondary Display)
#   0x420000 : ota_1 (4.81 MB max — ESPHome Voice + Home Control)
#   0x8f0000 : ota_2 (7.00 MB max — CrossMux TC Reader + 60s PSRAM Voice Notes)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="${STICKY_HOME_DIR:-$(cd "$SCRIPT_DIR/.." && pwd)}"

if [[ -n "${STICKY_VENV_PYTHON:-}" && -x "${STICKY_VENV_PYTHON}" ]]; then
  PY="${STICKY_VENV_PYTHON}"
  ESPTOOL="${STICKY_VENV_PYTHON%/*}/esptool"
  ESPHOME="${STICKY_VENV_PYTHON%/*}/esphome"
elif [[ -x "$ROOT/.venv/bin/esptool" ]]; then
  PY="$ROOT/.venv/bin/python"
  ESPTOOL="$ROOT/.venv/bin/esptool"
  ESPHOME="$ROOT/.venv/bin/esphome"
else
  PY="$(command -v python3 || command -v python)"
  ESPTOOL="$(command -v esptool || command -v esptool.py)"
  ESPHOME="$(command -v esphome || true)"
fi

PORT="/dev/ttyACM0"
SLOTS="all"
BAUD="${STICKY_FLASH_BAUD:-2000000}"
BAUD_EXPLICIT=0
[[ -n "${STICKY_FLASH_BAUD:-}" ]] && BAUD_EXPLICIT=1
WITH_BOOT="auto"   # auto: include boot+part+otadata when SLOTS=all; force 1 with --boot, 0 with --app-only
WIFI_DEVICE=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --port|-p)
      PORT="${2:?Missing port}"
      shift 2
      ;;
    --slot|-s)
      SLOTS="${2:?Missing slot}"
      shift 2
      ;;
    --baud|-b)
      BAUD="${2:?Missing baud}"
      BAUD_EXPLICIT=1
      shift 2
      ;;
    --boot)
      WITH_BOOT=1
      shift
      ;;
    --app-only)
      WITH_BOOT=0
      shift
      ;;
    --wifi)
      WIFI_DEVICE="${2:?Missing host/IP for ESPHome OTA}"
      shift 2
      ;;
    -h|--help)
      cat <<'EOF'
Usage: flash_all.sh [PORT] [--port PORT] [--slot all|0|1|2|0,1|...] [--baud 2000000] [--boot|--app-only] [--wifi HOST_OR_IP]
Examples:
  flash_all.sh /dev/ttyACM0                     # Full 3-slot flash + bootloader @ 2000000 baud (fallback 921600)
  flash_all.sh --slot 0                         # Flash only ota_0 (~13-15s) without touching ota_1/ota_2
  flash_all.sh --slot 2 --app-only              # Flash only ota_2 (~34-38s @ 2M baud)
  flash_all.sh --slot 1 --wifi <DEVICE_IP>      # Wirelessly flash ota_1 via ESPHome OTA
EOF
      exit 0
      ;;
    /dev/*)
      PORT="$1"
      shift
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

wants_slot() {
  local target="$1"
  [[ "$SLOTS" == "all" || ",$SLOTS," == *",$target,"* ]]
}

if [[ "$WITH_BOOT" == "auto" ]]; then
  if [[ "$SLOTS" == "all" ]]; then
    WITH_BOOT=1
  else
    WITH_BOOT=0
  fi
fi

# Wireless OTA shortcut for ota_1
if [[ -n "$WIFI_DEVICE" ]]; then
  if [[ "$SLOTS" != "1" ]]; then
    echo "--wifi only supports --slot 1 (ota_1 ESPHome)" >&2
    exit 1
  fi
  if [[ -z "$ESPHOME" || ! -x "$ESPHOME" ]]; then
    echo "Missing esphome executable" >&2
    exit 1
  fi
  echo "[OTA-WIFI] Uploading ota_1 to $WIFI_DEVICE..."
  exec "$ESPHOME" upload "$ROOT/firmware/ota_1_voice/ota_1_voice.yaml" --device "$WIFI_DEVICE"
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

FLASH_ARGS=()
CHECK_SPECS=()

if [[ "$WITH_BOOT" -eq 1 ]]; then
  for f in "$BOOTLOADER" "$PARTITIONS" "$OTADATA"; do
    [[ -f "$f" ]] || { echo "Missing boot artifact: $f" >&2; exit 1; }
    ls -lh "$f"
  done
  "$PY" - "$BOOTLOADER" <<'PYEOF'
import sys
from pathlib import Path
b = Path(sys.argv[1]).read_bytes()[:8]
if len(b) < 4 or b[0] != 0xE9 or b[2] != 0x02:
    raise SystemExit(f"Bootloader {sys.argv[1]} is not DIO mode (spi_mode=0x{b[2]:02x})!")
PYEOF
  FLASH_ARGS+=(0x0 "$BOOTLOADER" 0x8000 "$PARTITIONS" 0xf000 "$OTADATA")
fi

if wants_slot 0; then
  [[ -f "$OTA0" ]] || { echo "Missing ota_0 binary: $OTA0" >&2; exit 1; }
  ls -lh "$OTA0"
  CHECK_SPECS+=("$OTA0:0x400000:ota_0 (4.00MB)")
  FLASH_ARGS+=(0x20000 "$OTA0")
fi

if wants_slot 1; then
  [[ -f "$OTA1" ]] || { echo "Missing ota_1 binary: $OTA1" >&2; exit 1; }
  ls -lh "$OTA1"
  CHECK_SPECS+=("$OTA1:0x4D0000:ota_1 (4.81MB)")
  FLASH_ARGS+=(0x420000 "$OTA1")
fi

if wants_slot 2; then
  [[ -f "$OTA2" ]] || { echo "Missing ota_2 binary: $OTA2" >&2; exit 1; }
  ls -lh "$OTA2"
  CHECK_SPECS+=("$OTA2:0x700000:ota_2 (7.00MB)")
  FLASH_ARGS+=(0x8f0000 "$OTA2")
fi

if [[ ${#FLASH_ARGS[@]} -eq 0 ]]; then
  echo "Nothing selected to flash (SLOTS=$SLOTS, WITH_BOOT=$WITH_BOOT)" >&2
  exit 1
fi

if [[ ${#CHECK_SPECS[@]} -gt 0 ]]; then
  "$PY" - "${CHECK_SPECS[@]}" <<'PYEOF'
import sys
from pathlib import Path
for spec in sys.argv[1:]:
    path_s, max_s, label = spec.split(":", 2)
    p = Path(path_s)
    max_sz = int(max_s, 16)
    sz = p.stat().st_size
    if sz > max_sz:
        raise SystemExit(f"{label} exceeds partition limit: {sz} > {max_sz} bytes")
    print(f"[OK] {label}: {sz:,} / {max_sz:,} bytes ({sz * 100.0 / max_sz:.1f}%)")
PYEOF
fi

run_esptool() {
  local baud="$1"
  "$ESPTOOL" --chip esp32s3 --port "$PORT" --baud "$baud" --before default-reset --after hard-reset write-flash -z \
    --flash-mode dio --flash-freq 80m --flash-size 32MB \
    "${FLASH_ARGS[@]}"
}

echo "[FLASH] port=$PORT slots=$SLOTS boot=$WITH_BOOT baud=$BAUD"
if ! run_esptool "$BAUD"; then
  if [[ "$BAUD_EXPLICIT" -eq 0 && "$BAUD" != "921600" ]]; then
    echo "[FLASH] Warning: baud $BAUD failed; retrying cleanly at 921600..." >&2
    run_esptool 921600
  else
    exit 1
  fi
fi
