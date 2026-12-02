#!/usr/bin/env python3
"""Raspberry Pi BLE dashboard pusher (user-timezone clock, TW/US stocks, 13:38 freeze, notice) for Sticky ota_0."""

from __future__ import annotations

import argparse
import asyncio
import datetime as dt
import hashlib
import json
import time
from typing import Any

from bleak import BleakClient, BleakScanner

from sticky_stock_feed import (
    SYNC_CACHE_FILE,
    _as_taipei,
    append_metric_event,
    build_env_packet,
    build_time_packet,
    fetch_all_stock_pages,
    fetch_ha_agenda,
    is_tw_close_freeze_window,
    is_tw_market_hours,
    is_us_market_or_tw_premarket,
    load_notice_packet,
    now_local,
    read_control_state,
    read_sync_cache,
    resolve_scheduled_page,
    write_sync_cache,
)

SERVICE_UUID = "7e570001-6b61-4d42-9c31-535449434b59"
RX_CHAR_UUID = "7e570002-6b61-4d42-9c31-535449434b59"
TX_CHAR_UUID = "7e570003-6b61-4d42-9c31-535449434b59"
TARGET_NAME = "reTerminal-Sticky"


def _match_sticky(dev, adv) -> bool:
    if dev.name == TARGET_NAME:
        return True
    uuids = [u.lower() for u in (adv.service_uuids or [])]
    return SERVICE_UUID.lower() in uuids


async def find_sticky_device(timeout: float = 10.0):
    return await BleakScanner.find_device_by_filter(_match_sticky, timeout=timeout)


async def write_packets_to_device(dev, packets: list[dict[str, Any]]) -> bool:
    telem_samples: list[dict[str, Any]] = []

    def _on_tx(_sender: Any, data: bytearray) -> None:
        try:
            obj = json.loads(bytes(data).decode("utf-8", errors="ignore"))
            if isinstance(obj, dict) and "bat" in obj:
                telem_samples.append(obj)
        except Exception:
            pass

    async with BleakClient(dev, timeout=6.0) as client:
        try:
            await client.start_notify(TX_CHAR_UUID, _on_tx)
        except Exception:
            pass
        mtu_chunk = max(180, min(480, int(getattr(client, "mtu_size", 185) or 185) - 3))
        total_pkts = len(packets)
        for idx, pkt in enumerate(packets):
            raw = (json.dumps(pkt, ensure_ascii=False, separators=(",", ":")) + "\n").encode("utf-8")
            is_last_pkt = (idx + 1 == total_pkts)
            for off in range(0, len(raw), mtu_chunk):
                is_final_chunk = is_last_pkt and (off + mtu_chunk >= len(raw))
                await client.write_gatt_char(
                    RX_CHAR_UUID, raw[off : off + mtu_chunk], response=is_final_chunk
                )
                if off + mtu_chunk < len(raw):
                    await asyncio.sleep(0.008)
            await asyncio.sleep(0.01)
        if not telem_samples:
            try:
                raw_tx = await client.read_gatt_char(TX_CHAR_UUID)
                _on_tx(TX_CHAR_UUID, bytearray(raw_tx))
            except Exception:
                pass
        else:
            await asyncio.sleep(0.05)
        try:
            await client.stop_notify(TX_CHAR_UUID)
        except Exception:
            pass
    if telem_samples:
        append_metric_event("ota0", telem_samples[-1])
    print(f"Pushed {len(packets)} BLE packets to {dev.address} ({dev.name})", flush=True)
    return True


async def push_packets(packets: list[dict[str, Any]], timeout: float = 12.0) -> bool:
    dev = await find_sticky_device(timeout=timeout)
    if dev is None:
        print("Sticky BLE peripheral not found (device may be in Deep Sleep or another ota slot).", flush=True)
        return False
    return await write_packets_to_device(dev, packets)


def compute_digest(
    pgs: list[dict[str, Any]], notice: dict[str, Any] | str, close_freeze: bool = False
) -> str:
    blob = json.dumps(
        {"pages": pgs, "notice": notice, "close_freeze": close_freeze},
        ensure_ascii=False,
        sort_keys=True,
    )
    return hashlib.sha256(blob.encode("utf-8")).hexdigest()


