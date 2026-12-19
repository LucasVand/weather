#pragma once
#include "simulation/simulation_settings.hpp"
#include <algorithm>

struct OverlayInfo {
  const char* name;
  const char* units;
  float low, high;
  int intervals = 10;
};

inline constexpr OverlayInfo overlays[] = {
    {"Off", "", 0, 1},
    {"Temperature", "°C", -30, 25, 11},
    {"Wind speed", "m/s", 0, 20},
    {"Relative humidity", "%", 0, 100},
    {"Vertical wind", "m/s", -10, 10},
    {"Cloud water", "g/kg", 0, 1},
    {"Rain", "g/kg", 0, 0.5f},
    {"Temperature anomaly", "K", -5, 5},
    {"Projection pressure", "Pa", -100, 100},
    {"Liquid water", "mm", 0, 2},
};

inline void selectOverlay(SimulationSettings& settings, int field) {
  auto& w = settings.weather;
  w.overlay = field;
  w.minimum = overlays[field].low;
  w.maximum = overlays[field].high;
  if (field) {
    settings.selectMode(SimulationMode::Weather);
    w.view = 0;
  }
}

void drawOverlayLegend(const OverlayInfo& info);
