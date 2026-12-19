#include "ui/controls.hpp"
#include "ui/toolbar.hpp"
#include "rendering/orbit_camera.hpp"
#include "simulation/terrain_file.hpp"
#include "ui/overlays.hpp"
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <cstdio>
#include <QuartzCore/QuartzCore.hpp>

bool Toolbar::initialize(SDL_Window* window, MTL::Device* device) {
  IMGUI_CHECKVERSION();
  context_ = ImGui::CreateContext();
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  if (!ImGui_ImplSDL3_InitForMetal(window))
    return false;
  Controls::configure();

  unsigned char* pixels;
  int width, height;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
  auto desc =
      MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, width, height, false);
  desc->setStorageMode(MTL::StorageModeShared);
  atlas_ = NS::TransferPtr(device->newTexture(desc));
  if (!atlas_)
    return false;
  atlas_->replaceRegion(MTL::Region(0, 0, width, height), 0, pixels, width * 4);
  io.Fonts->SetTexID(1);
  MacMenu::install();
  return true;
}

Toolbar::~Toolbar() {
  if (!context_)
    return;
  for (auto& panel : panels_)
    panel.close();
  ImGui::SetCurrentContext(context_);
  if (ImGui::GetIO().BackendPlatformUserData)
    ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext(context_);
}

void Toolbar::Panel::close() {
  if (context) {
    ImGui::SetCurrentContext(context);
    if (ImGui::GetIO().BackendPlatformUserData)
      ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(context);
  }
  if (view)
    SDL_Metal_DestroyView(view);
  if (window)
    SDL_DestroyWindow(window);
  *this = {};
}

void Toolbar::open(MacMenu::Action action) {
  auto& panel = panels_[action];
  if (panel.window) {
    SDL_RestoreWindow(panel.window);
    if (!SDL_GetHintBoolean(SDL_HINT_MAC_BACKGROUND_APP, false))
      SDL_RaiseWindow(panel.window);
    return;
  }
  const int height = action == MacMenu::Camera ? 210 : action == MacMenu::Playback ? 330 : 600;
  panel.window = SDL_CreateWindow(MacMenu::titles[action], 420, height,
      SDL_WINDOW_METAL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (panel.window) {
    SDL_SetWindowMinimumSize(panel.window, 390, 180);
    panel.view = SDL_Metal_CreateView(panel.window);
  }
  if (panel.view) {
    auto layer = static_cast<CA::MetalLayer*>(SDL_Metal_GetLayer(panel.view));
    layer->setDevice(atlas_->device());
    layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
    ImGui::SetCurrentContext(context_);
    panel.context = ImGui::CreateContext(ImGui::GetIO().Fonts);
    ImGui::SetCurrentContext(panel.context);
    ImGui::GetIO().IniFilename = nullptr;
    Controls::configure();
    if (ImGui_ImplSDL3_InitForMetal(panel.window))
      return;
  }
  SDL_Log("Could not open %s: %s", MacMenu::titles[action], SDL_GetError());
  panel.close();
}

bool Toolbar::handle(const SDL_Event& event) {
  if (auto window = SDL_GetWindowFromEvent(&event)) {
    for (auto& panel : panels_) {
      if (panel.window != window)
        continue;
      if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        panel.close();
      } else {
        ImGui::SetCurrentContext(panel.context);
        ImGui_ImplSDL3_ProcessEvent(&event);
      }
      return true;
    }
  }
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDL3_ProcessEvent(&event);
  auto& io = ImGui::GetIO();
  switch (event.type) {
  case SDL_EVENT_MOUSE_MOTION:
  case SDL_EVENT_MOUSE_WHEEL:
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    return io.WantCaptureMouse;
  case SDL_EVENT_KEY_DOWN:
    return io.WantCaptureKeyboard || io.NavVisible;
  default:
    return false;
  }
}

