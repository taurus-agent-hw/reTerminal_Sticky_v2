#!/usr/bin/env python3
"""OpenClaw + Gemini + Nextcloud webhook server & Burst Wi-Fi sync endpoint for Sticky Tri-Boot."""

from __future__ import annotations

import asyncio
import base64
import datetime as dt
import hashlib
import hmac
import io
import json
import os
import re
import subprocess
import sys
import time
from collections import OrderedDict
from pathlib import Path
from typing import Any

import aiohttp
from aiohttp import web
from PIL import Image

from sticky_stock_feed import (
    ENV_PATH,
    SLEEP_BIN_FILE,
    WEATHER_CACHE_FILE,
    active_locale,
    active_tz_info,
    append_memo_entry,
    append_metric_event,
    bump_control_stocks_rev,
    clean_env_val,
    delete_memo_entry,
    get_ha_state,
    get_sync_snapshot,
    load_env,
    load_recent_memos,
    load_stocks_config,
    normalize_locale,
    normalize_power_profile,
    now_local,
    probe_stock_quote,
    read_control_state,
    save_agenda_items,
    save_notice_packet,
    summarize_metrics,
    update_memo_entry,
    update_stock_slot,
    write_control_state,
)
from sticky_studio_html import STUDIO_HTML

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts"))
import set_sleep_image as sleep_img_lib  # type: ignore


def collect_gemini_keys(env: dict[str, str]) -> list[str]:
    keys: list[str] = []
    for raw in [
        clean_env_val("GEMINI_API_KEY", "", env),
        clean_env_val("GEMINI_API_KEYS", "", env),
    ]:
        for item in raw.split(","):
            k = item.strip()
            if k and k not in keys:
                keys.append(k)
    return keys


def safe_slug(name: str, fallback: str = "未分類書摘") -> str:
    cleaned = re.sub(r'[\\/:*?"<>|\r\n\t]+', "_", (name or "").strip())
    cleaned = re.sub(r"\s+", " ", cleaned).strip(" ._")
    return cleaned[:80] or fallback


def normalize_meta(meta: dict[str, Any]) -> dict[str, Any]:
    """Normalize Tri-Boot v2.1+ metadata fields alongside quick voice memos."""
    chapter = meta.get("chapter_title") or meta.get("chapter") or ""
    prog = meta.get("reading_progress_pct")
    if prog is None:
        prog = meta.get("progress_percent", 0)
    dur = meta.get("duration_sec")
    if dur is None:
        dur = meta.get("recorded_seconds", 0.0)
    raw_text = meta.get("current_page_text")
    has_text_layer = raw_text is not None
    excerpt = str(raw_text).strip() if has_text_layer else ""
    book_title = str(meta.get("book_title") or "").strip()
    book_file = str(meta.get("book_file") or "").strip()
    raw_type = str(meta.get("note_type") or "").strip().lower()
    note_type = "memo" if (raw_type == "memo" or (not raw_type and not book_title and not book_file)) else "reading"
    return {
        "note_id": str(meta.get("note_id") or ""),
        "note_type": note_type,
        "recorded_at": str(meta.get("recorded_at") or ""),
        "book_file": book_file,
        "book_title": book_title,
        "chapter_title": str(chapter),
        "page": meta.get("page", "?"),
        "total_pages": meta.get("total_pages", "?"),
        "reading_progress_pct": prog,
        "duration_sec": float(dur or 0.0),
        "has_text_layer": has_text_layer,
        "current_page_text": excerpt,
    }


def make_short_summary(summary: str | None, transcript: str | None) -> str:
    src = (summary or transcript or "").strip()
    if not src:
        return ""
    compact = re.sub(r"[#*>`_\-]+", " ", src)
    compact = re.sub(r"\s+", " ", compact).strip()
    return compact[:160]


async def call_gemini_audio(
    session: aiohttp.ClientSession,
    keys: list[str],
    wav_bytes: bytes,
    norm_meta: dict[str, Any],
) -> tuple[str | None, str | None, str | None, str]:
    """Send WAV + metadata to Gemini for TC transcription, title, and insight/memo."""
    if not keys:
        return None, None, None, "no GEMINI_API_KEY configured"

    b64_audio = base64.b64encode(wav_bytes).decode("ascii")
    is_en = active_locale() == "en-US"
    is_memo = norm_meta.get("note_type") == "memo"
    if is_memo:
        if is_en:
            prompt = (
                "Act as a concise personal voice-memo assistant in **English**.\n"
                "Return a pure JSON object (no markdown code fences):\n"
                '{"title": "short 3-8 word memo title", '
                '"transcript": "cleaned verbatim transcript with punctuation", '
                '"summary": "concise bullet action items / key memo summary (<=120 chars)"}\n'
            )
        else:
            prompt = (
                "請你扮演使用者的個人語音備忘錄秘書，以**繁體中文（台灣用語）**整理這段語音備忘。\n"
                "請回傳純 JSON 物件（不要 markdown code fence），格式為：\n"
                '{"title": "不超過16字的簡潔備忘主旨標題", '
                '"transcript": "語音逐字稿（修正同音錯字並補上標點）", '
                '"summary": "精煉重點摘要或待辦提醒事項（120字內）"}\n'
            )
    elif is_en:
        page_ctx = (
            norm_meta["current_page_text"]
            if norm_meta["has_text_layer"] and norm_meta["current_page_text"]
            else "(Bitmap/scanned page without embedded text layer; focus on the spoken audio.)"
        )
        prompt = (
            "Act as a concise reading research assistant in **English**.\n"
            "Return a pure JSON object (no markdown code fences) in the format:\n"
            '{"title": "short note heading", '
            '"transcript": "cleaned verbatim transcript with punctuation", '
            '"summary": "2-4 bullet insights linking the spoken note to the book page"}\n\n'
            f"Book Title: {norm_meta['book_title']}\n"
            f"Chapter: {norm_meta['chapter_title']}\n"
            f"Page: {norm_meta['page']}/{norm_meta['total_pages']} ({norm_meta['reading_progress_pct']}%)\n"
            f"Page Excerpt:\n{page_ctx}\n"
        )
    else:
        page_ctx = (
            norm_meta["current_page_text"]
            if norm_meta["has_text_layer"] and norm_meta["current_page_text"]
            else "（本頁為純圖文書或無內嵌文字層，請專注整理口述內容）"
        )
        prompt = (
            "請你扮演使用者的閱讀研究助理，以**繁體中文（台灣用語）**處理這段閱讀當下的語音筆記。\n"
            "請回傳純 JSON 物件（不要 markdown code fence），格式為：\n"
            '{"title": "不超過16字的書摘標題", '
            '"transcript": "語音逐字稿（修正同音錯字並補上標點）", '
            '"summary": "精煉重點整理與書頁內容的關聯分析（2~4 點條列）"}\n\n'
            f"書籍標題：{norm_meta['book_title']}\n"
            f"章節：{norm_meta['chapter_title']}\n"
            f"頁碼：{norm_meta['page']}/{norm_meta['total_pages']}（進度 {norm_meta['reading_progress_pct']}%）\n"
            f"當頁內文摘錄：\n{page_ctx}\n"
        )
    payload = {
        "contents": [
            {
                "parts": [
                    {"text": prompt},
                    {"inline_data": {"mime_type": "audio/wav", "data": b64_audio}},
                ]
            }
        ],
        "generationConfig": {
            "temperature": 0.2,
            "responseMimeType": "application/json",
            "thinkingConfig": {"thinkingBudget": 0},
        },
    }

    url = "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.5-flash:generateContent"
    last_err = "unknown"
    for key in keys:
        headers = {"x-goog-api-key": key, "Content-Type": "application/json"}
        try:
            async with session.post(url, json=payload, headers=headers, timeout=aiohttp.ClientTimeout(total=22)) as resp:
                txt = await resp.text()
                if resp.status == 200:
                    data = json.loads(txt)
                    cand = data["candidates"][0]["content"]["parts"][0]["text"].strip()
                    cleaned = re.sub(r"^```(?:json)?\s*|\s*```$", "", cand, flags=re.S).strip()
                    try:
                        parsed = json.loads(cleaned)
                        return parsed.get("title", ""), parsed.get("transcript", ""), parsed.get("summary", ""), "ok"
                    except Exception:
                        return "", cand, "", "raw"
                last_err = f"HTTP {resp.status}: {txt[:200]}"
        except Exception as exc:
            last_err = str(exc)
    return None, None, None, last_err


