float divergenceAt(device const Parcel* field, int3 p) {
  float3 positive = field[at(p)].flow.xyz;
  return 2 * dot(positive - centered(field, p), float3(1)) / dx;
}
// Terrain is immutable between resets. Bits 0..5 flag -X,+X,-Y,+Y,-Z,+Z.
kernel void buildWalls(device const uchar* ground [[buffer(BufferTerrain)]],
                       device uchar* walls [[buffer(BufferWalls)]],
                       device uchar* height [[buffer(BufferHeightAboveGround)]],
                       uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  uchar mask = ground[at(p)] ? SolidCell : 0;
  for (int axis = 0; axis < 3; ++axis) {
    int3 d = 0;
    d[axis] = 1;
    if (ground[at(p - d)])
      mask |= 1 << (2 * axis);
    if (ground[at(p + d)])
      mask |= 2 << (2 * axis);
  }
  // Interpolation can also touch the diagonal cells around the destination.
  // Prove that every one-cell backtrace stays above the terrain.
  if (!mask) {
    bool clear = true;
    for (int z = -1; z <= 1; ++z)
      for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
          clear &= ground[at(p + int3(x, y, z))] == 0;
    if (clear)
      mask |= OpenAir;
  }
  walls[at(p)] = mask;
  // Count air cells below the parcel once, stopping above the mixing layer.
  int h = 0;
  while (h < min(p.y, mixingLayers) && !ground[at(p - int3(0, h + 1, 0))])
    ++h;
  height[at(p)] = uchar(h);
}

kernel void divergencePass(device const Parcel* field [[buffer(BufferInput)]],
                           device const uchar* walls [[buffer(BufferWalls)]],
                           device float* div [[buffer(BufferDivergence)]],
                           uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  div[at(p)] = (walls[at(p)] & SolidCell) ? 0 : divergenceAt(field, p);
}

kernel void projectRain(device const Parcel* field [[buffer(BufferInput)]],
                        device Parcel* out [[buffer(BufferOutput)]],
                        device const uchar* walls [[buffer(BufferWalls)]],
                        constant WeatherParameters& w [[buffer(BufferParameters)]],
                        device const float* pressure [[buffer(BufferPressure)]],
                        device float2* budget [[buffer(BufferWaterBudget)]],
                        device const uchar* height [[buffer(BufferHeightAboveGround)]],
                        device float* deposits [[buffer(BufferDeposits)]],
                        device atomic_uint* wet [[buffer(BufferWet)]],
                        device uint* args [[buffer(BufferDispatch)]],
                        uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  // Reset the indirect group count before compaction, even on an all-dry step.
  if (i == 0)
    resetLiquidDispatch(args);
  deposits[i] = 0;
  uchar mask = walls[i];
  if (mask & SolidCell)
    return;
  Parcel a = field[i];
  // Reconstruct both faces from the same immutable inputs. Reading the
  // neighbour's projected output here would race its thread.
  float3 negative;
  for (int axis = 0; axis < 3; axis++) {
    int3 delta = 0;
    delta[axis] = 1;
    int n = at(p + delta);
    int prev = at(p - delta);
    negative[axis] = (mask & (1 << (2 * axis)))
                         ? 0
                         : field[prev].flow[axis] - dt / dx * (pressure[i] - pressure[prev]);
    if ((mask & (2 << (2 * axis))) || n == i)
      a.flow[axis] = 0;
    else
      a.flow[axis] -= dt / dx * (pressure[n] - pressure[i]);
  }
  // The clamped floor samples its own positive Y face.
  if (p.y == 0)
    negative.y = a.flow.y;
  float3 positive = a.flow.xyz;
  // Store one scale per donor so all recipients use the same capped flux.
  // Match the rounding of the original centered velocity reconstruction.
  negative = (positive + negative) - positive;
  float outgoing = dot(max(positive, 0.0) + max(-negative, 0.0), float3(dt / dx));
  a.outflow = (dt / dx) / max(1.0, outgoing);
  a.water.xyz += mixAir(field, walls, height, p, w);
  float settling = saturate(w.fallSpeed * dt / dx);
  float incoming = p.y == CellsHigh - 1 ? 0 : field[at(p + int3(0, 1, 0))].water.w;
  if (mask & FloorWall) {
    float deposited = settling * a.water.w * dx;
    deposits[i] = deposited;
    if (deposited != 0)
      atomic_store_explicit(wet + liquidTileIndex(p / liquidTile), 1u, memory_order_relaxed);
    budget[i].y += deposited;
  }
  a.water.w += settling * (incoming - a.water.w);
  out[i] = a;
}
