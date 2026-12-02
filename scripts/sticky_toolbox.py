#!/usr/bin/env python3
"""Unified Cross-Platform Desktop Toolbox for reTerminal Sticky v2.8.2.
Auto-detects OS locale (Traditional Chinese / English; override via --lang zh|en)
and auto-installs only the lightweight Python packages needed for each action.
"""
import argparse
import locale
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
IS_WIN = os.name == "nt"
VENV_PY = ROOT / ".venv" / ("Scripts/python.exe" if IS_WIN else "bin/python")


def detect_zh(lang_arg: str) -> bool:
    if lang_arg:
        return lang_arg.lower().startswith("zh")
    try:
        loc = locale.getlocale()[0] or os.environ.get("LANG", "")
    except Exception:
        loc = ""
    loc_l = loc.lower()
    return ("zh" in loc_l) or ("chinese" in loc_l) or ("taiwan" in loc_l)


def active_py() -> str:
    if VENV_PY.exists():
        marker = ROOT / ".venv" / ".sticky_venv_path"
        if (not marker.exists() or marker.read_text(encoding="utf-8", errors="ignore").strip() == str((ROOT / ".venv").resolve())):
            if subprocess.call([str(VENV_PY), "-c", "import sys"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0:
                return str(VENV_PY)
    return sys.executable


def ensure_packages(pkgs: list[tuple[str, str]], zh: bool) -> bool:
    """pkgs: list of (import_name, pip_name)."""
    py = active_py()
    missing = []
    for mod, pip_name in pkgs:
        if subprocess.call([py, "-c", f"import {mod}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) != 0:
            missing.append(pip_name)
    if not missing:
        return True
    msg = (f"[缺少] 此功能需要安裝：{', '.join(missing)}，是否立即自動安裝？ [Y/n]: "
           if zh else f"[MISS] Required package(s): {', '.join(missing)}. Install now? [Y/n]: ")
    ans = input(msg).strip().lower()
    if ans not in ("", "y", "yes"):
        return False
    return subprocess.call([py, "-m", "pip", "install", *missing]) == 0


def detect_com_port() -> str:
    py = active_py()
    code = (
        "import serial.tools.list_ports as lp; "
        "ps=list(lp.comports()); "
        "m=[x.device for x in ps if any(k in (x.description or '').upper() "
        "for k in ('CH343','CH340','USB','SERIAL','JTAG','SLAB','CP210'))]; "
        "print(m[0] if m else (ps[0].device if ps else ''))"
    )
    try:
        return subprocess.check_output([py, "-c", code], text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        return ""


def action_usb_display(zh: bool) -> None:
    if not ensure_packages([("serial", "pyserial"), ("PIL", "Pillow")], zh):
        return
    print("=" * 66)
    if zh:
        print("  reTerminal Sticky - USB 第二螢幕 (副屏即時串流)")
        print("=" * 66)
        print("  1. 請將 Sticky 接上 USB-C 並停留在 ota_0（無需手動切模式）。")
        print("  2. 請先關閉「自動抓股價同步」視窗，避免共用同一個 COM 埠。")
        print("  3. [重要] 按 Ctrl+C、關閉視窗或拔線後，裝置會自動退回時鐘看板。")
    else:
        print("  reTerminal Sticky - USB Secondary Display Mirror")
        print("=" * 66)
        print("  1. Connect Sticky via USB-C on ota_0 (auto-switches to USB display).")
        print("  2. Close USB Stock Sync first so COM port is not busy.")
        print("  3. Press Ctrl+C or close window to exit and restore dashboard.")
    print("=" * 66)

    src_ch = select_menu_arrow(
        "USB 副屏 — 擷取來源" if zh else "USB Display — Capture Source",
        [
            ("1", "主螢幕 (預設)" if zh else "Primary Monitor (default)"),
            ("2", "第 2 螢幕 / 虛擬擴增螢幕" if zh else "2nd / Virtual Extended Monitor"),
            ("3", "指定單一視窗" if zh else "Specific Application Window"),
        ],
        zh,
    )
    win_kw = ""
    mon_idx = "0"
    if src_ch == "2":
        mon_idx = "1"
        if zh:
            print("[提示] 若電腦尚未建立第 2 螢幕，可安裝免費開源 Virtual Display Driver 新增 800x480 虛擬螢幕，滑鼠即可直接拖曳過去。")
    elif src_ch == "3":
        if IS_WIN:
            list_code = (
                "import ctypes; u=ctypes.windll.user32; "
                "P=ctypes.WINFUNCTYPE(ctypes.c_bool,ctypes.c_void_p,ctypes.c_void_p); out=[]; "
                "def cb(h,_):\n"
                " if u.IsWindowVisible(h):\n"
                "  n=u.GetWindowTextLengthW(h)\n"
                "  if n>0:\n"
                "   b=ctypes.create_unicode_buffer(n+1); u.GetWindowTextW(h,b,n+1)\n"
                "   if b.value.strip(): out.append(b.value.strip())\n"
                " return True\n"
                "u.EnumWindows(P(cb),0); print('\n'.join(out[:15]))"
            )
            try:
                wins = [w for w in subprocess.check_output([active_py(), "-X", "utf8", "-c", list_code], text=True).splitlines() if w.strip()]
                if wins:
                    win_items = [(str(i), w[:60]) for i, w in enumerate(wins, 1)]
                    win_items.append(("K", "手動輸入標題關鍵字" if zh else "Type title keyword manually"))
                    pick = select_menu_arrow("選擇要擷取的視窗" if zh else "Select Window", win_items, zh)
                    win_kw = wins[int(pick) - 1] if (pick.isdigit() and 1 <= int(pick) <= len(wins)) else input("請輸入視窗標題關鍵字：" if zh else "Enter window title keyword: ").strip()
            except Exception:
                win_kw = input("請輸入視窗標題關鍵字：" if zh else "Enter window title keyword: ").strip()
        else:
            win_kw = input("請輸入視窗標題關鍵字：" if zh else "Enter window title keyword: ").strip()

    m = select_menu_arrow(
        "USB 副屏 — 畫質模式" if zh else "USB Display — Color Mode",
        [
            ("1", "黑白極速刷新 (推薦)" if zh else "Fast 1-bit B/W (recommended)"),
            ("2", "真 4 灰階畫質" if zh else "4-Grayscale"),
        ],
        zh,
    )
    o = select_menu_arrow(
        "USB 副屏 — 顯示方向" if zh else "USB Display — Orientation",
        [
            ("1", "橫式 800×480 (預設)" if zh else "Landscape 800x480 (default)"),
            ("2", "直式 480×800" if zh else "Portrait 480x800"),
        ],
        zh,
    )

    cmd = [
        active_py(), "-X", "utf8", str(ROOT / "pi_services" / "usb_display_host.py"),
        "--mirror-screen", "--monitor", mon_idx,
        "--orientation", "portrait" if o == "2" else "landscape",
        "--exit-on-stop",
    ]
    if win_kw:
        cmd += ["--window", win_kw]
    if m == "2":
        cmd.append("--gray4")
    subprocess.call(cmd, cwd=str(ROOT))


def action_sleep_image(zh: bool) -> None:
    if not ensure_packages([("serial", "pyserial"), ("PIL", "Pillow")], zh):
        return
    prompt = "請直接把圖片拖進此視窗（或輸入完整路徑，PNG/JPG）：" if zh else "Drag & drop image file here (PNG/JPG): "
    img_raw = input(prompt).strip().strip('"').strip("'")
    if not img_raw or not Path(img_raw).is_file():
        print("[ERROR] 找不到圖片檔案。" if zh else "[ERROR] Image file not found.")
        return
    port = detect_com_port()
    if not port:
        port = input("請輸入 COM 埠 (例如 COM5): " if zh else "Enter serial port (e.g. COM5): ").strip()
    if not port:
        return
    cmd = [
        active_py(), "-X", "utf8", str(ROOT / "scripts" / "set_sleep_image.py"),
        img_raw, "--usb", port, "--preview",
    ]
    subprocess.call(cmd, cwd=str(ROOT))


def action_prepare_sd(zh: bool) -> None:
    prompt = "請輸入 MicroSD 卡磁碟代號或掛載路徑 (例如 E:\\ 或 /Volumes/SD): " if zh else "Enter MicroSD mount path (e.g. E:\\ or /Volumes/SD): "
    sd_root = input(prompt).strip().strip('"').strip("'")
    if not sd_root or not Path(sd_root).exists():
        print("[ERROR] 找不到指定的 SD 卡路徑。" if zh else "[ERROR] SD card path not found.")
        return
    cmd = [
        active_py(), "-X", "utf8", str(ROOT / "scripts" / "prepare_sd_card.py"),
        "--sd-root", sd_root, "--skip-fonts", "--skip-ebooks",
    ]
    subprocess.call(cmd, cwd=str(ROOT))


def action_serial_monitor(zh: bool) -> None:
    if not ensure_packages([("serial", "pyserial")], zh):
        return
    port = detect_com_port()
    if not port:
        port = input("請輸入 COM 埠 (例如 COM5): " if zh else "Enter serial port (e.g. COM5): ").strip()
    if not port:
        return
    log_path = ROOT / "sticky_serial_log.txt"
    print(f"[INFO] 連線 {port} @ 921600，日誌同步存檔至 {log_path}（已自動過濾二進位雜訊，按 Ctrl+C 結束）..."
          if zh else f"[INFO] Monitoring {port} @ 921600, saving to {log_path} (Ctrl+C to stop)...")
    import re, serial
    clean_re = re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1f\x7f\ufffd]+")
    ser = serial.Serial(port, 921600, timeout=0.2, rtscts=False, dsrdtr=False)
    with open(log_path, "a", encoding="utf-8") as f:
        try:
            while True:
                raw = ser.readline()
                if not raw:
                    continue
                line = clean_re.sub("", raw.decode("utf-8", errors="replace"))
                if line.strip():
                    sys.stdout.write(line)
                    sys.stdout.flush()
                    f.write(line)
                    f.flush()
        except KeyboardInterrupt:
            pass
        finally:
            ser.close()

def action_usb_edit_settings(zh: bool) -> None:
    if not ensure_packages([("serial", "pyserial")], zh):
        return
    sys.path.insert(0, str(ROOT / "scripts"))
    import json, usb_stock_sync as uss

    port = detect_com_port()
    if not port:
        port = input("請輸入 COM 埠 (例如 COM5): " if zh else "Enter serial port (e.g. COM5): ").strip()
    if not port:
        return

    print(f"[INFO] 連線 {port} 讀取裝置設定與股票清單..." if zh else f"[INFO] Reading config & stocks from {port}...")
    ser = uss.open_serial_no_reset(port, 921600)
    try:
        cfg = uss.query_json_cmd(ser, uss.CMD_GET_CONFIG)
        stk = uss.query_json_cmd(ser, uss.CMD_GET_STOCKS)
        if not cfg and not stk:
            print("[提示] 尚未收到裝置回應（可能插線前已進入 Deep Sleep 休眠，或目前停留在 ota_1/ota_2）。"
                  if zh else "[HINT] No response from device (may be in Deep Sleep before USB plug-in, or not on ota_0).")
            ans = input("按 Enter 透過 USB 自動喚醒裝置重試（或手動按側鍵後按 r / 輸入 q 返回）: "
                        if zh else "Press Enter to auto-wake via USB reset (or 'r' after button wake / 'q' to quit): ").strip().lower()
            if ans == "q":
                return
            if ans != "r":
                print("[INFO] 正在透過 USB 喚醒裝置（約需 2~3 秒）..." if zh else "[INFO] Waking device via USB reset...")
                uss.wake_device_via_reset(ser)
            cfg = uss.query_json_cmd(ser, uss.CMD_GET_CONFIG)
            stk = uss.query_json_cmd(ser, uss.CMD_GET_STOCKS)
        pages = stk.get("pages", [])

        photo_cnt = cfg.get("photo_count", None)
        sd_ok = cfg.get("sd_present", None)
        summary_lines = [
            "  [目前裝置設定 (透過 USB 讀取)]" if zh else "  [Current Device Config via USB]",
            f"  時鐘主題 (clock_scene):   {cfg.get('clock_scene', 0)} (0=北歐木屋, 1=SD插畫, 2=相框腕錶)",
            f"  輪播規則 (carousel_mode): {cfg.get('carousel_mode', 0)} (0=僅開盤日, 1=全天候, 2=關閉)",
            f"  12小時制 / 溫度單位:      {'12H' if cfg.get('use_12h') else '24H'} / {'°F' if cfg.get('temp_unit_f') else '°C'}",
            f"  清刷週期 / 經緯度:        {cfg.get('clock_scrub_min', 10)} 分鐘 / {cfg.get('lat', 25.033)}, {cfg.get('lon', 121.5654)}",
            f"  系統轉場:                 {'開' if not cfg.get('fast_switch', False) else '關'}",
        ]
        if sd_ok is not None or photo_cnt is not None:
            sd_txt = ("已插入" if sd_ok else "未偵測") if sd_ok is not None else "未知"
            ph_txt = f"{photo_cnt} 張" if photo_cnt is not None else "未回報(需更新 ota_0)"
            summary_lines.append(f"  SD 卡 / 相框腕錶相片數:   {sd_txt} / {ph_txt}")
        summary_lines.append("  [目前股票清單]")
        for pg in pages:
            codes = [f"{it.get('c','')}({it.get('n','')})" for it in pg.get("items", []) if it.get("c")]
            summary_lines.append(f"    頁 {pg.get('p')}: {', '.join(codes) if codes else '(空)'}")

        sub = select_menu_arrow(
            "USB 編輯設定與股票\n" + "\n".join(summary_lines),
            [
                ("1", "修改股票代號清單 (即時抓價並寫入裝置)" if zh else "Edit Stock Tickers & Fetch Prices"),
                ("2", "修改系統設定 (時鐘主題 / 輪播 / 時制 / 溫標 / 清刷 / 經緯度)" if zh else "Edit System Settings"),
                ("0", "返回主選單" if zh else "Back to Main Menu"),
            ],
            zh,
        )
        envelope = {}
        if sub == "1":
            p_str = select_menu_arrow(
                "選擇要修改的股票頁面" if zh else "Select Stock Page",
                [("1", "第 1 頁"), ("2", "第 2 頁"), ("3", "第 3 頁")],
                zh,
            )
            p_no = int(p_str) if p_str in ("1", "2", "3") else 1
            orig_pg = next((pg for pg in pages if pg.get("p") == p_no), {})
            orig_title = (orig_pg.get("title") or "").strip()
            orig_note = (orig_pg.get("note") or "").strip()
            title = input(f"頁 {p_no} 標題 (目前: {orig_title or '未設定'}，留空不變): ").strip()
            print("請輸入 1~4 檔股票，格式為「代號,名稱」(例如 2330,台積電 或 NVDA,輝達)，直接按 Enter 跳過：")
            items, sparks = [], []
            for i in range(4):
                raw = input(f"  第 {i+1} 檔: ").strip()
                if raw:
                    parts = [x.strip() for x in raw.split(",", 1)]
                    c = parts[0].upper()
                    n = parts[1] if len(parts) > 1 else c
                    p_val, d_val, spk = uss.fetch_quote_full(c)
                    print(f"    -> 已抓到 {c} ({n}): {p_val} ({d_val})")
                    items.append({"c": c, "n": n, "z": p_val, "d": d_val})
                    sparks.append(spk)
            if items:
                from datetime import datetime as _dt
                envelope["pages"] = [{
                    "p": p_no,
                    "title": title or orig_title or f"自選股 {p_no}",
                    "note": orig_note or "USB 即時同步 · Yahoo Finance",
                    "ts": f"USB {_dt.now().strftime('%H:%M')}",
                    "items": items,
                    "sparks": sparks,
                }]
        elif sub == "2":
            prefs = {}
            v = select_menu_arrow(
                "設定 1/6 — 時鐘主題 (clock_scene)" if zh else "1/6 — Clock Theme",
                [
                    ("-", "維持不變" if zh else "Keep unchanged"),
                    ("0", "0 = 北歐木屋 (內建極速省電)" if zh else "0 = Nordic Cabin"),
                    ("1", "1 = SD 自訂插畫 (/sticky/clock_scene.bin)" if zh else "1 = SD Custom Scene"),
                    ("2", "2 = 相框腕錶 (需先上傳相片至 /sticky/clock_photos/)" if zh else "2 = Photo Watch (requires SD photos)"),
                ],
                zh,
            )
            if v in ("0", "1", "2"):
                prefs["clock_scene"] = int(v)
                if v == "2" and (photo_cnt == 0 or photo_cnt is None):
                    print("\n[提醒] 切換為「相框腕錶」必須先有 4 灰階相片存在於 SD 卡 /sticky/clock_photos/。")
                    print("       若尚未上傳任何相片，裝置將自動暫時顯示北歐木屋。")
                    print("       請長按 Sticky 側鍵開啟 AP Web Studio，於「相框腕錶」分頁上傳相片即可！\n")
            v = select_menu_arrow(
                "設定 2/6 — 輪播規則 (carousel_mode)" if zh else "2/6 — Carousel Mode",
                [
                    ("-", "維持不變" if zh else "Keep unchanged"),
                    ("0", "0 = 僅開盤日輪播 (週末/國定假日留時鐘)" if zh else "0 = Market hours only"),
                    ("1", "1 = 插電全天候輪播" if zh else "1 = 24h when plugged"),
                    ("2", "2 = 關閉輪播 (固定停在目前頁面)" if zh else "2 = OFF"),
                ],
                zh,
            )
            if v in ("0", "1", "2"): prefs["carousel_mode"] = int(v)
            v = select_menu_arrow(
                "設定 3/6 — 時間格式" if zh else "3/6 — Time Format",
                [("-", "維持不變"), ("0", "24 小時制"), ("1", "12 小時制 (AM/PM)")],
                zh,
            )
            if v in ("0", "1"): prefs["use_12h"] = (v == "1")
            v = select_menu_arrow(
                "設定 4/6 — 溫度單位" if zh else "4/6 — Temperature Unit",
                [("-", "維持不變"), ("0", "攝氏 (°C)"), ("1", "華氏 (°F)")],
                zh,
            )
            if v in ("0", "1"): prefs["temp_unit_f"] = (v == "1")
            v = select_menu_arrow(
                "設定 5/6 — 4灰階清刷週期" if zh else "5/6 — Full Scrub Cadence",
                [("-", "維持不變"), ("10", "每 10 分鐘"), ("30", "每 30 分鐘"), ("60", "每 60 分鐘")],
                zh,
            )
            if v in ("10", "30", "60"): prefs["clock_scrub_min"] = int(v)
            v = input("設定 6/6 — 經緯度 (例如 25.033,121.5654，直接按 Enter 維持不變): ").strip()
            if "," in v:
                la, lo = v.split(",", 1)
                prefs["lat"], prefs["lon"] = float(la.strip()), float(lo.strip())
            if prefs:
                envelope["prefs"] = prefs

        if envelope:
            payload = json.dumps(envelope, ensure_ascii=False).encode("utf-8")
            frame = uss.build_frame(uss.CMD_SYNC_JSON, payload)
            ack_ok = False
            for attempt in range(3):
                ser.reset_input_buffer()
                ser.write(frame)
                ser.flush()
                buf = b""
                deadline = time.time() + 4.5
                while time.time() < deadline:
                    ch = ser.read(ser.in_waiting or 1)
                    if ch:
                        buf += ch
                        while True:
                            idx = buf.find(b"EVNT")
                            if idx == -1 or len(buf) < idx + 16:
                                break
                            ev_type = buf[idx + 4]
                            ev_code = buf[idx + 5]
                            ev_cmd = int.from_bytes(buf[idx + 6 : idx + 8], "little")
                            if ev_type == 5 and ev_cmd in (0, uss.CMD_SYNC_JSON):
                                if ev_code == 0:
                                    ack_ok = True
                                    break
                                else:
                                    print(f"[DEBUG] 裝置回報 ACK 錯誤碼 code={ev_code}" if zh else f"[DEBUG] Device ACK error code={ev_code}")
                            buf = buf[idx + 4 :]
                        if ack_ok:
                            break
                if ack_ok:
                    break
                if attempt == 0:
                    print("[提示] 裝置正在重繪或寫入 SD 卡，重試傳送..." if zh else "[INFO] Device busy, retrying...")
                time.sleep(0.5)
            if ack_ok:
                print("[完成] 裝置已確認寫入 NVS 與 SD 卡並立即生效！" if zh else "[DONE] Device confirmed & saved!")
            else:
                print("[警告] 已送出資料但未收到裝置 ACK 確認（請按一下 Sticky 側鍵喚醒後再試，並確認畫面在 ota_0）。"
                      if zh else "[WARN] Sent, but no ACK received (press a side button to wake ota_0 and retry).")
    finally:
        ser.close()

def select_menu_arrow(title: str, items: list[tuple[str, str]], zh: bool) -> str:
    """Interactive Up/Down + Enter selector (also supports direct number keys 0-9)."""
    if not sys.stdin.isatty():
        print("\n" + "=" * 66)
        print(f"  {title}")
        print("=" * 66)
        for k, lbl in items:
            print(f"  [{k}] {lbl}")
        return input("請選擇功能: " if zh else "Select: ").strip()

    idx = 0
    if IS_WIN:
        import msvcrt
        os.system("")  # Enable ANSI escape sequences on Windows 10/11
    else:
        import tty, termios

    def read_key() -> str:
        if IS_WIN:
            ch = msvcrt.getwch()
            if ch in ("\x00", "\xe0"):
                ch2 = msvcrt.getwch()
                if ch2 == "H": return "UP"
                if ch2 == "P": return "DOWN"
                return ""
            if ch in ("\r", "\n"): return "ENTER"
            if ch == "\x03": raise KeyboardInterrupt
            return ch
        else:
            fd = sys.stdin.fileno()
            old = termios.tcgetattr(fd)
            try:
                tty.setraw(fd)
                ch = sys.stdin.read(1)
                if ch == "\x1b":
                    seq = sys.stdin.read(2)
                    if seq == "[A": return "UP"
                    if seq == "[B": return "DOWN"
                    return ""
                if ch in ("\r", "\n"): return "ENTER"
                if ch == "\x03": raise KeyboardInterrupt
                return ch
            finally:
                termios.tcsetattr(fd, termios.TCSADRAIN, old)

    while True:
        os.system("cls" if IS_WIN else "clear")
        print("=" * 68)
        print(f"  {title}")
        print("=" * 68)
        for i, (k, lbl) in enumerate(items):
            if i == idx:
                print(f"  \033[7m > [{k}] {lbl} \033[0m")
            else:
                print(f"    [{k}] {lbl}")
        print("=" * 68)
        print("  操作：↑/↓ 上下移動 · Enter 確認 · 或直接按對應快捷鍵"
              if zh else "  Controls: Up/Down arrows · Enter to confirm · or press hotkey")
        key = read_key()
        if key == "UP":
            idx = (idx - 1) % len(items)
        elif key == "DOWN":
            idx = (idx + 1) % len(items)
        elif key == "ENTER":
            return items[idx][0]
        elif key == "\x1b":
            return items[-1][0]
        else:
            kl = key.lower()
            for k, _ in items:
                if len(k) == 1 and kl == k.lower():
                    return k

def main() -> int:
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("--lang", default="")
    ap.add_argument("--action", default="")
    args, _ = ap.parse_known_args()
    zh = detect_zh(args.lang)

    if args.action == "display":
        action_usb_display(zh)
        return 0

    title = ("reTerminal Sticky v2.8.2 — 桌面整合工具箱 (Sticky Toolbox)"
             if zh else "reTerminal Sticky v2.8.2 — Desktop Toolbox")
    items = [
        ("1", "一鍵更新韌體 (ota_0 / ota_1 / ota_2，保留 Wi-Fi 與 HA 設定)" if zh else "Update Firmware (ota_0 / ota_1 / ota_2, preserves settings)"),
        ("2", "啟動 USB 第二螢幕 (電腦副屏 / 指定視窗即時串流)" if zh else "Start USB Secondary Display (Monitor / Window Mirror)"),
        ("3", "啟動電腦 USB 自動抓股價 / 天氣 / 對時 (免樹莓派、免 HA)" if zh else "Start Auto USB Stock / Weather / Time Sync (No Pi / HA)"),
        ("4", "透過 USB 直接更換 4 灰階休眠圖片 (免切手機熱點)" if zh else "Upload 4-Grayscale Custom Sleep Image via USB"),
        ("5", "一鍵初始化 MicroSD 卡資料夾 (/books, /fonts, /sticky, /notes)" if zh else "Initialize MicroSD Folders (/books, /fonts, /sticky, /notes)"),
        ("6", "檢視裝置除錯紀錄 (Serial Monitor 921600 + 存檔)" if zh else "Open Device Serial Monitor (921600 + log capture)"),
        ("7", "透過 USB 編輯裝置設定與股票清單 (免開熱點、免樹莓派)" if zh else "Edit Settings & Stock List via USB (No Pi / No Hotspot)"),
        ("0", "離開工具箱" if zh else "Exit"),
    ]

    while True:
        choice = select_menu_arrow(title, items, zh)
        print()
        if choice == "0":
            return 0
        elif choice == "1":
            subprocess.call([active_py(), "-X", "utf8", str(ROOT / "scripts" / "update_sticky.py")], cwd=str(ROOT))
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")
        elif choice == "2":
            action_usb_display(zh)
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")
        elif choice == "3":
            subprocess.call([active_py(), "-X", "utf8", str(ROOT / "scripts" / "usb_stock_sync.py"), "--interactive", "--interval", "60"], cwd=str(ROOT))
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")
        elif choice == "4":
            action_sleep_image(zh)
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")
        elif choice == "5":
            action_prepare_sd(zh)
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")
        elif choice == "6":
            action_serial_monitor(zh)
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")
        elif choice == "7":
            action_usb_edit_settings(zh)
            input("\n按 Enter 返回工具箱..." if zh else "\nPress Enter to return...")


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\n[EXIT]")
        sys.exit(0)