def resolve_ha_token(env: dict[str, str]) -> str:
    """Resolve Home Assistant bearer token from env, OpenClaw ha_config, or secrets.yaml."""
    tok = clean_env_val("HA_TOKEN", "", env)
    if tok:
        return tok
    for cfg_path in (
        Path(clean_env_val("OPENCLAW_HA_CONFIG", "~/.openclaw/workspace/config/ha_config.json", env)).expanduser(),
        Path(clean_env_val("HA_SECRETS_FILE", "~/docker/homeassistant/config/secrets.yaml", env)).expanduser(),
    ):
        if not cfg_path.is_file():
            continue
        try:
            raw = cfg_path.read_text(encoding="utf-8")
            if cfg_path.suffix == ".json":
                val = str((json.loads(raw) or {}).get("ha_token") or "").strip()
                if val:
                    return val
            else:
                m = re.search(r"^\s*ha_token\s*:\s*['\"]?([^'\"\n#]+)", raw, flags=re.M)
                if m:
                    return m.group(1).strip()
        except Exception:
            pass
    return ""


async def execute_ha_actions(
    session: aiohttp.ClientSession,
    env: dict[str, str],
    actions: list[dict[str, Any]],
) -> tuple[int, list[str]]:
    """Execute validated HA REST service calls against local HA instance."""
    ha_url = clean_env_val("HA_URL", "http://127.0.0.1:8123", env).rstrip("/")
    ha_tok = resolve_ha_token(env)
    if not ha_tok or not actions:
        return 0, ["HA token not configured"] if not ha_tok else []

    allowed_domains = {"light", "fan", "media_player", "switch", "climate", "vacuum", "script", "scene"}
    headers = {"Authorization": f"Bearer {ha_tok}", "Content-Type": "application/json"}

    async def _invoke(act: dict[str, Any]) -> tuple[bool, str]:
        domain = str(act.get("domain") or "").strip().lower()
        service = str(act.get("service") or "").strip().lower()
        entity_id = str(act.get("entity_id") or "").strip()
        if not domain and "." in entity_id:
            domain = entity_id.split(".", 1)[0]
        if domain not in allowed_domains or not re.match(r"^[a-z0-9_]+$", service):
            return False, f"unsupported action {domain}.{service}"
        body = dict(act.get("data") or {}) if isinstance(act.get("data"), dict) else {}
        if entity_id:
            body.setdefault("entity_id", entity_id)
        try:
            async with session.post(
                f"{ha_url}/api/services/{domain}/{service}",
                json=body,
                headers=headers,
                timeout=aiohttp.ClientTimeout(total=4),
            ) as resp:
                if 200 <= resp.status < 300:
                    return True, f"{domain}.{service}({entity_id})"
                return False, f"HTTP {resp.status}"
        except Exception as exc:
            return False, str(exc)

    results = await asyncio.gather(*(_invoke(a) for a in actions[:6] if isinstance(a, dict)))
    ok_cnt = sum(1 for ok, _ in results if ok)
    errs = [msg for ok, msg in results if not ok]
    return ok_cnt, errs


def _load_weather_context_snippet() -> str:
    if not WEATHER_CACHE_FILE.is_file():
        return ""
    try:
        w = json.loads(WEATHER_CACHE_FILE.read_text(encoding="utf-8"))
        slots = " ".join(f"{s['h']:02d}h:{s['t']}C/{s['pop']}%" for s in (w.get("weather_slots") or [])[:3])
        return f"室外即時:{w.get('weather_cur_temp','?')}°C 降雨:{w.get('weather_cur_pop','?')}% 預報:{slots}"
    except Exception:
        return ""


_DEV_CODE_MAP = {
    "L0": ("light", os.environ.get("HA_LIGHT_0", "light.living_desk_lamp")),
    "L1": ("light", os.environ.get("HA_LIGHT_1", "light.dining_room_light")),
    "L2": ("light", os.environ.get("HA_LIGHT_2", "light.bedroom_desk_lamp")),
    "L3": ("light", os.environ.get("HA_LIGHT_3", "light.room_ceiling_light")),
    "F": ("fan", os.environ.get("HA_FAN_ENTITY", "fan.smart_air_circulator")),
    "S": ("media_player", os.environ.get("HA_SPEAKER_ENTITY", "media_player.smart_voice_speaker")),
    "V": ("vacuum", os.environ.get("HA_VACUUM_ENTITY", "vacuum.living_room_robot")),
    "M": ("script", "script.play_smart_music"),
    "M0": ("script", "script.stop_smart_music"),
}

_INTENT_CODE_MAP = {"h": "home_control", "m": "memo", "q": "qa"}


def _expand_compact_voice_json(raw: dict[str, Any]) -> dict[str, Any]:
    raw_i = str(raw.get("i") or raw.get("intent") or "m").strip().lower()
    intent = _INTENT_CODE_MAP.get(raw_i, raw_i)
    title = str(raw.get("t") or raw.get("title") or "").strip()
    transcript = str(raw.get("tx") or raw.get("transcript") or "").strip()
    reply = str(raw.get("r") or raw.get("reply") or "").strip()
    raw_acts = raw.get("a") if "a" in raw else raw.get("actions")
    actions: list[dict[str, Any]] = []
    if isinstance(raw_acts, list):
        for item in raw_acts:
            if isinstance(item, dict):
                actions.append(item)
            elif isinstance(item, (list, tuple)) and len(item) >= 1:
                code = str(item[0]).strip()
                dom, ent = _DEV_CODE_MAP.get(code, ("", code))
                svc = str(item[1]).strip() if len(item) >= 2 else "toggle"
                data = item[2] if len(item) >= 3 and isinstance(item[2], dict) else {}
                if code in ("M", "M0") and ent:
                    actions.append({"domain": "script", "service": ent.split(".", 1)[1], "entity_id": ent, "data": data})
                elif dom and ent:
                    actions.append({"domain": dom, "service": svc, "entity_id": ent, "data": data})
    return {"intent": intent, "title": title, "transcript": transcript, "reply": reply, "actions": actions}


