#pragma once

// Shared chunked PSRAM/DRAM PDM audio recorder and zero-copy WAV multipart streamer
// used by both ota_0 (voice memos) and ota_2 (reading notes).
//
// Why chunked: CrossPoint opens large ~16MB CJK fonts and caches in PSRAM,
// fragmenting the PSRAM heap so a single contiguous 1.92 MB allocation can fail
// even when several MB of PSRAM remain free. Allocating small 64 KB chunks solves OOM
// cleanly while keeping ZERO SPI2 (EPD / SD) traffic during live recording.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <esp_heap_caps.h>
#include <vector>

namespace sticky_voice_core {

static constexpr uint32_t kSampleRate = 16000;
static constexpr size_t kMaxSeconds = 60;
static constexpr size_t kWavHeaderSize = 44;
static constexpr size_t kChunkSamples = 32768;  // 64 KB per chunk (~2.048 s)
static constexpr size_t kChunkBytes = kChunkSamples * sizeof(int16_t);
static constexpr size_t kMaxChunks = 30;  // 30 * 2.048s = 61.44s (~1.92 MB non-contiguous)
static constexpr size_t kMaxPcmSamples = kSampleRate * kMaxSeconds;  // 960,000 samples

inline void writeLe16(uint8_t* dst, const uint16_t v) {
  dst[0] = v & 0xFF;
  dst[1] = (v >> 8) & 0xFF;
}

inline void writeLe32(uint8_t* dst, const uint32_t v) {
  dst[0] = v & 0xFF;
  dst[1] = (v >> 8) & 0xFF;
  dst[2] = (v >> 16) & 0xFF;
  dst[3] = (v >> 24) & 0xFF;
}

inline void encodeWavHeader(uint8_t* hdr44, const uint32_t pcmBytes,
                            const uint32_t sampleRate = kSampleRate) {
  const uint32_t riffSize = 36u + pcmBytes;
  const uint32_t byteRate = sampleRate * sizeof(int16_t);
  std::memcpy(hdr44 + 0, "RIFF", 4);
  writeLe32(hdr44 + 4, riffSize);
  std::memcpy(hdr44 + 8, "WAVEfmt ", 8);
  writeLe32(hdr44 + 16, 16);
  writeLe16(hdr44 + 20, 1);  // PCM
  writeLe16(hdr44 + 22, 1);  // mono
  writeLe32(hdr44 + 24, sampleRate);
  writeLe32(hdr44 + 28, byteRate);
  writeLe16(hdr44 + 32, sizeof(int16_t));
  writeLe16(hdr44 + 34, 16);
  std::memcpy(hdr44 + 36, "data", 4);
  writeLe32(hdr44 + 40, pcmBytes);
}

class ChunkedWavBuffer {
 public:
  ~ChunkedWavBuffer() { clear(); }

  void clear() {
    for (uint8_t* p : chunks_) {
      if (p) heap_caps_free(p);
    }
    chunks_.clear();
    chunkBytes_ = 0;
    pcmSamples_ = 0;
    maxSamples_ = 0;
    usedFallbackDram_ = false;
  }

