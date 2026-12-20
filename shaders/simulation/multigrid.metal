// Each pressure level solves Lp = b with the grid spacing folded into b.
// The fine RHS is divergence * dx²/dt. The pressure correction starts at zero.
inline int3 childOffset(int k) { return int3(k & 1, (k >> 1) & 1, k >> 2); }

kernel void coarsenWalls(device const uchar* fine [[buffer(BufferMG)]],
                         device uchar* coarse [[buffer(BufferMG + 1)]],
                         constant int2& size [[buffer(BufferMG + 2)]],
                         uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  // A shared face is closed only if none of its four subfaces passes air.
  int blocked = 63;
  bool solid = true;
  for (int k = 0; k < 8; ++k) {
    int3 d = childOffset(k);
    uchar mask = fine[gridIndex(2 * p + d, size.x * 2, size.y * 2)];
    if (mask & SolidCell)
      continue;
    solid = false;
    int faces = (1 << d.x) | (4 << d.y) | (16 << d.z);
    blocked &= mask | ~faces;
  }
  // Clamped neighbors already contribute zero flux. Count the floor and lid
  // once in the smoother even if all boundary subfaces contain terrain.
  if (p.y == 0)
    blocked &= ~FloorWall;
  if (p.y == size.y - 1)
    blocked &= ~CeilingWall;
  coarse[gridIndex(p, size.x, size.y)] = solid ? SolidCell : blocked;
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

kernel void smoothPressure(device const uchar* walls [[buffer(BufferMG)]],
                           device const float* values [[buffer(BufferMG + 1)]],
                           device const float* rhs [[buffer(BufferMG + 2)]],
                           device float* next [[buffer(BufferMG + 3)]],
                           constant int2& size [[buffer(BufferMG + 4)]],
                           uint3 tid [[thread_position_in_grid]]) {
  int i = gridIndex(int3(tid), size.x, size.y);
  float b = rhs[i] * (size.x == CellsAcross ? dx * dx / dt : 1.f);
  float r = pressureError(int3(tid), size, walls, values, b);
  int degree = 6 - popcount(uint(walls[i]) & 63u) - int(tid.y == 0 || tid.y + 1 == uint(size.y));
  next[i] = values[i] - 0.8f * r / max(degree, 1);
}

kernel void pressureResidual(device const uchar* walls [[buffer(BufferMG)]],
                             device const float* values [[buffer(BufferMG + 1)]],
                             device const float* rhs [[buffer(BufferMG + 2)]],
                             device float* residual [[buffer(BufferMG + 3)]],
                             constant int2& size [[buffer(BufferMG + 4)]],
                             uint3 tid [[thread_position_in_grid]]) {
  int i = gridIndex(int3(tid), size.x, size.y);
  float b = rhs[i] * (size.x == CellsAcross ? dx * dx / dt : 1.f);
  residual[i] = pressureError(int3(tid), size, walls, values, b);
}

// Cell-centered full weighting is the tensor product of [1,3,3,1]/8.
// Solid cells contribute zero. Apply (2h/h)² for the next level.
kernel void restrictResidual(device const float* residual [[buffer(BufferMG)]],
                             device float* rhs [[buffer(BufferMG + 1)]],
                             device float* correction [[buffer(BufferMG + 2)]],
                             constant int2& size [[buffer(BufferMG + 3)]],
                             uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  float sum = 0;
  constexpr float weight[] = {1, 3, 3, 1};
  for (int z = 0; z < 4; ++z)
    for (int y = 0; y < 4; ++y) {
      float row = 0;
      for (int x = 0; x < 4; ++x)
        row += weight[x] * residual[gridIndex(2 * p + int3(x, y, z) - 1, size.x * 2, size.y * 2)];
      sum += weight[z] * weight[y] * row;
    }
  int i = gridIndex(p, size.x, size.y);
  rhs[i] = sum / 128.f;
  correction[i] = 0;
}

kernel void applyCorrection(device const uchar* walls [[buffer(BufferMG)]],
                            device float* values [[buffer(BufferMG + 1)]],
                            device const uchar* coarseWalls [[buffer(BufferMG + 2)]],
                            device const float* correction [[buffer(BufferMG + 3)]],
                            constant int2& size [[buffer(BufferMG + 4)]],
                            uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = gridIndex(p, size.x, size.y);
  if (walls[i] & SolidCell)
    return;
  int3 parent = p / 2, direction = (p & 1) * 2 - 1;
  float sum = 0, weight = 0;
  for (int k = 0; k < 8; ++k) {
    int3 offset = childOffset(k);
    int j = gridIndex(parent + direction * offset, size.x / 2, size.y / 2);
    if (coarseWalls[j] & SolidCell)
      continue;
    float w = (3 - 2 * offset.x) * (3 - 2 * offset.y) * (3 - 2 * offset.z);
    sum += w * correction[j];
    weight += w;
  }
  values[i] += sum / max(weight, 1.f);
}

// Two reductions keep the convergence decision on the GPU. Both kernels use
// 128 threads per group, independent of the device's SIMD width.
inline float2 sumPressureGroup(float2 value, threadgroup float2* sums, uint lane) {
  sums[lane] = value;
  for (uint stride = 64; stride > 0; stride >>= 1) {
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (lane < stride)
      sums[lane] += sums[lane + stride];
  }
  threadgroup_barrier(mem_flags::mem_threadgroup);
  return sums[0];
}

kernel void pressureNorm(device const uchar* walls [[buffer(BufferMG)]],
                         device const float* values [[buffer(BufferMG + 1)]],
                         device const float* div [[buffer(BufferMG + 2)]],
                         device float2* partial [[buffer(BufferMG + 3)]],
                         uint3 tid [[thread_position_in_grid]],
                         uint3 block [[threadgroup_position_in_grid]],
                         uint lane [[thread_index_in_threadgroup]]) {
  threadgroup float2 sums[128];
  int i = at(int3(tid));
  float r =
      pressureError(int3(tid), dims.xy, walls, values, dx * dx / dt * div[i]) * (dt / (dx * dx));
  float2 total = sumPressureGroup(float2(r * r, (walls[i] & SolidCell) ? 0.f : 1.f), sums, lane);
  if (lane == 0)
    partial[block.x + CellsAcross / 8 * (block.y + CellsHigh / 4 * block.z)] = total;
}

kernel void selectRefinement(device const float2* partial [[buffer(BufferMG)]],
                             device uint4* args [[buffer(BufferMG + 1)]],
                             constant float& tolerance [[buffer(BufferMG + 2)]],
                             constant uint& levels [[buffer(BufferMG + 3)]],
                             uint lane [[thread_index_in_threadgroup]]) {
  threadgroup float2 sums[128];
  float2 subtotal = 0;
  for (uint i = lane; i < uint(CellsAcross * CellsHigh * CellsAcross / 128); i += 128)
    subtotal += partial[i];
  float2 total = sumPressureGroup(subtotal, sums, lane);
  if (lane < levels) {
    uint width = CellsAcross >> lane, height = CellsHigh >> lane;
    bool refine = total.x > tolerance * tolerance * total.y;
    args[lane] = uint4(refine ? width / 8 : 0, height / 4, width / 4, 0);
  }
}
