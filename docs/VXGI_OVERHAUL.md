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

Widths are world units. Distant grids have 64 cells per axis and double the preceding width. Presets leave the GI on/off switch alone. Pick a preset in the game settings or editor. The editor also exposes the selected grids, estimated memory, published snapshot bytes, filtering mode and GPU timings. Published bytes exclude metadata and texture uploads on both backends.

Reference uses synchronous propagation and packed samples. The other presets switch on staggered updates and hardware filtering. Turning off staggering also restores the reference tracing rules. Large jumps, scene changes and incompatible layouts refresh all levels. During movement, the near grid and one distant grid are checked per frame. Dirty grids inject direct light and gather a bounce from the previous world-space snapshot. After changes stop, distant grids and then the near grid refresh once. This bounds update cost but can retain stale light. The cold pass count does not cap total feedback depth over time.

Wide cones integrate coverage front to back. Directional mips help separate opposing faces, while secondary transport samples one isotropic mip for cost. Narrow reflections retain occupancy traversal. Rough dielectric reflections fade into the environment from roughness 0.45 to 0.65. The half-resolution filter weights receiver orientation and plane distance by local grid scale. Thin occluders and large footprints can still leak light. Compare these with the reference preset before changing exposure.

OpenGL reuses its near radiance textures. Vulkan caches the near diffuse grid and its six directional chains when supported, costing about 4 MiB at 64 cubed or 32 MiB at 128 cubed before allocation padding. The Vulkan cache can remain allocated until grid recreation.

Both backends store the other diffuse grids in two RGBA16F 3D textures, one isotropic and one with six directional chains per grid. Each 64³ grid adds about 4 MiB, or 12 MiB for Compact and 20 MiB for Interior and Outdoor beyond the previous allocation. A newly enabled cache receives the whole snapshot. Subsequent copies follow the lighting work mask, including deferred bounces. The shader clamps the stacked axis to texel centres separately at each mip before interpolating between levels. Wide cones stop at the ray exit from the outer grid. This preserves the full trace footprint and sky contribution. Occupancy, propagation and far reflection sampling still use the packed buffer.

Vulkan skips back-facing point lights. With single-sample screen reflections, the lit receiver records visibility for the first ten lights in its unused radiance alpha. The stored integer is one plus the blocked-light mask so a cleared pixel cannot count as a hit. The main pass can identify the winning opaque surface by depth and stencil. Otherwise it checks the half-float position and normal before reusing those bits. Unmatched receivers, extra lights, water captures and MSAA use the ordinary visibility trace.

### Vulkan receiver depth and point-light reuse

Single-sample rendering prefers sampled D32S8 where available. This can increase depth attachment storage even with reflections off. With VXGI and screen reflections enabled, the [renderer](../PrehistoricEngine/src/engine/platform/vulkan/rendering/VKRenderer.cpp) checks that the entire opaque list participated in the lit receiver pass. Wireframe, mixed opaque lists and unsupported depth formats retain normal depth clearing. Water captures have separate depth and use the ordinary pipeline.

The lit receiver stamps a stencil bit on depth passes. The main scene loads depth and stencil after the screen traces. [Opaque draws](../PrehistoricEngine/src/engine/platform/vulkan/rendering/pipeline/VKGraphicsPipeline.cpp) use the same vertex stages, transforms, coverage and order in both passes. The first equal-depth fragment consumes the bit, so a later coincident surface cannot replace it. Background pixels have no bit. Transparent and 2D draws restore their regular pipelines. Keep this invariant when changing sorting, displacement, clipping or material coverage.

Only that replay pipeline specializes [PBR shading](../PrehistoricEngine/res/shaders/vulkan/pbr/shade.glsl) to trust the mask directly. It skips occluded lights before evaluating their BRDF. Visible light response, emission, ambient occlusion, indirect light and reflection corrections retain their original precision. The receiver RGB remains the reflection source. A trial composing from that half-float RGB saved about another 0.45 ms in Midnight Sponza but changed tens of thousands of pixels in brighter scenes, so it was excluded.

On hardware supporting fragment stores and atomics, set `VOXEL_COUNTS=1` for Vulkan diagnostics. Each `VXVIS` row contains eight counters for lit receivers followed by the same eight for main PBR draws, per PBR shader per submitted frame. In order they count fragments passing early tests, nonfinite normals, mask matches, position misses, normal misses after a position match, point-light visibility calls, traversal iterations and exhausted traversals. Water captures are excluded. The 32-bit counters can wrap under extreme loads. Unset the variable for timing runs to remove atomics and synchronous readback.

## Measurement

