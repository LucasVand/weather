#pragma once
#include "simulation/simulation_settings.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace WeatherPresets {
using Profile = std::array<float, ProfileLevels>;
inline constexpr SimulationSettings defaults{};
inline constexpr auto standard = std::to_array(defaults.startingTemperature);
inline constexpr auto normal = std::to_array(defaults.weather.humidity);
inline constexpr Profile convective = [] {
  auto t = standard;
  t[0] = 20;
  t[1] = 9.8f;
  t[2] = 2.5f;
  return t;
}();

inline constexpr Profile elevatedHumidity{46, 50, 58, 74, 95, 85, 40, 30, 25, 20, 20, 20, 20, 20};
inline constexpr Profile stableTemperature{15,  10,  5,   0,   -7,  -14, -21,
                                           -28, -35, -42, -49, -56, -63, -70};

struct Scenario {
  std::string filename, name, description;
  int minimumLayers = 32;
  SimulationSettings parameters;
  void apply(SimulationSettings& settings) const;
};

inline std::vector<Scenario> scenarios;
int indexOf(const std::string& filename);
std::string reload();
std::string load(const std::string& path, Scenario& result);
std::string save(const std::string& path, const Scenario& profile);
} // namespace WeatherPresets
