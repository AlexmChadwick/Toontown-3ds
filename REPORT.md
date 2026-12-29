# 3DS rendering audit

Compared 247dea43 with a8e3c764 on `astra/3ds-render-20261228`.
All game runs used an isolated, offline, muted Azahar profile. No server,
DC file or installed data changed. Detailed results are in [the test log](docs/test-log.md).

## Reproduced defects

| Area | Before | After |
| --- | --- | --- |
| Overlapping Cog takeovers on 2200 and 2300 | Reversing owner order changed 1,665 near and 786 far triangles | 0 differences in either LOD. Each block protects only its own exclusions. |
| Normal elevator opening at one second | 100% outside, 50% inside | Both match Panda easeOut at 68.75%. Both eyes share one timestamp. |
| Entrance ride and floor lights | 4.5 s, one visible lamp per cab | 4 s, existing floors gray except the current one. Entrance stays open through battle. |
| Camera near the TTC doors | 1,318 incorrect hide decisions in 18,000 positions | 0. Measure from the head and hide the ordinary name with the body. |
| Label depth | 9 clipped anchors projected | 0. Reject outside the PICA depth range before dividing. |
| Top overlays | HUD on one eye and inconsistent target or depth for some labels | Both active eyes, per-eye world projections, explicit flush before restoring depth writes |
| Speech and lower screen | 60 W glyphs spanned 548.71 px. Four text areas overlapped the laff pocket. | Four lines up to 155.47 px. Clear pocket, bounded timing columns, fitted names, notices, whisper and race labels. |
| Loopy Lane, New60, 40 degrees | A distant box displaced foreground cover, 8 chunks, 50 draws, 14,685 triangles | 9 chunks, 52 draws, 14,351 triangles. Prioritize close cover only under pressure. |

## Cost and appearance

On 2311, updating a two-owner mask took 597/290 microseconds near/far
before and 757/333 after in 100-iteration host samples. Unchanged masks
stay cached. Room and two elevators with five lights each rose from at
most 30 to 38 batches and 1,880 to 1,896 triangles. No added textures.

With Azahar set to Old 3DS and zero stereo, a three-second TTC run on fresh
data held 29.9 emulated fps in both post-startup windows on both builds.
Late starts were 0/60 each. Samples matched at 124 draws, 13,998
triangles, 5% command buffer and 0.50 ms reported GPU. CPU samples
changed from 3.36/3.77 to 3.38/3.79 ms. Both ended the sampled motion
at 4,663 KiB heap used, 12,393 KiB linear and 4,194 KiB VRAM free.
Startup had one late start each. Screenshot writes took 108.79 ms
each after the sampled motion. The bottom image matched exactly and
16 of 96,000 top pixels differed. GPU timing simulation was off.

The pinned TTC art and DNA were reassembled offscreen with Panda 1.10.15
TinyDisplay at the same center camera and 40.2 degree vertical lens.
This comparison excludes actors and the dynamic sky. The old TZ2 had
33 of 56 near texture records without mip chains. A fresh default TZ3 bake
had 0 of 115. The fresh captures show the shop lettering and remove the
black awning streak. Signs remain softer than the reference and plaza
paving gains detail after reveal. I kept the existing linear and mip
filters. Replacing the old TTC data requires a fresh bake with
`tools/pipeline/bake_street.py --zone 2000 --separate-boat --out DATA/zones`.
Local captures are under `sdmc-out/render-audit/` and are excluded
from Git. The latest build does not replace installed zone data.

Two temporary 3DSX builds compared 791d48e0 and a8e3c764 with only
the first two pose holds shortened from 25 to 0.12 s in the test driver.
At 1.25 units, both eyes lost the clipped head and detached label.
The normal follow view matched exactly in both eyes, as did both
bottom shots. See `camera/before_1_top.png` and `camera/after_1_top.png`
in the capture folder.

## Verification

- Built the baseline and every change with devkitARM. Three development
  CIA builds and cia_profile checks passed. Final file 15,262,656 bytes,
  268 MHz, no L2, Legacy 64 MB, DSP and read-only VRAM mapping. ELF
  text/data/bss 4,081,036 to 4,085,684 bytes, 108,620 below 4 MiB.
  Linker warned about crtn.o missing .note.GNU-stack throughout.
  No CIA installation, upload or publication. Build products removed.
- Rebuilt Cog exteriors, two street sidecars and TTC. cogbldg_test,
  hidden_replay (3,696 cases, 4,660,896 triangles including restoration),
  nine Panda samples, elevator_pose and all 15 floor panels passed.
- Passed renderer replay (859 street draws, 65,536 actor matrices, both
  eyes and reverse depth), top_overlay, projection, nametags, nametag_edge,
  speech_wrap, text_cache, ui_corners, ui_strips, map_key, map_controls,
  laff_labels, pad navigation (348 checks), quality, placed_bounds,
  flat_facing, legacy_hq, batch_bounds, 12 camera sphere checks and
  player_rate on both TTC versions. Corrected the first batch_bounds
  compile's stub path. Autotest input and capture checks passed at 10,
  30 and 60 Hz including the new opt-in `only rendercheck:` sequence.
- Passed ground_split (3), far_color (29), near_detail (2, full-world
  hash test skipped), ttc_detail (4) and synthetic compare_views (34
  after installing missing SciPy). No official stock fidelity score.
- retain_test passed. Two 14,400-frame view_sweep comparisons, with
  installed and fresh TTC, failed before the priority fix and passed
  after. Zero accounting errors or cap overruns. All Old traces unchanged.
  Three timed runs per version on installed data used 0.07 s host user
  CPU each. TTC orbit had 0 missing resident chunks in 3,600 samples per
  bake. Sanitizers covered the mask, camera, UI and streaming checks.
- Three direct Azahar launch probes failed. The isolated offscreen app
  bundle worked. Baseline boot and partial idle, old and fresh stereo
  Map, Toon and Debug captures, matched motion and close shots are logged.
  The short captures have no complete timing window.

## Still open

Alex's Old 3DS needs sustained 30 and optional 60 fps measurements,
stereo slider sweeps, door and corner approaches, and busy street
and interior runs with real Cog takeovers, boarding, reserves and HUDs.
The 6.5 s elevator acknowledgement is unchanged. The sweeps still have
misses, skipped draws and lower-detail substitutes. The fresh Old30
sweep counted 25 misses and 121 skips across 1,440 samples. This audit
cannot rule out other flicker, depth conflicts or clipping on hardware.
