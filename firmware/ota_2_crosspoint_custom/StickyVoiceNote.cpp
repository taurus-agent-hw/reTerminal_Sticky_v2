#include "StickyVoiceNote.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <MemoryManager.h>
#include <Microphone.h>
#include <SecureHttpClient.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <sys/time.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "MappedInputManager.h"
#include "WifiCredentialStore.h"
#include <Wire.h>
#include "sticky_board.h"
#include "sticky_i18n.h"
#include "sticky_note_font.h"
#include "sticky_preferences.h"
#include "sticky_time.h"
#include "sticky_utf8.h"
#include "sticky_wifi_secrets.h"
#include "usb_jtag_release.h"

#ifndef STICKY_TIMEZONE
#define STICKY_TIMEZONE "Asia/Taipei"
#endif

#ifndef STICKY_LOCALE
#define STICKY_LOCALE "zh-TW"
#endif

namespace sticky_note {
namespace {

constexpr uint32_t kSampleRate = sticky_voice_core::kSampleRate;
constexpr size_t kMaxSeconds = sticky_voice_core::kMaxSeconds;
constexpr size_t kWavHeaderSize = sticky_voice_core::kWavHeaderSize;
constexpr size_t kMaxPcmSamples = sticky_voice_core::kMaxPcmSamples;
constexpr size_t kMinValidSamples = 1600;                              // 0.1s minimum
constexpr size_t kMaxArchiveNotes = 50;
constexpr unsigned long kDoubleTapMinMs = 60;
constexpr unsigned long kDoubleTapMaxMs = 650;
constexpr uint8_t kMicPowerPin = sticky_board::kPinPdmEn;
constexpr const char* kNotesBaseDir = "/notes";
constexpr const char* kQueueDir = "/notes/queue";
constexpr const char* kLegacyQueueDir = "/notes_queue";
constexpr const char* kArchiveDir = "/notes/archive";
constexpr const char* kNotesMemosDir = "/notes/memos";
constexpr const char* kMemosJsonPath = "/notes/memos/memos.json";
constexpr const char* kSharedDir = "/sticky";
constexpr const char* kSharedConfigPath = "/sticky/ota0_config.json";
constexpr const char* kSharedNoticePath = "/sticky/notice_latest.json";
constexpr const char* kSharedWifiPath = "/sticky/wifi_profiles.json";
constexpr const char* kBoundary = "----StickyVoiceNote9a4f2c";

freeink::Microphone gMic;

const StickyNoteGlyph* findGlyph(const uint32_t cp) {
  int lo = 0;
  int hi = static_cast<int>(kStickyNoteFontGlyphCount) - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint32_t midCp = pgm_read_dword(&kStickyNoteFontGlyphs[mid].cp);
    if (midCp == cp) return &kStickyNoteFontGlyphs[mid];
    if (midCp < cp)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  return nullptr;
}

int measureUtf8Width(const char* text) {
  int total = 0;
  const char* p = text ? text : "";
  while (*p) {
    const uint32_t cp = sticky_utf8::nextUtf8(p);
    const StickyNoteGlyph* g = findGlyph(cp);
    if (!g) g = findGlyph('?');
    total += g ? pgm_read_byte(&g->adv) : 8;
  }
  return total;
}

void drawUtf8Text(GfxRenderer& renderer, int x, const int y, const char* text, const bool black) {
  const char* p = text ? text : "";
  while (*p) {
    const uint32_t cp = sticky_utf8::nextUtf8(p);
    const StickyNoteGlyph* g = findGlyph(cp);
    if (!g) g = findGlyph('?');
    if (!g) {
      x += 8;
      continue;
    }
    const uint32_t offset = pgm_read_dword(&g->offset);
    const uint8_t w = pgm_read_byte(&g->w);
    const uint8_t h = pgm_read_byte(&g->h);
    const int8_t xo = static_cast<int8_t>(pgm_read_byte(&g->x_off));
    const int8_t yo = static_cast<int8_t>(pgm_read_byte(&g->y_off));
    const uint8_t adv = pgm_read_byte(&g->adv);
    const int stride = (w + 7) / 8;
    const int drawX = x + xo;
    const int drawY = y + yo;
    for (int yy = 0; yy < h; ++yy) {
      for (int xx = 0; xx < w; ++xx) {
        const uint8_t b = pgm_read_byte(&kStickyNoteFontBitmap[offset + yy * stride + (xx >> 3)]);
        if ((b >> (7 - (xx & 7))) & 1) {
          renderer.drawPixel(drawX + xx, drawY + yy, black);
        }
      }
    }
    x += adv;
  }
}

time_t syncNoteClockAndTz() {
  bool appliedSdTz = false;
  bool appliedSdLoc = false;
  if (Storage.exists(kSharedConfigPath)) {
    const String raw = Storage.readFile(kSharedConfigPath);
    JsonDocument cfg;
    if (!deserializeJson(cfg, raw.c_str())) {
      const char* sdTz = cfg["timezone"] | (cfg["tz"] | "");
      if (!sticky_time::isPlaceholderOrEmpty(sdTz)) {
        sticky_time::applyTimeZone(sdTz);
        appliedSdTz = true;
      }
      const char* sdLoc = cfg["locale"] | (cfg["lang"] | "");
      if (!sticky_time::isPlaceholderOrEmpty(sdLoc)) {
        sticky_i18n::Locale nvsLoc = sticky_i18n::Locale::ZhTw;
        if (!sticky_i18n::loadLocaleFromNvs(nvsLoc)) {
          sticky_i18n::setActiveLocale(sticky_i18n::parseLocale(sdLoc), true);
          appliedSdLoc = true;
        }
      }
    }
  }
  if (!appliedSdLoc) {
    sticky_i18n::bootInitLocale(STICKY_LOCALE);
  }
  if (!appliedSdTz) {
    sticky_time::ensureTimeZoneApplied(STICKY_TIMEZONE);
  }
  time_t nowT = time(nullptr);
  if (nowT < sticky_time::kMinValidEpoch) {
#if SOC_I2C_NUM > 1
    Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    nowT = sticky_time::syncSystemClockFromPcf8563(Wire1);
#else
    Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
    nowT = sticky_time::syncSystemClockFromPcf8563(Wire);
#endif
  }
  return nowT;
}

bool isQuietTimeNow() {
  uint8_t quietStart = sticky_board::kQuietHourStart;
  uint8_t quietEnd = sticky_board::kQuietHourEnd;
  if (Storage.exists(kSharedConfigPath)) {
    const String raw = Storage.readFile(kSharedConfigPath);
    JsonDocument cfg;
    if (!deserializeJson(cfg, raw.c_str())) {
      quietStart = static_cast<uint8_t>(cfg["quiet_start_hour"] | sticky_board::kQuietHourStart);
      quietEnd = static_cast<uint8_t>(cfg["quiet_end_hour"] | sticky_board::kQuietHourEnd);
      if (cfg["mute_buzzer"] | false) return true;
    }
  }
  const time_t nowT = syncNoteClockAndTz();
  struct tm tmNow{};
  if (nowT >= sticky_time::kMinValidEpoch && localtime_r(&nowT, &tmNow)) {
    return sticky_board::isQuietHours(tmNow.tm_hour, quietStart, quietEnd);
  }
  return false;
}

void playBuzzerTone(const uint32_t freqHz, const uint32_t durMs, const int count) {
  if (!sticky_prefs::getBuzzerEnabled() || count <= 0 || freqHz == 0 || durMs == 0) return;
  const uint32_t halfPeriodUs = std::max<uint32_t>(100U, 500000U / freqHz);
  gpio_reset_pin(static_cast<gpio_num_t>(sticky_board::kPinBuzzer));
  gpio_set_direction(static_cast<gpio_num_t>(sticky_board::kPinBuzzer), GPIO_MODE_OUTPUT);
  for (int i = 0; i < count; ++i) {
    const unsigned long tEnd = micros() + durMs * 1000UL;
    while (static_cast<long>(tEnd - micros()) > 0) {
      gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinBuzzer), 1);
      delayMicroseconds(halfPeriodUs);
      gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinBuzzer), 0);
      delayMicroseconds(halfPeriodUs);
    }
    if (i + 1 < count) delay(45);
  }
  gpio_set_level(static_cast<gpio_num_t>(sticky_board::kPinBuzzer), 0);
}

