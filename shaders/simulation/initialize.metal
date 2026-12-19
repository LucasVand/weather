kernel void buildLayers(device AirLayer* layers [[buffer(BufferLayers)]],
                        uint index [[thread_position_in_grid]]) {
  float y = (index + 0.5) * dx;
  float t = ambient(y), pressure = airPressure(y);
  layers[index] = AirLayer{t, pressure, saturationAtPressure(t, pressure)};
}

kernel void initializeWeather(device const AirLayer* layers [[buffer(BufferLayers)]],
                              device Parcel* output [[buffer(BufferOutput)]],
                              device uchar* ground [[buffer(BufferTerrain)]],
                              constant WeatherParameters& w [[buffer(BufferParameters)]],
                              device float* pressure [[buffer(BufferPressure)]],
                              device float2* budget [[buffer(BufferWaterBudget)]],
                              device float* liquid [[buffer(BufferLiquid)]],
                              device float* remainder [[buffer(BufferRemainder)]],
                              device float* divergence [[buffer(BufferDivergence)]],
                              uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  float3 q = float3(p) + 0.5;
  bool blockedEast;
  if (w.loadedTerrain) {
    // The imported grid is immutable, so adjacent cells are safe to read here.
    liquid[i] = ground[i] == Water ? capacity : 0;
    blockedEast = ground[at(p + int3(1, 0, 0))] != Air;
  } else {
    float2 point = float2(q.x, w.flat ? CellsAcross * 0.5 : q.z);
    int height = surfaceHeight(point);
    int depth = height - p.y;
    ground[i] = terrainMaterial(point, height, depth);
    if (w.fullBasin)
      liquid[i] = depth < 0 && p.y <= lakeLevel ? capacity : 0;
    else
      liquid[i] = depth == -1 && height >= lakeLevel && height < lakeLevel + 4 ? w.initialWater : 0;
    if (liquid[i] >= capacity)
      ground[i] = Water;
    float east = fmod(q.x + 1, float(CellsAcross));
    blockedEast = p.y <= surfaceHeight(float2(east, point.y)) || (w.fullBasin && p.y <= lakeLevel);
  }
  remainder[i] = 0;
  pressure[i] = 0;
  divergence[i] = 0;
  budget[i] = 0;
  float t = layers[p.y].temperature;
  float vapour = layers[p.y].saturation * w.humidity;
  // Initial flow is purely zonal, with at most one outgoing face per donor.
  // Even at the wind slider limit (18 m/s) it travels less than one cell.
  Parcel parcel = {packed_float3(w.wind, 0, 0), dt / dx, float4(t, vapour, 0, 0)};
  if (blockedEast)
    parcel.flow.x = 0;
  if (ground[i])
    parcel = Parcel{};
  output[i] = parcel;
}