Build the optional VoxelBenchmark target and run from FPSGame. Set VOXEL_WORLD to a world JSON path. VXFRAME rows report frame index, wall milliseconds, then geometry, injection, propagation, mip, trace and shading milliseconds, published snapshot bytes and the hardware-filter flag. The last four fields give receiver shading (Vulkan) or screen reflections (OpenGL), texture upload and total cascade update in milliseconds, followed by estimated voxel storage in bytes. GPU timers are delayed. The update includes geometry, lighting, propagation and publication, so avoid summing overlapping timings. Negative values denote unavailable samples.

Compare frames 6 through 15 at rest and 18 through 39 in motion. Set VOXEL_PRESET to an ID above and set VOXEL_BUFFER to 1 to force packed sampling. Leave VOXEL_BUFFER unset for the preset default. VOXEL_FRAMES defaults to 40. With 256 frames, the camera reverses every 24 steps and frames 64 through 255 cover four full cycles after warm-up.

OpenGL supports two optional diagnostics. VOXEL_COUNTS=1 emits VXSAMPLES rows with the frame number and diffuse sample counts at grid 0, grid 1 and all remaining grids combined. These count logical samples, including edge blends. VOXEL_CAPTURE_DIR selects an existing directory for frames 13 and 36 in PPM format. Leave both unset for timing runs to avoid readback stalls. Vulkan captures use the Vulkan SDK screenshot layer.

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

## P0–P2 follow-up, 2026-12-15

The measurements below compare the camera-following overhaul on FPS-game at 857edd1 with the timing, visibility and filtering changes. They use the same RTX 2070 SUPER at 1280 by 720, one sample, bloom off, Compact in Foundry and Courtyard, and Interior in Midnight Sponza. Each pair is **before → after** in milliseconds. The old 45.70 ms Sponza result above is historical. The new short Debug comparison with screenshots was 43.84 → 34.07 ms. The point-light changes alone measured 43.11 ms and matched all six baseline images exactly.

Debug without screenshots, frames 64–255, one run per configuration

| Backend and scene | Moving median | Moving p95 | Diffuse GPU median |
| --- | ---: | ---: | ---: |
| Vulkan Foundry | 10.53 → 9.30 | 12.61 → 11.93 | 2.59 → 0.88 |
| Vulkan Courtyard | 8.67 → 8.60 | 10.36 → 9.48 | 2.58 → 0.82 |
| Vulkan Sponza | 42.86 → 33.27 | 50.17 → 40.95 | 11.42 → 1.99 |
| OpenGL Foundry | 12.06 → 10.51 | 15.90 → 15.00 | 3.50 → 0.84 |
| OpenGL Courtyard | 10.94 → 8.99 | 14.65 → 13.30 | 3.62 → 0.87 |
| OpenGL Sponza | 44.82 → 31.56 | 53.28 → 40.36 | 16.92 → 2.87 |

Separate OpenGL counters on frames 18–39 placed 43.5% of Foundry, 48.7% of Courtyard and 60.2% of Sponza diffuse samples outside grid 0. Sponza's median texture upload cost was 0.10 ms on Vulkan and 0.38 ms on OpenGL. The main Vulkan shading pass still took 8.52 ms, plus 3.95 ms for lit receivers. OpenGL's composite timer covers different work.

Release with the game’s 120 FPS setting, no screenshots. The short comparison uses frames 18–39 from the original executable with its original shaders and the updated benchmark. Vulkan values are the median of four run medians. OpenGL has one pair. The longer run uses frames 64–255 of the updated executable.

| Backend and scene | Short moving median | Updated sustained median | Updated sustained p95 |
| --- | ---: | ---: | ---: |
| Vulkan Foundry | 8.38 → 8.45 | 8.51 | 9.50 |
| Vulkan Courtyard | 8.37 → 8.47 | 8.43 | 9.88 |
| Vulkan Sponza | 28.65 → 18.67 | 18.54 | 21.59 |
| OpenGL Foundry | 10.76 → 8.62 | 8.44 | 10.32 |
| OpenGL Courtyard | 11.09 → 8.50 | 8.51 | 10.36 |
| OpenGL Sponza | 33.03 → 18.82 | 18.55 | 22.98 |

The first original Vulkan Release Sponza run was unusually fast at 19.20 ms with a 2.40 ms trace. The other three originals took 28.55–29.15 ms with an 11.31–11.39 ms trace. Updated runs took 18.25–19.10 ms. The reason for that spread is unresolved. The 120 FPS limit gives a nominal 8.33 ms frame interval in the lighter scenes.

To check the effect of the frame limit, a separate Release run used a scratch copy of FPSGame resources with `framework.window.maxFPS` set to 360, VSync off and the same scene presets. The table uses one paired run per scene with no captures or sample counters. Compare within each pair since the frame limit also affects the update loop.