void Toolbar::terrainPanel(SimulationSettings& settings) {
  ImGui::Text("%d × %d × %d cells", settings.grid.width, settings.grid.width, settings.grid.height);
  ImGui::BeginDisabled(terrainAction != TerrainAction::None);
  if (ImGui::Button("Open terrain..."))
    terrainAction = TerrainAction::Load;
  ImGui::SameLine();
  ImGui::BeginDisabled(settings.mode != SimulationMode::Weather || settings.reset);
  if (ImGui::Button("Save terrain..."))
    terrainAction = TerrainAction::Save;
  ImGui::EndDisabled();
  ImGui::TextDisabled("Loading restarts weather and pauses.");
  ImGui::SeparatorText("Environments");
  for (const auto& environment : TerrainFile::environments) {
    if (ImGui::Button(environment.label, {-1, 0})) {
      environmentPath = environment.path();
      terrainAction = TerrainAction::Load;
    }
  }
  ImGui::SeparatorText("Generate terrain");
  for (int width : {64, 128, 256}) {
    for (int height : {32, 64, 128}) {
      GridSize grid{width, height};
      if (!grid.supported())
        continue;
      char label[48];
      std::snprintf(label, sizeof(label), "%d × %d × %d", width, width, height);
      if (ImGui::Button(label, {-1, 0})) {
        generatedGrid = grid;
        terrainAction = TerrainAction::Generated;
      }
    }
  }
  ImGui::EndDisabled();
}

void Toolbar::frame(SimulationSettings& settings, OrbitCamera& camera, const OrbitCamera& defaultCamera) {
  auto resetCamera = [&] { camera = defaultCamera; };
  while (auto action = MacMenu::poll()) {
    switch (*action) {
    case MacMenu::TogglePlay: paused = !paused; break;
    case MacMenu::Step: settings.stepOnce = paused; break;
    case MacMenu::Restart: settings.reset = true; break;
    case MacMenu::Weather: settings.selectMode(SimulationMode::Weather); break;
    case MacMenu::Pulse:
      settings.selectMode(SimulationMode::Acoustic);
      open(MacMenu::Playback);
      break;
    case MacMenu::Load:
    case MacMenu::Save:
      if (terrainAction == TerrainAction::None)
        terrainAction = *action == MacMenu::Load ? TerrainAction::Load : TerrainAction::Save;
      break;
    case MacMenu::Grid: showGrid = !showGrid; break;
    case MacMenu::Fly: camera.toggleFree(); break;
    case MacMenu::ResetCamera: resetCamera(); break;
    default: open(*action); break;
    }
  }

  // The main context owns the shared font atlas and must begin each frame first.
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();

  for (int i = 0; i < MacMenu::PanelCount; ++i) {
    auto& panel = panels_[i];
    if (!panel.window || (SDL_GetWindowFlags(panel.window) & SDL_WINDOW_MINIMIZED))
      continue;
    ImGui::SetCurrentContext(panel.context);
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::Begin(MacMenu::titles[i], nullptr, ImGuiWindowFlags_NoTitleBar |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);
    ImGui::PopStyleVar();
    switch (i) {
    case MacMenu::Performance:
      ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {4, 1});
      performancePanel();
      ImGui::PopStyleVar();
      break;
    case MacMenu::Terrain: terrainPanel(settings); break;
    case MacMenu::Camera: {
      bool freeFlight = camera.isFree();
      if (ImGui::Checkbox("Free flight", &freeFlight))
        camera.toggleFree();
      ImGui::TextWrapped(camera.isFree() ? "Drag to look around. Move with WASD and use Q/E to descend or climb."
                                         : "Drag to orbit and scroll to zoom.");
      if (ImGui::Button("Reset camera"))
        resetCamera();
      break;
    }
    default: simulationPanel(settings, static_cast<MacMenu::Action>(i)); break;
    }
    ImGui::End();
    ImGui::Render();
  }
  MacMenu::update(paused, settings.mode == SimulationMode::Weather, showGrid, camera.isFree(),
                  terrainAction != TerrainAction::None, settings.reset);
  ImGui::SetCurrentContext(context_);
  if (int overlay = settings.activeOverlay())
    drawOverlayLegend(overlays[overlay], 10);
  ImGui::Render();
  if (settings.reset) {
    history_.frames.clear();
    renderSnapshot_ = {};
    steppedSinceRefresh_ = false;
    simulationSnapshot_ = {};
    hasSimulationSample_ = false;
  }
}

