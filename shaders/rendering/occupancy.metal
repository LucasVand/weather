#pragma once
// Packed, finest first. Level 1 covers 2^3 cells. Each next level halves
// all three dimensions. The original simulation buffers are level zero.
inline int nodeIndex(int3 block, int level) {
  int width = CellsAcross >> level;
  int height = CellsHigh >> level;
  return levelOffset(level, CellsAcross, CellsHigh) + block.x + width * (block.y + height * block.z);
}

inline uchar blockFlags(device const uchar* nodes, int3 cell, int level) {
  return nodes[nodeIndex(cell >> level, level)];
}

// Millimetres after visual scaling. Preserve exact liquid for diagnostics.
// Only supported water uses height exaggeration, including in paused views.
constant float visibleDepthMm = 0.01f;
// A film on land changes the terrain finish before any visual height scaling.
constant float filmDepthMm = 10.0f;
constant float fullLevel = 0.9999f;

inline float displayDepth(int i, int below, float scale, device const float* liquid,
                          device const uchar* ground) {
  float depth = liquid[i];
  if (depth * scale <= visibleDepthMm)
    return 0;
  if (ground[below] && ground[below] != Water && depth <= filmDepthMm)
    return 0;
  bool lakeBelow = liquid[below] >= capacity * fullLevel;
  if (lakeBelow && depth < capacity * 0.0001f)
    return 0;
  float mm = depth * ((ground[below] || lakeBelow) ? scale : 1.0f);
  return mm > visibleDepthMm ? mm : 0;
}

kernel void markVolume(device const Parcel* field [[buffer(BufferInput)]],
                       device const uchar* ground [[buffer(BufferTerrain)]],
                       device const float* liquid [[buffer(BufferLiquid)]],
                       constant float& scale [[buffer(BufferWaterScale)]],
                       device uchar* nodes [[buffer(BufferOccupancy)]],
                       uint3 tid [[thread_position_in_grid]]) {
  int flags = 0;
  for (int j = 0; j < 8; ++j) {
    int3 p = 2 * int3(tid) + int3(j & 1, (j >> 1) & 1, j >> 2);
    int i = at(p);
    uchar m = ground[i];
    if (m)
      flags |= m == Water ? WaterMaterialBlock : SolidBlock;
    if (liquid[i] > 0)
      flags |= LiquidBlock;
    if (displayDepth(i, at(p - int3(0, 1, 0)), scale, liquid, ground) > 0)
      flags |= VisibleLiquidBlock;
    if (!m) {
      float2 wet = field[i].water.zw;
      if (wet.x > 0)
        flags |= CloudBlock;
      if (wet.y > 0)
        flags |= RainBlock;
    }
  }
  nodes[nodeIndex(int3(tid), 1)] = uchar(flags);
}

kernel void reduceVolume(device uchar* nodes [[buffer(BufferOccupancy)]],
                         constant int& level [[buffer(BufferLevel)]],
                         uint3 tid [[thread_position_in_grid]]) {
  int3 first = 2 * int3(tid);
  int flags = 0;
  for (int j = 0; j < 8; ++j) {
    int3 child = first + int3(j & 1, (j >> 1) & 1, j >> 2);
    flags |= nodes[nodeIndex(child, level - 1)];
  }
  // Trilinear filtering can reach across a face, edge or corner. Include
  // adjacent leaf blocks once at level 2, then propagate this bit upward.
  if (level == 2) {
    int nearby = 0;
    for (int j = 0; j < 64; ++j) {
      int3 q = first + int3(j & 3, (j >> 2) & 3, j >> 4) - 1;
      nearby |= nodes[nodeIndex(clamp(q, 0, (dims >> 1) - 1), 1)];
    }
    if (nearby & (CloudBlock | RainBlock))
      flags |= FilteredAir;
  }
  nodes[nodeIndex(int3(tid), level)] = uchar(flags);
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
