#pragma once
#include "../shared/atmosphere.h"

// Periodic thermal patches at several scales (roughly 0.6–2 km). Slow phase
// changes keep heat exchange correlated between steps, including across seams.
float thermalPattern(int3 p, constant WeatherParameters& w) {
  float2 q = (float2(p.xz) + 0.5) * (2 * M_PI_F / 64.0);
  float t = w.time * 0.01;
  return 0.50 * sin(3 * q.x + 2 * q.y + t) + 0.30 * sin(5 * q.x - 6 * q.y - 1.3 * t) +
         0.20 * cos(11 * q.x + 4 * q.y + 0.7 * t);
}

float2 windVector(float speed, float bearing) {
  float angle = bearing * (M_PI_F / 180);
  return -speed * float2(sin(angle), cos(angle));
}

float3 forcedWind(float3 velocity, int3 p, device const float2* field,
                  constant WeatherParameters& w) {
  float2 background = windVector(w.wind, w.windFrom);
  if (w.shearHeight > 0)
    background = mix(background, windVector(w.upperWind, w.upperFrom),
                     saturate((p.y + 0.5) * dx / w.shearHeight));

  float3 result = velocity;
  result.xz = mix(velocity.xz, background, 1 - exp(-dt / 180.0));
  if (w.convergence > 0 && p.y * dx < w.convergenceDepth) {
    bool alongZ = w.convergenceZ != 0;
    int x = alongZ ? p.z : p.x;
    float2 target = w.convergence * field[x + p.y * CellsAcross];
    target.x += alongZ ? background.y : background.x;
    // Replace only the cross-band relaxation. Along-band drift stays independent.
    float2 flow = mix(float2(alongZ ? velocity.z : velocity.x, velocity.y), target,
                      1 - exp(-dt / max(dt, w.circulationSeconds)));
    if (alongZ)
      result.z = flow.x;
    else
      result.x = flow.x;
    result.y = flow.y;
  }
  return result;
}
