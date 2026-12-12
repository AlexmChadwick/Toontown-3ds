21cabb52bd467bcd82822ddc494fa45b569c37b4

# Old 3DS baseline, 2026-12-11

Targets: steady 30 fps (33.33 ms, about 8.94 million ARM11 ticks) in TTC
and a four-Cog fight, no frame over 100 ms, playable TTC in under 20 s,
no allocation failures. HARDWARE-OWED: the reported physical device ran at
roughly 15 to 20 fps with 3 to 4 s loads. No instrumented console run here.

## Round 5, matched Old Azahar baseline

Built 21cabb52 with devkitARM. 3DSX SHA-256
`1ed28d7820dccee662a905aed3136961f4a26a8b85658c6320943deeaa4ab0d2`.
Linux Xvfb, Null audio, 100 percent CPU, Old model, 1x, hardware shaders
and accurate multiplication. TTC 2000.tz SHA-256
`3dec91182254bd6ac7b883c605fee03f22e1d41f5c56a73ac6a888210c431b7e`.
The [offline log](before-timing.txt) and [battle log](before-battle.txt)
have boot dumps only. No gameplay shots in timing windows.

| Workload | Samples | fps min / mean / max | Approx ms | Hitches >=50 ms | Worst ms |
| --- | ---: | --- | ---: | ---: | ---: |
| Initial idle | 2 | 21.4 / 23.70 / 26.0 | 42.60 | 6 | 277.66 |
| Run, turn, jump, walk, orbit | 10 | 25.9 / 28.12 / 30.0 | 35.65 | 18 | 67.19 |
| Four TTC views | 50 | 24.9 / 29.26 / 30.0 | 34.23 | 33 | 67.54 |
| Four-Cog input | 20 | 13.6 / 17.72 / 19.9 | 56.90 | 223 | 107.18 |

Unweighted means of per-window fps and 1000/fps, not frame percentiles.
Offline boot log to idle step: 5.122 s, including setup but not a login.
Peak sampled heap / minimum linear free / minimum VRAM free (KiB):
9287 / 10664 / 4194 offline, 9359 / 12295 / 4194 in battle.
Battle starts at the active WaitForInput log, not the script label.
The loopback fixture supplies one Toon and four suits in TTC and holds
that state. It does not simulate the stock AI, attacks, rewards or network
latency. The first fps window can include entry. Emulation is not cycle
accurate and cannot establish real 268 MHz performance.

Round 6 reuses these same two archived measurements. Replaying them
through `tools/perf_test/round_stats.py` gives the same sample counts,
means and hitch counts. Compare to the single [b468f73 build](AFTER.md).
Do not substitute the capture runs, which include slow screenshot I/O.

## Earlier archived Old emulator results

Source `198a68e2bf971e246e84762876558133fbbb90b8`, app SHA-256
`12fad941186dc1f7c606195db4278d74b4b0159983d30aaf464332611abae44d`.
`git diff 198a68e2 HEAD -- source shaders Makefile meta romfs` was empty
at baseline. See `qa/QA-R7-PACK.md` and the box archive
`/workspace/tt-agents/claude-3ds-gates/qa/r7/` (`stats-table.md`, `data.log`,
`gate{1,2,3}/vold/log.txt`). Each log starts with the archived SHA and
reports `boot: Old 3DS`. Clock percentage was not independently established.
TTC SHA-256 `fa4469ed0e74da66be84f40bbf900d4a079bf30c2278c6f8e8d52d264bda5c51`.

Gate 1, last sample at or before each selected frame. Memory in KiB.

| TTC view | fps | cpu ms | draws | tris | heap used | linear free | VRAM free |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| near | 29.9 | 4.03 | 77 | 6201 | 2425 | 12540 | 4194 |
| mid | 29.9 | 3.57 | 65 | 7070 | 2424 | 12297 | 4194 |
| far | 29.9 | 5.06 | 130 | 15025 | 2426 | 11455 | 4194 |
| tree | 29.9 | 4.46 | 115 | 10942 | 2425 | 12314 | 4194 |

The selected frames hide slow entry. Counting **all** `stats: [view: ttc_*] fps`
lines gives 50 samples per run, 21.4 to 30.0 fps across the three runs.
Maximum sampled heap used was 9248 KiB; minima for linear and VRAM free
were 10664 and 4194 KiB. Each run had 45 TTC `hitch total` lines (>=50 ms),
one over 100 ms: the initial near frame at 277.66, 302.93 and 327.80 ms
respectively. `loads` was largest at 159.59, 159.58 and 159.59 ms. This
section includes synchronous `Sky::setZone` after the GPU fence. All three
logs show `tt.ttm`, `tt_cloud1.ttm`, `tt_cloud2.ttm` here, with about 101 ms
between the dome and last cloud completion alone. The map and laff meter
also load on that frame. There is no per-file timer proving the whole
section is sky I/O. These offline fixed poses include capture and streaming;
they are not an interactive walk or an end-to-end load time.

