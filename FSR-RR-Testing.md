# FSR Ray Regeneration: tester guide

Build: **OptiScaler-RR FSR Ray Regeneration preview 1**
Download: https://github.com/rahulp73/OptiScaler-RR/releases/tag/fsrr-preview.1

Thanks for testing! This round we're trying to find out **why reflections get softer with Ray Regeneration**. In short:

- Does the game send the reflection *hit distance* and *roughness* the denoiser needs?
- Is it the denoiser, or the final blend after it, that softens the reflections?
- Does OptiScaler read every input from the game under the right name?
- Which FSR upscaler version actually runs with Ray Regeneration?

One play session of a few minutes answers all of it. Everything you need to do is below.

---

## 1. Install the new build

1. Download `OptiScaler-RR-fsrr-preview.1-win-x64.zip` from the link above.
2. Copy **everything except `OptiScaler.ini`** into the game folder, next to the game's executable (for Cyberpunk 2077: `bin\x64`). Overwrite when asked.
   Keeping your own `OptiScaler.ini` keeps your settings. The one in the zip has `RRUpscaler=auto`, which would turn Ray Regeneration off.

## 2. Settings in `OptiScaler.ini`

Open your existing `OptiScaler.ini` and check these:

```ini
[Upscalers]
RRUpscaler=fsrr
RRAllowRegularUpscalers=true

[Log]
LogToFile=true
LogLevel=2
```

`LogToFile` and `LogLevel` are new for this round. Without them there's no log file.

## 3. Play

1. Start the game and turn on **Ray Reconstruction** in its graphics settings, the same way as before.
2. Load a save and play for **about a minute**, moving around a bit.
3. If a message saying **"FSR Ray Regeneration failed"** pops up at any point, note it down.

## 4. Screenshots

Go somewhere with something **glossy** in view, like a car hood or a wet street. Use **photo mode** if you can, or stand completely still, so every screenshot shows the same picture.

### Debug views

1. Press **Insert** to open OptiScaler's menu. If nothing happens, try **Alt + Insert**.
2. In the **Upscalers** section, find the upscaler row that says **FSR Ray Regeneration**.
3. Right under it is a dropdown called **FSR-RR Debug View**. Every entry starts with its number.
4. For each view below: pick it, **close the menu**, take a screenshot, and save it with the number in the file name (for example `view-11.png`).

| # | Name in the dropdown | What it shows |
|---|---|---|
| 0 | Off | The normal final image, as a reference |
| 1 | Converted: lighting | The game's image before the denoiser, with surface colour removed. Looks flat and bright, that's expected |
| 18 | Denoised: lighting | The same after AMD's denoiser |
| 19 | Denoised: specular color | Only the reflections, after the denoiser |
| 22 | Denoised: correlation with raw color | Heat map of how much sharp detail the final image keeps. Blue = none, red = all |
| 11 | Game input: specular hit distance | How far reflection rays travelled, as colour bands. Near black = no usable distance |
| 9 | Game input: roughness | Surface roughness, black (mirror) to white (matte) |
| 6 | Converted: specular albedo | How reflective each surface counts as |

When you're done, set it back to **0 - Off**.

### Two more screenshots

- **`menu.png`**: OptiScaler's menu **open** (Insert) on the Upscalers section, showing the upscaler row and the FSR settings below it (FSR version and FSR 4 model). This tells us which upscaler is really running.
- **`game-settings.png`**: the game's own graphics settings page with the ray tracing options (ray tracing / path tracing, Ray Reconstruction, upscaling preset).

## 5. What to send back

- [ ] The 8 debug view screenshots (`view-0`, `view-1`, `view-18`, `view-19`, `view-22`, `view-11`, `view-9`, `view-6`)
- [ ] `menu.png` and `game-settings.png`
- [ ] **`OptiScaler.log`**, from next to the game's executable (for Cyberpunk: `bin\x64`). Send it after closing the game.
- [ ] Whether the **"FSR Ray Regeneration failed"** message appeared
- [ ] Anything else that looked odd: flicker, smearing when moving, black areas, crashes

If the game crashes, send the log anyway. It shows how far it got.

---

## If something doesn't work

- **No FSR-RR Debug View dropdown:** it only appears while FSR Ray Regeneration is the active upscaler. Check that Ray Reconstruction is on in the game and `RRUpscaler=fsrr` is set. If the upscaler row shows something else, FSR Ray Regeneration failed and the game is using a fallback. Note that and send the log.
- **No `OptiScaler.log`:** check the two `[Log]` settings above, and look in the same folder as `OptiScaler.dll`.
- **Menu won't open:** use `FsrRRDebugView=N` under `[Upscalers]` in `OptiScaler.ini` instead, with the view number, and restart the game for each view. Slower, but no menu needed. Set it back to `0` afterwards.
- **To go back to normal:** set the debug view to `0 - Off`. To stop using Ray Regeneration, set `RRUpscaler=auto`.

---

## Your questions from last time

**"It looks like it's using another upscaler instead of FSR 4 with Ray Regeneration."**

It isn't swapping in another upscaler. With `RRUpscaler=fsrr`, OptiScaler runs AMD's Ray Regeneration denoiser (the `amd_fidelityfx_denoiser_dx12.dll` you saw) and then the same FSR version picked in OptiScaler's FSR settings, normally FSR 4 on an RX 9000. The only exception is when Ray Regeneration fails: the "FSR Ray Regeneration failed" message appears and the game falls back to FSR 2.1.2. Your last screenshots showed the denoiser's extra frame time (about 3.7 ms), so that probably isn't what happened, but `menu.png` and the log will confirm it.

What you're most likely seeing is a **different denoiser**. With Ray Reconstruction off, Cyberpunk cleans up its ray tracing with its own built-in denoisers. With it on, the game turns those off and hands its raw, noisy image to "DLSS Ray Reconstruction", which OptiScaler replaces with AMD's denoiser. AMD's denoiser is built to receive the game's separate raw lighting signals (reflections, diffuse light, ray distances), but a DLSS game only provides one combined image plus surface data. OptiScaler has to estimate that split itself, which is the most likely reason reflections come out softer. It's also why native support needs real work from each game's developers.

**"Are there parameters for the denoiser DLL?"**

Yes. Besides the inputs OptiScaler already sends (depth, motion, normals, roughness, albedo, camera), the denoiser has six tuning values, such as stability, radiance clipping and blur strength, plus validation and debug modes. They're currently at AMD's defaults. Once we've seen your log, the plan is to make them adjustable in `OptiScaler.ini` so you can try values without waiting for a new build.
