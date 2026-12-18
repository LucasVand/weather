#include "../src/weather_parameters.h"

constant int3 dims = int3(CellsAcross, CellsHigh, CellsAcross);
constant float dt = StepSeconds;
constant float dx = CellMetres;
constant float latent = 2.5e6 / 1004.0;

// Positive-face velocities (m/s) and dye, then K and kg/kg of vapour, liquid and rain.
struct Parcel {
  float4 flow;
  float4 water;
};
int at(int3 p) { return (p.x & 127) + 128 * (clamp(p.y, 0, 63) + 64 * (p.z & 127)); }
#include "liquid.metal"

float ambient(float y) { return 288.15 - 0.0065 * y; }
float saturation(float t, float y) {
  float c = clamp(t - 273.15, -80.0, 45.0);
  float es = 610.94 * exp(17.625 * c / (c + 243.04));
  return 0.622 * es / (101325 * exp(-y / 8500) - es);
}
#include "sun.metal"
kernel void
initializeWeather(device Parcel *output [[buffer(1)]], device uchar *ground [[buffer(2)]],
                  constant WeatherParameters &w [[buffer(3)]], device float *pressure [[buffer(4)]],
                  device float2 *budget [[buffer(7)]],
    device float* liquid [[buffer(12)]], device float* remainder [[buffer(16)]], device float *divergence [[buffer(6)]],
                  uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  float3 q = float3(p) + 0.5;
  float z = w.flat ? 0 : q.z - 64;
  float2 point = float2(q.x, z + 64);
  int height = surfaceHeight(point);
  int depth = height - p.y;
  ground[i] = terrainMaterial(point, height, depth);
  if (w.fullBasin)
    liquid[i] = depth < 0 && p.y <= lakeLevel ? capacity : 0;
  else
    liquid[i] = depth == -1 && height >= lakeLevel && height < lakeLevel+4 ? w.initialWater : 0;
  if (liquid[i] >= capacity) ground[i] = Water;
  remainder[i] = 0;
  pressure[i] = 0;
  divergence[i] = 0;
  budget[i] = 0;
  float y = q.y * dx;
  float t = ambient(y);
  float vapour = saturation(t, y) * w.humidity;
  float dye = length(float3(q.x - 36, q.y - 10, z)) < 5 ? 1 : 0;
  Parcel parcel = {float4(w.wind, 0, 0, dye), float4(t, vapour, 0, 0)};
  float east = fmod(q.x + 1, float(CellsAcross));
  if (p.y <= surfaceHeight(float2(east, point.y)) || (w.fullBasin && p.y <= lakeLevel))
    parcel.flow.x = 0;
  if (ground[i])
    parcel = Parcel{float4(0), float4(0)};
  output[i] = parcel;
}

float3 centered(device const Parcel *field, int3 p) {
  return 0.5 * (field[at(p)].flow.xyz + float3(field[at(p - int3(1, 0, 0))].flow.x,
                                               field[at(p - int3(0, 1, 0))].flow.y,
                                               field[at(p - int3(0, 0, 1))].flow.z));
}

// Ignore solid interpolation donors and normalize the remaining weights.
Parcel sampleAir(device const Parcel *field, device const uchar *ground, float3 pos, int3 destination) {
  int3 base = int3(floor(pos));
  float3 f = fract(pos);
  Parcel sum = {float4(0), float4(0)};
  float weight = 0;
  for (int k = 0; k < 8; ++k) {
    int3 corner = int3(k & 1, (k >> 1) & 1, k >> 2);
    int3 donor = base + corner;
    int i = at(donor);
    if (ground[i])
      continue;
    float3 a = select(1 - f, f, corner > 0);
    float b = a.x * a.y * a.z;
    sum.flow += b * field[i].flow;
    // Only air arriving from a different altitude undergoes adiabatic cooling
    // or warming. Solid donors are excluded and the ceiling clamps the height.
    float4 water = field[i].water;
    int rise = destination.y - clamp(donor.y, 0, dims.y - 1);
    water.x -= 0.0098 * dx * rise;
    sum.water += b * water;
    weight += b;
  }
  if (weight < 1e-6)
    return field[at(destination)];
  return Parcel{sum.flow / weight, sum.water / weight};
}

void equilibrate(thread float4 &air, float height) {
  float deficit = saturation(air.x, height) - air.y;
  if (deficit >= 0 && air.z + air.w == 0)
    return;
  float lo = -min(air.z + air.w, max(deficit, 0.0));
  float hi = min(air.y, max(-deficit, 0.0));
  for (int k = 0; k < 12; k++) {
    float mid = 0.5 * (lo + hi);
    if (air.y - mid > saturation(air.x + latent * mid, height))
      lo = mid;
    else
      hi = mid;
  }
  float dq = (lo + hi) * 0.5;
  float liquid = max(dq, -air.z);
  air += float4(latent * dq, -dq, liquid, dq - liquid);
  air.yzw = max(air.yzw, 0.0);
}

