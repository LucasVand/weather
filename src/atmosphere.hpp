#pragma once
#include "simulation_settings.hpp"
#include <Metal/Metal.hpp>
#include <cmath>
#include <cstdio>

class Atmosphere {
  using Pipeline = NS::SharedPtr<MTL::ComputePipelineState>;
  using Buffer = NS::SharedPtr<MTL::Buffer>;
  Pipeline moistureOutflow_, liquidFaces_, moveLiquid_;
  Buffer liquid_, flux_, remainder_;
  Pipeline restrict_, relax_, correct_;
  Buffer coarseRhs_, correction_, coarseNext_;
  static_assert(CellsAcross % VolumeBlock == 0 && CellsHigh % VolumeBlock == 0);
  Pipeline markVolume_;
  Buffer occupied_;
  Pipeline initialize_, transport_, divergence_, jacobi_, project_, light_, measure_, dye_;
  Buffer field_, temporary_, terrain_, pressure_, scratch_, divergenceField_, budget_;
  Buffer dyeRead_, dyeWrite_, totals_;
  NS::SharedPtr<MTL::CommandBuffer> measurement_;
  double initialWater_ = 0;
  bool baseline_ = false;
  NS::SharedPtr<MTL::Texture> volume_;
  static constexpr unsigned cells = CellsAcross * CellsHigh * CellsAcross;

public:
  bool initialize(MTL::Device *device, MTL::Library *library) {
    auto pipeline = [&](const char *name) {
      auto function =
          NS::TransferPtr(library->newFunction(NS::String::string(name, NS::UTF8StringEncoding)));
      NS::Error *error = nullptr;
      auto result = NS::TransferPtr(device->newComputePipelineState(function.get(), &error));
      if (!result)
        std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
      return result;
    };
    moistureOutflow_ = pipeline("moistureOutflow");
    liquidFaces_ = pipeline("liquidFaces");
    moveLiquid_ = pipeline("moveLiquid");
    restrict_ = pipeline("restrictResidual");
    relax_ = pipeline("relaxCoarse");
    correct_ = pipeline("applyCorrection");
    coarseRhs_ = NS::TransferPtr(device->newBuffer(cells, MTL::ResourceStorageModePrivate));
    correction_ = NS::TransferPtr(device->newBuffer(cells / 2, MTL::ResourceStorageModePrivate));
    coarseNext_ = NS::TransferPtr(device->newBuffer(cells / 2, MTL::ResourceStorageModePrivate));
    initialize_ = pipeline("initializeWeather");
    transport_ = pipeline("transport");
    divergence_ = pipeline("divergencePass");
    jacobi_ = pipeline("jacobi");
    project_ = pipeline("projectRain");
    dye_ = pipeline("shiftDye");
    measure_ = pipeline("measureWeather");
    dyeRead_ = NS::TransferPtr(device->newBuffer(256 * 128 * 4, MTL::ResourceStorageModePrivate));
    dyeWrite_ = NS::TransferPtr(device->newBuffer(256 * 128 * 4, MTL::ResourceStorageModePrivate));
    totals_ = NS::TransferPtr(
        device->newBuffer(CellsAcross * CellsAcross * 48, MTL::ResourceStorageModeShared));
    light_ = pipeline("illuminate");
    markVolume_ = pipeline("markVolume");
    constexpr unsigned blocks = cells / (VolumeBlock * VolumeBlock * VolumeBlock);
    occupied_ = NS::TransferPtr(device->newBuffer(blocks, MTL::ResourceStorageModePrivate));
    auto buffer = [&](unsigned bytes) {
      return NS::TransferPtr(device->newBuffer(cells * bytes, MTL::ResourceStorageModePrivate));
    };
    field_ = buffer(32);
    temporary_ = buffer(32);
    terrain_ = buffer(1);
    pressure_ = buffer(4);
    scratch_ = buffer(4);
    divergenceField_ = buffer(4);
    budget_ = buffer(8);
    liquid_ = buffer(4);
    remainder_ = buffer(4);
    flux_ = buffer(16);
    auto desc = NS::TransferPtr(MTL::TextureDescriptor::alloc()->init());
    desc->setTextureType(MTL::TextureType3D);
    desc->setWidth(CellsAcross);
    desc->setHeight(CellsHigh);
    desc->setDepth(CellsAcross);
    desc->setPixelFormat(MTL::PixelFormatRGBA16Float);
    desc->setStorageMode(MTL::StorageModePrivate);
    desc->setUsage(MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite);
    volume_ = NS::TransferPtr(device->newTexture(desc.get()));
    return moistureOutflow_ && liquidFaces_ && moveLiquid_ && remainder_ && liquid_ && flux_ && restrict_ &&
           relax_ && correct_ && coarseRhs_ && correction_ && coarseNext_ && measure_ && totals_ &&
           dye_ && dyeRead_ && dyeWrite_ && initialize_ && transport_ && divergence_ && jacobi_ &&
           project_ && light_ && markVolume_ && occupied_ && field_ && temporary_ && terrain_ && pressure_ && scratch_ &&
           divergenceField_ && budget_ && volume_;
  }

