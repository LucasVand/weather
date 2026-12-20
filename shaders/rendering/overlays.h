#pragma once
#include "../shared/atmosphere.h"

#include "../../src/ui/overlay_palette.h"
#include "../../src/simulation/condensation.h"

float3 overlayColor(float t) {
  OverlayColor mid = overlayStop(1);
  OverlayColor end = overlayStop(t < 0.5 ? 0 : 2);
  return mix(float3(mid.r, mid.g, mid.b), float3(end.r, end.g, end.b), abs(2 * t - 1));
}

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
