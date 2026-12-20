#include "../shared/terrain.h"
#include "forcing.h"
#include "liquid.h"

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
    float2 point = q.xz * (128.0 / CellsAcross);
    float scale = terrainScale();
    float referenceHeight = surfaceHeight(point);
    int lakeLevel = int(round(referenceLakeLevel * scale));
    int height = int(floor(referenceHeight * scale));
    // Preserve shallow shoreline cells and keep the material bands aligned.
    if (referenceHeight < referenceLakeLevel)
      height = min(height, lakeLevel - 1);
    else
      height = max(height, lakeLevel);
    int depth = height - p.y;
    ground[i] = terrainMaterial(point, int(referenceHeight), depth / scale);
    if (w.fullBasin)
      liquid[i] = depth < 0 && p.y <= lakeLevel ? capacity : 0;
    else
      liquid[i] = depth == -1 && referenceHeight >= referenceLakeLevel &&
                          referenceHeight < referenceLakeLevel + 4
                      ? w.initialWater
                      : 0;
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
  Parcel parcel = {packed_float3(0), dt / dx,
                   float4(layer.temperature, layer.referenceVapour, 0, 0)};
  // Perturb temperature only. Buoyancy generates motion without adding water.
  if (w.turbulence > 0 && q.y * dx < 1500)
    parcel.water.x +=
        w.turbulence * thermalPattern(p, w) * (1 - smoothstep(300.0, 1500.0, q.y * dx));
  // Periodic warm and cool air aloft, elongated east-west. Keep the layer's
  // vapour mass unchanged and let the solver handle saturation and lift.
  if (w.upperVariation > 0 && q.y * dx > 1800) {
    float3 phase = q * (2 * M_PI_F / 64.0);
    float2 domain = q.xz * (2 * M_PI_F / CellsAcross);
    phase.z += 0.18 * sin(domain.x + domain.y) + 0.09 * cos(2 * domain.x - domain.y);
    float wave = 0.55 * sin(phase.x + 3 * phase.z + phase.y) +
                 0.30 * cos(2 * phase.x - 5 * phase.z + 2 * phase.y) +
                 0.15 * sin(3 * phase.x + 7 * phase.z);
    parcel.water.x += w.upperVariation * wave * smoothstep(1800.0, 2800.0, q.y * dx);
  }
  if (ground[i])
    parcel = Parcel{};
  output[i] = parcel;
}
