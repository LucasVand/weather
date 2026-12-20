#pragma once
#include "../shared/metal.h"

struct WeatherRay {
  float4 position [[position]];
  float3 ray;
};

// Premultiplied radiance and opacity, then upper bounds
// for the air and haze integrals measured from the box entry in world units.
struct WeatherLayer {
  half4 radiance [[color(0)]];
  half2 limits [[color(1)]];
};

// Sparse direction glyphs supplement the full-resolution speed field.
struct WindVertex {
  float4 position [[position]];
  float3 color;
};
