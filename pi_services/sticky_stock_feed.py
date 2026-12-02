#!/usr/bin/env python3
"""Shared TW/US stock fetcher, user timezone engine, NY/Taipei market schedules, 13:38 freeze, and cache."""

from __future__ import annotations

import asyncio
import datetime as dt
import json
import os
import re
import tempfile
import time
from pathlib import Path
from typing import Any

import aiohttp

try:
    from zoneinfo import ZoneInfo
except Exception:  # pragma: no cover
    ZoneInfo = None  # type: ignore[assignment]

_PI_DIR = Path(__file__).resolve().parent
_BASE_DIR = _PI_DIR.parent
ENV_PATH = Path(os.environ.get("STICKY_ENV_PATH", str(_PI_DIR / ".env")))


def _is_placeholder(val: str) -> bool:
    s = val.strip()
    return not s or "${" in s


def load_env(path: Path = ENV_PATH, populate_environ: bool = True) -> dict[str, str]:
    """Load key=value pairs from .env, ignoring blank or unexpanded ${...} template placeholders."""
    env: dict[str, str] = {}
    if path.is_file():
        for line in path.read_text(encoding="utf-8").splitlines():
            s = line.strip()
            if not s or s.startswith("#") or "=" not in s:
                continue
            k, v = s.split("=", 1)
            key = k.strip()
            val = v.strip().strip('"').strip("'")
            if not key or _is_placeholder(val):
                continue
            env[key] = val
            if populate_environ and (key not in os.environ or _is_placeholder(os.environ.get(key, ""))):
                os.environ[key] = val
    return env


def clean_env_val(key: str, default: str = "", env_map: dict[str, str] | None = None) -> str:
    if env_map and key in env_map and not _is_placeholder(env_map[key]):
        return env_map[key].strip()
    raw = os.environ.get(key, "").strip()
    if _is_placeholder(raw):
        return default
    return raw


# Auto-load pi_services/.env at import time so CLI commands and systemd services share identical paths & timezone.
_BOOT_ENV = load_env(ENV_PATH, populate_environ=True)


def _resolve_tz(spec: str, fallback_hours: float | None = None) -> dt.tzinfo:
    clean = (spec or "").strip()
    if clean and ZoneInfo is not None:
        try:
            return ZoneInfo(clean)
        except Exception:
            pass
    m = re.match(r"^(?:UTC|GMT)?\s*([+-])(\d{1,2})(?::?(\d{2}))?$", clean, re.I)
    if m:
        sign = 1 if m.group(1) == "+" else -1
        hh = int(m.group(2))
        mm = int(m.group(3) or "0")
        return dt.timezone(sign * dt.timedelta(hours=hh, minutes=mm))
    if fallback_hours is not None:
        return dt.timezone(dt.timedelta(hours=fallback_hours))
    local_tz = dt.datetime.now().astimezone().tzinfo
    return local_tz if local_tz is not None else dt.timezone(dt.timedelta(hours=8))


_POSIX_TZ_MAP: dict[str, str] = {
    "asia/taipei": "CST-8",
    "asia/shanghai": "CST-8",
    "asia/hong_kong": "HKT-8",
    "asia/singapore": "SGT-8",
    "asia/kuala_lumpur": "MYT-8",
    "asia/manila": "PST-8",
    "asia/makassar": "WITA-8",
    "australia/perth": "AWST-8",
    "asia/tokyo": "JST-9",
    "asia/seoul": "KST-9",
    "asia/bangkok": "ICT-7",
    "asia/ho_chi_minh": "ICT-7",
    "asia/jakarta": "WIB-7",
    "asia/kolkata": "IST-5:30",
    "asia/dubai": "GST-4",
    "utc": "UTC0",
    "etc/utc": "UTC0",
    "gmt": "GMT0",
    "europe/london": "GMT0BST,M3.5.0/1,M10.5.0",
    "europe/dublin": "IST-1GMT0,M10.5.0,M3.5.0/1",
    "europe/lisbon": "WET0WEST,M3.5.0/1,M10.5.0",
    "europe/berlin": "CET-1CEST,M3.5.0,M10.5.0/3",
    "europe/paris": "CET-1CEST,M3.5.0,M10.5.0/3",
    "europe/amsterdam": "CET-1CEST,M3.5.0,M10.5.0/3",
    "europe/rome": "CET-1CEST,M3.5.0,M10.5.0/3",
    "europe/madrid": "CET-1CEST,M3.5.0,M10.5.0/3",
    "europe/zurich": "CET-1CEST,M3.5.0,M10.5.0/3",
    "europe/athens": "EET-2EEST,M3.5.0/3,M10.5.0/4",
    "europe/helsinki": "EET-2EEST,M3.5.0/3,M10.5.0/4",
    "america/new_york": "EST5EDT,M3.2.0,M11.1.0",
    "america/toronto": "EST5EDT,M3.2.0,M11.1.0",
    "america/chicago": "CST6CDT,M3.2.0,M11.1.0",
    "america/denver": "MST7MDT,M3.2.0,M11.1.0",
    "america/phoenix": "MST7",
    "america/los_angeles": "PST8PDT,M3.2.0,M11.1.0",
    "america/vancouver": "PST8PDT,M3.2.0,M11.1.0",
    "america/anchorage": "AKST9AKDT,M3.2.0,M11.1.0",
    "pacific/honolulu": "HST10",
    "america/sao_paulo": "<-03>3",
    "australia/sydney": "AEST-10AEDT,M10.1.0,M4.1.0/3",
    "australia/melbourne": "AEST-10AEDT,M10.1.0,M4.1.0/3",
    "australia/brisbane": "AEST-10",
    "pacific/auckland": "NZST-12NZDT,M9.5.0,M4.1.0/3",
}


def iana_to_posix_tz(spec: str, sample_dt: dt.datetime | None = None) -> str:
    """Convert IANA timezone or UTC offset into an ESP32/newlib POSIX TZ rule."""
    clean = (spec or "").strip()
    mapped = _POSIX_TZ_MAP.get(clean.lower())
    if mapped:
        return mapped
    if clean and "/" not in clean and not re.match(r"^(?:UTC|GMT)?\s*[+-]\d", clean, re.I):
        return clean
    ref = sample_dt if sample_dt is not None else now_local()
    off_sec = int(round((ref.utcoffset() or dt.timedelta(hours=8)).total_seconds()))
    iso_sign = "+" if off_sec >= 0 else "-"
    posix_sign = "-" if off_sec >= 0 else "+"
    abs_min = abs(off_sec) // 60
    hh, mm = abs_min // 60, abs_min % 60
    if mm:
        return f"<{iso_sign}{hh:02d}{mm:02d}>{posix_sign}{hh}:{mm:02d}"
    return f"<{iso_sign}{hh:02d}>{posix_sign}{hh}"


def normalize_locale(raw: str | None, fallback: str = "zh-TW") -> str:
    s = (raw or "").strip().lower()
    if not s or "${" in s:
        return fallback
    if s.startswith("en"):
        return "en-US"
    if s.startswith(("zh", "tw", "tc", "hant")):
        return "zh-TW"
    return fallback


def normalize_power_profile(raw: str | None, fallback: str = "balanced") -> str:
    s = (raw or "").strip().lower().split(" ")[0]
    if not s or "${" in s:
        return fallback
    if s.startswith(("eco", "low")) or s == "0":
        return "eco"
    if s.startswith(("act", "always", "high")) or s == "2":
        return "active"
    if s.startswith(("bal", "std", "norm")) or s == "1":
        return "balanced"
    return fallback