// Limit the total donor outflow to one cell volume per step. Both sides of
// a face use the same donor and scale, even for strong diagonal updrafts.
kernel void moistureOutflow(device const Parcel *field [[buffer(0)]],
                           device const uchar *ground [[buffer(2)]],
                           device float *scale [[buffer(14)]],
                           uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  float3 positive = field[i].flow.xyz;
  float3 negative = 2 * centered(field,p) - positive;
  float outgoing = dot(max(positive,0.0) + max(-negative,0.0),float3(dt/dx));
  scale[i] = ground[i] ? 0 : (dt/dx)/max(1.0,outgoing);
}

float3 transportWater(device const Parcel *field, device const float *scale, int3 p) {
  int i = at(p);
  float3 q = field[i].water.yzw;
  float3 incoming = 0;
  float outgoing = 0;
  for (int axis=0; axis<3; ++axis) {
    int3 d = 0;
    d[axis] = 1;
    int l = at(p-d), r = at(p+d);
    float left = field[l].flow[axis], right = field[i].flow[axis];
    incoming += max(left,0.0)*scale[l]*field[l].water.yzw;
    incoming += max(-right,0.0)*scale[r]*field[r].water.yzw;
    outgoing += max(right,0.0) + max(-left,0.0);
  }
  return q * max(0.0,1-outgoing*scale[i]) + incoming;
}

kernel void transport(device const Parcel *old [[buffer(0)]], device Parcel *out [[buffer(1)]],
                      device const uchar *ground [[buffer(2)]],
                      constant WeatherParameters &w [[buffer(3)]],
                      device float2 *budget [[buffer(7)]],
    device const float* liquid [[buffer(12)]], device float* remainder [[buffer(16)]], device const float* scale [[buffer(14)]], uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  if (ground[i]) {
    out[i] = Parcel{float4(0), float4(0)};
    return;
  }
  float3 speed = centered(old, p);
  float3 departure = float3(p) - speed * (dt / dx);
  Parcel a = sampleAir(old, ground, departure, p);
  a.water.yzw = transportWater(old, scale, p);
  float y = (p.y + 0.5) * dx;
  int bed = at(p - int3(0, 1, 0));
  uchar below = ground[bed];
  int sourceCell = below == Water && liquid[i] == 0 ? bed : i;
  if (below || liquid[i] > 0) {
    // Sunlit meadow between the western lake and the high pass.
    float2 offset = float2(p.x - 51, w.flat ? 0 : p.z - 39);
    float patch = exp(-dot(offset, offset) / 80);
    float sun = max(0.0, sunshine(w.hour).y);
    float wet = saturate(liquid[sourceCell] / 0.5);
    if (below) {
      float heating = mix(patch + 0.04, 0.025, wet * (1-patch));
      a.water.x += w.heat * dt * sun * heating;
    }
    // Bulk moisture transfer falls to zero as surface air saturates.
    // At 30 mg/kg/s the exchange timescale is about 330 s.
    float deficit = max(saturation(a.water.x, y) - a.water.y, 0.0);
    float exchange = w.moisture * sun * max(patch,wet) / 0.01;
    bool covered = p.y + 1 < dims.y && liquid[at(p + int3(0,1,0))] > 0;
    float evaporated = covered ? 0 : min(liquid[sourceCell], dx * deficit * (1 - exp(-exchange * dt)));
    remainder[sourceCell] -= evaporated;
    float source = evaporated / dx;
    a.water.y += source;
    budget[i].x += source * dx;
  }
  equilibrate(a.water, y);
  float rain = max(0.0, a.water.z - w.threshold) * saturate(dt * w.conversion);
  a.water.z -= rain;
  a.water.w += rain;
  a.flow.x += (w.wind - a.flow.x) * 0.003;
  // Virtual-temperature buoyancy relative to the undisturbed moist profile.
  float referenceVapour = w.humidity * saturation(ambient(y), y);
  float buoyancy = (a.water.x - ambient(y)) / ambient(y) + 0.61 * (a.water.y - referenceVapour);
  a.flow.y += 9.81 * dt * (buoyancy - a.water.z - a.water.w);
  a.flow.xyz = clamp(a.flow.xyz, -35.0, 35.0);
  if (ground[at(p + int3(1, 0, 0))])
    a.flow.x = 0;
  if (p.y == 63 || ground[at(p + int3(0, 1, 0))])
    a.flow.y = 0;
  if (w.flat || ground[at(p + int3(0, 0, 1))])
    a.flow.z = 0;
  out[i] = a;
}