void writeLe16(uint8_t* dst, const uint16_t v) {
  dst[0] = v & 0xFF;
  dst[1] = (v >> 8) & 0xFF;
}

void writeLe32(uint8_t* dst, const uint32_t v) {
  dst[0] = v & 0xFF;
  dst[1] = (v >> 8) & 0xFF;
  dst[2] = (v >> 16) & 0xFF;
  dst[3] = (v >> 24) & 0xFF;
}

void encodeWavHeader(uint8_t* hdr, const uint32_t pcmBytes) {
  const uint32_t riffSize = 36 + pcmBytes;
  const uint32_t byteRate = kSampleRate * sizeof(int16_t);
  std::memcpy(hdr + 0, "RIFF", 4);
  writeLe32(hdr + 4, riffSize);
  std::memcpy(hdr + 8, "WAVEfmt ", 8);
  writeLe32(hdr + 16, 16);
  writeLe16(hdr + 20, 1);  // PCM
  writeLe16(hdr + 22, 1);  // mono
  writeLe32(hdr + 24, kSampleRate);
  writeLe32(hdr + 28, byteRate);
  writeLe16(hdr + 32, sizeof(int16_t));
  writeLe16(hdr + 34, 16);
  std::memcpy(hdr + 36, "data", 4);
  writeLe32(hdr + 40, pcmBytes);
}

std::string formatIso8601Now() {
  const time_t nowT = syncNoteClockAndTz();
  char buf[40];
  sticky_time::formatIso8601Local(nowT, buf, sizeof(buf));
  return buf;
}

std::string slicePageContextWindow(const std::string& fullText, int page, int totalPages, size_t maxBytes) {
  if (fullText.size() <= maxBytes) return fullText;
  const int safeTotal = std::max(1, totalPages);
  const int safePage = std::max(1, std::min(safeTotal, page));
  const double ratio = (static_cast<double>(safePage) - 0.5) / static_cast<double>(safeTotal);
  const size_t center = static_cast<size_t>(ratio * static_cast<double>(fullText.size()));
  size_t start = (center > maxBytes / 2) ? (center - maxBytes / 2) : 0;
  if (start + maxBytes > fullText.size()) {
    start = fullText.size() - maxBytes;
  }
  while (start < fullText.size() && (static_cast<uint8_t>(fullText[start]) & 0xC0u) == 0x80u) {
    ++start;
  }
  return sticky_utf8::utf8Truncate(fullText.substr(start), maxBytes);
}

std::string buildContextJson(const std::string& noteId, const NoteContext& ctx, const size_t pcmSamples) {
  JsonDocument doc;
  const float durSec = roundf((static_cast<float>(pcmSamples) * 10.0f) / static_cast<float>(kSampleRate)) / 10.0f;
  const float progPct = roundf(ctx.progressPercent * 10.0f) / 10.0f;

  doc["note_id"] = noteId;
  doc["device"] = "reterminal-sticky";
  doc["recorded_at"] = formatIso8601Now();
  doc["duration_sec"] = durSec;
  doc["recorded_seconds"] = durSec;
  doc["book_file"] = sticky_utf8::utf8Truncate(
      ctx.bookFile.empty() ? ("Books/" + ctx.bookTitle) : ctx.bookFile, 180);
  doc["book_title"] = sticky_utf8::utf8Truncate(ctx.bookTitle, 160);
  doc["chapter_title"] = sticky_utf8::utf8Truncate(ctx.chapterTitle, 160);
  doc["chapter"] = sticky_utf8::utf8Truncate(ctx.chapterTitle, 160);
  doc["page"] = ctx.page;
  doc["total_pages"] = ctx.totalPages;
  doc["reading_progress_pct"] = progPct;
  doc["progress_percent"] = static_cast<int>(roundf(progPct));
  if (ctx.hasTextLayer) {
    doc["current_page_text"] = slicePageContextWindow(ctx.currentPageText, ctx.page, ctx.totalPages, 1800);
  } else {
    doc["current_page_text"] = nullptr;
  }

  std::string out;
  serializeJson(doc, out);
  return out;
}

void ensureNoteDirectories() {
  if (!Storage.exists(kSharedDir)) Storage.mkdir(kSharedDir);
  if (!Storage.exists(kNotesBaseDir)) Storage.mkdir(kNotesBaseDir);
  if (!Storage.exists(kQueueDir)) Storage.mkdir(kQueueDir);
  if (!Storage.exists(kArchiveDir)) Storage.mkdir(kArchiveDir);
  if (!Storage.exists(kNotesMemosDir)) Storage.mkdir(kNotesMemosDir);
}

