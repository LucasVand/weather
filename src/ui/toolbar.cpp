#include "ui/controls.hpp"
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
    return io.WantCaptureKeyboard || io.NavVisible;
  default:
    return false;
  }
}

void Toolbar::frame(SimulationSettings& settings, OrbitCamera& camera) {
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  const float width = ImGui::GetIO().DisplaySize.x;
  bool compact = width < 760;
  auto openPage = [&](int page) {
    showSimulation_ = true;
    requestedPage_ = page;
  };
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{8, 10});
  if (ImGui::BeginMainMenuBar()) {
    Controls::brand(compact);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{8, 6});
    if (ImGui::BeginMenu("Simulation")) {
      if (ImGui::MenuItem("Controls", nullptr, showSimulation_))
        showSimulation_ = !showSimulation_;
      if (settings.mode == SimulationMode::Weather) {
        ImGui::Separator();
        constexpr const char* entries[] = {"Presets and wind", "Humidity and temperature",
                                            "Surface, rain and pressure", "Display settings",
                                            "Grid and diagnostics"};
        for (int i = 0; i < PageCount; ++i)
          if (ImGui::MenuItem(entries[i]))
            openPage(i);
      }
      ImGui::Separator();
      if (ImGui::BeginMenu("Mode")) {
        if (ImGui::MenuItem("Weather", nullptr, settings.mode == SimulationMode::Weather))
          settings.selectMode(SimulationMode::Weather);
        if (ImGui::MenuItem("Pressure pulse", nullptr, settings.mode == SimulationMode::Acoustic)) {
          settings.selectMode(SimulationMode::Acoustic);
          showSimulation_ = true;
        }
        ImGui::EndMenu();
      }
      if (ImGui::MenuItem(paused ? "Play" : "Pause", "Space"))
        paused = !paused;
      if (ImGui::MenuItem("Step forward", "Right", false, paused))
        settings.stepOnce = true;
      if (ImGui::MenuItem("Restart", "R"))
        settings.reset = true;
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Terrain", terrainAction == TerrainAction::None)) {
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
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
      if (ImGui::BeginMenu("Overlay")) {
        drawOverlayChoices(settings);
        ImGui::EndMenu();
      }
      if (ImGui::MenuItem("Display settings", nullptr, false, settings.mode == SimulationMode::Weather))
        openPage(Display);
      ImGui::MenuItem("Cell wireframe", nullptr, &showGrid);
      ImGui::Separator();
      if (ImGui::MenuItem("Free flight", "F", camera.isFree()))
        camera.toggleFree();
      ImGui::TextDisabled(camera.isFree() ? "WASD to move, Q/E down/up" : "Drag to orbit, scroll to zoom");
      ImGui::Separator();
      ImGui::MenuItem("Performance", nullptr, &showStats_);
      ImGui::EndMenu();
    }
    if (!compact)
      ImGui::MenuItem("Performance", nullptr, &showStats_);
    const bool clock = width >= 660 && settings.mode == SimulationMode::Weather;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), width - (clock ? 280.f : 216.f)));
    if (clock) {
      int seconds = int(settings.weather.time);
      ImGui::TextDisabled("%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
      Controls::hint("Elapsed simulation time");
    }
    ImGui::SetCursorPosY(4);
    if (width >= 510 && ImGui::Button("Controls"))
      showSimulation_ = !showSimulation_;
    if (width >= 420) {
      ImGui::SetCursorPosY(4);
      ImGui::BeginDisabled(!paused);
      if (ImGui::Button("Step"))
        settings.stepOnce = true;
      ImGui::EndDisabled();
      Controls::hint("Advance one step while paused (Right arrow)");
      ImGui::SetCursorPosY(4);
      if (Controls::primary(paused ? "Play" : "Pause", 68))
        paused = !paused;
      Controls::hint("Space");
    }
    ImGui::PopStyleVar();
    ImGui::EndMainMenuBar();
  }
  ImGui::PopStyleVar();
  float legendLeft = 10;
  if (showSimulation_) {
    simulationPanel(settings);
    legendLeft = legendStart_;
  }
  if (int overlay = settings.activeOverlay())
    drawOverlayLegend(overlays[overlay], legendLeft);
  if (settings.reset) {
    history_.frames.clear();
    renderSnapshot_ = {};
    steppedSinceRefresh_ = false;
    simulationSnapshot_ = {};
    hasSimulationSample_ = false;
  }
  if (showStats_) {
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {4, 1});
    if (Controls::inspector("Performance", showStats_, true))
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
