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

inline constexpr GridSize presetGrids[] = {{64}, {128}, {256}};

struct Environment {
  const char* label;
  const char* slug;

  std::string path(GridSize grid) const {
    return std::string(WEATHER_TERRAIN_DIR "/") + std::to_string(grid.width) + "-" + slug + ".gz";
  }
};

inline constexpr Environment environments[] = {
    {"Coral Atoll", "coral-atoll"},       {"Mirror Crater", "mirror-crater"},
    {"Mesa Springs", "mesa-springs"},     {"Glacier Pass", "glacier-pass"},
    {"Braided Delta", "braided-delta"},   {"Volcanic Isles", "volcanic-isles"},
    {"Fjord Coast", "fjord-coast"},       {"Great Rift", "great-rift"},
    {"Inland Sea", "inland-sea"},         {"Willow Plain", "willow-plain"},
    {"Silver Steppe", "silver-steppe"},   {"Rain Shadow", "rain-shadow"},
    {"Misty Badlands", "misty-badlands"}, {"Storm Archipelago", "storm-archipelago"},
    {"Needle Sound", "needle-sound"},     {"Canal Heights", "canal-heights"},
    {"Crown Cirque", "crown-cirque"},
};

// Empty error string means success. Failed reads leave the destination untouched.
std::string load(const std::string& path, Map& map);
std::string save(const std::string& path, GridSize grid, std::span<const uint8_t> map);
} // namespace TerrainFile
