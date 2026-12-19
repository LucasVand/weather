# Humidity and cloud formation at 993b955

The [default humidity fraction](../src/simulation/simulation_settings.hpp#L13) initializes every air cell to 82% of its local saturation mixing ratio. [Initialization](../shaders/simulation/initialize.metal#L45) varies the amount of vapour with altitude but gives every height the same relative humidity (RH). No cloud water or rain is present at reset.

## Measurements

A temporary Metal readback probe ran the Release solver with 128 × 128 × 64 cells, 100 m spacing and two seconds per step. It sampled air cells only, using the [overlay formula](../shaders/rendering/overlays.metal#L28) before color mapping. A column counted as cloudy if any cell exceeded 0.01 g/kg of cloud water. This analysis threshold excludes traces and does not measure rendered opacity. Each entry is a snapshot from a single run.

| Run | Cloudy columns at 5 min | Cloudy columns at 60 min | Mean RH at 60 min | Air cells ≥95% RH at 60 min |
|---|---:|---:|---:|---:|
| Generated terrain, defaults | 5.73% | 6.38% | 82.22% | 0.86% |
| No evaporation | 5.73% | 5.37% | 82.02% | 0.68% |
| Initial humidity 0.65 | 0% | 0.81% | 65.66% | 0.07% |
| Glacier Pass, defaults | 15.55% | 8.60% | 82.53% | 2.11% |

At five minutes on generated terrain, disabling both heating and evaporation left 5.46% of columns cloudy. Setting wind to zero with normal heating and evaporation gave 0%. Increasing pressure iterations from 16 to 64 with default forcing gave 5.56%. These comparisons implicate the initial moisture and terrain-driven lifting in early cloud formation. They do not isolate steady mountain lift from the initial adjustment of the wind field.

At one hour the default top layer averaged 86.1% RH even with evaporation disabled. No top-layer cells crossed the cloud threshold at any sampled time. The default water budget drift was about 0.000001 mm. Conservation alone cannot validate local cloud placement.

## Priorities for realism

1. Give the lower atmosphere and free atmosphere separate humidity controls with a smooth transition. Use the same profile for initial vapour and the buoyancy reference in [transport](../shaders/simulation/transport.metal#L125). Compare vertical RH profiles and cloud bases before choosing defaults.
2. Test a wind field adjusted to terrain before starting moisture transport. The current initialization blocks east faces but starts air elsewhere with a uniform horizontal velocity.
3. Replace the fixed meadow heating patch with material-dependent heating. Check vertical mixing around imported lakes because [projection](../shaders/simulation/pressure.metal) assumes water at layer 4. Inspect the closed lid and horizontally wrapping boundaries during longer runs.
4. Compare numerical RH slices with the volume overlay. The overlay blends multiple cells along each ray, and slice gain can saturate the color scale. Neither directly measures how much of the domain is saturated.

## Follow-up with adjustable conditions and material heating

The earlier measurements describe the old solver. The new default starts at 78% RH through 1 km and falls to 25% at 6 km. Air starts at rest with a target wind of 5 m/s from the west. On the generated 128 grid, peak vertical speed after one minute fell from 7.1 to 2.0 m/s.

These one-hour snapshots use the same cloud threshold as above, 16 pressure iterations and batches of 30 steps sharing one shadow field. The interactive default updates shadows every step, so exact results can vary. A low domain mean includes dry air aloft and says little about humidity near the ground. The comparison measures the combined changes and does not establish forecast accuracy.

| Terrain | Mean RH | Air cells ≥95% RH | Cloudy columns |
|---|---:|---:|---:|
| Generated 128 | 46.46% | 0.10% | 0.63% |
| 64-coral-atoll.gz | 48.02% | 0.00% | 0.00% |
| 64-mesa-springs.gz | 45.92% | 0.00% | 0.00% |
| 64-mirror-crater.gz | 46.76% | 0.00% | 0.00% |
| 128-braided-delta.gz | 47.38% | 0.00% | 0.00% |
| 128-glacier-pass.gz | 43.16% | 0.02% | 0.07% |
| 128-volcanic-isles.gz | 47.01% | 0.00% | 0.00% |
| 256-fjord-coast.gz | 43.36% | 0.42% | 3.43% |
| 256-great-rift.gz | 43.74% | 0.60% | 5.17% |
| 256-inland-sea.gz | 44.06% | 0.72% | 5.35% |

## One-hour rain band comparison

A temporary Metal readback probe ran Converging rain band on generated 128 × 128 × 128 terrain, starting at 10:00 with 16 pressure iterations. Each run advanced 1,800 two-second steps, updating lighting every 30 steps. For each cloudy column, the base is the centre of the lowest cell above 0.01 g/kg of cloud water, measured from the top of local terrain or mapped water. Rain is accumulated deposition averaged over the world.

| After one hour | Original at 9a14efb | Drier surface, elevated moisture, shear and mixing |
|---|---:|---:|
| Median cloud base | 150 m | 1,650 m |
| 10th–90th percentile | 50–950 m | 50–2,450 m |
| Cloudy columns | 15.32% | 34.20% |
| Rain reaching surface | 0.3629 mm | 0.0057 mm |

The cloud layer rises in this case, but the drier lower atmosphere and revised forcing also leave much less rain at the surface. The lowest clouds can still touch terrain. These snapshots compare all changes together and do not establish a general cloud height or rain rate. The earlier fixed-lake-level assumption has been replaced with a distance from local ground cached on reset.

## Rain band wind arrows at 66feb23

On the same generated 128³ grid, the wind overlay samples four heights above the world floor. At 1.65 km, 52 of 64 sample positions were air. After one minute, 22 had southward flow. After one hour, only four did. At that hour the mean northward component was +1.74 m/s in the southern half and +1.23 m/s in the northern half. At 4.85, 8.05 and 11.25 km all 192 samples had northward flow. These counts use centred parcel velocities at the arrow positions before camera occlusion.

The prescribed opposing flow is a target relaxed over 180 seconds, tapering to zero at 3.8 km. It does not guarantee sustained head-on flow after pressure correction and transport. Speed colours alone cannot distinguish directions. A height-selectable arrow layer would make the lower flow easier to inspect.

## Rain band with a stream-function circulation

On the same generated 128³ grid, the updated preset produced the following mean northward velocities at the original arrow sample positions after 1,800 steps. Negative values indicate southward motion.

| Altitude | Southern half | Northern half |
|---|---:|---:|
| 1.65 km | +1.76 m/s | −2.09 m/s |
| 2.45 km | +0.74 m/s | −0.83 m/s |
| 4.85 km | −2.69 m/s | +2.70 m/s |

The lower flow converged and the upper flow returned outward. Averaged across air cells within 750 m of the centre line at 2.45 km, uplift was 1.73 m/s at 15 minutes and 0.08 m/s at one hour. A circulation target does not guarantee a persistent updraft at every point. At one hour the median cloud base was 2,150 m above local terrain, 68.52% of columns contained cloud and mean accumulated surface rainfall was 1.34 mm. This run used 30-step batches and changed both the forcing and the initial humidity profile.
