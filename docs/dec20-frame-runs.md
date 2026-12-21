# Handheld testing, December 20

These runs use Azahar on macOS. Old and New are emulator profiles, not physical systems. The installed bundle identifies itself as 12bde37. The harness opened the app bundle in the background with sound muted, used an isolated test card, collected each run and restored the settings. No public district, account service or upload was used.

A 60 fps request means one frame per display refresh. The counter often reads 59.8. At 30 fps a gap of two refreshes is expected. The timing tables separate startup and rate changes from ordinary play. Each one-second sample is assigned to the activity at the end of that sample. A zero late count does not cover unreported partial intervals. File writes during image capture cause measurable stalls. All those runs remain in the ledger.

## What to exercise on a stock system

Open Book > Options & Districts > Frame rate to select 60. On the next launch confirm that the choice persisted. Press SELECT while walking to see the measured rate and late starts. Use the same area, slider and motion for both targets. Leave diagnostic image capture off. The default is 30.

1. At Central, walk and run past both HQ doors. Approach from a distance, walk through each door, exit at the opposite side and reenter immediately. Watch the painted faces, tunnel outlines, nametags and stereo depth.
2. Use Loopy Lane and Punchline Place. Return via Playground with touch and with the D-Pad. Check that the correct playground, controls, idle pose, Laff and nearby Toons recover. Try Go Home twice, including after a cancelled request.
3. Join four Cogs. Inspect the full formation while choosing a gag. Change targets, allow two rounds to play, then check the normal view, motion, audio and any peers on return. Check a Toon-Up cancellation and a reshuffled target formation.
4. Visit Donald's Dock. Board from both piers, sail through a transition and leave. Check the Toon stays above deck, footsteps and sound cues play and the old ferry does not follow a reconnect.
5. In minigolf, check A, touch, aiming, watching another player's turn, B and course changes. On a live district, compare reward totals, moving obstacles and tie scores before drawing conclusions about physics.
6. Repeat in crowded areas and at both ends of the depth slider. Test sleep and resume. The on-device display and audio still need direct observation.

## Reproduction and limitations

Use the repository's devkitARM build and one-scan packer. The installer used the existing complete data bake with the per-layout golf models and collision tables regenerated. The new layout names replace 18 pairs of shared names with 36 distinct pairs. The kart and putter were also rebuilt. The other 8,324 packaged files compared byte for byte. The legacy standalone executable needs matching SD data for golf. The complete CIA was verified with tools/release/verify_content.py and exercised from the title content extracted from it. This is not a physical installation test.

On the host, run tools/perf_test/run.sh and round_host.sh, the battle camera test and the tests directory. Run tools/golf_test/run_tests.sh with matching game data and the reference stack. The added golf turn test uses the real client with a memory transport, including the full 120-sample packet, common data, cycle timing and turn acknowledgements. The session replay uses deterministic substitutes for rendering and transport. It covers delayed model and collision readiness, retries, both golfers, a repeated course and timeout. The loopback fixture uses a simulated peer, not a second console.

For the 36 layouts, check the reference script with --check-movie and a pinned seed. At seed zero the reducer matched on all 180 paths. All 144 quantized tee cases agreed on cup classification, but only four agreed on the final frame. In the earlier 20-case set, cup agreement went from 19 to 18. Both mismatches were on hole 12. The larger four-seed comparison reduced mean server-position error from 7.85 to 2.81 units. The solver remains an approximation. This does not demonstrate identical scores, obstacles or rewards.

A separate host comparison exercised 128 two-stroke starts for each of the 36 layouts. With a holed first ball, the next start used the tee. The optimized solver staged data and advanced eight steps at a time. The control used file loading, continuous simulation and a complete triangle scan. Across 9,216 swings and 8,434,799 raw frames, the retained frame IDs, ball states and cup flags were byte-identical. 838 movies would exceed the former writer even without common object data. The optimized run took 7.63 CPU seconds and the full scan 37.46 on this Mac. This is not a prediction of ARM runtime.

## Earlier failures and reruns

* In the old installer, base-drop left the scene and district out of agreement. Base-eject did not prove control cleanup. Travel, restore, warm and pier exercised disconnects and forced returns. A deliberately induced disconnect can produce a reconnect wait or an ejection log even on a successful recovery.
* The first tutorial missed one refresh during attack audio. The dockverify tutorial rerun followed the shared preview fix. The original Dock runs still paid for synchronous ferry sounds. The sound and cross runs used staged audio.
* Legacy sailing put the player below the deck. The landing tests later exposed a late teardown and a missing cleanup observation when the ferry had already left. Coast passed both exits after fencing the retired model. Two early attempts, old-sailingwest-60pic and the first district-dock launch, stopped at the host load guard before any emulator started.
* Golffirst reached the tee but the info panel consumed A. Golfcheck and golfcheck30 completed the exchanges but failed the second swing's timing-cycle check. The first also missed a refresh loading collision data. Wrapcheck passed the strict sequence after cycle wrapping and staged reads. The initial test kart sat at the lobby spawn. Subsequent strict runs place it at the first authored pad.
* In opt-battle-shot the top screen cropped the opponents during input. The earlier test only counted participants. The new projection check includes a 9.34-unit Cog, the nearest feet and the outer formation. Camera changes affect the choice screen. The attack camera keeps its original lens.
* Commands with only one incomplete sample cannot establish a steady rate. The low memory, forced recovery and screenshot cases are separate from the normal motion checks. Completion in the ledger refers to the runner reaching its end, including cases with a later failed assertion.