float divergenceAt(device const Parcel *field, int3 p) {
  float3 positive = field[at(p)].flow.xyz;
  return 2 * dot(positive - centered(field, p), float3(1)) / dx;
}
kernel void divergencePass(device const Parcel *field [[buffer(0)]],
                           device const uchar *ground [[buffer(2)]],
                           device float *div [[buffer(6)]], uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  div[at(p)] = ground[at(p)] ? 0 : divergenceAt(field, p);
}

kernel void jacobi(device const uchar *ground [[buffer(2)]],
                   device const float *pressure [[buffer(4)]], device float *next [[buffer(5)]],
                   device const float *div [[buffer(6)]], uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  if (ground[i]) {
    next[i] = 0;
    return;
  }
  float sum = 0;
  for (int axis = 0; axis < 3; axis++) {
    int3 delta = 0;
    delta[axis] = 1;
    int l = at(p - delta), r = at(p + delta);
    sum += (ground[l] ? pressure[i] : pressure[l]) + (ground[r] ? pressure[i] : pressure[r]);
  }
  next[i] = (sum - dx * dx / dt * div[i]) / 6;
}

kernel void projectRain(device const Parcel *field [[buffer(0)]], device Parcel *out [[buffer(1)]],
                        device const uchar *ground [[buffer(2)]],
                        constant WeatherParameters &w [[buffer(3)]],
                        device const float *pressure [[buffer(4)]],
                        device float2 *budget [[buffer(7)]],
    device const float* liquid [[buffer(12)]],
    device float* deposits [[buffer(15)]],
                        uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  deposits[i] = 0;
  if (ground[i])
    return;
  Parcel a = field[i];
  for (int axis = 0; axis < 3; axis++) {
    int3 delta = 0;
    delta[axis] = 1;
    int n = at(p + delta);
    if (ground[n] || n == i)
      a.flow[axis] = 0;
    else
      a.flow[axis] -= dt / dx * (pressure[n] - pressure[i]);
  }
  // Turbulent exchange over water. Use the same diffusivity on both sides
  // of each face so the vapour transferred out of one cell enters its neighbour.
  int base = lakeLevel;
  if (p.y < base + 600 / CellMetres && liquid[at(int3(p.x, base, p.z))] > 0.01) {
    for (int offset = -1; offset <= 1; offset += 2) {
      int j = at(p + int3(0, offset, 0));
      if (ground[j]) continue;
      float height = (p.y - base + 0.5 + 0.5 * offset) * dx;
      float wind = length(0.5 * (field[i].flow.xz + field[j].flow.xz));
      float diffusivity = min(60.0, 5.0 * wind) * saturate(1 - height / 600.0);
      float fraction = min(0.25, diffusivity * dt / (dx * dx));
      float2 delta = field[j].water.xy - field[i].water.xy;
      delta.x += offset * dx * 0.0098; // Adjust for dry adiabatic displacement.
      a.water.xy += fraction * delta;
    }
  }
  float settling = saturate(w.fallSpeed * dt / dx);
  float incoming = p.y == 63 ? 0 : field[at(p + int3(0, 1, 0))].water.w;
  if (ground[at(p - int3(0, 1, 0))]) {
    float deposited = settling * a.water.w * dx;
    deposits[i] = deposited;
    budget[i].y += deposited;
  }
  a.water.w += settling * (incoming - a.water.w);
  out[i] = a;
}

// Store extinction per cell and sunlight in a filterable volume.
float opticalDepth(float4 water, float height, float coefficient) {
  float density = 101325 * exp(-height / 8500) / (287 * max(water.x, 180.0));
  return coefficient * dx * density * (water.z + 0.025 * water.w);
}
// Trace across the whole domain even at grazing angles.
float visibility(device const Parcel *field, device const uchar *ground,
                 float3 pos, float3 sun, float extinction) {
  float shadow = 0;
  for (int k = 0; k < 128 && shadow < 6; ++k) {
    pos += sun * 1.5;
    if (any(pos >= float3(dims)) || any(pos < 0)) break;
    int j = at(int3(pos));
    if (ground[j]) return 0;
    shadow += 1.5 * opticalDepth(field[j].water, pos.y * dx, extinction);
  }
  return exp(-shadow);
}

