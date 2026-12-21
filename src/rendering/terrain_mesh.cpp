#include "rendering/terrain_mesh.hpp"

bool TerrainMesh::initialize(MTL::Device* device, const GridLibrary& library) {
  grid_ = library.grid;
  bake_ = makeComputePipeline(device, library, Stage::Lighting, "bakeTerrainBounce");
  shade_ = makeComputePipeline(device, library, Stage::Lighting, "lightFaces");
  auto desc = NS::TransferPtr(MTL::DepthStencilDescriptor::alloc()->init());
  desc->setLabel(metalLabel("Terrain / Nearest visible face"));
  desc->setDepthCompareFunction(MTL::CompareFunctionLess);
  desc->setDepthWriteEnabled(true);
  depthState_ = NS::TransferPtr(device->newDepthStencilState(desc.get()));
  return bake_ && shade_ && depthState_;
}

bool TerrainMesh::rebuild(MTL::Buffer* terrain) {
  auto* cells = static_cast<const uint8_t*>(terrain->contents());
  const int size[] = {grid_.width, grid_.height, grid_.width};
  const int stride[] = {1, grid_.width, grid_.width * grid_.height};
  auto solid = [](uint8_t id) { return id != 0 && id != WaterMaterial; };
  std::vector<Quad> quads;
  std::vector<Face> faces;
  for (unsigned side = 0; side < 6; ++side) {
    int axis = side / 2, u = (axis + 1) % 3, v = (axis + 2) % 3, sign = (side & 1) ? 1 : -1;
    int width = size[u], height = size[v];
    std::vector<uint8_t> mask(width * height);
    for (int plane = 0; plane < size[axis]; ++plane) {
      bool boundary = plane + sign < 0 || plane + sign >= size[axis];
      for (int y = 0; y < height; ++y) {
        int i = plane * stride[axis] + y * stride[v];
        for (int x = 0; x < width; ++x, i += stride[u])
          mask[y * width + x] =
              solid(cells[i]) && (boundary || !solid(cells[i + sign * stride[axis]])) ? cells[i]
                                                                                      : 0;
      }
      for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
          auto* row = mask.data() + y * width + x;
          auto material = *row;
          if (!material)
            continue;
          int w = 1, h = 1;
          while (x + w < width && row[w] == material)
            ++w;
          while (y + h < height) {
            int j = 0;
            while (j < w && row[h * width + j] == material)
              ++j;
            if (j < w)
              break;
            ++h;
          }
          unsigned p[3];
          p[axis] = plane + (sign > 0);
          p[u] = x;
          p[v] = y;
          quads.push_back(
              {p[0], p[1], p[2], side, unsigned(w), unsigned(h), unsigned(faces.size())});
          for (int b = 0; b < h; ++b) {
            std::fill_n(row + b * width, w, 0);
            int i = plane * stride[axis] + (y + b) * stride[v] + x * stride[u];
            for (int a = 0; a < w; ++a, i += stride[u])
              faces.push_back({unsigned(i), side});
          }
        }
    }
  }
  auto* device = terrain->device();
  count_ = quads.size();
  lights_ = faces.size();
  if (!count_)
    return false;
  rectangles_ = makeLabeledBuffer(device, "Terrain / Merged surface quads", quads.data(),
                                  count_ * sizeof(Quad), MTL::ResourceStorageModeShared);
  faces_ = makeLabeledBuffer(device, "Terrain / Exposed voxel faces", faces.data(),
                             lights_ * sizeof(Face), MTL::ResourceStorageModeShared);
  colors_ = makeLabeledBuffer(device, "Terrain / Lit face colors", lights_ * 8,
                              MTL::ResourceStorageModePrivate);
  bounceLinks_ = makeLabeledBuffer(device, "Terrain / Nearby diffuse reflectors",
                                   lights_ * TerrainBounceRays * sizeof(uint16_t),
                                   MTL::ResourceStorageModePrivate);
  needsBake_ = true;
  return rectangles_ && faces_ && colors_ && bounceLinks_;
}