The final optional 3DSX replay over merged 76aee0d data passed three
turns on layout 35. It recorded two late starts in 2,680 after startup
and did not report DSP memory mapping. The CIA timings and audio checks
are separate. The title content is the preferred test path.

## Final camera build and preceding regression matrix

The current binary source is 2b3ca67 on codex/perf-system. The preceding build 867912a uses identical data. The only subsequent client change was the choice camera. The camera regression inspects both eyes during the input round. Timed fixture runs check battle acknowledgements and reward exit, motion, streets and crowd behavior. The local district uses a browser alongside a 3DS title, plus simulated peers for additional platform presence. Its two street returns and departure cleanup are separate from the synthetic world tests.

* CIA SHA256 `02f1b8db032d5092a4e15cc60d38b507f3323278c34a331116bb747114cffdc8`
* 3DSX SHA256 `6ae91b1c7290fb540b965ab6b94259b44b47ee80750b7f6e34d34eb7a69aaf4d`
* Extracted NCCH SHA256 `ab8bf8859c3cdf0a3ec9ff6dc6478ed6dbbd8216c0d6ecdb0940dcb546244d57`

### 17 completed emulator runs on `2b3ca67`

| Model | Target | Window | Runs | Samples | Mean | Minimum | Late/starts | Worst gap |
|---|---:|---|---:|---:|---:|---:|---:|---:|
| New | 60 | startup | 2 | 2 | 58.75 | 58.3 | 4/119 | 72 |
| New | 60 | timed | 2 | 104 | 59.89 | 59.6 | 0/6243 | 1 |
| Old | 30 | capture | 1 | 52 | 29.57 | 25.4 | 4/1550 | 10 |
| Old | 30 | startup | 3 | 3 | 30.40 | 30.3 | 3/93 | 73 |
| Old | 30 | timed | 2 | 43 | 29.95 | 29.6 | 0/1292 | 2 |
| Old | 60 | 3DSX | 1 | 45 | 59.37 | 41.3 | 2/2680 | 20 |
| Old | 60 | capture | 1 | 4 | 59.80 | 59.8 | 0/240 | 1 |
| Old | 60 | startup | 12 | 12 | 58.98 | 58.5 | 24/714 | 217 |
| Old | 60 | timed | 10 | 534 | 59.86 | 59.7 | 0/32048 | 1 |

Each complete timing window counts once. Startup and rate switches are listed separately. Timed runs have capture disabled. Captures include SD writes. Clock, GPU timing and storage latency all require an on-device check.

Boot runs from heap setup to the end of the loading screen. Load is the longest reported time until a streamed zone was playable, excluding the travel animation. Busy is the peak of reported block averages, not a single-frame maximum. Cmd and linear show peak command buffer use and minimum free linear memory sampled. A dash indicates an unavailable measurement.

| Run | Model | Target | Type | Mean | Minimum | Late/starts | Gap | Boot ms | Load ms | Busy ms | Cmd % | Linear KiB |
|---|---|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| camera-battle-shot | Old | 60 | capture | 59.80 | 59.8 | 0/240 | 1 | 3175 | - | 6.21 | 10 | 10361 |
| camera-battle | Old | 60 | timed | 59.80 | 59.8 | 0/1080 | 1 | 2925 | - | 6.06 | 10 | 10361 |
| camera-movies | Old | 60 | timed | 59.81 | 59.7 | 0/3180 | 1 | 2925 | - | 7.14 | 14 | 9099 |
| camera-battle-30 | Old | 30 | timed | 29.90 | 29.9 | 0/570 | 2 | 2969 | - | 8.36 | 16 | 9552 |
| camera-battle-new | New | 60 | timed | 59.80 | 59.8 | 0/1080 | 1 | 2846 | - | 8.35 | 17 | 9362 |
| camera-crowd | Old | 60 | timed | 59.91 | 59.7 | 0/5163 | 1 | 2874 | 737 | 9.19 | 20 | 10374 |
| camera-travel | Old | 60 | timed | 59.90 | 59.8 | 0/2580 | 1 | 2840 | 702 | 4.26 | 9 | 11020 |
| camera-crowd-new | New | 60 | timed | 59.90 | 59.6 | 0/5163 | 1 | 2917 | 1036 | 11.05 | 25 | 8427 |
| parity21-lensplay | Old | 60 | timed | 59.88 | 59.7 | 0/3541 | 1 | 2925 | 703 | 7.8 | 15 | 10467 |
| parity21-lenstoon | Old | 60 | timed | 59.83 | 59.7 | 0/9900 | 1 | 2891 | 703 | 4.88 | 8 | 9872 |
| lensgolf | Old | 60 | timed | 59.82 | 59.8 | 0/3541 | 1 | 2921 | 1288 | 3.36 | 9 | 11020 |
| lensgolf30 | Old | 30 | capture | 29.57 | 25.4 | 4/1550 | 10 | 3067 | 971 | 8.1 | 12 | 10211 |
| last-sailingeast-60 | Old | 60 | timed | 59.89 | 59.7 | 0/1441 | 1 | 2791 | 668 | 3.9 | 9 | 10977 |
| last-dockedwest-30 | Old | 30 | timed | 29.98 | 29.6 | 0/722 | 2 | 2984 | 649 | 7.49 | 12 | 10127 |
| last-drop-60-55 | Old | 60 | timed | 59.88 | 59.8 | 0/841 | 1 | 3021 | 669 | 4.27 | 9 | 10977 |
| last-back-60-55 | Old | 60 | timed | 59.88 | 59.7 | 0/781 | 1 | 2972 | - | 3.7 | 9 | 10977 |
| lensgolfmerged | Old | 60 | 3DSX | 59.37 | 41.3 | 2/2680 | 20 | 6005 | 2022 | 3.42 | 9 | 11533 |

