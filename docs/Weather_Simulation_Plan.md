# Weather simulation with C++ and Metal

**First goal** — Heat a patch of ground in a 2D vertical slice of moist air. Watch a plume rise, cool and form a cloud. Turn off the heat and observe how the cloud changes.

**Longer-term goal** — Run a local 3D atmosphere on an Apple M1, with wind, terrain, rainfall and volumetric lighting. Treat this as an interactive physics experiment. Forecasting real weather would require additional modelling and validation.

## First coding session

1. Create a C++20 target with CMake, metal-cpp and GLFW or SDL3. Use a small Objective-C++ file if needed to attach the Metal layer to the window.
2. Allocate two 256 × 128 R32Float textures. Write a circle of dye into the first one.
3. Dispatch one Metal thread per cell. Copy the dye one cell to the right, wrapping at the horizontal boundary. Swap the textures and draw the new field on a fullscreen triangle.
4. Add pause, reset and single-step controls. After 256 steps the circle should return exactly to its starting position.

This checks texture coordinates, compute dispatches, buffer swaps and rendering before any fluid equations enter the picture.

## Roadmap

### 1. Build a 2D fluid solver

- [ ] Use an Eulerian grid. Each cell stays in place while air and its properties move through it. Take y as the vertical axis.
- [ ] Use a staggered MAC grid. For W × H cells, store pressure and dye at cell centres, horizontal velocity on (W + 1) × H faces and vertical velocity on W × (H + 1) faces.
- [ ] Start with periodic horizontal boundaries and zero normal velocity at the floor and ceiling. Apply these conditions consistently during sampling and pressure projection.
- [ ] Implement semi-Lagrangian advection. Trace each sample backwards through the velocity field, interpolate from the old texture and write into a separate texture.
- [ ] Project the velocity field to remove divergence. Add views for velocity, pressure, dye and divergence.

**Check** — A uniform wind should carry dye at the expected speed. Inject a local impulse and compare RMS divergence before and after projection. Increasing the pressure iteration count should generally reduce the residual.

### 2. Simulate dry convection

- [ ] Add a temperature field in Kelvin. Initialize it with an ambient temperature profile that decreases with height.
- [ ] Heat a narrow strip near the bottom. Apply buoyancy using the temperature difference from the surrounding air at the same height.
- [ ] Cool rising air and warm sinking air. Start with the dry adiabatic lapse rate.
- [ ] Render temperature relative to the ambient profile so the plume stands out.

**Check** — An unheated atmosphere at rest should stay still. With heating enabled, warm air should rise above the source and draw air in from the sides.

### 3. Form the first cloud

- [ ] Add water vapour and cloud liquid as mixing ratios in kg of water per kg of dry air.
- [ ] Initialize humidity from a chosen fraction of the local saturation mixing ratio. Add moisture near the heat source.
- [ ] Condense excess vapour and evaporate cloud liquid in dry air. Couple these changes to latent heating and cooling.
- [ ] Display relative humidity, cloud liquid and temperature side by side.

**Check** — Run the same experiment twice with different initial humidity. The moister plume should reach saturation sooner under comparable conditions. In an isolated cell, condensation and evaporation should preserve total water.

### 4. Move to 3D

- [ ] Start at 64 × 32 × 64, then try 128 × 64 × 128 in x, y, z order. At 100 m per cell the larger domain spans 12.8 km horizontally in each direction and 6.4 km vertically.
- [ ] Add the third face velocity, trilinear interpolation and a six-neighbour pressure stencil.
- [ ] Keep selectable 2D slices for debugging. Add a free camera and ray march through the cloud field.
- [ ] Add directional sunlight and cloud self-shadowing.

**Check** — Copy a 2D experiment uniformly along z with zero z velocity. The central slice should track the 2D solution within numerical tolerance.

### 5. Add terrain and precipitation

- [ ] Start with one ridge and a prevailing wind. Enforce zero flow through solid terrain.
- [ ] Vary heating and moisture over land and water. Add a day-night cycle.
- [ ] Convert cloud liquid above a threshold into rain at a configurable rate. Limit conversion to the available liquid.
- [ ] Transport rain with the wind plus a downward fall speed. Track water reaching the ground and allow evaporation into dry air.

**Check** — Look for rising air on the windward slope. Compare water stored in the air with surface input, precipitation, boundary fluxes and numerical losses.

### 6. Profile and refine

- [ ] Measure GPU time per pass with Xcode GPU Capture and Instruments. Track simulation steps per second separately from rendering FPS.
- [ ] Compare Jacobi with multigrid at a fixed divergence tolerance.
- [ ] Test threadgroup memory and reduced precision against a full-precision baseline.
- [ ] Evaluate limited MacCormack or BFECC advection if clouds smear too quickly.
- [ ] Investigate potential temperature, anelastic flow and Kessler warm-rain microphysics as the atmosphere model matures.

**Check** — Replay the same initial state and compare GPU time, divergence, water drift and cloud structure after a fixed number of steps.

## Implementation reference

### Simulation loop

C++ manages resources, parameters and command encoding. Metal kernels update the fields. Use a fixed simulation timestep initially and render the latest completed state independently.

