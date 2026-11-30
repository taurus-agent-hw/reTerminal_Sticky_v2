#include "StickySystemMenuActivity.h"

#include <BatteryMonitor.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <WiFi.h>
#include <esp_partition.h>
#include <sticky_i18n.h>
#include <sticky_multiboot.h>
#include <sticky_preferences.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "fontIds.h"
#include "util/StickyVoiceNote.h"

void enterDeepSleep(bool fromTimeout = false);

StickySystemMenuActivity::StickySystemMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : Activity("StickySystemMenu", renderer, mappedInput) {}

void StickySystemMenuActivity::onEnter() {
  Activity::onEnter();
  selectedIndex = 2;
  queuedNotesCount = sticky_note::voiceNoteManager().countQueuedNotes();
  statusMsg.clear();
  openedAtMs = millis();
  menuLayoutReady = false;
  autoFlushChecked = false;
  requestUpdate();
}

void StickySystemMenuActivity::onExit() {
  Activity::onExit();
}

void StickySystemMenuActivity::openWebStudio() {
  const auto& tr = sticky_i18n::trBundle();
  constexpr esp_partition_subtype_t target = ESP_PARTITION_SUBTYPE_APP_OTA_0;
  if (!sticky_multiboot::isSlotBootable(target)) {
    char errBuf[64];
    snprintf(errBuf, sizeof(errBuf), tr.msg_not_installed_fmt, sticky_multiboot::slotDisplayName(target));
    statusMsg = errBuf;
    requestUpdate();
    return;
  }
  if (!sticky_prefs::getFastSwitch()) {
    char swBuf[64];
    snprintf(swBuf, sizeof(swBuf), tr.msg_switching_fmt, sticky_multiboot::slotDisplayName(target));
    statusMsg = swBuf;
    requestUpdateAndWait();
  }
  APP_STATE.saveToFile();
  Storage.prepareForDeepSleep();
  sticky_multiboot::switchToSlot(target, sticky_multiboot::BootIntent::OpenWebStudio);
}

void StickySystemMenuActivity::triggerQueueFlush() {
  const auto& tr = sticky_i18n::trBundle();
  statusMsg = tr.msg_flushing_notes;
  requestUpdateAndWait();
  const auto rep = sticky_note::voiceNoteManager().flushOfflineQueueDetailed(renderer);
  queuedNotesCount = rep.remaining;
  if (rep.status == sticky_note::FlushStatus::Ok && rep.remaining == 0) {
    statusMsg = tr.msg_flush_done;
  } else if (rep.sent > 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), tr.msg_flush_partial_fmt, rep.sent, rep.remaining);
    statusMsg = buf;
  } else if (rep.status == sticky_note::FlushStatus::Empty) {
    statusMsg = tr.msg_flush_empty;
  } else if (rep.status == sticky_note::FlushStatus::NoUrl) {
    statusMsg = tr.msg_flush_no_url;
  } else if (rep.status == sticky_note::FlushStatus::WifiFailed) {
    statusMsg = tr.msg_flush_wifi_fail;
  } else if (rep.lastHttpCode > 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), tr.msg_flush_http_fail_fmt, rep.lastHttpCode);
    statusMsg = buf;
  } else {
    statusMsg = tr.msg_flush_failed;
  }
  requestUpdate();
}

void StickySystemMenuActivity::executeSelection(const int idx) {
  const auto& tr = sticky_i18n::trBundle();
  if (idx == 2) {
    finish();
    return;
  }
  if (idx == 3) {
    statusMsg = tr.msg_entering_sleep;
    requestUpdateAndWait();
    APP_STATE.saveToFile();
    sticky_multiboot::waitForWakeButtonsRelease(sticky_multiboot::kWakeMaskOkOnly);
    enterDeepSleep(false);
    return;
  }

  const esp_partition_subtype_t target =
      (idx == 1) ? ESP_PARTITION_SUBTYPE_APP_OTA_1 : ESP_PARTITION_SUBTYPE_APP_OTA_0;

  if (!sticky_multiboot::isSlotBootable(target)) {
    char errBuf[64];
    snprintf(errBuf, sizeof(errBuf), tr.msg_not_installed_fmt, sticky_multiboot::slotDisplayName(target));
    statusMsg = errBuf;
    requestUpdate();
    return;
  }

  if (!sticky_prefs::getFastSwitch()) {
    char swBuf[64];
    snprintf(swBuf, sizeof(swBuf), tr.msg_switching_fmt, sticky_multiboot::slotDisplayName(target));
    statusMsg = swBuf;
    requestUpdateAndWait();
  }

  APP_STATE.saveToFile();
  Storage.prepareForDeepSleep();
  sticky_multiboot::switchToSlot(target, sticky_multiboot::BootIntent::Normal);
}

