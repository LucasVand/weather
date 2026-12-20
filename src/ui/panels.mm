#include "ui/form.hpp"
#include "ui/profile_editor.hpp"
#include "ui/wind_editor.hpp"
#include "ui/toolbar.hpp"
#include "rendering/orbit_camera.hpp"
#include "simulation/terrain_file.hpp"
#include "simulation/weather_presets.hpp"
#include "ui/overlays.hpp"
#include "ui/overlay_palette.h"

@implementation WeatherAction
- (void)perform:(id)sender {
  self.callback(sender);
}
@end
@implementation WeatherDocument
- (BOOL)isFlipped {
  return YES;
}
@end

@interface WeatherLegend : NSView
@property int field;
@end
@implementation WeatherLegend
- (void)updateTrackingAreas {
  [super updateTrackingAreas];
  for (NSTrackingArea* area in self.trackingAreas)
    if (area.owner == self)
      [self removeTrackingArea:area];
  [self addTrackingArea:[[NSTrackingArea alloc]
                            initWithRect:NSZeroRect
                                 options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                                         NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
                                   owner:self
                                userInfo:nil]];
}
- (void)mouseMoved:(NSEvent*)event {
  self.needsDisplay = YES;
}
- (void)mouseExited:(NSEvent*)event {
  self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)rect {
  const auto& info = overlays[self.field];
  [[NSColor colorWithWhite:0.09 alpha:0.86] setFill];
  [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:10 yRadius:10] fill];
  auto attrs = @{
    NSFontAttributeName : [NSFont systemFontOfSize:12],
    NSForegroundColorAttributeName : NSColor.whiteColor
  };
  auto title = [NSString stringWithFormat:@"%s (%s)", info.name, info.units];
  [title drawAtPoint:NSMakePoint(16, 44) withAttributes:attrs];
  auto colors = [NSMutableArray array];
  for (int i = 0; i < 3; ++i) {
    auto c = overlayStop(i);
    [colors addObject:[NSColor colorWithSRGBRed:c.r green:c.g blue:c.b alpha:1]];
  }
  CGFloat width = self.bounds.size.width - 46;
  [[[NSGradient alloc] initWithColors:colors] drawInRect:NSMakeRect(23, 27, width, 12) angle:0];
  auto cursor = [self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
  if (NSPointInRect(cursor, NSMakeRect(23, 20, width, 24))) {
    double value = info.low + (cursor.x - 23) / width * (info.high - info.low);
    auto text = [NSString stringWithFormat:@"%.2f %s", value, info.units];
    [text drawAtPoint:NSMakePoint(width + 23 - [text sizeWithAttributes:attrs].width, 44)
        withAttributes:attrs];
    [NSColor.blackColor setFill];
    NSRectFill(NSMakeRect(cursor.x, 25, 2, 16));
  }
  float step = (info.high - info.low) / info.intervals;
  for (int i = 0; i <= info.intervals; ++i) {
    CGFloat x = 23 + width * i / info.intervals;
    auto tick = [NSString stringWithFormat:@"%.*f",
                                           step < .1  ? 2
                                           : step < 1 ? 1
                                                      : 0,
                                           info.low + step * i];
    [tick drawAtPoint:NSMakePoint(x - [tick sizeWithAttributes:attrs].width / 2, 8)
        withAttributes:attrs];
  }
}
@end

namespace {
using Form = NativeForm;
struct Panel {
  NSWindow* window = nil;
  NSScrollView* scroll = nil;
  NSMutableArray* bindings = nil;
  bool dirty = true;

  void open(MacMenu::Action id, bool background) {
    if (!window) {
      window = [[NSWindow alloc]
          initWithContentRect:NSMakeRect(0, 0,
                                         id == MacMenu::Wind       ? 620
                                         : id == MacMenu::Profiles ? 568
                                                                   : 468,
                                         540)
                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                              NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
                      backing:NSBackingStoreBuffered
                        defer:NO];
      window.releasedWhenClosed = NO;
      window.title = str(MacMenu::titles[id]);
      window.contentMinSize = NSMakeSize(id == MacMenu::Wind ? 610 : 448, 190);
      [window center];
      [window setFrameAutosaveName:window.title];
      scroll = [[NSScrollView alloc] initWithFrame:window.contentView.bounds];
      scroll.drawsBackground = NO;
      scroll.hasVerticalScroller = YES;
      scroll.autohidesScrollers = YES;
      scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
      [window.contentView addSubview:scroll];
    }
    dirty = true;
    if (window.miniaturized)
      [window deminiaturize:nil];
    if (background)
      [window orderBack:nil];
    else
      [window makeKeyAndOrderFront:nil];
  }

