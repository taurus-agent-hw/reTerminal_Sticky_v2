#pragma once

#include <BatteryMonitor.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <cstdio>
#include <esp_partition.h>

#include "sticky_board.h"
#include "sticky_gfx.h"
#include "sticky_multiboot.h"
#include "sticky_preferences.h"
#include "sticky_sleep_calendar.h"
#include "sticky_sleep_image.h"

namespace sticky_menu {

struct MenuConfig {
  int selfSlotIndex;          // 0=ota_0, 1=ota_1, 2=ota_2
  const char* connStatusLine; // Displayed ONLY inside expanded menu header
  const char* extraBtnLabel = nullptr;  // Optional action pill (e.g. Web Studio / Sleep mode)
  void (*onExtraAction)() = nullptr;
  void (*onSleepRequest)() = nullptr;   // Optional board-specific sleep teardown hook
};

class SystemMenu {
 public:
  static constexpr int kRowCount = 4;  // ota_0, ota_1, ota_2, Deep Sleep

  bool open = false;
  int selected = 0;
  char errorMsg[64] = "";

  explicit SystemMenu(int selfIdx) : selected(selfIdx) {}

  void toggle(int defaultIdx) {
    open = !open;
    if (open) {
      selected = defaultIdx;
      errorMsg[0] = '\0';
    }
  }

  // Returns true if screen needs repaint (caller performs FAST_REFRESH)
  bool handleInput(InputManager&, freeink::FreeInkDisplay& disp,
                   const sticky_gfx::Canvas& canvas, const MenuConfig& cfg,
                   bool okShortPressed, bool upPressed, bool downPressed,
                   bool hasTap, int tapX, int tapY) {
    if (!open) return false;

    if (upPressed) {
      selected = (selected + kRowCount - 1) % kRowCount;
      errorMsg[0] = '\0';
      return true;
    }
    if (downPressed) {
      selected = (selected + 1) % kRowCount;
      errorMsg[0] = '\0';
      return true;
    }
    if (okShortPressed) {
      execute(selected, disp, canvas, cfg);
      return true;
    }
    if (hasTap) {
      // Optional top-right compact action pill inside header (y:156..226, x:270..432)
      if (cfg.extraBtnLabel && cfg.onExtraAction &&
          tapX >= 270 && tapX <= 436 && tapY >= 164 && tapY <= 228) {
        open = false;
        errorMsg[0] = '\0';
        cfg.onExtraAction();
        return true;
      }
      // Card bounds x:[36..444], y:[156..656], 4 list rows y:[255..566], footer divider y=584
      if (tapX < 36 || tapX > 444 || tapY < 156 || tapY > 656 || tapY >= 584) {
        open = false;
        errorMsg[0] = '\0';
        return true;
      }
      if (tapY >= 255 && tapY < 567) {
        const int idx = (tapY - 255) / 78;
        if (idx >= 0 && idx < kRowCount) {
          selected = idx;
          execute(idx, disp, canvas, cfg);
          return true;
        }
      }
    }
    return false;
  }

  void drawOverlay(const sticky_gfx::Canvas& canvas, const BatteryMonitor& battery,
                   const MenuConfig& cfg) const {
    if (!open) return;

    constexpr int cardX = 36;
    constexpr int cardY = 156;
    constexpr int cardW = 408;
    constexpr int cardH = 500;

    canvas.fillRect(cardX, cardY, cardW, cardH, false);
    canvas.drawRect(cardX, cardY, cardW, cardH, 2, true);

    const auto& tr = sticky_i18n::trBundle();
    uint16_t pct = 0;
    const bool hasPct = battery.readPercentageChecked(pct);
    const bool chg = battery.isCharging();
    const bool vbus = sticky_board::isVbusAdcPresent();
    const char* powerTag = chg ? tr.tag_charging : (vbus ? tr.tag_usb_pwr : "");
    char hdr1[64];
    if (hasPct) {
      snprintf(hdr1, sizeof(hdr1), tr.lbl_bat_fmt, pct, powerTag);
    } else {
      snprintf(hdr1, sizeof(hdr1), tr.lbl_bat_na_fmt, powerTag);
    }
    canvas.drawText(kFont20, cardX + 18, cardY + 12, hdr1, true);
    canvas.drawText(kFont20, cardX + 18, cardY + 42, cfg.connStatusLine ? cfg.connStatusLine : "", true);
    if (cfg.extraBtnLabel && cfg.onExtraAction) {
      constexpr int bx = 276;
      constexpr int by = 166;
      constexpr int bw = 156;
      constexpr int bh = 36;
      canvas.drawRect(bx, by, bw, bh, 2, true);
      canvas.drawCenteredText(kFont20, bx + bw / 2, by + 6, cfg.extraBtnLabel, true, true);
    }
    canvas.drawHLine(cardX + 14, cardY + 76, cardW - 28, 1, true);

    const char* titles[3] = {
        tr.title_ota0,
        tr.title_ota1,
        tr.title_ota2,
    };

    for (int i = 0; i < kRowCount; ++i) {
      const int by = cardY + 99 + i * 78;
      const bool sel = (selected == i);
      char label[56];
      if (i < 3) {
        if (i == cfg.selfSlotIndex) {
          snprintf(label, sizeof(label), tr.lbl_current_fmt, titles[i]);
        } else {
          snprintf(label, sizeof(label), "%s (ota_%d)", titles[i], i);
        }
      } else {
        snprintf(label, sizeof(label), "%s", tr.btn_deep_sleep);
      }

      if (sel) {
        canvas.fillRect(cardX + 18, by, cardW - 36, 64, true);
        canvas.drawText(kFont26, cardX + 36, by + 14, label, false);
      } else {
        canvas.drawRect(cardX + 18, by, cardW - 36, 64, 1, true);
        canvas.drawText(kFont26, cardX + 36, by + 14, label, true);
      }
    }

    canvas.drawHLine(cardX + 14, cardY + cardH - 72, cardW - 28, 1, true);
    if (errorMsg[0] != '\0') {
      canvas.drawCenteredText(kFont20, cardX + cardW / 2, cardY + cardH - 50, errorMsg, true);
    } else {
      canvas.drawCenteredText(kFont20, cardX + cardW / 2, cardY + cardH - 50,
                              tr.btn_close_menu_tap, true);
    }
  }

