#pragma once
#include "gpu/performance.hpp"

struct Scene;

// The water pass appends at most one terminal intersection per pixel.
// The queue header doubles as the indirect dispatch arguments.
class LakeRayQueue {
public:
  bool initialize(MTL::Device* device, MTL::Library* library);
  bool prepare(MTL::CommandBuffer* command, size_t pixels);
  void bind(MTL::RenderCommandEncoder* encoder) const;
  void shade(MTL::CommandBuffer* command, const Scene& scene, MTL::Texture* radiance,
             StageProfiler* profile) const;

private:
  NS::SharedPtr<MTL::Buffer> hits_, header_;
  NS::SharedPtr<MTL::ComputePipelineState> pipeline_;
};
