#include <Arduino.h>
#include <BatteryMonitor.h>
#include <BoardConfig.h>
#include <Buzzer.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <esp_sleep.h>
#include <miniz.h>

#include <algorithm>
#include <cstring>

#include "sticky_fonts.h"
#include "sticky_gfx.h"
#include "sticky_menu.h"
#include "sticky_multiboot.h"

SET_LOOP_TASK_STACK_SIZE(32768);

namespace {

constexpr uint32_t kBaudRate = 921600;
constexpr size_t kFrame1BitSize = 48000;   // 800 * 480 / 8
constexpr size_t kFrame4GraySize = 96000;  // 48000 LSB + 48000 MSB
constexpr size_t kMaxPayload = 100000;

enum CmdType : uint8_t {
  CMD_PING = 0x01,
  CMD_BW_RAW = 0x02,
  CMD_BW_ZLIB = 0x03,
  CMD_GRAY4_ZLIB = 0x04,
  CMD_CLEAR = 0x05,
  CMD_OPEN_MENU = 0x06,
};

enum EventType : uint8_t {
  EVT_TOUCH_TAP = 0x01,
  EVT_TOUCH_DOWN = 0x02,
  EVT_TOUCH_UP = 0x03,
  EVT_BTN_PRESS = 0x04,
  EVT_ACK = 0x05,
  EVT_PONG = 0x06,
};

struct __attribute__((packed)) FrameHdr {
  uint8_t magic[4];  // "STKY"
  uint8_t cmd;
  uint8_t flags;     // bit0=HALF, bit1=FULL (default FAST)
  uint16_t x;
  uint16_t y;
  uint16_t w;
  uint16_t h;
  uint32_t len;
  uint32_t crc32;
};

struct __attribute__((packed)) EventPkt {
  uint8_t magic[4];  // "EVNT"
  uint8_t type;
  uint8_t code;
  uint16_t x;
  uint16_t y;
  uint16_t batPct;
  uint32_t seq;
};

freeink::FreeInkDisplay display(13, 14, 15, 16, 17, 18);
sticky_gfx::Canvas canvas(display);
InputManager input;
BatteryMonitor battery;
freeink::Buzzer buzzer;

sticky_menu::SystemMenu sysMenu(3);

uint8_t* rxPayloadBuf = nullptr;
uint8_t* grayBuf = nullptr;
uint8_t* hostFrameBackup = nullptr;

bool hasHostFrame = false;
bool dirtyStandby = true;
bool wasTouchDown = false;
uint16_t lastPanelTouchX = 0;
uint16_t lastPanelTouchY = 0;
uint32_t pktSeq = 0;

unsigned long cornerTapTimes[3] = {0, 0, 0};
uint8_t cornerTapIdx = 0;

constexpr unsigned long kIdleSlowMs = 15000UL;
constexpr unsigned long kUnpluggedSleepMs = 300000UL;
bool isSlowIdleMode = false;
unsigned long lastHostActivityMs = 0;
unsigned long lastUserActivityMs = 0;
unsigned long lastPowerCheckMs = 0;

char connStatus[64] = "USB: 921600 baud 串流待機";

void wakeToFullSpeed() {
  if (isSlowIdleMode) {
    setCpuFrequencyMhz(240);
    isSlowIdleMode = false;
  }
}

bool isUsbPowerAttached() {
  if (analogReadMilliVolts(9) >= 1000) return true;
  bool extKnown = false;
  if (battery.isExternalPowerPresent(&extKnown) && extKnown) return true;
  if (battery.isCharging()) return true;
  if (Serial) return true;
  return false;
}

[[noreturn]] void enterUsbIdleDeepSleep() {
  display.deepSleep();
  freeink::PowerManager::powerDownRailsForSleep();
  sticky_multiboot::latchPowerRailsForSleep();
  sticky_multiboot::waitForWakeButtonsRelease(sticky_multiboot::kWakeMaskAllButtons, 1500);
  freeink::PowerManager::armWakeOnPins(sticky_multiboot::kWakeMaskAllButtons, true);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  freeink::PowerManager::deepSleep();
}

void sendEvent(EventType type, uint8_t code, uint16_t x = 0, uint16_t y = 0) {
  uint16_t pct = 0;
  battery.readPercentageChecked(pct);
  EventPkt pkt{};
  pkt.magic[0] = 'E';
  pkt.magic[1] = 'V';
  pkt.magic[2] = 'N';
  pkt.magic[3] = 'T';
  pkt.type = type;
  pkt.code = code;
  pkt.x = x;
  pkt.y = y;
  pkt.batPct = pct;
  pkt.seq = ++pktSeq;
  Serial.write(reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
}

freeink::FreeInkDisplay::RefreshMode flagsToRefresh(uint8_t flags) {
  if (flags & 0x02) return freeink::FreeInkDisplay::FULL_REFRESH;
  if (flags & 0x01) return freeink::FreeInkDisplay::HALF_REFRESH;
  return freeink::FreeInkDisplay::FAST_REFRESH;
}

void drawStandbyScreen() {
  canvas.clear(true);
  canvas.drawDotsMenuIcon(442, 32, true);
  canvas.drawCenteredText(kFont26, 240, 200, "USB Serial 外接副屏", true, true);
  canvas.drawCenteredText(kFont20, 240, 250, "埠速 921600 baud · 800×480", true);
  canvas.drawRect(36, 308, 408, 220, 2, true);
  canvas.drawCenteredText(kFont20, 240, 344, "等待樹莓派／PC 推送畫面封包...", true);
  canvas.drawCenteredText(kFont20, 240, 392, "支援 1-bit 黑白與 4 階灰階（zlib 壓縮）", true);
  canvas.drawCenteredText(kFont20, 240, 440, "長按 OK 鍵或三擊右上角 ••• 切換系統", true);

  if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = {3, connStatus};
    sysMenu.drawOverlay(canvas, battery, cfg);
  }
  display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
  dirtyStandby = false;
}

void repaintMenuOverLastFrame() {
  if (!hasHostFrame || !hostFrameBackup) {
    drawStandbyScreen();
    return;
  }
  uint8_t* fb = display.getFrameBuffer();
  if (fb) memcpy(fb, hostFrameBackup, kFrame1BitSize);
  if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = {3, connStatus};
    sysMenu.drawOverlay(canvas, battery, cfg);
  }
  display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
}

