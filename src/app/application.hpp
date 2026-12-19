#pragma once
#include "rendering/renderer.hpp"
#include "simulation/air_simulation.hpp"
#include "simulation/atmosphere.hpp"
#include "ui/settings_window.hpp"
#include "ui/toolbar.hpp"
#include <QuartzCore/QuartzCore.hpp>
#include <future>

class Application {
public:
  explicit Application(SDL_Window* window) : window_(window) {}
  bool initialize(SDL_MetalView view);
  int run(bool singleFrame);

private:
  SDL_Window* window_;
  CA::MetalLayer* layer_ = nullptr;
  NS::SharedPtr<MTL::Device> device_;
  NS::SharedPtr<MTL::CommandQueue> queue_;
  NS::SharedPtr<MTL::Library> library_;
  WorldBounds world_{};
  OrbitCamera camera_{simd_float3{}, 1};
  Renderer renderer_;
  Atmosphere atmosphere_;
  AirSimulation acoustic_;
  SimulationSettings settings_;
  Toolbar toolbar_;
  SettingsWindow controls_;
  Performance perf_;
  std::future<std::string> terrainPath_;
  bool configureGrid(GridSize grid, std::span<const uint8_t> terrain = {});
  void terrainMenu();

  float lastHour_ = -1, lastExtinction_ = -1, lastWaterScale_ = -1;
  bool handleInput(float seconds);
  bool advance(int count, StageProfiler* profile, bool& relight);
};
