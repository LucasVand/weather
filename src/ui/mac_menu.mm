#import <AppKit/AppKit.h>
#include "ui/mac_menu.hpp"
#include "simulation/weather_presets.hpp"
#include "simulation/terrain_file.hpp"
#include <deque>

static std::deque<MacMenu::Command> pending;

@interface WeatherMenuTarget : NSObject
- (void)dispatchWeatherCommand:(NSMenuItem*)item;
@end

@implementation WeatherMenuTarget
- (void)aboutWeather:(id)sender {
  auto credits = [[NSAttributedString alloc]
      initWithString:@"MIT License · Weather contributors\nMetal-cpp © Apple Inc. · Apache "
                     @"2.0\nzlib by Jean-loup Gailly and Mark Adler"
          attributes:@{NSForegroundColorAttributeName : NSColor.labelColor}];
  [NSApp orderFrontStandardAboutPanelWithOptions:@{
    NSAboutPanelOptionApplicationName : @"Weather",
    NSAboutPanelOptionApplicationVersion : @WEATHER_VERSION,
    NSAboutPanelOptionVersion : @"",
    NSAboutPanelOptionCredits : credits,
    NSAboutPanelOptionApplicationIcon : NSApp.applicationIconImage
  }];
}

- (void)dispatchWeatherCommand:(NSMenuItem*)item {
  // Process commands outside AppKit's nested menu tracking loop.
  MacMenu::request(static_cast<MacMenu::Action>(item.tag), [item.representedObject intValue]);
}
@end

namespace MacMenu {
static WeatherMenuTarget* target;
static NSMenuItem* items[ResetCamera + 1];
static NSMenu* weatherMenu;
static NSMenu* sceneMenu;
static NSMenu* pivotMenu;
static int catalogRevision;

static void fillPresets(NSMenu* submenu, Action action) {
  [submenu removeAllItems];
  auto addPreset = [&](NSMenu* group, int index, const char* name, const char* symbol,
                       int weather) {
    auto item = [group addItemWithTitle:[NSString stringWithUTF8String:name]
                                 action:@selector(dispatchWeatherCommand:)
                          keyEquivalent:@""];
    item.target = target;
    item.tag = action;
    item.representedObject = @(index);
    item.enabled = weather >= 0;
    item.toolTip =
        weather < 0
            ? @"Weather profile missing or invalid."
            : [NSString stringWithFormat:@"%s Restarts and pauses the simulation.",
                                         WeatherPresets::scenarios[weather].description.c_str()];
    if (symbol)
      item.image = [NSImage imageWithSystemSymbolName:[NSString stringWithUTF8String:symbol]
                             accessibilityDescription:nil];
  };
  if (action == ScenePreset) {
    int index = 0;
    for (auto grid : TerrainFile::presetGrids) {
      auto label = [NSString stringWithFormat:@"%d × %d × %d", grid.width, grid.width, grid.height];
      auto group = [[NSMenu alloc] initWithTitle:label];
      group.autoenablesItems = NO;
      [submenu addItemWithTitle:label action:nil keyEquivalent:@""].submenu = group;
      for (auto& scene : scenes)
        addPreset(group, index++, scene.name, scene.symbol, WeatherPresets::indexOf(scene.weather));
    }
  } else {
    for (int i = 0; i < int(std::size(WeatherPresets::scenarios)); ++i) {
      const auto& profile = WeatherPresets::scenarios[i];
      auto label = profile.name;
      if ([submenu itemWithTitle:[NSString stringWithUTF8String:label.c_str()]])
        label += " (" + profile.filename + ")";
      addPreset(submenu, i, label.c_str(), nullptr, i);
    }
  }
}

void refreshPresets() {
  fillPresets(sceneMenu, ScenePreset);
  fillPresets(weatherMenu, WeatherPreset);
  ++catalogRevision;
}

static NSMenu* presetMenu(NSMenu* parent, NSString* title, Action action) {
  auto entry = [parent addItemWithTitle:title action:nil keyEquivalent:@""];
  auto submenu = [[NSMenu alloc] initWithTitle:title];
  submenu.autoenablesItems = NO;
  entry.submenu = submenu;
  fillPresets(submenu, action);
  return submenu;
}

static NSMenu* menu(NSString* title, NSInteger index) {
  auto bar = NSApp.mainMenu;
  auto entry = [bar insertItemWithTitle:title
                                 action:nil
                          keyEquivalent:@""
                                atIndex:MIN(index, bar.numberOfItems)];
  auto result = [[NSMenu alloc] initWithTitle:title];
  result.autoenablesItems = NO;
  entry.submenu = result;
  return result;
}

static void add(NSMenu* menu, Action action, NSString* hint, NSString* title = nil,
                NSString* key = @"") {
  auto item = [menu addItemWithTitle:title ?: [NSString stringWithUTF8String:titles[action]]
                              action:@selector(dispatchWeatherCommand:)
                       keyEquivalent:key];
  item.toolTip = hint;
  item.tag = action;
  item.target = target;
  items[action] = item;
}

void install() {
  if (!NSApp.mainMenu)
    NSApp.mainMenu = [[NSMenu alloc] initWithTitle:@"Weather"];
  target = [WeatherMenuTarget new];
  auto app = menu(@"Weather", 0);
  app.autoenablesItems = YES;
  [app addItemWithTitle:@"About Weather" action:@selector(aboutWeather:) keyEquivalent:@""].target =
      target;
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:@"Hide Weather" action:@selector(hide:) keyEquivalent:@"h"];
  auto hideOthers = [app addItemWithTitle:@"Hide Others"
                                   action:@selector(hideOtherApplications:)
                            keyEquivalent:@"h"];
  hideOthers.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
  [app addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:@"Quit Weather" action:@selector(terminate:) keyEquivalent:@"q"];
  auto scene = menu(@"Scene", 1);
  add(scene, Terrain, @"Pair an environment with weather, or change only the weather.",
      @"Choose Scene…", @"n");
  sceneMenu = presetMenu(scene, @"Scene Presets", ScenePreset);
  [scene addItem:NSMenuItem.separatorItem];
  add(scene, Load, @"Replace the terrain with a saved .gz map and pause.", @"Open Terrain…", @"o");
  add(scene, Save, @"Save terrain and initial water cells, without atmospheric data.",
      @"Save Terrain…", @"s");
  [scene addItem:NSMenuItem.separatorItem];
  add(scene, Screenshot, @"Save the rendered scene as a PNG without window controls or panels.",
      @"Export Screenshot…", @"e");
  [scene addItem:NSMenuItem.separatorItem];
  auto close = [scene addItemWithTitle:@"Close Window"
                                action:@selector(performClose:)
                         keyEquivalent:@"w"];
  close.target = nil;

