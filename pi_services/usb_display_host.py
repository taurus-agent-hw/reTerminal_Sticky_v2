#!/usr/bin/env python3
"""USB Serial secondary display host for Sticky ota_0 Dual-Mode (921600 baud STKY/EVNT)."""

from __future__ import annotations

import argparse
import datetime as dt
import os
import struct
import time
import zlib
from pathlib import Path

import serial
from PIL import Image, ImageDraw, ImageFont, ImageOps

try:
    from zoneinfo import ZoneInfo
except Exception:  # pragma: no cover
    ZoneInfo = None  # type: ignore[assignment]

PORT_W = 480
PORT_H = 800
PANEL_W = 800
PANEL_H = 480
FRAME_BYTES = PANEL_W * PANEL_H // 8  # 48000 bytes

CMD_PING = 0x01
CMD_BW_RAW = 0x02
CMD_BW_ZLIB = 0x03
CMD_GRAY4_ZLIB = 0x04
CMD_CLEAR = 0x05
CMD_OPEN_MENU = 0x06
CMD_EXIT = 0x07
CMD_SET_SLEEP_IMG = 0x08
CMD_CLEAR_SLEEP_IMG = 0x09

EVT_NAMES = {
    1: "TOUCH_TAP",
    2: "TOUCH_DOWN",
    3: "TOUCH_UP",
    4: "BTN_PRESS",
    5: "ACK",
    6: "PONG",
    7: "ORIENTATION",
}


def resolve_user_locale() -> str:
    loc_spec = os.environ.get("STICKY_LOCALE", "").strip()
    if not loc_spec or "${" in loc_spec:
        env_file = Path(__file__).resolve().parent / ".env"
        if env_file.is_file():
            for line in env_file.read_text(encoding="utf-8").splitlines():
                s = line.strip()
                if s.startswith("STICKY_LOCALE="):
                    val = s.split("=", 1)[1].strip().strip('"').strip("'")
                    if val and "${" not in val:
                        loc_spec = val
                    break
    return "en-US" if loc_spec.lower().startswith("en") else "zh-TW"


def resolve_user_now() -> dt.datetime:
    tz_spec = os.environ.get("STICKY_TIMEZONE", "").strip()
    if not tz_spec or "${" in tz_spec:
        env_file = Path(__file__).resolve().parent / ".env"
        if env_file.is_file():
            for line in env_file.read_text(encoding="utf-8").splitlines():
                s = line.strip()
                if s.startswith("STICKY_TIMEZONE="):
                    val = s.split("=", 1)[1].strip().strip('"').strip("'")
                    if val and "${" not in val:
                        tz_spec = val
                    break
    if tz_spec and ZoneInfo is not None:
        try:
            return dt.datetime.now(ZoneInfo(tz_spec))
        except Exception:
            pass
    return dt.datetime.now().astimezone()


def resolve_font_path() -> str | None:
    candidates = [
        os.environ.get("STICKY_FONT_PATH", ""),
        str(Path(__file__).resolve().parent.parent / "firmware/ota_1_voice/fonts/NotoSansTC-Regular.otf"),
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "C:/Windows/Fonts/NotoSansTC-VF.ttf",
        "C:/Windows/Fonts/msjh.ttc",
    ]
    for p in candidates:
        if p and "${" not in p and Path(p).is_file():
            return p
    return None


def load_font(font_path: str | None, size: int):
    if font_path:
        try:
            return ImageFont.truetype(font_path, size)
        except Exception:
            pass
    return ImageFont.load_default()


def open_serial_no_reset(port: str, baud: int = 921600) -> serial.Serial:
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 0.2
    ser.write_timeout = 2.0
    ser.dsrdtr = False
    ser.rtscts = False
    ser.dtr = False
    ser.rts = False
    ser.open()
    ser.dtr = False
    ser.rts = False
    return ser


def pulse_rts_wake(ser: serial.Serial) -> None:
    """Wake an ota_0 device from Deep Sleep via a single CH343P RTS reset pulse without entering bootloader."""
    ser.dtr = False
    ser.rts = True
    time.sleep(0.05)
    ser.rts = False
    time.sleep(1.25)
    ser.reset_input_buffer()


def send_frame(ser: serial.Serial, cmd: int, payload: bytes = b"", flags: int = 0) -> None:
    crc = zlib.crc32(payload) & 0xFFFFFFFF if payload else 0
    hdr = struct.pack("<4sBBHHHHII", b"STKY", cmd, flags, 0, 0, PANEL_W, PANEL_H, len(payload), crc)
    ser.write(hdr + payload)
    ser.flush()


