# Weather

A macOS weather simulation built with C++20, Objective-C++, AppKit and Metal-cpp. The default world has 128 × 128 horizontal cells and 64 vertical layers. Each cell spans 100 m and a solver step advances two simulated seconds.

![Clouds casting shadows across snowcapped peaks and green valleys](docs/screenshots/mountain-clouds.png)

## Quick start

With Xcode, the Metal compiler and CMake installed, run these commands from the repository root.

```sh
cmake --preset release
cmake --build --preset release -j 4
./build/release/Weather
```

The simulation starts paused. Open **Scene → Scene Presets → 128 × 128 × 64 → High rain clouds over Willow Plain** and press **Space**. Drag to orbit and scroll to zoom. Clouds and rain take several simulated minutes to develop.

## Cloud formation

| At startup | After 5 simulated minutes |
| --- | --- |
| ![Four rocky peaks above a clear desert floor](docs/screenshots/desert-clear.png) | ![A cloud bank stretching between the desert peaks](docs/screenshots/desert-clouds.png) |

[Browse all 10 screenshots](docs/screenshots)

## Build options

Use CMake 3.24 or newer and an Xcode installation with the Metal compiler available through `xcrun`. CMake fetches Metal-cpp during configuration.

Use Release for profiling. To build Debug alongside it for stepping through C++ and Metal shaders, run the following command.

```sh
cmake --preset debug && cmake --build --preset debug -j 4
```

Run `./build/release/Weather` or `./build/debug/Weather`. Debug disables optimization, generates matching `.dSYM` bundles beside the executables and embeds shader sources in the Metal library.

Use `--no-focus` to open the window without taking keyboard focus. For a single test frame, run `./build/release/Weather --no-focus --single-frame`.

## Scenes and controls

Choose a grid size under **Scene → Scene Presets** for a ready-made terrain and weather pairing. **Simulation → Weather Presets** changes the weather on the same terrain. Both commands restart the simulation and leave it paused.

For more control, choose **Scene → Choose Scene…** or press **⌘N**. Scroll horizontally through the terrain thumbnails and pick a suggested scene or combine a terrain with any compatible weather preset. Choose **Current terrain** to keep your map. Changes take effect when you click **Load Scene** or **Apply Weather and Restart**. Hover over controls for details or open **Help → Weather Help**.

The app starts paused. Press Space to play or pause, Right Arrow to step and R to reset. Choose **View → Orbit Pivot** to set the height above the grid floor (15% by default). Drag to orbit and scroll to zoom. The selected height stays in effect across camera resets and scene changes. Choose **View → Free Flight** or press **F** to toggle free flight. Left-drag to look around, move with WASD and use Q/E to descend or climb. Leaving free flight refocuses on the orbit pivot. Home restores the default orbit view.

Open panels from the macOS menu bar. Each opens in a separate resizable window. Select it again to bring it forward. Closing a panel leaves the simulation running. Drag a slider or type in its value field and press Return.

| Menu | Windows |
| --- | --- |
| Simulation | ⌘1 Playback and elapsed time, ⌘2 Wind and Turbulence, ⌘3 Humidity and Temperature, ⌘4 Surface, Rain and Pressure, ⌘5 Grid and Diagnostics |
| Scene | ⌘N Choose Scene, ⌘O Open Terrain, ⌘S Save Terrain, ⌘E Export Screenshot |
| View | ⌘7 Display and Overlays, ⌘8 Camera, World Wireframe, Cell Wireframe |
| Window | ⌘6 Scene Chooser, ⌘9 Performance |

Use ⌘P to play or pause, ⌘. to step while paused and ⌘R to restart from any panel.

**Run diagnostics** is off by default. It samples the water budget and velocity divergence up to twice per second and only refreshes a paused simulation when needed. Water drift uses the first sample after enabling diagnostics or resetting the world as its baseline.

