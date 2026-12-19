// Ignore solid interpolation donors and normalize the remaining weights.
Parcel sampleAir(device const Parcel* field, device const uchar* ground, float3 pos,
                 int3 destination, bool checkTerrain) {
  int3 base = int3(floor(pos));
  float3 f = fract(pos);
  Parcel sum = {};
  float weight = 0;
  for (int k = 0; k < 8; ++k) {
    int3 corner = int3(k & 1, (k >> 1) & 1, k >> 2);
    int3 donor = base + corner;
    int i = at(donor);
    if (checkTerrain && ground[i])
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
  return Parcel{sum.flow / weight, 0, sum.water / weight};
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

float3 transportWater(device const Parcel* field, int3 p) {
  int i = at(p);
  float3 q = field[i].water.yzw;
  float3 incoming = 0;
  float outgoing = 0;
  for (int axis = 0; axis < 3; ++axis) {
    int3 d = 0;
    d[axis] = 1;
    int l = at(p - d), r = at(p + d);
    float left = field[l].flow[axis], right = field[i].flow[axis];
    incoming += max(left, 0.0) * field[l].outflow * field[l].water.yzw;
    incoming += max(-right, 0.0) * field[r].outflow * field[r].water.yzw;
    outgoing += max(right, 0.0) + max(-left, 0.0);
  }
  return q * max(0.0, 1 - outgoing * field[i].outflow) + incoming;
}

kernel void transport(device float* surface [[buffer(BufferSurfaceTemperature)]],
                      texture3d<float, access::read> volume [[texture(0)]],
                      device const AirLayer* layers [[buffer(BufferLayers)]],
                      device const uchar* walls [[buffer(BufferWalls)]],
                      device const Parcel* old [[buffer(BufferInput)]],
                      device Parcel* out [[buffer(BufferOutput)]],
                      device const uchar* ground [[buffer(BufferTerrain)]],
                      constant WeatherParameters& w [[buffer(BufferParameters)]],
                      device float2* budget [[buffer(BufferWaterBudget)]],
                      device const float* liquid [[buffer(BufferLiquid)]],
                      device float* remainder [[buffer(BufferRemainder)]],
                      uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  uchar mask = walls[i];
  if (mask & SolidCell) {
    out[i] = Parcel{};
    return;
  }
  float3 speed = centered(old, p);
  float3 departure = float3(p) - speed * (dt / dx);
  // Projection can exceed the usual velocity cap. Long backtraces and
  // terrain-adjacent cells always use full donor rejection.
  bool interior = (mask & OpenAir) && all(abs(speed) < dx / dt);
  // Keep each SIMD group on one interpolation path. Open air still uses
  // all eight samples, cooling, conservative transport and saturation checks.
  Parcel a = sampleAir(old, ground, departure, p, !simd_all(interior));
  a.water.yzw = transportWater(old, p);
  AirLayer layer = layers[p.y];
  if ((mask & FloorWall) || liquid[i] > 0) {
    int bed = at(p - int3(0, 1, 0));
    uchar below = ground[bed];
    int source = below == Water && liquid[i] == 0 ? bed : i;
    bool covered = p.y + 1 < dims.y && liquid[at(p + int3(0, 1, 0))] > 0;
    float skin = surface[i];
    // Modulate the exchange rate, keeping opposite energy transfers paired.
    float gust = w.turbulence > 0 ? 1 + 0.3 * w.turbulence * thermalPattern(p, w) : 1;
    float evaporated = surfaceExchange(a.water, skin, layer, below, liquid[source],
                                       covered, gust * max(1.0, length(speed.xz)), volume.read(tid).y, w);
    surface[i] = skin;
    remainder[source] -= evaporated;
    budget[i].x += evaporated;
  }
  // Approximate net longwave loss in K/day. Exposed cloud tops cool
  // faster than clear air or the shielded interior of an optically thick deck.
  float cloud = saturate(a.water.z * 2500);
  float exposed = 0;
  if (cloud > 0) {
    float above = p.y + 1 < dims.y ? old[i + CellsAcross].water.z : 0;
    exposed = cloud * exp(-5000 * above);
  }
  a.water.x -= w.cooling * (1.5 + 18 * exposed) * (dt / 86400);
  equilibrate(a.water, layer.pressure);
  float rain = max(0.0, a.water.z - w.threshold) * saturate(dt * w.conversion);
  a.water.z -= rain;
  a.water.w += rain;
  // Meteorological bearing (from), clockwise from +Z north. Relax over
  // three minutes so terrain can redirect the wind before it reaches full speed.
  float2 target = windVector(w.wind, w.windFrom);
  if (w.shearHeight > 0)
    target = mix(target, windVector(w.upperWind, w.upperFrom),
                 saturate((p.y + 0.5) * dx / w.shearHeight));
  if (w.convergence > 0 && (p.y + 0.5) * dx < w.convergenceDepth)
    target += convergingWind(p, w);
  a.flow.xz += (target - a.flow.xz) * (1 - exp(-dt / 180.0));
  // Virtual-temperature buoyancy relative to the undisturbed moist profile.
  float referenceVapour = layer.referenceVapour;
  float buoyancy = (a.water.x - layer.temperature) / layer.temperature +
                   0.61 * (a.water.y - referenceVapour);
  a.flow.y += 9.81 * dt * (buoyancy - a.water.z - a.water.w);
  a.flow.xyz = clamp(a.flow.xyz, -35.0, 35.0);
  if (mask & EastWall)
    a.flow.x = 0;
  if (p.y == CellsHigh - 1 || (mask & CeilingWall))
    a.flow.y = 0;
  if (w.flat || (mask & PositiveZWall))
    a.flow.z = 0;
  out[i] = a;
}
