#pragma once

// Rolling PackBits-compressed 48,000-byte framebuffer cache inside the 16 MB
// "storage" partition (offset 0x20000..0x320000, strictly after the 48 KB sleep
// image region). Allows ota_0 to seed Ssd2677Driver's retained old-plane after
// deep sleep so minute clock ticks execute silent partial FAST_REFRESH instead
// of flashing full-black on every wakeup.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>

#include "sticky_sleep_image.h"

namespace sticky_frame_cache {

static constexpr uint32_t kMagic = 0x53544B46u;  // 'STKF'
static constexpr size_t kFrameBytes = 48000u;
static constexpr size_t kBaseOffset = 0x20000u;   // Past sleep_image (0..0xC000) + spare
static constexpr size_t kSlotSpan = 49152u;       // 12 * 4096 B (max for raw fallback)
static constexpr size_t kRingSlots = 64u;         // 64x wear-leveling (~3 MB of 16 MB storage)
static constexpr uint16_t kFmtRaw = 0u;
static constexpr uint16_t kFmtPackBits = 1u;

struct __attribute__((packed)) SlotHeader {
  uint32_t magic;
  uint32_t seq;
  uint32_t rawCrc32;
  uint32_t payloadLen;
  uint16_t format;
  uint16_t reserved;
};
static_assert(sizeof(SlotHeader) == 20, "SlotHeader must be 20 bytes");

namespace detail {

inline size_t packBitsEncode(const uint8_t* src, size_t len, uint8_t* dst, size_t maxDst) {
  size_t i = 0;
  size_t o = 0;
  while (i < len) {
    // Look ahead for >= 3 repeated bytes
    size_t run = 1;
    while (i + run < len && run < 128 && src[i + run] == src[i]) {
      ++run;
    }
    if (run >= 3) {
      if (o + 2 > maxDst) return 0;
      dst[o++] = static_cast<uint8_t>(257u - run);  // 129..255 => 128..2 repeats (here 3..128)
      dst[o++] = src[i];
      i += run;
      continue;
    }
    // Literal run until a 3-byte repeat or 128 bytes
    const size_t litStart = i;
    size_t litLen = 0;
    while (i < len && litLen < 128) {
      size_t ahead = 1;
      while (i + ahead < len && ahead < 3 && src[i + ahead] == src[i]) {
        ++ahead;
      }
      if (ahead >= 3) break;
      ++i;
      ++litLen;
    }
    if (litLen > 0) {
      if (o + 1 + litLen > maxDst) return 0;
      dst[o++] = static_cast<uint8_t>(litLen - 1);
      std::memcpy(dst + o, src + litStart, litLen);
      o += litLen;
    }
  }
  return o;
}

inline bool packBitsDecode(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstLen) {
  size_t i = 0;
  size_t o = 0;
  while (i < srcLen && o < dstLen) {
    const int8_t hdr = static_cast<int8_t>(src[i++]);
    if (hdr >= 0) {
      const size_t n = static_cast<size_t>(hdr) + 1u;
      if (i + n > srcLen || o + n > dstLen) return false;
      std::memcpy(dst + o, src + i, n);
      i += n;
      o += n;
    } else if (hdr != -128) {
      const size_t n = static_cast<size_t>(1 - hdr);
      if (i >= srcLen || o + n > dstLen) return false;
      std::memset(dst + o, src[i++], n);
      o += n;
    }
  }
  return o == dstLen && i == srcLen;
}

inline uint8_t* allocTemp(size_t sz) {
  uint8_t* p = static_cast<uint8_t*>(heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!p) p = static_cast<uint8_t*>(malloc(sz));
  return p;
}

inline bool findLatestSlot(const esp_partition_t* part, size_t& outSlot, SlotHeader& outHdr) {
  outSlot = 0;
  outHdr = SlotHeader{};
  if (!part || part->size < kBaseOffset + kRingSlots * kSlotSpan) return false;
  bool found = false;
  uint32_t bestSeq = 0;
  for (size_t s = 0; s < kRingSlots; ++s) {
    SlotHeader h{};
    if (esp_partition_read(part, kBaseOffset + s * kSlotSpan, &h, sizeof(h)) != ESP_OK) continue;
    // Accept payloadLen == 0 tombstones written by O(1) invalidate()
    if (h.magic != kMagic || h.seq == 0 ||
        sizeof(SlotHeader) + h.payloadLen > kSlotSpan) {
      continue;
    }
    if (!found || h.seq > bestSeq) {
      found = true;
      bestSeq = h.seq;
      outSlot = s;
      outHdr = h;
    }
  }
  return found;
}

}  // namespace detail

inline bool loadLastFrame(uint8_t* dst48k, size_t maxBytes = kFrameBytes) {
  if (!dst48k || maxBytes < kFrameBytes) return false;
  const esp_partition_t* part = sticky_sleep_image::findStoragePartition();
  size_t slot = 0;
  SlotHeader hdr{};
  if (!detail::findLatestSlot(part, slot, hdr) || hdr.payloadLen == 0) return false;

  const size_t slotOff = kBaseOffset + slot * kSlotSpan;
  if (hdr.format == kFmtRaw && hdr.payloadLen == kFrameBytes) {
    if (esp_partition_read(part, slotOff + sizeof(SlotHeader), dst48k, kFrameBytes) != ESP_OK) {
      return false;
    }
  } else if (hdr.format == kFmtPackBits) {
    uint8_t* comp = detail::allocTemp(hdr.payloadLen);
    if (!comp) return false;
    const bool rOk = (esp_partition_read(part, slotOff + sizeof(SlotHeader), comp, hdr.payloadLen) == ESP_OK);
    const bool dOk = rOk && detail::packBitsDecode(comp, hdr.payloadLen, dst48k, kFrameBytes);
    free(comp);
    if (!dOk) return false;
  } else {
    return false;
  }
  return esp_rom_crc32_le(0, dst48k, static_cast<uint32_t>(kFrameBytes)) == hdr.rawCrc32;
}

inline bool saveLastFrame(const uint8_t* fb48k, size_t len = kFrameBytes) {
  if (!fb48k || len != kFrameBytes) return false;
  const esp_partition_t* part = sticky_sleep_image::findStoragePartition();
  if (!part || part->size < kBaseOffset + kRingSlots * kSlotSpan) return false;

  const uint32_t crc = esp_rom_crc32_le(0, fb48k, static_cast<uint32_t>(kFrameBytes));
  size_t curSlot = 0;
  SlotHeader curHdr{};
  const bool hasCur = detail::findLatestSlot(part, curSlot, curHdr);
  if (hasCur && curHdr.payloadLen > 0 && curHdr.rawCrc32 == crc) {
    return true;  // Identical framebuffer already cached; zero flash wear
  }

  const size_t nextSlot = hasCur ? ((curSlot + 1u) % kRingSlots) : 0u;
  const uint32_t nextSeq = hasCur ? (curHdr.seq + 1u) : 1u;

  uint8_t* comp = detail::allocTemp(kFrameBytes);
  size_t compLen = comp ? detail::packBitsEncode(fb48k, kFrameBytes, comp, kFrameBytes - 1024u) : 0u;
  uint16_t fmt = kFmtRaw;
  const uint8_t* payload = fb48k;
  size_t payloadLen = kFrameBytes;
  if (comp && compLen > 0 && compLen < kFrameBytes - 1024u) {
    fmt = kFmtPackBits;
    payload = comp;
    payloadLen = compLen;
  }

  const size_t slotOff = kBaseOffset + nextSlot * kSlotSpan;
  const size_t eraseBytes = ((sizeof(SlotHeader) + payloadLen + 4095u) / 4096u) * 4096u;
  bool ok = (esp_partition_erase_range(part, slotOff, eraseBytes) == ESP_OK);
  if (ok) {
    const SlotHeader nh{kMagic, nextSeq, crc, static_cast<uint32_t>(payloadLen), fmt, 0u};
    ok = (esp_partition_write(part, slotOff, &nh, sizeof(nh)) == ESP_OK) &&
         (esp_partition_write(part, slotOff + sizeof(nh), payload, payloadLen) == ESP_OK);
  }
  if (comp) free(comp);
  return ok;
}

inline void invalidate() {
  const esp_partition_t* part = sticky_sleep_image::findStoragePartition();
  if (!part || part->size < kBaseOffset + kRingSlots * kSlotSpan) return;
  size_t curSlot = 0;
  SlotHeader curHdr{};
  if (!detail::findLatestSlot(part, curSlot, curHdr)) return;
  if (curHdr.payloadLen == 0) return;  // Already invalidated (zero flash erase!)
  // O(1) tombstone: write a single 0-length header at next ring slot instead of erasing all 64 slots
  const size_t nextSlot = (curSlot + 1u) % kRingSlots;
  const size_t slotOff = kBaseOffset + nextSlot * kSlotSpan;
  if (esp_partition_erase_range(part, slotOff, 4096u) == ESP_OK) {
    const SlotHeader tomb{kMagic, curHdr.seq + 1u, 0u, 0u, 0u, 0u};
    esp_partition_write(part, slotOff, &tomb, sizeof(tomb));
  }
}

}  // namespace sticky_frame_cache
