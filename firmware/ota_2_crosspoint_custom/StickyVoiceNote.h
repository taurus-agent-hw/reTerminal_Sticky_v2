#pragma once

#include <cstdint>
#include <sticky_voice_note_core.h>
#include <string>

class GfxRenderer;
class MappedInputManager;

namespace sticky_note {

struct NoteContext {
  std::string bookFile;
  std::string bookTitle;
  std::string chapterTitle;
  int page = 1;
  int totalPages = 1;
  float progressPercent = 0.0f;
  bool hasTextLayer = true;  // false for .xtc / .xtch pure bitmap books (emits JSON null)
  std::string currentPageText;
};

struct TickResult {
  bool active = false;           // true while recording owns the screen/buttons
  bool needsPageRedraw = false;  // true once a toast expires and the page should repaint
};

enum class FlushStatus : uint8_t {
  Ok = 0,
  Empty,
  NoUrl,
  WifiFailed,
  HttpFailed,
};

struct FlushReport {
  FlushStatus status = FlushStatus::Empty;
  int sent = 0;
  int remaining = 0;
  int lastHttpCode = 0;
};

class StickyVoiceNoteManager {
 public:
  bool isRecording() const { return recording_; }

  // Double-tap top-right hotspot [w-104..w, 0..88] within 650ms to start recording (anti-thumb-misfire).
  bool isStartDoubleTapHotspot(const GfxRenderer& renderer, const MappedInputManager& input);

  // Single-tap hotspot while recording: top-right "■ 結束" button or bottom pill.
  static bool isStopTouchHotspot(const GfxRenderer& renderer, const MappedInputManager& input);

  // Count pending offline .wav notes in /notes/queue (plus legacy /notes_queue).
  int countQueuedNotes() const;

  // Flush pending offline notes via temporary Wi-Fi -> HTTPS POST -> /notes/archive.
  FlushReport flushOfflineQueueDetailed(GfxRenderer& renderer, int maxFlush = 10);
  int flushOfflineQueue(GfxRenderer& renderer, int maxFlush = 10);

  // Start capturing 16kHz mono PCM into PSRAM (up to 60s = 1.92MB, zero SPI2 access while recording).
  bool startRecording(GfxRenderer& renderer, NoteContext ctx);

  // Stop capture, persist to /notes/queue, upload via HTTPS POST, and archive to /notes/archive (<=50).
  bool stopAndUpload(GfxRenderer& renderer);

  // Pump PDM RX while recording, auto-stop at 60s, and expire non-blocking toasts.
  TickResult tick(GfxRenderer& renderer);

  // Abort active capture without uploading (used on Sleep / exit).
  void cancel();

 private:
  void drawRecordingBanner(GfxRenderer& renderer, bool quietMode) const;
  void drawPill(GfxRenderer& renderer, const char* text, bool blackBg) const;
  void setToast(GfxRenderer& renderer, const char* text, unsigned long durationMs);

  bool recording_ = false;
  bool quietSession_ = false;
  bool toastPendingClear_ = false;
  unsigned long toastExpiresAt_ = 0;
  unsigned long recordStartMs_ = 0;
  unsigned long lastCornerTapMs_ = 0;
  sticky_voice_core::ChunkedWavBuffer wavBuf_;
  sticky_voice_core::SilenceAutoStopTracker vadTracker_;
  NoteContext ctx_;
};

StickyVoiceNoteManager& voiceNoteManager();

}  // namespace sticky_note
