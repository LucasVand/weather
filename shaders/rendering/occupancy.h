#pragma once
#include "../simulation/liquid.h"
#include "../shared/materials.h"

// Packed, finest first. Level 1 covers 2^3 cells. Each next level halves
// all three dimensions. The original simulation buffers are level zero.
inline int nodeIndex(int3 block, int level) {
  int width = CellsAcross >> level;
  int height = CellsHigh >> level;
  return levelOffset(level, CellsAcross, CellsHigh) + block.x +
         width * (block.y + height * block.z);
}

inline uchar blockFlags(device const uchar* nodes, int3 cell, int level) {
  return nodes[nodeIndex(cell >> level, level)];
}

// Visibility thresholds affect rendering only.
constant float visibleDepthMm = 0.01f;
// A film on land changes the terrain finish.
constant float filmDepthMm = 10.0f;
constant float fullLevel = 0.9999f;

inline float displayDepth(int i, int below, device const float* liquid,
                          device const uchar* ground) {
  float depth = liquid[i];
  if (depth <= visibleDepthMm)
    return 0;
  if (ground[below] && ground[below] != Water && depth <= filmDepthMm)
    return 0;
  bool lakeBelow = liquid[below] >= capacity * fullLevel;
  if (lakeBelow && depth < capacity * 0.0001f)
    return 0;
  return depth;
}

// Count crossed voxel faces up to the first block boundary. The exiting
// axis advances exactly to the adjacent block even at grazing angles.
struct BlockExit {
  int3 advance;
  float distance;
  float3 normal;
};

inline BlockExit blockExit(int level, int3 cell, int3 step, float3 next, float3 stride) {
  int mask = (1 << level) - 1;
  int3 local = cell & mask;
  int3 remaining = select(local, mask - local, step > 0);
  float3 boundary = next + float3(remaining) * stride;
  float t = min(boundary.x, min(boundary.y, boundary.z));
  // A parallel axis has an infinite next crossing. Clamp in floating point
  // before conversion and use the actual exit plane for the ray distance.
  float3 crossed = clamp(floor((t - next) / stride) + 1, 0.0, float3(remaining));
  bool3 exits = boundary <= t;
  return {select(int3(crossed), remaining + 1, exits), t, select(float3(0), -float3(step), exits)};
}

// Start at the smallest known empty node. Only climb while the parent
// remains empty. Short lake rays do not need the largest levels.
template <int maxLevel> inline int emptyLevel(device const uchar* nodes, int3 cell, int mask) {
  int level = 2;
#pragma unroll
  for (int n = 3; n <= maxLevel && (CellsHigh >> n) > 0; ++n) {
    if (blockFlags(nodes, cell, n) & mask)
      break;
    level = n;
  }
  return level;
}
