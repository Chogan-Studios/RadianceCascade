# Radiance Cascades GI for O3DE

Real-time diffuse bounce light for the **Open 3D Engine** (O3DE), using radiance cascades.

This is an early pre-release. Expect rough edges, and see [Known limits](#known-limits) before using it.

---

## ✨ Features

- **Diffuse bounce light**: one bounce, coloured by the surfaces it comes from, with no random noise to filter out.
- **1 to 8 cascades**, settable while running.
- **A 3D volume of probes around the camera**, 0.25 m apart by default.
- **Light stored in world space**, so it stays when the camera looks away. It is refreshed within a settable radius.
- **Debug views** that draw each cascade's rays and probes in the scene, with keyboard shortcuts.
- **Two test maps**: an indoor one with its own lights, and an outdoor one.

---

## 📦 Status

Tested with O3DE 26.10 on Windows (DX12), in the game launcher. Not tested yet in the Editor, on O3DE 25.10 or on Linux.

### Known limits

- Light only bounces off surfaces that the camera has seen, because the gem learns the scene from the screen.
- Changes to lights that are off screen are only picked up once the camera has a good view of the area again.
- Light bounces once. There are no reflections, and glowing (emissive) materials don't light their surroundings.
- Places that just came into view can stay dark for up to about a second, until they are refreshed.
- Objects thinner than about 0.1 m are stored coarsely, so light near them is approximate.
- Speed, measured at 1080p on an RTX 4070 Laptop GPU: about 237 FPS in the indoor test map (280 with radiance cascades off) and 160 to 180 FPS in the outdoor one. Frames that trace a volume take longer than the others.
- The stored light and surfaces take about 390 MB of video memory at the default radius and spacing.
- The component has no settings of its own yet. Use the console variables below.

---

## 🛠️ Building the Gem

### Prerequisites

- **O3DE** installed and registered. Tested with 26.10.
- A project created with the O3DE Project Manager.
- Visual Studio 2022 (Windows) with C++ development workload.

### Build steps

1. Place the `RadianceCascade` folder inside your project’s `Gems/` directory (or keep it external and register it).
2. Enable the Gem for your project
3. Build your project

---

## 🧪 Testing

1. Build the project, open a level, and add a **Radiance Cascade** component to any entity. It is meant to run in the editor viewport, in game mode and in the game launcher.
2. Pick a view with the keys below, or set `r_rc_debugView` in the console (the editor's Console pane, or in the launcher `Shift` + `` ` `` or `Home`, depending on the engine version, with the ImGui gem):

| Value | View | What to look for |
|---|---|---|
| `0` | Off | The normal image |
| `10` | World grid | 1 m checkerboard that stays fixed to surfaces as the camera moves, green inside the volume around the camera, yellow at probes |
| `1` to `8` | C0 to C7 rays | The cascade's rays in the scene, over the distances it covers: orange = hit, blue = no hit, yellow = probes, faint = behind a surface. C0 and C1 show a block of probes, the rest show one with at most 256 of its rays. `P` adds a panel with the shown layer of probes from above, one tile per probe: white = hit, dark blue = no hit |
| `9` | Bounce light | The light that is added to the scene, brightened for display |

| Key | Action |
|---|---|
| `1` to `8` | Show the rays of C0 to C7. Press the same key again to hide them |
| `9` | Show the bounce light. Press again to hide it |
| `0` | Turn radiance cascades off and on (same as `r_rc_mode`). The cooked light is kept |
| `P` | Show or hide the ray data panel of views `1` to `8`. Opens view `1` if none of them is shown |
| `Esc` | Game launcher only: quit |
| `` ` `` | Game launcher only: step through the current level, `RadianceCascadeIndoor` (closed rooms, own lights, no sun or sky) and `RadianceCascadeTest` (outdoor). The list is `r_rc_testMaps`. If your console uses this key, open it with `Shift` + `` ` `` |

The keys work in the game launcher and in game mode. Turn them off with `r_rc_debugKeys false`. Release builds don't have them.

Check view `10` first: if the checkerboard slides, the camera constants are wrong and the other views mean nothing.

| CVar | Default | Use |
|---|---|---|
| `r_rc_mode` | `1` | `0` turns radiance cascades off. Same as the `0` key |
| `r_rc_cascadeCount` | `8` | Number of cascades, 1 to 8. Rays reach `r_rc_probeSpacing` x 2^(count - 1): 0.25 m with 1 cascade, 32 m with 8. Can be changed while running |
| `r_rc_refreshRadius` | `25` | Radius around the camera, in metres, in which bounce light is kept and refreshed. At most 192 probes (48 m at the default spacing). Memory grows with it |
| `r_rc_refreshInterval` | `1` | Seconds between refreshes of everything in the radius, at most one volume per frame |
| `r_rc_bounceIntensity` | `1` | Brightness of the bounce light |
| `r_rc_debugPanel` | `false` | Same as the `P` key |
| `r_rc_probeSpacing` | `0.25` | Distance between cascade 0 probes, in metres. Changing it discards the cooked light |

### How the bounce light works

- Each update traces a volume of 64x64x16 probes (16x16x4 m). The one centred on the camera is updated as the camera moves or turns. Overlapping ones around it refresh the rest of the radius, at most one per frame, and fade into each other.
- C0 has 64 rays per probe. Every level up halves the probes per axis, doubles the ray length and has 4x the rays, up to 4096.
- The result is cooked into a volume fixed to the world, so light stays when the camera looks away. It covers the radius sideways, and at least 4 m above and below the camera.
- The lit surfaces that the camera sees are remembered in voxels of half the probe spacing, together with the direction they face. Rays are traced through these voxels, so the light doesn't depend on where the camera looks.
- A surface has to be seen once before its light can bounce, and changes to it are only picked up while it is on screen.

The passes need a pipeline with `DepthPrePass`, `OpaquePass` (containing `Forward`) and `PostProcessPass`, such as Atom's default main pipeline.