TAIPEI_TZ = _resolve_tz("Asia/Taipei", fallback_hours=8)
NEW_YORK_TZ = _resolve_tz("America/New_York", fallback_hours=-5)
USER_TZ_NAME = clean_env_val("STICKY_TIMEZONE", "Asia/Taipei")
USER_TZ = _resolve_tz(USER_TZ_NAME, fallback_hours=8)
USER_LOCALE = normalize_locale(clean_env_val("STICKY_LOCALE", "zh-TW"))
USER_POWER_PROFILE = normalize_power_profile(clean_env_val("STICKY_POWER_PROFILE", "balanced"))
try:
    USER_LAT = float(clean_env_val("STICKY_LAT", "25.0330") or "25.0330")
except ValueError:
    USER_LAT = 25.0330
try:
    USER_LON = float(clean_env_val("STICKY_LON", "121.5654") or "121.5654")
except ValueError:
    USER_LON = 121.5654
USER_VAD_AUTO_STOP = clean_env_val("STICKY_VAD_AUTO_STOP", "0").lower() in ("1", "true", "yes", "on")
USER_SCHEDULE_ENABLED = clean_env_val("STICKY_SCHEDULE_ENABLED", "0").lower() in ("1", "true", "yes", "on")
HOLIDAY_URL_TEMPLATE = clean_env_val(
    "STICKY_HOLIDAY_URL", "https://cdn.jsdelivr.net/gh/ruyut/TaiwanCalendar/data/{year}.json"
)
HA_URL = clean_env_val("HA_URL", "").rstrip("/")
HA_TOKEN = clean_env_val("HA_TOKEN", "")
HA_CALENDAR_ENTITY = clean_env_val("HA_CALENDAR_ENTITY", "")
HA_TODO_ENTITY = clean_env_val("HA_TODO_ENTITY", "")

STOCKS_EXAMPLE_CONFIG = _BASE_DIR / "config/stocks.example.json"
STOCKS_CONFIG = Path(clean_env_val("STICKY_STOCKS_CONFIG", str(_BASE_DIR / "config/stocks.json")))
NOTICE_FILE = Path(clean_env_val("STICKY_NOTICE_FILE", str(_BASE_DIR / "sticky_notice.txt")))
MEMOS_FILE = Path(clean_env_val("STICKY_MEMOS_FILE", str(_PI_DIR / "sticky_memos.json")))
AGENDA_FILE = Path(clean_env_val("STICKY_AGENDA_FILE", str(_PI_DIR / "sticky_agenda.json")))
WEATHER_CACHE_FILE = Path(
    clean_env_val("STICKY_WEATHER_CACHE_FILE", str(Path(tempfile.gettempdir()) / "sticky_weather_cache.json"))
)
HOLIDAY_CACHE_DIR = _PI_DIR
SLEEP_BIN_FILE = Path(clean_env_val("STICKY_SLEEP_BIN_FILE", str(_PI_DIR / "sticky_sleep_screen.bin")))
SYNC_CACHE_FILE = Path(
    clean_env_val("STICKY_SYNC_CACHE_FILE", str(Path(tempfile.gettempdir()) / "sticky_ble_sync_cache.json"))
)
CONTROL_FILE = Path(clean_env_val("STICKY_CONTROL_FILE", str(_PI_DIR / "sticky_control_state.json")))
METRICS_FILE = Path(clean_env_val("STICKY_METRICS_FILE", str(_PI_DIR / "data/sticky_metrics.jsonl")))


def append_metric_event(src: str, data: dict[str, Any]) -> None:
    """Append compact single-line telemetry record to rolling JSONL log (<=500 lines)."""
    try:
        METRICS_FILE.parent.mkdir(parents=True, exist_ok=True)
        rec = {"ts": int(time.time()), "src": src, **data}
        line = json.dumps(rec, ensure_ascii=False, separators=(",", ":"))
        with METRICS_FILE.open("a", encoding="utf-8") as fh:
            fh.write(line + "\n")
        lines = METRICS_FILE.read_text(encoding="utf-8").splitlines()
        if len(lines) > 500:
            _atomic_write_text(METRICS_FILE, "\n".join(lines[-300:]) + "\n")
    except Exception:
        pass


def summarize_metrics(limit: int = 120) -> dict[str, Any]:
    """Compute compact power drain, EPD duty cycle, and voice pipeline latency stats."""
    rows: list[dict[str, Any]] = []
    if METRICS_FILE.is_file():
        try:
            for ln in METRICS_FILE.read_text(encoding="utf-8").splitlines()[-limit:]:
                ln = ln.strip()
                if not ln:
                    continue
                obj = json.loads(ln)
                if isinstance(obj, dict):
                    rows.append(obj)
        except Exception:
            pass

    ota0_rows = [r for r in rows if r.get("src") == "ota0"]
    voice_rows = [r for r in rows if r.get("src") == "voice"]
    latest_ota0 = ota0_rows[-1] if ota0_rows else None

    drain_pct_hr: float | None = None
    unplugged = [r for r in ota0_rows if not r.get("chg") and not r.get("usb") and isinstance(r.get("bat"), (int, float))]
    if len(unplugged) >= 2:
        dt_hr = (unplugged[-1].get("ts", 0) - unplugged[0].get("ts", 0)) / 3600.0
        if dt_hr >= 0.08:
            drain_pct_hr = round((float(unplugged[0]["bat"]) - float(unplugged[-1]["bat"])) / dt_hr, 2)

    epd_win_ratio: float | None = None
    if latest_ota0:
        ew = int(latest_ota0.get("ew", 0) or 0)
        ef = int(latest_ota0.get("ef", 0) or 0)
        if ew + ef > 0:
            epd_win_ratio = round((ew * 100.0) / float(ew + ef), 1)

    v_cnt = len(voice_rows)
    avg_gem = round(sum(float(r.get("gemini_ms", 0)) for r in voice_rows) / v_cnt) if v_cnt else 0
    avg_ha = round(sum(float(r.get("ha_ms", 0)) for r in voice_rows) / v_cnt) if v_cnt else 0
    avg_tot = round(sum(float(r.get("total_ms", 0)) for r in voice_rows) / v_cnt) if v_cnt else 0

    return {
        "ok": True,
        "count": len(rows),
        "latest_ota0": latest_ota0,
        "drain_pct_hr": drain_pct_hr,
        "epd_win_ratio_pct": epd_win_ratio,
        "voice": {
            "count": v_cnt,
            "avg_gemini_ms": avg_gem,
            "avg_ha_ms": avg_ha,
            "avg_total_ms": avg_tot,
            "recent": voice_rows[-10:],
        },
        "recent": rows[-20:],
    }


def active_locale() -> str:
    """Return active locale ('zh-TW' or 'en-US'), honoring runtime HA control override if set."""
    if CONTROL_FILE.is_file():
        try:
            ctrl = json.loads(CONTROL_FILE.read_text(encoding="utf-8"))
            ov = str(ctrl.get("locale") or "").strip()
            if ov:
                return normalize_locale(ov, USER_LOCALE)
        except Exception:
            pass
    return USER_LOCALE