```cpp
void Atmosphere::step(float dt) {
    applySurfaceHeatingAndMoisture(dt);
    advectVelocity(dt);
    advectTemperatureAndWater(dt);
    applyAdiabaticCooling(dt);
    adjustSaturation(dt);
    applyBuoyancy(dt);
    enforceVelocityBoundaries();
    computeDivergence();
    solvePressure(dt);
    subtractPressureGradient(dt);
    enforceVelocityBoundaries();
    updatePrecipitation(dt);
}
```

Keep old velocity components available until all components have been advected. If rain moves with the wind during water advection, apply only its extra settling motion in the precipitation pass.

### Fluid equations

Use metres, seconds and Kelvin internally. Let h be the cell width in metres and dt the timestep in seconds.

**Advection.** For a position measured in grid cells, sample the old field at the departure point.

```text
departure = position - velocity(position) * dt / h
newValue  = interpolate(oldField, departure)
```

Account for each field's half-cell offsets on the MAC grid. Start with a timestep that moves air roughly one cell or less per step for accuracy. Semi-Lagrangian interpolation can blur features and lose mass.

**Pressure projection.** Begin with incompressible flow under the Boussinesq approximation. Use constant reference density rho0 and represent thermal density differences through buoyancy. For a 2D interior cell with equal spacing, use the following steps.

```text
div = (uRight - uLeft + vTop - vBottom) / h
rhs = rho0 * div / dt
pNext = (pLeft + pRight + pTop + pBottom - h*h*rhs) / 4
uFace -= dt / rho0 * (pRight - pLeft) / h
```

Iterate the pressure update using separate read and write textures. Correct vertical faces analogously. Handle walls in the stencil and fix the arbitrary pressure offset by removing the mean or pinning a reference value.

### Temperature and moisture

Use these simplified starting equations with altitude y in metres and upward velocity v in m/s.

```text
ambientK = 288.15 - 0.0065 * y
temperatureK -= 0.0098 * v * dt
buoyancy = 9.81 * (temperatureK - ambientK) / ambientK
```

Interpolate buoyancy to vertical velocity faces before applying it. If you later transport potential temperature, remove the explicit dry cooling term to avoid counting expansion twice.

**Keep two pressures separate.** Projection pressure corrects velocity. Saturation needs absolute atmospheric pressure in pascals. A simple starting profile is an exponential atmosphere with an 8.5 km scale height.

```text
pressurePa = 101325 * exp(-y / 8500)
tempC = temperatureK - 273.15
es = 610.94 * exp(17.625 * tempC / (tempC + 243.04))
qs = 0.622 * es / (pressurePa - es)
```

For a signed amount dq of vapour condensed, apply the following local changes. Negative dq represents evaporation.

```text
vapour -= dq
cloudLiquid += dq
temperatureK += (2.5e6 / 1004) * dq
```

Limit dq to the available vapour or liquid. Because heating changes saturation, solve for dq using the updated temperature. A short bisection search can find where remaining vapour equals the new saturation mixing ratio. If all liquid evaporates first, stop there.

### GPU storage

| Field | Starting Metal format | Layout |
| --- | --- | --- |
| Velocity | R32Float per component | Separate face textures |
| Temperature, vapour, cloud liquid, rain | R32Float each | Cell centres |
| Projection pressure | R32Float | Two textures for Jacobi |
| Divergence | R32Float | Cell centres |
| Terrain height | R32Float | Horizontal 2D texture |

Budget roughly 64 bytes per cell for an initial estimate. Exact allocations depend on face counts, temporary textures, alignment and rendering resources.

| Grid in x × y × z | Cells | Estimated storage |
| --- | ---: | ---: |
| 64 × 32 × 64 | 131,072 | 8 MiB |
| 128 × 64 × 128 | 1,048,576 | 64 MiB |
| 256 × 128 × 256 | 8,388,608 | 512 MiB |
| 512 × 256 × 512 | 67,108,864 | 4 GiB |

### Cloud rendering

Intersect each camera ray with the simulation bounds. March from the entry point to the exit point, sampling cloud liquid at each step. Convert the mixing ratio to liquid mass per volume using dry air density, then scale it by a mass extinction coefficient.

```text
alpha = 1 - exp(-extinction * stepLength)
colour += transmittance * alpha * lighting
transmittance *= 1 - alpha
```

Start with transmittance equal to one and colour equal to zero. Stop when transmittance drops below 0.01 or the ray leaves the volume. Add the remaining transmitted sky colour. Later improvements include anisotropic scattering, blue-noise jitter, temporal accumulation and procedural fine detail.

## Suggested repository layout

```text
Weather/
├── CMakeLists.txt
├── src/
│   ├── main.cpp
│   ├── core/          # Window, camera and Metal context
│   ├── simulation/    # Grid, atmosphere and settings
│   └── rendering/     # Debug slices, volume and terrain
├── shaders/
│   ├── simulation/    # Advection, projection and thermodynamics
│   └── rendering/     # Field display, volume and sky
└── tests/             # Small reference grids and regression cases
```

Use Apple SIMD for host-side vectors and Dear ImGui for controls. Keep a small CPU reference implementation of the grid operators to compare against GPU outputs.

## Reading order

1. Jos Stam's *Stable Fluids* for semi-Lagrangian advection and projection.
2. Eulerian MAC grids and the Helmholtz–Hodge decomposition for pressure correction.
3. Boussinesq buoyancy, potential temperature and moist convection for cloud formation.
4. Beer–Lambert extinction and Henyey–Greenstein scattering for volumetric lighting.
5. Kessler warm-rain microphysics and multigrid solvers for later refinements.
