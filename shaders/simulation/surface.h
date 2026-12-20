#pragma once
#include "liquid.h"
#include "../shared/materials.h"
#include "../shared/sun.h"

// Effective near-surface layer, not the heat capacity of an entire terrain voxel.
// Albedo, areal heat capacity (J/m²/K), exchange coefficient and emissivity.
struct ThermalMaterial {
  float albedo, capacity, exchange, emissivity;
};

constant ThermalMaterial thermal[] = {
    {0.07, 4200000, 0.0015, 0.98}, // Exposed liquid in an air cell
    {0.18, 140000, 0.0040, 0.95},  // Soil
    {0.23, 90000, 0.0060, 0.97},   // Grass
    {0.25, 240000, 0.0030, 0.93},  // Rock
    {0.07, 4200000, 0.0015, 0.98}, // Water
    {0.38, 65000, 0.0030, 0.94},   // Sand
    {0.13, 180000, 0.0100, 0.98},  // Forest
    {0.80, 110000, 0.0030, 0.99},  // Snow
};
static_assert(sizeof(thermal) / sizeof(ThermalMaterial) == TerrainMaterialCount,
              "Missing surface properties");

// Return evaporated millimetres. Use the solver's reference density of 1 kg/m³
// so the vapour added to a cell exactly matches the liquid removed.
float surfaceExchange(thread float4& air, thread float& skin, AirLayer layer, uchar below,
                      float depth, bool covered, float wind, float light,
                      constant WeatherParameters& w) {
  if (covered || w.surfaceScale == 0)
    return 0;
  ThermalMaterial mat = thermal[below];
  float wet = saturate(depth / 2.0); // Up to 2 mm of surface wetting.
  float pool = saturate(depth / 100.0);
  float albedo = mix(mat.albedo * (1 - 0.2 * wet), thermal[Water].albedo, pool);
  float capacityJ = mix(mat.capacity, thermal[Water].capacity, pool);
  float transfer = mix(mat.exchange, thermal[Water].exchange, pool) * wind;
  float sun = max(0.0, sunshine(w.hour).y);
  // The previous lighting solve includes terrain shadows and cloud extinction.
  // Diffuse skylight remains in shade. Longwave cooling continues overnight.
  float solar = 1000 * sun * (0.16 + 0.84 * light) * (1 - albedo);
  float sky = layer.temperature - 12;
  float longwave = mat.emissivity * 5.67e-8 * (powr(sky, 4.0) - powr(skin, 4.0));
  float sensible = 1004 * transfer * (skin - air.x);
  float conduction = 6 * (layer.temperature - skin);
  float seconds = dt * w.surfaceScale;
  float deficit = max(0.0, saturationAtPressure(skin, layer.pressure) - air.y);
  float evaporated = min(max(depth, 0.0), seconds * transfer * wet * w.evaporationScale * deficit);
  skin += (seconds * (solar + longwave + conduction - sensible) - 2.5e6 * evaporated) / capacityJ;
  air.x += seconds * sensible / (1004 * dx);
  air.y += evaporated / dx;
  return evaporated;
}
