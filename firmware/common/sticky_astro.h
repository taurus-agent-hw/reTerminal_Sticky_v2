#pragma once

// Offline NOAA Solar Sunrise/Sunset & Synodic Moon Phase calculator for ota_0 Mechanical Watch Dial.
// Zero heap allocations, zero external API dependency (coordinates configurable via .env / NVS).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>

namespace sticky_astro {

struct AstroSnapshot {
  bool valid = false;
  bool isDay = true;
  int sunriseMin = 360;    // Local minutes from midnight (default 06:00)
  int sunsetMin = 1080;    // Local minutes from midnight (default 18:00)
  int nowMin = 720;        // Current local minutes from midnight
  float arcPos = 0.5f;     // [0..1] left->right position across upper watchmaker window
  float moonPhase = 0.0f;  // [0..1): 0=New, 0.25=FirstQ, 0.5=Full, 0.75=LastQ
  int moonIllumPct = 0;    // 0..100
  uint8_t moonPhaseIdx = 0;  // 0..7
};

namespace detail {

static constexpr double kPi = 3.14159265358979323846;
static constexpr double kDegToRad = kPi / 180.0;
static constexpr double kRadToDeg = 180.0 / kPi;
static constexpr double kSynodicMonthSec = 29.530588853 * 86400.0;
static constexpr double kRefNewMoonEpoch = 947182440.0;  // 2000-01-06 18:14:00 UTC

inline int computeLocalUtcOffsetMin(time_t utcEpoch, const struct tm& localTm) {
  struct tm utcTm{};
  if (!gmtime_r(&utcEpoch, &utcTm)) return 480;
  const int locMin = localTm.tm_hour * 60 + localTm.tm_min;
  const int utcMin = utcTm.tm_hour * 60 + utcTm.tm_min;
  int diff = locMin - utcMin;
  // Detect day wrap cleanly using tm_yday / tm_year
  int dayDelta = 0;
  if (localTm.tm_year != utcTm.tm_year) {
    dayDelta = (localTm.tm_year > utcTm.tm_year) ? 1 : -1;
  } else if (localTm.tm_yday != utcTm.tm_yday) {
    dayDelta = (localTm.tm_yday > utcTm.tm_yday) ? 1 : -1;
  }
  diff += dayDelta * 1440;
  if (diff < -720) diff += 1440;
  if (diff > 840) diff -= 1440;
  return diff;
}

}  // namespace detail

inline AstroSnapshot computeAstro(time_t utcEpoch, const struct tm& localTm,
                                  float latDeg = 25.0330f, float lonDeg = 121.5654f) {
  AstroSnapshot out{};
  if (utcEpoch < 1704067200) return out;  // Before 2024-01-01 -> invalid clock

  // 1. Synodic Lunar Phase
  double phase = std::fmod((static_cast<double>(utcEpoch) - detail::kRefNewMoonEpoch) / detail::kSynodicMonthSec, 1.0);
  if (phase < 0.0) phase += 1.0;
  out.moonPhase = static_cast<float>(phase);
  out.moonIllumPct = static_cast<int>(std::lround((1.0 - std::cos(2.0 * detail::kPi * phase)) * 50.0));
  out.moonPhaseIdx = static_cast<uint8_t>(static_cast<int>(std::floor(phase * 8.0 + 0.5)) & 7);

  // 2. NOAA Solar Sunrise / Sunset (zenith = 90.833 deg)
  const int tzOffsetMin = detail::computeLocalUtcOffsetMin(utcEpoch, localTm);
  const int doy = std::max(1, std::min(366, localTm.tm_yday + 1));
  const double gamma = (2.0 * detail::kPi / 365.0) * (static_cast<double>(doy - 1));
  const double eqTime = 229.18 * (0.000075 + 0.001868 * std::cos(gamma) - 0.032077 * std::sin(gamma) -
                                  0.014615 * std::cos(2.0 * gamma) - 0.040849 * std::sin(2.0 * gamma));
  const double decl = 0.006918 - 0.399912 * std::cos(gamma) + 0.070257 * std::sin(gamma) -
                      0.006758 * std::cos(2.0 * gamma) + 0.000907 * std::sin(2.0 * gamma) -
                      0.002697 * std::cos(3.0 * gamma) + 0.00148 * std::sin(3.0 * gamma);

  const double latRad = std::max(-66.0, std::min(66.0, static_cast<double>(latDeg))) * detail::kDegToRad;
  const double cosHa =
      (std::cos(90.833 * detail::kDegToRad) / (std::cos(latRad) * std::cos(decl))) -
      std::tan(latRad) * std::tan(decl);
  const double clampedCosHa = std::max(-1.0, std::min(1.0, cosHa));
  const double haDeg = std::acos(clampedCosHa) * detail::kRadToDeg;

  const double solarNoonUtcMin = 720.0 - 4.0 * static_cast<double>(lonDeg) - eqTime;
  const double sunriseLoc = solarNoonUtcMin - 4.0 * haDeg + static_cast<double>(tzOffsetMin);
  const double sunsetLoc = solarNoonUtcMin + 4.0 * haDeg + static_cast<double>(tzOffsetMin);

  out.sunriseMin = std::max(0, std::min(1439, static_cast<int>(std::lround(sunriseLoc))));
  out.sunsetMin = std::max(out.sunriseMin + 60, std::min(1439, static_cast<int>(std::lround(sunsetLoc))));
  out.nowMin = localTm.tm_hour * 60 + localTm.tm_min;
  out.isDay = (out.nowMin >= out.sunriseMin && out.nowMin < out.sunsetMin);

  if (out.isDay) {
    const float span = static_cast<float>(std::max(1, out.sunsetMin - out.sunriseMin));
    out.arcPos = std::max(0.0f, std::min(1.0f, static_cast<float>(out.nowMin - out.sunriseMin) / span));
  } else {
    const int nightSpan = std::max(1, 1440 - (out.sunsetMin - out.sunriseMin));
    const int elapsed = (out.nowMin >= out.sunsetMin) ? (out.nowMin - out.sunsetMin)
                                                      : (1440 - out.sunsetMin + out.nowMin);
    out.arcPos = std::max(0.0f, std::min(1.0f, static_cast<float>(elapsed) / static_cast<float>(nightSpan)));
  }

  out.valid = true;
  return out;
}

inline const char* moonPhaseLabel(uint8_t idx, bool en) {
  static constexpr const char* kZh[8] = {
      "新月", "眉月", "上弦月", "漸盈月", "滿月", "漸虧月", "下弦月", "殘月"};
  static constexpr const char* kEn[8] = {
      "New Moon", "Waxing", "First Qtr", "Gibbous", "Full Moon", "Waning", "Last Qtr", "Crescent"};
  return en ? kEn[idx & 7] : kZh[idx & 7];
}

}  // namespace sticky_astro
