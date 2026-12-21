#pragma once
#include "../shared/atmosphere.h"
#include "../shared/materials.h"

inline int3 faceNormal(uint side) {
  int3 n = 0;
  n[side / 2] = (side & 1) ? 1 : -1;
  return n;
}

inline int3 faceCell(uint i) {
  return int3(i % dims.x, (i / dims.x) % dims.y, i / (dims.x * dims.y));
}

// A zero entry sees open space. A hit stores the last air cell relative to
// the receiver (three signed offsets biased by 7) and the facing side + 1.
inline ushort traceBounce(int3 receiver, float3 ray, int axis, device const uchar* ground) {
  int3 stepDir = int3(sign(ray));
  float3 delta = 1.0 / max(abs(ray), 1e-5);
  float3 next = 0.5 * delta;
  next[axis] = delta[axis]; // Start at the face center, not the air cell center.
  int3 p = receiver;
  while (true) {
    int a = next.x < next.y ? 0 : 1;
    if (next.z < next[a])
      a = 2;
    if (next[a] >= 7.0)
      return 0;
    int3 q = p;
    q[a] += stepDir[a];
    if (any(q < 0) || any(q >= dims))
      return 0;
    if (materials[ground[at(q)]].solid) {
      int3 offset = p - receiver + 7;
      int side = 2 * a + (stepDir[a] < 0 ? 1 : 0);
      return ushort(offset.x | (offset.y << 4) | (offset.z << 8) | ((side + 1) << 12));
    }
    p = q;
    next[a] += delta[a];
  }
}

// Two rings of cosine-weighted hemisphere samples. Identical directions
// on parallel faces keep flat walls stable as the camera and sun move.
kernel void bakeTerrainBounce(device const uint2* faces [[buffer(0)]],
                              device const uchar* ground [[buffer(1)]],
                              device ushort* links [[buffer(2)]],
                              uint id [[thread_position_in_grid]]) {
  uint2 face = faces[id / TerrainBounceRays];
  int axis = face.y / 2;
  int3 n = faceNormal(face.y);
  int3 receiver = faceCell(face.x) + n;
  if (any(receiver < 0) || any(receiver >= dims)) {
    links[id] = 0;
    return;
  }
  uint k = id % TerrainBounceRays;
  bool inner = k < 4;
  float radius2 = inner ? 0.125 : 0.625;
  float angle = (inner ? (k + 0.5) / 4.0 : (k - 4 + 0.5) / 12.0) * (2 * M_PI_F);
  float3 ray = float3(n) * sqrt(1 - radius2);
  ray[(axis + 1) % 3] = sqrt(radius2) * cos(angle);
  ray[(axis + 2) % 3] = sqrt(radius2) * sin(angle);
  links[id] = traceBounce(receiver, ray, axis, ground);
}

inline float3 diffuseTerrainLight(int3 receiver, int3 normal, float3 sky, float3 sun, float3 direct,
                                  device const ushort* links, device const uchar* ground,
                                  texture3d<float, access::read> volume) {
  float3 open = sky * (0.76 + 0.24 * normal.y);
  float3 reflected = 0;
  int blocked = 0;
  for (int k = 0; k < TerrainBounceRays; ++k) {
    uint link = links[k];
    if (!link)
      continue;
    ++blocked;
    int3 air = receiver + int3(link & 15, (link >> 4) & 15, (link >> 8) & 15) - 7;
    int3 n = faceNormal((link >> 12) - 1);
    float3 albedo = materials[ground[at(air - n)]].color;
    float cosine = saturate(dot(float3(n), sun));
    float visibility = cosine > 0 ? volume.read(uint3(air)).y : 0;
    reflected += albedo * (sky * (0.76 + 0.24 * n.y) + direct * (cosine * visibility));
  }
  // Replace occluded sky with diffuse light from those directions. Leave a
  // small ambient floor for higher-order scattering in enclosed spaces.
  return open * (1.0 - 0.88 * blocked / TerrainBounceRays) + reflected * (0.65 / TerrainBounceRays);
}
