#include "rendering/renderer.hpp"
#include "simulation/air_simulation.hpp"
#include "simulation/atmosphere.hpp"
#include "ui/toolbar.hpp"

namespace {
Stage sceneStage(const SimulationSettings& settings) {
  if (settings.mode == SimulationMode::Dye)
    return Stage::DyeView;
  if (settings.mode == SimulationMode::Acoustic)
    return Stage::Pressure;
  if (settings.isSlice())
    return Stage::Slice;
  return settings.activeOverlay() ? Stage::Fields : Stage::Haze;
}

void fullscreen(MTL::RenderCommandEncoder* encoder, const OrbitCamera::Frame& camera) {
  encoder->setVertexBytes(&camera.skyRayBasis, sizeof(camera.skyRayBasis), 0);
  encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
}

void drawVolume(MTL::RenderCommandEncoder* encoder, const Scene& scene, MTL::Texture* surface) {
  const auto& [world, camera, settings, atmosphere, air, toolbar, relight] = scene;
  switch (settings.mode) {
  case SimulationMode::Dye:
    encoder->setFragmentBuffer(atmosphere.dye(), 0, 0);
    break;
  case SimulationMode::Acoustic:
    encoder->setFragmentBuffer(air.terrain(), 0, 6);
    encoder->setFragmentBuffer(air.state(), 0, 0);
    encoder->setFragmentBytes(&air.size, sizeof(air.size), 1);
    encoder->setFragmentBytes(&settings.pressureGain, sizeof(float), 5);
    break;
  case SimulationMode::Weather:
    atmosphere.bind(encoder, settings.weather);
    encoder->setFragmentTexture(surface, 1);
    break;
  }
  encoder->setFragmentBytes(&camera.eye, sizeof(camera.eye), 2);
  encoder->setFragmentBytes(&world.min, sizeof(world.min), 3);
  encoder->setFragmentBytes(&world.max, sizeof(world.max), 4);
  fullscreen(encoder, camera);
}

void drawLines(MTL::RenderCommandEncoder* encoder, const Scene& scene, Stage stage,
               MTL::Texture* terrain = nullptr) {
  if (terrain)
    encoder->setFragmentTexture(terrain, 1);
  const auto corners = scene.world.corners();
  const auto& vp = scene.camera.viewProjection;
  encoder->setVertexBytes(corners.data(), sizeof(corners), 0);
  encoder->setVertexBytes(&vp, sizeof(vp), 1);
  NS::UInteger vertices = 0;
  if (stage == Stage::Wind) {
    scene.atmosphere.bindWind(encoder);
    vertices = 8 * 4 * 8 * 6;
  } else if (stage == Stage::Grid) {
    const auto& size = scene.air.size;
    const auto nodes = size + 1;
    encoder->setVertexBytes(&size, sizeof(size), 2);
    vertices = 2 * (nodes.y * nodes.z + nodes.z * nodes.x + nodes.x * nodes.y);
  } else {
    constexpr auto ticks = 4 * (2 * (CellsAcross / CellsPerKm) + CellsHigh / CellsPerKm);
    vertices = 24 + (scene.settings.mode == SimulationMode::Acoustic ? 0 : 2 * ticks);
  }
  encoder->drawPrimitives(MTL::PrimitiveTypeLine, NS::UInteger(0), vertices);
}
} // namespace

void Renderer::updateSky(MTL::CommandBuffer* command, float hour, StageProfiler* profile) {
  // Orientation and resolution only affect the final texture lookup.
  if (hour == cachedHour_)
    return;
  auto encoder =
      profile ? profile->compute(command, Stage::SkyLut) : command->computeCommandEncoder();
  encoder->setLabel(skyScattering_->label());
  encoder->setComputePipelineState(skyScattering_.get());
  encoder->setTexture(skyLut_.get(), 0);
  encoder->setBytes(&hour, sizeof(hour), 0);
  encoder->dispatchThreads(MTL::Size(skyLut_->width(), skyLut_->height(), 1), MTL::Size(16, 8, 1));
  encoder->endEncoding();
  cachedHour_ = hour;
}

