#include "app/application.hpp"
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
  auto library = NS::TransferPtr(device_->newLibrary(metalLabel(WEATHER_SHADER_LIBRARY), &error));
  if (!library) {
    SDL_Log("Metal library failed: %s",
            error ? error->localizedDescription()->utf8String() : WEATHER_SHADER_LIBRARY);
    return false;
  }
  if (!renderer_.initialize(device_.get(), library.get(), layer_->pixelFormat()) ||
      !atmosphere_.initialize(device_.get(), library.get()) ||
      !acoustic_.initialize(device_.get(), library.get(), world_.max - world_.min))
    return false;
  perf_.stages.initialize(device_.get());
  auto command = queue_->commandBuffer();
  command->setLabel(stageLabel(Stage::AcousticTerrain));
  acoustic_.buildTerrain(command);
  command->commit();
  return toolbar_.initialize(window_, device_.get());
}

bool Application::advance(int count, StageProfiler* profile, bool& relight) {
  auto& weather = settings_.weather;
  const bool lightingChanged = settings_.mode == SimulationMode::Weather &&
                               (weather.hour != lastHour_ || weather.extinction != lastExtinction_);
  if (!settings_.reset && !count && !lightingChanged)
    return true;
  auto compute = queue_->commandBuffer();
  if (settings_.mode == SimulationMode::Dye) {
    compute->setLabel(metalLabel("Dye test / Update tracer"));
    atmosphere_.shiftDye(compute, settings_, count, profile);
  } else if (settings_.mode == SimulationMode::Acoustic) {
    compute->setLabel(metalLabel("Acoustics / Update pressure"));
    if (settings_.reset)
      acoustic_.reset(compute, settings_.pulseAmplitude, profile);
    for (int i = 0; i < count; ++i)
      acoustic_.step(compute, profile);
  } else {
    const char* label = count ? "Weather / Advance simulation" : "Weather / Refresh lighting";
    compute->setLabel(metalLabel(settings_.reset ? "Weather / Reset world" : label));
    atmosphere_.update(compute, settings_, count, profile);
    relight = true;
    lastHour_ = weather.hour;
    lastExtinction_ = weather.extinction;
  }
  if (count)
    perf_.submit(compute, perf_.solver, count);
  else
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

void Application::recordFrame(Interval& interval, Uint64 encodeStart) {
  const Uint64 now = SDL_GetTicksNS();
  perf_.encode.record((now - encodeStart) * 1e-6);
  interval.longest = std::max(interval.longest, now - interval.previous);
  interval.previous = now;
  ++interval.frames;
  const double seconds = (now - interval.start) * 1e-9;
  if (seconds >= 0.5) {
    toolbar_.updatePerformance(perf_, interval.frames / seconds, interval.steps / seconds,
                               interval.longest * 1e-6);
    perf_.nextInterval();
    interval = {now, now};
  }
}

int Application::run(bool singleFrame) {
  Uint64 lastInput = SDL_GetTicksNS();
  Interval interval{lastInput, lastInput};
  while (true) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    const auto cpuStart = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    perf_.collect();
    atmosphere_.collect(settings_);
    const auto eventStart = SDL_GetTicksNS();
    if (!handleInput(float(eventStart - lastInput) * 1e-9f))
      return 0;
    lastInput = eventStart;
    toolbar_.frame(settings_);
    if (settings_.openSettings) {
      controls_.show();
      settings_.openSettings = false;
    }
    controls_.draw(settings_);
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
    interval.steps += count;
    updateTitle();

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
    perf_.submit(command, perf_.draw);
    perf_.cpu.record((clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - cpuStart) * 1e-6);
    recordFrame(interval, encodeStart);
    if (singleFrame) {
      command->waitUntilCompleted();
      return command->status() == MTL::CommandBufferStatusCompleted ? 0 : 1;
    }
  }
}
