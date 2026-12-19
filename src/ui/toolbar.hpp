#pragma once
#include "gpu/performance.hpp"
#include "simulation/simulation_settings.hpp"
#include <SDL3/SDL.h>
#include <string>
#include "ui/mac_menu.hpp"
#include <array>

class OrbitCamera;

class Toolbar {
public:
  bool sampleGpu() const { return panels_[MacMenu::Performance].window && gpuSampling_; }
  enum class TerrainAction { None, Load, Save, Generated };
  TerrainAction terrainAction = TerrainAction::None;
  std::string environmentPath;
  GridSize generatedGrid;
  bool paused = true;
  bool showGrid = false;
  bool initialize(SDL_Window* window, MTL::Device* device);
  bool handle(const SDL_Event& event);
  void frame(SimulationSettings& settings, OrbitCamera& camera, const OrbitCamera& defaultCamera);
  void drawPanels(MTL::CommandBuffer*, MTL::RenderPipelineState*, StageProfiler*);
  void draw(MTL::RenderCommandEncoder* encoder, MTL::Texture* target);
  void recordPerformance(const Performance&, Uint64 now, double frameMs, unsigned steps);
  ~Toolbar();

private:
  struct ImGuiContext* context_ = nullptr;
  NS::SharedPtr<MTL::Texture> atlas_;
  struct Panel {
    SDL_Window* window = nullptr;
    SDL_MetalView view = nullptr;
    ImGuiContext* context = nullptr;
    void close();
  };
  std::array<Panel, MacMenu::PanelCount> panels_{};
  void open(MacMenu::Action action);
  void simulationPanel(SimulationSettings&, MacMenu::Action);
  void terrainPanel(SimulationSettings&);
  void encode(MTL::RenderCommandEncoder*, MTL::Texture*);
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