void Renderer::shadeLakeHits(MTL::CommandBuffer* command, const Scene& scene,
                             StageProfiler* profile) {
  auto encoder = profile ? profile->compute(command, Stage::LakeRays)
                         : command->computeCommandEncoder();
  encoder->setLabel(stageLabel(Stage::LakeRays));
  encoder->setComputePipelineState(lakeRays_.get());
  scene.atmosphere.bindLakeRays(encoder);
  auto eyeGrid = (scene.camera.eye - scene.world.min) *
                 (float(CellsAcross) / (scene.world.max.x - scene.world.min.x));
  encoder->setBytes(&eyeGrid, sizeof(eyeGrid), 4);
  encoder->setBytes(&scene.settings.weather, sizeof(WeatherParameters), BufferParameters);
  encoder->setBuffer(lakeHits_.get(), 0, BufferLakeHits);
  encoder->setBuffer(lakeQueue_.get(), 0, BufferLakeQueue);
  encoder->setTexture(radiance_.get(), 1);
  encoder->dispatchThreadgroups(lakeQueue_.get(), LakeDispatchOffset, MTL::Size(LakeGroupSize, 1, 1));
  encoder->endEncoding();
}

// Keep water and clouds in a single tile pass on Apple GPUs. When sampling,
// store and reload both attachments to measure each draw independently.
bool Renderer::drawWeatherLayers(MTL::CommandBuffer* command, MTL::Texture* surface,
                                 const Scene& scene, StageProfiler* profile) {
  auto w = surface->width(), h = surface->height();
  if (!lakeHits_ || !radiance_ || !limits_ || radiance_->width() != w || radiance_->height() != h) {
    auto texture = [&](MTL::PixelFormat format, const char* label) {
      auto desc = MTL::TextureDescriptor::texture2DDescriptor(format, w, h, false);
      desc->setStorageMode(MTL::StorageModePrivate);
      auto usage = MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead;
      if (format == MTL::PixelFormatRGBA16Float)
        usage |= MTL::TextureUsageShaderWrite;
      desc->setUsage(usage);
      auto result = NS::TransferPtr(surface->device()->newTexture(desc));
      if (result)
        result->setLabel(metalLabel(label));
      return result;
    };
    radiance_ = texture(MTL::PixelFormatRGBA16Float, "Weather / Radiance and opacity");
    limits_ = texture(MTL::PixelFormatRG16Float, "Weather / Cloud and haze distances");
    lakeHits_ = makeLabeledBuffer(surface->device(), "Water / Compacted lake intersections",
                                  w * h * LakeHitBytes, MTL::ResourceStorageModePrivate);
    if (!radiance_ || !limits_ || !lakeHits_)
      return false;
  }
  // Reset count and X on the GPU in command order. Y and Z stay at one.
  auto reset = command->blitCommandEncoder();
  reset->setLabel(metalLabel("Water / Reset lake queue"));
  reset->fillBuffer(lakeQueue_.get(), NS::Range::Make(0, 2 * sizeof(uint32_t)), 0);
  reset->endEncoding();
  auto pass = MTL::RenderPassDescriptor::renderPassDescriptor();
  auto color = pass->colorAttachments()->object(0);
  auto depth = pass->colorAttachments()->object(1);
  color->setTexture(radiance_.get());
  depth->setTexture(limits_.get());
  // The full-screen water shader also initializes rays that miss the box.
  for (auto attachment : {color, depth}) {
    attachment->setLoadAction(MTL::LoadActionDontCare);
    attachment->setStoreAction(MTL::StoreActionStore);
  }
  MTL::RenderCommandEncoder* encoder = nullptr;
  for (auto stage : {Stage::Water, Stage::Clouds}) {
    if (profile)
      profile->render(pass, stage);
    if (!encoder) {
      encoder = command->renderCommandEncoder(pass);
      encoder->setLabel(profile ? stageLabel(stage) : metalLabel("Weather / Water and clouds"));
    }
    encoder->pushDebugGroup(stageLabel(stage));
    encoder->setRenderPipelineState(pipelines_[size_t(stage)].get());
    if (stage == Stage::Clouds) {
      scene.atmosphere.bindCloudMask(encoder);
    } else {
      encoder->setFragmentBuffer(lakeHits_.get(), 0, BufferLakeHits);
      encoder->setFragmentBuffer(lakeQueue_.get(), 0, BufferLakeQueue);
    }
    drawVolume(encoder, scene, surface);
    encoder->popDebugGroup();
    if (profile || stage == Stage::Clouds) {
      encoder->endEncoding();
      encoder = nullptr;
      color->setLoadAction(MTL::LoadActionLoad);
      depth->setLoadAction(MTL::LoadActionLoad);
    }
  }
  shadeLakeHits(command, scene, profile);
  return true;
}

