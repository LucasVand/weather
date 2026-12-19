# Weather performance audit

The default full-lake scene ran at **48–49.5 FPS**. Reducing the drawable to 75% of each dimension reached **59.3 FPS** at the original simulation quality. The close-up view needs additional work. Even at half resolution it averaged 45.3 FPS.

## Frame pacing

Apple M1, 7 GPU cores, 8 GiB unified memory, built-in Retina display. Existing CMake build with no build type selected. Weather grid 128 × 64 × 128, 100 m spacing, two seconds per step, 16 Jacobi iterations and one step per running frame unless indicated. Settings closed and wireframe off by default.

Each windowed case started from reset, warmed up for 12 frames and sampled the next 80. Times are intervals between CPU frame submissions, including drawable waits. FPS is throughput over the interval. These are short runs, so repeat with sustained load before choosing a thermal or battery target.

| Windowed case | FPS | Median ms | p95 ms |
|---|---:|---:|---:|
| 1920 × 1080 paused | 60.0 | 16.67 | 16.87 |
| 1920 × 1080 running | 48.0 | 16.83 | 33.53 |
| Grid wireframe | 48.5 | 16.82 | 33.39 |
| Wind overlay | 44.4 | 17.06 | 33.51 |
| Humidity overlay | 46.6 | 16.90 | 33.39 |
| Humidity slice | 60.0 | 16.64 | 17.87 |
| Settings open | 43.9 | 18.38 | 33.46 |
| Four steps per frame | 19.8 | 49.99 | 66.72 |
| 8 iterations, 1920 × 1080 | 53.9 | 16.69 | 33.24 |
| 1440 × 810 | 59.3 | 16.67 | 16.98 |
| 8 iterations, 1440 × 810 | 60.0 | 16.65 | 16.91 |
| 960 × 540 | 60.0 | 16.66 | 16.92 |
| Close-up, 1920 × 1080 | 20.6 | 49.98 | 50.50 |
| Close-up, 1440 × 810 | 30.4 | 33.30 | 33.80 |
| Close-up, 960 × 540 | 45.3 | 16.94 | 33.41 |

Close-up used six zoom increments from the default camera. The resolution experiment resized the entire window. A volume-only upscale will have a separate compositing cost. Four steps per frame delivered 79.3 solver steps/s at the expense of responsiveness.

## Rendering

For the same weather state after 320 steps, I timed offscreen Metal command buffers with presentation removed, waiting for completion between samples. Each case used six warm-up frames and 20 measured draws. Values include sky and bounds unless specified.

| Pass combination | Mean GPU ms |
|---|---:|
| Sky and bounds only | 0.17 |
| 2D humidity slice | 0.38 |
| Default volume at 1920 × 1080 | 8.41–8.63 |
| Volume at 1440 × 810 | 5.29 |
| Volume at 960 × 540 | 3.27 |
| Close-up volume at 1920 × 1080 | 36.99 |
| Grid and volume | 9.21 |
| Wind overlay | 10.30 |
| Humidity overlay | 9.63 |
| Liquid overlay | 6.45 |

The main cost scales with the number of pixels looking through the domain. In shaders/weather.metal, weatherVolume walks each crossed voxel, reads ground and liquid, and samples the cloud texture even in clear air. The bounds and grid contribute relatively little. The shader already terminates at terrain or low transmittance in the standard view.

## Simulation

GPU timestamp means from 30 measured steps after 320 startup steps and five warm-ups. Isolating each stage in its own command buffer adds fixed overhead and changes overlap. Use the ranking for prioritization. The combined replay below measures throughput separately.

| Stage | Mean isolated GPU ms |
|---|---:|
| Pressure relaxation, 16 Jacobi sweeps | 3.94 |
| Transport, thermodynamics and condensation | 1.80 |
| Velocity projection, mixing and precipitation | 1.34 |
| Cloud illumination | 1.18 |
| Diagnostic reduction | 1.15 |
| Divergence | 0.75 |
| Liquid face fluxes | 0.74 |
| Moisture outflow limits | 0.70 |
| Liquid update | 0.70 |

Fixed replay of 320 steps in eight batches of 40. Lighting and diagnostics are amortized over each batch. Divergence is the final RMS after projection. Cloud is domain-mean liquid water in mm.

| Jacobi iterations | GPU ms/step | RMS divergence /s | Cloud mm |
|---:|---:|---:|---:|
| 4 | 7.04 | 7.74e-5 | 0.00764 |
| 8 | 8.14 | 2.53e-5 | 0.00731 |
| 12 | 9.12 | 2.83e-5 | 0.00725 |
| 16 | 10.07 | 2.08e-5 | 0.00719 |
| 24 | 12.01 | 9.09e-6 | 0.00714 |

The two-level replay at 16 iterations took 11.07 ms/step and reached 9.76e-7 /s. Four sweeps exceeded the project's 5e-5 /s regression threshold. Eight passed this state but changed the cloud field. The final residual varies with the evolving scene. A single replay cannot establish a universal iteration count.

## CPU, memory and measurement limits