def panel_to_portrait_xy(px: int, py: int) -> tuple[int, int]:
    return (PANEL_H - 1) - py, px


def format_event_line(etype: int, code: int, x: int, y: int, bat: int, seq: int) -> str:
    ename = EVT_NAMES.get(etype, str(etype))
    if etype == 7:
        deg = (code % 4) * 90
        return f"Event {ename} deg={deg}° (code={code}) bat={bat}% seq={seq}"
    px, py = panel_to_portrait_xy(x, y)
    return f"Event {ename} code={code} panel=({x},{y}) portrait=({px},{py}) bat={bat}% seq={seq}"


def read_events(
    ser: serial.Serial, wait_s: float = 0.5, stop_on: tuple[int, ...] = ()
) -> list[tuple[int, int, int, int, int, int]]:
    events: list[tuple[int, int, int, int, int, int]] = []
    buf = bytearray()
    deadline = time.monotonic() + wait_s
    while time.monotonic() < deadline:
        chunk = ser.read(ser.in_waiting or 1)
        if chunk:
            buf.extend(chunk)
        while len(buf) >= 16:
            idx = buf.find(b"EVNT")
            if idx < 0:
                if len(buf) > 3:
                    del buf[:-3]
                break
            if idx > 0:
                del buf[:idx]
            if len(buf) < 16:
                break
            _, etype, code, x, y, bat, seq = struct.unpack("<4sBBHHHI", bytes(buf[:16]))
            del buf[:16]
            events.append((etype, code, x, y, bat, seq))
            if etype in stop_on:
                return events
    return events


def prepare_portrait_image(
    img: Image.Image, fit: str = "crop", rotate_deg: int = 0, invert: bool = False
) -> Image.Image:
    """Resize/crop any input image into an upright 480x800 grayscale portrait PIL Image."""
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


def image_to_panel_1bit(
    img: Image.Image, dither: str = "threshold", fit: str = "crop", rotate_deg: int = 0, invert: bool = False
) -> bytes:
    """Convert Portrait 480x800 or Landscape 800x480 image into physical 800x480 1-bit MSB bytes."""
    if img.size == (PANEL_W, PANEL_H) and rotate_deg == 0 and not invert:
        work = img.convert("L")
    else:
        portrait = (
            img.convert("L")
            if (img.size == (PORT_W, PORT_H) and rotate_deg == 0 and not invert and dither == "threshold")
            else prepare_portrait_image(img, fit=fit, rotate_deg=rotate_deg, invert=invert)
        )
        work = portrait.transpose(Image.ROTATE_90)
    if dither == "floyd":
        bw = work.convert("1", dither=Image.FLOYDSTEINBERG)
        px = bw.load()
        thresh = 1
    else:
        px = work.load()
        thresh = 128
    out = bytearray(FRAME_BYTES)
    stride = PANEL_W // 8
    for y in range(PANEL_H):
        row_off = y * stride
        for bx in range(stride):
            v = 0
            x0 = bx * 8
            for bit in range(8):
                if px[x0 + bit, y] >= thresh:
                    v |= 0x80 >> bit
            out[row_off + bx] = v
    return bytes(out)


def image_to_panel_4gray(img: Image.Image) -> tuple[bytes, bytes]:
    """Convert image to (lsb, msb) 4-gray planes matching Ssd1677 00=black..11=white."""
    if img.size == (PORT_W, PORT_H):
        img = img.transpose(Image.ROTATE_90)
    elif img.size != (PANEL_W, PANEL_H):
        img = img.resize((PANEL_W, PANEL_H), Image.Resampling.LANCZOS)
    gray = img.convert("L")
    px = gray.load()
    lsb = bytearray(FRAME_BYTES)
    msb = bytearray(FRAME_BYTES)
    stride = PANEL_W // 8
    for y in range(PANEL_H):
        row_off = y * stride
        for bx in range(stride):
            v0 = 0
            v1 = 0
            x0 = bx * 8
            for bit in range(8):
                val = px[x0 + bit, y]
                q = 0 if val < 64 else (1 if val < 128 else (2 if val < 192 else 3))
                mask = 0x80 >> bit
                if q & 1:
                    v0 |= mask
                if (q >> 1) & 1:
                    v1 |= mask
            lsb[row_off + bx] = v0
            msb[row_off + bx] = v1
    return bytes(lsb), bytes(msb)


