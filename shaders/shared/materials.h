#pragma once
#include "metal.h"

// One byte per voxel, shared across both air state buffers.
enum TerrainID : uchar { Air, Soil, Grass, Rock, Water = WaterMaterial, Sand, Forest, Snow };
static_assert(Snow + 1 == TerrainMaterialCount, "Update terrain file material range");
struct Material {
  bool solid;
  float3 color;
};
constant Material materials[] = {{false, float3(0)},
                                 {true, float3(0.51, 0.35, 0.23)},
                                 {true, float3(0.43, 0.63, 0.30)},
                                 {true, float3(0.48, 0.49, 0.50)},
                                 {true, float3(0.13, 0.48, 0.72)},
                                 {true, float3(0.86, 0.74, 0.49)},
                                 {true, float3(0.12, 0.36, 0.24)},
                                 {true, float3(0.95, 0.98, 1.0)}};
