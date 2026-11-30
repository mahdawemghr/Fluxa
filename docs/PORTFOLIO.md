# Fluxa

**Your PS5, streamed smoother and sharper.**

Fluxa is a Windows desktop app that streams PlayStation 5 games to a PC and uses the PC's graphics card to make the picture better: AI frame generation turns a 60 fps stream into up to 240 fps, and spatial upscaling plus adaptive sharpening keeps it crisp. It works with NVIDIA, AMD and Intel cards because the whole pipeline runs on Vulkan, with no vendor-only technology.

It is a fork of [Chiaki-ng](https://github.com/streetpea/chiaki-ng), the open-source PlayStation Remote Play client. Fluxa keeps Chiaki-ng's streaming core and adds its own frame-processing pipeline, interface and tools on top, in separate folders so upstream updates stay easy to merge.

## What it does

- **Frame generation, 2x / 3x / 4x or Auto.** RIFE (v4.6) runs through ncnn on Vulkan and creates the in-between pictures. Auto fills the refresh rate of the chosen screen, for example 165 Hz.
- **Adaptive quality ladder.** At start-up Fluxa measures the GPU, picks the highest multiplier and quality (Best, Fast 720p, Turbo 540p) that fits, and steps down or up by itself while you play.
- **Scene-cut protection.** A luma-histogram check detects hard cuts so no in-between picture is made across two different scenes, and nothing ghosts. Lost or recovered frames are never interpolated across either.
- **Upscaling and sharpening.** FSR and FSRCNNX run as libplacebo shaders; an adaptive sharpening shader is added on top.
- **Screen picker.** Lists every monitor with its resolution and refresh rate, moves the window there and keeps fullscreen.
- **Test my graphics card.** One click measures how long the GPU needs for one new picture and recommends the best setting.
- **Presets and per-game profiles.** Performance, Balanced and Quality, plus profiles that remember the preset, multiplier, quality and sharpening for each game.
- **Network test.** Measures the connection and suggests a stream bitrate.
- **Console-style interface.** A dark, controller-friendly Qt/QML home, stream menu and settings page.

## How it works

PS5 (Remote Play) → GPU hardware decode (FFmpeg) → scene-cut check → frame generation (RIFE on Vulkan) → upscale and sharpen (libplacebo) → your screen.

Frame generation runs as three worker threads (prepare, generate, deliver) so the GPU stays busy: each real frame is held for one interval, then released together with its in-between pictures at evenly spaced times. A governor watches how long each stage takes and moves along the quality ladder, falling back to a plain pass-through with a back-off if the card cannot keep up.

## Measured results

On an RTX 5080, in an offline test with a simulated 60 fps stream (not yet measured on a live PS5 stream):

| Setting | Output |
|---|---|
| 2x, Best quality | about 120 fps |
| 3x (settles on Fast) | about 180 fps |
| 4x (settles on Turbo) | about 240 fps |

One new picture takes about 10 ms at 1080p, 5 ms at 720p and 3.5 ms at 540p on that card. AMD and Intel cards are not measured yet; the start-up benchmark and the ladder adapt to whatever card it runs on.

## Tech stack

C++17, CMake and Ninja, MSVC / clang-cl, Qt 6 (QML), Vulkan, libplacebo, ncnn (RIFE), FFmpeg, SDL2, vcpkg. A test suite checks the generator (multipliers, cuts, gaps, reset, overload, live toggle), the settings storage, the network recommendation and the GPU advice.

## Links and licence

Open source under AGPL-3.0, like Chiaki-ng. Not affiliated with or endorsed by Sony; "PlayStation" is a trademark of Sony Interactive Entertainment.

## Images

The marketing images are in `docs/marketing/` and the real screenshots in `docs/screenshots/`.
