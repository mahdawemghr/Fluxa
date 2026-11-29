# M2a spike: can RIFE generate frames fast enough?

Date: 2026-11-29. Machine: RTX 5080, Windows 11. Nothing in the Fluxa code was changed for this.

## What was measured
`nihui/rife-ncnn-vulkan` (commit `a7532fc`, Oct 2022, MIT; ncnn is BSD-3, both compatible with AGPL)
was built outside the repo with MSVC. A small timing program calls `RIFE::process()` on two
in-memory RGB8 frames and times 100-300 runs after a 5-run warm-up. Synthetic frames (the cost of the
network does not depend on the picture).

**Important:** each timing includes uploading both frames to the GPU and downloading the result
(the CPU path). A zero-copy GPU path in the final app may be somewhat faster. How much is unknown.

## Results (one generated frame, GPU 0 = RTX 5080)
| Resolution | Model | avg | p95 | max | per second |
| --- | --- | --- | --- | --- | --- |
| 1280x720 | rife-v4.6 | 5.40 ms | 6.35 | 7.10 | 185 |
| 1920x1080 | rife-v4.6 | 10.72 ms | 11.46 | 11.71 | 93 |
| 1920x1080 | rife-v4.6 (300 runs) | 10.77 ms | 11.54 | 12.06 | 93 |
| 1920x1080 | rife-v4 | 10.19 ms | 10.80 | 11.21 | 98 |
| 2560x1440 | rife-v4.6 | 20.43 ms | 21.67 | 22.32 | 49 |

## What this means (1080p stream, 60 fps source = 16.7 ms between source frames)
| Mode | Generated frames per source frame | GPU time needed | Fits in 16.7 ms? |
| --- | --- | --- | --- |
| 2x (60 -> 120) | 1 | ~11 ms | Yes, with about 6 ms left for everything else |
| 3x (60 -> 180) | 2 | ~21 ms | **No** |
| 4x (60 -> 240) | 3 | ~32 ms | **No** |
| "Auto" for a 165 Hz monitor (about 2.75x) | 2 | ~21 ms | **No** |

(3x/4x would fit a 30 fps source: 2 x 11 = 22 ms and 3 x 11 = 33 ms against 33 ms.)

Latency: interpolation needs the next real frame first, so it adds about one source frame
(16.7 ms at 60 fps) plus the AI time (about 11 ms), roughly **28 ms extra** in total.

## Open points / risks
- Models are old (v4.6 is the newest in this repo). Newer "lite" models exist in forks; test them.
- Quality was not judged (synthetic frames). Needs real game footage to check ghosting and artifacts.
- The zero-copy path from decoded video frames into ncnn is unproven (see the M2 plan).
- The 5080 is fast. AMD/Intel GPUs will be slower; frame generation needs a "GPU too slow" fallback.
