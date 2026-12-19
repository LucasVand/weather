#pragma once
#include <bit>
#include "gpu/metal_labels.hpp"
#include "simulation/weather_parameters.h"

// All levels share one allocation. Consecutive dispatches on a serial Metal
// encoder make each child level visible to the reduction that reads it.
class VolumeHierarchy {
  static_assert(CellsHigh >= 4 && CellsAcross >= CellsHigh);
  static_assert((CellsHigh & (CellsHigh - 1)) == 0 && (CellsAcross & (CellsAcross - 1)) == 0);
  NS::SharedPtr<MTL::ComputePipelineState> leaf_, reduce_;
  NS::SharedPtr<MTL::Buffer> nodes_;

public:
  bool initialize(MTL::Device* device, MTL::Library* library) {
    leaf_ = makeComputePipeline(device, library, Stage::Occupancy, "markVolume");
    reduce_ = makeComputePipeline(device, library, Stage::Occupancy, "reduceVolume");
    constexpr unsigned levels = std::countr_zero(unsigned(CellsHigh));
    nodes_ = makeLabeledBuffer(device, "Volume / Multilevel occupancy flags",
                               levelOffset(levels + 1), MTL::ResourceStorageModePrivate);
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
    for (int level = 1; (CellsHigh >> level) > 0; ++level) {
      encoder->setComputePipelineState(level == 1 ? leaf_.get() : reduce_.get());
      encoder->setBytes(&level, sizeof(level), BufferLevel);
      encoder->dispatchThreads(
          MTL::Size(CellsAcross >> level, CellsHigh >> level, CellsAcross >> level),
          MTL::Size(8, 4, 4));
    }
  }
};
