# Cloud, water and haze GPU timings

The weather pass in `shaders/rendering/volume.metal` traverses voxel boundaries front to back. Terrain mesh depth limits its range, occupancy skips clear 8³ blocks, and nearly opaque rays terminate early. Haze uses a separate ten-sample integration. At a lake surface, `shaders/rendering/water.metal` traces two more rays through the terrain grid, one toward reflected scenery and one toward the refracted bed. Each can cross up to 96 voxel faces.

## Replay

Apple M1, 1920 × 1080, GPU stage timestamps enabled. The temporary benchmark restored the same inputs from capture Weather-20261218-145250 before each step. The baseline air and liquid outputs matched the capture byte for byte. Each view used six warm-up frames followed by 20 measured frames. Close-up means six zoom increments. Times are means for the volume pass alone. The solver and draw ran serially. Results depend on lake coverage, camera angle, cloud density and GPU load.

| Temporary shader change | Default ms | Close-up ms |
|---|---:|---:|
| Original, first run | 4.42 | 12.34 |
| Skip haze | 4.19 | 12.02 |
| Reduce haze to four samples | 4.31 | 12.34 |
| Suppress main cloud texture sample | 3.98 | 11.19 |
| Bypass liquid intersections | 1.65 | 5.97 |
| Skip both secondary terrain traces | 1.62 | 6.16 |
| Skip reflected terrain only | 2.00 | 6.79 |
| Skip refracted bed only | 3.67 | 10.93 |
| Cap both traces at 32 crossings | 2.93 | 9.03 |
| Cap both traces at 16 crossings | 2.55 | 8.11 |
| Compute empty block jumps directly | 4.20 | 11.12 |
| Compile out overlay branches | 4.21 | 12.24 |
| Original, repeat | 4.50 | 12.42 |
| Original, repeat | 4.02 | 12.50 |
| Vectorized secondary traversal | 4.16 | 12.26 |
| Stop upward traces above highest terrain | 4.32 | 12.50 |
| Both traversal changes | 3.97 | 12.04 |
| Original, final repeat | 4.20 | 12.38 |

These are independent probes. Removing code can change shader register use and scheduling. Differences do not add up to a cost model. Skipping reflected terrain keeps sky reflection and sun glint. Short caps can miss distant terrain and substitute sky or deep water. The probes did not verify image equivalence.

## Recommended experiments

1. **Accelerate reflected terrain hits.** Build a conservative maximum terrain height per horizontal tile when the mesh is rebuilt. For an upward ray above every solid in a tile, jump directly to its horizontal exit. Preserve the original traversal near potential hits. Keep the water surface, sky, Fresnel weighting and bed refraction unchanged. Compare 4×4 and 8×8 tiles, particularly at grazing angles. A single global height cutoff had little effect.
2. **Offer a lower-cost reflection mode.** Keep exact bed refraction. Trace only nearby reflected terrain, fading to the existing sky reflection near the distance limit. The measured caps applied to both rays. Benchmark the reflection-only limit separately and check for fading mountains or popping at shorelines.
3. **Reduce primary traversal overhead.** Test direct empty-block exits against the current unrolled additions. Verify boundary ties, nearly axis-aligned rays and partial water cells. Consider separate water and cloud occupancy bits to avoid water checks in cloud-only blocks.
4. **Scale cloud rendering when zoomed in.** If the remaining cost warrants splitting the pass, keep terrain and water at native resolution and composite reduced-resolution clouds with depth-aware upsampling. At 75% width and height there are 44% fewer cloud rays. Measure the extra compositing cost and inspect silhouettes.

For acceptance, compare the same camera paths with and without GPU sampling, including dry terrain, dense cloud, open lake, shallow shore, low sun and cutaway views. Record median and high-percentile whole-frame time and check image differences before changing defaults.
