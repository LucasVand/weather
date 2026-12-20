#pragma once
#include "metal.h"

// Equinox, 45 degrees north. +X east, -Z south. Local solar time.
static inline float3 sunshine(float hour) {
  float angle = (hour - 6) * M_PI_F / 12;
  float elevation = sin(angle) * 0.70710678;
  return float3(cos(angle), elevation, -elevation);
}

// Optical properties per kilometre. Exponential molecular and aerosol layers.
constant float3 molecular = float3(0.0058, 0.0135, 0.0331);
constant float aerosol = 0.005;
constant float planet = 6371.0;

static inline float3 extinctionAt(float2 column) {
  return molecular * column.x + aerosol * column.y;
}

// Approximate slant column through a spherical exponential atmosphere.
// At grazing incidence curvature limits the path through each layer.
static inline float3 solarTransmission(float height, float cosine) {
  float2 scale = float2(8, 1.2);
  float2 curvature = 2 * scale / (M_PI_F * planet);
  float2 path = scale * exp(-height / scale) * rsqrt(cosine * cosine + curvature);
  if (cosine < 0) {
    float tangent = height - 0.5 * planet * cosine * cosine;
    if (tangent < 0)
      return 0;
    path = 2 * scale * exp(-tangent / scale) * rsqrt(curvature) - path;
  }
  return exp(-extinctionAt(path));
}

static inline float miePhase(float mu) {
  constexpr float g = 0.78;
  float d = max(0.01, 1 + g * g - 2 * g * mu);
  return (1 - g * g) / (4 * M_PI_F * d * sqrt(d));
}

static inline float3 ambientSky(float y) {
  float twilight = smoothstep(-0.18, 0.08, y);
  return mix(float3(0.10, 0.15, 0.25), float3(0.25, 0.32, 0.45), twilight) +
         float3(0.16, 0.10, 0.04) * smoothstep(0.0, 0.48, y);
}

static inline float daylightFactor(float sunY) { return smoothstep(0.0, 0.012, sunY); }

static inline float3 directSunlight(float sunY) {
  return daylightFactor(sunY) * sqrt(solarTransmission(0.6, sunY));
}

inline float3 sampleSky(texture2d<half> lut, float3 ray, float3 sun) {
  float2 uv = sqrt(saturate(float2(0.5 - 0.5 * dot(ray, sun), ray.y)));
  float2 size = float2(lut.get_width(), lut.get_height());
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
  return float3(lut.sample(linearFilter, (uv * (size - 1) + 0.5) / size).rgb);
}
