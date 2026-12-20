#pragma once
#include "../shared/atmosphere.h"

float divergenceAt(device const Parcel* field, int3 p) {
  float3 positive = field[at(p)].flow.xyz;
  return 2 * dot(positive - centered(field, p), float3(1)) / dx;
}
inline float pressureError(int3 p, int2 size, device const uchar* walls, device const float* values,
                           float rhs) {
  int i = gridIndex(p, size.x, size.y);
  uchar mask = walls[i];
  if (mask & SolidCell)
    return 0;
  float center = values[i], error = rhs;
  for (int a = 0; a < 3; ++a) {
    int3 d = 0;
    d[a] = 1;
    if (!(mask & (1 << (2 * a))))
      error += center - values[gridIndex(p - d, size.x, size.y)];
    if (!(mask & (2 << (2 * a))))
      error += center - values[gridIndex(p + d, size.x, size.y)];
  }
  return error;
}
