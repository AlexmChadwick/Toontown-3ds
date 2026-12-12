# Release candidate handheld checks

These are emulator and host results. Physical Old and New 3DS systems need hardware checks. Use a stock Old system for the frame pacing and load targets.

## Reproduction

Build using devkitARM, devkitPro tools and the project assets with `make -j1` and `make cia`. Run `python3 tools/perf_test/cia_profile.py toontown3ds.cia` and `bash tools/perf_test/memory_calls.sh`. The checks reported Legacy 64 MB, 268 MHz, no L2 in the base profile, DSP access, guarded free-space queries and the expected Debug-only UI samples. New 3DS detection enables a separate profile at runtime.

I used the title content extracted from the local CIA and a copy of the installed data. I added matching animation clips and rebuilt TTC and Donald's Dock with `python -I tools/pipeline/bake_street.py --zone 2000,1000 --separate-boat --out DATA/zones`. Keep the corresponding props, door points, collisions and trolley models together. A stale near mesh covered both TTC HQ door tests on the older data. The replacement passed `python tools/perf_test/ttc_doors.py DATA/zones/2000.tz` at both levels. Door color and water appearance improved in game captures. A different data installation may require a complete rebuild.

For timing, use the following selectors in the local autotest runner with shots off.

```
idle,run forward,run + turn right,running jump,walk (B),camera orbit (L),view: ttc_
```

For the two network workloads use `tools/perf_test/four_cogs.py` on loopback, first with input held and then with `--movies`. The local runner used the same selectors and fixture with the macOS app bundle, offline or loopback only. Prefix each Old log with its full code revision on a separate line and pass it to `python tools/perf_test/round_stats.py`. The battle timing begins at the first WaitForInput and ends at battle exit. The switch into combat can cost an extra frame before that interval.

## Timing observations

| Code | Profile and action | One-second samples | Mean fps | Hitches |
| --- | --- | ---: | ---: | ---: |
| 30b5fd9 | Old idle | 2 | 29.65 | 0 |
| 30b5fd9 | Old movement and orbit | 10 | 29.90 | 0 |
| 30b5fd9 | Old fixed TTC views | 49 | 29.90 | 0 |
| 30b5fd9 | Old four-Cog input | 19 | 29.83 | 1 |
| 30b5fd9 | Old two attack rounds | 46 | 29.83 | 10 |
| 30b5fd9 | New idle, movement and views | 61 | 29.88 | 0 |
| 4853249 | Old two attack rounds after sound and hand changes | 46 | 29.84 | 4 |

* The Old movement run started its first step 6.159 seconds after the boot heap marker. Its minimum free linear memory was 10,314 KiB in motion. Earlier traces identified mid-frame GPU waits during eviction. The revised loader can wait one tick for a covered replacement, leaving capacity available for missing meshes.
* On the later battle run, minimum free linear memory was 8,570 KiB. A 66.63 ms return to play hitch followed the two rounds. The fixture exercised two Sound requests, five then one movie steps, reward and return. It does not cover every Cog or attack. Frame counts vary between runs and emulator timing does not predict real SD latency.
* A separate local diagnostic measured individual sound file opens from 13 to 21 ms on the main thread. The shipped loader gives model and animation jobs priority over one optional sound open. The normal playback path remains available on a late or failed read. No diagnostic trace hooks ship.
* The CIA title logged DSP mapping, NDSP startup and playback of music and effects. Azahar was muted. The 3DSX smoke test completed in silent mode because DSP memory was unavailable. Check actual audio, stereo depth and the LED on hardware.

## Travel and networking

At 4853249 the local stereo fixture showed the Flunky and Toon labels over Loopy Lane, a walking Cog in a neighboring interest cell, and 27/42 Laff. The travel check with a rebuilt 2200 street passed arrivals 2226, 2742, 2200, 2742, 2200, 2000, 2301 and 2000. It checked the four door endpoints, both Map titles and Playground by touch and pad. The route included the installed 2300 data before its separate refresh. Offline Home displayed a notice.

Subsequent changes check damaged joint file offsets and clear the departed estate manager. The host suite checked 391 DC vectors, two clients, Go Home to a simulated dynamic estate, manager removal and reconnect. The client no longer sends another request to a departed manager. This does not verify the stock estate service. A Chromium and host C++ loopback checked TTC spawn, dog DNA, movement and disconnect.

The final rebuilt packages still need a complete emulator or console pass. The macOS runner ended later attempts when it could not confirm the application was hidden. Its startup guard checks elapsed time, the test process, window ownership and focus without capturing screen content. Test that guard without starting the emulator using `swift tools/dev/hide_azahar.swift --self-test` and `bash tools/perf_test/azahar_macos.sh`.
