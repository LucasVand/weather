#include "app/application.hpp"
#include "gpu/grid_memory.hpp"
#include <algorithm>
#include <cstdio>
#include <time.h>

bool Application::initialize(CA::MetalLayer* layer) {
  device_ = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
  if (!device_)
    return fail("No Metal device was found. Weather requires a Metal-capable Mac.");
  layer_ = layer;
  if (!layer_)
    return fail("Could not create the Metal display layer.");
  layer_->setDevice(device_.get());
  layer_->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
  queue_ = NS::TransferPtr(device_->newCommandQueue());
  if (!queue_)
    return fail("Metal could not create a command queue. Try closing other GPU applications.");
  queue_->setLabel(metalLabel("Weather / Simulation and rendering"));
  NS::Error* error = nullptr;
  library_ = NS::TransferPtr(device_->newLibrary(metalLabel(WEATHER_SHADER_LIBRARY), &error));
  if (!library_)
    return fail(
        std::string("Could not load the compiled shaders. Rebuild Weather with CMake.\n\n") +
        (error ? error->localizedDescription()->utf8String() : WEATHER_SHADER_LIBRARY));
  auto errors = WeatherPresets::reload();
  if (!errors.empty())
    std::fprintf(stderr, "Weather profiles: %s\n", errors.c_str());
  if (int index = WeatherPresets::indexOf("default.json"); index >= 0)
    WeatherPresets::scenarios[index].apply(settings_);
  if (!configureGrid({}))
    return false;
  perf_.stages.initialize(device_.get());
  return toolbar_.initialize(window_) || fail("Could not initialize the window and menus.");
}

bool Application::configureGrid(GridSize grid, std::span<const uint8_t> terrain) {
  error_.clear();
  if (!grid.supported())
    return fail("Unsupported grid dimensions.");
  if (atmosphere_.terrain() && grid == settings_.grid)
    return terrain.empty() || atmosphere_.installTerrain(terrain) ||
           fail("Could not install terrain.");

  const auto size = layer_->drawableSize();
  const uint64_t pixels = uint64_t(size.width) * uint64_t(size.height);
  error_ = gridMemoryError(grid, pixels, device_->currentAllocatedSize(),
                           device_->recommendedMaxWorkingSetSize(), device_->maxBufferLength());
  if (!error_.empty())
    return false;

  // Build a complete replacement before retiring the current scene. Metal retains
  // resources referenced by earlier commands until their last draw finishes.
  const float half = float(grid.width) / 16.f;
  const WorldBounds bounds{{-half, 0, -half}, {half, float(grid.height) / 8.f, half}};
  GridLibrary shaders(library_.get(), grid);
  Renderer renderer;
  Atmosphere atmosphere;
  if (!renderer.initialize(device_.get(), shaders, layer_->pixelFormat()) ||
      !atmosphere.initialize(device_.get(), shaders) ||
      (!terrain.empty() && !atmosphere.installTerrain(terrain)))
    return fail("Could not initialize Metal pipelines or grid buffers. Try a smaller scene and "
                "check the terminal for shader errors.");

  renderer_ = std::move(renderer);
  atmosphere_ = std::move(atmosphere);
  world_ = bounds;
  camera_ = OrbitCamera(world_, camera_.pivotPercent());
  settings_.grid = grid;
  settings_.wind.fit(grid);
  settings_.windLayer = std::min(settings_.windLayer, grid.height - 1);
  settings_.weather.convergenceDepth =
      std::min(settings_.weather.convergenceDepth, float(grid.height * CellMetres));
  return true;
}