  void refresh() {
    for (void (^update)(void) in bindings)
      update();
  }
};

struct Interface {
  float lastInflow = 4;
  Panel panels[MacMenu::PanelCount];
  WeatherLegend* legend = nil;
  NSButton* play = nil;
  NSButton* step = nil;
  NSTextField* clock = nil;

  void addTitleControls(NSWindow* window) {
    auto accessory = [NSTitlebarAccessoryViewController new];
    accessory.layoutAttribute = NSLayoutAttributeRight;
    auto bar = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 188, 28)];
    clock = [NSTextField labelWithString:@"00:00:00"];
    clock.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium];
    clock.alignment = NSTextAlignmentCenter;
    clock.frame = NSMakeRect(0, 5, 84, 18);
    clock.toolTip = @"Elapsed simulation time in hours, minutes and seconds.";
    [bar addSubview:clock];
    play = [NSButton buttonWithTitle:@"" target:nil action:nil];
    step = [NSButton buttonWithTitle:@"" target:nil action:nil];
    play.frame = NSMakeRect(88, 1, 44, 26);
    step.frame = NSMakeRect(132, 1, 44, 26);
    for (NSButton* b in @[ play, step ]) {
      b.bezelStyle = NSBezelStyleToolbar;
      b.imagePosition = NSImageOnly;
      [bar addSubview:b];
    }
    step.image = [NSImage imageWithSystemSymbolName:@"forward.frame.fill"
                           accessibilityDescription:@"Step Forward"];
    bindAction(step, @"Advance one solver step while paused (⌘.).", ^(id) {
      MacMenu::request(MacMenu::Step);
    });
    bindAction(play, @"Play or pause the simulation (⌘P).", ^(id) {
      MacMenu::request(MacMenu::TogglePlay);
    });
    accessory.view = bar;
    [window addTitlebarAccessoryViewController:accessory];
  }
  void updateTitle(bool paused, int seconds) {
    if (!play.image || step.enabled != paused) {
      step.enabled = paused;
      play.image = [NSImage imageWithSystemSymbolName:paused ? @"play.fill" : @"pause.fill"
                             accessibilityDescription:paused ? @"Play" : @"Pause"];
    }
    NSString* time = [NSString
        stringWithFormat:@"%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60];
    if (![time isEqual:clock.stringValue])
      clock.stringValue = time;
  }
  enum { Current, Default, FirstMap };
  CGFloat galleryOffset = 0;
  int presetSize = 1;
  int terrain = Current, preset = 0, suggestion = 0;

  void suggest(int choice) {
    suggestion = choice;
    if (!choice)
      return;
    const auto& scene = MacMenu::scenes[choice - 1];
    terrain = FirstMap + scene.environment;
    preset = WeatherPresets::indexOf(scene.weather);
  }

  void applyScene(Toolbar* toolbar, SimulationSettings* s) {
    if (toolbar->terrainAction != Toolbar::TerrainAction::None)
      return;
    if (preset < 0 || preset >= int(WeatherPresets::scenarios.size()))
      return;
    auto grid = terrain == Current   ? s->grid
                : terrain == Default ? defaultGrid
                                     : TerrainFile::presetGrids[presetSize];
    if (grid.height < WeatherPresets::scenarios[preset].minimumLayers)
      return;
    if (terrain == Current) {
      const auto& scenario = WeatherPresets::scenarios[preset];
      scenario.apply(*s);
      s->reset = true;
      s->stepOnce = false;
      toolbar->paused = true;
    } else {
      toolbar->scenePreset = preset;
      toolbar->sceneHour = suggestion ? MacMenu::scenes[suggestion - 1].hour : std::nullopt;
      if (terrain == Default) {
        toolbar->generatedGrid = defaultGrid;
        toolbar->terrainAction = Toolbar::TerrainAction::Generated;
      } else {
        toolbar->environmentPath = TerrainFile::environments[terrain - FirstMap].path(
            TerrainFile::presetGrids[presetSize]);
        toolbar->terrainAction = Toolbar::TerrainAction::Load;
      }
    }
    invalidate();
    [panels[MacMenu::Terrain].window orderOut:nil];
  }

  GridSize defaultGrid{};
  GridSize previousGrid{};
  bool wasLoaded = false;
  bool background = false;
  uint64_t lastUpdate = 0;
  void invalidate() {
    for (auto& p : panels)
      p.dirty = true;
  }
  ~Interface() {
    [legend removeFromSuperview];
    for (auto& p : panels) {
      p.window.contentView = nil;
      [p.window close];
    }
  }
};

