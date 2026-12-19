#include "ui/toolbar.hpp"
#include "rendering/orbit_camera.hpp"
#include "simulation/terrain_file.hpp"
#include "ui/overlays.hpp"
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <cstdio>

bool Toolbar::initialize(SDL_Window* window, MTL::Device* device) {
  IMGUI_CHECKVERSION();
  context_ = ImGui::CreateContext();
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  if (!ImGui_ImplSDL3_InitForMetal(window))
    return false;
  auto& style = ImGui::GetStyle();
  style.FrameRounding = 4;
  style.WindowRounding = 7;
  style.FramePadding = {10, 6};
  style.WindowPadding = {12, 10};
  style.Colors[ImGuiCol_WindowBg] = {0.05f, 0.08f, 0.12f, 0.95f};

  // The toolbar only uses the built-in font and solid shapes.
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
  return true;
}

Toolbar::~Toolbar() {
  if (!context_)
    return;
  ImGui::SetCurrentContext(context_);
  if (ImGui::GetIO().BackendPlatformUserData)
    ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext(context_);
}

bool Toolbar::handle(const SDL_Event& event) {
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
    return io.WantCaptureKeyboard;
  default:
    return false;
  }
}

void Toolbar::frame(SimulationSettings& settings, OrbitCamera& camera) {
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  float width = ImGui::GetIO().DisplaySize.x;
  ImGui::SetNextWindowPos({width - 10, 10}, ImGuiCond_Always, {1, 0});
  ImGui::Begin("Toolbar", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                   ImGuiWindowFlags_NoMove);
  if (ImGui::Button("Performance"))
    showStats_ = !showStats_;
  ImGui::SameLine();
  if (ImGui::Button("Simulation"))
    showSimulation_ = !showSimulation_;
  ImGui::SameLine();
  ImGui::BeginDisabled(terrainAction != TerrainAction::None);
  if (ImGui::Button("Terrain"))
    ImGui::OpenPopup("Terrain files");
  if (ImGui::BeginPopup("Terrain files")) {
    ImGui::TextDisabled(settings.weather.loadedTerrain ? "Loaded terrain" : "Generated terrain");
    ImGui::TextDisabled("%d x %d x %d cells", settings.grid.width, settings.grid.width,
                        settings.grid.height);
    if (ImGui::BeginMenu("Environments")) {
      for (const auto& environment : TerrainFile::environments) {
        if (ImGui::MenuItem(environment.label)) {
          environmentPath = environment.path();
          terrainAction = TerrainAction::Load;
        }
      }
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Load terrain..."))
      terrainAction = TerrainAction::Load;
    if (ImGui::MenuItem("Save terrain...", nullptr, false,
                        settings.mode == SimulationMode::Weather && !settings.reset))
      terrainAction = TerrainAction::Save;
    if (ImGui::BeginMenu("Generate terrain")) {
      for (int widthCells : {64, 128, 256}) {
        for (int layers : {32, 64, 128}) {
          const GridSize grid{widthCells, layers};
          if (!grid.supported())
            continue;
          char label[48];
          std::snprintf(label, sizeof(label), "%d x %d x %d", widthCells, widthCells, layers);
          const bool selected = !settings.weather.loadedTerrain && settings.grid == grid;
          if (ImGui::MenuItem(label, nullptr, selected)) {
            generatedGrid = grid;
            terrainAction = TerrainAction::Generated;
          }
        }
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    ImGui::TextDisabled("Loading restarts weather and pauses.");
    ImGui::EndPopup();
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button("Camera"))
    ImGui::OpenPopup("Camera controls");
  if (ImGui::BeginPopup("Camera controls")) {
    if (ImGui::MenuItem("Free Fly", "F", camera.isFree()))
      camera.toggleFree();
    ImGui::Separator();
    ImGui::TextDisabled("Left drag to look around");
    ImGui::TextDisabled("WASD to move, Q/E down/up");
    ImGui::TextDisabled("Home to reset to orbit");
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button("View"))
    ImGui::OpenPopup("Views");
  if (ImGui::BeginPopup("Views")) {
    ImGui::Checkbox("Grid Cell Wireframe", &showGrid);
    ImGui::SeparatorText("Weather overlay");
    drawOverlayChoices(settings);
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button(paused ? "Play" : "Pause", {64, 0}))
    paused = !paused;
  ImGui::End();
  if (showSimulation_)
    simulationPanel(settings);
  if (int overlay = settings.activeOverlay())
    drawOverlayLegend(overlays[overlay]);
  if (settings.reset) {
    history_.frames.clear();
    renderSnapshot_ = {};
    steppedSinceRefresh_ = false;
    simulationSnapshot_ = {};
    hasSimulationSample_ = false;
  }
  if (showStats_) {
    ImGui::SetNextWindowPos({width - 10, 64}, ImGuiCond_Appearing, {1, 0});
    ImGui::SetNextWindowSize({340, std::min(460.f, ImGui::GetIO().DisplaySize.y - 78)},
                             ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {4, 1});
    if (ImGui::Begin("Performance", &showStats_))
      performancePanel();
    ImGui::End();
    ImGui::PopStyleVar();
  }
  ImGui::Render();
}

void Toolbar::draw(MTL::RenderCommandEncoder* encoder, MTL::Texture* target) {
  ImGui::SetCurrentContext(context_);
  auto* data = ImGui::GetDrawData();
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
