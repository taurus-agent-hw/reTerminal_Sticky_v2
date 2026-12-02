#pragma once

#include <BatteryMonitor.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <cstdio>
#include <esp_partition.h>

#include "sticky_board.h"
#include "sticky_frame_cache.h"
#include "sticky_gfx.h"
#include "sticky_multiboot.h"
#include "sticky_preferences.h"
#include "sticky_sleep_calendar.h"
#include "sticky_sleep_image.h"

namespace sticky_menu {

struct MenuConfig {
  int selfSlotIndex;          // 0=ota_0, 1=ota_1, 2=ota_2
  const char* connStatusLine; // Displayed ONLY inside expanded menu header
  const char* extraBtnLabel = nullptr;   // Primary header action pill (e.g. Local Settings / Web Studio)
  void (*onExtraAction)() = nullptr;
  const char* extraBtn2Label = nullptr;  // Optional second header action pill (e.g. Web Studio)
  void (*onExtraAction2)() = nullptr;
  void (*onSleepRequest)() = nullptr;    // Optional board-specific sleep teardown hook
  bool hasCalendarTelem = false;
  sticky_sleep_calendar::CalendarFooterTelemetry calendarTelem{};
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

  struct MenuGeom {
    int cardX, cardY, cardW, cardH;
    int listTop, rowStep, rowH, footerTop;
    int b1x, b1w, b2x, b2w, bx, bw, by, bh;
    int closeX, closeY, closeSize;
    int hdrTextMaxW;
    bool hasTwo;
  };

  static MenuGeom calcGeom(const sticky_gfx::Canvas& canvas, const MenuConfig& cfg) {
    MenuGeom g{};
    const int cw = canvas.width();
    const int ch = canvas.height();
    const bool land = canvas.isLandscape();
    g.cardW = land ? 548 : 432;
    g.cardH = land ? 428 : 492;
    g.cardX = sticky_ui_theme::align4((cw - g.cardW) / 2);
    g.cardY = sticky_ui_theme::align4((ch - g.cardH) / 2);
    g.listTop = g.cardY + (land ? 84 : 98);
    g.rowStep = land ? 72 : 76;
    g.rowH = 60;
    g.footerTop = g.cardY + g.cardH - (land ? 48 : 56);
    g.hasTwo = (cfg.extraBtnLabel && cfg.onExtraAction &&
                cfg.extraBtn2Label && cfg.onExtraAction2);
    g.closeSize = 50;
    g.closeX = g.cardX + g.cardW - 10 - g.closeSize;
    g.closeY = g.cardY + 10;
    g.by = g.cardY + 10;
    g.bh = 50;
    g.b2w = land ? 92 : 84;
    g.b1w = land ? 92 : 84;
    g.b2x = g.closeX - 8 - g.b2w;
    g.b1x = g.b2x - 8 - g.b1w;
    g.bw = land ? 116 : 104;
    g.bx = g.closeX - 8 - g.bw;
    const int leftLimit = g.hasTwo ? g.b1x : ((cfg.extraBtnLabel && cfg.onExtraAction) ? g.bx : g.closeX);
    g.hdrTextMaxW = std::max(80, leftLimit - (g.cardX + 18) - 8);
    return g;
  }

