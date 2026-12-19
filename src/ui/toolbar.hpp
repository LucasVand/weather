#pragma once
#include "gpu/performance.hpp"
#include "simulation/simulation_settings.hpp"
#include <SDL3/SDL.h>
#include <string>

class OrbitCamera;

class Toolbar {
public:
  bool sampleGpu() const { return showStats_ && gpuSampling_; }
  enum class TerrainAction { None, Load, Save, Generated };
  TerrainAction terrainAction = TerrainAction::None;
  std::string environmentPath;
  GridSize generatedGrid;
  bool paused = true;
  bool showGrid = false;
  bool initialize(SDL_Window* window, MTL::Device* device);
  bool handle(const SDL_Event& event);
  void frame(SimulationSettings& settings, OrbitCamera& camera);
  void draw(MTL::RenderCommandEncoder* encoder, MTL::Texture* target);
  void recordPerformance(const Performance&, Uint64 now, double frameMs, unsigned steps);
  ~Toolbar();

private:
  struct ImGuiContext* context_ = nullptr;
  NS::SharedPtr<MTL::Texture> atlas_;
  enum Page { Wind, Profiles, Physics, Display, Data, PageCount };
  static constexpr const char* pages[PageCount] = {"Wind", "Profiles", "Physics", "Display", "Data"};
  float legendStart_ = 10;
  int requestedPage_ = -1;
  bool showSimulation_ = false;
  void simulationPanel(SimulationSettings& settings);
  bool showStats_ = false;
  bool gpuSampling_ = true;
  void performancePanel();
  void refreshPerformance();
  bool framePercent_ = false;
  double stageFrameMs_ = 0;
  float snapshotSeconds_ = 0;
  PerformanceWindow history_;
  Uint64 lastRefresh_ = 0;
  StageTimes renderSnapshot_{};
  bool steppedSinceRefresh_ = false;
  StageTimes simulationSnapshot_{};
  bool hasSimulationSample_ = false;
  Timing input_, wait_, encode_;
  Timing gpuSimulation_, gpuRender_, cpu_;
  double fps_ = 0, steps_ = 0, peak_ = 0;
  bool available_ = false;
};
