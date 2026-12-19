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

inline constexpr const char* environments[] = {
    "64 - Coral Atoll", "64 - Mirror Crater", "64 - Mesa Springs",
    "128 - Glacier Pass", "128 - Braided Delta", "128 - Volcanic Isles",
    "256 - Fjord Coast", "256 - Great Rift", "256 - Inland Sea"};

inline std::string environmentPath(const char* name) {
  return std::string(WEATHER_TERRAIN_DIR "/") + name + ".gz";
}

// Empty error string means success. Failed reads leave the destination untouched.
std::string load(const std::string& path, Map& map);
std::string save(const std::string& path, GridSize grid, std::span<const uint8_t> map);
}