bool readExactBytes(uint8_t* dst, size_t n, uint32_t timeoutMs) {
  size_t got = 0;
  unsigned long t0 = millis();
  while (got < n) {
    int avail = Serial.available();
    if (avail > 0) {
      size_t want = std::min(static_cast<size_t>(avail), n - got);
      int r = Serial.readBytes(dst + got, want);
      if (r > 0) {
        got += static_cast<size_t>(r);
        t0 = millis();
      }
    } else {
      if (millis() - t0 > timeoutMs) return false;
      delay(1);
    }
  }
  return true;
}

void processSerialFrames() {
  if (Serial.available() > 0) {
    wakeToFullSpeed();
    lastHostActivityMs = millis();
  }
  while (Serial.available() >= 4) {
    if (Serial.peek() != 'S') {
      Serial.read();
      continue;
    }
    uint8_t hdrBytes[sizeof(FrameHdr)];
    if (Serial.available() < static_cast<int>(sizeof(FrameHdr))) {
      // Wait briefly for full 20-byte header
      unsigned long t0 = millis();
      while (Serial.available() < static_cast<int>(sizeof(FrameHdr)) && millis() - t0 < 50) {
        delay(1);
      }
      if (Serial.available() < static_cast<int>(sizeof(FrameHdr))) return;
    }
    if (!readExactBytes(hdrBytes, sizeof(FrameHdr), 100)) return;
    FrameHdr hdr;
    memcpy(&hdr, hdrBytes, sizeof(FrameHdr));
    if (hdr.magic[0] != 'S' || hdr.magic[1] != 'T' || hdr.magic[2] != 'K' || hdr.magic[3] != 'Y') {
      continue;
    }
    if (hdr.len > kMaxPayload) {
      sendEvent(EVT_ACK, 1, 0, 0);
      continue;
    }
    if (hdr.len > 0) {
      if (!rxPayloadBuf || !readExactBytes(rxPayloadBuf, hdr.len, 1500)) {
        sendEvent(EVT_ACK, 2, 0, 0);
        return;
      }
      const uint32_t actualCrc = esp_rom_crc32_le(0, rxPayloadBuf, hdr.len);
      if (hdr.crc32 != 0 && actualCrc != hdr.crc32) {
        sendEvent(EVT_ACK, 3, 0, 0);
        continue;
      }
    }

    snprintf(connStatus, sizeof(connStatus), "USB: 已連線接收串流 (921600)");

    if (hdr.cmd == CMD_PING) {
      sendEvent(EVT_PONG, 0, 800, 480);
    } else if (hdr.cmd == CMD_OPEN_MENU) {
      sysMenu.toggle(3);
      repaintMenuOverLastFrame();
      sendEvent(EVT_ACK, 0, hdr.cmd, 0);
    } else if (hdr.cmd == CMD_CLEAR) {
      hasHostFrame = false;
      display.clearScreen(0xFF);
      if (hostFrameBackup) memset(hostFrameBackup, 0xFF, kFrame1BitSize);
      display.displayBuffer(flagsToRefresh(hdr.flags));
      sendEvent(EVT_ACK, 0, hdr.cmd, 0);
    } else if (hdr.cmd == CMD_BW_RAW && hdr.len == kFrame1BitSize) {
      uint8_t* fb = display.getFrameBuffer();
      if (fb) {
        memcpy(fb, rxPayloadBuf, kFrame1BitSize);
        if (hostFrameBackup) memcpy(hostFrameBackup, rxPayloadBuf, kFrame1BitSize);
        hasHostFrame = true;
        if (sysMenu.open) {
          sticky_menu::MenuConfig cfg = {3, connStatus};
          sysMenu.drawOverlay(canvas, battery, cfg);
        }
        display.displayBuffer(flagsToRefresh(hdr.flags));
        sendEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendEvent(EVT_ACK, 4, hdr.cmd, 0);
      }
    } else if (hdr.cmd == CMD_BW_ZLIB && hdr.len > 0) {
      uint8_t* fb = display.getFrameBuffer();
      size_t outLen = fb ? tinfl_decompress_mem_to_mem(
                               fb, kFrame1BitSize, rxPayloadBuf, hdr.len, TINFL_FLAG_PARSE_ZLIB_HEADER)
                         : TINFL_DECOMPRESS_MEM_TO_MEM_FAILED;
      if (outLen == kFrame1BitSize) {
        if (hostFrameBackup) memcpy(hostFrameBackup, fb, kFrame1BitSize);
        hasHostFrame = true;
        if (sysMenu.open) {
          sticky_menu::MenuConfig cfg = {3, connStatus};
          sysMenu.drawOverlay(canvas, battery, cfg);
        }
        display.displayBuffer(flagsToRefresh(hdr.flags));
        sendEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendEvent(EVT_ACK, 5, hdr.cmd, 0);
      }
    } else if (hdr.cmd == CMD_GRAY4_ZLIB && hdr.len > 0 && grayBuf) {
      size_t outLen = tinfl_decompress_mem_to_mem(
          grayBuf, kFrame4GraySize, rxPayloadBuf, hdr.len, TINFL_FLAG_PARSE_ZLIB_HEADER);
      if (outLen == kFrame4GraySize) {
        hasHostFrame = true;
        display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute,
                                     freeink::FreeInkDisplay::HALF_REFRESH);
        display.copyGrayscaleBuffers(grayBuf, grayBuf + kFrame1BitSize);
        display.displayGrayBuffer(false, nullptr, true);
        if (hostFrameBackup) {
          // Keep MSB plane as monochrome menu backdrop backup
          memcpy(hostFrameBackup, grayBuf + kFrame1BitSize, kFrame1BitSize);
        }
        sendEvent(EVT_ACK, 0, hdr.cmd, 0);
      } else {
        sendEvent(EVT_ACK, 6, hdr.cmd, 0);
      }
    } else {
      sendEvent(EVT_ACK, 7, hdr.cmd, 0);
    }
  }
}

