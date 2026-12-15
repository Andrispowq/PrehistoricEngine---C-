# VXGI overhaul

The [rendering backlog](RENDERING_BACKLOG.md) tracks delivery. Preserve the synchronous path as the reference and keep the original [VXGI notes](VXGI_PLAN.md).

## Approved sequence

1. Make Visual Studio app builds request the shared resource project, including shader-only builds. Exercise a changed entry point, a changed shared include, a missing output and an unchanged build.
2. Measure fixed and moving views in Foundry, Midnight Sponza and the outdoor Courtyard. Keep camera, resolution, materials and exposure fixed per pair. Capture frames and separate tracing, propagation and composition timings.
3. Add a choice of scene scales and up to six camera-following volumes. Check grid snapping, memory limits, seams, cut handling and thin walls.
4. Cull submissions, stagger distant work, and reduce GPU snapshot copies. Retain the synchronous comparison mode. Validate moving geometry, stationary reuse and time to converge.
5. Check bounce energy, contact visibility, sky leaks, and directional radiance filtering. Compare hardware texture filtering and temporal reuse with the current packed snapshots. Preserve a safe fallback.
6. Reconstruct half-resolution light across edges, check rough reflections and motion stability, expose diagnostics in the editor, and run Vulkan and OpenGL integration checks.

## Design references

