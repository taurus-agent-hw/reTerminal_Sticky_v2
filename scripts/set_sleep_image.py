#!/usr/bin/env python3
"""Configure or clear the custom Deep Sleep artwork across Sticky ota_0 / ota_1 / ota_2.

Outputs:
  1. --sd-root /mnt/sticky_sd : writes /sticky/sleep_screen.bin (48000B 1-bit panel native)
                                AND /sleep.bmp (480x800 24-bit portrait BMP for CrossPoint)
  2. --usb /dev/ttyACM0       : uploads directly over UART0 to ota_0 flash cache (+ SD if present)
"""

from __future__ import annotations

import argparse
import sys
import time
import zlib
from pathlib import Path

from PIL import Image, ImageOps

PORT_W = 480
PORT_H = 800
PANEL_W = 800
PANEL_H = 480
FRAME_BYTES = PANEL_W * PANEL_H // 8  # 48000


def prepare_portrait(
    img: Image.Image, fit: str = "crop", rotate_deg: int = 0, invert: bool = False
) -> Image.Image:
    img = ImageOps.exif_transpose(img)
    if rotate_deg % 360:
        img = img.rotate(-(rotate_deg % 360), expand=True, fillcolor="white")
    if img.mode in ("RGBA", "LA") or (img.mode == "P" and "transparency" in img.info):
        rgba = img.convert("RGBA")
        bg = Image.new("RGBA", rgba.size, (255, 255, 255, 255))
        bg.alpha_composite(rgba)
        gray = bg.convert("L")
    else:
        gray = img.convert("L")

    if gray.size != (PORT_W, PORT_H):
        if fit == "contain":
            gray = ImageOps.pad(gray, (PORT_W, PORT_H), method=Image.Resampling.LANCZOS, color=255)
        elif fit == "stretch":
            gray = gray.resize((PORT_W, PORT_H), Image.Resampling.LANCZOS)
        else:
            gray = ImageOps.fit(gray, (PORT_W, PORT_H), method=Image.Resampling.LANCZOS)

    if invert:
        gray = ImageOps.invert(gray)
    return gray


def quantize_portrait(gray: Image.Image, dither: str = "floyd") -> Image.Image:
    if dither == "floyd":
        return gray.convert("1", dither=Image.FLOYDSTEINBERG).convert("L")
    return gray.point(lambda v: 255 if v >= 128 else 0, mode="L")


def portrait_to_panel_1bit(bw_portrait: Image.Image) -> bytes:
    rot = bw_portrait.transpose(Image.ROTATE_90)
    px = rot.load()
    out = bytearray(FRAME_BYTES)
    stride = PANEL_W // 8
    for y in range(PANEL_H):
        row_off = y * stride
        for bx in range(stride):
            v = 0
            x0 = bx * 8
            for bit in range(8):
                if px[x0 + bit, y] >= 128:
                    v |= 0x80 >> bit
            out[row_off + bx] = v
    return bytes(out)



def quantize_portrait_gray4(gray: Image.Image) -> Image.Image:
    """Quantize 8-bit grayscale portrait to 4 e-paper levels (0, 85, 170, 255) using 4-color palette."""
    pal_img = Image.new("P", (1, 1))
    palette = [0, 0, 0, 85, 85, 85, 170, 170, 170, 255, 255, 255] + [0] * (252 * 3)
    pal_img.putpalette(palette)
    return gray.convert("RGB").quantize(palette=pal_img, dither=Image.Dither.FLOYDSTEINBERG).convert("L")


def portrait_to_panel_gray4(gray4_portrait: Image.Image) -> bytes:
    """Pack 4-level portrait into 96,000B panel Gray4 (48,000B LSB + 48,000B MSB).
    Sticky Gray4 wire bits: G0(White,255)=11, G1(Light,170)=01, G2(Dark,85)=10, G3(Black,0)=00.
    """
    rot = gray4_portrait.transpose(Image.ROTATE_90)
    px = rot.load()
    lsb = bytearray(FRAME_BYTES)
    msb = bytearray(FRAME_BYTES)
    stride = PANEL_W // 8
    for y in range(PANEL_H):
        row_off = y * stride
        for bx in range(stride):
            vl = 0
            vm = 0
            x0 = bx * 8
            for bit in range(8):
                lum = px[x0 + bit, y]
                if lum >= 213:       # G0 White -> 0b11
                    hw = 3
                elif lum >= 128:     # G1 LightGray -> 0b01
                    hw = 1
                elif lum >= 43:      # G2 DarkGray -> 0b10
                    hw = 2
                else:                # G3 Black -> 0b00
                    hw = 0
                mask = 0x80 >> bit
                if hw & 2:
                    vm |= mask
                if hw & 1:
                    vl |= mask
            lsb[row_off + bx] = vl
            msb[row_off + bx] = vm
    return bytes(lsb) + bytes(msb)

