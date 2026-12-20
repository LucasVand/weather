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
  LoadProfile,
  SaveProfile,
  ExportProfile,
  RefreshProfiles,
  Bounds,
  Grid,
  Fly,
  ResetCamera,
  OrbitPivot,
  ScenePreset,
  WeatherPreset
};
inline constexpr const char* titles[PanelCount] = {"Playback",
                                                   "Wind Profiles",
                                                   "Humidity and Temperature",
                                                   "Surface, Rain and Pressure",
                                                   "Grid and Diagnostics",
                                                   "Scene Chooser",
                                                   "Display and Overlays",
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
  const char* weather;
  std::optional<float> hour = std::nullopt;
};

// Terrain indices and weather profile filenames stay independent of menu order.
inline constexpr Scene scenes[] = {
    {"Trade clouds over Coral Atoll", "cloud.sun", 0, "trade-wind-cumulus.json"},
    {"Clouds over Glacier Pass", "cloud", 3, "glacier-wind.json"},
    {"Rain over Braided Delta", "cloud.rain", 4, "delta-rain.json"},
    {"High clouds over Fjord Coast", "cloud.fog", 6, "fjord-lift.json"},
    {"Low stratus over Mirror Crater", "cloud.fog", 1, "crater-inversion.json"},
    {"Summer thermals over Mesa Springs", "cloud.sun", 2, "mesa-thermals.json"},
    {"Showers over Volcanic Isles", "cloud.rain", 5, "island-showers.json"},
    {"Ridge clouds over Great Rift", "cloud.sun", 7, "rift-wind.json"},
    {"Mist over Inland Sea", "cloud.fog", 8, "lake-mist.json"},
    {"High rain clouds over Willow Plain", "cloud.heavyrain", 9, "high-rain-clouds.json"},
    {"Wisps over Silver Steppe", "wind", 10, "high-wisps.json"},
    {"Rain Shadow", "mountain.2", 11, "coastal-lift.json", 10.f},
    {"Misty Badlands", "sunrise", 12, "canyon-fog.json", 7.f},
    {"Storm Archipelago", "cloud.heavyrain", 13, "tropical-storms.json", 13.f},
    {"Sea arches of Needle Sound", "water.waves", 14, "tidal-cloud.json"},
    {"Squall over Canal Heights", "building.2", 15, "skyline-squall.json"},
    {"Summit winds at Crown Cirque", "mountain.2", 16, "summit-streamers.json"},
};

void install();
void refreshPresets();
bool profileAction(Action action, SimulationSettings& settings);
void request(Action action, int index = 0);
void update(bool paused, bool bounds, bool grid, bool flying, int pivotPercent, bool busy,
            bool reset, int layers);
std::optional<Command> poll();
} // namespace MacMenu
