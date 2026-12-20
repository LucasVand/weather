#pragma once
#include "metal.h"

constant int3 dims = int3(CellsAcross, CellsHigh, CellsAcross);
constant float dt = StepSeconds;
constant float dx = CellMetres;
constant float latent = 2.5e6 / 1004.0;

// Positive-face velocities (m/s), then K and kg/kg of vapour, liquid and rain.
struct Parcel {
  packed_float3 flow;
  float outflow; // Next step's donor scale occupies the old float3 padding.
  float4 water;
};
static_assert(sizeof(Parcel) == 32, "Host and shader parcel strides must match");

// Fine and coarse grids wrap horizontally and clamp at the floor and lid.
int gridIndex(int3 p, int width, int height) {
  int mask = width - 1;
  return (p.x & mask) + width * (clamp(p.y, 0, height - 1) + height * (p.z & mask));
}
int at(int3 p) { return gridIndex(p, CellsAcross, CellsHigh); }

float ambient(float y, constant WeatherParameters& w) {
  float km = y * 0.001;
  int k = min(int(km), ProfileLevels - 2);
  return 273.15 + mix(w.temperature[k], w.temperature[k + 1], km - k);
}
// Two bits per axis, negative face first. The seventh bit marks a solid cell.
enum WallMask {
  EastWall = 1 << 1,
  FloorWall = 1 << 2,
  CeilingWall = 1 << 3,
  PositiveZWall = 1 << 5,
  SolidCell = 1 << 6,
  OpenAir = 1 << 7
};

struct AirLayer {
  float temperature, pressure, referenceVapour;
};
float airPressure(float y) { return 101325 * exp(-y / 8500); }
float saturationAtPressure(float t, float pressure) {
  float c = clamp(t - 273.15, -80.0, 45.0);
  float es = 610.94 * exp(17.625 * c / (c + 243.04));
  return 0.622 * es / (pressure - es);
}
float saturation(float t, float y) { return saturationAtPressure(t, airPressure(y)); }
float3 centered(device const Parcel* field, int3 p) {
  return 0.5 * (field[at(p)].flow.xyz + float3(field[at(p - int3(1, 0, 0))].flow.x,
                                               field[at(p - int3(0, 1, 0))].flow.y,
                                               field[at(p - int3(0, 0, 1))].flow.z));
}
