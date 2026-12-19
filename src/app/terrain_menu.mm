#import <AppKit/AppKit.h>
#include "app/application.hpp"
#include "simulation/terrain_file.hpp"
#include "simulation/weather_presets.hpp"
#include <utility>

static void terrainError(const char* text) {
  auto alert = [NSAlert new];
  alert.messageText = @"Terrain Error";
  alert.informativeText = [NSString stringWithUTF8String:text];
  [alert runModal];
}

void Application::terrainMenu() {
  using Action = Toolbar::TerrainAction;
  auto& action = toolbar_.terrainAction;
  if (action == Action::None)
    return;

  // Commit the weather half of a scene only after its terrain loads successfully.
  const int preset = std::exchange(toolbar_.scenePreset, -1);
  auto& weather = settings_.weather;
  if (action == Action::Generated) {
    action = Action::None;
    if (!configureGrid(toolbar_.generatedGrid)) {
      terrainError("Could not create grid.");
      return;
    }
    weather.loadedTerrain = false;
  } else {
    const bool save = action == Action::Save;
    action = Action::None;
    auto path = std::exchange(toolbar_.environmentPath, {});
    if (path.empty()) {
      NSSavePanel* panel = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
      panel.title = save ? @"Save Terrain" : @"Open Terrain";
      if (save) panel.nameFieldStringValue = @"terrain.gz";
      if ([panel runModal] != NSModalResponseOK || !panel.URL.fileSystemRepresentation)
        return;
      path = panel.URL.fileSystemRepresentation;
    }
    std::string error;
    try {
      auto grid = atmosphere_.terrain();
      if (save) {
        // Resets wait for terrain generation. Physics only reads these material IDs.
        error = TerrainFile::save(path, settings_.grid,
                                  {static_cast<const uint8_t*>(grid->contents()), grid->length()});
      } else {
        TerrainFile::Map map;
        error = TerrainFile::load(path, map);
        if (error.empty() && !configureGrid(map.grid, map.ids))
          error = "Could not allocate the terrain grid.";
      }
    } catch (const std::exception& e) {
      error = e.what();
    }
    if (!error.empty())
      terrainError(error.c_str());
    if (save || !error.empty())
      return;
    weather.loadedTerrain = true;
    weather.flat = false;
  }
  if (preset >= 0) {
    WeatherPresets::scenarios[preset].apply(settings_);
    weather.view = SliceVolume;
    weather.overlay = 0;
  }
  settings_.selectMode(SimulationMode::Weather);
  settings_.reset = true;
  settings_.stepOnce = false;
  toolbar_.paused = true;
}