def active_tz_info() -> tuple[str, dt.tzinfo]:
    """Return active (tz_name, tzinfo), honoring runtime HA control override if set."""
    if CONTROL_FILE.is_file():
        try:
            ctrl = json.loads(CONTROL_FILE.read_text(encoding="utf-8"))
            ov = str(ctrl.get("timezone") or "").strip()
            if ov and "${" not in ov:
                return ov, _resolve_tz(ov, fallback_hours=8)
        except Exception:
            pass
    return USER_TZ_NAME, USER_TZ


def now_local() -> dt.datetime:
    """Current wall-clock time in the active user timezone (`STICKY_TIMEZONE` or HA override)."""
    _, tz_obj = active_tz_info()
    return dt.datetime.now(tz_obj)


def now_taipei() -> dt.datetime:
    """Current time in Asia/Taipei (physical TWSE exchange clock)."""
    return dt.datetime.now(TAIPEI_TZ)


def _as_user_tz(ts: dt.datetime | None = None) -> dt.datetime:
    _, tz_obj = active_tz_info()
    if ts is None:
        return dt.datetime.now(tz_obj)
    if ts.tzinfo is None:
        return ts.replace(tzinfo=tz_obj)
    return ts.astimezone(tz_obj)


def _as_taipei(ts: dt.datetime | None = None) -> dt.datetime:
    if ts is None:
        return now_taipei()
    if ts.tzinfo is None:
        _, tz_obj = active_tz_info()
        return ts.replace(tzinfo=tz_obj).astimezone(TAIPEI_TZ)
    return ts.astimezone(TAIPEI_TZ)


def is_tw_market_hours(now: dt.datetime | None = None) -> bool:
    """Return True during TWSE/TPEx trading window (Mon-Fri 08:55-13:40 Asia/Taipei)."""
    cur = _as_taipei(now)
    if cur.weekday() >= 5:
        return False
    return dt.time(8, 55) <= cur.time() <= dt.time(13, 40)


def is_tw_close_freeze_window(now: dt.datetime | None = None) -> bool:
    """Return True during post-settlement clean freeze window (Mon-Fri 13:38-13:55 Asia/Taipei)."""
    cur = _as_taipei(now)
    if cur.weekday() >= 5:
        return False
    return dt.time(13, 38) <= cur.time() <= dt.time(13, 55)


def is_us_market_or_tw_premarket(now: dt.datetime | None = None) -> bool:
    """Return True during US NY trading hours (DST-aware) or Taipei pre-market 08:30-08:55."""
    cur_tw = _as_taipei(now)
    if cur_tw.weekday() < 5 and dt.time(8, 30) <= cur_tw.time() < dt.time(8, 55):
        return True
    cur_ny = cur_tw.astimezone(NEW_YORK_TZ)
    if cur_ny.weekday() >= 5:
        return False
    return dt.time(9, 25) <= cur_ny.time() <= dt.time(16, 10)


def format_price(val: float, is_index: bool = False, is_fx: bool = False) -> str:
    if is_fx:
        return f"{val:.2f}"
    if is_index or val >= 1000:
        return f"{val:,.0f}" if abs(val - round(val)) < 0.05 else f"{val:,.1f}"
    if val >= 100:
        return f"{val:.1f}"
    return f"{val:.2f}"


def clean_stock_display_name(code: str, name: str) -> str:
    """Normalize display name and strip malformed trailing TWSE/config suffix like 'xT'."""
    s = (name or "").strip()
    if s.endswith("xT"):
        s = s[:-2].strip()
    return s or code


def format_pct(price: float, prev: float) -> str:
    if prev <= 0:
        return "--"
    diff = price - prev
    pct = diff * 100.0 / prev
    if abs(pct) < 0.005:
        return "0.00 (0.00%)"
    sign = "+" if diff > 0 else ""
    dec = 0 if price >= 1000.0 else (1 if price >= 100.0 else 2)
    return f"{sign}{diff:.{dec}f} ({sign}{pct:.2f}%)"


async def fetch_twse_mis(session: aiohttp.ClientSession, channels: list[str]) -> dict[str, tuple[float, float, str]]:
    out: dict[str, tuple[float, float, str]] = {}
    if not channels:
        return out
    ex_ch = "|".join(channels)
    url = f"https://mis.twse.com.tw/stock/api/getStockInfo.jsp?ex_ch={ex_ch}&json=1&delay=0"
    headers = {"Referer": "https://mis.twse.com.tw/stock/fibest.jsp", "User-Agent": "Mozilla/5.0"}
    try:
        async with session.get(url, headers=headers, timeout=aiohttp.ClientTimeout(total=8)) as resp:
            if resp.status != 200:
                return out
            data = await resp.json(content_type=None)
            for row in data.get("msgArray", []):
                ch = f"{row.get('ex', '')}_{row.get('ch', '')}"
                prev_s = row.get("y", "-")
                price_s = row.get("z", "-")
                prev = float(prev_s) if prev_s not in ("-", "", None) else 0.0
                if price_s in ("-", "", None):
                    pz = row.get("pz", "-")
                    price = float(pz) if pz not in ("-", "", None) else 0.0
                else:
                    price = float(price_s)
                out[ch] = (price, prev, row.get("n", ""))
    except Exception:
        pass
    return out


def _normalize_spark_points(closes: list[float], max_pts: int = 12) -> list[int]:
    vals = [float(c) for c in closes if c is not None and float(c) > 0]
    if len(vals) < 2:
        return []
    if len(vals) > max_pts:
        step = (len(vals) - 1) / float(max_pts - 1)
        vals = [vals[min(len(vals) - 1, int(round(i * step)))] for i in range(max_pts)]
    mn = min(vals)
    mx = max(vals)
    span = mx - mn
    if span <= 1e-9:
        return [16 for _ in vals]
    return [max(0, min(32, int(round((v - mn) * 32.0 / span)))) for v in vals]


async def fetch_yahoo_chart(session: aiohttp.ClientSession, symbol: str) -> tuple[float, float, list[int]]:
    url = f"https://query1.finance.yahoo.com/v8/finance/chart/{symbol}?range=1mo&interval=1d"
    headers = {"User-Agent": "Mozilla/5.0"}
    try:
        async with session.get(url, headers=headers, timeout=aiohttp.ClientTimeout(total=8)) as resp:
            if resp.status != 200:
                return 0.0, 0.0, []
            data = await resp.json()
            res0 = data["chart"]["result"][0]
            meta = res0["meta"]
            price = float(meta.get("regularMarketPrice") or 0.0)
            prev = float(meta.get("previousClose") or meta.get("chartPreviousClose") or 0.0)
            gmtoffset = int(meta.get("gmtoffset") or 0)
            mkt_time = int(meta.get("regularMarketTime") or 0)
            timestamps = res0.get("timestamp") or []
            closes = res0.get("indicators", {}).get("quote", [{}])[0].get("close", [])
            spark: list[int] = []
            if timestamps and len(timestamps) == len(closes):
                bars = [
                    (int(t), float(c))
                    for t, c in zip(timestamps, closes)
                    if t is not None and c is not None and float(c) > 0
                ]
                spark = _normalize_spark_points([b[1] for b in bars] + ([price] if price > 0 else []))
                if len(bars) >= 2 and price > 0:
                    ex_tz = dt.timezone(dt.timedelta(seconds=gmtoffset))
                    last_bar_date = dt.datetime.fromtimestamp(bars[-1][0], ex_tz).date()
                    mkt_date = dt.datetime.fromtimestamp(mkt_time, ex_tz).date() if mkt_time > 0 else last_bar_date
                    prev = bars[-2][1] if last_bar_date >= mkt_date else bars[-1][1]
            else:
                valid_closes = [float(c) for c in closes if c is not None and float(c) > 0]
                spark = _normalize_spark_points(valid_closes + ([price] if price > 0 else []))
                if len(valid_closes) >= 2 and price > 0:
                    prev = valid_closes[-2] if abs(price - valid_closes[-1]) / price < 0.002 else valid_closes[-1]
            return price, prev, spark
    except Exception:
        return 0.0, 0.0, []


