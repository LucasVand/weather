#pragma once
#include "simulation/weather_parameters.h"

struct WeatherMetrics {
  double water, cloud, input, rain, drift, before, after, liquid, basinDepth;
};

enum class SimulationMode { Weather, Acoustic, Dye };

struct SimulationSettings {
  WeatherMetrics metrics{};
  WeatherParameters weather{.humidity = 0.82f,
                            .heat = 0.035f,
                            .moisture = 0.00003f,
                            .wind = 5,
                            .threshold = 0.0006f,
                            .conversion = 0.018f,
                            .fallSpeed = 7,
                            .hour = 10,
                            .extinction = 35,
                            .slice = 64,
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
  int dyeStep = 0;
  char diagnostics[256] = {};
  bool multigrid = false;
  int iterations = 16;
  float solarSpeed = 1;
  int stepsPerFrame = 1;
  float pulseAmplitude = 0.10f;
  float pressureGain = 12;
  bool openSettings = false;
  bool reset = true;
  bool stepOnce = false;

  void selectMode(SimulationMode next) {
    if (mode != next) {
      mode = next;
      reset = true;
    }
  }
  bool isSlice() const {
    return mode == SimulationMode::Dye || (mode == SimulationMode::Weather && weather.view != 0);
  }
  int activeOverlay() const {
    return mode == SimulationMode::Weather && !isSlice() ? weather.overlay : 0;
  }
};