  auto view = menu(@"View", 2);
  add(view, Display,
      @"Inspect temperature, humidity and wind over the 3D scene, with or without clouds.", nil,
      @"7");
  add(view, Camera, @"Choose orbit or free flight and see movement controls.", nil, @"8");
  [view addItem:NSMenuItem.separatorItem];
  add(view, Bounds, @"Show the outer simulation box and distance ticks.", @"World Wireframe");
  add(view, Grid, @"Draw the boundaries of individual cells.", @"Cell Wireframe");
  pivotMenu = [[NSMenu alloc] initWithTitle:@"Orbit Pivot"];
  pivotMenu.autoenablesItems = NO;
  [view addItemWithTitle:pivotMenu.title action:nil keyEquivalent:@""].submenu = pivotMenu;
  for (int percent : {0, 10, 15, 25, 50, 75, 100}) {
    auto label = [NSString stringWithFormat:@"%d%%", percent];
    auto item = [pivotMenu addItemWithTitle:label
                                     action:@selector(dispatchWeatherCommand:)
                              keyEquivalent:@""];
    item.target = target;
    item.tag = OrbitPivot;
    item.representedObject = @(percent);
    item.toolTip =
        @"Height above the grid floor. In free flight this takes effect when you return to orbit.";
  }
  add(view, Fly, @"Move independently of the orbit center using WASD and Q/E.", @"Free Flight");
  add(view, ResetCamera, @"Return to the initial orbit without changing the weather.",
      @"Reset Camera");
  [view addItem:NSMenuItem.separatorItem];
  auto fullscreen = [view addItemWithTitle:@"Enter Full Screen"
                                    action:@selector(toggleFullScreen:)
                             keyEquivalent:@"f"];
  fullscreen.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;

