#!/usr/bin/env python3
"""Generate packed PROGMEM 1-bit bitmap font header for ota_0 Dual-Mode (BLE Board + USB Display)."""

from __future__ import annotations

import os
import yaml
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

_BASE_DIR = Path(__file__).resolve().parent.parent
FONT_PATH = os.environ.get("STICKY_FONT_PATH", str(_BASE_DIR / "firmware/ota_1_voice/fonts/NotoSansTC-Medium.otf"))
CLOCK_FONT_PATH = os.environ.get(
    "STICKY_CLOCK_FONT_PATH",
    "/usr/share/fonts/opentype/urw-base35/NimbusSansNarrow-Bold.otf",
)
if not Path(CLOCK_FONT_PATH).exists():
    CLOCK_FONT_PATH = FONT_PATH
GLYPHS_YAML = Path(os.environ.get("STICKY_GLYPHS_YAML", str(_BASE_DIR / "firmware/ota_1_voice/tc_glyphs.yaml")))
OUT_H = Path(os.environ.get("STICKY_FONTS_OUT", str(_BASE_DIR / "firmware/common/sticky_fonts.h")))

EXTRA_CHARS = (
    " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
    "！？，。、：；「」『』（）—…～✓✗•°％℃▲▼◀▶←→↻⚡●○■□·×／"
    "大盤與核心指數全球市場匯率焦點大型權值與金融股"
    "加權指數元大台灣標普那斯達克台積電鴻海聯發科富邦金輝達蘋果微軟特斯拉美元兌台幣高股息費城半導體"
    "代表性成分股與科技基準追蹤全球大型科技指數等待推播資料看板語音對話電子書副屏"
    "深度休眠電量低供充電已拔除連線未連線星期日一二三四五六年月時分秒"
    "正在切換至請稍候關閉選單確認返回溫濕補暫無通知串流待機同步更新股市開休"
    "美匯率焦點台積放開按鍵後進入雙擊喚醒輪播恢復"
    "純時鐘極簡備忘錄瀏覽歷史待傳筆立即上傳上一則下一則語音助理錄製中停止並存檔"
    "已歸檔離線佇列待網路轉換行日曆款式自訂圖片網頁設定模式熱點配對連線位址"
    "刪除確認本機快速自動鎖定翻轉方向語言功耗省電標準高響應休眠首頁日間輪播間隔"
    "偵測敲擊喚醒夜間免打擾極速切槽公開隱藏隨機密碼重設室外降雨聆聽頁陰晴霧雪雷"
    "時鐘看板家電面板電子書櫃待機休眠純家電鎖定回即時天氣未來預報段機率內外多雲陣暴雨毛雪回覆指令控制執行完成辨識"
    "農閏↑↓–"
)


def load_glyphs(base_chars: str) -> list[int]:
    chars = set(base_chars)
    # Include CJK UI + stock + punctuation
    cps = sorted(ord(c) for c in chars if ord(c) >= 32)
    return cps


def render_font_table(font_path: str, px_size: int, codepoints: list[int], var_prefix: str) -> tuple[str, int]:
    font = ImageFont.truetype(font_path, px_size)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent

    bitmap_bytes = bytearray()
    entries: list[tuple[int, int, int, int, int, int, int]] = []

    for cp in codepoints:
        ch = chr(cp)
        bbox = font.getbbox(ch)
        adv = max(1, int(round(font.getlength(ch))))
        if bbox is None or bbox[2] <= bbox[0] or bbox[3] <= bbox[1]:
            entries.append((cp, 0, 0, 0, 0, adv, 0))
            continue

        x0, y0, x1, y1 = bbox
        w = x1 - x0
        h = y1 - y0
        img = Image.new("L", (w, h), 0)
        draw = ImageDraw.Draw(img)
        draw.text((-x0, -y0), ch, fill=255, font=font)

        offset = len(bitmap_bytes)
        stride = (w + 7) // 8
        px = img.load()
        for yy in range(h):
            for bx in range(stride):
                val = 0
                for bit in range(8):
                    xx = bx * 8 + bit
                    if xx < w and px[xx, yy] >= 120:
                        val |= 0x80 >> bit
                bitmap_bytes.append(val)

        # y_off is offset from top of line box (baseline = ascent, so y0 relative to top is y0)
        entries.append((cp, offset, w, h, x0, adv, y0))

    lines = [
        f"static const uint8_t PROGMEM {var_prefix}_bitmap[{max(1, len(bitmap_bytes))}] = {{"
    ]
    for i in range(0, len(bitmap_bytes), 24):
        chunk = ",".join(f"0x{b:02x}" for b in bitmap_bytes[i : i + 24])
        lines.append(f"  {chunk},")
    if not bitmap_bytes:
        lines.append("  0x00,")
    lines.append("};")
    lines.append(f"static const StickyGlyph PROGMEM {var_prefix}_glyphs[{len(entries)}] = {{")
    for cp, off, w, h, xo, adv, yo in entries:
        lines.append(f"  {{0x{cp:04x}u, {off}u, {w}u, {h}u, {xo}, {yo}, {adv}u}},")
    lines.append("};")
    lines.append(
        f"static const StickyFont {var_prefix} = {{{px_size}u, {line_height}u, {ascent}u, {len(entries)}u, {var_prefix}_glyphs, {var_prefix}_bitmap}};"
    )
    total_sz = len(bitmap_bytes) + len(entries) * 12
    return "\n".join(lines), total_sz


