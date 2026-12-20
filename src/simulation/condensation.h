#pragma once

#ifndef __METAL_VERSION__
#include <cmath>
#endif

namespace Condensation {
#ifndef __METAL_VERSION__
using std::log;
using std::sqrt;
#endif

// Log of vapour pressure relative to 610.94 Pa, matching saturationAtPressure.
inline float saturationLog(float celsius) {
  return 17.625f * celsius / (243.04f + celsius);
}

inline float dewPoint(float logVapour) {
  return 243.04f * logVapour / (17.625f - logVapour);
}

// Lift a parcel without mixing. At fixed mixing ratio its vapour pressure
// falls with ambient pressure. Solve saturationLog(T - lapse*z) = logVapour - z/H
// for the positive root, in metres above the parcel (not above the ground).
inline float liftMetres(float celsius, float logVapour) {
  constexpr float lapse = 0.0098f;
  constexpr float scaleHeight = 8500.f;
  float c = (saturationLog(celsius) - logVapour) * (243.04f + celsius);
  if (c <= 0) return 0;
  float b = (17.625f - logVapour) * lapse - (243.04f + celsius) / scaleHeight;
  return 2 * c / (b + sqrt(b * b + 4 * lapse / scaleHeight * c));
}
} // namespace Condensation
