// Premultiplied radiance and opacity, then upper bounds
// for the air and haze integrals measured from the box entry in world units.
struct WeatherLayer {
  half4 radiance [[color(0)]];
  half2 limits [[color(1)]];
};

template <bool waterOnly>
inline float4 traceSurface(
              WeatherRay in, device const Parcel* field,
              constant WeatherParameters& w, constant float3& eye,
              constant float3& lower, constant float3& upper,
              device const float* pressure, device const uchar* ground,
              device const float2* budget, device const float* liquid,
              device const uchar* occupied,
              texture3d<float> volume,
              texture2d<half, access::read> terrainHit,
              thread float2& limits, thread float4& lakeHit) {
  if (!waterOnly && w.view > 0)
    return renderSlice(in, w, field, pressure, ground, budget);
  float3 dir = normalize(in.ray);
  float3 inv = copysign(1 / max(abs(dir), float3(1e-8)), dir);
  float3 a = (lower - eye) * inv, b = (upper - eye) * inv;
  float3 nearFace = min(a, b), farFace = max(a, b);
  float entry = max(0.0, max(nearFace.x, max(nearFace.y, nearFace.z)));
  float end = min(farFace.x, min(farFace.y, farFace.z));
  if (end <= entry) {
    limits = 0;
    return float4(0, 0, 0, 1);
  }
  float4 surface = float4(terrainHit.read(uint2(in.position.xy)));
  if (surface.a > 0)
    end = clamp(surface.a * length(in.ray), entry, end);
  float3 sun = sunshine(w.hour);
  float daylight = smoothstep(0.0, 0.012, sun.y);
  float3 diffuse = ambientSky(sun.y);
  float3 direct = daylight * sqrt(solarTransmission(0.6, sun.y));
  float3 color = 0;
  float trans = 1;
  float cellWidth = (upper.x - lower.x) / dims.x;
  float3 start = eye + dir * entry;
  // Traverse voxel boundaries so even a partially filled cell has an exact
  // entry and exit point along the ray.
  float3 gridStart = clamp((start - lower) / cellWidth, 0.0, float3(dims));
  int3 cell = clamp(int3(floor(gridStart)), 0, dims - 1);
  int3 step = select(int3(-1), int3(1), dir >= 0);
  float3 face = float3(cell + max(step, 0));
  float3 crossing = max((face - gridStart) * cellWidth * inv, 0.0);
  crossing = select(crossing, float3(INFINITY), dir == 0);
  float3 stride = cellWidth * abs(inv);
  float density = -log(max(1 - w.opacity, 0.001)) / 64;
  float distance = 0;
  bool submerged = false;
  float waterPath = 0;
  limits = float2(end - entry);
  float3 normal = select(float3(0), -sign(dir), nearFace == entry);
  // Sparse overlays are transparent at zero. Preserve water-material cells:
  // the cloud and rain views still draw the lake surface there.
  int visibleMask = 0;
  if (waterOnly)
    visibleMask = VisibleLiquidBlock;
  else if (w.overlay == 9)
    visibleMask = LiquidBlock;
  else if (w.minimum >= 0 && w.maximum > w.minimum) {
    if (w.overlay == 5)
      visibleMask = CloudBlock | WaterMaterialBlock;
    if (w.overlay == 6)
      visibleMask = RainBlock | WaterMaterialBlock;
  }
  while (distance < end - entry && all(cell >= 0) && all(cell < dims) &&
         ((!waterOnly && w.overlay) || trans > 0.01)) {
    int flags = visibleMask ? blockFlags(occupied, cell, 2) : VisibleLiquidBlock;
    if (visibleMask && !(flags & visibleMask)) {
      int level = emptyLevel<6>(occupied, cell, visibleMask);
      BlockExit jump = blockExit(level, cell, step, crossing, stride);
      if (jump.distance >= end - entry)
        break;
      normal = jump.normal;
      cell += step * jump.advance;
      crossing += stride * float3(jump.advance);
      distance = jump.distance;
      submerged = false;
      continue;
    }
    float next = min(end - entry, min(crossing.x, min(crossing.y, crossing.z)));
    float begin = distance;
    float length = next - begin;
    int3 p = cell;
    float3 entryNormal = normal;
    distance = next;
    float bottomExit = crossing.y;
    bool3 crossed = crossing <= next;
    normal = select(float3(0), -sign(dir), crossed);
    cell += select(int3(0), step, crossed);
    crossing += select(float3(0), stride, crossed);
    if (length <= 0)
      continue;
    int i = at(p);
    // Half-precision linear depth can round just inside the solid.
    if (ground[i] && ground[i] != Water)
      break;
    if (!waterOnly && w.overlay && (ground[i] != Water || w.overlay == 9)) {
      float4 sample;
      if (w.overlay == 9) {
        float t = saturate(liquid[i] / w.maximum);
        sample = float4(overlayColor(t), 100 * saturate(liquid[i] * 20));
      } else {
        sample = overlaySample(p, w, field, pressure);
      }
      float alpha = 1 - exp(-density * sample.a * length / cellWidth);
      color += trans * alpha * sample.rgb;
      trans *= 1 - alpha;
      continue;
    }
    float wetLength = (flags & VisibleLiquidBlock)
                          ? waterLength(p, begin, next, bottomExit, gridStart, dir, inv, cellWidth,
                                        w.waterScale, liquid, ground)
                          : 0;
    float waterStart = dir.y < 0 && wetLength < length ? next - wetLength : begin;
    if (wetLength > 0) {
      float metres = wetLength * dx / cellWidth;
      if (metres >= 0.03f)
        limits.y = min(limits.y, begin);
      // Sample above full lake cells, or in the air of a partially wet cell.
      int3 receiver = p;
      if (ground[i] == Water)
        receiver.y = min(p.y + 1, dims.y - 1);
      float shadow = volume.read(uint3(receiver)).y;
      if ((!submerged || waterStart > begin) && entry + waterStart > 0) {
        float3 n = waterStart > begin ? float3(0, 1, 0) : entryNormal;
        float3 point = (start + dir * waterStart - lower) / cellWidth;
        // Trace a single air-water interface across stacked liquid cells.
        // Thin films and cutaway sides still use the slab integration below.
        if (n.y > 0 && dir.y < 0 && liquid[i] >= 0.01 * capacity) {
          limits.x = waterStart;
          lakeHit = float4(point, shadow);
          break;
        }
        float3 reflected = reflect(dir, n);
        float fresnel = 0.02 + 0.98 * pow(1 - saturate(-dot(dir, n)), 5.0);
        float3 sky = diffuse * mix(float3(1.8), float3(0.45, 1, 1.5), sqrt(saturate(reflected.y)));
        sky += direct * 0.35 * miePhase(dot(reflected, sun));
        float glint = pow(saturate(dot(reflected, sun)), 240.0) * shadow * daylight;
        float reflection = saturate(fresnel + glint * 0.7) * smoothstep(0.0, 0.03, metres);
        color += trans * reflection * mix(sky, direct, glint);
        trans *= 1 - reflection;
      }
      // Beer-Lambert extinction. Shallow water transmits the lake bed.
      if (!submerged || waterStart > begin)
        waterPath = 0;
      float transmission = exp(-0.12 * metres);
      float3 scatter = mix(float3(0.025, 0.20, 0.36), float3(0.08, 0.65, 0.73),
                           exp(-0.055 * waterPath) * (1 - exp(-0.175 * metres)) * 0.12 /
                               (0.175 * max(1 - transmission, 1e-6)));
      waterPath += metres;
      color += trans * (1 - transmission) * scatter * (diffuse + 0.65 * direct * shadow);
      trans *= transmission;
    }
    submerged = wetLength > 0 && (dir.y <= 0 || wetLength >= length);
    if (trans <= 0.01f)
      limits.x = next;
  }
  // Leave room behind the foreground for the indirect lake pass. Diagnostic
  // overlays render directly to the drawable and still shade their own hits.
  if (lakeHit.w >= 0) {
    if (waterOnly)
      return float4(color, trans);
    color += trans * lakeSurface(lakeHit.xyz, dir, lakeHit.w, sun, diffuse, direct, ground, volume,
                                 occupied);
    trans = 0;
  }
  if (surface.a > 0) {
    color += trans * surface.rgb;
    trans = 0;
  }
  return float4(color, trans);
}

