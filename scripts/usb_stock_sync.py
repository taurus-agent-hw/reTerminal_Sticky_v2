#!/usr/bin/env python3
"""Automatic USB Serial Stock, Weather & Time Sync Daemon for reTerminal Sticky (ota_0).
Works standalone without Raspberry Pi or Home Assistant!
- Opens Serial with DTR=False, RTS=False so CH343P does NOT reset ESP32-S3.
- Queries configured 3x4 stock list via CMD_GET_STOCKS (0x0B) with auto-retry.
- Queries lat/lon via CMD_GET_CONFIG (0x0C) and fetches free Open-Meteo weather.
- Fetches live TWSE/US stock quotes from Yahoo Finance and pushes back every 60s via CMD_SYNC_JSON (0x0A).
"""
import argparse
import json
import locale
import os
import struct
import sys
import time
import urllib.request
import zlib
from datetime import datetime

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    import subprocess
    print("[缺少] 尚未安裝 pyserial 序列埠通訊套件。")
    ans = input("是否立即自動安裝 pyserial？ [Y/n]: ").strip().lower()
    if ans in ("", "y", "yes"):
        subprocess.check_call([sys.executable, "-m", "pip", "install", "pyserial"])
        import serial
        import serial.tools.list_ports
    else:
        print("[取消] 缺少 pyserial 無法連線 USB。")
        sys.exit(1)

MAGIC = b"STKY"
CMD_SYNC_JSON = 0x0A
CMD_GET_STOCKS = 0x0B
CMD_GET_CONFIG = 0x0C


def detect_port() -> str:
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        desc = (p.description or "").upper()
        if any(k in desc for k in ("CH343", "CH340", "USB", "SERIAL", "JTAG", "CP210")):
            return p.device
    if ports:
        return ports[0].device
    raise RuntimeError("No USB serial port found. Connect reTerminal Sticky via USB-C.")


def open_serial_no_reset(port: str, baud: int = 921600) -> serial.Serial:
    # Keep DTR/RTS symmetric (both True or untouched, matching Web Serial) so ESP32 auto-reset is NOT triggered
    ser = serial.Serial(port, baud, timeout=0.2, rtscts=False, dsrdtr=False)
    time.sleep(0.25)
    return ser


def wake_device_via_reset(ser: serial.Serial) -> None:
    """Pulse CH343P RTS/DTR reset only when device is unreachable (e.g. entered Deep Sleep before USB plug-in)."""
    try:
        ser.dtr = False
        ser.rts = True
        time.sleep(0.12)
        ser.rts = False
        time.sleep(2.2)
        ser.reset_input_buffer()
    except Exception:
        pass


def build_frame(cmd: int, payload: bytes = b"") -> bytes:
    # Must match firmware FrameHdr (22 bytes): magic[4] + cmd(B) + flags(B) + x(H) + y(H) + w(H) + h(H) + len(I) + crc32(I)
    crc = zlib.crc32(payload) & 0xFFFFFFFF if payload else 0
    return struct.pack("<4sBBHHHHII", MAGIC, cmd, 0, 0, 0, 0, 0, len(payload), crc) + payload


def query_json_cmd(ser: serial.Serial, cmd: int, retries: int = 5) -> dict:
    for attempt in range(retries):
        ser.reset_input_buffer()
        ser.write(build_frame(cmd))
        ser.flush()
        buf = b""
        deadline = time.time() + 2.5
        while time.time() < deadline:
            chunk = ser.read(ser.in_waiting or 1)
            if chunk:
                buf += chunk
                idx = buf.find(b"JSN1")
                if idx != -1 and len(buf) >= idx + 8:
                    jlen = struct.unpack("<I", buf[idx + 4 : idx + 8])[0]
                    if len(buf) >= idx + 8 + jlen:
                        raw = buf[idx + 8 : idx + 8 + jlen].decode("utf-8", errors="replace")
                        return json.loads(raw)
        if attempt + 1 < retries:
            time.sleep(1.0)
    return {}


def resolve_yahoo_candidates(code: str) -> list[str]:
    import re
    sym = code.strip().upper()
    if not sym:
        return []
    alias = {
        "TWII": ["^TWII"],
        "TAIEX": ["^TWII"],
        "USD/TWD": ["TWD=X"],
        "USDTWD": ["TWD=X"],
        "SPX": ["^GSPC"],
        "NDX": ["^NDX"],
        "SOX": ["^SOX"],
        "DJI": ["^DJI"],
    }
    if sym in alias:
        return alias[sym]
    if re.match(r"^\d{4,6}[A-Z]?$", sym):
        return [f"{sym}.TW", f"{sym}.TWO"]
    return [sym]


