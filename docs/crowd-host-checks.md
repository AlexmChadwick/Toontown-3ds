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
