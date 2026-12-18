#pragma once
#include "gpu/performance.hpp"
#include "simulation/simulation_settings.hpp"
#include <SDL3/SDL.h>

class Toolbar {
public:
  bool sampleGpu() const { return showStats_ && gpuSampling_; }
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
  bool gpuSampling_ = true;
  void performancePanel();
  bool framePercent_ = false;
  double stageFrameMs_ = 0;
  StageHistory stageHistory_;
  StageTimes simulationSnapshot_{};
  bool hasSimulationSample_ = false;
  Timing input_, wait_, encode_;
  Timing gpuSimulation_, gpuRender_, cpu_;
  double fps_ = 0, steps_ = 0, peak_ = 0;
  bool available_ = false;
};
