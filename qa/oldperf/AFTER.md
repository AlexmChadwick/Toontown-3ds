05da06815c6adc3c42a28a7021252afd3b57d153

# Old 3DS after changes, 2026-12-12

## Dec 12 round 2: GPU syncs on battle camera cuts

Old Azahar, loopback four-Cog fixture with two scripted rounds, same SD
bake ([evidence](r2-sync.txt)). `789cc33` makes hitch lines name any
frameSync in the frame and its caller. Nine of the twelve active round
hitches were one 27 to 29 ms sync inside `Zone::update`: the headroom and
retain eviction dropped chunks the previous battle camera had submitted.
`c844e53` retires those meshes to an eight-slot list freed at the next
frame fence, and frees the loading card after the fence.

| Metric (Old Azahar) | `789cc33` | `c844e53` |
| --- | ---: | ---: |
| Two rounds mean fps | 29.64 | 29.81 |
| Active hitches at least 50 ms / over 100 ms | 12 / 0 | 3 / 0 |
| Slowest active frame, ms | 67.53 | 66.90 |
| First hitch after leaving, ms | 67.35 | none |
| Min linear free, KiB | 8863 | 8863 |
| TTC motion fps windows / hole frames | same / 0 of 269 | same / 0 of 269 |
| Card-drop frame 2226 / 2200 / 2000 / 2301, ms (vs `dec12-travel`) | 99.65 / 133.05 / 66.22 / 99.61 | 91.37 / 124.78 / 50.80 / 91.36 |

`ccb89c2` loads the battle timer clock at startup and the street path
graph behind the loading card: two rounds 29.83 fps mean, 3 hitches,
slowest 56.30 ms; the 33.62 ms join frame from the clock is gone.

In `c844e53` the three hitches left are not syncs (net 37.74, hud 33.62, dact 39.82 ms
largest sections, plus one 27.88 ms wait). On hardware every avoided sync
is a dropped frame on each battle camera cut; emulator timing is not cycle
accurate and charges no GPU time.

## Dec 12 later: zone open and turning cover

Old Azahar, same settings and SD bake. Not cycle accurate; Azahar models
SD read delay but not GPU time.

* [Load](dec12-load.txt), `b18aaed`: opening 2200 / 2300 fell from 752 to
  233 ms and TTC from 368 to 121 ms. To playable: 2226 1943 to 1408,
  2200 3083 to 2548, 2301 1575 to 1040, 2000 2746 to 2512 ms. Longest
  loading frame 1737.98 to 1377.85 ms, still behind the card.
* [Orbit](dec12-orbit.txt), `3a759f3` and `458cbd0`: frames with an
  in-cone chunk lacking a mesh, 29 of 57 during the orbit before, 0 of 59
  after, and 0 of 208 across run, run and turn, and B walk. 12 windows
  mean 29.64 fps, minimum linear free 10263 KiB (10986 before).
* Four-Cog loopback rounds on the cover build: 46 windows, 29.62 fps
  mean, 13 hitches, none over 100 ms, slowest 73.45 ms (67.30 before),
  minimum linear free 8863 KiB (9572 before), no load failures.
* Emulator caveat for loading frames: a temporary timing build (not
  committed, `dec12-tq`) logged 136 SD opens at 14.9 to 25.2 ms each
  and 65 RomFS opens at most 6.7 ms. Small model and animation loads
  ended on 16.7 ms boundaries (33 or 50 ms) whatever their size. The
  TTC place frame (about 1.6 s) is mostly about one frame per SD file
  across 21 files. Azahar seems to finish FS requests on frame boundaries.
  Treat these loading pauses as emulator figures; console load timing is owed.

## Dec 12: return to play and movement on one product

Old Azahar at 100 percent with Null audio, stereo off and no gameplay
screenshots. This is not cycle accurate. See the [pack](QA-PACK.md)
for package hashes and the hardware checklist.

* [TTC](dec12-ttc.txt): 5.925 s from boot log to first scripted step,
  including 958 ms foreground wait. The motion and four-view results
  reproduced the round 6 rows below, including four and three hitches
  respectively. Sampled heap peaked at 3771 KiB. Linear and VRAM free
  minima were 10598 and 4194 KiB. Loading a new place still pauses much
  longer: [travel](dec12-travel.txt) recorded a 1737.98 ms frame.
* [Four Cogs](dec12-exit.txt): scripted loopback, two rounds at 29.62
  fps mean across 46 windows, 33.78 ms mean reciprocal, 13 hitches up
  to 67.30 ms. Peak sampled heap 4990 KiB, minimum free linear and VRAM
  9572 and 4194 KiB. The single hitch after leaving fell from 100.43 to
  67.00 ms. The clip list only stores IDs and a reference. Clearing it
  no longer waits an additional VBlank. The actual pose cache still
  publishes and releases buffers after the regular GPU fence.

## Round 6: one product, Old Azahar

Same [baseline](BASELINE.md) bake, 100 percent Old model and aggregation,
Null audio, stereo off. The [TTC log](r6-timing.txt) includes all four
TTC views and no gameplay screenshots. The [orbit dump](r6-orbit.txt)
was a separate run. These are means of one-second samples and reciprocal
frame times, not percentiles. Emulation is not cycle accurate.

| Workload | Samples | fps min / mean / max | Approx ms | Hitches >=50 ms | Worst ms |
| --- | ---: | --- | ---: | ---: | ---: |
| Initial idle | 2 | 29.7 / 29.80 / 29.9 | 33.56 | 0 | none logged |
| Run, turn, jump, walk, orbit | 10 | 26.9 / 29.50 / 29.9 | 33.93 | 4 | 67.18 |
| Four TTC views | 49 | 28.9 / 29.84 / 29.9 | 33.52 | 3 | 67.64 |
| Four-Cog input | 20 | 27.8 / 29.79 / 29.9 | 33.57 | 1 | 73.90 |