  void shiftDye(MTL::CommandBuffer *command, SimulationSettings &settings, int steps) {
    auto encoder = command->computeCommandEncoder();
    encoder->setComputePipelineState(dye_.get());
    for (int n = settings.reset ? -1 : 0; n < steps; ++n) {
      int reset = n < 0;
      encoder->setBuffer(dyeRead_.get(), 0, 0);
      encoder->setBuffer(dyeWrite_.get(), 0, 1);
      encoder->setBytes(&reset, sizeof(reset), 2);
      encoder->dispatchThreads(MTL::Size(256, 128, 1), MTL::Size(16, 8, 1));
      std::swap(dyeRead_, dyeWrite_);
      settings.dyeStep = reset ? 0 : (settings.dyeStep + 1) % 256;
    }
    encoder->endEncoding();
  }

  MTL::Buffer *dye() const { return dyeRead_.get(); }

  void collect(SimulationSettings &settings) {
    if (!measurement_ || measurement_->status() < MTL::CommandBufferStatusCompleted)
      return;
    bool completed = measurement_->status() == MTL::CommandBufferStatusCompleted;
    measurement_.reset();
    if (!completed)
      return;
    auto data = static_cast<const float *>(totals_->contents());
    double sums[8] = {};
    for (int i = 0; i < CellsAcross * CellsAcross; ++i)
      for (int j = 0; j < 8; ++j)
        sums[j] += data[i * 8 + j];
    double basinWater = 0, basinCells = 0;
    const auto basin = data + CellsAcross * CellsAcross * 8;
    for (int i = 0; i < CellsAcross * CellsAcross; ++i) {
      sums[7] += basin[4*i+2];
      basinWater += basin[4*i] + basin[4*i+1] * basin[4*i+2];
      basinCells += basin[4*i+1];
    }
    if (baseline_)
      initialWater_ = sums[0] + sums[7];
    const double area = CellsAcross * CellsAcross;
    settings.metrics = {sums[0] / area,
                        sums[3] / area,
                        sums[1] / area,
                        sums[2] / area,
                        (sums[0] + sums[7] - initialWater_) / area,
                        std::sqrt(sums[4] / sums[6]),
                        std::sqrt(sums[5] / sums[6]),
                        sums[7] / area, basinCells ? basinWater / basinCells : 0};
    const auto &m = settings.metrics;
    std::snprintf(settings.diagnostics, sizeof(settings.diagnostics),
                  "Domain means (mm)   Air %.3f   Cloud %.3f\n"
                  "Liquid %.4f   Evap %.4f   Rain %.5f\n"
                  "Basin %.3f mm   Water drift %+.5f mm\nRMS divergence %.2e -> %.2e /s",
                  m.water, m.cloud, m.liquid, m.input, m.rain, m.basinDepth, m.drift, m.before, m.after);
  }