void scenes(Form& f, Interface* ui, Toolbar* toolbar, SimulationSettings* s) {
  auto* panel = &ui->panels[MacMenu::Terrain];
  constexpr auto Default = Interface::Default;
  constexpr auto FirstMap = Interface::FirstMap;
  auto environments = [NSMutableArray arrayWithObjects:@"Current terrain", @"Default terrain", nil];
  for (auto& e : TerrainFile::environments)
    [environments addObject:str(e.label)];
  auto presets = [NSMutableArray array];
  for (auto& scenario : WeatherPresets::scenarios) {
    auto title = str(scenario.name.c_str());
    if ([presets containsObject:title])
      title = [title stringByAppendingFormat:@" (%s)", scenario.filename.c_str()];
    [presets addObject:title];
  }

  f.section(@"Choose a scene");
  f.note(@"Scroll sideways to browse terrain previews. Select a pairing, then choose Load Scene to "
         @"start paused.");
  auto gallery = [NSScrollView new];
  gallery.drawsBackground = NO;
  gallery.hasHorizontalScroller = YES;
  gallery.autohidesScrollers = YES;
  constexpr CGFloat stride = 180;
  auto strip =
      [[NSView alloc] initWithFrame:NSMakeRect(0, 0, stride * std::size(MacMenu::scenes), 144)];
  gallery.documentView = strip;
  f.place(gallery, 0, f.width, 159);
  f.y += 166;
  auto sceneNames = [NSMutableArray arrayWithObject:@"Custom"];
  for (int i = 0; i < int(std::size(MacMenu::scenes)); ++i) {
    auto scene = MacMenu::scenes[i];
    auto path =
        [NSString stringWithFormat:@WEATHER_ROOT "/assets/scenes/%d.png", scene.environment];
    auto image = [[NSImage alloc] initWithContentsOfFile:path];
    auto card = [[NSButton alloc] initWithFrame:NSMakeRect(stride * i, 6, stride - 8, 136)];
    [sceneNames addObject:str(scene.name)];
    card.title = str(TerrainFile::environments[scene.environment].label);
    card.accessibilityLabel = str(scene.name);
    card.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    card.bordered = NO;
    card.image = image;
    card.imagePosition = NSImageAbove;
    card.imageScaling = NSImageScaleProportionallyUpOrDown;
    card.cell.wraps = YES;
    card.wantsLayer = YES;
    card.layer.cornerRadius = 8;
    if (ui->suggestion == i + 1) {
      card.layer.borderWidth = 3;
      card.layer.borderColor = NSColor.controlAccentColor.CGColor;
    }
    int match = WeatherPresets::indexOf(scene.weather);
    card.enabled = match >= 0;
    bindAction(card,
               match < 0 ? @"Missing weather profile"
                         : str(WeatherPresets::scenarios[match].description.c_str()),
               ^(id sender) {
                 ui->galleryOffset = [sender enclosingScrollView].contentView.bounds.origin.x;
                 ui->suggest(i + 1);
                 panel->dirty = true;
               });
    [strip addSubview:card];
  }
  [strip scrollPoint:NSMakePoint(ui->galleryOffset, 0)];
  f.choice(@"Suggested scene", sceneNames, ui->suggestion,
           @"Jump to a terrain and weather pairing.", ^(int i) {
             ui->suggest(i);
             ui->galleryOffset = std::max(0, i - 1) * stride;
             panel->dirty = true;
           });
  f.choice(@"Terrain", environments, ui->terrain,
           @"Keep this map, resize the default terrain, or load a bundled environment.", ^(int i) {
             ui->suggestion = 0;
             if (i == Default && ui->terrain != Default)
               ui->defaultGrid = s->grid;
             ui->terrain = i;
             panel->dirty = true;
           });
  GridSize grid = s->grid;
  if (ui->terrain == Default) {
    grid = ui->defaultGrid;
    auto names = [NSMutableArray array];
    std::vector<GridSize> sizes;
    int selected = 0;
    for (int width : {64, 128, 256}) {
      for (int height : {32, 64, 128}) {
        GridSize size{width, height};
        if (!size.supported())
          continue;
        if (size == grid)
          selected = int(sizes.size());
        sizes.push_back(size);
        [names addObject:[NSString stringWithFormat:@"%d × %d × %d", width, width, height]];
      }
    }
    f.choice(@"Grid size", names, selected, @"Width, depth and height in 100-meter cells.",
             ^(int i) {
               ui->defaultGrid = sizes.at(i);
               panel->dirty = true;
             });
  } else if (ui->terrain >= FirstMap) {
    grid = TerrainFile::presetGrids[ui->presetSize];
    auto sizes = [NSMutableArray array];
    for (auto size : TerrainFile::presetGrids)
      [sizes addObject:[NSString
                           stringWithFormat:@"%d × %d × %d", size.width, size.width, size.height]];
    f.choice(@"Grid size", sizes, ui->presetSize,
             @"Choose the size of this landscape in 100-meter cells.", ^(int i) {
               ui->presetSize = i;
               panel->dirty = true;
             });
  }
  if (!presets.count) {
    f.note(@"No profiles found. Save a weather profile from Simulation, then reopen this panel.");
    return;
  }
  f.choice(@"Weather", presets, ui->preset,
           @"Loads all simulation settings from a weather profile.", ^(int i) {
             ui->suggestion = 0;
             ui->preset = i;
             panel->dirty = true;
           });
  if (ui->preset < 0) {
    f.note(@"Missing or invalid weather profile. Choose another profile above.");
    return;
  }
  auto& scenario = WeatherPresets::scenarios[ui->preset];
  f.note(str(scenario.description.c_str()), 42);
  bool valid = grid.height >= scenario.minimumLayers;
  f.note(valid
             ? [NSString stringWithFormat:@"%d × %d × %d cells  ·  %.1f km high%@", grid.width,
                                          grid.width, grid.height, grid.height / double(CellsPerKm),
                                          grid.width == 256 ? @"  ·  Higher GPU load" : @""]
             : [NSString stringWithFormat:
                             @"This preset needs at least %d vertical layers. Select a taller map.",
                             scenario.minimumLayers],
         32);
  auto apply = f.button(
      ui->terrain ? @"Load Scene" : @"Apply Weather and Restart",
      @"Replace the current simulation and pause at the beginning. Press Space in the main window "
      @"to play.",
      ^{
        ui->applyScene(toolbar, s);
      },
      true);
  apply.enabled = valid;
  f.note(
      @"Replaces the current weather and starts paused. Press Space in the main window to play.");
  // Leave room for the size picker without resizing the window on selection.
  if (ui->terrain != Default)
    f.y += 33;
}

