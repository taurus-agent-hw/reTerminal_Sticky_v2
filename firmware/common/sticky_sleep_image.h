#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <esp_partition.h>
#include <esp_rom_crc.h>

namespace sticky_sleep_image {

static constexpr uint32_t kMagic = 0x53544B53u;  // 'STKS'
static constexpr uint16_t kVersion = 1u;
static constexpr uint16_t kFlagOriginSd = 0x0001u;
static constexpr uint16_t kPanelW = 800u;
static constexpr uint16_t kPanelH = 480u;
static constexpr size_t kFrameBytes = 48000u;  // 800 * 480 / 8 panel 1-bit MSB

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

static constexpr size_t kEraseBytes = ((sizeof(Header) + kFrameBytes + 4095u) / 4096u) * 4096u;  // 49152
static constexpr const char* kSdSleepBinPath = "/sticky/sleep_screen.bin";

inline const esp_partition_t* findStoragePartition() {
  return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "storage");
}

inline bool isHeaderPlausible(const Header& hdr) {
  return hdr.magic == kMagic && hdr.version == kVersion && hdr.width == kPanelW &&
         hdr.height == kPanelH && hdr.length == kFrameBytes;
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
  size_t remaining = kFrameBytes;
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
  if (!verifyFlashCrc(hdr, part)) return false;
  if (outHdr) *outHdr = hdr;
  return true;
}

inline bool loadFromFlash(uint8_t* dst48k, size_t maxBytes = kFrameBytes) {
  if (!dst48k || maxBytes < kFrameBytes) return false;
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < kEraseBytes) return false;
  Header hdr{};
  if (esp_partition_read(part, 0, &hdr, sizeof(Header)) != ESP_OK) return false;
  if (!isHeaderPlausible(hdr)) return false;
  if (esp_partition_read(part, sizeof(Header), dst48k, kFrameBytes) != ESP_OK) return false;
  return esp_rom_crc32_le(0, dst48k, static_cast<uint32_t>(kFrameBytes)) == hdr.crc32;
}

inline bool saveToFlash(const uint8_t* data48k, uint16_t flags = 0) {
  if (!data48k) return false;
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < kEraseBytes) return false;

  const uint32_t newCrc = esp_rom_crc32_le(0, data48k, static_cast<uint32_t>(kFrameBytes));
  Header existing{};
  if (readHeader(existing) && existing.crc32 == newCrc && existing.flags == flags && verifyFlashCrc(existing, part)) {
    return true;  // Identical image already cached; avoid unnecessary flash erase
  }

  if (esp_partition_erase_range(part, 0, kEraseBytes) != ESP_OK) return false;
  const Header hdr{kMagic, kVersion, kPanelW, kPanelH, flags, static_cast<uint32_t>(kFrameBytes), newCrc};
  if (esp_partition_write(part, 0, &hdr, sizeof(Header)) != ESP_OK) return false;
  return esp_partition_write(part, sizeof(Header), data48k, kFrameBytes) == ESP_OK;
}

inline bool clearFlash() {
  const esp_partition_t* part = findStoragePartition();
  if (!part || part->size < 4096u) return false;
  Header hdr{};
  if (!readHeader(hdr)) return true;  // Already absent; skip flash wear
  return esp_partition_erase_range(part, 0, 4096u) == ESP_OK;
}

}  // namespace sticky_sleep_image
