// One translation unit shares the grid layout and material definitions.
#include <metal_stdlib>
using namespace metal;
#include "../src/simulation/weather_parameters.h"
#include "shared/materials.metal"
#include "shared/terrain.metal"
#include "shared/sun.metal"
#include "shared/atmosphere.metal"

#include "simulation/acoustics.metal"
#include "simulation/liquid.metal"
#include "simulation/initialize.metal"
#include "simulation/transport.metal"
#include "simulation/pressure.metal"
#include "simulation/diagnostics.metal"

#include "rendering/occupancy.metal"
#include "rendering/lighting.metal"
#include "rendering/overlays.metal"
#include "rendering/slice.metal"
#include "rendering/water.metal"
#include "rendering/terrain_mesh.metal"
#include "rendering/haze.metal"
#include "rendering/lake_rays.metal"
#include "rendering/volume.metal"
#include "rendering/clouds.metal"
#include "rendering/sky.metal"
#include "rendering/bounds.metal"
#include "rendering/ui.metal"
