#include "ui/overlays.hpp"
#include "ui/overlay_palette.h"
#include <imgui.h>
#include <algorithm>
#include <cstdio>

static void selectOverlay(SimulationSettings& settings, int field) {
  auto& w = settings.weather;
  w.overlay = field;
  w.minimum = overlays[field].low;
  w.maximum = overlays[field].high;
  if (field) {
    settings.selectMode(SimulationMode::Weather);
    w.view = SliceVolume;
  }
}

void drawOverlayChoices(SimulationSettings& settings) {
  const int selected = settings.activeOverlay();
  for (int i = 0; i < IM_ARRAYSIZE(overlays); ++i)
    if (ImGui::Selectable(overlays[i].name, selected == i))
      selectOverlay(settings, i);
}

static ImU32 stopColor(int index) {
  const auto c = overlayStop(index);
  return ImGui::ColorConvertFloat4ToU32({c.r, c.g, c.b, 1});
}

void drawOverlayLegend(const OverlayInfo& info, float offset) {
  const auto display = ImGui::GetIO().DisplaySize;
  const float width = std::min(450.f, display.x - offset - 10);
  if (width < 120) return;

  ImGui::SetNextWindowPos({offset, display.y - 10}, ImGuiCond_Always, {0, 1});
  ImGui::SetNextWindowSize({width, 86});
  ImGui::Begin("Overlay legend", nullptr, ImGuiWindowFlags_NoDecoration |
      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing |
      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings);
  ImGui::Text("%s (%s)", info.name, info.units);

  auto* draw = ImGui::GetWindowDrawList();
  const auto origin = ImGui::GetWindowPos();
  const float left = origin.x + 20, right = origin.x + width - 20;
  const float mid = (left + right) * 0.5f;
  const float top = origin.y + 31, bottom = top + 16;
  const auto low = stopColor(0), neutral = stopColor(1), high = stopColor(2);
  draw->AddRectFilledMultiColor({left, top}, {mid, bottom}, low, neutral, neutral, low);
  draw->AddRectFilledMultiColor({mid, top}, {right, bottom}, neutral, high, high, neutral);

  const auto ink = ImGui::GetColorU32(ImGuiCol_Text);
  const float step = (info.high - info.low) / info.intervals;
  const int precision = step < 0.1f ? 2 : step < 1 ? 1 : 0;
  const int stride = (right - left) / info.intervals >= 34 ? 1 : width >= 260 ? 2 : 5;
  for (int i = 0; i <= info.intervals; ++i) {
    const float x = left + (right - left) * i / info.intervals;
    const bool label = i == info.intervals || (i % stride == 0 && i + stride <= info.intervals);
    draw->AddLine({x, bottom}, {x, bottom + (label ? 6 : 3)}, ink);
    if (!label) continue;
    char text[24];
    std::snprintf(text, sizeof(text), "%.*f", precision, info.low + step * i);
    draw->AddText({x - ImGui::CalcTextSize(text).x / 2, bottom + 10}, ink, text);
  }

  if (ImGui::IsWindowHovered()) {
    const auto mouse = ImGui::GetMousePos();
    if (mouse.y >= top && mouse.y <= bottom + 6) {
      const float x = std::clamp(mouse.x, left, right);
      const float value = info.low + (info.high - info.low) * (x - left) / (right - left);
      draw->AddLine({x, top - 2}, {x, bottom + 2}, IM_COL32_BLACK, 3);
      draw->AddLine({x, top - 2}, {x, bottom + 2}, ink);
      ImGui::SetTooltip("%.*f %s", precision + 1, value, info.units);
    }
  }
  ImGui::End();
}
