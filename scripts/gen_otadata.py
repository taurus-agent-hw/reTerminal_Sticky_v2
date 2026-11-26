#!/usr/bin/env python3
"""Generate 8KB ESP-IDF otadata images for Tri-Boot slots (ota_0..ota_2 + otadata_initial.bin)."""

from __future__ import annotations

import binascii
import os
import struct
from pathlib import Path

OUT_DIR = Path(os.environ.get("STICKY_FIRMWARE_DIR", str(Path(__file__).resolve().parent.parent / "firmware")))
ESP_OTA_IMG_VALID = 2


def make_otadata(ota_seq: int) -> bytes:
    buf = bytearray(b"\xff" * 8192)
    crc = binascii.crc32(struct.pack("<I", ota_seq), 0xFFFFFFFF) & 0xFFFFFFFF
    entry = struct.pack("<I20sII", ota_seq, b"\xff" * 20, ESP_OTA_IMG_VALID, crc)
    buf[0:32] = entry
    return bytes(buf)


def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    stale_ota3 = OUT_DIR / "otadata_ota3.bin"
    if stale_ota3.exists():
        stale_ota3.unlink()

    for slot in range(3):
        seq = slot + 1
        p = OUT_DIR / f"otadata_ota{slot}.bin"
        data = make_otadata(seq)
        p.write_bytes(data)
        crc_val = struct.unpack("<I", data[28:32])[0]
        print(f"Wrote {p.name}: seq={seq} state={ESP_OTA_IMG_VALID} crc=0x{crc_val:08x}")
        if slot == 0:
            init_p = OUT_DIR / "otadata_initial.bin"
            init_p.write_bytes(data)
            print(f"Wrote {init_p.name}: seq={seq} (default boot -> ota_0)")


if __name__ == "__main__":
    main()