bool Application::advance(int count, StageProfiler* profile, bool& relight) {
  auto& weather = settings_.weather;
  const bool volumeChanged = (weather.hour != lastHour_ || weather.extinction != lastExtinction_);
  const bool sample = atmosphere_.diagnosticsDue(settings_, count,
                                                 clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1000000);
  if (!settings_.reset && !count && !volumeChanged && !sample)
    return true;
  auto compute = queue_->commandBuffer();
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

void Application::key(char key, bool down) {
  held_.set(static_cast<unsigned char>(key), down);
  if (!down)
    return;
  switch (key) {
  case 'f':
    camera_.toggleFree();
    break;
  case 'h':
    camera_.reset();
    break;
  case ' ':
    toolbar_.paused = !toolbar_.paused;
    break;
  case 'r':
    settings_.reset = true;
    break;
  case 'n':
    settings_.stepOnce = true;
    break;
  }
}

bool Application::tick(bool singleFrame) {
  auto nowNs = [] { return clock_gettime_nsec_np(CLOCK_MONOTONIC); };
  const auto cpuStart = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
  perf_.stages.collect();
  atmosphere_.collect(settings_);
  const auto eventStart = nowNs();
  if (!previousFrame_)
    previousFrame_ = eventStart;
  const float elapsed = std::min(0.1f, float(eventStart - lastInput_) * 1e-9f);
  camera_.updateZoom(elapsed);
  const float travel = 8.f * elapsed;
  camera_.fly(travel * (held_['w'] - held_['s']), travel * (held_['d'] - held_['a']),
              travel * (held_['e'] - held_['q']));
  lastInput_ = eventStart;
  fileActions();
  toolbar_.frame(settings_, camera_);
  const auto waitStart = nowNs();
  perf_.events.record((waitStart - eventStart) * 1e-6);
  // Keep the drawable framebuffer-only. Read back a separate target only on export.
  auto drawable = screenshotPath_.empty() ? layer_->nextDrawable() : nullptr;
  NS::SharedPtr<MTL::Texture> capture;
  if (!screenshotPath_.empty()) {
    auto size = layer_->drawableSize();
    auto desc = MTL::TextureDescriptor::texture2DDescriptor(layer_->pixelFormat(), size.width,
                                                            size.height, false);
    desc->setStorageMode(MTL::StorageModeShared);
    desc->setUsage(MTL::TextureUsageRenderTarget);
    capture = NS::TransferPtr(device_->newTexture(desc));
    if (!capture) {
      saveScreenshot(nullptr);
      return !singleFrame;
    }
    capture->setLabel(metalLabel("Screenshot / Scene color"));
  }
  const auto encodeStart = nowNs();
  perf_.drawable.record((encodeStart - waitStart) * 1e-6);
  if (!drawable && !capture)
    return !singleFrame;
  bool relight = false;
  int count = toolbar_.paused ? int(settings_.stepOnce) : settings_.stepsPerFrame;
  auto profile = perf_.stages.begin(toolbar_.sampleGpu());
  if (!advance(count, profile, relight))
    return false;
  auto command = queue_->commandBuffer();
  command->setLabel(metalLabel("Frame / Render and present"));
  auto texture = capture ? capture.get() : drawable->texture();
  const auto frame = camera_.frame(float(texture->width()) / texture->height());
  Scene scene{world_, frame, settings_, atmosphere_, toolbar_, relight};
  if (profile)
    profile->beginRendering();
  if (!renderer_.draw(command, texture, scene, profile))
    return false;
  if (profile)
    profile->finish(command);
  if (drawable)
    command->presentDrawable(drawable);
  command->commit();
  perf_.cpu.record((clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - cpuStart) * 1e-6);
  const uint64_t now = nowNs();
  perf_.encode.record((now - encodeStart) * 1e-6);
  toolbar_.recordPerformance(perf_, now, (now - previousFrame_) * 1e-6, count);
  previousFrame_ = now;
  perf_.endFrame();
  if (capture) {
    command->waitUntilCompleted();
    saveScreenshot(command->status() == MTL::CommandBufferStatusCompleted ? capture.get()
                                                                          : nullptr);
  }
  if (singleFrame) {
    command->waitUntilCompleted();
    return command->status() == MTL::CommandBufferStatusCompleted;
  }
  return true;
}
