# Radiance Cascades GI for O3DE

Real‑time, noiseless global illumination and specular reflections using hierarchical Radiance Cascades.  
A modular Gem for the **Open 3D Engine** (O3DE) that delivers stable, ghosting‑free indirect lighting and 360° reflections without screen‑space limitations or per‑frame denoising.

---

## ✨ Features

- **Diffuse bounce light**: one bounce, coloured by the surfaces it comes from, with no random noise to filter out.
- **1 to 8 cascades**, settable while running.
- **A 3D volume of probes around the camera**, 0.25 m apart by default.
- **Light stored in world space**, so it stays when the camera looks away. All of it keeps refreshing, a bit per frame.
- **Baking**: capture a level's surfaces once, and its bounce light is there when the level starts.
- **Debug views** that draw each cascade's rays and probes in the scene, with keyboard shortcuts.
- **Two test maps**: an indoor one with its own lights, and an outdoor one.

---

## 📦 Status

- ✅ C++ skeleton compiles and registers the feature processor
- ✅ Editor component with property grid UI (injection mode, probe spacing, volume size, temporal weight)
- ✅ Console CVars (`r_radianceCascade_mode`, `r_radianceCascade_temporalWeight`) are live
- ✅ Debug compute shader (`CascadeInject_Software.azsl`) compiles successfully

- Without a bake, light only bounces off surfaces that the camera has seen, because the gem learns the scene from the screen.
- A bake stores the lit surfaces as they were. Bake again after changing the level, its lights or `r_rc_probeSpacing` (a bake with another spacing is ignored).
- Changes to lights that are off screen are only picked up once the camera has a good view of the area again.
- Light bounces once. There are no reflections, and glowing (emissive) materials don't light their surroundings.
- When a level opens, bounce light fades in once everything around the camera is ready. This takes about 75 frames, plus 0.4 seconds.
- Without a bake, places that the camera has never seen before can show faint patches for a few seconds, until they are refreshed.
- Objects thinner than about 0.1 m are stored coarsely, so light near them is approximate.
- Speed, measured at 1080p on an RTX 4070 Laptop GPU with other programs open: about 5.2 ms per frame in the indoor test map (4.2 ms with radiance cascades off) and 6.4 ms in the outdoor one (3.9 ms off). 99% of the frames took less than 10 ms.
- Video memory: about 600 to 670 MB in total at the default radius and spacing with 8 cascades. About 390 MB of that is the stored light and surfaces.
- The component has no settings of its own yet. Use the console variables below.

---

## 🛠️ Building the Gem

### Prerequisites

- **O3DE 25.10** (or compatible version) installed and registered.
- A project created with the O3DE Project Manager.
- Visual Studio 2022 (Windows) with C++ development workload.

### Build steps

1. Place the `RadianceCascade` folder inside your project’s `Gems/` directory (or keep it external and register it).
2. Enable the Gem for your project
3. build your project
