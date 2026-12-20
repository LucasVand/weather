#include "interfaces.h"
#include "../shared/atmosphere.h"
#include "../shared/sun.h"

// Apply aerial perspective once to the composited scene. Sky pixels already
// include atmospheric scattering and retain the sky pass underneath.
fragment float4 weatherHaze(WeatherRay in [[stage_in]], constant WeatherParameters& w [[buffer(1)]],
                            constant float3& eye [[buffer(2)]],
                            constant float3& lower [[buffer(3)]],
                            constant float3& upper [[buffer(4)]],
                            texture3d<float> volume [[texture(0)]],
                            texture2d<half, access::read> scene [[texture(2)]],
                            texture2d<half, access::read> limits [[texture(3)]]) {
  uint2 pixel = uint2(in.position.xy);
  float4 layer = float4(scene.read(pixel));
  float opacity = layer.a;
  if (opacity <= 0)
    return 0;
  float extent = limits.read(pixel).y;
  float3 dir = normalize(in.ray);
  float3 inv = copysign(1 / max(abs(dir), float3(1e-8)), dir);
  float3 nearFace = min((lower - eye) * inv, (upper - eye) * inv);
  float entry = max(0.0f, max(nearFace.x, max(nearFace.y, nearFace.z)));
  float3 start = (eye + dir * entry - lower) / (upper - lower);
  constexpr int steps = 10;
  float3 delta = dir * extent / (upper - lower) / steps;
  float km = extent * dims.x * dx / ((upper.x - lower.x) * 1000);
  float scale = -dims.y * dx / 1800.0f;
  float density = exp((start.y + 0.5f * delta.y) * scale) * (0.045f * km / steps);
  float ratio = exp(delta.y * scale);
  float3 sun = sunshine(w.hour);
  float throughput = 1, lit = 0;
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
#pragma unroll
  for (int i = 0; i < steps; ++i) {
    float weight = throughput * (1 - exp(-density));
    if (sun.y > 0)
      lit += weight * volume.sample(linearFilter, start + (i + 0.5f) * delta, level(0)).y;
    throughput -= weight;
    density *= ratio;
  }
  float3 direct = directSunlight(sun.y);
  float3 scatter = (1 - throughput) * 1.35 * ambientSky(sun.y) +
                   lit * direct * (0.3 + 1.8 * miePhase(dot(dir, sun)));
  return float4(layer.rgb * (throughput / opacity) + scatter, opacity);
}
