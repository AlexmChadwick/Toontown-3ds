c723ca162e2495a0bbea5207bfd9dff9f3ac5a91

# Old 3DS after changes, 2026-12-11

Partial. These are static asset counts and focused host checks. There is no
post-change frame rate, memory peak or load time yet. The shared workspace
was below its 4 GB build/render threshold. No new CIA, 3DSX, visual gate or
live server run. See [baseline](BASELINE.md) and [check log](host-checks.txt).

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

At `72f111c` the [host replay](host-regressions.txt) returned OK for 34
synthetic fidelity scorer fixtures and three ground-split tests. The SD
manifest regenerated the checked-in Cog table exactly. The 24 body meshes
have nonempty batches for clothing and hand tint or skeleton ties. Normal
clips have head attachments, including defeat clips. Neither the fixtures
nor the asset checks exercise rendering. The far-color tests still need
Panda, NumPy and Pillow in one environment.

## Still to measure

1. Rebuild and inspect both packages. Check the actual CIA exheader and
   record boot heap limits, profile and `cogs low` / `cogs full` logs.
2. Rerun host regressions and the Old/New visual gate. Compare the same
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