void Toolbar::draw(MTL::RenderCommandEncoder* encoder, MTL::Texture* target) {
  ImGui::SetCurrentContext(context_);
  encode(encoder, target);
}

void Toolbar::drawPanels(MTL::CommandBuffer* command, MTL::RenderPipelineState* pipeline,
                         StageProfiler* profile) {
  for (auto& panel : panels_) {
    if (!panel.window || (SDL_GetWindowFlags(panel.window) & SDL_WINDOW_MINIMIZED))
      continue;
    ImGui::SetCurrentContext(panel.context);
    auto layer = static_cast<CA::MetalLayer*>(SDL_Metal_GetLayer(panel.view));
    auto drawable = layer->nextDrawable();
    if (!drawable)
      continue;
    auto pass = MTL::RenderPassDescriptor::renderPassDescriptor();
    auto color = pass->colorAttachments()->object(0);
    color->setTexture(drawable->texture());
    color->setLoadAction(MTL::LoadActionClear);
    color->setStoreAction(MTL::StoreActionStore);
    if (profile)
      profile->render(pass, Stage::UI);
    auto encoder = command->renderCommandEncoder(pass);
    encoder->setLabel(metalLabel(SDL_GetWindowTitle(panel.window)));
    encoder->setRenderPipelineState(pipeline);
    encode(encoder, drawable->texture());
    encoder->endEncoding();
    command->presentDrawable(drawable);
  }
  ImGui::SetCurrentContext(context_);
}

void Toolbar::encode(MTL::RenderCommandEncoder* encoder, MTL::Texture* target) {
  auto* data = ImGui::GetDrawData();
  if (!data || data->DisplaySize.x <= 0 || data->DisplaySize.y <= 0)
    return;
  static_assert(sizeof(ImDrawVert) == 20 && sizeof(ImDrawIdx) == 2);
  encoder->setVertexBytes(&data->DisplaySize, sizeof(ImVec2), 1);
  encoder->setFragmentTexture(atlas_.get(), 0);
  float sx = target->width() / data->DisplaySize.x;
  float sy = target->height() / data->DisplaySize.y;
  for (auto* list : data->CmdLists) {
    if (list->IdxBuffer.empty())
      continue;
    auto upload = [&](const auto& buffer, const char* kind) {
      char label[128];
      std::snprintf(label, sizeof(label), "ImGui / %s / %s",
                    list->_OwnerName ? list->_OwnerName : "Draw list", kind);
      return makeLabeledBuffer(target->device(), label, buffer.Data, buffer.size_in_bytes(),
                               MTL::ResourceStorageModeShared);
    };
    auto vertices = upload(list->VtxBuffer, "Vertices");
    auto indices = upload(list->IdxBuffer, "Indices");
    if (!vertices || !indices)
      continue;
    encoder->setVertexBuffer(vertices.get(), 0, 0);
    for (const auto& cmd : list->CmdBuffer) {
      auto r = cmd.ClipRect;
      float x = std::max(0.f, r.x * sx), y = std::max(0.f, r.y * sy);
      float right = std::min(float(target->width()), r.z * sx);
      float bottom = std::min(float(target->height()), r.w * sy);
      if (right - x < 1 || bottom - y < 1)
        continue;
      encoder->setScissorRect({size_t(x), size_t(y), size_t(right - x), size_t(bottom - y)});
      encoder->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, cmd.ElemCount,
                                     MTL::IndexTypeUInt16, indices.get(), cmd.IdxOffset * 2);
    }
  }
}
