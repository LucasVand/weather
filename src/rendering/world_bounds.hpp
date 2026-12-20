#pragma once
#include <array>
#include <simd/simd.h>

struct WorldBounds {
  simd_float3 min, max;

  simd_float3 orbitPivot(float heightFraction) const {
    return min + (max - min) * simd_float3{0.5f, heightFraction, 0.5f};
  }
  float radius() const { return simd_length(max - min) * 0.5f; }

  std::array<simd_float3, 8> corners() const {
    std::array<simd_float3, 8> result;
    for (int i = 0; i < 8; ++i)
      result[i] = {i & 1 ? max.x : min.x, i & 2 ? max.y : min.y, i & 4 ? max.z : min.z};
    return result;
  }
};
