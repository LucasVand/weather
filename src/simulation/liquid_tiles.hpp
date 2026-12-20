#pragma once
#include "gpu/grid_library.hpp"

// Projection marks new rainfall. The flux passes replace the wet map with
// the exact remaining liquid and rounding residuals for the next step.
class LiquidTiles {
  NS::SharedPtr<MTL::ComputePipelineState> seed_, compact_;
  NS::SharedPtr<MTL::Buffer> wet_, tiles_, arguments_;
  MTL::Size groups_{};
  bool needsSeed_ = true;

public:
  bool initialize(MTL::Device* device, const GridLibrary& library) {
    const auto grid = library.grid;
    groups_ = MTL::Size(grid.width / 8, grid.height / 4, grid.width / 4);
    const auto count = groups_.width * groups_.height * groups_.depth;
    seed_ = makeComputePipeline(device, library, Stage::LiquidTiles, "seedLiquid");
    compact_ = makeComputePipeline(device, library, Stage::LiquidTiles, "compactLiquid");
    const auto storage = MTL::ResourceStorageModePrivate;
    wet_ = makeLabeledBuffer(device, "Liquid / Wet tile flags", count * sizeof(unsigned), storage);
    tiles_ =
        makeLabeledBuffer(device, "Liquid / Active tile origins and faces", count * 16, storage);
    arguments_ = makeLabeledBuffer(device, "Liquid / Indirect group counts", 12, storage);
    return seed_ && compact_ && wet_ && tiles_ && arguments_;
  }

  void reset() { needsSeed_ = true; }

  void bindProjection(MTL::ComputeCommandEncoder* encoder) const {
    encoder->setBuffer(wet_.get(), 0, BufferWet);
    encoder->setBuffer(arguments_.get(), 0, BufferDispatch);
  }

  void build(MTL::ComputeCommandEncoder* encoder) {
    bindProjection(encoder);
    encoder->setBuffer(tiles_.get(), 0, BufferTiles);
    if (needsSeed_) {
      encoder->setComputePipelineState(seed_.get());
      encoder->dispatchThreadgroups(groups_, MTL::Size(8, 4, 1));
      needsSeed_ = false;
    }
    encoder->setComputePipelineState(compact_.get());
    encoder->dispatchThreads(groups_, MTL::Size(8, 4, 4));
  }

  void dispatch(MTL::ComputeCommandEncoder* encoder, MTL::ComputePipelineState* pipeline) const {
    encoder->setBuffer(tiles_.get(), 0, BufferTiles);
    encoder->setBuffer(wet_.get(), 0, BufferWet);
    encoder->setComputePipelineState(pipeline);
    encoder->dispatchThreadgroups(arguments_.get(), 0, MTL::Size(8, 4, 4));
  }
};