void prependReadingMemoToSd(const std::string& noteId, const NoteContext& ctx, const size_t pcmSamples,
                            const bool uploaded, const std::string& aiTitle, const std::string& aiSummaryShort,
                            const std::string& aiTranscript) {
  ensureNoteDirectories();
  const time_t nowT = syncNoteClockAndTz();
  struct tm tmNow{};
  char tsFull[24] = "";
  char ymStr[10] = "";
  if (nowT >= sticky_time::kMinValidEpoch && localtime_r(&nowT, &tmNow)) {
    snprintf(tsFull, sizeof(tsFull), "%04d-%02d-%02d %02d:%02d",
             tmNow.tm_year + 1900, tmNow.tm_mon + 1, tmNow.tm_mday, tmNow.tm_hour, tmNow.tm_min);
    snprintf(ymStr, sizeof(ymStr), "%04d-%02d", tmNow.tm_year + 1900, tmNow.tm_mon + 1);
  } else {
    snprintf(tsFull, sizeof(tsFull), "p.%d", ctx.page);
  }

  const std::string titleShort = sticky_utf8::utf8Truncate(ctx.bookTitle.empty() ? "電子書" : ctx.bookTitle, 40);
  const std::string memoTitle = !aiTitle.empty()
                                    ? sticky_utf8::utf8Truncate(aiTitle, 52)
                                    : (uploaded ? ("讀書筆記：" + titleShort) : ("待補傳：" + titleShort));
  const unsigned long secs = static_cast<unsigned long>(std::max<size_t>(1, pcmSamples / kSampleRate));
  std::string memoBody;
  if (uploaded && !aiSummaryShort.empty()) {
    memoBody = sticky_utf8::utf8Truncate("《" + titleShort + " p." + std::to_string(ctx.page) + "》" + aiSummaryShort, 300);
  } else {
    char buf[220];
    snprintf(buf, sizeof(buf), "《%s》第 %d/%d 頁（%lu秒）%s",
             titleShort.c_str(), ctx.page, ctx.totalPages, secs,
             uploaded ? "已歸檔" : "離線佇列待傳");
    memoBody = buf;
  }

  JsonDocument listDoc;
  if (Storage.exists(kMemosJsonPath)) {
    const String existing = Storage.readFile(kMemosJsonPath);
    deserializeJson(listDoc, existing.c_str());
  }
  JsonArray arr = listDoc.is<JsonArray>() ? listDoc.as<JsonArray>() : listDoc.to<JsonArray>();

  struct Entry { std::string id, ts, title, body, source; bool uploaded; };
  std::vector<Entry> items;
  items.push_back({noteId, tsFull, sticky_utf8::utf8Truncate(memoTitle, 54), memoBody, "ota2", uploaded});
  for (JsonObjectConst o : arr) {
    if (items.size() >= 25) break;
    const char* oid = o["id"] | "";
    if (!noteId.empty() && strcmp(oid, noteId.c_str()) == 0) continue;
    items.push_back({oid, o["ts"] | "", o["title"] | "", o["body"] | "", o["source"] | "ota2", o["uploaded"] | true});
  }

  JsonDocument outDoc;
  JsonArray outArr = outDoc.to<JsonArray>();
  for (const auto& it : items) {
    JsonObject obj = outArr.add<JsonObject>();
    obj["id"] = it.id;
    obj["ts"] = it.ts;
    obj["title"] = it.title;
    obj["body"] = it.body;
    obj["source"] = it.source;
    obj["uploaded"] = it.uploaded;
  }
  std::string outJson;
  serializeJson(outDoc, outJson);
  Storage.writeFile(kMemosJsonPath, String(outJson.c_str()));

  if (uploaded && ymStr[0] != '\0') {
    char mdPath[48];
    snprintf(mdPath, sizeof(mdPath), "%s/%s.md", kNotesMemosDir, ymStr);
    std::string prev = Storage.exists(mdPath) ? Storage.readFile(mdPath).c_str() : "";
    std::string block = "\n## " + std::string(tsFull) + " | " + memoTitle + "\n\n" + memoBody + "\n";
    if (!aiTranscript.empty()) {
      block += "\n> " + sticky_utf8::utf8Truncate(aiTranscript, 500) + "\n";
    }
    block += "\n---\n";
    Storage.writeFile(mdPath, String((prev + block).c_str()));
  }
}

void publishNoteSummaryToSd(const NoteContext& ctx, const size_t pcmSamples, const bool uploaded,
                            const std::string& aiSummaryShort) {
  ensureNoteDirectories();
  JsonDocument doc;
  const unsigned long secs = static_cast<unsigned long>(std::max<size_t>(1, pcmSamples / kSampleRate));
  const uint32_t seq = static_cast<uint32_t>(std::max<time_t>(time(nullptr), 1)) ^ static_cast<uint32_t>(millis());
  doc["seq"] = seq;
  doc["title"] = uploaded ? "AI 讀書筆記已歸檔" : "AI 讀書筆記待補傳";
  char tsBuf[24];
  const time_t nowT = syncNoteClockAndTz();
  struct tm tmNow{};
  if (nowT >= sticky_time::kMinValidEpoch && localtime_r(&nowT, &tmNow)) {
    snprintf(tsBuf, sizeof(tsBuf), "%02d/%02d %02d:%02d",
             tmNow.tm_mon + 1, tmNow.tm_mday, tmNow.tm_hour, tmNow.tm_min);
  } else {
    snprintf(tsBuf, sizeof(tsBuf), "p.%d", ctx.page);
  }
  doc["ts"] = tsBuf;

  const std::string titleShort = sticky_utf8::utf8Truncate(ctx.bookTitle.empty() ? "電子書" : ctx.bookTitle, 72);
  if (uploaded && !aiSummaryShort.empty()) {
    std::string combined = "《" + titleShort + "》" + sticky_utf8::utf8Truncate(aiSummaryShort, 200);
    doc["body"] = combined;
  } else {
    char bodyBuf[280];
    snprintf(bodyBuf, sizeof(bodyBuf), "《%s》第 %d/%d 頁（%.0f%%）\n語音筆記 %lu 秒%s。",
             titleShort.c_str(), ctx.page, ctx.totalPages, ctx.progressPercent, secs,
             uploaded ? "已歸檔至 Nextcloud／OpenClaw" : "已存 /notes/queue 待補傳");
    doc["body"] = bodyBuf;
  }
  std::string out;
  serializeJson(doc, out);
  Storage.writeFile(kSharedNoticePath, String(out.c_str()));
}

