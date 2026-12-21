# Trolley replay and frame checks, 2026-12-20 to 2026-12-21

These checks used the extracted titles in muted Azahar with local fixtures. Startup, diagnostic writes and ordinary play have separate counts. Old means the emulated 268 MHz legacy profile. New requested faster CPU and L2. All runs below used stereo. The first two Race captures exposed missing board models despite both returns working. The later Race and Photo Fun captures at 99662c9 show the live board or viewfinder, the staged purchase room and the return to Central. Each eye's room pixels matched on both rides and across games. In Photo Fun the viewfinder was visible during play and gone during purchase.

The server fixture provided two short rounds. Start in Central, hand off to 61022, complete the purchase, return to 2000, leave and re-enter the boarding area, repeat in 61023 and return to 2000. Check the parent sequence 2,1,2,1,2 and two unchanged 49-byte inventories with balances of 3 and 10. Each round ends early. This does not cover full scoring, buying a gag, a live district or a physical console.

In 99662c9 the first purchase triggered a synchronous read of the 128 KiB jar sheet. A screenshot-free Race run measured 40.40 ms of UI work and a three-refresh gap. Captures also took time to write to the emulated SD card. In the two capture runs an extra late write after the last complete window appears only in the profiler. At 9a50f54 one optional worker request begins at the trolley handoff. Published art is shared with the shop and lessons. An unavailable worker, busy queue, low memory or immediate first draw can still require a synchronous read.

## Host checks and reproduction

- Run `python3 tools/perf_test/trolley_paths.py "$TT_DATA"` and `bash tools/perf_test/round_host.sh` from the checkout with TT_DATA exported to a short path to the complete game files. A 98-character absolute test path exceeded the metadata reader's 96-byte buffer. A relative path to the same files worked. The device paths are shorter. At 99662c9 and 9a50f54 all 43 host checks and 49 distinct fixed minigame model names passed.
- In the host timing model the entry, mascot and exit checks at 60 changed from 3 late starts out of 3 to 0 out of 3 by reusing the queue fence. The 30 case stayed at 0. Both purchase models were installed and rendered on the second ride. The old version left the first pair registered and installed neither on the next ride. Forced worker startup failure now stages required art on the main thread. This can cost time under memory pressure.
- Repeated NPC and treasure generation reuses occupied IDs. Sanitized probes exercised duplicate actor spawns, rejected replacement outfits, lost anchors, unavailable parts, retry after a frame fence, repeated Photo Fun subjects and stage cleanup. Missing files stay failed. A temporarily refused part can retry after its owners retire. Golf retries were exercised before and after collecting a failed ticket.
- The 9a50f54 sanitized atlas probe checked queue saturation, low memory, no worker, cancellation before and after the read, one shared texture, original texture bytes and zero extra opens on a prepared draw. For an emulator repeat use the same two-ride route twice, with screenshots enabled for visual checks and disabled for pacing. Check for model load failures and for a trailing late frame beyond the last full pacing sample.
- The 99662c9 golf fixture covered a peer, swing timing and immediate exit on a route starting at layout 12. Stock trajectory differences remain on 12, 14 and 32. No physics change was selected. Real radio latency, graphics timings, sustained frame pacing and stability still require hardware.

## Outcome of moving the UI read

At 9a50f54 the worker finished reading the shared jar 4.642 seconds ahead of the first Race purchase and 7.100 seconds ahead of the first Photo Fun purchase. At 99662c9 the same read finished 53 and 47 ms after opening the respective purchase panels in the capture tests. Both 9a50f54 tests ran without screenshot writes. Race and Photo Fun together recorded 10,921 post-startup intervals with no late starts. Parent, zone, action and inventory sequences matched the baseline. The minimum one-second Race sample increased from 57.7 to 59.7 FPS. The minimum sampled free linear memory in Race fell from 10,189 to 10,060 KiB, consistent with preparing the 128 KiB sheet earlier. No alternate asset pack was used.

