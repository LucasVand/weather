#include "app/application.hpp"
#include <algorithm>
#include <time.h>

bool Application::initialize(SDL_MetalView view) {
  device_ = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
  if (!device_)
    return false;
  layer_ = static_cast<CA::MetalLayer*>(SDL_Metal_GetLayer(view));
  if (!layer_)
    return false;
  layer_->setDevice(device_.get());
  layer_->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
  queue_ = NS::TransferPtr(device_->newCommandQueue());
  if (!queue_)
    return false;
  queue_->setLabel(metalLabel("Weather / Simulation and rendering"));
  NS::Error* error = nullptr;
  library_ = NS::TransferPtr(device_->newLibrary(metalLabel(WEATHER_SHADER_LIBRARY), &error));
  if (!library_) {
    SDL_Log("Metal library failed: %s",
            error ? error->localizedDescription()->utf8String() : WEATHER_SHADER_LIBRARY);
    return false;
  }
  if (!configureGrid({}))
    return false;
  perf_.stages.initialize(device_.get());
  return toolbar_.initialize(window_, device_.get());
}

bool Application::configureGrid(GridSize grid, std::span<const uint8_t> terrain) {
  if (!grid.supported())
    return false;
  if (atmosphere_.terrain() && grid == settings_.grid)
    return terrain.empty() || atmosphere_.installTerrain(terrain);

  // Build a complete replacement before retiring the current scene. Metal retains
  // resources referenced by earlier commands until their last draw finishes.
  const float half = float(grid.width) / 16.f;
  const WorldBounds bounds{{-half, 0, -half}, {half, float(grid.height) / 8.f, half}};
  GridLibrary shaders(library_.get(), grid);
  Renderer renderer;
  Atmosphere atmosphere;
  AirSimulation acoustic;
  if (!renderer.initialize(device_.get(), shaders, layer_->pixelFormat()) ||
      !atmosphere.initialize(device_.get(), shaders) ||
      !acoustic.initialize(device_.get(), shaders, bounds.max - bounds.min) ||
      (!terrain.empty() && !atmosphere.installTerrain(terrain)))
    return false;

  renderer_ = std::move(renderer);
  atmosphere_ = std::move(atmosphere);
  acoustic_ = std::move(acoustic);
  world_ = bounds;
  camera_ = OrbitCamera(world_.center(), world_.radius());
  settings_.grid = grid;
  settings_.windLayer = std::min(settings_.windLayer, grid.height - 1);
  settings_.weather.convergenceDepth =
      std::min(settings_.weather.convergenceDepth, float(grid.height * CellMetres));
  settings_.weather.slice = grid.width / 2;
  return true;
}

bool Application::advance(int count, StageProfiler* profile, bool& relight) {
  auto& weather = settings_.weather;
  const bool volumeChanged = settings_.mode == SimulationMode::Weather &&
                             (weather.hour != lastHour_ || weather.extinction != lastExtinction_ ||
                              weather.waterScale != lastWaterScale_);
  const bool sample = atmosphere_.diagnosticsDue(settings_, count, SDL_GetTicks());
  if (!settings_.reset && !count && !volumeChanged && !sample)
    return true;
  auto compute = queue_->commandBuffer();
  if (settings_.mode == SimulationMode::Acoustic) {
    compute->setLabel(metalLabel("Acoustics / Update pressure"));
    if (settings_.reset && !acoustic_.reset(compute, settings_.pulseAmplitude, profile)) {
      SDL_Log("Could not allocate pressure pulse buffers");
      return false;
    }
    for (int i = 0; i < count; ++i)
      acoustic_.step(compute, profile);
  } else {
    if (!count && !settings_.reset && !volumeChanged) {
      compute->setLabel(metalLabel("Weather / Sample paused simulation"));
      atmosphere_.sampleDiagnostics(compute, settings_, profile);
      compute->commit();
      return true;
    }
    const char* label = count ? "Weather / Advance simulation" : "Weather / Refresh lighting";
    compute->setLabel(metalLabel(settings_.reset ? "Weather / Reset world" : label));
    atmosphere_.update(compute, settings_, count, profile, sample);
    relight = true;
    lastHour_ = weather.hour;
    lastExtinction_ = weather.extinction;
    lastWaterScale_ = weather.waterScale;
  }
  compute->commit();
  if (relight && settings_.reset) {
    compute->waitUntilCompleted();
    if (compute->status() != MTL::CommandBufferStatusCompleted ||
        !renderer_.rebuildTerrain(atmosphere_.terrain()))
      return false;
  }

  settings_.reset = settings_.stepOnce = false;
  return true;
}

int Application::run(bool singleFrame) {
  Uint64 lastInput = SDL_GetTicksNS();
  Uint64 previousFrame = lastInput;
  while (true) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const auto cpuStart = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    perf_.stages.collect();
    atmosphere_.collect(settings_);
    const auto eventStart = SDL_GetTicksNS();
    if (!handleInput(float(eventStart - lastInput) * 1e-9f))
      return 0;
    lastInput = eventStart;
    terrainMenu();
    toolbar_.frame(settings_, camera_, OrbitCamera(world_.center(), world_.radius()));
    const auto waitStart = SDL_GetTicksNS();
    perf_.events.record((waitStart - eventStart) * 1e-6);
    auto drawable = layer_->nextDrawable();
    const auto encodeStart = SDL_GetTicksNS();
    perf_.drawable.record((encodeStart - waitStart) * 1e-6);
    if (!drawable) {
      if (singleFrame)
        return 1;
      SDL_Delay(16);
      continue;
    }
    bool relight = false;
    int count = toolbar_.paused ? int(settings_.stepOnce) : settings_.stepsPerFrame;
    auto profile = perf_.stages.begin(toolbar_.sampleGpu());
    if (!advance(count, profile, relight))
      return 1;

    auto command = queue_->commandBuffer();
    command->setLabel(metalLabel("Frame / Render and present"));
    auto texture = drawable->texture();
    const auto frame = camera_.frame(float(texture->width()) / texture->height());
    Scene scene{world_, frame, settings_, atmosphere_, acoustic_, toolbar_, relight};
    if (profile)
      profile->beginRendering();
    if (!renderer_.draw(command, texture, scene, profile))
      return 1;
    if (profile)
      profile->finish(command);
    command->presentDrawable(drawable);
    command->commit();
    perf_.cpu.record((clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - cpuStart) * 1e-6);
    const Uint64 now = SDL_GetTicksNS();
    perf_.encode.record((now - encodeStart) * 1e-6);
    toolbar_.recordPerformance(perf_, now, (now - previousFrame) * 1e-6, count);
    previousFrame = now;
    perf_.endFrame();
    if (singleFrame) {
      command->waitUntilCompleted();
      return command->status() == MTL::CommandBufferStatusCompleted ? 0 : 1;
    }
  }
}
