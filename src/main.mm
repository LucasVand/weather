#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
#include "app/application.hpp"
#include <string_view>
#include "ui/app_icon.hpp"

@interface WeatherView : NSView <NSWindowDelegate>
@property(nonatomic) Application* app;
@end

@implementation WeatherView
- (BOOL)acceptsFirstResponder {
  return YES;
}
- (void)resizeDrawable {
  auto layer = (CAMetalLayer*)self.layer;
  layer.contentsScale = self.window.backingScaleFactor;
  layer.drawableSize = [self convertSizeToBacking:self.bounds.size];
}
- (void)windowDidChangeBackingProperties:(NSNotification*)note {
  [self resizeDrawable];
}
- (void)windowDidResize:(NSNotification*)note {
  [self resizeDrawable];
}
- (void)windowDidResignKey:(NSNotification*)note {
  if (_app)
    _app->clearKeys();
}
- (void)windowWillClose:(NSNotification*)note {
  [NSApp stop:nil];
  [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                      location:NSZeroPoint
                                 modifierFlags:0
                                     timestamp:0
                                  windowNumber:0
                                       context:nil
                                       subtype:0
                                         data1:0
                                         data2:0]
           atStart:NO];
}
- (void)mouseDragged:(NSEvent*)event {
  _app->orbit(event.deltaX, event.deltaY);
}
- (void)scrollWheel:(NSEvent*)event {
  const float direction = event.directionInvertedFromDevice ? -1.f : 1.f;
  if (event.hasPreciseScrollingDeltas)
    _app->scrollTrackpad(direction * event.scrollingDeltaY);
  else
    _app->zoom(direction * event.deltaY);
}
- (void)sendKey:(NSEvent*)event down:(BOOL)down {
  NSString* chars = event.charactersIgnoringModifiers.lowercaseString;
  if (!chars.length ||
      (down && (event.isARepeat || (event.modifierFlags & NSEventModifierFlagCommand))))
    return;
  unichar key = [chars characterAtIndex:0];
  if (key == NSHomeFunctionKey)
    key = 'h';
  if (key == NSRightArrowFunctionKey)
    key = 'n';
  if (key < 128)
    _app->key(char(key), down);
}
- (void)keyDown:(NSEvent*)event {
  [self sendKey:event down:YES];
}
- (void)keyUp:(NSEvent*)event {
  [self sendKey:event down:NO];
}
@end

int main(int argc, char** argv) {
  @autoreleasepool {
    bool noFocus = false, singleFrame = false;
    for (int i = 1; i < argc; ++i) {
      noFocus |= std::string_view(argv[i]) == "--no-focus";
      singleFrame |= std::string_view(argv[i]) == "--single-frame";
    }
    NSProcessInfo.processInfo.processName = @"Weather";
    [NSApplication sharedApplication];
    NSApp.applicationIconImage = weatherIcon();
    NSWindow.allowsAutomaticWindowTabbing = NO;
    [NSApp setActivationPolicy:noFocus ? NSApplicationActivationPolicyAccessory
                                       : NSApplicationActivationPolicyRegular];
    auto window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 960, 540)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                            NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    window.title = @"Default terrain";
    window.releasedWhenClosed = NO;
    window.contentMinSize = NSMakeSize(440, 280);
    [window center];
    auto view = [[WeatherView alloc] initWithFrame:window.contentView.bounds];
    // Host the native legend beside the Metal view, outside its drawable layer.
    window.contentView.wantsLayer = YES;
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [window.contentView addSubview:view];
    window.delegate = view;
    auto layer = [CAMetalLayer layer];
    view.layer = layer;
    view.wantsLayer = YES;
    [view resizeDrawable];
    Application app((__bridge void*)window);
    view.app = &app;
    auto reportFailure = [&](NSString* title, NSString* message) {
      std::fprintf(stderr, "%s: %s\n", title.UTF8String, message.UTF8String);
      if (!noFocus && !singleFrame) {
        auto alert = [NSAlert new];
        alert.alertStyle = NSAlertStyleCritical;
        alert.messageText = title;
        alert.informativeText = message;
        [alert addButtonWithTitle:@"Quit"];
        [alert runModal];
      }
      return 1;
    };
    if (!app.initialize(static_cast<CA::MetalLayer*>((__bridge void*)layer)))
      return reportFailure(@"Weather could not start", @(app.error().c_str()));
    [NSApp finishLaunching];
    [window makeFirstResponder:view];
    if (noFocus) {
      [window orderBack:nil];
    } else {
      [window makeKeyAndOrderFront:nil];
      [NSApp activateIgnoringOtherApps:YES];
    }
    if (singleFrame)
      return app.tick(true) ? 0 : 1;

    __block int status = 0;
    auto timer = [NSTimer scheduledTimerWithTimeInterval:1.0 / 120
                                                 repeats:YES
                                                   block:^(NSTimer*) {
                                                     @autoreleasepool {
                                                       if (!view.app->tick(false)) {
                                                         status = 1;
                                                         [NSApp stop:nil];
                                                       }
                                                     }
                                                   }];
    [NSApp run];
    [timer invalidate];
    window.delegate = nil;
    view.app = nullptr;
    if (status)
      return reportFailure(@"Weather could not render the scene",
                           @"The GPU could not prepare or draw this frame. Try a smaller grid or "
                           @"window and check the terminal for Metal errors.");
    return 0;
  }
}
