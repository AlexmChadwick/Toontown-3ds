# Old 3DS scenery and decals, round 5

Repro: Old Azahar, offline, TTC, shared SD bake, `AUTOTEST_ONLY` set to
`idle,run forward,run + turn right,running jump,walk (B),camera orbit (L)`.
On 21cabb52, `r5-before/shot_orbit_top.png` shows isolated trees against sky
and missing scenery. The run shot shows the Speedway arch, with a dark
recess, visible highlights and a sign. This does not establish that Alex's
black doorway is the same defect.

* The card could report ready with no ground or foreground model at all.
  `buildCard()` in `tools/zone_test/retain_test.cpp` isolates a single
  direct near read. Now the card waits for publication, including close
  in-cone meshes. A resident far substitute still counts. Failed jobs do
  not trap the player behind the card.
* Each uploaded model, even the first, requested a 30 Hz VBlank wait
  before the usual synchronized frame begin. Five orbit hitches near
  67 ms occurred before the capture. First uploads no longer wait.
  On main-place replacement, two bounded slots retain displaced buffers
  through the next GPU fence. No change to the frame caps or number of
  simultaneous reads.
* The shared 2742 interior has four layer-zero alpha-test diagram quads
  just 0.025 units from their walls. The loader now applies one existing
  decal layer to those four names. This is a depth precision precaution,
  not a reproduction of intermittent hardware flicker.
* The initial TTC load did not use the arrival streaming path. After the
  first changes, `r5-stream/shot_run_top.png` still had a foreground gap.
  The camera could also turn 10 degrees on a plan with only 4 degrees
  of spare coverage. The host turn from 38 to 30 degrees reproduced a
  missed chunk. `b36855c` queues the startup view early, waits at most
  four seconds for coverage, replans at 4 degrees or 4 units, and uses
  far stand-ins for playground neighbors before loading detail.

In `r5-cone` the ground is visible in `shot_run_top.png` after a 3215 ms
coverage wait. `shot_orbit_top.png` still shows two trees against sky
without the scenery below them. In the later settled `ttc_tree` view
the fence, hills and Loopy Lane entrance are visible. The cameras differ.
The replay does not establish that this is eviction, depth flicker or
the same loss Alex saw. The frame caps did not increase.

`assemble.py` already hides `doorFrameHole*` and the moving leaves on
closed HQ doors. Transition holes belong to the opening movie. Do not
remove the tunnel's dark backing or make those holes visible permanently.

## Targeted door and diagram repro

Use `TT_OFFLINE=1`, `AUTOTEST_ONLY=pose:` and
`AUTOTEST_EXTRA="$(paste -sd';' tools/fidelity/poses/oldperf_hq.txt)"`
with `tools/dev/azahar_test.sh`. Run the six poses in order, not just
the back door. The first two set up TTC, the next two look at opposite
sides of Loopy Lane HQ, and the last two look toward the same 2742 wall.
These are fixed cameras, not a walk through a door.

On `d251bfd`, `r5-hq/shot_pose_1_top.png` shows a dark tire with side
highlights, tools, floor and backing. Poses 2 through 4 have cyan painted
double doors on red brick. Poses 5 and 6 both show the framed banana
peeler diagram. Pose 5 has a gray wedge at the upper edge. These stills
do not rule out a flash during motion or a different installed bake.

Pose 4 also reproduced a sustained **15 fps** on Old. Zone 2216 has
2231 (chunk 30) in its visible list, but that chunk has no bytes at
either LOD. Below the 12 MiB headroom target the device evicted this
hidden completion marker. The following update waited for a GPU fence
to publish it again, then dropped it again. No memory could be reclaimed.
The fix keeps zero-byte markers out of both eviction loops and only
waits on an empty publication when a real allocation may be replaced.
Visible geometry, PVS, streaming limits and GPU ownership are unchanged.

`r5-hq-after` repeated poses 1 through 4 (`AUTOTEST_UNTIL="pose: 5"`).
The last 15 one-second windows at pose 4 went from 14.98 to 29.92 fps.
The final profiler window went from 66.85 to 33.43 ms per frame and
29.79 to 0.57 ms in place updates. Both runs submitted 109 draws and
9445 triangles. Pose entry still logged a 142.40 ms capture hitch
(108.79 ms in shot) and a 66.84 ms wait hitch in the new run. This
reproduces a specific performance fault, not the hardware flicker.

HARDWARE-OWED: compare the installed bake to the test data, walk to both
HQ doors, rotate past the wall diagrams and the tunnel at different
distances, check for blank walls and record the zone and pose of any flash.

## Round 6: pooled reads

TZ3 stores texture pages after all geometry. The staged reader interpreted
the distance to the last pooled page as contiguous inline data when it
was within 6 MiB. TTC far chunk 9 requested 5767936 bytes for 333970
payload bytes. Keep the contiguous read inside the chunk and read pooled
pages in adjacent runs. `python3 -I -B tools/perf_test/zone_reads.py
"$TT_DATA"/zones/{2000,2200,2300,2100,1000}.tz` checks the bytes against
the baker. For one sweep of both TTC LODs the calculated requests fall
from 75284714 to 13193258 bytes, excluding headers and tables. This
is not the order or count of loads during play.

`r6-pool` on Old Azahar repeated the motion script above. Initial
foreground wait was 959 ms versus 3215 in `r5-cone`. The run shows
ground, but the left trees in the orbit capture still lack scenery.
Excess I/O delayed loading. It does not explain the whole defect.

