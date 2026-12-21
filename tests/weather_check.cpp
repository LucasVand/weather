#include "rendering/orbit_camera.hpp"
#include "gpu/grid_memory.hpp"
#include "simulation/weather_presets.hpp"
#include "simulation/condensation.h"
#include "simulation/atmosphere.hpp"
#include "simulation/volume_hierarchy.hpp"
#include "simulation/terrain_file.hpp"
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <stdexcept>
#include <cstring>
#include <numeric>
#include <algorithm>

static void require(bool condition, const char* message) {
  if (!condition)
    throw std::runtime_error(message);
}

static double finish(MTL::CommandBuffer* command) {
  command->commit();
  command->waitUntilCompleted();
  require(command->status() == MTL::CommandBufferStatusCompleted, "GPU command failed");
  return 1000 * (command->GPUEndTime() - command->GPUStartTime());
}

// Sparse markers exercise all six levels, including opposite domain edges,
// a trilinear filter corner and a water-material cell that no longer holds liquid.
static void checkHierarchy(const GridLibrary& library, MTL::CommandQueue* queue) {
  auto device = queue->device();
  VolumeHierarchy hierarchy;
  require(hierarchy.initialize(device, library), "Missing occupancy kernels");
  const int cells = library.grid.cells();
  auto buffer = [&](const char* label, size_t bytes) {
    auto data = makeLabeledBuffer(device, label, bytes, MTL::ResourceStorageModeShared);
    std::memset(data->contents(), 0, bytes);
    return data;
  };
  auto ground = buffer("Hierarchy test / Terrain", cells);
  auto liquid = buffer("Hierarchy test / Liquid", cells * sizeof(float));
  auto field = buffer("Hierarchy test / Air parcels", cells * 32);
  auto nodes = buffer("Hierarchy test / Occupancy readback", hierarchy.nodes()->length());
  struct Marker {
    int x, y, z, flag;
    float mm = 0;
  };
  const Marker markers[] = {
      {0, 0, 0, SolidBlock},
      {library.grid.width - 1, library.grid.height - 1, library.grid.width - 1, LiquidBlock, 1e-6f},
      {24, 2, 12, LiquidBlock | VisibleLiquidBlock, 1.0f},
      {32, 3, 12, SolidBlock},
      {32, 4, 12, LiquidBlock, 0.001f},
      {33, 3, 12, SolidBlock},
      {33, 4, 12, LiquidBlock, 10.0f},
      {36, 3, 12, SolidBlock},
      {36, 4, 12, LiquidBlock | VisibleLiquidBlock, 10.1f},
      {40, 4, 12, LiquidBlock, 0.001f},
      {4, 4, 4, CloudBlock},
      {12, 7, 1, RainBlock},
      {8, 0, 4, WaterMaterialBlock}};
  for (auto m : markers) {
    int i = m.x + library.grid.width * (m.y + library.grid.height * m.z);
    if (m.flag & LiquidBlock)
      static_cast<float*>(liquid->contents())[i] = m.mm;
    else if (m.flag == CloudBlock || m.flag == RainBlock)
      static_cast<float*>(field->contents())[8 * i + (m.flag == CloudBlock ? 6 : 7)] = 0.001f;
    else
      static_cast<unsigned char*>(ground->contents())[i] = m.flag == SolidBlock ? 1 : WaterMaterial;
  }

  auto command = queue->commandBuffer();
  auto encoder = command->computeCommandEncoder();
  hierarchy.build(encoder, field.get(), ground.get(), liquid.get());
  encoder->endEncoding();
  auto copy = command->blitCommandEncoder();
  copy->copyFromBuffer(hierarchy.nodes(), 0, nodes.get(), 0, nodes->length());
  copy->endEncoding();
  finish(command);

  auto bytes = static_cast<const unsigned char*>(nodes->contents());
  size_t offset = 0;
  for (int side = 2; side <= library.grid.height; side *= 2) {
    for (int z = 0; z < library.grid.width; z += side)
      for (int y = 0; y < library.grid.height; y += side)
        for (int x = 0; x < library.grid.width; x += side) {
          int expected = 0;
          for (auto m : markers) {
            auto inside = [&](int margin) {
              return m.x >= x - margin && m.x < x + side + margin && m.y >= y - margin &&
                     m.y < y + side + margin && m.z >= z - margin && m.z < z + side + margin;
            };
            if (inside(0))
              expected |= m.flag;
            if (side >= 4 && (m.flag & (CloudBlock | RainBlock)) && inside(2))
              expected |= FilteredAir;
          }
          require(bytes[offset++] == expected, "Incorrect hierarchical occupancy");
        }
  }
  require(offset == nodes->length(), "Hierarchy size mismatch");
}

// Read sunlight from the same RGBA16Float texture sampled by the renderer.
static void checkWindProfiles() {
  std::array<WindVector, MaxGridHeight> samples;
  auto wind = WindProfile::uniform(10, 350, {});
  wind.levels[1] = {1100, 10, 10};
  wind.sample(samples.data(), {});
  require(std::abs(samples[5].east) < 1e-4f && samples[5].north < -9.8f,
          "Wind bearings must blend across north");
  wind.levels[0].from = 90;
  wind.levels[1].from = 270;
  wind.sample(samples.data(), {});
  require(std::hypot(samples[5].east, samples[5].north) < 1e-4f,
          "Opposing winds should cancel halfway between levels");
  for (auto grid : TerrainFile::presetGrids) {
    for (const auto& preset : WindPresets::choices) {
      auto profile = preset.profile(grid);
      profile.setHeight(1, 99999, grid);
      profile.setHeight(2, 0, grid);
      require(profile.levels.back().metres <= grid.height * CellMetres, "Wind above grid");
      for (int i = 1; i < 4; ++i)
        require(profile.levels[i].metres >= profile.levels[i - 1].metres + CellMetres,
                "Wind levels overlap");
    }
  }
}

