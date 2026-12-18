#pragma once

struct SDL_Window;

struct SimulationSettings {
  int stepsPerFrame = 1;
  float pulseAmplitude = 0.10f;
  float pressureGain = 12;
  bool openSettings = false;
  bool reset = true;
  bool stepOnce = false;
};

// Settings must outlive the native toolbar.
void installToolbar(SDL_Window* window, SimulationSettings& settings);
struct Performance;
void updatePerformance(const Performance& perf, double fps, double stepsPerSecond, double peakMs);
bool playbackPaused();
void togglePlayback();
bool gridVisible();
