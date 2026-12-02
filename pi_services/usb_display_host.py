#!/usr/bin/env python3
"""USB Serial secondary display host for Sticky ota_0 Dual-Mode (921600 baud STKY/EVNT)."""

from __future__ import annotations

import argparse
import ctypes
import datetime as dt
import os
import struct
import sys
import time
import zlib
from pathlib import Path

import serial
import serial.tools.list_ports
from PIL import Image, ImageDraw, ImageEnhance, ImageFont, ImageGrab, ImageOps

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


def detect_sticky_port(requested: str) -> str:
    """Resolve serial port; supports 'auto' to detect QinHeng CH343P (1A86:55D3)."""
    if requested and requested.lower() != "auto":
        return requested
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        if p.vid == 0x1A86 and p.pid == 0x55D3:
            return p.device
    for p in ports:
        desc = (p.description or "").upper()
        if "CH343" in desc or "USB-ENHANCED-SERIAL" in desc:
            return p.device
    if sys.platform.startswith("win"):
        avail = ", ".join(f"{p.device}({p.description})" for p in ports) or "none"
        raise SystemExit(f"Could not auto-detect Sticky CH343P COM port (available: {avail}). Pass --port COMx.")
    return "/dev/ttyACM0"


def _enable_windows_dpi_awareness() -> None:
    if not sys.platform.startswith("win"):
        return
    try:
        # DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = -4
        ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


def list_monitors() -> list[tuple[int, int, int, int]]:
    """Return list of monitor bounding rects (left, top, right, bottom) in virtual-screen pixels."""
    if sys.platform.startswith("win"):
        _enable_windows_dpi_awareness()
        rects: list[tuple[int, int, int, int]] = []
        primary_idx = 0

        class _RECT(ctypes.Structure):
            _fields_ = [
                ("left", ctypes.c_long),
                ("top", ctypes.c_long),
                ("right", ctypes.c_long),
                ("bottom", ctypes.c_long),
            ]

        class _MONITORINFO(ctypes.Structure):
            _fields_ = [
                ("cbSize", ctypes.c_ulong),
                ("rcMonitor", _RECT),
                ("rcWork", _RECT),
                ("dwFlags", ctypes.c_ulong),
            ]

        MonitorEnumProc = ctypes.WINFUNCTYPE(
            ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(_RECT), ctypes.c_double
        )

        def _cb(hmon, _hdc, _lprect, _lparam):
            nonlocal primary_idx
            mi = _MONITORINFO()
            mi.cbSize = ctypes.sizeof(_MONITORINFO)
            if ctypes.windll.user32.GetMonitorInfoW(hmon, ctypes.byref(mi)):
                r = mi.rcMonitor
                if mi.dwFlags & 1:
                    primary_idx = len(rects)
                rects.append((int(r.left), int(r.top), int(r.right), int(r.bottom)))
            return 1

        ctypes.windll.user32.EnumDisplayMonitors(0, 0, MonitorEnumProc(_cb), 0)
        if rects:
            if primary_idx > 0:
                rects.insert(0, rects.pop(primary_idx))
            return rects
    full = ImageGrab.grab()
    return [(0, 0, full.width, full.height)]


def parse_region_bbox(region_str: str | None, monitor_idx: int) -> tuple[int, int, int, int]:
    monitors = list_monitors()
    if monitor_idx < 0 or monitor_idx >= len(monitors):
        raise SystemExit(f"Monitor index {monitor_idx} out of range (found {len(monitors)} monitor(s)).")
    mx0, my0, mx1, my1 = monitors[monitor_idx]
    if not region_str:
        return (mx0, my0, mx1, my1)
    parts = [int(x.strip()) for x in region_str.split(",")]
    if len(parts) != 4 or parts[2] <= 0 or parts[3] <= 0:
        raise SystemExit("--region must be X,Y,W,H with positive W and H (relative to selected monitor).")
    rx, ry, rw, rh = parts
    return (mx0 + rx, my0 + ry, mx0 + rx + rw, my0 + ry + rh)


