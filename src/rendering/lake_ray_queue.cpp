#include "rendering/lake_ray_queue.hpp"
#include "rendering/renderer.hpp"
#include "simulation/atmosphere.hpp"

bool LakeRayQueue::initialize(MTL::Device* device, const GridLibrary& library) {
  pipeline_ = makeComputePipeline(device, library, Stage::LakeRays, "shadeLakeHits");
  const uint32_t initial[] = {0, 0, 1, 1};
  header_ = makeLabeledBuffer(device, "Water / Hit count and indirect dispatch grid",
                              initial, sizeof(initial), MTL::ResourceStorageModeShared);
  return pipeline_ && header_;
}

bool LakeRayQueue::prepare(MTL::CommandBuffer* command, size_t pixels) {
  const size_t bytes = pixels * LakeHitBytes;
  if (!hits_ || hits_->length() != bytes) {
    hits_ = makeLabeledBuffer(command->device(), "Water / Compacted lake intersections", bytes,
                              MTL::ResourceStorageModePrivate);
    if (!hits_)
      return false;
  }
  // Reset count and X on the GPU in command order. Y and Z stay at one.
  auto reset = command->blitCommandEncoder();
  reset->setLabel(metalLabel("Water / Reset lake queue"));
  reset->fillBuffer(header_.get(), NS::Range::Make(0, 2 * sizeof(uint32_t)), 0);
  reset->endEncoding();
  return true;
}

void LakeRayQueue::bind(MTL::RenderCommandEncoder* encoder) const {
  encoder->setFragmentBuffer(hits_.get(), 0, BufferLakeHits);
  encoder->setFragmentBuffer(header_.get(), 0, BufferLakeQueue);
}

void LakeRayQueue::shade(MTL::CommandBuffer* command, const Scene& scene, MTL::Texture* radiance,
                         StageProfiler* profile) const {
  auto encoder = profile ? profile->compute(command, Stage::LakeRays)
                         : command->computeCommandEncoder();
  encoder->setLabel(stageLabel(Stage::LakeRays));
  encoder->setComputePipelineState(pipeline_.get());
  scene.atmosphere.bindLakeRays(encoder);
  auto eyeGrid = (scene.camera.eye - scene.world.min) *
                 (float(scene.settings.grid.width) / (scene.world.max.x - scene.world.min.x));
  encoder->setBytes(&eyeGrid, sizeof(eyeGrid), 4);
  encoder->setBytes(&scene.settings.weather, sizeof(WeatherParameters), BufferParameters);
  encoder->setBuffer(hits_.get(), 0, BufferLakeHits);
  encoder->setBuffer(header_.get(), 0, BufferLakeQueue);
  encoder->setTexture(radiance, 1);
  encoder->dispatchThreadgroups(header_.get(), LakeDispatchOffset, MTL::Size(LakeGroupSize, 1, 1));
  encoder->endEncoding();
}
