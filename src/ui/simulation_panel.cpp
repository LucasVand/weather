#include "ui/controls.hpp"
#include "simulation/weather_presets.hpp"
#include "ui/toolbar.hpp"
#include "ui/overlays.hpp"
#include <imgui.h>
#include <algorithm>

namespace {
constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
void drawWeatherView(SimulationSettings& settings) {
  auto& w = settings.weather;
  static constexpr const char* modes[] = {
      "Cloud volume", "Velocity XYZ",      "Pressure",
      "Divergence",   "Relative humidity", "Cloud water",      "Temperature anomaly",
      "Rain",         "Ground rainfall",   "RH / Cloud / Temp"};
  static_assert(IM_ARRAYSIZE(modes) == SliceCount);
  ImGui::SeparatorText("Field");
  ImGui::SetNextItemWidth(-1);
  ImGui::Combo("##Field", &w.view, modes, IM_ARRAYSIZE(modes));
  if (w.view) {
    int slice = int(w.slice);
    if (Controls::slider("Z slice", &slice, 0, settings.grid.width - 1, "%d", clamp))
      w.slice = slice;
    ImGui::Text("Depth %.2f km from Z origin", (w.slice + 0.5f) * float(CellMetres) / 1000.0);
    Controls::slider("Field gain", &w.gain, 0.1f, 10, "%.1f", clamp);
    if (w.view == SliceComparison)
      ImGui::TextUnformatted("Left to right: humidity, liquid, temperature");
  } else {
    ImGui::SeparatorText("Overlay");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##Overlay", overlays[w.overlay].name)) {
      drawOverlayChoices(settings);
      ImGui::EndCombo();
    }
    if (w.overlay) {
      Controls::slider("Overlay opacity", &w.opacity, 0.05f, 1, "%.2f", clamp);
      if (w.overlay == 2) {
        Controls::slider("Arrows per side", &settings.windSamples, 4, 24, "%d", clamp);
        ImGui::Checkbox("Single arrow layer", &settings.singleWindLayer);
        if (settings.singleWindLayer) {
          Controls::slider("Arrow layer", &settings.windLayer, 0, settings.grid.height - 1, "%d", clamp);
          ImGui::Text("Altitude %.2f km above floor", (settings.windLayer + 0.5) / double(CellsPerKm));
        }
        ImGui::Checkbox("Color arrows by direction", &settings.windColors);
        if (settings.windColors) {
          const bool ns = w.convergenceZ && !w.flat;
          ImGui::TextColored({0.2f, 0.9f, 1, 1}, ns ? "Northward" : "Eastward");
          ImGui::SameLine();
          ImGui::TextColored({1, 0.55f, 0.15f, 1}, ns ? "Southward" : "Westward");
          ImGui::SameLine();
          ImGui::TextUnformatted("White near zero");
        }
      }
    }
    ImGui::SeparatorText("Rendering");
    Controls::slider("Water height", &w.waterScale, 1, 20000, "%.0fx",
                       clamp | ImGuiSliderFlags_Logarithmic);
    if (ImGui::Button("True scale"))
      w.waterScale = 1;
    ImGui::SameLine();
    if (ImGui::Button("Show shallow pools"))
      w.waterScale = 10000;
    Controls::slider("Extinction (m2/kg)", &w.extinction, 1, 150, "%.1f", clamp);
  }
}

void drawInitialConditions(SimulationSettings& settings) {
  auto& w = settings.weather;
  if (w.loadedTerrain) return;
  ImGui::SeparatorText("Terrain (restarts immediately)");
  bool flat = w.flat;
  if (ImGui::Checkbox("2D cross-section", &flat)) {
    w.flat = flat;
    settings.reset = true;
  }

  bool fullBasin = w.fullBasin;
  if (ImGui::Checkbox("Start with full basin", &fullBasin)) {
    w.fullBasin = fullBasin;
    w.waterScale = fullBasin ? 1.0f : 10000.0f;
    settings.reset = true;
  }
  if (!fullBasin && Controls::slider("Slope water (mm)", &w.initialWater, 0, 20, "%.2f", clamp))
    settings.reset = true;
}