At full resolution the default loop averaged about 0.1–0.3 ms handling events, 0.3 ms collecting results, and 0.2–0.3 ms encoding commands. It spent roughly 20 ms waiting for a drawable. That wait overlaps submitted work and includes display pacing. The live draw command spans about 31–32 ms while the frame interval averages about 20–21 ms. GPU command spans can overlap and include presentation dependencies. Adding them gives a misleading frame budget.

Explicit Metal data allocations total approximately 153 MiB before drawables, driver overhead and UI. Weather uses about 120 MiB, including 64 MiB for two parcel buffers and 16 MiB for liquid fluxes. The separate acoustic experiment allocates another 33 MiB at launch. This is a resource-size estimate. Memory bandwidth, cache hit rates, power and hardware occupancy were not measured.

## Recommended order

1. **Scale the volume pass dynamically.** Start at 75% width and height during camera movement. Retain native resolution for controls, bounds and arrows. Restore full detail when idle. Check thin cloud edges, reflections and shorelines at both scales.
2. **Skip empty space.** Build a conservative occupancy mask over small 3D blocks after the final solver step. Include terrain, liquid, rain, and a one-cell halo for filtered cloud samples. Skip to the next block face through empty air. Preserve the exact traversal for field overlays. Prioritize close-ups and compare captured frames against the current renderer.
3. **Reduce pressure cost with an error target.** Evaluate eight initial sweeps and additional blocks when residuals are high. Avoid a synchronous CPU readback each step. Compare water balance, cloud structure and residuals across both wet and dry starts before changing defaults.
4. **Avoid redundant work.** Run the diagnostic reduction at the panel refresh rate, preserve reset and single-step measurements, and skip illumination in diagnostic slices. Cache paused frames until camera, state, controls or drawable size changes. The paused loop currently submits 60 draws/s.
5. **Tighten profiling and memory use.** Separate presentation from measured rendering, add a frame-time percentile, and allocate acoustic buffers on first use. Profile liquid work on active regions before introducing sparse dispatch.

For numerical regression checks, build the weather_check target and run ./build/weather_check. The timing sweeps used temporary instrumented builds. The normal target retains its original resolution and solver settings.

## Atmospheric transport after b6448e7

Pressure projection now computes the moisture outflow scale for the next step. The scale fits in the four bytes previously used for velocity padding. This eliminates a separate grid dispatch and scale buffer reads in transport. The performance panel includes the limiter in projection.

Release GPU timings in milliseconds, median of three paired runs with the default generated terrain, diagnostics off and one step per update. After reset and eight warmup steps, each run measured 20 updates without counters followed by 20 with stage counters. Updates include volume preparation and exclude drawing.

| Horizontal grid × altitude | Transport before | Transport after | Full update before | Full update after |
|---|---:|---:|---:|---:|
| 128 × 128 × 64 | 1.839 | 1.542 | 9.618 | 8.652 |
| 256 × 256 × 64 | 7.202 | 6.024 | 37.328 | 33.964 |

The original separate outflow pass took 0.642 and 2.413 ms respectively. Transport timings exclude that pass. These measurements cover early simulation steps. Cloud cover and GPU load can change the timings.

Changing threadgroup shapes, unrolling interpolation and caching solid-corner flags gave inconsistent gains. Branching on incoming velocity slowed transport. Combining temperature and velocity into a single interpolation vector changed rounding in long runs. All four experiments were dropped.

A temporary GPU readback comparison matched the original velocity, temperature, vapour, cloud and rain fields bit for bit at seven checkpoints through step 160 on a 64 × 64 × 32 grid in each of three scenarios. These covered default conditions and saturated air with winds of +18 and -18 m/s. The permanent solver suite checks the limiter against projected face velocities beside a wall.

## Persistent water, sparse lighting and open-air transport after e85d9a2

Release GPU milliseconds per simulation update with volume preparation, excluding drawing. Each row uses the median of three paired runs with diagnostics off. Each run timed 20 updates without counters, then sampled the stages separately over the next 20. Default runs warmed up for eight steps. The saturated run used 80 warmup steps, initial humidity 1.0, surface heat 0.12 K/s and moisture 0.0001 kg/kg/s.

| Grid and weather | Before | After | Reduction |
|---|---:|---:|---:|
| 128 × 128 × 64 default | 8.685 | 7.400 | 14.8% |
| 256 × 256 × 64 default | 34.394 | 29.027 | 15.6% |
| 128 × 128 × 64 saturated | 9.013 | 8.215 | 8.9% |

At 256 × 256 × 64 the three liquid stages together fell from 3.485 to 0.228 ms. Projection now also marks fresh deposits. Only the first step after reset scans the complete liquid field. The three lighting stages fell from 6.298 to 1.589 ms and transport from 6.362 to 5.666 ms. Stage counters and whole-update timings use separate runs and should not be added together.

The lighting kernels check 2 × 2 × 2 occupancy before fetching air parcels. Clear cells still receive incoming light, preserving shadows on water, terrain and haze. The transport kernel selects one interpolation path per SIMD group based on a cached terrain neighbourhood and the current speed. The surface path checks for ground or liquid independently. Every air cell still tests for saturation.

Several variants with duplicated interpolation loops or reordered cloud conversion ran faster but changed rounding in strong winds. The selected implementation matched the original air fields, liquid depths, rounding remainders and volume texture byte for byte at 21 checkpoints in the three 64 × 64 × 32 scenarios above.
