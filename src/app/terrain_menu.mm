#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "app/application.hpp"
#include "simulation/terrain_file.hpp"
#include "simulation/weather_presets.hpp"
#include <utility>

static void showError(NSString* title, const char* text) {
  auto alert = [NSAlert new];
  alert.messageText = title;
  alert.informativeText = [NSString stringWithUTF8String:text];
  [alert runModal];
}

static NSString* terrainTitle(const std::string& path, GridSize grid) {
  for (const auto& environment : TerrainFile::environments)
    if (environment.path(grid) == path)
      return [NSString stringWithUTF8String:environment.label];
  auto filename = [NSString stringWithUTF8String:path.c_str()].lastPathComponent;
  return filename.stringByDeletingPathExtension;
}

void Application::fileActions() {
  if (std::exchange(toolbar_.exportScreenshot, false)) {
    auto panel = [NSSavePanel savePanel];
    panel.title = @"Export Screenshot";
    panel.allowedContentTypes = @[ UTTypePNG ];
    panel.nameFieldStringValue = @"Weather.png";
    if ([panel runModal] == NSModalResponseOK && panel.URL.fileSystemRepresentation)
      screenshotPath_ = panel.URL.fileSystemRepresentation;
  }
  using Action = Toolbar::TerrainAction;
  auto& action = toolbar_.terrainAction;
  if (action == Action::None)
    return;

  // Commit the weather half of a scene only after its terrain loads successfully.
  const int preset = std::exchange(toolbar_.scenePreset, -1);
  auto hour = std::exchange(toolbar_.sceneHour, std::nullopt);
  auto window = (__bridge NSWindow*)window_;
  auto& weather = settings_.weather;
  if (action == Action::Generated) {
    action = Action::None;
    if (!configureGrid(toolbar_.generatedGrid)) {
      showError(@"Could not create grid", error_.c_str());
      return;
    }
    weather.loadedTerrain = false;
    window.title = @"Default terrain";
  } else {
    const bool save = action == Action::Save;
    action = Action::None;
    auto path = std::exchange(toolbar_.environmentPath, {});
    if (path.empty()) {
      NSSavePanel* panel = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
      panel.title = save ? @"Save Terrain" : @"Open Terrain";
      if (save)
        panel.nameFieldStringValue = @"terrain.gz";
      if ([panel runModal] != NSModalResponseOK || !panel.URL.fileSystemRepresentation)
        return;
      path = panel.URL.fileSystemRepresentation;
    }
    std::string error;
    try {
      auto grid = atmosphere_.terrain();
      if (save) {
        // Resets wait for terrain generation. Physics only reads these material IDs.
        error = TerrainFile::save(path, settings_.grid,
                                  {static_cast<const uint8_t*>(grid->contents()), grid->length()});
      } else {
        TerrainFile::Map map;
        error = TerrainFile::load(path, map);
        if (error.empty() && !configureGrid(map.grid, map.ids))
          error = error_;
      }
    } catch (const std::exception& e) {
      error = e.what();
    }
    if (!error.empty())
      showError(@"Terrain Error", error.c_str());
    if (save || !error.empty())
      return;
    weather.loadedTerrain = true;
    window.title = terrainTitle(path, settings_.grid);
  }
  if (preset >= 0) {
    WeatherPresets::scenarios[preset].apply(settings_);
    if (hour)
      weather.hour = *hour;
    weather.overlay = 0;
  }
  settings_.reset = true;
  settings_.stepOnce = false;
  toolbar_.paused = true;
}

void Application::saveScreenshot(MTL::Texture* texture) {
  NSString* path = [NSString stringWithUTF8String:screenshotPath_.c_str()];
  screenshotPath_.clear();
  if (!texture) {
    showError(@"Screenshot Error", "Could not render the screenshot. Try a smaller window.");
    return;
  }
  const auto width = texture->width(), height = texture->height();
  auto bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
                                                        pixelsWide:width
                                                        pixelsHigh:height
                                                     bitsPerSample:8
                                                   samplesPerPixel:4
                                                          hasAlpha:YES
                                                          isPlanar:NO
                                                    colorSpaceName:NSDeviceRGBColorSpace
                                                       bytesPerRow:width * 4
                                                      bitsPerPixel:32];
  if (!bitmap.bitmapData) {
    showError(@"Screenshot Error", "Insufficient memory to encode the screenshot.");
    return;
  }
  auto pixels = bitmap.bitmapData;
  texture->getBytes(pixels, width * 4, MTL::Region::Make2D(0, 0, width, height), 0);
  // The renderer writes BGRA. Export an opaque RGBA image.
  for (size_t i = 0; i < width * height * 4; i += 4) {
    std::swap(pixels[i], pixels[i + 2]);
    pixels[i + 3] = 255;
  }
  NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  NSError* error = nil;
  if (![png writeToFile:path options:NSDataWritingAtomic error:&error])
    showError(@"Screenshot Error",
              error ? error.localizedDescription.UTF8String : "Could not encode the PNG.");
}
