kernel void initializeWeather(device Parcel* output [[buffer(BufferOutput)]],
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
  float z = w.flat ? 0 : q.z - 64;
  float2 point = float2(q.x, z + 64);
  int height = surfaceHeight(point);
  int depth = height - p.y;
  ground[i] = terrainMaterial(point, height, depth);
  if (w.fullBasin)
    liquid[i] = depth < 0 && p.y <= lakeLevel ? capacity : 0;
  else
    liquid[i] = depth == -1 && height >= lakeLevel && height < lakeLevel + 4 ? w.initialWater : 0;
  if (liquid[i] >= capacity)
    ground[i] = Water;
  remainder[i] = 0;
  pressure[i] = 0;
  divergence[i] = 0;
  budget[i] = 0;
  float y = q.y * dx;
  float t = ambient(y);
  float vapour = saturation(t, y) * w.humidity;
  float dye = length(float3(q.x - 36, q.y - 10, z)) < 5 ? 1 : 0;
  Parcel parcel = {float4(w.wind, 0, 0, dye), float4(t, vapour, 0, 0)};
  float east = fmod(q.x + 1, float(CellsAcross));
  if (p.y <= surfaceHeight(float2(east, point.y)) || (w.fullBasin && p.y <= lakeLevel))
    parcel.flow.x = 0;
  if (ground[i])
    parcel = Parcel{float4(0), float4(0)};
  output[i] = parcel;
}