The game revision was 9a50f5495cc120394b1fcbc6a7a7773057026639. Packaged CIA SHA256 was `0b3781b680b869e646b3c9905ec9fb174c0fe24c78bbbbde98e3f663ea84b11a`. The extractor verified 8,398 files, and every payload hash agreed with 2b3ca67. The 512 source and shader checks matched after packaging. The linker emitted the devkitARM crtn.o GNU stack warning. There were no project source warnings.

## Regression scope

The final Old 60 checks at 9a50f54 cover six launches. The travel test restored Happy at positive Laff and completed two playground returns from street cells 2226 and 2301, one each with touch and the D-pad. The zone loader logged 719 and 702 ms to playable on these returns, excluding the rest of the teleport animation. The HQ route entered the front, exited the back, then reversed the route. It checks traversal. Exterior door appearance was checked on earlier builds. A four-Cog battle and a street test with 48 remote Toons per visit complete the matrix alongside Race and Photo Fun.

These six launches averaged 59.84 FPS over one-second samples. The lowest one-second reading was 59.7 FPS. There were 0 late starts in 20,343 complete intervals after startup. In the six separate startup windows 12 of 358 starts were late. The minimum sampled free linear and VRAM values were 9,904 and 4,194 KiB. Sampled heap peaked at 9,215 KiB. Emulation does not establish a real-device frame budget. The 30 FPS default and the separate New 3DS speed request remain in place.

## Handheld regression runs

All runs use Azahar. Dates are local log dates (2026, Eastern time). Each fresh launch has a separate startup window. Capture runs include screenshot writes to the emulated SD. The timing columns exclude the startup window. Memory figures are the largest sampled heap and smallest free linear and VRAM readings in KiB. Cmd is peak command use. The gap is in display refreshes.

