// Secondary rays in cell coordinates. Stop at solid terrain, skipping water.
struct WaterHit {
  float distance;
  float3 normal;
  int3 cell;
  uchar material;
};

WaterHit traceShore(float3 origin, float3 ray, device const uchar* ground,
                    device const uchar* nodes) {
  int3 cell = int3(floor(origin + 0.0002 * ray));
  int3 step = select(int3(-1), int3(1), ray >= 0);
  float3 stride = 1 / max(abs(ray), float3(1e-7));
  float3 next = abs(float3(cell + max(step, 0)) - origin) * stride;
  float t = 0;
  float3 normal = float3(0, 1, 0);
  for (int k = 0; k < 96 && all(cell >= 0) && all(cell < dims); ++k) {
    if (!(blockFlags(nodes, cell, 2) & SolidBlock)) {
      int level = emptyLevel<4>(nodes, cell, SolidBlock);
      BlockExit jump = blockExit(level, cell, step, next, stride);
      t = jump.distance;
      normal = jump.normal;
      next += stride * float3(jump.advance);
      cell += step * jump.advance;
      // Preserve the original 96-face range even when skipping a whole node.
      k += jump.advance.x + jump.advance.y + jump.advance.z - 1;
      continue;
    }
    uchar m = ground[at(cell)];
    if (m != Air && m != Water)
      return {t, normal, cell, m};
    int axis = next.x < next.y ? 0 : 1;
    if (next.z < next[axis])
      axis = 2;
    t = next[axis];
    next[axis] += stride[axis];
    cell[axis] += step[axis];
    normal = 0;
    normal[axis] = -step[axis];
  }
  return {t, normal, cell, Air};
}

// Bilinear surface height between wet cell centres. Exclude dry banks,
// solids and falling droplets so they cannot pull a pool down at its edge.
float poolHeight(int3 p, float2 location, device const float* liquid, device const uchar* ground,
                 float scale) {
  float2 base = floor(location - 0.5);
  float2 f = location - 0.5 - base;
  float sum = 0, weight = 0;
  for (int k = 0; k < 4; ++k) {
    int2 offset = int2(k & 1, k >> 1);
    int2 xz = int2(base) + offset;
    int3 q = int3(xz.x, p.y, xz.y);
    if (any(q < 0) || any(q >= dims))
      continue;
    int j = at(q), below = at(q - int3(0, 1, 0));
    float depth = displayDepth(j, below, scale, liquid, ground);
    if (depth <= 0 || (!ground[below] && liquid[below] < capacity * fullLevel))
      continue;
    float2 w = select(1 - f, f, offset != 0);
    float fill = saturate(depth / capacity);
    sum += w.x * w.y * (fill >= fullLevel ? 1.0 : fill);
    weight += w.x * w.y;
  }
  return sum / max(weight, 1e-6);
}

float3 lakeSurface(float3 point, float3 dir, float shadow, float3 sun, float3 diffuse,
                   float3 direct, device const uchar* ground, texture3d<float> volume,
                   device const uchar* nodes) {
  float3 n = float3(0, 1, 0);
  float3 reflected = reflect(dir, n);
  float3 bent = refract(dir, n, 1.0 / 1.333);
  float fresnel = 0.0204 + 0.9796 * pow(1 - saturate(-dot(dir, n)), 5.0);
  float mu = saturate(dot(reflected, sun));
  float3 mirror = diffuse * mix(float3(1.8), float3(0.45, 1, 1.5), sqrt(saturate(reflected.y)));
  mirror += direct * shadow * (0.45 * miePhase(mu) + 24 * pow(mu, 650.0));
  WaterHit shore = traceShore(point, reflected, ground, nodes);
  if (shore.material != Air) {
    int3 receiver = clamp(shore.cell + int3(shore.normal), 0, dims - 1);
    float lit = volume.read(uint3(receiver)).y;
    mirror = materials[shore.material].color *
             (diffuse + direct * lit * saturate(dot(shore.normal, sun)));
  }

  WaterHit bed = traceShore(point, bent, ground, nodes);
  float3 hit = point + bent * bed.distance;
  float3 incoming = refract(-sun, float3(0, 1, 0), 1.0 / 1.333);
  float path = max(0.0, point.y - hit.y) / max(0.1, -incoming.y);
  // Effective attenuation for clear water at the simulation's 100 m scale.
  float3 absorption = float3(0.009, 0.0026, 0.0015) * dx;
  float3 floorLight =
      (diffuse + direct * shadow * saturate(dot(bed.normal, -incoming))) * exp(-absorption * path);
  float3 bottom = materials[bed.material].color * floorLight;
  float3 transmission = exp(-absorption * bed.distance);
  float3 water = float3(0.018, 0.36, 0.62) * (diffuse + direct * shadow * 0.65);
  float3 transmitted = bed.material == Air ? water : mix(water, bottom, transmission);
  return mix(transmitted, mirror, fresnel);
}

// Clip the wet length before adding it to an absolute ray distance. For
// descending rays the DDA already knows the bottom face, including after
// block jumps. Recomputing it from the origin can turn dry cells into films.
float waterLength(int3 p, float begin, float next, float bottomExit, float3 gridStart,
                     float3 dir, float3 inv, float cellWidth, float waterScale,
                     device const float* liquid, device const uchar* ground) {
  int i = at(p);
  int below = at(p - int3(0, 1, 0));
  float depth = displayDepth(i, below, waterScale, liquid, ground);
  if (depth <= 0)
    return 0;
  float fill = saturate(depth / capacity);
  if (fill >= fullLevel)
    return next - begin;

  float baseY = (float(p.y) - gridStart.y) * cellWidth;
  if (liquid[i] >= 0.01 * capacity && (ground[below] || liquid[below] >= capacity * fullLevel)) {
    float hit = clamp((baseY + fill * cellWidth) * inv.y, begin, next);
    float2 location = gridStart.xz + dir.xz * (hit / cellWidth);
    fill = poolHeight(p, location, liquid, ground, waterScale);
  }
  float thickness = fill * cellWidth;
  if (dir.y == 0)
    return thickness + baseY > 0 ? next - begin : 0;
  float span = thickness * abs(inv.y);
  float gap = dir.y < 0 ? bottomExit - next : begin - baseY * inv.y;
  return clamp(span - max(gap, 0.0f), 0.0f, next - begin);
}
