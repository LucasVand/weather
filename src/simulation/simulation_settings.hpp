#pragma once
#include "simulation/weather_parameters.h"

struct WeatherMetrics {
  double water, cloud, input, rain, drift, before, after, liquid, basinDepth;
};

enum class SimulationMode { Weather, Acoustic };

struct SimulationSettings {
  GridSize grid;
  WeatherMetrics metrics{};
  // Keep edits separate until reset so live temperature anomalies retain their reference.
  float startingTemperature[ProfileLevels] = {15, 8.5, 2, -4.5, -11, -17.5, -24,
                                             -30.5, -37, -43.5, -50, -56.5, -63, -69.5};
  WeatherParameters weather{.humidity = {68, 70, 70, 55, 35, 30, 25, 23, 21, 20, 20, 20, 20, 20},
                            .temperature = {},
                            .turbulence = 0,
                            .convergence = 0,
                            .convergenceCenter = 50,
                            .convergenceDepth = 1500,
                            .convergenceZ = 0,
                            .circulationSeconds = 60,
                            .surfaceDrag = 1,
                            .surfaceScale = 1,
                            .evaporationScale = 1,
                            .wind = 5,
                            .windFrom = 270,
                            .upperWind = 5,
                            .upperFrom = 270,
                            .shearHeight = 0,
                            .mixing = 1,
                            .entrainment = 1,
                            .cooling = 1,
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
  int windSamples = 8;
  int windLayer = 16;
  bool singleWindLayer = false;
  bool windColors = true;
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