## Round 6: TTC pond orbit

The `r6-trace` instrumented build at `c8cf7c0` recorded the actual
submission each frame. In the last six frames the Loopy Lane entrance
was cut in half: chunk 2 was drawn but chunk 1 was `1:x/0` (wanted
near, neither mesh present). The renderer was still uploading a
replacement for already visible chunk 12. This is missing geometry,
not black texels on a submitted mesh.

Give first coverage the upload budget before replacements. On a turning
playground camera, leave a real far mesh in place for distant upgrades
until six updates after the last turn replan. Refresh the retention pin
on visible plans only. On main-place eviction, skip the extra VBlank
only if neither eye submitted that chunk since the completed-frame fence.
`retain_test.cpp` turns repeatedly under memory pressure: hidden near
detail initially stays, then becomes evictable despite continuing replans.

Repeat the motion script at the top of this file. The `orbit:` log
describes the frame being dumped. `1:1/0*` means chunk 1's far substitute
was submitted while near was requested. The `r6-turn` trace had that
substitute for the final two frames and showed the left building, trees
and hillside. Earlier in the turn some meshes were still missing. This
does not establish continuous coverage or identify the physical console
wall flash. No draw, triangle, upload or memory cap was raised.

## 2026-12-12: what crosses the top of the HQ wall

The gray wedge in `r5-hq/shot_pose_5_top.png` is consistent with the
fixed test camera clipping a nearby prop. `pose:` overrides the follow
camera. Its eye is at (-6,31,8), right by geometry in batch 0 of
`interiors/2742.ttm`. It is not a clean view of the wall.

Repro: dequantize the batch vertices with the header scale and offset.
Intersect rays through pixel centers using 400x240, vertical FOV 40.2,
target (-27.5,52,9) and unnormalized forward component 1. The triangle
with corners approximately (-6.402,31.038,7.868), (-5.991,32.261,8.416)
and (-6.830,31.766,8.416) crosses the near plane at depth 1:

| Pixel | Triangle depth | Captured RGB |
| --- | ---: | --- |
| (200,20) | 1.0062 | 133,125,133 |
| (200,21) | 0.9952 | 252,203,128 |

The edge matches to one pixel. Keep pose 5 as the clipping repro. For
the diagram itself use pose 6: at (200,120) the first two hits are the
diagram at 26.7502 and its backing at 26.7762. With 24-bit depth and
near 1 this is about 610 depth increments apart even before layer bias.
These samples do not support blaming the wedge on a texture or the
diagram fighting the wall. They cannot explain a moving console flash.

## 2026-12-12: holes while turning in TTC

An autotest-only `orbit trace:` line now logs the submitted plan on every
frame of the `camera orbit (L)` step. On the motion script above, Old
Azahar, the trace-only build had an in-cone chunk with no mesh in 29 of
57 frames (35 chunk-frames: 12, 16, 17, 1, 2, 3, 7, 8). A diagnostic
build showed why: in-cone near detail used 5959 of Old's 6144 KiB texture
retain at rest, so the far meshes of visible-set chunks behind the camera
were refused, and the device headroom loop evicted every non-cone mesh
below 12 MiB free while TTC runs at 10.6 to 12.4 MiB. Nothing behind the
camera was ever resident.

Those far meshes are now cover: counted outside the retain budget under
their own allowance (Old 1 MiB geometry, 2 MiB textures, inside the zone
sub-budgets), never picked by retain eviction, and dropped by headroom
eviction only under 8 MiB free. Same script: 0 of 60 traced frames with
an in-cone hole, chunk 0 drawn at the capture, minimum linear free 10986
to 10263 KiB, 12 fps windows mean 29.35 to 29.64. Evidence
`qa/oldperf/dec12-orbit.txt`. A floor change alone (8 MiB, no allowance)
went only from 35 to 25 hole chunk-frames. Cells reached while moving can
still lack cover until the cone settles: culled reads wait for it. Real
hardware remains the judge of whether this is the wall flash Alex saw.

### Integration check on the host

The preceding Azahar numbers belong to the upstream change in 3a759f3.
The integration reserves bytes when a read queues, reassesses cover on a
turn and includes it in resident totals. It protects cover during ordinary
trims. An in-view request at the hard zone limit can reclaim it as a last
resort. The orbit trace runs only during a capture-enabled autotest,
once after the last eye of each frame driven by the orbit input.
Use `shots off` for timing.

Run this check from the project root with DATA pointing to a refreshed bake.

```sh
c++ -std=c++17 -O1 -fsanitize=address,undefined -Isource \
  tools/zone_test/ttc_orbit.cpp source/world/zone.cpp source/world/collision.cpp \
  -o /tmp/ttc_orbit
/tmp/ttc_orbit "$DATA/zones/2000.tz"
```

Against TTC file SHA-256 `2bfbd65b5b9937f0e0580995d2648acf020c630218139ef5f1aedb40e5f82dbb`,
the test sampled 180 camera steps at each of five positions. It exercised
the planner with host loader completions on alternate steps during turns.
At 3260780, four steps on Old and three on New had an in-cone chunk with
no resident mesh. After integration, both had zero out of 900. This
checks plan residency only. It cannot confirm visible pixels, SD latency,
frame pacing or behavior on a console.