Offline boot log to first step was 5.891 s, including 0.959 s for
foreground coverage. This is 0.769 s longer than the original baseline
and 2.240 s shorter than the round 5 after run. Peak sampled heap was
3771 KiB; minimum free linear / VRAM 10598 / 4194 KiB. The 12 MiB
linear target is still missed. All seven hitches were wait-dominated.
No offline timing frame logged over 100 ms. See [streaming](FLICKER.md)
for read sizes and the limits of the orbit result.

[Loopback input](r6-battle.txt) uses the same four opponents and
WaitForInput interval as the baseline. Peak heap 4599 KiB, minimum free
linear / VRAM 12298 / 4194 KiB. HUD took 40.87 ms of the 73.90 ms
frame. There was also a 66.83 ms network entry hitch just before the
active interval. No working DSP, stock AI or attack movies. These figures
cannot establish sustained 30 fps in a fight. HARDWARE-OWED.

Recalculate with `python3 -I tools/perf_test/round_stats.py qa/oldperf/{before-timing,r6-timing,before-battle,r6-battle}.txt`.

## Round 5: Old Azahar, not hardware

Same TTC bake, emulator profile and sample aggregation as [baseline](BASELINE.md).
The [TTC run](after-timing.txt) used 2f902f1, before the final change
to **online battle music only**. The [input run](final-battle.txt) used
d251bfd. No gameplay captures during timing. All times below are emulated.

| Workload | Samples | fps min / mean / max | Approx ms | Hitches >=50 ms | Worst ms |
| --- | ---: | --- | ---: | ---: | ---: |
| Initial idle | 2 | 29.8 / 29.85 / 29.9 | 33.50 | 0 | none logged |
| Run, turn, jump, walk, orbit | 10 | 27.9 / 29.30 / 29.9 | 34.15 | 6 | 66.85 |
| Four TTC views | 49 | 27.9 / 29.68 / 29.9 | 33.70 | 11 | 67.64 |
| Four-Cog input | 19 | 27.4 / 29.72 / 29.9 | 33.67 | 3 | 73.36 |

Peak sampled heap / minimum free linear / minimum free VRAM in KiB:
9252 / 10867 / 4194 offline, 9653 / 12298 / 4194 in battle. Offline
boot log to first input went from 5.122 to 8.131 s, including 3.215 s
waiting for initial coverage. This is not a measured street transition.
The first idle hitch moved out of gameplay. Some 67 ms frames remain.
The offline linear minimum is below the 12 MiB eviction target.

The existing `battle: sound` label supplies the 20 s clock, with a 60 s
input hold. `tools/perf_test/four_cogs.py` uses only a private loopback
test connection, the pinned DC packer and the unmodified client binary.
Set `TT_ETC` to stock `etc`, `TT_DATA` to the installed bake and `TMPDIR`
to a lane directory. Under the native lock with nice 15, run
`.venv/bin/python -I -B tools/perf_test/four_cogs.py APP OUTPUT --seconds 75`.
Use `--capture` separately for a short visual check. The test requires
an active input state, four suit IDs and completion. It does not time
Sound or other movies. The baseline repeatedly opened the battle track
on SD even without audio. A separate intermediate run at 2f902f1 also
showed about 37 ms under actors but did not finish and is excluded.
After the fix, the active round settled near 29.9 fps. Both runs were
silent. This difference does not predict the result with working DSP.

HARDWARE-OWED: emulation is not cycle accurate. These timings do not
establish 30 fps, memory safety, load time or audio on an Old console.

## Loopy Lane HQ pressure repro, round 5

The round 5 table predates `9eb199c`. That revision was measured
separately at the second Loopy Lane HQ door with the same first four
poses as `d251bfd`. At pose 4, the last 15 sampled windows averaged
14.98 fps [before](before-hq.txt) and 29.92 fps [after](after-hq.txt).
Both delivered 109 draws and 9445 triangles in the last window. All four
top-screen pose images matched byte for byte. The repeated wait was for
an empty chunk under linear pressure. [Flicker notes](FLICKER.md) give
the repro, residual capture and wait hitches, and limits of the images.

## Earlier static counts

| Cost | Before 21cabb52 | After c723ca1 |
| --- | ---: | ---: |
| BattleFx + BattleMovies initial SD prop model and clip requests | 50 | 40 |
| File bytes for those requests | 557440 | 496768 |
| Old street path walkers submitted to model drawing | up to 96 actor slots | up to 8 walkers |
| Four type C bodies plus f, bf, cc, sc heads: vertices | 1850 | 1490 |
| Same sample: triangles | 1816 | 1396 |
| Same sample: batches | 33 | 33 |
| Type B skeleton body: triangles | 1494 | 396 |
| Six bodies: neutral, walk and defeat morph frames, bytes | 6591952 | 2810032 |
| Attack/reaction slots across the six bodies | 60 | 8 |
| Old morph frame payload ceiling including actions, bytes | 41702448 | 6008000 |
| TTC near and far geometry, textures and fog | see baseline | unchanged |

