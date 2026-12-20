#pragma once
#include "rendering/renderer.hpp"
#include "simulation/atmosphere.hpp"
#include "ui/toolbar.hpp"
#include <QuartzCore/QuartzCore.hpp>
#include <bitset>

class Application {
public:
  explicit Application(void* window) : window_(window) {}
  bool initialize(CA::MetalLayer* layer);
  bool tick(bool singleFrame);
  const std::string& error() const { return error_; }
  void key(char key, bool down);
  void clearKeys() { held_.reset(); }
  void orbit(float x, float y) { camera_.orbit(x, y); }
  void scrollTrackpad(float points) { camera_.scrollTrackpad(points); }
  void zoom(float steps) { camera_.zoom(steps); }

private:
  std::string screenshotPath_;
  std::string error_;
  bool fail(std::string reason) {
    error_ = std::move(reason);
    return false;
  }
  void* window_;
  CA::MetalLayer* layer_ = nullptr;
  NS::SharedPtr<MTL::Device> device_;
  NS::SharedPtr<MTL::CommandQueue> queue_;
  NS::SharedPtr<MTL::Library> library_;
  WorldBounds world_{};
  OrbitCamera camera_{world_};
  Renderer renderer_;
  Atmosphere atmosphere_;
  SimulationSettings settings_;
  Toolbar toolbar_;
  Performance perf_;
  std::bitset<128> held_;
  uint64_t lastInput_ = 0, previousFrame_ = 0;
  bool configureGrid(GridSize grid, std::span<const uint8_t> terrain = {});
  void fileActions();
  void saveScreenshot(MTL::Texture* texture);

  float lastHour_ = -1, lastExtinction_ = -1;
  bool advance(int count, StageProfiler* profile, bool& relight);
};
