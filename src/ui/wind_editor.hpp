#pragma once
#include "ui/form.hpp"
#include "simulation/simulation_settings.hpp"

inline void windEditor(NativeForm& f, SimulationSettings* s) {
  auto& profile = s->wind;
  auto names = [NSMutableArray arrayWithObject:@"Custom"];
  for (const auto& preset : WindPresets::choices)
    [names addObject:str(preset.name)];
  auto menu = f.choice(@"Wind profile", names, 0,
                       @"Replace only the four wind rows. The terrain, clouds and rising air "
                       @"settings stay in place.",
                       ^(int i) {
                         if (i)
                           s->wind = WindPresets::choices[i - 1].profile(s->grid);
                       });
  [menu itemAtIndex:0].enabled = NO;
  menu.autoenablesItems = NO;
  [f.updates addObject:^{
    int selected = 0;
    for (int i = 0; i < int(std::size(WindPresets::choices)); ++i)
      if (s->wind == WindPresets::choices[i].profile(s->grid))
        selected = i + 1;
    [menu selectItemAtIndex:selected];
  }];

  f.note(@"Heights are metres above the grid floor. Wind blends between rows and stays steady "
         @"above the highest row. Changes take a few simulated minutes to settle.",
         38);
  f.label(@"Height (m)", 0, 90);
  f.label(@"Speed (m/s)", 100, 150);
  f.label(@"Wind from (°)", 306, 150);
  f.y += 28;
  for (int i = 0; i < 4; ++i) {
    auto level = &profile.levels[i];
    if (i == 0) {
      f.label(@"0  ·  Base", 0, 85).toolTip = @"The bottom of the grid stays at zero metres.";
    } else {
      f.numberControl(
          [NSString stringWithFormat:@"Level %d height in metres", i + 1], 100,
          s->grid.height * CellMetres, 0,
          @"Enter a height above the grid floor. Rows stay at least one 100 m cell apart.",
          ^{
            return double(level->metres);
          },
          ^(double v) {
            s->wind.setHeight(i, int(v), s->grid);
          },
          0, 74, 74, false, true);
    }
    f.numberControl(
        [NSString stringWithFormat:@"Level %d speed in metres per second", i + 1], 0, 35, 1,
        @"Target speed at this height. Terrain, drag and rising air can change the actual speed.",
        ^{
          return double(level->speed);
        },
        ^(double v) {
          level->speed = float(v);
        },
        100, 181, 54, false, true);
    f.numberControl(
        [NSString stringWithFormat:@"Level %d wind from in degrees", i + 1], 0, 360, 0,
        @"Direction the air comes from. A west wind (270°) blows east.",
        ^{
          return double(level->from);
        },
        ^(double v) {
          level->from = float(v);
        },
        306, 177, 48, false, true);
    auto compass = f.label(@"", 493, 62);
    compass.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    [f.updates addObject:^{
      static NSString* const directions[] = {@"N", @"NE", @"E", @"SE", @"S", @"SW", @"W", @"NW"};
      compass.stringValue =
          level->speed == 0 ? @"Calm" : directions[int(std::round(level->from / 45)) % 8];
    }];
    f.y += 34;
  }
  f.note(@"Wind from 270° (west) blows east. North is 0°, east 90° and south 180°. Opposite winds "
         @"can leave a calm layer between them.",
         38);
}