def make_pi_dashboard_image(font_path: str | None) -> Image.Image:
    img = Image.new("L", (PORT_W, PORT_H), 255)
    draw = ImageDraw.Draw(img)
    f26 = load_font(font_path, 26)
    f20 = load_font(font_path, 20)
    f56 = load_font(font_path, 56)

    is_en = resolve_user_locale() == "en-US"
    draw.rectangle((16, 16, PORT_W - 17, 92), fill=0)
    draw.text((32, 36), "Raspberry Pi USB Display" if is_en else "Raspberry Pi USB 副屏雙模", fill=255, font=f26)
    now = resolve_user_now()
    draw.text((32, 118), now.strftime("%H:%M:%S"), fill=0, font=f56)
    draw.text((32, 192), now.strftime("%Y-%m-%d  (%a)"), fill=0, font=f26)

    load_str = "--"
    if hasattr(os, "getloadavg"):
        load1, load5, load15 = os.getloadavg()
        load_str = f"{load1:.2f} / {load5:.2f} / {load15:.2f}"
    temp_str = "--"
    tpath = Path("/sys/class/thermal/thermal_zone0/temp")
    if tpath.exists():
        temp_str = f"{int(tpath.read_text().strip()) / 1000.0:.1f}°C"

    draw.rectangle((24, 250, PORT_W - 25, 470), outline=0, width=2)
    if is_en:
        draw.text((40, 270), f"Host CPU Temp: {temp_str}", fill=0, font=f26)
        draw.text((40, 316), f"System Load: {load_str}", fill=0, font=f20)
        draw.text((40, 356), "Stream: 921600 baud (zlib)", fill=0, font=f20)
        draw.text((40, 396), "Touch X/Y, Buttons & IMU Rotation", fill=0, font=f20)
        draw.rectangle((24, 716, PORT_W - 25, 772), outline=0, width=2)
        draw.text((44, 730), "Hold OK or triple-tap top-right for •••", fill=0, font=f20)
    else:
        draw.text((40, 270), f"主機 CPU 溫度：{temp_str}", fill=0, font=f26)
        draw.text((40, 316), f"系統負載：{load_str}", fill=0, font=f20)
        draw.text((40, 356), "串流速率：921600 baud (zlib 壓縮)", fill=0, font=f20)
        draw.text((40, 396), "回傳觸控 X/Y、實體鍵與 IMU 重力旋轉", fill=0, font=f20)
        draw.rectangle((24, 716, PORT_W - 25, 772), outline=0, width=2)
        draw.text((44, 730), "長按 OK 或連點右上 3 次開啟 ••• 選單", fill=0, font=f20)
    return img


def wait_ready_ping(
    ser: serial.Serial, attempts: int = 12, allow_wake_reset: bool = True
) -> tuple[int, int, int, int] | None:
    woken = False
    for idx in range(attempts):
        send_frame(ser, CMD_PING)
        evts = read_events(ser, 0.4, stop_on=(6,))
        for etype, _code, x, y, bat, seq in evts:
            if etype == 6:
                time.sleep(0.05)
                ser.reset_input_buffer()
                return (x, y, bat, seq)
        if allow_wake_reset and not woken and idx == 3:
            pulse_rts_wake(ser)
            woken = True
        else:
            time.sleep(0.2)
    return None


def push_image(ser: serial.Serial, img: Image.Image, gray4: bool) -> list[tuple[int, int, int, int, int, int]]:
    if gray4:
        lsb, msb = image_to_panel_4gray(img)
        comp = zlib.compress(lsb + msb, level=6)
        send_frame(ser, CMD_GRAY4_ZLIB, comp, flags=1)
    else:
        bw = image_to_panel_1bit(img)
        comp = zlib.compress(bw, level=6)
        send_frame(ser, CMD_BW_ZLIB, comp, flags=0)
    return read_events(ser, 4.0, stop_on=(5,))


