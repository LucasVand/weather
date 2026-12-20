# Grid scaling audit

Apple M1, 8 GiB unified memory. Alpine terrain, full lakes, atmospheric scattering and block skipping enabled. Dimensions below are X × Z × height. The older Performance_Audit.md predates these rendering changes.

## Scaling experiment

I compiled an isolated Metal and C++ compute benchmark for each width. The wider variant doubled both horizontal dimensions, tiled the 128-cell terrain using modulo coordinates (including the east neighbour), adjusted the fine and coarse strides and wrap masks, and doubled the visibility loop bound. Both used 100 m cells, 2 s timesteps and default forcing. The wider case tests a larger area, not finer resolution.

Each row starts from reset. Mean GPU command time over steps 11–40, one step per submission, waiting and collecting after each. Includes lighting, occupancy and diagnostics every step. Excludes drawing, CPU collection and presentation.

| Grid | Jacobi iterations | GPU ms/step | RMS divergence at step 40 |
|---|---:|---:|---:|
| 128 × 128 × 64 | 16 | 11.37 | 0.000274 |
| 128 × 128 × 64 | 8 | 9.69 | 0.000406 |
| 256 × 256 × 64 | 16 | 48.35 | 0.000274 |
| 256 × 256 × 64 | 8 | 40.03 | 0.000406 |

Four times the cells cost 4.25× as much GPU time at 16 iterations. The wide solver alone allows roughly 21 steps/s before drawing. Do not budget 30 or 60 updates/s at that size yet. Water drift stayed below 0.000001 mm in these short runs. The wide variant was a compute probe only, with no long-run stability or rendering validation.

## GPU breakdown at the current size

Standalone commands after 320 steps, five warmups and 30 samples. Separate dispatch timing adds overhead, so these values should not be summed as a frame time.

| Compute stage | Mean ms |
|---|---:|
| Jacobi × 16 | 3.74 |
| Transport | 1.67 |
| Illumination | 1.26 |
| Projection and rain | 1.24 |
| Diagnostics | 0.93 |
| Liquid faces | 0.72 |
| Moisture outflow | 0.65 |
| Liquid movement | 0.63 |
| Divergence | 0.62 |
| Occupancy | 0.23 |

With 40 steps per submission, lighting and diagnostics are amortized. Across 320 steps, reducing iterations from 16 to 8 saved 9.18 → 7.47 ms/step but raised final RMS divergence from 0.0000330 to 0.0000779. Keep the current default as the quality reference.

Offscreen draw timings use a frozen 320-step state, six warmups and 20 measured GPU commands per view. No simulation or presentation. The sky row includes bounds. Close-up uses six zoom increments.

| Draw | Mean ms |
|---|---:|
| 1920 × 1080 default, two runs | 5.19–5.28 |
| Sky and bounds | 2.99 |
| Close-up | 12.07 |
| Wind overlay | 12.11 |
| Humidity overlay | 11.62 |
| Liquid overlay | 8.13 |
| Cell wireframe with weather | 5.95 |
| Humidity slice | 0.37 |
| 1440 × 810 default | 3.17 |
| 960 × 540 default | 1.58 |

## Memory

Atmosphere allocates 119 bytes per cell before alignment. Two parcel buffers use 64, flux 16, pressure and divergence 12, budget 8, liquid and remainder 8, light volume 8, coarse solver 2 and terrain 1. Add 48 bytes per column, one byte per 512-cell block and 256 KiB for dye. Excludes driver overhead, drawables, UI and the separate acoustic mode (33 MiB at its current fixed size).

| Grid | Weather allocation, approximate MiB |
|---|---:|
| 128 × 128 × 64 | 120 |
| 256 × 256 × 64 | 479 |
| 256 × 256 × 128 | 955 |
| 512 × 512 × 128 | 3,820 |

## What to change first

1. **Throttle diagnostics.** On the 256 × 256 × 64 probe with 16 iterations, collecting only the reset baseline gave 44.63 and 44.00 ms/step with the original 8 × 4 × 4 threadgroups. Sample at 2–4 Hz for the UI, keeping reset and explicit test measurements intact. This also avoids repeatedly summing 3 MiB of column data on the CPU. Production already skips measurements while a readback is outstanding, so actual savings depend on queue depth.
2. **Test wider threadgroups per kernel.** With diagnostics disabled after reset, 16 × 4 × 2 gave 42.13 ms and 32 × 2 × 2 gave 43.10 ms. These are short trials on the wide grid. Repeat with diagnostics restored and compare final fields before changing defaults. No end-state metrics were collected for these variants.
3. **Reduce pressure bandwidth.** Prototype two Jacobi iterations per dispatch with a two-cell halo in threadgroup memory. Compare equal iteration counts, wall time, final divergence and rain over 640 steps. Keep periodic edges and solid boundary conditions. Avoid skipping apparently empty air in the pressure solve.
4. **Separate rendering cadence from physics.** At 256² × 64 target 10–15 updates/s initially. Reuse the last completed lighting and occupancy between updates. Measure frame pacing because long compute submissions can still stall drawing. Cache the sky in a lower-resolution direction map and draw the solar disc at native resolution. Use dynamic volume resolution for zoom and overlays. These are proposals, not measured gains.
5. **Reduce liquid traffic.** Reuse the temporary parcel buffer for flux after projection, rebinding it at the next transport. This can save 64 MiB at 256² × 64. Later, dispatch only wet blocks plus neighbours and new deposits, explicitly clearing stale face transfers. Verify conservation at block boundaries.

## Before changing the production grid

Changing CellsAcross alone would alias cells. Derive at(), coarseIndex(), vertical limits and shadow travel from shared dimensions. Bitmask wrapping requires powers of two. For intermediate widths such as 160 or 192, implement signed periodic wrapping first. Update the terrain coordinates, heat source, slice limits, camera bounds, ticks and wireframe (currently tied to acoustic size). Check buffer creation and device limits. A wider world needs matching visual proportions. Finer cells over the same area require revisiting the timestep, liquid capacity and physical terrain heights. Benchmark the actual new scene with clouds and at sunset before choosing a default.

## Follow-up measurements with meshed terrain

A separate 1920 × 1080 draw comparison used the current ImGui toolbar and calm water, 40 initial weather steps, then a frozen field. Each view had six warmups followed by 24 GPU draw commands timed with completion waits. The measurement excludes initialization, meshing and the first lighting dispatch. It includes presentation commands. These short runs differ from the earlier offscreen experiment.

| Camera | Voxel terrain, ms | Meshed terrain, ms |
|---|---:|---:|
| Default | 8.66 | 7.74 |
| Six zoom increments | 20.45 | 13.93 |

The CPU builds rectangles after a blocking terrain read at weather reset. Lighting updates on the GPU after weather updates. The raster pass stores lit color and linear depth in RGBA16Float, plus a Depth32Float attachment for depth testing. Together these allocate about 24 MiB at 1080p. Benchmark moving weather separately before extrapolating to larger grids.
