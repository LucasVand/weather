# Weather project audit

## Findings and changes

- **Startup memory.** Weather eagerly created two 16 MiB acoustic state buffers and a 1 MiB material grid. The pressure pulse now builds its grid on first reset and reuses it across resets. Removing the standalone 256 × 128 dye demo also removes two 128 KiB buffers. At the default grid, this saves 33.25 MiB of requested buffer storage before pressure mode is used. This figure comes from allocation sizes and excludes driver overhead.
- **Simulation.** Removed the seeded passive tracer and dye slice. A shared enumeration identifies the remaining slice fields in ImGui and Metal. Metal aligns the three velocity components to 16 bytes, so the parcel stride stays unchanged. The acoustic solver and both weather pressure solvers serve distinct purposes and remain covered by tests.
- **GPU timing.** The application retained command buffers to compute a second set of solver and draw totals with no readers. Removed that queue. The panel continues to use stage timestamps and its selected averaging window.
- **Rendering.** LakeRayQueue owns the hit list, GPU counter reset and indirect dispatch. The shader for appending and shading hits lives in lake_rays.metal. Terrain, clouds, haze and water share the same direct sunlight function. The order of draws and dispatches is unchanged.
- **UI.** Settings and View share one overlay selector. The numeric legend remains the source for color values. Removed duplicate scale text from the title and settings.
- **Build.** The project targets enable Wall, Wextra and Wshadow. Dependency archives have pinned SHA-256 hashes. Metal and SDL still require a Mac for runtime tests.

## Release measurements

Median GPU draw time in milliseconds for offscreen 1920 × 1080 frames. Each case used six warm-up draws and twenty timed draws with stage sampling off. The humid scene ran 480 steps at 95% initial humidity. The baseline was the working source tree before cleanup. All eight BGRA comparisons matched byte for byte.

| Scene | Hour | Wide before | Wide after | Zoom before | Zoom after |
| --- | ---: | ---: | ---: | ---: | ---: |
| Initial | 10.0 | 1.52 | 1.58 | 3.43 | 3.44 |
| Initial | 17.8 | 1.53 | 1.53 | 3.43 | 3.44 |
| Humid | 10.0 | 2.71 | 2.65 | 8.16 | 8.16 |
| Humid | 17.8 | 2.68 | 2.65 | 8.17 | 8.17 |

Changes ranged from −0.06 to +0.06 ms. These measurements do not establish a rendering speedup. They exclude presentation and simulation time.

## Verification and remaining costs

The pressure test checks deferred allocation, buffer swaps and reuse. Forcing a new allocation on every reset triggered the expected failure. The Release simulation and render tests passed with Metal validation, as did a separate smoke run covering all overlays and slices, resizing, orbit, sampling and switching between pressure and weather.

The compacted hit list still reserves 20 bytes per target pixel for the worst case, about 39.6 MiB at 1080p. Reducing that capacity would require an overflow strategy. A camera close to humid clouds remains the most expensive view measured here. Use a stage capture to attribute that cost before changing the marching algorithm.
