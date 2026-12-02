#!/usr/bin/env bash
# Fast isolated Tri-Boot build script for reTerminal Sticky.
# Isolates ota_0 (pure Arduino) from ota_2 (CrossPoint hybrid Arduino+IDF) via PLATFORMIO_CORE_DIR
# so switching between ota_0 and ota_2 never triggers framework reinstall/rebuilds.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="${STICKY_HOME_DIR:-$(cd "$SCRIPT_DIR/.." && pwd)}"
CROSSPOINT_DIR="${STICKY_CROSSPOINT_DIR:-$ROOT/repos/crosspoint-reader}"

if [[ -x "$ROOT/.pio-venv/bin/pio" ]]; then
  PIO="$ROOT/.pio-venv/bin/pio"
elif [[ -x "$ROOT/.venv/bin/pio" ]]; then
  PIO="$ROOT/.venv/bin/pio"
else
  PIO="$(command -v pio)"
fi

if [[ -x "$ROOT/.venv/bin/esphome" ]]; then
  ESPHOME="$ROOT/.venv/bin/esphome"
else
  ESPHOME="$(command -v esphome)"
fi

SLOTS="all"
FLASH_AFTER=0
FLASH_PORT="/dev/ttyACM0"
EXTRA_FLASH_ARGS=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    --slot|-s)
      SLOTS="${2:?Missing slot value}"
      shift 2
      ;;
    --flash)
      FLASH_AFTER=1
      if [[ $# -gt 1 && "${2:0:1}" != "-" ]]; then
        FLASH_PORT="$2"
        shift 2
      else
        shift
      fi
      ;;
    --baud)
      EXTRA_FLASH_ARGS+=(--baud "${2:?Missing baud}")
      shift 2
      ;;
    -h|--help)
      cat <<'EOF'
Usage: build_all.sh [--slot all|0|1|2|0,1|...] [--flash [PORT]] [--baud BAUD]
  --slot    Select firmware slots to compile (default: all)
  --flash   Immediately run flash_all.sh for the built slot(s)
  --baud    Override esptool baud when --flash is enabled
EOF
      exit 0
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

load_env_build_flags() {
  local env_file="$ROOT/pi_services/.env"
  [[ -f "$env_file" ]] || return 0
  local flags="${PLATFORMIO_BUILD_FLAGS:-}"
  local line key val
  while IFS= read -r line || [[ -n "$line" ]]; do
    line="${line%$'\r'}"
    [[ -z "$line" || "$line" =~ ^[[:space:]]*# || "$line" != *=* ]] && continue
    key="${line%%=*}"
    val="${line#*=}"
    key="${key//[[:space:]]/}"
    val="${val#\"}"
    val="${val%\"}"
    val="${val#\'}"
    val="${val%\'}"
    [[ -z "$val" || "$val" == *'${'* ]] && continue
    case "$key" in
      STICKY_POWER_PROFILE|STICKY_AP_SSID|STICKY_AP_PASSWORD)
        val="${val//\\/\\\\}"
        val="${val//\"/\\\"}"
        flags="$flags -D${key}=\\\"${val}\\\""
        ;;
      STICKY_AP_HIDDEN)
        if [[ "$val" == "1" || "$val" == "true" ]]; then
          flags="$flags -DSTICKY_AP_HIDDEN=1"
        else
          flags="$flags -DSTICKY_AP_HIDDEN=0"
        fi
        ;;
      STICKY_VAD_AUTO_STOP)
        if [[ "$val" == "1" || "$val" == "true" ]]; then
          flags="$flags -DSTICKY_VAD_AUTO_STOP=1"
        else
          flags="$flags -DSTICKY_VAD_AUTO_STOP=0"
        fi
        ;;
      STICKY_LAT|STICKY_LON)
        if [[ "$val" =~ ^-?[0-9]+(\.[0-9]+)?$ ]]; then
          flags="$flags -D${key}=${val}f"
        fi
        ;;
    esac
  done < "$env_file"
  export PLATFORMIO_BUILD_FLAGS="$flags"
}

load_env_build_flags