def main() -> None:
    raw = yaml.safe_load(GLYPHS_YAML.read_text(encoding="utf-8"))
    base_str = "".join(raw) if isinstance(raw, list) else str(raw)
    full_cps = load_glyphs(base_str + EXTRA_CHARS)
    clock_cps = load_glyphs("0123456789:.-–/ AMPapm°%!CW↑↓")

    p20, s20 = render_font_table(FONT_PATH, 20, full_cps, "kFont20")
    p26, s26 = render_font_table(FONT_PATH, 26, full_cps, "kFont26")
    p28, s28 = render_font_table(CLOCK_FONT_PATH, 28, clock_cps, "kFont28")
    p30, s30 = render_font_table(CLOCK_FONT_PATH, 30, clock_cps, "kFont30")
    p36, s36 = render_font_table(CLOCK_FONT_PATH, 36, clock_cps, "kFont36")
    p42, s42 = render_font_table(CLOCK_FONT_PATH, 42, clock_cps, "kFont42")
    p88, s88 = render_font_table(CLOCK_FONT_PATH, 88, clock_cps, "kFont88")
    p120, s120 = render_font_table(CLOCK_FONT_PATH, 120, clock_cps, "kFont120")
    p142, s142 = render_font_table(CLOCK_FONT_PATH, 142, clock_cps, "kFont142")
    p156, s156 = render_font_table(CLOCK_FONT_PATH, 156, clock_cps, "kFont156")
    p168, s168 = render_font_table(CLOCK_FONT_PATH, 168, clock_cps, "kFont168")

    header = f"""#pragma once
// Auto-generated by scripts/gen_sticky_fonts.py from NotoSansTC-Medium.otf + NimbusSansNarrow-Bold.otf
#include <Arduino.h>
#include <cstdint>

struct StickyGlyph {{
  uint32_t codepoint;
  uint32_t offset;
  uint8_t w;
  uint8_t h;
  int8_t xOffset;
  int8_t yOffset;
  uint8_t xAdvance;
}};

struct StickyFont {{
  uint8_t pxSize;
  uint8_t lineHeight;
  uint8_t ascent;
  uint16_t count;
  const StickyGlyph* glyphs;
  const uint8_t* bitmap;
}};

{p20}

{p26}

{p28}

{p30}

{p36}

{p42}

{p88}

{p120}

{p142}

{p156}

{p168}
"""
    OUT_H.write_text(header, encoding="utf-8")
    total_kb = (s20 + s26 + s28 + s30 + s36 + s42 + s88 + s120 + s142 + s156 + s168) / 1024
    print(
        f"Generated {OUT_H}: {len(full_cps)} TC glyphs, sizes: 20px={s20/1024:.1f}KB, "
        f"26px={s26/1024:.1f}KB, 28px={s28/1024:.1f}KB, 30px={s30/1024:.1f}KB, "
        f"36px={s36/1024:.1f}KB, 42px={s42/1024:.1f}KB, 156px={s156/1024:.1f}KB, "
        f"168px={s168/1024:.1f}KB, total={total_kb:.1f}KB"
    )


if __name__ == "__main__":
    main()