void TerrainMesh::light(MTL::CommandBuffer* cmd, MTL::Buffer* terrain, MTL::Buffer* liquid,
                        MTL::Texture* volume, float hour, StageProfiler* profile) {
  if (needsBake_) {
    auto* bake = cmd->computeCommandEncoder();
    bake->setLabel(metalLabel("Lighting / Cache terrain bounce paths"));
    bake->setComputePipelineState(bake_.get());
    bake->setBuffer(faces_.get(), 0, 0);
    bake->setBuffer(terrain, 0, 1);
    bake->setBuffer(bounceLinks_.get(), 0, 2);
    bake->dispatchThreads(MTL::Size(lights_ * TerrainBounceRays, 1, 1), MTL::Size(128, 1, 1));
    bake->endEncoding();
    needsBake_ = false;
  }
  auto* e = profile ? profile->compute(cmd, Stage::Lighting) : cmd->computeCommandEncoder();
  e->setLabel(shade_->label());
  e->setComputePipelineState(shade_.get());
  e->setBuffer(faces_.get(), 0, 0);
  e->setBuffer(terrain, 0, 1);
  e->setBuffer(colors_.get(), 0, 2);
  e->setBuffer(liquid, 0, 4);
  e->setBuffer(bounceLinks_.get(), 0, 5);
  e->setBytes(&hour, sizeof(hour), 3);
  e->setTexture(volume, 0);
  e->dispatchThreads(MTL::Size(lights_, 1, 1), MTL::Size(128, 1, 1));
  e->endEncoding();
}

MTL::Texture* TerrainMesh::draw(MTL::CommandBuffer* cmd, MTL::RenderPipelineState* pipeline,
                                MTL::Texture* target, const simd_float4x4& vp, simd_float3 lower,
                                simd_float3 upper, simd_float3 eye, MTL::Texture* sky, float hour,
                                StageProfiler* profile) {
  auto w = target->width(), h = target->height();
  if (!surface_ || !depth_ || surface_->width() != w || surface_->height() != h) {
    auto texture = [&](MTL::PixelFormat format, MTL::TextureUsage usage) {
      auto* d = MTL::TextureDescriptor::texture2DDescriptor(format, w, h, false);
      d->setStorageMode(MTL::StorageModePrivate);
      d->setUsage(usage);
      return NS::TransferPtr(target->device()->newTexture(d));
    };
    surface_ = texture(MTL::PixelFormatRGBA16Float,
                       MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead);
    depth_ = texture(MTL::PixelFormatDepth32Float, MTL::TextureUsageRenderTarget);
    if (!surface_ || !depth_)
      return nullptr;
  }
  auto* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
  auto* color = pass->colorAttachments()->object(0);
  color->setTexture(surface_.get());
  color->setLoadAction(MTL::LoadActionClear);
  color->setClearColor(MTL::ClearColor(0, 0, 0, 0));
  color->setStoreAction(MTL::StoreActionStore);
  auto* z = pass->depthAttachment();
  z->setTexture(depth_.get());
  z->setLoadAction(MTL::LoadActionClear);
  z->setClearDepth(1);
  z->setStoreAction(MTL::StoreActionDontCare);
  if (profile)
    profile->render(pass, Stage::Terrain);
  auto* e = cmd->renderCommandEncoder(pass);
  e->setLabel(pipeline->label());
  e->setRenderPipelineState(pipeline);
  e->setDepthStencilState(depthState_.get());
  e->setFrontFacingWinding(MTL::WindingCounterClockwise);
  e->setCullMode(MTL::CullModeBack);
  e->setVertexBuffer(rectangles_.get(), 0, 0);
  e->setVertexBytes(&vp, sizeof(vp), 1);
  e->setVertexBytes(&lower, sizeof(lower), 2);
  e->setVertexBytes(&upper, sizeof(upper), 3);
  e->setFragmentBuffer(colors_.get(), 0, 0);
  e->setFragmentBytes(&eye, sizeof(eye), 1);
  e->setFragmentBytes(&hour, sizeof(hour), 2);
  e->setFragmentTexture(sky, 0);
  e->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(6), count_);
  e->endEncoding();
  return surface_.get();
}