struct LakeHit {
  packed_float3 point;
  float shadow;
  ushort2 pixel;
};
static_assert(sizeof(LakeHit) == LakeHitBytes, "Lake hit stride mismatch");

fragment WeatherLayer weatherWater(
              device LakeHit* hits [[buffer(BufferLakeHits)]],
              device atomic_uint* queue [[buffer(BufferLakeQueue)]],
              WeatherRay in [[stage_in]], device const Parcel* field [[buffer(0)]],
              constant WeatherParameters& w [[buffer(1)]], constant float3& eye [[buffer(2)]],
              constant float3& lower [[buffer(3)]], constant float3& upper [[buffer(4)]],
              device const float* pressure [[buffer(5)]], device const uchar* ground [[buffer(6)]],
              device const float2* budget [[buffer(7)]], device const float* liquid [[buffer(12)]],
              device const uchar* occupied [[buffer(BufferOccupancy)]],
              texture3d<float> volume [[texture(0)]],
              texture2d<half, access::read> terrainHit [[texture(1)]]) {
  float2 limits;
  float4 lakeHit = float4(0, 0, 0, -1);
  float4 layer = traceSurface<true>(in, field, w, eye, lower, upper, pressure, ground, budget,
                                    liquid, occupied, volume, terrainHit, limits, lakeHit);
  if (lakeHit.w >= 0) {
    // One terminal hit at most per pixel. The first entry of each group
    // expands the indirect grid without a CPU readback or setup dispatch.
    uint index = atomic_fetch_add_explicit(queue, 1u, memory_order_relaxed);
    if (index % LakeGroupSize == 0)
      atomic_fetch_add_explicit(queue + 1, 1u, memory_order_relaxed);
    hits[index] = {packed_float3(lakeHit.xyz), lakeHit.w, ushort2(in.position.xy)};
  }
  return {half4(half3(layer.rgb), half(1 - layer.a)), half2(limits)};
}

