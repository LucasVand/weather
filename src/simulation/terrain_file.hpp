#pragma once
#include "simulation/weather_parameters.h"
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace TerrainFile {
constexpr size_t cells = CellsAcross * CellsHigh * CellsAcross;

inline constexpr const char* environments[] = {
    "64 - Coral Atoll", "64 - Mirror Crater", "64 - Mesa Springs",
    "128 - Glacier Pass", "128 - Braided Delta", "128 - Volcanic Isles",
    "256 - Fjord Coast", "256 - Great Rift", "256 - Inland Sea"};

inline std::string environmentPath(const char* name) {
  return std::string(WEATHER_TERRAIN_DIR "/") + name + ".gz";
}

// Empty error string means success. Failed reads leave the destination untouched.
std::string load(const std::string& path, std::vector<uint8_t>& map);
std::string save(const std::string& path, std::span<const uint8_t> map);
}