struct MultipartStream {
  std::string prefix;
  std::string suffix;
  const sticky_voice_core::ChunkedWavBuffer* chunkWav = nullptr;
  HalFile* fileWav = nullptr;
  size_t wavSize = 0;
  size_t filePos = 0;

  size_t totalLength() const { return prefix.size() + wavSize + suffix.size(); }

  static size_t reader(void* ctx, size_t offset, uint8_t* dst, size_t length) {
    auto* self = static_cast<MultipartStream*>(ctx);
    const size_t total = self->totalLength();
    if (offset >= total) return 0;
    size_t remaining = std::min(length, total - offset);
    size_t written = 0;
    size_t cur = offset;

    while (remaining > 0) {
      if (cur < self->prefix.size()) {
        const size_t avail = self->prefix.size() - cur;
        const size_t take = std::min(remaining, avail);
        std::memcpy(dst + written, self->prefix.data() + cur, take);
        cur += take;
        written += take;
        remaining -= take;
      } else if (cur < self->prefix.size() + self->wavSize) {
        const size_t wavOff = cur - self->prefix.size();
        const size_t avail = self->wavSize - wavOff;
        const size_t take = std::min(remaining, avail);
        if (self->chunkWav) {
          const size_t got = self->chunkWav->readWavSlice(wavOff, dst + written, take);
          if (got == 0) return written;
          cur += got;
          written += got;
          remaining -= got;
          continue;
        } else if (self->fileWav) {
          if (self->filePos != wavOff) {
            if (!self->fileWav->seek(wavOff)) return 0;
            self->filePos = wavOff;
          }
          const int got = self->fileWav->read(dst + written, take);
          if (got != static_cast<int>(take)) return 0;
          self->filePos += take;
        } else {
          return 0;
        }
        cur += take;
        written += take;
        remaining -= take;
      } else {
        const size_t sufOff = cur - self->prefix.size() - self->wavSize;
        if (sufOff >= self->suffix.size()) break;
        const size_t avail = self->suffix.size() - sufOff;
        const size_t take = std::min(remaining, avail);
        std::memcpy(dst + written, self->suffix.data() + sufOff, take);
        cur += take;
        written += take;
        remaining -= take;
      }
    }
    return written;
  }
};

void buildMultipartEnvelope(const std::string& jsonMeta, MultipartStream& stream) {
  stream.prefix.clear();
  stream.prefix.reserve(256 + jsonMeta.size());
  stream.prefix += "--";
  stream.prefix += kBoundary;
  stream.prefix += "\r\nContent-Disposition: form-data; name=\"metadata\"\r\n"
                   "Content-Type: application/json; charset=utf-8\r\n\r\n";
  stream.prefix += jsonMeta;
  stream.prefix += "\r\n--";
  stream.prefix += kBoundary;
  stream.prefix += "\r\nContent-Disposition: form-data; name=\"audio\"; filename=\"note.wav\"\r\n"
                   "Content-Type: audio/wav\r\n\r\n";

  stream.suffix = "\r\n--";
  stream.suffix += kBoundary;
  stream.suffix += "--\r\n";
}

int postMultipart(MultipartStream& stream, std::string* outShortSummary = nullptr,
                  std::string* outTitle = nullptr, std::string* outTranscript = nullptr) {
  if (sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_URL)) return -1;
  freeink::SecureHttpClient http;
  http.setReuse(false);
  http.setTimeout(25000);
  if (sticky_time::hasValidPemCert(STICKY_ROOT_CA)) {
    http.setCACert(STICKY_ROOT_CA);
  }
  if (!http.begin(STICKY_NOTE_URL)) return -1;
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_TOKEN)) {
    http.addHeader("Authorization", std::string("Bearer ") + STICKY_NOTE_TOKEN);
  }
  http.addHeader("Content-Type", std::string("multipart/form-data; boundary=") + kBoundary);

  std::string body;
  const int status = http.sendRequestStream(
      "POST", stream.totalLength(), &MultipartStream::reader, &stream,
      [&body](const uint8_t* data, const size_t len) {
        if (body.size() < 2048) {
          body.append(reinterpret_cast<const char*>(data), std::min<size_t>(len, 2048 - body.size()));
        }
        return true;
      });
  http.end();
  if (status >= 200 && status < 300 && !body.empty()) {
    JsonDocument respDoc;
    if (!deserializeJson(respDoc, body)) {
      const char* s = respDoc["summary_short"] | "";
      const char* t = respDoc["title"] | "";
      const char* tx = respDoc["transcript"] | "";
      if (outShortSummary && s[0]) *outShortSummary = s;
      if (outTitle && t[0]) *outTitle = t;
      if (outTranscript && tx[0]) *outTranscript = tx;
    }
  }
  LOG_INF("NOTE", "POST %s -> status=%d body=%s", STICKY_NOTE_URL, status, body.c_str());
  return status;
}

void ensureTlsWallClock() {
  if (syncNoteClockAndTz() >= sticky_time::kMinValidEpoch) return;
  const char* curTz = getenv("TZ");
  const std::string tzRule = (curTz && curTz[0]) ? curTz : sticky_time::kDefaultPosixTz;
  configTzTime(tzRule.c_str(), "pool.ntp.org", "time.google.com");
  const unsigned long deadline = millis() + 2500;
  while (millis() < deadline) {
    const time_t nowT = time(nullptr);
    if (nowT >= sticky_time::kMinValidEpoch) {
#if SOC_I2C_NUM > 1
      Wire1.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      sticky_time::writePcf8563Utc(nowT, Wire1);
#else
      Wire.begin(sticky_board::kPinSensorSda, sticky_board::kPinSensorScl, 400000);
      sticky_time::writePcf8563Utc(nowT, Wire);
#endif
      return;
    }
    delay(50);
  }
  struct timeval tv{sticky_time::kMinValidEpoch, 0};
  settimeofday(&tv, nullptr);
  LOG_INF("NOTE", "Using fallback epoch for TLS validation");
}

struct WifiCand {
  std::string ssid;
  std::string pass;
};