void wind(Form& f, Interface* ui, SimulationSettings* s) {
  auto* w = &s->weather;
  auto panel = &ui->panels[MacMenu::Wind];
  f.section(@"Wind by altitude");
  windEditor(f, s);
  f.section(@"Rising air");
  f.note(@"Convergence means winds meet from opposite sides and push air upward. If the rising air "
         @"cools enough, a line of clouds can form. This adds to the wind profile above.",
         42);
  f.check(@"Bring winds together along a line", w->convergence > 0,
          @"Turn on an extra circulation. Air rises along the line and spreads out higher up.",
          ^(bool on) {
            if (!on)
              ui->lastInflow = w->convergence;
            w->convergence = on ? ui->lastInflow : 0.f;
            panel->dirty = true;
          });
  if (w->convergence > 0) {
    f.choice(@"Air comes from", @[ @"East and west", @"North and south" ], w->convergenceZ,
             @"The meeting line runs across the flow. East and west winds meet along a north–south "
             @"line.",
             ^(int i) {
               w->convergenceZ = i;
               ui->panels[MacMenu::Display].dirty = true;
               panel->dirty = true;
             });
    f.slider(@"Inward speed (m/s)", w->convergence, 0.1, 12, 1,
             @"Higher speeds push more air toward the line. A stronger background wind can carry "
             @"air across it.");
    f.slider(w->convergenceZ ? @"From south (%)" : @"From west (%)", w->convergenceCenter, 0, 100,
             0, @"Move the meeting line across the map. 50% is the middle.");
    f.slider(@"Flow depth (m)", w->convergenceDepth, 300, s->grid.height * CellMetres, 0,
             @"Sets the top of the circulation above the grid floor. The lower half flows inward "
             @"and the upper half returns outward.");
    f.slider(@"Response time (s)", w->circulationSeconds, 15, 300, 0,
             @"Short times pull winds toward this pattern quickly. Long times let terrain and "
             @"existing winds have more influence.");
    auto example = f.note(@"", 46);
    [f.updates addObject:^{
      example.stringValue = [NSString
          stringWithFormat:
              @"The line runs %@, %.0f%% from the %@ edge. Air flows inward below %.0f m and "
              @"spreads outward up to %.0f m. Shorter response times strengthen this effect.",
              w->convergenceZ ? @"east–west" : @"north–south", w->convergenceCenter,
              w->convergenceZ ? @"south" : @"west", w->convergenceDepth / 2, w->convergenceDepth];
    }];
  }
  f.section(@"Uneven heating");
  f.slider(@"Variation (°C)", w->turbulence, 0, 2, 2,
           @"Vary heat exchange at the ground. Restart to also vary the initial air temperature "
           @"below 1.5 km.");
  f.note(@"Warm patches can start small updrafts. Increase variation for scattered rising air, or "
         @"set it to zero for uniform heating over the same material.",
         38);
}

