#include "occupancy.h"
#include "../shared/sun.h"

// The equinox sun has |z| == y during daylight. Sweep through X slices
// near sunrise/sunset and Y slices near noon. One step crosses one slab
// along the dominant axis and at most one cell on either transverse axis.
struct SunSweep {
  bool alongX;
  bool reverse;
  float2 slope;
  float path;
  int2 size;
  int layers;

  float3 displacement(float2 residual) const {
    return alongX ? float3(0, residual) : float3(residual.x, 0, residual.y);
  }

  int3 cell(int2 uv, int layer) const {
    int d = reverse ? layers - 1 - layer : layer;
    return alongX ? int3(d, uv.x, uv.y) : int3(uv.x, d, uv.y);
  }
};

inline SunSweep sunSweep(float3 sun) {
  bool x = abs(sun.x) > sun.y;
  float path = 1.0f / max(abs(sun.x), sun.y);
  return {x,    !x || sun.x > 0,       -(x ? sun.yz : sun.xz) * path,
          path, x ? dims.yz : dims.xz, x ? dims.x : dims.y};
}

inline float2 opticalDepth(float4 water, float pressure, float coefficient) {
  float density = pressure / (287 * max(water.x, 180.0));
  return coefficient * dx * density * float2(water.z, 0.025 * water.w);
}

// Leaf flags cover 2x2x2 cells. Clear blocks transmit all incident light,
// but still receive shadows for terrain, water and haze.
inline bool hasCondensate(device const uchar* nodes, int3 p) {
  return (blockFlags(nodes, p, 1) & (CloudBlock | RainBlock)) != 0;
}

// Precompute transmittance across each slab. Filtering transmittance gives
// partial coverage at hard silhouettes without smearing the accumulated map.
kernel void sunTransmission(device const uchar* nodes [[buffer(BufferOccupancy)]],
                            device const AirLayer* layers [[buffer(BufferLayers)]],
                            device const Parcel* field [[buffer(BufferInput)]],
                            device const uchar* ground [[buffer(BufferTerrain)]],
                            constant WeatherParameters& w [[buffer(BufferParameters)]],
                            texture3d<half, access::write> local [[texture(1)]],
                            uint3 tid [[thread_position_in_grid]]) {
  int i = at(int3(tid));
  float t = ground[i] ? 0 : 1;
  if (t > 0 && hasCondensate(nodes, int3(tid))) {
    float2 tau = opticalDepth(field[i].water, layers[tid.y].pressure, w.extinction);
    t = exp(-(tau.x + tau.y) * sunSweep(sunshine(w.hour)).path);
  }
  local.write(half4(t), tid);
}

// Each thread carries one beam from the sun-facing plane. At each depth
// the integer shear permutes the transverse coordinates, so every voxel
// has exactly one writer. Recycle rays leaving one edge at the opposite
// edge with fresh sunlight. Shadows never wrap around the domain.
kernel void traceSunMap(constant WeatherParameters& w [[buffer(BufferParameters)]],
                        texture3d<half> local [[texture(1)]],
                        texture3d<half, access::write> shadow [[texture(2)]],
                        uint2 tid [[thread_position_in_grid]]) {
  SunSweep sweep = sunSweep(sunshine(w.hour));
  if (any(int2(tid) >= sweep.size))
    return;
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
  int2 mask = sweep.size - 1;
  int2 previousTile = 0;
  float light = 1;
#pragma unroll 4
  for (int k = 0; k < sweep.layers; ++k) {
    float2 offset = float(k) * sweep.slope;
    int2 shift = int2(floor(offset + 0.5f));
    int2 uv = (int2(tid) + shift) & mask;
    float2 residual = offset - float2(shift);
    int2 tile = (int2(tid) + shift) & ~mask;
    if (any(tile != previousTile))
      light = 1;
    previousTile = tile;
    int3 p = sweep.cell(uv, k);
    // Store incoming light before attenuating it for the next receiver.
    shadow.write(half4(light), uint3(p));
    float3 delta = sweep.displacement(residual);
    float3 coord = (float3(p) + 0.5f + delta) / float3(dims);
    light *= float(local.sample(linearFilter, coord, level(0)).x);
  }
}

// Undo the fractional shear once per receiver. Clouds, water, terrain and
// atmospheric scattering share this world-space result for the entire frame.
kernel void illuminate(device const uchar* nodes [[buffer(BufferOccupancy)]],
                       device const AirLayer* layers [[buffer(BufferLayers)]],
                       device const Parcel* field [[buffer(BufferInput)]],
                       device const uchar* ground [[buffer(BufferTerrain)]],
                       constant WeatherParameters& w [[buffer(BufferParameters)]],
                       texture3d<half> local [[texture(1)]], texture3d<half> shadow [[texture(2)]],
                       texture3d<float, access::write> volume [[texture(0)]],
                       uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  if (ground[i]) {
    volume.write(float4(0), tid);
    return;
  }
  float3 sun = sunshine(w.hour);
  float light = 0;
  if (sun.y > 0 && w.hour > 6 && w.hour < 18) {
    SunSweep sweep = sunSweep(sun);
    int d = sweep.alongX ? p.x : p.y;
    float2 offset = float(sweep.reverse ? sweep.layers - 1 - d : d) * sweep.slope;
    float2 residual = offset - floor(offset + 0.5f);
    float3 delta = sweep.displacement(residual);
    constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
    // Wrapped beams enter at different rows as the fractional shear changes.
    // Where the ray exits within two slabs, evaluate those slabs directly.
    // The part of each filter footprint outside the box sees open sky.
    float3 step = sun * sweep.path;
    float3 last = float3(dims - 1);
    float3 farTap = float3(p) + 2 * step;
    float3 beyond = max(-farTap, farTap - last);
    float exitWeight = smoothstep(0.0, 0.5, max(beyond.x, max(beyond.y, beyond.z)));
    if (exitWeight > 0) {
      light = 1;
      for (int k = 1; k <= 2; ++k) {
        float3 tap = float3(p) + k * step;
        float3 inside = saturate(1 - max(-tap, tap - last));
        float transmission = local.sample(linearFilter, (tap + 0.5f) / float3(dims), level(0)).x;
        light *= mix(1.0f, transmission, inside.x * inside.y * inside.z);
      }
    }
    // A grazing ray may still have a long path through the interior.
    if (exitWeight < 1) {
      float3 coord = (float3(p) + 0.5f - delta) / float3(dims);
      light = mix(float(shadow.sample(linearFilter, coord, level(0)).x), light, exitWeight);
    }
  }
  if (!hasCondensate(nodes, p)) {
    volume.write(float4(0, light, 0, 0), tid);
    return;
  }
  float4 air = field[i].water;
  float2 tau = opticalDepth(air, layers[tid.y].pressure, w.extinction);
  // Keep full extinction for sunlight. The camera resolves part of the rain
  // into streaks, leaving a lighter veil in the otherwise unused alpha channel.
  volume.write(float4(tau.x, light, air.w * 1000, 0.16 * tau.y), tid);
}
