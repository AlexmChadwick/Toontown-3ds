9eb199cc95b68f05ba75c4361b67f766caae1d36

# Old 3DS after changes, 2026-12-11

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

## Loopy Lane HQ pressure repro, final change

The table above predates `9eb199c`. The final product was measured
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
2. Recheck the two near misses against a matched baseline and the same
   SD content and poses. Inspect close Cog faces, joint attachments,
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
