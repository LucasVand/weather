#include "occupancy.h"
#include "terrain_bounce.h"
#include "../shared/sun.h"

// One thread per exposed face, even when several faces share a rectangle.
kernel void lightFaces(device const uint2* faces [[buffer(0)]],
                       device const uchar* ground [[buffer(1)]], device half4* colors [[buffer(2)]],
                       device const float* liquid [[buffer(4)]], constant float& hour [[buffer(3)]],
                       device const ushort* links [[buffer(5)]],
                       texture3d<float, access::read> volume [[texture(0)]],
                       uint id [[thread_position_in_grid]]) {
  uint2 face = faces[id];
  int i = face.x;
  int3 p = faceCell(i);
  int3 n = faceNormal(face.y);
  int3 receiver = p + n;
  float shadow = 1;
  if (all(receiver >= 0) && all(receiver < dims))
    shadow = volume.read(uint3(receiver)).y;
  float3 sun = sunshine(hour);
  float3 direct = directSunlight(sun.y);
  float3 illumination = diffuseTerrainLight(receiver, n, ambientSky(sun.y), sun, direct,
                                            links + id * TerrainBounceRays, ground, volume) +
                        direct * shadow * saturate(dot(float3(n), sun));
  float wet = 0;
  if (n.y == 1 && receiver.y < dims.y) {
    float mm = liquid[at(receiver)];
    wet = saturate(sqrt(mm / 2.0)) * (1 - smoothstep(filmDepthMm, 3 * filmDepthMm, mm));
  }
  // Half floats represent integers through 2048 exactly. Reuse the spare
  // channel for six bits of wetness and five of direct sun visibility.
  uint finish = wet > 0 ? (uint(round(wet * 63)) << 5) | uint(round(shadow * 31)) : 0;
  colors[id] = half4(half3(materials[ground[i]].color * illumination), half(finish));
}

struct Rectangle {
  uint x, y, z, face, width, height, first;
};
struct TerrainVertex {
  float4 position [[position]];
  float3 world;
  float2 uv;
  uint3 patchInfo [[flat]];
};

vertex TerrainVertex terrainVertex(uint id [[vertex_id]], uint instance [[instance_id]],
                                   device const Rectangle* rectangles [[buffer(0)]],
                                   constant float4x4& vp [[buffer(1)]],
                                   constant float3& lower [[buffer(2)]],
                                   constant float3& upper [[buffer(3)]]) {
  constexpr float2 corners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
  Rectangle q = rectangles[instance];
  uint axis = q.face / 2;
  float2 uv = corners[(q.face & 1) ? id : 5 - id] * float2(q.width, q.height);
  float3 p = float3(q.x, q.y, q.z);
  p[(axis + 1) % 3] += uv.x;
  p[(axis + 2) % 3] += uv.y;
  float3 world = mix(lower, upper, p / float3(dims));
  return {vp * float4(world, 1), world, uv, uint3(q.width, q.height, q.first)};
}

fragment half4 terrainFragment(TerrainVertex in [[stage_in]],
                               device const half4* colors [[buffer(0)]],
                               constant float3& eye [[buffer(1)]],
                               constant float& hour [[buffer(2)]],
                               texture2d<half> sky [[texture(0)]]) {
  uint2 cell = min(uint2(max(in.uv, 0.0)), in.patchInfo.xy - 1);
  half4 color = colors[in.patchInfo.z + cell.x + cell.y * in.patchInfo.x];
  uint finish = uint(color.a);
  if (finish >= 32) {
    float wet = float(finish >> 5) / 63;
    float shadow = float(finish & 31) / 31;
    float3 reflected = reflect(normalize(in.world - eye), float3(0, 1, 0));
    float3 sun = sunshine(hour);
    float alignment = saturate(dot(reflected, sun));
    float fresnel = 0.045 + 0.40 * pow(1 - saturate(reflected.y), 5.0);
    float3 skyLight = sampleSky(sky, reflected, sun);
    float glint = 0.65 * shadow * pow(alignment, 120.0);
    float3 damp = mix(float3(color.rgb) * 0.82, skyLight, fresnel) + glint * directSunlight(sun.y);
    color.rgb = half3(mix(float3(color.rgb), damp, wet));
  }
  // Reciprocal fragment W gives linear view depth, zero marks sky.
  color.a = half(1 / in.position.w);
  return color;
}
