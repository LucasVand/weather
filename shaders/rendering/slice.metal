float4 renderSlice(WeatherRay in, constant WeatherParameters& w, device const Parcel* field,
                   device const float* pressure, device const uchar* ground,
                   device const float2* budget) {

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
