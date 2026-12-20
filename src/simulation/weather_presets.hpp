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

inline constexpr Profile elevatedHumidity{46, 50, 58, 74, 95, 85, 40, 30, 25, 20, 20, 20, 20, 20};
inline constexpr Profile stableTemperature{15,  10,  5,   0,   -7,  -14, -21,
                                           -28, -35, -42, -49, -56, -63, -70};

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
  float upperVariation = 0;

  float inflowDepth(GridSize grid) const {
    return std::min(depth, float(grid.height * CellMetres));
  }

  // Preserve the linear shear of existing weather scenarios, including
  // profiles whose upper target sits above a shallow grid.
  WindProfile windProfile(GridSize grid) const {
    auto profile = WindProfile::uniform(wind, from, grid);
    if (shearHeight <= 0)
      return profile;
    const auto low = profile.levels.front().velocity();
    const auto high = WindLevel{0, upperWind, upperFrom}.velocity();
    const int top = std::min(int(shearHeight), grid.height * CellMetres);
    profile.levels.back().metres = top;
    profile.fit(grid);
    for (int i = 1; i < 4; ++i) {
      auto& level = profile.levels[i];
      const float t = level.metres / shearHeight;
      const float x = std::lerp(low.east, high.east, t);
      const float z = std::lerp(low.north, high.north, t);
      level.speed = std::hypot(x, z);
      level.from = std::atan2(-x, -z) * 180 / std::numbers::pi_v<float>;
      if (level.from < 0)
        level.from += 360;
    }
    return profile;
  }

  bool matches(const SimulationSettings& settings) const {
    const auto& w = settings.weather;
    return w.circulationSeconds == defaults.weather.circulationSeconds &&
           settings.wind == windProfile(settings.grid) && w.upperVariation == upperVariation &&
           w.turbulence == turbulence && w.convergence == inflow && w.convergenceCenter == 50 &&
           w.convergenceDepth == inflowDepth(settings.grid) && w.convergenceZ == northSouth &&
           std::equal(humidity.begin(), humidity.end(), w.humidity) &&
           std::equal(temperature.begin(), temperature.end(), settings.startingTemperature);
  }

  void apply(SimulationSettings& settings) const {
    auto& w = settings.weather;
    std::copy(humidity.begin(), humidity.end(), w.humidity);
    std::copy(temperature.begin(), temperature.end(), settings.startingTemperature);
    settings.wind = windProfile(settings.grid);
    w.upperVariation = upperVariation;
    w.turbulence = turbulence;
    w.circulationSeconds = defaults.weather.circulationSeconds;
    w.convergence = inflow;
    w.convergenceCenter = 50;
    w.convergenceDepth = inflowDepth(settings.grid);
    w.convergenceZ = northSouth;
  }
};

enum Preset {
  Default,
  Clear,
  Stratus,
  Convection,
  MountainCap,
  ElevatedLayer,
  RainBand,
  TradeWinds,
  GlacierWind,
  FjordLift,
  CraterInversion,
  MesaThermals,
  IslandShowers,
  RiftWind,
  LakeMist,
  DeltaRain,
  HighRain,
  Wisps,
  CoastalLift,
  CanyonFog,
  TropicalStorm,
  PresetCount
};

