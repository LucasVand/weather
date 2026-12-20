#include "../shared/atmosphere.h"

// Stream function at cell corners in grid units. Wrapping the corner index
// gives bit-identical samples on the two sides of the periodic seam.
float streamCorner(int x, int y, float depth, float center) {
  if (y == 0 || y >= depth)
    return 0;
  float phase = 2 * M_PI_F * (float(x % CellsAcross) / CellsAcross - center);
  return -sin(phase) * sin(M_PI_F * y / depth) * (depth / M_PI_F);
}

kernel void buildCirculation(constant WeatherParameters& w [[buffer(BufferParameters)]],
                             device float2* field [[buffer(BufferCirculation)]],
                             uint2 tid [[thread_position_in_grid]]) {
  int x = tid.x, y = tid.y;
  float depth = clamp(w.convergenceDepth / dx, 3.0, float(CellsHigh));
  float center = w.convergenceCenter * 0.01;
  float corner = streamCorner(x + 1, y + 1, depth, center);
  // Discrete curl on positive faces. Mixed differences cancel in divergenceAt.
  field[x + y * CellsAcross] = float2(corner - streamCorner(x + 1, y, depth, center),
                                      streamCorner(x, y + 1, depth, center) - corner);
}