bool tryConnectWifi(const char* ssid, const char* pass, const unsigned long timeoutMs) {
  if (sticky_time::isPlaceholderOrEmpty(ssid)) return false;
  const char* cleanPass = sticky_time::isPlaceholderOrEmpty(pass) ? "" : pass;
  LOG_INF("NOTE", "Connecting Wi-Fi: %s", ssid);
  WiFi.disconnect(true, false);
  delay(50);
  WiFi.begin(ssid, cleanPass);
  const unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    delay(100);
  }
  if (WiFi.status() == WL_CONNECTED) {
    LOG_INF("NOTE", "Wi-Fi connected (%s) IP=%s", ssid, WiFi.localIP().toString().c_str());
    return true;
  }
  LOG_ERR("NOTE", "Wi-Fi failed for %s (status=%d)", ssid, static_cast<int>(WiFi.status()));
  return false;
}

bool connectWifiBriefly() {
  WIFI_STORE.loadFromFile();
  std::vector<WifiCand> cands;
  const size_t n = WIFI_STORE.getCredentialCount();
  for (size_t i = 0; i < n; ++i) {
    if (const auto cred = WIFI_STORE.getCredentialAt(i)) {
      if (!sticky_time::isPlaceholderOrEmpty(cred->ssid.c_str())) {
        cands.push_back({cred->ssid, cred->password});
      }
    }
  }
  if (Storage.exists(kSharedWifiPath)) {
    const String raw = Storage.readFile(kSharedWifiPath);
    JsonDocument wdoc;
    if (!deserializeJson(wdoc, raw.c_str()) && wdoc.is<JsonArray>()) {
      for (JsonObject item : wdoc.as<JsonArray>()) {
        const char* s = item["ssid"] | "";
        const char* p = item["pass"] | "";
        if (!sticky_time::isPlaceholderOrEmpty(s)) cands.push_back({s, p});
      }
    }
  }
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_SSID_1)) {
    cands.push_back({STICKY_WIFI_SSID_1,
                     sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_PASS_1) ? "" : STICKY_WIFI_PASS_1});
    if (!sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_PASS_1_ALT)) {
      cands.push_back({STICKY_WIFI_SSID_1, STICKY_WIFI_PASS_1_ALT});
    }
  }
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_SSID_2)) {
    cands.push_back({STICKY_WIFI_SSID_2,
                     sticky_time::isPlaceholderOrEmpty(STICKY_WIFI_PASS_2) ? "" : STICKY_WIFI_PASS_2});
  }
  if (cands.empty()) return false;

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  const int found = WiFi.scanNetworks(false, false, false, 150);
  if (found > 0) {
    for (const auto& c : cands) {
      bool visible = false;
      for (int i = 0; i < found; ++i) {
        if (WiFi.SSID(i) == c.ssid.c_str()) {
          visible = true;
          break;
        }
      }
      if (visible && tryConnectWifi(c.ssid.c_str(), c.pass.c_str(), 7500)) {
        WiFi.scanDelete();
        ensureTlsWallClock();
        return true;
      }
    }
  }
  WiFi.scanDelete();

  for (const auto& c : cands) {
    if (tryConnectWifi(c.ssid.c_str(), c.pass.c_str(), 6000)) {
      ensureTlsWallClock();
      return true;
    }
  }
  return false;
}

void shutdownWifi() {
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  delay(20);
}

bool writeChunkedWavToSdFile(const std::string& path, const sticky_voice_core::ChunkedWavBuffer& wav) {
  HalFile f;
  if (!Storage.openFileForWrite("NOTE", path, f)) return false;
  uint8_t buf[4096];
  const size_t total = wav.totalWavBytes();
  size_t written = 0;
  while (written < total) {
    const size_t got = wav.readWavSlice(written, buf, sizeof(buf));
    if (got == 0 || f.write(buf, got) != got) {
      f.close();
      Storage.remove(path.c_str());
      return false;
    }
    written += got;
  }
  f.close();
  return true;
}

bool copyAndRemoveSdFile(const std::string& srcPath, const std::string& dstPath) {
  if (srcPath == dstPath) return true;
  if (Storage.exists(dstPath.c_str())) {
    Storage.remove(dstPath.c_str());
  }
  HalFile src;
  if (!Storage.openFileForRead("NOTE", srcPath, src)) return false;
  HalFile dst;
  if (!Storage.openFileForWrite("NOTE", dstPath, dst)) {
    src.close();
    return false;
  }
  uint8_t buf[2048];
  bool ok = true;
  while (true) {
    const int got = src.read(buf, sizeof(buf));
    if (got <= 0) break;
    if (dst.write(buf, static_cast<size_t>(got)) != static_cast<size_t>(got)) {
      ok = false;
      break;
    }
  }
  src.close();
  dst.close();
  if (ok) {
    Storage.remove(srcPath.c_str());
    return true;
  }
  Storage.remove(dstPath.c_str());
  return false;
}

std::vector<std::string> listDirWavBaseNames(const char* dirPath, const int maxItems) {
  std::vector<std::string> wavNames;
  if (!Storage.exists(dirPath)) return wavNames;
  HalFile dir = Storage.open(dirPath);
  if (!dir || !dir.isDirectory()) return wavNames;
  dir.rewindDirectory();

  char name[128];
  for (auto entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    if (!entry.isDirectory()) {
      entry.getName(name, sizeof(name));
      const char* base = std::strrchr(name, '/');
      base = base ? (base + 1) : name;
      const size_t nlen = std::strlen(base);
      if (nlen > 4 && std::strcmp(base + nlen - 4, ".wav") == 0) {
        wavNames.emplace_back(base);
      }
    }
    entry.close();
    if (maxItems > 0 && static_cast<int>(wavNames.size()) >= maxItems) break;
  }
  dir.close();
  std::sort(wavNames.begin(), wavNames.end());
  return wavNames;
}

void pruneArchiveDirectory() {
  auto archived = listDirWavBaseNames(kArchiveDir, 0);
  if (archived.size() <= kMaxArchiveNotes) return;
  const size_t excess = archived.size() - kMaxArchiveNotes;
  for (size_t i = 0; i < excess; ++i) {
    const std::string stem = archived[i].substr(0, archived[i].size() - 4);
    const std::string wavP = std::string(kArchiveDir) + "/" + stem + ".wav";
    const std::string jsonP = std::string(kArchiveDir) + "/" + stem + ".json";
    Storage.remove(wavP.c_str());
    Storage.remove(jsonP.c_str());
  }
}