def grab_screen_bbox(bbox: tuple[int, int, int, int]) -> Image.Image:
    _enable_windows_dpi_awareness()
    if sys.platform.startswith("win"):
        return ImageGrab.grab(bbox=bbox, all_screens=True)
    return ImageGrab.grab(bbox=bbox)


def send_windows_click(x: int, y: int) -> None:
    if not sys.platform.startswith("win"):
        return
    u32 = ctypes.windll.user32
    u32.SetCursorPos(int(x), int(y))
    u32.mouse_event(0x0002, 0, 0, 0, 0)  # LEFTDOWN
    time.sleep(0.02)
    u32.mouse_event(0x0004, 0, 0, 0, 0)  # LEFTUP


def open_serial_no_reset(port: str, baud: int = 921600) -> serial.Serial:
    # Keep DTR/RTS untouched like Web Serial so CH343P does not pulse EN and reset ESP32-S3
    ser = serial.Serial(port, baud, timeout=0.2, write_timeout=2.0, rtscts=False, dsrdtr=False)
    time.sleep(0.25)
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


def prepare_panel_gray(
    img: Image.Image,
    orientation: str = "portrait",
    fit: str = "crop",
    rotate_deg: int = 0,
    invert: bool = False,
    contrast: float = 1.0,
) -> Image.Image:
    """Resize/fit an image into physical 800x480 grayscale panel orientation."""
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

    target_size = (PANEL_W, PANEL_H) if orientation == "landscape" else (PORT_W, PORT_H)
    if gray.size != target_size:
        if fit == "contain":
            gray = ImageOps.pad(gray, target_size, method=Image.Resampling.LANCZOS, color=255)
        elif fit == "stretch":
            gray = gray.resize(target_size, Image.Resampling.LANCZOS)
        else:
            gray = ImageOps.fit(gray, target_size, method=Image.Resampling.LANCZOS)

    if invert:
        gray = ImageOps.invert(gray)
    if abs(contrast - 1.0) > 1e-3:
        gray = ImageEnhance.Contrast(gray).enhance(contrast)

    if orientation == "landscape":
        return gray
    return gray.transpose(Image.ROTATE_90)


def image_to_panel_1bit(
    img: Image.Image,
    dither: str = "threshold",
    fit: str = "crop",
    rotate_deg: int = 0,
    invert: bool = False,
    orientation: str = "portrait",
    contrast: float = 1.0,
) -> bytes:
    """Convert Portrait 480x800 or Landscape 800x480 image into physical 800x480 1-bit MSB bytes."""
    if img.size == (PANEL_W, PANEL_H) and rotate_deg == 0 and not invert and abs(contrast - 1.0) <= 1e-3:
        work = img.convert("L")
    else:
        work = prepare_panel_gray(
            img,
            orientation=orientation,
            fit=fit,
            rotate_deg=rotate_deg,
            invert=invert,
            contrast=contrast,
        )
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


def image_to_panel_4gray(
    img: Image.Image,
    fit: str = "crop",
    rotate_deg: int = 0,
    invert: bool = False,
    orientation: str = "portrait",
    contrast: float = 1.0,
) -> tuple[bytes, bytes]:
    """Convert image to (lsb, msb) 4-gray planes matching Ssd1677 00=black..11=white."""
    if img.size == (PANEL_W, PANEL_H) and rotate_deg == 0 and not invert and abs(contrast - 1.0) <= 1e-3:
        gray = img.convert("L")
    else:
        gray = prepare_panel_gray(
            img,
            orientation=orientation,
            fit=fit,
            rotate_deg=rotate_deg,
            invert=invert,
            contrast=contrast,
        )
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


def encode_panel_frame(
    img: Image.Image,
    gray4: bool,
    dither: str = "floyd",
    fit: str = "crop",
    rotate_deg: int = 0,
    invert: bool = False,
    orientation: str = "portrait",
    contrast: float = 1.0,
) -> tuple[int, bytes, int]:
    """Encode PIL image into (cmd, raw_bytes_for_hash, compressed_payload)."""
    if gray4:
        lsb, msb = image_to_panel_4gray(
            img,
            fit=fit,
            rotate_deg=rotate_deg,
            invert=invert,
            orientation=orientation,
            contrast=contrast,
        )
        raw = lsb + msb
        return CMD_GRAY4_ZLIB, zlib.compress(raw, level=6), zlib.crc32(raw) & 0xFFFFFFFF
    bw = image_to_panel_1bit(
        img,
        dither=dither,
        fit=fit,
        rotate_deg=rotate_deg,
        invert=invert,
        orientation=orientation,
        contrast=contrast,
    )
    return CMD_BW_ZLIB, zlib.compress(bw, level=6), zlib.crc32(bw) & 0xFFFFFFFF


