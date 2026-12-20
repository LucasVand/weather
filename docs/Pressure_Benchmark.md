# Multigrid pressure benchmark

Historical Rain Shadow comparison from commit `c7257a2` on an Apple M1, Release build. The current `./build/release/weather_check --pressure` command benchmarks multigrid alone. Each solver starts from the same map and Coastal Lift conditions. The reference uses 16 Jacobi iterations. Multigrid uses one V-cycle with optional refinement disabled.

The table gives the median of three run averages in GPU milliseconds. Each run warms up for 24 steps, then measures 60 single-step command buffers with profiling off. The next 30 steps use Metal timestamps to isolate pressure. The complete step includes volume preparation and excludes drawing. The pressure timestamp excludes the separate divergence and projection passes.

| Grid | Jacobi pressure | Multigrid pressure | Jacobi step | Multigrid step |
|---|---:|---:|---:|---:|
| 64 × 64 × 64 | 0.799 | 0.468 | 1.970 | 1.626 |
| 128 × 128 × 64 | 3.111 | 1.783 | 7.639 | 6.464 |
| 256 × 256 × 128 | 26.295 | 14.682 | 66.287 | 55.532 |

The largest grid showed the most timing variation. Multigrid pressure averaged 14.43–19.74 ms across runs and Jacobi averaged 26.20–26.65 ms. These measurements describe one GPU and scene.

## Projection quality

RMS divergence after projection at step 114, in inverse seconds, was lower on each grid. The two solver trajectories evolve independently after reset.

| Grid width | Jacobi | Multigrid |
|---|---:|---:|
| 64 | 4.4001e-5 | 1.2501e-6 |
| 128 | 6.6081e-5 | 1.1094e-6 |
| 256 | 3.0649e-5 | 7.5409e-7 |

A separate regression test compared identical first-step inputs across all eight supported grid shapes. The current test checks residual agreement with projected divergence, at least a 50% reduction in divergence and both branches of optional GPU refinement.

In the 640-step humid basin replay both solvers passed the water conservation test. Mean cumulative rain changed from 0.11982 to 0.11141 mm. A smaller pressure error does not establish more realistic precipitation.
