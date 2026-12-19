#include "simulation/atmosphere.hpp"
#include <algorithm>

// Steps in one update share the last resolved sunlight for surface energy.
// Refresh it for the next update and for drawing after the final step.
class Atmosphere::Update {
  Atmosphere& simulation;
  const GridSize grid;
  MTL::CommandBuffer* command;
  SimulationSettings& settings;
  WeatherParameters& w;
  StageProfiler* profile;
  MTL::ComputeCommandEncoder* encoder = nullptr;

public:
  Update(Atmosphere& owner, MTL::CommandBuffer* buffer, SimulationSettings& options,
         StageProfiler* profiler)
      : simulation(owner), grid(owner.grid_), command(buffer), settings(options), w(options.weather),
        profile(profiler) {}

  void encode(int steps, bool sample) {
    if (settings.reset) {
      simulation.clearDiagnostics(settings);
      reset();
      // Supply a valid incoming-light field if this reset also advances time.
      if (steps) {
        buildHierarchy();
        prepareVolume();
      }
      if (sample)
        measure();
    }
    for (int i = 0; i < steps; ++i) {
      transport();
      solvePressure();
      projectAndMoveWater();
    }
    // A lighting-only refresh can reuse the existing volume hierarchy.
    if (settings.reset || steps || simulation.hierarchyWaterScale_ != w.waterScale)
      buildHierarchy();
    prepareVolume();
    if (sample && !simulation.measurement_)
      measure();
    finish();
  }

  void diagnosticsOnly() {
    measure();
    finish();
  }

private:
  void finish() {
    if (!profile)
      encoder->popDebugGroup();
    encoder->endEncoding();
  }

  // Sampled frames require a fresh set of bindings at each timestamp boundary.
  void begin(Stage stage, unsigned calls = 1) {
    if (encoder && !profile) {
      encoder->popDebugGroup();
      encoder->pushDebugGroup(stageLabel(stage));
      return;
    }
    if (encoder)
      encoder->endEncoding();
    encoder = profile ? profile->compute(command, stage, calls) : command->computeCommandEncoder();
    encoder->setLabel(profile ? stageLabel(stage)
                              : metalLabel("Weather / Simulation and volume preparation"));
    if (!profile)
      encoder->pushDebugGroup(stageLabel(stage));
    encoder->setBuffer(simulation.surfaceTemperature_.get(), 0, BufferSurfaceTemperature);
    encoder->setBuffer(simulation.heightAboveGround_.get(), 0, BufferHeightAboveGround);
    encoder->setBuffer(simulation.walls_.get(), 0, BufferWalls);
    encoder->setBuffer(simulation.layers_.get(), 0, BufferLayers);
    encoder->setBuffer(simulation.terrain_.get(), 0, BufferTerrain);
    encoder->setBuffer(simulation.divergenceField_.get(), 0, BufferDivergence);
    encoder->setBuffer(simulation.budget_.get(), 0, BufferWaterBudget);
    encoder->setBuffer(simulation.liquid_.get(), 0, BufferLiquid);
    encoder->setBuffer(simulation.remainder_.get(), 0, BufferRemainder);
    encoder->setBuffer(simulation.flux_.get(), 0, BufferFlux);
    encoder->setTexture(simulation.volume_.get(), 0);
    encoder->setBytes(&w, sizeof(w), BufferParameters);
    encoder->setBuffer(simulation.field_.get(), 0, BufferInput);
    encoder->setBuffer(simulation.temporary_.get(), 0, BufferOutput);
    encoder->setBuffer(simulation.scratch_.get(), 0, BufferDeposits);
  }
  void dispatch(const Pipeline& pipeline) {
    encoder->setComputePipelineState(pipeline.get());
    encoder->setBuffer(simulation.pressure_.get(), 0, BufferPressure);
    encoder->dispatchThreads(MTL::Size(grid.width, grid.height, grid.width), MTL::Size(8, 4, 4));
  }
  void measure() {
    begin(Stage::Diagnostics);
    encoder->setBuffer(simulation.field_.get(), 0, BufferInput);
    encoder->setBuffer(simulation.totals_.get(), 0, BufferColumnTotals);
    encoder->setComputePipelineState(simulation.measure_.get());
    encoder->dispatchThreads(MTL::Size(grid.width, grid.width, 1), MTL::Size(8, 8, 1));
    simulation.measurement_ = NS::RetainPtr(command);
  }
  void reset() {
    std::copy_n(settings.startingTemperature, ProfileLevels, w.temperature);
    w.time = 0;
    begin(Stage::Initialize);
    encoder->setBytes(&w, sizeof(w), BufferParameters);
    encoder->setBuffer(simulation.field_.get(), 0, BufferOutput);
    encoder->setComputePipelineState(simulation.buildLayers_.get());
    encoder->dispatchThreads(MTL::Size(grid.height, 1, 1), MTL::Size(32, 1, 1));
    dispatch(simulation.initialize_);
    dispatch(simulation.buildWalls_);
    simulation.liquidTiles_.reset();
  }
  void transport() {
    begin(Stage::Transport);
    encoder->setBuffer(simulation.circulation_.get(), 0, BufferCirculation);
    w.time += float(StepSeconds);
    if (w.cycle)
      w.hour = std::fmod(w.hour + settings.solarSpeed * float(StepSeconds) / 3600.0f, 24.0f);
    encoder->setBytes(&w, sizeof(w), BufferParameters);
    encoder->setBuffer(simulation.field_.get(), 0, BufferInput);
    encoder->setBuffer(simulation.temporary_.get(), 0, BufferOutput);
    // The unit field is shared across the band. Strength and axis are applied at lookup.
    if (w.convergence > 0 && (w.convergenceDepth != simulation.cachedDepth_ ||
                              w.convergenceCenter != simulation.cachedCenter_)) {
      encoder->setComputePipelineState(simulation.buildCirculation_.get());
      encoder->dispatchThreads(MTL::Size(grid.width, grid.height, 1), MTL::Size(16, 8, 1));
      simulation.cachedDepth_ = w.convergenceDepth;
      simulation.cachedCenter_ = w.convergenceCenter;
    }
    dispatch(simulation.transport_);
  }

