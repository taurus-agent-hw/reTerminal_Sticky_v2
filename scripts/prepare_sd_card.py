#!/usr/bin/env python3
"""Prepare a FAT32 MicroSD card for reTerminal Sticky (ota_0 / ota_2).

Tasks:
1. Extract standalone Traditional Chinese (.otf) fonts from Noto CJK .ttc collections
   (when available in system font directories).
2. Auto-deduplicate source ebooks by SHA-256 hash and existing .epub stems.
3. Copy native .epub files to SD /Books/.
4. Convert text-layer .pdf books into reflowable .epub, and automatically detect
   scanned image .pdf books (via average extracted characters per page or
   --scanned / STICKY_SCANNED_PDFS) to render 480x800 2-bit grayscale .xtch bitmaps.
"""

from __future__ import annotations

import argparse
import hashlib
import html
import io
import json
import os
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
import pymupdf
from ebooklib import epub
from fontTools.ttLib import TTCollection
from PIL import Image, ImageOps


def env_path(primary: str, legacy: str | None, default: str) -> Path:
    val = os.environ.get(primary, "").strip()
    if not val and legacy:
        val = os.environ.get(legacy, "").strip()
    return Path(val or default)


def parse_scanned_overrides(cli_items: list[str] | None) -> set[str]:
    names: set[str] = set()
    raw_env = os.environ.get("STICKY_SCANNED_PDFS", "")
    for item in raw_env.split(","):
        if item.strip():
            names.add(item.strip())
    for item in cli_items or []:
        if item.strip():
            names.add(item.strip())
    return names


def resolve_ttc_path(filename: str, extra_font_dir: Path | None) -> Path | None:
    search_dirs = []
    if extra_font_dir is not None:
        search_dirs.append(extra_font_dir)
    env_dir = os.environ.get("STICKY_CJK_FONT_DIR", "").strip()
    if env_dir:
        search_dirs.append(Path(env_dir))
    search_dirs.extend(
        [
            Path("/usr/share/fonts/opentype/noto"),
            Path("/usr/share/fonts/noto-cjk"),
            Path("/usr/share/fonts/TTF"),
        ]
    )
    for d in search_dirs:
        cand = d / filename
        if cand.is_file():
            return cand
    return None


def load_pi_dotenv_defaults() -> None:
    env_file = Path(__file__).resolve().parent.parent / "pi_services" / ".env"
    if not env_file.is_file():
        return
    for line in env_file.read_text(encoding="utf-8").splitlines():
        s = line.strip()
        if not s or s.startswith("#") or "=" not in s:
            continue
        k, v = s.split("=", 1)
        key, val = k.strip(), v.strip().strip('"').strip("'")
        if key and val and "${" not in val and key not in os.environ:
            os.environ[key] = val


def extract_tc_fonts(fonts_dir: Path, extra_font_dir: Path | None = None) -> None:
    """Extract Traditional Chinese (index 3) subfonts from Noto CJK TTC collections + CJK fallback."""
    specs = [
        ("NotoSansCJK-Regular.ttc", "NotoSansTC", "NotoSansTC-Regular.otf"),
        ("NotoSansCJK-Bold.ttc", "NotoSansTC", "NotoSansTC-Bold.otf"),
        ("NotoSerifCJK-Regular.ttc", "NotoSerifTC", "NotoSerifTC-Regular.otf"),
        ("NotoSerifCJK-Bold.ttc", "NotoSerifTC", "NotoSerifTC-Bold.otf"),
    ]
    for src_name, family, out_name in specs:
        out_dir = fonts_dir / family
        out_dir.mkdir(parents=True, exist_ok=True)
        out_path = out_dir / out_name
        if out_path.exists() and out_path.stat().st_size > 1_000_000:
            print(f"[FONT] Exists: {out_path}")
            continue
        src_ttc = resolve_ttc_path(src_name, extra_font_dir)
        if src_ttc is None:
            print(f"[FONT] Skip (missing system TTC {src_name}; set STICKY_CJK_FONT_DIR if needed)")
            continue
        ttc = TTCollection(str(src_ttc))
        tc_index = 3 if len(ttc.fonts) > 3 else 0
        ttc.fonts[tc_index].save(str(out_path))
        print(f"[FONT] Extracted {out_path} ({out_path.stat().st_size / 1024 / 1024:.2f} MB)")

    # Populate /fonts/fallback/NotoSansTC-Regular.otf so mixed Western+CJK books never show tofu boxes
    primary_sans = fonts_dir / "NotoSansTC" / "NotoSansTC-Regular.otf"
    fallback_sans = fonts_dir / "fallback" / "NotoSansTC-Regular.otf"
    if primary_sans.is_file() and primary_sans.stat().st_size > 1_000_000:
        fallback_sans.parent.mkdir(parents=True, exist_ok=True)
        if not fallback_sans.exists() or fallback_sans.stat().st_size != primary_sans.stat().st_size:
            shutil.copy2(primary_sans, fallback_sans)
            print(f"[FONT] Populated CJK fallback -> {fallback_sans}")