async def stock_refresh_worker(state: dict[str, Any]) -> None:
    """Background worker: polls TWSE/YF during TW market, US NY session, and 13:38 Taipei post-close freeze."""
    last_fetch = now_local()
    last_tw = _as_taipei(last_fetch)
    last_us_mode = is_us_market_or_tw_premarket(last_fetch)
    postclose_done_date: dt.date | None = (
        last_tw.date() if (last_tw.weekday() < 5 and last_tw.time() >= dt.time(13, 38)) else None
    )

    while True:
        await asyncio.sleep(30.0)
        now = now_local()
        tw_now = _as_taipei(now)
        in_tw = is_tw_market_hours(now)
        in_us = is_us_market_or_tw_premarket(now)
        mode_switched = in_us != last_us_mode
        elapsed = (now - last_fetch).total_seconds()

        need_tw_poll = in_tw and elapsed >= 180
        need_us_poll = in_us and elapsed >= 300
        need_postclose_1338 = (
            tw_now.weekday() < 5
            and tw_now.time() >= dt.time(13, 38)
            and postclose_done_date != tw_now.date()
        )
        if not (need_tw_poll or need_us_poll or need_postclose_1338 or mode_switched):
            continue
        try:
            new_pages = await fetch_all_stock_pages(now)
            write_sync_cache(new_pages, now)
            state["pages"] = new_pages
            if need_postclose_1338:
                postclose_done_date = tw_now.date()
                state["close_freeze_pending"] = True
            state["payload_digest"] = compute_digest(
                new_pages, state["notice"], bool(state.get("close_freeze_pending", False))
            )
            last_fetch = now
            last_us_mode = in_us
        except Exception as exc:
            print(f"Stock refresh warning: {exc}", flush=True)