* last-sailingeast-60 recorded net: ejected.
* last-dockedwest-30 recorded net: ejected.
* last-drop-60-55 recorded reconnect wait.
* last-back-60-55 recorded net: ejected.
* lensgolfmerged did not report DSP memory mapping.

### 15 completed emulator runs on `867912a`

| Model | Target | Window | Runs | Samples | Mean | Minimum | Late/starts | Worst gap |
|---|---:|---|---:|---:|---:|---:|---:|---:|
| New | 60 | startup | 1 | 1 | 58.30 | 58.3 | 2/59 | 68 |
| New | 60 | timed | 1 | 86 | 59.91 | 59.6 | 0/5163 | 1 |
| Old | 30 | startup | 2 | 2 | 30.10 | 29.8 | 3/61 | 74 |
| Old | 30 | switch | 1 | 1 | 29.40 | 29.4 | 1/29 | 4 |
| Old | 30 | timed | 1 | 86 | 30.00 | 29.8 | 0/2583 | 2 |
| Old | 60 | capture | 1 | 37 | 58.46 | 50.8 | 6/2166 | 10 |
| Old | 60 | startup | 12 | 12 | 58.83 | 57.1 | 25/712 | 74 |
| Old | 60 | switch | 2 | 2 | 48.40 | 40.9 | 2/80 | 4 |
| Old | 60 | timed | 12 | 497 | 59.86 | 59.7 | 0/29823 | 1 |

Each complete timing window counts once. Startup and rate switches are listed separately. Timed runs have capture disabled. Captures include SD writes. Clock, GPU timing and storage latency all require an on-device check.

Boot runs from heap setup to the end of the loading screen. Load is the longest reported time until a streamed zone was playable, excluding the travel animation. Busy is the peak of reported block averages, not a single-frame maximum. Cmd and linear show peak command buffer use and minimum free linear memory sampled. A dash indicates an unavailable measurement.

| Run | Model | Target | Type | Mean | Minimum | Late/starts | Gap | Boot ms | Load ms | Busy ms | Cmd % | Linear KiB |
|---|---|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| final-persist-30 | Old | 60 | timed | 59.90 | 59.9 | 0/60 | 1 | 3041 | - | 4.12 | 12 | 11059 |
| final-resume | Old | 60 | timed | 59.81 | 59.8 | 0/780 | 1 | 2835 | - | 3.98 | 8 | 11188 |
| final-crowd | Old | 60 | timed | 59.91 | 59.7 | 0/5163 | 1 | 2875 | 738 | 9.18 | 20 | 10374 |
| final-crowd-new | New | 60 | timed | 59.91 | 59.6 | 0/5163 | 1 | 2767 | 1037 | 11.07 | 25 | 8427 |
| final-battle | Old | 60 | timed | 59.80 | 59.8 | 0/1080 | 1 | 2937 | - | 5.71 | 9 | 10361 |
| final-movies | Old | 60 | timed | 59.81 | 59.7 | 0/3180 | 1 | 2938 | - | 7.14 | 14 | 9099 |
| final-travel | Old | 60 | timed | 59.90 | 59.7 | 0/2580 | 1 | 2837 | 702 | 4.26 | 9 | 11020 |
| final-reconnect | Old | 60 | timed | 59.80 | 59.8 | 0/1080 | 1 | 2925 | - | 3.22 | 5 | 12061 |
| final-turn | Old | 60 | timed | 59.87 | 59.8 | 0/1260 | 1 | 2858 | 487 | 3.75 | 7 | 11419 |
| final-rate | Old | 60 | timed | 59.83 | 59.7 | 0/180 | 1 | 2874 | - | 4.75 | 12 | 10250 |
| final-oldsd | Old | 60 | timed | 59.91 | 59.7 | 0/2220 | 1 | 2891 | 888 | 4.43 | 9 | 11164 |
| final-views | Old | 60 | timed | 59.82 | 59.7 | 0/7080 | 1 | 3042 | 670 | 4.17 | 9 | 12089 |
| final-crowd-30 | Old | 30 | timed | 30.00 | 29.8 | 0/2583 | 2 | 2908 | 874 | 11.1 | 25 | 9117 |
| final-crowd-flat | Old | 60 | timed | 59.90 | 59.7 | 0/5160 | 1 | 2841 | 722 | 5.43 | 11 | 10374 |
| final-hqpic | Old | 60 | capture | 58.46 | 50.8 | 6/2166 | 10 | 3037 | 872 | 7.21 | 9 | 11164 |

