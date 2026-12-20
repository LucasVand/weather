#pragma once
#include "materials.h"

// Horizontal coordinates are in cells. Keep the borders level where the
// weather grid wraps and both lakes at a common spill elevation.
constant int referenceLakeLevel = 4;

// Scale relief with the footprint. On unusually shallow custom grids, fit
// the whole range beneath the lid instead of clipping the peaks flat.
float terrainScale() { return min(CellsAcross / 128.0, (CellsHigh - 2) / 48.0); }

float terrainHash(uint2 p) {
  uint h = p.x * 1597334677u + p.y * 3812015801u;
  h = (h ^ (h >> 16)) * 2246822519u;
  return float(h ^ (h >> 13)) / 4294967296.0;
}

float relief(float2 p) {
  uint2 q = uint2(floor(p));
  float2 f = smoothstep(0.0, 1.0, fract(p));
  return mix(mix(terrainHash(q), terrainHash(q + uint2(1, 0)), f.x),
             mix(terrainHash(q + uint2(0, 1)), terrainHash(q + 1), f.x), f.y) -
         0.5;
}

float peak(float2 p, float2 center, float2 radii) {
  return max(0.0, 1.0 - length((p - center) / radii));
}

float surfaceHeight(float2 p) {
  float2 edge = min(p, 128.0 - p);
  float fade = smoothstep(1.0, 14.0, min(edge.x, edge.y));
  float detail = relief(p / 7.0) + 0.45 * relief(p / 3.0);
  float2 warped = p + 7 * float2(relief(p / 13), relief(p / 11 + 16)) + detail * 2;
  // A broken alpine spine, a western spur and lower rolling foothills.
  float range = 27 * peak(warped, float2(76, 22), float2(26, 22));
  range = max(range, 22 * peak(warped, float2(55, 15), float2(19, 16)));
  range = max(range, 30 * peak(warped, float2(99, 39), float2(25, 32)));
  range = max(range, 19 * peak(warped, float2(107, 67), float2(20, 22)));
  range = max(range, 16 * peak(warped, float2(19, 81), float2(18, 28)));
  range = max(range, 12 * peak(warped, float2(39, 106), float2(27, 19)));
  float hills = 3 + 5 * relief(p / 19) + 2 * detail;
  float land = referenceLakeLevel + 2 + fade * max(0.0, hills + range * (1 + 0.25 * detail));

  // Negative shore distance marks the lake beds and the connecting channel.
  float upper = (length((warped - float2(30, 38)) / float2(17, 22)) - 1) * 16;
  float lower = (length((warped - float2(75, 93)) / float2(23, 14)) - 1) * 15;
  float t = saturate((p.y - 38) / 55);
  float path = mix(30.0, 75.0, t) + 7 * sin(4 * M_PI_F * t);
  float channel = abs(p.x - path) - 3.2 + detail;
  float shore = min(upper, lower);
  if (p.y > 38 && p.y < 93)
    shore = min(shore, channel);
  float island = length((p - float2(26, 35)) / float2(5, 7));
  shore = max(shore, (1 - island) * 6 + detail);
  float bank = referenceLakeLevel + shore * 0.64;
  float height = mix(bank, land, smoothstep(1.0, 11.0, shore));
  return clamp(height, 0.0, 48.0);
}

uchar terrainMaterial(float2 p, int height, float depth) {
  if (depth < 0)
    return Air;
  if (depth > 0)
    return depth > 3 || height > 15 ? Rock : Soil;
  float variation = relief(p / 5) + 0.35 * relief(p / 2);
  if (height < referenceLakeLevel)
    return Soil;
  if (height <= referenceLakeLevel + 1)
    return Sand;
  if (height + 5 * variation >= 24)
    return Snow;
  if (height + 4 * variation >= 17)
    return Rock;
  if (height >= 8 && variation + relief(p / 14) > -0.12)
    return Forest;
  return Grass;
}
