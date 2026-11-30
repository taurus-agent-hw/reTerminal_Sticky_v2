#!/usr/bin/env python3
"""Generate tiny 20px PROGMEM CJK+ASCII subset header for ota_2 voice-note banners."""

from __future__ import annotations

import os
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

_BASE_DIR = Path(__file__).resolve().parent.parent
_DEFAULT_REGULAR = _BASE_DIR / "firmware/ota_1_voice/fonts/NotoSansTC-Regular.otf"
_DEFAULT_MEDIUM = _BASE_DIR / "firmware/ota_1_voice/fonts/NotoSansTC-Medium.otf"
_FALLBACK_FONT = _DEFAULT_REGULAR if _DEFAULT_REGULAR.is_file() else _DEFAULT_MEDIUM
FONT_PATH = os.environ.get("STICKY_FONT_PATH", str(_FALLBACK_FONT))
OUT_H = Path(os.environ.get("STICKY_NOTE_FONT_OUT", str(_BASE_DIR / "firmware/common/sticky_note_font.h")))

CHARS = (
    " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
    "，。：；！？✓✗⚠●○■↑↓|"
    "錄音中再按或點右上角結束傳送成功失敗筆記已存離線暫下次連網自動補"
    "麥克風啟請重試過短取消達限秒記憶體不足與待佇列共電低無檢查路逾時完成同步更新歸檔靜"
)


def main() -> None:
    cps = sorted({ord(c) for c in CHARS if ord(c) >= 32})
    font = ImageFont.truetype(FONT_PATH, 20)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent

    bitmap_bytes = bytearray()
    entries: list[tuple[int, int, int, int, int, int, int]] = []
    for cp in cps:
        ch = chr(cp)
        bbox = font.getbbox(ch)
        adv = max(1, int(round(font.getlength(ch))))
        if bbox is None or bbox[2] <= bbox[0] or bbox[3] <= bbox[1]:
            entries.append((cp, 0, 0, 0, 0, 0, adv))
            continue
        x0, y0, x1, y1 = bbox
        w = x1 - x0
        h = y1 - y0
        img = Image.new("L", (w, h), 0)
        ImageDraw.Draw(img).text((-x0, -y0), ch, fill=255, font=font)
        off = len(bitmap_bytes)
        stride = (w + 7) // 8
        px = img.load()
        for yy in range(h):
            for bx in range(stride):
                v = 0
                for bit in range(8):
                    xx = bx * 8 + bit
                    if xx < w and px[xx, yy] >= 120:
                        v |= 0x80 >> bit
                bitmap_bytes.append(v)
        entries.append((cp, off, w, h, x0, y0, adv))

    out = [
        "#pragma once",
        "#include <cstdint>",
        "#include <pgmspace.h>",
        "",
        "struct StickyNoteGlyph {",
        "  uint32_t cp;",
        "  uint32_t offset;",
        "  uint8_t w;",
        "  uint8_t h;",
        "  int8_t x_off;",
        "  int8_t y_off;",
        "  uint8_t adv;",
        "};",
        "",
        f"static const uint8_t PROGMEM kStickyNoteFontBitmap[{max(1, len(bitmap_bytes))}] = {{",
    ]
    for i in range(0, len(bitmap_bytes), 24):
        chunk = ",".join(f"0x{b:02x}" for b in bitmap_bytes[i : i + 24])
        out.append(f"  {chunk},")
    out.append("};")
    out.append(f"static const StickyNoteGlyph PROGMEM kStickyNoteFontGlyphs[{len(entries)}] = {{")
    for cp, off, w, h, xo, yo, adv in entries:
        out.append(f"  {{0x{cp:04x}u, {off}u, {w}u, {h}u, {xo}, {yo}, {adv}u}},")
    out.append("};")
    out.append(f"static constexpr uint16_t kStickyNoteFontGlyphCount = {len(entries)};")
    out.append(f"static constexpr uint8_t kStickyNoteFontLineHeight = {line_height};")
    OUT_H.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"Wrote {OUT_H}: {len(entries)} glyphs, {len(bitmap_bytes)} bitmap bytes")


if __name__ == "__main__":
    main()