kernel void illuminate(device const Parcel *field [[buffer(0)]],
                       device const uchar *ground [[buffer(2)]],
                       constant WeatherParameters &w [[buffer(3)]],
                       texture3d<float, access::write> volume [[texture(0)]],
                       uint3 tid [[thread_position_in_grid]]) {
  int i = at(int3(tid));
  float4 air = field[i].water;
  float tau = opticalDepth(air, (tid.y + 0.5) * dx, w.extinction);
  float3 sun = sunshine(w.hour);
  // Pack a quarter-resolution visibility volume into spare alpha texels.
  // This includes clear air without requiring a shadow ray per empty cell.
  float shaft = 0;
  if (sun.y > 0 && all(int3(tid) < dims/4))
    shaft = visibility(field,ground,(float3(tid)+0.5)*4,sun,w.extinction);
  if (ground[i]) {
    volume.write(float4(0,0,0,shaft), tid);
    return;
  }
  float shadow = 1;
  if (sun.y > 0) {
    // Air beside a cliff supplies the light for its vertical faces.
    int3 p = int3(tid);
    if (tau > 0 || ground[at(p-int3(0,1,0))] ||
        ground[at(p-int3(1,0,0))] || ground[at(p+int3(1,0,0))] ||
        ground[at(p-int3(0,0,1))] || ground[at(p+int3(0,0,1))])
      shadow = visibility(field,ground,float3(tid)+0.5,sun,w.extinction);
  }
  volume.write(float4(tau, shadow, air.w * 1000, shaft), tid);
}

constant int blockSize = VolumeBlock;

int blockIndex(int3 block) {
  return block.x + (CellsAcross / blockSize) *
      (block.y + (CellsHigh / blockSize) * block.z);
}

// One SIMD group per block. Include a one-cell halo for trilinear cloud
// filtering. Terrain and liquid are sampled directly within each cell.
kernel void markVolume(device const uchar *ground [[buffer(2)]],
                       device const float *liquid [[buffer(12)]],
                       device uchar *occupied [[buffer(17)]],
                       texture3d<float, access::read> volume [[texture(0)]],
                       uint3 group [[threadgroup_position_in_grid]],
                       uint lane [[thread_index_in_simdgroup]],
                       uint width [[threads_per_simdgroup]]) {
  constexpr int side = blockSize + 2;
  bool found = false;
  for (uint base = 0; base < side*side*side; base += width) {
    uint n = base + lane;
    int3 local = int3(n % side, (n / side) % side, n / (side * side)) - 1;
    int3 p = clamp(int3(group)*blockSize + local, 0, dims-1);
    int i = at(p);
    bool inside = all(local >= 0) && all(local < blockSize);
    bool visible = volume.read(uint3(p)).x > 0 || (inside && (ground[i] || liquid[i] > 0));
    found = simd_any(visible);
    if (found) break;
  }
  if (lane == 0) occupied[blockIndex(int3(group))] = found;
}

struct WeatherRay {
  float4 position [[position]];
  float3 ray;
};

float4 overlaySample(int3 p, constant WeatherParameters &w, device const Parcel *field,
                     device const float *pressure) {
  int i = at(p);
  float4 air = field[i].water;
  float height = (p.y + 0.5) * dx;
  float value = 0;
  switch (w.overlay) {
  case 1: value = air.x - 273.15; break;
  case 2:
    value = length(centered(field, p));
    break;
  case 3: value = 100 * air.y / saturation(air.x, height); break;
  case 4: value = centered(field, p).y; break;
  case 5: value = air.z * 1000; break;
  case 6: value = air.w * 1000; break;
  case 7: value = air.x - ambient(height); break;
  case 8: value = pressure[i]; break;
  }
  float t = saturate((value - w.minimum) / (w.maximum - w.minimum));
  float3 endpoint = t < 0.5 ? float3(0.06,0.26,0.9) : float3(0.95,0.12,0.04);
  // Emphasize departures from neutral, so quiet air cannot mask a plume.
  float strength = abs(2*t-1);
  if (w.overlay == 5 || w.overlay == 6)
    strength = 8*t;
  else if (w.overlay == 4 || w.overlay >= 7)
    strength *= 3;
  else
    strength = 0.35 + strength;
  return float4(mix(float3(0.97),endpoint,abs(2*t-1)),strength);
}

#include "water.metal"

