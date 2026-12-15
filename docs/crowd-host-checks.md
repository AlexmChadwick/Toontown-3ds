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

## Actor matrix product

The renderer uses one out-of-line matrix product for placed model views
and the two animated attachment links on a Toon. Neither call aliases the
output. In-place operations, projection setup and the staged zone path
are unchanged.

- The installed devkitPro ARM11 implementation of `Mtx_Multiply` takes
  273 instructions on the non-aliasing path and reads 128 scalar inputs
  from the two matrices. The 184-byte replacement takes 124 instructions
  and reads 32 scalar inputs, with a save and restore of d8 to d11. These
  are counts from disassembly, including loop iterations. Both compute
  16 products and 48 non-fused multiply-adds. The first two terms of a
  dot product can swap sides of the first addition. The z and w terms
  still accumulate in order.
- The host renderer suite passed 65,536 exact matrix comparisons under
  ASan and UBSan with floating-point contraction off. An additional
  temporary check over 2,442 local Toon clips matched 52,426 interpolated
  attachments and 237,702 mono and stereo model-view products bit for bit.
- The separate [QA source](../tools/perf_test/renderer/actor_product.cpp)
  links the installed citro3d when built for 3DS. From the repository
  root with devkitPro configured, run
  `bash tools/perf_test/renderer/build_actor_product.sh`. This creates
  `sdmc-out/actor-product/actor_product.3dsx`. It prints the result,
  writes `sdmc:/3ds/toontown3ds/actor_product.txt` if the folder exists,
  and exits on Start. Both loops are warmed up, then six pairs of runs
  alternate which product runs first.
- In a separate Old 3DS mode Azahar run, all 65,536 matrix comparisons
  passed against the linked library. For 16,384 products per run,
  citro3d used 4,653,943 to 4,670,861 emulated system ticks. The candidate
  used 2,294,113 to 2,311,034. These results measure only the isolated
  product in an emulator. Real hardware speed and whole-game frame times
  cannot be inferred. The script rebuilt the tested binary byte for byte,
  SHA-256 `14183689f248c32a55b4044b45c39eb37692deb397a08ff5d42ae1bcacc40fca`.

## Timing shared by a Toon's parts

A stack-local query now carries the sample time and loop flag through
pose lookup, resident motion reads and blend selection. It reuses source
indices and a blend only for identical frame count, fps and source period.
Each part still checks its actual published pair. No query survives a
request, crosses actors or transfers a blend between stereo eyes.

A temporary host counter compared calls to the unchanged `clipSample`
function with 8202420. It used 300 frames at 60 Hz, both eyes, the real
default dog animation files and resident local motion. Each run included
the local walker. Staggered peers differed by 0.17 seconds. Counts of
accepted requests and digests of both source vertices and exact blend
bits matched for every trace.

| Additional peers | Before | After |
| --- | ---: | ---: |
| None | 2,039 | 600 |
| Eight running together | 16,678 | 5,400 |
| Eight running at different phases | 26,325 | 5,400 |
| Eight staggered, neutral, walk and run | 21,599 | 5,400 |
| 64 distinct clips | 27,313 | 9,119 |

The randomized 468,104-request comparison also matched the original
4232e5f results. The full animation sanitizer suite passed, including new
tests for changes to individual timing fields in a single request.
ARM11 compilation passed with warnings treated as errors. This counts
sampling work on the host. Device frame-time improvement is unmeasured.

## Material tint checks

Repeated base colours now reuse the renderer's known tint until a setter,
palette draw, additive draw or shader switch changes that state. Mutable
actor palettes still compare all four component bit patterns as needed.
The ARM11 draw loop no longer calls libc `memcmp` for this check.

The new recording test passed against both e268ff6 and the candidate.
It covers 65,536 word changes including signed zeroes and NaN payloads,
same-address palette changes, shader switches and interleaved additive
draws in both eyes. The renderer suite and ARM11 compile also passed in
a temporary merge with the stereo and command-space changes.

A separate temporary recording run counted comparisons and uploads for
the 37-zone replay and actual legs, torso and head batch tables from the
default dog. Both actor traces varied palette colours by actor and slot.
The count is the number of full RGBA comparisons attempted. Uniform
uploads matched the original, including when a repeated setter wrote the
same value.

| Trace | Comparisons before | Comparisons after | Tint uploads in both builds |
| --- | ---: | ---: | ---: |
| 12,441 zone draws | 12,367 | 0 | 74 |
| 8 Toons, 224 stereo draws | 222 | 174 | 160 |
| 64 Toons, 1,792 stereo draws | 1,790 | 1,406 | 1,280 |
