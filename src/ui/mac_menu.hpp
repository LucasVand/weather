#pragma once
#include <optional>

namespace MacMenu {
enum Action {
  Playback, Wind, Profiles, Physics, Data, Terrain, Display, Camera, Performance, Guide, PanelCount,
  TogglePlay, Step, Restart, Load, Save, Grid, Fly, ResetCamera, ScenePreset, WeatherPreset
};
inline constexpr const char* titles[PanelCount] = {
    "Playback", "Wind and Turbulence", "Humidity and Temperature", "Surface, Rain and Pressure",
    "Grid and Diagnostics", "Scene Chooser", "Display and Overlays", "Camera", "Performance",
    "Weather Help"};

struct Command {
  Action action;
  int index = 0;
};

struct Scene {
  const char* name;
  const char* symbol;
  int environment;
  int weather;
};

// Indices into TerrainFile::environments and WeatherPresets::scenarios.
inline constexpr Scene scenes[] = {
    {"Clear skies over Coral Atoll", "sun.max", 0, 1},
    {"Clouds over Glacier Pass", "cloud", 3, 4},
    {"Rain over Braided Delta", "cloud.rain", 4, 6},
    {"High clouds over Fjord Coast", "cloud.fog", 6, 5},
    {"Low stratus over Mirror Crater", "cloud.fog", 1, 2},
    {"Summer thermals over Mesa Springs", "cloud.sun", 2, 3},
    {"Showers over Volcanic Isles", "cloud.rain", 5, 6},
    {"Thermals over Great Rift", "cloud.sun", 7, 3},
    {"Fog over Inland Sea", "cloud.fog", 8, 2},
};

void install();
void request(Action action, int index = 0);
void update(bool paused, bool grid, bool flying, bool busy, bool reset, int layers);
std::optional<Command> poll();
} // namespace MacMenu
