# Radiance Cascades GI for O3DE

Real‑time, noiseless global illumination and specular reflections using hierarchical Radiance Cascades.  
A modular Gem for the **Open 3D Engine** (O3DE) that delivers stable, ghosting‑free indirect lighting and 360° reflections without screen‑space limitations or per‑frame denoising.

---

## ✨ Features

- **Noiseless GI & Reflections** – Hierarchical radiance field decomposition into cascades eliminates Monte Carlo noise.
- **Hybrid Injection Architecture** – Fast software rasterization for broad compatibility, with an optional hardware ray‑tracing path for maximum fidelity.
- **Sparse Clipmap Probe Grid** – Only probes that actually see geometry are active; memory footprint is bound by a fixed pool.
- **Adaptive Temporal Accumulation** – Per‑probe blend weight adapts to lighting changes, avoiding ghosting while keeping the image smooth.
- **Full Off‑Screen Reflections** – No screen‑space fallbacks; reflections are captured from all directions.
- **Editor Component** – Configure probe spacing, volume size, injection mode, and temporal blend directly in the O3DE Editor property grid.

---

## 📦 Status

- ✅ C++ skeleton compiles and registers the feature processor
- ✅ Editor component with property grid UI (injection mode, probe spacing, volume size, temporal weight)
- ✅ Console CVars (`r_radianceCascade_mode`, `r_radianceCascade_temporalWeight`) are live
- ✅ Debug compute shader (`CascadeInject_Software.azsl`) compiles successfully


---

## 🛠️ Building the Gem

### Prerequisites

- **O3DE 25.10** (or compatible version) installed and registered.
- A project created with the O3DE Project Manager.
- Visual Studio 2022 (Windows) with C++ development workload.

### Build steps

1. Place the `RadianceCascade` folder inside your project’s `Gems/` directory (or keep it external and register it).
2. Enable the Gem for your project
<<<<<<< Updated upstream
3. build your project
=======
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
- Rays are traced against the screen. A surface has to be seen once before its light can bounce, and changes to lights off screen are only picked up once the camera has about as good a view of them as before.

The passes need a pipeline with `DepthPrePass`, `OpaquePass` (containing `Forward`) and `PostProcessPass`, such as Atom's default main pipeline.

---

## 📄 License

[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). See [LICENSE](LICENSE).
>>>>>>> Stashed changes
