# Fluxa — Project Plan

## Overview

Fluxa is a desktop app that streams PS5 games to a PC and uses the PC's GPU to add generated frames and upscale the image. It is a learning project that I will also use myself and may share with friends or publish later.

- **Base:** a fork of Chiaki-ng, the open-source PlayStation Remote Play client.
- **License:** AGPL, so the repo and any shared build are open source.
- **Platforms:** Windows first, Linux second.
- **GPUs:** NVIDIA, AMD and Intel, through Vulkan. No vendor-only tech in the core.
- **Dev machine:** Windows PC with an RTX 5080, 1440p 165 Hz monitor, PS5 on wired Ethernet (100 Mbps link, enough for 1080p).
- **Inputs:** PS Remote Play at 1080p first; a 4K capture card (Capture Mode, e.g. Elgato 4K S) in a later milestone.

## Features

Dropped for now: split-screen compare, Arabic UI, screenshot hotkey, auto-update checker, mobile version, recording.

| Area | Feature | What it does |
| --- | --- | --- |
| Input | Remote Play mode | Finds the PS5 on the network, pairs with a PIN, streams at 1080p |
| Input | Capture Mode | Reads a 4K capture card with audio, no network |
| Input | Play outside home | Connects to the PS5 over the internet, not just the home network |
| Enhancement | Frame generation | RIFE on Vulkan: 2x, 3x, 4x, and Auto to match the monitor refresh rate |
| Enhancement | Adaptive frame generation | Lowers 4x to 3x to 2x by itself when the GPU can't keep up |
| Enhancement | Scene-cut detection | Skips the generated frame on hard camera cuts to avoid ghosting |
| Enhancement | Upscaling | 1080p to the monitor resolution (FSR 1 or a shader scaler) |
| Enhancement | Image tuning | Sharpening, brightness, contrast, saturation, gamma in Settings |
| Enhancement | HDR | HDR output in Capture Mode |
| Enhancement | Presets | Performance, Balanced, Quality |
| Profiles | Per-game profiles | Saves frame generation and image settings per game |
| Profiles | Auto game detection | Reads the current game from PSN and applies its profile (unofficial API, optional) |
| Convenience | Wake and Play | One button: wake the PS5, connect, apply the last profile |
| Convenience | Auto quality tune | Runs a network test, then picks bitrate and resolution |
| Convenience | Network test | Shows bitrate and packet loss |
| Convenience | First-launch GPU check | Suggests the best preset for the user's GPU |
| Controls | DualSense | USB or Bluetooth, with haptics and adaptive triggers |
| Controls | Keyboard and mouse | Mapping for playing without a controller |
| Controls | Microphone | Mic for party chat |
| Controls | Frame generation hotkey | Turns frame generation on or off live |
| Overlay | Stats overlay | Real fps, generated fps, latency, bitrate, GPU use; toggled by hotkey |

## Architecture

Fluxa keeps Chiaki-ng's streaming, decoding and controller code, and adds one new GPU stage between decoding and display.

```
Input source (Remote Play via Chiaki-ng | Capture card)
  -> Video decode (FFmpeg, GPU hardware decoder)
  -> Fluxa frame processing (Vulkan, any GPU):
       Scene-cut check -> Frame generation (RIFE) -> Upscale + tuning
  -> Display + stats overlay (Vulkan renderer)
Controls (DualSense, keyboard/mouse, mic) -> PS5
Profiles + PSN -> frame processing settings
```

- **Language and build:** C++ with CMake, Qt 6 and QML for the UI.
- **GPU work:** Vulkan everywhere (libplacebo for display, ncnn-Vulkan for RIFE).
- **Input source interface:** one small C++ interface that both Remote Play and Capture Mode implement, designed in M1 so M9 slots in cleanly.
- **Settings and profiles:** local JSON files, one per game profile.

## UI screens

Qt QML with a dark, modern, polished look. Final visual style is decided together before M6.

1. **Welcome / first launch:** PSN sign-in, PS5 pairing with PIN, GPU check that picks a preset.
2. **Home:** console cards (Remote Play and Capture Mode), online or rest status, a big Wake and Play button, recently played games with cover art.
3. **Stream view:** full-screen game, stats overlay, hotkeys for frame generation and overlay.
4. **Quick menu (in stream):** frame generation mode, preset, sharpening, switch profile, disconnect.
5. **Profiles:** list of games with their saved settings; auto-detect on or off.
6. **Settings:** Video (frame generation, upscaling, image tuning, HDR), Network (test, bitrate, outside-home connection), Controls (DualSense, keyboard and mouse, mic), Hotkeys, About.

## Milestones

Each milestone ends with something that runs. I review and commit at the end of each one; Claude never commits or pushes.

1. **M0 – Setup:** fork Chiaki-ng, build it unchanged on Windows, stream the PS5 successfully.
2. **M1 – Pipeline hook:** add the frame-processing stage between decoding and display; pass-through first, with fps and latency counters. Design the input source interface.
3. **M2 – Frame generation:** RIFE on Vulkan with 2x, then 3x and 4x, then Auto to match the monitor.
4. **M3 – Smart frame generation:** scene-cut detection and adaptive multiplier.
5. **M4 – Upscaling and image tuning:** upscaler, sharpening, colour controls, presets.
6. **M5 – Overlay and hotkeys:** stats overlay, frame generation toggle, overlay toggle.
7. **M6 – Polished UI:** new QML screens, profiles, Wake and Play, GPU check.
8. **M7 – Network:** network test, auto quality tune, play outside home.
9. **M8 – PSN features:** recently played games and auto game detection.
10. **M9 – Capture Mode:** capture card input with audio, then HDR.
11. **M10 – Controls:** keyboard and mouse mapping, mic check (DualSense works from M0).
12. **M11 – Linux:** build and test on Linux, fix platform gaps.

## Windows setup (before M0)

Exact versions and build commands come from Chiaki-ng's own build guide; check it together at the start of M0.

- [ ] Visual Studio 2022 Community with "Desktop development with C++" (MSVC compiler)
- [ ] VS Code with C/C++, CMake Tools and Qt extensions
- [ ] Git and GitHub CLI
- [ ] CMake and Ninja
- [ ] Qt 6 (the version Chiaki-ng requires)
- [ ] Vulkan SDK
- [ ] Python 3
- [ ] Claude Code
- [ ] PS5: Settings → System → Remote Play → Enable Remote Play; in Power Saving, keep it connected to the internet in rest mode
- [ ] GitHub (done by me): fork Chiaki-ng and rename the fork to Fluxa

## Risks and open questions

| Risk | Impact | Plan |
| --- | --- | --- |
| Input lag from frame generation | Games feel slower than they look | Show latency in the overlay; per-game profiles turn it off for fast games |
| Unofficial PSN API (game detection, recently played) | Can break when Sony changes it | Keep it optional; the app works fully without it |
| Outside-home play | Depends on home upload speed and router | Best effort; network test warns the user |
| C++ learning curve | Slower progress early on | Small milestones; Claude explains each change |
| 4K frame generation in Capture Mode | 3x/4x may be too heavy even on an RTX 5080 | Adaptive multiplier; 2x default at 4K |
| AMD and Intel testing | Only an NVIDIA GPU on hand | Ask friends with AMD/Intel to test before sharing |

Open questions:

- Final visual style for the UI (decide before M6)
- Which RIFE model version balances quality and speed best (test in M2)
- Whether to publish releases on GitHub once M6 is done