setup_ota0_pio_dir() {
  local pio_main="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}"
  local pio_ota0="${STICKY_OTA0_PIO_DIR:-$HOME/.platformio-ota0}"
  mkdir -p "$pio_ota0/packages"

  if [[ -d "$pio_main/platforms" && ! -e "$pio_ota0/platforms" ]]; then
    cp -a "$pio_main/platforms" "$pio_ota0/platforms"
  fi
  if [[ -f "$pio_main/appstate.json" && ! -f "$pio_ota0/appstate.json" ]]; then
    cp -a "$pio_main/appstate.json" "$pio_ota0/appstate.json"
  fi
  if [[ -d "$pio_main/packages" ]]; then
    for entry in "$pio_main/packages"/*; do
      [[ -e "$entry" ]] || continue
      local base
      base="$(basename "$entry")"
      case "$base" in
        framework-arduinoespressif32|framework-arduinoespressif32-libs)
          if [[ ! -d "$pio_ota0/packages/$base" ]]; then
            echo "[PIO-ISO] Seeding isolated $base for ota_0..."
            cp -a "$entry" "$pio_ota0/packages/$base"
          fi
          ;;
        *)
          if [[ ! -e "$pio_ota0/packages/$base" ]]; then
            ln -s "$entry" "$pio_ota0/packages/$base"
          fi
          ;;
      esac
    done
  fi
  export STICKY_OTA0_PIO_DIR="$pio_ota0"
}

ensure_freeink_sdk_patched() {
  local sdk_dir="$CROSSPOINT_DIR/freeink-sdk"
  local patch_file="$ROOT/firmware/ota_2_crosspoint_custom/freeink-sdk.patch"
  local hdr="$sdk_dir/libs/display/FreeInkDisplay/include/FreeInkDisplay.h"
  local stamp="$sdk_dir/.sticky_sdk_patch_sha256"
  [[ -d "$sdk_dir" && -f "$patch_file" ]] || return 0
  local cur_sha=""
  cur_sha="$(sha256sum "$patch_file" 2>/dev/null | awk '{print $1}' || shasum -a 256 "$patch_file" 2>/dev/null | awk '{print $1}' || true)"
  local old_sha=""
  [[ -f "$stamp" ]] && old_sha="$(cat "$stamp" 2>/dev/null || true)"
  if [[ -f "$hdr" ]] && { ! grep -q "clearGrayscaleStateForWindow" "$hdr" || [[ -n "$cur_sha" && "$cur_sha" != "$old_sha" ]]; }; then
    echo "[SDK-PATCH] Applying freeink-sdk.patch (hash sync)..."
    git -C "$sdk_dir" checkout -- . >/dev/null 2>&1 || true
    if git -C "$sdk_dir" apply --recount "$patch_file" || git -C "$sdk_dir" apply --recount --3way "$patch_file"; then
      [[ -n "$cur_sha" ]] && echo "$cur_sha" > "$stamp"
    fi
  fi
}

if wants_slot 0; then
  ensure_freeink_sdk_patched
  setup_ota0_pio_dir
  echo "=== Building ota_0 (isolated CORE_DIR=$STICKY_OTA0_PIO_DIR) ==="
  PLATFORMIO_CORE_DIR="$STICKY_OTA0_PIO_DIR" "$PIO" run -d "$ROOT/firmware/ota_0_ble_board" -e sticky
fi

sync_ota2_overlay() {
  local custom_dir="$ROOT/firmware/ota_2_crosspoint_custom"
  if [[ ! -d "$CROSSPOINT_DIR" ]]; then
    echo "Missing CrossPoint directory: $CROSSPOINT_DIR" >&2
    exit 1
  fi
  echo "[OTA2-SYNC] Syncing 6 custom overlay files into $CROSSPOINT_DIR..."
  mkdir -p "$CROSSPOINT_DIR/src/activities/util" "$CROSSPOINT_DIR/src/util" "$CROSSPOINT_DIR/lib/I18n/translations"
  cp -f "$custom_dir/platformio.local.ini" "$CROSSPOINT_DIR/platformio.local.ini"
  cp -f "$custom_dir/StickySystemMenuActivity.h" "$CROSSPOINT_DIR/src/activities/util/StickySystemMenuActivity.h"
  cp -f "$custom_dir/StickySystemMenuActivity.cpp" "$CROSSPOINT_DIR/src/activities/util/StickySystemMenuActivity.cpp"
  cp -f "$custom_dir/StickyVoiceNote.h" "$CROSSPOINT_DIR/src/util/StickyVoiceNote.h"
  cp -f "$custom_dir/StickyVoiceNote.cpp" "$CROSSPOINT_DIR/src/util/StickyVoiceNote.cpp"
  cp -f "$custom_dir/traditional-chinese.yaml" "$CROSSPOINT_DIR/lib/I18n/translations/traditional-chinese.yaml"
}

if wants_slot 2; then
  ensure_freeink_sdk_patched
  sync_ota2_overlay
  echo "=== Building ota_2 (CrossPoint @ $CROSSPOINT_DIR) ==="
  "$PIO" run -d "$CROSSPOINT_DIR" -e sticky
fi

if wants_slot 1; then
  echo "=== Building ota_1 (ESPHome Voice) ==="
  "$ESPHOME" compile "$ROOT/firmware/ota_1_voice/ota_1_voice.yaml"
fi

if [[ "$FLASH_AFTER" -eq 1 ]]; then
  exec bash "$SCRIPT_DIR/flash_all.sh" "$FLASH_PORT" --slot "$SLOTS" "${EXTRA_FLASH_ARGS[@]}"
fi
