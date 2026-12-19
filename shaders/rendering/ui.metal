// Dear ImGui's default ImDrawVert layout.
struct UiInput {
  packed_float2 position, uv;
  uchar4 color;
};
struct UiVertex {
  float4 position [[position]];
  float2 uv;
  float4 color;
};

vertex UiVertex uiVertex(uint id [[vertex_id]], device const UiInput* vertices [[buffer(0)]],
                         constant float2& size [[buffer(1)]]) {
  UiInput v = vertices[id];
  float2 clip = float2(v.position) / size * float2(2, -2) + float2(-1, 1);
  return {float4(clip, 0, 1), v.uv, float4(v.color) / 255};
}

fragment float4 uiFragment(UiVertex v [[stage_in]], texture2d<float> atlas [[texture(0)]]) {
  constexpr sampler linearFilter(filter::linear);
  return v.color * atlas.sample(linearFilter, v.uv);
}