static void checkWeatherPresets() {
  using namespace WeatherPresets;
  require(indexOf("default.json") >= 0 && scenarios.size() >= 21,
          "Bundled weather profiles missing");
  auto path = (std::filesystem::temp_directory_path() /
               ("weather-profile-" + std::to_string(getpid()) + ".json"))
                  .string();
  for (const auto& scenario : scenarios) {
    require(save(path, scenario).empty(), "Could not export profile");
    Scenario restored;
    require(load(path, restored).empty(), "Could not read exported profile");
    require(restored.name == scenario.name && restored.parameters.wind == scenario.parameters.wind,
            "Wind or name lost in JSON round trip");
    SimulationSettings settings;
    settings.weather.loadedTerrain = 1;
    settings.weather.overlay = 3;
    settings.reset = false;
    restored.apply(settings);
    require(settings.weather.loadedTerrain && settings.weather.overlay == 3 && !settings.reset,
            "Profile changed terrain, display or reset state");
    require(std::equal(std::begin(settings.weather.humidity), std::end(settings.weather.humidity),
                       scenario.parameters.weather.humidity) &&
                std::equal(std::begin(settings.startingTemperature),
                           std::end(settings.startingTemperature),
                           scenario.parameters.startingTemperature),
            "Atmosphere profiles changed");
  }
  Scenario custom;
  custom.name = "Custom";
  auto& s = custom.parameters;
  s.weather.hour = 18.5f;
  s.weather.cycle = 0;
  s.solarSpeed = 90;
  s.weather.cooling = 0.3f;
  s.weather.threshold = 0.002f;
  s.weather.conversion = 0.1f;
  s.stepsPerFrame = 4;
  s.pressureTolerance = 0.00005f;
  require(save(path, custom).empty(), "Cannot save custom settings");
  Scenario restored;
  auto error = load(path, restored);
  require(error.empty(), error.c_str());
  SimulationSettings result;
  restored.apply(result);
  require(result.weather.hour == 18.5f && !result.weather.cycle && result.solarSpeed == 90 &&
              result.weather.cooling == 0.3f && result.weather.threshold == s.weather.threshold &&
              result.weather.conversion == s.weather.conversion && result.stepsPerFrame == 4 &&
              result.pressureTolerance == s.pressureTolerance,
          "Custom settings lost in export");
  for (auto invalid :
       {"not JSON", "{}",
        R"({"name":"bad","description":"","version":1,"minimumLayers":32,"humidityPercent":[]})"}) {
    std::ofstream(path) << invalid;
    require(!load(path, restored).empty() && restored.name == "Custom",
            "Bad JSON replaced current profile");
  }
  std::filesystem::remove(path);
  const auto& rain = scenarios.at(indexOf("converging-rain-band.json"));
  result.grid = {64, 32};
  rain.apply(result);
  require(result.wind.levels.back().metres == 3200 &&
              std::abs(result.wind.levels.back().speed - 5.84f) < 1e-4f,
          "Shallow terrain changed the rain band's wind gradient");
}

static void checkTerrainBounce(const GridLibrary& library, MTL::CommandQueue* queue) {
  auto pipeline =
      makeComputePipeline(queue->device(), library, Stage::Lighting, "bakeTerrainBounce");
  require(pipeline.get(), "Terrain bounce pipeline failed");
  auto shared = MTL::ResourceStorageModeShared;
  auto ground = makeLabeledBuffer(queue->device(), "Test / Overhang", library.grid.cells(), shared);
  auto links = makeLabeledBuffer(queue->device(), "Test / Bounce links",
                                 2 * TerrainBounceRays * sizeof(uint16_t), shared);
  auto cells = static_cast<uint8_t*>(ground->contents());
  std::fill_n(cells, library.grid.cells(), 0);
  auto cell = [&](int x, int y, int z) {
    return uint32_t(x + library.grid.width * (y + library.grid.height * z));
  };
  // Two upward faces. Only the first has a rock ceiling two cells above its surface.
  for (int z = 4; z <= 20; ++z)
    for (int x = 4; x <= 20; ++x)
      cells[cell(x, 11, z)] = 3;
  const uint32_t faces[] = {cell(12, 8, 12), 3, cell(36, 8, 12), 3};
  cells[faces[0]] = cells[faces[2]] = 3;
  auto command = queue->commandBuffer();
  auto encoder = command->computeCommandEncoder();
  encoder->setComputePipelineState(pipeline.get());
  encoder->setBytes(faces, sizeof(faces), 0);
  encoder->setBuffer(ground.get(), 0, 1);
  encoder->setBuffer(links.get(), 0, 2);
  encoder->dispatchThreads(MTL::Size(2 * TerrainBounceRays, 1, 1), MTL::Size(32, 1, 1));
  encoder->endEncoding();
  finish(command);
  auto hits = static_cast<const uint16_t*>(links->contents());
  for (int k = 0; k < TerrainBounceRays; ++k) {
    require((hits[k] >> 12) == 3 && ((hits[k] >> 4) & 15) == 8,
            "Expected downward ceiling face at y=11");
    require(hits[k + TerrainBounceRays] == 0, "Open sky unexpectedly blocked");
  }
}

// The unit circulation must conserve volume before terrain projection, even
// across the periodic seam and at depths between grid faces.
static void checkCirculation(const GridLibrary& library, MTL::CommandQueue* queue) {
  auto pipeline =
      makeComputePipeline(queue->device(), library, Stage::Transport, "buildCirculation");
  require(pipeline.get(), "Circulation pipeline failed");
  const auto [width, height] = library.grid;
  auto buffer =
      makeLabeledBuffer(queue->device(), "Test / Unit circulation",
                        width * height * 2 * sizeof(float), MTL::ResourceStorageModeShared);
  WeatherParameters w{};
  w.convergenceCenter = 31.25f;
  w.convergenceDepth = 2575;
  auto command = queue->commandBuffer();
  auto encoder = command->computeCommandEncoder();
  encoder->setComputePipelineState(pipeline.get());
  encoder->setBytes(&w, sizeof(w), BufferParameters);
  encoder->setBuffer(buffer.get(), 0, BufferCirculation);
  encoder->dispatchThreads(MTL::Size(width, height, 1), MTL::Size(16, 8, 1));
  encoder->endEncoding();
  finish(command);
  const auto field = static_cast<const float*>(buffer->contents());
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      int i = 2 * (x + width * y);
      int left = 2 * ((x + width - 1) % width + width * y);
      float below = y ? field[i + 1 - 2 * width] : 0;
      float flux = field[i] - field[left] + field[i + 1] - below;
      require(std::abs(flux) < 1e-5f, "Unbalanced circulation flux");
      if (y >= 26)
        require(field[i] == 0 && field[i + 1] == 0, "Circulation above selected depth");
    }
  }
}

// A small flat world isolates the humidity profile, wind spin-up and surface
// energy from mountain lift. At noon the elevated blocker shades (8, 1, 8).
static void checkCondensationLevel() {
  using namespace Condensation;
  for (float t : {-20.f, 0.f, 20.f, 35.f}) {
    float saturated = saturationLog(t);
    require(liftMetres(t, saturated) == 0 && liftMetres(t, saturated + 0.01f) == 0,
            "Saturated air should need no further lift");
    float previous = 0;
    for (float rh : {0.95f, 0.70f, 0.35f}) {
      float vapour = saturated + std::log(rh);
      float lift = liftMetres(t, vapour);
      require(lift > previous && dewPoint(vapour) < t, "Drier parcels should require more lift");
      require(std::abs(saturationLog(t - lift * 0.0098f) - (vapour - lift / 8500.f)) < 1e-5f,
              "Parcel did not saturate at predicted LCL");
      previous = lift;
    }
  }
}