The prop delta removes nine model reads and one animation read. The initial
sky, minimap and laff atlas reads moved to setup, so those reads still count
against cold launch. The shared cache reuses the least recently played
eligible slot and waits for the batch to publish replacements. The ceiling
sums all six base groups and the largest ten other baked actions per body
before, or eight largest overall after. It deliberately includes actions
that may never play. It excludes allocator overhead, staged/cancelled work,
geometry, textures, attachment matrices and other subsystems. The old
ceiling exceeded the entire 24 MiB linear heap; it was not measured usage.
New retains full meshes and shares the eight-slot limit (16430552 bytes
by the same conservative calculation). Repeated fights still need a soak.

The street limit applies only to walking paths, not battle overrides,
scripted actors, contact or networking. Stereo shares the list between
eyes. The existing nearest-eight remote Toon cap and local Toon detail
are unchanged. Asset checks do not validate how low meshes look up close.

## Host regressions

At `72f111c` the [SD manifest check](host-regressions.txt) regenerated
the checked-in Cog table exactly. The 24 body meshes
have nonempty batches for clothing and hand tint or skeleton ties. Normal
clips have head attachments, including defeat clips.

At `71a2fa9` a temporary Panda3D 1.10.15 wheel unblocked the
[pipeline replay](pipeline-checks.txt). All 66 fixtures returned OK:
29 far-color, three ground-split and 34 synthetic fidelity scorer tests.
They check geometry, texture handling and scoring logic, not rendered frames.

At `f331894` five [host timing and selection checks](timing-fixtures.txt)
exited 0. The profiler reported the injected 125 ms hitch under loads.
With `shots off`, the parser produced the same inputs, step times, labels
and completion tick as with capture enabled, including all four TTC views
and the Cog attack series. This checks the script, not the frame cost of
playing a battle. The host fixture now uses the same touch type and key
bits as the pad tables and includes the front end's tutorial skip setter.

## Fixed-camera visual comparison

Both profiles completed all eight views at d251bfd. The unmodified
[scorer returned 1](visual-r5.txt). Old vs New SSIM was at least 0.9992,
but both missed the near texture and off-edge targets against pinned
stock at TTC and Donald's Dock. Silly Street near frames were identical
with Old chunks 6 and 54 at far detail. These captures include slow
render-target dumps and loads, so they are excluded from the timing table.

## Still to measure

1. Install and time both packages on a console. The built CIA profile
   check found Legacy, 64 MB, no L2, 268 MHz and DSP read/write mapping.
2. See round 7 for the two baseline near comparisons. Recheck on new
   SD content at the same poses. Inspect close Cog faces, joint attachments,
   disguises, defeat clips, crowd turns, shadows and labels in both eyes.
   Save each `log.txt` with the full tested commit as line 1, then run
   `python3 -I -B tools/perf_test/ttc_stats.py <log.txt>` on each copy.
   This includes entry hitches and every paired fps/memory sample in the
   four fixed TTC poses. Compare only logs from matching bakes. Keep the
   original logs for per-frame causes and review of the visual gate.
3. On the same local setup run the front end through Toontorial and TTC.
   Measure cold launch and zone entry separately. With `shots off`, record
   all fps samples and hitches through a walk and a confirmed four-Cog
   fight, including movie changes. Log heap, linear and VRAM through
   repeated fights and transitions. Keep screenshots separate from timing.
4. Real Old 3DS or 2DS still owes 30 fps in both scenarios, no stutter over
   100 ms, TTC under 20 s and no crashes or allocation failures. Emulator
   numbers alone cannot establish those outcomes.

## Two scripted rounds on Old Azahar

The [movie log](r7-movies.txt) records checkout `9295aa0`, the same
`b468f73` 3DSX, plus the new local fixture. Use the loopback setup above
with `--movies --seconds 104`. Recalculate with
`python3 -I tools/perf_test/round_stats.py qa/oldperf/r7-movies.txt`.
The client chooses group Sound twice from inventory. The fixture uses
stock DC packing and predetermined results. The first movie contains
Sound and four Cog replies (29678 ms). The second includes four defeats
(9600 ms). The client acknowledged both movies and the reward and left
after Resume. The script labels supply time only. There is no Drop gag.

From first active input to battle exit, 46 samples averaged **29.62 fps**
(27.8 to 29.9, mean reciprocal 33.78 ms). Thirteen hitches reached 50 ms,
worst 72.72 ms. Entry took a separate 66.83 ms frame. **After exit there
was a 100.43 ms hitch** as the tabs reopened, with 33.85 ms in place.
Peak sampled heap was 4990 KiB, minimum free linear / VRAM 9572 / 4194 KiB.
Peak sampled draws and triangles were 197 and 16264, over the provisional
whole-frame targets. No skipped draws were logged. Boot captures only.
Timing says nothing about movie appearance, physical DSP, stock AI or a
console. HARDWARE-OWED.

## Round 7 package and fidelity checks

The [current comparison](visual-r7.txt) still exits 1. Both failing
near views on Old matched the rebuilt 21cabb52 baseline in every RGB
pixel. The original baseline sweep stopped early, so Dock was checked
separately. The product runs both finished all eight views. These
results narrow the two misses to content or behavior already present
on this SD set. They do not rule out missing scenery during play.

The installed CIA could write zero-filled screenshots. The first 1024
unmapped reads started at VRAM address 0x1f000000 in `__sfvwrite_r`.
The standard CIA now carries the same read-only VRAM range as
`tools/release/one_scan.rsf`. No 3DSX byte changed. The installed CIA
[replay](r7-cia.txt) logged zero unmapped VRAM reads and produced
visible images on both screens. This fixes the debug capture path.
It does not establish the cause of dark geometry on hardware.

