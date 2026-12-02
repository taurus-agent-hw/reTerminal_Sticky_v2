#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <esp_partition.h>
#include <esp_rom_crc.h>

namespace sticky_sleep_image {

static constexpr uint32_t kMagic = 0x53544B53u;  // 'STKS'
static constexpr uint16_t kVersion = 1u;         // 48,000 B (1-bit panel native)
static constexpr uint16_t kVersionGray4 = 2u;    // 96,000 B (48,000 B LSB + 48,000 B MSB)
static constexpr uint16_t kFlagOriginSd = 0x0001u;
static constexpr uint16_t kFlagGray4 = 0x0002u;
static constexpr uint16_t kPanelW = 800u;
static constexpr uint16_t kPanelH = 480u;
static constexpr size_t kFrameBytes = 48000u;    // 800 * 480 / 8 panel 1-bit MSB
static constexpr size_t kGray4Bytes = 96000u;    // 48000 LSB + 48000 MSB

struct __attribute__((packed)) Header {
  uint32_t magic;
  uint16_t version;
  uint16_t width;
  uint16_t height;
  uint16_t flags;
  uint32_t length;
  uint32_t crc32;
};

static_assert(sizeof(Header) == 20, "Sleep image flash header must be 20 bytes");

static constexpr size_t kEraseBytes = ((sizeof(Header) + kFrameBytes + 4095u) / 4096u) * 4096u;      // 49,152
static constexpr size_t kGray4EraseBytes = ((sizeof(Header) + kGray4Bytes + 4095u) / 4096u) * 4096u; // 98,304 (< 0x20000)
static constexpr const char* kSdSleepBinPath = "/sticky/sleep_screen.bin";

inline const esp_partition_t* findStoragePartition() {
  return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "storage");
}

inline bool isHeaderPlausible(const Header& hdr) {
  if (hdr.magic != kMagic || hdr.width != kPanelW || hdr.height != kPanelH) return false;
  if (hdr.version == kVersion && hdr.length == kFrameBytes) return true;
  if (hdr.version == kVersionGray4 && hdr.length == kGray4Bytes) return true;
  return false;
}

inline bool readHeader(Header& outHdr) {
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < kEraseBytes) return false;
  if (esp_partition_read(part, 0, &outHdr, sizeof(Header)) != ESP_OK) return false;
  return isHeaderPlausible(outHdr);
}

inline bool verifyFlashCrc(const Header& hdr, const esp_partition_t* part) {
  uint8_t chunk[512];
  uint32_t crc = 0;
  size_t remaining = hdr.length;
  size_t off = sizeof(Header);
  while (remaining > 0) {
    const size_t n = (remaining > sizeof(chunk)) ? sizeof(chunk) : remaining;
    if (esp_partition_read(part, off, chunk, n) != ESP_OK) return false;
    crc = esp_rom_crc32_le(crc, chunk, static_cast<uint32_t>(n));
    off += n;
    remaining -= n;
  }
  return crc == hdr.crc32;
}

inline bool hasValidFlashImage(Header* outHdr = nullptr) {
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < kEraseBytes) return false;
  Header hdr{};
  if (esp_partition_read(part, 0, &hdr, sizeof(Header)) != ESP_OK) return false;
  if (!isHeaderPlausible(hdr)) return false;
  if (part->size < sizeof(Header) + hdr.length) return false;
  if (!verifyFlashCrc(hdr, part)) return false;
  if (outHdr) *outHdr = hdr;
  return true;
}

// Loads either 48KB (1-bit) or 96KB (4G: LSB 48KB + MSB 48KB) from Flash.
inline bool loadFromFlashEx(uint8_t* dst, size_t maxBytes, size_t* outLen = nullptr) {
  if (!dst || maxBytes < kFrameBytes) return false;
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < kEraseBytes) return false;
  Header hdr{};
  if (esp_partition_read(part, 0, &hdr, sizeof(Header)) != ESP_OK) return false;
  if (!isHeaderPlausible(hdr) || hdr.length > maxBytes || part->size < sizeof(Header) + hdr.length) return false;
  if (esp_partition_read(part, sizeof(Header), dst, hdr.length) != ESP_OK) return false;
  if (esp_rom_crc32_le(0, dst, hdr.length) != hdr.crc32) return false;
  if (outLen) *outLen = hdr.length;
  return true;
}

// Backward-compatible 48KB loader (for 1-bit callers)
inline bool loadFromFlash(uint8_t* dst48k, size_t maxBytes = kFrameBytes) {
  size_t got = 0;
  return loadFromFlashEx(dst48k, maxBytes, &got) && got == kFrameBytes;
}

// Saves either 48KB (1-bit, v1) or 96KB (4G, v2) to Flash.
inline bool saveToFlashEx(const uint8_t* data, size_t len, uint16_t flags = 0) {
  if (!data || (len != kFrameBytes && len != kGray4Bytes)) return false;
  const size_t eraseBytes = ((sizeof(Header) + len + 4095u) / 4096u) * 4096u;
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < eraseBytes) return false;

  const uint16_t ver = (len == kGray4Bytes) ? kVersionGray4 : kVersion;
  const uint16_t effFlags = (len == kGray4Bytes) ? (flags | kFlagGray4) : flags;
  const uint32_t newCrc = esp_rom_crc32_le(0, data, static_cast<uint32_t>(len));
  Header existing{};
  if (readHeader(existing) && existing.version == ver && existing.length == len &&
      existing.crc32 == newCrc && existing.flags == effFlags && verifyFlashCrc(existing, part)) {
    return true;  // Identical image already cached; avoid unnecessary flash erase
  }

  if (esp_partition_erase_range(part, 0, eraseBytes) != ESP_OK) return false;
  const Header hdr{kMagic, ver, kPanelW, kPanelH, effFlags, static_cast<uint32_t>(len), newCrc};
  if (esp_partition_write(part, 0, &hdr, sizeof(Header)) != ESP_OK) return false;
  return esp_partition_write(part, sizeof(Header), data, len) == ESP_OK;
}

inline bool saveToFlash(const uint8_t* data48k, uint16_t flags = 0) {
  return saveToFlashEx(data48k, kFrameBytes, flags);
}

inline bool clearFlash() {
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < 4096u) return false;
  Header hdr{};
  if (!readHeader(hdr)) return true;  // Already absent; skip flash wear
  return esp_partition_erase_range(part, 0, 4096u) == ESP_OK;
}

}  // namespace sticky_sleep_image
