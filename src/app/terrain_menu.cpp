#include "app/application.hpp"
#include "simulation/terrain_file.hpp"
#include <chrono>
#include <memory>
#include <utility>

namespace {
using Result = std::promise<std::string>;

// SDL may invoke this on another thread, even after the window closes.
void SDLCALL selectedFile(void* userdata, const char* const* paths, int) {
  std::unique_ptr<Result> result(static_cast<Result*>(userdata));
  if (!paths)
    result->set_exception(std::make_exception_ptr(std::runtime_error(SDL_GetError())));
  else
    result->set_value(paths[0] ? paths[0] : "");
}
}

void Application::terrainMenu() {
  using Action = Toolbar::TerrainAction;
  auto& action = toolbar_.terrainAction;
  if (action == Action::None)
    return;

  auto& weather = settings_.weather;
  if (action == Action::Generated) {
    action = Action::None;
    if (!configureGrid(toolbar_.generatedGrid)) {
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Terrain", "Could not create grid.", window_);
      return;
    }
    weather.loadedTerrain = false;
  } else {
    if (toolbar_.environmentPath.empty() && !terrainPath_.valid()) {
      static const SDL_DialogFileFilter filter{"Weather terrain (gzip)", "gz"};
      auto result = std::make_unique<Result>();
      terrainPath_ = result->get_future();
      if (action == Action::Save)
        SDL_ShowSaveFileDialog(selectedFile, result.release(), window_, &filter, 1, "terrain.gz");
      else
        SDL_ShowOpenFileDialog(selectedFile, result.release(), window_, &filter, 1, nullptr, false);
      return;
    }
    if (terrainPath_.valid() &&
        terrainPath_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
      return;
    const bool save = action == Action::Save;
    action = Action::None;
    std::string error;
    try {
      const auto path = terrainPath_.valid() ? terrainPath_.get()
                                             : std::exchange(toolbar_.environmentPath, {});
      if (path.empty())
        return;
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
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Terrain", error.c_str(), window_);
    if (save || !error.empty())
      return;
    weather.loadedTerrain = true;
    weather.flat = false;
  }
  settings_.selectMode(SimulationMode::Weather);
  settings_.reset = true;
  settings_.stepOnce = false;
  toolbar_.paused = true;
}