def fetch_quote_full(code: str) -> tuple[str, str, list[int]]:
    """Fetch live quote, true 1-day percentage change (aligned with sticky_ble_publisher.py), and sparkline."""
    candidates = resolve_yahoo_candidates(code)
    for s in candidates:
        url = f"https://query1.finance.yahoo.com/v8/finance/chart/{s}?interval=1d&range=5d"
        req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
        try:
            with urllib.request.urlopen(req, timeout=8) as resp:
                obj = json.loads(resp.read().decode("utf-8"))
                res = obj["chart"]["result"][0]
                meta = res.get("meta", {})
                closes_raw = (res.get("indicators", {}).get("quote") or [{}])[0].get("close") or []
                closes = [float(c) for c in closes_raw if c is not None]
                price = meta.get("regularMarketPrice")
                if price is None and closes:
                    price = closes[-1]
                prev = meta.get("previousClose") or meta.get("regularMarketPreviousClose")
                if not prev and len(closes) >= 2:
                    prev = closes[-2]
                elif not prev:
                    prev = meta.get("chartPreviousClose")
                if price is not None:
                    price = float(price)
                    p_str = f"{price:.2f}".rstrip("0").rstrip(".")
                    if prev and float(prev) > 0:
                        diff = price - float(prev)
                        pct = (diff / float(prev)) * 100.0
                        if abs(pct) < 0.005:
                            d_str = "0.00 (0.00%)"
                        else:
                            sign = "+" if diff > 0 else ""
                            dec = 0 if price >= 1000.0 else (1 if price >= 100.0 else 2)
                            d_str = f"{sign}{diff:.{dec}f} ({sign}{pct:.2f}%)"
                    else:
                        d_str = "--"
                    sparks: list[int] = []
                    if len(closes) >= 2:
                        lo, hi = min(closes), max(closes)
                        span = (hi - lo) if hi > lo else 1.0
                        sparks = [int(round(((v - lo) / span) * 100.0)) for v in closes[-12:]]
                    return p_str, d_str, sparks
        except Exception:
            continue
    return "--", "--", []


def fetch_quote(code: str) -> tuple[str, str]:
    p_str, d_str, _ = fetch_quote_full(code)
    return p_str, d_str


def fetch_open_meteo(lat: float, lon: float) -> dict | None:
    url = (
        f"https://api.open-meteo.com/v1/forecast?latitude={lat:.4f}&longitude={lon:.4f}"
        "&current=temperature_2m,weather_code"
        "&hourly=temperature_2m,precipitation_probability,weather_code"
        "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
        "&timezone=auto&forecast_days=2"
    )
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    try:
        with urllib.request.urlopen(req, timeout=8) as resp:
            d = json.loads(resp.read().decode("utf-8"))
        cur = d.get("current", {})
        daily = d.get("daily", {})
        hourly = d.get("hourly", {})
        now_hr = datetime.now().hour
        slots = []
        times = hourly.get("time", [])
        temps = hourly.get("temperature_2m", [])
        pops = hourly.get("precipitation_probability", [])
        codes = hourly.get("weather_code", [])
        for step in (3, 6, 9):
            idx = now_hr + step
            if idx < len(times):
                slots.append({
                    "h": int(times[idx][11:13]),
                    "t": int(round(temps[idx])),
                    "pop": int(pops[idx] or 0),
                    "code": int(codes[idx] or 0),
                })
        return {
            "weather_ts": int(time.time()),
            "weather_code": int((daily.get("weather_code") or [0])[0]),
            "weather_tmin": float((daily.get("temperature_2m_min") or [18])[0]),
            "weather_tmax": float((daily.get("temperature_2m_max") or [26])[0]),
            "weather_pop": int((daily.get("precipitation_probability_max") or [0])[0] or 0),
            "weather_cur_code": int(cur.get("weather_code", 0)),
            "weather_cur_temp": float(cur.get("temperature_2m", 22)),
            "weather_slots": slots,
        }
    except Exception:
        return None


