#pragma once
#import <AppKit/AppKit.h>

// Draw at the requested backing scale, including the small Dock representation.
inline NSImage* weatherIcon() {
  return [NSImage
       imageWithSize:NSMakeSize(512, 512)
             flipped:NO
      drawingHandler:^BOOL(NSRect rect) {
        auto background = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(rect, 26, 26)
                                                          xRadius:106
                                                          yRadius:106];
        auto sky = [[NSGradient alloc]
            initWithStartingColor:[NSColor colorWithSRGBRed:0.07 green:0.18 blue:0.48 alpha:1]
                      endingColor:[NSColor colorWithSRGBRed:0.13 green:0.77 blue:0.97 alpha:1]];
        [sky drawInBezierPath:background angle:70];
        [[NSColor colorWithSRGBRed:1 green:0.79 blue:0.24 alpha:1] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(253, 248, 166, 166)] fill];
        auto cloud = [NSBezierPath bezierPath];
        cloud.windingRule = NSWindingRuleNonZero;
        [cloud appendBezierPathWithRoundedRect:NSMakeRect(82, 162, 347, 132) xRadius:66 yRadius:66];
        [cloud appendBezierPathWithOvalInRect:NSMakeRect(145, 176, 190, 190)];
        [cloud appendBezierPathWithOvalInRect:NSMakeRect(270, 163, 151, 151)];
        auto mist = [[NSGradient alloc]
            initWithStartingColor:[NSColor colorWithSRGBRed:0.76 green:0.91 blue:1 alpha:1]
                      endingColor:NSColor.whiteColor];
        [mist drawInBezierPath:cloud angle:90];
        [NSColor.whiteColor setStroke];
        auto rain = [NSBezierPath bezierPath];
        rain.lineWidth = 18;
        rain.lineCapStyle = NSLineCapStyleRound;
        for (int x = 195; x <= 335; x += 70) {
          [rain moveToPoint:NSMakePoint(x, 130)];
          [rain lineToPoint:NSMakePoint(x - 19, 94)];
        }
        [rain stroke];
        return YES;
      }];
}