void profiles(Form& f, Interface* ui, SimulationSettings* s) {
  auto* w = &s->weather;
  f.section(@"Starting atmosphere");
  f.note(@"Drag points sideways. The purple line estimates where rising air cools enough to form "
         @"cloud (LCL). Apply to restart.",
         38);
  profileEditor(f, *s);
  f.button(
      @"Apply Profiles and Restart", @"Reinitialize the atmosphere with these values.",
      ^{
        s->reset = true;
      },
      true);
  f.section(@"Starting profiles");
  f.note(@"At 100% relative humidity the air is saturated. A moist layer needs less cooling to "
         @"form cloud. Dry layers help clouds evaporate.",
         50);
  f.choice(@"Humidity profile", @[ @"Choose…", @"Dry", @"Default", @"Moist", @"Elevated moisture" ],
           0, @"Replace all humidity levels before restarting.", ^(int i) {
             if (i <= 0)
               return;
             constexpr WeatherPresets::Profile dry{70, 65, 55, 45, 35, 30, 25,
                                                   23, 21, 20, 20, 20, 20, 20};
             constexpr WeatherPresets::Profile moist{88, 88, 82, 72, 60, 52, 45,
                                                     40, 35, 30, 28, 25, 23, 20};
             constexpr WeatherPresets::Profile options[] = {dry, WeatherPresets::normal, moist,
                                                            WeatherPresets::elevatedHumidity};
             const auto& profile = options[i - 1];
             std::copy_n(profile.begin(), ProfileLevels, w->humidity);
             ui->panels[MacMenu::Profiles].dirty = true;
           });
  f.note(@"Convective air gets colder quickly with height, helping warm air rise. A stable layer "
         @"slows rising air and limits cloud growth.",
         50);
  f.choice(@"Temperature profile", @[ @"Choose…", @"Standard", @"Convective", @"Stable lower air" ],
           0, @"Convective air cools faster with altitude, making it easier for warm air to rise.",
           ^(int i) {
             if (i <= 0)
               return;
             constexpr WeatherPresets::Profile options[] = {WeatherPresets::standard,
                                                            WeatherPresets::convective,
                                                            WeatherPresets::stableTemperature};
             const auto& profile = options[i - 1];
             std::copy_n(profile.begin(), ProfileLevels, s->startingTemperature);
             ui->panels[MacMenu::Profiles].dirty = true;
           });
  f.showSliderHints = true;
  f.slider(@"Variation aloft (°C)", w->upperVariation, 0, 3, 1,
           @"Add warm and cool patches above 1.8 km at restart, keeping the same amount of water "
           @"vapor.");
  f.note(@"Heights start at the grid floor. LCL assumes lift without mixing and excludes "
         @"temperature variations. The last point sets the slope through the grid top.",
         54);
}

void physics(Form& f, SimulationSettings* s) {
  auto* w = &s->weather;
  f.showSliderHints = true;
  f.section(@"Surface and atmosphere");
  f.note(
      @"These multipliers update live. Use 1 for the default strength or 0 to disable a process.");
  f.slider(@"Surface drag", w->surfaceDrag, 0, 3, 2,
           @"Higher drag slows winds near the ground, especially over rough terrain.");
  f.slider(
      @"Surface energy", w->surfaceScale, 0, 2, 2,
      @"Controls heat and moisture exchange with the ground. Zero also stops surface evaporation.");
  f.slider(@"Evaporation", w->evaporationScale, 0, 3, 2,
           @"Higher values turn available water into vapor faster, cooling the surface air.");
  f.slider(@"Boundary mixing", w->mixing, 0, 2, 2,
           @"Spreads heat and moisture between lower layers. More mixing smooths sharp changes "
           @"with height.");
  f.slider(@"Cloud entrainment", w->entrainment, 0, 2, 2,
           @"Mix surrounding air into clouds, which can dry their edges.");
  f.slider(@"Air cooling", w->cooling, 0, 2, 2,
           @"Increases cooling in clear air and at exposed cloud tops. Cooler air reaches "
           @"saturation sooner.");
  f.section(@"Sunlight");
  f.slider(@"Local hour", w->hour, 0, 24, 2,
           @"Time of day in decimal hours. 12 is noon, 18.5 is 6:30 PM.");
  f.check(@"Day and night cycle", w->cycle, @"Advance the sun while the simulation runs.",
          ^(bool v) {
            w->cycle = v;
          });
  f.slider(@"Solar speed (×)", s->solarSpeed, 1, 240, 1,
           @"At 60×, one simulated minute moves the sun by an hour. Wind and rain keep their usual "
           @"speed.",
           1, true);
  f.section(@"Rain");
  f.slider(@"Threshold (g/kg)", w->threshold, 0, 2, 2,
           @"Raise this to keep more water in clouds before rain starts. Units are grams of cloud "
           @"water per kilogram of air.",
           1000);
  f.slider(@"Conversion (/s)", w->conversion, 0, .1, 3,
           @"At 0.020, 2% of the water above the threshold becomes rain each second.");
  f.slider(@"Fall speed (m/s)", w->fallSpeed, 0, 20, 1,
           @"Rain falls relative to the wind. Slower drops have more time to evaporate before "
           @"reaching the ground.");
  f.section(@"Multigrid pressure solver");
  f.slider(@"Tolerance (10⁻⁶/s)", s->pressureTolerance, 0, 50, 2,
           @"Controls how closely the solver balances air flowing into and out of each cell.", 1e6);
  f.note(@"Zero runs one cycle. A positive tolerance enables a GPU check and up to one extra cycle "
         @"per step. Lower values demand a smaller residual.",
         56);
}

