#include "ui/profile_editor.hpp"
#include "ui/form.hpp"
#include "simulation/condensation.h"
#include "simulation/simulation_settings.hpp"

namespace {
constexpr CGFloat bottom = 25;
constexpr CGFloat left = 52;
constexpr CGFloat gap = 28;

struct Plot {
  NSRect rect;
  double low, high;
  int levels;

  CGFloat x(double value) const {
    return NSMinX(rect) + rect.size.width * std::clamp((value - low) / (high - low), 0., 1.);
  }
  CGFloat y(double km) const { return bottom + km * rect.size.height / levels; }
  double value(CGFloat x) const {
    return low + (high - low) * std::clamp((x - NSMinX(rect)) / rect.size.width, 0., 1.);
  }
};

void text(NSString* label, CGFloat x, CGFloat y, NSColor* color) {
  auto attrs = @{
    NSFontAttributeName : [NSFont systemFontOfSize:11 weight:NSFontWeightMedium],
    NSForegroundColorAttributeName : color
  };
  [label drawAtPoint:NSMakePoint(x - [label sizeWithAttributes:attrs].width / 2, y - 7)
      withAttributes:attrs];
}

void line(NSPoint a, NSPoint b, NSColor* color) {
  [color setStroke];
  [NSBezierPath strokeLineFromPoint:a toPoint:b];
}

float logVapour(float temperature, float rh) {
  return Condensation::saturationLog(temperature) + std::log(rh * 0.01f);
}
} // namespace

@interface WeatherProfileChart : NSView
@property SimulationSettings* settings;
@property int levels;
@property int selected;
@property BOOL editingHumidity;
@end

@implementation WeatherProfileChart
- (Plot)plot:(BOOL)humidity {
  CGFloat width = (self.bounds.size.width - left - gap - 16) / 2;
  CGFloat x = humidity ? left + width + gap : left;
  return {NSMakeRect(x, bottom, width, self.bounds.size.height - bottom - 31), humidity ? 0. : -80.,
          humidity ? 100. : 45., self.levels};
}

- (float)lift {
  auto& s = *self.settings;
  float t = s.startingTemperature[self.selected];
  float rh = s.weather.humidity[self.selected];
  if (rh <= 0)
    return INFINITY;
  return Condensation::liftMetres(t, logVapour(t, rh));
}

- (void)drawRect:(NSRect)dirty {
  auto temp = [self plot:NO], humidity = [self plot:YES];
  auto& s = *self.settings;
  auto red = NSColor.systemRedColor, blue = NSColor.systemBlueColor;
  auto green = NSColor.systemTealColor, label = NSColor.secondaryLabelColor;
  auto purple = NSColor.systemPurpleColor;
  for (auto plot : {temp, humidity}) {
    [NSColor.controlBackgroundColor setFill];
    NSRectFill(plot.rect);
    int ticks = plot.low < 0 ? 5 : 4;
    for (int i = 0; i <= ticks; ++i) {
      double v = plot.low + i * (plot.high - plot.low) / ticks;
      line({plot.x(v), bottom}, {plot.x(v), NSMaxY(plot.rect)}, NSColor.separatorColor);
      text([NSString stringWithFormat:@"%.0f", v], plot.x(v), 11, label);
    }
  }
  CGFloat titleY = NSMaxY(temp.rect) + 17;
  text(@"Temp °C", NSMinX(temp.rect) + 26, titleY, red);
  text(@"Dew point °C", NSMaxX(temp.rect) - 38, titleY, green);
  text(@"Humidity %", NSMidX(humidity.rect), titleY, blue);
  auto gridLine = [&](CGFloat y, NSColor* color) {
    for (auto plot : {temp, humidity})
      line({NSMinX(plot.rect), y}, {NSMaxX(plot.rect), y}, color);
  };
  for (int i = 0; i <= self.levels; ++i) {
    CGFloat y = temp.y(i);
    text([NSString stringWithFormat:@"%d km", i], 23, y,
         i == self.selected ? NSColor.labelColor : label);
    gridLine(y, i == self.selected ? NSColor.labelColor : NSColor.separatorColor);
  }
  float lcl = self.selected + self.lift / 1000;
  if (lcl <= s.grid.height / float(CellsPerKm)) {
    [NSGraphicsContext saveGraphicsState];
    CGFloat dash[] = {5, 3};
    auto path = [NSBezierPath bezierPath];
    [path setLineDash:dash count:2 phase:0];
    [path moveToPoint:{NSMinX(temp.rect), temp.y(lcl)}];
    [path lineToPoint:{NSMaxX(humidity.rect), temp.y(lcl)}];
    [purple setStroke];
    path.lineWidth = 2;
    [path stroke];
    [NSGraphicsContext restoreGraphicsState];
  }
  auto curve = [&](Plot plot, NSColor* color, bool dew, bool rh) {
    auto path = [NSBezierPath bezierPath];
    bool connected = false;
    for (int i = 0; i <= self.levels; ++i) {
      float t = s.startingTemperature[i], h = s.weather.humidity[i];
      if (dew && !h) {
        connected = false;
        continue;
      }
      float v = dew ? Condensation::dewPoint(logVapour(t, h)) : rh ? h : t;
      NSPoint pt = {plot.x(v), plot.y(i)};
      if (connected)
        [path lineToPoint:pt];
      else
        [path moveToPoint:pt];
      connected = true;
      if (!dew) {
        CGFloat r = i == self.selected ? 5 : 3;
        [color setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(pt.x - r, pt.y - r, r * 2, r * 2)] fill];
      }
    }
    if (dew) {
      CGFloat dash[] = {3, 2};
      [path setLineDash:dash count:2 phase:0];
    }
    [color setStroke];
    path.lineWidth = 2;
    [path stroke];
  };
  curve(temp, green, true, false);
  curve(temp, red, false, false);
  curve(humidity, blue, false, true);
}

