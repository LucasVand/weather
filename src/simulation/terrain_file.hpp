#pragma once
#include "simulation/weather_parameters.h"
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace TerrainFile {
struct Map {
  GridSize grid;
  std::vector<uint8_t> ids;
};

struct Environment {
  const char* label;
  const char* filename;

  std::string path() const { return std::string(WEATHER_TERRAIN_DIR "/") + filename; }
};

inline constexpr Environment environments[] = {
    {"64 - Coral Atoll", "64-coral-atoll.gz"},
    {"64 - Mirror Crater", "64-mirror-crater.gz"},
    {"64 - Mesa Springs", "64-mesa-springs.gz"},
    {"128 - Glacier Pass", "128-glacier-pass.gz"},
    {"128 - Braided Delta", "128-braided-delta.gz"},
    {"128 - Volcanic Isles", "128-volcanic-isles.gz"},
    {"256 - Fjord Coast", "256-fjord-coast.gz"},
    {"256 - Great Rift", "256-great-rift.gz"},
    {"256 - Inland Sea", "256-inland-sea.gz"},
};

// Empty error string means success. Failed reads leave the destination untouched.
std::string load(const std::string& path, Map& map);
std::string save(const std::string& path, GridSize grid, std::span<const uint8_t> map);
}
