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

#include "sun.metal"

// Integrate single scattering to the top of the atmosphere, in kilometres.
fragment float4 skyFragment(Vertex in [[stage_in]], constant float& hour [[buffer(0)]]) {
    float3 ray = normalize(in.ray);
    float3 sun = sunshine(hour);
    float mu = clamp(dot(ray,sun), -1.0, 1.0);
    float up = max(ray.y, 0.0);
    float r = planet + 0.3;
    float top = planet + 80;
    float extent = sqrt(r*r*up*up + (top-r)*(top+r)) - r*up;
    float phaseR = 3*(1+mu*mu)/(16*M_PI_F);
    float phaseM = miePhase(mu);
    float2 column = 0;
    float3 radiance = 0;
    constexpr int samples = 14;
    for (int i=0; i<samples; ++i) {
        float ds = extent*(2*i+1)/(samples*samples);
        float t = extent*i*i/(samples*samples) + 0.5*ds;
        float radius = sqrt(r*r + t*(t+2*r*up));
        float h = radius - planet;
        float2 layer = ds * exp(-h/float2(8,1.2));
        float3 incident = solarTransmission(h,(r*sun.y+t*mu)/radius);
        float3 transmission = exp(-extinctionAt(column+0.5*layer));
        radiance += transmission*incident*(phaseR*molecular*layer.x + phaseM*aerosol*layer.y);
        column += layer;
    }
    float3 night = float3(0.002,0.004,0.012)*(1-0.75*up);
    float3 diffuse = float3(0.012,0.036,0.095)*smoothstep(-0.17,0.04,sun.y);
    // Approximate indirect twilight after the direct beam passes below the horizon.
    diffuse += float3(0.32,0.065,0.012)*exp(-abs(sun.y+0.035)*25-up*9)
             * (0.12+0.88*pow(saturate(mu),4.0));
    float3 sky = sqrt(1-exp(-12*radiance-night-diffuse));
    float angle = length(ray-sun);
    float aa = max(fwidth(angle),0.0001);
    float disc = 1-smoothstep(0.00465-aa,0.00465+aa,angle);
    sky = mix(sky, max(sky,float3(1,0.99,0.92)*sqrt(saturate(50*solarTransmission(0.3,sun.y)))),
              disc*smoothstep(-0.005,0.005,sun.y));
    float3 below = ambientSky(sun.y)*mix(float3(0.45),float3(1.2,1.36,1.5),smoothstep(-0.13,0.3,sun.y));
    return float4(mix(sky,below,smoothstep(0.0,0.38,-ray.y)),1);
}

#include "../src/weather_parameters.h"

vertex float4 boundsVertex(uint id [[vertex_id]],
                           constant float3* corners [[buffer(0)]],
                           constant float4x4& viewProjection [[buffer(1)]]) {
    constexpr uint edges[] = {0,1, 2,3, 4,5, 6,7,
                              0,2, 1,3, 4,6, 5,7,
                              0,4, 1,5, 2,6, 3,7};
    if (id < 24) return viewProjection * float4(corners[edges[id]], 1);

    // Each axis has four parallel edges. Mark whole km from the minimum corner.
    uint tick = (id - 24) / 2;
    constexpr uint horizontal = CellsAcross / CellsPerKm;
    constexpr uint vertical = CellsHigh / CellsPerKm;
    uint axis = tick < 4*horizontal ? 0 : (tick < 4*(horizontal+vertical) ? 1 : 2);
    uint count = axis == 1 ? vertical : horizontal;
    uint offset = axis == 0 ? 0 : (axis == 1 ? 4*horizontal : 4*(horizontal+vertical));
    uint edge = axis*4 + (tick-offset)/count;
    uint km = (tick-offset)%count + 1;
    float3 start = corners[edges[2*edge]];
    float3 end = corners[edges[2*edge+1]];
    float cells = axis == 1 ? CellsHigh : CellsAcross;
    float3 position = mix(start, end, float(km*CellsPerKm)/cells);
    float3 outward = sign(start - (corners[0]+corners[7])*0.5);
    outward[axis] = 0;
    float cellWidth = (end[axis]-start[axis])/cells;
    if (id & 1) position += outward * cellWidth * (km%5 == 0 ? 2.0 : 1.0);
    return viewProjection * float4(position,1);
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

// Dear ImGui's default ImDrawVert layout.
struct UiInput { packed_float2 position, uv; uchar4 color; };
struct UiVertex { float4 position [[position]]; float2 uv; float4 color; };

vertex UiVertex uiVertex(uint id [[vertex_id]], device const UiInput* vertices [[buffer(0)]],
                         constant float2& size [[buffer(1)]]) {
    UiInput v = vertices[id];
    float2 clip = float2(v.position) / size * float2(2,-2) + float2(-1,1);
    return {float4(clip,0,1), v.uv, float4(v.color)/255};
}

fragment float4 uiFragment(UiVertex v [[stage_in]], texture2d<float> atlas [[texture(0)]]) {
    constexpr sampler linearFilter(filter::linear);
    return v.color * atlas.sample(linearFilter, v.uv);
}