Each build directory contains a clangd `compile_commands.json` and the precompiled `sky.metallib`. Run `ctest --preset release` or `ctest --preset debug` for the solver regression suite and a one-frame render. The tests require Metal and the render test opens a window.

## Simulation conditions

Open **Simulation → Humidity and Temperature** (⌘3). Drag the red temperature or blue relative humidity points horizontally. For exact values, select **Parcel altitude** and edit the fields. The dashed teal curve tracks dew point. The solver interpolates between kilometre levels, including the last point above the grid. **Apply Profiles and Restart** resets the current terrain with the edited atmosphere.

The purple line shows the **lifting condensation level (LCL)** for air starting at the selected altitude. The readout gives both the lift required and the resulting height above the grid floor. The estimate assumes an unmixed parcel cooling at 9.8 °C/km in the solver’s background pressure profile. It excludes turbulence and terrain. Air must actually rise that far to condense.

To inspect the running simulation, choose **View → Display and Overlays → Lift to LCL**. Each cell shows the additional lift to saturation in metres, capped at 4,000 m for display. Saturated air reads zero. Completely dry air uses the top of the scale.

For higher mountain clouds, try **Elevated moisture** with **Stable lower air**. Relative humidity rises from 46% at the floor to 95% at 4 km. Temperature falls by 5 °C/km through the first 3 km, compared with 6.5 °C/km for Standard. These profiles can leave air near slopes unsaturated. They impose no minimum cloud height.

### Weather presets

Scene presets pair each landscape with a weather profile. Try **Trade clouds over Coral Atoll** for low island clouds, **Showers over Volcanic Isles** for localized rain or **High clouds over Fjord Coast** for clouds above the ridges. Allow several simulated minutes for clouds to develop.

Choose **Scene → Choose Scene…**, select the terrain and weather, then apply and resume playback. Presets set the starting humidity, temperature and wind conditions. Weather-only presets preserve time of day, surface and rain parameters. Three suggested scenes also set the clock when loaded from **Scene → Scene Presets** or the Scene Chooser. Rain Shadow starts at 10:00, Misty Badlands at 07:00 and Storm Archipelago at 13:00. Loading a new map with a preset switches back to the 3D cloud view.

| Preset | What to look for |
| --- | --- |
| Default | Moderate westerlies with drier air aloft |
| Clear and dry | A clear-sky baseline with a light breeze |
| Low stratus | Shallow patches beneath a temperature inversion |
| Scattered convection | Isolated rising clouds, especially over low flat ground |
| Mountain cap clouds | Cloud concentrated around ridges in moist westerly flow |
| Elevated cloud layer | Clouds near a humid layer at 4–5 km, available on grids at least 64 cells tall |
| Converging rain band | Moist inflow from north and south with showers near the meeting line |
| Trade wind cumulus | Low clouds drifting across Coral Atoll |
| Glacier wind | Elevated cloud over the passes and summits of Glacier Pass |
| Fjord lift | High clouds over the ridges of Fjord Coast, available on grids at least 64 cells tall |
| Crater inversion | A shallow cloud bank wrapping around Mirror Crater |
| Mesa thermals | Updrafts and cloud growth above Mesa Springs |
| Island showers | Localized rain on the slopes of Volcanic Isles |
| Rift wind | Clouds forming as air rises over the walls of Great Rift |
| Lake mist | Low cloud along the shores of Inland Sea |
| Delta rain | Broken showers moving across Braided Delta in changing winds |
| High rain clouds | Thick cloud above Willow Plain’s meandering river with rain developing beneath it |
| High wisps | Thin, wind-sheared cloud near 4 km over Silver Steppe’s grassland and lake |
| Coastal lift | In Rain Shadow, compare the wet western slopes with the drier desert east of the ridge |
| Canyon fog | In Misty Badlands, look down into branching river valleys for morning fog below the rock spires |
| Tropical storms | In Storm Archipelago, watch rising clouds spread downwind above the islands and produce showers |