async def call_gemini_voice_command(
    session: aiohttp.ClientSession,
    keys: list[str],
    wav_bytes: bytes,
    env: dict[str, str],
    meta: dict[str, Any],
) -> tuple[dict[str, Any] | None, str]:
    """Single-pass Flash audio endpoint (zero-thinking, token-compressed code schema)."""
    if not keys:
        return None, "no GEMINI_API_KEY configured"

    b64_audio = base64.b64encode(wav_bytes).decode("ascii")
    w_ctx = _load_weather_context_snippet()
    in_t = meta.get("in_temp")
    in_h = meta.get("in_hum")
    env_hint = f"{in_t}C/{in_h}% {w_ctx}".strip() if in_t is not None else w_ctx
    lang_hint = "en" if active_locale() == "en-US" else "zh-TW"
    prompt = (
        f"lang={lang_hint}. Return pure JSON only:\n"
        '{"i":"h|m|q","t":"<=12字標題","tx":"逐字稿","r":"<=60字回覆","a":[["code","svc",{}]]}\n'
        "i: h=home_control, m=memo, q=qa\n"
        "codes(csv):\n"
        "L0=客廳檯燈(turn_on/turn_off/toggle)\n"
        "L1=餐廳燈(turn_on/turn_off/toggle)\n"
        "L2=臥室檯燈(turn_on/turn_off/toggle)\n"
        "L3=房間/書桌燈(turn_on/turn_off/toggle)\n"
        "F=電風扇/循環扇(turn_on/turn_off/set_percentage{percentage:10..100})\n"
        "S=音響/小愛(media_play_pause/volume_set{volume_level:0..1})\n"
        "V=掃地機(start/pause/return_to_base)\n"
        'M=播音樂({query,source:"auto"})|M0=停音樂\n'
        f"env={env_hint or '-'}"
    )
    payload = {
        "contents": [
            {
                "parts": [
                    {"text": prompt},
                    {"inline_data": {"mime_type": "audio/wav", "data": b64_audio}},
                ]
            }
        ],
        "generationConfig": {
            "temperature": 0.1,
            "responseMimeType": "application/json",
            "thinkingConfig": {"thinkingBudget": 0},
        },
    }
    primary_model = clean_env_val("STICKY_VOICE_MODEL", "gemini-2.5-flash-lite", env) or "gemini-2.5-flash-lite"
    models = [primary_model] + (["gemini-2.5-flash"] if primary_model != "gemini-2.5-flash" else [])
    last_err = "unknown"
    for model in models:
        url = f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent"
        for key in keys:
            headers = {"x-goog-api-key": key, "Content-Type": "application/json"}
            try:
                async with session.post(url, json=payload, headers=headers, timeout=aiohttp.ClientTimeout(total=12)) as resp:
                    txt = await resp.text()
                    if resp.status == 200:
                        data = json.loads(txt)
                        cand = data["candidates"][0]["content"]["parts"][0]["text"].strip()
                        cleaned = re.sub(r"^```(?:json)?\s*|\s*```$", "", cand, flags=re.S).strip()
                        parsed = json.loads(cleaned)
                        if isinstance(parsed, dict):
                            return _expand_compact_voice_json(parsed), "ok"
                    last_err = f"{model} HTTP {resp.status}: {txt[:160]}"
            except Exception as exc:
                last_err = f"{model} {exc}"
    return None, last_err


def render_note_markdown(
    ts: dt.datetime,
    norm_meta: dict[str, Any],
    ai_title: str | None,
    transcript: str | None,
    summary: str | None,
    audio_rel: str,
    ai_status: str,
) -> str:
    is_en = active_locale() == "en-US"
    is_memo = norm_meta.get("note_type") == "memo"
    secs = norm_meta["duration_sec"]
    if is_memo:
        heading = ai_title.strip() if ai_title and ai_title.strip() else ("Voice Memo" if is_en else "語音備忘錄")
        if is_en:
            lines = [
                f"## {ts.strftime('%Y-%m-%d %H:%M:%S')} | {heading}",
                "",
                f"- **Duration**: {secs:.1f} s | **Audio**: `{audio_rel}`",
            ]
            if norm_meta["note_id"]:
                lines.append(f"- **Memo ID**: `{norm_meta['note_id']}`")
            if summary:
                lines.extend(["", "### AI Summary", "", summary.strip()])
            lines.extend(["", "### Transcript", "", transcript.strip() if transcript else f"(Pending transcription: {ai_status})"])
        else:
            lines = [
                f"## {ts.strftime('%Y-%m-%d %H:%M:%S')}｜{heading}",
                "",
                f"- **錄音長度**：{secs:.1f} 秒｜**音檔**：`{audio_rel}`",
            ]
            if norm_meta["note_id"]:
                lines.append(f"- **備忘錄編號**：`{norm_meta['note_id']}`")
            if summary:
                lines.extend(["", "### AI 重點摘要與待辦", "", summary.strip()])
            lines.extend(["", "### 語音逐字稿", "", transcript.strip() if transcript else f"（待補轉錄：{ai_status}）"])
        lines.extend(["", "---", ""])
        return "\n".join(lines)

    book = norm_meta["book_title"] or ("Untitled Book" if is_en else "未命名書籍")
    chapter = norm_meta["chapter_title"] or "—"
    page = norm_meta["page"]
    total_pages = norm_meta["total_pages"]
    pct = norm_meta["reading_progress_pct"]
    excerpt = norm_meta["current_page_text"]

    if is_en:
        lines = [
            f"## {ts.strftime('%Y-%m-%d %H:%M:%S')} | {book} (p. {page}/{total_pages} · {pct}%)",
            "",
            f"- **Chapter**: {chapter}",
            f"- **Duration**: {secs:.1f} s | **Audio**: `{audio_rel}`",
        ]
        if norm_meta["note_id"]:
            lines.append(f"- **Note ID**: `{norm_meta['note_id']}`")
        lines.extend(["", "### Voice Transcript", "", transcript.strip() if transcript else f"(Pending transcription: {ai_status})"])
        if summary:
            lines.extend(["", "### AI Key Insights", "", summary.strip()])
        if excerpt:
            quoted = "\n".join(f"> {ln}" for ln in excerpt[:600].splitlines())
            lines.extend(["", "### Page Excerpt", "", quoted])
    else:
        lines = [
            f"## {ts.strftime('%Y-%m-%d %H:%M:%S')}｜{book}（第 {page}/{total_pages} 頁・{pct}%）",
            "",
            f"- **章節**：{chapter}",
            f"- **錄音長度**：{secs:.1f} 秒｜**音檔**：`{audio_rel}`",
        ]
        if norm_meta["note_id"]:
            lines.append(f"- **筆記編號**：`{norm_meta['note_id']}`")
        lines.extend(["", "### 語音口述逐字稿", "", transcript.strip() if transcript else f"（待補轉錄：{ai_status}）"])
        if summary:
            lines.extend(["", "### AI 重點與延伸閱讀思考", "", summary.strip()])
        if excerpt:
            quoted = "\n".join(f"> {ln}" for ln in excerpt[:600].splitlines())
            lines.extend(["", "### 當頁原文上下文", "", quoted])

    lines.extend(["", "---", ""])
    return "\n".join(lines)


