#!/usr/bin/env python3
"""Cross-platform one-click updater for reTerminal Sticky v2.9.0.
- Auto-detects OS language (Traditional Chinese vs English; override with --lang zh|en).
- Enforces Python 3.10..3.14 (preferred 3.12) and rebuilds incompatible .venv automatically.
- Warns about spaces / long paths on Windows that can trip ESP-IDF/PlatformIO.
- Auto-installs missing platformio / esphome / esptool / pyserial into isolated .venv.
- Auto-clones upstream repos/crosspoint-reader & applies freeink-sdk.patch if needed.
- Flashes App partitions only (preserves Wi-Fi, HA devices, NVS, and SD settings).
"""
import argparse
import locale
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
IS_WIN = os.name == "nt"
VENV_DIR = ROOT / ".venv"
VENV_BIN = VENV_DIR / ("Scripts" if IS_WIN else "bin")
SUPPORTED_PY = ((3, 10), (3, 14))  # inclusive: 3.10 .. 3.14


def detect_zh(lang_arg: str) -> bool:
    if lang_arg:
        return lang_arg.lower().startswith("zh")
    try:
        loc = locale.getlocale()[0] or os.environ.get("LANG", "")
    except Exception:
        loc = ""
    loc_l = loc.lower()
    return ("zh" in loc_l) or ("chinese" in loc_l) or ("taiwan" in loc_l)


def py_version_of(exe: str) -> tuple[int, int] | None:
    try:
        out = subprocess.check_output(
            [exe, "-c", "import sys; print(f'{sys.version_info[0]}.{sys.version_info[1]}')"],
            text=True,
            stderr=subprocess.DEVNULL,
        ).strip()
        a, b = out.split(".")[:2]
        return int(a), int(b)
    except Exception:
        return None


def is_py_supported(ver: tuple[int, int] | None) -> bool:
    return ver is not None and SUPPORTED_PY[0] <= ver <= SUPPORTED_PY[1]


def find_compatible_base_python() -> str | None:
    # 1. Check Windows py launcher in preferred stability order
    if IS_WIN and shutil.which("py"):
        for minor in ("3.12", "3.13", "3.11", "3.14", "3.10"):
            try:
                exe = subprocess.check_output(
                    ["py", f"-{minor}", "-c", "import sys; print(sys.executable)"],
                    text=True,
                    stderr=subprocess.DEVNULL,
                ).strip()
                if exe and Path(exe).exists() and is_py_supported(py_version_of(exe)):
                    return exe
            except Exception:
                continue
    # 2. Check current interpreter
    if is_py_supported(sys.version_info[:2]):
        return sys.executable
    # 3. Check versioned unix binaries
    for cand in ("python3.12", "python3.13", "python3.11", "python3.14", "python3.10", "python3", "python"):
        exe = shutil.which(cand)
        if exe and is_py_supported(py_version_of(exe)):
            return exe
    return None


def find_tool(name: str, extra_dirs: list[Path] | None = None) -> str | None:
    exe = f"{name}.exe" if IS_WIN else name
    for d in [VENV_BIN] + (extra_dirs or []):
        cand = d / exe
        if cand.exists():
            return str(cand)
    return shutil.which(name)


EXTRA_ENV: dict[str, str] = {}


def check_windows_long_paths() -> bool:
    if not IS_WIN:
        return True
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\FileSystem") as k:
            val, _ = winreg.QueryValueEx(k, "LongPathsEnabled")
            return int(val) == 1
    except Exception:
        return False


def enable_windows_long_paths_uac() -> bool:
    if not IS_WIN:
        return True
    ps_cmd = (
        'New-ItemProperty -Path "HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem" '
        '-Name "LongPathsEnabled" -Value 1 -PropertyType DWORD -Force'
    )
    try:
        subprocess.call([
            "powershell", "-NoProfile", "-Command",
            f"Start-Process powershell -Verb RunAs -Wait -ArgumentList '-NoProfile -Command {ps_cmd}'"
        ])
        return check_windows_long_paths()
    except Exception:
        return False


def run_cmd(cmd: list[str], cwd: Path | None = None) -> int:
    print(f"\n> {' '.join(cmd)}")
    env = os.environ.copy()
    env.update(EXTRA_ENV)
    return subprocess.call(cmd, cwd=str(cwd or ROOT), env=env)


def ask_yn(prompt: str, default: bool = True) -> bool:
    suffix = " [Y/n]: " if default else " [y/N]: "
    ans = input(prompt + suffix).strip().lower()
    return default if not ans else ans in ("y", "yes")