No verified four-Cog timing in that archive. `docs/test-log.md` (October, SpeedChat and
Silly Street) records 61 to 68 draws, 8.7k to 9.4k tris and 18 to 22 fps
in a different build with ~109 ms screenshots every 0.25 s. Neither the
actor count nor steady fps can be inferred. Emulator ticks, GPU time and
host-backed reads cannot predict ARM11 cache stalls, PICA time or SD latency.

## Asset and code costs

Reproduce from repo root with `python3 -I -B tools/perf_test/old_assets.py
/workspace/tt-agents/3ds-visual/Toontown-3ds/sdmc-out/3ds/toontown3ds/data`.
This read-only SD sample has a different TTC bake, SHA-256
`3dec91182254bd6ac7b883c605fee03f22e1d41f5c56a73ac6a888210c431b7e`.
TZ v3, 18 chunks, 10,256,128 bytes. The two TTC rows sum all chunks at
one LOD, **not** a camera plan. Texture counts include mips and repeated
references, not unique pool bytes. Four actors use type C and heads f, bf,
cc, sc. Shared geometry and textures count once per instance in this table,
not as resident allocations. No backdrop, effects, clothing overrides,
animation buffers or UI included.

| Model workload | batches | vertices | tris | geometry B | textures B | of which ETC B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| TTC near | 171 | 59757 | 19919 | 1075626 | 8624704 | 7216064 |
| TTC far | 91 | 35592 | 11864 | 640656 | 2850304 | 1452544 |
| Dog M shorts 500 | 14 | 581 | 611 | 12962 | 122592 | 25888 |
| Dog M shorts 250 | 14 | 336 | 261 | 6942 | 122592 | 25888 |
| Four C full with heads | 33 | 1850 | 1816 | 40496 | 201664 | 174528 |
| Four C low with heads | 33 | 1490 | 1396 | 32216 | 201664 | 174528 |

- `SuitActors` always requests full. Low would save 420 triangles here but
  zero batches. A type B skeleton alone drops from 1494 to 396 triangles
  and 1746 to 578 vertices. `Anim::load` allocates 8 bytes per vertex per
  frame in linear memory. All 144 matched low/full clip pairs in this SD set
  have matching names, frame counts, rates and attachment data, and each
  matches its own model's vertex count. This does not check visual quality.
- `BattleFx::init` and `BattleMovies::init` synchronously request 48 SD prop
  TTMs (540416 file bytes), only 43 unique (513536 bytes). Both load feather,
  megaphone, lipstick, phone and receiver. `BattleFx::getJnt` can open and
  allocate on cache miss during a movie. These are not per-frame allocations
  on cache hits. No runtime Python. The frame profiler, actor pools and
  nearest-eight remote Toon draw list are fixed storage. `SuitActors::draw`
  visits up to 96 slots and requests assets before renderer culling. Battle
  membership is capped at four; it does not cap background actors.
- `meta/app.rsf` already requests 64MB, Legacy, 268MHz, L2 off, core 0.
  The 3DSX runs under its loader. `core/memory.*` requests 24 MiB each for
  regular and linear heaps and can shrink at boot. `main.cpp` defaults to
  Old and queries APT; no speedup call. `render/quality.h` already selects
  Old/New draw distances 440/740, near 160/260 and fog 110 to 400/180 to
  680. Zone caps (130 near-upgrade draws, 150 submitted, 15k triangles)
  exclude non-zone draws, hence 15025 total triangles is possible.

## Repeat on the same device and data

Use the Debug tab and `TT_PROFILE=1` (default). `core/profile.cpp` logs
every frame >=50 ms and one completed one-second window every five windows.
Busy excludes `wait`; it is not GPU time. Autotest logs `stats:` each second.
Keep stereo off, Old mode at 100%, same SD hashes, route and camera, `shots off`
for timing and separate captures for visual review. Record cold launch to
control separately from `load: zone 2000 ... playable` (transition only).
Keep all load and hitch lines. Walk TTC, then verify four active opponents
in a local battle before sampling input, attacks and defeats. Record memory
through transitions and repeated fights, not just settled frames. Both
workloads, physical SD load, crash and low-memory behavior remain owed.

## Round 7 scripted fight comparison

Rebuilt `21cabb52` from an archive in this lane. The binary matched the
baseline 3DSX SHA-256 above. The [baseline replay](r7-before-movies.txt)
starts with the checkout SHA used to collect evidence, `eb83dee`. The
executable is the archived baseline. Recalculate the paired numbers
with `python3 -I tools/perf_test/round_stats.py qa/oldperf/r7-{before-movies,movies}.txt`.

Same Old profile, shared TTC data, Null output and loopback
`four_cogs.py --movies` as the [after run](AFTER.md). The two scripted
rounds took 45 samples at 12.6 to 20.3 fps, mean 16.99 fps, mean
reciprocal 59.34 ms. There were 521 hitches at least 50 ms and 65 over
100 ms, worst 108.49 ms. Active peak heap / minimum free linear / VRAM
were 10569 / 9216 / 4194 KiB. The first logged hitch after leaving was
67.03 ms. Neither execution had working DSP. The active interval
excludes setup and the post-battle camera change. These numbers do
not measure stock AI, network latency or a console.