void archiveNotePair(const std::string& queueDir, const std::string& wavFileName) {
  ensureNoteDirectories();
  const std::string stem = wavFileName.substr(0, wavFileName.size() - 4);
  const std::string srcWav = queueDir + "/" + stem + ".wav";
  const std::string srcJson = queueDir + "/" + stem + ".json";
  const std::string dstWav = std::string(kArchiveDir) + "/" + stem + ".wav";
  const std::string dstJson = std::string(kArchiveDir) + "/" + stem + ".json";

  if (!copyAndRemoveSdFile(srcWav, dstWav)) {
    Storage.remove(srcWav.c_str());
  }
  if (Storage.exists(srcJson.c_str())) {
    if (!copyAndRemoveSdFile(srcJson, dstJson)) {
      Storage.remove(srcJson.c_str());
    }
  }
  pruneArchiveDirectory();
}

bool saveQueuedNote(const std::string& noteId, const sticky_voice_core::ChunkedWavBuffer& wav,
                    const std::string& jsonMeta, std::string* outWavFileName = nullptr) {
  ensureNoteDirectories();
  const std::string wavName = noteId + ".wav";
  const std::string wavPath = std::string(kQueueDir) + "/" + wavName;
  const std::string jsonPath = std::string(kQueueDir) + "/" + noteId + ".json";

  if (!writeChunkedWavToSdFile(wavPath, wav)) return false;
  if (!Storage.writeFile(jsonPath.c_str(), String(jsonMeta.c_str()))) {
    Storage.remove(wavPath.c_str());
    return false;
  }
  if (outWavFileName) *outWavFileName = wavName;
  LOG_INF("NOTE", "Persisted note to queue %s (%u bytes)", wavPath.c_str(),
          static_cast<unsigned>(wav.totalWavBytes()));
  return true;
}

int flushDirNotes(const char* dirPath, const int maxFlush, const std::string& skipWavName = "",
                  std::string* outLastSummary = nullptr, int* outLastStatus = nullptr) {
  const auto wavFiles = listDirWavBaseNames(dirPath, 0);
  int flushed = 0;
  for (const auto& fname : wavFiles) {
    if (maxFlush > 0 && flushed >= maxFlush) break;
    if (!skipWavName.empty() && fname == skipWavName) continue;

    const std::string wavPath = std::string(dirPath) + "/" + fname;
    const std::string jsonPath = wavPath.substr(0, wavPath.size() - 4) + ".json";
    std::string meta = Storage.exists(jsonPath.c_str())
                           ? Storage.readFile(jsonPath.c_str()).c_str()
                           : std::string("{\"device\":\"reterminal-sticky\"}");

    HalFile fWav;
    if (!Storage.openFileForRead("NOTE", wavPath, fWav)) continue;
    const size_t fSize = fWav.fileSize();
    if (fSize <= kWavHeaderSize) {
      fWav.close();
      Storage.remove(wavPath.c_str());
      Storage.remove(jsonPath.c_str());
      continue;
    }

    MultipartStream stream;
    buildMultipartEnvelope(meta, stream);
    stream.fileWav = &fWav;
    stream.wavSize = fSize;
    stream.filePos = 0;

    std::string shortSum;
    const int status = postMultipart(stream, &shortSum);
    fWav.close();
    if (outLastStatus) *outLastStatus = status;
    if (status >= 200 && status < 300) {
      archiveNotePair(dirPath, fname);
      if (outLastSummary && !shortSum.empty()) *outLastSummary = shortSum;
      ++flushed;
      LOG_INF("NOTE", "Uploaded & archived queued note %s", fname.c_str());
    } else {
      break;
    }
  }
  return flushed;
}

int flushAllQueuedNotes(const int maxFlush, const std::string& skipWavName = "",
                        std::string* outLastSummary = nullptr, int* outLastStatus = nullptr) {
  int total = flushDirNotes(kQueueDir, maxFlush, skipWavName, outLastSummary, outLastStatus);
  if (maxFlush <= 0 || total < maxFlush) {
    const int rem = (maxFlush <= 0) ? 0 : (maxFlush - total);
    total += flushDirNotes(kLegacyQueueDir, rem, "", outLastSummary, outLastStatus);
  }
  return total;
}

}  // namespace

StickyVoiceNoteManager& voiceNoteManager() {
  static StickyVoiceNoteManager mgr;
  return mgr;
}

bool StickyVoiceNoteManager::isStartDoubleTapHotspot(const GfxRenderer& renderer, const MappedInputManager& input) {
  if (!input.hasTouch()) return false;
  int x = 0;
  int y = 0;
  if (!input.wasScreenTapped(x, y)) return false;
  const int w = renderer.getScreenWidth();
  if (x < (w - 104) || y < 0 || y >= 88) {
    lastCornerTapMs_ = 0;
    return false;
  }
  const unsigned long now = millis();
  if (lastCornerTapMs_ != 0) {
    const unsigned long dt = now - lastCornerTapMs_;
    if (dt >= kDoubleTapMinMs && dt <= kDoubleTapMaxMs) {
      lastCornerTapMs_ = 0;
      return true;
    }
  }
  lastCornerTapMs_ = now;
  return false;
}

bool StickyVoiceNoteManager::isStopTouchHotspot(const GfxRenderer& renderer, const MappedInputManager& input) {
  if (!input.hasTouch()) return false;
  int x = 0;
  int y = 0;
  if (!input.wasScreenTapped(x, y)) return false;
  const int w = renderer.getScreenWidth();
  const int h = renderer.getScreenHeight();
  const bool topStopBtn = (x >= w - 136 && y >= 0 && y <= 76);
  const bool bottomPill = (x >= 16 && x <= w - 16 && y >= h - 78 && y <= h);
  return topStopBtn || bottomPill;
}

int StickyVoiceNoteManager::countQueuedNotes() const {
  return static_cast<int>(listDirWavBaseNames(kQueueDir, 0).size() +
                          listDirWavBaseNames(kLegacyQueueDir, 0).size());
}

FlushReport StickyVoiceNoteManager::flushOfflineQueueDetailed(GfxRenderer& renderer, const int maxFlush) {
  FlushReport rep{};
  rep.remaining = countQueuedNotes();
  if (rep.remaining <= 0) {
    rep.status = FlushStatus::Empty;
    return rep;
  }
  if (sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_URL)) {
    rep.status = FlushStatus::NoUrl;
    return rep;
  }
  renderer.waitRefreshComplete();
  std::string summaryShort;
  if (!connectWifiBriefly()) {
    shutdownWifi();
    rep.status = FlushStatus::WifiFailed;
    return rep;
  }
  rep.sent = flushAllQueuedNotes(maxFlush, "", &summaryShort, &rep.lastHttpCode);
  shutdownWifi();
  rep.remaining = countQueuedNotes();
  if (rep.sent > 0) {
    NoteContext dummyCtx;
    dummyCtx.bookTitle = "離線佇列補傳";
    dummyCtx.page = rep.sent;
    dummyCtx.totalPages = rep.sent;
    dummyCtx.progressPercent = 100.0f;
    publishNoteSummaryToSd(dummyCtx, kSampleRate, true, summaryShort);
    rep.status = FlushStatus::Ok;
  } else {
    rep.status = FlushStatus::HttpFailed;
  }
  return rep;
}

