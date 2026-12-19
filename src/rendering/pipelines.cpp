#include "rendering/renderer.hpp"

bool Renderer::initialize(MTL::Device* device, MTL::Library* library, MTL::PixelFormat format) {
  auto makePipeline = [&](Stage stage, const char* vertexName, const char* fragmentName,
                          bool blend = false, bool terrain = false) {
    auto vertex = NS::TransferPtr(library->newFunction(metalLabel(vertexName)));
    auto fragment = NS::TransferPtr(library->newFunction(metalLabel(fragmentName)));
    if (!vertex || !fragment)
      return false;
    auto descriptor = NS::TransferPtr(MTL::RenderPipelineDescriptor::alloc()->init());
    descriptor->setLabel(stageLabel(stage));
    descriptor->setVertexFunction(vertex.get());
    descriptor->setFragmentFunction(fragment.get());
    bool layer = stage == Stage::Water || stage == Stage::Clouds;
    descriptor->colorAttachments()->object(0)->setPixelFormat(
        terrain || layer ? MTL::PixelFormatRGBA16Float : format);
    if (layer)
      descriptor->colorAttachments()->object(1)->setPixelFormat(MTL::PixelFormatRG16Float);
    if (terrain)
      descriptor->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);
    if (blend) {
      auto color = descriptor->colorAttachments()->object(0);
      color->setBlendingEnabled(true);
      color->setSourceRGBBlendFactor(MTL::BlendFactorSourceAlpha);
      color->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
    }
    NS::Error* error = nullptr;
    auto& result = pipelines_[size_t(stage)];
    result = NS::TransferPtr(device->newRenderPipelineState(descriptor.get(), &error));
    if (!result)
      std::fprintf(stderr, "Pipeline %s failed: %s\n", fragmentName,
                   error ? error->localizedDescription()->utf8String() : "unknown error");
    return bool(result);
  };
  lakeRays_ = makeComputePipeline(device, library, Stage::LakeRays, "shadeLakeHits");
  const uint32_t initial[] = {0, 0, 1, 1};
  lakeQueue_ = makeLabeledBuffer(device, "Water / Hit count and indirect dispatch grid",
                                 initial, sizeof(initial), MTL::ResourceStorageModeShared);
  if (!lakeRays_ || !lakeQueue_)
    return false;
  skyScattering_ = makeComputePipeline(device, library, Stage::SkyLut, "buildSkyLut");
  auto sky =
      MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA16Float, 256, 128, false);
  sky->setStorageMode(MTL::StorageModePrivate);
  sky->setUsage(MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite);
  skyLut_ = NS::TransferPtr(device->newTexture(sky));
  if (!skyScattering_ || !skyLut_)
    return false;

  // Slice shaders share a texture signature with the 3D volume.
  blank_ = NS::TransferPtr(device->newTexture(
      MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA16Float, 1, 1, false)));
  return blank_ && mesh_.initialize(device, library) &&
         makePipeline(Stage::Sky, "skyVertex", "skyFragment") &&
         makePipeline(Stage::Bounds, "boundsVertex", "boundsFragment") &&
         makePipeline(Stage::Grid, "gridVertex", "gridFragment", true) &&
         makePipeline(Stage::Pressure, "skyVertex", "pressureVolume", true) &&
         makePipeline(Stage::Water, "skyVertex", "weatherWater") &&
         makePipeline(Stage::Clouds, "cloudVertex", "weatherClouds") &&
         makePipeline(Stage::Haze, "skyVertex", "weatherHaze", true) &&
         makePipeline(Stage::Fields, "skyVertex", "weatherFields", true) &&
         makePipeline(Stage::Slice, "sliceVertex", "weatherFields") &&
         makePipeline(Stage::DyeView, "sliceVertex", "dyeDisplay") &&
         makePipeline(Stage::Wind, "windVector", "boundsFragment") &&
         makePipeline(Stage::Terrain, "terrainVertex", "terrainFragment", false, true) &&
         makePipeline(Stage::UI, "uiVertex", "uiFragment", true);
}
