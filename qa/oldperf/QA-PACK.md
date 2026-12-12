9eb199cc95b68f05ba75c4361b67f766caae1d36

# Old 3DS performance evidence, 2026-12-11

**Partial. No hardware sign-off.** Old Azahar timings are not cycle
accurate. Gameplay shots still show missing scenery on a turn. The
four-Cog test measures input only, with no working audio.

- Branch: `perf/old-3ds`
- Baseline: `21cabb52bd467bcd82822ddc494fa45b569c37b4`
- Product and pre-pack tip: `9eb199cc95b68f05ba75c4361b67f766caae1d36`
- Timing evidence: `e41b2475226e9c516b4f432dbd1ca2eede04195e`
- Pack commit: `git log -1 --format=%H -- qa/oldperf/QA-PACK.md` on this branch.
- Local `toontown3ds.cia` SHA-256: `e8d1f1b64443f5bb94332a2b09d699d6c5ab38653b51a81dcebbf1b396fc2bdd`
- Local `toontown3ds.3dsx` SHA-256: `86235bdedbe5507c8eee0729cadd30905df85e14e2e82bf352c842570978f576`

## Matched Old Azahar measurements

| Metric | Before | After |
| --- | ---: | ---: |
| TTC movement mean fps / approximate ms | 28.12 / 35.65 | 29.30 / 34.15 |
| Movement hitches at least 50 ms | 18 | 6 |
| TTC fixed views mean fps / approximate ms | 29.26 / 34.23 | 29.68 / 33.70 |
| Fixed view hitches at least 50 ms | 33 | 11 |
| Offline boot log to first scripted step | 5.122 s | 8.131 s |
| Four-Cog input mean fps / approximate ms | 17.72 / 56.90 | 29.72 / 33.67 |
| Input hitches at least 50 ms / over 100 ms | 223 / 14 | 3 / 0 |
| Slowest logged input frame | 107.18 ms | 73.36 ms |
| Sampled offline peak heap / min linear free, KiB | 9287 / 10664 | 9252 / 10867 |
| Sampled input peak heap / min linear free, KiB | 9359 / 12295 | 9653 / 12298 |

Minimum free VRAM was 4194 KiB. The startup wait shifts work out of
initial movement. This is not login to control or a street transition.
Offline after is `2f902f1`. The input build `d251bfd` only changed
online battle music. With no DSP, the old battle loop repeatedly opened
the encounter track from SD. Now a working audio system gets a single
attempt per encounter. Do not extrapolate this gain to working DSP.

Run `python3 -I tools/perf_test/round_stats.py qa/oldperf/{before-timing,after-timing,before-battle,final-battle}.txt`
in Bash. See [before](BASELINE.md) and [after](AFTER.md) for sampling
windows, bake, clock and limitations. Each timing log starts with the
tested source commit. The private loopback fixture held WaitForInput,
not a full fight. Its separate visual capture has four targets but
cuts off the tops of heads and crowds labels.

### Loopy Lane back door, final product

The subsequent `9eb199c` change stops eviction of zero-byte mesh markers.
At the second door in cell 2216 the last 15 fixed-camera windows averaged
**14.98 fps [before](before-hq.txt) and 29.92 fps [after](after-hq.txt)**.
The final place update averaged 29.79 vs 0.57 ms. All four top pose PNGs
were byte-identical across the change. See [repro and residual hitches](FLICKER.md).
The matched TTC and battle table and the eight-view gate predate this last
change. Only the targeted camera sequence and host tests exercised the
marker fix. None of these figures establish performance on a console.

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

## Hardware reports and remaining gaps

- C `c49840b`: both Playground actions read the current place. Stock
  Loopy Lane is 2200, Punchline Place is 2300. Both resolve to 2000.
  The [hood fixture](ZONE-FIX.md) checks 3400 suffix cases. The original
  trip to 4000 was not reproduced.
- D `70a996b`: preserve both door indices, recognize the Speedway sphere
  and recover off the threshold on a failed load. Checked 105 exterior
  doors, 10 tunnel links and eight HQ walk-out endpoints in TTC. Collision
  fixtures do not replay a server door request or the reported softlock.
- E `fd87966`: discard incomplete owner snapshots, reset stale laff and
  preserve signed HP. Tested real zero separately from a truncated zero.
- F `05f72ca`: retain street interest on same-cell entry and reconnect.
  Recorded the branch and eight visible cells at 2226. A live suit
  planner is still needed. Offline play does not create server Cogs.
- G `81551ce`: reserve a local stream within the existing pool, prioritize
  it and retry failed walk/run reads. `python3 -I tools/anim_test/run.py`
  exercised slot pressure and recovery with ASan/UBSan.
- H, A, I `187ba97`, `b36855c`: first coverage, deferred mesh retirement,
  diagram bias, finer replans and far substitutes. See [flicker](FLICKER.md).
  The [Old/New comparison](visual-r5.txt) exited 1. Both profiles fell
  below pinned texture and off-edge floors for TTC and Dock near.
- J `6d7cc6a`: per-eye horizontal label displacement follows projected
  depth. Stereo display follows the option, not slider transitions.
  Projection grid and 18 stereo distances checked. In `r5-eyes` the
  name and head move together between x about 175 and 224.
- K `2f902f1`: map DSP RAM in the standard CIA and check it at startup.
  `python3 -I tools/perf_test/cia_profile.py toontown3ds.cia` confirmed
  268 MHz, no L2, Legacy 64 MB and DSP RW descriptors. The emulator
  3DSX reported permission 0 and silent mode. No audible result.

Run `bash tools/perf_test/round_host.sh` with `TT_DATA` set to the full SD
bake for the [five host checks](round-host.txt). Compile `loopy_hq.cpp`
with `-std=c++17 -Isource source/world/zone.cpp source/world/collision.cpp`
and supply `zones/2200.tz` from the logged bake for the marker regression.
Tests and caveats by build are in [the test log](../../docs/test-log.md).
Lane captures are under `/workspace/tt-agents/codex-3ds-oldperf/r5-*`.
The final `-g0` build had no C++ source warnings. The shader assembler
warned about a newline, the linker about `crtn.o`. Text/data/BSS were
2395716/143624/1349888 bytes.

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
6. Use both maps by touch and pad in 2200 and 2300. Check the destination
   log and actual arrival. Try both doors into and out of 2742, then all
   TTC tunnels offline and online. Watch for another transition without
   moving. Orbit at the pond, both door flats and the interior wall.
7. Compare the same Toon's laff to the local server before and after
   reconnect. Enter 2226 through the tunnel, check live walking Cogs,
   contact and combat. Alternate run and B walk under crowd pressure.
8. On a stereo Old 3DS, enable 3D and sweep the slider repeatedly.
   Check the indicator and label alignment at multiple distances.
   For audio use the console's own DSP firmware. Keep `audio: DSP memory
   mapped`, `audio: ndspInit OK`, `audio: DSP music playing` and
   `audio: DSP SFX playing` logs. Check actual sound and sleep resume.