static void checkConditions(MTL::Library* library, MTL::CommandQueue* queue) {
  SimulationSettings settings;
  settings.grid = {64, 32};
  auto& w = settings.weather;
  w.loadedTerrain = 1;
  w.cycle = 0;
  w.hour = 12;
  settings.wind = WindProfile::uniform(5, 180, settings.grid);
  w.humidity[0] = 80;
  w.humidity[1] = 40;
  auto index = [](int x, int y, int z) { return x + 64 * (y + 32 * z); };
  std::vector<uint8_t> ids(settings.grid.cells());
  for (int z = 0; z < 64; ++z)
    for (int x = 0; x < 64; ++x)
      ids[index(x, 0, z)] = 5; // Sand
  ids[index(8, 3, 6)] = 3;     // Rock
  ids[index(16, 0, 8)] = WaterMaterial;
  ids[index(24, 0, 8)] = 7; // Snow
  Atmosphere air;
  auto device = queue->device();
  require(air.initialize(device, GridLibrary(library, settings.grid)) && air.installTerrain(ids),
          "Conditions test setup failed");
  auto readback = makeLabeledBuffer(device, "Conditions test / Air and skin temperatures",
                                    ids.size() * 36, MTL::ResourceStorageModeShared);
  auto update = [&](int steps) {
    auto command = queue->commandBuffer();
    air.update(command, settings, steps);
    auto blit = command->blitCommandEncoder();
    blit->copyFromBuffer(air.parcels(), 0, readback.get(), 0, ids.size() * 32);
    blit->copyFromBuffer(air.surfaceTemperature(), 0, readback.get(), ids.size() * 32,
                         ids.size() * 4);
    blit->endEncoding();
    finish(command);
    settings.reset = false;
  };
  update(0);
  const auto data = static_cast<const float*>(readback->contents());
  const auto probe = data + 8 * index(32, 5, 32);
  require(probe[0] == 0 && probe[1] == 0 && probe[2] == 0, "Wind must start calm");
  double c = probe[4] - 273.15;
  double es = 610.94 * std::exp(17.625 * c / (c + 243.04));
  double saturation = 0.622 * es / (101325 * std::exp(-550.0 / 8500) - es);
  require(std::abs(probe[5] / saturation - 0.58) < 1e-5, "Incorrect RH at 550 m");
  auto skin = [&](int x) { return data[8 * ids.size() + index(x, 1, 8)]; };
  float start = skin(32);
  update(1);
  require(probe[2] > 0 && probe[2] < 0.1 && std::abs(probe[0]) < 1e-5,
          "Southerly wind must ramp toward north");
  require(skin(32) > start && skin(32) > skin(8) && skin(32) > skin(16) && skin(32) > skin(24),
          "Sunlit sand must warm faster than shaded sand, water and snow");
  settings.wind = WindProfile::uniform(5, 270, settings.grid);
  update(1);
  require(probe[0] > 0, "Live westerly wind change must accelerate air eastward");
  settings.reset = true;
  w.hour = 0;
  update(1);
  require(skin(32) < start, "Surface should cool at night after reset");

  // Wind shear blends vectors rather than interpolating bearings through south.
  settings.wind = WindProfile::uniform(5, 90, settings.grid);
  settings.wind.levels[2].from = settings.wind.levels[3].from = 270;
  w.cooling = 1;
  settings.reset = true;
  update(0);
  float beforeCooling = probe[4];
  update(1);
  require(probe[0] < 0 && data[8 * index(32, 25, 32)] > 0, "Wind reversal with height failed");
  require(probe[4] < beforeCooling, "Clear air did not cool");
  w.cooling = 0;

  // Remove the blocker and all surface forcing to isolate the air dynamics.
  std::fill(ids.begin(), ids.end(), 0);
  for (int z = 0; z < 64; ++z)
    for (int x = 0; x < 64; ++x)
      ids[index(x, 0, z)] = 2;
  require(air.installTerrain(ids), "Flat terrain upload failed");
  settings.wind = WindProfile::uniform(0, 270, settings.grid);
  w.surfaceScale = 0;
  settings.startingTemperature[0] = 20;
  settings.startingTemperature[1] = 10;
  settings.reset = true;
  update(0);
  require(std::abs(probe[4] - 287.65) < 0.001, "Incorrect temperature at 550 m");
  const auto upperProbe = data + 8 * index(12, 29, 20);
  const float upperTemperature = upperProbe[4], upperVapour = upperProbe[5];
  w.upperVariation = 2;
  settings.reset = true;
  update(0);
  require(std::abs(upperProbe[4] - upperTemperature) > 0.001 && upperProbe[5] == upperVapour &&
              upperProbe[6] == 0 && upperProbe[7] == 0 && std::abs(probe[4] - 287.65) < 0.001,
          "Variation aloft must only change upper air temperature without seeding clouds or rain");
  w.upperVariation = 0;
  const float initialVapour = probe[5];
  w.turbulence = 0.5f;
  settings.reset = true;
  update(0);
  require(probe[5] == initialVapour && std::abs(probe[4] - 287.65) > 0.001,
          "Thermal perturbations must vary temperature without adding vapour");
  update(10);
  require(std::abs(probe[1]) > 0.0001, "Thermal perturbations produced no vertical motion");

  w.turbulence = 0;
  w.convergence = 4;
  w.convergenceCenter = 25;
  for (int axis : {0, 1}) {
    w.convergenceZ = axis;
    settings.reset = true;
    update(30);
    auto parcel = [&](int pos) {
      return data + 8 * (axis ? index(32, 5, pos) : index(pos, 5, 32));
    };
    require(parcel(0)[2 * axis] > 0 && parcel(32)[2 * axis] < 0,
            "Wind did not converge on the configured axis");
    auto upper = [&](int pos) {
      return data + 8 * (axis ? index(32, 12, pos) : index(pos, 12, 32));
    };
    require(upper(0)[2 * axis] < 0 && upper(32)[2 * axis] > 0,
            "Upper flow must return away from the meeting line");
    require(parcel(16)[1] > 0 && parcel(48)[1] < 0,
            "Convergence should lift air at the selected position with compensating descent");
  }

  // Isolate evaporation in a dry, stationary parcel with both liquid species.
  w.convergence = w.cooling = w.mixing = w.entrainment = w.fallSpeed = 0;
  settings.reset = true;
  update(0);
  auto* parcel = static_cast<float*>(readback->contents()) + 8 * index(32, 5, 32);
  parcel[5] = 0;
  parcel[6] = 0.0001f;
  parcel[7] = 0.001f;
  float temperature = parcel[4];
  auto upload = queue->commandBuffer();
  auto blit = upload->blitCommandEncoder();
  blit->copyFromBuffer(readback.get(), 0, air.parcels(), 0, ids.size() * 32);
  blit->endEncoding();
  finish(upload);
  update(1);
  require(probe[6] < 1e-7f && probe[7] > 0.00098f && probe[7] < 0.001f,
          "Cloud should evaporate before rain, and falling drops should persist");
  require(std::abs(probe[5] + probe[6] + probe[7] - 0.0011f) < 1e-8f,
          "Evaporation did not conserve water");
  require(std::abs(probe[4] + probe[5] * (2.5e6f / 1004.f) - temperature) < 0.001f,
          "Evaporative cooling did not match the vapour gain");
}

