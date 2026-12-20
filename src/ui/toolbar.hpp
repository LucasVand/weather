#pragma once
#include "gpu/performance.hpp"
#include "simulation/simulation_settings.hpp"
#include <string>
#include "ui/mac_menu.hpp"
#include <array>

class OrbitCamera;

class Toolbar {
public:
  bool sampleGpu() const { return showStats_ && gpuSampling_; }
  enum class TerrainAction { None, Load, Save, Generated };
  TerrainAction terrainAction = TerrainAction::None;
  std::string environmentPath;
  GridSize generatedGrid;
  bool exportScreenshot = false;
  bool paused = true;
  bool showBounds = false;
  bool showGrid = false;
  int scenePreset = -1;
  std::optional<float> sceneHour;
  bool initialize(void* window);
  void frame(SimulationSettings& settings, OrbitCamera& camera);
  void recordPerformance(const Performance&, uint64_t now, double frameMs, unsigned steps);
  ~Toolbar();

private:
  void* interface_ = nullptr;
  bool showStats_ = false;
  int performanceTab_ = 0;
  void performancePanel(struct NativeForm& form);
  void setSampling(bool enabled);
  bool gpuSampling_ = true;
  void refreshPerformance();
  bool framePercent_ = false;
  double stageFrameMs_ = 0;
  float snapshotSeconds_ = 0;
  PerformanceWindow history_;
  uint64_t lastRefresh_ = 0;
  StageTimes renderSnapshot_{};
  bool steppedSinceRefresh_ = false;
  StageTimes simulationSnapshot_{};
  bool hasSimulationSample_ = false;
  Timing input_, wait_, encode_;
  Timing gpuSimulation_, gpuRender_, cpu_;
  double fps_ = 0, steps_ = 0, peak_ = 0;
  bool available_ = false;
};