The [presets](src/simulation/weather_presets.hpp) configure air and wind without seeding cloud water. Terrain and elapsed time affect the outcome. Default starts at 68% relative humidity at the world floor. Converging rain band starts at 68%, reaching 90% at 3 km. Low stratus retains its humid surface layer. There is no minimum cloud height.

Willow Plain and Silver Steppe use **Variation aloft** in **Simulation → Humidity and Temperature**. At restart, this adds warm and cool patches above 1.8 km while preserving water vapor. Both profiles need at least 64 vertical cells. Allow about 8–10 simulated minutes for them to develop.

### Wind and surface controls

- **Thermal turbulence** adds repeatable warm and cool patches below 1.5 km at reset. During play it varies the surface exchange rate smoothly over space and time. Buoyancy generates motion. This approximation adds no water or clouds.
- **Wind convergence** sets the target peak inflow on either side of a meeting line. East-west winds meet at a percentage from the west, north-south winds from the south. In 2D the axis is always east-west. Below half the selected depth the air moves inward. It rises near the line, returns outward in the upper half and descends half a domain away. Set depth above twice the terrain height to leave room for inflow.
- **Response time** controls how quickly the cross-band and vertical velocities approach this circulation. Shorter times give stronger forcing. Setting inflow to zero disables it. The [stream function](shaders/simulation/forcing.metal) is sampled on grid corners, then differenced onto faces. The cached two-component table rebuilds when the grid, depth or centre changes. Terrain, buoyancy and pressure can redirect the actual flow.
- **Wind shear** blends the horizontal background wind vectors from the floor to the upper altitude. The rain band uses westerlies of 2 m/s at the floor and 8 m/s at 5 km, parallel to the band. It targets 7 m/s peak inflow, 5 km circulation depth and a 60 s response. Along-band wind adjusts over 180 s.
- **Surface drag** in Parameters slows horizontal flow at ground-contact cells. It uses the surface material's exchange coefficient and local speed. Set it to zero to disable friction.

In **View → Display and Overlays** (⌘7), toggle **Cloud Volume** independently of the overlay. Lower **Opacity** to see more of the scene through the colors. Hiding clouds leaves rain, shadows and the simulation unchanged.

To inspect the rain band, select **View → Display and Overlays → Overlay → Wind speed**, enable **Single arrow layer** and compare layer 16 (1.65 km) with layer 48 (4.85 km) on a grid at least 64 layers tall. Cyan arrows indicate northward flow and orange arrows southward for a north-south circulation. For east-west circulation the same colors indicate eastward and westward. White indicates a small component on the selected axis. The volume colors still show total speed throughout the world.

Cloud droplets adjust toward saturation before falling rain evaporates. The model limits rain evaporation using the remaining humidity deficit, with a 120-second evaporation timescale in completely dry air and no evaporation at saturation. This is a simplified rate for all drop sizes. Evaporation returns water to the air and cools it by the corresponding latent heat.

**Simulation → Surface, Rain and Pressure** provides three live multipliers. Zero disables each process independently.

- **Boundary mixing** exchanges heat, vapour and cloud droplets vertically within 1.2 km of local terrain or mapped water. Wind and unstable temperature gradients increase mixing. Ground height is cached at reset and does not track partial liquid levels.
- **Cloud entrainment** exchanges heat and moisture across cloud gradients, especially near updrafts. Diluted droplets can evaporate during the next saturation adjustment.
- **Air cooling** approximates longwave losses at 1.5 K per simulated day in clear air with up to 18 K/day extra at exposed cloud tops. The model estimates shielding from the parcel above. This is a simplified cooling rate, independent of the rendering settings.

Wind direction is the bearing the air comes from, clockwise from north (+Z). A wind from 270° blows east (+X). Air starts calm and the pressure solver redirects flow around terrain.