def push_image(
    ser: serial.Serial,
    img: Image.Image,
    gray4: bool,
    dither: str = "floyd",
    fit: str = "crop",
    rotate_deg: int = 0,
    invert: bool = False,
    orientation: str = "portrait",
    contrast: float = 1.0,
    refresh_flags: int | None = None,
) -> list[tuple[int, int, int, int, int, int]]:
    cmd, comp, _ = encode_panel_frame(
        img,
        gray4=gray4,
        dither=dither,
        fit=fit,
        rotate_deg=rotate_deg,
        invert=invert,
        orientation=orientation,
        contrast=contrast,
    )
    flags = (1 if gray4 else 0) if refresh_flags is None else refresh_flags
    send_frame(ser, cmd, comp, flags=flags)
    return read_events(ser, 4.0, stop_on=(5,))


def run_mirror_screen(ser: serial.Serial, args: argparse.Namespace) -> None:
    bbox = parse_region_bbox(args.region, args.monitor)
    bw = bbox[2] - bbox[0]
    bh = bbox[3] - bbox[1]
    orient = args.orientation
    if orient == "auto":
        orient = "landscape" if bw >= bh else "portrait"
    rot_deg = args.rotate
    interval = max(0.35, float(args.interval))
    full_every = max(0, int(args.full_every))
    print(
        f"[MIRROR] monitor={args.monitor} bbox={bbox} ({bw}x{bh}) -> "
        f"{orient} {'4-gray' if args.gray4 else '1-bit/' + args.dither} "
        f"fit={args.fit} interval={interval:.2f}s full_every={full_every} "
        f"invert={args.invert} touch_mouse={args.touch_mouse}",
        flush=True,
    )

    last_hash: int | None = None
    frames_sent = 0
    t_start = time.monotonic()
    last_hb = t_start
    next_capture = t_start

    try:
        while True:
            now_m = time.monotonic()
            if args.duration > 0 and (now_m - t_start) >= args.duration:
                break

            if now_m >= next_capture:
                try:
                    snap = grab_screen_bbox(bbox)
                except OSError as exc:
                    print(
                        f"[MIRROR] Screen capture unavailable ({exc}); desktop locked or blocked by AV/session. Retrying...",
                        flush=True,
                    )
                    next_capture = time.monotonic() + max(2.0, interval)
                    snap = None
                if snap is not None:
                    cmd, comp, fhash = encode_panel_frame(
                        snap,
                        gray4=args.gray4,
                        dither=args.dither,
                        fit=args.fit,
                        rotate_deg=rot_deg,
                        invert=args.invert,
                        orientation=orient,
                        contrast=args.contrast,
                    )
                    if fhash != last_hash:
                        if args.gray4:
                            flags = 1
                        elif frames_sent == 0 or (full_every > 0 and frames_sent % full_every == 0):
                            flags = 1  # HALF_REFRESH to clear e-paper ghosting cleanly
                        else:
                            flags = 0  # FAST_REFRESH (~350ms, no black flash)
                        t_tx = time.monotonic()
                        send_frame(ser, cmd, comp, flags=flags)
                        evts = read_events(ser, 4.0, stop_on=(5,))
                        dt_ms = int((time.monotonic() - t_tx) * 1000)
                        frames_sent += 1
                        last_hash = fhash
                        last_hb = time.monotonic()
                        ack_ok = any(e[0] == 5 for e in evts)
                        print(
                            f"[MIRROR] frame #{frames_sent} {len(comp)}B flags={flags} ack={ack_ok} ({dt_ms}ms)",
                            flush=True,
                        )
                        for e in evts:
                            if e[0] not in (5, 6):
                                print(format_event_line(*e), flush=True)
                    next_capture = time.monotonic() + interval

            if time.monotonic() - last_hb >= 10.0:
                send_frame(ser, CMD_PING)
                last_hb = time.monotonic()

            for etype, code, x, y, bat, seq in read_events(ser, 0.15):
                if etype in (5, 6):
                    continue
                print(format_event_line(etype, code, x, y, bat, seq), flush=True)
                if etype == 7 and args.orientation == "auto":
                    deg = (code % 4) * 90
                    new_orient = "landscape" if deg in (90, 270) else "portrait"
                    new_rot = 180 if deg in (180, 270) else 0
                    if new_orient != orient or new_rot != rot_deg:
                        orient, rot_deg = new_orient, new_rot
                        last_hash = None
                        print(f"[MIRROR] IMU rotated -> {orient} rot={rot_deg}°", flush=True)
                elif etype == 1 and args.touch_mouse:
                    if orient == "landscape":
                        u = max(0.0, min(1.0, x / float(PANEL_W - 1)))
                        v = max(0.0, min(1.0, y / float(PANEL_H - 1)))
                    else:
                        px, py = panel_to_portrait_xy(x, y)
                        u = max(0.0, min(1.0, px / float(PORT_W - 1)))
                        v = max(0.0, min(1.0, py / float(PORT_H - 1)))
                    if rot_deg % 360 == 180:
                        u, v = 1.0 - u, 1.0 - v
                    sx = int(round(bbox[0] + u * (bw - 1)))
                    sy = int(round(bbox[1] + v * (bh - 1)))
                    send_windows_click(sx, sy)
                    print(f"[MIRROR] Touch -> Click ({sx}, {sy})", flush=True)
    except KeyboardInterrupt:
        print("\n[MIRROR] Stopped by user.", flush=True)
    finally:
        if args.exit_on_stop:
            send_frame(ser, CMD_EXIT)
            read_events(ser, 1.0, stop_on=(5,))
            print("[MIRROR] Sent CMD_EXIT -> returned to ota_0 dashboard.", flush=True)