[Microsoft's project dependency guide](https://learn.microsoft.com/en-us/visualstudio/ide/how-to-create-and-remove-project-dependencies) describes project references and build ordering. [Khronos' shader targets](https://github.com/KhronosGroup/Vulkan-Tutorial/blob/main/attachments/CMakeLists.txt) keep dependency tracking with the shader compiler. Use the existing CMake graph for both workflows.

[Crassin et al.](https://research.nvidia.com/labs/rtr/publication/crassin2011givoxels/) motivate hierarchical cone filtering. [Dynamic Voxel-Based Global Illumination](https://onlinelibrary.wiley.com/doi/full/10.1111/cgf.15262) limits transport to a single diffuse bounce, a useful lower-cost comparison. [Including reflections in real-time voxel-based global illumination](https://www.sciencedirect.com/science/article/pii/S0097849325002900) separates camera-visible reflection work from the diffuse volume. Staggering trades freshness for bandwidth. Dense texture filtering trades additional memory and resource bindings for fewer manual buffer reads. Compare these costs before adopting a new representation.

## Presets and tradeoffs

| ID | Preset | Near width | Cells per axis | Near cell width | Levels | Cold lighting passes |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 0 | Reference | 256 | 128 | 2 | 4 | 4 |
| 1 | Compact (FPS game) | 32 | 64 | 0.5 | 4 | 2 |
| 2 | Interior (editor) | 48 | 64 | 0.75 | 6 | 2 |
| 3 | Outdoor | 128 | 128 | 1 | 6 | 2 |

Widths are world units. Distant grids have 64 cells per axis and double the preceding width. Presets leave the GI on/off switch alone. Pick a preset in the game settings or editor. The editor also exposes the selected grids, estimated memory, published snapshot bytes, near filtering mode and GPU timings. Published bytes exclude metadata and Vulkan texture uploads.

Reference uses synchronous propagation and packed samples. The other presets switch on staggered updates and hardware filtering. Turning off staggering also restores the reference tracing rules. Large jumps, scene changes and incompatible layouts refresh all levels. During movement, the near grid and one distant grid are checked per frame. Dirty grids inject direct light and gather a bounce from the previous world-space snapshot. After changes stop, distant grids and then the near grid refresh once. This bounds update cost but can retain stale light. The cold pass count does not cap total feedback depth over time.

Wide cones integrate coverage front to back. Directional mips help separate opposing faces, while secondary transport samples one isotropic mip for cost. Narrow reflections retain occupancy traversal. Rough dielectric reflections fade into the environment from roughness 0.45 to 0.65. The half-resolution filter weights receiver orientation and plane distance by local grid scale. Thin occluders and large footprints can still leak light. Compare these with the reference preset before changing exposure.

OpenGL reuses radiance textures. Vulkan caches the near diffuse grid and its six directional chains when supported, costing about 4 MiB at 64 cubed or 32 MiB at 128 cubed before allocation padding. Disable near texture filtering for a packed-buffer comparison. The cache may remain allocated until grid recreation.

## Measurement

Build the optional VoxelBenchmark target and run from FPSGame. Set VOXEL_WORLD to a world JSON path. VXFRAME rows report frame index, wall milliseconds, then geometry, injection, propagation, mip, trace and shading milliseconds, published snapshot bytes and the hardware-filter flag. GPU timers are delayed and overlap. Negative values denote unavailable samples. Compare frames 6 through 15 at rest and 18 through 39 in motion. Set VOXEL_PRESET to an ID above and set VOXEL_BUFFER to 1 to force packed sampling. Leave VOXEL_BUFFER unset for the preset default. This short run detects regressions and does not represent a sustained gameplay benchmark.

From the configured Windows developer shell at repository root, after a full Debug build, run

```powershell
cmake --build --preset debug --target VoxelBenchmark
Push-Location FPSGame
$env:VOXEL_WORLD = (Resolve-Path res/world/Foundry.json).Path
$env:VOXEL_PRESET = "1"
..\build\debug\bin\VoxelBenchmark.exe
Pop-Location
```

For the other views use [Courtyard](../FPSGame/res/world/Courtyard.json) or [Midnight Sponza](../PrehistoricEditor/res/world/sponza_midnight_gi.json).

## Debug measurements, 2026-12-15

Vulkan, RTX 2070 SUPER, 1280 by 720, validation on, bloom off, frame captures at 13 and 36. Each cell gives milliseconds for **original build / updated Reference / updated scene preset**. Lower is better. The camera moves 0.35 world units per frame. These short runs include capture overhead and GPU clock variation. The presets change multiple parameters together.

| Scene | Rest median | Moving median | Moving maximum |
| --- | --- | --- | --- |
| Foundry, Compact | 20.05 / 13.41 / 10.39 | 13.71 / 12.37 / 12.07 | 36.07 / 31.55 / 14.13 |
| Courtyard, Compact | 12.01 / 11.64 / 8.22 | 10.84 / 11.13 / 10.99 | 30.24 / 31.56 / 12.76 |
| Midnight Sponza, Interior | 36.64 / 37.66 / 39.23 | 37.46 / 38.66 / 45.70 | 127.21 / 124.45 / 53.44 |

The strongest result is lower peak cost. Sponza still regresses in typical frame time. At rest its median trace and shade times rose from 8.67 and 6.70 ms in Reference to 11.25 and 8.51 ms in Interior. Inspect broad cone steps beyond the near grid and full-resolution specular work next. Snapshot writes averaged 49.77 MiB per moving frame in Reference, 7.09 MiB in Compact and 5.58 MiB in Interior. Foundry with packed sampling alone measured 12.22 ms moving median versus 12.07 ms with hardware filtering. That difference is too small to establish a consistent win.

Foundry showed softer crate contacts and less rectangular floor tint. Midnight Sponza showed more of the arches and floor, with weaker saturated pools around the emitters. This is a visual comparison without a ground-truth render. Verify light leakage and feedback decay on controlled scenes before claiming physical accuracy.

## Build checks

Regenerate with the bundled Premake vs2022 action and reload the solution. Debug x64 MSBuild checks of FPSGame.vcxproj rebuilt one edited shader, rebuilt 56 entries after a shared include change, restored a missing model.frag.spv byte for byte and compiled zero shaders on the unchanged pass. The full solution and CMake Debug builds also passed. These checks cover MSBuild. The Visual Studio GUI fast up-to-date path needs a manual check.

The game, demo and editor each rendered a third frame in the standalone Vulkan build. The FPS map, GI toggle and editor movement preview checks passed on Vulkan and OpenGL, along with the scroll math and shader contract tests. No Vulkan validation errors appeared in the captured runs. The Vulkan loader reported overlay layer naming warnings and OpenGL reported missing uniforms in other shaders. Cold shader startup can be slow. The benchmark excludes startup. The full scroll readback suite and sustained Release performance remain unverified.
