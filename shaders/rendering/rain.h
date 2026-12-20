#pragma once
#include "../shared/atmosphere.h"

// Sample staggered curtains in grid space. A four-sample march interval is
// at most three cells long and can cross each family of planes only once.
float rainStreak(bool acrossX, float3 origin, float3 dir, float begin, float end, float eyeDistance,
                 float pixelAngle, constant WeatherParameters& w, device const Parcel* air,
                 texture3d<float> volume) {
  float normal = acrossX ? dir.x : dir.z;
  if (abs(normal) < 0.15 || w.fallSpeed <= 0)
    return 0;
  float base = acrossX ? origin.x : origin.z;
  float first = (base + normal * begin - 1.5) / 3.0;
  float plane = normal > 0 ? ceil(first) : floor(first);
  float t = (plane * 3 + 1.5 - base) / normal;
  if (t < begin || t >= end)
    return 0;

  float3 p = origin + dir * t;
  float x = acrossX ? p.z : p.x;
  float lane = max(0.0, floor(x));
  // Each lane has an independent phase, speed and spacing in simulated time.
  uint seed = uint(lane) * 747796405u + uint(max(plane, 0.0)) * 2891336453u + 17u;
  seed = (seed ^ (seed >> 16)) * 2246822519u;
  float3 random = float3(uint3(seed, seed >> 8, seed >> 16) & 255u) / 255.0;
  float period = 5 + random.z * 5;
  // Slow the visual trail only. Settling and water budgets use the full fall speed.
  float travel = 0.5 * w.time * w.fallSpeed / dx * (0.85 + 0.3 * random.y);
  float dy = (fract((p.y + travel) / period + random.x) - 0.5) * period;
  // Project a world-space streak at this intersection. Limit its size when
  // flying through a shower and fade subpixel details into the rain veil.
  float pixelSize = max(1e-6, pixelAngle * (eyeDistance + t));
  float halfLength = min(0.22 + 0.22 * random.y, 7.0 * pixelSize);
  if (abs(dy) > halfLength)
    return 0;

  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
  float4 wet = volume.sample(linearFilter, p / float3(dims), level(0));
  if (wet.z < 0.002)
    return 0;

  float3 wind = air[at(clamp(int3(p), 0, dims - 1))].flow;
  float drift = acrossX ? wind.z - wind.x * dir.z / normal : wind.x - wind.z * dir.x / normal;
  float slope = clamp(drift / max(1.0, w.fallSpeed), -0.60, 0.60);
  float offset = fract(x) - (0.43 + 0.14 * random.z) + slope * dy;
  float radius = clamp(0.055, 0.8 * pixelSize, 1.05 * pixelSize);
  float coverage = min(1.0, 0.055 / radius) * saturate(halfLength / pixelSize);
  float line = (1 - smoothstep(0.0, radius, abs(offset))) * (1 - abs(dy) / halfLength);
  return coverage * line * smoothstep(0.002, 0.20, wet.z) * (0.55 + 0.45 * wet.y) *
         smoothstep(0.15, 0.55, abs(normal));
}