**Simulation → Surface, Rain and Pressure** controls surface energy and evaporation. The [surface model](shaders/simulation/surface.metal) tracks temperature separately from the air. It accounts for material albedo, thermal capacity, wetness, evaporation, wind, radiative cooling and heat exchange with the air and underlying ground. Direct sunlight uses the previous lighting update, including cloud and terrain shadows. Steps batched together share that shadow field. Coefficients are illustrative and snow does not melt.

Water up to 10 mm deep on land darkens the top face and adds a view-dependent sky reflection and sun highlight. Deeper pools render at their simulated depth. The Liquid water overlay shows the simulated amount, including thin films.

## Terrain files

Use **Scene → Save Terrain…** to write a gzip-compressed `.gz` file using macOS zlib. **Open Terrain…** opens a map, restarts weather and pauses. Reset keeps the loaded map. To use the generated world, open **Scene → Choose Scene…**, select **Default terrain**, choose a **Grid size** and **Weather** preset, then click **Load Scene**. Both actions restart the simulation paused.

Files store one material ID per cell, including full water cells. Loaded water cells start full. Partial water levels, weather fields, time and settings are excluded. Files must contain both air and solid ground. Loading uses the exact stored dimensions and material IDs. Unsupported sizes are rejected before replacing the current map.

### Included environments

All fourteen landscapes are available at **64 × 64 × 64**, **128 × 128 × 64** and **256 × 256 × 128** cells. Under **Scene → Choose Scene…**, select a bundled terrain or suggested scene to reveal its grid size selector.

The [42 gzip maps](terrain/) include Coral Atoll, Mirror Crater, Mesa Springs, Glacier Pass, Braided Delta, Volcanic Isles, Fjord Coast, Great Rift, Inland Sea, Willow Plain, Silver Steppe, Rain Shadow, Misty Badlands and Storm Archipelago. The two plains have one cell of land relief. Grid sizes share each landscape’s layout, so larger grids stretch horizontal distances and resolve smaller features.

### Runtime grid sizes

One executable supports all eight grid sizes. The Scene Chooser lists horizontal dimensions first and vertical layers last. Each cell remains 100 m on a side.

| Horizontal grid | Vertical layers |
| --- | --- |
| 64 × 64 | 32, 64 |
| 128 × 128 | 32, 64, 128 |
| 256 × 256 | 32, 64, 128 |

Changing size rebuilds grid-dependent GPU resources and recenters the camera. The first switch to a size can pause briefly while Metal specializes the pipelines. Switching between maps of the same size reuses those pipelines. Large grids increase memory and simulation costs. The largest grid has eight times as many cells as the default.

[GridLibrary](src/gpu/grid_library.hpp) sets width and height as Metal function constants from the same GridSize used for host allocations and dispatches. The power-of-two grid sizes preserve horizontal bitmask wrapping and aligned multigrid levels. The hierarchy halves all axes until it reaches one layer, so the height cannot exceed the width.

Run `ctest --preset release` for the standard suite, including native terrain loading and multiple vertical sizes. For longer solver checks at other horizontal sizes, run `./build/release/weather_check 64` or `./build/release/weather_check 256`.

## Where to make changes

| Area | Starting point |
| --- | --- |
| Window lifetime and startup | [main.mm](src/main.mm) |
| Frame loop, simulation scheduling, reset and presentation | [Application](src/app/application.cpp) and [AppKit input](src/main.mm) |
| Simulation defaults | [SimulationSettings](src/simulation/simulation_settings.hpp) |
| Shared grid dimensions, uniforms and compute buffer slots | [weather_parameters.h](src/simulation/weather_parameters.h) |
| GPU resources and diagnostics | [Atmosphere](src/simulation/atmosphere.cpp) |
| Physics dispatch order | [weather_step.cpp](src/simulation/weather_step.cpp) and [simulation shaders](shaders/simulation/) |
| World generation and materials | [shared shaders](shaders/shared/) |
| Camera, terrain mesh and frame composition | [renderer.cpp](src/rendering/renderer.cpp) and [rendering shaders](shaders/rendering/) |
| Water hit collection and indirect shading | [LakeRayQueue](src/rendering/lake_ray_queue.cpp) and [lake rays](shaders/rendering/lake_rays.metal) |
| Controls, overlays and timing tables | [UI](src/ui/) |
| Metal capture labels and timing | [metal_labels.hpp](src/gpu/metal_labels.hpp) and [performance.cpp](src/gpu/performance.cpp) |