async def fetch_all_stock_pages(now: dt.datetime | None = None) -> list[dict[str, Any]]:
    cur_user = _as_user_tz(now)
    cfg = load_stocks_config()
    pages_cfg = [dict(p) for p in cfg["pages"]]
    use_us_page = is_us_market_or_tw_premarket(cur_user) and isinstance(cfg.get("us_night_page"), dict)
    if use_us_page:
        us_page = dict(cfg["us_night_page"])
        pages_cfg = [us_page if p.get("p") == 3 else p for p in pages_cfg]

    channels = [item["twse"] for page in pages_cfg for item in page["items"] if item.get("twse")]

    async with aiohttp.ClientSession() as session:
        twse_map = await fetch_twse_mis(session, channels)
        yf_tasks = {}
        for page in pages_cfg:
            for item in page["items"]:
                if item.get("yf"):
                    yf_tasks[item["code"]] = asyncio.create_task(fetch_yahoo_chart(session, item["yf"]))
        yf_results = {k: await t for k, t in yf_tasks.items()}

    now_hm = cur_user.strftime("%H:%M")
    is_en = active_locale() == "en-US"
    en_titles = {
        "大盤與核心指數": "Market & Core Indices",
        "大型權值與金融股": "Large-Cap & Financials",
        "全球焦點代表": "Global Tech Leaders",
        "美股與即時匯率": "US Market & Live FX",
    }
    en_notes = {
        "台灣與美股主要指數基準": "TW & US Benchmark Indices",
        "代表性成分股與金融基準": "Leading TW Equities & Financials",
        "追蹤全球大型科技指標": "Global Mega-Cap Tech",
        "美東開盤與台股盤前動態監控": "NYSE/Nasdaq & Pre-Market FX",
    }
    en_names = {
        "加權指數": "TAIEX",
        "元大台灣50": "Yuanta TW50",
        "標普500指數": "S&P 500",
        "那斯達克100": "Nasdaq 100",
        "台積電": "TSMC",
        "鴻海": "Foxconn",
        "聯發科": "MediaTek",
        "富邦金": "Fubon Fin",
        "輝達 AI": "NVIDIA",
        "蘋果": "Apple",
        "微軟": "Microsoft",
        "特斯拉": "Tesla",
        "美元兌台幣": "USD/TWD",
        "台積電ADR": "TSMC ADR",
        "元大高股息": "Yuanta High Div",
        "費城半導體": "PHLX Semi",
    }
    built_pages: list[dict[str, Any]] = []
    for page in pages_cfg:
        rows: list[list[str]] = []
        sparks: list[list[int]] = []
        is_us_slot = use_us_page and page.get("p") == 3
        for item in page["items"]:
            code = item["code"]
            is_idx = code == "TWII"
            is_fx = "/" in code or item.get("yf", "").endswith("=X")
            tw_key = item.get("twse", "")
            price, prev, _ = twse_map.get(tw_key, (0.0, 0.0, "")) if tw_key else (0.0, 0.0, "")
            yp, yprev, yspark = yf_results.get(code, (0.0, 0.0, []))
            if price <= 0 or prev <= 0:
                if yp > 0:
                    price = yp
                if yprev > 0:
                    prev = yprev
            price_str = format_price(price, is_index=is_idx, is_fx=is_fx) if price > 0 else "--"
            wait_lbl = "After Hours" if is_en else "盤後待更新"
            chg_str = format_pct(price, prev) if (price > 0 and prev > 0) else wait_lbl
            raw_disp = clean_stock_display_name(code, item["name"])
            disp_name = en_names.get(raw_disp, raw_disp) if is_en else raw_disp
            rows.append([code, disp_name, price_str, chg_str])
            sparks.append(yspark if isinstance(yspark, list) else [])
        src_tag = "US/FX" if is_us_slot else "TWSE/YF"
        raw_title = page["title"]
        raw_note = page["note"]
        built_pages.append(
            {
                "t": "stock_page",
                "p": page["p"],
                "title": en_titles.get(raw_title, raw_title) if is_en else raw_title,
                "note": en_notes.get(raw_note, raw_note) if is_en else raw_note,
                "ts": f"{now_hm} {src_tag}",
                "items": rows,
                "sparks": sparks,
            }
        )
    return built_pages


def build_time_packet(now: dt.datetime | None = None) -> dict[str, Any]:
    tz_name, _ = active_tz_info()
    loc_code = active_locale()
    cur = _as_user_tz(now)
    off_sec = int(round((cur.utcoffset() or dt.timedelta(0)).total_seconds()))
    # ota_0 expects 0=Sunday .. 6=Saturday, plus exact UTC epoch, POSIX TZ & locale for Tri-Boot sync
    wday_sun0 = (cur.weekday() + 1) % 7
    return {
        "t": "time",
        "epoch": int(cur.timestamp()),
        "tz": iana_to_posix_tz(tz_name, cur),
        "tz_name": tz_name,
        "tz_offset_min": off_sec // 60,
        "lang": loc_code,
        "y": cur.year,
        "m": cur.month,
        "d": cur.day,
        "H": cur.hour,
        "M": cur.minute,
        "S": cur.second,
        "w": wday_sun0,
    }


def load_notice_packet(title: str | None = None, body: str | None = None) -> dict[str, Any]:
    now_hm = now_local().strftime("%m/%d %H:%M")
    is_en = active_locale() == "en-US"
    _, tz_obj = active_tz_info()
    default_hdr = "Pi Notice" if is_en else "樹莓派通知"
    latest_hdr = "Latest Notice" if is_en else "最新通知"
    if title or body:
        return {"t": "notice", "title": (title or default_hdr)[:40], "ts": now_hm, "body": (body or "")[:280]}
    if NOTICE_FILE.exists():
        txt = NOTICE_FILE.read_text(encoding="utf-8").strip()
        if txt:
            if txt.startswith("{"):
                try:
                    data = json.loads(txt)
                    t_val = str(data.get("title") or latest_hdr).strip()[:40]
                    ts_val = str(data.get("ts") or now_hm).strip()[:20]
                    b_val = str(data.get("body") or "").strip()[:280]
                    if t_val or b_val:
                        return {"t": "notice", "title": t_val or latest_hdr, "ts": ts_val, "body": b_val or t_val}
                except Exception:
                    pass
            lines = txt.splitlines()
            ts_val = dt.datetime.fromtimestamp(NOTICE_FILE.stat().st_mtime, tz_obj).strftime("%m/%d %H:%M")
            return {
                "t": "notice",
                "title": lines[0][:40],
                "ts": ts_val,
                "body": "\n".join(lines[1:])[:280] if len(lines) > 1 else lines[0][:280],
            }
    if is_en:
        return {
            "t": "notice",
            "title": "System Standby",
            "ts": now_hm,
            "body": "Wi-Fi off for battery saving; clock & TW/US quotes synced via Raspberry Pi BLE.",
        }
    return {
        "t": "notice",
        "title": "系統整合待命",
        "ts": now_hm,
        "body": "Wi-Fi 已關閉省電；台美股分頁與時間已由樹莓派 BLE 同步。",
    }