| Date | Run | Source | System | Hz | FPS mean | Min | Late / starts | Gap | Startup late / starts | Heap | Linear | VRAM | Cmd | Screens | Result |
|---|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 12-20 23:23 | Race capture 1 | b537cd0 | Old | 60 | 59.21 | 50.9 | 8/5480 | 10 | 2/60 | 8915 | 10316 | 4194 | 8% | 26 | Race models missing |
| 12-20 23:29 | Race capture 2 | fc21416 | Old | 60 | 59.21 | 51.6 | 8/5480 | 10 | 2/60 | 8915 | 10316 | 4194 | 8% | 26 | Race models missing |
| 12-20 23:29 | refresh-battle | fc21416 | Old | 60 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 | 7725 | 10361 | 4194 | 10% | 0 | complete |
| 12-20 23:33 | refresh-battle-30 | fc21416 | Old | 30 | 29.90 | 29.9 | 0/570 | 2 | 1/31 | 7812 | 9552 | 4194 | 16% | 0 | complete |
| 12-20 23:32 | refresh-crowd-short | fc21416 | Old | 60 | 59.89 | 59.7 | 0/3542 | 1 | 2/59 | 9215 | 10857 | 4194 | 20% | 0 | complete |
| 12-20 23:32 | refresh-move-new | fc21416 | New | 60 | 59.82 | 59.8 | 0/780 | 1 | 2/59 | 6834 | 8889 | 4194 | 11% | 0 | complete |
| 12-20 23:30 | refresh-travel | fc21416 | Old | 60 | 59.90 | 59.7 | 0/2580 | 1 | 2/59 | 9212 | 11020 | 4194 | 9% | 0 | complete |
| 12-20 23:46 | finish-battle | 99662c9 | Old | 60 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 | 7725 | 10361 | 4194 | 10% | 0 | complete |
| 12-20 23:49 | finish-battle-30 | 99662c9 | Old | 30 | 29.90 | 29.9 | 0/570 | 2 | 1/31 | 7812 | 9552 | 4194 | 16% | 0 | complete |
| 12-20 23:48 | finish-crowd-short | 99662c9 | Old | 60 | 59.88 | 59.7 | 0/3543 | 1 | 2/59 | 9215 | 10857 | 4194 | 20% | 0 | complete |
| 12-20 23:46 | finish-golf | 99662c9 | Old | 60 | 59.82 | 59.8 | 0/3900 | 1 | 2/60 | 8925 | 11020 | 4194 | 9% | 0 | complete |
| 12-20 23:48 | finish-move-new | 99662c9 | New | 60 | 59.82 | 59.8 | 0/780 | 1 | 2/59 | 6834 | 8674 | 4194 | 11% | 0 | complete |
| 12-21 00:00 | jar-battle | 9a50f54 | Old | 60 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 | 7725 | 10361 | 4194 | 10% | 0 | complete |
| 12-21 00:03 | jar-battle-30 | 9a50f54 | Old | 30 | 29.90 | 29.9 | 0/570 | 2 | 1/31 | 7812 | 9552 | 4194 | 16% | 0 | complete |
| 12-21 00:02 | jar-crowd-short | 9a50f54 | Old | 60 | 59.89 | 59.7 | 0/3542 | 1 | 2/59 | 9215 | 10857 | 4194 | 20% | 0 | complete |
| 12-21 00:00 | jar-hq | 9a50f54 | Old | 60 | 59.91 | 59.8 | 0/2220 | 1 | 2/59 | 7927 | 11164 | 4194 | 9% | 0 | complete |
| 12-21 00:02 | jar-move-new | 9a50f54 | New | 60 | 59.82 | 59.8 | 0/780 | 1 | 2/60 | 6834 | 8674 | 4194 | 11% | 0 | complete |
| 12-20 23:59 | jar-travel | 9a50f54 | Old | 60 | 59.90 | 59.8 | 0/2580 | 1 | 2/60 | 9055 | 11020 | 4194 | 9% | 0 | complete |
| 12-20 23:40 | trolley final-shots | 99662c9 | Old | 60 | 59.18 | 42.4 | 8/5463 | 10 | 2/59 | 8916 | 10122 | 4194 | 8% | 26 | First purchase late |
| 12-20 23:44 | trolley final-timed | 99662c9 | Old | 60 | 59.78 | 57.7 | 1/5458 | 3 | 2/60 | 8895 | 10189 | 4194 | 8% | 0 | First purchase late |
| 12-20 23:56 | trolley jar-timed | 9a50f54 | Old | 60 | 59.81 | 59.7 | 0/5460 | 1 | 2/60 | 9117 | 10060 | 4194 | 8% | 0 | complete |
| 12-20 23:42 | photo final-shots | 99662c9 | Old | 60 | 59.17 | 50.9 | 8/5478 | 10 | 2/59 | 9169 | 9904 | 4194 | 8% | 26 | First purchase late |
| 12-20 23:58 | photo jar-timed | 9a50f54 | Old | 60 | 59.81 | 59.7 | 0/5461 | 1 | 2/60 | 8852 | 9904 | 4194 | 9% | 0 | complete |

### Runs with capture disabled

* 99662c9 on New at 60 averaged 59.82 FPS with 0 late starts across 780 intervals.
* 99662c9 on Old at 30 averaged 29.90 FPS with 0 late starts across 570 intervals.
* 99662c9 on Old at 60 averaged 59.82 FPS with 1 late start across 13,981 intervals.
* 9a50f54 on New at 60 averaged 59.82 FPS with 0 late starts across 780 intervals.
* 9a50f54 on Old at 30 averaged 29.90 FPS with 0 late starts across 570 intervals.
* 9a50f54 on Old at 60 averaged 59.84 FPS with 0 late starts across 20,343 intervals.
* fc21416 on New at 60 averaged 59.82 FPS with 0 late starts across 780 intervals.
* fc21416 on Old at 30 averaged 29.90 FPS with 0 late starts across 570 intervals.
* fc21416 on Old at 60 averaged 59.88 FPS with 0 late starts across 7,202 intervals.
