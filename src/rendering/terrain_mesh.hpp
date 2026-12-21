#pragma once
#include "gpu/grid_library.hpp"
#include "gpu/performance.hpp"
#include <Metal/Metal.hpp>
#include <simd/simd.h>
#include <vector>
#include <algorithm>
#include <cstdint>

// Each rectangle references a row-major patch of independently lit voxel faces.
class TerrainMesh {
  struct Quad {
    uint32_t x, y, z, face, width, height, first;
  };
  struct Face {
    uint32_t cell, side;
  };
  NS::SharedPtr<MTL::Buffer> rectangles_, faces_, colors_, bounceLinks_;
  NS::SharedPtr<MTL::ComputePipelineState> shade_, bake_;
  bool needsBake_ = false;
  NS::SharedPtr<MTL::DepthStencilState> depthState_;
  NS::SharedPtr<MTL::Texture> surface_, depth_;
  GridSize grid_{};
  size_t count_ = 0, lights_ = 0;

public:
  bool initialize(MTL::Device* device, const GridLibrary& library);

  // Called only after the initialization command has completed.
  bool rebuild(MTL::Buffer* terrain);

  void light(MTL::CommandBuffer* cmd, MTL::Buffer* terrain, MTL::Buffer* liquid,
             MTL::Texture* volume, float hour, StageProfiler* profile);

  MTL::Texture* draw(MTL::CommandBuffer* cmd, MTL::RenderPipelineState* pipeline,
                     MTL::Texture* target, const simd_float4x4& vp, simd_float3 lower,
                     simd_float3 upper, simd_float3 eye, MTL::Texture* sky, float hour,
                     StageProfiler* profile);
};
