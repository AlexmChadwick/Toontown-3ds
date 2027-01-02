# Street building visibility checks, 2026-12-14

The Punchline Place trace recorded a 19.56 ms place draw on tunnel exit with
blocks 3 and 37 occupied. This phase also includes other rendering work.
These host timings isolate the ownership change and do not predict how
much of the original hitch remains on hardware.

The replay loads the baked street meshes and building definitions. For each
case it compares the entire index buffer against the original per-triangle
test, with staged bounds present and absent. It checks individual owners,
multiple owners in both orders, repeated draws at the same revision, and
restoring all original indices. Near meshes retain the three-corner rule.
Far meshes retain the centroid rule.

- All 17 streets passed with 660 near and 660 far meshes. The 42,208 cases
  covered 34,657,645 triangles. The 16-owner build collapsed 1,202,021.
  With the 64-owner limit, ASan and UBSan passed with 1,635,302 collapsed.
- A synthetic legacy fixture exercised relative indices, use without staged
  bounds, fallback on unmeasurable bounds, revision reuse and restoration.
  The installed street files used the current format.
- ARM11 compilation passed at -O2 with warnings treated as errors. The
  64-owner hook uses 1,064 stack bytes according to -fstack-usage. Candidate
  filtering adds no persistent buffers or heap allocations.

Run from the repository root with the installed data directory in TT_DATA.

```bash
bash tools/perf_test/hidden_replay.sh "$TT_DATA"/zones/*.tsb
SANITIZE=1 bash tools/perf_test/hidden_replay.sh "$TT_DATA"/zones/*.tsb
```

## Punchline Place

Median host CPU microseconds per ownership revision, three alternating runs
of 100 revisions per mesh. Both builds used the same fixture and occupancy.
The baseline was 4232e5f. Combined near cost for 2304 and 2305 went from
119.0 to 56.7 microseconds, with 759 triangles collapsed in both versions.

| Mesh | Triangles hidden | Baseline | Updated |
| --- | ---: | ---: | ---: |
| 2304 near | 578 | 94.1 | 42.4 |
| 2304 far | 351 | 61.7 | 33.4 |
| 2305 near | 181 | 25.1 | 14.3 |
| 2305 far | 125 | 19.8 | 14.6 |
| 2311 near | 6,214 | 895.3 | 587.2 |
| 2311 far | 1,918 | 329.9 | 300.3 |
