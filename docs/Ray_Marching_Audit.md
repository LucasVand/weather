# Release ray marching audit

The most promising change for wet weather is to distinguish trace amounts of liquid from visible surfaces. The easiest change to validate first is to compile the normal weather shader without field and slice paths. The multilevel hierarchy and deferred lake shading from [earlier experiments](Volume_Performance.md) are already active.

## Measurements

Temporary offscreen harness on the local Mac, Release C++ and Metal (-O3), 1920 × 1080 BGRA8. The harness used the application renderer with stage sampling disabled and timed a complete draw command using Metal GPU end minus start times. Each column uses a frozen state and camera, six warmups, then the median of 20 serial draws. The starting state uses reset defaults. The wet state starts at 95% humidity and advances 480 steps in 48 batches of ten. Zoom is six wheel increments. No simulation, display wait or presentation is timed. These results describe GPU draw time, not frame rate or isolated fragment time.

Each row changes just one thing. The first and last controls show timing drift. Removing code can affect scheduling, register allocation and early exits. Differences cannot be added together.

| Temporary variant | Start ms | Start zoom ms | Wet ms | Wet zoom ms |
|---|---:|---:|---:|---:|
| Release | 1.24 | 3.45 | 9.78 | 39.57 |
| Exclude overlay and slice paths at compile time | 1.15 | 3.32 | 9.24 | 36.11 |
| Nearest cloud filtering | 1.25 | 3.39 | 9.80 | 38.31 |
| Guard terrain read with solid flag | 1.19 | 3.47 | 9.77 | 39.52 |
| Bypass all liquid intervals, keep block masks | 1.06 | 2.48 | 4.47 | 17.03 |
| Stop at 3% remaining transmission instead of 1% | 1.15 | 3.42 | 9.92 | 38.11 |
| Omit reflected shore trace | 1.06 | 3.03 | 9.43 | 37.42 |
| Omit refracted bed trace | 1.14 | 3.23 | 9.74 | 40.46 |
| Zero main cloud sample | 1.13 | 3.28 | 9.41 | 34.68 |
| Omit haze | 1.12 | 3.07 | 10.87 | 39.42 |
| Release repeat | 1.19 | 3.42 | 11.10 | 40.58 |

## Primary traversal and liquid

Readback of the actual GPU hierarchy showed the following counts out of 16,384 blocks of 4 × 4 × 4 cells. Counts are for the entire domain, not a camera-weighted sample.

| Flag | Start | Wet |
|---|---:|---:|
| Cloud or rain in block | 0 | 5,033 |
| Cloud or rain including filter padding | 0 | 7,526 |
| Positive liquid | 328 | 7,070 |
| Filtered air or liquid | 328 | 10,071 |
| Potential shadow caster | 3,611 | 7,826 |

In the wet state every 32³ node contains liquid. The primary ray can still skip smaller empty blocks. At 4³, 2,545 blocks are active solely because of liquid. In mixed blocks a single wet voxel enables water tests for the entire block. The tiny amounts matter even when the filtered cloud texture is unchanged.

Of 369,362 positive liquid cells, only 44,062 exceeded 0.000001 mm, 9,569 exceeded 0.01 mm, and 5,795 exceeded 1 mm. The starting scene had 5,739 positive cells, all above 1 mm. The following independent probes used a 0.000001 mm (1 nm) cutoff and left simulation and occupancy unchanged. Pixel comparisons use the largest absolute RGB channel difference per pixel on the 0–255 scale.

| Wet zoom probe | Median ms | Pixels differing by >2 | Maximum difference |
|---|---:|---:|---:|
| Release | 38.51 | 0 | 0 |
| Skip entire liquid interval below or at cutoff | 28.24 | 242,398 | 61 |
| Skip just wet shading for those cells | 31.66 | 28,112 | 85 |
| Ignore those cells only when ending haze | 38.73 | 239,372 | 24 |
| Compile out overlay and slice paths | 36.23 | 0 | 0 |
| Release repeat | 38.41 | 0 | 0 |

### Implementation order

