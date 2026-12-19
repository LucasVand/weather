constant int3 dims = int3(CellsAcross, CellsHigh, CellsAcross);
constant float dt = StepSeconds;
constant float dx = CellMetres;
constant float latent = 2.5e6 / 1004.0;

// Positive-face velocities (m/s) and dye, then K and kg/kg of vapour, liquid and rain.
struct Parcel {
  float4 flow;
  float4 water;
};
// Fine and coarse grids wrap horizontally and clamp at the floor and lid.
static_assert((CellsAcross & (CellsAcross - 1)) == 0, "Periodic indexing requires a power of two");
int gridIndex(int3 p, int width, int height) {
  int mask = width - 1;
  return (p.x & mask) + width * (clamp(p.y, 0, height - 1) + height * (p.z & mask));
}
int at(int3 p) { return gridIndex(p, CellsAcross, CellsHigh); }

float ambient(float y) { return 288.15 - 0.0065 * y; }
float saturation(float t, float y) {
  float c = clamp(t - 273.15, -80.0, 45.0);
  float es = 610.94 * exp(17.625 * c / (c + 243.04));
  return 0.622 * es / (101325 * exp(-y / 8500) - es);
}
float3 centered(device const Parcel* field, int3 p) {
  return 0.5 * (field[at(p)].flow.xyz + float3(field[at(p - int3(1, 0, 0))].flow.x,
                                               field[at(p - int3(0, 1, 0))].flow.y,
                                               field[at(p - int3(0, 0, 1))].flow.z));
}
