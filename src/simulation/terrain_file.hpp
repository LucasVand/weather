#pragma once
#include "simulation/weather_parameters.h"
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace TerrainFile {
constexpr size_t cells = CellsAcross * CellsHigh * CellsAcross;

// Empty error string means success. Failed reads leave the destination untouched.
std::string load(const std::string& path, std::vector<uint8_t>& map);
std::string save(const std::string& path, std::span<const uint8_t> map);
}
