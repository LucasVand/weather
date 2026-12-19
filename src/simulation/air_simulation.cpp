#include "simulation/air_simulation.hpp"

bool AirSimulation::initialize(MTL::Device* device, const GridLibrary& library, simd_float3 extent) {
  size = {unsigned(library.grid.width), unsigned(library.grid.height), unsigned(library.grid.width)};
  buildTerrain_ = makeComputePipeline(device, library, Stage::AcousticTerrain, "buildTerrain");
  seed_ = makeComputePipeline(device, library, Stage::AcousticSeed, "seedAir");
  advance_ = makeComputePipeline(device, library, Stage::Acoustic, "advanceAir");
  const auto spacing = extent / simd_float3{float(size.x), float(size.y), float(size.z)};
  // Conservative acoustic step for the small-amplitude initial pulse.
  dtOverSpacing_ = (0.20f * simd_reduce_min(spacing)) / spacing;
  return buildTerrain_ && seed_ && advance_;
}

// Weather does not use the pressure pulse grid. Allocate it once on first reset.
bool AirSimulation::prepareGrid(MTL::CommandBuffer* command) {
  auto device = command->device();
  terrain_ = makeLabeledBuffer(device, "Acoustics / Terrain material IDs", size.x * size.y * size.z,
                               MTL::ResourceStorageModePrivate);
  auto stateBuffer = [&](const char* label) {
    return makeLabeledBuffer(device, label, size.x * size.y * size.z * sizeof(simd_float4),
                             MTL::ResourceStorageModePrivate);
  };
  buffers_[0] = stateBuffer("Acoustics / Density and momentum A");
  buffers_[1] = stateBuffer("Acoustics / Density and momentum B");
  if (!terrain_ || !buffers_[0] || !buffers_[1]) {
    terrain_.reset();
    buffers_[0].reset();
    buffers_[1].reset();
    return false;
  }
  auto encoder = command->computeCommandEncoder();
  encoder->setLabel(buildTerrain_->label());
  encoder->setComputePipelineState(buildTerrain_.get());
  encoder->setBuffer(terrain(), 0, 0);
  encoder->setBytes(&size, sizeof(size), 1);
  dispatch(encoder);
  return true;
}

bool AirSimulation::reset(MTL::CommandBuffer* command, float pulseAmplitude,
                          StageProfiler* profile) {
  if (!terrain_ && !prepareGrid(command))
    return false;
  auto encoder =
      profile ? profile->compute(command, Stage::AcousticSeed) : command->computeCommandEncoder();
  encoder->setLabel(seed_->label());
  encoder->setComputePipelineState(seed_.get());
  encoder->setBuffer(terrain(), 0, 4);
  encoder->setBuffer(state(), 0, 0);
  encoder->setBytes(&size, sizeof(size), 1);
  encoder->setBytes(&pulseAmplitude, sizeof(float), 2);
  dispatch(encoder);
  return true;
}

void AirSimulation::step(MTL::CommandBuffer* command, StageProfiler* profile) {
  auto encoder =
      profile ? profile->compute(command, Stage::Acoustic) : command->computeCommandEncoder();
  encoder->setLabel(advance_->label());
  encoder->setComputePipelineState(advance_.get());
  encoder->setBuffer(terrain(), 0, 4);
  encoder->setBuffer(state(), 0, 0);
  current_ ^= 1;
  encoder->setBuffer(state(), 0, 1);
  encoder->setBytes(&size, sizeof(size), 2);
  encoder->setBytes(&dtOverSpacing_, sizeof(dtOverSpacing_), 3);
  dispatch(encoder);
}

void AirSimulation::dispatch(MTL::ComputeCommandEncoder* encoder) {
  encoder->dispatchThreads(MTL::Size(size.x, size.y, size.z), MTL::Size(8, 4, 4));
  encoder->endEncoding();
}
