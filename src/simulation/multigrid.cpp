#include "simulation/multigrid.hpp"

namespace {
const MTL::Size group{8, 4, 4};

// The optional second cycle reads one padded indirect dispatch record per level.
struct Dispatch {
  MTL::ComputeCommandEncoder* encoder;
  MTL::Buffer* indirect = nullptr;

  void operator()(MTL::ComputePipelineState* kernel, GridSize size,
                  std::initializer_list<MTL::Buffer*> buffers, size_t depth = 0) const {
    encoder->setComputePipelineState(kernel);
    int index = BufferMG;
    for (auto buffer : buffers)
      encoder->setBuffer(buffer, 0, index++);
    encoder->setBytes(&size, sizeof(size), index);
    if (indirect)
      encoder->dispatchThreadgroups(indirect, depth * 16, group);
    else
      encoder->dispatchThreads(MTL::Size(size.width, size.height, size.width), group);
  }
};
} // namespace

bool Multigrid::initialize(MTL::Device* device, const GridLibrary& library) {
  coarsen_ = makeComputePipeline(device, library, Stage::CoarseWalls, "coarsenWalls");
  smooth_ = makeComputePipeline(device, library, Stage::Relax, "smoothPressure");
  residual_ = makeComputePipeline(device, library, Stage::Residual, "pressureResidual");
  restrict_ = makeComputePipeline(device, library, Stage::Restrict, "restrictResidual");
  correct_ = makeComputePipeline(device, library, Stage::Correct, "applyCorrection");
  norm_ = makeComputePipeline(device, library, Stage::Residual, "pressureNorm");
  select_ = makeComputePipeline(device, library, Stage::Tolerance, "selectRefinement");
  grid_ = library.grid;
  levels_.clear();
  GridSize size = grid_;
  while (size.width > 8 && size.height > 4) {
    size = {size.width / 2, size.height / 2};
    auto buffer = [&](const char* field, int stride) {
      char label[96];
      std::snprintf(label, sizeof(label), "Pressure / %d × %d × %d / %s", size.width, size.height,
                    size.width, field);
      return makeLabeledBuffer(device, label, size.cells() * stride,
                               MTL::ResourceStorageModePrivate);
    };
    Level level{size, buffer("Walls", 1), buffer("Correction", 4), buffer("Scratch", 4),
                buffer("Restricted residual", 4)};
    if (!level.walls || !level.values || !level.scratch || !level.rhs)
      return false;
    levels_.push_back(std::move(level));
  }
  dispatches_ = makeLabeledBuffer(device, "Pressure / Refinement group counts",
                                  (levels_.size() + 1) * 16, MTL::ResourceStorageModePrivate);
  return coarsen_ && smooth_ && residual_ && restrict_ && correct_ && norm_ && select_ &&
         dispatches_;
}

void Multigrid::buildWalls(MTL::ComputeCommandEncoder* encoder, MTL::Buffer* walls) {
  for (auto& level : levels_) {
    Dispatch{encoder}(coarsen_.get(), level.size, {walls, level.walls.get()});
    walls = level.walls.get();
  }
}

void Multigrid::solve(MTL::ComputeCommandEncoder* encoder, MTL::Buffer* walls, MTL::Buffer* values,
                      MTL::Buffer* scratch, MTL::Buffer* divergence, float tolerance) {
  Dispatch launch{encoder};
  // Level zero starts with the previous step's pressure. Restriction clears
  // only the coarse corrections. Paired sweeps leave every result in place.
  auto visit = [&](auto& recurse, size_t depth, GridSize size, MTL::Buffer* mask,
                   MTL::Buffer* pressure, MTL::Buffer* temp, MTL::Buffer* rhs) -> void {
    auto smoothPair = [&] {
      launch(smooth_.get(), size, {mask, pressure, rhs, temp}, depth);
      launch(smooth_.get(), size, {mask, temp, rhs, pressure}, depth);
    };
    if (depth == levels_.size()) {
      for (int pass = 0; pass < 6; ++pass)
        smoothPair();
      return;
    }
    auto& coarse = levels_[depth];
    smoothPair();
    launch(residual_.get(), size, {mask, pressure, rhs, temp}, depth);
    launch(restrict_.get(), coarse.size, {temp, coarse.rhs.get(), coarse.values.get()}, depth + 1);
    recurse(recurse, depth + 1, coarse.size, coarse.walls.get(), coarse.values.get(),
            coarse.scratch.get(), coarse.rhs.get());
    launch(correct_.get(), size, {mask, pressure, coarse.walls.get(), coarse.values.get()}, depth);
    smoothPair();
  };
  visit(visit, 0, grid_, walls, values, scratch, divergence);
  if (tolerance <= 0)
    return;

  // The fine scratch field is idle between cycles. Reuse it for partial norms.
  launch(norm_.get(), grid_, {walls, values, divergence, scratch});
  const unsigned count = unsigned(levels_.size() + 1);
  encoder->setComputePipelineState(select_.get());
  encoder->setBuffer(scratch, 0, BufferMG);
  encoder->setBuffer(dispatches_.get(), 0, BufferMG + 1);
  encoder->setBytes(&tolerance, sizeof(tolerance), BufferMG + 2);
  encoder->setBytes(&count, sizeof(count), BufferMG + 3);
  encoder->dispatchThreadgroups(MTL::Size(1, 1, 1), group);
  launch.indirect = dispatches_.get();
  visit(visit, 0, grid_, walls, values, scratch, divergence);
}