def _normalize_power_profile(raw: str | None) -> str:
    val = (raw or "").strip().lower()
    if val in ("eco", "balanced", "active"):
        return val
    return "balanced"


def _env_truthy(raw: str | None) -> bool:
    return (raw or "").strip().lower() in ("1", "true", "yes", "on")


def sync_sd_shared_config(
    sd_root: Path,
    timezone: str,
    locale: str,
    power_profile: str = "balanced",
    ap_ssid: str = "",
    ap_password: str = "",
    ap_hidden: bool = False,
    lat: float = 25.0330,
    lon: float = 121.5654,
    vad_auto_stop: bool = False,
) -> None:
    """Write or update /sticky/ota0_config.json with shared timezone, locale, power profile, geo, VAD, and AP policy."""
    cfg_path = sd_root / "sticky" / "ota0_config.json"
    cfg_path.parent.mkdir(parents=True, exist_ok=True)
    data: dict[str, object] = {
        "timezone": timezone,
        "locale": locale,
        "power_profile": _normalize_power_profile(power_profile),
        "rotate_sec": 20,
        "default_page": 0,
        "imu_tap_wake": False,
        "flip_180": False,
        "vad_auto_stop": bool(vad_auto_stop),
        "lat": round(float(lat), 4),
        "lon": round(float(lon), 4),
        "quiet_start_hour": 22,
        "quiet_end_hour": 7,
        "ap_hidden": bool(ap_hidden),
    }
    if cfg_path.is_file():
        try:
            existing = json.loads(cfg_path.read_text(encoding="utf-8"))
            if isinstance(existing, dict):
                data.update(existing)
        except Exception:
            pass
    if timezone:
        data["timezone"] = timezone
    if locale:
        data["locale"] = locale
    data["power_profile"] = _normalize_power_profile(power_profile)
    data["vad_auto_stop"] = bool(vad_auto_stop)
    data["lat"] = round(float(lat), 4)
    data["lon"] = round(float(lon), 4)
    data["ap_hidden"] = bool(ap_hidden)
    ap_ssid_clean = ap_ssid.strip()[:31]
    if ap_ssid_clean:
        data["ap_ssid"] = ap_ssid_clean
    ap_pass_clean = ap_password.strip()[:63]
    if len(ap_pass_clean) >= 8:
        data["ap_password"] = ap_pass_clean
    elif ap_pass_clean:
        print("[CONFIG] Warning: STICKY_AP_PASSWORD < 8 chars ignored; device will generate an 8-char random WPA2 PIN.")
    cfg_path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    ap_pass_state = "configured" if len(str(data.get("ap_password") or "")) >= 8 else "auto-pin"
    print(
        f"[CONFIG] Synced {cfg_path} (timezone={data['timezone']}, locale={data['locale']}, "
        f"power_profile={data['power_profile']}, ap_hidden={data['ap_hidden']}, ap_pass={ap_pass_state})"
    )


def file_sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def is_scanned_pdf(pdf_path: Path, min_chars_per_page: float = 25.0, sample_pages: int = 5) -> bool:
    """Heuristically classify a PDF as scanned image-only when sampled pages lack text."""
    doc = pymupdf.open(str(pdf_path))
    try:
        n_check = min(sample_pages, len(doc))
        if n_check == 0:
            return False
        total_chars = 0
        for pno in range(n_check):
            txt = doc[pno].get_text("text") or ""
            total_chars += len("".join(txt.split()))
        avg_chars = total_chars / float(n_check)
        return avg_chars < min_chars_per_page
    finally:
        doc.close()