  void update(MTL::CommandBuffer *command, SimulationSettings &settings, int steps) {
    auto &w = settings.weather;
    auto encoder = command->computeCommandEncoder();
    encoder->setLabel(NS::String::string("Weather and cloud illumination", NS::UTF8StringEncoding));
    encoder->setBuffer(terrain_.get(), 0, 2);
    encoder->setBuffer(divergenceField_.get(), 0, 6);
    encoder->setBuffer(budget_.get(), 0, 7);
    encoder->setBuffer(liquid_.get(), 0, 12);
    encoder->setBuffer(remainder_.get(), 0, 16);
    encoder->setBuffer(flux_.get(), 0, 13);
    encoder->setTexture(volume_.get(), 0);
    auto dispatch = [&](const Pipeline &pipeline) {
      encoder->setComputePipelineState(pipeline.get());
      encoder->setBuffer(pressure_.get(), 0, 4);
      encoder->dispatchThreads(MTL::Size(CellsAcross, CellsHigh, CellsAcross), MTL::Size(8, 4, 4));
    };
    auto measure = [&](bool baseline) {
      encoder->setBuffer(field_.get(), 0, 0);
      encoder->setBuffer(totals_.get(), 0, 8);
      encoder->setComputePipelineState(measure_.get());
      encoder->dispatchThreads(MTL::Size(CellsAcross, CellsAcross, 1), MTL::Size(8, 8, 1));
      measurement_ = NS::RetainPtr(command);
      baseline_ = baseline;
    };
    if (settings.reset) {
      w.time = 0;
      encoder->setBytes(&w, sizeof(w), 3);
      encoder->setBuffer(field_.get(), 0, 1);
      dispatch(initialize_);
      measure(true);
    }
    for (int step = 0; step < steps; ++step) {
      w.time += float(StepSeconds);
      if (w.cycle)
        w.hour = std::fmod(w.hour + settings.solarSpeed * float(StepSeconds) / 3600.0f, 24.0f);
      encoder->setBytes(&w, sizeof(w), 3);
      encoder->setBuffer(field_.get(), 0, 0);
      encoder->setBuffer(temporary_.get(), 0, 1);
      encoder->pushDebugGroup(
          NS::String::string("Transport and moist convection", NS::UTF8StringEncoding));
      // Divergence is computed later in this step, so reuse its storage.
      encoder->setBuffer(divergenceField_.get(), 0, 14);
      dispatch(moistureOutflow_);
      dispatch(transport_);
      encoder->popDebugGroup();
      encoder->pushDebugGroup(NS::String::string("Pressure solution", NS::UTF8StringEncoding));
      encoder->setBuffer(temporary_.get(), 0, 0);
      dispatch(divergence_);
      for (int iteration = 0; iteration < settings.iterations; ++iteration) {
        if (settings.multigrid && iteration == settings.iterations / 2) {
          auto coarsePass = [&](const Pipeline &pipeline) {
            encoder->setComputePipelineState(pipeline.get());
            encoder->setBuffer(correction_.get(), 0, 10);
            encoder->dispatchThreads(MTL::Size(CellsAcross / 2, CellsHigh / 2, CellsAcross / 2),
                                     MTL::Size(8, 4, 4));
          };
          encoder->setBuffer(pressure_.get(), 0, 4);
          encoder->setBuffer(coarseRhs_.get(), 0, 9);
          coarsePass(restrict_);
          for (int j = 0; j < 12; ++j) {
            encoder->setBuffer(coarseNext_.get(), 0, 11);
            coarsePass(relax_);
            std::swap(correction_, coarseNext_);
          }
          encoder->setBuffer(correction_.get(), 0, 10);
          dispatch(correct_);
        }
        encoder->setBuffer(scratch_.get(), 0, 5);
        dispatch(jacobi_);
        std::swap(pressure_, scratch_);
      }
      encoder->setBuffer(field_.get(), 0, 1);
      encoder->popDebugGroup();
      encoder->pushDebugGroup(
          NS::String::string("Projection and rain settling", NS::UTF8StringEncoding));
      // The pressure scratch buffer is free until the next pressure solve.
      encoder->setBuffer(scratch_.get(), 0, 15);
      dispatch(project_);
      dispatch(liquidFaces_);
      dispatch(moveLiquid_);
      encoder->popDebugGroup();
    }
    encoder->setBytes(&w, sizeof(w), 3);
    encoder->setBuffer(field_.get(), 0, 0);
    dispatch(light_);
    encoder->setComputePipelineState(markVolume_.get());
    encoder->setBuffer(occupied_.get(), 0, 17);
    encoder->dispatchThreadgroups(
        MTL::Size(CellsAcross / VolumeBlock, CellsHigh / VolumeBlock, CellsAcross / VolumeBlock),
        MTL::Size(markVolume_->threadExecutionWidth(), 1, 1));
    if (!measurement_)
      measure(false);
    encoder->endEncoding();
  }

  void bindWind(MTL::RenderCommandEncoder *encoder) const {
    encoder->setVertexBuffer(field_.get(), 0, 2);
    encoder->setVertexBuffer(terrain_.get(), 0, 3);
  }

  void bind(MTL::RenderCommandEncoder *encoder, const WeatherParameters &w) const {
    encoder->setFragmentBuffer(field_.get(), 0, 0);
    encoder->setFragmentBytes(&w, sizeof(w), 1);
    encoder->setFragmentBuffer(pressure_.get(), 0, 5);
    encoder->setFragmentBuffer(terrain_.get(), 0, 6);
    encoder->setFragmentBuffer(budget_.get(), 0, 7);
    encoder->setFragmentBuffer(liquid_.get(), 0, 12);
    encoder->setFragmentBuffer(occupied_.get(), 0, 17);
    encoder->setFragmentTexture(volume_.get(), 0);
  }
};
