# FSR Ray Regeneration: tester guide

Build: **OptiScaler-RR FSR Ray Regeneration preview 1, updated**
Download: https://github.com/rahulp73/OptiScaler-RR/releases/tag/fsrr-preview.1

Thank you, your last two rounds told us a lot. This round we need answers to **two questions**:

1. **Can we get the sharp reflections back?** This build has two new sliders: how much of the original image skips AMD's denoiser, and which surfaces get the reflection hit distance. We need to know which values look best.
2. **What does the game send without path tracing?** With path tracing, the denoiser gets the reflection *hit distance*. With ray tracing only, it got nothing. We want to confirm that, and see whether the game provides it somewhere else.

It takes two short game sessions: one with path tracing and one without.

---

## 1. Install the new build

1. Download the zip again. The link is the same, the file has changed.
2. Copy **everything except `OptiScaler.ini`** into `bin\x64` and overwrite. Keep your own `OptiScaler.ini`.

**Check that you have the new build:** in the game, open OptiScaler's menu (**Insert**, or **Alt + Insert**). Under the **FSR-RR Debug View** dropdown there are now two sliders, **FSR-RR Floor Isolation** and **FSR-RR Hit Distance Roughness**. No slider means you still have the old build.

## 2. For every screenshot

- Stand at the **same spot** and don't move between shots. The Porsche on the wet sidewalk is perfect.
- **Leave OptiScaler's menu open** at the side, so the screenshot shows the settings used.
- After changing a setting, **wait about 3 seconds** before taking the screenshot.
- To type an exact slider value, **Ctrl + click** the slider.

## 3. Session A: path tracing ON

In the game's graphics settings: **Path Tracing ON**, **Ray Reconstruction ON**, same upscaling preset as before.

| Save as | What to set |
|---|---|
| `pt-floor-0.png` | Debug view `0 - Off`, Floor Isolation **0.00** |
| `pt-floor-1.png` | Debug view `0 - Off`, Floor Isolation **1.00** (the default) |
| `pt-floor-2.png` | Debug view `0 - Off`, Floor Isolation **2.00** |
| `pt-floor-3.png` | Debug view `0 - Off`, Floor Isolation **3.00** |
| `pt-hit-1.png` | Debug view `0 - Off`, Floor Isolation **1.00**, Hit Distance Roughness **1.00** (the default is 0.20, which `pt-floor-1.png` already shows) |
| `pt-view-11.png` | Debug view `11 - Game input: specular hit distance` |
| `pt-rr-off.png` | **Ray Reconstruction OFF** in the game's settings |
| `pt-settings.png` | The game's graphics settings page, showing the ray tracing and path tracing options |

Keep Hit Distance Roughness at **0.20** for all the other shots.

Then turn Ray Reconstruction back on, set the debug view to `0 - Off`, and **walk and drive around** for a minute while trying different slider values.

Close the game and **copy `OptiScaler.log` somewhere as `pt.log`** before you start the game again. Every start overwrites it.

## 4. Session B: path tracing OFF

Use your settings from the first round: ray tracing on, **Path Tracing OFF**, **Ray Reconstruction ON**. Change this, then **restart the game**.

| Save as | What to set |
|---|---|
| `rt-view-11.png` | Debug view `11 - Game input: specular hit distance` |
| `rt-floor-1.png` | Debug view `0 - Off`, Floor Isolation **1.00** |
| `rt-rr-off.png` | **Ray Reconstruction OFF** in the game's settings |
| `rt-settings.png` | The game's graphics settings page |

Play for about a minute, close the game, and copy `OptiScaler.log` as `rt.log`.

In view 11, **black means the game sent no distance**. Colours mean it did. Either result is useful.

## 5. Tell us

- With path tracing on, which Floor Isolation value looked best **while moving**?
- Did Hit Distance Roughness 1.00 make reflections better or worse than 0.20?
- Compared with Ray Reconstruction OFF, are reflections **better, worse or the same**?
- Any smearing or trails behind moving things, flicker, sparkling noise, black areas or crashes?
- Did a message saying **"FSR Ray Regeneration failed"** appear?

A 10 to 15 second video at 1.00 and another at your favourite value would help a lot, because screenshots don't show smearing.

## 6. Only if you have time

The menu also has an **AMD denoiser tuning** section, with AMD's own six settings. Change **one at a time**, for example double or halve it, and tell us if any of them visibly changes the reflections. The **Default** button next to each one puts it back.

---

## What to send back

- [ ] 12 screenshots: `pt-floor-0`, `pt-floor-1`, `pt-floor-2`, `pt-floor-3`, `pt-hit-1`, `pt-view-11`, `pt-rr-off`, `pt-settings`, `rt-view-11`, `rt-floor-1`, `rt-rr-off`, `rt-settings`
- [ ] 2 logs: `pt.log` and `rt.log`
- [ ] Your answers from section 5

The other debug views from last time are not needed again.

---

## If something doesn't work

- **No debug view dropdown or slider:** they only appear while FSR Ray Regeneration is running. Check that Ray Reconstruction is on in the game and that `OptiScaler.ini` has `RRUpscaler=fsrr` under `[Upscalers]`.
- **No `OptiScaler.log`:** `OptiScaler.ini` needs `LogToFile=true` and `LogLevel=2` under `[Log]`. The log is next to `OptiScaler.dll`.
- **Game crashes:** send the log anyway. It shows how far it got.
- **To go back to normal:** set the debug view to `0 - Off`, Floor Isolation to 1.00 and Hit Distance Roughness to 0.20. To stop using Ray Regeneration, set `RRUpscaler=auto`.