def _atomic_write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_text(text, encoding="utf-8")
    tmp.replace(path)


def save_notice_packet(title: str, body: str) -> dict[str, Any]:
    now_hm = now_local().strftime("%m/%d %H:%M")
    clean_title = (title or "Home Assistant 通知").strip()[:40]
    clean_body = (body or clean_title).strip()[:280]
    pkt = {"t": "notice", "title": clean_title, "ts": now_hm, "body": clean_body}
    if NOTICE_FILE.suffix.lower() == ".json":
        _atomic_write_text(NOTICE_FILE, json.dumps(pkt, ensure_ascii=False, indent=2))
    else:
        _atomic_write_text(NOTICE_FILE, f"{clean_title}\n{clean_body}\n")
    return pkt


def read_control_state() -> dict[str, Any]:
    base = {
        "target_page": 0,
        "target_page_seq": 0,
        "stocks_rev": 0,
        "prefs_rev": 0,
        "sleep_img_rev": 0,
        "sleep_mode": "calendar",
        "clock_view": 0,
        "day_include_clock": False,
        "home_panel_lock": False,
        "power_profile": USER_POWER_PROFILE,
        "flip_180": False,
        "rot_mode": 0,
        "buzzer_enabled": True,
        "vad_auto_stop": USER_VAD_AUTO_STOP,
        "schedule_enabled": USER_SCHEDULE_ENABLED,
        "rotate_sec": 20,
        "locale": USER_LOCALE,
        "timezone": USER_TZ_NAME,
        "updated_at": "",
    }
    if CONTROL_FILE.exists():
        try:
            loaded = json.loads(CONTROL_FILE.read_text(encoding="utf-8"))
            if isinstance(loaded, dict):
                base.update(loaded)
        except Exception:
            pass
    return base


def load_recent_memos(limit: int = 50) -> list[dict[str, Any]]:
    if not MEMOS_FILE.exists():
        return []
    try:
        data = json.loads(MEMOS_FILE.read_text(encoding="utf-8"))
        if isinstance(data, list):
            return [m for m in data if isinstance(m, dict)][:limit]
    except Exception:
        pass
    return []


def append_memo_entry(entry: dict[str, Any], limit: int = 50) -> list[dict[str, Any]]:
    items = load_recent_memos(limit=limit)
    entry_id = str(entry.get("id") or "")
    if entry_id:
        items = [m for m in items if str(m.get("id") or "") != entry_id]
    items.insert(0, entry)
    items = items[:limit]
    _atomic_write_text(MEMOS_FILE, json.dumps(items, ensure_ascii=False, indent=2))
    return items


def update_memo_entry(entry_id: str, title: str | None = None, body: str | None = None) -> tuple[bool, list[dict[str, Any]]]:
    items = load_recent_memos(limit=50)
    updated = False
    for m in items:
        if str(m.get("id") or "") == entry_id:
            if title is not None:
                m["title"] = str(title).strip()[:60]
            if body is not None:
                clean_b = str(body).strip()[:320]
                m["summary_short"] = clean_b
                m["summary"] = clean_b
            updated = True
            break
    if updated:
        _atomic_write_text(MEMOS_FILE, json.dumps(items, ensure_ascii=False, indent=2))
    return updated, items


def delete_memo_entry(entry_id: str) -> list[dict[str, Any]]:
    items = [m for m in load_recent_memos(limit=50) if str(m.get("id") or "") != entry_id]
    _atomic_write_text(MEMOS_FILE, json.dumps(items, ensure_ascii=False, indent=2))
    return items


def load_agenda_items(limit: int = 5) -> list[dict[str, str]]:
    if not AGENDA_FILE.exists():
        return []
    try:
        data = json.loads(AGENDA_FILE.read_text(encoding="utf-8"))
        raw = data.get("items", []) if isinstance(data, dict) else (data if isinstance(data, list) else [])
        out: list[dict[str, str]] = []
        for it in raw:
            if not isinstance(it, dict):
                continue
            s = str(it.get("s") or it.get("title") or "").strip()[:64]
            t = str(it.get("t") or it.get("time") or "").strip()[:14]
            if s:
                out.append({"t": t, "s": s})
            if len(out) >= limit:
                break
        return out
    except Exception:
        return []


def save_agenda_items(items: list[dict[str, Any]], limit: int = 5) -> list[dict[str, str]]:
    clean: list[dict[str, str]] = []
    for it in items:
        if not isinstance(it, dict):
            continue
        s = str(it.get("s") or it.get("title") or "").strip()[:64]
        t = str(it.get("t") or it.get("time") or "").strip()[:14]
        if s:
            clean.append({"t": t, "s": s})
        if len(clean) >= limit:
            break
    _atomic_write_text(
        AGENDA_FILE,
        json.dumps({"updated_at": now_local().isoformat(timespec="seconds"), "items": clean}, ensure_ascii=False, indent=2),
    )
    return clean


async def fetch_ha_agenda(now: dt.datetime | None = None, limit: int = 5) -> list[dict[str, str]]:
    """Optional live pull from Home Assistant calendar/todo entities; falls back to locally saved agenda."""
    local_items = load_agenda_items(limit=limit)
    if not HA_URL or not HA_TOKEN or (not HA_CALENDAR_ENTITY and not HA_TODO_ENTITY):
        return local_items
    cur = _as_user_tz(now)
    headers = {"Authorization": f"Bearer {HA_TOKEN}", "Content-Type": "application/json"}
    merged: list[dict[str, str]] = []
    try:
        timeout = aiohttp.ClientTimeout(total=6)
        async with aiohttp.ClientSession(timeout=timeout) as session:
            if HA_CALENDAR_ENTITY:
                start_iso = cur.replace(hour=0, minute=0, second=0, microsecond=0).isoformat()
                end_iso = cur.replace(hour=23, minute=59, second=59, microsecond=0).isoformat()
                url = f"{HA_URL}/api/calendars/{HA_CALENDAR_ENTITY}"
                async with session.get(url, params={"start": start_iso, "end": end_iso}, headers=headers) as resp:
                    if resp.status == 200:
                        evs = await resp.json()
                        if isinstance(evs, list):
                            for ev in evs:
                                summary = str(ev.get("summary") or "").strip()[:64]
                                st = ev.get("start") or {}
                                dt_str = str(st.get("dateTime") or "") if isinstance(st, dict) else ""
                                hhmm = dt_str[11:16] if len(dt_str) >= 16 else ""
                                if summary:
                                    merged.append({"t": hhmm, "s": summary})
            if HA_TODO_ENTITY and len(merged) < limit:
                url = f"{HA_URL}/api/services/todo/get_items?return_response=true"
                payload = {"entity_id": HA_TODO_ENTITY, "status": "needs_action"}
                async with session.post(url, json=payload, headers=headers) as resp:
                    if resp.status == 200:
                        body = await resp.json()
                        svc = body.get("service_response", body) if isinstance(body, dict) else {}
                        ent = svc.get(HA_TODO_ENTITY, {}) if isinstance(svc, dict) else {}
                        for td in ent.get("items", []) if isinstance(ent, dict) else []:
                            summary = str(td.get("summary") or "").strip()[:64]
                            if summary:
                                merged.append({"t": "", "s": summary})
    except Exception:
        return local_items
    if merged:
        return save_agenda_items(merged, limit=limit)
    return local_items


