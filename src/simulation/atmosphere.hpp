#pragma once
#include "gpu/performance.hpp"
#include "simulation/liquid_tiles.hpp"
#include "simulation/simulation_settings.hpp"
#include "simulation/volume_hierarchy.hpp"
#include <Metal/Metal.hpp>
#include <cmath>
#include <span>
#include <cstdio>

class Atmosphere {
  class Update;
  using Pipeline = NS::SharedPtr<MTL::ComputePipelineState>;
  using Buffer = NS::SharedPtr<MTL::Buffer>;
  Pipeline liquidFaces_, moveLiquid_;
  LiquidTiles liquidTiles_;
  Pipeline buildWalls_, buildLayers_, buildCirculation_;
  Buffer circulation_;
  float cachedDepth_ = -1, cachedCenter_ = -1;
  Buffer walls_, heightAboveGround_, layers_, surfaceTemperature_;
  Buffer liquid_, flux_, remainder_;
  Pipeline restrict_, relax_, correct_;
  Buffer coarseRhs_, correction_, coarseNext_;
  VolumeHierarchy hierarchy_;
  float hierarchyWaterScale_ = -1;
  Pipeline transmission_, sunMap_;
  Pipeline initialize_, transport_, divergence_, jacobi_, jacobiPair_, project_, light_, measure_;
  Buffer field_, temporary_, terrain_, pressure_, scratch_, divergenceField_, budget_;
  Buffer totals_;
  NS::SharedPtr<MTL::CommandBuffer> measurement_;
  double initialWater_ = 0;
  bool hasBaseline_ = false;
  uint64_t nextDiagnostics_ = 0;
  bool diagnosticsDirty_ = false;
  void clearDiagnostics(SimulationSettings& settings);
  NS::SharedPtr<MTL::Texture> volume_, transmissionGrid_, shadowMap_;
  GridSize grid_{};

public:
  bool initialize(MTL::Device* device, const GridLibrary& library);

  void collect(SimulationSettings& settings);

  bool diagnosticsDue(SimulationSettings& settings, int steps, uint64_t nowMs);
  void sampleDiagnostics(MTL::CommandBuffer* command, SimulationSettings& settings,
                         StageProfiler* profile);

  void update(MTL::CommandBuffer* command, SimulationSettings& settings, int steps,
              StageProfiler* profile = nullptr, bool sample = true);

  GridSize grid() const { return grid_; }
  bool installTerrain(std::span<const uint8_t> ids);
  MTL::Buffer* liquid() const { return liquid_.get(); }
  MTL::Buffer* parcels() const { return field_.get(); }
  MTL::Buffer* surfaceTemperature() const { return surfaceTemperature_.get(); }
  MTL::Buffer* terrain() const { return terrain_.get(); }
  MTL::Texture* volume() const { return volume_.get(); }

  void bindLakeRays(MTL::ComputeCommandEncoder* encoder) const {
    encoder->setBuffer(terrain_.get(), 0, BufferTerrain);
    encoder->setBuffer(hierarchy_.nodes(), 0, BufferOccupancy);
    encoder->setTexture(volume_.get(), 0);
  }

  void bindCloudMask(MTL::RenderCommandEncoder* encoder) const {
    encoder->setVertexBuffer(hierarchy_.nodes(), 0, BufferOccupancy);
  }

  void bindWind(MTL::RenderCommandEncoder* encoder) const {
    encoder->setVertexBuffer(field_.get(), 0, 2);
    encoder->setVertexBuffer(terrain_.get(), 0, 3);
  }

  void bind(MTL::RenderCommandEncoder* encoder, const WeatherParameters& w) const {
    encoder->setFragmentBuffer(field_.get(), 0, 0);
    encoder->setFragmentBytes(&w, sizeof(w), 1);
    encoder->setFragmentBuffer(pressure_.get(), 0, 5);
    encoder->setFragmentBuffer(terrain_.get(), 0, 6);
    encoder->setFragmentBuffer(budget_.get(), 0, 7);
    encoder->setFragmentBuffer(liquid_.get(), 0, 12);
    encoder->setFragmentBuffer(hierarchy_.nodes(), 0, BufferOccupancy);
    encoder->setFragmentTexture(volume_.get(), 0);
  }
};