inline constexpr Scenario scenarios[] = {
    {"Default",
     "Westerly winds lift moist air over the hills, forming clouds below a drier upper layer."},
    {"Clear and dry",
     "Dry, stable air with a light breeze. A baseline for clear skies.",
     {48, 42, 35, 30, 26, 23, 20, 18, 16, 15, 15, 15, 15, 15},
     standard,
     2},
    {"Low stratus",
     "Humid air trapped under a temperature inversion favors low cloud.",
     {99, 99, 48, 32, 25, 22, 20, 18, 16, 15, 15, 15, 15, 15},
     {12, 5, 6, -2, -10, -17, -24, -30, -37, -43, -50, -56, -63, -69},
     1,
     270,
     0.15f,
     3,
     1200},
    {"Scattered convection",
     "Warm, turbulent air rises in patches. Best over low, flat ground.",
     {78, 78, 70, 55, 35, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     convective,
     0,
     270,
     0.5f,
     3},
    {"Mountain cap clouds",
     "Moist westerlies rise over ridges. Best on mountainous terrain.",
     {77, 89, 92, 70, 45, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     standard,
     8},
    {"Elevated cloud layer",
     "A humid layer at 4-5 km favors elevated clouds over lower, drier air.",
     {75, 70, 65, 85, 96, 95, 60, 40, 30, 25, 20, 20, 20, 20},
     standard,
     5,
     270,
     0,
     4,
     3000,
     false,
     64},
    {"Converging rain band",
     "North and south winds meet below a moist layer. Westerlies carry showers along the band.",
     {68, 70, 78, 90, 50, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     standard,
     2,
     270,
     0.2f,
     7,
     5000,
     true,
     32,
     8,
     270,
     5000},
    {"Trade wind cumulus",
     "A humid easterly breeze lifts warm air over the islands beneath a drier layer.",
     {90, 96, 79, 45, 32, 23, 20, 18, 16, 15, 15, 15, 15, 15},
     convective,
     6,
     105,
     1,
     1.5f,
     2200},
    {"Glacier wind",
     "Strong southwesterlies push moist air up mountain passes and over the summits.",
     elevatedHumidity, stableTemperature, 11, 230},
    {"Fjord lift",
     "Southwesterly flow over coastal ridges lifts a humid layer at 4–5 km.",
     {40, 45, 50, 60, 97, 89, 60, 40, 30, 25, 20, 20, 20, 20},
     stableTemperature,
     12,
     225,
     0,
     0,
     1500,
     false,
     64},
    {"Crater inversion",
     "Southeasterlies carry low cloud around the crater rim beneath warmer air.",
     {99, 99, 80, 32, 25, 22, 20, 18, 16, 15, 15, 15, 15, 15},
     {12, 5, 6, -2, -10, -17, -24, -30, -37, -43, -50, -56, -63, -69},
     5,
     120,
     0.15f,
     3,
     1200},
    {"Mesa thermals",
     "Warm updrafts reach a moist layer near 2 km as winds converge over the mesas.",
     {70, 85, 95, 78, 40, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     convective,
     6,
     250,
     1,
     3,
     3200,
     true},
    {"Island showers",
     "Moist southeasterlies rise over the volcanic slopes and produce localized showers.",
     {89, 96, 95, 80, 45, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     convective,
     11,
     130,
     1,
     2,
     3500},
    {"Rift wind",
     "A brisk west-northwesterly wind lifts unstable air over the rift walls.",
     {53, 57, 66, 84, 94, 75, 40, 30, 25, 20, 20, 20, 20, 20},
     stableTemperature,
     11,
     290,
     1},
    {"Lake mist",
     "A damp northwesterly flow forms banks of low cloud along the lakeshore.",
     {96, 99, 86, 55, 40, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     standard,
     6,
     300,
     0.5f,
     2,
     2000},
    {"Delta rain",
     "Humid southwesterlies turn northwesterly aloft, carrying showers across the delta.",
     {94, 98, 87, 65, 45, 30, 25, 23, 21, 20, 20, 20, 20, 20},
     convective,
     12,
     230,
     2,
     0,
     3000,
     true,
     32,
     12,
     300,
     5000},
    {"High rain clouds",
     "Converging winds lift a deep moist layer above the plain into a thick rain deck.",
     {65, 68, 85, 99, 98, 89, 35, 25, 20, 18, 16, 15, 15, 15},
     standard,
     10,
     205,
     1,
     1.8f,
     5300,
     true,
     64,
     14,
     285,
     5100,
     3},
    {"High wisps",
     "Wind shear stretches a thin humid layer near 4 km above dry lowlands.",
     {50, 44, 40, 63, 98, 59, 32, 25, 20, 18, 16, 15, 15, 15},
     standard,
     3,
     200,
     1,
     0.5f,
     5100,
     true,
     64,
     19,
     275,
     5000,
     1.5f},
    {"Coastal lift", "Moist westerlies climb the coastal range and dry out on the desert side.",
     elevatedHumidity, stableTemperature, 11, 270, 0.5f, 0, 1500, false, 32, 5, 270, 4000, 1.0f},
    {"Canyon fog",
     "Light winds move humid air through the valleys under a temperature inversion.",
     {100, 100, 75, 30, 23, 20, 18, 16, 15, 15, 15, 15, 15, 15},
     {9, 3, 8, -1, -9, -16, -23, -30, -37, -44, -50, -56, -63, -69},
     4,
     210,
     0.7f,
     2.4f,
     1800},
    {"Tropical storms",
     "Warm moist inflow converges over the islands. Stronger winds aloft shear rising clouds.",
     {86, 90, 91, 88, 80, 65, 46, 35, 30, 25, 20, 20, 20, 20},
     {27, 17, 9, 2, -5, -12, -19, -26, -33, -40, -47, -54, -61, -68},
     9,
     110,
     2,
     1.2f,
     4600,
     true,
     64,
     18,
     260,
     5500,
     2.5f},
};
static_assert(std::size(scenarios) == PresetCount);
} // namespace WeatherPresets
