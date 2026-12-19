#include "ui/settings_window.hpp"
#include "ui/overlays.hpp"
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

void SettingsWindow::show() {
  if (!window_) {
    if (!SDL_CreateWindowAndRenderer("Simulation Settings", 440, 620, SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                     &window_, &renderer_)) {
      SDL_Log("Opening settings failed: %s", SDL_GetError());
      return;
    }
    IMGUI_CHECKVERSION();
    context_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(context_);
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
  if (!window_ || SDL_GetWindowFromEvent(&event) != window_)
    return false;
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDL3_ProcessEvent(&event);
  if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
    SDL_HideWindow(window_);
    visible_ = false;
  }
  return true;
}

namespace {
constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
void drawWeatherView(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::Text("Elapsed %.0f s   |   %d m cells   |   %d s step", w.time, CellMetres, StepSeconds);
  ImGui::Text("%.1f x %.1f km, %.1f km high   |   Ticks every 1 km",
              CellsAcross * CellMetres / 1000.0, CellsAcross * CellMetres / 1000.0,
              CellsHigh * CellMetres / 1000.0);
  ImGui::TextUnformatted(settings.diagnostics);
  ImGui::SeparatorText("View");
  const char* modes[] = {
      "Cloud volume", "Velocity XYZ",      "Pressure",         "Dye",
      "Divergence",   "Relative humidity", "Cloud water",      "Temperature anomaly",
      "Rain",         "Ground rainfall",   "RH / Cloud / Temp"};
  ImGui::Combo("Field", &w.view, modes, IM_ARRAYSIZE(modes));
  if (w.view) {
    int slice = int(w.slice);
    if (ImGui::SliderInt("Z slice", &slice, 0, CellsAcross - 1, "%d", clamp))
      w.slice = slice;
    ImGui::Text("Depth %.2f km from Z origin", (w.slice + 0.5f) * float(CellMetres) / 1000.0);
    ImGui::SliderFloat("Field gain", &w.gain, 0.1f, 10, "%.1f", clamp);
    if (w.view == 10)
      ImGui::TextUnformatted("Left to right: humidity, liquid, temperature");
  } else {
    if (ImGui::BeginCombo("Overlay", overlays[w.overlay].name)) {
      for (int i = 0; i < IM_ARRAYSIZE(overlays); ++i)
        if (ImGui::Selectable(overlays[i].name, w.overlay == i))
          selectOverlay(settings, i);
      ImGui::EndCombo();
    }
    if (w.overlay) {
      ImGui::SliderFloat("Overlay opacity", &w.opacity, 0.05f, 1, "%.2f", clamp);
      const auto& info = overlays[w.overlay];
      ImGui::Text("Blue %.1f   |   White %.2f   |   Red %.1f %s", info.low,
                  (info.low + info.high) * 0.5f, info.high, info.units);
      if (w.overlay == 2)
        ImGui::TextUnformatted("Arrows sample wind direction throughout the volume.");
    }
    ImGui::SliderFloat("Water height (visual)", &w.waterScale, 1, 20000, "%.0fx",
                       clamp | ImGuiSliderFlags_Logarithmic);
    if (ImGui::Button("True scale"))
      w.waterScale = 1;
    ImGui::SameLine();
    if (ImGui::Button("Show shallow pools"))
      w.waterScale = 10000;
    ImGui::SliderFloat("Extinction (m2/kg)", &w.extinction, 1, 150, "%.1f", clamp);
  }
}

void drawInitialConditions(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Initial conditions (restart on change)");
  bool flat = w.flat;
  if (ImGui::Checkbox("2D cross-section", &flat)) {
    w.flat = flat;
    settings.reset = true;
  }
  if (ImGui::SliderFloat("Humidity fraction", &w.humidity, 0, 1, "%.2f", clamp))
    settings.reset = true;
  bool fullBasin = w.fullBasin;
  if (ImGui::Checkbox("Start with full basin", &fullBasin)) {
    w.fullBasin = fullBasin;
    w.waterScale = fullBasin ? 1.0f : 10000.0f;
    settings.reset = true;
  }
  if (!fullBasin && ImGui::SliderFloat("Slope water (mm)", &w.initialWater, 0, 20, "%.2f", clamp))
    settings.reset = true;
}

void drawForcing(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Forcing");
  ImGui::SliderFloat("Wind (m/s)", &w.wind, -18, 18, "%.1f", clamp);
  ImGui::SliderFloat("Surface heat (K/s)", &w.heat, 0, 0.12f, "%.3f", clamp);
  float moisture = w.moisture * 1e6f;
  if (ImGui::SliderFloat("Moisture (mg/kg/s)", &moisture, 0, 100, "%.1f", clamp))
    w.moisture = moisture * 1e-6f;
  ImGui::SliderFloat("Local hour", &w.hour, 0, 24, "%.2f", clamp);
  bool cycle = w.cycle;
  if (ImGui::Checkbox("Day-night cycle", &cycle))
    w.cycle = cycle;
  if (cycle)
    ImGui::SliderFloat("Solar speed", &settings.solarSpeed, 1, 240, "%.1fx",
                       clamp | ImGuiSliderFlags_Logarithmic);
}

void drawRainAndPressure(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Rain");
  float threshold = w.threshold * 1000;
  if (ImGui::SliderFloat("Threshold (g/kg)", &threshold, 0, 2, "%.2f", clamp))
    w.threshold = threshold * 0.001f;
  ImGui::SliderFloat("Conversion (/s)", &w.conversion, 0, 0.1f, "%.3f", clamp);
  ImGui::SliderFloat("Fall speed (m/s)", &w.fallSpeed, 0, 20, "%.1f", clamp);
  ImGui::Checkbox("Two-level multigrid correction", &settings.multigrid);
  ImGui::SliderInt("Pressure iterations", &settings.iterations, 4, 64, "%d", clamp);
}

} // namespace

void SettingsWindow::draw(SimulationSettings& settings) {
  if (!visible_)
    return;
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18, 14});
  ImGui::Begin("Controls", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
  auto modeButton = [&](const char* title, SimulationMode mode) {
    if (ImGui::RadioButton(title, settings.mode == mode))
      settings.selectMode(mode);
    ImGui::SameLine();
  };
  modeButton("Weather", SimulationMode::Weather);
  modeButton("Pressure pulse", SimulationMode::Acoustic);
  modeButton("Dye wrap", SimulationMode::Dye);
  if (ImGui::Button("Reset"))
    settings.reset = true;
  ImGui::PushItemWidth(192);
  ImGui::SliderInt("Steps per frame", &settings.stepsPerFrame, 1, 4, "%d", clamp);
  if (settings.mode == SimulationMode::Dye) {
    ImGui::Text("256 x 128   |   Offset %d cells", settings.dyeStep);
  } else if (settings.mode == SimulationMode::Acoustic) {
    int percent = int(settings.pulseAmplitude * 100 + 0.5f);
    if (ImGui::SliderInt("Overpressure (reset)", &percent, 5, 20, "%d%%", clamp)) {
      settings.pulseAmplitude = percent / 100.0f;
      settings.reset = true;
    }
    ImGui::SliderFloat("Pressure gain", &settings.pressureGain, 6, 24, "%.1f", clamp);
  } else {
    drawWeatherView(settings);
    drawInitialConditions(settings);
    drawForcing(settings);
    drawRainAndPressure(settings);
  }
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
  if (!window_)
    return;
  ImGui::SetCurrentContext(context_);
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  SDL_DestroyRenderer(renderer_);
  SDL_DestroyWindow(window_);
}
