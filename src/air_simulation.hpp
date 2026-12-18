#pragma once
#include <Metal/Metal.hpp>
#include <simd/simd.h>
#include <algorithm>
#include <cstdio>

class AirSimulation {
public:
  // World axes: x and z horizontal, y vertical.
  const simd_uint3 size{128, 64, 128};

  bool initialize(MTL::Device* device, MTL::Library* library, simd_float3 extent) {
    auto pipeline = [&](const char* name) {
      auto function = NS::TransferPtr(library->newFunction(
          NS::String::string(name, NS::UTF8StringEncoding)));
      NS::Error* error = nullptr;
      auto result = NS::TransferPtr(device->newComputePipelineState(function.get(), &error));
      if (!result) std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
      return result;
    };
    buildTerrain_ = pipeline("buildTerrain");
    terrain_ = NS::TransferPtr(device->newBuffer(size.x * size.y * size.z,
                                                 MTL::ResourceStorageModePrivate));
    seed_ = pipeline("seedAir");
    advance_ = pipeline("advanceAir");
    const auto spacing = extent / simd_float3{float(size.x), float(size.y), float(size.z)};
    // Conservative acoustic step for the small-amplitude initial pulse.
    dtOverSpacing_ = (0.20f * simd_reduce_min(spacing)) / spacing;
    for (auto& buffer : buffers_)
      buffer = NS::TransferPtr(device->newBuffer(size.x * size.y * size.z * sizeof(simd_float4),
                                                 MTL::ResourceStorageModePrivate));
    return terrain_ && buildTerrain_ && seed_ && advance_ && buffers_[0] && buffers_[1];
  }

  void buildTerrain(MTL::CommandBuffer* command) {
    auto encoder = command->computeCommandEncoder();
    encoder->setComputePipelineState(buildTerrain_.get());
    encoder->setBuffer(terrain(), 0, 0);
    encoder->setBytes(&size, sizeof(size), 1);
    dispatch(encoder);
  }

  void reset(MTL::CommandBuffer* command, float pulseAmplitude) {
    auto encoder = command->computeCommandEncoder();
    encoder->setComputePipelineState(seed_.get());
    encoder->setBuffer(terrain(), 0, 4);
    encoder->setBuffer(state(), 0, 0);
    encoder->setBytes(&size, sizeof(size), 1);
    encoder->setBytes(&pulseAmplitude, sizeof(float), 2);
    dispatch(encoder);
  }

  void step(MTL::CommandBuffer* command) {
    auto encoder = command->computeCommandEncoder();
    encoder->setComputePipelineState(advance_.get());
    encoder->setBuffer(terrain(), 0, 4);
    encoder->setBuffer(state(), 0, 0);
    current_ ^= 1;
    encoder->setBuffer(state(), 0, 1);
    encoder->setBytes(&size, sizeof(size), 2);
    encoder->setBytes(&dtOverSpacing_, sizeof(dtOverSpacing_), 3);
    dispatch(encoder);
  }

  MTL::Buffer* terrain() const { return terrain_.get(); }
  MTL::Buffer* state() const { return buffers_[current_].get(); }

private:
  void dispatch(MTL::ComputeCommandEncoder* encoder) {
    encoder->dispatchThreads(MTL::Size(size.x, size.y, size.z), MTL::Size(8, 4, 4));
    encoder->endEncoding();
  }
  NS::SharedPtr<MTL::ComputePipelineState> buildTerrain_, seed_, advance_;
  NS::SharedPtr<MTL::Buffer> terrain_;
  NS::SharedPtr<MTL::Buffer> buffers_[2];
  simd_float3 dtOverSpacing_{};
  unsigned current_ = 0;
};
