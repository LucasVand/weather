#include "pressure.h"
#include "../shared/materials.h"

// Column integrals at unit Boussinesq reference density. 1 kg/m2 = 1 mm.
kernel void measureWeather(device const Parcel* field [[buffer(BufferInput)]],
                           device const uchar* ground [[buffer(BufferTerrain)]],
                           device const float* pressure [[buffer(BufferPressure)]],
                           device const uchar* walls [[buffer(BufferWalls)]],
                           device const float* div [[buffer(BufferDivergence)]],
                           device const float2* budget [[buffer(BufferWaterBudget)]],
                           device const float* liquid [[buffer(BufferLiquid)]],
                           device const float* remainder [[buffer(BufferRemainder)]],
                           device float4* totals [[buffer(BufferColumnTotals)]],
                           uint2 tid [[thread_position_in_grid]]) {
  float4 water = 0, errors = 0;
  float fraction = 0, residualSquared = 0;
  for (int y = 0; y < dims.y; y++) {
    int3 p = int3(tid.x, y, tid.y);
    int i = at(p);
    float whole = floor(liquid[i]);
    fraction += liquid[i] - whole + remainder[i];
    errors.w += whole;
    if (ground[i])
      continue;
    float3 q = field[i].water.yzw;
    water += float4(dx * (q.x + q.y + q.z), budget[i], dx * q.y);
    float r = pressureError(p, dims.xy, walls, pressure, dx * dx / dt * div[i]) * (dt / (dx * dx));
    residualSquared += r * r;
    float after = divergenceAt(field, p);
    errors.xyz += float3(div[i] * div[i], after * after, 1);
  }
  int index = 2 * (tid.x + tid.y * dims.x);
  totals[index] = water;
  totals[index + 1] = errors;
  // Track the deepest portions of both lake beds.
  int floorCell = at(int3(tid.x, 1, tid.y));
  totals[2 * CellsAcross * CellsAcross + index / 2] =
      float4((ground[floorCell] == Air || ground[floorCell] == Water) ? errors.w : 0,
             (ground[floorCell] == Air || ground[floorCell] == Water) ? 1.0 : 0.0, fraction,
             residualSquared);
}