_FIXED_TW_SOLAR_HOLIDAYS: dict[tuple[int, int], str] = {
    (1, 1): "元旦",
    (2, 28): "和平紀念日",
    (4, 4): "兒童節",
    (4, 5): "清明節",
    (5, 1): "勞動節",
    (10, 10): "國慶日",
}


async def _load_year_holidays(year: int) -> dict[str, str]:
    """Load/cache Taiwan named national holidays {'YYYYMMDD': label} for `year` (fetches once/year)."""
    cache_path = HOLIDAY_CACHE_DIR / f"sticky_holidays_{year}.json"
    if cache_path.is_file():
        try:
            loaded = json.loads(cache_path.read_text(encoding="utf-8"))
            if isinstance(loaded, dict):
                return {str(k): str(v) for k, v in loaded.items()}
        except Exception:
            pass

    parsed: dict[str, str] = {}
    url = HOLIDAY_URL_TEMPLATE.format(year=year)
    if url and "${" not in url:
        try:
            timeout = aiohttp.ClientTimeout(total=8)
            async with aiohttp.ClientSession(timeout=timeout) as session:
                async with session.get(url) as resp:
                    if resp.status == 200:
                        raw = await resp.json(content_type=None)
                        if isinstance(raw, list):
                            for row in raw:
                                if not isinstance(row, dict):
                                    continue
                                if not row.get("isHoliday"):
                                    continue
                                desc = str(row.get("description") or "").strip()
                                dstr = str(row.get("date") or "").strip()
                                if desc and len(dstr) == 8 and dstr.isdigit():
                                    parsed[dstr] = desc[:18]
        except Exception:
            pass

    if parsed:
        try:
            _atomic_write_text(cache_path, json.dumps(parsed, ensure_ascii=False, indent=2))
        except Exception:
            pass
        return parsed

    # Offline fallback: fixed Taiwan statutory solar holidays
    return {f"{year:04d}{m:02d}{d:02d}": lbl for (m, d), lbl in _FIXED_TW_SOLAR_HOLIDAYS.items()}


async def fetch_daily_weather(now: dt.datetime | None = None, force: bool = False) -> dict[str, Any]:
    """Fetch & cache local live + 3-slot forecast weather from Open-Meteo (free, no key) for up to 30m."""
    cur = _as_user_tz(now)
    now_ep = int(cur.timestamp())
    if not force and WEATHER_CACHE_FILE.is_file():
        try:
            cached = json.loads(WEATHER_CACHE_FILE.read_text(encoding="utf-8"))
            if (
                isinstance(cached, dict)
                and (now_ep - int(cached.get("weather_ts", 0))) < 1800
                and "weather_slots" in cached
            ):
                return cached
        except Exception:
            pass

    url = (
        f"https://api.open-meteo.com/v1/forecast?latitude={USER_LAT:.4f}&longitude={USER_LON:.4f}"
        "&current=temperature_2m,weather_code"
        "&hourly=temperature_2m,precipitation_probability,weather_code"
        "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
        "&timezone=auto&forecast_days=2"
    )
    try:
        timeout = aiohttp.ClientTimeout(total=8)
        async with aiohttp.ClientSession(timeout=timeout) as session:
            async with session.get(url) as resp:
                if resp.status == 200:
                    data = await resp.json()
                    daily = data.get("daily") or {}
                    codes = daily.get("weather_code") or []
                    tmins = daily.get("temperature_2m_min") or []
                    tmaxs = daily.get("temperature_2m_max") or []
                    pops = daily.get("precipitation_probability_max") or [0]
                    cur_blk = data.get("current") or {}
                    hourly = data.get("hourly") or {}
                    h_times = hourly.get("time") or []
                    h_temps = hourly.get("temperature_2m") or []
                    h_pops = hourly.get("precipitation_probability") or []
                    h_codes = hourly.get("weather_code") or []

                    cur_key = cur.strftime("%Y-%m-%dT%H:00")
                    idx_now = 0
                    for idx, t_str in enumerate(h_times):
                        if str(t_str) >= cur_key:
                            idx_now = idx
                            break

                    cur_pop = (
                        max(0, min(100, int(h_pops[idx_now] or 0)))
                        if idx_now < len(h_pops)
                        else max(0, min(100, int(pops[0] or 0)))
                    )
                    cur_temp = cur_blk.get("temperature_2m")
                    if cur_temp is None and idx_now < len(h_temps):
                        cur_temp = h_temps[idx_now]
                    cur_code = cur_blk.get("weather_code")
                    if cur_code is None and idx_now < len(h_codes):
                        cur_code = h_codes[idx_now]

                    slots: list[dict[str, int]] = []
                    for step in (3, 6, 9):
                        si = idx_now + step
                        if si < min(len(h_times), len(h_temps), len(h_codes)):
                            t_str = str(h_times[si])
                            hh = int(t_str[11:13]) if len(t_str) >= 13 and t_str[11:13].isdigit() else ((cur.hour + step) % 24)
                            spop = max(0, min(100, int((h_pops[si] if si < len(h_pops) else 0) or 0)))
                            slots.append(
                                {
                                    "h": hh,
                                    "t": int(round(float(h_temps[si]))),
                                    "pop": spop,
                                    "code": int(h_codes[si]),
                                }
                            )

                    if codes and tmins and tmaxs:
                        d_code = int(codes[0])
                        out = {
                            "weather_ts": now_ep,
                            "weather_code": d_code,
                            "weather_tmin": round(float(tmins[0]), 1),
                            "weather_tmax": round(float(tmaxs[0]), 1),
                            "weather_pop": max(0, min(100, int(pops[0] or 0))),
                            "weather_cur_temp": round(float(cur_temp), 1) if cur_temp is not None else round(float(tmaxs[0]), 1),
                            "weather_cur_code": int(cur_code) if cur_code is not None else d_code,
                            "weather_cur_pop": cur_pop,
                            "weather_slots": slots,
                        }
                        _atomic_write_text(WEATHER_CACHE_FILE, json.dumps(out, ensure_ascii=False, separators=(",", ":")))
                        return out
    except Exception:
        pass

    if WEATHER_CACHE_FILE.is_file():
        try:
            cached = json.loads(WEATHER_CACHE_FILE.read_text(encoding="utf-8"))
            if isinstance(cached, dict):
                return cached
        except Exception:
            pass
    return {}


async def build_env_packet(now: dt.datetime | None = None, force_weather: bool = False) -> dict[str, Any]:
    cur = _as_user_tz(now)
    hol_map = await _load_year_holidays(cur.year)
    ym_prefix = f"{cur.year:04d}{cur.month:02d}"
    mask = 0
    for dstr in hol_map:
        if dstr.startswith(ym_prefix) and len(dstr) == 8:
            day = int(dstr[6:8])
            if 1 <= day <= 31:
                mask |= 1 << (day - 1)
    today_key = f"{cur.year:04d}{cur.month:02d}{cur.day:02d}"
    today_lbl = hol_map.get(today_key, "")
    weather = await fetch_daily_weather(cur, force=force_weather)
    pkt: dict[str, Any] = {
        "t": "env",
        "lat": round(USER_LAT, 4),
        "lon": round(USER_LON, 4),
        "holiday_ym": cur.year * 100 + cur.month,
        "holiday_mask": mask,
        "holiday_day": cur.day if today_lbl else 0,
        "holiday_label": today_lbl,
    }
    pkt.update(weather)
    return pkt