See the [project audit](docs/Project_Audit.md) for allocation costs, rendering comparisons and verification.

## Following a frame

1. The application collects completed GPU work, processes input and decides how many physics steps to run.
2. Each weather step transports heat and moisture, solves pressure, projects velocity, settles rain and transfers liquid. Lighting and volume occupancy run once after the batch. Changing the hour or extinction also refreshes lighting while paused.
3. A weather reset waits for initialized terrain before rebuilding the mesh. Camera movement reuses the mesh. Each 3D weather frame rasterizes terrain color and depth before tracing clouds and water.
4. Metal draws the sky, selected scene and optional guides. AppKit draws the panels and overlay legend independently. GPU sampling measures simulation and rendering passes separately. With sampling off, the scene uses a shared render encoder. The Performance panel can show average durations in milliseconds or as a percentage of average frame time. Timings may overlap.

## Extending the project

- **Physics:** add a kernel under `shaders/simulation` and include it in [weather.metal](shaders/weather.metal). Register its pipeline in `Atmosphere::initialize` and dispatch it in the appropriate step helper. Bind any new resources for both combined and sampled encoders.
- **Graphics:** register a pipeline in [pipelines.cpp](src/rendering/pipelines.cpp) and select its stage in the renderer. Add the corresponding label in `src/gpu/metal_labels.hpp` and timing row in `src/ui/performance_panel.mm`.
- **Tests:** add solver and view checks to [weather_check.cpp](tests/weather_check.cpp). Check fixed and adaptive pressure refinement when changing the pressure or transport path.

## Pressure and convergence

Open **Simulation → Surface, Rain and Pressure** to adjust the pressure tolerance. The **multigrid V-cycle** starts with the previous step’s pressure and smooths local errors with weighted Jacobi. Each coarser grid halves all three dimensions until the width reaches eight or the height reaches four. The solver restricts the residual using cell-centered full weighting, solves on the smallest grid, then interpolates corrections back through the hierarchy. Each level caches its terrain boundary masks on reset.

**Tolerance** defaults to zero for one V-cycle. A positive setting requests a GPU residual check and one extra cycle if needed. For example, 2 means a target RMS residual of 2 × 10⁻⁶ per second. The two-cycle limit bounds work, so the target is not guaranteed.

Enable **Run diagnostics** in **Grid and Diagnostics** to compare RMS divergence before and after projection. The pressure residual is the Poisson equation error scaled to divergence units. It should closely track the independently measured post-projection divergence. Smaller values indicate a better pressure solve, though they cannot establish the accuracy of the entire weather model.

Run `./build/release/weather_check --pressure` to benchmark multigrid on Rain Shadow at each preset size. Each run warms up for 24 steps, times 60 complete simulation steps with GPU sampling off, then profiles pressure for 30 steps. The benchmark repeats three times. It excludes rendering.

## Screenshots and release information

Use **Scene → Export Screenshot…** (⌘E) to save a PNG at the render window’s pixel resolution. The capture includes visible 3D overlays and wireframes. Native controls, legends and panels stay out of the image.

**Weather → About Weather** shows the version and credits. **Help → About the Simulation** explains the physical scale, cloud formation and model limitations. Before changing grid sizes, Weather checks the GPU buffer limit and estimates the memory needed while both scenes coexist. If the new grid exceeds the budget, try a smaller grid or window.

Build and run from the checkout. The executable references local shaders, terrain and thumbnail paths. Reconfigure and rebuild after moving the project.

## License

Weather is available under the [MIT License](LICENSE). See [third-party acknowledgements](THIRD_PARTY.md) for dependency notices.
