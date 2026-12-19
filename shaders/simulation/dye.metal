kernel void shiftDye(device const float* source [[buffer(0)]], device float* dest [[buffer(1)]],
                     constant int& reset [[buffer(2)]], uint2 p [[thread_position_in_grid]]) {
  dest[p.y * 256 + p.x] = reset ? float(distance(float2(p), float2(64, 64)) < 20)
                                : source[p.y * 256 + ((p.x + 255) % 256)];
}
fragment float4 dyeDisplay(WeatherRay in [[stage_in]], device const float* dye [[buffer(0)]]) {
  uint2 p = min(uint2(in.ray.xy * float2(256, 128)), uint2(255, 127));
  return float4(mix(float3(0.06, 0.1, 0.15), float3(0.1, 0.85, 0.88), dye[p.x + 256 * p.y]), 1);
}