static void checkDiagnostics(Atmosphere& air, MTL::CommandQueue* queue) {
  SimulationSettings settings;
  require(!air.diagnosticsDue(settings, 0, 0), "Diagnostics must default to off");
  auto reset = queue->commandBuffer();
  air.update(reset, settings, 0);
  finish(reset);
  air.collect(settings);
  require(!settings.diagnostics[0], "Disabled diagnostics emitted a sample");

  settings.reset = false;
  settings.diagnosticsEnabled = true;
  require(air.diagnosticsDue(settings, 0, 100), "Missing paused initial sample");
  auto sample = queue->commandBuffer();
  air.sampleDiagnostics(sample, settings, nullptr);
  finish(sample);
  air.collect(settings);
  require(settings.metrics.liquid > 0 && settings.metrics.drift == 0,
          "Paused sample did not establish a baseline");
  require(!air.diagnosticsDue(settings, 0, 600), "Repeated unchanged paused sample");
  require(air.diagnosticsDue(settings, 1, 601) && !air.diagnosticsDue(settings, 1, 1100) &&
              air.diagnosticsDue(settings, 0, 1101),
          "Incorrect diagnostics interval");
  settings.diagnosticsEnabled = false;
  require(!air.diagnosticsDue(settings, 1, 2000) && !settings.diagnostics[0],
          "Disabling diagnostics retained stale data");
}

static void checkSunMap(Atmosphere& air, MTL::CommandQueue* queue) {
  SimulationSettings settings;
  auto reset = queue->commandBuffer();
  air.update(reset, settings, 0);
  finish(reset);
  air.collect(settings);
  settings.reset = false;

  const int width = air.grid().width, height = air.grid().height;
  const int x = width / 2, y = height - 4, z = width / 2;
  auto index = [=](int i, int j, int k) { return i + width * (j + height * k); };
  auto terrain = static_cast<unsigned char*>(air.terrain()->contents());
  // A single blocker high above the mountains, plus one at the outgoing
  // boundary to check that recycled rays enter with full sunlight.
  terrain[index(x, y, z)] = 1;
  terrain[index(x, y, width - 1)] = 1;
  const size_t row = width * 8, slice = row * height;
  auto data = makeLabeledBuffer(queue->device(), "Tests / Sunlight readback", slice * width,
                                MTL::ResourceStorageModeShared);
  StageProfiler profiler;
  profiler.initialize(queue->device());
  auto relight = [&](float hour) {
    settings.weather.hour = hour;
    auto command = queue->commandBuffer();
    auto profile = profiler.begin(true);
    air.update(command, settings, 0, profile);
    if (profile)
      profiler.finish(command);
    auto blit = command->blitCommandEncoder();
    blit->copyFromTexture(air.volume(), 0, 0, MTL::Origin(0, 0, 0), MTL::Size(width, height, width),
                          data.get(), 0, row, slice);
    blit->endEncoding();
    finish(command);
    profiler.collect();
    air.collect(settings);
  };
  auto light = [&](int i, int j, int k) {
    return float(static_cast<const _Float16*>(data->contents())[4 * index(i, j, k) + 1]);
  };
  relight(12);
  require(light(x, y - 2, z + 2) < 0.01f && light(x, y + 1, z - 1) > 0.99f,
          "Noon beam must travel down and toward positive Z");
  require(light(x, y - 1, 0) > 0.99f, "Sun shadow wrapped across the grid");
  // Keep fractional beam displacement at the center constant across grid widths.
  const float horizonOffset = 0.0001f * 128 / width;
  relight(6.f + horizonOffset);
  require(light(x - 2, y, z) < 0.01f && light(x + 2, y, z) > 0.99f,
          "Morning shadow must point west");
  relight(18.f - horizonOffset);
  require(light(x - 2, y, z) > 0.99f && light(x + 2, y, z) < 0.01f,
          "Evening shadow must point east");
  relight(23);
  require(light(x - 2, y, z) == 0, "Night retained daylight");
  if (profiler.available())
    require(profiler.times[size_t(Stage::SunTransmission)].samples == 3 &&
                profiler.times[size_t(Stage::SunMap)].samples == 3 &&
                profiler.times[size_t(Stage::Illumination)].samples == 4,
            "Night must skip the two daylight passes");
  terrain[index(x, y, z)] = terrain[index(x, y, width - 1)] = 0;

  // At 10:00 the sun-facing X wall sees the same fractional sky footprint
  // at every height. A column one step up-sun blocks the rest of the light.
  for (int layer = height - 10; layer < height; ++layer)
    terrain[index(width - 1, layer, z - 1)] = 1;
  relight(10);
  for (int layer = height - 11; layer < height - 1; ++layer)
    require(std::abs(light(width - 1, layer, z) - 0.816497f) < 0.002f,
            "Sun-facing boundary light varies with beam alignment");
  for (int layer = height - 10; layer < height; ++layer)
    terrain[index(width - 1, layer, z - 1)] = 0;
}

