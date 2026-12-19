#include "app/application.hpp"

bool Application::handleInput(float seconds) {
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (controls_.handle(event) || toolbar_.handle(event))
      continue;
    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
      return false;
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
      if (event.key.key == SDLK_F)
        camera_.toggleFree();
      if (event.key.key == SDLK_HOME)
        camera_ = OrbitCamera(world_.center(), world_.radius());
      if (event.key.key == SDLK_SPACE)
        toolbar_.paused = !toolbar_.paused;
      if (event.key.key == SDLK_R)
        settings_.reset = true;
      if (event.key.key == SDLK_N || event.key.key == SDLK_RIGHT)
        settings_.stepOnce = true;
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK))
      camera_.orbit(event.motion.xrel, event.motion.yrel);
    if (event.type == SDL_EVENT_MOUSE_WHEEL)
      camera_.zoom(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y
                                                                   : event.wheel.y);
  }
  if (SDL_GetKeyboardFocus() == window_) {
    const bool* keys = SDL_GetKeyboardState(nullptr);
    float travel = 8.0f * std::min(0.1f, seconds);
    camera_.fly(travel * (keys[SDL_SCANCODE_W] - keys[SDL_SCANCODE_S]),
                travel * (keys[SDL_SCANCODE_D] - keys[SDL_SCANCODE_A]),
                travel * (keys[SDL_SCANCODE_E] - keys[SDL_SCANCODE_Q]));
  }
  return true;
}