* final-reconnect recorded reconnect wait.

## Full ledger

Each row uses one complete emulator log. The first timing window and every rate change appear separately in the boundary column as late/starts, with the longest gap in parentheses. FPS is the arithmetic mean and minimum of the other measured windows, grouped by target. Gap counts display refreshes. Heap is the sampled peak, linear and VRAM are sampled free minima in KiB. Cmd is peak sampled command use in percent. Capture timing includes writes. Completion indicates the script reached its end. See the notes for fixture failures and exceptions.

| Run | Build | Model, fps, slider | Mean | Min | Late/starts | Gap | Boundary | Heap | Linear | VRAM | Cmd | Shots | Complete |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| base-normal-60-55 | 76aee0d | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/60 (74) | 8600 | 10977 | 4194 | 9 | 0 | yes |
| base-drop-60-55 | 76aee0d | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/60 (70) | 8600 | 10977 | 4194 | 9 | 0 | reconnect wait |
| base-cover-60-55 | 76aee0d | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/60 (74) | 8600 | 10977 | 4194 | 9 | 0 | reconnect wait |
| base-eject-60-55 | 76aee0d | Old 60 / 1.00 | 59.81 | 59.8 | 1/840 | 2 | 2/59 (74) | 9579 | 10977 | 4194 | 9 | 0 | net: ejected |
| parity21-openingtoon | 7596185 | Old 60 / 1.00 | 59.82 | 58.9 | 1/9839 | 2 | 2/60 (73) | 10821 | 9872 | 4194 | 8 | 0 | yes |
| parity21-openingplay | 7596185 | Old 60 / 1.00 | 59.89 | 59.7 | 0/3541 | 1 | 2/59 (73) | 9418 | 10467 | 4194 | 15 | 0 | yes |
| travel-normal-60-55 | ef674f7 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/59 (72) | 8600 | 10977 | 4194 | 9 | 0 | yes |
| travel-drop-60-55 | ef674f7 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/59 (74) | 8600 | 10977 | 4194 | 9 | 0 | reconnect wait |
| travel-cover-60-55 | ef674f7 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/60 (74) | 8600 | 10977 | 4194 | 9 | 0 | reconnect wait |
| travel-eject-60-55 | ef674f7 | Old 60 / 1.00 | 59.74 | 59.0 | 1/839 | 3 | 2/59 (69) | 9569 | 10977 | 4194 | 9 | 0 | net: ejected |
| travel-drop-30-55 | ef674f7 | Old 30 / 1.00 | 29.97 | 29.9 | 0/421 | 2 | 1/31 (74) | 9471 | 10168 | 4194 | 12 | 0 | reconnect wait |
| travel-cover-30-55 | ef674f7 | Old 30 / 1.00 | 29.97 | 29.9 | 0/421 | 2 | 1/31 (72) | 9471 | 10168 | 4194 | 12 | 0 | reconnect wait |
| travel-eject-30-55 | ef674f7 | Old 30 / 1.00 | 29.98 | 29.9 | 0/421 | 2 | 1/31 (74) | 9569 | 10168 | 4194 | 12 | 0 | net: ejected |
| travel-drop-60-20 | ef674f7 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/59 (72) | 8600 | 10977 | 4194 | 9 | 0 | reconnect wait |
| legacy-sailingwest-60pic | ef674f7 | Old 60 / 1.00 | 46.34 | 24.0 | 37/943 | 10 | 2/59 (73) | 9247 | 10977 | 4194 | 9 | 107 | yes |
| dock-sailingwest-60pic | 3b4b3d5 | Old 60 / 1.00 | 46.03 | 22.0 | 37/930 | 11 | 2/60 (74) | 10537 | 10977 | 4194 | 9 | 107 | yes |
| dock-sailingeast-60 | 3b4b3d5 | Old 60 / 1.00 | 59.71 | 57.0 | 3/1078 | 2 | 2/60 (74) | 9403 | 10977 | 4194 | 9 | 0 | yes |
| dock-dockedwest-30 | 3b4b3d5 | Old 30 / 1.00 | 29.95 | 29.9 | 0/571 | 2 | 1/31 (73) | 10537 | 10168 | 4194 | 12 | 0 | yes |
| dock-dockedeast-60 | 3b4b3d5 | Old 60 / 1.00 | 59.71 | 57.0 | 3/1078 | 2 | 2/60 (73) | 9403 | 10977 | 4194 | 9 | 0 | yes |
| parity21-dockverifytoon | 3b4b3d5 | Old 60 / 1.00 | 59.83 | 59.7 | 0/9960 | 1 | 2/60 (72) | 10821 | 9872 | 4194 | 8 | 0 | yes |
| parity21-dockverifyplay | 3b4b3d5 | Old 60 / 1.00 | 59.88 | 59.7 | 0/3541 | 1 | 2/59 (73) | 9218 | 10467 | 4194 | 15 | 0 | yes |
| parity21-dockverifytoon30 | 3b4b3d5 | Old 30 / 1.00 | 29.92 | 29.6 | 0/4952 | 2 | 1/31 (70) | 10820 | 9872 | 4194 | 8 | 0 | yes |
| sound-sailingeast-60 | 0debb26 | Old 60 / 1.00 | 59.87 | 59.7 | 0/1081 | 1 | 2/60 (72) | 9660 | 10977 | 4194 | 9 | 0 | yes |
| sound-dockedeast-60 | 0debb26 | Old 60 / 1.00 | 59.86 | 59.8 | 0/1080 | 1 | 2/59 (73) | 9403 | 10977 | 4194 | 9 | 0 | yes |
| sound-sailingwest-60 | 0debb26 | Old 60 / 1.00 | 59.86 | 59.8 | 0/1081 | 1 | 2/59 (72) | 9660 | 10977 | 4194 | 9 | 0 | yes |
| sound-dockedwest-30 | 0debb26 | Old 30 / 1.00 | 29.96 | 29.8 | 0/571 | 2 | 1/31 (72) | 9403 | 10168 | 4194 | 12 | 0 | yes |
| restore-card-60-55 | 0debb26 | Old 60 / 1.00 | 59.12 | 51.8 | 2/771 | 9 | 2/60 (72) | 9569 | 10977 | 4194 | 9 | 0 | net: ejected |
| restore-back-60-55 | 0debb26 | Old 60 / 1.00 | 59.05 | 51.8 | 3/770 | 9 | 2/60 (73) | 9569 | 10977 | 4194 | 9 | 0 | net: ejected |
| restore-back-30-55 | 0debb26 | Old 30 / 1.00 | 29.67 | 25.9 | 1/387 | 10 | 1/31 (72) | 9302 | 10127 | 4194 | 12 | 0 | net: ejected |
| restore-card-30-55 | 0debb26 | Old 30 / 1.00 | 29.72 | 26.5 | 1/388 | 9 | 1/31 (71) | 9569 | 10127 | 4194 | 12 | 0 | net: ejected |
| restore-drop-60-55 | 0debb26 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/59 (72) | 8600 | 10977 | 4194 | 9 | 0 | reconnect wait |
| restore-cover-60-55 | 0debb26 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/60 (73) | 9458 | 10977 | 4194 | 9 | 0 | reconnect wait |
| proof-persist-30 | 0debb26 | Old 30 / 1.00 | - | - | 0/0 | - | 2/30 (75) | 6523 | 11059 | 4194 | 12 | 0 | yes |
| proof-persist-30 | 0debb26 | Old 60 / 1.00 | 59.90 | 59.9 | 0/60 | 1 | 1/55 (4) | 6523 | 11059 | 4194 | 12 | 0 | yes |
| proof-resume | 0debb26 | Old 60 / 1.00 | 59.81 | 59.8 | 0/780 | 1 | 2/59 (72) | 6487 | 11188 | 4194 | 8 | 0 | yes |
| proof-turn | 0debb26 | Old 60 / 1.00 | 59.87 | 59.8 | 0/1260 | 1 | 2/60 (69) | 7378 | 11419 | 4194 | 7 | 0 | yes |
| proof-views | 0debb26 | Old 60 / 1.00 | 59.82 | 59.7 | 0/7080 | 1 | 2/59 (69) | 7855 | 12089 | 4194 | 9 | 0 | yes |
| proof-rate | 0debb26 | Old 60 / 1.00 | 59.83 | 59.7 | 0/180 | 1 | 3/57 (70), 1/25 (4) | 6472 | 10250 | 4194 | 12 | 0 | yes |
| proof-rate | 0debb26 | Old 30 / 1.00 | - | - | 0/0 | - | 1/29 (4) | 6472 | 10250 | 4194 | 12 | 0 | yes |
| visuals | 8a6374d | Old 60 / 1.00 | 58.60 | 50.9 | 6/2356 | 11 | 2/59 (73) | 9228 | 8264 | 4194 | 21 | 23 | yes |
| posters-four | 8a6374d | Old 60 / 1.00 | 54.56 | 48.9 | 7/497 | 10 | 2/60 (70) | 7705 | 10508 | 4194 | 10 | 20 | yes |
| posters-one | 8a6374d | Old 60 / 1.00 | 57.02 | 49.9 | 2/286 | 11 | 2/60 (71) | 7741 | 10508 | 4194 | 9 | 8 | yes |
| hqroom | 8a6374d | Old 60 / 1.00 | 59.92 | 59.5 | 0/2341 | 1 | 2/59 (73) | 9230 | 8264 | 4194 | 21 | 0 | yes |
| duel-battle | 8a6374d | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 (69) | 7723 | 10361 | 4194 | 9 | 0 | yes |
| duel-movies | 8a6374d | Old 60 / 1.00 | 59.81 | 59.7 | 0/3180 | 1 | 2/60 (72) | 7997 | 9099 | 4194 | 14 | 0 | yes |
| duel-reconnect | 8a6374d | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/59 (70) | 8487 | 12061 | 4194 | 5 | 0 | yes |
| warm-card-60-55 | caf437f | Old 60 / 1.00 | 59.81 | 59.7 | 1/780 | 2 | 2/60 (74) | 9879 | 10977 | 4194 | 9 | 0 | net: ejected |
| warm-back-60-55 | caf437f | Old 60 / 1.00 | 59.73 | 58.8 | 2/779 | 2 | 2/60 (73) | 9878 | 10977 | 4194 | 9 | 0 | net: ejected |
| warm-back-30-55 | caf437f | Old 30 / 1.00 | 29.98 | 29.8 | 0/391 | 2 | 1/31 (73) | 9408 | 10127 | 4194 | 12 | 0 | net: ejected |
| warm-card-30-55 | caf437f | Old 30 / 1.00 | 29.98 | 29.8 | 0/391 | 2 | 1/31 (73) | 9879 | 10127 | 4194 | 12 | 0 | net: ejected |
| latency | caf437f | Old 60 / 1.00 | 59.83 | 59.6 | 0/11283 | 1 | 2/59 (73) | 9077 | 8240 | 4194 | 21 | 0 | yes |
| steady | caf437f | Old 60 / 1.00 | 59.82 | 59.6 | 0/10862 | 1 | 2/59 (72) | 9033 | 8205 | 4194 | 21 | 0 | yes |
| pier-card-60-55 | 68fc039 | Old 60 / 1.00 | 59.88 | 59.7 | 0/781 | 1 | 2/59 (71) | 9818 | 10977 | 4194 | 9 | 0 | net: ejected |
| pier-back-60-55 | 68fc039 | Old 60 / 1.00 | 59.88 | 59.7 | 0/781 | 1 | 2/59 (72) | 10167 | 10977 | 4194 | 9 | 0 | net: ejected |
| pier-back-30-55 | 68fc039 | Old 30 / 1.00 | 29.98 | 29.8 | 0/391 | 2 | 1/31 (71) | 9348 | 10127 | 4194 | 12 | 0 | net: ejected |
| pier-card-30-55 | 68fc039 | Old 30 / 1.00 | 29.98 | 29.8 | 0/391 | 2 | 1/31 (74) | 9818 | 10127 | 4194 | 12 | 0 | net: ejected |
| landing-sailingeast-60 | 68fc039 | Old 60 / 1.00 | 59.85 | 59.7 | 1/1440 | 2 | 2/60 (73) | 9662 | 10977 | 4194 | 9 | 0 | net: ejected |
| landing-dockedwest-30 | 68fc039 | Old 30 / 1.00 | 29.99 | 29.8 | 0/722 | 2 | 1/31 (70) | 9405 | 10127 | 4194 | 12 | 0 | net: ejected |
| book-one | 68fc039 | Old 60 / 1.00 | 57.00 | 50.8 | 2/286 | 10 | 2/59 (72) | 7743 | 10508 | 4194 | 9 | 8 | yes |
| cross-sailingeast-60 | 68fc039 | Old 60 / 1.00 | 59.87 | 59.8 | 0/1081 | 1 | 2/59 (71) | 9662 | 10977 | 4194 | 9 | 0 | yes |
| cross-dockedeast-60 | 68fc039 | Old 60 / 1.00 | 59.87 | 59.7 | 0/1081 | 1 | 2/60 (71) | 9662 | 10977 | 4194 | 9 | 0 | yes |
| cross-dockedwest-30 | 68fc039 | Old 30 / 1.00 | 29.96 | 29.8 | 0/571 | 2 | 1/31 (73) | 9405 | 10168 | 4194 | 12 | 0 | yes |
| cross-sailingwest-60pic | 68fc039 | Old 60 / 1.00 | 46.73 | 26.8 | 34/949 | 11 | 2/59 (71) | 12185 | 10977 | 4194 | 9 | 107 | yes |
| proof2-crowd | 68fc039 | Old 60 / 1.00 | 59.91 | 59.7 | 0/5163 | 1 | 2/59 (70) | 9256 | 10374 | 4194 | 20 | 0 | yes |
| proof2-crowd-new | 68fc039 | New 60 / 1.00 | 59.91 | 59.6 | 0/5163 | 1 | 3/58 (72) | 9278 | 8427 | 4194 | 25 | 0 | yes |
| proof2-oldsd | 68fc039 | Old 60 / 1.00 | 59.91 | 59.8 | 0/2220 | 1 | 2/59 (68) | 7927 | 11164 | 4194 | 9 | 0 | yes |
| proof2-travel | 68fc039 | Old 60 / 1.00 | 59.90 | 59.7 | 0/2580 | 1 | 2/59 (72) | 9212 | 11020 | 4194 | 9 | 0 | yes |
| proof2-crowd-30 | 68fc039 | Old 30 / 1.00 | 30.00 | 29.8 | 0/2583 | 2 | 1/31 (70) | 9955 | 9117 | 4194 | 25 | 0 | yes |
| golffirst | 2f311d3 | Old 60 / 1.00 | 59.78 | 58.8 | 2/2278 | 2 | 2/60 (75) | 8724 | 11020 | 4194 | 9 | 0 | yes |
| coast-sailingeast-60 | 2f311d3 | Old 60 / 1.00 | 59.89 | 59.7 | 0/1441 | 1 | 2/60 (72) | 9662 | 10977 | 4194 | 9 | 0 | net: ejected |
| coast-dockedwest-30 | 2f311d3 | Old 30 / 1.00 | 29.99 | 29.8 | 0/722 | 2 | 1/31 (72) | 9405 | 10127 | 4194 | 12 | 0 | net: ejected |
| opt-battle-shot | 2f311d3 | Old 60 / 1.00 | 59.80 | 59.8 | 0/240 | 1 | 2/59 (70) | 7761 | 10361 | 4194 | 9 | 5 | yes |
| opt-battle-new | 2f311d3 | New 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/59 (69) | 7756 | 10839 | 4194 | 14 | 0 | yes |
| opt-turn-half | 2f311d3 | Old 60 / 0.50 | 59.87 | 59.8 | 0/1260 | 1 | 2/60 (73) | 7474 | 11419 | 4194 | 7 | 0 | yes |
| opt-stridepic | 2f311d3 | Old 60 / 1.00 | 28.75 | 28.5 | 8/66 | 10 | 4/36 (70) | 7143 | 11188 | 4194 | 8 | 38 | yes |
| opt-crowd-new-flat | 2f311d3 | New 60 / 0 | 59.91 | 59.7 | 0/5161 | 1 | 2/60 (72) | 9278 | 8427 | 4194 | 13 | 0 | yes |
| golfcheck | 478c57b | Old 60 / 1.00 | 59.81 | 59.0 | 1/3539 | 2 | 2/60 (72) | 8377 | 11020 | 4194 | 9 | 0 | yes |
| golfcheck30 | 478c57b | Old 30 / 1.00 | 29.61 | 25.9 | 4/1550 | 10 | 1/31 (74) | 8810 | 10211 | 4194 | 12 | 17 | yes |
| wrapcheck | b5b8cad | Old 60 / 1.00 | 59.82 | 59.7 | 0/3540 | 1 | 2/60 (72) | 8357 | 11020 | 4194 | 9 | 0 | yes |
| final-persist-30 | 867912a | Old 30 / 1.00 | - | - | 0/0 | - | 2/30 (71) | 6525 | 11059 | 4194 | 12 | 0 | yes |
| final-persist-30 | 867912a | Old 60 / 1.00 | 59.90 | 59.9 | 0/60 | 1 | 1/55 (4) | 6525 | 11059 | 4194 | 12 | 0 | yes |
| final-resume | 867912a | Old 60 / 1.00 | 59.81 | 59.8 | 0/780 | 1 | 2/59 (71) | 6488 | 11188 | 4194 | 8 | 0 | yes |
| final-crowd | 867912a | Old 60 / 1.00 | 59.91 | 59.7 | 0/5163 | 1 | 2/59 (73) | 9256 | 10374 | 4194 | 20 | 0 | yes |
| final-crowd-new | 867912a | New 60 / 1.00 | 59.91 | 59.6 | 0/5163 | 1 | 2/59 (68) | 9408 | 8427 | 4194 | 25 | 0 | yes |
| final-battle | 867912a | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/59 (73) | 7760 | 10361 | 4194 | 9 | 0 | yes |
| final-movies | 867912a | Old 60 / 1.00 | 59.81 | 59.7 | 0/3180 | 1 | 2/59 (73) | 7998 | 9099 | 4194 | 14 | 0 | yes |
| final-travel | 867912a | Old 60 / 1.00 | 59.90 | 59.7 | 0/2580 | 1 | 2/59 (69) | 9213 | 11020 | 4194 | 9 | 0 | yes |
| final-reconnect | 867912a | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 (71) | 8489 | 12061 | 4194 | 5 | 0 | yes |
| final-turn | 867912a | Old 60 / 1.00 | 59.87 | 59.8 | 0/1260 | 1 | 2/60 (71) | 7474 | 11419 | 4194 | 7 | 0 | yes |
| final-rate | 867912a | Old 60 / 1.00 | 59.83 | 59.7 | 0/180 | 1 | 3/58 (72), 1/25 (4) | 6474 | 10250 | 4194 | 12 | 0 | yes |
| final-rate | 867912a | Old 30 / 1.00 | - | - | 0/0 | - | 1/29 (4) | 6474 | 10250 | 4194 | 12 | 0 | yes |
| final-oldsd | 867912a | Old 60 / 1.00 | 59.91 | 59.7 | 0/2220 | 1 | 2/60 (71) | 7927 | 11164 | 4194 | 9 | 0 | yes |
| final-views | 867912a | Old 60 / 1.00 | 59.82 | 59.7 | 0/7080 | 1 | 2/60 (74) | 9215 | 12089 | 4194 | 9 | 0 | yes |
| final-crowd-30 | 867912a | Old 30 / 1.00 | 30.00 | 29.8 | 0/2583 | 2 | 1/31 (74) | 9956 | 9117 | 4194 | 25 | 0 | yes |
| final-crowd-flat | 867912a | Old 60 / 0 | 59.90 | 59.7 | 0/5160 | 1 | 2/60 (70) | 9142 | 10374 | 4194 | 11 | 0 | yes |
| final-hqpic | 867912a | Old 60 / 1.00 | 58.46 | 50.8 | 6/2166 | 10 | 2/59 (71) | 7943 | 11164 | 4194 | 9 | 23 | yes |
| camera-battle-shot | 2b3ca67 | Old 60 / 1.00 | 59.80 | 59.8 | 0/240 | 1 | 2/60 (73) | 7761 | 10361 | 4194 | 10 | 5 | yes |
| camera-battle | 2b3ca67 | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 (70) | 7725 | 10361 | 4194 | 10 | 0 | yes |
| camera-movies | 2b3ca67 | Old 60 / 1.00 | 59.81 | 59.7 | 0/3180 | 1 | 2/60 (72) | 8001 | 9099 | 4194 | 14 | 0 | yes |
| camera-battle-30 | 2b3ca67 | Old 30 / 1.00 | 29.90 | 29.9 | 0/570 | 2 | 1/31 (73) | 7812 | 9552 | 4194 | 16 | 0 | yes |
| camera-battle-new | 2b3ca67 | New 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 (71) | 7929 | 9362 | 4194 | 17 | 0 | yes |
| camera-crowd | 2b3ca67 | Old 60 / 1.00 | 59.91 | 59.7 | 0/5163 | 1 | 2/59 (70) | 9142 | 10374 | 4194 | 20 | 0 | yes |
| camera-travel | 2b3ca67 | Old 60 / 1.00 | 59.90 | 59.8 | 0/2580 | 1 | 2/60 (72) | 9055 | 11020 | 4194 | 9 | 0 | yes |
| camera-crowd-new | 2b3ca67 | New 60 / 1.00 | 59.90 | 59.6 | 0/5163 | 1 | 2/59 (72) | 9408 | 8427 | 4194 | 25 | 0 | yes |
| parity21-lensplay | 2b3ca67 | Old 60 / 1.00 | 59.88 | 59.7 | 0/3541 | 1 | 2/59 (72) | 9220 | 10467 | 4194 | 15 | 0 | yes |
| parity21-lenstoon | 2b3ca67 | Old 60 / 1.00 | 59.83 | 59.7 | 0/9900 | 1 | 2/60 (70) | 10823 | 9872 | 4194 | 8 | 0 | yes |
| lensgolf | 2b3ca67 | Old 60 / 1.00 | 59.82 | 59.8 | 0/3541 | 1 | 2/59 (72) | 8265 | 11020 | 4194 | 9 | 0 | yes |
| lensgolf30 | 2b3ca67 | Old 30 / 1.00 | 29.57 | 25.4 | 4/1550 | 10 | 1/31 (73) | 8428 | 10211 | 4194 | 12 | 17 | yes |
| last-sailingeast-60 | 2b3ca67 | Old 60 / 1.00 | 59.89 | 59.7 | 0/1441 | 1 | 2/60 (69) | 9662 | 10977 | 4194 | 9 | 0 | net: ejected |
| last-dockedwest-30 | 2b3ca67 | Old 30 / 1.00 | 29.98 | 29.6 | 0/722 | 2 | 1/31 (71) | 9405 | 10127 | 4194 | 12 | 0 | net: ejected |
| last-drop-60-55 | 2b3ca67 | Old 60 / 1.00 | 59.88 | 59.8 | 0/841 | 1 | 2/59 (73) | 8603 | 10977 | 4194 | 9 | 0 | reconnect wait |
| last-back-60-55 | 2b3ca67 | Old 60 / 1.00 | 59.88 | 59.7 | 0/781 | 1 | 2/59 (74) | 9818 | 10977 | 4194 | 9 | 0 | net: ejected |
| lensgolfmerged | 2b3ca67 | Old 60 / 1.00 | 59.37 | 41.3 | 2/2680 | 20 | 2/59 (217) | 7044 | 11533 | 4194 | 9 | 0 | yes |
