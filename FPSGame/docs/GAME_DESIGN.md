# FPS Game · First playable

Build an original offline tactical FPS sandbox. Launch into a menu, choose one of three maps, move and shoot at practice targets, pause, then resume or return to map selection without restarting. Track implementation in the [backlog](BACKLOG.md).

## Responsibilities

- FPSGame owns the menu, map catalogue, HUD, movement tuning, firing, ammunition, reload and feedback. Keep settings, worlds, sounds and artwork under its res directory.
- PrehistoricEngine owns scene lifetime, input capture, camera support, serialization, collision queries and fixed-step simulation. Use one metre per unit in new maps. Preserve the existing demo scale and free camera.
- PrehistoricEditor edits the same JSON worlds. Author primitive geometry, colliders, rigid bodies, spawn transforms and camera settings. Display collision shapes and spawn markers. Preview in an isolated session and restore the edited world on stop.

## Movement and interaction

WASD moves on the ground plane. Mouse look uses captured input, adjustable sensitivity and clamped pitch. Space jumps, Shift walks, Ctrl crouches with a ceiling check. Tune acceleration, friction, air control, steps and slopes in Foundry. The camera follows the character. Escape pauses and releases input. F11 toggles fullscreen.

Left click fires a fictional practice tool. R reloads. Show a crosshair, ammunition, a placeholder first-person model, surface feedback, sound and a flash on the closest visible practice target. No damage model in this milestone.

## Maps

Start with engine primitives and tune traversal times before replacing the geometry. The approximate footprints are design targets.

| World | Size | What to test |
| --- | --- | --- |
| Foundry | 80 × 70 m | Industrial loading yard, warehouse, crates, stairs and catwalk. Finish this first. |
| Courtyard | 90 × 75 m | Sunlit market streets, central fountain, balconies and elevation changes. |
| Relay | 70 × 65 m | Research labs, enclosed corridors, glass and artificial lighting. |

## Technical choices

Use [Jolt CharacterVirtual](https://github.com/jrouwe/JoltPhysics/blob/v5.7.0/Samples/Tests/Character/CharacterVirtualTest.cpp) for stairs, support and shape changes. Accept the dependency to avoid maintaining a contact solver. Follow the [Godot kinematic sample](https://github.com/godotengine/godot-demo-projects/tree/master/3d/kinematic_character) for direct movement control and [Unity's samples](https://github.com/Unity-Technologies/CharacterControllerSamples) for separating controls from simulation. Use [de Donato et al.](https://arxiv.org/abs/2605.30570) to guide separate checks for map layout and observed traversal.

## Acceptance

Build all three applications, boot through rendered frames, verify both graphics APIs, test repeated world changes, editor save and reopen, preview isolation, focus changes and collision at different frame rates. Record environmental blockers. See [build instructions](../../BUILDING.md).

Enemies, health, damage, respawns, rounds, multiplayer, objectives, inventory, economy, finished animations and production art come later.