def detect_com_port(py_bin: str) -> str:
    code = (
        "import serial.tools.list_ports as lp; "
        "ps=list(lp.comports()); "
        "m=[x.device for x in ps if any(k in (x.description or '').upper() "
        "for k in ('CH343','CH340','USB','SERIAL','JTAG','SLAB','CP210'))]; "
        "print(m[0] if m else (ps[0].device if ps else ''))"
    )
    try:
        return subprocess.check_output([py_bin, "-c", code], text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        return ""


def main() -> int:
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("mode", nargs="?", default="")
    ap.add_argument("port", nargs="?", default="")
    ap.add_argument("--lang", default="")
    args, _ = ap.parse_known_args()
    zh = detect_zh(args.lang)

    def t(zh_s: str, en_s: str) -> str:
        return zh_s if zh else en_s

    print("=" * 68)
    print(t("  reTerminal Sticky v2.9.0 - 一鍵環境檢查與保留設定更新工具",
            "  reTerminal Sticky v2.9.0 - One-Click Non-Destructive Updater"))
    print("=" * 68)
    print(t("  1. 請使用具「資料傳輸」功能的 USB-C 線將 Sticky 接上電腦。",
            "  1. Connect reTerminal Sticky via a data-capable USB-C cable."))
    print(t("  2. 本工具僅更新 App 韌體分區，【不會抹除】Wi-Fi、HA 家電與自訂設定。",
            "  2. Flashes App partitions ONLY — preserves Wi-Fi, HA, NVS & SD settings."))
    print(t("  3. 燒錄進行中請勿拔除 USB 線或關閉此視窗，完成後裝置將自動重啟。",
            "  3. Do not unplug USB or close this window while flashing."))
    print("=" * 68)
    print()

    # Path sanity warning on Windows (spaces or parentheses can break some ESP-IDF scripts)
    root_str = str(ROOT)
    if IS_WIN and (" " in root_str or "(" in root_str or len(root_str) > 100):
        print(t(f"[提醒] 目前路徑包含空白/括號或偏長：{root_str}\n"
                "       若編譯過程中途失敗，建議將資料夾移至較短的純英文路徑（例如 C:\\Sticky）。\n",
                f"[NOTE] Path contains spaces/parens or is long: {root_str}\n"
                "       If compilation fails, move the folder to a short path like C:\\Sticky.\n"))

    # Check Windows 260-char LongPathsEnabled limit (prevents esp32-arduino-libs unpack error)
    if IS_WIN and not check_windows_long_paths():
        print(t("[警告] Windows 尚未開啟「長路徑支援 (LongPathsEnabled)」，解壓縮 ESP32 套件可能會失敗。",
                "[WARN] Windows LongPathsEnabled is OFF — unpacking ESP32 libs may fail."))
        if ask_yn(t("是否立即跳出管理員視窗一鍵開啟 Windows 長路徑支援？(選 N 則自動改用 C:\\pio 短路徑)",
                    "Enable Windows LongPathsEnabled now via UAC prompt? (Choose N to use C:\\pio fallback)"), True):
            if enable_windows_long_paths_uac():
                print(t("[ OK ] Windows 長路徑支援已開啟！", "[ OK ] Windows LongPathsEnabled is now ON!"))
            else:
                EXTRA_ENV["PLATFORMIO_CORE_DIR"] = r"C:\pio"
                print(t("[備援] 未取得管理員權限，已自動改用短路徑 PLATFORMIO_CORE_DIR=C:\\pio",
                        "[FALLBACK] Using short path PLATFORMIO_CORE_DIR=C:\\pio"))
        else:
            EXTRA_ENV["PLATFORMIO_CORE_DIR"] = r"C:\pio"
            print(t("[備援] 已自動切換至短路徑 PLATFORMIO_CORE_DIR=C:\\pio",
                    "[FALLBACK] Using short path PLATFORMIO_CORE_DIR=C:\\pio"))

    # Enforce Python 3.10..3.14 (preferred 3.12)
    base_py = find_compatible_base_python()
    if not base_py:
        cur_v = f"{sys.version_info[0]}.{sys.version_info[1]}.{sys.version_info[2]}"
        print(t(f"[不相容] 目前系統 Python 為 {cur_v}，但 ESP32 編譯平台僅支援 Python 3.10 ~ 3.14（建議 3.12）。",
                f"[INCOMPATIBLE] Current Python is {cur_v}, but ESP32 toolchain requires Python 3.10 - 3.14 (3.12 recommended)."))
        if IS_WIN and shutil.which("winget"):
            if ask_yn(t("是否立即透過 winget 自動安裝 Python 3.12？", "Install Python 3.12 automatically via winget?"), True):
                run_cmd(["winget", "install", "-e", "--id", "Python.Python.3.12"])
                print(t("\n[完成] Python 3.12 安裝完成，請關閉此視窗並重新雙擊 update_sticky.bat！",
                        "\n[DONE] Python 3.12 installed. Please close and re-run update_sticky.bat!"))
                return 0
        print(t("請安裝 Python 3.12：https://www.python.org/downloads/release/python-31210/",
                "Please install Python 3.12: https://www.python.org/downloads/release/python-31210/"))
        return 1

    # Check existing .venv: detect moved folder (broken .exe launcher shebangs) OR incompatible Python version
    venv_py = VENV_BIN / ("python.exe" if IS_WIN else "python")
    venv_marker = VENV_DIR / ".sticky_venv_path"
    if VENV_DIR.exists():
        venv_broken = False
        reason_zh, reason_en = "", ""
        if not venv_py.exists():
            venv_broken = True
            reason_zh, reason_en = "找不到 .venv 內的 Python 執行檔", "Python executable missing in .venv"
        else:
            vv = py_version_of(str(venv_py))
            if not is_py_supported(vv):
                venv_broken = True
                reason_zh = f"既有 .venv 使用不相容的 Python {vv}"
                reason_en = f"Existing .venv uses incompatible Python {vv}"
            elif venv_marker.exists() and os.path.normcase(venv_marker.read_text(encoding="utf-8", errors="ignore").strip()) != os.path.normcase(str(VENV_DIR.resolve())):
                venv_broken = True
                reason_zh = "偵測到資料夾已搬移至新路徑（舊 .venv 內含舊絕對路徑）"
                reason_en = "Folder was moved (old .venv contains stale absolute paths)"
            else:
                for probe in ("pio", "esptool", "esphome"):
                    p_exe = VENV_BIN / (f"{probe}.exe" if IS_WIN else probe)
                    if p_exe.exists():
                        # Use --help (universal exit 0 across pio/esptool/esphome; esptool rejects --version)
                        if subprocess.call([str(p_exe), "--help"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) != 0:
                            venv_broken = True
                            reason_zh = f"偵測到資料夾已搬移或 .venv 啟動器 ({probe}) 路徑失效"
                            reason_en = f"Folder moved or .venv launcher ({probe}) broken"
                            break
        if venv_broken:
            print(t(f"[自動修復] {reason_zh}，需要清除舊快取並在新路徑原地重建。",
                    f"[AUTO-HEAL] {reason_en}; cleaning stale caches to rebuild cleanly."))
            if ask_yn(t("是否自動清除舊的 .venv 與編譯暫存檔並原地重建？",
                        "Clean stale .venv & build caches and rebuild at current path?"), True):
                shutil.rmtree(VENV_DIR, ignore_errors=True)
                for stale in (
                    ROOT / "firmware" / "ota_0_ble_board" / ".pio" / "build",
                    ROOT / "firmware" / "ota_1_voice" / ".esphome" / "build",
                    ROOT / "repos" / "crosspoint-reader" / ".pio" / "build",
                ):
                    if stale.exists():
                        shutil.rmtree(stale, ignore_errors=True)
            else:
                return 1
        elif not venv_marker.exists():
            try:
                venv_marker.write_text(str(VENV_DIR.resolve()), encoding="utf-8")
            except Exception:
                pass

    py_bin = str(venv_py) if venv_py.exists() else base_py
    pv = py_version_of(py_bin)
    print(f"[ OK ] Python {pv[0]}.{pv[1]}: {py_bin}")

    git_bin = shutil.which("git")
    if git_bin:
        print(f"[ OK ] Git: {git_bin}")
    else:
        print(t("[提示] 未偵測到 Git（若需自動下載上游相依或套用補丁，建議安裝 Git）",
                "[INFO] Git not found (recommended for auto-cloning crosspoint-reader & applying patches)."))

    pio_extra = [ROOT / ".pio-venv" / ("Scripts" if IS_WIN else "bin")]
    pio_bin = find_tool("pio", pio_extra)
    esphome_bin = find_tool("esphome")
    esptool_bin = find_tool("esptool") or find_tool("esptool.py")
    has_serial = subprocess.call([py_bin, "-c", "import serial"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0

    missing: list[str] = []
    if pio_bin:
        print(f"[ OK ] PlatformIO: {pio_bin}")
    else:
        print(t("[缺少] PlatformIO (pio) - 編譯 ota_0 / ota_2 需要", "[MISS] PlatformIO (pio) - needed for ota_0 / ota_2"))
        missing.append("platformio")

    if esphome_bin:
        print(f"[ OK ] ESPHome: {esphome_bin}")
    else:
        print(t("[缺少] ESPHome - 編譯 ota_1 需要", "[MISS] ESPHome - needed for ota_1"))
        missing.append("esphome")

    if esptool_bin:
        print(f"[ OK ] esptool: {esptool_bin}")
    else:
        print(t("[缺少] esptool - USB 燒錄韌體需要", "[MISS] esptool - needed for USB flashing"))
        missing.append("esptool")

    if has_serial:
        print(t("[ OK ] pyserial 已安裝", "[ OK ] pyserial installed"))
    else:
        print(t("[缺少] pyserial - 自動偵測 COM 埠與 USB 同步需要", "[MISS] pyserial - needed for COM port detection & USB sync"))
        missing.append("pyserial")

    if missing:
        print(t(f"\n偵測到缺少以下套件：{', '.join(missing)}", f"\nMissing packages: {', '.join(missing)}"))
        if ask_yn(t("是否自動建立相容版本虛擬環境 (.venv) 並安裝上述套件？",
                    "Create compatible .venv and install missing packages automatically?"), True):
            if not venv_py.exists():
                print(t(f"[安裝] 正在使用 {base_py} 建立 .venv 虛擬環境...",
                        f"[INSTALL] Creating .venv with {base_py}..."))
                if run_cmd([base_py, "-m", "venv", str(VENV_DIR)]) != 0:
                    return 1
                try:
                    venv_marker.write_text(str(VENV_DIR.resolve()), encoding="utf-8")
                except Exception:
                    pass
            py_bin = str(venv_py)
            print(t(f"[安裝] 正在安裝 {', '.join(missing)}（首次約需 1~3 分鐘，請勿關閉視窗）...",
                    f"[INSTALL] Installing {', '.join(missing)} (1-3 min on first run)..."))
            run_cmd([py_bin, "-m", "pip", "install", "--upgrade", "pip"])
            if run_cmd([py_bin, "-m", "pip", "install", *missing]) != 0:
                return 1
            pio_bin = find_tool("pio", pio_extra)
            esphome_bin = find_tool("esphome")
            esptool_bin = find_tool("esptool") or find_tool("esptool.py")
            print(t("[ OK ] 套件安裝完成！", "[ OK ] Installation complete!"))

    if args.mode:
        mode = args.mode.strip().upper()
    else:
        sys.path.insert(0, str(ROOT / "scripts"))
        try:
            from sticky_toolbox import select_menu_arrow
            mode = select_menu_arrow(
                t("請選擇要更新的韌體分區（僅刷 App 分區，完全保留 NVS/設定）", "Select firmware slot(s) to update"),
                [
                    ("A", t("全部更新 ota_0 + ota_1 + ota_2 (保留所有使用者設定)", "Update ALL ota_0 + ota_1 + ota_2 (preserves all settings)")),
                    ("0", t("僅更新 ota_0 (時鐘 / 股市 / Web Studio / 相框腕錶)", "ota_0 only (Clock / Stocks / Web Studio / Photo Watch)")),
                    ("1", t("僅更新 ota_1 (語音助理 / HA 家電)", "ota_1 only (Voice Assistant / HA Smart Home)")),
                    ("2", t("僅更新 ota_2 (CrossMux 電子書)", "ota_2 only (CrossMux E-Book Reader)")),
                    ("Q", t("取消並返回", "Cancel & Exit")),
                ],
                ZH,
            ).upper()
        except Exception:
            print(t("\n請選擇要更新的韌體分區：", "\nSelect firmware slot(s) to update:"))
            print(t("  [A] 全部更新 ota_0 + ota_1 + ota_2", "  [A] Update ALL"))
            print(t("  [0] 僅更新 ota_0", "  [0] ota_0 only"))
            print(t("  [1] 僅更新 ota_1", "  [1] ota_1 only"))
            print(t("  [2] 僅更新 ota_2", "  [2] ota_2 only"))
            mode = (input(t("請輸入選項 [0/1/2/A] (預設 A): ", "Choice [0/1/2/A] (default A): ")).strip() or "A").upper()

    if mode in ("Q", "ESC", "EXIT"):
        print(t("[取消] 已取消韌體更新。", "[CANCELLED] Firmware update cancelled."))
        return 0
    do_0 = mode in ("0", "A", "ALL")
    do_1 = mode in ("1", "A", "ALL")
    do_2 = mode in ("2", "A", "ALL")
    if not (do_0 or do_1 or do_2):
        print(t(f"[ERROR] 無效選項：{mode}", f"[ERROR] Invalid choice: {mode}"))
        return 1

    # Pre-flight check for ota_1 secrets.yaml BEFORE starting any compilation
    if do_1:
        sec_file = ROOT / "firmware" / "ota_1_voice" / "secrets.yaml"
        if not sec_file.exists():
            print(t("\n[Pre-flight 預檢] 編譯 ota_1 需要 firmware/ota_1_voice/secrets.yaml（包含 Wi-Fi 與 API 金鑰）。",
                    "\n[Pre-flight] ota_1 requires firmware/ota_1_voice/secrets.yaml (Wi-Fi & API key)."))
            if ask_yn(t("是否現在現場輸入 Wi-Fi 帳密並自動產生 secrets.yaml（免中斷編譯）？",
                        "Create secrets.yaml interactively now before building?"), True):
                import base64, secrets as pysec
                w_ssid = input(t("  請輸入家裡 Wi-Fi 名稱 (SSID): ", "  Wi-Fi SSID: ")).strip() or "MyHomeWiFi"
                w_pass = input(t("  請輸入 Wi-Fi 密碼: ", "  Wi-Fi Password: ")).strip() or "password123"
                b_ssid = input(t("  備用 Wi-Fi SSID (可留空直接 Enter): ", "  Backup Wi-Fi SSID (optional): ")).strip() or w_ssid
                b_pass = input(t("  備用 Wi-Fi 密碼 (可留空直接 Enter): ", "  Backup Wi-Fi Password (optional): ")).strip() or w_pass
                ota_pw = pysec.token_hex(8)
                api_key = base64.b64encode(pysec.token_bytes(32)).decode("ascii")
                ha_defaults = (
                    'ha_weather_entity: "weather.home"\n'
                    'ha_tts_pause_media_player: "media_player.smart_voice_speaker"\n'
                    'ha_tts_mirror_text_entity: "text.smart_voice_speaker_play_text"\n'
                    'ha_dev_0_entity: "light.living_desk_lamp"\n'
                    'ha_dev_1_entity: "light.dining_room_light"\n'
                    'ha_dev_2_entity: "light.bedroom_desk_lamp"\n'
                    'ha_dev_3_entity: "light.room_ceiling_light"\n'
                    'ha_dev_4_entity: "fan.smart_air_circulator"\n'
                    'ha_dev_5_entity: "media_player.smart_voice_speaker"\n'
                    'ha_fan_sleep_timer_entity: "number.smart_air_circulator_sleep_timer"\n'
                    'ha_fan_pm25_entity: "sensor.smart_air_circulator_pm2_5"\n'
                    'ha_fan_aqi_entity: "sensor.smart_air_circulator_air_quality_index"\n'
                    'ha_fan_hepa_entity: "sensor.smart_air_circulator_hepa_filter_life"\n'
                    'ha_fan_night_mode_entity: "switch.smart_air_circulator_night_mode"\n'
                    'ha_spk_play_music_btn: "button.smart_voice_speaker_play_music"\n'
                    'ha_spk_stop_alarm_btn: "button.smart_voice_speaker_stop_alarm"\n'
                    'ha_spk_wake_up_btn: "button.smart_voice_speaker_wake_up"\n'
                    'ha_spk_directive_text: "text.smart_voice_speaker_execute_text_directive"\n'
                )
                sec_content = (
                    f'wifi_ssid: "{w_ssid}"\n'
                    f'wifi_password: "{w_pass}"\n'
                    f'wifi_backup_ssid: "{b_ssid}"\n'
                    f'wifi_backup_password: "{b_pass}"\n'
                    f'ota_password: "{ota_pw}"\n'
                    f'api_encryption_key: "{api_key}"\n'
                    + ha_defaults
                )
                sec_file.write_text(sec_content, encoding="utf-8")
                print(t(f"[ OK ] 已自動產生 {sec_file}（含隨機 32-byte API 加密金鑰）！",
                        f"[ OK ] Created {sec_file} with generated 32-byte API key!"))
            else:
                print(t("[ERROR] 缺少 secrets.yaml，無法編譯 ota_1。", "[ERROR] Missing secrets.yaml for ota_1."))
                return 1
        if sec_file.exists():
            cur_sec = sec_file.read_text(encoding="utf-8", errors="ignore")
            ha_pairs = [
                ("ha_weather_entity", "weather.home"),
                ("ha_tts_pause_media_player", "media_player.smart_voice_speaker"),
                ("ha_tts_mirror_text_entity", "text.smart_voice_speaker_play_text"),
                ("ha_dev_0_entity", "light.living_desk_lamp"),
                ("ha_dev_1_entity", "light.dining_room_light"),
                ("ha_dev_2_entity", "light.bedroom_desk_lamp"),
                ("ha_dev_3_entity", "light.room_ceiling_light"),
                ("ha_dev_4_entity", "fan.smart_air_circulator"),
                ("ha_dev_5_entity", "media_player.smart_voice_speaker"),
                ("ha_fan_sleep_timer_entity", "number.smart_air_circulator_sleep_timer"),
                ("ha_fan_pm25_entity", "sensor.smart_air_circulator_pm2_5"),
                ("ha_fan_aqi_entity", "sensor.smart_air_circulator_air_quality_index"),
                ("ha_fan_hepa_entity", "sensor.smart_air_circulator_hepa_filter_life"),
                ("ha_fan_night_mode_entity", "switch.smart_air_circulator_night_mode"),
                ("ha_spk_play_music_btn", "button.smart_voice_speaker_play_music"),
                ("ha_spk_stop_alarm_btn", "button.smart_voice_speaker_stop_alarm"),
                ("ha_spk_wake_up_btn", "button.smart_voice_speaker_wake_up"),
                ("ha_spk_directive_text", "text.smart_voice_speaker_execute_text_directive"),
            ]
            added = [f'{k}: "{v}"' for k, v in ha_pairs if f"{k}:" not in cur_sec]
            if added:
                sec_file.write_text(cur_sec.rstrip() + "\n" + "\n".join(added) + "\n", encoding="utf-8")
                print(t(f"[Pre-flight] 已自動補齊 {len(added)} 項 HA 實體預設鍵至 secrets.yaml。",
                        f"[Pre-flight] Added {len(added)} default HA entity keys to secrets.yaml."))

    cp_dir = ROOT / "repos" / "crosspoint-reader"
    sdk_dir = cp_dir / "freeink-sdk"
    sdk_hdr = sdk_dir / "libs" / "display" / "FreeInkDisplay" / "include" / "FreeInkDisplay.h"
    patch_file = ROOT / "firmware" / "ota_2_crosspoint_custom" / "freeink-sdk.patch"

    if (do_0 or do_2) and not sdk_hdr.exists():
        print(t("\n[缺少] 未偵測到上游相依專案 repos/crosspoint-reader（包含 freeink-sdk）。",
                "\n[MISS] Upstream dependency repos/crosspoint-reader (with freeink-sdk) not found."))
        if git_bin and ask_yn(t("是否自動透過 Git 下載 repos/crosspoint-reader？", "Clone repos/crosspoint-reader automatically via Git?"), True):
            (ROOT / "repos").mkdir(exist_ok=True)
            if run_cmd([git_bin, "-c", "core.longpaths=true", "clone", "--recursive",
                        "https://github.com/crosspoint-reader/crosspoint-reader.git", str(cp_dir)]) != 0:
                return 1
        else:
            print(t("[ERROR] 缺少 freeink-sdk，無法編譯 ota_0 / ota_2。", "[ERROR] Missing freeink-sdk."))
            return 1

    if (do_0 or do_2) and sdk_hdr.exists():
        hdr_txt = sdk_hdr.read_text(encoding="utf-8", errors="ignore")
        s26_fix = sdk_dir / "libs/display/FreeInkDisplay/src/driver/Ssd2677Driver.h"
        if s26_fix.exists():
            s26_txt = s26_fix.read_text(encoding="utf-8", errors="ignore")
            if "_inGrayscaleMode" in s26_txt:
                s26_txt = s26_txt.replace("_inGrayscaleMode = false; _needsGrayClear = false; ", "")
                s26_txt = s26_txt.replace("_inGrayscaleMode = false;\n", "").replace("_needsGrayClear = false;\n", "")
                s26_fix.write_text(s26_txt, encoding="utf-8")
        import hashlib
        patch_stamp = sdk_dir / ".sticky_sdk_patch_sha256"
        cur_psha = hashlib.sha256(patch_file.read_bytes()).hexdigest() if patch_file.exists() else ""
        old_psha = patch_stamp.read_text(encoding="utf-8", errors="ignore").strip() if patch_stamp.exists() else ""
        need_repatch = ("clearGrayscaleStateForWindow" not in hdr_txt or "seedRetainedFrame" not in hdr_txt or (cur_psha and cur_psha != old_psha))
        if need_repatch:
            if git_bin and patch_file.exists():
                print(t("[SDK-PATCH] 正在套用 freeink-sdk.patch...", "[SDK-PATCH] Applying freeink-sdk.patch..."))
                subprocess.call([git_bin, "-C", str(sdk_dir), "checkout", "--", "."], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                if run_cmd([git_bin, "-C", str(sdk_dir), "apply", "--recount", "--3way", str(patch_file)]) == 0 and cur_psha:
                    patch_stamp.write_text(cur_psha, encoding="utf-8")
            # Pure-Python idempotent fallback if upstream context drifted
            hdr_txt = sdk_hdr.read_text(encoding="utf-8", errors="ignore")
            if "seedRetainedFrame" not in hdr_txt or "clearGrayscaleStateForWindow" not in hdr_txt:
                print(t("[SDK-PATCH] 使用內建 Python 補丁直接注入 FreeInkDisplay 擴充函式...",
                        "[SDK-PATCH] Applying built-in Python fallback patch to freeink-sdk..."))
                def inject_once(fp: Path, anchor: str, addition: str, check: str) -> None:
                    if not fp.exists():
                        return
                    txt = fp.read_text(encoding="utf-8", errors="ignore")
                    if check in txt or anchor not in txt:
                        return
                    fp.write_text(txt.replace(anchor, anchor + addition, 1), encoding="utf-8")

                inject_once(
                    sdk_hdr,
                    "void displayBuffer(RefreshMode mode = FAST_REFRESH, bool turnOffScreen = false);",
                    "\n  bool seedRetainedFrame(const uint8_t* buf, uint32_t size);\n  void clearGrayscaleStateForWindow();",
                    "clearGrayscaleStateForWindow",
                )
                inject_once(
                    sdk_dir / "libs/display/FreeInkDisplay/src/FreeInkDisplay.cpp",
                    "  _driver->begin(_bus);\n}",
                    "\n\nbool FreeInkDisplay::seedRetainedFrame(const uint8_t* buf, uint32_t size) {\n"
                    "  if (!_driver || !buf || size != bufferSize) return false;\n"
                    "#ifndef EINK_DISPLAY_SINGLE_BUFFER_MODE\n"
                    "  if (frameBufferActive) memcpy(frameBufferActive, buf, size);\n"
                    "#endif\n"
                    "  return _driver->seedRetainedFrame(buf, size);\n}\n\n"
                    "void FreeInkDisplay::clearGrayscaleStateForWindow() {\n"
                    "  if (_driver) _driver->clearGrayscaleStateForWindow();\n}",
                    "clearGrayscaleStateForWindow",
                )
                inject_once(
                    sdk_dir / "libs/display/FreeInkDisplay/src/driver/PanelDriver.h",
                    "  virtual void seedPreviousFrame(EpdBus& bus, const uint8_t* buf) {",
                    "",
                    "__noop__",
                )
                pd_h = sdk_dir / "libs/display/FreeInkDisplay/src/driver/PanelDriver.h"
                if pd_h.exists():
                    pt = pd_h.read_text(encoding="utf-8", errors="ignore")
                    if "clearGrayscaleStateForWindow" not in pt and "virtual bool displayRetainedGrayscaleOverlay" in pt:
                        pt = pt.replace(
                            "  virtual bool displayRetainedGrayscaleOverlay",
                            "  virtual bool seedRetainedFrame(const uint8_t* buf, uint32_t size) { (void)buf; (void)size; return false; }\n"
                            "  virtual void clearGrayscaleStateForWindow() {}\n  virtual bool displayRetainedGrayscaleOverlay",
                            1,
                        )
                        pd_h.write_text(pt, encoding="utf-8")
                s16_h = sdk_dir / "libs/display/FreeInkDisplay/src/driver/Ssd1677Driver.h"
                if s16_h.exists():
                    st = s16_h.read_text(encoding="utf-8", errors="ignore")
                    if "clearGrayscaleStateForWindow" not in st and "void seedPreviousFrame(" in st:
                        st = st.replace(
                            "  void seedPreviousFrame(",
                            "  bool seedRetainedFrame(const uint8_t* buf, uint32_t size) override;\n"
                            "  void clearGrayscaleStateForWindow() override;\n  void seedPreviousFrame(",
                            1,
                        )
                    if "EpdBus* _bus" not in st and "const Ssd1677Config& _cfg;" in st:
                        st = st.replace("  const Ssd1677Config& _cfg;", "  const Ssd1677Config& _cfg;\n  EpdBus* _bus = nullptr;", 1)
                    s16_h.write_text(st, encoding="utf-8")
                s16_c = sdk_dir / "libs/display/FreeInkDisplay/src/driver/Ssd1677Driver.cpp"
                if s16_c.exists():
                    sc = s16_c.read_text(encoding="utf-8", errors="ignore")
                    if "_bus = &bus;" not in sc and "void Ssd1677Driver::begin(EpdBus& bus) {" in sc:
                        sc = sc.replace("void Ssd1677Driver::begin(EpdBus& bus) {", "void Ssd1677Driver::begin(EpdBus& bus) {\n  _bus = &bus;", 1)
                    if "Ssd1677Driver::clearGrayscaleStateForWindow" not in sc and "void Ssd1677Driver::seedPreviousFrame(" in sc:
                        sc = sc.replace(
                            "void Ssd1677Driver::seedPreviousFrame(",
                            "bool Ssd1677Driver::seedRetainedFrame(const uint8_t* buf, uint32_t size) {\n"
                            "  if (!_bus || !buf || size != _bufferSize) return false;\n"
                            "  if (_piccoOld) memcpy(_piccoOld, buf, _bufferSize);\n"
                            "  setRamArea(*_bus, 0, 0, _w, _h); writeRam(*_bus, CMD_WRITE_RAM_BW, buf, _bufferSize);\n"
                            "  setRamArea(*_bus, 0, 0, _w, _h); writeRam(*_bus, CMD_WRITE_RAM_RED, buf, _bufferSize);\n"
                            "  _needsInitialFull = false; _inGrayscaleMode = false; _needsGrayClear = false; return true;\n}\n"
                            "void Ssd1677Driver::clearGrayscaleStateForWindow() {\n"
                            "  _inGrayscaleMode = false; _needsGrayClear = false; _needsInitialFull = false;\n}\n\n"
                            "void Ssd1677Driver::seedPreviousFrame(",
                            1,
                        )
                    s16_c.write_text(sc, encoding="utf-8")
                s26_h = sdk_dir / "libs/display/FreeInkDisplay/src/driver/Ssd2677Driver.h"
                if s26_h.exists():
                    s2t = s26_h.read_text(encoding="utf-8", errors="ignore")
                    if "_inGrayscaleMode = false; _needsGrayClear = false;" in s2t:
                        s2t = s2t.replace("_inGrayscaleMode = false; _needsGrayClear = false; ", "")
                        s26_h.write_text(s2t, encoding="utf-8")
                    if "clearGrayscaleStateForWindow" not in s2t and "void beginGrayscale(" in s2t:
                        s2t = s2t.replace(
                            "  void beginGrayscale(",
                            "  bool seedRetainedFrame(const uint8_t* buf, uint32_t size) override {\n"
                            "    if (!buf || !_old || size != geometry().bufferSize) return false;\n"
                            "    std::memcpy(_old, buf, size); _needsInitialFull = false; _glassUnknown = false;\n"
                            "    _grayPending = false; return true;\n  }\n"
                            "  void clearGrayscaleStateForWindow() override {\n"
                            "    _grayPending = false; _needsInitialFull = false;\n  }\n"
                            "  void beginGrayscale(",
                            1,
                        )
                        s26_h.write_text(s2t, encoding="utf-8")

    port = args.port or detect_com_port(py_bin)
    while not port:
        print(t("\n[提示] 未自動偵測到 Sticky，請確認：", "\n[INFO] Sticky not auto-detected. Please check:"))
        print(t("  - 已使用具「資料傳輸」功能的 USB-C 線（純充電線無法辨識）", "  - Using a data-capable USB-C cable"))
        print(t("  - 裝置管理員「連接埠 (COM 與 LPT)」已出現 CH343 / USB Serial 裝置", "  - CH343 / USB-UART driver is installed"))
        ans = input(t("插好後請按 Enter 重新掃描，或直接輸入埠名 (如 COM5，輸入 q 取消): ",
                      "Press Enter to re-scan, type port (e.g. COM5), or 'q' to quit: ")).strip()
        if ans.lower() == "q":
            return 1
        port = ans if ans else detect_com_port(py_bin)
    if not port:
        print(t("[ERROR] 未指定序列埠。", "[ERROR] No serial port specified."))
        return 1
    print(t(f"[INFO] 將使用序列埠：{port}", f"[INFO] Using serial port: {port}"))

    flash_pairs: list[str] = []

    if do_0:
        if not pio_bin:
            print(t("[ERROR] 找不到 PlatformIO (pio)。", "[ERROR] PlatformIO (pio) not found."))
            return 1
        print(t("\n=== [1/3] 編譯 ota_0 (BLE 看板 / 時鐘 / Web Studio) ===",
                "\n=== [1/3] Building ota_0 (BLE Dashboard / Clock / Web Studio) ==="))
        if run_cmd([pio_bin, "run", "-d", str(ROOT / "firmware" / "ota_0_ble_board"), "-e", "sticky"]) != 0:
            return 1
        flash_pairs += ["0x20000", str(ROOT / "firmware" / "ota_0_ble_board" / ".pio" / "build" / "sticky" / "firmware.bin")]

    if do_1:
        if not esphome_bin:
            print(t("[ERROR] 找不到 ESPHome。", "[ERROR] ESPHome not found."))
            return 1
        print(t("\n=== [2/3] 編譯 ota_1 (ESPHome 語音與 HA 家電) ===",
                "\n=== [2/3] Building ota_1 (ESPHome Voice & HA) ==="))
        if run_cmd([esphome_bin, "compile", str(ROOT / "firmware" / "ota_1_voice" / "ota_1_voice.yaml")]) != 0:
            return 1
        bins = list((ROOT / "firmware" / "ota_1_voice" / ".esphome" / "build").rglob("firmware.bin"))
        if not bins:
            print(t("[ERROR] 找不到 ota_1 編譯產物 firmware.bin", "[ERROR] ota_1 firmware.bin not found."))
            return 1
        flash_pairs += ["0x420000", str(bins[0])]

    if do_2:
        if not pio_bin:
            print(t("[ERROR] 找不到 PlatformIO (pio)。", "[ERROR] PlatformIO (pio) not found."))
            return 1
        print(t("\n=== [3/3] 同步 CrossMux 覆蓋檔並編譯 ota_2 ===",
                "\n=== [3/3] Syncing CrossMux overlays & building ota_2 ==="))
        cus = ROOT / "firmware" / "ota_2_crosspoint_custom"
        for src, dst in [
            (cus / "platformio.local.ini", cp_dir / "platformio.local.ini"),
            (cus / "StickySystemMenuActivity.h", cp_dir / "src" / "activities" / "util" / "StickySystemMenuActivity.h"),
            (cus / "StickySystemMenuActivity.cpp", cp_dir / "src" / "activities" / "util" / "StickySystemMenuActivity.cpp"),
            (cus / "StickyVoiceNote.h", cp_dir / "src" / "util" / "StickyVoiceNote.h"),
            (cus / "StickyVoiceNote.cpp", cp_dir / "src" / "util" / "StickyVoiceNote.cpp"),
            (cus / "traditional-chinese.yaml", cp_dir / "lib" / "I18n" / "translations" / "traditional-chinese.yaml"),
        ]:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
        if run_cmd([pio_bin, "run", "-d", str(cp_dir), "-e", "sticky"]) != 0:
            return 1
        flash_pairs += ["0x8F0000", str(cp_dir / ".pio" / "build" / "sticky" / "firmware.bin")]

    if not esptool_bin:
        print(t("[ERROR] 找不到 esptool。", "[ERROR] esptool not found."))
        return 1

    print(t(f"\n=== 開始燒錄 App 分區至 {port}（完全保留 NVS / Wi-Fi / HA / SD 設定）===",
            f"\n=== Flashing App partition(s) to {port} (Preserving NVS / Wi-Fi / HA / SD) ==="))
    rc = run_cmd([esptool_bin, "--chip", "esp32s3", "--port", port, "--baud", "2000000", "write_flash", "-z", *flash_pairs])
    if rc != 0:
        print(t("[WARN] 2000000 bps 失敗，自動降速為 921600 bps 重試...",
                "[WARN] 2000000 bps failed, retrying at 921600 bps..."))
        rc = run_cmd([esptool_bin, "--chip", "esp32s3", "--port", port, "--baud", "921600", "write_flash", "-z", *flash_pairs])
        if rc != 0:
            print(t("\n[排查建議] 燒錄失敗常見原因：\n"
                    "  1. COM 埠被佔用：請先關閉 start_usb_stock_sync.bat、Arduino IDE 或其他序列埠監控程式。\n"
                    "  2. 尚未進入下載模式：請按住側邊 BOOT/OK 鍵不放再插上 USB 線，然後重試。",
                    "\n[TROUBLESHOOT] Flash failed. Common causes:\n"
                    "  1. Port busy: close start_usb_stock_sync.bat or any Serial Monitor.\n"
                    "  2. Download mode: hold BOOT button while plugging USB-C and retry."))
            return rc

    print("\n" + "=" * 68)
    print(t("  [完成] 更新成功！所有 Wi-Fi、HA 家電與自訂設定皆已完整保留。",
            "  [DONE] Update complete! All Wi-Fi, HA & custom settings preserved."))
    print(t("  若要讓電腦接 USB 自動同步股價，請雙擊 start_usb_stock_sync.bat",
            "  For auto USB stock sync, run start_usb_stock_sync.bat"))
    print("=" * 68)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\n[CANCELLED]")
        sys.exit(1)
