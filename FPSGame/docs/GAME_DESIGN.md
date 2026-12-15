# FPS Game · First playable

Build an original offline tactical FPS sandbox. Launch into a menu, choose one of three maps, move and shoot at practice targets, pause, then resume or return to map selection without restarting. Track implementation in the [backlog](BACKLOG.md).

## Responsibilities

- FPSGame owns the menu, map catalogue, HUD, movement tuning, firing, ammunition, reload and feedback. Keep settings, worlds, sounds and artwork under its res directory.
- PrehistoricEngine owns scene lifetime, input capture, camera support, serialization, collision queries and fixed-step simulation. Use one metre per unit in new maps. Preserve the existing demo scale and free camera.
- PrehistoricEditor edits the same JSON worlds. Author primitive geometry, colliders, rigid bodies, spawn transforms and camera settings. Display collision shapes and spawn markers. Preview in an isolated session and restore the edited world on stop.

## Movement and interaction

WASD moves on the ground plane. Mouse look uses captured input, adjustable sensitivity and clamped pitch. Space jumps, Shift walks, Ctrl crouches with a ceiling check. Tune acceleration, friction, air control, steps and slopes in Foundry. The camera follows the character. Escape pauses and releases input. F11 toggles fullscreen.

Left click fires a fictional practice tool. R reloads. Show a crosshair, ammunition, a placeholder first-person model, surface feedback, sound and a flash on the closest visible practice target. No damage model in this milestone.

## 0.2 · Movement and physics

Open **Pause → Settings** to change sensitivity, FOV, VXGI or the physics overlay. Back and Escape return to Pause. Gameplay time stays frozen until Resume. Settings apply to the current session.

Press **F3** during play or movement preview. Blue outlines show static geometry, amber shows dynamic objects, and green shows the spawn capsule. The side view shows the current capsule and eye height. The readout shows foot position and measured velocity along X, Y and Z. Toggle **Colliders** in the editor to see the shapes from the editor camera.

### Foundry route guide

The coordinates below use X and Z in metres. The entry faces decreasing Z. Use the F3 readout to find each route.

| Start (X, Z) | Route | Expected behaviour |
| --- | --- | --- |
| -12, 0 | Run toward decreasing Z, then cross the catwalk | Climb fifteen 20 cm steps without jumping. Reach the 3 m deck and descend without bouncing. |
| 12, 5 | Run up the orange access ramp | Reach the opposite end of the catwalk. |
| 30, 7 and -30, 7 | Compare the grey and red slopes | Climb the grey incline. The red face exceeds the slope limit and causes sliding. |
| 10, 22 | Approach the low duct | Hold Ctrl to enter. Release it halfway through. Stay low and slow until clear. |
| -12, 29.5 | Jump across the raised blocks | Start running before jumping. Land on the first platform, then jump to the next. |
| -20, 25 | Walk the shorter stair set | Traverse the 10 to 25 cm risers. |
| 20, 26 | Enter the narrow passage, then turn toward increasing X | Slide around the corner and stop at the 8 cm partition. |
| 0, 6 | Compare the loose props on either side | The crates have different masses. The spheres have different restitution. |

### Tuning

Select **Entry → Player Spawn** in the editor. Save the world to persist tuning. The game and editor preview read it when starting a session. Existing worlds without a movement section use the defaults below.

| Parameter | Default |
| --- | --- |
| Run / walk / crouch | 5.5 / 2.6 / 1.8 m/s |
| Acceleration / braking / air control | 36 / 45 / 6 m/s² |
| Ground friction / eye smoothing | 8 / 18 per second |
| Jump speed | 4.8 m/s |
| Maximum step / slope | 0.28 m / 45° |

The controller integrates at 120 Hz. Ground friction acts on release. The camera smooths stair motion separately from the collision capsule. A jump retains horizontal momentum when input stops. Check the [traversal tests](../../tests/fps_foundry.h) for the routes replayed with 30, 60 and 120 input updates per second. These tests do not measure display latency.

## 0.3 · Shooting and feedback

See the [approved shooting plan](V03_SHOOTING.md). Click once per pulse. Each charge lights a segment on the model. Press R for a 1.1 second recharge. A green cross and chime confirm a scored hit. The crosshair opens during movement and briefly after each shot.

In Foundry, walk toward decreasing Z past the catwalk. At Z = -25 the five panels at X = -6, -3, 0, 3 and 6 test concrete, metal, wood, glass and target feedback respectively. Try the movable blocks near spawn to check that marks follow the surface. Enable **Impact diagnostics** in Settings for the latest surface, effect count and active audio voices. Adjust motion, master, effects, steps and confirmation in the same menu.

In the editor, select Entry and enable **First-person practice**. Tune the model offset, FOV and motion. Add **Impact Surface** to a rendered object to override its material response. Choose the surface, burst count and lifetime, mark pattern, radius and duration, sound gain and spatial mode. **Target** also exposes pulse duration. Use **Play movement / practice** to fire at the object, then Escape to stop. Unspecialized surfaces use the material name where recognized and concrete otherwise.

The renderer submits up to 256 particles, 64 attached marks and 64 expanding target rings. The pool reuses 24 voices. Regenerate the [sound bank](../res/sounds) with `python FPSGame/tools/sounds.py` from the repository root.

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