  auto sim = menu(@"Simulation", 3);
  add(sim, Playback, @"Control the clock and steps per frame.", nil, @"1");
  add(sim, TogglePlay, @"Start or pause without losing the current state.", @"Play", @"p");
  add(sim, Step, @"Advance by one solver step while paused.", @"Step Forward", @".");
  add(sim, Restart, @"Discard the current atmosphere and apply starting profiles.", @"Restart",
      @"r");
  [sim addItem:NSMenuItem.separatorItem];
  weatherMenu = presetMenu(sim, @"Weather Presets", WeatherPreset);
  add(sim, LoadProfile, @"Open a JSON file and restart paused on this terrain.",
      @"Load Weather Profile…");
  add(sim, SaveProfile, @"Add the current simulation settings to Weather Presets.",
      @"Save Weather Profile…");
  add(sim, ExportProfile, @"Write a JSON copy of the current settings anywhere.",
      @"Export Weather Profile…");
  add(sim, RefreshProfiles, @"Rescan the weather-profiles folder for new or edited files.",
      @"Reload Weather Presets");
  [sim addItem:NSMenuItem.separatorItem];
  add(sim, Wind, @"Set wind at four heights and choose where winds meet and lift air.", nil, @"2");
  add(sim, Profiles, @"Set starting humidity and temperature by altitude.", nil, @"3");
  add(sim, Physics, @"Tune surface exchange, sunlight, precipitation and solver accuracy.", nil,
      @"4");
  add(sim, Data, @"Check grid dimensions, water balance and divergence.", nil, @"5");

  auto windows = NSApp.windowsMenu;
  if (!windows) {
    windows = menu(@"Window", 4);
    NSApp.windowsMenu = windows;
  }
  windows.autoenablesItems = YES;
  [windows addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
  [windows addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
  [windows addItem:NSMenuItem.separatorItem];
  add(windows, Terrain, @"Browse weather presets and environments.", nil, @"6");
  add(windows, Performance, @"Compare average frame, simulation and rendering times.", nil, @"9");
  auto help = menu(@"Help", NSApp.mainMenu.numberOfItems);
  NSApp.helpMenu = help;
  add(help, Model, @"Explore the physical scale, equations and limits of the model.");
  add(help, Guide, @"Learn how to start a scene and interpret the controls.", nil, @"?");
}

void update(bool paused, bool bounds, bool grid, bool flying, int pivotPercent, bool busy,
            bool reset, int layers) {
  struct State {
    bool paused, bounds, grid, flying, busy, reset;
    int layers, pivotPercent, revision;
    bool operator==(const State&) const = default;
  };
  static std::optional<State> previous;
  State current{paused, bounds, grid, flying, busy, reset, layers, pivotPercent, catalogRevision};
  if (previous == current)
    return;
  previous = current;
  items[TogglePlay].title = paused ? @"Play" : @"Pause";
  items[Step].enabled = paused;
  items[Bounds].state = bounds;
  items[Grid].state = grid;
  items[Fly].state = flying;
  for (NSMenuItem* item in pivotMenu.itemArray)
    item.state = [item.representedObject intValue] == pivotPercent;
  for (NSMenuItem* item in sceneMenu.itemArray)
    item.enabled = !busy;
  for (NSMenuItem* item in weatherMenu.itemArray) {
    int index = [item.representedObject intValue];
    const auto& preset = WeatherPresets::scenarios[index];
    item.enabled = !busy && layers >= preset.minimumLayers;
    item.toolTip =
        layers < preset.minimumLayers
            ? [NSString
                  stringWithFormat:@"Requires at least %d vertical layers.", preset.minimumLayers]
            : [NSString stringWithFormat:@"%s Restarts on the current terrain and pauses.",
                                         preset.description.c_str()];
  }
  for (auto action : {LoadProfile, SaveProfile, ExportProfile, RefreshProfiles})
    items[action].enabled = !busy;
  items[Load].enabled = !busy;
  items[Save].enabled = !busy && !reset;
}

void request(Action action, int index) { pending.push_back({action, index}); }

std::optional<Command> poll() {
  if (pending.empty())
    return {};
  auto action = pending.front();
  pending.pop_front();
  return action;
}
} // namespace MacMenu
