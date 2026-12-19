#pragma once
#include <optional>

namespace MacMenu {
enum Action {
  Playback, Wind, Profiles, Physics, Data, Terrain, Display, Camera, Performance, Guide, PanelCount,
  TogglePlay, Step, Restart, Weather, Pulse, Load, Save, Grid, Fly, ResetCamera
};
inline constexpr const char* titles[PanelCount] = {
    "Playback", "Wind and Turbulence", "Humidity and Temperature", "Surface, Rain and Pressure",
    "Grid and Diagnostics", "Scene Chooser", "Display and Overlays", "Camera", "Performance",
    "Weather Help"};

void install();
void request(Action action);
void update(bool paused, bool weather, bool grid, bool flying, bool busy, bool reset);
std::optional<Action> poll();
} // namespace MacMenu