void display(Form& f, Interface* ui, SimulationSettings* s) {
  auto* w = &s->weather;
  auto* p = &ui->panels[MacMenu::Display];
  f.section(@"Atmosphere");
  f.check(
      @"Cloud Volume", w->showClouds,
      @"Show simulated clouds with or without an overlay. Rain and cloud shadows remain visible.",
      ^(bool on) {
        w->showClouds = on;
      });
  auto choices = [NSMutableArray array];
  for (auto& item : overlays)
    [choices addObject:str(item.name)];
  f.choice(@"Overlay", choices, w->overlay,
           @"Color every cell by a measurement. Read its scale in the main window.", ^(int i) {
             w->overlay = i;
             w->minimum = overlays[i].low;
             w->maximum = overlays[i].high;
             p->dirty = true;
           });
  if (w->overlay == 10)
    f.note(@"Lift to the lifting condensation level (LCL) from each cell. Zero means saturated. "
           @"The scale ends at 4,000 m.",
           40);
  if (w->overlay)
    f.slider(@"Opacity (%)", w->opacity, 5, 100, 0,
             @"Lower the opacity to see deeper into the volume.", 100);
  if (w->overlay == 2) {
    f.slider(@"Arrows per side", s->windSamples, 4, 24, 0,
             @"Number of sampled wind vectors on each horizontal axis.");
    f.check(@"Single arrow layer", s->singleWindLayer, @"Inspect winds at one altitude.",
            ^(bool v) {
              s->singleWindLayer = v;
              p->dirty = true;
            });
    if (s->singleWindLayer)
      f.slider(@"Layer", s->windLayer, 0, s->grid.height - 1, 0,
               @"Layer 0 is centered 50 m above the floor. Each step adds 100 m.");
    f.check(@"Color arrows by direction", s->windColors,
            @"White means little movement on the convergence axis.", ^(bool v) {
              s->windColors = v;
            });
    f.note(w->convergenceZ ? @"Cyan points north and orange points south."
                           : @"Cyan points east and orange points west.",
           22);
  }
  f.showSliderHints = true;
  f.section(@"Clouds");
  f.slider(@"Extinction (m²/kg)", w->extinction, 1, 150, 1,
           @"Higher values make clouds look thicker and block more light for the same amount of "
           @"cloud water.");
}

void modelGuide(Form& f) {
  f.section(@"Scale and time");
  f.note(
      [NSString
          stringWithFormat:
              @"Cells are %d m on each side. One solver step advances %d simulated seconds. A 128 "
              @"× 128 × 64 grid spans 12.8 × 12.8 km and reaches 6.4 km above the grid floor.",
              CellMetres, StepSeconds],
      60);
  f.section(@"Air and pressure");
  f.note(@"Wind transports heat and moisture. Buoyancy lifts warmer air. The pressure solve "
         @"estimates a correction so that air flowing into a cell roughly balances air flowing out "
         @"(∇ · u ≈ 0). A second multigrid cycle can reduce the remaining imbalance.",
         82);
  f.section(@"Clouds and rain");
  f.note(@"Relative humidity = 100 × vapor content / saturation content. Rising air cools, "
         @"lowering the saturation threshold. Excess vapor condenses, releasing heat. Cloud "
         @"droplets can evaporate or become rain that falls toward the surface.",
         84);
  f.section(@"Model limits");
  f.note(@"This is an experimental local simulation. Horizontal boundaries wrap around. Terrain "
         @"and airflow are resolved at cell scale. Droplet growth and turbulence use "
         @"approximations. Presets start from idealized profiles and cannot predict real weather.",
         86);
}

