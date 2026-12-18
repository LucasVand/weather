#import <AppKit/AppKit.h>
#include "toolbar.hpp"
#include "performance.hpp"
#include <SDL3/SDL.h>

@interface WeatherToolbar : NSObject {
@public
  SimulationSettings* settings;
}
@property(nonatomic, strong) NSButton* playback;
@property(nonatomic) BOOL paused;
@property(nonatomic) BOOL showGrid;
@property(nonatomic, strong) NSPanel* panel;
@property(nonatomic, strong) NSTextField* stats;
@end

static WeatherToolbar* toolbar;

@implementation WeatherToolbar
- (void)playPause:(id)sender { togglePlayback(); }
- (void)openSettings:(id)sender { settings->openSettings = true; }

- (void)toggleGrid:(NSMenuItem*)sender {
  self.showGrid = !self.showGrid;
}

- (void)openViewMenu:(NSButton*)sender {
  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"View"];
  NSMenuItem* grid = [menu addItemWithTitle:@"Grid Cell Wireframe"
                                    action:@selector(toggleGrid:) keyEquivalent:@""];
  grid.target = self;
  grid.state = self.showGrid ? NSControlStateValueOn : NSControlStateValueOff;
  CGFloat bottom = sender.isFlipped ? NSMaxY(sender.bounds) : NSMinY(sender.bounds);
  [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, bottom) inView:sender];
}

- (void)openPerformance:(NSButton*)sender {
  if (!self.panel) {
    self.panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 366, 310)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                  NSWindowStyleMaskUtilityWindow
        backing:NSBackingStoreBuffered defer:NO];
    self.panel.title = @"Performance";
    self.panel.releasedWhenClosed = NO;
    self.stats = [NSTextField labelWithString:@"Measuring performance…"];
    self.stats.font = [NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular];
    self.stats.frame = NSMakeRect(18, 12, 330, 278);
    self.stats.maximumNumberOfLines = 0;
    [self.panel.contentView addSubview:self.stats];
    NSRect frame = sender.window.frame;
    [self.panel setFrameTopLeftPoint:NSMakePoint(NSMaxX(frame) - 382, NSMaxY(frame) - 50)];
  }
  [self.panel orderFront:nil];
}
@end

bool gridVisible() { return toolbar.showGrid; }

bool playbackPaused() { return toolbar.paused; }

void togglePlayback() {
  toolbar.paused = !toolbar.paused;
  toolbar.playback.title = toolbar.paused ? @"Play" : @"Pause";
}

static NSString* milliseconds(const Timing& timing) {
  if (!timing.samples) return @"         —";
  return [NSString stringWithFormat:@"%7.3f ms", timing.mean()];
}

void updatePerformance(const Performance& perf, double fps, double stepsPerSecond, double peakMs) {
  if (!toolbar.panel.visible) return;
  Timing solverFrame{perf.solver.totalMs, perf.solverFrames};
  toolbar.stats.stringValue = [NSString stringWithFormat:
      @"%@   ·   %.1f FPS   ·   %.1f steps/s\n\n"
       "Frame average              %7.3f ms\n"
       "Longest frame              %7.3f ms\n\n"
       "GPU   /   averages\n"
       "Draw and present           %@\n"
       "Air per active frame       %@\n"
       "Air per solver step        %@\n\n"
       "CPU   /   averages\n"
       "Input and settings         %@\n"
       "Wait for drawable          %@\n"
       "Encode and submit          %@",
       toolbar.paused ? @"Paused" : @"Running", fps, stepsPerSecond,
       1000.0 / fps, peakMs, milliseconds(perf.draw), milliseconds(solverFrame),
       milliseconds(perf.solver),
       milliseconds(perf.events), milliseconds(perf.drawable), milliseconds(perf.encode)];
}

void installToolbar(SDL_Window* window, SimulationSettings& settings) {
  toolbar = [WeatherToolbar new];
  toolbar->settings = &settings;
  NSWindow* native = (__bridge NSWindow*)SDL_GetPointerProperty(
      SDL_GetWindowProperties(window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
  auto addButton = [native](NSString* title, SEL action) {
    NSButton* button = [NSButton buttonWithTitle:title target:toolbar action:action];
    button.bezelStyle = NSBezelStyleAccessoryBarAction;
    [button sizeToFit];
    NSTitlebarAccessoryViewController* accessory = [NSTitlebarAccessoryViewController new];
    accessory.view = button;
    accessory.layoutAttribute = NSLayoutAttributeRight;
    [native addTitlebarAccessoryViewController:accessory];
    return button;
  };
  toolbar.playback = addButton(@"Pause", @selector(playPause:));
  toolbar.paused = YES;
  toolbar.playback.title = @"Play";
  addButton(@"View", @selector(openViewMenu:));
  addButton(@"Settings…", @selector(openSettings:));
  addButton(@"Performance", @selector(openPerformance:));
}
