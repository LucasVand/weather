#pragma once
#include "gpu/performance.hpp"
#include <Metal/Metal.hpp>
#include <simd/simd.h>
#include <algorithm>
#include <cstdio>

class AirSimulation {
public:
  // World axes: x and z horizontal, y vertical.
  const simd_uint3 size{128, 64, 128};

  bool initialize(MTL::Device* device, MTL::Library* library, simd_float3 extent);

  void buildTerrain(MTL::CommandBuffer* command);

  void reset(MTL::CommandBuffer* command, float pulseAmplitude, StageProfiler* profile = nullptr);

  void step(MTL::CommandBuffer* command, StageProfiler* profile = nullptr);

  MTL::Buffer* terrain() const { return terrain_.get(); }
  MTL::Buffer* state() const { return buffers_[current_].get(); }

private:
  void dispatch(MTL::ComputeCommandEncoder* encoder);
  NS::SharedPtr<MTL::ComputePipelineState> buildTerrain_, seed_, advance_;
  NS::SharedPtr<MTL::Buffer> terrain_;
  NS::SharedPtr<MTL::Buffer> buffers_[2];
  simd_float3 dtOverSpacing_{};
  unsigned current_ = 0;
};