def main() -> None:
    ap = argparse.ArgumentParser(description="Drive Sticky ota_0 Dual-Mode USB Serial Display.")
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--ping", action="store_true")
    ap.add_argument("--exit", action="store_true", help="Send CMD_EXIT so ota_0 returns to BLE stock dashboard")
    ap.add_argument("--demo-dashboard", action="store_true")
    ap.add_argument("--image", default=None)
    ap.add_argument("--export-standby", default=None, help="Export 1-bit 48000B /sticky/usb_standby.bin file")
    ap.add_argument("--set-sleep-image", default=None, help="Upload image as persistent custom Deep Sleep screen")
    ap.add_argument("--clear-sleep-image", action="store_true", help="Clear custom Deep Sleep screen and restore default")
    ap.add_argument("--sleep-preview", action="store_true", help="Immediately preview uploaded custom Deep Sleep screen")
    ap.add_argument("--dither", choices=["floyd", "threshold"], default="floyd")
    ap.add_argument("--fit", choices=["crop", "contain", "stretch"], default="crop")
    ap.add_argument("--gray4", action="store_true")
    ap.add_argument("--watch", type=float, default=0.0, help="Continuously refresh dashboard every N seconds")
    ap.add_argument("--listen", type=float, default=0.0, help="Listen N seconds for touch/btn/IMU orientation events")
    args = ap.parse_args()

    font_path = resolve_font_path()
    if args.export_standby:
        img = Image.open(args.image) if args.image else make_pi_dashboard_image(font_path)
        Path(args.export_standby).write_bytes(image_to_panel_1bit(img))
        print(f"Exported 48000-byte standby binary to {args.export_standby}")
        if not (
            args.ping
            or args.exit
            or args.demo_dashboard
            or args.set_sleep_image
            or args.clear_sleep_image
            or args.watch > 0
            or args.listen > 0
        ):
            return

    ser = open_serial_no_reset(args.port, args.baud)
    try:
        if args.exit:
            send_frame(ser, CMD_EXIT)
            evts = read_events(ser, 1.0, stop_on=(5,))
            print("Sent CMD_EXIT -> returned to ota_0 dashboard:", evts)
            return

        if args.clear_sleep_image:
            for attempt in range(2):
                send_frame(ser, CMD_CLEAR_SLEEP_IMG)
                evts = read_events(ser, 4.5, stop_on=(5,))
                if any(e[0] == 5 for e in evts):
                    print("Cleared custom Deep Sleep image:", evts)
                    return
                if attempt == 0:
                    pulse_rts_wake(ser)
                    time.sleep(2.3)
            raise SystemExit("Timed out clearing custom Deep Sleep image")

        if args.set_sleep_image:
            img = Image.open(args.set_sleep_image)
            raw_bw = image_to_panel_1bit(img, dither=args.dither, fit=args.fit)
            comp = zlib.compress(raw_bw, level=6)
            flags = 0x04 | (0x08 if args.sleep_preview else 0x00)
            evts = []
            for attempt in range(2):
                send_frame(ser, CMD_SET_SLEEP_IMG, comp, flags=flags)
                evts = read_events(ser, 6.5 if args.sleep_preview else 4.5, stop_on=(5,))
                if any(e[0] == 5 for e in evts):
                    break
                if attempt == 0:
                    pulse_rts_wake(ser)
                    time.sleep(2.3)
            print("Uploaded custom Deep Sleep image:", evts)
            if not (args.ping or args.demo_dashboard or args.image or args.watch > 0 or args.listen > 0):
                return

        pong = wait_ready_ping(ser)
        if not pong:
            raise SystemExit("PING timeout waiting for ota_0 USB secondary display mode")
        if args.ping:
            x, y, bat, seq = pong
            print(f"PONG ok: {x}x{y}, battery={bat}%, seq={seq}")

        if args.demo_dashboard or args.image:
            img = Image.open(args.image) if args.image else make_pi_dashboard_image(font_path)
            evts = push_image(ser, img, args.gray4)
            print("Frame events:", [(EVT_NAMES.get(e[0], e[0]), e[1], e[2], e[3], e[4]) for e in evts])

        if args.watch > 0:
            next_push = time.monotonic()
            last_hb = time.monotonic()
            while True:
                now_m = time.monotonic()
                if now_m >= next_push:
                    img = Image.open(args.image) if args.image else make_pi_dashboard_image(font_path)
                    push_image(ser, img, args.gray4)
                    next_push = now_m + max(2.0, args.watch)
                    last_hb = time.monotonic()
                elif now_m - last_hb >= 12.0:
                    send_frame(ser, CMD_PING)
                    last_hb = now_m
                for etype, code, x, y, bat, seq in read_events(ser, 0.25):
                    if etype != 6:
                        print(format_event_line(etype, code, x, y, bat, seq), flush=True)
        elif args.listen > 0:
            end = time.monotonic() + args.listen
            last_hb = time.monotonic()
            while time.monotonic() < end:
                now_m = time.monotonic()
                if now_m - last_hb >= 12.0:
                    send_frame(ser, CMD_PING)
                    last_hb = now_m
                for etype, code, x, y, bat, seq in read_events(ser, 0.5):
                    if etype != 6:
                        print(format_event_line(etype, code, x, y, bat, seq), flush=True)
    finally:
        ser.close()


if __name__ == "__main__":
    main()
