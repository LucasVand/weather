#pragma once
#include "performance.hpp"
#include "simulation_settings.hpp"
#include <SDL3/SDL.h>

class Toolbar {
public:
  bool paused = true;
  bool showGrid = false;
  bool initialize(SDL_Window* window, MTL::Device* device);
  bool handle(const SDL_Event& event);
  void frame(SimulationSettings& settings);
  void draw(MTL::RenderCommandEncoder* encoder, MTL::Texture* target);
  void updatePerformance(const Performance&, double fps, double steps, double peak);
  ~Toolbar();

private:
  struct ImGuiContext* context_ = nullptr;
  NS::SharedPtr<MTL::Texture> atlas_;
  bool showStats_ = false;
  char stats_[768] = "Measuring performance...";
};