void StickySystemMenuActivity::loop() {
  const bool acceptTap = menuLayoutReady && (millis() - openedAtMs > 250);
  if (menuLayoutReady && !autoFlushChecked) {
    autoFlushChecked = true;
    if (queuedNotesCount > 0 && (gpio.isUsbConnected() || WiFi.status() == WL_CONNECTED)) {
      triggerQueueFlush();
      return;
    }
  }
  constexpr int kItemCount = 4;

  constexpr int kFocusCount = kItemCount + 1;  // 0..3 rows + 4=Close Menu
  if (mappedInput.wasPressed(MappedInputManager::Button::Up)) {
    selectedIndex = (selectedIndex + kFocusCount - 1) % kFocusCount;
    statusMsg.clear();
    requestUpdate();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
    selectedIndex = (selectedIndex + 1) % kFocusCount;
    statusMsg.clear();
    requestUpdate();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (acceptTap &&
      (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasShortPowerReleased())) {
    if (selectedIndex >= kItemCount) { finish(); return; }
    executeSelection(selectedIndex);
    return;
  }

  if (acceptTap && mappedInput.hasTouch()) {
    int tx = 0;
    int ty = 0;
    if (mappedInput.wasScreenTapped(tx, ty)) {
      const bool land = renderer.getScreenWidth() > renderer.getScreenHeight();
      const int footerTop = cardY + cardH - (land ? 48 : 54);
      const int closeX = cardX + cardW - 54;
      const int webW = land ? 92 : 84;
      const int webX = closeX - 8 - webW;
      if (tx >= closeX - 4 && tx <= cardX + cardW && ty >= cardY - 12 && ty <= listTop) {
        haptic_feedback::touchAction();
        finish();
        return;
      }
      if (tx >= webX - 4 && tx < closeX && ty >= cardY - 12 && ty <= listTop) {
        haptic_feedback::touchAction();
        openWebStudio();
        return;
      }
      if (queuedNotesCount > 0) {
        const int qW = 92;
        const int qX = webX - 8 - qW;
        if (tx >= qX - 4 && tx <= qX + qW + 4 && ty >= cardY - 12 && ty <= listTop) {
          haptic_feedback::touchAction();
          triggerQueueFlush();
          return;
        }
      }
      // 12px top buffer safety zone prevents accidental dismiss on single-hand header taps
      if (ty >= cardY - 12 && ty < cardY && tx >= cardX && tx <= cardX + cardW) {
        return;
      }
      if (tx < cardX || tx > cardX + cardW || ty < cardY - 12 || ty > cardY + cardH || ty >= footerTop) {
        haptic_feedback::touchAction();
        finish();
        return;
      }
      if (ty >= listTop && ty < listTop + kItemCount * rowStep) {
        const int idx = (ty - listTop) / rowStep;
        if (idx >= 0 && idx < kItemCount) {
          selectedIndex = idx;
          haptic_feedback::touchAction();
          executeSelection(idx);
          return;
        }
      }
    }
  }
}

void StickySystemMenuActivity::render(RenderLock&&) {
  const auto& tr = sticky_i18n::trBundle();
  const int screenW = renderer.getScreenWidth();
  const int screenH = renderer.getScreenHeight();
  const bool land = screenW > screenH;

  const bool isTransition = !statusMsg.empty() &&
                            (statusMsg == tr.msg_entering_sleep ||
                             statusMsg.rfind("正在切換", 0) == 0 || statusMsg.rfind("Switching", 0) == 0);
  if (isTransition) {
    renderer.clearScreen();
    const int tbw = std::min(420, screenW - 60);
    const int tbx = (screenW - tbw) / 2;
    const int tby = (screenH - 160) / 2;
    renderer.fillRoundedRect(tbx + 4, tby + 4, tbw, 160, 12, Color::LightGray);
    renderer.fillRoundedRect(tbx, tby, tbw, 160, 12, Color::White);
    renderer.drawRoundedRect(tbx, tby, tbw, 160, 2, 12, true);
    renderer.drawCenteredText(UI_12_FONT_ID, tby + 52, statusMsg.c_str(), true);
    const char* sub = (statusMsg == tr.msg_entering_sleep) ? tr.msg_release_wake_ok : tr.msg_wait_2_4s;
    renderer.drawCenteredText(UI_10_FONT_ID, tby + 96, sub, true);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }

  constexpr int kItemCount = 4;
  rowStep = land ? 70 : 76;
  rowH = land ? 58 : 62;
  cardW = land ? std::min(548, screenW - 80) : std::min(432, screenW - 48);
  cardX = (screenW - cardW) / 2;
  cardH = land ? std::min(428, screenH - 36) : 492;
  cardY = std::max(18, (screenH - cardH) / 2);
  listTop = cardY + (land ? 84 : 98);
  const int footerTop = cardY + cardH - (land ? 48 : 54);
  menuLayoutReady = true;

  // Unified Mode A floating card: 6px white halo + 4px shadow + 12px radius 2px border (no full-screen scrim)
  renderer.fillRoundedRect(cardX - 6, cardY - 6, cardW + 12, cardH + 12, 16, Color::White);
  renderer.fillRoundedRect(cardX + 4, cardY + 4, cardW, cardH, 12, Color::LightGray);
  renderer.fillRoundedRect(cardX, cardY, cardW, cardH, 12, Color::White);
  renderer.drawRoundedRect(cardX, cardY, cardW, cardH, 2, 12, true);

  uint16_t pct = 0;
  const bool hasPct = powerManager.readBatteryPercentage(pct);
  const bool usb = gpio.isUsbConnected();
  const bool wifiOn = (WiFi.status() == WL_CONNECTED);

  const int closeSize = 50;
  const int closeX = cardX + cardW - 10 - closeSize;
  const int closeY = cardY + 10;
  const int btnH = 50;
  const int btnY = cardY + 10;
  const int webW = land ? 92 : 84;
  const int webX = closeX - 8 - webW;
  int leftLimit = webX;

  if (queuedNotesCount > 0) {
    const int qW = 92;
    const int qX = webX - 8 - qW;
    leftLimit = qX;
    char qLbl[24];
    snprintf(qLbl, sizeof(qLbl), tr.lbl_queued_short_fmt, static_cast<unsigned>(queuedNotesCount));
    renderer.drawRoundedRect(qX, btnY, qW, btnH, 2, 12, true);
    const std::string qClip = renderer.truncatedText(UI_10_FONT_ID, qLbl, qW - 12);
    const int qTxtW = renderer.getTextWidth(UI_10_FONT_ID, qClip.c_str());
    renderer.drawText(UI_10_FONT_ID, qX + std::max(4, (qW - qTxtW) / 2), btnY + 15, qClip.c_str(), true);
  }

  renderer.drawRoundedRect(webX, btnY, webW, btnH, 2, 12, true);
  const std::string wClip = renderer.truncatedText(UI_10_FONT_ID, tr.pill_web_short, webW - 8);
  const int wTxtW = renderer.getTextWidth(UI_10_FONT_ID, wClip.c_str());
  renderer.drawText(UI_10_FONT_ID, webX + std::max(4, (webW - wTxtW) / 2), btnY + 15, wClip.c_str(), true);

  // Explicit X close button (36x36 pill inside 44x44 touch area, unified hairline border)
  renderer.fillRoundedRect(closeX + 7, closeY + 7, 36, 36, 8, Color::LightGray);
  renderer.drawRoundedRect(closeX + 7, closeY + 7, 36, 36, 1, 8, true);
  const int xcx = closeX + 25;
  const int xcy = closeY + 25;
  renderer.drawLine(xcx - 6, xcy - 6, xcx + 6, xcy + 6, 2, true);
  renderer.drawLine(xcx + 6, xcy - 6, xcx - 6, xcy + 6, 2, true);

  const int hdrMaxW = std::max(80, leftLimit - (cardX + 18) - 8);
  char hdr1[64];
  if (hasPct) {
    snprintf(hdr1, sizeof(hdr1), tr.lbl_bat_fmt, pct, usb ? tr.tag_usb_pwr : "");
  } else {
    snprintf(hdr1, sizeof(hdr1), tr.lbl_bat_na_fmt, usb ? tr.tag_usb_pwr : "");
  }
  renderer.drawText(UI_10_FONT_ID, cardX + 18, cardY + 12,
                    renderer.truncatedText(UI_10_FONT_ID, hdr1, hdrMaxW).c_str(), true);

  char hdr2[80];
  if (wifiOn) {
    snprintf(hdr2, sizeof(hdr2), "Wi-Fi: %s", WiFi.SSID().c_str());
  } else if (queuedNotesCount > 0) {
    snprintf(hdr2, sizeof(hdr2), tr.lbl_queue_pending_fmt, queuedNotesCount);
  } else {
    snprintf(hdr2, sizeof(hdr2), "%s", tr.msg_wifi_off_reading);
  }
  renderer.drawText(UI_10_FONT_ID, cardX + 18, cardY + (land ? 38 : 40),
                    renderer.truncatedText(UI_10_FONT_ID, hdr2, hdrMaxW).c_str(), true);

  renderer.fillRect(cardX + 14, listTop - 10, cardW - 28, 1, true);

  const char* titles[3] = {tr.title_ota0, tr.title_ota1, tr.title_ota2};
  for (int i = 0; i < kItemCount; i++) {
    const int by = listTop + i * rowStep;
    const bool sel = (selectedIndex == i);
    char rowLbl[64];
    if (i < 3) {
      if (i == 2) snprintf(rowLbl, sizeof(rowLbl), tr.lbl_current_fmt, titles[i]);
      else snprintf(rowLbl, sizeof(rowLbl), "%s", titles[i]);
    } else {
      snprintf(rowLbl, sizeof(rowLbl), "%s", tr.btn_deep_sleep);
    }
    const std::string rClip = renderer.truncatedText(UI_12_FONT_ID, rowLbl, cardW - 72);
    const int textOffY = (rowH > 60) ? 16 : 14;
    if (sel) {
      renderer.fillRoundedRect(cardX + 18, by, cardW - 36, rowH, 10, Color::Black);
      renderer.drawText(UI_12_FONT_ID, cardX + 36, by + textOffY, rClip.c_str(), false);
    } else {
      renderer.fillRoundedRect(cardX + 18, by, cardW - 36, rowH, 10, Color::LightGray);
      renderer.drawRoundedRect(cardX + 18, by, cardW - 36, rowH, 1, 10, true);
      renderer.drawText(UI_12_FONT_ID, cardX + 36, by + textOffY, rClip.c_str(), true);
    }
  }

  renderer.fillRect(cardX + 14, footerTop, cardW - 28, 1, true);
  if (selectedIndex >= kItemCount) {
    const int pillW = std::min(cardW - 64, 240);
    const int pillX = cardX + (cardW - pillW) / 2;
    const int pillY = footerTop + 6;
    renderer.fillRoundedRect(pillX, pillY, pillW, 38, 12, Color::Black);
    const char* closeLbl = sticky_i18n::isEnglish() ? "[ X  Close Menu ]" : "[ X  關閉選單 ]";
    renderer.drawCenteredText(UI_10_FONT_ID, pillY + 9, closeLbl, false);
  } else {
    const char* footTxt = !statusMsg.empty() ? statusMsg.c_str() : tr.btn_close_menu_back;
    const std::string fClip = renderer.truncatedText(UI_10_FONT_ID, footTxt, cardW - 24);
    renderer.drawCenteredText(UI_10_FONT_ID, footerTop + 14, fClip.c_str(), true);
  }

  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