def build_chapter_ranges(doc: pymupdf.Document) -> list[tuple[str, int, int]]:
    """Build (title, start_page, end_page_exclusive) ranges from PDF TOC or 20-page chunks."""
    n_pages = len(doc)
    toc = doc.get_toc(simple=True) or []
    entries: list[tuple[int, str]] = []
    seen_pages: set[int] = set()
    for level, title, page1 in toc:
        if level > 2:
            continue
        p0 = max(0, min(n_pages - 1, int(page1) - 1))
        if p0 in seen_pages:
            continue
        seen_pages.add(p0)
        entries.append((p0, title.strip() or f"章節 {len(entries) + 1}"))
    entries.sort(key=lambda x: x[0])

    if not entries:
        chunk = 20
        return [
            (f"第 {i + 1}–{min(i + chunk, n_pages)} 頁", i, min(i + chunk, n_pages))
            for i in range(0, n_pages, chunk)
        ]

    ranges: list[tuple[str, int, int]] = []
    if entries[0][0] > 0:
        ranges.append(("目錄與前言", 0, entries[0][0]))
    for idx, (start_p, title) in enumerate(entries):
        end_p = entries[idx + 1][0] if idx + 1 < len(entries) else n_pages
        if end_p > start_p:
            ranges.append((title, start_p, end_p))
    return ranges


def convert_pdf_to_epub(pdf_path: Path, out_epub: Path) -> None:
    """Convert a text-layer PDF into a reflowable EPUB with extracted inline images."""
    doc = pymupdf.open(str(pdf_path))
    title = (doc.metadata or {}).get("title") or pdf_path.stem
    author = (doc.metadata or {}).get("author") or "Unknown"

    book = epub.EpubBook()
    book.set_identifier(hashlib.sha256(pdf_path.name.encode("utf-8")).hexdigest()[:16])
    book.set_title(title)
    book.set_language("zh-Hant")
    book.add_author(author)

    style = epub.EpubItem(
        uid="style_default",
        file_name="style/default.css",
        media_type="text/css",
        content=b"body{line-height:1.6;} h1,h2{margin:0.8em 0 0.4em;} p{margin:0.4em 0; text-indent:0;} img{max-width:100%; height:auto; display:block; margin:0.5em auto;}",
    )
    book.add_item(style)

    chapters: list[epub.EpubHtml] = []
    img_counter = 0
    seen_hashes: dict[str, str] = {}
    xref_cache: dict[int, str | None] = {}

    xref_freq: dict[int, int] = {}
    for pno in range(len(doc)):
        for info in doc[pno].get_images(full=False):
            xref = info[0]
            xref_freq[xref] = xref_freq.get(xref, 0) + 1

    def add_gray_png(img: Image.Image) -> str | None:
        nonlocal img_counter
        if img.width < 64 or img.height < 64:
            return None
        img = img.convert("L")
        if img.width > 460:
            ratio = 460.0 / img.width
            img = img.resize((460, max(1, int(img.height * ratio))), Image.Resampling.BILINEAR)
        if np.asarray(img).std() < 4.0:
            return None
        buf = io.BytesIO()
        img.save(buf, format="PNG", compress_level=1)
        data = buf.getvalue()
        h = hashlib.md5(data).hexdigest()
        if h in seen_hashes:
            return seen_hashes[h]
        img_counter += 1
        img_name = f"images/img_{img_counter:04d}.png"
        seen_hashes[h] = img_name
        book.add_item(
            epub.EpubItem(
                uid=f"img_{img_counter:04d}",
                file_name=img_name,
                media_type="image/png",
                content=data,
            )
        )
        return img_name

    def extract_xref_image(xref: int) -> str | None:
        if xref in xref_cache:
            return xref_cache[xref]
        if xref_freq.get(xref, 0) > 4:
            xref_cache[xref] = None
            return None
        try:
            pix = pymupdf.Pixmap(doc, xref)
            if pix.width < 64 or pix.height < 64:
                xref_cache[xref] = None
                return None
            if pix.alpha or pix.n - pix.alpha > 3:
                pix = pymupdf.Pixmap(pymupdf.csRGB, pix)
            mode = "RGB" if pix.n >= 3 else "L"
            img = Image.frombytes(mode, [pix.width, pix.height], pix.samples)
            res = add_gray_png(img)
        except Exception:
            res = None
        xref_cache[xref] = res
        return res

    processed_pages = 0
    total_pages = len(doc)
    print(f"[EPUB] Converting {pdf_path.name} ({total_pages} pages)...", flush=True)

    for ch_idx, (ch_title, start_p, end_p) in enumerate(build_chapter_ranges(doc), 1):
        parts = [f"<h2>{html.escape(ch_title)}</h2>"]
        for pno in range(start_p, end_p):
            page = doc[pno]
            text_blocks = [b for b in page.get_text("blocks", flags=0) if b[6] == 0]
            text_blocks.sort(key=lambda b: (round(b[1], 1), round(b[0], 1)))
            for blk in text_blocks:
                para = " ".join(ln.strip() for ln in str(blk[4]).splitlines() if ln.strip()).strip()
                if para:
                    parts.append(f"<p>{html.escape(para)}</p>")

            page_xrefs: list[int] = []
            for info in page.get_images(full=False):
                xr = info[0]
                if xr not in page_xrefs:
                    page_xrefs.append(xr)
            for xr in page_xrefs:
                img_name = extract_xref_image(xr)
                if img_name:
                    parts.append(f'<p><img src="../{img_name}" alt=""/></p>')

            processed_pages += 1
            if processed_pages % 100 == 0:
                print(f"  ... {pdf_path.name}: {processed_pages}/{total_pages} pages ({img_counter} imgs)", flush=True)

        ch = epub.EpubHtml(title=ch_title, file_name=f"text/ch_{ch_idx:03d}.xhtml", lang="zh-Hant")
        ch.content = (
            f'<?xml version="1.0" encoding="utf-8"?>'
            f'<html xmlns="http://www.w3.org/1999/xhtml"><head><title>{html.escape(ch_title)}</title>'
            f'<link rel="stylesheet" href="../style/default.css" type="text/css"/></head>'
            f'<body>{"".join(parts)}</body></html>'
        ).encode("utf-8")
        ch.add_item(style)
        book.add_item(ch)
        chapters.append(ch)

    book.toc = tuple(chapters)
    book.add_item(epub.EpubNcx())
    book.add_item(epub.EpubNav())
    book.spine = ["nav", *chapters]
    epub.write_epub(str(out_epub), book)
    print(
        f"[EPUB] {pdf_path.name} -> {out_epub.name} ({len(doc)} pages, {len(chapters)} chapters, "
        f"{img_counter} imgs, {out_epub.stat().st_size / 1024 / 1024:.2f} MB)",
        flush=True,
    )


