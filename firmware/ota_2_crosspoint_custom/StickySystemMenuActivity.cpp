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

#include <cstdio>

#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "fontIds.h"
#include "util/StickyVoiceNote.h"

void enterDeepSleep(bool fromTimeout = false);

namespace {
constexpr int kItemCount = 4;
}  // namespace

StickySystemMenuActivity::StickySystemMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : Activity("StickySystemMenu", renderer, mappedInput) {}

void StickySystemMenuActivity::onEnter() {
  Activity::onEnter();
  prevOrientation = renderer.getOrientation();
  if (prevOrientation != GfxRenderer::Portrait) {
    renderer.setOrientation(GfxRenderer::Portrait);
  }
  selectedIndex = 2;
  queuedNotesCount = sticky_note::voiceNoteManager().countQueuedNotes();
  statusMsg.clear();
  openedAtMs = millis();
  menuLayoutReady = false;
  requestUpdate();
}

void StickySystemMenuActivity::onExit() {
  if (renderer.getOrientation() != prevOrientation) {
    renderer.setOrientation(prevOrientation);
  }
  Activity::onExit();
}

void StickySystemMenuActivity::triggerQueueFlush() {
  const auto& tr = sticky_i18n::trBundle();
  statusMsg = tr.msg_flushing_notes;
  requestUpdateAndWait();
  const int sent = sticky_note::voiceNoteManager().flushOfflineQueue(renderer);
  queuedNotesCount = sticky_note::voiceNoteManager().countQueuedNotes();
  if (sent > 0 && queuedNotesCount == 0) {
    statusMsg = tr.msg_flush_done;
  } else if (sent > 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), tr.msg_flush_partial_fmt, sent, queuedNotesCount);
    statusMsg = buf;
  } else if (queuedNotesCount == 0) {
    statusMsg = tr.msg_flush_empty;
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

  char swBuf[64];
  snprintf(swBuf, sizeof(swBuf), tr.msg_switching_fmt, sticky_multiboot::slotDisplayName(target));
  statusMsg = swBuf;
  requestUpdateAndWait();

  APP_STATE.saveToFile();
  Storage.prepareForDeepSleep();
  sticky_multiboot::switchToSlot(target, sticky_multiboot::BootIntent::Normal);
}

