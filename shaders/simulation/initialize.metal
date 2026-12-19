kernel void buildLayers(constant WeatherParameters& w [[buffer(BufferParameters)]],
                        device AirLayer* layers [[buffer(BufferLayers)]],
                        uint index [[thread_position_in_grid]]) {
  float y = (index + 0.5) * dx;
  float t = ambient(y, w), pressure = airPressure(y);
  float km = y * 0.001;
  int k = min(int(km), ProfileLevels - 2);
  float rh = mix(w.humidity[k], w.humidity[k + 1], km - k) * 0.01;
  layers[index] = AirLayer{t, pressure, rh * saturationAtPressure(t, pressure)};
}

kernel void initializeWeather(device const AirLayer* layers [[buffer(BufferLayers)]],
                              device float* surface [[buffer(BufferSurfaceTemperature)]],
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
  if (w.loadedTerrain) {
    // The imported grid is immutable, so adjacent cells are safe to read here.
    liquid[i] = ground[i] == Water ? capacity : 0;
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
  }
  remainder[i] = 0;
  pressure[i] = 0;
  divergence[i] = 0;
  budget[i] = 0;
  AirLayer layer = layers[p.y];
  surface[i] = layer.temperature;
  // Spin up through the pressure solver instead of launching a uniform flow into cliffs.
  Parcel parcel = {packed_float3(0), dt / dx, float4(layer.temperature, layer.referenceVapour, 0, 0)};
  // Perturb temperature only. Buoyancy generates motion without adding water.
  if (w.turbulence > 0 && q.y * dx < 1500)
    parcel.water.x += w.turbulence * thermalPattern(p, w) * (1 - smoothstep(300.0, 1500.0, q.y * dx));
  if (ground[i])
    parcel = Parcel{};
  output[i] = parcel;
}
