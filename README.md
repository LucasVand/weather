# Weather

A macOS weather simulation built with C++20, SDL3, Metal-cpp and Dear ImGui. The default world has 128 × 128 horizontal cells and 64 vertical layers. Each cell spans 100 m and a solver step advances two simulated seconds.

## Build and run

Use CMake 3.24 or newer, SDL3 and an Xcode installation with the Metal compiler available through `xcrun`. CMake fetches Metal-cpp and Dear ImGui during configuration.

Build both configurations side by side. Use Release for profiling and Debug for stepping through C++ and Metal shaders.

```sh
cmake --preset release && cmake --build --preset release -j 4
cmake --preset debug && cmake --build --preset debug -j 4
```

Run `./build/release/weather` or `./build/debug/weather`. Debug disables optimization, generates matching `.dSYM` bundles beside the executables and embeds shader sources in the Metal library.

Use `--no-focus` to open the window without taking keyboard focus. For a single test frame, run `./build/release/weather --no-focus --single-frame`.

The app starts paused. Press Space to play or pause, Right Arrow to step and R to reset. Drag to orbit, scroll to zoom and press Home to reset the camera. F toggles free flight with WASD and Q/E.

Each build directory contains a clangd `compile_commands.json` and the precompiled `sky.metallib`. Run `ctest --preset release` or `ctest --preset debug` for the solver regression suite and a one-frame render. The tests require Metal and the render test opens a window.

## Terrain files

Use **Terrain → Save terrain…** in weather mode to write a gzip-compressed `.gz` file using macOS zlib. **Load terrain…** opens a map, restarts weather and pauses. Reset keeps the loaded map. **Restore generated terrain** returns to the procedural world.

Files store one material ID per cell, including full water cells. Loaded water cells start full. Partial water levels, weather fields, time and settings are excluded. The file must match the current grid dimensions and contain both air and solid ground.

## Where to make changes

| Area | Starting point |
| --- | --- |
| Window lifetime and startup | [main.cpp](src/main.cpp) |
| Frame loop, simulation scheduling, reset and presentation | [Application](src/app/application.cpp) and [input](src/app/input.cpp) |
| Defaults and simulation modes | [SimulationSettings](src/simulation/simulation_settings.hpp) |
| Shared grid dimensions, uniforms and compute buffer slots | [weather_parameters.h](src/simulation/weather_parameters.h) |
| GPU resources and diagnostics | [Atmosphere](src/simulation/atmosphere.cpp) |
| Physics dispatch order | [weather_step.cpp](src/simulation/weather_step.cpp) and [simulation shaders](shaders/simulation/) |
| World generation and materials | [shared shaders](shaders/shared/) |
| Camera, terrain mesh and frame composition | [renderer.cpp](src/rendering/renderer.cpp) and [rendering shaders](shaders/rendering/) |
| Water hit collection and indirect shading | [LakeRayQueue](src/rendering/lake_ray_queue.cpp) and [lake rays](shaders/rendering/lake_rays.metal) |
| Optional pressure pulse | [AirSimulation](src/simulation/air_simulation.cpp) |
| Controls, overlays and timing tables | [UI](src/ui/) |
| Metal capture labels and timing | [metal_labels.hpp](src/gpu/metal_labels.hpp) and [performance.cpp](src/gpu/performance.cpp) |

See the [project audit](docs/Project_Audit.md) for allocation costs, rendering comparisons and verification.

## Following a frame

1. The application collects completed GPU work, processes input and decides how many physics steps to run.
2. Each weather step transports heat and moisture, solves pressure, projects velocity, settles rain and transfers liquid. Lighting and volume occupancy run once after the batch. Changing the hour or extinction also refreshes lighting while paused.
3. A weather reset waits for initialized terrain before rebuilding the mesh. Camera movement reuses the mesh. Each 3D weather frame rasterizes terrain color and depth before tracing clouds and water.
4. The renderer draws the sky, selected scene, optional guides and toolbar. GPU sampling measures simulation and rendering passes separately. With sampling off, the scene uses a shared render encoder. The Performance panel can show average durations in milliseconds or as a percentage of average frame time. Timings may overlap.

## Extending the project

- **Physics:** add a kernel under `shaders/simulation` and include it in [weather.metal](shaders/weather.metal). Register its pipeline in `Atmosphere::initialize` and dispatch it in the appropriate step helper. Bind any new resources for both combined and sampled encoders.
- **Graphics:** register a pipeline in [pipelines.cpp](src/rendering/pipelines.cpp) and select its stage in the renderer. Add the corresponding label in `src/gpu/metal_labels.hpp` and timing row in `src/ui/performance_panel.cpp`.
- **Tests:** add solver and mode checks to [weather_check.cpp](tests/weather_check.cpp). Check both pressure solvers when changing the pressure or transport path.

The fine and coarse grids use horizontal bitmask wrapping. Grid width must be a power of two. The terrain layout and camera bounds are still tuned to the default domain.
