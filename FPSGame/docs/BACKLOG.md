# FPS Game backlog

[Design and acceptance criteria](GAME_DESIGN.md) | [Repository backlog](../../BACKLOG.md) | [Build and launch](../../BUILDING.md#fps-game)

## First playable

| Phase | Implemented | Remaining |
| --- | --- | --- |
| 1. Foundation | FPSGame application, config, resources, Premake and CMake | Test native Visual Studio builds and other platforms |
| 2. Menu | Shared Settings from main menu and Pause, FOV, sensitivity, VXGI and F3 overlay | Map thumbnails, persisted settings, keyboard and focus testing |
| 3. Physics | Jolt 5.7.0 at 120 Hz, static and dynamic boxes and spheres, capsule player, mass, friction and restitution | Static mesh collision and physics queries |
| 4. Authoring | Collider inspector, wireframes, spawn capsule and per-spawn movement tuning | Spawn orientation gizmo, camera properties and project resource root |
| 5. Movement | Ground braking, airborne momentum, clearance-aware crouch, smoothed steps and slope handling | Tune with live keyboard and mouse input, measure latency and frame pacing |
| 6. Practice | Crosshair, closest mesh hit, ammo, reload, hit counter and target pulse | Surface feedback, audio, first-person placeholder, dedicated target component |
| 7. Maps | Three blockouts, expanded [Foundry course](GAME_DESIGN.md#foundry-route-guide) with ramps, duct, jumps, lane and movable props | Time routes and refine Foundry first, then tune Courtyard and Relay. Choose art after playtesting |
| 8. Preview | Play movement in the editor and restore dynamic transforms and camera on stop | Add game-specific interaction preview and full scene isolation |
| 9. Validation | Gameplay, preview restoration, pause navigation and 30/60/120 Hz traversal checks | Longer interactive sessions, focus and resize, profile map changes and memory |

## Next playtest

1. Walk the Foundry stairs and cross the catwalk. Check corners, thin walls and overhead clearance. Compare movement at 30, 60 and 120 FPS.
2. Check that a wall blocks targets, empty the magazine, reload, pause, switch maps and return. Confirm mouse capture after switching windows.
3. Edit a box, move the spawn, play the level, then stop and save a copy. Verify the copy in the editor before replacing the original.
4. Track the existing scalar and SIMD matrix rotation discrepancy separately. The Jolt adapter follows each engine path's current ordering.

## Authoring conventions

Open a JSON file from [the world directory](../res/world) in the editor. Each map needs one enabled Player Spawn. Its position represents the feet and its Y rotation is in degrees. The built-in cube extends one unit from its origin in each direction. A Box Collider with local half extents of one follows that cube's scale. Sphere Collider radius scales with the largest absolute scale axis. Mark loose props Dynamic to set mass in kilograms. Friction and restitution apply to both static and dynamic bodies. Practice props currently use a name beginning with `Target `, including the trailing space.

Enemies, health, respawn, multiplayer and round rules remain outside this milestone.
