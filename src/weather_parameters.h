#pragma once

// Shared by Metal and the host. X and Z are horizontal, Y is altitude.
enum WeatherScale {
  VolumeBlock = 8,
  CellMetres = 100,
  StepSeconds = 2,
  CellsAcross = 128,
  CellsHigh = 64,
  CellsPerKm = 1000 / CellMetres
};

struct WeatherParameters {
  float humidity, heat, moisture, wind;
  float threshold, conversion, fallSpeed, hour;
  float extinction, slice, gain, time;
  int view, flat, cycle;
  int overlay;
  float opacity, minimum, maximum;
  float initialWater, waterScale;
  int fullBasin;
};
