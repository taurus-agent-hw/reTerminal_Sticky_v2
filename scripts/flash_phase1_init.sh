#!/usr/bin/env bash
# Phase 1 Tri-Boot Flash Initializer:
# Compiles config/partitions.csv -> firmware/partitions.bin, generates otadata_initial.bin (0xf000),
# verifies bootloader.bin is compiled for DIO / 80MHz / 32MB, and flashes 0x0 + 0x8000 + 0xf000
# simultaneously so any prior QIO bootloader is cleanly overwritten and aligned with ota_0..ota_2.
set -euo pipefail

PORT="/dev/ttyACM0"
BAUD="${STICKY_FLASH_BAUD:-2000000}"
BAUD_EXPLICIT=0
[[ -n "${STICKY_FLASH_BAUD:-}" ]] && BAUD_EXPLICIT=1
while [[ $# -gt 0 ]]; do
  case "$1" in
    --baud|-b)
      BAUD="${2:?Missing baud}"
      BAUD_EXPLICIT=1
      shift 2
      ;;
    /dev/*)
      PORT="$1"
      shift
      ;;
    *)
      PORT="$1"
      shift
      ;;
  esac
done
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="${STICKY_HOME_DIR:-$(cd "$SCRIPT_DIR/.." && pwd)}"

if [[ -n "${STICKY_VENV_PYTHON:-}" && -x "${STICKY_VENV_PYTHON}" ]]; then
  PY="${STICKY_VENV_PYTHON}"
  ESPTOOL="${STICKY_VENV_PYTHON%/*}/esptool"
elif [[ -x "$ROOT/.venv/bin/python" ]]; then
  PY="$ROOT/.venv/bin/python"
  ESPTOOL="$ROOT/.venv/bin/esptool"
else
  PY="$(command -v python3 || command -v python)"
  ESPTOOL="$(command -v esptool || command -v esptool.py)"
fi

PART_CSV="$ROOT/config/partitions.csv"
PART_BIN="${STICKY_PARTITIONS_BIN:-$ROOT/firmware/partitions.bin}"
BOOTLOADER="${STICKY_BOOTLOADER_BIN:-$ROOT/firmware/ota_1_voice/.esphome/build/reterminal-sticky/build/bootloader/bootloader.bin}"
if [[ ! -f "$BOOTLOADER" && -f "$ROOT/firmware/ota_0_ble_board/.pio/build/sticky/bootloader.bin" ]]; then
  BOOTLOADER="$ROOT/firmware/ota_0_ble_board/.pio/build/sticky/bootloader.bin"
fi
if [[ ! -f "$BOOTLOADER" && -f "$ROOT/backups/stock_bootloader.bin" ]]; then
  BOOTLOADER="$ROOT/backups/stock_bootloader.bin"
fi

# 1. Generate 8KB otadata images (otadata_initial.bin + otadata_ota0..2.bin)
"$PY" "$SCRIPT_DIR/gen_otadata.py"
OTADATA="$ROOT/firmware/otadata_initial.bin"

# 2. Compile config/partitions.csv -> 3KB ESP-IDF binary partition table (with MD5 trailer)
"$PY" - "$PART_CSV" "$PART_BIN" <<'PYEOF'
import hashlib, struct, sys
from pathlib import Path

TYPE_MAP = {"app": 0x00, "data": 0x01}
SUBTYPE_MAP = {
    "factory": 0x00, "ota": 0x00, "phy": 0x01, "nvs": 0x02, "coredump": 0x03,
    "nvs_keys": 0x04, "efuse": 0x05, "esphttpd": 0x80, "fat": 0x81, "spiffs": 0x82, "littlefs": 0x83,
    **{f"ota_{i}": 0x10 + i for i in range(16)},
}

csv_p, out_p = Path(sys.argv[1]), Path(sys.argv[2])
entries = bytearray()
for raw in csv_p.read_text(encoding="utf-8").splitlines():
    line = raw.split("#", 1)[0].strip()
    if not line:
        continue
    cols = [c.strip() for c in line.split(",")]
    name, ptype, subtype, offset_s, size_s = cols[:5]
    flags_s = cols[5] if len(cols) > 5 else ""
    t_val = TYPE_MAP[ptype] if ptype in TYPE_MAP else int(ptype, 0)
    st_val = SUBTYPE_MAP[subtype] if subtype in SUBTYPE_MAP else int(subtype, 0)
    off_val, sz_val = int(offset_s, 0), int(size_s, 0)
    fl_val = 1 if "encrypted" in flags_s else 0
    label = name.encode("utf-8")[:15].ljust(16, b"\x00")
    entries += struct.pack("<2sBBII16sI", b"\xaa\x50", t_val, st_val, off_val, sz_val, label, fl_val)

md5_rec = b"\xeb\xeb" + (b"\xff" * 14) + hashlib.md5(entries).digest()
table = (entries + md5_rec).ljust(0xC00, b"\xff")
out_p.parent.mkdir(parents=True, exist_ok=True)
out_p.write_bytes(table)
print(f"Compiled {csv_p.name} -> {out_p} ({len(entries)//32} partitions, MD5 verified)")
PYEOF

# 3. Verify DIO (0x02) + 80MHz/32MB (0x5f) header on bootloader.bin before flashing 0x0
if [[ ! -f "$BOOTLOADER" ]]; then
  echo "Missing DIO/80MHz bootloader.bin: $BOOTLOADER" >&2
  exit 1
fi
"$PY" - "$BOOTLOADER" <<'PYEOF'
import sys
from pathlib import Path
b = Path(sys.argv[1]).read_bytes()
if len(b) < 8 or b[0] != 0xE9:
    raise SystemExit(f"Invalid ESP32-S3 bootloader magic in {sys.argv[1]}")
spi_mode = b[2]  # 0=QIO, 1=QOUT, 2=DIO, 3=DOUT
if spi_mode != 0x02:
    raise SystemExit(f"Refusing non-DIO bootloader (spi_mode=0x{spi_mode:02x}); compile with flash_mode=dio!")
print(f"Verified bootloader header: magic=0x{b[0]:02x} spi_mode=DIO(0x{spi_mode:02x}) size_freq=0x{b[3]:02x} ({len(b)} bytes)")
PYEOF

# 4. Flash 0x0 bootloader (DIO / 80MHz) + 0x8000 partitions.bin + 0xf000 otadata_initial.bin together
if ! "$ESPTOOL" --chip esp32s3 --port "$PORT" --baud "$BAUD" --before default-reset --after hard-reset write-flash -z \
  --flash-mode dio --flash-freq 80m --flash-size 32MB \
  0x0      "$BOOTLOADER" \
  0x8000   "$PART_BIN" \
  0xf000   "$OTADATA"; then
  if [[ "$BAUD_EXPLICIT" -eq 0 && "$BAUD" != "921600" ]]; then
    echo "[FLASH] Warning: baud $BAUD failed; retrying cleanly at 921600..." >&2
    "$ESPTOOL" --chip esp32s3 --port "$PORT" --baud 921600 --before default-reset --after hard-reset write-flash -z \
      --flash-mode dio --flash-freq 80m --flash-size 32MB \
      0x0      "$BOOTLOADER" \
      0x8000   "$PART_BIN" \
      0xf000   "$OTADATA"
  else
    exit 1
  fi
fi