def main() -> None:
    ap = argparse.ArgumentParser(description="Drive Sticky ota_0 Dual-Mode USB Serial Display.")
    ap.add_argument("--port", default="auto", help="Serial port (default: auto-detect CH343P / /dev/ttyACM0)")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--ping", action="store_true")
    ap.add_argument("--exit", action="store_true", help="Send CMD_EXIT so ota_0 returns to BLE stock dashboard")
    ap.add_argument("--demo-dashboard", action="store_true")
    ap.add_argument("--image", default=None)
    ap.add_argument("--mirror-screen", action="store_true", help="Live mirror desktop monitor/region to Sticky e-paper")
    ap.add_argument("--list-monitors", action="store_true", help="List available desktop monitors and exit")
    ap.add_argument("--monitor", type=int, default=0, help="Monitor index for --mirror-screen (0=primary)")
    ap.add_argument("--region", default=None, help="Crop region X,Y,W,H relative to selected monitor")
    ap.add_argument("--window", default=None, help="Windows only: capture specific window matching title substring")
    ap.add_argument(
        "--orientation",
        choices=["landscape", "portrait", "auto"],
        default="landscape",
        help="Target orientation for --mirror-screen / --image (default: landscape)",
    )
    ap.add_argument("--rotate", type=int, default=0, choices=[0, 90, 180, 270], help="Extra clockwise rotation")
    ap.add_argument("--invert", action="store_true", help="Invert colors (great for dark-mode terminals/IDEs)")
    ap.add_argument("--contrast", type=float, default=1.15, help="Contrast boost for e-paper text legibility")
    ap.add_argument("--interval", type=float, default=1.0, help="Capture interval in seconds for --mirror-screen")
    ap.add_argument("--full-every", type=int, default=20, help="De-ghost HALF_REFRESH every N frames (0=never)")
    ap.add_argument("--duration", type=float, default=0.0, help="Stop --mirror-screen after N seconds (0=forever)")
    ap.add_argument("--touch-mouse", action="store_true", help="Map Sticky touch taps to Windows mouse clicks")
    ap.add_argument("--exit-on-stop", action="store_true", help="Return Sticky to ota_0 dashboard when mirror stops")
    ap.add_argument("--export-standby", default=None, help="Export 1-bit 48000B /sticky/usb_standby.bin file")
    ap.add_argument("--set-sleep-image", default=None, help="Upload image as persistent custom Deep Sleep screen")
    ap.add_argument("--clear-sleep-image", action="store_true", help="Clear custom Deep Sleep screen and restore default")
    ap.add_argument("--sleep-preview", action="store_true", help="Immediately preview uploaded custom Deep Sleep screen")
    ap.add_argument("--dither", choices=["floyd", "threshold"], default="floyd")
    ap.add_argument("--fit", choices=["crop", "contain", "stretch"], default="contain")
    ap.add_argument("--gray4", action="store_true")
    ap.add_argument("--watch", type=float, default=0.0, help="Continuously refresh dashboard every N seconds")
    ap.add_argument("--listen", type=float, default=0.0, help="Listen N seconds for touch/btn/IMU orientation events")
    args = ap.parse_args()

    if args.list_monitors:
        for i, r in enumerate(list_monitors()):
            print(f"Monitor {i}: left={r[0]} top={r[1]} width={r[2] - r[0]} height={r[3] - r[1]} bbox={r}")
        return

    font_path = resolve_font_path()
    if args.export_standby:
        img = Image.open(args.image) if args.image else make_pi_dashboard_image(font_path)
        Path(args.export_standby).write_bytes(image_to_panel_1bit(img))
        print(f"Exported 48000-byte standby binary to {args.export_standby}")
        if not (
            args.ping
            or args.exit
            or args.demo_dashboard
            or args.mirror_screen
            or args.set_sleep_image
            or args.clear_sleep_image
            or args.watch > 0
            or args.listen > 0
        ):
            return

    port = detect_sticky_port(args.port)
    ser = open_serial_no_reset(port, args.baud)
    try:
        if args.exit:
            send_frame(ser, CMD_EXIT)
            evts = read_events(ser, 1.0, stop_on=(5,))
            print(f"Sent CMD_EXIT on {port} -> returned to ota_0 dashboard:", evts)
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
            if not (args.ping or args.demo_dashboard or args.image or args.mirror_screen or args.watch > 0 or args.listen > 0):
                return

        pong = wait_ready_ping(ser)
        if not pong:
            raise SystemExit(f"PING timeout waiting for ota_0 USB secondary display mode on {port}")
        if args.ping or args.mirror_screen:
            x, y, bat, seq = pong
            print(f"PONG ok ({port}): {x}x{y}, battery={bat}%, seq={seq}", flush=True)

        if args.mirror_screen:
            run_mirror_screen(ser, args)
            return

        if args.demo_dashboard or args.image:
            img = Image.open(args.image) if args.image else make_pi_dashboard_image(font_path)
            img_orient = "portrait" if args.demo_dashboard else args.orientation
            evts = push_image(
                ser,
                img,
                args.gray4,
                dither=args.dither,
                fit=args.fit,
                rotate_deg=args.rotate,
                invert=args.invert,
                orientation=img_orient,
                contrast=1.0 if args.demo_dashboard else args.contrast,
            )
            print("Frame events:", [(EVT_NAMES.get(e[0], e[0]), e[1], e[2], e[3], e[4]) for e in evts])

        if args.watch > 0:
            next_push = time.monotonic()
            last_hb = time.monotonic()
            while True:
                now_m = time.monotonic()
                if now_m >= next_push:
                    img = Image.open(args.image) if args.image else make_pi_dashboard_image(font_path)
                    img_orient = "portrait" if not args.image else args.orientation
                    push_image(
                        ser,
                        img,
                        args.gray4,
                        dither=args.dither,
                        fit=args.fit,
                        rotate_deg=args.rotate,
                        invert=args.invert,
                        orientation=img_orient,
                        contrast=1.0 if not args.image else args.contrast,
                    )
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
