#include <metal_stdlib>
using namespace metal;

struct Vertex {
    float4 position [[position]];
    float3 ray;
};

vertex Vertex skyVertex(uint id [[vertex_id]], constant float3x3& rayBasis [[buffer(0)]]) {
    const float2 corners[] = { {-1,-1}, {3,-1}, {-1,3} };
    float2 p = corners[id];
    return {float4(p, 0, 1), rayBasis * float3(p, 1)};
}

fragment float4 skyFragment(Vertex in [[stage_in]]) {
    float3 ray = normalize(in.ray);
    float3 horizon = float3(0.83, 0.89, 0.92);
    float3 sky = mix(horizon, float3(0.14, 0.40, 0.70), sqrt(saturate(ray.y)));
    sky = mix(sky, float3(0.40, 0.54, 0.60), smoothstep(0.0, 0.65, -ray.y));

    const float3 sunDirection = normalize(float3(-0.42, 0.10, -0.90));
    float alignment = saturate(dot(ray, sunDirection));
    sky = mix(sky, float3(1.0, 0.83, 0.60), 0.55 * pow(alignment, 20.0));
    float angularDistance = length(ray - sunDirection);
    float feather = max(fwidth(angularDistance), 0.0001);
    float disc = 1.0 - smoothstep(0.009 - feather, 0.009 + feather, angularDistance);
    return float4(mix(sky, float3(1.0, 0.97, 0.85), disc), 1);
}

vertex float4 boundsVertex(uint id [[vertex_id]],
                           constant float3* corners [[buffer(0)]],
                           constant float4x4& viewProjection [[buffer(1)]]) {
    constexpr uint edges[] = {0,1, 2,3, 4,5, 6,7,
                              0,2, 1,3, 4,6, 5,7,
                              0,4, 1,5, 2,6, 3,7};
    return viewProjection * float4(corners[edges[id]], 1);
}

fragment float4 boundsFragment() {
    return float4(0.06, 0.13, 0.19, 1);
}

struct GridVertex {
    float4 position [[position]];
    float opacity;
};

// Each line spans an entire row of shared cell edges.
vertex GridVertex gridVertex(uint id [[vertex_id]],
                             constant float3* corners [[buffer(0)]],
                             constant float4x4& viewProjection [[buffer(1)]],
                             constant uint3& size [[buffer(2)]]) {
    uint line = id / 2;
    uint xLines = (size.y + 1) * (size.z + 1);
    uint yLines = (size.z + 1) * (size.x + 1);
    uint axis = 0;
    if (line >= xLines) {
        line -= xLines;
        axis = 1;
        if (line >= yLines) {
            line -= yLines;
            axis = 2;
        }
    }
    uint u = (axis + 1) % 3, v = (axis + 2) % 3;
    uint i = line % (size[u] + 1), j = line / (size[u] + 1);
    float3 uvw;
    uvw[axis] = float(id & 1);
    uvw[u] = float(i) / size[u];
    uvw[v] = float(j) / size[v];
    bool surface = i == 0 || j == 0 || i == size[u] || j == size[v];
    float3 position = mix(corners[0], corners[7], uvw);
    return {viewProjection * float4(position, 1), surface ? 0.20 : 0.008};
}

fragment float4 gridFragment(GridVertex in [[stage_in]]) {
    return float4(0.06, 0.13, 0.19, in.opacity);
}
