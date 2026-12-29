# 3DS rendering audit

Final code 231ddb7d on `astra/3ds-render-20261228`. Compared with
lane baseline 247dea43 and incoming 623fd989. [Test log](docs/test-log.md)
has the fixtures, raw counters and intermediate failures. No DC changes,
server changes, CIA installation or upload.

## Final pass

* **Storefront handoff.** The incoming client showed a new Field Office
  immediately and left a cold normal landmark unrequested at 100 ms.
  Both replacements now start loading during the drop. The old storefront
  remains at 6,799 ms and while assets are pending. The ready replacement
  appears at 6,800 ms, the stock stash point. Returning to an existing
  office skips the drop. The original bounce and squash remain absent.
* **Elevator riders.** Remote slot 3 was placed correctly on 0 of 4 floors
  in the incoming replay and 4 of 4 after the fix. Placement preserves
  empty slots and releases to battle. With one remote the median host
  cost of clearing poses and syncing the floor rose from 0.033 to 0.063
  microseconds, with seven from 0.038 to 0.177.

## Rechecked against the lane baseline

| Test | Before | Final |
| --- | --- | --- |
| Reversed Cog ownership order on 2200 and 2300 | 1,665 near and 786 far triangles changed | Zero changes and exact agreement with the mask union |
| 49 blocks during overlap and victory | 50 then 48 facades | 49 at both steps |
| Two active Cogs without reserves | 0 stored | 2 stored. Reserve promotion drives the exit doors |
| Normal doors at one second | Outside 100%, inside 50% | Both 68.75%, matching Panda |
| Map inside a Cog room | Rider X 5 overwrote street X 35, two peer markers leaked | X 35 retained, no leaked markers. Unmatched entries hide the arrow |
| TTC camera grid, 18,000 poses | 1,218 wrong hide decisions | Zero. The local name follows visibility |
| Stereo projection | Nine invalid anchors accepted | All nine rejected without altering outputs |
| Stereo minigame call replay | Four calls each for Cogs and remote Toons | Two per group, one per eye |
| Speech stress test | 548.71 px unbroken word | Four lines, 155.47 px maximum |
| Loopy Lane New60 at 40 degrees | Lost foreground cover, 50 draws, 14,685 triangles | Cover restored, 52 draws, 14,351 triangles |

Median host CPU for 49 resident blocks went from 2.072 to 0.810
microseconds per update. Recomputing the corrected 2311 mask cost
1,860/838 microseconds near/far versus 1,818/828 before. Five lamps per
cab add eight batches and 16 triangles across both cabs. The largest
room with two cabs totaled 1,896 triangles.

## Clean builds and motion

Ran `make clean` and `make -j3 cia` on 247dea43 and 231ddb7d. Both produced
a 3DSX and CIA. Both CIA profiles passed for 268 MHz, no L2, Legacy
64 MB, DSP and read-only VRAM. CIA size grew from 15,258,560 to 15,262,656 bytes.
ARM text, data and BSS grew from 4,081,036 to 4,091,620 bytes, leaving
102,684 bytes below 4 MiB. No C++ warnings. Both builds produced
four shader assembler warnings and a crtn.o GNU stack warning.

Matched Old Azahar software runs used installed TZ2 TTC with the map,
zero slider, audio muted and GPU timing simulation off. After startup,
both logged 29.9 emulated fps, 0/60 late starts, 101 draws and 13,949
triangles. CPU samples went from 3.64/2.92 to 3.63/2.96 ms. Both had
4,657 KiB heap used, 15,711 linear and 4,194 VRAM free. Screenshot
writes took 108.79 ms separately. Both boot screens and the run map
matched. Five of 96,000 top run pixels differed. Cause unknown.
The restricted SD set lacked six butterfly wing sets.

## World coverage and stock comparisons

Both 14,400-row view sweeps passed on final. Only the Loopy row above
changed in each comparison. Each TTC orbit had 0 missing resident chunks
in 3,600 samples. With fresh TTC, Old30 peaked at 150 draws and 14,999
triangles, with 25 missing and 121 skipped chunk observations across
1,440 samples. These are scene estimates.

A separate temporary 3DSX loaded the first room with a synthetic
Elevator state and no visible local actor. Both eyes showed closed,
opening and open doors. At seconds 5 and 6 the stereo midpoint of
each opening edge was within one pixel of the stock Panda render.
The 7.9 emulated fps window included a forced load and image writes.

The clean 3DSX captured Map, Toon and Debug in stereo on installed
and freshly baked TTC. Single-level near texture records fell from 33
of 56 to 0 of 115. The first awning crop went from 159/149 dark pixels
in the two eyes to 0/0. A green strip across the paving in the old Toon
shot was also absent. The bottom Map and Toon images matched. Debug
showed different resource counts. Signs remain softer than stock and
paving detail still arrives after reveal. Foreground wait increased
from 279 to 957 ms. The sampler remains linear with mip interpolation.

For legacy data, use the pipeline Python environment and set the resource
root and output directory for a fresh TTC bake.

```sh
python3 tools/pipeline/bake_street.py --resources "$TT_RESOURCES" --zone 2000 --separate-boat --out "$DATA/zones"
```

The new bake was tested in scratch storage only. Local evidence is in
`sdmc-out/render-audit/final/`, including 41 Azahar captures and stock
references from the original assets.

## Verification limits

Host tests passed for Cog contracts, fields, masks, rooms and doors,
renderer ordering and depth, player controls, retained geometry, camera
casts, remote smoothing, autotest sequencing, bounds, quality, projection,
names, wrapping, overlays, laff and map layouts, caches and 348 pad checks.
Pipeline tests passed for ground splits, far colour, near and TTC detail
and synthetic image scoring. The full-world hash test was skipped. The
official Old/New fidelity gate remains open. The first bake lacked Pillow,
the first script test had the wrong stub include order, and Azahar rejected
a launch argument. All three passed after correcting the test setup.

Alex's hardware is still needed to verify sustained 33.3 ms frames,
optional 60 fps, memory peaks, moving stereo separation, label depth,
flicker and near-plane clipping at doors and on dense streets. Live
local testing remains for takeovers, multiplayer boarding, reserve battles,
combat overlays and minigames. No claim of complete visual parity.
