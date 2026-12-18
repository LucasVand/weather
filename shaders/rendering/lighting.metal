#include "occupancy.metal"

// Store extinction per cell and sunlight in a filterable volume.
float opticalDepth(float4 water, float height, float coefficient) {
  float density = 101325 * exp(-height / 8500) / (287 * max(water.x, 180.0));
  return coefficient * dx * density * (water.z + 0.025 * water.w);
}
// Trace across the whole domain even at grazing angles.
float visibility(device const Parcel* field, device const uchar* ground, float3 pos, float3 sun,
                 float extinction, device const uchar* nodes) {
  float shadow = 0;
  for (int k = 0; k < 128 && shadow < 6; ++k) {
    pos += sun * 1.5;
    if (any(pos >= float3(dims)) || any(pos < 0))
      break;
    if (!(blockFlags(nodes, int3(pos), 2) & ShadowCasters))
      continue;
    int j = at(int3(pos));
    if (ground[j])
      return 0;
    shadow += 1.5 * opticalDepth(field[j].water, pos.y * dx, extinction);
  }
  return exp(-shadow);
}

kernel void illuminate(device const Parcel* field [[buffer(BufferInput)]],
                       device const uchar* ground [[buffer(BufferTerrain)]],
                       constant WeatherParameters& w [[buffer(BufferParameters)]],
                       device const uchar* nodes [[buffer(BufferOccupancy)]],
                       texture3d<float, access::write> volume [[texture(0)]],
                       uint3 tid [[thread_position_in_grid]]) {
  int i = at(int3(tid));
  float4 air = field[i].water;
  float tau = opticalDepth(air, (tid.y + 0.5) * dx, w.extinction);
  float3 sun = sunshine(w.hour);
  // Pack a quarter-resolution visibility volume into spare alpha texels.
  // This includes clear air without requiring a shadow ray per empty cell.
  float shaft = 0;
  if (sun.y > 0 && all(int3(tid) < dims / 4))
    shaft = visibility(field, ground, (float3(tid) + 0.5) * 4, sun, w.extinction, nodes);
  if (ground[i]) {
    volume.write(float4(0, 0, 0, shaft), tid);
    return;
  }
  float shadow = 1;
  if (sun.y > 0) {
    // Air beside a cliff supplies the light for its vertical faces.
    int3 p = int3(tid);
    if (tau > 0 || ground[at(p - int3(0, 1, 0))] || ground[at(p - int3(1, 0, 0))] ||
        ground[at(p + int3(1, 0, 0))] || ground[at(p - int3(0, 0, 1))] ||
        ground[at(p + int3(0, 0, 1))])
      shadow = visibility(field, ground, float3(tid) + 0.5, sun, w.extinction, nodes);
  }
  volume.write(float4(tau, shadow, air.w * 1000, shaft), tid);
}