int StickyVoiceNoteManager::flushOfflineQueue(GfxRenderer& renderer, const int maxFlush) {
  return flushOfflineQueueDetailed(renderer, maxFlush).sent;
}

void StickyVoiceNoteManager::drawRecordingBanner(GfxRenderer& renderer, const bool quietMode) const {
  const int sw = renderer.getScreenWidth();
  const int sh = renderer.getScreenHeight();

  // In quiet hours (22:00-07:00), draw 6px inverted outer border frame as silent visual feedback
  if (quietMode) {
    renderer.drawRect(0, 0, sw, sh, 6, true);
  }

  // Top 28px status bar + top-right stop touch target
  const auto& tr = sticky_i18n::trBundle();
  constexpr int barH = 28;
  renderer.fillRect(0, 0, sw, barH, true);
  const char* msg = quietMode ? tr.banner_rec_quiet : tr.banner_rec_normal;
  const int ty = std::max(1, (barH - static_cast<int>(kStickyNoteFontLineHeight)) / 2);
  drawUtf8Text(renderer, 10, ty, msg, false);

  const char* stopLabel = tr.btn_stop_rec;
  const int stopW = measureUtf8Width(stopLabel) + 18;
  const int stopX = sw - stopW - 6;
  renderer.fillRect(stopX, 2, stopW, barH - 4, false);
  drawUtf8Text(renderer, stopX + 9, ty, stopLabel, true);

  // Synchronous refresh + waitRefreshComplete() BEFORE PDM starts so SPI2 is 100% idle during capture
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  renderer.waitRefreshComplete();
}

