#pragma once

// Unified Tri-Boot Localization & Shared NVS Preference Store (ota_0, ota_1, ota_2).
// Baseline: zh-TW (Traditional Chinese), with full en-US fallback & live NVS switching.
// Shared NVS namespace "sticky_boot" bridges ota_0, ota_1 (no SD card), and ota_2.

#include <Arduino.h>
#include <cstdint>
#include <cstring>
#include <nvs.h>
#include <nvs_flash.h>

namespace sticky_i18n {

static constexpr const char* kSharedNvsNs = "sticky_boot";
static constexpr const char* kNvsKeyLocale = "locale";
static constexpr const char* kNvsKeyLocaleRev = "locale_rev";

enum class Locale : uint8_t {
  ZhTw = 0,
  EnUs = 1,
};

inline void ensureNvsInit() {
  static bool ready = false;
  if (ready) return;
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  ready = true;
}

inline Locale parseLocale(const char* raw, Locale fallback = Locale::ZhTw) {
  if (!raw || raw[0] == '\0' || (raw[0] == '$' && raw[1] == '{')) return fallback;
  while (*raw == ' ' || *raw == '\t') ++raw;
  if (strncasecmp(raw, "en", 2) == 0) return Locale::EnUs;
  if (strncasecmp(raw, "zh", 2) == 0 || strncasecmp(raw, "tw", 2) == 0 ||
      strncasecmp(raw, "tc", 2) == 0 || strncasecmp(raw, "hant", 4) == 0) {
    return Locale::ZhTw;
  }
  return fallback;
}

inline const char* localeCode(Locale loc) {
  return (loc == Locale::EnUs) ? "en-US" : "zh-TW";
}

inline Locale& activeLocaleRef() {
  static Locale sLoc = Locale::ZhTw;
  return sLoc;
}

inline Locale activeLocale() { return activeLocaleRef(); }
inline bool isEn() { return activeLocaleRef() == Locale::EnUs; }

inline bool saveLocaleToNvs(Locale loc) {
  ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(kSharedNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
  uint8_t prev = 0xFF;
  const bool hadPrev = (nvs_get_u8(h, kNvsKeyLocale, &prev) == ESP_OK);
  const uint8_t next = static_cast<uint8_t>(loc);
  if (!hadPrev || prev != next) {
    nvs_set_u8(h, kNvsKeyLocale, next);
    uint8_t rev = 0;
    nvs_get_u8(h, kNvsKeyLocaleRev, &rev);
    nvs_set_u8(h, kNvsKeyLocaleRev, static_cast<uint8_t>(rev + 1));
    nvs_commit(h);
  }
  nvs_close(h);
  return true;
}

inline bool loadLocaleFromNvs(Locale& outLoc, uint8_t* outRev = nullptr) {
  ensureNvsInit();
  nvs_handle_t h = 0;
  if (nvs_open(kSharedNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  uint8_t raw = 0;
  const esp_err_t err = nvs_get_u8(h, kNvsKeyLocale, &raw);
  if (outRev) {
    uint8_t r = 0;
    if (nvs_get_u8(h, kNvsKeyLocaleRev, &r) == ESP_OK) *outRev = r;
  }
  nvs_close(h);
  if (err != ESP_OK) return false;
  outLoc = (raw == static_cast<uint8_t>(Locale::EnUs)) ? Locale::EnUs : Locale::ZhTw;
  return true;
}

inline Locale setActiveLocale(Locale loc, bool persistNvs = true) {
  activeLocaleRef() = loc;
  if (persistNvs) saveLocaleToNvs(loc);
  return loc;
}

inline Locale bootInitLocale(const char* compileDefault = "zh-TW") {
  Locale loc = parseLocale(compileDefault, Locale::ZhTw);
  Locale nvsLoc = loc;
  if (loadLocaleFromNvs(nvsLoc)) {
    loc = nvsLoc;
  }
  activeLocaleRef() = loc;
  return loc;
}

struct Bundle {
  // Shared System Menu & MultiBoot
  const char* title_ota0;
  const char* title_ota1;
  const char* title_ota2;
  const char* title_unknown_sys;
  const char* lbl_current_fmt;
  const char* btn_deep_sleep;
  const char* lbl_bat_fmt;
  const char* lbl_bat_na_fmt;
  const char* tag_charging;
  const char* tag_usb_pwr;
  const char* tag_low_bat;
  const char* btn_close_menu_tap;
  const char* btn_close_menu_ok;
  const char* btn_close_menu_back;
  const char* msg_switching_fmt;
  const char* msg_wait_2_4s;
  const char* msg_entering_sleep;
  const char* msg_release_wake_ok;
  const char* msg_not_installed_fmt;

  // ota_0 Dashboard & USB Secondary Display
  const char* weekdays[7];
  const char* lbl_low_bat_warn_fmt;
  const char* lbl_indoor_env_fmt;
  const char* title_notice_default;
  const char* lbl_board_standby;
  const char* msg_notice_welcome;
  const char* msg_wait_quote;
  const char* lbl_preset_list;
  const char* msg_ble_waiting;
  const char* msg_ble_connected;
  const char* msg_ble_standby;
  const char* msg_ble_restored;
  const char* msg_wifi_no_url;
  const char* msg_wifi_syncing;
  const char* msg_wifi_synced_fmt;
  const char* msg_wifi_failed;
  const char* msg_usb_streaming;
  const char* title_usb_display;
  const char* lbl_usb_spec;
  const char* msg_usb_waiting;
  const char* msg_ota1_not_ready;
  const char* pill_rec_memo;
  const char* pill_memos;
  const char* pill_voice_asst;
  const char* pill_web_cfg;
  const char* btn_back_clock;
  const char* title_memo_rec;
  const char* msg_memo_rec_hint;
  const char* btn_memo_stop_save;
  const char* btn_memo_cancel;
  const char* msg_memo_cancelled;
  const char* msg_memo_uploading;
  const char* msg_memo_saved;
  const char* msg_memo_queued;
  const char* title_web_studio;
  const char* msg_web_connecting;
  const char* btn_web_exit;
  const char* lbl_ap_pass_fmt;
  const char* lbl_ap_hidden_tag;
  const char* msg_ap_scan_qr;
  const char* title_agenda;
  const char* msg_agenda_empty;
  const char* lbl_sun_fmt;
  const char* lbl_queued_short_fmt;
  const char* btn_delete_short;
  const char* title_del_confirm;
  const char* msg_del_confirm;
  const char* btn_confirm_del;
  const char* msg_memo_deleted;
  const char* pill_local_cfg;
  const char* pill_web_short;
  const char* title_local_settings;
  const char* btn_settings_done;
  const char* btn_prev_page;
  const char* btn_next_page;
  const char* lbl_weather_outdoor_fmt;
  const char* lbl_weather_outdoor_pop_fmt;
  const char* btn_refresh_short;
  const char* lbl_eco_approx;
  const char* lbl_night_saver;

  // ota_1 Voice & Home Control
  const char* title_voice;
  const char* title_home_ctrl;
  const char* lbl_home_hint;
  const char* title_dev_status;
  const char* msg_fast_ptt_conn;
  const char* msg_va_standby;
  const char* msg_va_listening;
  const char* msg_va_listening_sec_fmt;
  const char* msg_va_thinking;
  const char* msg_va_done;
  const char* msg_va_cancelled;
  const char* lbl_err_prefix;
  const char* lbl_voice_reply_default;
  const char* lbl_timer_default;
  const char* lbl_timer_running_fmt;
  const char* lbl_ask_prefix;
  const char* msg_prompt_ok_voice;
  const char* msg_prompt_menu;
  const char* btn_stop_voice;
  const char* btn_start_voice;
  const char* lbl_state_on;
  const char* lbl_state_off;
  const char* lbl_nav_p1_footer;
  const char* lbl_nav_p2_footer;
  const char* lbl_bat_status_fmt;
  const char* lbl_volt_curr_fmt;
  const char* lbl_in_temp_fmt;
  const char* lbl_in_hum_fmt;
  const char* lbl_out_temp_fmt;
  const char* lbl_wifi_ap;
  const char* lbl_wifi_disc;
  const char* msg_ap_guide;
  const char* lbl_time_fmt;
  const char* btn_pinned_on;
  const char* btn_pinned_off;
  const char* btn_ap_reboot;
  const char* btn_ap_open;
  const char* msg_reboot_wifi;
  const char* msg_ap_opened;
  const char* msg_sleep_return_board;
  const char* msg_ha_not_conn;
  const char* msg_lowbat_return;
  const char* msg_idle_return;
  const char* btn_text_only_on;
  const char* btn_text_only_off;
  const char* btn_stop_submit_voice;
  const char* btn_cancel_voice;
  const char* msg_va_submitting;
  const char* lbl_brightness;
  const char* lbl_color_temp;
  const char* lbl_fan_speed_fmt;
  const char* lbl_speaker_vol_fmt;
  const char* lbl_back;

  // ota_2 Reader System Menu & Voice Notes
  const char* msg_wifi_off_reading;
  const char* lbl_queue_pending_fmt;
  const char* btn_flush_queue_fmt;
  const char* msg_flushing_notes;
  const char* msg_flush_done;
  const char* msg_flush_partial_fmt;
  const char* msg_flush_empty;
  const char* msg_flush_failed;
  const char* msg_flush_no_url;
  const char* msg_flush_wifi_fail;
  const char* msg_flush_http_fail_fmt;
  const char* btn_flush_row_fmt;
  const char* banner_rec_quiet;
  const char* banner_rec_normal;
  const char* btn_stop_rec;
  const char* msg_oom;
  const char* msg_mic_fail;
  const char* msg_rec_too_short;
  const char* msg_uploading_note;
  const char* msg_note_saved_flushed;
  const char* msg_note_saved;
  const char* msg_note_queued;
  const char* msg_note_failed;

  // Revamp unified labels
  const char* btn_home_lock_on;
  const char* btn_home_lock_off;
  const char* lbl_outdoor_live_fmt;
  const char* lbl_forecast_hdr;
  const char* msg_voice_exec_done;
  const char* msg_voice_home_ok;
};

inline const Bundle& trBundle(Locale loc = activeLocale()) {
  static const Bundle kZhTw = {
      "時鐘看板",
      "家電面板",
      "電子書櫃",
      "未知系統",
      "%s · 目前",
      "待機休眠",
      "電量: %u%%%s",
      "電量: --%%%s",
      " (充電中)",
      " (USB供電)",
      " (低電量)",
      "▲▼ 選取 · OK 確認 · 點外部關閉",
      "▲▼ 選取 · OK 確認 · 點外部關閉",
      "▲▼ 選取 · OK 確認 · 點外部關閉",
      "正在切換至 %s...",
      "請稍候 2～4 秒...",
      "正在進入深度休眠...",
      "放開按鍵後進入休眠 (按 OK 喚醒)",
      "尚未安裝: %s",

      {"週日", "週一", "週二", "週三", "週四", "週五", "週六"},
      "低電量 %u%%",
      "室內 %.1f°C%s   ·   濕度 %.0f%%",
      "最新通知",
      "看板待命",
      "平時維持低功耗看板；插上電腦推送封包即自動切換為外接副屏。\n左右滑動或按 UP / DOWN 切換時鐘與 3 頁持股，\n短按側鍵 OK 可直通語音對話終端。",
      "等待報價",
      "預設清單",
      "BLE: 等待樹莓派連線推播",
      "BLE: 樹莓派已連線同步",
      "BLE: 待命中 (已有近期推播)",
      "BLE: 已恢復看板待命",
      "Wi-Fi: 尚未設定同步端點",
      "Wi-Fi 同步行情中...",
      "Wi-Fi: 已完成同步 (%s)",
      "Wi-Fi: 同步失敗 (將自動重試)",
      "USB: 921600 副屏串流中",
      "USB Serial 外接副屏",
      "埠速 921600 baud · 800×480",
      "等待樹莓派／PC 推送畫面封包...",
      "語音系統 (ota_1) 尚未就緒",
      "● 錄製備忘",
      "備忘錄",
      "語音助理",
      "網頁設定",
      "返回時鐘",
      "● 語音備忘錄錄製中",
      "按 OK 或點左鍵完成，按 UP 或點右鍵取消",
      "■ 錄製中 · 完成",
      "× 取消",
      "已取消錄音",
      "● 上傳音訊並由 AI 轉錄備忘錄...",
      "✓ AI 備忘錄已存 SD 卡",
      "○ 已存離線佇列，連網後自動轉換",
      "Sticky 網頁管理與設定模式",
      "連線 Wi-Fi / 啟動安全熱點中...",
      "點擊返回看板",
      "熱點密碼: %s",
      "(隱藏熱點)",
      "手機掃描 QR 連入熱點後開啟網址",
      "今日行程",
      "今日尚無行程或待辦",
      "日出 %02d:%02d · 日落 %02d:%02d",
      "待傳(%u)",
      "刪除",
      "刪除此則備忘錄？",
      "將移除 SD 卡紀錄與待傳音訊",
      "確認刪除",
      "✓ 已刪除備忘錄",
      "設定",
      "網頁",
      "本機快速設定",
      "完成返回",
      "上一頁",
      "下一頁",
      "室外 %s %d°~%d°",
      "室外 %s %d°~%d° · 降雨 %u%%",
      "↻ 更新",
      "~ 5m 省電模式",
      "夜間節電 · 按任意鍵看時間",

      "語音對話",
      "家電控制",
      "點擊切換開關  |  左右滑動切換頁面",
      "設備狀態",
      "Fast-PTT 連線中，請準備說話...",
      "待機中 — 短按 OK 或點擊下方按鈕開始對話",
      "● 錄製 / 聆聽中...",
      "● 聆聽中 · %02ds",
      "思考回覆中...",
      "已完成回覆（60 秒無操作將自動切換省電看板）",
      "已取消 — 短按 OK 或點擊下方重新對話",
      "錯誤: ",
      "(語音回覆)",
      "計時器",
      "計時中: %s (%ld:%02ld)",
      "問:",
      "短按 OK 開始語音對話",
      "長按 OK 或點右上角 ••• 切換系統",
      "錄製聆聽中... (點擊此處取消)",
      "點擊開始語音對話",
      "● 開啟",
      "○ 關閉",
      "← 語音對話  |  裝置狀態 →",
      "← 家電控制",
      "電池: %s%s",
      "電壓: %s mV  電流: %s mA",
      "室內溫度: %s °C",
      "室內濕度: %s %%",
      "室外溫度: %s °C  %s",
      "配網熱點 (reTerminal-Sticky)",
      "未連線",
      "連線 reTerminal-Sticky 開啟 192.168.4.1",
      "時間: %Y-%m-%d %H:%M:%S",
      "釘選目前畫面",
      "釘選目前畫面",
      "重啟並重連 Wi-Fi",
      "手動開啟配網熱點",
      "正在重啟並重連 Wi-Fi...",
      "配網熱點已開啟: reTerminal-Sticky (192.168.4.1)",
      "正在退回看板並進入深度休眠...",
      "HA 尚未連線，短按 OK 重試",
      "低電量保護，正在切回看板...",
      "閒置已達時限，正在切回看板...",
      "僅文字回覆: 開 (不播小愛)",
      "僅文字回覆: 關 (小愛播報)",
      "■ 停止送出",
      "× 取消",
      "↑ 音訊傳送與語音辨識中...",
      "亮度",
      "色溫",
      "風速 %d 檔",
      "音量 %d%%",
      "← 返回",

      "Wi-Fi: 已關閉 (省電閱讀)",
      "待補傳語音佇列: %d 筆 (/notes/queue)",
      "[ 一鍵補傳 %d 筆離線筆記 ]",
      "正在補傳離線筆記...",
      "離線筆記補傳與歸檔完成",
      "已歸檔 %d 筆，剩餘 %d 筆",
      "目前無待傳離線筆記",
      "補傳失敗，請檢查網路",
      "尚未設定筆記伺服器網址",
      "無法連線 Wi-Fi，請檢查網路",
      "上傳失敗 (HTTP %d)",
      "補傳離線筆記 (%d)",
      "● 錄音中 (限60秒) [靜音 | 點右上 ■ 或按 OK 結束]",
      "● 錄音中 (限60秒) [點右上 ■ 或按 OK 結束]",
      "■ 結束",
      "✗ 記憶體不足",
      "✗ 麥克風啟動失敗",
      "錄音過短，已取消",
      "↑ 傳送與歸檔 AI 筆記中...",
      "✓ 筆記已歸檔 (已補傳佇列)",
      "✓ 筆記已歸檔",
      "○ 已存離線佇列，連網自動補傳",
      "✗ 傳送與暫存失敗，請重試",

      "純家電鎖定: 開 (不回時鐘)",
      "純家電鎖定: 關 (閒置回時鐘)",
      "室外 %s %.1f° · 降雨 %u%%",
      "未來 3 時段",
      "✓ 語音指令已完成",
      "✓ 已控制家電",
  };

  static const Bundle kEnUs = {
      "Clock Board",
      "Smart Home",
      "Bookshelf",
      "Unknown",
      "%s · Active",
      "Sleep",
      "Battery: %u%%%s",
      "Battery: --%%%s",
      " (Charging)",
      " (USB Power)",
      " (Low Bat)",
      "UP/DOWN Sel · OK · Tap Outside",
      "UP/DOWN Sel · OK · Tap Outside",
      "UP/DOWN Sel · OK · Tap Outside",
      "Switching to %s...",
      "Please wait 2-4 sec...",
      "Entering Deep Sleep...",
      "Release button to sleep (Press OK to wake)",
      "Not installed: %s",

      {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"},
      "Low Bat %u%%",
      "Indoor %.1f°C%s   ·   Hum %.0f%%",
      "Latest Notice",
      "Standby",
      "Low-power BLE dashboard; auto-switches to USB display on host stream.\nSwipe or press UP / DOWN to flip clock & 3 stock pages.\nShort-press OK for instant Fast-PTT voice chat.",
      "Pending",
      "Default",
      "BLE: Waiting for Pi sync",
      "BLE: Connected & synced",
      "BLE: Standby (synced)",
      "BLE: Dashboard restored",
      "Wi-Fi: Sync URL not set",
      "Wi-Fi syncing quotes...",
      "Wi-Fi: Synced (%s)",
      "Wi-Fi: Sync failed (will retry)",
      "USB: 921600 stream active",
      "USB Secondary Display",
      "921600 baud · 800x480",
      "Waiting for Pi / PC frame stream...",
      "Voice slot (ota_1) not installed",
      "● Record",
      "Memos",
      "Voice AI",
      "Web Setup",
      "Clock",
      "● Recording Voice Memo",
      "OK/Left to save, UP/Right to cancel",
      "■ REC · Save",
      "× Cancel",
      "Recording cancelled",
      "● Uploading for AI transcription...",
      "✓ AI memo saved to SD",
      "○ Queued offline, converts when online",
      "Sticky Web Studio Mode",
      "Starting Wi-Fi / Secure AP...",
      "Tap to Exit Web Setup",
      "AP Pass: %s",
      "(Hidden)",
      "Scan QR to join AP, then open URL",
      "Today's Agenda",
      "No agenda events today",
      "Rise %02d:%02d · Set %02d:%02d",
      "Queue(%u)",
      "Delete",
      "Delete this memo?",
      "Removes SD record & queued audio",
      "Confirm",
      "✓ Memo deleted",
      "Setup",
      "Web",
      "Device Settings",
      "Done",
      "Prev",
      "Next",
      "Out %s %d°~%d°",
      "Out %s %d°~%d° · %u%%",
      "↻ Sync",
      "~ 5m Eco Mode",
      "Night Saver · Press Key",

      "Voice Chat",
      "Home Control",
      "Tap to toggle  |  Swipe left/right for pages",
      "Device Status",
      "Fast-PTT connecting, speak after beep...",
      "Standby - Short-press OK or tap below to talk",
      "● Listening...",
      "● Listening · %02ds",
      "Thinking...",
      "Reply complete (auto-returns in 60s when idle)",
      "Cancelled - Short-press OK or tap below",
      "Error: ",
      "(Voice Reply)",
      "Timer",
      "Timer: %s (%ld:%02ld)",
      "Q:",
      "Short-press OK to start voice chat",
      "Hold OK or tap top-right ••• to switch OS",
      "Listening... (Tap here to cancel)",
      "Tap to Start Voice Chat",
      "● ON",
      "○ OFF",
      "← Voice Chat  |  Device Status →",
      "← Home Control",
      "Battery: %s%s",
      "Voltage: %s mV  Current: %s mA",
      "Indoor Temp: %s °C",
      "Indoor Hum: %s %%",
      "Outdoor: %s °C  %s",
      "Hotspot (reTerminal-Sticky)",
      "Disconnected",
      "Join reTerminal-Sticky -> 192.168.4.1",
      "Time: %Y-%m-%d %H:%M:%S",
      "Pin Current Screen",
      "Pin Current Screen",
      "Reboot & Reconnect Wi-Fi",
      "Start Captive Portal AP",
      "Rebooting to reconnect Wi-Fi...",
      "Hotspot active: reTerminal-Sticky (192.168.4.1)",
      "Returning to dashboard & sleeping...",
      "HA not connected, press OK to retry",
      "Low battery, returning to dashboard...",
      "Idle timeout, returning to dashboard...",
      "Text-Only: ON (No Speaker)",
      "Text-Only: OFF (Play TTS)",
      "■ Stop & Send",
      "× Cancel",
      "↑ Submitting voice query...",
      "Brightness",
      "Color Temp",
      "Speed Level %d",
      "Volume %d%%",
      "← Back",

      "Wi-Fi: Off (Offline Reading)",
      "Queued notes: %d (/notes/queue)",
      "[ Upload %d Queued Note(s) ]",
      "Uploading queued notes...",
      "Queued notes uploaded & archived",
      "Archived %d, remaining %d",
      "No queued offline notes",
      "Upload failed, check Wi-Fi",
      "Note server URL not set",
      "Wi-Fi connect failed",
      "Upload failed (HTTP %d)",
      "Upload Notes (%d)",
      "● REC (Max 60s) [Silent | Tap ■ or OK to stop]",
      "● REC (Max 60s) [Tap ■ or press OK to stop]",
      "■ Stop",
      "✗ Out of PSRAM",
      "✗ Mic init failed",
      "Too short, cancelled",
      "↑ Uploading & archiving AI note...",
      "✓ Note archived (+queue flushed)",
      "✓ Note archived",
      "○ Saved to offline queue",
      "✗ Save/upload failed, retry",

      "Panel Lock: ON (Stay Here)",
      "Panel Lock: OFF (Auto Clock)",
      "Out %s %.1f° · Rain %u%%",
      "Next 3 Slots",
      "✓ Voice Command Done",
      "✓ Home Device Updated",
  };

  return (loc == Locale::EnUs) ? kEnUs : kZhTw;
}

}  // namespace sticky_i18n
