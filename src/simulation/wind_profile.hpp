#pragma once
#include "simulation/weather_parameters.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

struct WindVector {
  float east, north;
};
static_assert(sizeof(WindVector) == 2 * sizeof(float));

struct WindLevel {
  int metres;
  float speed, from;
  bool operator==(const WindLevel&) const = default;

  WindVector velocity() const {
    const float angle = from * (std::numbers::pi_v<float> / 180);
    return {-speed * std::sin(angle), -speed * std::cos(angle)};
  }
};

struct WindProfile {
  std::array<WindLevel, 4> levels{{{0, 5, 270}, {1000, 5, 270}, {3000, 5, 270}, {6000, 5, 270}}};
  bool operator==(const WindProfile&) const = default;

  static WindProfile uniform(float speed, float from, GridSize grid) {
    WindProfile result;
    for (auto& level : result.levels) {
      level.metres = level.metres * grid.height / DefaultHeight;
      level.speed = speed;
      level.from = from;
    }
    return result;
  }

  void setHeight(int row, int metres, GridSize grid) {
    if (row <= 0 || row >= int(levels.size()))
      return;
    const int upper = row == int(levels.size()) - 1 ? grid.height * CellMetres
                                                    : levels[row + 1].metres - CellMetres;
    levels[row].metres = std::clamp(metres, levels[row - 1].metres + CellMetres, upper);
  }

  void fit(GridSize grid) {
    const auto original = levels;
    for (int i = int(levels.size()) - 1; i > 0; --i) {
      const int limit = i == int(levels.size()) - 1 ? grid.height * CellMetres
                                                    : levels[i + 1].metres - CellMetres;
      if (levels[i].metres <= limit)
        continue;
      // Sample the original wind at the new lid instead of squeezing high winds downward.
      int j = 1;
      while (original[j].metres < limit)
        ++j;
      const auto& a = original[j - 1];
      const auto& b = original[j];
      const float t = float(limit - a.metres) / (b.metres - a.metres);
      auto low = a.velocity(), high = b.velocity();
      float east = std::lerp(low.east, high.east, t), north = std::lerp(low.north, high.north, t);
      float from = std::atan2(-east, -north) * 180 / std::numbers::pi_v<float>;
      levels[i] = {limit, std::min(35.f, std::hypot(east, north)), from < 0 ? from + 360 : from};
    }
  }

  // Interpolate velocity components so 350° to 10° crosses north and opposing
  // winds can cancel. Only four trigonometric conversions per simulation batch.
  void sample(WindVector* output, GridSize grid) const {
    std::array<WindVector, 4> vectors;
    std::transform(levels.begin(), levels.end(), vectors.begin(),
                   [](const WindLevel& level) { return level.velocity(); });
    int upper = 1;
    for (int y = 0; y < grid.height; ++y) {
      const int height = y * CellMetres + CellMetres / 2;
      while (upper < 3 && height > levels[upper].metres)
        ++upper;
      const auto& a = levels[upper - 1];
      const float t = std::min(1.f, float(height - a.metres) / (levels[upper].metres - a.metres));
      const auto lo = vectors[upper - 1], hi = vectors[upper];
      output[y] = {std::lerp(lo.east, hi.east, t), std::lerp(lo.north, hi.north, t)};
    }
  }
};

namespace WindPresets {
struct Preset {
  const char* name;
  std::array<float, 4> speeds, bearings;
  WindProfile profile(GridSize grid) const {
    auto result = WindProfile::uniform(0, 0, grid);
    for (int i = 0; i < 4; ++i) {
      result.levels[i].speed = speeds[i];
      result.levels[i].from = bearings[i];
    }
    return result;
  }
};

inline constexpr Preset choices[] = {
    {"Calm background", {0, 0, 0, 0}, {270, 270, 270, 270}},
    {"Steady westerly", {5, 5, 5, 5}, {270, 270, 270, 270}},
    {"Light easterly breeze", {2, 3, 4, 5}, {90, 90, 90, 90}},
    {"Stronger winds aloft", {2, 6, 14, 26}, {270, 270, 270, 270}},
    {"Turning with height", {3, 6, 10, 16}, {180, 215, 255, 300}},
    {"Reversing winds", {5, 3, 7, 12}, {90, 90, 270, 270}},
};
} // namespace WindPresets
