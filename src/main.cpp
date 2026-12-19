#include "app/application.hpp"
#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
  auto pool = NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
  bool noFocus = false, singleFrame = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--no-focus")
      noFocus = true;
    else if (arg == "--single-frame")
      singleFrame = true;
  }
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, noFocus ? "1" : "0");
  if (noFocus)
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "%s\n", SDL_GetError());
    return 1;
  }
  auto window = SDL_CreateWindow(
      "Weather", 960, 540, SDL_WINDOW_METAL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (noFocus)
    SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
  auto view = window ? SDL_Metal_CreateView(window) : nullptr;
  int status = 1;
  if (view) {
    if (!noFocus && !SDL_RaiseWindow(window))
      SDL_Log("Could not raise simulation window: %s", SDL_GetError());
    {
      Application app(window);
      if (app.initialize(view))
        status = app.run(singleFrame);
    }
    SDL_Metal_DestroyView(view);
  } else {
    std::fprintf(stderr, "%s\n", SDL_GetError());
  }
  if (window)
    SDL_DestroyWindow(window);
  SDL_Quit();
  return status;
}
