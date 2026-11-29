# Fluxa — Claude Code instructions

Fluxa is a desktop app that streams PS5 games to a PC and uses the PC's GPU to add generated frames (frame generation) and upscale the image. It is a fork of **Chiaki-ng** (open-source PlayStation Remote Play client). Full plan: `docs/FLUXA_PLAN.md`, so read it before starting any milestone.

## Working rules (must follow)

1. **Ask before working.** Before any milestone or non-trivial change, ask me questions about every detail and discuss the approach. Do not start coding until I approve the plan.
2. **Never run git write actions.** No `git commit`, `push`, `merge`, `rebase`, `tag`, no PRs, no publishing or releases. I do all of these myself. Read-only git (`status`, `diff`, `log`) is fine.
3. **One milestone at a time**, in the order in `docs/FLUXA_PLAN.md`. Finish with something that builds and runs, then stop and summarise what changed so I can review and commit.
4. **Explain simply.** I know C++ only a little. Explain what each change does and why, in short beginner-friendly terms.
5. **Give honest pushback.** If my idea is wrong or risky, say so.
6. **Keep upstream code intact where possible.** Add Fluxa code in clearly separated files and folders, so merging future Chiaki-ng updates stays easy.
7. **Respect the license.** Chiaki-ng is AGPL. Keep all license headers and notices. Fluxa stays open source under AGPL.

## Environment

- Dev OS: **Windows** first (Linux later, milestone M11)
- GPU: **NVIDIA RTX 5080**. The app must also work on **AMD and Intel**, so the core uses **Vulkan only** and no vendor-only tech (no TensorRT, no NVIDIA VSR in the core).
- Monitor: 1440p 165 Hz
- PS5 on wired Ethernet (link is 100 Mbps, which is fine for 1080p streaming)
- Editor: VS Code; compiler: MSVC (Visual Studio 2022 Build Tools)

## Tech stack

- C++ with CMake (+ Ninja)
- Qt 6 + QML for the UI (follow Chiaki-ng's required Qt version)
- Vulkan: libplacebo for display (already in Chiaki-ng), ncnn-Vulkan for RIFE frame generation
- FFmpeg for hardware video decoding
- Settings and per-game profiles stored as local JSON files

## Architecture summary

```
Input source (Remote Play via Chiaki-ng | Capture card)
  -> Video decode (FFmpeg, GPU hardware decoder)
  -> Fluxa frame processing (Vulkan):
       Scene-cut check -> Frame generation (RIFE 2x/3x/4x/Auto, adaptive) -> Upscale + image tuning
  -> Display + stats overlay (Vulkan renderer)
Controls (DualSense, keyboard/mouse, mic) -> PS5
Profiles + PSN (per-game settings, game detection) -> frame processing settings
```

Design a small C++ **input source interface** in M1 that both Remote Play and Capture Mode implement, so Capture Mode (M9) slots in without a second pipeline.