1. In `shaders/rendering/volume.metal`, specialize the view check, overlay exit condition, overlay sampling and final haze guard using the existing template parameter. The renderer already picks the pipeline in `src/rendering/renderer.cpp`. The specialized weather variant matched RGB exactly in all four views. Verify switching fields and slices before shipping. No extra rays or intermediate targets are needed.
2. Fix subcell water intersection precision in `waterInterval` and its caller. At the default scale 1 nm is 1e-11 of a cell. The slab hit is calculated from the grid origin while the cell exit accumulates DDA increments. Even a nominally zero thickness can leave a positive difference from rounding. This is a plausible cause to test. Compute partial thickness locally relative to the crossed face, enforce the geometric thickness bound for nonparallel rays, and test parallel rays separately. Keep genuine shallow films and pool interpolation. Currently any positive wet length can end haze immediately and trigger reflection work. Test a separate criterion for terminating haze based on a visible surface or accumulated attenuation. The image differences above rule out silently applying the cutoff as an equivalent optimization.
3. After settling the visual rule, add a render-only liquid bit to the existing hierarchy in `occupancy.metal`. Use it for both skipping and water intersections. Retain the exact flag for diagnostics and liquid overlays, preserve simulation mass, and account for water scale changes on paused frames. Include neighboring contributions where pool interpolation requires them. Recheck grazing views, wet ground, basin edges, rain and sunrise in motion. The cutoff timings exclude potential larger block skips.
4. For dense cloud coverage, test a tighter trilinear halo. The current level-two builder gathers 64 two-cell nodes covering an 8³ region for a 4³ block. Filtering requires only the directly adjacent cell layer, a 6³ region. Prototype boundary masks or a separate dilation pass and include construction time. The extra 2,493 filtered blocks include necessary neighbors, so this is an upper bound on possible removals. If still limited, test depth-aware reduced resolution for cloud radiance and transmission with native water, terrain and edge fallback. Include reconstruction cost.

## Other ray paths

- **Lake rays** in `water.metal` already run after the main walk and skip solid-free regions up to 16³. In the starting close-up, omitting the reflected ray saved about 0.4 ms and the bed ray about 0.2 ms. Test a conservative maximum solid height per horizontal tile for upward rays before reducing the 96-face budget. Keep the refracted bed and sky glint. These rays alone do not explain the wet slowdown.
- **Sun shadows** in `lighting.metal` are computed during volume preparation, outside the draw measurements. A clear 4³ node currently skips material reads but advances only one 1.5-cell sample. Jump to the first sample outside an empty parent using the ShadowCasters mask and an integer sample count. Preserve sample phase, optical-depth termination and grazing boundary ties. Compare visibility textures and illumination time separately. Revisit the 128-sample limit before increasing grid size.
- **Haze** in `haze.metal` takes ten samples across clear air too. Removing it had inconsistent benefit in wet scenes. When direct light is zero, the visibility term vanishes. Test bypassing those texture reads and integrating the exponential density analytically with a horizontal-ray limit. Check dusk gradients and avoid using air occupancy to skip haze.
- **Sky** in `sky.metal` already integrates 14 samples per 256 × 128 lookup texel only when the hour changes. Orbiting reuses the lookup. Consider time interpolation only if the sky update measures high during time acceleration.
- **Fields and slices** use `weatherFields`. Dense fields need clear cells. For repeated wind and humidity views, benchmark a scalar cache updated on field changes to avoid recomputing centered velocity or saturation for every pixel crossing. Preserve full-depth accumulation. Slices and dye are direct samples.
- **Acoustic pressure** in `simulation/acoustics.metal` walks individual cells and accumulates positive and negative signal. Weather occupancy is unrelated. Only consider a separate pressure deviation mask if this mode is costly. Skipping exactly neutral regions must still respect solid hits and path length. Opacity alone cannot terminate the ray safely because later samples can change the color ratio.

The secondary paths beyond the weather draw probes are source-level recommendations. Validate changes separately with Release GPU timestamps for the affected pass and unsampled whole draws, then compare moving cameras and a running solver. No Release register spill count was measured.

## Results after implementing the first three changes

The weather shader now specializes away field and slice handling. A separate occupancy bit tracks drawable liquid above 0.01 mm after supported-water scaling. The exact positive-liquid bit still drives the diagnostic overlay. A water segment ends haze at a path length of 3 cm, matching the distance at which thin-film reflection reaches full strength. The solver retains all water.

Two alternating runs using the measurement setup above gave these median GPU draw times. Both shaders used the updated hierarchy, with the original shader reading only the original flags. This comparison excludes hierarchy construction and simulation costs.

| Scene | Original ms | Updated ms |
|---|---:|---:|
| Start | 1.18 / 1.20 | 1.26 / 1.21 |
| Start zoom | 3.45 / 3.39 | 3.51 / 3.47 |
| Wet | 9.67 / 9.78 | 5.90 / 5.69 |
| Wet zoom | 39.20 / 39.64 | 21.18 / 21.32 |

The starting zoom image had 19 pixels differing by more than two RGB levels. In wet zoom, the revised haze and water treatment changed 256,667 pixels by more than two levels. The mean absolute channel difference was 0.83 out of 255 with a maximum of 61. The lake appeared smoother in the comparison. These were still views, with no temporal stability measurements.

## Sun-aligned shadow map follow-up

The independent visibility walks described above have been replaced. During daylight, the GPU filters per-cell transmission along parallel sunlight rays, accumulates a 3D map of incoming light and resolves it into the world lighting texture. Two private R16Float volumes add 4 MiB at 128 × 64 × 128. The existing equinox sun has equal absolute Y and Z components. This allows the sweep to choose X or Y as its dominant axis. A different sun model could require Z sweeps as well.