void guide(Form& f) {
  f.section(@"Start a scene");
  f.note(@"Choose Scene → Scene Presets → 128 × 128 × 64 → Rain over Braided Delta and press ⌘P to "
         @"play. Use Scene → Choose Scene (⌘N) for custom pairings.",
         52);
  f.section(@"Explore the world");
  f.note(@"Drag to orbit and scroll to zoom. Press F in the main window to fly, then use WASD to "
         @"move and Q/E to descend or climb. Home returns to orbit.",
         55);
  f.section(@"See how clouds form");
  f.note(@"Open Display and Overlays (⌘7) and select Relative humidity. Look for air close to "
         @"100%, then switch to Vertical wind to find rising air.",
         56);
  f.section(@"Change the weather");
  f.note(@"Wind and physics update live. Humidity and temperature profiles apply on restart. Use "
         @"Simulation → Weather Presets to restart on the same terrain.",
         70);
  f.note(@"Hover over a control for details. Enter a precise value in the box beside a slider and "
         @"press Return.",
         40);
}
} // namespace

bool Toolbar::initialize(void* window) {
  auto ui = new Interface;
  interface_ = ui;
  auto main = (__bridge NSWindow*)window;
  ui->background = NSApp.activationPolicy == NSApplicationActivationPolicyAccessory;
  ui->legend = [[WeatherLegend alloc] initWithFrame:NSMakeRect(12, 12, 412, 68)];
  ui->legend.hidden = YES;
  ui->legend.accessibilityElement = YES;
  ui->legend.accessibilityRole = NSAccessibilityStaticTextRole;
  [main.contentView addSubview:ui->legend];
  MacMenu::install();
  ui->addTitleControls(main);
  return true;
}

Toolbar::~Toolbar() { delete static_cast<Interface*>(interface_); }

