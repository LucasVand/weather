#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "ui/mac_menu.hpp"

namespace MacMenu {
namespace {
bool report(const std::string& message) {
  auto alert = [NSAlert new];
  alert.messageText = @"Weather Profiles";
  alert.informativeText = [NSString stringWithUTF8String:message.c_str()];
  [alert runModal];
  return false;
}

NSURL* libraryDestination(NSURL* folder, std::string& title) {
  auto alert = [NSAlert new];
  alert.messageText = @"Save Weather Profile";
  alert.informativeText =
      @"Save the current simulation settings in weather-profiles and add them to Weather Presets.";
  auto field = [NSTextField textFieldWithString:@"My Weather"];
  field.frame = NSMakeRect(0, 0, 320, 24);
  alert.accessoryView = field;
  alert.window.initialFirstResponder = field;
  [alert addButtonWithTitle:@"Save"];
  [alert addButtonWithTitle:@"Cancel"];
  if ([alert runModal] != NSAlertFirstButtonReturn)
    return nil;
  auto name = [field.stringValue
      stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  if (!name.length || [name hasPrefix:@"."] || [name containsString:@"/"] ||
      [name containsString:@":"]) {
    report("Enter a name without slashes, colons or a leading dot.");
    return nil;
  }
  NSError* error = nil;
  if (![NSFileManager.defaultManager createDirectoryAtURL:folder
                              withIntermediateDirectories:YES
                                               attributes:nil
                                                    error:&error]) {
    report(error.localizedDescription.UTF8String);
    return nil;
  }
  title = name.UTF8String;
  auto slug = [name.lowercaseString stringByReplacingOccurrencesOfString:@" " withString:@"-"];
  auto url = [[folder URLByAppendingPathComponent:slug] URLByAppendingPathExtension:@"json"];
  if ([NSFileManager.defaultManager fileExistsAtPath:url.path]) {
    auto confirm = [NSAlert new];
    confirm.messageText = [NSString stringWithFormat:@"Replace %@?", url.lastPathComponent];
    confirm.informativeText = @"The previous settings in this profile will be lost.";
    [confirm addButtonWithTitle:@"Cancel"];
    [confirm addButtonWithTitle:@"Replace"];
    if ([confirm runModal] != NSAlertSecondButtonReturn)
      return nil;
  }
  return url;
}
} // namespace

bool profileAction(Action action, SimulationSettings& settings) {
  auto folder = [NSURL fileURLWithPath:@WEATHER_PROFILE_DIR isDirectory:YES];
  WeatherPresets::Scenario profile;
  NSURL* url = nil;
  if (action == SaveProfile)
    url = libraryDestination(folder, profile.name);
  if (action == LoadProfile || action == ExportProfile) {
    NSSavePanel* panel = action == LoadProfile ? [NSOpenPanel openPanel] : [NSSavePanel savePanel];
    panel.allowedContentTypes = @[ UTTypeJSON ];
    if (action == LoadProfile) {
      panel.title = @"Load Weather Profile";
      panel.message = @"Restarts paused on the current terrain.";
      panel.directoryURL = folder;
    } else {
      panel.title = @"Export Weather Profile";
      panel.nameFieldStringValue = @"my-weather.json";
    }
    if ([panel runModal] != NSModalResponseOK)
      return false;
    url = panel.URL;
  }
  if (action != RefreshProfiles && !url.fileSystemRepresentation)
    return false;
  if (action == LoadProfile) {
    auto problem = WeatherPresets::load(url.fileSystemRepresentation, profile);
    if (!problem.empty())
      return report(problem);
    if (settings.grid.height < profile.minimumLayers)
      return report("Choose a terrain with at least " + std::to_string(profile.minimumLayers) +
                    " vertical layers first.");
    profile.apply(settings);
    settings.reset = true;
    settings.stepOnce = false;
    return true;
  }
  if (url) {
    if (profile.name.empty())
      profile.name = [url.lastPathComponent.stringByDeletingPathExtension
                         stringByReplacingOccurrencesOfString:@"-"
                                                   withString:@" "]
                         .capitalizedString.UTF8String;
    profile.description = "Saved simulation settings.";
    int existing = WeatherPresets::indexOf(url.lastPathComponent.UTF8String);
    if (existing >= 0 && [url.URLByDeletingLastPathComponent.path isEqual:folder.path]) {
      const auto& original = WeatherPresets::scenarios[existing];
      profile.minimumLayers = original.minimumLayers;
      profile.description = original.description;
    }
    profile.parameters = settings;
    auto problem = WeatherPresets::save(url.fileSystemRepresentation, profile);
    if (!problem.empty())
      return report(problem);
    if (action == ExportProfile && ![url.URLByDeletingLastPathComponent.path isEqual:folder.path])
      return false;
  }
  auto errors = WeatherPresets::reload();
  refreshPresets();
  if (!errors.empty())
    report(errors);
  return true;
}
} // namespace MacMenu