  void solvePressure() {
    begin(Stage::Divergence);
    encoder->setBuffer(simulation.temporary_.get(), 0, BufferInput);
    dispatch(simulation.divergence_);
    if (!settings.multigrid) {
      relaxPressure(settings.iterations);
      return;
    }
    const int first = settings.iterations / 2;
    relaxPressure(first);
    correctCoarseGrid();
    relaxPressure(settings.iterations - first);
  }

  void relaxPressure(int iterations) {
    if (!iterations)
      return;
    begin(Stage::Jacobi, iterations);
    constexpr int edge = PressureTile;
    const bool paired =
        simulation.jacobiPair_ &&
        simulation.jacobiPair_->maxTotalThreadsPerThreadgroup() >= edge * edge * edge;
    while (iterations > 0) {
      encoder->setBuffer(simulation.scratch_.get(), 0, BufferNextPressure);
      if (paired && iterations >= 2) {
        encoder->setComputePipelineState(simulation.jacobiPair_.get());
        encoder->setBuffer(simulation.pressure_.get(), 0, BufferPressure);
        encoder->dispatchThreads(MTL::Size(grid.width, grid.height, grid.width),
                                 MTL::Size(edge, edge, edge));
        iterations -= 2;
      } else {
        dispatch(simulation.jacobi_);
        --iterations;
      }
      std::swap(simulation.pressure_, simulation.scratch_);
    }
  }
  void correctCoarseGrid() {
    begin(Stage::Restrict);
    auto coarsePass = [&](const Pipeline& pipeline) {
      encoder->setComputePipelineState(pipeline.get());
      encoder->setBuffer(simulation.correction_.get(), 0, BufferCorrection);
      encoder->dispatchThreads(MTL::Size(grid.width / 2, grid.height / 2, grid.width / 2),
                               MTL::Size(8, 4, 4));
    };
    encoder->setBuffer(simulation.pressure_.get(), 0, BufferPressure);
    encoder->setBuffer(simulation.coarseRhs_.get(), 0, BufferCoarseRhs);
    coarsePass(simulation.restrict_);
    begin(Stage::Relax);
    encoder->setBuffer(simulation.coarseRhs_.get(), 0, BufferCoarseRhs);
    for (int j = 0; j < 12; ++j) {
      encoder->setBuffer(simulation.coarseNext_.get(), 0, BufferNextCorrection);
      coarsePass(simulation.relax_);
      std::swap(simulation.correction_, simulation.coarseNext_);
    }
    begin(Stage::Correct);
    encoder->setBuffer(simulation.coarseRhs_.get(), 0, BufferCoarseRhs);
    encoder->setBuffer(simulation.correction_.get(), 0, BufferCorrection);
    dispatch(simulation.correct_);
  }
  void projectAndMoveWater() {
    begin(Stage::Projection);
    encoder->setBuffer(simulation.temporary_.get(), 0, BufferInput);
    encoder->setBuffer(simulation.field_.get(), 0, BufferOutput);
    // The pressure scratch buffer is free until the next pressure solve.
    encoder->setBuffer(simulation.scratch_.get(), 0, BufferDeposits);
    simulation.liquidTiles_.bindProjection(encoder);
    dispatch(simulation.project_);
    begin(Stage::LiquidTiles);
    simulation.liquidTiles_.build(encoder);
    begin(Stage::Faces);
    simulation.liquidTiles_.dispatch(encoder, simulation.liquidFaces_.get());
    begin(Stage::Liquid);
    simulation.liquidTiles_.dispatch(encoder, simulation.moveLiquid_.get());
  }
  void buildHierarchy() {
    begin(Stage::Occupancy);
    simulation.hierarchy_.build(encoder, simulation.field_.get(), simulation.terrain_.get(),
                                simulation.liquid_.get(), w.waterScale);
    simulation.hierarchyWaterScale_ = w.waterScale;
  }
  void prepareVolume() {
    // The equinox sun is above the horizon from 06:00 to 18:00.
    if (w.hour > 6 && w.hour < 18) {
      begin(Stage::SunTransmission);
      encoder->setBuffer(simulation.hierarchy_.nodes(), 0, BufferOccupancy);
      encoder->setBytes(&w, sizeof(w), BufferParameters);
      encoder->setBuffer(simulation.field_.get(), 0, BufferInput);
      encoder->setTexture(simulation.transmissionGrid_.get(), 1);
      dispatch(simulation.transmission_);

      begin(Stage::SunMap);
      encoder->setComputePipelineState(simulation.sunMap_.get());
      encoder->setTexture(simulation.transmissionGrid_.get(), 1);
      encoder->setTexture(simulation.shadowMap_.get(), 2);
      encoder->dispatchThreads(MTL::Size(grid.width, grid.width, 1), MTL::Size(8, 8, 1));
    }
    begin(Stage::Illumination);
    encoder->setBuffer(simulation.hierarchy_.nodes(), 0, BufferOccupancy);
    encoder->setBytes(&w, sizeof(w), BufferParameters);
    encoder->setBuffer(simulation.field_.get(), 0, BufferInput);
    encoder->setTexture(simulation.transmissionGrid_.get(), 1);
    encoder->setTexture(simulation.shadowMap_.get(), 2);
    dispatch(simulation.light_);
  }
};

void Atmosphere::update(MTL::CommandBuffer* command, SimulationSettings& settings, int steps,
                        StageProfiler* profile, bool sample) {
  Update(*this, command, settings, profile).encode(steps, sample && settings.diagnosticsEnabled);
}

void Atmosphere::sampleDiagnostics(MTL::CommandBuffer* command, SimulationSettings& settings,
                                   StageProfiler* profile) {
  if (settings.diagnosticsEnabled && !measurement_)
    Update(*this, command, settings, profile).diagnosticsOnly();
}