DEFAULT_SCHEDULE_SLOTS: list[dict[str, Any]] = [
    {"id": "morning_clock", "start": "07:30", "end": "08:54", "page": 0},
    {"id": "tw_market", "start": "08:55", "end": "13:37", "page": 1},
    {"id": "afternoon_clock", "start": "13:38", "end": "21:29", "page": 0},
    {"id": "us_night", "start": "21:30", "end": "23:59", "page": 3},
    {"id": "us_late", "start": "00:00", "end": "05:00", "page": 3},
]


def resolve_scheduled_page(now: dt.datetime | None = None, ctrl: dict[str, Any] | None = None) -> tuple[str, int] | None:
    """Evaluate Pi time-slot playlist schedule; returns (slot_id, page) or None if disabled."""
    c = ctrl if ctrl is not None else read_control_state()
    if not bool(c.get("schedule_enabled", USER_SCHEDULE_ENABLED)):
        return None
    cur = _as_user_tz(now)
    hm = cur.strftime("%H:%M")
    slots = c.get("schedule_slots") if isinstance(c.get("schedule_slots"), list) else DEFAULT_SCHEDULE_SLOTS
    for sl in slots:
        if not isinstance(sl, dict):
            continue
        st = str(sl.get("start") or "")
        en = str(sl.get("end") or "")
        if st and en and st <= hm <= en:
            p = max(0, min(3, int(sl.get("page", 0))))
            return str(sl.get("id") or f"{st}-{en}"), p
    return None


def write_control_state(patch: dict[str, Any]) -> dict[str, Any]:
    cur = read_control_state()
    cur.update(patch)
    cur["updated_at"] = now_local().isoformat(timespec="seconds")
    _atomic_write_text(CONTROL_FILE, json.dumps(cur, ensure_ascii=False, indent=2))
    return cur


def bump_control_stocks_rev() -> dict[str, Any]:
    cur = read_control_state()
    return write_control_state({"stocks_rev": int(cur.get("stocks_rev", 0)) + 1})


def load_stocks_config() -> dict[str, Any]:
    if STOCKS_CONFIG.is_file():
        return json.loads(STOCKS_CONFIG.read_text(encoding="utf-8"))
    if STOCKS_EXAMPLE_CONFIG.is_file():
        return json.loads(STOCKS_EXAMPLE_CONFIG.read_text(encoding="utf-8"))
    raise FileNotFoundError(f"Missing both {STOCKS_CONFIG} and {STOCKS_EXAMPLE_CONFIG}")


def save_stocks_config(cfg: dict[str, Any]) -> None:
    _atomic_write_text(STOCKS_CONFIG, json.dumps(cfg, ensure_ascii=False, indent=2) + "\n")


async def resolve_stock_spec(code: str, name: str = "", market: str = "auto") -> dict[str, str]:
    """Resolve ticker code into {code, name, twse, yf}, checking local presets then TWSE/Yahoo."""
    clean_code = code.strip().upper()
    clean_name = name.strip()
    if not clean_code:
        raise ValueError("stock code cannot be empty")

    cfg = load_stocks_config()
    candidates: list[dict[str, Any]] = []
    for p in cfg.get("pages", []):
        candidates.extend(p.get("items", []))
    if isinstance(cfg.get("us_night_page"), dict):
        candidates.extend(cfg["us_night_page"].get("items", []))
    candidates.extend(cfg.get("alternatives", []))

    for item in candidates:
        if str(item.get("code", "")).upper() == clean_code:
            return {
                "code": str(item["code"]),
                "name": clean_name or str(item.get("name") or clean_code),
                "twse": str(item.get("twse") or ""),
                "yf": str(item.get("yf") or clean_code),
            }

    if clean_code == "USD/TWD":
        return {"code": "USD/TWD", "name": clean_name or "美元兌台幣", "twse": "", "yf": "TWD=X"}

    is_tw = market in ("tse", "otc") or (clean_code[0].isdigit() and 4 <= len(clean_code) <= 6)
    if is_tw:
        probes = [f"{market}_{clean_code}.tw"] if market in ("tse", "otc") else [f"tse_{clean_code}.tw", f"otc_{clean_code}.tw"]
        async with aiohttp.ClientSession() as session:
            tw_res = await fetch_twse_mis(session, probes)
            for ch in probes:
                price, prev, tw_name = tw_res.get(ch, (0.0, 0.0, ""))
                if tw_name or price > 0 or prev > 0:
                    yf_sfx = ".TWO" if ch.startswith("otc_") else ".TW"
                    return {
                        "code": clean_code,
                        "name": clean_name or tw_name or clean_code,
                        "twse": ch,
                        "yf": f"{clean_code}{yf_sfx}",
                    }
        prefix = "otc" if market == "otc" else "tse"
        yf_sfx = ".TWO" if prefix == "otc" else ".TW"
        return {"code": clean_code, "name": clean_name or clean_code, "twse": f"{prefix}_{clean_code}.tw", "yf": f"{clean_code}{yf_sfx}"}

    return {"code": clean_code, "name": clean_name or clean_code, "twse": "", "yf": clean_code}


async def probe_stock_quote(code: str, name: str = "", market: str = "auto") -> dict[str, Any]:
    """Resolve ticker and fetch a single live quote immediately for UI verification."""
    spec = await resolve_stock_spec(code, name=name, market=market)
    is_idx = spec["code"] == "TWII"
    is_fx = "/" in spec["code"] or spec.get("yf", "").endswith("=X")
    price, prev = 0.0, 0.0
    async with aiohttp.ClientSession() as session:
        if spec.get("twse"):
            tw_map = await fetch_twse_mis(session, [spec["twse"]])
            price, prev, _ = tw_map.get(spec["twse"], (0.0, 0.0, ""))
        if price <= 0 or prev <= 0:
            yp, yprev = await fetch_yahoo_chart(session, spec["yf"])
            if yp > 0:
                price = yp
            if yprev > 0:
                prev = yprev
    return {
        "ok": price > 0,
        "spec": spec,
        "price": format_price(price, is_index=is_idx, is_fx=is_fx) if price > 0 else "--",
        "change": format_pct(price, prev) if (price > 0 and prev > 0) else "--",
    }


async def update_stock_slot(
    page_num: int, slot_num: int, code: str, name: str = "", market: str = "auto"
) -> dict[str, Any]:
    if page_num not in (1, 2, 3, 4):
        raise ValueError("page must be 1..3 or 4 (us_night_page)")
    if slot_num not in (1, 2, 3, 4):
        raise ValueError("slot must be 1..4")

    spec = await resolve_stock_spec(code, name=name, market=market)
    cfg = load_stocks_config()
    if page_num == 4:
        target_page = cfg.get("us_night_page") if isinstance(cfg.get("us_night_page"), dict) else None
    else:
        target_page = next((p for p in cfg.get("pages", []) if int(p.get("p", 0)) == page_num), None)
    if target_page is None or len(target_page.get("items", [])) < slot_num:
        raise ValueError(f"page {page_num} slot {slot_num} not found in stocks.json")

    target_page["items"][slot_num - 1] = spec
    save_stocks_config(cfg)
    ctrl = bump_control_stocks_rev()
    snap = await get_sync_snapshot(force=True)
    return {"ok": True, "updated": spec, "page": page_num, "slot": slot_num, "control": ctrl, "snapshot": snap}


