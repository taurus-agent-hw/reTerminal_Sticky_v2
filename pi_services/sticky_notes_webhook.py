#!/usr/bin/env python3
"""OpenClaw + Gemini + Nextcloud webhook server & Burst Wi-Fi sync endpoint for Sticky Tri-Boot."""

from __future__ import annotations

import asyncio
import base64
import datetime as dt
import hashlib
import hmac
import json
import os
import re
import subprocess
from collections import OrderedDict
from pathlib import Path
from typing import Any

import aiohttp
from aiohttp import web

from sticky_stock_feed import (
    ENV_PATH,
    active_locale,
    active_tz_info,
    bump_control_stocks_rev,
    clean_env_val,
    get_ha_state,
    get_sync_snapshot,
    load_env,
    normalize_locale,
    now_local,
    read_control_state,
    save_notice_packet,
    update_stock_slot,
    write_control_state,
)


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
    """Normalize Tri-Boot v2.1 metadata fields alongside backward-compatible keys."""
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
    return {
        "note_id": str(meta.get("note_id") or ""),
        "recorded_at": str(meta.get("recorded_at") or ""),
        "book_file": str(meta.get("book_file") or ""),
        "book_title": str(meta.get("book_title") or ""),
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
) -> tuple[str | None, str | None, str]:
    """Send WAV + page metadata to Gemini for TC transcription + insight."""
    if not keys:
        return None, None, "no GEMINI_API_KEY configured"

    b64_audio = base64.b64encode(wav_bytes).decode("ascii")
    is_en = active_locale() == "en-US"
    if is_en:
        page_ctx = (
            norm_meta["current_page_text"]
            if norm_meta["has_text_layer"] and norm_meta["current_page_text"]
            else "(Bitmap/scanned page without embedded text layer; focus on the spoken audio.)"
        )
        prompt = (
            "Act as a concise reading research assistant in **English**.\n"
            "Return a pure JSON object (no markdown code fences) in the format:\n"
            '{"transcript": "cleaned verbatim transcript with punctuation", '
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
            '{"transcript": "語音逐字稿（修正同音錯字並補上標點）", '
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
        "generationConfig": {"temperature": 0.2},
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
                        return parsed.get("transcript", ""), parsed.get("summary", ""), "ok"
                    except Exception:
                        return cand, "", "raw"
                last_err = f"HTTP {resp.status}: {txt[:200]}"
        except Exception as exc:
            last_err = str(exc)
    return None, None, last_err


def render_note_markdown(
    ts: dt.datetime,
    norm_meta: dict[str, Any],
    transcript: str | None,
    summary: str | None,
    audio_rel: str,
    ai_status: str,
) -> str:
    is_en = active_locale() == "en-US"
    book = norm_meta["book_title"] or ("Untitled Book" if is_en else "未命名書籍")
    chapter = norm_meta["chapter_title"] or "—"
    page = norm_meta["page"]
    total_pages = norm_meta["total_pages"]
    pct = norm_meta["reading_progress_pct"]
    secs = norm_meta["duration_sec"]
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
    transcript: str | None,
    summary: str | None,
    ai_status: str,
) -> dict[str, str]:
    nc_base = Path(clean_env_val("NEXTCLOUD_READING_NOTES_DIR", "./reading_notes/nextcloud", env))
    oc_base = Path(clean_env_val("OPENCLAW_READING_NOTES_DIR", "./reading_notes/openclaw", env))
    month_dir = ts.strftime("%Y-%m")
    slug = safe_slug(norm_meta["book_title"])
    audio_name = f"{ts.strftime('%Y%m%d_%H%M%S')}_{slug[:32]}.wav"

    nc_parent = nc_base if nc_base.exists() else nc_base.parent
    uid = nc_parent.stat().st_uid if (nc_parent.exists() and hasattr(os, "getuid")) else 0
    gid = nc_parent.stat().st_gid if (nc_parent.exists() and hasattr(os, "getgid")) else 0

    audio_rel = f"_audio/{month_dir}/{audio_name}"
    nc_md_path = nc_base / month_dir / f"{slug}.md"
    nc_audio_path = nc_base / audio_rel
    oc_md_path = oc_base / f"{ts.strftime('%Y-%m-%d')}_{slug}.md"

    md_block = render_note_markdown(ts, norm_meta, transcript, summary, audio_rel, ai_status)

    for target_dir in [nc_md_path.parent, nc_audio_path.parent]:
        target_dir.mkdir(parents=True, exist_ok=True)
        if hasattr(os, "chown"):
            try:
                os.chown(target_dir, uid, gid)
            except PermissionError:
                pass

    nc_audio_path.write_bytes(wav_bytes)
    if hasattr(os, "chown"):
        try:
            os.chown(nc_audio_path, uid, gid)
        except PermissionError:
            pass

    title_str = norm_meta["book_title"] or slug
    header = f"# {title_str} Reading Notes\n\n" if active_locale() == "en-US" else f"# {title_str} 閱讀筆記\n\n"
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

    return {"nextcloud_md": str(nc_md_path), "nextcloud_wav": str(nc_audio_path), "openclaw_md": str(oc_md_path)}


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

    def _authorized(self, request: web.Request, expected: str) -> bool:
        if not expected:
            return self._is_loopback_direct(request)
        got = request.headers.get("Authorization", "")
        return hmac.compare_digest(got, f"Bearer {expected}")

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

            if action == "update_stock_slot":
                page = self._parse_int(payload.get("page"), 0)
                slot = self._parse_int(payload.get("slot"), 0)
                code = str(payload.get("code") or "").strip()
                name = str(payload.get("name") or "").strip()
                market = str(payload.get("market") or "auto").strip().lower()
                res = await update_stock_slot(page, slot, code, name=name, market=market)
                return web.json_response(
                    {"ok": True, "action": action, "updated": res["updated"], "control": res["control"]}
                )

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
                if not patch:
                    return web.json_response({"ok": False, "error": "missing locale or timezone"}, status=400)
                patch["prefs_rev"] = int(cur.get("prefs_rev", 0)) + 1
                patch["stocks_rev"] = int(cur.get("stocks_rev", 0)) + 1
                ctrl = write_control_state(patch)
                snap = await get_sync_snapshot(force=True)
                return web.json_response(
                    {"ok": True, "action": action, "control": ctrl, "locale": snap["locale"], "timezone": snap["timezone"]}
                )

            if action == "force_refresh":
                snap = await get_sync_snapshot(force=True)
                ctrl = bump_control_stocks_rev()
                return web.json_response(
                    {"ok": True, "action": action, "cached_at": snap["cached_at"], "control": ctrl}
                )

            return web.json_response({"ok": False, "error": f"unknown action: {action}"}, status=400)
        except ValueError as exc:
            return web.json_response({"ok": False, "error": str(exc)}, status=400)

    async def handle_note(self, request: web.Request) -> web.Response:
        if not self._authorized(request, self.token):
            return web.json_response({"ok": False, "error": "unauthorized"}, status=401)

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

        if len(wav_bytes) <= 44:
            return web.json_response({"ok": False, "error": "empty audio"}, status=400)

        audio_digest = hashlib.sha256(wav_bytes).hexdigest()[:16]
        if audio_digest in self.recent_hashes:
            cached = self.recent_hashes[audio_digest]
            return web.json_response({**cached, "dedup": True})

        norm_meta = normalize_meta(meta)
        now = now_local()
        transcript: str | None = None
        summary: str | None = None
        ai_status = "pending"

        assert self.session is not None
        try:
            transcript, summary, ai_status = await asyncio.wait_for(
                call_gemini_audio(self.session, self.gemini_keys, wav_bytes, norm_meta),
                timeout=22.5,
            )
        except asyncio.TimeoutError:
            ai_status = "timeout (>22s), saved raw audio"

        paths = write_outputs(self.env, now, norm_meta, wav_bytes, transcript, summary, ai_status)
        asyncio.get_running_loop().run_in_executor(None, scan_nextcloud, self.env)
        summary_short = make_short_summary(summary, transcript)

        # Synchronize latest AI reading note onto Pi notice feed so ota_0 BLE/Wi-Fi & Home Assistant show it cleanly
        is_en = active_locale() == "en-US"
        book_short = (norm_meta["book_title"] or ("E-Book" if is_en else "電子書"))[:24]
        n_title = (f"AI Note: {book_short}" if is_en else f"AI 讀書筆記：{book_short}")[:40]
        if summary_short:
            n_body = f"[{book_short}] {summary_short}" if is_en else f"《{book_short}》{summary_short}"
        else:
            n_body = (
                f"[{book_short}] p.{norm_meta['page']}/{norm_meta['total_pages']} voice note archived."
                if is_en
                else f"《{book_short}》第 {norm_meta['page']}/{norm_meta['total_pages']} 頁語音筆記已歸檔。"
            )
        save_notice_packet(n_title, n_body)
        bump_control_stocks_rev()

        print(
            f"[{now.isoformat()}] Saved note for '{norm_meta['book_title']}' p.{norm_meta['page']} "
            f"({len(wav_bytes)} B) -> {ai_status}",
            flush=True,
        )

        resp_payload = {
            "ok": True,
            "ai_status": ai_status,
            "summary_short": summary_short,
            "paths": paths,
        }
        self.recent_hashes[audio_digest] = resp_payload
        if len(self.recent_hashes) > 64:
            self.recent_hashes.popitem(last=False)
        return web.json_response(resp_payload)


def main() -> None:
    env = load_env(ENV_PATH, populate_environ=True)
    host = clean_env_val("STICKY_NOTES_LISTEN_HOST", "127.0.0.1", env)
    port_raw = clean_env_val("STICKY_NOTES_LISTEN_PORT", "8765", env)
    port = int(port_raw) if port_raw.isdigit() else 8765
    srv = NoteServer(env)
    app = web.Application(client_max_size=6 * 1024 * 1024)
    app.on_startup.append(srv.on_startup)
    app.on_cleanup.append(srv.on_cleanup)
    app.router.add_get("/reading-note/health", srv.health)
    app.router.add_post("/reading-note", srv.handle_note)
    app.router.add_get("/sticky-ble-sync", srv.handle_ble_sync)
    app.router.add_get("/sticky-ha-state", srv.handle_ha_state)
    app.router.add_post("/sticky-ha-control", srv.handle_ha_control)
    tz_name, _ = active_tz_info()
    print(
        f"Starting Sticky Webhook & Sync Server on http://{host}:{port} (locale={active_locale()}, TZ={tz_name})",
        flush=True,
    )
    web.run_app(app, host=host, port=port, print=None)


if __name__ == "__main__":
    main()
