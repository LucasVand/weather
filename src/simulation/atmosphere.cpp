#include "simulation/atmosphere.hpp"

bool Atmosphere::initialize(MTL::Device* device, const GridLibrary& library) {
  grid_ = library.grid;
  const auto cells = grid_.cells();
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
  measure_ = makeComputePipeline(device, library, Stage::Diagnostics, "measureWeather");
  totals_ = makeLabeledBuffer(device, "Diagnostics / Column and basin totals",
                              grid_.width * grid_.width * 48, MTL::ResourceStorageModeShared);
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
  divergenceField_ = buffer("Weather / Velocity divergence", 4);
  budget_ = buffer("Water / Evaporation and precipitation totals", 8);
  liquid_ = buffer("Water / Liquid depth per cell", 4);
  remainder_ = buffer("Water / Liquid rounding remainder", 4);
  flux_ = buffer("Water / Face flux", 16);
  buildCirculation_ = makeComputePipeline(device, library, Stage::Transport, "buildCirculation");
  circulation_ = makeLabeledBuffer(device, "Wind / Cross-band and vertical unit velocities",
                                   grid_.width * grid_.height * 2 * sizeof(float),
                                   MTL::ResourceStorageModePrivate);
  cachedDepth_ = -1;
  buildWalls_ = makeComputePipeline(device, library, Stage::Initialize, "buildWalls");
  buildLayers_ = makeComputePipeline(device, library, Stage::Initialize, "buildLayers");
  surfaceTemperature_ = buffer("Weather / Surface skin temperature (K)", 4);
  walls_ = buffer("Weather / Terrain boundary masks", 1);
  heightAboveGround_ = buffer("Weather / Boundary layer height above ground (cells)", 1);
  layers_ = makeLabeledBuffer(device, "Weather / Reference atmosphere by altitude",
                              grid_.height * 3 * sizeof(float), MTL::ResourceStorageModePrivate);
  auto desc = NS::TransferPtr(MTL::TextureDescriptor::alloc()->init());
  desc->setTextureType(MTL::TextureType3D);
  desc->setWidth(grid_.width);
  desc->setHeight(grid_.height);
  desc->setDepth(grid_.width);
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
  return buildCirculation_ && circulation_ &&
         surfaceTemperature_ && buildWalls_ && buildLayers_ && walls_ && heightAboveGround_ && layers_ &&
         liquidTiles_.initialize(device, library) && transmission_ && sunMap_ &&
         transmissionGrid_ && shadowMap_ &&
         liquidFaces_ && moveLiquid_ && remainder_ && liquid_ && flux_ &&
         restrict_ && relax_ && correct_ && coarseRhs_ && correction_ && coarseNext_ && measure_ &&
         totals_ && initialize_ && transport_ && divergence_ &&
         jacobi_ && project_ && light_ && hierarchy_.initialize(device, library) && field_ &&
         temporary_ && terrain_ && pressure_ && scratch_ && divergenceField_ && budget_ && volume_;
}

bool Atmosphere::installTerrain(std::span<const uint8_t> ids) {
  if (ids.size() != size_t(grid_.cells()))
    return false;
  // In-flight draws may still reference the old grid.
  auto grid = makeLabeledBuffer(terrain_->device(), "Weather / Imported terrain material IDs",
                                ids.data(), ids.size(), MTL::ResourceStorageModeShared);
  if (!grid)
    return false;
  terrain_ = std::move(grid);
  return true;
}

bool Atmosphere::diagnosticsDue(SimulationSettings& settings, int steps, uint64_t nowMs) {
  if (settings.reset || !settings.diagnosticsEnabled || settings.mode != SimulationMode::Weather) {
    if (nextDiagnostics_ || measurement_ || hasBaseline_)
      clearDiagnostics(settings);
    nextDiagnostics_ = 0;
    diagnosticsDirty_ = false;
    if (!settings.diagnosticsEnabled || settings.mode != SimulationMode::Weather)
      return false;
  }

  // A newly enabled panel needs a sample even while paused. Keep a pending
  // change until it has been measured, including the final step before pause.
  diagnosticsDirty_ |= steps > 0 || !nextDiagnostics_;
  if (!diagnosticsDirty_ || measurement_ || nowMs < nextDiagnostics_)
    return false;
  nextDiagnostics_ = nowMs + 500;
  diagnosticsDirty_ = settings.reset && steps > 0; // Reset samples precede stepping.
  return true;
}

void Atmosphere::clearDiagnostics(SimulationSettings& settings) {
  measurement_.reset();
  hasBaseline_ = false;
  settings.metrics = {};
  settings.diagnostics[0] = 0;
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
  for (int i = 0; i < grid_.width * grid_.width; ++i)
    for (int j = 0; j < 8; ++j)
      sums[j] += data[i * 8 + j];
  double basinWater = 0, basinCells = 0;
  const auto basin = data + grid_.width * grid_.width * 8;
  for (int i = 0; i < grid_.width * grid_.width; ++i) {
    sums[7] += basin[4 * i + 2];
    basinWater += basin[4 * i] + basin[4 * i + 1] * basin[4 * i + 2];
    basinCells += basin[4 * i + 1];
  }
  if (!hasBaseline_) {
    initialWater_ = sums[0] + sums[7];
    hasBaseline_ = true;
  }
  const double area = grid_.width * grid_.width;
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
