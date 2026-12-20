#pragma once
#include "simulation/weather_presets.hpp"
#include <optional>

namespace MacMenu {
enum Action {
  Playback,
  Wind,
  Profiles,
  Physics,
  Data,
  Terrain,
  Display,
  Camera,
  Performance,
  Guide,
  Model,
  PanelCount,
  TogglePlay,
  Step,
  Restart,
  Load,
  Save,
  Screenshot,
  Bounds,
  Grid,
  Fly,
  ResetCamera,
  OrbitPivot,
  ScenePreset,
  WeatherPreset
};
inline constexpr const char* titles[PanelCount] = {"Playback",
                                                   "Wind and Turbulence",
                                                   "Humidity and Temperature",
                                                   "Surface, Rain and Pressure",
                                                   "Grid and Diagnostics",
                                                   "Scene Chooser",
                                                   "Display and Overlays",
                                                   "Camera",
                                                   "Performance",
                                                   "Weather Help",
                                                   "About the Simulation"};

struct Command {
  Action action;
  int index = 0;
};

struct Scene {
  const char* name;
  const char* symbol;
  int environment;
  WeatherPresets::Preset weather;
  std::optional<float> hour = std::nullopt;
};

// Indices into TerrainFile::environments and WeatherPresets::scenarios.
inline constexpr Scene scenes[] = {
    {"Trade clouds over Coral Atoll", "cloud.sun", 0, WeatherPresets::TradeWinds},
    {"Clouds over Glacier Pass", "cloud", 3, WeatherPresets::GlacierWind},
    {"Rain over Braided Delta", "cloud.rain", 4, WeatherPresets::DeltaRain},
    {"High clouds over Fjord Coast", "cloud.fog", 6, WeatherPresets::FjordLift},
    {"Low stratus over Mirror Crater", "cloud.fog", 1, WeatherPresets::CraterInversion},
    {"Summer thermals over Mesa Springs", "cloud.sun", 2, WeatherPresets::MesaThermals},
    {"Showers over Volcanic Isles", "cloud.rain", 5, WeatherPresets::IslandShowers},
    {"Ridge clouds over Great Rift", "cloud.sun", 7, WeatherPresets::RiftWind},
    {"Mist over Inland Sea", "cloud.fog", 8, WeatherPresets::LakeMist},
    {"High rain clouds over Willow Plain", "cloud.heavyrain", 9, WeatherPresets::HighRain},
    {"Wisps over Silver Steppe", "wind", 10, WeatherPresets::Wisps},
    {"Rain Shadow", "mountain.2", 11, WeatherPresets::CoastalLift, 10.f},
    {"Misty Badlands", "sunrise", 12, WeatherPresets::CanyonFog, 7.f},
    {"Storm Archipelago", "cloud.heavyrain", 13, WeatherPresets::TropicalStorm, 13.f},
};

void install();
void request(Action action, int index = 0);
void update(bool paused, bool bounds, bool grid, bool flying, int pivotPercent, bool busy,
            bool reset, int layers);
std::optional<Command> poll();
} // namespace MacMenu
