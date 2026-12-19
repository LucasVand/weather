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
  pending.push_back(static_cast<MacMenu::Action>(item.tag));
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

static void add(NSMenu* menu, Action action, NSString* title = nil, NSString* key = @"") {
  auto item = [menu addItemWithTitle:title ?: [NSString stringWithUTF8String:titles[action]]
                             action:@selector(dispatchWeatherCommand:) keyEquivalent:key];
  item.tag = action;
  item.target = target;
  items[action] = item;
}

void install() {
  if (!NSApp.mainMenu)
    NSApp.mainMenu = [[NSMenu alloc] initWithTitle:@"Weather"];
  target = [WeatherMenuTarget new];
  auto sim = menu(@"Simulation", 1);
  add(sim, Playback, nil, @"1");
  add(sim, TogglePlay, @"Play", @"p");
  add(sim, Step, @"Step Forward", @".");
  add(sim, Restart, @"Restart", @"r");
  [sim addItem:NSMenuItem.separatorItem];
  add(sim, Wind, nil, @"2");
  add(sim, Profiles, nil, @"3");
  add(sim, Physics, nil, @"4");
  add(sim, Data, nil, @"5");
  [sim addItem:NSMenuItem.separatorItem];
  add(sim, Weather, @"Weather Mode");
  add(sim, Pulse, @"Pressure Pulse Mode");

  auto terrain = menu(@"Terrain", 2);
  add(terrain, Terrain, @"Terrain Library", @"6");
  add(terrain, Load, @"Open Terrain…", @"o");
  add(terrain, Save, @"Save Terrain…", @"s");

  auto view = menu(@"View", 3);
  add(view, Display, nil, @"7");
  add(view, Camera, nil, @"8");
  add(view, Performance, nil, @"9");
  [view addItem:NSMenuItem.separatorItem];
  add(view, Grid, @"Cell Wireframe");
  add(view, Fly, @"Free Flight");
  add(view, ResetCamera, @"Reset Camera");
}

void update(bool paused, bool weather, bool grid, bool flying, bool busy, bool reset) {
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

std::optional<Action> poll() {
  if (pending.empty())
    return {};
  auto action = pending.front();
  pending.pop_front();
  return action;
}
} // namespace MacMenu
