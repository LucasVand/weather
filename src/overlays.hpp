#pragma once
#include "simulation_settings.hpp"
#include <algorithm>

struct OverlayInfo {
  const char *name;
  const char *units;
  float low, high;
};

inline constexpr OverlayInfo overlays[] = {
    {"Off", "", 0, 1},
    {"Temperature", "°C", -30, 25},
    {"Wind speed", "m/s", 0, 20},
    {"Relative humidity", "%", 0, 100},
    {"Vertical wind", "m/s", -10, 10},
    {"Cloud water", "g/kg", 0, 1},
    {"Rain", "g/kg", 0, 0.5f},
    {"Temperature anomaly", "K", -5, 5},
    {"Projection pressure", "Pa", -100, 100},
    {"Liquid water", "mm", 0, 2},
};

inline void selectOverlay(SimulationSettings &settings, int field) {
  auto &w = settings.weather;
  w.overlay = field;
  w.minimum = overlays[field].low;
  w.maximum = overlays[field].high;
  if (field) {
    if (settings.acoustic || settings.dyeTest) settings.reset = true;
    settings.acoustic = settings.dyeTest = false;
    w.view = 0;
  }
}