void StickySystemMenuActivity::loop() {
  // Ignore the release of the gesture that opened the menu during the first 250ms
  const bool acceptTap = menuLayoutReady && (millis() - openedAtMs > 250);

  if (mappedInput.wasPressed(MappedInputManager::Button::Up)) {
    selectedIndex = (selectedIndex + kItemCount - 1) % kItemCount;
    statusMsg.clear();
    requestUpdate();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
    selectedIndex = (selectedIndex + 1) % kItemCount;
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
    executeSelection(selectedIndex);
    return;
  }

  if (acceptTap && mappedInput.hasTouch()) {
    int tx = 0;
    int ty = 0;
    if (mappedInput.wasScreenTapped(tx, ty)) {
      const int footerTop = cardY + cardH - 72;
      if (tx >= cardX && tx <= cardX + cardW && ty >= footerTop && ty <= cardY + cardH && queuedNotesCount > 0) {
        haptic_feedback::touchAction();
        triggerQueueFlush();
        return;
      }
      if (tx < cardX || tx > cardX + cardW || ty < cardY || ty > cardY + cardH || ty >= footerTop) {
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

  const bool isTransition = !statusMsg.empty() &&
                            (statusMsg == tr.msg_entering_sleep || statusMsg == tr.msg_flushing_notes ||
                             statusMsg.rfind("正在切換", 0) == 0 || statusMsg.rfind("Switching", 0) == 0);
  if (isTransition && statusMsg != tr.msg_flushing_notes) {
    renderer.clearScreen();
    renderer.drawRect(30, screenH / 2 - 80, screenW - 60, 160, 2, true);
    renderer.drawCenteredText(UI_12_FONT_ID, screenH / 2 - 28, statusMsg.c_str(), true);
    const char* sub = (statusMsg == tr.msg_entering_sleep) ? tr.msg_release_wake_ok : tr.msg_wait_2_4s;
    renderer.drawCenteredText(UI_10_FONT_ID, screenH / 2 + 16, sub, true);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }

  cardW = std::min(408, screenW - 48);
  cardX = (screenW - cardW) / 2;
  cardH = 500;
  cardY = std::max(40, (screenH - cardH) / 2);
  listTop = cardY + 99;
  menuLayoutReady = true;

  renderer.fillRect(cardX, cardY, cardW, cardH, false);
  renderer.drawRect(cardX, cardY, cardW, cardH, 2, true);

  uint16_t pct = 0;
  const bool hasPct = powerManager.readBatteryPercentage(pct);
  const bool usb = gpio.isUsbConnected();
  const bool wifiOn = (WiFi.status() == WL_CONNECTED);

  char hdr1[64];
  if (hasPct) {
    snprintf(hdr1, sizeof(hdr1), tr.lbl_bat_fmt, pct, usb ? tr.tag_usb_pwr : "");
  } else {
    snprintf(hdr1, sizeof(hdr1), tr.lbl_bat_na_fmt, usb ? tr.tag_usb_pwr : "");
  }
  renderer.drawText(UI_10_FONT_ID, cardX + 18, cardY + 14, hdr1, true);

  char hdr2[80];
  if (wifiOn) {
    snprintf(hdr2, sizeof(hdr2), "Wi-Fi: %s", WiFi.SSID().c_str());
  } else if (queuedNotesCount > 0) {
    snprintf(hdr2, sizeof(hdr2), tr.lbl_queue_pending_fmt, queuedNotesCount);
  } else {
    snprintf(hdr2, sizeof(hdr2), "%s", tr.msg_wifi_off_reading);
  }
  renderer.drawText(UI_10_FONT_ID, cardX + 18, cardY + 42, hdr2, true);
  renderer.drawLine(cardX + 14, cardY + 76, cardX + cardW - 14, cardY + 76, true);

  const char* titles[3] = {tr.title_ota0, tr.title_ota1, tr.title_ota2};
  for (int i = 0; i < kItemCount; i++) {
    const int by = listTop + i * rowStep;
    const bool sel = (selectedIndex == i);
    char rowLbl[56];
    if (i < 3) {
      if (i == 2) snprintf(rowLbl, sizeof(rowLbl), tr.lbl_current_fmt, titles[i]);
      else snprintf(rowLbl, sizeof(rowLbl), "%s (ota_%d)", titles[i], i);
    } else {
      snprintf(rowLbl, sizeof(rowLbl), "%s", tr.btn_deep_sleep);
    }
    if (sel) {
      renderer.fillRect(cardX + 18, by, cardW - 36, rowH, true);
      renderer.drawText(UI_12_FONT_ID, cardX + 36, by + 18, rowLbl, false);
    } else {
      renderer.drawRect(cardX + 18, by, cardW - 36, rowH, true);
      renderer.drawText(UI_12_FONT_ID, cardX + 36, by + 18, rowLbl, true);
    }
  }

  renderer.drawLine(cardX + 14, cardY + cardH - 72, cardX + cardW - 14, cardY + cardH - 72, true);
  if (!statusMsg.empty()) {
    renderer.drawCenteredText(UI_10_FONT_ID, cardY + cardH - 50, statusMsg.c_str(), true);
  } else if (queuedNotesCount > 0) {
    char foot[64];
    snprintf(foot, sizeof(foot), tr.btn_flush_queue_fmt, queuedNotesCount);
    renderer.drawCenteredText(UI_10_FONT_ID, cardY + cardH - 50, foot, true);
  } else {
    renderer.drawCenteredText(UI_10_FONT_ID, cardY + cardH - 50, tr.btn_close_menu_back, true);
  }

  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