  // Returns true if screen needs repaint (caller performs FAST_REFRESH)
  bool handleInput(InputManager&, freeink::FreeInkDisplay& disp,
                   const sticky_gfx::Canvas& canvas, const MenuConfig& cfg,
                   bool okShortPressed, bool upPressed, bool downPressed,
                   bool hasTap, int tapX, int tapY) {
    if (!open) return false;

    constexpr int kFocusCount = kRowCount + 1;  // 0..3 rows + 4=Close Menu
    if (upPressed) {
      selected = (selected + kFocusCount - 1) % kFocusCount;
      errorMsg[0] = '\0';
      return true;
    }
    if (downPressed) {
      selected = (selected + 1) % kFocusCount;
      errorMsg[0] = '\0';
      return true;
    }
    if (okShortPressed) {
      if (selected >= kRowCount) {
        open = false;
        errorMsg[0] = '\0';
        return true;
      }
      execute(selected, disp, canvas, cfg);
      return true;
    }
    if (hasTap) {
      const MenuGeom g = calcGeom(canvas, cfg);
      // Explicit top-right close button (44x44 touch target)
      if (tapX >= g.closeX - 4 && tapX <= g.cardX + g.cardW &&
          tapY >= g.cardY - 12 && tapY <= g.listTop) {
        open = false;
        errorMsg[0] = '\0';
        return true;
      }
      // Optional header compact action pill(s)
      if (g.hasTwo) {
        if (tapX >= g.b1x - 4 && tapX <= g.b1x + g.b1w + 4 && tapY >= g.cardY - 12 && tapY <= g.listTop) {
          open = false;
          errorMsg[0] = '\0';
          cfg.onExtraAction();
          return true;
        }
        if (tapX >= g.b2x - 4 && tapX <= g.b2x + g.b2w + 4 && tapY >= g.cardY - 12 && tapY <= g.listTop) {
          open = false;
          errorMsg[0] = '\0';
          cfg.onExtraAction2();
          return true;
        }
      } else if (cfg.extraBtnLabel && cfg.onExtraAction &&
                 tapX >= g.bx - 6 && tapX < g.closeX && tapY >= g.cardY - 12 && tapY <= g.listTop) {
        open = false;
        errorMsg[0] = '\0';
        cfg.onExtraAction();
        return true;
      }
      // 12px top buffer safety zone prevents accidental dismiss when tapping top header pills
      if (tapY >= g.cardY - 12 && tapY < g.cardY && tapX >= g.cardX && tapX <= g.cardX + g.cardW) {
        return false;
      }
      if (tapX < g.cardX || tapX > g.cardX + g.cardW || tapY < g.cardY - 12 ||
          tapY > g.cardY + g.cardH || tapY >= g.footerTop) {
        open = false;
        errorMsg[0] = '\0';
        return true;
      }
      if (tapY >= g.listTop && tapY < g.listTop + kRowCount * g.rowStep) {
        const int idx = (tapY - g.listTop) / g.rowStep;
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

    const MenuGeom g = calcGeom(canvas, cfg);

    // Floating card with clean outer halo (no full-screen scrim so displayWindow updates ONLY card rect)
    canvas.fillRoundRectColor(g.cardX - 6, g.cardY - 6, g.cardW + 12, g.cardH + 12,
                              16, sticky_ui_theme::G0);
    canvas.fillRoundRectDither1Bit(g.cardX + 4, g.cardY + 4, g.cardW, g.cardH, 12, 25);
    canvas.fillRoundRectColor(g.cardX, g.cardY, g.cardW, g.cardH, 12, sticky_ui_theme::G0);
    canvas.drawRoundRectColor(g.cardX, g.cardY, g.cardW, g.cardH, 12, 2, sticky_ui_theme::G3);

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
    canvas.drawTextColor(kFont20, g.cardX + 18, g.cardY + 12, hdr1,
                         sticky_ui_theme::G3, false, g.hdrTextMaxW);
    canvas.drawTextColor(kFont20, g.cardX + 18, g.cardY + 38,
                         cfg.connStatusLine ? cfg.connStatusLine : "",
                         sticky_ui_theme::G3, false, g.hdrTextMaxW);

    auto drawHeaderPill = [&](int px, int pw, const char* lbl) {
      canvas.drawRoundRectColor(px, g.by, pw, g.bh, 12, 2, sticky_ui_theme::G3);
      const std::string c = sticky_ui_theme::clipTextUtf8(
          lbl, pw - 8, [&](const char* s) { return canvas.measureText(kFont20, s); });
      canvas.drawCenteredTextColor(kFont20, px + pw / 2, g.by + (g.bh - 20) / 2, c.c_str(),
                                   sticky_ui_theme::G3, false);
    };
    if (g.hasTwo) {
      drawHeaderPill(g.b1x, g.b1w, cfg.extraBtnLabel);
      drawHeaderPill(g.b2x, g.b2w, cfg.extraBtn2Label);
    } else if (cfg.extraBtnLabel && cfg.onExtraAction) {
      drawHeaderPill(g.bx, g.bw, cfg.extraBtnLabel);
    }

    // Explicit X close button (36x36 Mode A dithered pill)
    canvas.fillRoundRectDither1Bit(g.closeX + 7, g.closeY + 7, 36, 36, 8, 12);
    canvas.drawRoundRectColor(g.closeX + 7, g.closeY + 7, 36, 36, 8, 1, sticky_ui_theme::G3);
    canvas.drawIcon16(sticky_ui_theme::kIconClose16, g.closeX + 17, g.closeY + 17, sticky_ui_theme::G3);

    canvas.drawHLineColor(g.cardX + 14, g.listTop - 10, g.cardW - 28, 1, sticky_ui_theme::G3);

    const char* titles[3] = {
        tr.title_ota0,
        tr.title_ota1,
        tr.title_ota2,
    };

    for (int i = 0; i < kRowCount; ++i) {
      const int by = g.listTop + i * g.rowStep;
      const bool sel = (selected == i);
      char label[56];
      if (i < 3) {
        if (i == cfg.selfSlotIndex) {
          snprintf(label, sizeof(label), tr.lbl_current_fmt, titles[i]);
        } else {
          snprintf(label, sizeof(label), "%s", titles[i]);
        }
      } else {
        snprintf(label, sizeof(label), "%s", tr.btn_deep_sleep);
      }

      if (sel) {
        canvas.fillRoundRectColor(g.cardX + 18, by, g.cardW - 36, g.rowH, 10, sticky_ui_theme::G3);
        canvas.drawTextColor(kFont26, g.cardX + 36, by + 16, label, sticky_ui_theme::G0, false,
                             g.cardW - 72);
      } else {
        canvas.fillRoundRectDither1Bit(g.cardX + 18, by, g.cardW - 36, g.rowH, 10, 12);
        canvas.drawRoundRectColor(g.cardX + 18, by, g.cardW - 36, g.rowH, 10, 1, sticky_ui_theme::G3);
        canvas.drawTextColor(kFont26, g.cardX + 36, by + 16, label, sticky_ui_theme::G3, false,
                             g.cardW - 72);
      }
    }

    canvas.drawHLineColor(g.cardX + 14, g.footerTop, g.cardW - 28, 1, sticky_ui_theme::G3);
    const bool closeSel = (selected >= kRowCount);
    const char* footTxt = (errorMsg[0] != '\0') ? errorMsg : tr.btn_close_menu_tap;
    if (closeSel) {
      const int pillW = std::min(g.cardW - 64, 240);
      const int pillX = g.cardX + (g.cardW - pillW) / 2;
      const int pillY = g.footerTop + 6;
      const int pillH = 38;
      canvas.fillRoundRectColor(pillX, pillY, pillW, pillH, 12, sticky_ui_theme::G3);
      const char* closeLbl = sticky_i18n::isEn() ? "[ X  Close Menu ]" : "[ ✕  關閉選單 ]";
      canvas.drawCenteredTextColor(kFont20, g.cardX + g.cardW / 2, pillY + 9, closeLbl,
                                   sticky_ui_theme::G0, false);
    } else {
      const int footTxtY = g.footerTop + 14;
      const std::string footClip = sticky_ui_theme::clipTextUtf8(
          footTxt, g.cardW - 24, [&](const char* s) { return canvas.measureText(kFont20, s); });
      canvas.drawCenteredTextColor(kFont20, g.cardX + g.cardW / 2, footTxtY, footClip.c_str(),
                                   sticky_ui_theme::G3, false);
    }
  }

  static void drawTransitionBox(freeink::FreeInkDisplay& disp,
                                const sticky_gfx::Canvas& canvas,
                                const char* title, const char* subtitle) {
    canvas.clear(true);
    const int cw = canvas.width();
    const int ch = canvas.height();
    const int bx = (cw - 420) / 2;
    const int by = (ch - 160) / 2;
    canvas.drawRect(bx, by, 420, 160, 2, true);
    canvas.drawCenteredText(kFont26, cw / 2, by + 45, title, true, true);
    canvas.drawCenteredText(kFont20, cw / 2, by + 95, subtitle, true);
    disp.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
  }

  static void showTransitionAndReboot(
      freeink::FreeInkDisplay& disp, const sticky_gfx::Canvas& canvas,
      esp_partition_subtype_t target,
      sticky_multiboot::BootIntent intent = sticky_multiboot::BootIntent::Normal) {
    if (!sticky_prefs::getFastSwitch()) {
      const auto& tr = sticky_i18n::trBundle();
      char msg[64];
      snprintf(msg, sizeof(msg), tr.msg_switching_fmt, sticky_multiboot::slotDisplayName(target));
      drawTransitionBox(disp, canvas, msg, tr.msg_wait_2_4s);
    }
    sticky_multiboot::switchToSlot(target, intent);
  }

  [[noreturn]] static void enterMenuSafeDeepSleep(
      freeink::FreeInkDisplay& disp, const sticky_gfx::Canvas& canvas,
      const sticky_sleep_calendar::CalendarFooterTelemetry* telemOpt = nullptr) {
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
        if (canvas.hasGray4()) {
          sticky_frame_cache::invalidate();
          sticky_prefs::setGlassOwner(0xFEu);
          uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
          sticky_sleep_calendar::renderStyle2CalendarGray4(fb, lsb, hasTm ? &loc : nullptr, telemOpt);
          disp.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                    freeink::FreeInkDisplay::HALF_REFRESH, false);
          disp.copyGrayscaleLsbBuffers(lsb);
          disp.copyGrayscaleMsbBuffers(fb);
          disp.displayGrayBuffer(false, nullptr, true);
        } else {
          sticky_sleep_calendar::renderStyle2Calendar(fb, hasTm ? &loc : nullptr, telemOpt);
          disp.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
          sticky_prefs::setGlassOwner(0u);
          sticky_frame_cache::saveLastFrame(fb, sticky_sleep_image::kFrameBytes);
        }
      }
    } else {
      sticky_prefs::setSleepCalendarActive(false);
      bool rendered = false;
      sticky_sleep_image::Header hdr{};
      if (fb && sticky_sleep_image::hasValidFlashImage(&hdr)) {
        if (hdr.length == sticky_sleep_image::kGray4Bytes && canvas.hasGray4()) {
          uint8_t* gbuf = static_cast<uint8_t*>(
              heap_caps_malloc(sticky_sleep_image::kGray4Bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
          if (!gbuf) gbuf = static_cast<uint8_t*>(malloc(sticky_sleep_image::kGray4Bytes));
          size_t got = 0;
          if (gbuf && sticky_sleep_image::loadFromFlashEx(gbuf, sticky_sleep_image::kGray4Bytes, &got) &&
              got == sticky_sleep_image::kGray4Bytes) {
            uint8_t* lsb = const_cast<uint8_t*>(canvas.lsbBuffer());
            memcpy(lsb, gbuf, sticky_sleep_image::kFrameBytes);
            memcpy(fb, gbuf + sticky_sleep_image::kFrameBytes, sticky_sleep_image::kFrameBytes);
            disp.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                      freeink::FreeInkDisplay::FULL_REFRESH, false);
            disp.copyGrayscaleLsbBuffers(lsb);
            disp.copyGrayscaleMsbBuffers(fb);
            disp.displayGrayBuffer(false, nullptr, true);
            delay(150);
            sticky_frame_cache::invalidate();
            sticky_prefs::setGlassOwner(0xFEu);
            rendered = true;
          }
          if (gbuf) free(gbuf);
        } else if (hdr.length == sticky_sleep_image::kFrameBytes &&
                   sticky_sleep_image::loadFromFlash(fb, sticky_sleep_image::kFrameBytes)) {
          disp.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
          sticky_prefs::setGlassOwner(0u);
          sticky_frame_cache::saveLastFrame(fb, sticky_sleep_image::kFrameBytes);
          rendered = true;
        }
      }
      if (!rendered) {
        sticky_frame_cache::invalidate();
        sticky_prefs::setGlassOwner(0xFEu);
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
        enterMenuSafeDeepSleep(disp, canvas, cfg.hasCalendarTelem ? &cfg.calendarTelem : nullptr);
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
