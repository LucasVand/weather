#import <Foundation/Foundation.h>
#include "simulation/weather_presets.hpp"
#include <stdexcept>

namespace WeatherPresets {
namespace {
// One field list keeps defaults, units and validation identical in both directions.
struct Codec {
  NSMutableDictionary* output;
  NSDictionary* input;

  template <class T> static T checked(NSString* key, NSNumber* n, double low, double high) {
    if (![n isKindOfClass:NSNumber.class] ||
        CFGetTypeID((__bridge CFTypeRef)n) == CFBooleanGetTypeID())
      throw std::runtime_error("Expected a number for " + std::string(key.UTF8String));
    double x = std::is_floating_point_v<T> ? double(n.floatValue) : n.doubleValue;
    if (!std::isfinite(x) || x < low || x > high || (std::is_integral_v<T> && std::trunc(x) != x))
      throw std::runtime_error("Out of range: " + std::string(key.UTF8String));
    return T(x);
  }

  template <class T> void number(NSString* key, T& value, double low, double high) {
    value = checked<T>(key, output ? @(value) : input[key], low, high);
    if (output)
      output[key] = @(value);
  }

  void levels(NSString* key, float (&values)[ProfileLevels], int low, int high) {
    NSArray* array = input[key];
    if (input && (![array isKindOfClass:NSArray.class] || array.count != ProfileLevels))
      throw std::runtime_error("Expected 14 levels for " + std::string(key.UTF8String));
    auto result = [NSMutableArray array];
    for (int i = 0; i < ProfileLevels; ++i) {
      values[i] = checked<float>(key, output ? @(values[i]) : array[i], low, high);
      if (output)
        [result addObject:@(values[i])];
    }
    if (output)
      output[key] = result;
  }

