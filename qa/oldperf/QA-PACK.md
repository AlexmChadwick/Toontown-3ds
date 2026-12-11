f331894e4b2a1c702ab99bdcc80a6e9bc2218038

# Old 3DS performance evidence, 2026-12-11

**Partial. The hardware targets are unverified.** No new CIA, 3DSX, live
timings or visual gate results are included. Do not use this as sign-off.

- Branch: `perf/old-3ds`
- Baseline: `21cabb52bd467bcd82822ddc494fa45b569c37b4`
- Product: `c723ca162e2495a0bbea5207bfd9dff9f3ac5a91`
- Evidence tip before this pack: `f331894e4b2a1c702ab99bdcc80a6e9bc2218038`
  (same runtime, build inputs and RomFS as product).
- Pack commit: `git log -1 --format=%H -- qa/oldperf/QA-PACK.md` on this branch.

## What changed

The client removes redundant battle prop reads and moves initial sky, map
and laff reads to setup. APT selects low Cog bodies and matching clips on
Old, full on New, with Old as the fallback. Old limits ordinary street
walkers to the nearest eight eligible actors. Battles, scripted actors,
contact and networking do not use this limit. Both profiles share eight
attack/reaction slots and wait for replacement assets before drawing them.
The CIA settings already requested 64 MB, 268 MHz and no L2. The 3DSX
depends on its loader.

| Evidence | Before | After |
| --- | ---: | ---: |
| Battle props at startup, requests / file bytes | 50 / 557440 | 40 / 496768 |
| Four type C bodies with heads, triangles / batches | 1816 / 33 | 1396 / 33 |
| Old base morph frame bytes, six bodies | 6591952 | 2810032 |
| Old morph frame ceiling including actions, bytes | 41702448 | 6008000 |
| Archived Old fixed TTC poses, fps across 150 samples | 21.4 to 30.0 | not measured |
| Archived Old TTC hitches over 100 ms | 3 in 3 runs | not measured |
| Live TTC and four-Cog fps, time to control, peak memory | not measured | not measured |

The first four rows are static counts. The ceiling is not an allocation
measurement. The archived runs used a different TTC bake from the static
sample. They cannot establish a speedup. See [baseline](BASELINE.md),
[after and outstanding checks](AFTER.md), [product host checks](host-checks.txt),
[host regressions](host-regressions.txt) and [archive replay](replay-checks.txt).
Each log starts with the checkout used for that check. The replay identifies
the older emulator SHA separately.

The [66 Python fixtures](pipeline-checks.txt) and
[five focused C++ checks](timing-fixtures.txt) cover mesh and scoring
logic, hitch reporting, capture controls, asset replacement and selection.
The script produced identical inputs and step times with screenshots
disabled. These checks did not render a frame or time a live fight.

## Open before hardware testing

Build both packages and verify the CIA exheader. Run host regressions and
the Old/New gate, review captures, then time baseline and product with
identical SD data on the same local setup. Include the front end,
Toontorial, TTC, dense street turns and a confirmed four-Cog fight.
Record package hashes, SD hashes, mode, clock and raw logs with tested
commit on line 1. Separate visual capture runs from timing runs.

## HARDWARE-OWED

Alex: use a real Old 3DS or original 2DS at stock clock with stereo off,
both Cog asset sets installed and a local test server. Keep the SD card,
route and camera the same for both builds. Record CIA and 3DSX separately.

1. Save `sdmc:/3ds/toontown3ds/log.txt` before each relaunch; startup
   truncates it. Record `boot: heaps`, retries and `boot: Old 3DS`.
   Expect `cogs low` on the new build. Note any device detection failure.
2. Time a cold launch with a returning Toon to first movement in TTC.
   Separately time entry from a street to control in zone 2000. Target
   under 20 s. Keep `load: zone 2000` and `load_profile.txt` for that
   transition. Neither measures cold launch. Check first-time creation
   and Toontorial separately so player input time is not counted as I/O.
3. Press SELECT in TTC for Debug. Walk and turn through the plaza for
   at least a minute. Record fps, highest heap used, lowest linear and
   VRAM free. Aim for steady 30 fps. Record every `hitch total` over
   100 ms with its largest section. Include entry and camera turns.
4. Confirm four opponents on screen and in battle records, not just a
   script label. Check 30 fps and zero frames over 100 ms during input,
   attacks, reactions and defeats. Keep `prof: [play]` and `battle:`
   lines. Manual profiler windows are sampled every five windows, not
   a continuous fps trace. Use external video if the battle panel hides
   Debug. Mark unavailable readings as missing.
5. Repeat battles across body types, rotate past crowds and return to
   TTC without restarting. Watch for missing heads, frozen clips, stray
   shadows or labels, shrinking free memory, failed loads, hangs and
   crashes. Save the last log, location and steps for each failure.