template<bool skipEmpty>
fragment float4
renderWeather(WeatherRay in [[stage_in]], device const Parcel *field [[buffer(0)]],
              constant WeatherParameters &w [[buffer(1)]], constant float3 &eye [[buffer(2)]],
              constant float3 &lower [[buffer(3)]], constant float3 &upper [[buffer(4)]],
              device const float *pressure [[buffer(5)]], device const uchar *ground [[buffer(6)]],
              device const float2 *budget [[buffer(7)]],
    device const float* liquid [[buffer(12)]], device const uchar *occupied [[buffer(17)]],
              texture3d<float> volume [[texture(0)]]) {
  if (w.view > 0) {
    float2 uv = in.ray.xy;
    int mode = w.view;
    if (mode == 10) {
      mode = 5 + int(uv.x * 3);
      uv.x = fract(uv.x * 3);
      uv.y = (uv.y - 0.5) * 3 + 0.5;
      if (uv.x < 0.003)
        return float4(0.1, 0.1, 0.1, 1);
    }
    if (any(uv < 0) || any(uv >= 1))
      return float4(0.06, 0.09, 0.13, 1);
    int3 p = int3(int2(uv * float2(dims.xy)), int(w.slice));
    int i = at(p);
    if (ground[i])
      return float4(materials[ground[i]].color, 1);
    float4 a = field[i].water;
    float y = (p.y + 0.5) * dx;
    float v = 0;
    switch (mode) {
    case 1:
      return float4(saturate(0.5 + centered(field, p) / 30), 1);
    case 2:
      v = pressure[i] * 0.02;
      break;
    case 3:
      v = field[i].flow.w;
      break;
    case 4:
      v = divergenceAt(field, p) * 500;
      break;
    case 5:
      v = a.y / saturation(a.x, y);
      break;
    case 6:
      v = a.z * 1000;
      break;
    case 7:
      v = (a.x - ambient(y)) * 0.25;
      break;
    case 8:
      v = a.w * 2000;
      break;
    case 9:
      v = budget[i].y;
      break;
    }
    float3 tint = v < 0 ? float3(0.2, 0.52, 1) : float3(1, 0.52, 0.12);
    return float4(mix(float3(0.06, 0.10, 0.17), tint, saturate(abs(v) * w.gain)), 1);
  }
  float3 dir = normalize(in.ray);
  float3 inv = copysign(1 / max(abs(dir), float3(1e-8)), dir);
  float3 a = (lower - eye) * inv, b = (upper - eye) * inv;
  float3 nearFace = min(a, b), farFace = max(a, b);
  float entry = max(0.0, max(nearFace.x, max(nearFace.y, nearFace.z)));
  float end = min(farFace.x, min(farFace.y, farFace.z));
  if (end <= entry)
    discard_fragment();
  float3 sun = sunshine(w.hour);
  float daylight = smoothstep(0.0, 0.012, sun.y);
  float3 diffuse = ambientSky(sun.y);
  float3 direct = daylight * sqrt(solarTransmission(0.6,sun.y));
  float3 light = diffuse + 0.65*direct;
  float phase = 0.64 + 0.52 * pow(saturate(dot(dir, sun)), 6.0);
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
  float3 color = 0;
  float trans = 1;
  float cellWidth = (upper.x - lower.x) / dims.x;
  float3 start = eye + dir * entry;
  // Traverse voxel boundaries so even a partially filled cell has an exact
  // entry and exit point along the ray.
  float3 gridStart = clamp((start-lower)/cellWidth, 0.0, float3(dims));
  int3 cell = clamp(int3(floor(gridStart)), 0, dims-1);
  int3 step = select(int3(-1), int3(1), dir >= 0);
  float3 face = float3(cell + max(step, 0));
  float3 crossing = max((face-gridStart)*cellWidth*inv, 0.0);
  crossing = select(crossing, float3(INFINITY), dir == 0);
  float3 stride = cellWidth * abs(inv);
  float density = -log(max(1-w.opacity,0.001))/64;
  float distance = 0;
  bool submerged = false;
  float waterPath = 0;
  float hazeEnd = end-entry;
  float3 normal = select(float3(0), -sign(dir), nearFace == entry);
  while (distance < end-entry && all(cell >= 0) && all(cell < dims) &&
         (w.overlay || trans > 0.01)) {
    // Field overlays need samples even in optically clear air.
    if (skipEmpty && !occupied[blockIndex(cell / blockSize)]) {
      int3 local = cell % blockSize;
      int3 remaining = select(local, blockSize - 1 - local, step > 0);
      // Match the original DDA's floating-point additions so the first
      // occupied cell samples the same position even after several jumps.
      float3 blockExit = crossing;
      #pragma unroll
      for (int n = 0; n < blockSize-1; ++n)
        blockExit += select(float3(0), stride, remaining > n);
      float jump = min(blockExit.x, min(blockExit.y, blockExit.z));
      if (jump >= end-entry) break;
      bool3 exits = blockExit <= jump;
      #pragma unroll
      for (int n = 0; n < blockSize; ++n) {
        bool3 advance = crossing <= jump;
        cell += select(int3(0), step, advance);
        crossing += select(float3(0), stride, advance);
      }
      distance = jump;
      normal = select(float3(0), -sign(dir), exits);
      submerged = false;
      continue;
    }
    float next = min(end-entry, min(crossing.x,min(crossing.y,crossing.z)));
    float begin = distance;
    float length = next-begin;
    float3 pos = start+dir*(begin+0.5*length);
    float3 uv = (pos-lower)/(upper-lower);
    int3 p = cell;
    float3 entryNormal = normal;
    distance = next;
    bool3 crossed = crossing <= next;
    normal = select(float3(0),-sign(dir),crossed);
    cell += select(int3(0),step,crossed);
    crossing += select(float3(0),stride,crossed);
    if (length <= 0) continue;
    int i = at(p);
    if (ground[i] && ground[i] != Water) {
      // The DDA entry face stays constant across the voxel. Filtering
      // at the ray midpoint would mix air with black solid texels.
      float3 n = entryNormal;
      if (dot(n,n) != 1) {
        float3 axes = abs(n*dir);
        int axis = axes.x > axes.y ? 0 : 1;
        if (axes.z > axes[axis]) axis = 2;
        n = 0;
        n[axis] = -sign(dir[axis]);
      }
      int3 outside = p + int3(n);
      float shadow = 1;
      if (all(outside >= 0) && all(outside < dims))
        shadow = volume.read(uint3(outside)).y;
      float skyExposure = 0.76 + 0.24*n.y;
      color += trans * materials[ground[i]].color *
               (diffuse * skyExposure + direct * shadow * saturate(dot(n, sun)));
      hazeEnd = min(hazeEnd,begin);
      trans = 0;
      break;
    }
    if (w.overlay && (ground[i] != Water || w.overlay == 9)) {
      float4 sample;
      if (w.overlay == 9) {
        float t = saturate(liquid[i] / w.maximum);
        float3 endpoint = t < 0.5 ? float3(0.06,0.26,0.9) : float3(0.95,0.12,0.04);
        sample = float4(mix(float3(0.97),endpoint,abs(2*t-1)), 100*saturate(liquid[i]*20));
      } else {
        sample = overlaySample(p,w,field,pressure);
      }
      float alpha = 1-exp(-density*sample.a*length/cellWidth);
      color += trans*alpha*sample.rgb;
      trans *= 1-alpha;
      continue;
    }
    // Intersect the ray interval with the liquid slab at the bottom of
    // this voxel. Only supported pools receive visual height exaggeration.
    float waterStart = next, waterEnd = next;
    if (liquid[i] > 0) {
      int below = at(p-int3(0,1,0));
      bool lakeBelow = liquid[below] >= capacity*fullLevel;
      bool supported = ground[below] || lakeBelow;
      float fill = saturate(liquid[i] * (supported ? w.waterScale : 1.0) / capacity);
      // A film over a full cell belongs to the same lake. Avoid a
      // second interface that would hide the refracted surface below.
      if (lakeBelow && liquid[i] < capacity*0.0001) fill = 0;
      if (fill >= fullLevel) {
        // Reuse exact DDA boundaries instead of recomputing the plane.
        waterStart = begin;
      } else if (fill > 0) {
        float baseY = (float(p.y)-gridStart.y)*cellWidth;
        float hit = clamp((baseY+fill*cellWidth)*inv.y,begin,next);
        if (supported && liquid[i] >= 0.01*capacity) {
          float2 location = gridStart.xz + dir.xz*(hit/cellWidth);
          fill = poolHeight(p,location,liquid,ground,w.waterScale);
          hit = clamp((baseY+fill*cellWidth)*inv.y,begin,next);
        }
        if (dir.y < 0) waterStart = hit;
        else if (dir.y > 0) {
          waterStart = begin;
          waterEnd = hit;
        } else if (baseY+fill*cellWidth > 0) waterStart = begin;
      }
    }
    float wetLength = waterEnd-waterStart;
    float airLength = length-wetLength;
    float3 cloud = volume.sample(linearFilter, uv, level(0)).xyz;
    float alpha = 1-exp(-cloud.x*airLength/cellWidth);
    if (wetLength > 0 || trans < 0.6) hazeEnd = min(hazeEnd,begin);
    float3 lighting = diffuse + direct*phase*cloud.y;
    lighting = mix(lighting,float3(0.28,0.42,0.57)*light,saturate(cloud.z*4));
    if (dir.y <= 0) {
      color += trans*alpha*lighting;
      trans *= 1-alpha;
    }
    if (wetLength > 0) {
      float metres = wetLength * dx/cellWidth;
      // Sample above full lake cells, or in the air of a partially wet cell.
      int3 receiver = p;
      if (ground[i] == Water) receiver.y = min(p.y+1,dims.y-1);
      float shadow = volume.read(uint3(receiver)).y;
      if ((!submerged || waterStart > begin) && entry+waterStart > 0) {
        float3 n = waterStart > begin ? float3(0,1,0) : entryNormal;
        float3 point = (start+dir*waterStart-lower)/cellWidth;
        // Trace a single air-water interface across stacked liquid cells.
        // Thin films and cutaway sides still use the slab integration below.
        if (n.y > 0 && dir.y < 0 && liquid[i] >= 0.01*capacity) {
          color += trans*lakeSurface(point,dir,shadow,sun,diffuse,direct,ground,volume);
          trans = 0;
          break;
        }
        float3 reflected = reflect(dir,n);
        float fresnel = 0.02+0.98*pow(1-saturate(-dot(dir,n)),5.0);
        float3 sky = diffuse*mix(float3(1.8),float3(0.45,1,1.5),
                                    sqrt(saturate(reflected.y)));
        sky += direct*0.35*miePhase(dot(reflected,sun));
        float glint = pow(saturate(dot(reflected,sun)),240.0)*shadow*daylight;
        float reflection = saturate(fresnel+glint*0.7)*smoothstep(0.0,0.03,metres);
        color += trans*reflection*mix(sky,direct,glint);
        trans *= 1-reflection;
      }
      // Beer-Lambert extinction. Shallow water transmits the lake bed.
      if (!submerged || waterStart > begin) waterPath = 0;
      float transmission = exp(-0.12*metres);
      float3 scatter = mix(float3(0.025,0.20,0.36),float3(0.08,0.65,0.73),
                           exp(-0.055*waterPath)*(1-exp(-0.175*metres))*0.12/(0.175*max(1-transmission,1e-6)));
      waterPath += metres;
      color += trans*(1-transmission)*scatter*(diffuse+0.65*direct*shadow);
      trans *= transmission;
    }
    submerged = wetLength > 0 && waterEnd == next;
    if (dir.y > 0) {
      color += trans*alpha*lighting;
      trans *= 1-alpha;
    }
  }
  // Integrate low-altitude haze separately so voxel skipping remains valid.
  // The background sky already includes its own atmospheric path.
  if (!w.overlay && trans < 1 && hazeEnd > 0) {
    float km = hazeEnd * dx / (1000 * cellWidth);
    float mu = dot(dir,sun);
    float forward = miePhase(mu);
    float3 scatter = 0;
    float throughput = 1;
    for (int j=0; j<10; ++j) {
      float3 uv = (start+dir*(hazeEnd*((j+0.5)/10))-lower)/(upper-lower);
      float3 coord = min(uv*0.25,0.25-0.5/float3(dims));
      float lit = volume.sample(linearFilter,coord,level(0)).w;
      float densityAir = exp(-uv.y * dims.y * dx / 1800);
      float opacity = 1-exp(-0.045*densityAir*km/10);
      scatter += throughput*opacity*(1.35*diffuse+direct*lit*(0.3+1.8*forward));
      throughput *= 1-opacity;
    }
    color = color*throughput + (1-trans)*scatter;
  }
  return float4(color / max(1 - trans, 1e-6), 1 - trans);
}
// Compile the overlay path separately to keep its inner loop free of block tests.
template [[host_name("weatherVolume")]] fragment float4 renderWeather<true>(
    WeatherRay, device const Parcel*, constant WeatherParameters&, constant float3&,
    constant float3&, constant float3&, device const float*, device const uchar*,
    device const float2*, device const float*, device const uchar*, texture3d<float>);