def write_sleep_files_to_sd(
    src_image: Path,
    sd_root: Path,
    fit: str = "crop",
    dither: str = "floyd",
    rotate_deg: int = 0,
    invert: bool = False,
) -> tuple[Path, Path]:
    portrait_gray = prepare_portrait(Image.open(src_image), fit=fit, rotate_deg=rotate_deg, invert=invert)
    portrait_bw = quantize_portrait(portrait_gray, dither=dither)
    panel_bin = portrait_to_panel_1bit(portrait_bw)

    bin_path = sd_root / "sticky" / "sleep_screen.bin"
    bin_path.parent.mkdir(parents=True, exist_ok=True)
    bin_path.write_bytes(panel_bin)

    bmp_path = sd_root / "sleep.bmp"
    # Save clean uncompressed 24-bit RGB BMP for universal CrossPoint Bitmap::parseHeaders compatibility
    portrait_gray.convert("RGB").save(bmp_path, format="BMP")
    return bin_path, bmp_path


def clear_sleep_files_on_sd(sd_root: Path) -> None:
    for p in (sd_root / "sticky" / "sleep_screen.bin", sd_root / "sleep.bmp"):
        if p.exists():
            p.unlink()
            print(f"[SD] Removed {p}")


def push_sleep_via_usb(
    port: str,
    baud: int,
    panel_bin: bytes | None,
    preview: bool = False,
    wake_rts: bool = True,
) -> bool:
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "pi_services"))
    import usb_display_host as udh  # type: ignore

    ser = udh.open_serial_no_reset(port, baud)
    try:
        comp = zlib.compress(panel_bin, level=6) if panel_bin is not None else b""
        cmd = udh.CMD_CLEAR_SLEEP_IMG if panel_bin is None else udh.CMD_SET_SLEEP_IMG
        flags = 0 if panel_bin is None else (0x04 | (0x08 if preview else 0x00))

        for attempt in range(2):
            udh.send_frame(ser, cmd, comp, flags=flags)
            wait_s = 6.5 if preview else 4.5
            evts = udh.read_events(ser, wait_s, stop_on=(5,))
            for etype, code, ack_cmd, _x, _bat, _seq in evts:
                if etype == 5:
                    print(f"[USB] ACK status={code} cmd=0x{ack_cmd:02x}")
                    return code == 0
            if attempt == 0 and wake_rts:
                udh.pulse_rts_wake(ser)
                time.sleep(2.3)  # Total ~3.55s settle so ota_0 finishes boot before resend
            else:
                break
        print("[USB] ERROR: No ACK received from ota_0", file=sys.stderr)
        return False
    finally:
        ser.close()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Set or clear custom Deep Sleep artwork for reTerminal Sticky.")
    ap.add_argument("image", nargs="?", default=None, help="Source image (PNG/JPG/BMP/WebP)")
    ap.add_argument("--sd-root", default=None, help="Mounted MicroSD root directory")
    ap.add_argument("--usb", default=None, help="Serial port of running ota_0 device (e.g. /dev/ttyACM0)")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--fit", choices=["crop", "contain", "stretch"], default="crop")
    ap.add_argument("--dither", choices=["floyd", "threshold"], default="floyd")
    ap.add_argument("--rotate", type=int, default=0, help="Rotate degrees clockwise before framing")
    ap.add_argument("--invert", action="store_true", help="Invert black/white")
    ap.add_argument("--preview", action="store_true", help="Preview uploaded sleep screen on EPD immediately")
    ap.add_argument("--clear", action="store_true", help="Clear custom Deep Sleep image and restore default")
    args = ap.parse_args(argv)

    if not args.clear and not args.image:
        ap.error("Provide an image path or --clear")
    if not args.sd_root and not args.usb:
        ap.error("Specify at least one target: --sd-root PATH and/or --usb PORT")

    panel_bin: bytes | None = None
    if not args.clear:
        img_path = Path(args.image)
        if not img_path.is_file():
            print(f"ERROR: Image file not found: {img_path}", file=sys.stderr)
            return 1
        portrait_gray = prepare_portrait(
            Image.open(img_path), fit=args.fit, rotate_deg=args.rotate, invert=args.invert
        )
        portrait_bw = quantize_portrait(portrait_gray, dither=args.dither)
        panel_bin = portrait_to_panel_1bit(portrait_bw)

        if args.sd_root:
            sd_root = Path(args.sd_root)
            if not sd_root.exists():
                print(f"ERROR: SD root {sd_root} does not exist", file=sys.stderr)
                return 1
            bin_p, bmp_p = write_sleep_files_to_sd(
                img_path, sd_root, fit=args.fit, dither=args.dither, rotate_deg=args.rotate, invert=args.invert
            )
            print(f"[SD] Wrote {bin_p} ({len(panel_bin)} B) & {bmp_p}")
    else:
        if args.sd_root:
            sd_root = Path(args.sd_root)
            if not sd_root.exists():
                print(f"ERROR: SD root {sd_root} does not exist", file=sys.stderr)
                return 1
            clear_sleep_files_on_sd(sd_root)

    if args.usb:
        if not push_sleep_via_usb(args.usb, args.baud, panel_bin, preview=args.preview):
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