void Toolbar::frame(SimulationSettings& settings, OrbitCamera& camera) {
  auto ui = static_cast<Interface*>(interface_);
  auto s = &settings;
  auto cam = &camera;
  while (auto command = MacMenu::poll()) {
    auto action = command->action;
    switch (action) {
    case MacMenu::ScenePreset:
      ui->presetSize = command->index / std::size(MacMenu::scenes);
      ui->suggest(command->index % std::size(MacMenu::scenes) + 1);
      ui->applyScene(this, s);
      break;
    case MacMenu::WeatherPreset:
      ui->suggest(0);
      ui->terrain = Interface::Current;
      ui->preset = command->index;
      ui->applyScene(this, s);
      break;
    case MacMenu::LoadProfile:
    case MacMenu::SaveProfile:
    case MacMenu::ExportProfile:
    case MacMenu::RefreshProfiles:
      if (terrainAction == TerrainAction::None && MacMenu::profileAction(action, settings)) {
        if (action == MacMenu::LoadProfile)
          paused = true;
        ui->suggest(0);
        ui->preset = 0;
        ui->invalidate();
      }
      break;
    case MacMenu::Screenshot:
      exportScreenshot = true;
      break;
    case MacMenu::TogglePlay:
      paused = !paused;
      break;
    case MacMenu::Step:
      settings.stepOnce = paused;
      break;
    case MacMenu::Restart:
      settings.reset = true;
      break;
    case MacMenu::Load:
    case MacMenu::Save:
      if (terrainAction == TerrainAction::None)
        terrainAction = action == MacMenu::Load ? TerrainAction::Load : TerrainAction::Save;
      break;
    case MacMenu::Bounds:
      showBounds = !showBounds;
      break;
    case MacMenu::Grid:
      showGrid = !showGrid;
      break;
    case MacMenu::Fly:
      camera.toggleFree();
      break;
    case MacMenu::OrbitPivot:
      camera.setPivotPercent(command->index);
      break;
    case MacMenu::ResetCamera:
      camera.reset();
      break;
    default:
      ui->panels[action].open(action, ui->background);
    }
  }

  if (settings.reset) {
    history_.frames.clear();
    renderSnapshot_ = simulationSnapshot_ = {};
    steppedSinceRefresh_ = hasSimulationSample_ = false;
    if (ui->previousGrid != s->grid || ui->wasLoaded != s->weather.loadedTerrain) {
      ui->invalidate();
      ui->previousGrid = s->grid;
      ui->wasLoaded = s->weather.loadedTerrain;
    }
  }
  MacMenu::update(paused, showBounds, showGrid, camera.isFree(), camera.pivotPercent(),
                  terrainAction != TerrainAction::None, settings.reset, s->grid.height);
  ui->updateTitle(paused, int(settings.weather.time));
  int overlay = settings.activeOverlay();
  if (overlay != ui->legend.field) {
    auto& scale = overlays[overlay];
    ui->legend.accessibilityLabel = [NSString
        stringWithFormat:@"%s, %g to %g %s", scale.name, scale.low, scale.high, scale.units];
    ui->legend.field = overlay;
    ui->legend.hidden = !overlay;
    ui->legend.needsDisplay = YES;
  }
  showStats_ = ui->panels[MacMenu::Performance].window.visible;
  uint64_t now = clock_gettime_nsec_np(CLOCK_MONOTONIC);
  bool refresh = now - ui->lastUpdate > 150000000;
  if (refresh)
    ui->lastUpdate = now;

  for (int i = 0; i < MacMenu::PanelCount; ++i) {
    auto& panel = ui->panels[i];
    if (!panel.window.visible)
      continue;
    if (!panel.dirty) {
      if (refresh)
        panel.refresh();
      continue;
    }
    panel.dirty = false;
    auto scroll = panel.scroll;
    auto origin = scroll.contentView.bounds.origin;
    auto doc =
        [[WeatherDocument alloc] initWithFrame:NSMakeRect(0, 0, scroll.contentSize.width, 1)];
    doc.autoresizingMask = NSViewWidthSizable;
    panel.bindings = [NSMutableArray array];
    Form f(doc, panel.bindings);
    switch (i) {
    case MacMenu::Terrain:
      scenes(f, ui, this, s);
      break;
    case MacMenu::Wind:
      wind(f, ui, s);
      break;
    case MacMenu::Profiles:
      profiles(f, ui, s);
      break;
    case MacMenu::Physics:
      physics(f, s);
      break;
    case MacMenu::Display:
      display(f, ui, s);
      break;
    case MacMenu::Model:
      modelGuide(f);
      break;
    case MacMenu::Guide:
      guide(f);
      break;
    case MacMenu::Camera: {
      auto flight = f.check(@"Free flight", cam->isFree(),
                            @"Leave orbit and move through the simulation.", ^(bool v) {
                              if (v != cam->isFree())
                                cam->toggleFree();
                            });
      [f.updates addObject:^{
        flight.state = cam->isFree();
      }];
      f.note(@"Drag to orbit or look around. In free flight, use WASD to move and Q/E to descend "
             @"or climb. Scroll to zoom.",
             52);
      f.button(@"Reset Camera", @"Return to the original orbit. You can also press Home.", ^{
        cam->reset();
      });
      break;
    }
    case MacMenu::Playback: {
      auto clock = f.note(@"", 26);
      auto play = f.button(
          @"Play", @"Start or pause the simulation (⌘P).",
          ^{
            paused = !paused;
          },
          true);
      auto step = f.button(@"Step Forward", @"Advance by one solver step while paused (⌘.).", ^{
        s->stepOnce = paused;
      });
      [f.updates addObject:^{
        int t = int(s->weather.time);
        clock.stringValue = [NSString
            stringWithFormat:@"Elapsed time    %02d:%02d:%02d", t / 3600, t / 60 % 60, t % 60];
        play.title = paused ? @"Play" : @"Pause";
        step.enabled = paused;
      }];
      f.showSliderHints = true;
      f.slider(
          @"Steps per frame", s->stepsPerFrame, 1, 4, 0,
          @"Each step advances two simulated seconds. More steps per frame can reduce frame rate.");
      f.button(@"Restart", @"Reset the simulation on this terrain and apply starting profiles.", ^{
        s->reset = true;
      });
      break;
    }
    case MacMenu::Data: {
      auto grid = s->grid;
      f.section(@"Simulation grid");
      f.note([NSString stringWithFormat:@"%d × %d × %d cells  ·  %d m per cell  ·  %d s per "
                                        @"step\n%.1f km wide and %.1f km high",
                                        grid.width, grid.width, grid.height, CellMetres,
                                        StepSeconds, grid.width / 10., grid.height / 10.],
             45);
      f.check(@"Run diagnostics", s->diagnosticsEnabled,
              @"Sample the water budget, pressure residual and velocity divergence up to twice per "
              @"second.",
              ^(bool on) {
                s->diagnosticsEnabled = on;
              });
      f.note(@"Drift tracks changes in total water. Divergence measures local imbalance between "
             @"incoming and outgoing air.",
             50);
      auto data = f.note(@"", 190);
      [f.updates addObject:^{
        data.stringValue = s->diagnosticsEnabled
                               ? str(s->diagnostics)
                               : @"Enable diagnostics to see water balance and divergence. Drift "
                                 @"is measured from the first sample after a restart.";
      }];
      break;
    }
    case MacMenu::Performance:
      performancePanel(f);
      break;
    }
    [doc setFrameSize:NSMakeSize(doc.bounds.size.width, f.y + 16)];
    bool first = !scroll.documentView;
    scroll.documentView = doc;
    if (first)
      [panel.window
          setContentSize:NSMakeSize(panel.window.contentView.bounds.size.width,
                                    std::clamp(f.y + 16, 190.,
                                               (i == MacMenu::Profiles || i == MacMenu::Wind)
                                                   ? 760.
                                                   : 620.))];
    [scroll.contentView scrollToPoint:origin];
    panel.refresh();
  }
}
