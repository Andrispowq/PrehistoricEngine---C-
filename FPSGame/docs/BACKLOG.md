# FPS Game backlog

[Design and acceptance criteria](GAME_DESIGN.md) | [Repository backlog](../../BACKLOG.md) | [Build and launch](../../BUILDING.md#fps-game)

## First playable

| Phase | Implemented | Remaining |
| --- | --- | --- |
| 1. Foundation | FPSGame application, config, resources, Premake and CMake | Test native Visual Studio builds and other platforms |
| 2. Menu | Main screen, map selection, loading, pause, return, FOV and sensitivity | Map thumbnails, persisted settings, keyboard and focus testing |
| 3. Physics | Jolt 5.7.0 at 120 Hz, static and dynamic boxes, capsule player, two collision layers | Sphere and static mesh colliders, query API, debug shapes and more body settings |
| 4. Authoring | Add, edit, duplicate and save box colliders and player spawns in the editor | Collider outlines, spawn gizmos, camera and character properties, game project resource root |
| 5. Movement | Mouse capture, grounded acceleration, walk, jump, crouch, stair and slope support | Test low ceilings, stairs, slopes, input latency and frame pacing interactively |
| 6. Practice | Crosshair, closest mesh hit, ammo, reload, hit counter and target pulse | Surface feedback, audio, first-person placeholder, dedicated target component |
| 7. Maps | Three playable JSON blockouts with moving props | Time routes and refine Foundry first, then tune Courtyard and Relay. Choose art after playtesting |
| 8. Preview | Play movement in the editor and restore dynamic transforms and camera on stop | Add game-specific interaction preview and full scene isolation |
| 9. Validation | Automated gameplay and preview checks on Windows Vulkan and OpenGL | Longer interactive sessions, focus and resize, profile map changes and memory |

## Next playtest

1. Walk the Foundry stairs and cross the catwalk. Check corners, thin walls and overhead clearance. Compare movement at 30, 60 and 120 FPS.
2. Check that a wall blocks targets, empty the magazine, reload, pause, switch maps and return. Confirm mouse capture after switching windows.
3. Edit a box, move the spawn, play the level, then stop and save a copy. Verify the copy in the editor before replacing the original.
4. Track the existing scalar and SIMD matrix rotation discrepancy separately. The Jolt adapter follows each engine path's current ordering.

## Authoring conventions

Open a JSON file from [the world directory](../res/world) in the editor. Each map needs one enabled Player Spawn. Its position represents the feet and its Y rotation is in degrees. The built-in cube extends one unit from its origin in each direction. A Box Collider with local half extents of one follows that cube's scale. Mark loose boxes Dynamic. Practice props currently use a name beginning with `Target `, including the trailing space.

Enemies, health, respawn, multiplayer and round rules remain outside this milestone.
