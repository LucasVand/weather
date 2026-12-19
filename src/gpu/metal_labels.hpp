#pragma once
#include <Metal/Metal.hpp>
#include <cstdio>

enum class Stage {
  Initialize,
  Outflow,
  Transport,
  Divergence,
  PressureSolve,
  Jacobi,
  Restrict,
  Relax,
  Correct,
  Projection,
  Faces,
  Liquid,
  Acoustic,
  Dye,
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
  Slice,
  Pressure,
  DyeView,
  Wind,
  Grid,
  Bounds,
  UI,
  AcousticTerrain,
  AcousticSeed,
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
  case Stage::Outflow:
    return metalLabel("Moisture / Limit outgoing water flux");
  case Stage::Transport:
    return metalLabel("Atmosphere / Transport, heating and condensation");
  case Stage::Divergence:
    return metalLabel("Pressure / Compute velocity divergence");
  case Stage::JacobiPair:
    return metalLabel("Pressure / Two tiled Jacobi iterations");
  case Stage::Jacobi:
    return metalLabel("Pressure / Jacobi relaxation");
  case Stage::Restrict:
    return metalLabel("Pressure / Restrict residual to coarse grid");
  case Stage::Relax:
    return metalLabel("Pressure / Relax coarse grid");
  case Stage::Correct:
    return metalLabel("Pressure / Apply coarse correction");
  case Stage::Projection:
    return metalLabel("Atmosphere / Project velocity and settle rain");
  case Stage::Faces:
    return metalLabel("Liquid / Compute face transfers");
  case Stage::Liquid:
    return metalLabel("Liquid / Apply transfers and deposits");
  case Stage::AcousticTerrain:
    return metalLabel("Acoustics / Build terrain");
  case Stage::AcousticSeed:
    return metalLabel("Acoustics / Seed pressure pulse");
  case Stage::Acoustic:
    return metalLabel("Acoustics / Advance pressure wave");
  case Stage::Dye:
    return metalLabel("Dye test / Advect tracer");
  case Stage::SunTransmission:
    return metalLabel("Lighting / Prepare per-cell sun transmission");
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
  case Stage::Slice:
    return metalLabel("Overlay / Draw weather cross-section");
  case Stage::Pressure:
    return metalLabel("Acoustics / Render pressure volume");
  case Stage::DyeView:
    return metalLabel("Dye test / Display tracer");
  case Stage::Wind:
    return metalLabel("Overlay / Wind arrows");
  case Stage::Grid:
    return metalLabel("Overlay / Cell wireframe");
  case Stage::Bounds:
    return metalLabel("Overlay / World bounds and distance ticks");
  case Stage::UI:
    return metalLabel("ImGui / Toolbar and panels");
  case Stage::PressureSolve:
    return metalLabel("Pressure / Complete solve");
  case Stage::Count:
    break;
  }
  return metalLabel("Unknown stage");
}

inline NS::SharedPtr<MTL::ComputePipelineState>
makeComputePipeline(MTL::Device* device, MTL::Library* library, Stage stage, const char* kernel) {
  auto function = NS::TransferPtr(library->newFunction(metalLabel(kernel)));
  if (!function) {
    std::fprintf(stderr, "Missing Metal kernel %s\n", kernel);
    return {};
  }
  auto desc = NS::TransferPtr(MTL::ComputePipelineDescriptor::alloc()->init());
  desc->setLabel(stageLabel(stage));
  desc->setComputeFunction(function.get());
  NS::Error* error = nullptr;
  auto pipeline = NS::TransferPtr(
      device->newComputePipelineState(desc.get(), MTL::PipelineOptionNone, nullptr, &error));
  if (!pipeline && error)
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
  return pipeline;
}
