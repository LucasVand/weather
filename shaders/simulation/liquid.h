#pragma once
#include "../shared/atmosphere.h"

// Liquid is measured in mm over a voxel footprint. A full 100 m voxel holds
// 100,000 mm. Signed face transfers are mm per step, positive toward +x,+y,+z.
constant float capacity = dx * 1000.0;

constant int3 liquidTile = int3(8, 4, 4);

int liquidTileIndex(int3 p) {
  int3 size = dims / liquidTile;
  return (p.x & (size.x - 1)) +
         size.x * (clamp(p.y, 0, size.y - 1) + size.y * (p.z & (size.z - 1)));
}

inline void resetLiquidDispatch(device uint* args) {
  args[0] = 0;
  args[1] = args[2] = 1;
}
