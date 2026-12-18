#include "settings_window.hpp"
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

void SettingsWindow::show() {
  if (!window_) {
    if (!SDL_CreateWindowAndRenderer("Simulation Settings", 420, 196,
          SDL_WINDOW_HIGH_PIXEL_DENSITY, &window_, &renderer_)) {
      SDL_Log("Opening settings failed: %s", SDL_GetError());
      return;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_);
    ImGui_ImplSDLRenderer3_Init(renderer_);
  }
  SDL_ShowWindow(window_);
  SDL_RaiseWindow(window_);
  visible_ = true;
}

bool SettingsWindow::handle(const SDL_Event& event) {
  if (!window_ || SDL_GetWindowFromEvent(&event) != window_) return false;
  ImGui_ImplSDL3_ProcessEvent(&event);
  if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
    SDL_HideWindow(window_);
    visible_ = false;
  }
  return true;
}

void SettingsWindow::draw(SimulationSettings& settings) {
  if (!visible_) return;
  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18, 14});
  ImGui::Begin("Controls", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
  ImGui::PushItemWidth(-1);
  ImGui::TextUnformatted("Initial overpressure (restarts pulse)");
  int percent = static_cast<int>(settings.pulseAmplitude * 100 + 0.5f);
  if (ImGui::SliderInt("##pulse", &percent, 5, 20, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
    settings.pulseAmplitude = percent / 100.0f;
    settings.reset = true;
  }
  ImGui::Spacing();
  ImGui::TextUnformatted("Steps per frame");
  ImGui::SliderInt("##steps", &settings.stepsPerFrame, 1, 4, "%d", ImGuiSliderFlags_AlwaysClamp);
  ImGui::Spacing();
  ImGui::TextUnformatted("Pressure display gain");
  ImGui::SliderFloat("##gain", &settings.pressureGain, 6, 24, "%.1f", ImGuiSliderFlags_AlwaysClamp);
  ImGui::PopItemWidth();
  ImGui::End();
  ImGui::PopStyleVar();
  ImGui::Render();
  auto scale = ImGui::GetIO().DisplayFramebufferScale;
  SDL_SetRenderScale(renderer_, scale.x, scale.y);
  SDL_RenderClear(renderer_);
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
  SDL_RenderPresent(renderer_);
}

SettingsWindow::~SettingsWindow() {
  if (!window_) return;
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  SDL_DestroyRenderer(renderer_);
  SDL_DestroyWindow(window_);
}
