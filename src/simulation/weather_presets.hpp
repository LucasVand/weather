#pragma once
#include "simulation/simulation_settings.hpp"
#include <algorithm>
#include <array>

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

struct Scenario {
  const char* name;
  const char* description;
  Profile humidity = normal;
  Profile temperature = standard;
  float wind = 5;
  float from = 270;
  float turbulence = 0;
  float inflow = 0;
  float depth = 1500;
  bool northSouth = false;

  int minimumLayers = 32;
  float upperWind = 5;
  float upperFrom = 270;
  float shearHeight = 0;

  float inflowDepth(GridSize grid) const {
    return std::min(depth, float(grid.height * CellMetres));
  }

  bool matches(const SimulationSettings& settings) const {
    const auto& w = settings.weather;
    return w.circulationSeconds == defaults.weather.circulationSeconds &&
           w.shearHeight == shearHeight &&
           (shearHeight == 0 || (w.upperWind == upperWind && w.upperFrom == upperFrom)) &&
           w.wind == wind && w.windFrom == from && w.turbulence == turbulence &&
           w.convergence == inflow && w.convergenceCenter == 50 &&
           w.convergenceDepth == inflowDepth(settings.grid) && w.convergenceZ == northSouth &&
           std::equal(humidity.begin(), humidity.end(), w.humidity) &&
           std::equal(temperature.begin(), temperature.end(), settings.startingTemperature);
  }

  void apply(SimulationSettings& settings) const {
    auto& w = settings.weather;
    std::copy(humidity.begin(), humidity.end(), w.humidity);
    std::copy(temperature.begin(), temperature.end(), settings.startingTemperature);
    w.upperWind = upperWind;
    w.upperFrom = upperFrom;
    w.shearHeight = shearHeight;
    w.wind = wind;
    w.windFrom = from;
    w.turbulence = turbulence;
    w.circulationSeconds = defaults.weather.circulationSeconds;
    w.convergence = inflow;
    w.convergenceCenter = 50;
    w.convergenceDepth = inflowDepth(settings.grid);
    w.convergenceZ = northSouth;
  }
};

inline constexpr Scenario scenarios[] = {
    {"Default", "Moderate westerly winds and a dry upper atmosphere."},
    {"Clear and dry", "Dry, stable air with a light breeze. A baseline for clear skies.",
     {48, 42, 35, 30, 26, 23, 20, 18, 16, 15, 15, 15, 15, 15}, standard, 2},
    {"Low stratus", "Humid air trapped under a temperature inversion favors low cloud.",
     {99, 99, 48, 32, 25, 22, 20, 18, 16, 15, 15, 15, 15, 15},
     {12, 5, 6, -2, -10, -17, -24, -30, -37, -43, -50, -56, -63, -69},
     1, 270, 0.15f, 3, 1200},
    {"Scattered convection", "Warm, turbulent air rises in patches. Best over low, flat ground.",
     {78, 78, 70, 55, 35, 30, 25, 23, 21, 20, 20, 20, 20, 20}, convective, 0, 270, 0.5f, 3},
    {"Mountain cap clouds", "Moist westerlies rise over ridges. Best on mountainous terrain.",
     {77, 89, 92, 70, 45, 30, 25, 23, 21, 20, 20, 20, 20, 20}, standard, 8},
    {"Elevated cloud layer", "A humid layer at 4-5 km favors elevated clouds over lower, drier air.",
     {75, 70, 65, 85, 96, 95, 60, 40, 30, 25, 20, 20, 20, 20}, standard, 5, 270, 0, 4, 3000, false, 64},
    {"Converging rain band", "North and south winds meet below a moist layer. Westerlies carry showers along the band.",
     {68, 70, 78, 90, 50, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     standard, 2, 270, 0.2f, 7, 5000, true, 32, 8, 270, 5000},
};
}