bool checkTripleCornerTap(int px, int py) {
  // Portrait top-right ••• hotspot
  if (px < 375 || py > 95) return false;
  const unsigned long now = millis();
  cornerTapTimes[cornerTapIdx % 3] = now;
  ++cornerTapIdx;
  if (cornerTapIdx >= 3) {
    const unsigned long oldest = cornerTapTimes[(cornerTapIdx - 3) % 3];
    if (now - oldest <= 1200) {
      cornerTapIdx = 0;
      return true;
    }
  }
  return false;
}

}  // namespace

void setup() {
  sticky_multiboot::checkBootRecovery();
  BoardConfig::holdPowerRails();
  BoardConfig::releaseSdRail();

  Serial.setRxBufferSize(65536);
  Serial.begin(kBaudRate);
  setCpuFrequencyMhz(240);
  analogReadResolution(12);

  rxPayloadBuf = static_cast<uint8_t*>(heap_caps_malloc(kMaxPayload, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  grayBuf = static_cast<uint8_t*>(heap_caps_malloc(kFrame4GraySize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  hostFrameBackup = static_cast<uint8_t*>(heap_caps_malloc(kFrame1BitSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));

  display.begin();
  input.begin();
  buzzer.begin();

  const unsigned long now = millis();
  lastHostActivityMs = now;
  lastUserActivityMs = now;
  lastPowerCheckMs = now;

  drawStandbyScreen();
}

void loop() {
  processSerialFrames();
  input.update();

  const bool upPressed = input.wasPressed(InputManager::BTN_UP);
  const bool downPressed = input.wasPressed(InputManager::BTN_DOWN);
  const bool okShort = input.wasReleased(InputManager::BTN_CONFIRM);
  const bool okLong = input.wasPressed(InputManager::BTN_POWER);

  float tnx = 0, tny = 0;
  int tapX = 0, tapY = 0;
  const bool hasTap = input.wasTouchTap(tnx, tny);
  if (hasTap) {
    sticky_gfx::panelNormToPortrait(tnx, tny, tapX, tapY);
  }

  if (upPressed || downPressed || okShort || okLong || hasTap) {
    wakeToFullSpeed();
    lastUserActivityMs = millis();
  }

  if (okLong) {
    if (buzzer.present()) buzzer.tone(2000, 55);
    sysMenu.toggle(3);
    repaintMenuOverLastFrame();
  } else if (sysMenu.open) {
    sticky_menu::MenuConfig cfg = {3, connStatus};
    if (sysMenu.handleInput(input, display, canvas, cfg, okShort, upPressed, downPressed, hasTap, tapX, tapY)) {
      repaintMenuOverLastFrame();
    }
  } else {
    if (hasTap && (!hasHostFrame ? (tapX >= 375 && tapY <= 95) : checkTripleCornerTap(tapX, tapY))) {
      sysMenu.toggle(3);
      repaintMenuOverLastFrame();
    } else {
      // Forward touch and physical buttons to USB host
      if (hasTap) {
        const uint16_t px = static_cast<uint16_t>(std::max(0, std::min(799, static_cast<int>(tnx * 800))));
        const uint16_t py = static_cast<uint16_t>(std::max(0, std::min(479, static_cast<int>(tny * 480))));
        sendEvent(EVT_TOUCH_TAP, 0, px, py);
      }

      float hnx = 0, hny = 0;
      if (input.isTouchHeldAt(hnx, hny)) {
        wakeToFullSpeed();
        lastUserActivityMs = millis();
        const uint16_t px = static_cast<uint16_t>(std::max(0, std::min(799, static_cast<int>(hnx * 800))));
        const uint16_t py = static_cast<uint16_t>(std::max(0, std::min(479, static_cast<int>(hny * 480))));
        if (!wasTouchDown || abs(static_cast<int>(px) - static_cast<int>(lastPanelTouchX)) >= 6 ||
            abs(static_cast<int>(py) - static_cast<int>(lastPanelTouchY)) >= 6) {
          wasTouchDown = true;
          lastPanelTouchX = px;
          lastPanelTouchY = py;
          sendEvent(EVT_TOUCH_DOWN, 1, px, py);
        }
      } else if (wasTouchDown) {
        wasTouchDown = false;
        sendEvent(EVT_TOUCH_UP, 0, lastPanelTouchX, lastPanelTouchY);
      }

      if (upPressed) sendEvent(EVT_BTN_PRESS, 1, 0, 0);
      if (downPressed) sendEvent(EVT_BTN_PRESS, 2, 0, 0);
      if (okShort) sendEvent(EVT_BTN_PRESS, 3, 0, 0);
    }
  }

  const unsigned long now = millis();
  const unsigned long lastAnyActivity = std::max(lastHostActivityMs, lastUserActivityMs);
  if (!sysMenu.open && !wasTouchDown && !isSlowIdleMode && (now - lastAnyActivity) >= kIdleSlowMs) {
    display.controllerIdle();
    setCpuFrequencyMhz(80);
    isSlowIdleMode = true;
  }
  if (now - lastPowerCheckMs >= 3000) {
    lastPowerCheckMs = now;
    if (!isUsbPowerAttached() && (now - lastAnyActivity) >= kUnpluggedSleepMs) {
      enterUsbIdleDeepSleep();
    }
  }

  delay(isSlowIdleMode ? 20 : 4);
}
