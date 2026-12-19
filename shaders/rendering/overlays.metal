#include "../../src/ui/overlay_palette.h"

float3 overlayColor(float t) {
  OverlayColor mid = overlayStop(1);
  OverlayColor end = overlayStop(t < 0.5 ? 0 : 2);
  return mix(float3(mid.r, mid.g, mid.b), float3(end.r, end.g, end.b), abs(2 * t - 1));
}

struct WeatherRay {
  float4 position [[position]];
  float3 ray;
};

float4 overlaySample(int3 p, constant WeatherParameters& w, device const Parcel* field,
                     device const float* pressure) {
  int i = at(p);
  float4 air = field[i].water;
  float height = (p.y + 0.5) * dx;
  float value = 0;
  switch (w.overlay) {
  case 1:
    value = air.x - 273.15;
    break;
  case 2:
    value = length(centered(field, p));
    break;
  case 3:
    value = 100 * air.y / saturation(air.x, height);
    break;
  case 4:
    value = centered(field, p).y;
    break;
  case 5:
    value = air.z * 1000;
    break;
  case 6:
    value = air.w * 1000;
    break;
  case 7:
    value = air.x - ambient(height, w);
    break;
  case 8:
    value = pressure[i];
    break;
  }
  float t = saturate((value - w.minimum) / (w.maximum - w.minimum));
  // Emphasize departures from neutral, so quiet air cannot mask a plume.
  float strength = abs(2 * t - 1);
  if (w.overlay == 5 || w.overlay == 6)
    strength = 8 * t;
  else if (w.overlay == 4 || w.overlay >= 7)
    strength *= 3;
  else
    strength = 0.35 + strength;
  return float4(overlayColor(t), strength);
}

vertex WeatherRay sliceVertex(uint id [[vertex_id]]) {
  const float2 corners[] = {{-1, -1}, {3, -1}, {-1, 3}};
  float2 p = corners[id];
  return {float4(p, 0, 1), float3(p * 0.5 + 0.5, 0)};
}

// Sparse direction glyphs supplement the full-resolution speed field.
vertex float4 windVector(uint id [[vertex_id]], constant float3* corners [[buffer(0)]],
                         constant float4x4& vp [[buffer(1)]],
                         device const Parcel* field [[buffer(2)]],
                         device const uchar* terrain [[buffer(3)]]) {
  uint index = id / 6;
  int3 stride = dims / int3(8, 4, 8);
  int3 p = int3(index % 8, (index / 8) % 4, index / 32) * stride + stride / 2;
  float3 wind = centered(field, p);
  if (terrain[at(p)] || length(wind) < 0.05)
    return float4(2, 2, 2, 1);
  float3 forward = normalize(wind);
  float3 side = normalize(cross(forward, abs(forward.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
  constexpr float2 points[] = {{-4, 0}, {4, 0}, {4, 0}, {1.5, 1.4}, {4, 0}, {1.5, -1.4}};
  float2 offset = points[id % 6];
  float3 pos = float3(p) + 0.5 + forward * offset.x + side * offset.y;
  return vp * float4(mix(corners[0], corners[7], pos / float3(dims)), 1);
}