def write_sync_cache(pages: list[dict[str, Any]], fetched_at: dt.datetime | None = None) -> None:
    ts = _as_user_tz(fetched_at)
    tz_name, _ = active_tz_info()
    payload = {
        "fetched_at": ts.isoformat(),
        "locale": active_locale(),
        "timezone": tz_name,
        "in_market": is_tw_market_hours(ts),
        "us_session": is_us_market_or_tw_premarket(ts),
        "pages": pages,
    }
    tmp = SYNC_CACHE_FILE.with_suffix(".tmp")
    SYNC_CACHE_FILE.parent.mkdir(parents=True, exist_ok=True)
    tmp.write_text(json.dumps(payload, ensure_ascii=False), encoding="utf-8")
    tmp.replace(SYNC_CACHE_FILE)


def read_sync_cache() -> tuple[dt.datetime | None, list[dict[str, Any]] | None, bool | None]:
    if not SYNC_CACHE_FILE.exists():
        return None, None, None
    try:
        data = json.loads(SYNC_CACHE_FILE.read_text(encoding="utf-8"))
        if data.get("locale") and data.get("locale") != active_locale():
            return None, None, None
        tz_name, tz_obj = active_tz_info()
        if data.get("timezone") and data.get("timezone") != tz_name:
            return None, None, None
        fetched_at = dt.datetime.fromisoformat(data["fetched_at"])
        if fetched_at.tzinfo is None:
            fetched_at = fetched_at.replace(tzinfo=tz_obj)
        pages = data.get("pages")
        us_session = data.get("us_session")
        if isinstance(pages, list) and len(pages) == 3:
            return fetched_at, pages, us_session if isinstance(us_session, bool) else None
    except Exception:
        pass
    return None, None, None


def is_cache_fresh(
    fetched_at: dt.datetime | None, now: dt.datetime, cached_us_session: bool | None = None
) -> bool:
    if fetched_at is None:
        return False
    cur_tw = _as_taipei(now)
    f_tw = _as_taipei(fetched_at)
    cur_us = is_us_market_or_tw_premarket(cur_tw)
    if cached_us_session is not None and cached_us_session != cur_us:
        return False
    age = (cur_tw - f_tw).total_seconds()
    if is_tw_market_hours(cur_tw):
        return age < 180
    if cur_us:
        return age < 300
    # Weekday post-close in Taipei: require at least one post-13:38 fetch covering final 13:35 settlement
    if cur_tw.weekday() < 5 and cur_tw.time() >= dt.time(13, 38):
        return f_tw.date() == cur_tw.date() and f_tw.time() >= dt.time(13, 38)
    return age < 86400


def summarize_pages_health(pages: list[dict[str, Any]]) -> tuple[bool, int, int, str]:
    total = 0
    live = 0
    for pg in pages:
        for row in pg.get("items", []):
            total += 1
            if len(row) >= 3 and str(row[2]) not in ("", "--"):
                live += 1
    ok = (total > 0 and live > 0)
    if total == 0:
        status = "Empty"
    elif live == total:
        status = f"OK ({live}/{total})"
    elif live > 0:
        status = f"Partial ({live}/{total})"
    else:
        status = f"Fetch Failed (0/{total})"
    return ok, live, total, status


async def get_sync_snapshot(force: bool = False) -> dict[str, Any]:
    now = now_local()
    tz_name, _ = active_tz_info()
    loc_code = active_locale()
    ctrl = read_control_state()
    fetched_at, pages, cached_us = read_sync_cache()
    if force or pages is None or not is_cache_fresh(fetched_at, now, cached_us):
        pages = await fetch_all_stock_pages(now)
        write_sync_cache(pages, now)
        fetched_at = now
    fetch_ok, live_cnt, total_cnt, fetch_status = summarize_pages_health(pages)
    compact_memos = [
        {
            "id": str(m.get("id") or ""),
            "ts": str(m.get("ts") or "")[:20],
            "title": str(m.get("title") or "")[:48],
            "body": str(m.get("summary_short") or m.get("summary") or m.get("transcript") or "")[:280],
            "source": str(m.get("source") or "memo"),
        }
        for m in load_recent_memos(limit=5)
    ]
    env_pkt = await build_env_packet(now, force_weather=force)
    agenda_items = await fetch_ha_agenda(now, limit=5)
    return {
        "ok": True,
        "fetch_ok": fetch_ok,
        "live_count": live_cnt,
        "total_count": total_cnt,
        "fetch_status": fetch_status,
        "locale": loc_code,
        "timezone": tz_name,
        "in_market": is_tw_market_hours(now),
        "us_session": is_us_market_or_tw_premarket(now),
        "close_freeze": is_tw_close_freeze_window(now),
        "cached_at": _as_user_tz(fetched_at).isoformat() if fetched_at else now.isoformat(),
        "time": build_time_packet(now),
        "env": env_pkt,
        "agenda": agenda_items,
        "prefs": {
            "sleep_mode": str(ctrl.get("sleep_mode") or "calendar"),
            "clock_view": int(ctrl.get("clock_view", 0)),
            "power_profile": normalize_power_profile(ctrl.get("power_profile"), USER_POWER_PROFILE),
            "flip_180": bool(ctrl.get("flip_180", False)),
            "rot_mode": int(ctrl.get("rot_mode", 4 if ctrl.get("flip_180", False) else 0)),
            "buzzer_enabled": bool(ctrl.get("buzzer_enabled", True)),
            "vad_auto_stop": bool(ctrl.get("vad_auto_stop", USER_VAD_AUTO_STOP)),
            "day_include_clock": bool(ctrl.get("day_include_clock", False)),
            "home_panel_lock": bool(ctrl.get("home_panel_lock", False)),
            "rotate_sec": int(ctrl.get("rotate_sec", 20)),
            "prefs_rev": int(ctrl.get("prefs_rev", 0)),
            "sleep_img_rev": int(ctrl.get("sleep_img_rev", 0)),
        },
        "pages": pages,
        "notice": load_notice_packet(),
        "memos": compact_memos,
    }


async def get_ha_state(force: bool = False) -> dict[str, Any]:
    snap = await get_sync_snapshot(force=force)
    cfg = load_stocks_config()
    ctrl = read_control_state()
    memos = load_recent_memos(limit=10)
    return {
        "ok": True,
        "fetch_ok": snap["fetch_ok"],
        "fetch_status": snap["fetch_status"],
        "live_count": snap["live_count"],
        "total_count": snap["total_count"],
        "locale": snap["locale"],
        "timezone": snap["timezone"],
        "cached_at": snap["cached_at"],
        "in_market": snap["in_market"],
        "us_session": snap["us_session"],
        "close_freeze": snap["close_freeze"],
        "env": snap["env"],
        "agenda": snap["agenda"],
        "pages": snap["pages"],
        "notice": snap["notice"],
        "recent_memos": memos,
        "control": ctrl,
        "stocks_config": cfg.get("pages", []),
        "us_night_page": cfg.get("us_night_page", {}),
        "alternatives": cfg.get("alternatives", []),
    }
