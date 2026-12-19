#pragma once

// Shared by Metal and AppKit. The middle stop is halfway through the range.
struct OverlayColor {
  float r, g, b;
};

inline OverlayColor overlayStop(int index) {
  if (index == 0)
    return {0.06f, 0.26f, 0.90f};
  if (index == 1)
    return {0.97f, 0.97f, 0.97f};
  return {0.95f, 0.12f, 0.04f};
}
