#pragma once

// Shared by Metal and the host. X and Z are horizontal, Y is altitude.
enum WeatherScale {
  WaterMaterial = 4,
  TerrainMaterialCount = 8,
  PressureTile = 8,
  CellMetres = 100,
  StepSeconds = 2,
  DefaultWidth = 128,
  DefaultHeight = 64,
  CellsPerKm = 1000 / CellMetres
};

#ifdef __METAL_VERSION__
constant int CellsAcross [[function_constant(0)]];
constant int CellsHigh [[function_constant(1)]];
#else
// Bitmask wrapping, paired pressure tiles and the hierarchy require aligned powers of two.
struct GridSize {
  int width = DefaultWidth;
  int height = width == 256 ? 128 : DefaultHeight;
  constexpr bool operator==(const GridSize&) const = default;
  constexpr int cells() const { return width * height * width; }
  constexpr bool supported() const {
    return (width == 64 || width == 128 || width == 256) &&
           (height == 32 || height == 64 || height == 128) && height <= width;
  }
};
#endif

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
constexpr int levelOffset(int level, int width, int height) {
  const int cells = width * height * width;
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
  BufferSurfaceTemperature = 14,
  BufferDeposits = 15,
  BufferRemainder = 16,
  BufferOccupancy = 17,
  BufferLevel = 18,
  BufferWaterScale = 19,
  BufferLakeHits = 20,
  BufferLakeQueue = 21,
  BufferWalls = 22,
  BufferLayers = 23,
  BufferWet = 24,
  BufferTiles = 25,
  BufferDispatch = 26,
  BufferHeightAboveGround = 27,
  BufferCirculation = 28,
};

// One temperature and RH pair per kilometre, including a knot above the 12.8 km lid.
enum { ProfileLevels = 14 };

struct WindArrowOptions {
  int samples, layer, layers, colorAxis;
};

struct WeatherParameters {
  float humidity[ProfileLevels];
  float temperature[ProfileLevels]; // Active reference profile in Celsius.
  float turbulence, convergence, convergenceCenter, convergenceDepth;
  int convergenceZ;
  float circulationSeconds, surfaceDrag;
  float surfaceScale, evaporationScale, wind, windFrom;
  float upperWind, upperFrom, shearHeight;
  float mixing, entrainment, cooling;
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