static void checkPerformanceWindow() {
  PerformanceWindow history;
  FrameMetrics first{1'000'000'000, 25, 2}, second{4'000'000'000, 10, 1};
  first.stages[size_t(Stage::PressureSolve)].record(3, 3);
  second.stages[size_t(Stage::PressureSolve)].record(5, 1);
  history.push(first);
  history.push(second);
  double peak = 0;
  auto totals = history.totals(peak);
  auto timing = totals.stages[size_t(Stage::PressureSolve)];
  require(timing.samples == 4 && timing.mean() == 2, "Stage average must weight individual calls");
  require(peak == 25 && totals.durationMs == 35 && totals.steps == 3, "Invalid frame totals");
  history.push({6'000'000'000, 8, 0});
  totals = history.totals(peak);
  require(totals.stages[size_t(Stage::PressureSolve)].samples == 1 && peak == 10 &&
              totals.steps == 1,
          "Five-second window retained expired samples");
  history.seconds = 0.5f;
  totals = history.totals(peak);
  require(totals.fps() == 125 && totals.steps == 0 && peak == 8,
          "Shorter window did not update FPS and timings together");
  history.seconds = 2.5f;
  totals = history.totals(peak);
  require(totals.fps() == 2000.0 / 18 && totals.steps == 1 && peak == 10,
          "Expanding the window did not restore historical frames");
  history.push({6'500'000'000, 20, 1});
  require(history.totals(peak).frameCount == 2, "Midpoint window kept an expired frame");
  history.seconds = 5.f;
  require(history.totals(peak).frameCount == 3, "Full window lost retained frames");
  require(history.frames.size() == 3, "History exceeded maximum measurement window");
}

static void checkViews() {
  WorldBounds bounds{{-6, 2, -9}, {10, 10, 7}};
  OrbitCamera camera(bounds);
  auto checkPivot = [&](float y = 3.2f) {
    auto frame = camera.frame(1.6f);
    auto toPivot = simd_float3{2, y, -1} - frame.eye;
    require(simd_length(simd_normalize(toPivot) - frame.skyRayBasis.columns[2]) < 1e-5f,
            "Orbit moved away from the selected pivot");
  };
  checkPivot();
  const auto start = camera.frame(1).eye;
  auto wheel = camera;
  wheel.zoom(1);
  camera.scrollTrackpad(0.5f);
  camera.updateZoom(1.f / 120);
  require(simd_length(camera.frame(1).eye - start) > 0, "Fractional scrolling was lost");
  camera.scrollTrackpad(39.5f);
  auto slower = camera;
  camera.updateZoom(1.f / 60);
  slower.updateZoom(1.f / 30);
  auto mid = camera.frame(1).eye;
  require(simd_length(mid - start) < simd_length(wheel.frame(1).eye - start),
          "Trackpad zoom jumped to its target");
  camera.updateZoom(1.f / 60);
  require(simd_length(camera.frame(1).eye - slower.frame(1).eye) < 1e-5f,
          "Zoom smoothing depends on frame rate");
  camera.updateZoom(1);
  require(simd_length(camera.frame(1).eye - wheel.frame(1).eye) < 1e-5f,
          "Trackpad zoom lost accumulated movement");
  camera.orbit(125, 35);
  camera.zoom(4);
  checkPivot();
  camera.toggleFree();
  camera.fly(8, -2, 3);
  camera.orbit(-50, 20);
  auto eye = camera.frame(1).eye;
  camera.setPivotPercent(25);
  require(simd_length(camera.frame(1).eye - eye) < 1e-5f, "Pivot change moved free camera");
  camera.toggleFree();
  checkPivot(4);
  camera.reset();
  checkPivot(4);
  for (int percent : {0, 10, 15, 25, 50, 75, 100}) {
    camera.setPivotPercent(percent);
    checkPivot(2 + 8 * percent / 100.f);
  }

  SimulationSettings s;
  require(s.weather.showClouds && !s.activeOverlay(), "Expected clouds without an overlay");
  s.weather.overlay = 2;
  require(s.activeOverlay() == 2 && s.weather.showClouds, "Overlay hid clouds");
  s.weather.showClouds = 0;
  require(s.activeOverlay() == 2, "Hiding clouds disabled the overlay");
}

static void checkPressure(Atmosphere& air, MTL::CommandQueue* queue) {
  auto run = [&](float tolerance) {
    SimulationSettings s{.grid = air.grid(), .diagnosticsEnabled = true};
    WeatherPresets::scenarios.at(WeatherPresets::indexOf("coastal-lift.json")).apply(s);
    s.pressureTolerance = tolerance;
    auto reset = queue->commandBuffer();
    air.update(reset, s, 0);
    finish(reset);
    air.collect(s);
    s.reset = false;
    auto command = queue->commandBuffer();
    air.update(command, s, 1);
    finish(command);
    air.collect(s);
    require(std::abs(s.metrics.residual - s.metrics.after) < 1e-8, "Pressure residual mismatch");
    return s.metrics;
  };
  auto single = run(0);
  auto skipped = run(1.f);
  auto refined = run(1e-10f);
  require(single.before > 0 && single.before == skipped.before && single.before == refined.before,
          "Pressure inputs differ");
  require(single.after < single.before * 0.5, "V-cycle did not halve divergence");
  require(single.after == skipped.after, "Loose tolerance changed pressure");
  require(refined.after < single.after, "Refinement did not reduce divergence");
  std::printf("First-step RMS divergence: initial %.3e, V-cycle %.3e, refined %.3e /s\n",
              single.before, single.after, refined.after);
}

static void checkProfiling(Atmosphere& air, MTL::CommandQueue* queue) {
  StageProfiler profiler;
  profiler.initialize(queue->device());
  if (!profiler.available())
    return;
  auto run = [&](StageProfiler* profile) {
    SimulationSettings settings{.diagnosticsEnabled = true};
    settings.pressureTolerance = 1e-9f;
    auto reset = queue->commandBuffer();
    reset->setLabel(metalLabel("Profiling / Reset reference state"));
    air.update(reset, settings, 0);
    finish(reset);
    air.collect(settings);
    settings.reset = false;
    auto command = queue->commandBuffer();
    command->setLabel(metalLabel("Profiling / Compare solver output"));
    air.update(command, settings, 2, profile);
    if (profile)
      profile->finish(command);
    finish(command);
    air.collect(settings);
    return settings.metrics;
  };
  auto reference = run(nullptr);
  auto sampled = run(profiler.begin(true));
  profiler.collect();
  require(profiler.times[size_t(Stage::LiquidTiles)].samples == 2 &&
              profiler.times[size_t(Stage::PressureSolve)].samples == 2 &&
              profiler.times[size_t(Stage::Illumination)].samples == 1 &&
              profiler.times[size_t(Stage::Diagnostics)].mean() > 0,
          "Incorrect GPU sample counts");
  require(std::abs(reference.after - sampled.after) < 1e-9 &&
              std::abs(reference.water - sampled.water) < 1e-7 &&
              std::abs(reference.liquid - sampled.liquid) < 1e-7,
          "Profiling changed solver output");
  std::puts("GPU stage counts and profiled solver comparison passed");
}

static void checkTerrainFile(Atmosphere& air, MTL::CommandQueue* queue) {
  SimulationSettings settings{.diagnosticsEnabled = true};
  auto reset = [&] {
    auto command = queue->commandBuffer();
    air.update(command, settings, 0);
    finish(command);
    air.collect(settings);
  };
  reset();
  const double liquid = settings.metrics.liquid;
  auto bytes = static_cast<const uint8_t*>(air.terrain()->contents());
  std::vector<uint8_t> original(bytes, bytes + air.grid().cells());
  if (air.grid().height >= air.grid().width / 2)
    require(settings.metrics.basinDepth == 400000.0 * air.grid().width / double(DefaultWidth),
            "Twin Lakes depth did not scale with terrain width");
  auto edited = original;
  edited.back() = 3; // A rock at the ceiling distinguishes import from regeneration.
  std::string dir = (std::filesystem::temp_directory_path() / "weather-XXXXXX").string();
  require(mkdtemp(dir.data()), "Could not create terrain test directory");
  auto path = dir + "/terrain.gz";
  require(TerrainFile::save(path, air.grid(), edited).empty(), "Terrain save failed");
  std::ifstream file(path, std::ios::binary);
  require(file.get() == 0x1f && file.get() == 0x8b, "Missing gzip signature");
  file.close();
  TerrainFile::Map loaded;
  require(TerrainFile::load(path, loaded).empty() && loaded.grid == air.grid() &&
              loaded.ids == edited,
          "Terrain round trip failed");
  require(air.installTerrain(loaded.ids), "Terrain upload failed");
  settings.weather.loadedTerrain = true;
  settings.weather.fullBasin = false;
  reset();
  reset();
  require(!std::memcmp(air.terrain()->contents(), edited.data(), edited.size()),
          "Reset overwrote imported terrain");
  require(liquid > 0 && settings.metrics.liquid == liquid, "Imported lake volume changed");
  std::filesystem::resize_file(path, std::filesystem::file_size(path) - 4);
  require(!TerrainFile::load(path, loaded).empty() && loaded.grid == air.grid() &&
              loaded.ids == edited,
          "Truncated gzip changed terrain");
  settings.weather.loadedTerrain = false;
  settings.weather.fullBasin = true;
  reset();
  require(!std::memcmp(air.terrain()->contents(), original.data(), original.size()),
          "Could not restore generated terrain");
  std::filesystem::remove(path);
  std::filesystem::remove(dir);
}

// Force a divergent flow large enough to activate the one-cell donor cap.
// Use projected neighbour velocities as the independent reference.
static void checkOutflow(const GridLibrary& library, MTL::CommandQueue* queue) {
  auto device = queue->device();
  auto project = makeComputePipeline(device, library, Stage::Projection, "projectRain");
  require(project.get(), "Projection pipeline failed");
  const auto grid = library.grid;
  auto buffer = [&](const char* label, unsigned stride) {
    auto data =
        makeLabeledBuffer(device, label, grid.cells() * stride, MTL::ResourceStorageModeShared);
    std::memset(data->contents(), 0, data->length());
    return data;
  };
  auto input = buffer("Outflow test / Input", 32);
  auto output = buffer("Outflow test / Projected parcels", 32);
  auto walls = buffer("Outflow test / Walls", 1);
  auto pressure = buffer("Outflow test / Pressure", 4);
  auto budget = buffer("Outflow test / Budget", 8);
  auto height = buffer("Outflow test / Height above ground", 1);
  auto deposits = buffer("Outflow test / Deposits", 4);
  const int stride[] = {1, grid.width, grid.width * grid.height};
  const int i = grid.cells() / 2 + grid.width * 8 + 8;
  auto flow = static_cast<float*>(input->contents());
  for (int axis = 0; axis < 3; ++axis) {
    flow[8 * i + axis] = 16;
    flow[8 * (i - stride[axis]) + axis] = -12;
  }
  static_cast<float*>(pressure->contents())[i] = 100;
  // The west neighbour is solid, so its stale velocity must be ignored.
  auto mask = static_cast<unsigned char*>(walls->contents());
  mask[i] = 1;
  mask[i - 1] = 1 << 6;

  // Isolate cloud-edge mixing from vertical boundary mixing and advection.
  const int cloud = i + 10;
  const int humid = i + 20;
  flow[8 * cloud + 6] = 0.001f;
  flow[8 * humid + 5] = 0.005f;
  flow[8 * humid] = 5;

  auto command = queue->commandBuffer();
  auto encoder = command->computeCommandEncoder();
  LiquidTiles tiles;
  require(tiles.initialize(device, library), "Liquid tile setup failed");
  tiles.bindProjection(encoder);
  encoder->setComputePipelineState(project.get());
  encoder->setBuffer(input.get(), 0, BufferInput);
  encoder->setBuffer(output.get(), 0, BufferOutput);
  encoder->setBuffer(walls.get(), 0, BufferWalls);
  encoder->setBuffer(pressure.get(), 0, BufferPressure);
  encoder->setBuffer(budget.get(), 0, BufferWaterBudget);
  encoder->setBuffer(height.get(), 0, BufferHeightAboveGround);
  encoder->setBuffer(deposits.get(), 0, BufferDeposits);
  WeatherParameters weather{};
  weather.mixing = weather.entrainment = 1;
  encoder->setBytes(&weather, sizeof(weather), BufferParameters);
  encoder->dispatchThreads(MTL::Size(grid.width, grid.height, grid.width), MTL::Size(8, 4, 4));
  encoder->endEncoding();
  finish(command);
  auto result = static_cast<const float*>(output->contents());
  auto total = [&](int center, int component) {
    float sum = result[8 * center + component];
    for (int step : stride)
      for (int sign : {-1, 1})
        sum += result[8 * (center + sign * step) + component];
    return sum;
  };
  require(result[8 * (cloud + 1) + 6] > 0 && std::abs(total(cloud, 6) - 0.001f) < 1e-8,
          "Entrainment must spread and conserve cloud water");
  require(result[8 * (humid + stride[1]) + 5] > 0 && std::abs(total(humid, 5) - 0.005f) < 1e-8,
          "Boundary mixing must spread and conserve vapour");
  float outgoing = 0;
  for (int axis = 0; axis < 3; ++axis)
    outgoing += result[8 * i + axis] - result[8 * (i - stride[axis]) + axis];
  require(outgoing > CellMetres / StepSeconds && std::abs(outgoing * result[8 * i + 3] - 1) < 1e-6,
          "Projected faces do not share the correct moisture outflow cap");
  require(std::abs(result[3] - float(StepSeconds) / float(CellMetres)) < 1e-7,
          "Stationary parcel has an incorrect outflow scale");
}

static void checkLiquid(const GridLibrary& library, MTL::CommandQueue* queue) {
  const unsigned cells = library.grid.cells();
  auto device = queue->device();
  auto buffer = [&](const char* label, unsigned stride) {
    return makeLabeledBuffer(device, label, stride * cells, MTL::ResourceStorageModeShared);
  };
  auto depth = buffer("Liquid test / Depth", 4);
  auto ground = buffer("Liquid test / Terrain", 1);
  auto flux = buffer("Liquid test / Face flux", 16);
  auto deposits = buffer("Liquid test / Rain deposits", 4);
  auto remainder = buffer("Liquid test / Rounding remainder", 4);
  std::fill_n(static_cast<float*>(remainder->contents()), cells, 0.0f);
  auto water = static_cast<float*>(depth->contents());
  auto solid = static_cast<unsigned char*>(ground->contents());
  auto rain = static_cast<float*>(deposits->contents());
  std::fill_n(water, cells, 0.0f);
  std::fill_n(solid, cells, 0);
  std::fill_n(rain, cells, 0.0f);
  const int source = cells / 2 + 10 * library.grid.width + 30;
  // Poison skipped flux, then cross both periodic seams and rain into a dry tile.
  std::fill_n(static_cast<float*>(flux->contents()), cells * 4, 999.0f);
  water[0] = 10;
  rain[cells - 1 - 10 * library.grid.width] = 3;
  water[source] = 100;
  solid[source + 1] = 1;
  rain[source + 10] = 2;
  water[source + 20] = 110000;
  auto command = queue->commandBuffer();
  command->setLabel(metalLabel("Liquid test / Check conservation"));
  auto encoder = command->computeCommandEncoder();
  encoder->setLabel(metalLabel("Liquid test / Transfer and apply water"));
  encoder->setBuffer(ground.get(), 0, BufferTerrain);
  encoder->setBuffer(depth.get(), 0, BufferLiquid);
  encoder->setBuffer(flux.get(), 0, BufferFlux);
  encoder->setBuffer(deposits.get(), 0, BufferDeposits);
  encoder->setBuffer(remainder.get(), 0, BufferRemainder);
  LiquidTiles tiles;
  require(tiles.initialize(queue->device(), library), "Liquid tile setup failed");
  tiles.build(encoder);
  for (auto stage : {Stage::Faces, Stage::Liquid}) {
    auto pipeline = makeComputePipeline(device, library, stage,
                                        stage == Stage::Faces ? "liquidFaces" : "moveLiquid");
    require(pipeline.get(), "Liquid pipeline failed");
    tiles.dispatch(encoder, pipeline.get());
  }
  encoder->endEncoding();
  finish(command);
  require(water[library.grid.width - 1] > 0 &&
              water[cells - library.grid.width * library.grid.height] > 0,
          "Water failed to cross wrapped tile faces");
  require(water[cells - 1 - 10 * library.grid.width] == 3, "Isolated rain deposit lost");
  require(water[source - library.grid.width] > water[source - 1] && water[source - 1] > 0,
          "Gravity or spreading failed");
  require(water[source + 1] == 0 && water[source + 10] == 2, "Wall or rain deposit failed");
  require(water[source + 20 + library.grid.width] > 0, "Pressure failed to lift excess liquid");
  require(*std::min_element(water, water + cells) >= 0, "Negative liquid");
  require(std::abs(std::accumulate(water, water + cells, 0.0) - 110115) < 0.01,
          "Liquid mass changed");
}

static void replay(Atmosphere& air, MTL::CommandQueue* queue) {
  SimulationSettings settings{.diagnosticsEnabled = true};
  // Exercise the full water cycle even when the normal profile is dry aloft.
  std::fill_n(settings.weather.humidity, ProfileLevels, 90.f);
  settings.weather.threshold = 0.0001f;
  auto reset = queue->commandBuffer();
  reset->setLabel(metalLabel("Weather replay / Reset basin"));
  air.update(reset, settings, 0);
  finish(reset);
  air.collect(settings);
  require(settings.metrics.water > 0 && settings.metrics.cloud == 0 && settings.metrics.rain == 0,
          "Expected clear air with water vapour at reset");
  const double fullDepth = 400000.0 * air.grid().width / double(DefaultWidth);
  require(settings.metrics.basinDepth == fullDepth, "Basin must start full");
  double startLiquid = settings.metrics.liquid;
  settings.reset = false;
  double total = 0;
  for (int batch = 0; batch < 16; ++batch) {
    auto command = queue->commandBuffer();
    command->setLabel(metalLabel("Weather replay / Advance 40 steps"));
    air.update(command, settings, 40);
    total += finish(command);
    air.collect(settings);
  }
  const auto& stats = settings.metrics;
  std::printf("Multigrid, 640 steps, %.3f GPU ms/step (40-step batches)\n%s\n", total / 640,
              settings.diagnostics);
  require(stats.basinDepth > fullDepth - 10, "Lake drained below the rim");
  require(stats.cloud > 0 && stats.rain > 0, "Missing cloud or precipitation");
  // Rain can exceed evaporation in this humid replay.
  require(stats.input > 0 && stats.liquid - stats.rain < startLiquid,
          "Evaporation did not deplete water");
  require(std::abs(stats.liquid + stats.input - stats.rain - startLiquid) < 1e-5,
          "Liquid supply disagrees with precipitation and evaporation");
  require(std::abs(stats.drift) < 0.0001, "Water drift exceeded 0.0001 mm");
  require(stats.after < stats.before && stats.after < 0.00005, "Divergence too high");
}

static void checkDryStart(Atmosphere& air, MTL::CommandQueue* queue) {
  SimulationSettings settings{.diagnosticsEnabled = true};
  settings.weather.fullBasin = 0;
  settings.weather.initialWater = 0;
  std::fill_n(settings.weather.humidity, ProfileLevels, 100.f);
  settings.weather.threshold = 0;
  settings.weather.conversion = 0.1f;
  settings.weather.fallSpeed = 20;
  for (int n = 0; n <= 4; ++n) {
    auto command = queue->commandBuffer();
    command->setLabel(metalLabel("Rain test / Replenish dry ground"));
    air.update(command, settings, n == 0 ? 0 : 40);
    finish(command);
    air.collect(settings);
    settings.reset = false;
    if (n == 0)
      require(settings.metrics.liquid == 0, "Dry start has liquid");
  }
  const auto& m = settings.metrics;
  require(m.liquid > 0 && m.rain > 0, "Rain did not replenish the dry surface");
  require(std::abs(m.liquid + m.input - m.rain) < 0.00001, "Unaccounted surface source");
  std::printf("Dry start after rain: %s\n", settings.diagnostics);
}

static WeatherMetrics plume(Atmosphere& air, MTL::CommandQueue* queue, float humidity,
                            bool forced) {
  SimulationSettings settings{.diagnosticsEnabled = true};
  settings.weather.fullBasin = 0;
  settings.wind = WindProfile::uniform(forced ? 5 : 0, 270, air.grid());
  std::fill_n(settings.weather.humidity, ProfileLevels, humidity * 100.f);
  if (!forced)
    settings.weather.cooling = settings.weather.evaporationScale = settings.weather.surfaceScale =
        0;
  // The wider generated valley needs one more batch for moist air to saturate.
  const int batches = forced && air.grid().width == 256 ? 7 : 6;
  for (int n = 0; n <= batches; ++n) {
    auto command = queue->commandBuffer();
    command->setLabel(metalLabel("Convection test / Compare humidity"));
    air.update(command, settings, n == 0 ? 0 : 40);
    finish(command);
    air.collect(settings);
    settings.reset = false;
  }
  return settings.metrics;
}

static int peakHeight(const TerrainFile::Map& map) {
  int peak = 0;
  for (size_t i = 0; i < map.ids.size(); ++i)
    if (map.ids[i] && map.ids[i] != WaterMaterial)
      peak = std::max(peak, int(i / map.grid.width % map.grid.height) + 1);
  return peak;
}

static void checkEnvironments(MTL::Library* library, MTL::CommandQueue* queue, GridSize grid) {
  Atmosphere air;
  for (const auto& environment : TerrainFile::environments) {
    TerrainFile::Map map;
    auto error = TerrainFile::load(environment.path(grid), map);
    if (!error.empty())
      throw std::runtime_error(std::string(environment.label) + ": " + error);
    require(map.grid == grid, "Environment was resized");
    // Authored grid widths and solid summit heights (first nine from 062cfe6).
    // A ratio check alone misses a whole family scaled from the wrong source width.
    static constexpr struct {
      const char* slug;
      int width, peak;
    } originals[] = {
        {"coral-atoll", 64, 16},    {"mesa-springs", 64, 23},   {"mirror-crater", 64, 23},
        {"braided-delta", 128, 20}, {"glacier-pass", 128, 44},  {"volcanic-isles", 128, 31},
        {"fjord-coast", 256, 37},   {"great-rift", 256, 37},    {"inland-sea", 256, 33},
        {"needle-sound", 64, 20},   {"canal-heights", 128, 39}, {"crown-cirque", 256, 110},
    };
    for (auto& original : originals)
      if (original.width == grid.width && !std::strcmp(original.slug, environment.slug))
        require(peakHeight(map) == original.peak, "Original terrain elevation changed");
    if (grid.width != DefaultWidth) {
      TerrainFile::Map reference;
      require(TerrainFile::load(environment.path({}), reference).empty(),
              "Missing reference terrain");
      // Different horizontal sampling can miss a summit by one reference cell.
      require(std::abs(peakHeight(map) * DefaultWidth - peakHeight(reference) * grid.width) <=
                  std::max(int(DefaultWidth), grid.width),
              "Terrain peak did not scale with width");
    }
    if (!air.terrain() || air.grid() != map.grid) {
      air = Atmosphere{};
      require(air.initialize(queue->device(), GridLibrary(library, map.grid)), "Resize failed");
      checkTerrainFile(air, queue);
    }
    const auto& ids = map.ids;
    require(ids.size() == air.terrain()->length(), "Incorrect GPU grid allocation");
    require(air.installTerrain(ids), "Environment upload failed");
    SimulationSettings settings{.diagnosticsEnabled = true};
    settings.grid = map.grid;
    settings.weather.loadedTerrain = true;
    auto command = queue->commandBuffer();
    air.update(command, settings, 0);
    finish(command);
    air.collect(settings);
    require(settings.metrics.liquid > 0, "Missing water in environment");
    require(!std::memcmp(air.terrain()->contents(), ids.data(), ids.size()),
            "Environment changed during reset");
    settings.reset = false;
    command = queue->commandBuffer();
    air.update(command, settings, 1);
    finish(command);
    air.collect(settings);
    require(std::isfinite(settings.metrics.after), "Invalid velocity after terrain load");
  }
}

// Warm up from the same terrain and forcing, then time simulation-only command buffers.
// Collect stage timestamps separately so profiling barriers don't affect whole-step time.
static void benchmarkPressure(Atmosphere& air, MTL::CommandQueue* queue, GridSize grid) {
  TerrainFile::Map map;
  require(TerrainFile::load(TerrainFile::environments[11].path(grid), map).empty() &&
              air.installTerrain(map.ids),
          "Benchmark terrain unavailable");
  SimulationSettings s{.grid = grid, .diagnosticsEnabled = true};
  WeatherPresets::scenarios.at(WeatherPresets::indexOf("coastal-lift.json")).apply(s);
  s.weather.loadedTerrain = true;
  StageProfiler profiler;
  profiler.initialize(queue->device());
  auto run = [&](int steps, bool profile, bool sample) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto command = queue->commandBuffer();
    auto stage = profiler.begin(profile);
    air.update(command, s, steps, stage, sample);
    if (stage)
      stage->finish(command);
    double ms = finish(command);
    profiler.collect();
    air.collect(s);
    s.reset = false;
    return ms;
  };
  run(0, false, true);
  for (int i = 0; i < 24; ++i)
    run(1, false, false);
  double total = 0;
  for (int i = 0; i < 60; ++i)
    total += run(1, false, false);
  for (int i = 0; i < 30; ++i)
    run(1, true, false);
  run(0, false, true);
  auto stage = [&](Stage id) { return profiler.times[size_t(id)].mean(); };
  std::printf(
      "%s %d Multigrid step %.3f ms pressure %.3f ms div %.4e -> %.4e /s residual %.4e /s\n",
      queue->device()->name()->utf8String(), grid.width, total / 60, stage(Stage::PressureSolve),
      s.metrics.before, s.metrics.after, s.metrics.residual);
  std::fflush(stdout);
}

int main(int argc, char** argv) try {
  auto errors = WeatherPresets::reload();
  require(errors.empty(), errors.c_str());
  constexpr uint64_t GiB = 1ull << 30;
  require(gridMemoryError({256}, 1920 * 1080, GiB, 4 * GiB, GiB).empty(), "Large grid should fit");
  require(!gridMemoryError({256}, 1920 * 1080, GiB, 2 * GiB, GiB).empty(),
          "Include old scene in budget");
  require(!gridMemoryError({256}, 1, 0, 0, GiB / 8).empty(), "Check maximum air buffer size");
  require(!gridMemoryError({64}, 4096 * 4096, 0, 0, GiB / 4).empty(),
          "Check maximum water buffer size");
  auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
  auto device = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
  require(device.get(), "Metal unavailable");
  auto queue = NS::TransferPtr(device->newCommandQueue());
  NS::Error* error = nullptr;
  auto library = NS::TransferPtr(device->newLibrary(
      NS::String::string(WEATHER_SHADER_LIBRARY, NS::UTF8StringEncoding), &error));
  require(library.get(), "Could not load Metal library");
  if (argc == 2 && std::strcmp(argv[1], "--pressure") == 0) {
    for (GridSize grid : TerrainFile::presetGrids) {
      auto scope = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
      Atmosphere air;
      require(air.initialize(device.get(), GridLibrary(library.get(), grid)),
              "Cannot initialize benchmark");
      for (int repeat = 0; repeat < 3; ++repeat)
        benchmarkPressure(air, queue.get(), grid);
    }
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--environments") == 0) {
    for (auto grid : TerrainFile::presetGrids)
      checkEnvironments(library.get(), queue.get(), grid);
    for (GridSize grid : {GridSize{64, 32}, GridSize{64, 64}, GridSize{128, 32}, GridSize{128, 128},
                          GridSize{256, 32}, GridSize{256, 64}, GridSize{256, 128}}) {
      auto iteration = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
      GridLibrary shaders(library.get(), grid);
      Atmosphere air;
      require(air.initialize(device.get(), shaders), "Dynamic grid setup failed");
      checkTerrainFile(air, queue.get());
      checkHierarchy(shaders, queue.get());
      checkPressure(air, queue.get());
      checkProfiling(air, queue.get());
    }
    return 0;
  }
  const int width = argc == 2 ? std::stoi(argv[1]) : int(DefaultWidth);
  require(GridSize{width}.supported(), "Invalid test grid");
  GridLibrary shaders(library.get(), {width});
  Atmosphere air;
  require(air.initialize(device.get(), shaders), "Atmosphere initialization failed");
  checkTerrainFile(air, queue.get());
  checkHierarchy(shaders, queue.get());
  checkWindProfiles();
  checkWeatherPresets();
  checkCondensationLevel();
  checkTerrainBounce(shaders, queue.get());
  checkCirculation(shaders, queue.get());
  checkConditions(library.get(), queue.get());
  checkDiagnostics(air, queue.get());
  checkSunMap(air, queue.get());
  checkPerformanceWindow();
  checkViews();
  checkPressure(air, queue.get());
  checkProfiling(air, queue.get());
  checkOutflow(shaders, queue.get());
  checkLiquid(shaders, queue.get());
  checkDryStart(air, queue.get());
  auto rest = plume(air, queue.get(), 0.8f, false);
  require(rest.after < 1e-8 && rest.cloud == 0 && std::abs(rest.drift) < 1e-5, "Rest state drift");
  auto dry = plume(air, queue.get(), 0.6f, true);
  auto moist = plume(air, queue.get(), 0.9f, true);
  require(dry.cloud == 0 && moist.cloud > 0, "Expected earlier saturation in moist plume");
  std::puts("Rest state and humidity comparison passed");
  replay(air, queue.get());
  return 0;
} catch (const std::exception& error) {
  std::fprintf(stderr, "%s\n", error.what());
  return 1;
}
