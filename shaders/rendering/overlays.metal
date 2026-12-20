#include "interfaces.h"
#include "../shared/atmosphere.h"

vertex WindVertex windArrow(uint id [[vertex_id]], constant float3* corners [[buffer(0)]],
                            constant float4x4& vp [[buffer(1)]],
                            device const Parcel* field [[buffer(2)]],
                            device const uchar* terrain [[buffer(3)]],
                            constant WindArrowOptions& options [[buffer(4)]]) {
  int index = int(id / 6), n = options.samples;
  int3 sampleIndex(index % n, (index / n) % options.layers, index / (n * options.layers));
  int3 p = (2 * sampleIndex + 1) * dims / (2 * int3(n, options.layers, n));
  if (options.layers == 1)
    p.y = options.layer;
  float3 wind = centered(field, p);
  if (terrain[at(p)] || length(wind) < 0.05)
    return WindVertex{float4(2, 2, 2, 1), float3(0)};
  float3 color(0.06, 0.13, 0.19);
  if (options.colorAxis >= 0) {
    float component = wind[options.colorAxis];
    float3 tint = component > 0 ? float3(0.2, 0.9, 1) : float3(1, 0.55, 0.15);
    color = mix(float3(1), tint, saturate(abs(component) / 0.5));
  }
  float3 forward = normalize(wind);
  float3 side = normalize(cross(forward, abs(forward.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
  constexpr float2 points[] = {{-4, 0}, {4, 0}, {4, 0}, {1.5, 1.4}, {4, 0}, {1.5, -1.4}};
  float2 offset = points[id % 6] * min(1.5, float(CellsAcross) / (12 * n));
  float3 pos = float3(p) + 0.5 + forward * offset.x + side * offset.y;
  return WindVertex{vp * float4(mix(corners[0], corners[7], pos / float3(dims)), 1), color};
}
