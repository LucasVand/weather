#pragma once
#include "rendering/orbit_camera.hpp"
#include "rendering/terrain_mesh.hpp"
#include "rendering/world_bounds.hpp"
#include "simulation/simulation_settings.hpp"

class Toolbar;
class Atmosphere;
class AirSimulation;

struct Scene {
  const WorldBounds& world;
  const OrbitCamera::Frame& camera;
  const SimulationSettings& settings;
  const Atmosphere& atmosphere;
  const AirSimulation& air;
  Toolbar& toolbar;
  bool relight;
};

class Renderer {
public:
  bool initialize(MTL::Device*, MTL::Library*, MTL::PixelFormat);
  bool rebuildTerrain(MTL::Buffer* terrain) { return mesh_.rebuild(terrain); }
  bool draw(MTL::CommandBuffer*, MTL::Texture*, const Scene&, StageProfiler*);

private:
  using Pipeline = NS::SharedPtr<MTL::RenderPipelineState>;
  std::array<Pipeline, size_t(Stage::Count)> pipelines_;
  TerrainMesh mesh_;
  NS::SharedPtr<MTL::Texture> radiance_, limits_;
  NS::SharedPtr<MTL::Buffer> lakeHits_, lakeQueue_;
  NS::SharedPtr<MTL::ComputePipelineState> lakeRays_;
  void shadeLakeHits(MTL::CommandBuffer*, const Scene&, StageProfiler*);
  bool drawWeatherLayers(MTL::CommandBuffer*, MTL::Texture*, const Scene&, StageProfiler*);
  NS::SharedPtr<MTL::ComputePipelineState> skyScattering_;
  NS::SharedPtr<MTL::Texture> skyLut_;
  float cachedHour_ = -1;
  void updateSky(MTL::CommandBuffer* command, float hour, StageProfiler* profile);
  NS::SharedPtr<MTL::Texture> blank_;
};