def write_outputs(
    env: dict[str, str],
    ts: dt.datetime,
    norm_meta: dict[str, Any],
    wav_bytes: bytes,
    ai_title: str | None,
    transcript: str | None,
    summary: str | None,
    ai_status: str,
) -> dict[str, str]:
    nc_base = Path(clean_env_val("NEXTCLOUD_READING_NOTES_DIR", "./reading_notes/nextcloud", env))
    oc_base = Path(clean_env_val("OPENCLAW_READING_NOTES_DIR", "./reading_notes/openclaw", env))
    studio_audio_dir = Path(__file__).resolve().parent / "reading_notes" / "_audio"
    month_dir = ts.strftime("%Y-%m")
    is_memo = norm_meta.get("note_type") == "memo"
    slug = safe_slug("VoiceMemo" if is_memo else norm_meta["book_title"], fallback="語音備忘錄" if is_memo else "未分類書摘")
    audio_name = f"{ts.strftime('%Y%m%d_%H%M%S')}_{slug[:32]}.wav"

    nc_parent = nc_base if nc_base.exists() else nc_base.parent
    uid = nc_parent.stat().st_uid if (nc_parent.exists() and hasattr(os, "getuid")) else 0
    gid = nc_parent.stat().st_gid if (nc_parent.exists() and hasattr(os, "getgid")) else 0

    audio_rel = f"_audio/{month_dir}/{audio_name}"
    if is_memo:
        nc_md_path = nc_base / "VoiceMemos" / month_dir / f"{ts.strftime('%Y-%m-%d')}_VoiceMemos.md"
        nc_audio_path = nc_base / "VoiceMemos" / audio_rel
        oc_md_path = oc_base / "voice_memos" / f"{ts.strftime('%Y-%m-%d')}_memos.md"
    else:
        nc_md_path = nc_base / month_dir / f"{slug}.md"
        nc_audio_path = nc_base / audio_rel
        oc_md_path = oc_base / f"{ts.strftime('%Y-%m-%d')}_{slug}.md"

    md_block = render_note_markdown(ts, norm_meta, ai_title, transcript, summary, audio_rel, ai_status)

    for target_dir in [nc_md_path.parent, nc_audio_path.parent]:
        target_dir.mkdir(parents=True, exist_ok=True)
        if hasattr(os, "chown"):
            try:
                os.chown(target_dir, uid, gid)
            except PermissionError:
                pass

    nc_audio_path.write_bytes(wav_bytes)
    studio_audio_dir.mkdir(parents=True, exist_ok=True)
    (studio_audio_dir / audio_name).write_bytes(wav_bytes)
    if hasattr(os, "chown"):
        try:
            os.chown(nc_audio_path, uid, gid)
        except PermissionError:
            pass

    title_str = ("Voice Memos" if active_locale() == "en-US" else "語音備忘錄") if is_memo else (norm_meta["book_title"] or slug)
    header = (
        f"# {title_str}\n\n"
        if is_memo
        else (f"# {title_str} Reading Notes\n\n" if active_locale() == "en-US" else f"# {title_str} 閱讀筆記\n\n")
    )
    if not nc_md_path.exists():
        nc_md_path.write_text(header + md_block, encoding="utf-8")
    else:
        with nc_md_path.open("a", encoding="utf-8") as f:
            f.write(md_block)
    if hasattr(os, "chown"):
        try:
            os.chown(nc_md_path, uid, gid)
        except PermissionError:
            pass

    oc_md_path.parent.mkdir(parents=True, exist_ok=True)
    if not oc_md_path.exists():
        oc_md_path.write_text(header + md_block, encoding="utf-8")
    else:
        with oc_md_path.open("a", encoding="utf-8") as f:
            f.write(md_block)

    return {
        "nextcloud_md": str(nc_md_path),
        "nextcloud_wav": str(nc_audio_path),
        "openclaw_md": str(oc_md_path),
        "studio_audio_name": audio_name,
    }


