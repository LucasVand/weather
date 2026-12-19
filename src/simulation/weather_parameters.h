#pragma once

// Shared by Metal and the host. X and Z are horizontal, Y is altitude.
enum WeatherScale {
  WaterMaterial = 4,
  TerrainMaterialCount = 8,
  PressureTile = 8,
  CellMetres = 100,
  StepSeconds = 2,
  CellsAcross = WEATHER_WIDTH,
  CellsHigh = 64,
  CellsPerKm = 1000 / CellMetres
};

enum SliceField {
  SliceVolume,
  SliceVelocity,
  SlicePressure,
  SliceDivergence,
  SliceHumidity,
  SliceCloud,
  SliceTemperature,
  SliceRain,
  SliceRainfall,
  SliceComparison,
  SliceCount
};

enum BlockFlags {
  SolidBlock = 1,
  LiquidBlock = 2,
  CloudBlock = 4,
  RainBlock = 8,
  FilteredAir = 16,
  WaterMaterialBlock = 32,
  VisibleLiquidBlock = 64
};

// The geometric sum of the preceding levels, in bytes (one byte per node).
constexpr int levelOffset(int level) {
  constexpr int cells = CellsAcross * CellsHigh * CellsAcross;
  return (cells - (cells >> (3 * (level - 1)))) / 7;
}

// Compute argument slots shared by the weather encoder and Metal kernels.
enum WeatherBuffer {
  BufferInput = 0,
  BufferOutput = 1,
  BufferTerrain = 2,
  BufferParameters = 3,
  BufferPressure = 4,
  BufferNextPressure = 5,
  BufferDivergence = 6,
  BufferWaterBudget = 7,
  BufferColumnTotals = 8,
  BufferCoarseRhs = 9,
  BufferCorrection = 10,
  BufferNextCorrection = 11,
  BufferLiquid = 12,
  BufferFlux = 13,
  BufferOutflowScale = 14,
  BufferDeposits = 15,
  BufferRemainder = 16,
  BufferOccupancy = 17,
  BufferLevel = 18,
  BufferWaterScale = 19,
  BufferLakeHits = 20,
  BufferLakeQueue = 21,
};

struct WeatherParameters {
  float humidity, heat, moisture, wind;
  float threshold, conversion, fallSpeed, hour;
  float extinction, slice, gain, time;
  int view, flat, cycle;
  int overlay;
  float opacity, minimum, maximum;
  float initialWater, waterScale;
  int fullBasin, loadedTerrain;
};

// The last three words of the queue header are Metal indirect dispatch arguments.
enum LakeQueueLayout {
  LakeGroupSize = 64,
  LakeHitBytes = 20,
  LakeDispatchOffset = 4,
};
