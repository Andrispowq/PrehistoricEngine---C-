# FPS Game backlog

[Design and acceptance criteria](GAME_DESIGN.md) | [Repository backlog](../../BACKLOG.md) | [Build and launch](../../BUILDING.md#fps-game)

## 0.3 · Shooting and feedback

[Approved implementation plan](V03_SHOOTING.md) and [playtest instructions](GAME_DESIGN.md#03--shooting-and-feedback).

- [x] Separate firing, empty and recharge events from the camera and visual animation.
- [x] Add a first-person pass with independent depth and FOV on OpenGL and Vulkan. Animate the original practice model and gloves.
- [x] Add 13 original WAV cues, spatial impacts, steps, landing and four mix controls.
- [x] Add surface normals and materials, bounded particle bursts, attached marks, target pulses, HUD feedback and diagnostics.
- [x] Author spawn presentation and impact profiles, preview them in the editor and add five Foundry test panels.
- [x] Exercise gameplay, serialization and editor restoration with both renderers.
- [ ] Listen on speakers and headphones, tune levels and motion, and check visual alignment at extreme aspect ratios.

## First playable

| Phase | Implemented | Remaining |
| --- | --- | --- |
| 1. Foundation | FPSGame application, config, resources, Premake and CMake | Test native Visual Studio builds and other platforms |
| 2. Menu | Shared Settings from main menu and Pause, FOV, sensitivity, VXGI and F3 overlay | Map thumbnails, persisted settings, keyboard and focus testing |
| 3. Physics | Jolt 5.7.0 at 120 Hz, static and dynamic boxes and spheres, capsule player, mass, friction and restitution | Static mesh collision and physics queries |
| 4. Authoring | Collider inspector, wireframes, spawn capsule and per-spawn movement tuning | Spawn orientation gizmo, camera properties and project resource root |
| 5. Movement | Ground braking, airborne momentum, clearance-aware crouch, smoothed steps and slope handling | Tune with live keyboard and mouse input, measure latency and frame pacing |
| 6. Practice | Animated model, closest mesh hit, charge display, sound, marks and explicit target surfaces | Tune feedback and replace procedural artwork after playtesting |
| 7. Maps | Three blockouts, expanded [Foundry course](GAME_DESIGN.md#foundry-route-guide) with ramps, duct, jumps, lane and movable props | Time routes and refine Foundry first, then tune Courtyard and Relay. Choose art after playtesting |
| 8. Preview | Play movement and shooting in the editor and restore transforms and camera on stop | Full scene isolation and project-relative sound discovery |
| 9. Validation | Gameplay, preview restoration, pause navigation and 30/60/120 Hz traversal checks | Longer interactive sessions, focus and resize, profile map changes and memory |

## Next playtest

1. Walk the Foundry stairs and cross the catwalk. Check corners, thin walls and overhead clearance. Compare movement at 30, 60 and 120 FPS.
2. Check that a wall blocks targets, use all twelve charges, reload, pause, switch maps and return. Confirm mouse capture after switching windows.
3. Edit a box, move the spawn, play the level, then stop and save a copy. Verify the copy in the editor before replacing the original.
4. Track the existing scalar and SIMD matrix rotation discrepancy separately. The Jolt adapter follows each engine path's current ordering.

## Authoring conventions

Open a JSON file from [the world directory](../res/world) in the editor. Each map needs one enabled Player Spawn. Its position represents the feet and its Y rotation is in degrees. The built-in cube extends one unit from its origin in each direction. A Box Collider with local half extents of one follows that cube's scale. Sphere Collider radius scales with the largest absolute scale axis. Mark loose props Dynamic to set mass in kilograms. Friction and restitution apply to both static and dynamic bodies. Enable **First-person practice** on the spawn to preview shooting. Add an **Impact Surface** and select **Target** to score hits. Object names are unrestricted.

Enemies, health, respawn, multiplayer and round rules remain outside this milestone.
