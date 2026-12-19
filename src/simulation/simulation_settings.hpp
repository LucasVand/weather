#pragma once
#include "simulation/weather_parameters.h"

struct WeatherMetrics {
  double water, cloud, input, rain, drift, before, after, liquid, basinDepth;
};

enum class SimulationMode { Weather, Acoustic };

struct SimulationSettings {
  GridSize grid;
  WeatherMetrics metrics{};
  WeatherParameters weather{.humidity = {78, 78, 70, 55, 35, 30, 25, 23, 21, 20, 20, 20, 20, 20},
                            .surfaceScale = 1,
                            .evaporationScale = 1,
                            .wind = 5,
                            .windFrom = 270,
                            .threshold = 0.0006f,
                            .conversion = 0.018f,
                            .fallSpeed = 7,
                            .hour = 10,
                            .extinction = 35,
                            .slice = DefaultWidth / 2,
                            .gain = 1,
                            .time = 0,
                            .view = 0,
                            .flat = 0,
                            .cycle = 1,
                            .opacity = 0.72f,
                            .initialWater = 2.0f,
                            .waterScale = 1.0f,
                            .fullBasin = 1};
  SimulationMode mode = SimulationMode::Weather;
  char diagnostics[256] = {};
  bool multigrid = false;
  int iterations = 16;
  float solarSpeed = 1;
  int stepsPerFrame = 1;
  float pulseAmplitude = 0.10f;
  float pressureGain = 12;
  bool diagnosticsEnabled = false;
  bool reset = true;
  bool stepOnce = false;

  void selectMode(SimulationMode next) {
    if (mode != next) {
      mode = next;
      reset = true;
    }
  }
  bool isSlice() const {
    return mode == SimulationMode::Weather && weather.view != 0;
  }
  int activeOverlay() const {
    return mode == SimulationMode::Weather && !isSlice() ? weather.overlay : 0;
  }
};
