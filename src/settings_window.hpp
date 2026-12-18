#pragma once
#include "toolbar.hpp"
#include <SDL3/SDL.h>

class SettingsWindow {
public:
  void show();
  bool handle(const SDL_Event& event);
  void draw(SimulationSettings& settings);
  ~SettingsWindow();

private:
  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  bool visible_ = false;
};