def sync_once(ser: serial.Serial, last_weather_ts: list[float]) -> None:
    stk_resp = query_json_cmd(ser, CMD_GET_STOCKS)
    pages = stk_resp.get("pages", [])
    cfg_resp = query_json_cmd(ser, CMD_GET_CONFIG, retries=1)
    lat = float(cfg_resp.get("lat", 25.0330))
    lon = float(cfg_resp.get("lon", 121.5654))

    now_ep = int(time.time())
    tz_off = int(datetime.now().astimezone().utcoffset().total_seconds())
    out_pages = []
    total_tickers = 0
    ts_hm = datetime.now().strftime("%H:%M")
    for pg in pages:
        items_out = []
        sparks_out = []
        codes_found = []
        for it in pg.get("items", []):
            code = (it.get("c") or it.get("code") or "").strip()
            name = (it.get("n") or it.get("name") or "").strip()
            if code and code != "--":
                price, diff, spk = fetch_quote_full(code)
                items_out.append({"c": code, "n": name, "z": price, "d": diff})
                sparks_out.append(spk)
                codes_found.append(f"{code}={price} ({diff})")
                total_tickers += 1
        if items_out:
            out_pages.append({
                "p": pg.get("p", 1),
                "title": pg.get("title", ""),
                "note": (pg.get("note") or "").strip() or "USB 即時同步 · Yahoo Finance",
                "ts": f"USB {ts_hm}",
                "items": items_out,
                "sparks": sparks_out,
            })
            print(f"  [頁 {pg.get('p', 1)}] {', '.join(codes_found)}")

    if not stk_resp:
        print("  [警告] 未收到裝置回傳 JSN1 資料（請確認畫面停留在 ota_0、或無其他程式佔用 COM 埠）。")
    elif total_tickers == 0:
        print(f"  [提示] 已連線裝置，但讀回的股票清單為空（pages={len(pages)}）。")
        print("        可於 Sticky_Toolbox 選 [7] 透過 USB 直接設定股票清單！")

    envelope: dict = {"time": {"epoch": now_ep, "utc_offset_sec": tz_off}}
    if out_pages:
        envelope["pages"] = out_pages
    if time.time() - last_weather_ts[0] >= 1800:
        w = fetch_open_meteo(lat, lon)
        if w:
            envelope["env"] = w
            last_weather_ts[0] = time.time()
            print(f"  [天氣] 已同步 Open-Meteo 預報 ({lat:.2f}, {lon:.2f}): {w['weather_tmin']:.0f}°~{w['weather_tmax']:.0f}°")

    payload = json.dumps(envelope, ensure_ascii=False).encode("utf-8")
    ser.write(build_frame(CMD_SYNC_JSON, payload))
    ser.flush()
    print(f"[{datetime.now().strftime('%H:%M:%S')}] 已同步 {len(out_pages)} 頁共 {total_tickers} 檔股票 ({len(payload)} B)")


def main() -> None:
    ap = argparse.ArgumentParser(description="Auto USB Stock, Weather & Time Sync for reTerminal Sticky")
    ap.add_argument("--port", default="", help="Serial port (auto-detected if omitted)")
    ap.add_argument("--interval", type=int, default=60, help="Refresh interval in seconds (0 = run once)")
    ap.add_argument("--interactive", action="store_true", help="Show guidance banner")
    args = ap.parse_args()

    loc_s = ((locale.getlocale()[0] or "") + " " + os.environ.get("LANG", "")).lower()
    is_zh = ("zh" in loc_s) or ("chinese" in loc_s) or ("taiwan" in loc_s)
    if args.interactive:
        print("=" * 66)
        if is_zh:
            print("  reTerminal Sticky - 電腦 USB 自動抓股價 / 天氣 / 對時同步工具")
            print("=" * 66)
            print("  1. 請透過 USB-C 線將 Sticky 接上電腦，並停留在 ota_0 看板模式。")
            print("  2. 免樹莓派！自動讀取裝置股票代號，每 60 秒更新台/美股與天氣。")
            print("  3. [重要] 請保持此視窗開啟（可縮小到工作列）：")
            print("     關閉此視窗、電腦休眠或拔除 USB 線，就會停止自動更新！")
            print("  4. 按 Ctrl + C 可隨時安全結束同步。")
        else:
            print("  reTerminal Sticky - Standalone Auto USB Stock/Weather/Time Sync")
            print("=" * 66)
            print("  1. Connect Sticky via USB-C and keep it on ota_0 Dashboard.")
            print("  2. Reads your configured tickers & syncs live quotes/weather every 60s.")
            print("  3. Keep this window open (minimizing is OK). Press Ctrl+C to stop.")
        print("=" * 66)
        print()

    last_weather_ts = [0.0]
    while True:
        try:
            port = args.port or detect_port()
            print(f"[INFO] 連線至 {port} @ 921600 (已停用 DTR/RTS 防誤重啟)...")
            ser = open_serial_no_reset(port, 921600)
            try:
                while True:
                    sync_once(ser, last_weather_ts)
                    if args.interval <= 0:
                        return
                    time.sleep(args.interval)
            finally:
                ser.close()
        except KeyboardInterrupt:
            print("\n[INFO] 使用者已手動停止同步。")
            return
        except (serial.SerialException, OSError, RuntimeError) as exc:
            print(f"[WARN] USB 斷線或忙碌 ({exc})，5 秒後自動重連...")
            if args.interval <= 0:
                return
            time.sleep(5)


if __name__ == "__main__":
    main()