template [[host_name("weatherFields")]] fragment float4 renderWeather<false>(
    WeatherRay, device const Parcel*, constant WeatherParameters&, constant float3&,
    constant float3&, constant float3&, device const float*, device const uchar*,
    device const float2*, device const float*, device const uchar*, texture3d<float>);

vertex WeatherRay sliceVertex(uint id [[vertex_id]]) {
  const float2 corners[] = {{-1, -1}, {3, -1}, {-1, 3}};
  float2 p = corners[id];
  return {float4(p, 0, 1), float3(p * 0.5 + 0.5, 0)};
}

// Column integrals at unit Boussinesq reference density. 1 kg/m2 = 1 mm.
kernel void
measureWeather(device const Parcel *field [[buffer(0)]], device const uchar *ground [[buffer(2)]],
               device const float *div [[buffer(6)]], device const float2 *budget [[buffer(7)]],
    device const float* liquid [[buffer(12)]], device const float* remainder [[buffer(16)]],
               device float4 *totals [[buffer(8)]], uint2 tid [[thread_position_in_grid]]) {
  float4 water = 0, errors = 0;
  float fraction = 0;
  for (int y = 0; y < dims.y; y++) {
    int3 p = int3(tid.x, y, tid.y);
    int i = at(p);
    float whole = floor(liquid[i]);
    fraction += liquid[i] - whole + remainder[i];
    errors.w += whole;
    if (ground[i]) continue;
    float3 q = field[i].water.yzw;
    water += float4(dx * (q.x + q.y + q.z), budget[i], dx * q.y);
    float after = divergenceAt(field, p);
    errors.xyz += float3(div[i] * div[i], after * after, 1);
  }
  int index = 2 * (tid.x + tid.y * dims.x);
  totals[index] = water;
  totals[index + 1] = errors;
  // Track the deepest portions of both lake beds.
  int floorCell = at(int3(tid.x, 1, tid.y));
  totals[2 * CellsAcross * CellsAcross + index / 2] =
      float4((ground[floorCell] == Air || ground[floorCell] == Water) ? errors.w : 0, (ground[floorCell] == Air || ground[floorCell] == Water) ? 1.0 : 0.0, fraction, 0);
}

