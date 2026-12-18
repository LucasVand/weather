#include <metal_stdlib>
using namespace metal;

// State is (density, x momentum, y momentum, z momentum), in scaled units.
// Isothermal Euler closure: p = rho * c^2 with sound speed c = 1.
uint cellIndex(uint3 p, uint3 size) {
    return p.x + size.x * (p.y + size.y * p.z);
}

// One byte per voxel, shared across both air state buffers.
enum TerrainID : uchar { Air, Soil, Grass, Rock, Water, Sand, Forest, Snow };
struct Material {
    bool solid;
    float3 color;
};
constant Material materials[] = {
    {false, float3(0)},
    {true, float3(0.51, 0.35, 0.23)},
    {true, float3(0.43, 0.63, 0.30)},
    {true, float3(0.48, 0.49, 0.50)},
    {true, float3(0.13, 0.48, 0.72)},
    {true, float3(0.86, 0.74, 0.49)},
    {true, float3(0.12, 0.36, 0.24)},
    {true, float3(0.95, 0.98, 1.0)}
};

#include "terrain.metal"

kernel void buildTerrain(device uchar* terrain [[buffer(0)]],
                         constant uint3& size [[buffer(1)]],
                         uint3 p [[thread_position_in_grid]]) {
    float2 point = float2(p.xz) + 0.5;
    int height = surfaceHeight(point);
    uchar id = terrainMaterial(point, height, height-int(p.y));
    terrain[cellIndex(p, size)] = id;
}

kernel void seedAir(device float4* state, constant uint3& size [[buffer(1)]],
                    device const uchar* terrain [[buffer(4)]],
                    constant float& amplitude [[buffer(2)]],
                    uint3 p [[thread_position_in_grid]]) {
    float3 offset = float3(p) + 0.5 - float3(size) * 0.5;
    float pulse = amplitude * exp(-dot(offset, offset) / 96.0);
    uint index = cellIndex(p, size);
    state[index] = materials[terrain[index]].solid ? float4(0) : float4(1 + pulse, 0, 0, 0);
}

float4 faceFlux(float4 left, float4 right, uint axis) {
    uint normal = axis + 1;
    float ul = left[normal] / left.x, ur = right[normal] / right.x;
    float4 flux = left * ul + right * ur;
    flux[normal] += left.x + right.x;
    float speed = 1.0 + max(abs(ul), abs(ur));
    return 0.5 * (flux - speed * (right - left));
}

kernel void advanceAir(device const float4* state [[buffer(0)]],
                       device float4* next [[buffer(1)]],
                       constant uint3& size [[buffer(2)]],
                       device const uchar* terrain [[buffer(4)]],
                       constant float3& dtOverSpacing [[buffer(3)]],
                       uint3 p [[thread_position_in_grid]]) {
    uint index = cellIndex(p, size);
    if (materials[terrain[index]].solid) {
        next[index] = float4(0);
        return;
    }
    float4 center = state[index], result = center;
    for (uint axis = 0; axis < 3; ++axis) {
        uint3 lo = p, hi = p;
        lo[axis] = p[axis] == 0 ? size[axis]-1 : p[axis]-1;
        hi[axis] = p[axis]+1 == size[axis] ? 0 : p[axis]+1;
        uint l = cellIndex(lo, size), r = cellIndex(hi, size);
        // A mirrored ghost state cancels mass flux through each solid face.
        float4 mirror = center;
        mirror[axis + 1] *= -1;
        bool wallLo = (axis == 1 && p.y == 0) || materials[terrain[l]].solid;
        bool wallHi = (axis == 1 && p.y + 1 == size.y) || materials[terrain[r]].solid;
        float4 left = wallLo ? mirror : state[l];
        float4 right = wallHi ? mirror : state[r];
        result -= dtOverSpacing[axis] * (faceFlux(center, right, axis) -
                                         faceFlux(left, center, axis));
    }
    next[index] = result;
}

// skyVertex supplies a world-space ray for each pixel.
struct VolumeRay {
    float4 position [[position]];
    float3 ray;
};

fragment float4 pressureVolume(VolumeRay in [[stage_in]],
                               device const float4* state [[buffer(0)]],
                               constant uint3& size [[buffer(1)]],
                               constant float3& eye [[buffer(2)]],
                               constant float3& lower [[buffer(3)]],
                               constant float3& upper [[buffer(4)]],
                               constant float& gain [[buffer(5)]],
                               device const uchar* terrain [[buffer(6)]]) {
    float3 dir = normalize(in.ray);
    float3 inv = copysign(1.0 / max(abs(dir), float3(1e-10)), dir);
    float3 a = (lower - eye) * inv, b = (upper - eye) * inv;
    float3 nearFace = min(a, b), farFace = max(a, b);
    float entry = max(0.0, max(nearFace.x, max(nearFace.y, nearFace.z)));
    float exit = min(farFace.x, min(farFace.y, farFace.z));
    if (exit <= entry) discard_fragment();

    // Walk voxel faces so thin intersections also contribute to the picture.
    float3 spacing = (upper - lower) / float3(size);
    float3 start = clamp((eye + dir * entry - lower) / spacing, 0.0, float3(size));
    int3 cell = clamp(int3(floor(start)), 0, int3(size) - 1);
    int3 step = select(int3(-1), int3(1), dir >= 0);
    float3 face = float3(cell + max(step, 0));
    float3 crossing = max((face - start) * spacing * inv, 0.0);
    crossing = select(crossing, float3(INFINITY), dir == 0);
    float3 stride = spacing * abs(inv);
    float lengthInside = exit - entry;
    float traveled = 0;
    float2 signal = 0;
    float3 surface = 0;
    bool hit = false;
    float3 normal = select(float3(0), -sign(dir), nearFace == entry);
    while (all(cell >= 0) && all(cell < int3(size))) {
        float next = min(lengthInside, min(crossing.x, min(crossing.y, crossing.z)));
        uint index = cellIndex(uint3(cell), size);
        Material material = materials[terrain[index]];
        if (material.solid && next > traveled) {
            float light = saturate(dot(normal, normalize(float3(-0.42, 0.85, 0.32))));
            surface = material.color * (0.55 + 0.45 * light);
            hit = true;
            break;
        }
        // In solver units p = rho*c^2, c = 1 and ambient p = 1.
        float excess = state[index].x - 1.0;
        signal += max(float2(excess, -excess), 0.0) * (next - traveled);
        if (next >= lengthInside) break;
        bool3 crossed = crossing <= next;
        normal = select(float3(0), -sign(dir), crossed);
        cell += select(int3(0), step, crossed);
        crossing += select(float3(0), stride, crossed);
        traveled = next;
    }
    float total = signal.x + signal.y;
    float3 tint = mix(float3(0.12, 0.28, 0.90), float3(1, 0.40, 0.10),
                      signal.x / max(total, 1e-12));
    float opacity = 1.0 - exp(-gain * total);
    return hit ? float4(mix(surface, tint, opacity), 1) : float4(tint, opacity);
}

#include "weather.metal"
