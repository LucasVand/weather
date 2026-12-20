#pragma once
#include <Metal/Metal.hpp>
#include <cstdio>

enum class Stage {
  Initialize,
  Transport,
  Divergence,
  PressureSolve,
  Jacobi,
  Multigrid,
  CoarseWalls,
  Residual,
  Tolerance,
  Restrict,
  Relax,
  Correct,
  Projection,
  LiquidTiles,
  Faces,
  Liquid,
  SunTransmission,
  SunMap,
  Illumination,
  Occupancy,
  Diagnostics,
  Lighting,
  Terrain,
  Sky,
  Water,
  LakeRays,
  Clouds,
  Haze,
  Fields,
  Wind,
  Grid,
  Bounds,
  SkyLut,
  JacobiPair,
  Count
};

inline NS::String* metalLabel(const char* name) {
  return NS::String::string(name, NS::UTF8StringEncoding);
}

// Label the allocation once. A/B names stay valid when the solver swaps bindings.
template <typename... Args>
inline NS::SharedPtr<MTL::Buffer> makeLabeledBuffer(MTL::Device* device, const char* name,
                                                    Args... args) {
  auto buffer = NS::TransferPtr(device->newBuffer(args...));
  if (buffer)
    buffer->setLabel(metalLabel(name));
  return buffer;
}

// Keep GPU capture names identical for pipelines, sampled encoders and
// debug groups inside the normal combined encoders.
inline NS::String* stageLabel(Stage stage) {
  switch (stage) {
  case Stage::Initialize:
    return metalLabel("Weather / Initialize terrain, air and water");
  case Stage::Transport:
    return metalLabel("Atmosphere / Transport, heating and condensation");
  case Stage::Divergence:
    return metalLabel("Pressure / Compute velocity divergence");
  case Stage::JacobiPair:
    return metalLabel("Pressure / Two tiled Jacobi iterations");
  case Stage::Jacobi:
    return metalLabel("Pressure / Jacobi relaxation");
  case Stage::Multigrid:
    return metalLabel("Pressure / Multigrid V-cycle");
  case Stage::CoarseWalls:
    return metalLabel("Pressure / Build coarse boundary masks");
  case Stage::Residual:
    return metalLabel("Pressure / Compute Poisson residual");
  case Stage::Tolerance:
    return metalLabel("Pressure / Select refinement dispatches");
  case Stage::Restrict:
    return metalLabel("Pressure / Restrict residual to coarse grid");
  case Stage::Relax:
    return metalLabel("Pressure / Weighted Jacobi smoothing");
  case Stage::Correct:
    return metalLabel("Pressure / Apply coarse correction");
  case Stage::Projection:
    return metalLabel("Atmosphere / Project velocity, limit moisture outflow and settle rain");
  case Stage::LiquidTiles:
    return metalLabel("Liquid / Compact persistent wet tiles and neighbours");
  case Stage::Faces:
    return metalLabel("Liquid / Compute face transfers");
  case Stage::Liquid:
    return metalLabel("Liquid / Apply transfers and deposits");
  case Stage::SunTransmission:
    return metalLabel("Lighting / Resolve terrain and cloud transmission");
  case Stage::SunMap:
    return metalLabel("Lighting / Trace parallel beams through volumetric shadow map");
  case Stage::Illumination:
    return metalLabel("Lighting / Cloud extinction and sunlight visibility");
  case Stage::Occupancy:
    return metalLabel("Volume / Build occupancy hierarchy");
  case Stage::Diagnostics:
    return metalLabel("Diagnostics / Water budget and divergence");
  case Stage::Lighting:
    return metalLabel("Lighting / Shade exposed terrain faces");
  case Stage::Terrain:
    return metalLabel("Terrain / Rasterize lit mesh and linear depth");
  case Stage::Sky:
    return metalLabel("Sky / Sample sky and draw solar disc");
  case Stage::SkyLut:
    return metalLabel("Sky / Integrate atmospheric scattering LUT");
  case Stage::Water:
    return metalLabel("Water / Trace liquid and compact lake hits");
  case Stage::LakeRays:
    return metalLabel("Water / Indirect reflection and refraction rays");
  case Stage::Clouds:
    return metalLabel("Atmosphere / Integrate cloud and rain extinction");
  case Stage::Haze:
    return metalLabel("Atmosphere / Shade haze and composite over sky");
  case Stage::Fields:
    return metalLabel("Overlay / Ray march weather field");
  case Stage::Wind:
    return metalLabel("Overlay / Wind arrows");
  case Stage::Grid:
    return metalLabel("Overlay / Cell wireframe");
  case Stage::Bounds:
    return metalLabel("Overlay / World bounds and distance ticks");
  case Stage::PressureSolve:
    return metalLabel("Pressure / Complete solve");
  case Stage::Count:
    break;
  }
  return metalLabel("Unknown stage");
}
