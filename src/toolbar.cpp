#include "toolbar.hpp"
#include "overlays.hpp"
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <cstdio>

bool Toolbar::initialize(SDL_Window* window, MTL::Device* device) {
  IMGUI_CHECKVERSION();
  context_ = ImGui::CreateContext();
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  if (!ImGui_ImplSDL3_InitForMetal(window)) return false;
  auto& style = ImGui::GetStyle();
  style.FrameRounding = 4;
  style.WindowRounding = 7;
  style.FramePadding = {10, 6};
  style.WindowPadding = {12, 10};
  style.Colors[ImGuiCol_WindowBg] = {0.05f,0.08f,0.12f,0.95f};

  // The toolbar only uses the built-in font and solid shapes.
  unsigned char* pixels;
  int width, height;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
  auto desc = MTL::TextureDescriptor::texture2DDescriptor(
      MTL::PixelFormatRGBA8Unorm, width, height, false);
  desc->setStorageMode(MTL::StorageModeShared);
  atlas_ = NS::TransferPtr(device->newTexture(desc));
  if (!atlas_) return false;
  atlas_->replaceRegion(MTL::Region(0,0,width,height), 0, pixels, width*4);
  io.Fonts->SetTexID(1);
  return true;
}

Toolbar::~Toolbar() {
  if (!context_) return;
  ImGui::SetCurrentContext(context_);
  if (ImGui::GetIO().BackendPlatformUserData) ImGui_ImplSDL3_Shutdown();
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
    case SDL_EVENT_MOUSE_BUTTON_UP: return io.WantCaptureMouse;
    case SDL_EVENT_KEY_DOWN: return io.WantCaptureKeyboard;
    default: return false;
  }
}

void Toolbar::frame(SimulationSettings& settings) {
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  float width = ImGui::GetIO().DisplaySize.x;
  ImGui::SetNextWindowPos({width-10,10}, ImGuiCond_Always, {1,0});
  ImGui::Begin("Toolbar", nullptr, ImGuiWindowFlags_NoDecoration |
               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
  if (ImGui::Button("Performance")) showStats_ = !showStats_;
  ImGui::SameLine();
  if (ImGui::Button("Settings")) settings.openSettings = true;
  ImGui::SameLine();
  if (ImGui::Button("View")) ImGui::OpenPopup("Views");
  if (ImGui::BeginPopup("Views")) {
    ImGui::Checkbox("Grid Cell Wireframe", &showGrid);
    ImGui::SeparatorText("Weather overlay");
    bool active = !settings.acoustic && !settings.dyeTest && !settings.weather.view;
    for (int i=0; i<IM_ARRAYSIZE(overlays); ++i)
      if (ImGui::Selectable(overlays[i].name, (active ? settings.weather.overlay : 0)==i))
        selectOverlay(settings,i);
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button(paused ? "Play" : "Pause", {64,0})) paused = !paused;
  ImGui::End();
  if (showStats_) {
    ImGui::SetNextWindowPos({width-10,64}, ImGuiCond_Appearing, {1,0});
    if (ImGui::Begin("Performance", &showStats_, ImGuiWindowFlags_AlwaysAutoResize)) {
      ImGui::TextUnformatted(paused ? "Paused" : "Running");
      ImGui::TextUnformatted(stats_);
    }
    ImGui::End();
  }
  ImGui::Render();
}

void Toolbar::updatePerformance(const Performance& p, double fps, double steps, double peak) {
  int n = std::snprintf(stats_, sizeof(stats_),
      "%.1f FPS   |   %.1f steps/s\n\nFrame average         %8.3f ms\nLongest frame         %8.3f ms\n",
      fps, steps, 1000/fps, peak);
  auto row = [&](const char* label, Timing t) {
    if (n < 0 || size_t(n) >= sizeof(stats_)) return;
    n += std::snprintf(stats_+n, sizeof(stats_)-n,
                       t.samples ? "%-22s%8.3f ms\n" : "%-22s       -\n", label, t.mean());
  };
  row("GPU draw and present", p.draw);
  row("GPU air/active frame", {p.solver.totalMs,p.solverFrames});
  row("GPU air/solver step", p.solver);
  row("CPU input/settings", p.events);
  row("CPU drawable wait", p.drawable);
  row("CPU encode/submit", p.encode);
}

void Toolbar::draw(MTL::RenderCommandEncoder* encoder, MTL::Texture* target) {
  ImGui::SetCurrentContext(context_);
  auto* data = ImGui::GetDrawData();
  static_assert(sizeof(ImDrawVert)==20 && sizeof(ImDrawIdx)==2);
  encoder->setVertexBytes(&data->DisplaySize, sizeof(ImVec2), 1);
  encoder->setFragmentTexture(atlas_.get(), 0);
  float sx = target->width()/data->DisplaySize.x;
  float sy = target->height()/data->DisplaySize.y;
  for (auto* list : data->CmdLists) {
    if (list->IdxBuffer.empty()) continue;
    auto upload = [&](const auto& buffer) {
      return NS::TransferPtr(target->device()->newBuffer(
          buffer.Data, buffer.size_in_bytes(), MTL::ResourceStorageModeShared));
    };
    auto vertices = upload(list->VtxBuffer);
    auto indices = upload(list->IdxBuffer);
    if (!vertices || !indices) continue;
    encoder->setVertexBuffer(vertices.get(), 0, 0);
    for (const auto& cmd : list->CmdBuffer) {
      auto r = cmd.ClipRect;
      float x = std::max(0.f,r.x*sx), y = std::max(0.f,r.y*sy);
      float right = std::min(float(target->width()),r.z*sx);
      float bottom = std::min(float(target->height()),r.w*sy);
      if (right-x < 1 || bottom-y < 1) continue;
      encoder->setScissorRect({size_t(x),size_t(y),size_t(right-x),size_t(bottom-y)});
      encoder->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, cmd.ElemCount,
                                     MTL::IndexTypeUInt16, indices.get(), cmd.IdxOffset*2);
    }
  }
}
