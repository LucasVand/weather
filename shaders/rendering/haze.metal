float3 integrateHaze(float3 start, float3 dir, float hazeEnd, float cellWidth, float3 lower,
                     float3 upper, float3 sun, float3 diffuse, float3 direct,
                     texture3d<float> volume, float3 color, float trans) {
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
  float km = hazeEnd * dx / (1000 * cellWidth);
  float mu = dot(dir, sun);
  float forward = miePhase(mu);
  float3 scatter = 0;
  float throughput = 1;
  for (int j = 0; j < 10; ++j) {
    float3 uv = (start + dir * (hazeEnd * ((j + 0.5) / 10)) - lower) / (upper - lower);
    float lit = volume.sample(linearFilter, uv, level(0)).y;
    float densityAir = exp(-uv.y * dims.y * dx / 1800);
    float opacity = 1 - exp(-0.045 * densityAir * km / 10);
    scatter += throughput * opacity * (1.35 * diffuse + direct * lit * (0.3 + 1.8 * forward));
    throughput *= 1 - opacity;
  }
  color = color * throughput + (1 - trans) * scatter;
  return color;
}