def encode_xth_page(pil_gray: Image.Image) -> bytes:
    """Encode a 480x800 grayscale PIL image into an XTH (2-bit, column-major R-to-L) page record."""
    w, h = 480, 800
    arr = np.asarray(pil_gray, dtype=np.uint8)
    pv = np.zeros((h, w), dtype=np.uint8)
    pv[arr < 210] = 2
    pv[arr < 150] = 1
    pv[arr < 85] = 3

    bit1 = (pv >> 1) & 1
    bit2 = pv & 1

    b1_cols = np.packbits(bit1[:, ::-1].T.reshape(w, h // 8, 8), axis=2, bitorder="big").tobytes()
    b2_cols = np.packbits(bit2[:, ::-1].T.reshape(w, h // 8, 8), axis=2, bitorder="big").tobytes()
    payload = b1_cols + b2_cols  # 96000 bytes
    md5_8 = struct.unpack("<Q", hashlib.md5(payload).digest()[:8])[0]
    page_hdr = struct.pack("<IHHBBIQ", 0x00485458, w, h, 0, 0, len(payload), md5_8)
    return page_hdr + payload


def convert_scanned_pdf_to_xtch(pdf_path: Path, out_xtch: Path) -> None:
    """Render a scanned PDF to auto-cropped 480x800 2-bit grayscale .xtch."""
    doc = pymupdf.open(str(pdf_path))
    n_pages = len(doc)
    w, h = 480, 800
    page_records: list[bytes] = []
    print(f"[XTCH] Converting {pdf_path.name} ({n_pages} pages)...", flush=True)

    for i in range(n_pages):
        if (i + 1) % 40 == 0:
            print(f"  ... {pdf_path.name}: {i + 1}/{n_pages} pages", flush=True)
        pix = doc[i].get_pixmap(matrix=pymupdf.Matrix(2.0, 2.0), colorspace=pymupdf.csGRAY, alpha=False)
        img = Image.frombytes("L", [pix.width, pix.height], pix.samples)

        arr = np.asarray(img)
        coords = np.argwhere(arr < 238)
        if coords.size > 0:
            y0, x0 = coords.min(axis=0)
            y1, x1 = coords.max(axis=0) + 1
            pad = 12
            img = img.crop((max(0, x0 - pad), max(0, y0 - pad), min(img.width, x1 + pad), min(img.height, y1 + pad)))

        img = ImageOps.autocontrast(img, cutoff=1)
        scale = min((w - 8) / img.width, (h - 8) / img.height)
        nw = max(1, int(img.width * scale))
        nh = max(1, int(img.height * scale))
        resized = img.resize((nw, nh), Image.Resampling.LANCZOS)
        canvas = Image.new("L", (w, h), 255)
        canvas.paste(resized, ((w - nw) // 2, (h - nh) // 2))
        page_records.append(encode_xth_page(canvas))

    title_bytes = pdf_path.stem.encode("utf-8")[:127].ljust(128, b"\x00")
    author_bytes = b"PDF-Scan".ljust(64, b"\x00")
    metadata_offset = 56
    page_table_offset = metadata_offset + 128 + 64
    data_offset = page_table_offset + n_pages * 16

    header = struct.pack(
        "<IBBHBBBBIQQQQII",
        0x48435458,  # XTCH_MAGIC
        1,
        0,
        n_pages,
        0,
        1,
        0,
        0,
        0,
        metadata_offset,
        page_table_offset,
        data_offset,
        0,
        0,
        0,
    )
    assert len(header) == 56

    table_chunks = []
    cur_off = data_offset
    for rec in page_records:
        table_chunks.append(struct.pack("<QIHH", cur_off, len(rec), w, h))
        cur_off += len(rec)

    with out_xtch.open("wb") as f:
        f.write(header)
        f.write(title_bytes)
        f.write(author_bytes)
        for tc in table_chunks:
            f.write(tc)
        for rec in page_records:
            f.write(rec)

    print(f"[XTCH] {pdf_path.name} -> {out_xtch.name} ({n_pages} pages, {out_xtch.stat().st_size / 1024 / 1024:.2f} MB)")


def ensure_ota1_build_font(extra_font_dir: Path | None = None, sd_fonts_dir: Path | None = None) -> None:
    """Ensure firmware/ota_1_voice/fonts/NotoSansTC-Regular.otf exists for ESPHome & font scripts."""
    repo_root = Path(__file__).resolve().parent.parent
    target = repo_root / "firmware" / "ota_1_voice" / "fonts" / "NotoSansTC-Regular.otf"
    if target.exists() and target.stat().st_size > 1_000_000:
        print(f"[FONT] Build font ready: {target}")
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    sd_cand = (sd_fonts_dir / "NotoSansTC" / "NotoSansTC-Regular.otf") if sd_fonts_dir else None
    if sd_cand and sd_cand.is_file() and sd_cand.stat().st_size > 1_000_000:
        shutil.copy2(sd_cand, target)
        print(f"[FONT] Copied build font -> {target}")
        return
    src_ttc = resolve_ttc_path("NotoSansCJK-Regular.ttc", extra_font_dir)
    if src_ttc is None:
        print("[FONT] Skip build font (missing NotoSansCJK-Regular.ttc; install fonts-noto-cjk or set STICKY_CJK_FONT_DIR)")
        return
    ttc = TTCollection(str(src_ttc))
    tc_index = 3 if len(ttc.fonts) > 3 else 0
    ttc.fonts[tc_index].save(str(target))
    print(f"[FONT] Extracted build font -> {target} ({target.stat().st_size / 1024 / 1024:.2f} MB)")



def ensure_default_brand_sleep_bmp(sd_root: Path) -> None:
    """Create default 480x800 24-bit /sleep.bmp from Taurus logo for ota_2 if absent."""
    dst = sd_root / "sleep.bmp"
    if dst.exists():
        return
    logo = Path(__file__).resolve().parent.parent / "docs" / "assets" / "taurus_logo.png"
    if not logo.exists():
        return
    try:
        im = Image.open(logo).convert("RGBA")
        bg = Image.new("RGB", (480, 800), (255, 255, 255))
        im.thumbnail((360, 360), Image.Resampling.LANCZOS)
        bg.paste(im, ((480 - im.width) // 2, (800 - im.height) // 2 - 30), im)
        bg.save(dst, format="BMP")
        print(f"[SLEEP] Created default Taurus brand sleep image: {dst}")
    except Exception as exc:
        print(f"[WARN] Could not generate default /sleep.bmp: {exc}")

def main(argv: list[str] | None = None) -> int:
    load_pi_dotenv_defaults()
    ap = argparse.ArgumentParser(description="Prepare a FAT32 MicroSD card and build fonts for reTerminal Sticky.")
    ap.add_argument("--ebook-src", default=None, help="Source folder containing .epub / .pdf / .txt / .xtch files")
    ap.add_argument("--sd-root", default=None, help="Mounted FAT32 MicroSD root directory")
    ap.add_argument("--font-dir", default=None, help="Directory holding Noto CJK .ttc collections")
    ap.add_argument("--timezone", default=None, help="Default timezone written to /sticky/ota0_config.json")
    ap.add_argument("--locale", default=None, help="Default UI locale (zh-TW or en-US) written to /sticky/ota0_config.json")
    ap.add_argument(
        "--power-profile",
        choices=["eco", "balanced", "active"],
        default=None,
        help="Default power profile (eco/balanced/active) written to /sticky/ota0_config.json",
    )
    ap.add_argument("--ap-ssid", default=None, help="Optional custom Web Studio AP SSID")
    ap.add_argument("--ap-password", default=None, help="Optional Web Studio WPA2 password (>= 8 chars)")
    ap.add_argument("--ap-hidden", action="store_true", default=None, help="Hide Web Studio SoftAP SSID broadcast")
    ap.add_argument("--scanned", action="append", default=None, help="Force PDF filename to render as scanned .xtch")
    ap.add_argument("--min-text-chars", type=float, default=None, help="Auto-detect scanned PDF below N chars/page")
    ap.add_argument("--skip-fonts", action="store_true", help="Skip extracting Noto CJK OTF fonts")
    ap.add_argument("--skip-ebooks", action="store_true", help="Only initialize directories and fonts")
    ap.add_argument("--sleep-image", default=None, help="Optional PNG/JPG/BMP written to /sticky/sleep_screen.bin & /sleep.bmp")
    ap.add_argument("--sleep-fit", choices=["crop", "contain", "stretch"], default="crop")
    ap.add_argument("--sleep-dither", choices=["floyd", "threshold"], default="floyd")
    ap.add_argument("--build-fonts-only", action="store_true", help="Only extract firmware/ota_1_voice/fonts/NotoSansTC-Regular.otf without SD card")
    args = ap.parse_args(argv)

    extra_font_dir = Path(args.font_dir) if args.font_dir else None
    if args.build_fonts_only:
        ensure_ota1_build_font(extra_font_dir, None)
        return 0

    ebook_src = Path(args.ebook_src) if args.ebook_src else env_path("STICKY_EBOOK_SRC_DIR", "NEXTCLOUD_EBOOK_DIR", "./ebooks")
    sd_root = Path(args.sd_root) if args.sd_root else env_path("STICKY_SD_ROOT", None, "/mnt/sticky_sd")
    tz_val = (args.timezone or os.environ.get("STICKY_TIMEZONE", "Asia/Taipei")).strip() or "Asia/Taipei"
    loc_raw = (args.locale or os.environ.get("STICKY_LOCALE", "zh-TW")).strip()
    loc_val = "en-US" if loc_raw.lower().startswith("en") else "zh-TW"
    power_profile = _normalize_power_profile(args.power_profile or os.environ.get("STICKY_POWER_PROFILE", "balanced"))
    ap_ssid = (args.ap_ssid if args.ap_ssid is not None else os.environ.get("STICKY_AP_SSID", "")).strip()
    ap_password = (args.ap_password if args.ap_password is not None else os.environ.get("STICKY_AP_PASSWORD", "")).strip()
    ap_hidden = bool(args.ap_hidden) if args.ap_hidden is not None else _env_truthy(os.environ.get("STICKY_AP_HIDDEN", "0"))
    try:
        lat_val = float(os.environ.get("STICKY_LAT", "25.0330") or "25.0330")
    except ValueError:
        lat_val = 25.0330
    try:
        lon_val = float(os.environ.get("STICKY_LON", "121.5654") or "121.5654")
    except ValueError:
        lon_val = 121.5654
    vad_auto_stop = _env_truthy(os.environ.get("STICKY_VAD_AUTO_STOP", "0"))
    threshold = args.min_text_chars if args.min_text_chars is not None else float(
        os.environ.get("STICKY_SCANNED_TEXT_THRESHOLD", "25")
    )
    scanned_overrides = parse_scanned_overrides(args.scanned)

    if not sd_root.exists():
        print(f"ERROR: SD root {sd_root} does not exist (mount your FAT32 card or pass --sd-root)", file=sys.stderr)
        return 1

    books_dir = sd_root / "Books"
    fonts_dir = sd_root / "fonts"
    for d in [
        books_dir,
        fonts_dir,
        fonts_dir / "fallback",
        sd_root / ".crosspoint",
        sd_root / "sticky",
        sd_root / "notes" / "queue",
        sd_root / "notes" / "archive",
        sd_root / "logs",
    ]:
        d.mkdir(parents=True, exist_ok=True)

    sync_sd_shared_config(
        sd_root,
        tz_val,
        loc_val,
        power_profile=power_profile,
        ap_ssid=ap_ssid,
        ap_password=ap_password,
        ap_hidden=ap_hidden,
        lat=lat_val,
        lon=lon_val,
        vad_auto_stop=vad_auto_stop,
    )

    if args.sleep_image:
        src_img = Path(args.sleep_image)
        if not src_img.is_file():
            print(f"ERROR: Sleep image not found: {src_img}", file=sys.stderr)
            return 1
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        from set_sleep_image import write_sleep_files_to_sd  # type: ignore

        bin_p, bmp_p = write_sleep_files_to_sd(src_img, sd_root, fit=args.sleep_fit, dither=args.sleep_dither)
        print(f"[SLEEP] Installed {bin_p} & {bmp_p}")

    if not args.skip_fonts:
        extract_tc_fonts(fonts_dir, extra_font_dir)
        ensure_ota1_build_font(extra_font_dir, fonts_dir)

    if args.skip_ebooks:
        return 0
    if not ebook_src.is_dir():
        print(f"[EBOOK] Source directory not found ({ebook_src}); directories ready.")
        return 0

    src_files = sorted([p for p in ebook_src.iterdir() if p.is_file()], key=lambda p: p.name)
    src_epub_stems = {p.stem for p in src_files if p.suffix.lower() == ".epub"}
    seen_hashes: dict[str, str] = {}

    for src in src_files:
        digest = file_sha256(src)
        if digest in seen_hashes:
            print(f"[SKIP] Duplicate content ({seen_hashes[digest]}): {src.name}")
            continue
        seen_hashes[digest] = src.name

        ext = src.suffix.lower()
        if ext in (".epub", ".txt", ".xtc", ".xtch"):
            dst = books_dir / src.name
            if dst.exists() and dst.stat().st_size == src.stat().st_size:
                print(f"[COPY] Exists: {src.name}")
            else:
                shutil.copy2(src, dst)
                print(f"[COPY] {src.name} ({dst.stat().st_size / 1024 / 1024:.2f} MB)")
        elif ext == ".pdf":
            if src.stem in src_epub_stems and src.name not in scanned_overrides:
                print(f"[SKIP] Native EPUB already exists for: {src.name}")
                continue
            scanned = (src.name in scanned_overrides) or is_scanned_pdf(src, min_chars_per_page=threshold)
            if scanned:
                out_xtch = books_dir / f"{src.stem}.xtch"
                if out_xtch.exists() and out_xtch.stat().st_size > 100_000:
                    print(f"[XTCH] Exists: {out_xtch.name}")
                else:
                    convert_scanned_pdf_to_xtch(src, out_xtch)
            else:
                out_epub = books_dir / f"{src.stem}.epub"
                if out_epub.exists() and out_epub.stat().st_size > 10_000:
                    print(f"[EPUB] Exists: {out_epub.name}")
                else:
                    convert_pdf_to_epub(src, out_epub)
    ensure_default_brand_sleep_bmp(sd_root)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
