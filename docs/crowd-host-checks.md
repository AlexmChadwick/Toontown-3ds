# 3DS crowd rendering checks, 2026-12-14

The checks below use host builds and the ARM compiler. They cover code shared
by Old and New 3DS. Frame time, visual output and command buffer headroom
still require separate emulator and hardware checks.

## Stream lookup

Each clip indexes the slots that could supply its pose. The lookup visits
those slots in their original order and still checks ownership, validity,
all three model keys and exact source frames. A failed search for a free
peer slot is remembered until publication or release. Shared poses, the
local reservation and owner updates remain available with a full pool.

- Ran `TT_DATA=<data root> python3 -I -B tools/anim_test/run.py` with
  ASan and UBSan. The source check covered 79,234 key pairs in 2,442 clips.
  The new 64-peer test passed on both the original and changed lookup,
  with motion caching on and off, in both eyes. It checks full-pool
  sharing, publication, the local reservation, release and the reuse fence.
  No new frame-time linear allocations occurred.
- With all 11 peer slots published and 64 distinct peer clips, the
  remaining 53 full-pool misses per eye formerly inspected all 12 slots
  three times each. Over two eyes that is 3,816 slot visits. The new
  lookup makes 1,272 owner checks plus one 12-slot free-space scan.
  These are loop counts for the fixture, independent of device speed.
- A separate temporary differential harness ran the same randomized
  requests against 4232e5f and this change. It varied ownership, releases,
  times, clip IDs and looping across 3,600 frames per mode. Results
  matched for 235,754 requests with motion caching off and 232,350 with
  it on. The digest covered success, window identity by encounter order,
  exact blend bits, source keys and attachment translations.
- ARM11 `-O2 -Wall -Wextra -Werror` compilation passed. `sizeof(ToonCache)`
  grew by 136 bytes. The stream windows keep their 576 KiB linear budget.

## Morph buffer setup

The renderer caches three Citro3D vertex-buffer layouts for resident poses.
The cache lasts one eye and requires an exact match of the model vertices
and both animation frame addresses. A hit uses `C3D_SetBufInfo`. An
unchanged active triple can skip a redundant bind. Actor transforms,
blend weights, clothing, textures and ordered batch submissions still
use the ordinary draw path.

- Ran `bash tools/perf_test/renderer/run.sh <zone directory>/*.tz` with
  ASan and UBSan. In the new stereo fixture, each eye submitted 64
  three-part poses with 11 independent animation windows and one resident
  pose. Each eye made 108 calls to `BufInfo_Add` instead of 576, with
  156 cached layout restores. This counts descriptor construction only.
  The ordered three-part fixture still binds all 192 part layouts per eye.
- The mock checks exact addresses, strides, attribute permutations, blend
  changes, reversed keys, vertex replacement, eviction and static/morph
  switches. The same run checked 12,441 ordered draws across 37 zone
  files and 768 exact matrix comparisons. The animation suite also passed.
- ARM11 compiler checks passed for the renderer and ToonAvatar with
  `-O2 -Wall -Wextra -Werror`. The Renderer object grew by 504 bytes on
  the main stack with no additional linear allocation or GPU commands.