async def daemon_loop(
    args: argparse.Namespace, initial_pages: list[dict[str, Any]], initial_notice: dict[str, Any]
) -> None:
    init_freeze = is_tw_close_freeze_window()
    init_notice_sig = f"{initial_notice.get('title','')}|{initial_notice.get('ts','')}|{initial_notice.get('body','')}"
    state: dict[str, Any] = {
        "pages": initial_pages,
        "notice": initial_notice,
        "notice_sig": init_notice_sig,
        "close_freeze_pending": init_freeze,
        "payload_digest": compute_digest(initial_pages, initial_notice, init_freeze),
    }
    init_ctrl = read_control_state()
    last_ctrl_stocks_rev = int(init_ctrl.get("stocks_rev", 0))
    last_prefs_rev = int(init_ctrl.get("prefs_rev", 0))
    last_page_seq = int(init_ctrl.get("target_page_seq", 0))
    last_cache_mtime = SYNC_CACHE_FILE.stat().st_mtime if SYNC_CACHE_FILE.exists() else 0.0
    last_pushed_digest = ""
    last_push_mono = 0.0
    last_seen_mono = 0.0
    last_scan_restart_mono = time.monotonic()
    last_env_refresh_mono = 0.0
    last_sched_slot = ""
    cached_env_pkt: dict[str, Any] = await build_env_packet(now_local())
    cached_agenda: list[dict[str, str]] = await fetch_ha_agenda(now_local(), limit=5)

    found_dev = None
    found_evt = asyncio.Event()

    def on_detect(dev, adv) -> None:
        nonlocal found_dev
        if _match_sticky(dev, adv):
            found_dev = dev
            found_evt.set()

    scanner = BleakScanner(detection_callback=on_detect)
    scanner_running = False
    bg_task = asyncio.create_task(stock_refresh_worker(state))
    try:
        await scanner.start()
        scanner_running = True
        print("Passive BLE listener started (user-TZ clock, TW + NY US market-hours, HA control & 13:38 freeze)...", flush=True)
        while True:
            ctrl = read_control_state()
            ctrl_rev = int(ctrl.get("stocks_rev", 0))
            prefs_rev = int(ctrl.get("prefs_rev", 0))
            cache_mtime = SYNC_CACHE_FILE.stat().st_mtime if SYNC_CACHE_FILE.exists() else 0.0
            if ctrl_rev != last_ctrl_stocks_rev or prefs_rev != last_prefs_rev or cache_mtime > last_cache_mtime + 0.05:
                _, cached_pages, _ = read_sync_cache()
                if cached_pages is None and prefs_rev != last_prefs_rev:
                    cached_pages = await fetch_all_stock_pages(now_local())
                    write_sync_cache(cached_pages, now_local())
                if cached_pages:
                    state["pages"] = cached_pages
                    state["payload_digest"] = compute_digest(
                        state["pages"], state["notice"], bool(state.get("close_freeze_pending", False))
                    )
                last_ctrl_stocks_rev = ctrl_rev
                last_cache_mtime = SYNC_CACHE_FILE.stat().st_mtime if SYNC_CACHE_FILE.exists() else cache_mtime

            cur_notice = load_notice_packet()
            cur_notice_sig = f"{cur_notice.get('title','')}|{cur_notice.get('ts','')}|{cur_notice.get('body','')}"
            if cur_notice_sig != state["notice_sig"]:
                state["notice"] = cur_notice
                state["notice_sig"] = cur_notice_sig
                state["payload_digest"] = compute_digest(
                    state["pages"], cur_notice, bool(state.get("close_freeze_pending", False))
                )

            try:
                await asyncio.wait_for(found_evt.wait(), timeout=15.0)
            except asyncio.TimeoutError:
                # Periodically cycle scanner so Linux BlueZ never suppresses duplicate advertisements
                if scanner_running and (time.monotonic() - last_scan_restart_mono) >= 45.0:
                    await scanner.stop()
                    await scanner.start()
                    last_scan_restart_mono = time.monotonic()
                continue

            found_evt.clear()
            dev = found_dev
            now_mono = time.monotonic()
            adv_gap = now_mono - last_seen_mono if last_seen_mono > 0 else 999.0
            last_seen_mono = now_mono

            ctrl = read_control_state()
            cur_page_seq = int(ctrl.get("target_page_seq", 0))
            cur_prefs_rev = int(ctrl.get("prefs_rev", 0))
            page_changed = cur_page_seq > last_page_seq
            prefs_changed = cur_prefs_rev != last_prefs_rev
            woke_from_sleep = adv_gap >= 10.0
            content_changed = state["payload_digest"] != last_pushed_digest
            due_by_interval = (now_mono - last_push_mono) >= max(30, args.interval)
            sched_match = resolve_scheduled_page(now_local(), ctrl)
            sched_changed = (sched_match is not None and sched_match[0] != last_sched_slot)
            if not (woke_from_sleep or content_changed or page_changed or prefs_changed or sched_changed or due_by_interval):
                if scanner_running and (now_mono - last_scan_restart_mono) >= 15.0:
                    await scanner.stop()
                    await scanner.start()
                    last_scan_restart_mono = now_mono
                await asyncio.sleep(0.5)
                continue

            if (now_mono - last_env_refresh_mono) >= 900.0 or prefs_changed or content_changed:
                try:
                    cached_env_pkt = await build_env_packet(now_local())
                    cached_agenda = await fetch_ha_agenda(now_local(), limit=5)
                    last_env_refresh_mono = now_mono
                except Exception:
                    pass

            send_freeze = bool(state.get("close_freeze_pending", False)) or is_tw_close_freeze_window()
            batch: list[dict[str, Any]] = [
                build_time_packet(),
                {
                    "t": "prefs",
                    "sleep_mode": str(ctrl.get("sleep_mode") or "calendar"),
                    "clock_view": int(ctrl.get("clock_view", 0)),
                    "day_include_clock": bool(ctrl.get("day_include_clock", False)),
                    "home_panel_lock": bool(ctrl.get("home_panel_lock", False)),
                    "power_profile": str(ctrl.get("power_profile") or "balanced"),
                    "flip_180": bool(ctrl.get("flip_180", False)),
                    "rot_mode": int(ctrl.get("rot_mode", 4 if ctrl.get("flip_180", False) else 0)),
                    "buzzer_enabled": bool(ctrl.get("buzzer_enabled", True)),
                    "vad_auto_stop": bool(ctrl.get("vad_auto_stop", False)),
                    "rotate_sec": int(ctrl.get("rotate_sec", 20)),
                    "prefs_rev": cur_prefs_rev,
                    "sleep_img_rev": int(ctrl.get("sleep_img_rev", 0)),
                },
            ]
            if content_changed or prefs_changed or woke_from_sleep or last_push_mono == 0 or send_freeze:
                if cached_env_pkt:
                    batch.append(cached_env_pkt)
                batch.append({"t": "agenda", "items": cached_agenda})
                batch.extend(state["pages"])
                batch.append(cur_notice)
            if page_changed:
                batch.append({"t": "page", "p": int(ctrl.get("target_page", 0))})
            elif sched_changed and sched_match is not None:
                batch.append({"t": "page", "p": int(sched_match[1])})
            if send_freeze:
                batch.append({"t": "close_freeze"})
            done_pkt: dict[str, Any] = {"t": "sync_done"}
            if send_freeze:
                done_pkt["close_freeze"] = True
            batch.append(done_pkt)

            if scanner_running:
                await scanner.stop()
                scanner_running = False
            try:
                await write_packets_to_device(dev, batch)
                last_push_mono = time.monotonic()
                last_seen_mono = last_push_mono
                if page_changed:
                    last_page_seq = cur_page_seq
                if sched_changed and sched_match is not None:
                    last_sched_slot = sched_match[0]
                if prefs_changed:
                    last_prefs_rev = cur_prefs_rev
                if state.get("close_freeze_pending"):
                    state["close_freeze_pending"] = False
                    state["payload_digest"] = compute_digest(state["pages"], state["notice"], False)
                last_pushed_digest = state["payload_digest"]
            except Exception as exc:
                print(f"BLE push error: {exc}", flush=True)
                if any(k in str(exc) for k in ("UNLIKELY_ERROR", "Insufficient", "Authentication", "Encryption", "14")):
                    print("[BLE-HINT] v2.8.2 requires one-time 6-digit Passkey pairing. Run: bash pi_services/pair_sticky_ble.sh", flush=True)
            finally:
                found_evt.clear()
                if not scanner_running:
                    await scanner.start()
                    scanner_running = True
                    last_scan_restart_mono = time.monotonic()
    finally:
        bg_task.cancel()
        if scanner_running:
            await scanner.stop()