void StickyVoiceNoteManager::drawPill(GfxRenderer& renderer, const char* text, const bool blackBg) const {
  const int sw = renderer.getScreenWidth();
  const int sh = renderer.getScreenHeight();
  const int textW = measureUtf8Width(text);
  const int padX = 16;
  const int boxW = std::min(sw - 24, textW + padX * 2);
  const int boxH = 44;
  const int boxX = (sw - boxW) / 2;
  const int boxY = sh - boxH - 22;

  renderer.fillRect(boxX, boxY, boxW, boxH, blackBg);
  renderer.drawRect(boxX, boxY, boxW, boxH, 2, !blackBg);
  if (!blackBg) {
    renderer.drawRect(boxX, boxY, boxW, boxH, 2, true);
  }
  const int tx = boxX + std::max(8, (boxW - textW) / 2);
  const int ty = boxY + std::max(2, (boxH - static_cast<int>(kStickyNoteFontLineHeight)) / 2);
  drawUtf8Text(renderer, tx, ty, text, !blackBg);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void StickyVoiceNoteManager::setToast(GfxRenderer& renderer, const char* text, const unsigned long durationMs) {
  drawPill(renderer, text, false);
  toastPendingClear_ = true;
  toastExpiresAt_ = millis() + durationMs;
}

bool StickyVoiceNoteManager::startRecording(GfxRenderer& renderer, NoteContext ctx) {
  if (recording_) return true;

  renderer.waitRefreshComplete();

  const auto psBefore = HalMemory::getPsramHeap();
  const auto inBefore = HalMemory::getInternalHeap();
  LOG_INF("NOTE", "Pre-alloc PSRAM total=%u free=%u maxBlk=%u | INT free=%u maxBlk=%u",
          static_cast<unsigned>(psBefore.totalBytes), static_cast<unsigned>(psBefore.freeBytes),
          static_cast<unsigned>(psBefore.largestBlockBytes), static_cast<unsigned>(inBefore.freeBytes),
          static_cast<unsigned>(inBefore.largestBlockBytes));

  bool reserved = wavBuf_.reserveForRecording();
  if (!reserved || wavBuf_.allocatedChunkCount() < 4) {
    if (auto* fcm = renderer.getFontCacheManager()) {
      fcm->releaseSdFontCaches();
      fcm->clearCache();
    }
    freeink::MemoryManager::instance().clearCaches(0);
    reserved = wavBuf_.reserveForRecording();
  }

  if (!reserved) {
    const auto psAfter = HalMemory::getPsramHeap();
    LOG_ERR("NOTE", "Chunked WAV reserve failed (PSRAM free=%u maxBlk=%u)",
            static_cast<unsigned>(psAfter.freeBytes), static_cast<unsigned>(psAfter.largestBlockBytes));
    setToast(renderer, sticky_i18n::trBundle().msg_oom, 1500);
    return false;
  }

  quietSession_ = isQuietTimeNow();
  if (!quietSession_) {
    playBuzzerTone(1400, 35, 1);
  }

  // Paint banner and wait for EP_BUSY(18) idle BEFORE initializing PDM microphone
  drawRecordingBanner(renderer, quietSession_);

  // Clean IOMUX release of GPIO19/20 + 150ms LOW reset then 20ms HIGH settle of TPS22916 PDM_EN (GPIO38)
  release_usb_jtag_pins();
  gpio_reset_pin(static_cast<gpio_num_t>(kMicPowerPin));
  gpio_set_direction(static_cast<gpio_num_t>(kMicPowerPin), GPIO_MODE_OUTPUT);
  gpio_set_level(static_cast<gpio_num_t>(kMicPowerPin), 0);
  delay(150);
  gpio_set_level(static_cast<gpio_num_t>(kMicPowerPin), 1);
  delay(20);

  if (!gMic.begin(kSampleRate)) {
    LOG_ERR("NOTE", "PDM microphone begin failed");
    wavBuf_.clear();
    gpio_set_level(static_cast<gpio_num_t>(kMicPowerPin), 0);
    setToast(renderer, sticky_i18n::trBundle().msg_mic_fail, 1800);
    return false;
  }

  ctx_ = std::move(ctx);
  vadTracker_ = sticky_voice_core::SilenceAutoStopTracker(sticky_prefs::getVadAutoStop());
  recording_ = true;
  toastPendingClear_ = false;
  recordStartMs_ = millis();

  LOG_INF("NOTE", "Started chunked voice recording (%u x %uB chunks, max %us, dram=%d, quiet=%d)",
          static_cast<unsigned>(wavBuf_.allocatedChunkCount()),
          static_cast<unsigned>(wavBuf_.chunkBytes()),
          static_cast<unsigned>(wavBuf_.maxSamples() / kSampleRate),
          static_cast<int>(wavBuf_.usedFallbackDram()),
          static_cast<int>(quietSession_));
  return true;
}

TickResult StickyVoiceNoteManager::tick(GfxRenderer& renderer) {
  TickResult res;
  if (recording_) {
    res.active = true;
    int16_t scratch[512];
    // Pure RAM capture: ZERO SPI2 (EPD / SD) operations allowed inside recording loop
    bool vadAutoStop = false;
    for (int burst = 0; burst < 6 && wavBuf_.pcmSamples() < wavBuf_.maxSamples(); ++burst) {
      const size_t avail = wavBuf_.maxSamples() - wavBuf_.pcmSamples();
      const size_t batch = std::min<size_t>(512, avail);
      const int got = gMic.read(scratch, batch, 5);
      if (got <= 0) break;
      wavBuf_.appendSamples(scratch, static_cast<size_t>(got));
      if (vadTracker_.feed(scratch, static_cast<size_t>(got))) {
        vadAutoStop = true;
        break;
      }
    }

    if (vadAutoStop || (millis() - recordStartMs_) >= kMaxSeconds * 1000UL ||
        wavBuf_.pcmSamples() >= wavBuf_.maxSamples()) {
      LOG_INF("NOTE", "Recording stopped (%s, %u samples)", vadAutoStop ? "vad-silence" : "limit",
              static_cast<unsigned>(wavBuf_.pcmSamples()));
      stopAndUpload(renderer);
      res.active = false;
    }
    return res;
  }

  if (toastPendingClear_ && static_cast<long>(millis() - toastExpiresAt_) >= 0) {
    toastPendingClear_ = false;
    res.needsPageRedraw = true;
  }
  return res;
}

bool StickyVoiceNoteManager::stopAndUpload(GfxRenderer& renderer) {
  if (!recording_) return false;
  recording_ = false;

  int16_t tail[512];
  for (int i = 0; i < 4 && wavBuf_.pcmSamples() < wavBuf_.maxSamples(); ++i) {
    const size_t batch = std::min<size_t>(512, wavBuf_.maxSamples() - wavBuf_.pcmSamples());
    const int got = gMic.read(tail, batch, 5);
    if (got <= 0) break;
    wavBuf_.appendSamples(tail, static_cast<size_t>(got));
  }

  gMic.end();
  gpio_set_level(static_cast<gpio_num_t>(kMicPowerPin), 0);
  if (!quietSession_) {
    playBuzzerTone(1600, 35, 2);
  }
  renderer.waitRefreshComplete();

  const size_t pcmSamples = wavBuf_.pcmSamples();
  if (pcmSamples < kMinValidSamples) {
    wavBuf_.clear();
    LOG_INF("NOTE", "Recording too short (%u samples), discarded", static_cast<unsigned>(pcmSamples));
    setToast(renderer, sticky_i18n::trBundle().msg_rec_too_short, 1200);
    return false;
  }

  // Trim leading/trailing silence (250ms padding kept) before shrinking & saving
  wavBuf_.trimSilence();
  wavBuf_.shrinkToFit();
  const size_t trimmedSamples = wavBuf_.pcmSamples();
  const size_t wavLen = wavBuf_.totalWavBytes();

  const time_t idEpoch = syncNoteClockAndTz();
  const auto& tr = sticky_i18n::trBundle();
  char idBuf[48];
  snprintf(idBuf, sizeof(idBuf), "note_%010lu_%05lu",
           static_cast<unsigned long>(idEpoch > 0 ? idEpoch : 0),
           static_cast<unsigned long>(millis() % 100000UL));
  const std::string noteId = idBuf;
  const std::string jsonMeta = buildContextJson(noteId, ctx_, trimmedSamples);

  // Step 1: Persist to /notes/queue FIRST (zero data loss even if Wi-Fi fails or battery drops)
  std::string queuedWavName;
  const bool persistedQueue = saveQueuedNote(noteId, wavBuf_, jsonMeta, &queuedWavName);

  // Step 2: Attempt HTTPS upload when endpoint is configured; on HTTP 200 archive & flush older queue items
  bool uploaded = false;
  int flushedOld = 0;
  std::string aiSummaryShort;
  std::string aiTitle;
  std::string aiTranscript;
  if (!sticky_time::isPlaceholderOrEmpty(STICKY_NOTE_URL)) {
    drawPill(renderer, tr.msg_uploading_note, false);
    renderer.waitRefreshComplete();
    if (connectWifiBriefly()) {
      MultipartStream stream;
      buildMultipartEnvelope(jsonMeta, stream);
      stream.chunkWav = &wavBuf_;
      stream.wavSize = wavLen;
      const int status = postMultipart(stream, &aiSummaryShort, &aiTitle, &aiTranscript);
      uploaded = (status >= 200 && status < 300);
      if (uploaded) {
        if (persistedQueue && !queuedWavName.empty()) {
          archiveNotePair(kQueueDir, queuedWavName);
        }
        flushedOld = flushAllQueuedNotes(2, queuedWavName);
      }
    }
    shutdownWifi();
  }

  if (uploaded || persistedQueue) {
    publishNoteSummaryToSd(ctx_, pcmSamples, uploaded, aiSummaryShort);
    prependReadingMemoToSd(noteId, ctx_, pcmSamples, uploaded, aiTitle, aiSummaryShort, aiTranscript);
  }

  wavBuf_.clear();

  if (uploaded) {
    setToast(renderer, flushedOld > 0 ? tr.msg_note_saved_flushed : tr.msg_note_saved, 1600);
    return true;
  }
  if (persistedQueue) {
    setToast(renderer, tr.msg_note_queued, 2000);
    return false;
  }
  setToast(renderer, tr.msg_note_failed, 2000);
  return false;
}

void StickyVoiceNoteManager::cancel() {
  if (recording_) {
    recording_ = false;
    gMic.end();
    gpio_set_level(static_cast<gpio_num_t>(kMicPowerPin), 0);
  }
  wavBuf_.clear();
  toastPendingClear_ = false;
  shutdownWifi();
}

}  // namespace sticky_note