Use an isolated SD with `TT_OFFLINE=1`, the same `TT_DATA`, and
`AUTOTEST_ONLY='idle,run forward,running jump'` with
`tools/dev/azahar_cia_test.sh "$PWD/toontown3ds.cia" 28 OUT`.
Check `python3 -I tools/perf_test/cia_profile.py toontown3ds.cia --capture OUT`.
The CIA confirmed DSP memory mapped. Neither package reached working
DSP on this setup. The CIA reported ndspInit failure 0xD880A7FA.
The complete host performance suite returned 0 on `eb83dee`.

## Round 3: bottom screen and stereo cost (2026-12-12)

Product `12beef3` (3DSX `2697e296`, CIA `33fa29bb`). The Map tab's
teleport row and the tab bar with the laff pocket were redrawn every
frame as about 700 citro2d strips and fans. They now render into two
VRAM textures when their inputs change. Old Azahar TTC orbit: bottom UI
1.48 to 0.29 ms per frame. Same motion steps after the row alone: mean
frame CPU 4.93 to 4.14 ms. Fps windows stay 29.64 because Azahar is
vblank bound. Bottom shots differ only in a few outline edge pixels.
Travel passes all eight arrivals. VRAM free 4194 to 3938 KB.

Stereo at slider 100 (Alex's video had 3D on): 254 to 266 draws and 28k
triangles per frame against 127 to 130 and 14k mono. Frame CPU 7.5 ms
against 4.9. Azahar charges no GPU time, so the console cost of the
doubled world pass is unknown. See [r3-ui.txt](r3-ui.txt) and
HARDWARE-OWED item 9.

Zone streaming recount (product `ff1c0c8`, 3DSX `6b8dc01c`, CIA
`52f24822`): `Zone::update` recounted the submitted set three times a
frame with unchanged inputs. The recount now returns early on equal
inputs. Old Azahar idle TTC frame CPU 3.94 to 3.06 ms, place lap 0.78 to
0.24 ms. Four-Cog movie rounds mean CPU 5.49 to 4.85 ms (54 windows,
29.88 fps). Orbit trace still 0 of 269 frames with a hole, travel passes.
See [r3-memo.txt](r3-memo.txt).

Frame pacing (product `065dcfa`, 3DSX `443d17ed`, CIA `7ab1841c`):
citro3d at `C3D_FrameRate(30)` moves its frame counter only on every
second vblank, so a frame just over 33.3 ms waited to 66.7 ms. citro3d
now runs at 60 and `tt::gpu::frameBegin` keeps frames two vblanks apart.
Temporary spin builds on the TTC motion steps: 20 ms extra work holds
29.9 fps in both; 30 and 38 ms give 15.0 fps on the old pacing and 20.0
on the new. Unforced play 29.9 fps, no hitch lines. Four-Cog rounds 29.91
fps mean; three first-battle load frames log at 50.1 ms. Travel passes,
six host checks exit 0. See [r4-pace.txt](r4-pace.txt).

Stereo replay (product `915b12b`, 3DSX `c02d6c41`, CIA `9b75d3a7`): both
eyes share the view matrix and differ only in the projection uniform, so
the right eye copies the left eye's command span and rewrites its
projection uploads instead of walking the scene again. Old Azahar with the
slider at max: TTC idle CPU 5.73 to 3.82 ms (mono 3.31), four-Cog rounds
6.62 to 5.26 ms, fps 29.93 both. All 24 fixed-view stereo frames are
byte-identical to `065dcfa`; stereo and mono travel pass; seven host
checks exit 0. The console GPU still draws two eyes, and the copy's
console CPU cost is unmeasured. See [r5-stereo.txt](r5-stereo.txt).

Memory soak (round 6, source `915b12b` plus the opt-in autotest `repeat N`
trigger): six passes of the offline travel route (36 tunnel and door
approaches, 0 failures, 0 panics). From the second pass on every step ends
with the same heap (within 1 KiB), linear free and VRAM free memory, so
repeated zone changes do not leak in Old Azahar; load hitches repeat the
same counts and the same 1377.9 ms slowest card frame each pass. Battle
frames break down as zone about 126 draws, four Cogs 33, props 17, Toon 14,
shadows 5. See [r6-soak.txt](r6-soak.txt). A longer console session is still
owed: Azahar does not model fragmentation from the real system allocator.

Held-prop joint tracks and heap allocations (round 8, product `7ddf92a`,
3DSX `792d36f6`, CIA `10f30a30`): `BattleFx::getJnt` opened `.jnt` files
on the draw path, so every Sound movie start cost a failed open of a
missing neutral track (retried each movie) and the first read of the
attack clip track: frames of 56.28 and 50.18 ms (largest section dact).
Tracks now load on the shared asset loader thread, misses are remembered
and `onAttack` prefetches the clip track. Six battles in a row (12
movies) log no Sound-start hitch; the only hitch line is the fixture's
login-time street graph read. Autotest stats lines now count heap
allocations per second: TTC main thread 24.9 per second (max 108), four-Cog
rounds 19.8 (max 90), so under one per frame on average. Other threads
make about 90 per second online, from libctru's `poll()` copying its
pollfd array in the net thread's zero-timeout poll loop; not changed.
See [r8-jnt-alloc.txt](r8-jnt-alloc.txt).

Main-thread watchdog (round 8, product `aab4547`, 3DSX `6c26c31c`, CIA
`60d4190b`): three of nine watched Old Azahar single-battle runs stopped
sending heartbeats for minutes. The guest log keeps its 10 s spacing over
the gap, two gdbstub dumps show normal frames and idle loaders, and one
pause ended right after the gdb attach, so emulated time stopped with the
client. That reads as an emulator pause on this loaded box, not a client
deadlock, but it is not proven. A watchdog thread now logs and flushes the
last profiler section and GPU wait state after 3 s with no frame; a forced
4.5 s stall was reported at 3000 ms and resumed after 4501 ms, and normal
runs log nothing. See [r8-watchdog.txt](r8-watchdog.txt).

Battle panel bands (round 8, product `b4294a6`, 3DSX `f437bb8b`, CIA
`012cacaa`): a temporary timer build put the battle bottom screen at Cog
cards 0.67 ms, gag grid and buttons 0.56, Toon cards 0.10 and header 0.06
per frame. The Cog cards and the gag grid now draw through two
`LayerCache` bands (up to 256 rows now) keyed on every input, with the sky
drawn into the band so it is opaque. Old Azahar four-Cog rounds: bottom UI
1.40 to 0.23 ms per frame, frame CPU 4.88 to 3.89 ms (54 samples each),
29.91 fps, no hitch lines, rewardDone. 67 of 221 bottom captures are
identical, 134 differ in 64 or 65 edge pixels (health light glow top row),
the rest in blink or laff pulse phase. VRAM free 3938 to 3298 KB. See
[r8-battle-ui.txt](r8-battle-ui.txt).

Zone chunk command spans (round 9, product `80668a2`, 3DSX `a8e6cecf`,
CIA `f4a17d6b`): `Renderer::drawModelCached` records a zone chunk pass's
citro3d words once and copies them on later frames (`render/cmd_span.*`).
Old Azahar: TTC dplace 1.88 to 0.48 ms, frame CPU about 3.3 to 3.8 down
to about 2.3 ms; four-Cog movie fixture dplace 1.53 to 1.93 down to 0.44
to 0.50 ms in battle windows, mean frame CPU 3.96 to 2.72 ms, 29.92 fps,
rewardDone. Mono and stereo `view:` frames byte-identical to `b4294a6`
except the loading card tip; travel passes; 0 span refusals, 0 panics.
See [r9-spans.txt](r9-spans.txt). Console GPU work is unchanged.

Make-a-Toon read-ahead (Dec 13 round 1, product `7ce0b7c`, 3DSX `101225c6`,
CIA `b8be2a0b`): the next shop's room, the smoke frames and, from
Pick-a-Toon with an empty square, the room and first shop load on the
shared AssetLoader. Old Azahar front-end script on the loopback fake
server: shop changes 160 to 443 ms frames to none logged, Make-a-Toon
entry 395 to 111 ms (mat_gui.ttm left), linear free low 11741 to 10698
KiB. Travel passes, 0 panics. The `input` profiler section in motion
steps is mostly the autotest-only orbit trace log (0.33 of 0.38 ms).
See [d13-frontend.txt](d13-frontend.txt). Console read speed is owed.

Toontorial entry behind the loading card (Dec 13 round 3, product `2a1a043`,
3DSX `6a3c01be`, CIA `060ea5ca`): the interior loaded inside the net event
loop with the last Make-a-Toon frame frozen (617 ms frame in Old Azahar).
The card is now presented for one frame and the place loads on the next.
Interior read 416 to 412 ms; card frame 117 ms; toonArrived to shop 710 to
1028 ms in Azahar, about 110 ms of it the card's models and about 100 ms
the autotest capture. Skip path, travel and nettest pass, 0 panics.
See [d13-tutorial.txt](d13-tutorial.txt).


SD log writer thread (Dec 13 round 4, product `61e41e2`, 3DSX
`0d448a05`, CIA `1366b40c`): game threads no longer write log.txt; lines
queue in memory and a writer thread writes them. Old Azahar main-thread log
time 5.3 to 5.0 ms per second in TTC motion (autotest lines), worst single
call 461 to 336 us. The SD write is cheap in the emulator, so the console
gain is unmeasured. Travel, four-Cog movies and the front end pass, 0
panics. See [d13-log-writer.txt](d13-log-writer.txt).

Morph draw spans (Dec 13 round 5, product `a6c4f68`, 3DSX `2fbe4d89`,
CIA `17e4be60`): Toon, Cog and animated prop parts copy recorded batch
commands. Old Azahar offline TTC frame CPU: idle 2.47 to 2.33 ms, 8
stress Toons 3.72 to 2.63, 16 stress Toons 5.48 to 3.46 (Toon drawing
3.77 to 1.80). Four-Cog movies: Cog drawing 0.31 to 0.20 ms. Same draws
and triangles; movies, stereo movies, travel and front end pass, 0 panics.
See [d13-morph-spans.txt](d13-morph-spans.txt).

Untinted drawModel spans (Dec 13 round 6, product `2eceee5`, 3DSX `d0df7744`,
CIA `69bb0822`): Cog heads, battle props, interiors and other untinted
models copy recorded batch commands. Old Azahar four-Cog Cog drawing 0.37
to 0.27 ms, same draws; view captures byte-identical apart from loading
tips; travel and front end pass, 0 panics. See [d13-draw-spans.txt](d13-draw-spans.txt).

Loading card read-ahead (Dec 13 round 8, product `a7840ec`, 3DSX `80b39e48`,
CIA `c900ab9b`): the card's three RomFS models are read on the loader during
the departure movie. Old Azahar offline travel: the card's first frame was
127 ms on all 8 transitions, now no frame over 100 ms on the card ('read
ahead, 0 ms'); travel, four-Cog movies and front end pass, 0 panics. The
Toontorial entry card still reads them (no departure movie). See
[d13-card-ahead.txt](d13-card-ahead.txt).

Installed-zone memo and minimap on a card frame (Dec 13 round 9, product
`17a14ff`, 3DSX `602c5364`, CIA `33b58c2c`): door and tunnel triggers no
longer stat the SD card for a zone already asked, and the destination
minimap is read on a loading card frame instead of the first fade-in frame.
Old Azahar offline travel: the three 40 to 41 ms map frames and the repeat
trigger frames (66.8 and 32.8 ms) are gone, hitch lines 31 to 26; a first
trigger to a new zone still pays its stat (33 to 41 ms in the emulator).
Travel, four-Cog movies, front end with Toontorial and skip pass, CIA boots,
0 panics. See [d14-trigger-map.txt](d14-trigger-map.txt).

Toon HQ door leaves read ahead (Dec 13 round 9, product `085ed01`, 3DSX
`c4c39c8b`, CIA `78238b12`): each place's HQ door models are read at boot or
on its load frame behind the card instead of on the walk-in frame. Old Azahar
offline travel: HQ walk-in frame 110 to 67 ms, card-drop after leaving the HQ
122 to 91 ms; the Loopy Lane card-drop (91 to 118 ms) and HQ interior load
(642 to 676 ms) rose without running that code, likely SD order. Travel,
four-Cog movies, front end with Toontorial and skip pass, CIA boots, 0 panics.
See [d14-hq-doors.txt](d14-hq-doors.txt).

Fade-in frame file write (Dec 14 round 10, product `e3ee193`, 3DSX
`7e0dfc23`, CIA `e935ff1c`): hitch lines now name the main-thread file opens
of the frame (`a0b37be`). They showed the first fade-in frame after every
load writing `load_profile.txt` (51 to 53 ms of 91 ms on streets, 33 of 58 ms
in the playground, Old Azahar). The report stays in the log only: no arrival
on the travel route logs a 50 ms frame now, interior load frames 676 to 626
and 592 to 543 ms. Travel, four-Cog movies, front end with Toontorial and
skip pass, CIA boots, 0 panics. See [d14-fade-file.txt](d14-fade-file.txt).

Toontorial loading card (Dec 14 rounds 11 and 12, product `62edaa4`, 3DSX
`b7426353`, CIA `237132f4`): the Toontorial entry has no departure movie, so
its card read its three RomFS models on its first frame (174.6 ms, Old
Azahar). The front end now reads them on the loader from the Make-a-Toon name
step; that frame logs no hitch and the card reports `read ahead, 0 ms`.
Front end with Toontorial and skip pass, CIA boots, 0 panics. See
[d14-tutorial-card.txt](d14-tutorial-card.txt).

Front-end art read ahead (Dec 14 rounds 13 and 14, products `bf4e4f8` and
`a9beab3`, 3DSX `1a3f72ad`, CIA `d6de28b9`): the connecting scroll, Pick-a-Toon's
art and Make-a-Toon's buttons were read on the main thread on their first
frames (43, 57 and 60 ms, Old Azahar), and the scroll again on the Create!
frame (59 ms). They are now read on the loader ahead of those screens, each
reports `read ahead, 0 ms`, and no front-end frame outside screenshots and
the Toontorial place load (behind the card) logs a hitch. Front end with
Toontorial and skip pass, CIA boots, 0 panics. See
[d14-frontend-art.txt](d14-frontend-art.txt).

Place load frames (Dec 14 rounds 15 and 16, products `ee40158`, `c0201fc` and
`817493a`, 3DSX `750e300c`, CIA `e97be4f9`): the TTC butterflies (about 700 ms),
the street and playground animated props (290 to 420 ms) and, after any
interior, the sky (134 ms) were read on the main thread while the loading card
was frozen. Butterflies and props now load on the shared loader and land
before the zone is playable; the sky stays resident indoors. Old Azahar TTC
load frame 1428 to 438 ms (playable 2413 to 1427 ms), Loopy Lane after the HQ
1212 to 635 ms (playable 2398 to 1946 ms). Travel and front-end skip pass, CIA
boots, 0 panics. See [d14-load-frame.txt](d14-load-frame.txt).

Zone sync reads (Dec 14 round 17, product `3c877bc`, 3DSX `bb3b7741`, CIA
`84e1b661`): after a place streamed in, zone actors and fishing reread the
zone's points, the Cog building data took about 5,000 small reads, the field
office shell and anchor were read again on every street, a missing HQ elevator
file was probed in every Toon hood and the knock-knock doors were reread after
any interior (16 to 116 ms each in Old Azahar). Each is now read once or kept.
Old Azahar load frames: Loopy Lane after the HQ 635 to 384 ms (playable 1946 to
1713 ms), TTC 438 to 366 ms, Punchline Place 626 to 459 ms, HQ interior 626 /
542 to 509 / 425 ms. Travel and front-end skip pass, CIA boots, 0 panics. See
[d14-zone-sync.txt](d14-zone-sync.txt).

Trolley (round 17, product `c76a11f`, 3DSX `988a672f`, CIA `cede453d`): the
car was read again (with a GPU wait) on every playground arrival; it now stays
resident through its hood. Old Azahar TTC load frame 366 to 269 ms (playable
1360 to 1260 ms); over this lane the TTC load frame went 1428 to 269 ms. Travel
and front-end skip pass, CIA boots, 0 panics. See
[d14-zone-sync.txt](d14-zone-sync.txt).

Interior read ahead (round 18, product `d297e29`, 3DSX `ef98a853`, CIA
`a2bbfc09`): the interior model was read on the loading card frame; it is now
read on the shared loader during the door movie. Old Azahar HQ interior load
frame 509 / 425 to 342 / 225 ms (playable 541 / 458 to 375 / 257 ms). Travel
and front-end skip pass, CIA boots, 0 panics. See
[d14-interior-ahead.txt](d14-interior-ahead.txt).

Departure pause (round 18, product `f0dcb75`, 3DSX `439859df`, CIA
`a9575138`): the street stops queuing chunk reads once the departure movie
starts (an uncovered chunk in view still reads), so the card frame's unload
does not wait on the loader. Old Azahar HQ interior load frame 342 / 225 to
192 / 192 ms (509 / 425 at the round start). See
[d14-interior-ahead.txt](d14-interior-ahead.txt).

Door stat trim and battle reserve (round 19 to 20, product `44842f7`, 3DSX
`b91cddc7`, CIA `d5a4bb12`): the door trigger frame stats one interior file
(83.6 to 50.1 ms), interior card 191.5 to 158.1 ms, street walk-out 384 to
334 / 351 ms. In an Old 3DS battle the zone leaves 50 draws / 3000 triangles
for actors: four-Cog movie rounds draws mean 150.4 to 134.6, peak 197 to 174
(still over 150), triangles peak 16,264 to 15,141. See
[d14-door-battle.txt](d14-door-battle.txt).

Battle reserve 70 and streaming Cogs held (round 20, product `8e81664`, 3DSX
`91d1d546`, CIA `d6f62d9a`): actors measure 50 to 71 draws, so the Old battle
reserve is 70. Four-Cog movie rounds: draws mean 134.6 to 124.3, peak 174 to
157, windows over 150 from 16 to 5 of 62. Cogs no longer show as coloured
boxes or headless at battle start. See [d14-door-battle.txt](d14-door-battle.txt).

Zone reopen (round 21, product `3823673`, 3DSX `22311788`, CIA `bad9a468`): a
reopened `.tz` skips its per-mesh header reads, and the two most recent zones
keep their metadata block (245 to 500 KB each) in heap. Old Azahar travel:
street re-entry load frame 351 / 368 to 251 / 251 ms, TTC re-entry 276 to
209 ms, first arrivals unchanged, peak heap 3.9 to 4.4 MB. See
[d14-zone-reopen.txt](d14-zone-reopen.txt).

Mesh checks on the loader (round 22, product `ba6b443`, 3DSX `52840cc0`, CIA
`9f75aae6`): on a first open the per-mesh header checks run on the zone loader
thread before its first chunk read. Old Azahar travel: Loopy Lane first
arrival load frame 626.6 to 509.6 ms (playable 1177 to 1059 ms), Punchline
Place 425.9 to 325.7 ms, re-entries unchanged. See
[d14-zone-models-loader.txt](d14-zone-models-loader.txt).

Street branch files (round 23, products `0c0d074` and `d1fd717`, 3DSX
`91fca381`, CIA `bc14f96d`): a tunnel into a street cell (2226, 2301) had
probed cell-named files, so the street's animated props and Cog building
data were missing after a tunnel; fixed with `world::fileZoneOf`. The parsed
.tsb and the prop set now stay through the street's interiors. Old Azahar
travel: street walk-out load frame 250 to 167 ms, HQ interior 158 to 141 ms,
Loopy Lane tunnel 509.6 to 576.4 ms (it now reads the correct data). See
[d14-street-branch.txt](d14-street-branch.txt).

Small zone files read ahead (round 24, product `e6e6730`, 3DSX `4a6e970f`,
CIA `84e86da6`): the .tsb, suit_exterior.bin, .tsp, .kkd, .tap, .tmap and the
cogdo shell a street arrival needs are read on the shared loader during the
departure movie instead of on the load frame. Old Azahar travel: Loopy Lane
tunnel load frame 576.4 to 302.1 ms (about 100 ms of it is the autotest card
screenshot), Punchline Place 359.0 to 217.0 ms, Toontown Central return 199.3
to 150.4 ms, interior and walk-out frames unchanged. See
[d15-file-ahead.txt](d15-file-ahead.txt).

Place files read ahead (round 25, product `cda3e75`, 3DSX `973df331`, CIA
`f0cf9f3b`): each place's .pts and an interior's .ttc are read on the shared
loader during the departure movie, and the .tz existence answer is kept per
file. Old Azahar travel: HQ interior card 141 to 75 ms, street walk-out 167
to 83 ms, Loopy Lane tunnel 302 to 226 ms (80 to 100 ms of it is the autotest
card screenshot), Punchline Place 217 to 150 ms, Toontown Central return 150
to 100 / 117 ms. See [d15-place-ahead.txt](d15-place-ahead.txt).

Exit probe and card wait (round 26, product `c7f9a83`, 3DSX `d09ab522`, CIA
`cabd5eec`): door and tunnel targets within 14 units are checked for
installation on the shared loader before the trigger fires, and Zone::unload
skips its GPU wait when no mesh was submitted since the last frame fence.
Old Azahar travel: first HQ door and 2301 tunnel trigger frames 50.1 / 50.0
ms to under the 50 ms hitch line, HQ interior card 75 to 58 ms, Punchline
Place 150 to 134 ms, Toontown Central return 117 / 100 to 100 / 100 ms. See
[d15-exit-probe.txt](d15-exit-probe.txt).

Audio on (round 27, product `214a2c6`, 3DSX `b7e0c8c9`, CIA `ca37b9ed`):
earlier Azahar runs were all silent; DSPFIRM supplies a stand-in DSP
firmware so audio runs in Azahar. With audio on, the round 26 build had a
77 to 86 ms frame at every street / interior music start, 188 / 192 ms on
Toontown Central returns, 9 battle hitches up to 133.8 ms and a 209.7 ms
Make-a-Toon frame. Music now opens, checks and prefills on its stream
thread with no main-thread wait, the playground ambience stays loaded in
its hood, and battle, Cog attack and Make-a-Toon sounds load on the shared
loader (world/sfx_cache). Old Azahar audio-on: arrival music 0 ms, no
music or sound frame over 50 ms, four-Cog battle fps window minimum 26.9
to 29.9, busy unchanged. See [d15-audio.txt](d15-audio.txt).

Fishing (round 29, product `f048c4e`, 3DSX `229c24bd`, CIA `5ef188c9`):
the round 27 build read every fishing asset on the main thread, with audio
on: a 302.9 ms frame at sit-down, 58 to 75 ms frames at each new pole clip
and 92.8 ms at the catch photo. Fishing models, sounds, panel art, hand
tracks and photos now load on the shared loader, read ahead near a spot.
Old Azahar fishing steps: 8 non-screenshot frames over 50 ms to 0; travel
and four-Cog regressions unchanged. See [d15-fishing.txt](d15-fishing.txt).

Donald's Dock (round 30, product `1487379`, 3DSX `a1962f08`, CIA `b42117d5`):
the round 29 build read the boat sounds one per frame, the boat deck and pier
collision and the swim sounds on the main thread after the DD loading card,
with audio on: a 172.5 ms frame and four 50 to 84 ms frames. They now load on
the shared loader. Old Azahar DD steps against the fake server: 5 frames over
50 ms after the card to 0; travel and four-Cog regressions unchanged. See
[d15-boat.txt](d15-boat.txt).

Knock-knock sounds (round 30, product `7c71fef`, 3DSX `1cc2b1e4`, CIA `e1ffdb6e`): read ahead
with the street's .kkd during the departure movie instead of two synchronous loads in the first
street arrival frame. Old Azahar Loopy Lane tunnel arrival frame 284.5 to 225.7 ms (audio on).

Zone front block (rounds 31 and 32, products `902d372` and `165157c`, 3DSX `fe36611f`, CIA
`3cc6b5d9`): a street or playground arrival read the .tz header, chunk table and metadata through
two main-thread opens. The front block is now read on the shared loader during the departure movie
(only the header and chunk table when the block is kept from an earlier visit). Old Azahar, audio
on: Loopy Lane first arrival validate 93 to 1 ms and its frame 225.7 to 126.7 ms (76 ms of that is
the autotest card shot), re-entry validate 11 to 27 to 1 ms, the street walk-out and TTC return
frames 67 to 83 ms to under 50. See [d15-zone-front.txt](d15-zone-front.txt).

Building anchors (round 32, product `ee64c07`, 3DSX `c481ba6b`, CIA `980759e7`): every street
arrival formatted and scanned anchor names for 128 block numbers (7 to 9 ms). One pass over the
points gives the same anchors (identical on all 577 baked .pts files). Old Azahar: zone sync anchors
7 to 9 ms to 0, the Punchline Place arrival frame 50.1 ms to under 50. See
[d15-anchors.txt](d15-anchors.txt).

Battle frame reserve (round 33, product `bf1adcd`, 3DSX `3c4de510`, CIA `08e9a93b`): the Old
battle zone left a fixed 70 draws for the sky, Cogs, Toons, props and shadows, and drop movies drew up
to 155. The reserve now follows the last frame's draws outside the zone (70 to 80). Old Azahar
four-Cog movies: sampled peak draws 155 to 148, zone 84 to 77 at peak, no hitch lines, same scenery
in same-camera frames. See [d15-battle-reserve.txt](d15-battle-reserve.txt).

Frame peaks (round 34, product `94b6bd3`, 3DSX `08bbc0bc`, CIA `b3bfc40f`): autotest stats print the
largest left-eye frame since the last line and the frames past 150 draws / 15k triangles; no
rendering change. Old Azahar four-Cog movies: two single frames at 153 / 154 draws, the rest at or
under 148. Travel: the TTC playground arrival view draws 139 draws / 15,368 triangles every frame
(zone 118 / 14,539). See [d15-peaks.txt](d15-peaks.txt).

Crowds (round 35, product unchanged `94b6bd3`): Old Azahar TTC with 8 stress Toons draws 246 / 19,377
(zone 113 / 13,660), 16 Toons 358 / 24,265. An Old frame reserve outside battle brought 8 Toons to 199 /
14,907 but dropped visible scenery, so it was not adopted. See [d15-crowd.txt](d15-crowd.txt).

Window lines (round 37, product `1a6bda0`, 3DSX `336fc66f`, CIA `678b2524`): world play logs a
`window:` line every 10 s, with or without autotest; no rendering change. Old Azahar travel and
four-Cog movies: 29.8 to 30.0 fps per window, lowest second 26.8 to 29.9 (card and screenshot
windows), lowest linear free 8.4 MB (four-Cog rounds). See [d15-window.txt](d15-window.txt).

Window line after HOME / sleep (round 38, product `05da068`, 3DSX `69f7c331`, CIA `8bb3ea10`):
an APT flag restarts the fps second and the play window after a suspension and logs
'window: resumed after N ms'; no rendering change. Old Azahar travel and four-Cog movies pass;
the CIA boots Old 3DS (268 MHz, no L2, Legacy 64 MB) and finishes its autotest. The resume path
is console-owed (HARDWARE-OWED 41). See [d15-window.txt](d15-window.txt).
