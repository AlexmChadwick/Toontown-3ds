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

`assemble.py` already hides `doorFrameHole*` and the moving leaves on
closed HQ doors. Transition holes belong to the opening movie. Do not
remove the tunnel's dark backing or make those holes visible permanently.
HARDWARE-OWED: compare the installed bake to the test data, walk to both
HQ doors, rotate past the wall diagrams and the tunnel at different
distances, check for blank walls and record the zone and pose of any flash.
