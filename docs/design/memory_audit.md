# Old 3DS memory audit

## What the limits cover

The 64 MiB application profile targets 24 MiB for the regular heap and
24 MiB for linear allocations. The remaining 16 MiB includes the executable,
static data, stacks and system overhead. VRAM has its own 6 MiB limit.
Use the ELF size and startup log together. Only the kernel commit counters
include the process overhead already charged at boot.

The linear sub-budgets in AGENTS.md sum to 24 MiB. They share one allocator.
They are accounting limits, with no reserved address ranges. A free-byte
sample cannot guarantee a contiguous allocation. In particular, shrinking
the linear heap to its 16 MiB startup minimum leaves less room for concurrent
assets. A successful boot does not guarantee every scene fits.

| Owner | Admission and release |
| --- | --- |
| Boot | Leave 256 KiB of known commit for stacks. Split on page boundaries and preserve 12 MiB regular plus 16 MiB linear when possible. Retry rejected requests in 1 MiB steps including the exact minima. Report actual allocations. |
| Model | Keep metadata and staging on the regular heap. The optional contiguous read buffer can be skipped. Reject oversized geometry before multiplication and bound the sum of staged texture sizes. Count all mip levels in published and retired model payloads. |
| Zone | Charge up to 6 MiB geometry and 8 MiB textures including inflight work. Release replaced meshes after the last submitting eye is fenced. Empty LOD markers have no bytes to reclaim. |
| Toon | Charge the paired windows, eyes, parts and clothing to 4 MiB. Preflight sizes include 128-byte rounding for individual model and texture allocations. The optional motion store uses the regular heap. |
| Audio | The 2 MiB payload cap includes the ring, resident sounds and lookahead. An immediate cue can reclaim lookahead. A failed stream thread releases its ring. A worker still reading at shutdown retains its file and buffers until process exit. |
| UI | The 2 MiB target includes glyphs and controls. Incomplete loading screens release partial resources. Mandatory graphics initialization failures stop startup. Optional plates and controls have geometry fallbacks. |

The renderer and audio figures count payloads. Allocator metadata, padding
and fragmentation can reduce available space further. UI allocations and
the 2 MiB reserve have no central admission counter. Measure free linear
memory under the allocator lock, outside file reads.

## Eviction and recovery

Zone textures belong to the mesh. The on-disk texture pool deduplicates
file data only. In the retain pass, discard hidden unplanned meshes first,
then eligible culled plan entries. Use oldest visibility within a priority.
Protect visible, pinned and in-flight meshes. For general pressure below
12 MiB free, trim ordinary hidden meshes before warm holds. Allow protected
far cover to go last below 8 MiB or for essential visible admissions at the
hard cap. Count retired payloads only for projected free space after a fence.

Toon parts and clothing share a booking clock. Under byte pressure compare
ages across both tables. A full descriptor table can recycle only its own
type. Both paths skip pins, live references, queued loads and same-frame
releases. If protected bytes leave too little room, deny the request before
evicting usable assets. A new booking may retry a budget denial. Missing
files retain their failure entry to avoid repeated reads. Existing looks
use the default body or baked clothing while unavailable.

## Linux regression checks

Run from the repository root with the shared toolchain and existing caches.
The animation suite accepts TT_DATA pointing to a baked data directory.
The performance suite needs the pipeline environment and reference assets.

```sh
flock /workspace/.native-build.lock bash tools/memory_test/run.sh
flock /workspace/.native-build.lock python3 -I -B tools/anim_test/run.py
flock /workspace/.native-build.lock bash tools/perf_test/run.sh
flock /workspace/.native-build.lock make -j4
bash tools/perf_test/memory_calls.sh
```

The host allocator forces failures by allocation number. It checks ownership,
cleanup, read fallback and accounting. It cannot reproduce libctru free-list
fragmentation, DSP scheduling or GPU timing. Measure those on a device.
