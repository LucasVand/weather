struct Vertex {
  float4 position [[position]];
  float3 ray;
};

vertex Vertex skyVertex(uint id [[vertex_id]], constant float3x3& rayBasis [[buffer(0)]]) {
  const float2 corners[] = {{-1, -1}, {3, -1}, {-1, 3}};
  float2 p = corners[id];
  return {float4(p, 0, 1), rayBasis * float3(p, 1)};
}

// Integrate single scattering to the top of the atmosphere, in kilometres.
// The integrand depends only on altitude angle and alignment with the sun.
// Quadratic coordinates concentrate samples near the horizon and the sun.
kernel void buildSkyLut(texture2d<half, access::write> lut [[texture(0)]],
                        constant float& hour [[buffer(0)]], uint2 tid [[thread_position_in_grid]]) {
  float2 uv = float2(tid) / float2(lut.get_width() - 1, lut.get_height() - 1);
  float mu = 1 - 2 * uv.x * uv.x;
  float up = uv.y * uv.y;
  float3 sun = sunshine(hour);
  float r = planet + 0.3;
  float top = planet + 80;
  float extent = sqrt(r * r * up * up + (top - r) * (top + r)) - r * up;
  float phaseR = 3 * (1 + mu * mu) / (16 * M_PI_F);
  float phaseM = miePhase(mu);
  float2 column = 0;
  float3 radiance = 0;
  constexpr int samples = 14;
  for (int i = 0; i < samples; ++i) {
    float ds = extent * (2 * i + 1) / (samples * samples);
    float t = extent * i * i / (samples * samples) + 0.5 * ds;
    float radius = sqrt(r * r + t * (t + 2 * r * up));
    float h = radius - planet;
    float2 layer = ds * exp(-h / float2(8, 1.2));
    float3 incident = solarTransmission(h, (r * sun.y + t * mu) / radius);
    float3 transmission = exp(-extinctionAt(column + 0.5 * layer));
    radiance +=
        transmission * incident * (phaseR * molecular * layer.x + phaseM * aerosol * layer.y);
    column += layer;
  }
  float3 night = float3(0.002, 0.004, 0.012) * (1 - 0.75 * up);
  float3 diffuse = float3(0.012, 0.036, 0.095) * smoothstep(-0.17, 0.04, sun.y);
  // Approximate indirect twilight after the direct beam passes below the horizon.
  diffuse += float3(0.32, 0.065, 0.012) * exp(-abs(sun.y + 0.035) * 25 - up * 9) *
             (0.12 + 0.88 * pow(saturate(mu), 4.0));
  float3 sky = sqrt(1 - exp(-12 * radiance - night - diffuse));
  lut.write(half4(half3(sky), 1), tid);
}

fragment float4 skyFragment(Vertex in [[stage_in]], constant float& hour [[buffer(0)]],
                            texture2d<half> lut [[texture(0)]]) {
  float3 ray = normalize(in.ray);
  float3 sun = sunshine(hour);
  float2 uv = sqrt(saturate(float2(0.5 - 0.5 * dot(ray, sun), ray.y)));
  float2 size = float2(lut.get_width(), lut.get_height());
  constexpr sampler linearFilter(coord::normalized, address::clamp_to_edge, filter::linear);
  float3 sky = float3(lut.sample(linearFilter, (uv * (size - 1) + 0.5) / size).rgb);
  // Evaluate the small solar disc at display resolution.
  float angle = length(ray - sun);
  float aa = max(fwidth(angle), 0.0001);
  float disc = 1 - smoothstep(0.00465 - aa, 0.00465 + aa, angle);
  sky =
      mix(sky, max(sky, float3(1, 0.99, 0.92) * sqrt(saturate(50 * solarTransmission(0.3, sun.y)))),
          disc * smoothstep(-0.005, 0.005, sun.y));
  float3 below =
      ambientSky(sun.y) * mix(float3(0.45), float3(1.2, 1.36, 1.5), smoothstep(-0.13, 0.3, sun.y));
  return float4(mix(sky, below, smoothstep(0.0, 0.38, -ray.y)), 1);
}
