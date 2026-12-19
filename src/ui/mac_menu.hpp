#pragma once
#include <optional>

namespace MacMenu {
enum Action {
  Playback, Wind, Profiles, Physics, Data, Terrain, Display, Camera, Performance, PanelCount,
  TogglePlay, Step, Restart, Weather, Pulse, Load, Save, Grid, Fly, ResetCamera
};
inline constexpr const char* titles[PanelCount] = {
    "Playback", "Presets and Wind", "Humidity and Temperature", "Surface, Rain and Pressure",
    "Grid and Diagnostics", "Terrain", "Display and Overlays", "Camera", "Performance"};

void install();
void update(bool paused, bool weather, bool grid, bool flying, bool busy, bool reset);
std::optional<Action> poll();
} // namespace MacMenu