  // Reserve up to maxChunks blocks (default 64 KB each in PSRAM; falls back to
  // smaller chunks or internal SRAM reserve if PSRAM is unavailable/tight).
  bool reserveForRecording() {
    clear();
    chunkBytes_ = kChunkBytes;
    const size_t psramLargest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (psramLargest >= kChunkBytes) {
      for (size_t i = 0; i < kMaxChunks; ++i) {
        auto* blk = static_cast<uint8_t*>(
            heap_caps_malloc(kChunkBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!blk) break;
        chunks_.push_back(blk);
      }
    }

    // Try 32 KB PSRAM chunks if 64 KB failed (heavy fragmentation recovery)
    if (chunks_.empty()) {
      chunkBytes_ = kChunkBytes / 2;
      for (size_t i = 0; i < kMaxChunks * 2; ++i) {
        auto* blk = static_cast<uint8_t*>(
            heap_caps_malloc(chunkBytes_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!blk) break;
        chunks_.push_back(blk);
      }
    }

    // Last-resort internal DRAM short buffer (~3-4s memo) keeping >= 40 KB internal free
    if (chunks_.empty()) {
      chunkBytes_ = 16384;
      usedFallbackDram_ = true;
      for (int i = 0; i < 6; ++i) {
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 64 * 1024) break;
        auto* blk = static_cast<uint8_t*>(
            heap_caps_malloc(chunkBytes_, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        if (!blk) break;
        chunks_.push_back(blk);
      }
    }

    if (chunks_.empty()) {
      chunkBytes_ = 0;
      maxSamples_ = 0;
      return false;
    }
    maxSamples_ = std::min(kMaxPcmSamples, (chunks_.size() * chunkBytes_) / sizeof(int16_t));
    return true;
  }

  // Append recorded samples (returns samples accepted)
  size_t appendSamples(const int16_t* src, size_t count) {
    if (!src || count == 0 || pcmSamples_ >= maxSamples_ || chunkBytes_ == 0) return 0;
    const size_t chunkCapSamples = chunkBytes_ / sizeof(int16_t);
    size_t accepted = 0;
    while (accepted < count && pcmSamples_ < maxSamples_) {
      const size_t cIdx = pcmSamples_ / chunkCapSamples;
      const size_t cOffSamples = pcmSamples_ % chunkCapSamples;
      if (cIdx >= chunks_.size()) break;
      const size_t take = std::min({count - accepted, maxSamples_ - pcmSamples_, chunkCapSamples - cOffSamples});
      auto* dst = reinterpret_cast<int16_t*>(chunks_[cIdx]) + cOffSamples;
      std::memcpy(dst, src + accepted, take * sizeof(int16_t));
      accepted += take;
      pcmSamples_ += take;
    }
    return accepted;
  }

  // Trim unused trailing preallocated chunks after stop() to free PSRAM immediately
  void shrinkToFit() {
    if (chunkBytes_ == 0) return;
    const size_t pcmBytes = pcmSamples_ * sizeof(int16_t);
    const size_t neededChunks = (pcmBytes + chunkBytes_ - 1) / chunkBytes_;
    while (chunks_.size() > neededChunks) {
      if (chunks_.back()) heap_caps_free(chunks_.back());
      chunks_.pop_back();
    }
  }

  void buildHeader(uint8_t* hdr44) const {
    encodeWavHeader(hdr44, static_cast<uint32_t>(pcmBytes()));
  }

  size_t pcmSamples() const { return pcmSamples_; }
  size_t maxSamples() const { return maxSamples_; }
  size_t pcmBytes() const { return pcmSamples_ * sizeof(int16_t); }
  size_t totalWavBytes() const { return kWavHeaderSize + pcmBytes(); }
  size_t allocatedChunkCount() const { return chunks_.size(); }
  size_t chunkBytes() const { return chunkBytes_; }
  bool usedFallbackDram() const { return usedFallbackDram_; }

  // Read arbitrary slice [offset, offset + len) from virtual [44B WAV header + PCM chunks]
  size_t readWavSlice(size_t offset, uint8_t* dst, size_t len) const {
    const size_t total = totalWavBytes();
    if (!dst || len == 0 || offset >= total) return 0;
    uint8_t hdr[kWavHeaderSize];
    buildHeader(hdr);
    size_t remaining = std::min(len, total - offset);
    size_t written = 0;
    size_t cur = offset;

    if (cur < kWavHeaderSize) {
      const size_t take = std::min(remaining, kWavHeaderSize - cur);
      std::memcpy(dst + written, hdr + cur, take);
      cur += take;
      written += take;
      remaining -= take;
    }

    while (remaining > 0 && chunkBytes_ > 0) {
      const size_t pcmOff = cur - kWavHeaderSize;
      const size_t cIdx = pcmOff / chunkBytes_;
      const size_t cOff = pcmOff % chunkBytes_;
      if (cIdx >= chunks_.size()) break;
      const size_t take = std::min(remaining, chunkBytes_ - cOff);
      std::memcpy(dst + written, chunks_[cIdx] + cOff, take);
      cur += take;
      written += take;
      remaining -= take;
    }
    return written;
  }

 private:
  std::vector<uint8_t*> chunks_;
  size_t chunkBytes_ = 0;
  size_t pcmSamples_ = 0;
  size_t maxSamples_ = 0;
  bool usedFallbackDram_ = false;
};

}  // namespace sticky_voice_core
