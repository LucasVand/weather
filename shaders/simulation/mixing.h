#pragma once
#include "../shared/atmosphere.h"

constant int mixingLayers = 1200 / CellMetres;

// Evaluate a face from the same immutable parcels on both sides. Equal and
// opposite exchanges conserve vapour and condensate, even across cloud edges.
float3 mixAir(device const Parcel* field, device const uchar* walls, device const uchar* height,
              int3 p, constant WeatherParameters& w) {
  int i = at(p);
  float3 change = 0;
  float3 local = field[i].water.xyz;
  for (int axis = 0; axis < 3; ++axis) {
    bool vertical = axis == 1;
    for (int sign = -1; sign <= 1; sign += 2) {
      if (walls[i] & (1 << (2 * axis + (sign > 0))))
        continue;
      int3 d = 0;
      d[axis] = sign;
      int j = at(p + d);
      if (j == i)
        continue;
      float3 other = field[j].water.xyz;
      float diffusivity = 0;
      if (vertical && height[i] < mixingLayers) {
        // Both cells use the upper parcel's distance from the local surface.
        float h = float(max(height[i], height[j])) / mixingLayers;
        float wind = length(0.5 * (field[i].flow.xz + field[j].flow.xz));
        float unstable = max(0.0, -sign * (other.x - local.x) - 0.0098 * dx);
        diffusivity = w.mixing * (1 - h) * (4 * wind + 60 * unstable);
      }
      // Mix cloudy and clear air more vigorously around rising plumes.
      // The next saturation adjustment evaporates diluted droplets and cools air.
      float edge = saturate(abs(local.z - other.z) * 5000);
      if (edge > 0) {
        float rise = max(0.0, max(field[i].flow.y, field[j].flow.y));
        diffusivity += w.entrainment * edge * (8 + 10 * rise);
      }
      float3 delta = other - local;
      if (vertical)
        delta.x += sign * 0.0098 * dx;
      // At most six open faces. Limit their combined outgoing fraction to 60%.
      change += min(0.1, diffusivity * dt / (dx * dx)) * delta;
    }
  }
  return change;
}
