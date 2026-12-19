struct LakeHit {
  packed_float3 point;
  float shadow;
  ushort2 pixel;
};
static_assert(sizeof(LakeHit) == LakeHitBytes, "Lake hit stride mismatch");

inline void appendLakeHit(device LakeHit* hits, device atomic_uint* queue, float4 lakeHit,
                          ushort2 pixel) {
  // One terminal hit at most per pixel. The first entry of each group
  // expands the indirect grid without a CPU readback or setup dispatch.
  uint index = atomic_fetch_add_explicit(queue, 1u, memory_order_relaxed);
  if (index % LakeGroupSize == 0)
    atomic_fetch_add_explicit(queue + 1, 1u, memory_order_relaxed);
  hits[index] = {packed_float3(lakeHit.xyz), lakeHit.w, pixel};
}

// Water and clouds have already contributed premultiplied color. Every
// entry owns a distinct pixel, so no synchronization is needed for the blend.
kernel void shadeLakeHits(device const LakeHit* hits [[buffer(BufferLakeHits)]],
                          device const uint* queue [[buffer(BufferLakeQueue)]],
                          constant WeatherParameters& w [[buffer(BufferParameters)]],
                          constant float3& eyeGrid [[buffer(4)]],
                          device const uchar* ground [[buffer(BufferTerrain)]],
                          device const uchar* nodes [[buffer(BufferOccupancy)]],
                          texture3d<float> volume [[texture(0)]],
                          texture2d<half, access::read_write> layer [[texture(1)]],
                          uint index [[thread_position_in_grid]]) {
  if (index >= queue[0])
    return;
  LakeHit hit = hits[index];
  uint2 pixel = uint2(hit.pixel);
  float4 front = float4(layer.read(pixel));
  if (front.a == 1)
    return;
  float3 point = float3(hit.point);
  float3 ray = point - eyeGrid;
  // A free-flight camera can be within rounding distance of the surface.
  float3 dir = all(ray == 0) ? float3(0, -1, 0) : normalize(ray);
  float3 sun = sunshine(w.hour);
  float3 diffuse = ambientSky(sun.y);
  float3 direct = directSunlight(sun.y);
  float3 lake = lakeSurface(point, dir, hit.shadow, sun, diffuse, direct, ground, volume, nodes);
  layer.write(half4(half3(front.rgb + (1 - front.a) * lake), 1), pixel);
}
