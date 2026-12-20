#include "interfaces.h"

vertex float4 boundsVertex(uint id [[vertex_id]], constant float3* corners [[buffer(0)]],
                           constant float4x4& viewProjection [[buffer(1)]]) {
  constexpr uint edges[] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7};
  if (id < 24)
    return viewProjection * float4(corners[edges[id]], 1);

  // Each axis has four parallel edges. Mark whole km from the minimum corner.
  uint tick = (id - 24) / 2;
  const uint horizontal = CellsAcross / CellsPerKm;
  const uint vertical = CellsHigh / CellsPerKm;
  uint axis = tick < 4 * horizontal ? 0 : (tick < 4 * (horizontal + vertical) ? 1 : 2);
  uint count = axis == 1 ? vertical : horizontal;
  uint offset = axis == 0 ? 0 : (axis == 1 ? 4 * horizontal : 4 * (horizontal + vertical));
  uint edge = axis * 4 + (tick - offset) / count;
  uint km = (tick - offset) % count + 1;
  float3 start = corners[edges[2 * edge]];
  float3 end = corners[edges[2 * edge + 1]];
  float cells = axis == 1 ? CellsHigh : CellsAcross;
  float3 position = mix(start, end, float(km * CellsPerKm) / cells);
  float3 outward = sign(start - (corners[0] + corners[7]) * 0.5);
  outward[axis] = 0;
  float cellWidth = (end[axis] - start[axis]) / cells;
  if (id & 1)
    position += outward * cellWidth * (km % 5 == 0 ? 2.0 : 1.0);
  return viewProjection * float4(position, 1);
}

// Match terrainFragment's half-precision view depth so coincident edges stay hidden.
inline void clipWireframe(float4 position, texture2d<half, access::read> terrain) {
  // Modes without terrain bind a 1x1 placeholder.
  if (terrain.get_width() == 1 && terrain.get_height() == 1)
    return;
  half depth = terrain.read(uint2(position.xy)).a;
  if (depth > 0 && half(1 / position.w) >= depth)
    discard_fragment();
}

fragment float4 boundsFragment(float4 position [[position]],
                               texture2d<half, access::read> terrain [[texture(1)]]) {
  clipWireframe(position, terrain);
  return float4(0.06, 0.13, 0.19, 1);
}

struct GridVertex {
  float4 position [[position]];
  float opacity;
};

// Each line spans an entire row of shared cell edges.
vertex GridVertex gridVertex(uint id [[vertex_id]], constant float3* corners [[buffer(0)]],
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

fragment float4 gridFragment(GridVertex in [[stage_in]],
                             texture2d<half, access::read> terrain [[texture(1)]]) {
  clipWireframe(in.position, terrain);
  return float4(0.06, 0.13, 0.19, in.opacity);
}

fragment float4 windFragment(WindVertex in [[stage_in]],
                             texture2d<half, access::read> terrain [[texture(1)]]) {
  clipWireframe(in.position, terrain);
  return float4(in.color, 1);
}
