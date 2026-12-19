#import <AppKit/AppKit.h>
#include "ui/mac_menu.hpp"
#include <deque>

static std::deque<MacMenu::Action> pending;

@interface WeatherMenuTarget : NSObject
- (void)dispatchWeatherCommand:(NSMenuItem*)item;
@end

@implementation WeatherMenuTarget
- (void)dispatchWeatherCommand:(NSMenuItem*)item {
  // Process commands outside AppKit's nested menu tracking loop.
  MacMenu::request(static_cast<MacMenu::Action>(item.tag));
}
@end

namespace MacMenu {
static WeatherMenuTarget* target;
static NSMenuItem* items[ResetCamera + 1];

static NSMenu* menu(NSString* title, NSInteger index) {
  auto bar = NSApp.mainMenu;
  auto entry = [bar insertItemWithTitle:title action:nil keyEquivalent:@""
                               atIndex:MIN(index, bar.numberOfItems)];
  auto result = [[NSMenu alloc] initWithTitle:title];
  result.autoenablesItems = NO;
  entry.submenu = result;
  return result;
}

static void add(NSMenu* menu, Action action, NSString* hint, NSString* title = nil, NSString* key = @"") {
  auto item = [menu addItemWithTitle:title ?: [NSString stringWithUTF8String:titles[action]]
                             action:@selector(dispatchWeatherCommand:) keyEquivalent:key];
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
  [app addItemWithTitle:@"About Weather" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:@"Hide Weather" action:@selector(hide:) keyEquivalent:@"h"];
  auto hideOthers = [app addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"];
  hideOthers.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
  [app addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:@"Quit Weather" action:@selector(terminate:) keyEquivalent:@"q"];
  auto file = menu(@"File", 1);
  add(file, Terrain, @"Pair an environment with weather, or change only the weather.", @"Choose Scene…", @"n");
  add(file, Load, @"Replace the terrain with a saved .gz map and pause.", @"Open Terrain…", @"o");
  add(file, Save, @"Save terrain and initial water cells, without atmospheric data.", @"Save Terrain…", @"s");
  [file addItem:NSMenuItem.separatorItem];
  auto close = [file addItemWithTitle:@"Close Window" action:@selector(performClose:) keyEquivalent:@"w"];
  close.target = nil;

  auto edit = menu(@"Edit", 2);
  edit.autoenablesItems = YES;
  [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
  [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
  [edit addItem:NSMenuItem.separatorItem];
  [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
  [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
  [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
  [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];

  auto view = menu(@"View", 3);
  add(view, Display, @"Inspect temperature, humidity and wind across the volume or a slice.", nil, @"7");
  add(view, Camera, @"Choose orbit or free flight and see movement controls.", nil, @"8");
  [view addItem:NSMenuItem.separatorItem];
  add(view, Grid, @"Draw the boundaries of individual cells.", @"Cell Wireframe");
  add(view, Fly, @"Move independently of the orbit center using WASD and Q/E.", @"Free Flight");
  add(view, ResetCamera, @"Return to the initial orbit without changing the weather.", @"Reset Camera");
  [view addItem:NSMenuItem.separatorItem];
  auto fullscreen = [view addItemWithTitle:@"Enter Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"];
  fullscreen.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;

  auto sim = menu(@"Simulation", 4);
  add(sim, Playback, @"Control the clock and steps per frame.", nil, @"1");
  add(sim, TogglePlay, @"Start or pause without losing the current state.", @"Play", @"p");
  add(sim, Step, @"Advance by one solver step while paused.", @"Step Forward", @".");
  add(sim, Restart, @"Discard the current atmosphere and apply starting profiles.", @"Restart", @"r");
  [sim addItem:NSMenuItem.separatorItem];
  add(sim, Wind, @"Adjust surface winds, wind shear and converging airflows.", nil, @"2");
  add(sim, Profiles, @"Set starting humidity and temperature by altitude.", nil, @"3");
  add(sim, Physics, @"Tune surface exchange, sunlight, precipitation and solver accuracy.", nil, @"4");
  add(sim, Data, @"Check grid dimensions, water balance and divergence.", nil, @"5");
  [sim addItem:NSMenuItem.separatorItem];
  add(sim, Weather, @"Simulate the atmosphere and water cycle.", @"Weather Mode");
  add(sim, Pulse, @"Switch to the acoustic test and reset the simulation.", @"Pressure Pulse Mode");

  auto windows = NSApp.windowsMenu;
  if (!windows) {
    windows = menu(@"Window", 5);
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
  add(help, Guide, @"Learn how to start a scene and interpret the controls.", nil, @"?");
}

void update(bool paused, bool weather, bool grid, bool flying, bool busy, bool reset) {
  struct State {
    bool paused, weather, grid, flying, busy, reset;
    bool operator==(const State&) const = default;
  };
  static std::optional<State> previous;
  State current{paused, weather, grid, flying, busy, reset};
  if (previous == current) return;
  previous = current;
  items[TogglePlay].title = paused ? @"Play" : @"Pause";
  items[Step].enabled = paused;
  items[Weather].state = weather;
  items[Pulse].state = !weather;
  items[Grid].state = grid;
  items[Fly].state = flying;
  items[Load].enabled = !busy;
  items[Save].enabled = !busy && weather && !reset;
  for (auto action : {Wind, Profiles, Physics, Data, Display})
    items[action].enabled = weather;
}

void request(Action action) { pending.push_back(action); }

std::optional<Action> poll() {
  if (pending.empty())
    return {};
  auto action = pending.front();
  pending.pop_front();
  return action;
}
} // namespace MacMenu