- (void)mouseDown:(NSEvent*)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  auto temp = [self plot:NO];
  self.editingHumidity = point.x > NSMaxX(temp.rect) + gap / 2;
  self.selected = std::clamp(
      int(std::round((point.y - bottom) * self.levels / temp.rect.size.height)), 0, self.levels);
  self.needsDisplay = YES;
}

- (void)mouseDragged:(NSEvent*)event {
  auto point = [self convertPoint:event.locationInWindow fromView:nil];
  auto plot = [self plot:self.editingHumidity];
  auto& s = *self.settings;
  float& v = self.editingHumidity ? s.weather.humidity[self.selected]
                                  : s.startingTemperature[self.selected];
  v = std::round(plot.value(point.x) * 10) / 10;
  self.needsDisplay = YES;
}
@end

void profileEditor(NativeForm& f, SimulationSettings& settings) {
  auto chart = [WeatherProfileChart new];
  auto* s = &settings;
  chart.settings = s;
  chart.levels = (s->grid.height + CellsPerKm - 1) / CellsPerKm;
  f.place(chart, 0, f.width, 288);
  f.y += 294;
  auto names = [NSMutableArray array];
  for (int i = 0; i <= chart.levels; ++i)
    [names addObject:[NSString stringWithFormat:@"%d km", i]];
  auto level = f.choice(@"Parcel altitude", names, 0,
                        @"Select a starting height above the grid floor.", ^(int i) {
                          chart.selected = i;
                          chart.needsDisplay = YES;
                        });
  f.number(
      @"Temperature (°C)", -80, 45, 1, @"Starting air temperature at the selected height.",
      ^double {
        return s->startingTemperature[chart.selected];
      },
      ^(double v) {
        s->startingTemperature[chart.selected] = v;
        chart.needsDisplay = YES;
      });
  f.number(
      @"Humidity (%)", 0, 100, 1, @"Starting relative humidity at the selected height.",
      ^double {
        return s->weather.humidity[chart.selected];
      },
      ^(double v) {
        s->weather.humidity[chart.selected] = v;
        chart.needsDisplay = YES;
      });
  auto info = f.note(@"", 40);
  info.textColor = NSColor.systemPurpleColor;
  [f.updates addObject:^{
    int i = chart.selected;
    if (level.indexOfSelectedItem != i)
      [level selectItemAtIndex:i];
    float rh = s->weather.humidity[i];
    float lift = chart.lift;
    float base = i * 1000 + lift;
    if (i * CellsPerKm > s->grid.height)
      info.stringValue =
          @"Above the grid. This endpoint sets the slope of the last partial kilometre.";
    else if (!rh)
      info.stringValue = @"Dry air has no finite dew point or lifting condensation level.";
    else {
      float dew = Condensation::dewPoint(logVapour(s->startingTemperature[i], rh));
      info.stringValue = [NSString
          stringWithFormat:
              @"Dew point %.1f °C    ·    Lift %.0f m\nEstimated LCL %.0f m above grid floor%@",
              dew, lift, base, base > s->grid.height * CellMetres ? @" (above grid)" : @""];
    }
  }];
}
