#pragma once
#include "gpu/grid_library.hpp"
#include <bit>

// All levels share one allocation. Consecutive dispatches on a serial Metal
// encoder make each child level visible to the reduction that reads it.
class VolumeHierarchy {
  GridSize grid_{};
  NS::SharedPtr<MTL::ComputePipelineState> leaf_, reduce_;
  NS::SharedPtr<MTL::Buffer> nodes_;

public:
  bool initialize(MTL::Device* device, const GridLibrary& library) {
    grid_ = library.grid;
    leaf_ = makeComputePipeline(device, library, Stage::Occupancy, "markVolume");
    reduce_ = makeComputePipeline(device, library, Stage::Occupancy, "reduceVolume");
    const unsigned levels = std::countr_zero(unsigned(grid_.height));
    nodes_ = makeLabeledBuffer(device, "Volume / Multilevel occupancy flags",
                               levelOffset(levels + 1, grid_.width, grid_.height),
                               MTL::ResourceStorageModePrivate);
    return leaf_ && reduce_ && nodes_;
  }

  MTL::Buffer* nodes() const { return nodes_.get(); }

  void build(MTL::ComputeCommandEncoder* encoder, MTL::Buffer* field, MTL::Buffer* ground,
             MTL::Buffer* liquid, float waterScale) const {
    encoder->setBuffer(field, 0, BufferInput);
    encoder->setBuffer(ground, 0, BufferTerrain);
    encoder->setBytes(&waterScale, sizeof(waterScale), BufferWaterScale);
    encoder->setBuffer(liquid, 0, BufferLiquid);
    encoder->setBuffer(nodes(), 0, BufferOccupancy);
    for (int level = 1; (grid_.height >> level) > 0; ++level) {
      encoder->setComputePipelineState(level == 1 ? leaf_.get() : reduce_.get());
      encoder->setBytes(&level, sizeof(level), BufferLevel);
      encoder->dispatchThreads(
          MTL::Size(grid_.width >> level, grid_.height >> level, grid_.width >> level),
          MTL::Size(8, 4, 4));
    }
  }
};
