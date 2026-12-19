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
  ImGui::Combo("Field", &w.view, modes, IM_ARRAYSIZE(modes));
  if (w.view) {
    int slice = int(w.slice);
    if (ImGui::SliderInt("Z slice", &slice, 0, settings.grid.width - 1, "%d", clamp))
      w.slice = slice;
    ImGui::Text("Depth %.2f km from Z origin", (w.slice + 0.5f) * float(CellMetres) / 1000.0);
    ImGui::SliderFloat("Field gain", &w.gain, 0.1f, 10, "%.1f", clamp);
    if (w.view == SliceComparison)
      ImGui::TextUnformatted("Left to right: humidity, liquid, temperature");
  } else {
    if (ImGui::BeginCombo("Overlay", overlays[w.overlay].name)) {
      drawOverlayChoices(settings);
      ImGui::EndCombo();
    }
    if (w.overlay) {
      ImGui::SliderFloat("Overlay opacity", &w.opacity, 0.05f, 1, "%.2f", clamp);
      if (w.overlay == 2) {
        ImGui::SliderInt("Arrows per side", &settings.windSamples, 4, 24, "%d", clamp);
        ImGui::Checkbox("Single arrow layer", &settings.singleWindLayer);
        if (settings.singleWindLayer) {
          ImGui::SliderInt("Arrow layer", &settings.windLayer, 0, settings.grid.height - 1, "%d", clamp);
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
  if (w.loadedTerrain)
    ImGui::TextDisabled("Terrain and full water cells come from the file.");
  ImGui::BeginDisabled(w.loadedTerrain);
  bool flat = w.flat;
  if (ImGui::Checkbox("2D cross-section", &flat)) {
    w.flat = flat;
    settings.reset = true;
  }
  ImGui::EndDisabled();
  if (w.loadedTerrain)
    return;
  bool fullBasin = w.fullBasin;
  if (ImGui::Checkbox("Start with full basin", &fullBasin)) {
    w.fullBasin = fullBasin;
    w.waterScale = fullBasin ? 1.0f : 10000.0f;
    settings.reset = true;
  }
  if (!fullBasin && ImGui::SliderFloat("Slope water (mm)", &w.initialWater, 0, 20, "%.2f", clamp))
    settings.reset = true;
}

void drawWind(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Background wind");
  ImGui::SliderFloat("Speed", &w.wind, 0, 18, "%.1f m/s", clamp);
  ImGui::SliderFloat("Wind from", &w.windFrom, 0, 360, "%.0f deg", clamp);
  constexpr const char* directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  int from = int(w.windFrom / 45 + 0.5f) % 8;
  ImGui::TextDisabled("%s to %s   |   North +Z, east +X", directions[from],
                      directions[(from + 4) % 8]);
  ImGui::TextWrapped(w.flat ? "2D mode uses only the east-west component."
                            : "Wind adjusts gradually from calm and responds to live changes.");

  bool shear = w.shearHeight > 0;
  if (ImGui::Checkbox("Wind shear", &shear))
    w.shearHeight = shear ? 5000 : 0;
  if (shear) {
    ImGui::SliderFloat("Upper speed", &w.upperWind, 0, 35, "%.1f m/s", clamp);
    ImGui::SliderFloat("Upper wind from", &w.upperFrom, 0, 360, "%.0f deg", clamp);
    ImGui::SliderFloat("Upper altitude", &w.shearHeight, 300, 12800, "%.0f m", clamp);
    ImGui::TextWrapped("Wind blends from the surface vector to the upper vector, "
                       "then stays constant above that altitude.");
  }

  ImGui::SeparatorText("Wind convergence");
  ImGui::SliderFloat("Inflow", &w.convergence, 0, 12, "%.1f m/s", clamp);
  ImGui::BeginDisabled(w.convergence == 0);
  if (!w.flat) {
    ImGui::RadioButton("East-west", &w.convergenceZ, 0);
    ImGui::SameLine();
    ImGui::RadioButton("North-south", &w.convergenceZ, 1);
  }
  ImGui::SliderFloat(w.convergenceZ && !w.flat ? "From south" : "From west",
                     &w.convergenceCenter, 0, 100, "%.0f%%", clamp);
  ImGui::SliderFloat("Depth", &w.convergenceDepth, 300, settings.grid.height * CellMetres,
                     "%.0f m", clamp);
  ImGui::SliderFloat("Response time", &w.circulationSeconds, 15, 300, "%.0f s", clamp);
  ImGui::TextWrapped("Air flows inward below half depth and outward above it. Shorter "
                     "response times drive the circulation more strongly.");
  ImGui::EndDisabled();

  ImGui::SeparatorText("Thermal turbulence");
  ImGui::SliderFloat("Amplitude", &w.turbulence, 0, 2, "%.2f C", clamp);
  ImGui::TextWrapped("Varies surface exchange live and adds small temperature differences "
                     "in the lowest 1.5 km on reset.");
}

void drawProfiles(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Starting profiles");
  ImGui::TextWrapped("Heights are measured from the world floor. The profile is interpolated "
                     "between sliders and takes effect on reset.");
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
    ImGui::TableSetupColumn("Temp (C)");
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
  ImGui::SetNextItemWidth(205);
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
  ImGui::SameLine();
  if (ImGui::Button("Apply and reset"))
    settings.reset = true;
  if (current)
    ImGui::TextWrapped("%s", current->description);
  ImGui::TextWrapped("Wind changes live. Reset to start with both profiles.");
  drawWind(settings);
  drawProfiles(settings);
  drawInitialConditions(settings);
}

void drawForcing(SimulationSettings& settings) {
  auto& w = settings.weather;
  ImGui::SeparatorText("Forcing");
  ImGui::SliderFloat("Surface drag", &w.surfaceDrag, 0, 3, "%.2fx", clamp);
  ImGui::SliderFloat("Surface energy", &w.surfaceScale, 0, 2, "%.2fx", clamp);
  ImGui::SliderFloat("Evaporation", &w.evaporationScale, 0, 3, "%.2fx", clamp);
  ImGui::SliderFloat("Boundary mixing", &w.mixing, 0, 2, "%.2fx", clamp);
  ImGui::SliderFloat("Cloud entrainment", &w.entrainment, 0, 2, "%.2fx", clamp);
  ImGui::SliderFloat("Air cooling", &w.cooling, 0, 2, "%.2fx", clamp);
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

void Toolbar::simulationPanel(SimulationSettings& settings) {
  auto display = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos({10, 64}, ImGuiCond_Appearing);
  ImGui::SetNextWindowSize({std::min(450.f, display.x - 20), std::min(620.f, display.y - 74)},
                           ImGuiCond_Appearing);
  if (!ImGui::Begin("Simulation", &showSimulation_)) {
    ImGui::End();
    return;
  }
  const auto grid = settings.grid;
  ImGui::Text("%s   |   %d x %d x %d   |   %d cells", paused ? "Paused" : "Running",
              grid.width, grid.width, grid.height, grid.cells());
  const double km = double(CellMetres) / 1000.0;
  ImGui::Text("%.1f x %.1f x %.1f km   |   %d m cells", grid.width * km, grid.width * km,
              grid.height * km, CellMetres);
  auto modeButton = [&](const char* title, SimulationMode mode) {
    if (ImGui::RadioButton(title, settings.mode == mode))
      settings.selectMode(mode);
    ImGui::SameLine();
  };
  modeButton("Weather", SimulationMode::Weather);
  modeButton("Pressure pulse", SimulationMode::Acoustic);
  if (ImGui::Button("Reset"))
    settings.reset = true;
  ImGui::PushItemWidth(192);
  ImGui::SliderInt("Steps per frame", &settings.stepsPerFrame, 1, 4, "%d", clamp);
  if (settings.mode == SimulationMode::Acoustic) {
    int percent = int(settings.pulseAmplitude * 100 + 0.5f);
    if (ImGui::SliderInt("Overpressure (reset)", &percent, 5, 20, "%d%%", clamp)) {
      settings.pulseAmplitude = percent / 100.0f;
      settings.reset = true;
    }
    ImGui::SliderFloat("Pressure gain", &settings.pressureGain, 6, 24, "%.1f", clamp);
  } else if (ImGui::BeginTabBar("Simulation tabs")) {
    if (ImGui::BeginTabItem("Overview")) {
      ImGui::Text("Elapsed %.0f s   |   %d s per step", settings.weather.time, StepSeconds);
      ImGui::Text("%s   |   %d pressure iterations",
                  settings.multigrid ? "Two-level" : "Jacobi", settings.iterations);
      ImGui::SeparatorText("Diagnostics");
      ImGui::Checkbox("Run diagnostics", &settings.diagnosticsEnabled);
      if (settings.diagnosticsEnabled) {
        ImGui::SameLine();
        ImGui::TextDisabled("Up to 2 samples/s");
        ImGui::TextUnformatted(settings.diagnostics[0] ? settings.diagnostics : "Sampling...");
        ImGui::TextDisabled("Drift since first sample or reset");
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Conditions")) {
      drawConditions(settings);
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Parameters")) {
      drawForcing(settings);
      drawRainAndPressure(settings);
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("View")) {
      drawWeatherView(settings);
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  ImGui::PopItemWidth();
  ImGui::End();
}
