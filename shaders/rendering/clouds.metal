constexpr int rootLevel(int height) {
  return height == 1 ? 0 : 1 + rootLevel(height / 2);
}

// Cull the full-screen triangle on the GPU when the entire atmosphere
// is clear. The hierarchy is already resident, so no CPU readback is needed.
vertex WeatherRay cloudVertex(uint id [[vertex_id]], constant float3x3& basis [[buffer(0)]],
                              device const uchar* nodes [[buffer(BufferOccupancy)]]) {
  constexpr int rootCount = (CellsAcross / CellsHigh) * (CellsAcross / CellsHigh);
  constexpr int roots = levelOffset(rootLevel(CellsHigh));
  int flags = 0;
  for (int i = 0; i < rootCount; ++i)
    flags |= nodes[roots + i];
  constexpr float2 corners[] = {{-1, -1}, {3, -1}, {-1, 3}};
  float2 p = (flags & FilteredAir) ? corners[id] : float2(0);
  return {float4(p, 0, 1), basis * float3(p, 1)};
}

// Fetch the water pass directly from tile memory. Only samples on the
// camera side of an opaque hit contribute to this pixel.
fragment WeatherLayer weatherClouds(WeatherRay in [[stage_in]], WeatherLayer surface,
                                    constant WeatherParameters& w [[buffer(1)]],
                                    constant float3& eye [[buffer(2)]],
                                    constant float3& lower [[buffer(3)]],
                                    constant float3& upper [[buffer(4)]],
                                    device const uchar* nodes [[buffer(BufferOccupancy)]],
                                    texture3d<float> volume [[texture(0)]]) {
  float width = (upper.x - lower.x) / dims.x;
  float extent = float(surface.limits.x) / width;
  if (extent <= 0)
    return surface;
  float3 dir = normalize(in.ray);
  float3 inv = copysign(1 / max(abs(dir), float3(1e-8)), dir);
  float3 nearFace = min((lower - eye) * inv, (upper - eye) * inv);
  float entry = max(0.0f, max(nearFace.x, max(nearFace.y, nearFace.z)));
  float3 start = (eye + dir * entry - lower) / width;
  float3 farCorner = select(float3(0), float3(1), dir >= 0);
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);

  // Use a regular lattice along the ray instead of walking every voxel
  // face. Keep the lattice phase across hierarchy jumps. The last interval
  // ends exactly at the lake, terrain or box exit.
  constexpr float spacing = 0.75f;
  constexpr int blockLevel = CellsHigh >= 8 ? 3 : 2;
  float trans = 1, sunlight = 0, rain = 0;
  float hazeEnd = float(surface.limits.y);
  for (float t = 0; t < extent && trans > 0.01f;) {
    float ds = min(spacing, extent - t);
    float3 pos = start + dir * (t + ds * 0.5f);
    int3 cell = clamp(int3(pos), 0, dims - 1);
    if (!(blockFlags(nodes, cell, blockLevel) & FilteredAir)) {
      float3 boundary = (float3(cell >> blockLevel) + farCorner) * float(1 << blockLevel);
      float3 exit = select((boundary - pos) * inv, float3(INFINITY), dir == 0);
      float skip = min(exit.x, min(exit.y, exit.z));
      t += spacing * max(1.0f, ceil(skip / spacing));
      continue;
    }
    // A group of four samples shares the occupancy and termination checks.
    // Zero-length lanes beyond the surface contribute no optical depth.
#pragma unroll
    for (int j = 0; j < 4; ++j) {
      float length = clamp(extent - t, 0.0f, spacing);
      float3 point = start + dir * (t + length * 0.5f);
      float3 cloud = volume.sample(linearFilter, point / float3(dims), level(0)).xyz;
      float weight = trans * (1 - exp(-cloud.x * length));
      float wet = saturate(cloud.z * 4);
      rain += weight * wet;
      sunlight += weight * (1 - wet) * cloud.y;
      trans -= weight;
      hazeEnd = trans < 0.6f ? min(hazeEnd, (t + length) * width) : hazeEnd;
      t += spacing;
    }
  }

  // Only the scalar weights vary along the ray. Shade the three terms
  // once here instead of mixing RGB colors at every sample.
  float3 sun = sunshine(w.hour);
  float3 diffuse = ambientSky(sun.y);
  float3 direct = smoothstep(0.0, 0.012, sun.y) * sqrt(solarTransmission(0.6, sun.y));
  float phase = 0.64 + 0.52 * pow(saturate(dot(dir, sun)), 6.0);
  float3 color = (1 - trans - rain) * diffuse + sunlight * phase * direct;
  color += rain * float3(0.28, 0.42, 0.57) * (diffuse + 0.65 * direct);
  float4 behind = float4(surface.radiance);
  float4 combined = float4(color, 1 - trans) + trans * behind;
  return {half4(combined), half2(surface.limits.x, half(hazeEnd))};
}
