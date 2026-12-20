#pragma once
#include "gpu/grid_library.hpp"
#include <vector>

// Level zero borrows the live pressure, scratch and divergence fields.
// Only the smaller correction grids need additional storage.
class Multigrid {
  using Buffer = NS::SharedPtr<MTL::Buffer>;
  using Pipeline = NS::SharedPtr<MTL::ComputePipelineState>;
  struct Level {
    GridSize size;
    Buffer walls, values, scratch, rhs;
  };
  GridSize grid_;
  std::vector<Level> levels_;
  Buffer dispatches_;
  Pipeline norm_, select_;
  Pipeline coarsen_, smooth_, residual_, restrict_, correct_;

public:
  bool initialize(MTL::Device*, const GridLibrary&);
  void buildWalls(MTL::ComputeCommandEncoder*, MTL::Buffer* walls);
  void solve(MTL::ComputeCommandEncoder*, MTL::Buffer* walls, MTL::Buffer* values,
             MTL::Buffer* scratch, MTL::Buffer* divergence, float tolerance);
};
