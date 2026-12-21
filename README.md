# Weather

Explore how wind, terrain and moisture shape clouds and rainfall in an interactive 3D simulation for macOS.

![Clouds casting shadows across snowcapped peaks and green valleys](docs/screenshots/mountain-clouds.png)

## Before you start

- **Compatibility** — Weather runs only on macOS. The current release build requires macOS 27.0 or later.
- **Accuracy** — The simulation uses physics-based models, but its results may differ from real weather. Don’t use it for forecasting.
- **Performance** — Reported performance metrics were measured on a base-model M1 MacBook Air. Results may vary on other hardware.
- **AI use** — I relied heavily on AI coding tools to write, debug, and refactor this project.

## Build and run

Install Xcode with the Metal compiler and CMake 3.24 or newer. From the repository root, run

```sh
cmake --preset release
cmake --build --preset release -j 4
./build/release/Weather
```

## Try a scene

Weather starts paused. Choose **Scene → Scene Presets → 128 × 128 × 64 → High rain clouds over Willow Plain** and press **Space**. Give clouds and rain a few simulated minutes to develop.

Open **Scene → Choose Scene…** (⌘N) to browse terrain thumbnails and pair a landscape with a weather preset. To keep the terrain and restart with different conditions, use **Simulation → Weather Presets**.

### Weather profiles

In **Simulation**, choose **Save Weather Profile…** to add your settings to [weather-profiles/](weather-profiles/), **Export Weather Profile…** to share a JSON copy, or **Load Weather Profile…** to restart paused on the current terrain.

Profiles store starting humidity and temperature, four wind levels, convergence, surface and rain physics, sunlight, water initialization, pressure tolerance and steps per frame. They omit the live air and water state, terrain and camera. After adding or editing JSON files by hand, choose **Reload Weather Presets**. Keep the shipped filenames intact so scene pairings still work. [default.json](weather-profiles/default.json) sets startup conditions.

| Control | Action |
| --- | --- |
| Space / → / R | Play or pause / step forward while paused / restart |
| Drag / scroll | Orbit / zoom |
| F | Toggle free flight |
| WASD / Q / E | Move in free flight / descend / climb |
| Home | Reset the camera |
| ⌘E | Export a PNG without window controls or panels |
| ⌘S / ⌘O | Save or open terrain, including initial water levels |

Terrain files omit the evolving atmosphere. Opening a map starts a new simulation.

## Adjust and inspect the weather

- **⌘1** changes how many simulation steps run per frame.
- **⌘2** sets wind at four heights. Choose a profile or edit each speed and direction (270° means from the west). Enable convergence to bring winds together and lift air along a line.
- **⌘3** sets starting humidity and temperature by altitude. Choose **Apply Profiles and Restart** to use your changes.
- **⌘4** adjusts sunlight, surface heating, rainfall and pressure tolerance.
- **⌘7** shows overlays such as humidity and vertical wind. Keep **Cloud Volume** on to see where clouds form in rising air.
- **⌘5** opens grid and water diagnostics. **⌘9** shows performance.

## How it works

Each grid cell spans 100 metres per side. Every two simulated seconds, wind transports heat and moisture between cells. A multigrid pressure solver adjusts airflow around terrain to balance how much air enters and leaves each cell.

Rising air cools. When it reaches saturation, water vapour can condense into clouds. Droplets can evaporate or become rain, replenishing surface water. Metal renders the terrain as a mesh and traces rays through clouds and water.

| At startup | After 5 simulated minutes |
| --- | --- |
| ![Four rocky peaks above a clear desert floor](docs/screenshots/desert-clear.png) | ![A cloud bank stretching between the desert peaks](docs/screenshots/desert-clouds.png) |

[Browse all 10 screenshots](docs/screenshots)

## License

[MIT License](LICENSE) · [Third-party acknowledgements](THIRD_PARTY.md)
