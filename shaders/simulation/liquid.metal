// Liquid is measured in mm over a voxel footprint. A full 100 m voxel holds
// 100,000 mm. Signed face transfers are mm per step, positive toward +x,+y,+z.
constant float capacity = dx * 1000.0;

float faceTransfer(float left, float right, bool vertical) {
  // Gravity fills the lower cell first. Water above capacity produces
  // pressure that drives flow back up a connected stack of full cells.
  float head = left - right;
  if (vertical) {
    float space = capacity - left;
    head = space > 0 ? -min(space, right) : max(-space - right, 0.0);
  }
  float donor = head > 0 ? left : right;
  float rate = vertical ? 0.45 : 0.10;
  float amount = min(rate * abs(head), donor * (vertical ? (head > 0 ? 0.10 : 0.45) : 0.10));
  return copysign(amount, head);
}

constant int3 liquidTile = int3(8, 4, 4);

int liquidTileIndex(int3 p) {
  int3 size = dims / liquidTile;
  return (p.x & (size.x - 1)) + size.x * (clamp(p.y, 0, size.y - 1) +
                                          size.y * (p.z & (size.z - 1)));
}

inline void resetLiquidDispatch(device uint* args) {
  args[0] = 0;
  args[1] = args[2] = 1;
}

// Seed once after reset. The first projection has also initialized deposits.
kernel void seedLiquid(device const float* liquid [[buffer(BufferLiquid)]],
                       device const float* remainder [[buffer(BufferRemainder)]],
                       device const float* deposits [[buffer(BufferDeposits)]],
                       device atomic_uint* wet [[buffer(BufferWet)]],
                       device uint* args [[buffer(BufferDispatch)]],
                       uint3 group [[threadgroup_position_in_grid]],
                       uint3 pos [[thread_position_in_threadgroup]],
                       uint lane [[thread_index_in_threadgroup]]) {
  threadgroup atomic_uint occupied;
  if (!lane)
    atomic_store_explicit(&occupied, 0u, memory_order_relaxed);
  threadgroup_barrier(mem_flags::mem_threadgroup);
  int3 p = int3(group) * liquidTile + int3(pos);
  bool found = false;
  for (int z = 0; z < liquidTile.z; ++z, ++p.z) {
    int i = at(p);
    found |= liquid[i] != 0 || remainder[i] != 0 || deposits[i] != 0;
  }
  if (found)
    atomic_store_explicit(&occupied, 1u, memory_order_relaxed);
  threadgroup_barrier(mem_flags::mem_threadgroup);
  if (!lane) {
    int index = liquidTileIndex(int3(group));
    if (!index)
      resetLiquidDispatch(args);
    atomic_store_explicit(wet + index, atomic_load_explicit(&occupied, memory_order_relaxed),
                          memory_order_relaxed);
  }
}

// A transfer crosses at most one face per step. Include dry receiving tiles.
// Track negative faces so we never read stale flux from an unqueued tile.
kernel void compactLiquid(device const uint* wet [[buffer(BufferWet)]],
                          device uint4* tiles [[buffer(BufferTiles)]],
                          device atomic_uint* count [[buffer(BufferDispatch)]],
                          uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  uint incoming = wet[liquidTileIndex(p)] ? 7 : 0;
  bool positive = false;
  for (int axis = 0; axis < 3; ++axis) {
    int3 d = 0;
    d[axis] = 1;
    incoming |= uint(wet[liquidTileIndex(p - d)]) << axis;
    positive |= wet[liquidTileIndex(p + d)] != 0;
  }
  if (incoming || positive) {
    uint slot = atomic_fetch_add_explicit(count, 1u, memory_order_relaxed);
    tiles[slot] = uint4(uint3(p * liquidTile), incoming);
  }
}

kernel void liquidFaces(device const uchar* ground [[buffer(BufferTerrain)]],
                        device const float* liquid [[buffer(BufferLiquid)]],
                        device const float* remainder [[buffer(BufferRemainder)]],
                        device float3* flux [[buffer(BufferFlux)]],
                        device atomic_uint* wet [[buffer(BufferWet)]],
                        device const uint4* tiles [[buffer(BufferTiles)]],
                        uint3 group [[threadgroup_position_in_grid]],
                        uint3 pos [[thread_position_in_threadgroup]]) {
  uint4 tile = tiles[group.x];
  int3 p = int3(tile.xyz + pos);
  int i = at(p);
  // Compaction has finished reading the previous flags. Every wet tile was
  // queued, so clearing just these entries leaves a clean map for moveLiquid.
  if (all(pos == 0))
    atomic_store_explicit(wet + liquidTileIndex(p / liquidTile), 0u, memory_order_relaxed);
  float3 transfer = 0;
  if (!ground[i] || ground[i] == Water) {
    for (int axis = 0; axis < 3; ++axis) {
      int3 d = 0;
      d[axis] = 1;
      int j = at(p + d);
      if (i == j || (ground[j] && ground[j] != Water))
        continue;
      float left = max(0.0, liquid[i] + remainder[i]);
      float right = max(0.0, liquid[j] + remainder[j]);
      float flow = faceTransfer(left, right, axis == 1);
      if (axis != 1 && p.y > 0 && max(liquid[i], liquid[j]) < capacity * 0.5) {
        // Drain a supported cell over a ledge even if the falling water
        // next to it has the same depth. Keep the 10% horizontal donor cap.
        bool supported = ground[at(p - int3(0, 1, 0))] != 0;
        bool adjacent = ground[at(p + d - int3(0, 1, 0))] != 0;
        if (supported && !adjacent && liquid[j] < capacity)
          flow = 0.1 * left;
        if (adjacent && !supported && liquid[i] < capacity)
          flow = -0.1 * right;
      }
      transfer[axis] = flow;
    }
  }
  flux[i] = transfer;
}

kernel void moveLiquid(device const uchar* ground [[buffer(BufferTerrain)]],
                       device float* liquid [[buffer(BufferLiquid)]],
                       device const float3* flux [[buffer(BufferFlux)]],
                       device const float* deposits [[buffer(BufferDeposits)]],
                       device float* remainder [[buffer(BufferRemainder)]],
                       device atomic_uint* wet [[buffer(BufferWet)]],
                       device const uint4* tiles [[buffer(BufferTiles)]],
                       uint3 group [[threadgroup_position_in_grid]],
                       uint3 pos [[thread_position_in_threadgroup]]) {
  uint4 tile = tiles[group.x];
  int3 p = int3(tile.xyz + pos);
  int i = at(p);
  if (ground[i] && ground[i] != Water)
    return;
  float3 incoming = 0;
  for (int axis = 0; axis < 3; ++axis) {
    if (pos[axis] || (tile.w & (1u << axis))) {
      int3 d = 0;
      d[axis] = 1;
      incoming[axis] = flux[at(p - d)][axis];
    }
  }
  // Carry sub-ULP rainfall and evaporation across steps in deep water.
  float change = remainder[i] + deposits[i] + dot(incoming - flux[i], float3(1));
  float applied = liquid[i] > 16384 ? round(change * 128) / 128 : change;
  remainder[i] = change - applied;
  liquid[i] += applied;
  // Keep sub-ULP residuals alive, even if the visible depth reached zero.
  if (simd_any(liquid[i] != 0 || remainder[i] != 0) && simd_is_first())
    atomic_store_explicit(wet + liquidTileIndex(p / liquidTile), 1u, memory_order_relaxed);
}