| Backend and scene | Moving median, frames 18–39 | Reduction | Moving p95, frames 18–39 | Updated median, frames 64–255 |
| --- | ---: | ---: | ---: | ---: |
| Vulkan Foundry | 6.27 → 4.29 | 31.6% | 7.73 → 5.80 | 3.41 |
| Vulkan Courtyard | 5.68 → 3.47 | 38.9% | 8.21 → 4.46 | 3.23 |
| Vulkan Sponza | 28.71 → 18.55 | 35.4% | 31.55 → 21.01 | 18.55 |
| OpenGL Foundry | 10.53 → 7.87 | 25.2% | 14.90 → 11.64 | 6.91 |
| OpenGL Courtyard | 11.20 → 8.33 | 25.7% | 15.08 → 11.56 | 6.91 |
| OpenGL Sponza | 32.94 → 19.42 | 41.1% | 38.01 → 23.99 | 18.85 |

Quality check against pre-change shader outputs at frames 13 and 36 in each scene, separately per backend. Mean absolute differences stayed below 0.011 on an 8-bit channel scale. Vulkan's largest difference was four levels, with six pixels exceeding two levels in moving Sponza. The OpenGL maximum was two levels. This checks selected final images only. It cannot establish physical accuracy or exclude rare disocclusion, thin-wall and temporal artifacts.

## Vulkan shading measurements, 2026-12-16

Release, RTX 2070 SUPER, 1280 × 720, one sample, VSync and bloom off, scratch 360 FPS cap. The reference build used the previous shading path at c0a6e8f with the new diagnostic option disabled. Each column pools frames 64–255 from paired runs with the order reversed on the second pair. Sponza used three pairs with Interior, and Foundry and Courtyard used two each with Compact. All values are milliseconds, reference → updated. Captures and counters ran separately.

| Scene | Median | p95 | Maximum | Receiver GPU median | Main GPU median |
|---|---:|---:|---:|---:|---:|
| Foundry | 3.45 → 3.38 | 4.64 → 4.62 | 5.00 → 5.88 | 0.075 → 0.066 | 0.44 → 0.40 |
| Courtyard | 3.50 → 3.42 | 4.67 → 4.64 | 9.92 → 4.93 | 0.077 → 0.076 | 0.48 → 0.48 |
| Midnight Sponza | 18.15 → 12.80 | 21.15 → 15.74 | 28.77 → 16.59 | 3.94 → 3.93 | 8.54 → 3.23 |

Sponza's moving median fell 29.5%. The controls normally have reflections off and show small median variation. Single worst frames are noisy. On Sponza frame 36 main PBR fragments fell from 1,217,560 to 921,600. Over frames 18–39 the previous match rate was 1.21%, with about 2.51 million point-light visibility calls per frame in main shading. All visible fragments matched on replay and no main-pass point-light rays remained for the three lights. The receiver still traces them. Both paths counted 13 nonfinite normals on frame 36.

Frames 13, 18, 24, 30, 36 and 39 matched byte for byte in all three stock scenes. Extra checks covered coincident geometry, the mirror, zero and eleven lights, reflections disabled, 4× MSAA, and forced reflections in brighter scenes. Two stress cases varied between reference runs (Courtyard with reflections forced on and eleven-light Sponza). Repeated reference and updated captures matched in both. These comparisons cover the sampled views and GPU only.

## Build checks

Regenerate with the bundled Premake vs2022 action and reload the solution. Debug x64 MSBuild checks of FPSGame.vcxproj rebuilt one edited shader, rebuilt 56 entries after a shared include change, restored a missing model.frag.spv byte for byte and compiled zero shaders on the unchanged pass. The full solution and CMake Debug builds also passed. These checks cover MSBuild. The Visual Studio GUI fast up-to-date path needs a manual check.

The game, demo and editor each rendered a third frame in the standalone Vulkan build. The FPS map, GI toggle and editor movement preview checks passed on Vulkan and OpenGL, along with the scroll math and shader contract tests. No Vulkan validation errors appeared in the captured runs. The Vulkan loader reported overlay layer naming warnings and OpenGL reported missing uniforms in other shaders. Cold shader startup can be slow. The benchmark excludes startup.

The P0–P2 checks also covered the packed and filtered Vulkan trace descriptor layouts and the Vulkan scroll and cascade traversal drivers in the demo and editor. The Windows runs used the existing drivers with scratch MSVC builds because the Python runner expects Unix compiler and linker flags.

The OpenGL scroll readback remains open. The demo and editor timed out in the standard driver. A scratch demo driver that logged exceptions identified the [frame 11 diagonal scroll comparison](../tests/voxel_scroll_driver.h#L142). The scrolled buffers differed from a fresh bake by 156 geometry words and 105 lighting words. The same counts occurred with the original shaders and again with the original OpenGL voxel pass from 857edd1 linked into the scratch driver. That control adapted the allocation function signature to the current header. The test disables hardware filtering and staggering. Its first single-axis comparison passed. The cause of the diagonal difference and the editor timeout still need investigation.
