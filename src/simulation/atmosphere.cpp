#include "simulation/atmosphere.hpp"

bool Atmosphere::initialize(MTL::Device* device, MTL::Library* library) {
  moistureOutflow_ = makeComputePipeline(device, library, Stage::Outflow, "moistureOutflow");
  liquidFaces_ = makeComputePipeline(device, library, Stage::Faces, "liquidFaces");
  moveLiquid_ = makeComputePipeline(device, library, Stage::Liquid, "moveLiquid");
  restrict_ = makeComputePipeline(device, library, Stage::Restrict, "restrictResidual");
  relax_ = makeComputePipeline(device, library, Stage::Relax, "relaxCoarse");
  correct_ = makeComputePipeline(device, library, Stage::Correct, "applyCorrection");
  coarseRhs_ = makeLabeledBuffer(device, "Pressure / Coarse residual and air cell count", cells,
                                 MTL::ResourceStorageModePrivate);
  correction_ = makeLabeledBuffer(device, "Pressure / Coarse correction A", cells / 2,
                                  MTL::ResourceStorageModePrivate);
  coarseNext_ = makeLabeledBuffer(device, "Pressure / Coarse correction B", cells / 2,
                                  MTL::ResourceStorageModePrivate);
  initialize_ = makeComputePipeline(device, library, Stage::Initialize, "initializeWeather");
  transport_ = makeComputePipeline(device, library, Stage::Transport, "transport");
  divergence_ = makeComputePipeline(device, library, Stage::Divergence, "divergencePass");
  jacobi_ = makeComputePipeline(device, library, Stage::Jacobi, "jacobi");
  jacobiPair_ = makeComputePipeline(device, library, Stage::JacobiPair, "jacobiPair");
  project_ = makeComputePipeline(device, library, Stage::Projection, "projectRain");
  dye_ = makeComputePipeline(device, library, Stage::Dye, "shiftDye");
  measure_ = makeComputePipeline(device, library, Stage::Diagnostics, "measureWeather");
  dyeRead_ =
      makeLabeledBuffer(device, "Dye / Tracer A", 256 * 128 * 4, MTL::ResourceStorageModePrivate);
  dyeWrite_ =
      makeLabeledBuffer(device, "Dye / Tracer B", 256 * 128 * 4, MTL::ResourceStorageModePrivate);
  totals_ = makeLabeledBuffer(device, "Diagnostics / Column and basin totals",
                              CellsAcross * CellsAcross * 48, MTL::ResourceStorageModeShared);
  transmission_ = makeComputePipeline(device, library, Stage::SunTransmission, "sunTransmission");
  sunMap_ = makeComputePipeline(device, library, Stage::SunMap, "traceSunMap");
  light_ = makeComputePipeline(device, library, Stage::Illumination, "illuminate");
  auto buffer = [&](const char* label, unsigned bytes) {
    return makeLabeledBuffer(device, label, cells * bytes, MTL::ResourceStorageModePrivate);
  };
  field_ = buffer("Weather / Air velocity, temperature and moisture", 32);
  temporary_ = buffer("Weather / Transported air before projection", 32);
  terrain_ = makeLabeledBuffer(device, "Weather / Terrain material IDs", cells,
                               MTL::ResourceStorageModeShared);
  pressure_ = buffer("Pressure / Fine grid A and rain deposits", 4);
  scratch_ = buffer("Pressure / Fine grid B and rain deposits", 4);
  divergenceField_ = buffer("Weather / Divergence and moisture outflow scale", 4);
  budget_ = buffer("Water / Evaporation and precipitation totals", 8);
  liquid_ = buffer("Water / Liquid depth per cell", 4);
  remainder_ = buffer("Water / Liquid rounding remainder", 4);
  flux_ = buffer("Water / Face flux and pressure wall flags", 16);
  auto desc = NS::TransferPtr(MTL::TextureDescriptor::alloc()->init());
  desc->setTextureType(MTL::TextureType3D);
  desc->setWidth(CellsAcross);
  desc->setHeight(CellsHigh);
  desc->setDepth(CellsAcross);
  desc->setPixelFormat(MTL::PixelFormatRGBA16Float);
  desc->setStorageMode(MTL::StorageModePrivate);
  desc->setUsage(MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite);
  auto texture = [&](const char* label) {
    auto result = NS::TransferPtr(device->newTexture(desc.get()));
    if (result)
      result->setLabel(metalLabel(label));
    return result;
  };
  volume_ = texture("Lighting / World extinction, sunlight and rain");
  desc->setPixelFormat(MTL::PixelFormatR16Float);
  transmissionGrid_ = texture("Lighting / Local sun transmission");
  shadowMap_ = texture("Lighting / Sun-aligned volumetric shadow map");
  return transmission_ && sunMap_ && transmissionGrid_ && shadowMap_ &&
         moistureOutflow_ && liquidFaces_ && moveLiquid_ && remainder_ && liquid_ && flux_ &&
         restrict_ && relax_ && correct_ && coarseRhs_ && correction_ && coarseNext_ && measure_ &&
         totals_ && dye_ && dyeRead_ && dyeWrite_ && initialize_ && transport_ && divergence_ &&
         jacobi_ && project_ && light_ && hierarchy_.initialize(device, library) && field_ &&
         temporary_ && terrain_ && pressure_ && scratch_ && divergenceField_ && budget_ && volume_;
}

void Atmosphere::shiftDye(MTL::CommandBuffer* command, SimulationSettings& settings, int steps,
                          StageProfiler* profile) {
  auto encoder = profile ? profile->compute(command, Stage::Dye) : command->computeCommandEncoder();
  encoder->setLabel(dye_->label());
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

void Atmosphere::collect(SimulationSettings& settings) {
  if (!measurement_ || measurement_->status() < MTL::CommandBufferStatusCompleted)
    return;
  bool completed = measurement_->status() == MTL::CommandBufferStatusCompleted;
  measurement_.reset();
  if (!completed)
    return;
  auto data = static_cast<const float*>(totals_->contents());
  double sums[8] = {};
  for (int i = 0; i < CellsAcross * CellsAcross; ++i)
    for (int j = 0; j < 8; ++j)
      sums[j] += data[i * 8 + j];
  double basinWater = 0, basinCells = 0;
  const auto basin = data + CellsAcross * CellsAcross * 8;
  for (int i = 0; i < CellsAcross * CellsAcross; ++i) {
    sums[7] += basin[4 * i + 2];
    basinWater += basin[4 * i] + basin[4 * i + 1] * basin[4 * i + 2];
    basinCells += basin[4 * i + 1];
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
                      sums[7] / area,
                      basinCells ? basinWater / basinCells : 0};
  const auto& m = settings.metrics;
  std::snprintf(settings.diagnostics, sizeof(settings.diagnostics),
                "Domain means (mm)   Air %.3f   Cloud %.3f\n"
                "Liquid %.4f   Evap %.4f   Rain %.5f\n"
                "Basin %.3f mm   Water drift %+.5f mm\nRMS divergence %.2e -> %.2e /s",
                m.water, m.cloud, m.liquid, m.input, m.rain, m.basinDepth, m.drift, m.before,
                m.after);
}
