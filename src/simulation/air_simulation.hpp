#pragma once
#include "gpu/grid_library.hpp"
#include "gpu/performance.hpp"
#include <Metal/Metal.hpp>
#include <simd/simd.h>

class AirSimulation {
public:
  // World axes: x and z horizontal, y vertical.
  simd_uint3 size{};

  bool initialize(MTL::Device* device, const GridLibrary& library, simd_float3 extent);

  [[nodiscard]] bool reset(MTL::CommandBuffer* command, float pulseAmplitude,
                           StageProfiler* profile = nullptr);

  void step(MTL::CommandBuffer* command, StageProfiler* profile = nullptr);

  MTL::Buffer* terrain() const { return terrain_.get(); }
  MTL::Buffer* state() const { return buffers_[current_].get(); }

private:
  bool prepareGrid(MTL::CommandBuffer* command);
  void dispatch(MTL::ComputeCommandEncoder* encoder);
  NS::SharedPtr<MTL::ComputePipelineState> buildTerrain_, seed_, advance_;
  NS::SharedPtr<MTL::Buffer> terrain_;
  NS::SharedPtr<MTL::Buffer> buffers_[2];
  simd_float3 dtOverSpacing_{};
  unsigned current_ = 0;
};
