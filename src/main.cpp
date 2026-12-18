#define NS_PRIVATE_IMPLEMENTATION
#define CA_PRIVATE_IMPLEMENTATION
#define MTL_PRIVATE_IMPLEMENTATION
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <SDL3/SDL.h>
#include "air_simulation.hpp"
#include "settings_window.hpp"
#include "performance.hpp"
#include "orbit_camera.hpp"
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
  AirSimulation air;
  if (!air.initialize(device.get(), library.get(), world.max - world.min))
    return 1;
  Performance perf;
  auto terrainCommand = queue->commandBuffer();
  air.buildTerrain(terrainCommand);
  terrainCommand->commit();
  static SimulationSettings settings;
  installToolbar(window, settings);
  SettingsWindow controls;
  const auto nodes = air.size + 1;
  const NS::UInteger gridLines = nodes.y * nodes.z + nodes.z * nodes.x + nodes.x * nodes.y;
  const auto corners = world.corners();
  OrbitCamera camera(world.center(), world.radius());
  Uint64 start = SDL_GetTicksNS();
  Uint64 previous = start;
  Uint64 longest = 0;
  int frames = 0, steps = 0;
  while (true) {
    auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    perf.collect();
    const auto eventStart = SDL_GetTicksNS();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (controls.handle(event)) continue;
      if (event.type == SDL_EVENT_QUIT ||
          event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        return 0;
      if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        if (event.key.key == SDLK_SPACE) togglePlayback();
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
    if (settings.reset) {
      auto command = queue->commandBuffer();
      air.reset(command, settings.pulseAmplitude);
      command->commit();
      settings.reset = false;
    }
    if (!playbackPaused() || settings.stepOnce) {
      int count = playbackPaused() ? 1 : settings.stepsPerFrame;
      auto command = queue->commandBuffer();
      steps += count;
      for (int i = 0; i < count; ++i)
        air.step(command);
      perf.submit(command, perf.solver, count);
      settings.stepOnce = false;
    }
    auto command = queue->commandBuffer();
    auto encoder = command->renderCommandEncoder(pass);
    auto texture = drawable->texture();
    const auto frame = camera.frame(
        static_cast<float>(texture->width()) / texture->height());
    encoder->setVertexBytes(&frame.skyRayBasis, sizeof(frame.skyRayBasis), 0);
    encoder->setRenderPipelineState(pipeline.get());
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0),
                            NS::UInteger(3));
    encoder->setRenderPipelineState(pressurePipeline.get());
    encoder->setFragmentBuffer(air.terrain(), 0, 6);
    encoder->setFragmentBuffer(air.state(), 0, 0);
    encoder->setFragmentBytes(&air.size, sizeof(air.size), 1);
    encoder->setFragmentBytes(&frame.eye, sizeof(frame.eye), 2);
    encoder->setFragmentBytes(&world.min, sizeof(world.min), 3);
    encoder->setFragmentBytes(&settings.pressureGain, sizeof(float), 5);
    encoder->setFragmentBytes(&world.max, sizeof(world.max), 4);
    encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
    encoder->setVertexBytes(corners.data(), sizeof(corners), 0);
    encoder->setVertexBytes(&frame.viewProjection, sizeof(frame.viewProjection), 1);
    if (gridVisible()) {
      encoder->setRenderPipelineState(gridPipeline.get());
      encoder->setVertexBytes(&air.size, sizeof(air.size), 2);
      encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0), gridLines * 2);
    }
    encoder->setRenderPipelineState(boundsPipeline.get());
    encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0),
                            NS::UInteger(24));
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
      updatePerformance(perf, frames / seconds, steps / seconds, longest * 1e-6);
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
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "0");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "%s\n", SDL_GetError());
    return 1;
  }
  auto window = SDL_CreateWindow("Air pressure | Orange: above ambient   Blue: below ambient", 960, 540,
                                 SDL_WINDOW_METAL | SDL_WINDOW_RESIZABLE |
                                     SDL_WINDOW_HIGH_PIXEL_DENSITY);
  auto view = window ? SDL_Metal_CreateView(window) : nullptr;
  int status = 1;
  if (view) {
    if (!SDL_RaiseWindow(window))
      SDL_Log("Could not raise simulation window: %s", SDL_GetError());
    status = render(window, view,
                    argc == 2 && std::string_view(argv[1]) == "--single-frame");
    SDL_Metal_DestroyView(view);
  } else {
    std::fprintf(stderr, "%s\n", SDL_GetError());
  }
  if (window)
    SDL_DestroyWindow(window);
  SDL_Quit();
  return status;
}