void drawWind(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Background wind");
  Controls::slider("Speed", &w.wind, 0, 18, "%.1f m/s", clamp);
  Controls::slider("Wind from", &w.windFrom, 0, 360, "%.0f°", clamp);
  constexpr const char* directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  int from = int(w.windFrom / 45 + 0.5f) % 8;
  ImGui::TextDisabled("%s to %s   |   North +Z, east +X", directions[from],
                      directions[(from + 4) % 8]);
  if (w.flat) ImGui::TextDisabled("2D uses only east-west wind.");

  bool shear = w.shearHeight > 0;
  if (ImGui::Checkbox("Wind shear", &shear))
    w.shearHeight = shear ? 5000 : 0;
  if (shear) {
    Controls::slider("Upper speed", &w.upperWind, 0, 35, "%.1f m/s", clamp);
    Controls::slider("Upper wind from", &w.upperFrom, 0, 360, "%.0f°", clamp);
    Controls::slider("Upper altitude", &w.shearHeight, 300, 12800, "%.0f m", clamp);
    Controls::hint("Wind blends from the surface vector to the upper vector, "
                       "then stays constant above that altitude.");
  }

  ImGui::SeparatorText("Wind convergence");
  Controls::slider("Inflow", &w.convergence, 0, 12, "%.1f m/s", clamp);
  ImGui::BeginDisabled(w.convergence == 0);
  if (!w.flat) {
    ImGui::RadioButton("East-west", &w.convergenceZ, 0);
    ImGui::SameLine();
    ImGui::RadioButton("North-south", &w.convergenceZ, 1);
  }
  Controls::slider(w.convergenceZ && !w.flat ? "From south" : "From west",
                     &w.convergenceCenter, 0, 100, "%.0f%%", clamp);
  Controls::slider("Depth", &w.convergenceDepth, 300, settings.grid.height * CellMetres,
                     "%.0f m", clamp);
  Controls::slider("Response time", &w.circulationSeconds, 15, 300, "%.0f s", clamp);
  Controls::hint("Air flows inward below half depth and outward above it. Shorter "
                     "response times drive the circulation more strongly.");
  ImGui::EndDisabled();

  ImGui::SeparatorText("Thermal turbulence");
  Controls::slider("Amplitude", &w.turbulence, 0, 2, "%.2f °C", clamp);
  Controls::hint("Varies surface exchange live and adds small temperature differences "
                     "in the lowest 1.5 km on reset.");
}

void drawProfiles(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::TextDisabled("Starting values by height above the grid floor");
  ImGui::TextUnformatted("Humidity");
  ImGui::SameLine();
  if (ImGui::Button("Dry")) {
    constexpr float dry[ProfileLevels] = {70, 65, 55, 45, 35, 30, 25, 23, 21, 20, 20, 20, 20, 20};
    std::copy_n(dry, ProfileLevels, w.humidity);
  }
  ImGui::SameLine();
  if (ImGui::Button("Moist")) {
    constexpr float moist[ProfileLevels] = {88, 88, 82, 72, 60, 52, 45, 40, 35, 30, 28, 25, 23, 20};
    std::copy_n(moist, ProfileLevels, w.humidity);
  }
  ImGui::SameLine();
  if (ImGui::Button("Default")) {
    const SimulationSettings defaults;
    std::copy_n(defaults.weather.humidity, ProfileLevels, w.humidity);
  }

  ImGui::TextUnformatted("Temperature");
  ImGui::SameLine();
  if (ImGui::Button("Standard")) {
    const SimulationSettings defaults;
    std::copy_n(defaults.startingTemperature, ProfileLevels, settings.startingTemperature);
  }
  ImGui::SameLine();
  if (ImGui::Button("Convective"))
    std::copy_n(WeatherPresets::convective.data(), ProfileLevels, settings.startingTemperature);
  const int top = (settings.grid.height + CellsPerKm - 1) / CellsPerKm;
  ImGui::TextDisabled("Grid top %.1f km", double(settings.grid.height) / double(CellsPerKm));
  if (ImGui::BeginTable("Profiles", 3)) {
    ImGui::TableSetupColumn("Height", ImGuiTableColumnFlags_WidthFixed, 53);
    ImGui::TableSetupColumn("Humidity");
    ImGui::TableSetupColumn("Temp (°C)");
    ImGui::TableHeadersRow();
    for (int level = top; level >= 0; --level) {
      ImGui::PushID(level);
      ImGui::TableNextColumn();
      ImGui::Text("%2d km", level);
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-1);
      ImGui::SliderFloat("##rh", &w.humidity[level], 0, 100, "%.0f%%", clamp);
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-1);
      ImGui::SliderFloat("##temp", &settings.startingTemperature[level], -80, 45, "%.1f", clamp);
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
}

