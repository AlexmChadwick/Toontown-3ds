# 3DS rendering audit

Reviewed every change from 247dea43 through incoming 5375b8d7 on
`astra/3ds-render-20261228`. The reviewed code ends at debc1b86.
[The test log](docs/test-log.md) includes measurements, harness corrections
and limitations. All emulator work was offline, muted and offscreen.
No live server, installed game data or DC files changed.

## What changed

| Check | Before | Reviewed result |
| --- | --- | --- |
| Packed Cog blocks, near / far | 1,665 / 786 triangles changed when ownership order reversed | 0 / 0. The union of the individual masks also matches. |
| Overlapping ownership and waiting for victors | 50 then 48 facades for 49 occupied blocks | 49 at both steps. The door and facade switch together. |
| Active Cog roster with two Cogs and no reserves | 0 stored | 2 stored. Reserve promotion opens the exit even without an explicit joining state. |
| Normal elevator at one second | 100% open outside and 50% inside | Both 68.75%, matching the stock interval. The active street lamp follows the floor field. |
| Interior ride | Waiting could consume spawn and the previous seat could override the next floor | Each ride uses its entrance, roster slot and four-second camera motion. The 6.5 second acknowledgement delay is unchanged. |
| Street map inside a Cog floor | A rider at X 5 replaced the street X 35 and two remote markers leaked onto the map | Keep the entry position or hide the arrow without a match. Hide the interior markers. |
| TTC door orbit | 1,218 wrong hide decisions on the new 18,000-pose grid | 0 on both bakes. The original 1,318 claim used unspecified offsets. |
| Stereo labels | Nine invalid anchors accepted. Healing and damage stayed flat. | Invalid anchors rejected. Numbers follow the fighter with foreground priority. |
| Minigame actors | Four Cog and four remote group calls in stereo | Two per group, one per eye. The same placements and visible set serve both eyes. |
| Text and controls | A 548.71 px unbroken word and lower-screen text in the laff pocket | Four lines at most 155.47 px. Fitted names and notices. All 348 pad checks pass. |
| Loopy Lane New60, 40 degrees | Missing foreground cover, 50 draws and 14,685 triangles | Cover restored, 52 draws and 14,351 triangles. |

## Cost and image checks

The median for 49 synthetic occupied blocks was 2.087 us per host update
before arbitration, 2.304 us with arbitration alone and 0.822 us with the
128-byte index. The 2311 two-owner mask replay sampled 640.4/287.7 us
near/far before and 634.1/274.7 after. No speed claim for the mask.
Five floor lights per cab instead of one add eight batches and 16
triangles across both cabs. The largest room total was 1,896 triangles.

Every Old row matched in both 14,400-row sweep comparisons. Both
TTC orbits had 0 missing resident chunks in 3,600 steps. Fresh Old30
reached 150 draws and 14,999 triangles, with 25 misses and 121 skips
in 1,440 samples. These are scene estimates. Real hardware must establish
whether the complete frame stays within 33.3 ms.

The pinned Panda reference and captures are under
`sdmc-out/render-audit/` locally. The second pass added `pass2/`.
The old TTC data had 33 single-level near texture records out of 56.
A fresh v3 bake had 0 of 115. The new bake restores sign detail and
removes the black awning streak in the sampled view. Signs remain
softer than the stock reference. Keep the current linear mip filter.
The old zone file requires a fresh bake with
`tools/pipeline/bake_street.py --zone 2000 --separate-boat --out DATA/zones`.

A temporary 3DSX replayed the first Cog room using a synthetic
Elevator state and the real baked models. Both eyes showed the closed,
opening and open doors. At seconds 5 and 6 the stereo midpoint of
each opening edge was within a pixel of the Panda render. The 8.8
emulated fps sample included startup and stereo screenshot writes.
It does not measure normal play. The map correction followed this
capture and passed a five-step host replay.

## Verification

Development CIA builds passed for the base, incoming and reviewed code.
The reviewed package was 15,262,656 bytes. The profile check confirmed
268 MHz, no L2, Legacy 64 MB, DSP and read-only VRAM mapping.
ARM text + data + BSS grew from 4,081,036 to 4,091,028 bytes, leaving
103,276 bytes below 4 MiB. No source warnings. The toolchain warned
about crtn.o missing its GNU stack note. No installation or upload.

Passed the Cog field, room, exterior, mask, interval and renderer replays,
controller, 12 camera sphere tests, pad navigation, retained geometry,
TTC orbit, full view sweeps, autotest, projection, label, overlay, layout,
cache, bounds and quality tests. Pipeline tests passed for ground splits,
far colour, near detail, TTC detail and synthetic image scoring. The
optional full-world hash test was skipped. Test names, counts and the
failed intermediate harness attempts are in the linked log.

## Matched motion and remaining work

Base and final code both held 29.9 emulated fps with 0/60 late starts
after startup on Old Azahar. Both reported 127 draws and 14,065 triangles.
CPU samples changed from 3.42/3.83 to 3.44/3.81 ms. Screenshot cost
rose from 108.79 to 125.50 ms after motion. Boot and run images matched
pixel for pixel on both screens. Both used the same scratch TTC bake
without the map sidecar. The three-second runs took 126 and 1,007 wall
seconds under different host loads. GPU timing simulation was off.

The earlier close-up and old/new texture images were remeasured from
saved shots. A fresh control with the map restored timed out. The
review did not repeat every original capture. Full street turnover,
boarding, reserve battles and multiplayer minigames still need live
local testing. The static handoff omits the stock building drop and
bounce. The official fidelity gate remains open.

On Alex's Old 3DS, check sustained 30 and optional 60 fps with
stereo slider sweeps, camera pressure at doors, dense streets, distant
signs, elevator rides and combat overlays. Check for flicker, depth
conflicts and clipping during movement. Hardware frame time, memory
peaks and complete visual parity remain unverified. All generated
CIA, 3DSX and large scratch build products were removed.
