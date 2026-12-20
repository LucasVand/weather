#include "../../src/ui/overlay_palette.h"
#include "../../src/simulation/condensation.h"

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
  case 10: {
    float vapour = airPressure(height) * air.y / (0.622f + air.y);
    value =
        vapour > 0 ? Condensation::liftMetres(air.x - 273.15f, log(vapour / 610.94f)) : w.maximum;
    break;
  }
  }
  float t = saturate((value - w.minimum) / (w.maximum - w.minimum));
  // Emphasize departures from neutral, so quiet air cannot mask a plume.
  float strength = abs(2 * t - 1);
  if (w.overlay == 5 || w.overlay == 6)
    strength = 8 * t;
  else if (w.overlay == 10)
    strength = 0.15 + (1 - t);
  else if (w.overlay == 4 || w.overlay >= 7)
    strength *= 3;
  else
    strength = 0.35 + strength;
  return float4(overlayColor(t), strength);
}

// Sparse direction glyphs supplement the full-resolution speed field.
struct WindVertex {
  float4 position [[position]];
  float3 color;
};

vertex WindVertex windArrow(uint id [[vertex_id]], constant float3* corners [[buffer(0)]],
                            constant float4x4& vp [[buffer(1)]],
                            device const Parcel* field [[buffer(2)]],
                            device const uchar* terrain [[buffer(3)]],
                            constant WindArrowOptions& options [[buffer(4)]]) {
  int index = int(id / 6), n = options.samples;
  int3 sampleIndex(index % n, (index / n) % options.layers, index / (n * options.layers));
  int3 p = (2 * sampleIndex + 1) * dims / (2 * int3(n, options.layers, n));
  if (options.layers == 1)
    p.y = options.layer;
  float3 wind = centered(field, p);
  if (terrain[at(p)] || length(wind) < 0.05)
    return WindVertex{float4(2, 2, 2, 1), float3(0)};
  float3 color(0.06, 0.13, 0.19);
  if (options.colorAxis >= 0) {
    float component = wind[options.colorAxis];
    float3 tint = component > 0 ? float3(0.2, 0.9, 1) : float3(1, 0.55, 0.15);
    color = mix(float3(1), tint, saturate(abs(component) / 0.5));
  }
  float3 forward = normalize(wind);
  float3 side = normalize(cross(forward, abs(forward.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
  constexpr float2 points[] = {{-4, 0}, {4, 0}, {4, 0}, {1.5, 1.4}, {4, 0}, {1.5, -1.4}};
  float2 offset = points[id % 6] * min(1.5, float(CellsAcross) / (12 * n));
  float3 pos = float3(p) + 0.5 + forward * offset.x + side * offset.y;
  return WindVertex{vp * float4(mix(corners[0], corners[7], pos / float3(dims)), 1), color};
}