def scan_nextcloud(env: dict[str, str]) -> None:
    container = clean_env_val("NEXTCLOUD_CONTAINER", "", env)
    user = clean_env_val("NEXTCLOUD_USER", "", env)
    if not container or not user:
        return
    subpath = clean_env_val("NEXTCLOUD_SCAN_SUBPATH", "files/ReadingNotes", env).strip("/")
    try:
        res = subprocess.run(
            ["docker", "exec", container, "occ", "files:scan", f"--path={user}/{subpath}"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            timeout=20,
            check=False,
        )
        if res.returncode != 0:
            err = res.stderr.decode("utf-8", errors="ignore").strip()
            print(f"[scan_nextcloud] warn rc={res.returncode}: {err[:160]}", flush=True)
    except Exception as exc:
        print(f"[scan_nextcloud] skip: {exc}", flush=True)


class NoteServer:
    def __init__(self, env: dict[str, str]) -> None:
        self.env = env
        self.token = clean_env_val("STICKY_NOTE_TOKEN", "", env)
        self.sync_token = clean_env_val("STICKY_SYNC_TOKEN", self.token, env)
        self.gemini_keys = collect_gemini_keys(env)
        self.session: aiohttp.ClientSession | None = None
        self.recent_hashes: OrderedDict[str, dict[str, Any]] = OrderedDict()

    @staticmethod
    def _is_loopback_direct(request: web.Request) -> bool:
        if request.headers.get("X-Forwarded-For") or request.headers.get("Forwarded"):
            return False
        return (request.remote or "") in ("127.0.0.1", "::1", "localhost")

    def _authorized(self, request: web.Request, expected: str, allow_query_token: bool = False) -> bool:
        if not expected:
            return self._is_loopback_direct(request)
        got = request.headers.get("Authorization", "")
        if got and hmac.compare_digest(got, f"Bearer {expected}"):
            return True
        if allow_query_token:
            qtok = str(request.query.get("token") or "")
            if qtok and hmac.compare_digest(qtok, expected):
                return True
        return False

    async def on_startup(self, _app: web.Application) -> None:
        self.session = aiohttp.ClientSession()

    async def on_cleanup(self, _app: web.Application) -> None:
        if self.session:
            await self.session.close()

    async def health(self, _request: web.Request) -> web.Response:
        tz_name, _ = active_tz_info()
        return web.json_response(
            {
                "ok": True,
                "service": "sticky-notes-webhook",
                "locale": active_locale(),
                "timezone": tz_name,
                "gemini_keys": len(self.gemini_keys),
            }
        )

    async def handle_ble_sync(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        force = request.query.get("force", "") in ("1", "true", "yes")
        snap = await get_sync_snapshot(force=force)
        return web.json_response(snap)

    @staticmethod
    def _parse_int(val: Any, default: int = -1) -> int:
        if isinstance(val, int) and not isinstance(val, bool):
            return val
        m = re.search(r"-?\d+", str(val or ""))
        return int(m.group(0)) if m else default

    async def handle_ha_state(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        force = request.query.get("force", "") in ("1", "true", "yes")
        return web.json_response(await get_ha_state(force=force))

    async def handle_ha_control(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        try:
            payload = await request.json()
        except Exception:
            return web.json_response({"ok": False, "error": "invalid json"}, status=400)

        action = str(payload.get("action") or "").strip()
        try:
            if action == "set_page":
                page = self._parse_int(payload.get("page"), -1)
                if page < 0 or page > 3:
                    return web.json_response({"ok": False, "error": "page must be 0..3"}, status=400)
                cur = read_control_state()
                ctrl = write_control_state(
                    {
                        "target_page": page,
                        "target_page_seq": int(cur.get("target_page_seq", 0)) + 1,
                    }
                )
                return web.json_response({"ok": True, "action": action, "control": ctrl})

            if action == "push_notice":
                title = str(payload.get("title") or "").strip()
                body = str(payload.get("body") or "").strip()
                if not title and not body:
                    return web.json_response({"ok": False, "error": "empty notice"}, status=400)
                fallback_title = "HA Notice" if active_locale() == "en-US" else "HA 通知"
                pkt = save_notice_packet(title or fallback_title, body or title)
                ctrl = bump_control_stocks_rev()
                return web.json_response({"ok": True, "action": action, "notice": pkt, "control": ctrl})

            if action == "move_stock_slot":
                page = self._parse_int(payload.get("page"), 0)
                slot = self._parse_int(payload.get("slot"), 0)
                direction = self._parse_int(payload.get("dir"), 0)
                cfg = load_stocks_config()
                if page == 4:
                    target_pg = cfg.get("us_night_page")
                else:
                    target_pg = next((pg for pg in cfg.get("pages", []) if int(pg.get("p", 0)) == page), None)
                items = target_pg.get("items", []) if isinstance(target_pg, dict) else []
                idx = slot - 1
                nxt = idx + (-1 if direction < 0 else 1)
                if not items or idx < 0 or idx >= len(items) or nxt < 0 or nxt >= len(items):
                    return web.json_response({"ok": False, "error": "slot out of range"}, status=400)
                items[idx], items[nxt] = items[nxt], items[idx]
                save_stocks_config(cfg)
                ctrl = bump_control_stocks_rev()
                return web.json_response({"ok": True, "action": action, "control": ctrl})

            if action == "swap_day3_us_night":
                cfg = load_stocks_config()
                pages = cfg.get("pages", [])
                us_night = cfg.get("us_night_page")
                p3 = next((pg for pg in pages if int(pg.get("p", 0)) == 3), None)
                if not p3 or not isinstance(us_night, dict):
                    return web.json_response({"ok": False, "error": "missing page 3 or us_night_page"}, status=400)
                p3_items = p3.get("items", [])
                us_items = us_night.get("items", [])
                p3["items"], us_night["items"] = us_items, p3_items
                save_stocks_config(cfg)
                ctrl = bump_control_stocks_rev()
                return web.json_response({"ok": True, "action": action, "swapped": True, "control": ctrl})

            if action == "update_stock_slot":
                raw_page = str(payload.get("page") or "").strip().lower()
                page = 4 if raw_page in ("us", "night", "us_night", "us_night_page") else self._parse_int(payload.get("page"), 0)
                slot = self._parse_int(payload.get("slot"), 0)
                code = str(payload.get("code") or "").strip()
                name = str(payload.get("name") or "").strip()
                market = str(payload.get("market") or "auto").strip().lower()
                res = await update_stock_slot(page, slot, code, name=name, market=market)
                return web.json_response(
                    {"ok": True, "action": action, "updated": res["updated"], "control": res["control"]}
                )

            if action == "test_stock":
                code = str(payload.get("code") or "").strip()
                name = str(payload.get("name") or "").strip()
                market = str(payload.get("market") or "auto").strip().lower()
                res = await probe_stock_quote(code, name=name, market=market)
                return web.json_response({"action": action, **res})

            if action == "set_preferences":
                cur = read_control_state()
                patch: dict[str, Any] = {}
                raw_loc = str(payload.get("locale") or "").strip()
                if raw_loc:
                    loc_tok = raw_loc.split(" ")[0].strip()
                    patch["locale"] = normalize_locale(loc_tok, cur.get("locale", "zh-TW"))
                raw_tz = str(payload.get("timezone") or "").strip()
                if raw_tz:
                    tz_tok = raw_tz.split(" ")[0].strip()
                    if tz_tok and "${" not in tz_tok:
                        patch["timezone"] = tz_tok
                if "sleep_mode" in payload:
                    sm = str(payload.get("sleep_mode") or "").strip().lower()
                    patch["sleep_mode"] = "image" if sm in ("image", "custom", "1") else "calendar"
                if "clock_view" in payload:
                    patch["clock_view"] = 1 if self._parse_int(payload.get("clock_view"), 0) == 1 else 0
                if "power_profile" in payload:
                    patch["power_profile"] = normalize_power_profile(
                        str(payload.get("power_profile") or ""), cur.get("power_profile", "balanced")
                    )
                if "day_include_clock" in payload:
                    raw_dc = payload.get("day_include_clock")
                    patch["day_include_clock"] = bool(raw_dc) if isinstance(raw_dc, bool) else str(raw_dc).lower() in ("1", "true", "on")
                if "rot_mode" in payload:
                    rm = max(0, min(5, self._parse_int(payload.get("rot_mode"), 0)))
                    patch["rot_mode"] = rm
                    patch["flip_180"] = (rm == 4)
                elif "flip_180" in payload:
                    raw_fl = payload.get("flip_180")
                    fl = bool(raw_fl) if isinstance(raw_fl, bool) else str(raw_fl).lower() in ("1", "true", "on")
                    patch["flip_180"] = fl
                    patch["rot_mode"] = 4 if fl else 0
                if "buzzer_enabled" in payload:
                    raw_bz = payload.get("buzzer_enabled")
                    patch["buzzer_enabled"] = bool(raw_bz) if isinstance(raw_bz, bool) else str(raw_bz).lower() in ("1", "true", "on")
                if "vad_auto_stop" in payload:
                    raw_vd = payload.get("vad_auto_stop")
                    patch["vad_auto_stop"] = bool(raw_vd) if isinstance(raw_vd, bool) else str(raw_vd).lower() in ("1", "true", "on")
                if "schedule_enabled" in payload:
                    raw_sc = payload.get("schedule_enabled")
                    patch["schedule_enabled"] = bool(raw_sc) if isinstance(raw_sc, bool) else str(raw_sc).lower() in ("1", "true", "on")
                if "home_panel_lock" in payload:
                    raw_hl = payload.get("home_panel_lock")
                    patch["home_panel_lock"] = bool(raw_hl) if isinstance(raw_hl, bool) else str(raw_hl).lower() in ("1", "true", "on")
                if "rotate_sec" in payload:
                    patch["rotate_sec"] = max(10, min(600, self._parse_int(payload.get("rotate_sec"), 20)))
                if not patch:
                    return web.json_response({"ok": False, "error": "missing preference fields"}, status=400)
                patch["prefs_rev"] = int(cur.get("prefs_rev", 0)) + 1
                patch["stocks_rev"] = int(cur.get("stocks_rev", 0)) + 1
                ctrl = write_control_state(patch)
                snap = await get_sync_snapshot(force=True)
                return web.json_response(
                    {"ok": True, "action": action, "control": ctrl, "locale": snap["locale"], "timezone": snap["timezone"]}
                )

            if action == "set_agenda":
                items = payload.get("items")
                if not isinstance(items, list):
                    raw_txt = str(payload.get("text") or "").strip()
                    items = []
                    for ln in raw_txt.splitlines():
                        ln = ln.strip()
                        if not ln:
                            continue
                        m_tm = re.match(r"^(\d{1,2}:\d{2})\s+(.+)$", ln)
                        if m_tm:
                            items.append({"t": m_tm.group(1), "s": m_tm.group(2)})
                        else:
                            items.append({"t": "", "s": ln})
                saved = save_agenda_items(items, limit=5)
                ctrl = bump_control_stocks_rev()
                return web.json_response({"ok": True, "action": action, "agenda": saved, "control": ctrl})

            if action == "force_refresh":
                snap = await get_sync_snapshot(force=True)
                ctrl = bump_control_stocks_rev()
                return web.json_response(
                    {
                        "ok": True,
                        "action": action,
                        "cached_at": snap["cached_at"],
                        "fetch_ok": snap["fetch_ok"],
                        "fetch_status": snap["fetch_status"],
                        "control": ctrl,
                    }
                )

            return web.json_response({"ok": False, "error": f"unknown action: {action}"}, status=400)
        except ValueError as exc:
            return web.json_response({"ok": False, "error": str(exc)}, status=400)

    async def _read_audio_multipart(self, request: web.Request) -> tuple[dict[str, Any], bytes]:
        reader = await request.multipart()
        meta: dict[str, Any] = {}
        wav_bytes = b""
        while True:
            part = await reader.next()
            if part is None:
                break
            if part.name == "metadata":
                raw = await part.read(decode=False)
                meta = json.loads(raw.decode("utf-8"))
            elif part.name == "audio":
                wav_bytes = await part.read(decode=False)
        return meta, wav_bytes

    async def handle_note(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)

        t_req0 = time.monotonic()
        meta, wav_bytes = await self._read_audio_multipart(request)

        if len(wav_bytes) <= 44:
            return web.json_response({"ok": False, "error": "empty audio"}, status=400)

        audio_digest = hashlib.sha256(wav_bytes).hexdigest()[:16]
        if audio_digest in self.recent_hashes:
            cached = self.recent_hashes[audio_digest]
            return web.json_response({**cached, "dedup": True})

        norm_meta = normalize_meta(meta)
        now = now_local()
        ai_title: str | None = None
        transcript: str | None = None
        summary: str | None = None
        ai_status = "pending"

        assert self.session is not None
        t_gem0 = time.monotonic()
        try:
            ai_title, transcript, summary, ai_status = await asyncio.wait_for(
                call_gemini_audio(self.session, self.gemini_keys, wav_bytes, norm_meta),
                timeout=22.5,
            )
        except asyncio.TimeoutError:
            ai_status = "timeout (>22s), saved raw audio"
        gem_ms = int(round((time.monotonic() - t_gem0) * 1000))

        paths = write_outputs(self.env, now, norm_meta, wav_bytes, ai_title, transcript, summary, ai_status)
        asyncio.get_running_loop().run_in_executor(None, scan_nextcloud, self.env)
        summary_short = make_short_summary(summary, transcript)

        # Synchronize latest AI reading note / memo onto Pi notice feed & rolling memos list
        is_en = active_locale() == "en-US"
        is_memo = norm_meta.get("note_type") == "memo"
        if is_memo:
            clean_title = (ai_title or ("Voice Memo" if is_en else "語音備忘錄")).strip()[:40]
            n_title = clean_title
            n_body = summary_short or (transcript or ("Voice memo archived." if is_en else "語音備忘錄已存檔。"))[:260]
        else:
            book_short = (norm_meta["book_title"] or ("E-Book" if is_en else "電子書"))[:24]
            n_title = (ai_title or (f"AI Note: {book_short}" if is_en else f"AI 讀書筆記：{book_short}"))[:40]
            if summary_short:
                n_body = f"[{book_short}] {summary_short}" if is_en else f"《{book_short}》{summary_short}"
            else:
                n_body = (
                    f"[{book_short}] p.{norm_meta['page']}/{norm_meta['total_pages']} voice note archived."
                    if is_en
                    else f"《{book_short}》第 {norm_meta['page']}/{norm_meta['total_pages']} 頁語音筆記已歸檔。"
                )
        append_memo_entry(
            {
                "id": norm_meta["note_id"] or f"memo_{int(now.timestamp())}",
                "ts": now.strftime("%Y-%m-%d %H:%M"),
                "note_type": norm_meta["note_type"],
                "book_title": norm_meta["book_title"],
                "title": n_title,
                "summary": summary or "",
                "summary_short": summary_short,
                "transcript": transcript or "",
                "audio_name": paths.get("studio_audio_name", ""),
                "ai_status": ai_status,
                "source": "ota0" if is_memo else "ota2",
            }
        )
        save_notice_packet(n_title, n_body)
        bump_control_stocks_rev()

        print(
            f"[{now.isoformat()}] Saved {norm_meta['note_type']} '{norm_meta['book_title'] or n_title}' "
            f"({len(wav_bytes)} B) -> {ai_status}",
            flush=True,
        )

        tot_ms = int(round((time.monotonic() - t_req0) * 1000))
        append_metric_event("voice", {"ep": "note", "ok": True, "gemini_ms": gem_ms, "ha_ms": 0, "total_ms": tot_ms, "bytes": len(wav_bytes)})
        resp_payload = {
            "ok": True,
            "note_type": norm_meta["note_type"],
            "ai_status": ai_status,
            "title": n_title,
            "summary": summary or "",
            "summary_short": summary_short,
            "transcript": transcript or "",
            "paths": paths,
            "timing": {"gemini_ms": gem_ms, "ha_ms": 0, "total_ms": tot_ms},
        }
        self.recent_hashes[audio_digest] = resp_payload
        if len(self.recent_hashes) > 64:
            self.recent_hashes.popitem(last=False)
        return web.json_response(resp_payload)

    async def handle_voice_command(self, request: web.Request) -> web.Response:
        """Fast single-pass voice router: home control, voice memo archive, or concise Q&A."""
        if not self._authorized(request, self.token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)

        t_req0 = time.monotonic()
        meta, wav_bytes = await self._read_audio_multipart(request)
        if len(wav_bytes) <= 44:
            return web.json_response({"ok": False, "error": "empty audio"}, status=400)

        audio_digest = "vc_" + hashlib.sha256(wav_bytes).hexdigest()[:16]
        if audio_digest in self.recent_hashes:
            return web.json_response({**self.recent_hashes[audio_digest], "dedup": True})

        assert self.session is not None
        t_gem0 = time.monotonic()
        parsed, ai_status = await call_gemini_voice_command(self.session, self.gemini_keys, wav_bytes, self.env, meta)
        gem_ms = int(round((time.monotonic() - t_gem0) * 1000))
        ha_ms = 0
        now = now_local()
        is_en = active_locale() == "en-US"
        if not parsed:
            tot_ms = int(round((time.monotonic() - t_req0) * 1000))
            append_metric_event("voice", {"ep": "cmd", "ok": False, "gemini_ms": gem_ms, "ha_ms": 0, "total_ms": tot_ms, "bytes": len(wav_bytes)})
            # Save offline/fallback voice memo so audio is never lost
            norm_meta = normalize_meta({**meta, "note_type": "memo"})
            paths = write_outputs(self.env, now, norm_meta, wav_bytes, None, None, None, ai_status)
            return web.json_response(
                {"ok": False, "intent": "error", "ai_status": ai_status, "error": ai_status, "paths": paths, "timing": {"gemini_ms": gem_ms, "ha_ms": 0, "total_ms": tot_ms}},
                status=502,
            )

        intent = str(parsed.get("intent") or "memo").strip().lower()
        title = str(parsed.get("title") or "").strip()[:40]
        transcript = str(parsed.get("transcript") or "").strip()
        reply = str(parsed.get("reply") or "").strip()
        actions = parsed.get("actions") if isinstance(parsed.get("actions"), list) else []

        if intent == "home_control" and actions:
            t_ha0 = time.monotonic()
            ok_cnt, errs = await execute_ha_actions(self.session, self.env, actions)
            ha_ms = int(round((time.monotonic() - t_ha0) * 1000))
            n_title = title or ("Smart Home" if is_en else "家電控制")
            n_body = reply or (f"Executed {ok_cnt} action(s)" if is_en else f"已執行 {ok_cnt} 項家電操作")
            if errs and ok_cnt == 0:
                n_body = f"{n_body} ({errs[0][:40]})"
            save_notice_packet(n_title, n_body)
            bump_control_stocks_rev()
            resp_payload = {
                "ok": ok_cnt > 0,
                "intent": "home_control",
                "ai_status": ai_status,
                "title": n_title,
                "transcript": transcript,
                "summary": n_body,
                "summary_short": n_body,
                "reply": n_body,
                "ha_ok_count": ok_cnt,
            }
        elif intent == "qa":
            n_title = title or ("Voice Reply" if is_en else "語音回覆")
            n_body = reply or transcript or n_title
            save_notice_packet(n_title, n_body[:260])
            bump_control_stocks_rev()
            resp_payload = {
                "ok": True,
                "intent": "qa",
                "ai_status": ai_status,
                "title": n_title,
                "transcript": transcript,
                "summary": n_body,
                "summary_short": n_body[:160],
                "reply": n_body,
            }
        else:
            norm_meta = normalize_meta({**meta, "note_type": "memo"})
            paths = write_outputs(self.env, now, norm_meta, wav_bytes, title, transcript, reply, ai_status)
            asyncio.get_running_loop().run_in_executor(None, scan_nextcloud, self.env)
            summary_short = make_short_summary(reply, transcript)
            n_title = title or ("Voice Memo" if is_en else "語音備忘錄")
            n_body = summary_short or transcript[:260] or ("Voice memo archived." if is_en else "語音備忘錄已存檔。")
            append_memo_entry(
                {
                    "id": norm_meta["note_id"] or f"memo_{int(now.timestamp())}",
                    "ts": now.strftime("%Y-%m-%d %H:%M"),
                    "note_type": "memo",
                    "book_title": "",
                    "title": n_title,
                    "summary": reply,
                    "summary_short": summary_short,
                    "transcript": transcript,
                    "audio_name": paths.get("studio_audio_name", ""),
                    "ai_status": ai_status,
                    "source": "ota0",
                }
            )
            save_notice_packet(n_title, n_body)
            bump_control_stocks_rev()
            resp_payload = {
                "ok": True,
                "intent": "memo",
                "ai_status": ai_status,
                "title": n_title,
                "transcript": transcript,
                "summary": reply,
                "summary_short": summary_short,
                "reply": n_body,
                "paths": paths,
            }

        tot_ms = int(round((time.monotonic() - t_req0) * 1000))
        resp_payload["timing"] = {"gemini_ms": gem_ms, "ha_ms": ha_ms, "total_ms": tot_ms}
        append_metric_event("voice", {"ep": "cmd", "intent": intent, "ok": bool(resp_payload.get("ok")), "gemini_ms": gem_ms, "ha_ms": ha_ms, "total_ms": tot_ms, "bytes": len(wav_bytes)})
        self.recent_hashes[audio_digest] = resp_payload
        if len(self.recent_hashes) > 64:
            self.recent_hashes.popitem(last=False)
        return web.json_response(resp_payload)

    async def handle_studio_page(self, _request: web.Request) -> web.Response:
        return web.Response(text=STUDIO_HTML, content_type="text/html", charset="utf-8")

    async def handle_studio_state(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        snap = await get_sync_snapshot(force=False)
        cfg = load_stocks_config()
        return web.json_response(
            {
                "ok": True,
                "locale": snap["locale"],
                "timezone": snap["timezone"],
                "cached_at": snap["cached_at"],
                "fetch_ok": snap["fetch_ok"],
                "fetch_status": snap["fetch_status"],
                "env": snap["env"],
                "agenda": snap["agenda"],
                "control": read_control_state(),
                "pages": snap["pages"],
                "us_night_page": cfg.get("us_night_page", {}),
                "memos": load_recent_memos(limit=50),
                "has_sleep_image": SLEEP_BIN_FILE.is_file() and SLEEP_BIN_FILE.stat().st_size in (48000, 96000),
            }
        )

    async def handle_studio_update_memo(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        memo_id = request.match_info.get("memo_id", "")
        try:
            body = await request.json()
        except Exception:
            return web.json_response({"ok": False, "error": "invalid json"}, status=400)
        ok_u, _ = update_memo_entry(memo_id, title=body.get("title"), body=body.get("body"))
        if not ok_u:
            return web.json_response({"ok": False, "error": "not found"}, status=404)
        bump_control_stocks_rev()
        return web.json_response({"ok": True})

    async def handle_studio_delete_memo(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        memo_id = request.match_info.get("memo_id", "")
        delete_memo_entry(memo_id)
        return web.json_response({"ok": True})

    async def handle_studio_audio(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token, allow_query_token=True):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        raw_name = Path(request.match_info.get("filename", "")).name
        aud_path = Path(__file__).resolve().parent / "reading_notes" / "_audio" / raw_name
        if not aud_path.is_file():
            return web.json_response({"ok": False, "error": "not found"}, status=404)
        return web.FileResponse(aud_path)

    async def handle_studio_sleep_image_upload(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        reader = await request.multipart()
        img_bytes = b""
        fit = "crop"
        mode = "gray4"
        invert = False
        usb_push = False
        while True:
            part = await reader.next()
            if part is None:
                break
            if part.name == "image":
                img_bytes = await part.read(decode=False)
            elif part.name == "fit":
                fit = (await part.text()).strip() or "crop"
            elif part.name == "mode":
                mode = (await part.text()).strip().lower() or "gray4"
            elif part.name == "invert":
                invert = (await part.text()).strip().lower() in ("true", "1", "yes")
            elif part.name == "usb_push":
                usb_push = (await part.text()).strip().lower() in ("true", "1", "yes")
        if not img_bytes:
            return web.json_response({"ok": False, "error": "empty image"}, status=400)
        try:
            src_img = Image.open(io.BytesIO(img_bytes))
            gray = sleep_img_lib.prepare_portrait(src_img, fit=fit, invert=invert)
            if mode == "1bit":
                bw = sleep_img_lib.quantize_portrait(gray, dither="floyd")
                panel_bin = sleep_img_lib.portrait_to_panel_1bit(bw)
            else:
                g4 = sleep_img_lib.quantize_portrait_gray4(gray)
                panel_bin = sleep_img_lib.portrait_to_panel_gray4(g4)
        except Exception as exc:
            return web.json_response({"ok": False, "error": f"image decode failed: {exc}"}, status=400)

        SLEEP_BIN_FILE.parent.mkdir(parents=True, exist_ok=True)
        tmp = SLEEP_BIN_FILE.with_suffix(".bin.tmp")
        tmp.write_bytes(panel_bin)
        tmp.replace(SLEEP_BIN_FILE)

        cur = read_control_state()
        ctrl = write_control_state(
            {
                "sleep_img_rev": int(cur.get("sleep_img_rev", 0)) + 1,
                "prefs_rev": int(cur.get("prefs_rev", 0)) + 1,
            }
        )
        usb_ok = False
        if usb_push:
            port = clean_env_val("STICKY_USB_PORT", "/dev/ttyACM0", self.env)
            try:
                usb_ok = await asyncio.get_running_loop().run_in_executor(
                    None, sleep_img_lib.push_sleep_via_usb, port, 921600, panel_bin, False, False
                )
            except Exception:
                usb_ok = False
        return web.json_response({"ok": True, "control": ctrl, "usb_pushed": usb_ok})

    async def handle_studio_sleep_image_png(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token, allow_query_token=True):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        if not SLEEP_BIN_FILE.is_file() or SLEEP_BIN_FILE.stat().st_size not in (48000, 96000):
            return web.Response(status=404)
        panel_bin = SLEEP_BIN_FILE.read_bytes()
        if len(panel_bin) == 96000:
            lsb, msb = panel_bin[:48000], panel_bin[48000:]
            lum_lut = {0: 0, 1: 170, 2: 85, 3: 255}
            out_px = bytearray(800 * 480)
            for idx_b in range(48000):
                bl, bm = lsb[idx_b], msb[idx_b]
                base = idx_b * 8
                for bit in range(8):
                    hw = (((bm >> (7 - bit)) & 1) << 1) | ((bl >> (7 - bit)) & 1)
                    out_px[base + bit] = lum_lut[hw]
            img_panel = Image.frombytes("L", (800, 480), bytes(out_px))
        else:
            img_panel = Image.frombytes("1", (800, 480), panel_bin)
        portrait = img_panel.transpose(Image.ROTATE_270)
        buf = io.BytesIO()
        portrait.save(buf, format="PNG")
        return web.Response(body=buf.getvalue(), content_type="image/png")

    async def handle_sleep_bin(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        if not SLEEP_BIN_FILE.is_file() or SLEEP_BIN_FILE.stat().st_size not in (48000, 96000):
            return web.Response(status=404)
        return web.Response(body=SLEEP_BIN_FILE.read_bytes(), content_type="application/octet-stream")

    async def handle_studio_metrics(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        return web.json_response(summarize_metrics())

    async def handle_ui_studio_static(self, request: web.Request) -> web.StreamResponse:
        dist_dir = Path(__file__).resolve().parent.parent / "stickyui_studio" / "dist"
        if not dist_dir.is_dir():
            html = (
                "<!doctype html><meta charset='utf-8'><title>StickyUI Studio 尚未建置</title>"
                "<body style='font-family:sans-serif;max-width:640px;margin:48px auto;line-height:1.6'>"
                "<h2>StickyUI Studio 尚未建置</h2>"
                "<p>請先在專案目錄執行以下指令編譯前端靜態檔：</p>"
                "<pre style='background:#f4f4f1;padding:12px;border-radius:8px'>"
                "cd stickyui_studio &amp;&amp; npm install &amp;&amp; npm run build</pre>"
                "<p><a href='/studio'>← 返回 Sticky 控制中心</a></p></body>"
            )
            return web.Response(text=html, content_type="text/html", charset="utf-8", status=503)
        subpath = request.match_info.get("subpath", "").lstrip("/")
        if not subpath:
            target = dist_dir / "index.html"
        else:
            candidate = (dist_dir / subpath).resolve()
            try:
                candidate.relative_to(dist_dir.resolve())
            except ValueError:
                return web.Response(status=403, text="Forbidden")
            target = candidate if candidate.is_file() else (dist_dir / "index.html")
        if not target.is_file():
            return web.Response(status=404, text="Not Found")
        return web.FileResponse(target)

    async def handle_ui_studio_project_get(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        proj_file = SLEEP_BIN_FILE.parent / "stickyui_project.json"
        if not proj_file.is_file():
            return web.json_response({"ok": False, "error": "project not saved yet"}, status=404)
        try:
            project = json.loads(proj_file.read_text(encoding="utf-8"))
        except Exception as exc:
            return web.json_response({"ok": False, "error": f"read failed: {exc}"}, status=500)
        return web.json_response({"ok": True, "project": project})



    async def handle_studio_export_notes_md(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token, allow_query_token=True):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        memos = load_recent_memos(limit=200)
        grouped: dict[str, list[dict[str, Any]]] = {}
        for m in memos:
            book = str(m.get("book") or m.get("source") or "語音備忘錄").strip() or "語音備忘錄"
            grouped.setdefault(book, []).append(m)
        lines = ["# reTerminal Sticky 讀書筆記與語音備忘錄匯出", ""]
        for book, items in grouped.items():
            lines.append(f"## {book}")
            lines.append("")
            for m in items:
                ts = str(m.get("ts") or "")
                title = str(m.get("title") or "").strip()
                body = str(m.get("body") or "").strip()
                hdr = f"- **[{ts}] {title}**" if title else f"- **[{ts}]**"
                lines.append(hdr)
                if body and body != title:
                    lines.append(f"  {body}")
            lines.append("")
        md = "\n".join(lines)
        return web.Response(
            text=md,
            content_type="text/markdown",
            charset="utf-8",
            headers={"Content-Disposition": 'attachment; filename="sticky_reading_notes.md"'},
        )

    async def handle_studio_stock_search(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        q = (request.query.get("q") or "").strip().lower()
        catalog = [
            ("TWII", "加權指數"), ("0050", "元大台灣50"), ("0056", "元大高股息"), ("00878", "國泰永續高股息"),
            ("2330", "台積電"), ("2317", "鴻海"), ("2454", "聯發科"), ("2308", "台達電"),
            ("2881", "富邦金"), ("2882", "國泰金"), ("2891", "中信金"), ("2382", "廣達"),
            ("3231", "緯創"), ("2303", "聯電"), ("2603", "長榮"), ("006208", "富邦台50"),
            ("SPY", "標普500 ETF"), ("QQQ", "那斯達克100"), ("VOO", "Vanguard S&P 500"),
            ("NVDA", "輝達"), ("AAPL", "蘋果"), ("MSFT", "微軟"), ("GOOGL", "Google"),
            ("AMZN", "亞馬遜"), ("META", "Meta"), ("TSLA", "特斯拉"), ("AMD", "超微"),
            ("TSM", "台積電 ADR"), ("AVGO", "博通"), ("USD/TWD", "美元/台幣"), ("BTC-USD", "比特幣"),
        ]
        seen = {c[0].upper() for c in catalog}
        cfg = load_stocks_config()
        for pg in cfg.get("pages", []):
            for it in pg.get("items", []):
                c = str(it.get("code") or "").strip()
                n = str(it.get("name") or c).strip()
                if c and c.upper() not in seen:
                    catalog.append((c, n))
                    seen.add(c.upper())
        matches = [
            {"code": c, "name": n}
            for c, n in catalog
            if not q or q in c.lower() or q in n.lower()
        ][:12]
        return web.json_response({"ok": True, "items": matches})

    async def handle_ui_studio_project_save(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.sync_token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)
        try:
            body = await request.json()
        except Exception:
            return web.json_response({"ok": False, "error": "invalid json"}, status=400)
        if not isinstance(body, dict) or not isinstance(body.get("pages"), list):
            return web.json_response({"ok": False, "error": "invalid project IR"}, status=400)
        proj_file = SLEEP_BIN_FILE.parent / "stickyui_project.json"
        proj_file.parent.mkdir(parents=True, exist_ok=True)
        tmp = proj_file.with_suffix(".json.tmp")
        tmp.write_text(json.dumps(body, ensure_ascii=False, indent=2), encoding="utf-8")
        tmp.replace(proj_file)
        return web.json_response({"ok": True, "pages": len(body.get("pages", []))})



def build_cors_middleware(env: dict[str, str]):
    raw = clean_env_val(
        "STICKY_CORS_ORIGINS",
        "https://taurus-agent-hw.github.io,http://localhost:3000,http://127.0.0.1:3000",
        env,
    )
    allowed = {o.strip().rstrip("/") for o in raw.split(",") if o.strip()}

    @web.middleware
    async def cors_middleware(request: web.Request, handler):
        origin = (request.headers.get("Origin") or "").rstrip("/")
        allow_origin = origin if (origin and ("*" in allowed or origin in allowed)) else ""
        if request.method == "OPTIONS":
            resp = web.Response(status=204)
        else:
            try:
                resp = await handler(request)
            except web.HTTPException as exc:
                resp = exc
        if allow_origin:
            resp.headers["Access-Control-Allow-Origin"] = allow_origin
            resp.headers["Vary"] = "Origin"
            resp.headers["Access-Control-Allow-Methods"] = "GET,POST,PUT,DELETE,OPTIONS"
            resp.headers["Access-Control-Allow-Headers"] = "Authorization,Content-Type"
            resp.headers["Access-Control-Max-Age"] = "600"
        return resp

    return cors_middleware


def main() -> None:
    env = load_env(ENV_PATH, populate_environ=True)
    host = clean_env_val("STICKY_NOTES_LISTEN_HOST", "127.0.0.1", env)
    port_raw = clean_env_val("STICKY_NOTES_LISTEN_PORT", "8765", env)
    port = int(port_raw) if port_raw.isdigit() else 8765
    srv = NoteServer(env)
    app = web.Application(client_max_size=12 * 1024 * 1024, middlewares=[build_cors_middleware(env)])
    app.on_startup.append(srv.on_startup)
    app.on_cleanup.append(srv.on_cleanup)
    app.router.add_get("/reading-note/health", srv.health)
    app.router.add_post("/reading-note", srv.handle_note)
    app.router.add_post("/voice-command", srv.handle_voice_command)
    app.router.add_get("/sticky-ble-sync", srv.handle_ble_sync)
    app.router.add_get("/sticky-ha-state", srv.handle_ha_state)
    app.router.add_post("/sticky-ha-control", srv.handle_ha_control)
    app.router.add_get("/sticky-studio", srv.handle_studio_page)
    app.router.add_get("/studio", srv.handle_studio_page)
    app.router.add_get("/sticky-sleep-screen.bin", srv.handle_sleep_bin)
    app.router.add_get("/api/studio/state", srv.handle_studio_state)
    app.router.add_get("/api/studio/metrics", srv.handle_studio_metrics)
    app.router.add_post("/api/studio/sleep-image", srv.handle_studio_sleep_image_upload)
    app.router.add_get("/api/studio/sleep-image.png", srv.handle_studio_sleep_image_png)
    app.router.add_put("/api/studio/memos/{memo_id}", srv.handle_studio_update_memo)
    app.router.add_delete("/api/studio/memos/{memo_id}", srv.handle_studio_delete_memo)
    app.router.add_get("/api/studio/audio/{filename}", srv.handle_studio_audio)
    app.router.add_get("/ui-studio", lambda _r: web.HTTPFound("/ui-studio/"))
    app.router.add_get("/ui-studio/", srv.handle_ui_studio_static)
    app.router.add_get("/ui-studio/{subpath:.*}", srv.handle_ui_studio_static)
    app.router.add_get("/api/ui-studio/project", srv.handle_ui_studio_project_get)
    app.router.add_post("/api/ui-studio/project", srv.handle_ui_studio_project_save)
    app.router.add_get("/api/studio/stock-search", srv.handle_studio_stock_search)
    app.router.add_get("/api/studio/export-notes.md", srv.handle_studio_export_notes_md)
    tz_name, _ = active_tz_info()
    print(
        f"Starting Sticky Webhook & Sync Server on http://{host}:{port} (locale={active_locale()}, TZ={tz_name})",
        flush=True,
    )
    web.run_app(app, host=host, port=port, print=None)


if __name__ == "__main__":
    main()