kernel void shiftDye(device const float *source [[buffer(0)]], device float *dest [[buffer(1)]],
                     constant int &reset [[buffer(2)]], uint2 p [[thread_position_in_grid]]) {
  dest[p.y * 256 + p.x] = reset ? float(distance(float2(p), float2(64, 64)) < 20)
                                : source[p.y * 256 + ((p.x + 255) % 256)];
}
fragment float4 dyeDisplay(WeatherRay in [[stage_in]], device const float *dye [[buffer(0)]]) {
  uint2 p = min(uint2(in.ray.xy * float2(256, 128)), uint2(255, 127));
  return float4(mix(float3(0.06, 0.1, 0.15), float3(0.1, 0.85, 0.88), dye[p.x + 256 * p.y]), 1);
}

// Two-level pressure correction. Coarse RHS is the fine residual scaled by (2h/h)^2.
int coarseIndex(int3 p) { return (p.x & 63) + 64 * (clamp(p.y, 0, 31) + 32 * (p.z & 63)); }
kernel void restrictResidual(device const uchar *ground [[buffer(2)]],
                             device const float *pressure [[buffer(4)]],
                             device const float *div [[buffer(6)]],
                             device float2 *rhs [[buffer(9)]],
                             device float *correction [[buffer(10)]],
                             uint3 tid [[thread_position_in_grid]]) {
  float residual = 0, count = 0;
  for (int k = 0; k < 8; ++k) {
    int3 p = int3(tid) * 2 + int3(k & 1, (k >> 1) & 1, k >> 2);
    int i = at(p);
    if (ground[i])
      continue;
    residual += dx * dx / dt * div[i];
    for (int axis = 0; axis < 3; axis++) {
      int3 d = 0;
      d[axis] = 1;
      int l = at(p - d), r = at(p + d);
      if (!ground[l])
        residual += pressure[i] - pressure[l];
      if (!ground[r])
        residual += pressure[i] - pressure[r];
    }
    count += 1;
  }
  int j = coarseIndex(int3(tid));
  rhs[j] = float2(4 * residual / max(count, 1.0), count);
  correction[j] = 0;
}
kernel void relaxCoarse(device const float2 *rhs [[buffer(9)]],
                        device const float *correction [[buffer(10)]],
                        device float *next [[buffer(11)]], uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = coarseIndex(p);
  float sum = 0;
  for (int axis = 0; axis < 3; axis++) {
    int3 d = 0;
    d[axis] = 1;
    int l = coarseIndex(p - d), r = coarseIndex(p + d);
    sum += (rhs[l].y > 0 ? correction[l] : correction[i]) +
           (rhs[r].y > 0 ? correction[r] : correction[i]);
  }
  next[i] = rhs[i].y > 0 ? (sum - rhs[i].x) / 6 : 0;
}
kernel void applyCorrection(device const uchar *ground [[buffer(2)]],
                            device float *pressure [[buffer(4)]],
                            device const float2 *rhs [[buffer(9)]],
                            device const float *correction [[buffer(10)]],
                            uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  if (ground[i])
    return;
  float3 pos = float3(p) * 0.5 - 0.25;
  float sum = 0, weight = 0;
  for (int k = 0; k < 8; ++k) {
    int3 corner = int3(k & 1, (k >> 1) & 1, k >> 2);
    int n = coarseIndex(int3(floor(pos)) + corner);
    if (rhs[n].y == 0)
      continue;
    float3 f = select(1 - fract(pos), fract(pos), corner > 0);
    float factor = f.x * f.y * f.z;
    sum += factor * correction[n];
    weight += factor;
  }
  pressure[i] += 0.8 * sum / max(weight, 0.001);
}

// Sparse direction glyphs supplement the full-resolution speed field.
vertex float4 windVector(uint id [[vertex_id]], constant float3* corners [[buffer(0)]],
                         constant float4x4& vp [[buffer(1)]],
                         device const Parcel* field [[buffer(2)]],
                         device const uchar* terrain [[buffer(3)]]) {
  uint index = id/6;
  int3 p = int3(index%8, (index/8)%4, index/32)*16+8;
  float3 wind = centered(field,p);
  if (terrain[at(p)] || length(wind)<0.05) return float4(2,2,2,1);
  float3 forward = normalize(wind);
  float3 side = normalize(cross(forward,abs(forward.y)<0.9 ? float3(0,1,0) : float3(1,0,0)));
  constexpr float2 points[] = {{-4,0},{4,0},{4,0},{1.5,1.4},{4,0},{1.5,-1.4}};
  float2 offset = points[id%6];
  float3 pos = float3(p)+0.5+forward*offset.x+side*offset.y;
  return vp*float4(mix(corners[0],corners[7],pos/float3(dims)),1);
}