  static void drawTransitionBox(freeink::FreeInkDisplay& disp,
                                const sticky_gfx::Canvas& canvas,
                                const char* title, const char* subtitle) {
    canvas.clear(true);
    canvas.drawRect(30, 310, 420, 160, 2, true);
    canvas.drawCenteredText(kFont26, 240, 355, title, true, true);
    canvas.drawCenteredText(kFont20, 240, 405, subtitle, true);
    disp.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
  }

  static void showTransitionAndReboot(
      freeink::FreeInkDisplay& disp, const sticky_gfx::Canvas& canvas,
      esp_partition_subtype_t target,
      sticky_multiboot::BootIntent intent = sticky_multiboot::BootIntent::Normal) {
    const auto& tr = sticky_i18n::trBundle();
    char msg[64];
    snprintf(msg, sizeof(msg), tr.msg_switching_fmt, sticky_multiboot::slotDisplayName(target));
    drawTransitionBox(disp, canvas, msg, tr.msg_wait_2_4s);
    sticky_multiboot::switchToSlot(target, intent);
  }

  [[noreturn]] static void enterMenuSafeDeepSleep(freeink::FreeInkDisplay& disp,
                                                  const sticky_gfx::Canvas& canvas) {
    uint8_t* fb = disp.getFrameBuffer();
    uint64_t sleepTimerUs = 0ULL;
    if (sticky_prefs::getSleepMode() == sticky_prefs::SleepMode::Calendar) {
      struct tm loc{};
      uint32_t nowEp = 0;
#if SOC_I2C_NUM > 1
      Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      const bool hasTm = sticky_sleep_calendar::readCurrentLocalTm(Wire1, loc, &nowEp);
#else
      Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      const bool hasTm = sticky_sleep_calendar::readCurrentLocalTm(Wire, loc, &nowEp);
#endif
      sticky_prefs::setSleepCalendarActive(true);
      sleepTimerUs = sticky_sleep_calendar::computeSleepUsToNextMidnight(nowEp);
      if (fb) {
        sticky_sleep_calendar::renderStyle2Calendar(fb, hasTm ? &loc : nullptr);
        disp.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      }
    } else {
      sticky_prefs::setSleepCalendarActive(false);
      if (fb && sticky_sleep_image::loadFromFlash(fb, sticky_sleep_image::kFrameBytes)) {
        disp.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
      } else {
        const auto& tr = sticky_i18n::trBundle();
        drawTransitionBox(disp, canvas, tr.msg_entering_sleep, tr.msg_release_wake_ok);
      }
    }
    sticky_multiboot::waitForWakeButtonsRelease(sticky_multiboot::kWakeMaskOkOnly);
    disp.deepSleep();
    freeink::PowerManager::powerDownRailsForSleep();
    sticky_multiboot::enterSafeDeepSleep(sticky_multiboot::kWakeMaskOkOnly, sleepTimerUs);
  }

 private:
  void execute(int idx, freeink::FreeInkDisplay& disp, const sticky_gfx::Canvas& canvas,
               const MenuConfig& cfg) {
    if (idx == cfg.selfSlotIndex) {
      open = false;
      errorMsg[0] = '\0';
      return;
    }
    if (idx == 3) {
      open = false;
      if (cfg.onSleepRequest) {
        cfg.onSleepRequest();
      } else {
        enterMenuSafeDeepSleep(disp, canvas);
      }
      return;
    }

    static constexpr esp_partition_subtype_t kTargets[3] = {
        ESP_PARTITION_SUBTYPE_APP_OTA_0,
        ESP_PARTITION_SUBTYPE_APP_OTA_1,
        ESP_PARTITION_SUBTYPE_APP_OTA_2,
    };
    const esp_partition_subtype_t target = kTargets[idx];
    if (!sticky_multiboot::isSlotBootable(target)) {
      snprintf(errorMsg, sizeof(errorMsg), sticky_i18n::trBundle().msg_not_installed_fmt,
               sticky_multiboot::slotDisplayName(target));
      return;
    }
    open = false;
    showTransitionAndReboot(disp, canvas, target, sticky_multiboot::BootIntent::Normal);
  }
};

}  // namespace sticky_menu
