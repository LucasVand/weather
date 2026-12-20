#pragma once
#include "simulation/weather_parameters.h"
#include <algorithm>
#include <cstdint>
#include <string>

inline std::string gridMemoryError(GridSize grid, uint64_t pixels, uint64_t allocated,
                                   uint64_t budget, uint64_t maxBuffer) {
  const uint64_t cells = grid.cells();
  if (maxBuffer && std::max(cells * 32, pixels * LakeHitBytes) > maxBuffer)
    return "An air or water buffer exceeds this GPU’s size limit. Choose a smaller grid or window.";

  // The old scene remains resident during replacement. Allow 160 bytes/cell
  // for solver fields, lighting, hierarchy and typical terrain geometry,
  // plus the lake queue, render targets and fixed pipeline overhead.
  constexpr uint64_t MiB = 1024 * 1024;
  const uint64_t estimate = cells * 160 + pixels * 48 + 32 * MiB;
  if (!budget || (allocated <= budget && estimate <= budget - allocated))
    return {};
  return "This scene needs about " + std::to_string((estimate + MiB - 1) / MiB) +
         " MiB in addition to " + std::to_string(allocated / MiB) +
         " MiB already allocated. The GPU recommends a total of " +
         std::to_string(budget / MiB) + " MiB. Choose a smaller grid or window.";
}
