#define NS_PRIVATE_IMPLEMENTATION
#define CA_PRIVATE_IMPLEMENTATION
#define MTL_PRIVATE_IMPLEMENTATION
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <SDL3/SDL.h>
#include "air_simulation.hpp"
#include "atmosphere.hpp"
#include "settings_window.hpp"
#include "toolbar.hpp"
#include "orbit_camera.hpp"
#include "overlays.hpp"
#include "world_bounds.hpp"
#include <cstdio>
#include <string_view>

int render(SDL_Window* window, SDL_MetalView view, bool singleFrame) {
  auto device = NS::TransferPtr(MTL::CreateSystemDefaultDevice());
  if (!device)
    return 1;
  auto layer = static_cast<CA::MetalLayer *>(SDL_Metal_GetLayer(view));
  layer->setDevice(device.get());
  layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
  auto queue = NS::TransferPtr(device->newCommandQueue());
  NS::Error *error = nullptr;
  auto string = [](const char *s) {
    return NS::String::string(s, NS::UTF8StringEncoding);
  };
  auto library =
      NS::TransferPtr(device->newLibrary(string(SKY_LIBRARY), &error));
  if (!library) {
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
    return 1;
  }
  auto makePipeline = [&](const char* vertexName, const char* fragmentName, bool blend = false) {
    auto vertex = NS::TransferPtr(library->newFunction(string(vertexName)));
    auto fragment = NS::TransferPtr(library->newFunction(string(fragmentName)));
    auto descriptor =
        NS::TransferPtr(MTL::RenderPipelineDescriptor::alloc()->init());
    descriptor->setVertexFunction(vertex.get());
    descriptor->setFragmentFunction(fragment.get());
    descriptor->colorAttachments()->object(0)->setPixelFormat(
        layer->pixelFormat());
    if (blend) {
      auto color = descriptor->colorAttachments()->object(0);
      color->setBlendingEnabled(true);
      color->setSourceRGBBlendFactor(MTL::BlendFactorSourceAlpha);
      color->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
    }
    return
        NS::TransferPtr(device->newRenderPipelineState(descriptor.get(), &error));
  };
  auto pipeline = makePipeline("skyVertex", "skyFragment");
  if (!pipeline) {
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
    return 1;
  }
  auto boundsPipeline = makePipeline("boundsVertex", "boundsFragment");
  if (!boundsPipeline) {
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
    return 1;
  }
  auto gridPipeline = makePipeline("gridVertex", "gridFragment", true);
  if (!gridPipeline) {
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
    return 1;
  }
  const WorldBounds world{{-8, 0, -8}, {8, 8, 8}};
  auto pressurePipeline = makePipeline("skyVertex", "pressureVolume", true);
  if (!pressurePipeline) {
    std::fprintf(stderr, "%s\n", error->localizedDescription()->utf8String());
    return 1;
  }
  auto weatherPipeline = makePipeline("skyVertex", "weatherVolume", true);
  auto overlayPipeline = makePipeline("skyVertex", "weatherFields", true);
  auto slicePipeline = makePipeline("sliceVertex", "weatherFields");
  auto dyePipeline = makePipeline("sliceVertex","dyeDisplay");
  auto windPipeline = makePipeline("windVector", "boundsFragment");
  Atmosphere atmosphere;
  if (!overlayPipeline || !windPipeline || !dyePipeline || !weatherPipeline || !slicePipeline || !atmosphere.initialize(device.get(),library.get()))
    return 1;
  AirSimulation air;
  if (!air.initialize(device.get(), library.get(), world.max - world.min))
    return 1;
  Performance perf;
  auto terrainCommand = queue->commandBuffer();
  air.buildTerrain(terrainCommand);
  terrainCommand->commit();
  SimulationSettings settings;
  Toolbar toolbar;
  auto uiPipeline = makePipeline("uiVertex", "uiFragment", true);
  if (!uiPipeline || !toolbar.initialize(window, device.get())) {
    SDL_Log("Toolbar initialization failed: %s", error ? error->localizedDescription()->utf8String() : SDL_GetError());
    return 1;
  }
  SettingsWindow controls;
  const auto nodes = air.size + 1;
  const NS::UInteger gridLines = nodes.y * nodes.z + nodes.z * nodes.x + nodes.x * nodes.y;
  const auto corners = world.corners();
  OrbitCamera camera(world.center(), world.radius());
  float lastHour = -1, lastExtinction = -1;
  Uint64 start = SDL_GetTicksNS();
  Uint64 lastInput = start;
  Uint64 previous = start;
  Uint64 longest = 0;
  int shownOverlay = 0;
  int frames = 0, steps = 0;
  while (true) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    perf.collect();
    atmosphere.collect(settings);
    const auto eventStart = SDL_GetTicksNS();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (controls.handle(event) || toolbar.handle(event)) continue;
      if (event.type == SDL_EVENT_QUIT ||
          event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        return 0;
      if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        if (event.key.key == SDLK_F) camera.toggleFree();
        if (event.key.key == SDLK_HOME) camera = OrbitCamera(world.center(), world.radius());
        if (event.key.key == SDLK_SPACE) toolbar.paused = !toolbar.paused;
        if (event.key.key == SDLK_R) settings.reset = true;
        if (event.key.key == SDLK_N || event.key.key == SDLK_RIGHT)
          settings.stepOnce = true;
      }
      if (event.type == SDL_EVENT_MOUSE_MOTION &&
          (event.motion.state & SDL_BUTTON_LMASK))
        camera.orbit(event.motion.xrel, event.motion.yrel);
      if (event.type == SDL_EVENT_MOUSE_WHEEL)
        camera.zoom(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED
                        ? -event.wheel.y : event.wheel.y);
    }
    if (SDL_GetKeyboardFocus() == window) {
      const bool* keys = SDL_GetKeyboardState(nullptr);
      float travel = 8.0f * std::min(0.1f, float(eventStart-lastInput)*1e-9f);
      camera.fly(travel*(keys[SDL_SCANCODE_W]-keys[SDL_SCANCODE_S]),
                 travel*(keys[SDL_SCANCODE_D]-keys[SDL_SCANCODE_A]),
                 travel*(keys[SDL_SCANCODE_E]-keys[SDL_SCANCODE_Q]));
    }
    lastInput = eventStart;
    toolbar.frame(settings);
    if (settings.openSettings) {
      controls.show();
      settings.openSettings = false;
    }
    controls.draw(settings);
    const auto waitStart = SDL_GetTicksNS();
    perf.events.record((waitStart - eventStart) * 1e-6);
    auto drawable = layer->nextDrawable();
    const auto encodeStart = SDL_GetTicksNS();
    perf.drawable.record((encodeStart - waitStart) * 1e-6);
    if (!drawable) {
      if (singleFrame)
        return 1;
      SDL_Delay(16);
      continue;
    }
    auto pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto color = pass->colorAttachments()->object(0);
    color->setTexture(drawable->texture());
    color->setStoreAction(MTL::StoreActionStore);
    auto& weather = settings.weather;
    int count = toolbar.paused ? int(settings.stepOnce) : settings.stepsPerFrame;
    if (settings.reset || count || (!settings.dyeTest && !settings.acoustic &&
        (weather.hour != lastHour || weather.extinction != lastExtinction))) {
      auto compute = queue->commandBuffer();
      if (settings.dyeTest) {
        atmosphere.shiftDye(compute,settings,count);
      } else if (settings.acoustic) {
        if (settings.reset) air.reset(compute, settings.pulseAmplitude);
        for (int i=0; i<count; ++i) air.step(compute);
      } else {
        atmosphere.update(compute,settings,count);
        lastHour = weather.hour;
        lastExtinction = weather.extinction;
      }
      if (count) perf.submit(compute,perf.solver,count);
      else compute->commit();
      steps += count;
      settings.reset = settings.stepOnce = false;
    }
    const bool slice = settings.dyeTest || (!settings.acoustic && weather.view != 0);
    int overlay = slice || settings.acoustic ? 0 : weather.overlay;
    if (shownOverlay != overlay) {
      shownOverlay = overlay;
      const auto& info = overlays[overlay];
      char title[180];
      std::snprintf(title, sizeof(title), "%s (%s)   Blue %g   White %g   Red %g",
                    info.name, info.units, info.low, (info.low+info.high)/2, info.high);
      SDL_SetWindowTitle(window, overlay ? title : "Weather");
    }
    auto command = queue->commandBuffer();
    auto encoder = command->renderCommandEncoder(pass);
    auto texture = drawable->texture();
    const auto frame = camera.frame(
        static_cast<float>(texture->width()) / texture->height());
    encoder->setVertexBytes(&frame.skyRayBasis, sizeof(frame.skyRayBasis), 0);
    float hour = settings.acoustic ? 12.0f : weather.hour;
    encoder->setFragmentBytes(&hour,sizeof(hour),0);
    encoder->setRenderPipelineState(pipeline.get());
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0),
                            NS::UInteger(3));
    if (settings.dyeTest) {
      encoder->setRenderPipelineState(dyePipeline.get());
      encoder->setFragmentBuffer(atmosphere.dye(),0,0);
    } else if (settings.acoustic) {
      encoder->setRenderPipelineState(pressurePipeline.get());
      encoder->setFragmentBuffer(air.terrain(), 0, 6);
      encoder->setFragmentBuffer(air.state(), 0, 0);
      encoder->setFragmentBytes(&air.size, sizeof(air.size), 1);
      encoder->setFragmentBytes(&settings.pressureGain, sizeof(float), 5);
    } else {
      auto volume = overlay ? overlayPipeline.get() : weatherPipeline.get();
      encoder->setRenderPipelineState(slice ? slicePipeline.get() : volume);
      atmosphere.bind(encoder,weather);
    }
    encoder->setFragmentBytes(&frame.eye, sizeof(frame.eye), 2);
    encoder->setFragmentBytes(&world.min, sizeof(world.min), 3);
    encoder->setFragmentBytes(&world.max, sizeof(world.max), 4);
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
    if (!slice) {
      encoder->setVertexBytes(corners.data(), sizeof(corners), 0);
      encoder->setVertexBytes(&frame.viewProjection, sizeof(frame.viewProjection), 1);
      if (overlay == 2) {
        encoder->setRenderPipelineState(windPipeline.get());
        atmosphere.bindWind(encoder);
        encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0), NS::UInteger(8*4*8*6));
      }
      if (toolbar.showGrid) {
        encoder->setRenderPipelineState(gridPipeline.get());
        encoder->setVertexBytes(&air.size, sizeof(air.size), 2);
        encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0), gridLines * 2);
      }
      encoder->setRenderPipelineState(boundsPipeline.get());
      constexpr NS::UInteger ticks = 4 * (2 * (CellsAcross / CellsPerKm) + CellsHigh / CellsPerKm);
      encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0),
                              NS::UInteger(24 + (settings.acoustic ? 0 : 2 * ticks)));
    }
    encoder->setRenderPipelineState(uiPipeline.get());
    toolbar.draw(encoder, texture);
    encoder->endEncoding();
    command->presentDrawable(drawable);
    perf.submit(command, perf.draw);
    const Uint64 now = SDL_GetTicksNS();
    perf.encode.record((now - encodeStart) * 1e-6);
    longest = std::max(longest, now - previous);
    previous = now;
    ++frames;
    const double seconds = (now - start) * 1e-9;
    if (seconds >= 0.5) {
      toolbar.updatePerformance(perf, frames / seconds, steps / seconds, longest * 1e-6);
      perf.nextInterval();
      start = now;
      frames = steps = 0;
      longest = 0;
    }
    if (singleFrame) {
      command->waitUntilCompleted();
      return command->status() == MTL::CommandBufferStatusCompleted ? 0 : 1;
    }
  }
}

int main(int argc, char **argv) {
  auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
  bool noFocus = false, singleFrame = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--no-focus")
      noFocus = true;
    else if (arg == "--single-frame")
      singleFrame = true;
  }
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, noFocus ? "1" : "0");
  if (noFocus)
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "%s\n", SDL_GetError());
    return 1;
  }
  auto window = SDL_CreateWindow("Weather", 960, 540,
                                 SDL_WINDOW_METAL | SDL_WINDOW_RESIZABLE |
                                     SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (noFocus)
    SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
  auto view = window ? SDL_Metal_CreateView(window) : nullptr;
  int status = 1;
  if (view) {
    if (!noFocus && !SDL_RaiseWindow(window))
      SDL_Log("Could not raise simulation window: %s", SDL_GetError());
    status = render(window, view,
                    singleFrame);
    SDL_Metal_DestroyView(view);
  } else {
    std::fprintf(stderr, "%s\n", SDL_GetError());
  }
  if (window)
    SDL_DestroyWindow(window);
  SDL_Quit();
  return status;
}