fragment float4 weatherFields(
              WeatherRay in [[stage_in]], device const Parcel* field [[buffer(0)]],
              constant WeatherParameters& w [[buffer(1)]], constant float3& eye [[buffer(2)]],
              constant float3& lower [[buffer(3)]], constant float3& upper [[buffer(4)]],
              device const float* pressure [[buffer(5)]], device const uchar* ground [[buffer(6)]],
              device const float2* budget [[buffer(7)]], device const float* liquid [[buffer(12)]],
              device const uchar* occupied [[buffer(BufferOccupancy)]],
              texture3d<float> volume [[texture(0)]],
              texture2d<half, access::read> terrainHit [[texture(1)]]) {
  float2 limits;
  float4 lakeHit = float4(0, 0, 0, -1);
  float4 layer = traceSurface<false>(in, field, w, eye, lower, upper, pressure, ground, budget,
                                    liquid, occupied, volume, terrainHit, limits, lakeHit);
  if (w.view > 0)
    return layer;
  return float4(layer.rgb / max(1 - layer.a, 1e-6f), 1 - layer.a);
}

#include "clouds.metal"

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
  float3 direct = smoothstep(0.0, 0.012, sun.y) * sqrt(solarTransmission(0.6, sun.y));
  float3 lake = lakeSurface(point, dir, hit.shadow, sun, diffuse, direct, ground, volume, nodes);
  layer.write(half4(half3(front.rgb + (1 - front.a) * lake), 1), pixel);
}
