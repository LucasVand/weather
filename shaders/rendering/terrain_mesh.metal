// One thread per exposed face, even when several faces share a rectangle.
kernel void lightFaces(device const uint2* faces [[buffer(0)]],
                       device const uchar* ground [[buffer(1)]], device half4* colors [[buffer(2)]],
                       constant float& hour [[buffer(3)]],
                       texture3d<float, access::read> volume [[texture(0)]],
                       uint id [[thread_position_in_grid]]) {
  uint2 face = faces[id];
  int i = face.x;
  int3 p = int3(i % dims.x, (i / dims.x) % dims.y, i / (dims.x * dims.y));
  int3 n = 0;
  n[face.y / 2] = (face.y & 1) ? 1 : -1;
  int3 receiver = p + n;
  float shadow = 1;
  if (all(receiver >= 0) && all(receiver < dims))
    shadow = volume.read(uint3(receiver)).y;
  float3 sun = sunshine(hour);
  float3 direct = smoothstep(0.0, 0.012, sun.y) * sqrt(solarTransmission(0.6, sun.y));
  float3 illumination =
      ambientSky(sun.y) * (0.76 + 0.24 * n.y) + direct * shadow * saturate(dot(float3(n), sun));
  colors[id] = half4(half3(materials[ground[i]].color * illumination), 1);
}

struct Rectangle {
  uint x, y, z, face, width, height, first;
};
struct TerrainVertex {
  float4 position [[position]];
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
  return {vp * float4(mix(lower, upper, p / float3(dims)), 1), uv,
          uint3(q.width, q.height, q.first)};
}

fragment half4 terrainFragment(TerrainVertex in [[stage_in]],
                               device const half4* colors [[buffer(0)]]) {
  uint2 cell = min(uint2(max(in.uv, 0.0)), in.patchInfo.xy - 1);
  half4 color = colors[in.patchInfo.z + cell.x + cell.y * in.patchInfo.x];
  // Reciprocal fragment W gives linear view depth, zero marks sky.
  color.a = half(1 / in.position.w);
  return color;
}
