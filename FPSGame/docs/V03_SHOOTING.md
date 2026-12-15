# 0.3 · Shooting and feedback

Build one original fictional training tool. Keep the existing crosshair ray, twelve charges and timed recharge. Make moving, firing, missing, hitting different materials and recharging readable through the model, sound, world effects and HUD.

## Approved delivery sequence

1. Extract shooting state from GameLayer. Emit one event per accepted action and let presentation consume events without changing aim.
2. Add a first-person pass with its own projection and depth, after world processing and before UI. Support OpenGL and Vulkan. Exclude the model from world queries, shadows and voxelization.
3. Build a reusable original graphite and orange model with illuminated charge display, gloves and forearms.
4. Layer idle, velocity-driven walk/run, look sway, jump, landing and crouch with equip, fire, empty and reload poses. Use damped motion and timed pose keys.
5. Preload original WAV cues. Pool listener-relative and spatial OpenAL voices, vary sounds, pause and clear them, and mix master, effects, steps and confirmation separately.
6. Extend mesh hits with normals and material identity. Support concrete, metal, wood, glass and practice targets.
7. Emit bounded billboard bursts with gravity, drag, colour, size and lifetime. Use instancing and alpha/additive blending.
8. Add fading surface marks attached to moving objects and dedicated reactive practice targets. Remove name-based scoring.
9. Animate the crosshair, hit feedback, ammunition and reload status. Expose sound, motion and diagnostic settings through both menu paths.
10. Author and preview surface, target, particle, audio, decal and first-person settings in the editor. Add a material test area to Foundry.
11. Verify both renderers, including depth, resize, FOV, menu transitions, pause, clock rates, repeated firing, resource bounds, world changes, editor round trips and demo compatibility.

## Basis and limits

[Bevy's camera separation](https://bevy.org/examples/camera/first-person-view-model/) permits independent projection with a small rendering pass. [Unreal's first-person rendering](https://dev.epicgames.com/documentation/en-us/unreal-engine/first-person-rendering) offers tighter integration at the cost of changing more world materials. Prefer the separate pass. Use [Godot's demo](https://github.com/godotengine/tps-demo) for burst feedback and [OpenAL Soft](https://github.com/kcat/openal-soft/blob/master/examples/alplay.c) for source lifetime. Test sound coherence and frame pacing following [Lin et al.](https://arxiv.org/abs/2208.06155) and the [2026 FPS stutter study](https://scholars.duke.edu/publication/1823820).

Defer skeletal animation, IK, advanced destruction, enemies, health, respawn and multiplayer. Track progress in the [backlog](BACKLOG.md).