void drawConditions(SimulationSettings& settings) {
  const WeatherPresets::Scenario* current = nullptr;
  for (const auto& preset : WeatherPresets::scenarios)
    if (preset.matches(settings))
      current = &preset;

  ImGui::SeparatorText("Weather preset");
  ImGui::SetNextItemWidth(-1);
  if (ImGui::BeginCombo("##scenario", current ? current->name : "Custom")) {
    for (const auto& preset : WeatherPresets::scenarios) {
      const bool available = settings.grid.height >= preset.minimumLayers;
      ImGui::BeginDisabled(!available);
      if (ImGui::Selectable(preset.name, current == &preset)) {
        preset.apply(settings);
        current = &preset;
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", available ? preset.description : "Requires at least 64 layers.");
    }
    ImGui::EndCombo();
  }
  if (current)
    ImGui::TextWrapped("%s", current->description);
  ImGui::TextDisabled("Wind updates live. Restart to apply profiles.");
  drawWind(settings);
}

void drawForcing(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Surface and atmosphere");
  Controls::slider("Surface drag", &w.surfaceDrag, 0, 3, "%.2fx", clamp);
  Controls::slider("Surface energy", &w.surfaceScale, 0, 2, "%.2fx", clamp);
  Controls::slider("Evaporation", &w.evaporationScale, 0, 3, "%.2fx", clamp);
  Controls::slider("Boundary mixing", &w.mixing, 0, 2, "%.2fx", clamp);
  Controls::slider("Cloud entrainment", &w.entrainment, 0, 2, "%.2fx", clamp);
  Controls::slider("Air cooling", &w.cooling, 0, 2, "%.2fx", clamp);
  Controls::slider("Local hour", &w.hour, 0, 24, "%.2f", clamp);
  bool cycle = w.cycle;
  if (ImGui::Checkbox("Day-night cycle", &cycle))
    w.cycle = cycle;
  if (cycle)
    Controls::slider("Solar speed", &settings.solarSpeed, 1, 240, "%.1fx",
                       clamp | ImGuiSliderFlags_Logarithmic);
}

void drawRainAndPressure(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Rain");
  float threshold = w.threshold * 1000;
  if (Controls::slider("Threshold (g/kg)", &threshold, 0, 2, "%.2f", clamp))
    w.threshold = threshold * 0.001f;
  Controls::slider("Conversion (/s)", &w.conversion, 0, 0.1f, "%.3f", clamp);
  Controls::slider("Fall speed (m/s)", &w.fallSpeed, 0, 20, "%.1f", clamp);
  ImGui::SeparatorText("Pressure solver");
  ImGui::Checkbox("Two-level multigrid correction", &settings.multigrid);
  Controls::slider("Pressure iterations", &settings.iterations, 4, 64, "%d", clamp);
}

} // namespace

void Toolbar::simulationPanel(SimulationSettings& settings) {
  if (requestedPage_ >= 0)
    ImGui::SetNextWindowFocus();
  if (!Controls::inspector("Simulation controls", showSimulation_)) {
    ImGui::End();
    return;
  }

  auto pos = ImGui::GetWindowPos();
  auto size = ImGui::GetWindowSize();
  auto screen = ImGui::GetIO().DisplaySize;
  legendStart_ = pos.x < 460 && pos.y + size.y > screen.y - 96 && pos.x + size.x < screen.x - 180
                     ? pos.x + size.x + 10 : 10;

  int active = Wind;
  const bool weather = settings.mode == SimulationMode::Weather;
  if (weather && ImGui::BeginTabBar("Controls")) {
    for (int page = 0; page < PageCount; ++page) {
      auto flags = requestedPage_ == page ? ImGuiTabItemFlags_SetSelected : 0;
      if (ImGui::BeginTabItem(pages[page], nullptr, flags)) {
        active = page;
        ImGui::EndTabItem();
      }
    }
    ImGui::EndTabBar();
    requestedPage_ = -1;
  }

  // Keep playback and restart reachable even on tall grids.
  float footer = 2 * ImGui::GetFrameHeightWithSpacing();
  if (ImGui::BeginChild(weather ? pages[active] : "Pulse", {0, -footer})) {
    if (!weather) {
      ImGui::SeparatorText("Pressure pulse");
      int percent = int(settings.pulseAmplitude * 100 + 0.5f);
      if (Controls::slider("Overpressure", &percent, 5, 20, "%d%%")) {
        settings.pulseAmplitude = percent / 100.0f;
        settings.reset = true;
      }
      Controls::slider("Pressure gain", &settings.pressureGain, 6, 24, "%.1f");
    } else {
      switch (active) {
      case Wind:
        drawConditions(settings);
        break;
      case Profiles:
        drawProfiles(settings);
        drawInitialConditions(settings);
        break;
      case Physics:
        drawForcing(settings);
        drawRainAndPressure(settings);
        break;
      case Display:
        drawWeatherView(settings);
        break;
      case Data: {
        auto grid = settings.grid;
        ImGui::SeparatorText("Grid");
        ImGui::Text("%d × %d × %d cells   ·   %d m per cell", grid.width, grid.width,
                    grid.height, CellMetres);
        ImGui::Text("%.1f km wide   ·   %.1f km high   ·   %d s per step",
                    grid.width / double(CellsPerKm), grid.height / double(CellsPerKm), StepSeconds);
        ImGui::SeparatorText("Diagnostics");
        ImGui::Checkbox("Run diagnostics", &settings.diagnosticsEnabled);
        if (settings.diagnosticsEnabled) {
          ImGui::TextWrapped("%s", settings.diagnostics[0] ? settings.diagnostics : "Sampling...");
          ImGui::TextDisabled("Drift since first sample or restart");
        }
        break;
      }
      }
    }
  }
  ImGui::EndChild();
  Controls::slider("Steps per frame", &settings.stepsPerFrame, 1, 4, "%d");
  if (Controls::primary(weather && (active == Wind || active == Profiles)
                            ? "Apply and restart" : "Restart simulation", -1))
    settings.reset = true;
  ImGui::End();
}
