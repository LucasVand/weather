// Liquid is measured in mm over a voxel footprint. A full 100 m voxel holds
// 100,000 mm. Signed face transfers are mm per step, positive toward +x,+y,+z.
constant float capacity = dx * 1000.0;

float faceTransfer(float left, float right, bool vertical) {
  // Gravity fills the lower cell first. Water above capacity produces
  // pressure that drives flow back up a connected stack of full cells.
  float head = left - right;
  if (vertical) {
    float space = capacity - left;
    head = space > 0 ? -min(space, right) : max(-space - right, 0.0);
  }
  float donor = head > 0 ? left : right;
  float rate = vertical ? 0.45 : 0.10;
  float amount = min(rate * abs(head), donor * (vertical ? (head > 0 ? 0.10 : 0.45) : 0.10));
  return copysign(amount, head);
}

kernel void liquidFaces(device const uchar* ground [[buffer(BufferTerrain)]],
                        device const float* liquid [[buffer(BufferLiquid)]],
                        device const float* remainder [[buffer(BufferRemainder)]],
                        device float3* flux [[buffer(BufferFlux)]],
                        uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  float3 transfer = 0;
  if (!ground[i] || ground[i] == Water) {
    for (int axis = 0; axis < 3; ++axis) {
      int3 d = 0;
      d[axis] = 1;
      int j = at(p + d);
      if (i == j || (ground[j] && ground[j] != Water))
        continue;
      float left = max(0.0, liquid[i] + remainder[i]);
      float right = max(0.0, liquid[j] + remainder[j]);
      float flow = faceTransfer(left, right, axis == 1);
      if (axis != 1 && p.y > 0 && max(liquid[i], liquid[j]) < capacity * 0.5) {
        // Drain a supported cell over a ledge even if the falling water
        // next to it has the same depth. Keep the 10% horizontal donor cap.
        bool supported = ground[at(p - int3(0, 1, 0))] != 0;
        bool adjacent = ground[at(p + d - int3(0, 1, 0))] != 0;
        if (supported && !adjacent && liquid[j] < capacity)
          flow = 0.1 * left;
        if (adjacent && !supported && liquid[i] < capacity)
          flow = -0.1 * right;
      }
      transfer[axis] = flow;
    }
  }
  flux[i] = transfer;
}

kernel void moveLiquid(device const uchar* ground [[buffer(BufferTerrain)]],
                       device float* liquid [[buffer(BufferLiquid)]],
                       device const float3* flux [[buffer(BufferFlux)]],
                       device const float* deposits [[buffer(BufferDeposits)]],
                       device float* remainder [[buffer(BufferRemainder)]],
                       uint3 tid [[thread_position_in_grid]]) {
  int3 p = int3(tid);
  int i = at(p);
  if (ground[i] && ground[i] != Water)
    return;
  float3 incoming =
      float3(flux[at(p - int3(1, 0, 0))].x, p.y == 0 ? 0 : flux[at(p - int3(0, 1, 0))].y,
             flux[at(p - int3(0, 0, 1))].z);
  // Carry sub-ULP rainfall and evaporation across steps in deep water.
  float change = remainder[i] + deposits[i] + dot(incoming - flux[i], float3(1));
  float applied = liquid[i] > 16384 ? round(change * 128) / 128 : change;
  remainder[i] = change - applied;
  liquid[i] += applied;
}