The **Sun transmission**, **Volumetric shadow map** and **Resolve volume lighting** rows in the simulation profiler time these steps. At night only the resolve runs. Camera motion while paused reuses the last volume. Haze samples the same full-resolution visibility as the other effects.

Release GPU command timings in milliseconds at 10:00 solar time, with 20 measurements per case. Each lighting update used a small hour change and zero solver steps. Draws used the frozen 1920 × 1080 zoomed camera. Updates and draws were timed separately, excluding presentation.

| Scene | Old update | New update | Old draw | New draw |
|---|---:|---:|---:|---:|
| Start | 0.84 | 1.35 | 3.47 | 3.38 |
| Wet | 0.98 | 1.25 | 21.77 | 20.96 |

The map provides incoming sunlight for every air cell. It costs more to update on this grid, especially under clear skies. These short runs do not establish an overall frame rate gain or performance at larger grid sizes.

## Separate water, cloud and haze draws

The normal weather view uses three fragment pipelines. Water traces exact voxel boundaries, including partial pools, and produces premultiplied color, opacity, an opaque depth limit and a haze limit. The cloud draw uses the water result directly on the GPU tile. Haze integrates ten fixed samples and composites the result over the sky. The two offscreen attachments cost about 23.7 MiB at 1080p. They resize with the terrain target. Diagnostic overlays retain their separate path.

Rain shares the filtered extinction and light lookup with clouds. Evaluating both along the same ray preserves their mutual attenuation. The cloud shader culls its triangle when the hierarchy roots are clear. In occupied air it evaluates four samples 0.75 cells apart per loop iteration, skips empty 8³ blocks and computes RGB lighting once after the march. This reduces branching frequency. Hardware SIMD utilization was not measured. Haze uses a density recurrence and skips direct-light lookups at night.

### Measurements

Release on Apple M1, 1920 × 1080 offscreen, six warmups, median of 20 serialized GPU draw commands per view. No simulation or presentation in the measured commands. Clear uses the reset scene. Wet starts at 95% humidity and advances 480 steps. Both were lit near 10:00 local solar time.

| View | Combined shader (ms) | Split draws (ms) |
|---|---:|---:|
| Clear | 1.22 | 1.45 |
| Clear zoom | 3.48 | 3.42 |
| Wet | 5.63 | 2.59 |
| Wet zoom | 21.26 | 8.20 |

In wet zoom, one occupancy check per cloud sample took 10.20 ms for the whole draw. A uniform march without local skipping took 9.26 ms. Checking blocks every four samples took 8.22 ms in that experiment. Limiting the water hierarchy to 8³ or 4³ increased the draw to 9.66 and 12.37 ms respectively, so water retains its full hierarchy.

With sampling enabled, the GPU stores and reloads the tile attachments between the water and cloud encoders for independent timestamps. Mean wet zoom times were 3.73 ms for water, 3.74 ms for clouds and rain, and 0.62 ms for haze and compositing. These timings include profiling overhead. All eight daytime and evening RGB frames matched between sampled and unsampled runs.

The regular cloud step changes sample positions. Water and air are composited as layers, so thin transparent films mixed with clouds are approximate. Against the original renderer, the wet zoom image had a mean absolute RGB channel difference of 0.165 out of 255 and a maximum difference of 39. The clear views differed by at most one level. Check moving silhouettes and underwater views separately when changing the stepping or compositing rules.

## Lake ray compaction

The ordinary water draw appends only terminal lake hits. Thin films use local shading and the diagnostic field renderer retains inline lake shading. Each queue entry contains the grid-space intersection, sampled shadow factor and pixel coordinates. The worst case is one 20-byte record per pixel (39.55 MiB at 1920 × 1080). Only two 32-bit counters are cleared between frames.

An atomic fetch-add assigns a unique index to each hit. Every 64th entry increments the indirect dispatch width, including index zero. The GPU launches a single compute pass after clouds and before haze. Its last group bounds-checks the count. Each thread blends its lake result behind the premultiplied foreground at its own pixel. The render panel measures **Water and hit queue** and **Reflection + refraction** separately. The tiny queue reset blit is outside those encoder timestamps.

At 1080p the default view queued 16,886 hits (264 groups), and six zoom increments queued 97,900 (1,530 groups). A separate stress test aimed directly at the lake filled all 2,073,600 slots, then looking away produced zero hits and zero groups. A prototype that reserved slots per SIMD group overcounted hits at triangle boundaries and was discarded.

In a temporary comparison using the same queue, separate reflection and refraction dispatches took 8.81 ms for the complete wet zoom draw versus 8.27 ms with one dispatch. The split also required another intermediate blend. The combined kernel shares point reconstruction, lighting and Fresnel inputs. Compaction avoids running a full-screen compute grid, but the earlier inline shader already skipped secondary rays for dry pixels. Measure complete frame cost before assuming fewer dispatched threads will speed up the draw.