async def run_async(args: argparse.Namespace) -> int:
    now = now_local()
    pages = await fetch_all_stock_pages(now)
    write_sync_cache(pages, now)
    if args.fetch_only:
        for p in pages:
            print(f"=== Page {p['p']}: {p['title']} ({p['ts']}) ===")
            for c, n, z, d in p["items"]:
                print(f"  {c:<8} {n:<16} {z:>10}  {d}")
        return 0

    notice = load_notice_packet(args.notice_title, args.notice_body)
    packets: list[dict[str, Any]] = [build_time_packet(now), *pages, notice]
    if is_tw_close_freeze_window(now):
        packets.append({"t": "close_freeze"})
        packets.append({"t": "sync_done", "close_freeze": True})
    else:
        packets.append({"t": "sync_done"})

    if args.once:
        ok = await push_packets(packets)
        return 0 if ok else 2

    await daemon_loop(args, pages, notice)
    return 0


def main() -> None:
    ap = argparse.ArgumentParser(description="Push clock, TW/US stocks, and notice to Sticky ota_0 via BLE.")
    ap.add_argument("--fetch-only", action="store_true", help="Fetch & print 3 stock pages without BLE")
    ap.add_argument("--once", action="store_true", help="Push once and exit")
    ap.add_argument("--interval", type=int, default=60, help="Loop interval in seconds (default 60)")
    ap.add_argument("--notice-title", default=None)
    ap.add_argument("--notice-body", default=None)
    args = ap.parse_args()
    raise SystemExit(asyncio.run(run_async(args)))


if __name__ == "__main__":
    main()
