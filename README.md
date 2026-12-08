# OStim Director

Make your OStim scenes play like a movie. Pick the animations and parts, place your cameras, add fades and camera
moves, set the speeds, hit play and watch.

Everything is done in game, in a small window next to OStim's menu. Gamepad or keyboard.

> **AI disclaimer:** This mod was created using AI.

> **No support:** I made this for myself. I might not answer, fix things or even see,
> what people post. The code is open. Sorry about that, but hope u enjoy using this mod.

## Features
- Videos made of OStim animations, with the parts you tick and a length for each part
- Your own cameras per part: from the free cam or first person, fine-tuned with the pad
- Camera moves from a start to an end view, smooth or steady
- Transitions: cut, fade to black or white, whip, blur, haze, dream. Fade in and out on the whole video
- A start speed per part, plus speed changes at any time
- A timeline strip to move cuts and speed changes
- Camera defaults, copy camera, undo / redo, rename
- Cameras follow the first actor and their size, so a video works anywhere with anyone
- Videos are JSON files outside your saves, easy to share

## Menu Look
<img width="1920" height="1080" alt="menu-1-videos" src="https://github.com/user-attachments/assets/bf1dcae4-e643-4929-8a63-9837e3eff54d" />
<img width="1920" height="1080" alt="menu-2-video" src="https://github.com/user-attachments/assets/c7c832b0-1f80-4754-906e-c1ebbed5273c" />
<img width="1920" height="1080" alt="menu-3-animation" src="https://github.com/user-attachments/assets/63d7d8c7-7bde-4d72-b925-07fac3f41e47" />
<img width="1920" height="1080" alt="menu-5-camera" src="https://github.com/user-attachments/assets/572d912a-c29d-450f-9cb3-d5c8efc5e270" />

## Requirements
- Skyrim SE **1.5.97** (AE content is fine, game version 1.6+ is not)
- [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [OStim Standalone](https://www.nexusmods.com/skyrimspecialedition/mods/98163)
- Optional: [Improved Camera SE](https://www.nexusmods.com/skyrimspecialedition/mods/93962), for first-person cameras

## Quick start
1. In an OStim scene, press **Start** (keyboard **Home**).
2. **New video**, then **Add the animation I'm in**.
3. Open the animation, tick parts, open a part, **New camera from my view** (press once for free cam, again to save).
4. **X** (keyboard **Space**) plays the page you're on.

All controls: [README-controls.md](data/README-controls.md). Settings: `SKSE/Plugins/OStimDirector.ini`.

## Files
In `Documents/My Games/Skyrim Special Edition/SKSE/`:
- `OStimDirector/videos/*.json`: your videos. Send one to share it.
- `OStimDirector.log`: attach it to a bug report.

## Known limits
- No AE (1.6+) or VR.
- Some ENB presets hide the blur-type transitions. Fades always work.
- Not tested on keyboard setup, I'm using a gamepad.

## Build
Linux, clang-cl, [CommonLibSSE-NG](https://github.com/CharmedBaryon/CommonLibSSE-NG) and an
[xwin](https://github.com/Jake-Shadle/xwin) sysroot:

```sh
SKSE_TOOLCHAIN=/path/to/toolchain ./build.sh
SKSE_TOOLCHAIN=/path/to/toolchain tests/run-tests.sh
```

`src/core` has no game code and native tests. `src/game` is the SKSE side.

## License
MIT, see [LICENSE](LICENSE).
