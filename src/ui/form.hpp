#pragma once
#import <AppKit/AppKit.h>
#import <objc/runtime.h>
#include <algorithm>
#include <cmath>

@interface WeatherAction : NSObject
@property(copy) void (^callback)(id);
@end

@interface WeatherDocument : NSView
@end

inline NSString* str(const char* value) { return [NSString stringWithUTF8String:value]; }

inline void bindAction(NSControl* control, NSString* hint, void (^callback)(id)) {
  auto handler = [WeatherAction new];
  handler.callback = callback;
  objc_setAssociatedObject(control, @selector(perform:), handler,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  control.target = handler;
  control.action = @selector(perform:);
  control.toolTip = hint;
  control.accessibilityHelp = hint;
}

struct NativeForm {
  NSView* doc;
  NSMutableArray* updates;
  CGFloat y = 12;
  CGFloat width;
  bool showSliderHints = false;
  NativeForm(NSView* view, NSMutableArray* bindings)
      : doc(view), updates(bindings), width(view.bounds.size.width - 44) {}

  void place(NSView* v, CGFloat x, CGFloat w, CGFloat h,
             NSAutoresizingMaskOptions mask = NSViewWidthSizable) {
    v.frame = NSMakeRect(22 + x, y, w, h);
    v.autoresizingMask = mask;
    [doc addSubview:v];
  }

  NSTextField* label(NSString* title, CGFloat x = 0, CGFloat w = 156) {
    auto v = [NSTextField labelWithString:title];
    place(v, x, w, 19, NSViewMaxXMargin);
    return v;
  }

  void section(NSString* title) {
    if (y > 12) {
      y += 7;
      auto line = [NSBox new];
      line.boxType = NSBoxSeparator;
      place(line, 0, width, 1);
      y += 15;
    }
    y += 5;
    label(title, 0, width).font = [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold];
    y += 26;
  }

  NSTextField* note(NSString* text, CGFloat height = 36) {
    auto v = [NSTextField wrappingLabelWithString:text];
    v.textColor = NSColor.secondaryLabelColor;
    v.font = [NSFont systemFontOfSize:12];
    place(v, 0, width, height);
    y += height + 6;
    return v;
  }

  NSButton* button(NSString* title, NSString* hint, void (^fn)(void), bool primary = false) {
    auto b = [NSButton buttonWithTitle:title target:nil action:nil];
    bindAction(b, hint, ^(id) {
      fn();
    });
    if (primary)
      b.keyEquivalent = @"\r";
    place(b, -5, width + 10, 32);
    y += 36;
    return b;
  }

  NSButton* check(NSString* title, bool state, NSString* hint, void (^fn)(bool)) {
    auto b = [NSButton checkboxWithTitle:title target:nil action:nil];
    b.state = state;
    bindAction(b, hint, ^(NSButton* sender) {
      fn(sender.state == NSControlStateValueOn);
    });
    place(b, -2, width, 21);
    y += 29;
    return b;
  }

  NSPopUpButton* choice(NSString* title, NSArray* names, int selected, NSString* hint,
                        void (^fn)(int)) {
    label(title);
    auto b = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [b addItemsWithTitles:names];
    [b selectItemAtIndex:selected];
    b.accessibilityLabel = title;
    bindAction(b, hint, ^(NSPopUpButton* sender) {
      fn(int(sender.indexOfSelectedItem));
    });
    y -= 5;
    place(b, 152, width - 148, 28);
    y += 38;
    return b;
  }

  NSSegmentedControl* tabs(NSArray* names, int selected, NSString* hint, void (^fn)(int)) {
    auto v = [NSSegmentedControl segmentedControlWithLabels:names
                                               trackingMode:NSSegmentSwitchTrackingSelectOne
                                                     target:nil
                                                     action:nil];
    v.selectedSegment = selected;
    v.segmentDistribution = NSSegmentDistributionFillEqually;
    bindAction(v, hint, ^(NSSegmentedControl* sender) {
      fn(int(sender.selectedSegment));
    });
    place(v, -2, width + 4, 26);
    y += 36;
    return v;
  }

  void number(NSString* title, double low, double high, int decimals, NSString* hint,
              double (^get)(void), void (^set)(double), bool logarithmic = false) {
    label(title).toolTip = hint;
    numberControl(title, low, high, decimals, hint, get, set, 157, width - 157, 74, logarithmic);
    y += 32;
  }

  void numberControl(NSString* title, double low, double high, int decimals, NSString* hint,
                     double (^get)(void), void (^set)(double), CGFloat x, CGFloat span,
                     CGFloat fieldWidth, bool logarithmic = false, bool fixed = false) {
    auto slider = [NSSlider sliderWithValue:0 minValue:0 maxValue:1 target:nil action:nil];
    auto field = [NSTextField textFieldWithString:@""];
    auto format = [NSNumberFormatter new];
    format.numberStyle = NSNumberFormatterDecimalStyle;
    format.minimum = @(low);
    format.maximum = @(high);
    format.maximumFractionDigits = decimals;
    format.minimumFractionDigits = decimals;
    format.allowsFloats = decimals > 0;
    format.usesGroupingSeparator = NO;
    field.formatter = format;
    field.alignment = NSTextAlignmentRight;
    field.accessibilityLabel = slider.accessibilityLabel = title;
    field.cell.sendsActionOnEndEditing = YES;
    __weak NSSlider* track = slider;
    __weak NSTextField* input = field;
    void (^sync)(void) = ^{
      double v = std::clamp(get(), low, high);
      track.doubleValue =
          logarithmic ? std::log(v / low) / std::log(high / low) : (v - low) / (high - low);
      track.accessibilityValueDescription = [format stringFromNumber:@(v)];
      if (!input.currentEditor)
        input.doubleValue = v;
    };
    bindAction(slider, hint, ^(NSSlider* sender) {
      double v = logarithmic ? low * std::pow(high / low, sender.doubleValue)
                             : low + sender.doubleValue * (high - low);
      double scale = std::pow(10., decimals);
      set(std::round(v * scale) / scale);
      sync();
    });
    bindAction(field, hint, ^(NSTextField* sender) {
      set(std::clamp(sender.doubleValue, low, high));
      sync();
    });
    [updates addObject:sync];
    sync();
    if (span > fieldWidth)
      place(slider, x, span - fieldWidth - 10, 19, fixed ? NSViewMaxXMargin : NSViewWidthSizable);
    y -= 2;
    place(field, x + span - fieldWidth, fieldWidth, 23,
          fixed ? NSViewMaxXMargin : NSViewMinXMargin);
    y += 2;
  }

  template <typename T>
  void slider(NSString* title, T& value, double low, double high, int decimals, NSString* hint,
              double scale = 1, bool log = false) {
    T* ptr = &value;
    number(
        title, low, high, decimals, hint,
        ^{
          return *ptr * scale;
        },
        ^(double v) {
          *ptr = T(v / scale);
        },
        log);
    if (showSliderHints)
      note(hint, 34);
  }
};
