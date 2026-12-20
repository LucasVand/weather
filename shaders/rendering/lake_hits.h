#pragma once
#include "../shared/metal.h"

struct LakeHit {
  packed_float3 point;
  float shadow;
  ushort2 pixel;
};
static_assert(sizeof(LakeHit) == LakeHitBytes, "Lake hit stride mismatch");

inline void appendLakeHit(device LakeHit* hits, device atomic_uint* queue, float4 lakeHit,
                          ushort2 pixel) {
  // One terminal hit at most per pixel. The first entry of each group
  // expands the indirect grid without a CPU readback or setup dispatch.
  uint index = atomic_fetch_add_explicit(queue, 1u, memory_order_relaxed);
  if (index % LakeGroupSize == 0)
    atomic_fetch_add_explicit(queue + 1, 1u, memory_order_relaxed);
  hits[index] = {packed_float3(lakeHit.xyz), lakeHit.w, pixel};
}