bool Renderer::draw(MTL::CommandBuffer* command, MTL::Texture* target, const Scene& scene,
                    StageProfiler* profile) {
  const auto& settings = scene.settings;
  const auto& atmosphere = scene.atmosphere;
  const float hour = settings.mode == SimulationMode::Acoustic ? 12.f : settings.weather.hour;
  updateSky(command, hour, profile);
  if (scene.relight)
    mesh_.light(command, atmosphere.terrain(), atmosphere.volume(), hour, profile);
  auto* surface = blank_.get();
  if (!settings.isSlice() && settings.mode == SimulationMode::Weather) {
    surface = mesh_.draw(command, pipelines_[size_t(Stage::Terrain)].get(), target,
                         scene.camera.viewProjection, scene.world.min, scene.world.max, profile);
    if (!surface)
      return false;
  }

  auto stage = sceneStage(settings);
  if (stage == Stage::Haze && !drawWeatherLayers(command, surface, scene, profile))
    return false;

  auto pass = MTL::RenderPassDescriptor::renderPassDescriptor();
  auto color = pass->colorAttachments()->object(0);
  color->setTexture(target);
  color->setStoreAction(MTL::StoreActionStore);
  // Split the scene only when collecting per-pass Metal timestamps.
  MTL::RenderCommandEncoder* encoder = nullptr;
  auto begin = [&](Stage stage) {
    if (encoder && profile) {
      encoder->endEncoding();
      color->setLoadAction(MTL::LoadActionLoad);
    } else if (encoder) {
      encoder->popDebugGroup();
    }
    if (profile)
      profile->render(pass, stage);
    if (!encoder || profile) {
      encoder = command->renderCommandEncoder(pass);
      encoder->setLabel(profile ? stageLabel(stage)
                                : metalLabel("Frame / Sky, scene and overlays"));
    }
    if (!profile)
      encoder->pushDebugGroup(stageLabel(stage));
    encoder->setRenderPipelineState(pipelines_[size_t(stage)].get());
    return encoder;
  };
  auto sky = begin(Stage::Sky);
  sky->setFragmentTexture(skyLut_.get(), 0);
  sky->setFragmentBytes(&hour, sizeof(hour), 0);
  fullscreen(sky, scene.camera);
  auto sceneEncoder = begin(stage);
  if (stage == Stage::Haze) {
    sceneEncoder->setFragmentTexture(radiance_.get(), 2);
    sceneEncoder->setFragmentTexture(limits_.get(), 3);
  }
  drawVolume(sceneEncoder, scene, surface);
  if (!settings.isSlice()) {
    if (settings.activeOverlay() == 2)
      drawLines(begin(Stage::Wind), scene, Stage::Wind);
    if (scene.toolbar.showGrid)
      drawLines(begin(Stage::Grid), scene, Stage::Grid, surface);
    drawLines(begin(Stage::Bounds), scene, Stage::Bounds, surface);
  }
  scene.toolbar.draw(begin(Stage::UI), target);
  if (!profile)
    encoder->popDebugGroup();
  encoder->endEncoding();
  return true;
}