  void fields(Scenario& profile) {
    int version = 1;
    number(@"version", version, 1, 1);
    number(@"minimumLayers", profile.minimumLayers, 32, MaxGridHeight);
    auto& s = profile.parameters;
    auto& w = s.weather;
    levels(@"humidityPercent", w.humidity, 0, 100);
    levels(@"temperatureC", s.startingTemperature, -80, 45);
    NSArray* rows = input[@"wind"];
    if (input && (![rows isKindOfClass:NSArray.class] || rows.count != s.wind.levels.size()))
      throw std::runtime_error("Expected four wind levels.");
    auto wind = [NSMutableArray array];
    int floor = 0;
    for (size_t i = 0; i < s.wind.levels.size(); ++i) {
      if (input && ![rows[i] isKindOfClass:NSDictionary.class])
        throw std::runtime_error("Invalid wind level.");
      Codec row{output ? [NSMutableDictionary dictionary] : nil, rows[i]};
      auto& level = s.wind.levels[i];
      row.number(@"heightM", level.metres, floor, i ? MaxGridHeight * CellMetres : 0);
      row.number(@"speedMps", level.speed, 0, 35);
      row.number(@"fromDegrees", level.from, 0, 360);
      floor = level.metres + CellMetres;
      if (output)
        [wind addObject:row.output];
    }
    if (output)
      output[@"wind"] = wind;
    number(@"turbulence", w.turbulence, 0, 2);
    number(@"upperVariation", w.upperVariation, 0, 3);
    number(@"convergence", w.convergence, 0, 12);
    number(@"convergenceCenter", w.convergenceCenter, 0, 100);
    number(@"convergenceDepth", w.convergenceDepth, 300, MaxGridHeight * CellMetres);
    number(@"convergenceZ", w.convergenceZ, 0, 1);
    number(@"circulationSeconds", w.circulationSeconds, 15, 300);
    number(@"surfaceDrag", w.surfaceDrag, 0, 3);
    number(@"surfaceScale", w.surfaceScale, 0, 2);
    number(@"evaporationScale", w.evaporationScale, 0, 3);
    number(@"mixing", w.mixing, 0, 2);
    number(@"entrainment", w.entrainment, 0, 2);
    number(@"cooling", w.cooling, 0, 2);
    number(@"threshold", w.threshold, 0, 0.002f);
    number(@"conversion", w.conversion, 0, 0.1f);
    number(@"fallSpeed", w.fallSpeed, 0, 20);
    number(@"hour", w.hour, 0, 24);
    number(@"cycle", w.cycle, 0, 1);
    number(@"solarSpeed", s.solarSpeed, 1, 240);
    number(@"pressureTolerance", s.pressureTolerance, 0, 0.00005f);
    number(@"stepsPerFrame", s.stepsPerFrame, 1, 4);
    number(@"initialWater", w.initialWater, 0, 100);
    number(@"fullBasin", w.fullBasin, 0, 1);
    number(@"extinction", w.extinction, 1, 150);
  }
};
} // namespace

void Scenario::apply(SimulationSettings& settings) const {
  // Keep the current terrain, camera, overlays and diagnostics independent of weather.
  auto& w = settings.weather;
  auto previous = w;
  w = parameters.weather;
  w.loadedTerrain = previous.loadedTerrain;
  w.showClouds = previous.showClouds;
  w.overlay = previous.overlay;
  w.opacity = previous.opacity;
  w.minimum = previous.minimum;
  w.maximum = previous.maximum;
  w.time = previous.time;
  std::copy_n(parameters.startingTemperature, ProfileLevels, settings.startingTemperature);
  settings.solarSpeed = parameters.solarSpeed;
  settings.stepsPerFrame = parameters.stepsPerFrame;
  settings.pressureTolerance = parameters.pressureTolerance;
  settings.wind = parameters.wind;
  settings.wind.fit(settings.grid);
  w.convergenceDepth = std::min(w.convergenceDepth, float(settings.grid.height * CellMetres));
}

std::string load(const std::string& path, Scenario& result) {
  @autoreleasepool {
    NSString* file = [NSString stringWithUTF8String:path.c_str()];
    NSError* error = nil;
    auto attributes = [NSFileManager.defaultManager attributesOfItemAtPath:file error:&error];
    if (!attributes)
      return error.localizedDescription.UTF8String;
    if (attributes.fileSize > 1024 * 1024)
      return "Weather profiles must be smaller than 1 MiB.";
    auto data = [NSData dataWithContentsOfFile:file options:0 error:&error];
    if (!data)
      return error.localizedDescription.UTF8String;
    NSDictionary* root = [NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
    if (![root isKindOfClass:NSDictionary.class])
      return "Expected a JSON object.";
    NSString* name = root[@"name"];
    NSString* hint = root[@"description"];
    if (![name isKindOfClass:NSString.class] || !name.length ||
        ![hint isKindOfClass:NSString.class])
      return "Expected a profile name and description.";
    Scenario candidate;
    candidate.filename = file.lastPathComponent.UTF8String;
    candidate.name = name.UTF8String;
    candidate.description = hint.UTF8String;
    try {
      Codec{nil, root}.fields(candidate);
    } catch (const std::exception& e) {
      return e.what();
    }
    result = std::move(candidate);
    return {};
  }
}

std::string save(const std::string& path, const Scenario& profile) {
  @autoreleasepool {
    auto root = [NSMutableDictionary dictionary];
    root[@"name"] = [NSString stringWithUTF8String:profile.name.c_str()];
    root[@"description"] = [NSString stringWithUTF8String:profile.description.c_str()];
    if (profile.name.empty())
      return "Enter a profile name.";
    auto copy = profile;
    try {
      Codec{root, nil}.fields(copy);
    } catch (const std::exception& e) {
      return e.what();
    }
    NSError* error = nil;
    auto data =
        [NSJSONSerialization dataWithJSONObject:root
                                        options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                          error:&error];
    if (![data writeToFile:[NSString stringWithUTF8String:path.c_str()]
                   options:NSDataWritingAtomic
                     error:&error])
      return error.localizedDescription.UTF8String;
    return {};
  }
}

int indexOf(const std::string& filename) {
  for (size_t i = 0; i < scenarios.size(); ++i)
    if (scenarios[i].filename == filename)
      return int(i);
  return -1;
}

std::string reload() {
  @autoreleasepool {
    NSError* error = nil;
    auto files = [NSFileManager.defaultManager contentsOfDirectoryAtPath:@WEATHER_PROFILE_DIR
                                                                   error:&error];
    if (!files)
      return error.localizedDescription.UTF8String;
    std::vector<Scenario> catalog;
    std::string errors;
    for (NSString* file in [files sortedArrayUsingSelector:@selector(compare:)]) {
      if (![file.pathExtension.lowercaseString isEqual:@"json"] || [file hasPrefix:@"."])
        continue;
      Scenario profile;
      auto problem =
          load([@WEATHER_PROFILE_DIR stringByAppendingPathComponent:file].UTF8String, profile);
      if (problem.empty())
        catalog.push_back(std::move(profile));
      else
        errors += std::string(file.UTF8String) + ": " + problem + "\n";
    }
    scenarios = std::move(catalog);
    int first = indexOf("default.json");
    if (first > 0)
      std::rotate(scenarios.begin(), scenarios.begin() + first, scenarios.begin() + first + 1);
    return errors;
  }
}
} // namespace WeatherPresets
