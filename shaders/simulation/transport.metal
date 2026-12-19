// Ignore solid interpolation donors and normalize the remaining weights.
Parcel sampleAir(device const Parcel* field, device const uchar* ground, float3 pos,
                 int3 destination) {
  int3 base = int3(floor(pos));
  float3 f = fract(pos);
  Parcel sum = {float3(0), float4(0)};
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

void equilibrate(thread float4& air, float pressure) {
  float deficit = saturationAtPressure(air.x, pressure) - air.y;
  if (deficit >= 0 && air.z + air.w == 0)
    return;
  float lo = -min(air.z + air.w, max(deficit, 0.0));
  float hi = min(air.y, max(-deficit, 0.0));
  for (int k = 0; k < 12; k++) {
    float mid = 0.5 * (lo + hi);
    if (air.y - mid > saturationAtPressure(air.x + latent * mid, pressure))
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
kernel void moistureOutflow(device const Parcel* field [[buffer(BufferInput)]],
                            device const uchar* ground [[buffer(BufferTerrain)]],
                            device float* scale [[buffer(BufferOutflowScale)]],
                            uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  float3 positive = field[i].flow.xyz;
  float3 negative = 2 * centered(field, p) - positive;
  float outgoing = dot(max(positive, 0.0) + max(-negative, 0.0), float3(dt / dx));
  scale[i] = ground[i] ? 0 : (dt / dx) / max(1.0, outgoing);
}

float3 transportWater(device const Parcel* field, device const float* scale, int3 p) {
  int i = at(p);
  float3 q = field[i].water.yzw;
  float3 incoming = 0;
  float outgoing = 0;
  for (int axis = 0; axis < 3; ++axis) {
    int3 d = 0;
    d[axis] = 1;
    int l = at(p - d), r = at(p + d);
    float left = field[l].flow[axis], right = field[i].flow[axis];
    incoming += max(left, 0.0) * scale[l] * field[l].water.yzw;
    incoming += max(-right, 0.0) * scale[r] * field[r].water.yzw;
    outgoing += max(right, 0.0) + max(-left, 0.0);
  }
  return q * max(0.0, 1 - outgoing * scale[i]) + incoming;
}

kernel void transport(device const AirLayer* layers [[buffer(BufferLayers)]],
                      device const uchar* walls [[buffer(BufferWalls)]],
                      device const Parcel* old [[buffer(BufferInput)]],
                      device Parcel* out [[buffer(BufferOutput)]],
                      device const uchar* ground [[buffer(BufferTerrain)]],
                      constant WeatherParameters& w [[buffer(BufferParameters)]],
                      device float2* budget [[buffer(BufferWaterBudget)]],
                      device const float* liquid [[buffer(BufferLiquid)]],
                      device float* remainder [[buffer(BufferRemainder)]],
                      device const float* scale [[buffer(BufferOutflowScale)]],
                      uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  if (ground[i]) {
    out[i] = Parcel{float3(0), float4(0)};
    return;
  }
  float3 speed = centered(old, p);
  float3 departure = float3(p) - speed * (dt / dx);
  Parcel a = sampleAir(old, ground, departure, p);
  a.water.yzw = transportWater(old, scale, p);
  AirLayer layer = layers[p.y];
  int bed = at(p - int3(0, 1, 0));
  uchar below = ground[bed];
  int sourceCell = below == Water && liquid[i] == 0 ? bed : i;
  if (below || liquid[i] > 0) {
    // Sunlit meadow between the western lake and the high pass.
    const int2 meadow = int2(51 * CellsAcross / 128, 39 * CellsAcross / 128);
    float2 offset = float2(p.x - meadow.x, w.flat ? 0 : p.z - meadow.y);
    float patch = exp(-dot(offset, offset) / 80);
    float sun = max(0.0, sunshine(w.hour).y);
    float wet = saturate(liquid[sourceCell] / 0.5);
    if (below) {
      float heating = mix(patch + 0.04, 0.025, wet * (1 - patch));
      a.water.x += w.heat * dt * sun * heating;
    }
    // Bulk moisture transfer falls to zero as surface air saturates.
    // At 30 mg/kg/s the exchange timescale is about 330 s.
    float deficit = max(saturationAtPressure(a.water.x, layer.pressure) - a.water.y, 0.0);
    float exchange = w.moisture * sun * max(patch, wet) / 0.01;
    bool covered = p.y + 1 < dims.y && liquid[at(p + int3(0, 1, 0))] > 0;
    float evaporated =
        covered ? 0 : min(liquid[sourceCell], dx * deficit * (1 - exp(-exchange * dt)));
    remainder[sourceCell] -= evaporated;
    float source = evaporated / dx;
    a.water.y += source;
    budget[i].x += source * dx;
  }
  equilibrate(a.water, layer.pressure);
  float rain = max(0.0, a.water.z - w.threshold) * saturate(dt * w.conversion);
  a.water.z -= rain;
  a.water.w += rain;
  a.flow.x += (w.wind - a.flow.x) * 0.003;
  // Virtual-temperature buoyancy relative to the undisturbed moist profile.
  float referenceVapour = w.humidity * layer.saturation;
  float buoyancy = (a.water.x - layer.temperature) / layer.temperature +
                   0.61 * (a.water.y - referenceVapour);
  a.flow.y += 9.81 * dt * (buoyancy - a.water.z - a.water.w);
  a.flow.xyz = clamp(a.flow.xyz, -35.0, 35.0);
  if (walls[i] & EastWall)
    a.flow.x = 0;
  if (p.y == CellsHigh - 1 || (walls[i] & CeilingWall))
    a.flow.y = 0;
  if (w.flat || (walls[i] & PositiveZWall))
    a.flow.z = 0;
  out[i] = a;
}
