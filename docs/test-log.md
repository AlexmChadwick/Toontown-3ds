# Test log

One entry per meaningful change. Always state emulator vs. hardware, Old vs. New 3DS mode.

**Important:** Azahar's CPU timings are *emulated* and moved by about 40% between Azahar
2123.3 and 2126.2 for the same build. Its GPU time is a constant 0.50 ms. Use
emulator numbers only to compare builds on the same emulator version. Real budgets
need hardware.

### 2026-12-21, Crowd, travel and crossplay at 26d6dab

Azahar at 60 FPS in full stereo, hidden with host audio muted, no
captures. Use the extracted CIA title except for the full 3DSX row.
FPS is mean submission rate over complete windows after startup and
rate switches. Gap is in VBlanks. Heap is peak sampled KB used. Linear
and VRAM are minimum sampled free KB.

| Route | Model | FPS | Low | Late / starts | Gap | Startup late | Heap KB | Linear free KB | VRAM free KB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Street returns | Old | 59.81 | 59.7 | 0/2580 | 1 | 2/59 | 9212 | 11020 | 4194 |
| 48 peers | Old | 59.82 | 59.4 | 0/3542 | 1 | 2/59 | 9215 | 10857 | 4194 |
| HQ twice | Old | 59.81 | 59.7 | 0/2220 | 1 | 2/59 | 7927 | 11164 | 4194 |
| Sound | Old | 59.81 | 59.7 | 0/3180 | 1 | 2/60 | 7999 | 9099 | 4194 |
| Laff reconnect | Old | 59.8 | 59.8 | 0/1080 | 1 | 2/60 | 8489 | 12061 | 4194 |
| 48 peers and HQ | Old | 59.81 | 59.4 | 0/5163 | 1 | 2/59 | 9256 | 10374 | 4194 |
| Forced draw stress | Old | 51.92 | 29.7 | 221/1461 | 2 | 2/59 | 6492 | 11188 | 4194 |
| Mixed district | Old | 59.82 | 59.5 | 0/3541 | 1 | 2/59 | 9220 | 10467 | 4194 |
| Book switches | Old | 59.85 | 59.8 | 0/120 | 1 | 3/57 | 6473 | 10250 | 4194 |
| Ferry | New | 59.82 | 59.7 | 0/1081 | 1 | 2/59 | 9660 | 10083 | 4194 |
| HQ full 3DSX | Old | 59.81 | 59.7 | 0/2221 | 1 | 2/60 | 7847 | 11676 | 4194 |

The Sound row repeats the Old 60 result above. The first street test
returned to Central from 2226 and 2301 in 718 and 719 ms to playable,
excluding arrival animation. Both Central HQ entrances reached 2520 and
returned to 2000. Interior loads took 24 and 22 ms to playable. The
return loads took 888 and 872 ms. A deliberate disconnect at minus one
Laff retained Sad. The client reported Happy at one and recovered to 27.
The two rate changes each missed one start in their switch windows,
1/29 entering 30 and 1/57 returning to 60. The table counts only the two
stable windows for this test. The New ferry test placed the Toon on a
moving deck. Local coordinates and height followed the ferry.

The forced draw test failed its 60 FPS target. It draws a grid directly
in front of the player in addition to normal world rendering. The 8 and
16 Toon windows stayed on time. The 32 Toon windows had 46 late starts,
the 48 Toon windows had 85 and the 64 Toon windows had 90. The adaptive
detail reduction engaged once at 32. Drawing Toons dominated the late
reports. The normal network path tracks 48 peers and selects up to eight
bodies. Keep the forced draw failure separate from the peer tests.

The longer crowd_travel.py run with --hq traversed both street tunnels,
the four Loopy Lane HQ door transitions and both returns to Central.
A headless browser and three simulated protocol peers shared a local
district with the handheld client. The browser tracked both departures
and returns. The peers saw both simulated VR badge changes. The test
district stopped. Live service and real device parity remain unverified.

The full 3DSX loaded bundled data over an old SD copy and completed both
HQ visits. Its audio check failed because Azahar reported DSP memory
unavailable at 1FF00000. The CIA mapped DSP memory. Physical frame
delivery, stereo and sound still need hardware checks.

Host portability check for d826a47. An absolute TT_DATA produced a
101-byte cue path that exceeded the 95-byte console limit. Reproduced
the failed ticket assertion. Running from the audio directory keeps
the test on short file names. The full host suite passed with an
absolute data directory. No device code changed.

| File | SHA256 |
| --- | --- |
| Complete CIA | `c4b42a2b4548b01fdcf7a0020d1bc48fd71a4cb00de9c31a9ce06690387d2389` |
| Full 3DSX | `5448c9648d703fdaa11df18d6c4a30652382e818f932e8370cfb9b8cabee9538` |
| Development 3DSX | `65ab21f9f2f068febeee64c62129c2daa44a0739d70a1c9eb5f2fd729751cef0` |

### 2026-12-21, Short effects at 60 FPS, 26d6dab

Host check with TT_DATA set to the extracted CIA data directory. Run
`bash tools/perf_test/round_host.sh`. All 44 checks passed. The first
attempt to include audio_target used the device header search path.
Selecting the loader stubs first fixed the host build. The new test
steps the actual loader and mixer with simulated NDSP. Across 21 cues
and all four rate and model combinations, 564 submissions preserved
the expected samples and metadata. Checks include an in-flight rate
switch, cancellation, early playback, a busy or absent worker, low
linear memory and a cue too large for read-ahead. ASan and UBSan
passed. The same check on 0aec4a1 failed at New 60 because it queued
only the file open. A separate worker comparison matched bytes for 175
short effects and exercised staging and fallback on 180.

The host performance suite also passed. Its boot subset had no mono
streams. The audio checks above used the complete game bake. Host runs
do not measure console FPS or memory. The ARM build retained the toolchain
crtn.o warning. The complete CIA and full 3DSX each verified 8,398 files.

Azahar with stereo at 100 percent, host output muted, screenshots off
and bundled CIA data. Repeat two Sound attacks in the local four-Cog
fixture. Both movies must complete before reward and exit. Every run
reported 17 effects in five steps over 29,678 ms, then nine effects in
one step over 9,600 ms. Both models mapped DSP memory and started music
and effects. The New profile retained its full draw distance of 740.
Gameplay excludes startup and target changes. FPS is the mean of
recorded windows. Gap is in VBlanks. Audio is the largest sampled
main-thread audio time from profile summaries and late reports. Heap
is peak sampled KB used. Linear and VRAM show minimum sampled free KB.

| Build | Target | FPS | Low | Late / starts | Gap | Startup late | Peak audio ms | Heap KB | Linear free KB | VRAM free KB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 308bb44 | Old 60 | 59.81 | 59.7 | 0/3180 | 1 | 2/59 | 0.1 | 7998 | 9099 | 4194 |
| 308bb44 A | New 60 | 59.59 | 53.9 | 12/3169 | 2 | 2/59 | 11.33 | 8890 | 7759 | 4194 |
| 308bb44 B | New 60 | 59.61 | 53.8 | 11/3170 | 2 | 2/59 | 12.93 | 9074 | 7759 | 4194 |
| 308bb44 | New 30 | 29.91 | 29.9 | 0/1590 | 2 | 1/31 | 18.5 | 8882 | 7759 | 4194 |
| 26d6dab A | New 60 | 59.81 | 59.7 | 0/3180 | 1 | 2/59 | 0.1 | 8890 | 7759 | 4194 |
| 26d6dab | Old 60 | 59.81 | 59.7 | 0/3180 | 1 | 2/60 | 0.1 | 7999 | 9099 | 4194 |
| 26d6dab | New 30 | 29.91 | 29.9 | 0/1590 | 2 | 1/31 | 8.6 | 8882 | 7759 | 4194 |
| 26d6dab | Old 30 | 29.9 | 29.9 | 0/1590 | 2 | 1/31 | 13.8 | 8991 | 8192 | 4194 |
| 26d6dab B | New 60 | 59.81 | 59.7 | 0/3180 | 1 | 2/59 | 0.1 | 8994 | 7759 | 4194 |

All 17 detailed late reports across the two earlier New 60 runs cited
audio as the largest section. Six other late starts lacked individual
reports. The first new run overlapped a brief host compile. The repeat
ran after the host suites finished. At 60 FPS a short preview can now
use an extra temporary 262,656 bytes of ordinary heap on New 3DS.
The Old 60 and both 30 FPS preview paths retain their previous behavior.

### 2026-12-21, Old 60 detail across a teleport and both Central HQ doors

Azahar Old 3DS with stereo at 100 percent and muted output. Compare
the CIA titles f576c6d and 308bb44 using the same local SailingWest boat
fixture. Select tab: map (teleport), move: teleport, see boat and ride boat.
Capture the teleport sequence to reproduce the SD stalls. Repeat with
shots off to measure gameplay. FPS excludes startup. The worst gap is
in VBlanks. Heap is peak KB used. Linear and VRAM are minimum free KB.

| Build and route | FPS | Minimum | Late / starts | Worst gap | Startup late | Captures | Detail reductions | Heap | Linear | VRAM |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 308bb44 HQ capture | 58.45 | 50.7 | 6/2185 | 10 | 2/60 | 23 | 0 | 7927 | 11164 | 4194 |
| 308bb44 HQ 3DSX | 59.81 | 59.7 | 0/2220 | 1 | 2/60 | 0 | 0 | 7847 | 11676 | 4194 |
| f576c6d ferry capture | 46.82 | 28.4 | 34/953 | 10 | 2/60 | 107 | 2 | 10660 | 10977 | 4194 |
| 308bb44 ferry capture | 46.92 | 28.0 | 34/958 | 10 | 2/60 | 107 | 0 | 9249 | 10977 | 4194 |
| 308bb44 ferry | 59.81 | 59.7 | 0/1081 | 1 | 2/60 | 0 | 0 | 9405 | 10977 | 4194 |

The previous build reduced detail twice during the capture sequence.
308bb44 kept normal detail through the same 107 files. Both had 34 late
starts during that workload. Capture stalls remain. The capture-free
308bb44 run loaded Donald's Dock in 668 ms before the arrival animation.
The autotest placed the Toon directly on the moving ferry in all three
runs. The Toon retained deck height and sent a boat-relative position to
the local fixture. Walking aboard was outside this test.

The 308bb44 CIA rendered both exterior HQ doors in teal in both eyes.
At each entrance the two leaf samples covered x 132 through 163 and
236 through 267 at y 139 through 187 on the 400 by 240 top screen.
All 12,544 sampled pixels had green and blue above 75 and at least
20 above red. The ttc_doors.py check found the painted front surface
in the near and far meshes at both entrances.

The full 308bb44 3DSX used its bundled assets over earlier SD data.
Both HQ routes completed, but the audio check failed. Azahar reported
no DSP memory at 1FF00000 and entered silent mode. The CIA runs mapped
DSP memory and started NDSP. Audio playback, physical frame delivery
and the actual appearance on Old and New hardware still need checks.

### 2026-12-21, Old 60 detail and play-session timing, 308bb44

Built c592bb9 and then 308bb44 with devkitARM. The toolchain warning about
crtn.o remains. The second build includes both changes. The CIA and optional
full 3DSX each matched 8,398 payload files. All three local artifact checksums
passed. These runs used the extracted CIA title, full slider, no screenshot
writes and muted Azahar. DSP mapped and NDSP started. The new full and
development 3DSX files have only packaging checks on this revision.

The performance suite and all 43 round host checks passed. An independent
host replay extracted the main loop decisions and APT hook from 308bb44,
including wake, restore, book, picker, zone changes, loading and captures.
Only Old 60 reduced distant detail after sustained misses. All six view
sweeps matched the previous output. Timing, memory and draw costs on hardware
remain unknown. Profile tests used simulated clocks, including a stalled
second with no submissions. The ordinary log suffix counts eligible gameplay
intervals. A sample completed after a report can appear in the next report.

Azahar FPS values summarize one-second samples outside startup and rate
changes. Worst gap is in VBlanks. CPU and GPU are peak logged milliseconds.
Heap is peak KB used. Linear and VRAM are minimum free KB. Memory and
processor figures include startup. The rate row combines the two steady
60 windows. The separate switches into 30 and back to 60 had 1/29 and
1/57 late starts, each with a maximum gap of four VBlanks.

| Run | Profile | Target | Mean | Min | Max | Submitted | Late / starts | Worst gap | Startup late | CPU ms | GPU ms | Heap | Linear | VRAM | Cmd % | Shots |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| battle | Old | 60 | 59.8 | 59.8 | 59.8 | 1080 | 0/1080 | 1 | 2/59 | 6.08 | 0.72 | 7760 | 10361 | 4194 | 10 | 0 |
| battle-30 | Old | 30 | 29.9 | 29.9 | 29.9 | 570 | 0/570 | 2 | 1/31 | 8.4 | 0.72 | 7812 | 9552 | 4194 | 16 | 0 |
| crowd-short | Old | 60 | 59.82 | 59.4 | 60.1 | 3542 | 0/3542 | 1 | 2/59 | 9.29 | 0.72 | 9215 | 10857 | 4194 | 20 | 0 |
| hq | Old | 60 | 59.81 | 59.7 | 59.9 | 2220 | 0/2220 | 1 | 2/59 | 4.81 | 0.72 | 7927 | 11164 | 4194 | 9 | 0 |
| move-new | New | 60 | 59.82 | 59.8 | 59.9 | 780 | 0/780 | 1 | 2/60 | 5.53 | 0.72 | 6781 | 8672 | 4194 | 11 | 0 |
| rate | Old | 60 | 59.85 | 59.8 | 59.9 | 120 | 0/120 | 1 | 3/57 | 6.44 | 0.71 | 6473 | 10250 | 4194 | 12 | 0 |
| travel | Old | 60 | 59.81 | 59.7 | 60.0 | 2580 | 0/2580 | 1 | 2/59 | 4.44 | 0.71 | 9213 | 11020 | 4194 | 9 | 0 |
| mixed | Old | 60 | 59.82 | 59.5 | 60.0 | 3541 | 0/3541 | 1 | 2/59 | 7.79 | 0.72 | 9217 | 10467 | 4194 | 15 | 0 |

Loopy Lane and Punchline Place each returned to Central with 702 ms of
loading before the animation. Both visits to HQ zone 2520 loaded in 23 ms. Central
returns took 888 and 872 ms. The crowd run returned in 719 and 703 ms.
The local mixed district used a browser with simulated VR changes and
three desktop and mobile protocol peers. Each saw the compiled client and
the browser. Both street transitions completed and the district shut down.
Real hardware, actual audio output and non-local connections need checks.

### 2026-12-21, full 3DSX using the f576c6d executable

The new build path embeds the same 8,398 files as the CIA. Both the
prototype and a clean run of tools/release/build_full_3dsx.py produced
1,260,952,576 bytes with SHA256
`6e7a5ca9e1a59deebcfd12df745f3ae34f5bef4d893bd24220fa2b51b128b5c6`.
The executable and SMDH matched the small make output. All seven staging
tests passed, including a real 3dsxtool round trip and rejection of
changed code and data. Plain make and the CIA packaging path are unchanged.

Six separate hidden and muted Azahar launches used full stereo. The HQ
and movement tests ran with the older development card. The street and
four-Cog loopback runs had no external game data. The game selected its
bundled assets every time. **All six failed the DSP check.** Azahar
reported unavailable DSP memory and the program continued in silent mode.
Pacing measurements below therefore omit active audio. No console was
tested. The CIA remains the preferred installation.

| Route | Profile | Mean / min FPS | Late / starts | Startup late | Worst gap | CPU / GPU ms | Heap | Linear | VRAM | Cmd % |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| HQ with old data | Old 60 | 59.81 / 59.7 | 0/2220 | 2/60 | 1 | 4.74 / 0.68 | 7847 | 11676 | 4194 | 9 |
| Motion | Old 60 | 59.82 / 59.8 | 0/780 | 2/60 | 1 | 4.12 / 0.68 | 6413 | 11700 | 4194 | 8 |
| Motion | New 60 | 59.82 / 59.8 | 0/780 | 2/59 | 1 | 5.48 / 0.68 | 6754 | 9186 | 4194 | 11 |
| Street returns | Old 60 | 59.81 / 59.7 | 0/2580 | 2/60 | 1 | 4.34 / 0.69 | 8927 | 11533 | 4194 | 9 |
| Battle | Old 60 | 59.80 / 59.8 | 0/1080 | 2/60 | 1 | 6.01 / 0.66 | 7681 | 10874 | 4194 | 10 |
| Battle | Old 30 | 29.90 / 29.9 | 0/570 | 1/31 | 2 | 8.3 / 0.67 | 7732 | 10064 | 4194 | 16 |

Mean and minimum use complete reporting windows after startup. Worst gap
is in VBlanks after startup. The longest startup gap was 73 in each run.
CPU and GPU are peak sampled milliseconds. Heap is peak used KiB, linear
and VRAM are minimum free KiB, and Cmd is peak command buffer usage.
No screenshot writes or late traces after startup were recorded. New 3DS
requested higher CPU speed and L2. All launches restored emulator settings.

The [earlier small 3DSX](dec21-golf-runs.md) on the same card spent
2,442 and 2,458 ms loading Central after exiting HQ. The bundled 3DSX
took 887 ms for each return. Both door directions completed. The two
street teleports returned to Central in 701 ms of loading each, excluding
animations. The travel fixture checked Laff and animation changes.

### 2026-12-21, packaged f576c6d, peer golf and submission timing

[All 14 Azahar runs, memory, timing and issues](dec21-golf-runs.md) include
one earlier golf build. Six packaged Old 3DS runs at 60 averaged 59.81 FPS
in full stereo with 0/16,863 late starts after startup and 12/358 during
startup. Old 30 averaged 29.90 FPS and New 60 averaged 59.82 FPS. The
mixed local district passed both returns to Central and peer departure.
Both exterior HQ doors showed teal textures in both eyes.

In a separate test with existing development data on the card, the CIA
used its bundled assets with mapped DSP and 0/2,221 late after startup.
The standalone 3DSX completed both HQ trips but entered silent mode and
missed eight intervals. Rate changes and screenshots also had misses.
The counter measures submitted frames. Real console pacing, audible output
and live service behavior still need a hardware check.

### 2026-12-21, local district on the packaged 9a50f54 title

Three Azahar Old 3DS launches used 60 FPS, full stereo, muted output,
mapped DSP and no screenshot writes. These are emulator measurements.
The mixed runs paired the packaged game and a browser with desktop,
iOS and Android Python protocol clients on a fresh local district.
Both returned from 2226 and 2301 to Central with four peers, tracked
two web and VR badge changes and cleared departing players. The
repeat used web 31f7ca3, desktop a57090d, iOS 863bf19 and Android
e27d5c6. Between runs a new Toon completed the opening fight, reward,
tutorial HQ and chat steps and reached Central.

| Run | Mean / min FPS | Late after startup | Startup late | Longest startup gap in VBlanks | Max CPU / GPU ms | Peak heap KiB | Min linear free KiB | Min VRAM free KiB | Max commands |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Mixed | 59.88 / 59.7 | 0/3541 | 2/59 | 73 | 7.69 / 0.71 | 9220 | 10467 | 4194 | 15% |
| New Toon | 59.83 / 59.7 | 0/9840 | 2/59 | 73 | 4.54 / 0.74 | 10823 | 9872 | 4194 | 8% |
| Mixed repeat | 59.89 / 59.7 | 0/3541 | 2/59 | 74 | 7.94 / 0.71 | 9418 | 10467 | 4194 | 16% |

Use tools/perf_test/frame_report.py samples and check_timing on each
completed log. FPS is the mean and minimum of full windows after
startup. All measured gaps after startup were one VBlank. No trailing
late trace appeared. Across these and the six earlier Old 60 tests on
this revision, totals are 0/37265 after startup and 18/535 at startup.
These counts do not measure loading duration, real console pacing,
audible playback or live network latency. No New 3DS repeat this pass.

### 2026-12-20 to 21, repeated trolley purchases and 60 FPS checks

[All 23 runs, profile, memory, failures and reproduction](dec20-trolley-runs.md)
include eight Azahar launches on 9a50f54. Old 60 averaged 59.84 FPS,
with 0 late starts in 20,343 measured intervals and 12 in 358 startup
intervals. The first purchase stall seen at 99662c9 did not recur.
Old 30 averaged 29.90 FPS and New 60 averaged 59.82 FPS. The 43 host
checks and jar texture sanitizer test passed. Physical timing, installation
and live server behavior still need device testing.

### 2026-12-20, handheld recovery, golf, camera and compatibility

[Reproduction, timings, earlier failures and reruns](dec20-frame-runs.md)
cover 109 completed Azahar runs across the tested revisions, including
17 on 2b3ca67. Old and New denote emulated profiles. Both displays,
actual frame pacing, DSP playback, sleep and return need hardware checks.
All 18 primary and 24 additional host suites and four Python checks
passed for this source. No network descriptor changed. The measured
60 fps option remains opt-in and the default remains 30.

### 2026-12-20, crowded HQ nametags, host and ARM objects

The 48-peer HQ back-door captures showed Runner 39 under Benny Gold and
Runner 41 crossing Test Toon and Runner 40. A reconstruction from the
fixture and font advances kept all nine names clear in both eyes.
ASan and UBSan passed the nametag, edge, projection, Laff label and
remote tests, including the shared-row and blocked-stack cases.

A host replay of 3,600 synthetic frames at each of zero, half and full
slider used the real balloon draw code with stubbed Citro2D. At full
slider, frames with overlapping names fell from 3,457 to zero. The
layout drew 32,009 of 32,400 labels. Farther names yielded when no row
within 52 px fit. Speech through fade still submitted in both eyes.
Both changed source objects compiled for ARMv6K at -O2 with -Werror.
No new emulator, Old or New hardware, fps, heap, linear or VRAM results.
Stereo comfort, movement and timing need a hardware check.

### 2026-12-15, 60 fps travel and low-memory Central HQ

Built the full installer from 76aee0d and verified its 8,362 files.
The [full run ledger](dec15-frame-runs.md) records individual profiles,
memory, frame starts, startup, rate changes, screenshots and earlier
failures. These are Azahar measurements on a Mac. No physical console
or public district was used.

| Full stereo route | Target | Mean fps | Min fps | Late/starts | Heap KiB | Linear free KiB | VRAM free KiB | Peak command % |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Old, 48 peers, two streets and HQ | 60 | 59.91 | 59.7 | 0/5163 | 9254 | 10374 | 4194 | 20 |
| New, 48 peers, two streets and HQ | 60 | 59.91 | 59.6 | 0/5163 | 9406 | 8343 | 4194 | 25 |
| Old, crowded low-memory HQ | 60 | 59.83 | 59.6 | 0/11283 | 9235 | 8240 | 4194 | 21 |
| Old, saved rate after restart | 60 | 59.81 | 59.8 | 0/780 | 6490 | 11188 | 4194 | 8 |
| Old, full CIA with older SD data | 60 | 59.91 | 59.7 | 0/2220 | 7925 | 11164 | 4194 | 9 |
| Old, character creation and tutorial | 60 | 59.82 | 58.7 | 1/9779 | 10821 | 9872 | 4194 | 8 |
| Old, mixed district, two returns | 60 | 59.89 | 59.7 | 0/3541 | 9218 | 10467 | 4194 | 15 |
| Old, default, 48 peers | 30 | 30.00 | 29.8 | 0/2583 | 9954 | 9117 | 4194 | 25 |

Each 60 fps row omits a startup window with two late starts. The 30 fps
row had one late start in the omitted startup window. The saved rate
test followed a 30 to 60 switch with one late start in its switch
window. Heap is sampled peak and free memory is sampled minimum. In a
separate capture run, both Central HQ doors were teal in both eyes.
A few labels still overlap in the densest crowd. The separate 3DSX
and synthetic high actor counts have different timing. See the ledger.

### 2026-12-15, five local clients and covered butterfly loads

Compared the installer from 0d1c482 with 963a972 on the same Mac in
Azahar. Each muted, hidden launch used an isolated SD, data bundled
in the title and working DSP. The harness closed its app and restored
settings after every run. These are emulator results. No hardware or
public district was used.

A compiled handheld, the browser and three protocol peers advertising
Mac, iOS and Android met in Central. The browser changed to VR and back.
Each run checked badges, two trips out and back, and cleanup on departure.
Loopy Lane (2226) used Playground by touch. Punchline Place (2301) used
the pad. Both returned to 2000. To reproduce the timing check, use
`python3 tools/perf_test/frame_report.py --check-streets-60 log.txt`
on a capture of both crossings. The original New stereo run fails this
check. Each candidate run passes it.

All six runs targeted 60 fps. For each run the first reporting window
had two late starts during startup. FPS and late starts in this table
use the following 58 reporting windows, including both returns.
Memory columns are peak sampled heap, minimum free linear and minimum
free VRAM in KiB across the whole run. Stereo means slider 1.00.

| Build | Azahar | Mean fps | Min fps | Late/starts | Heap | Linear | VRAM | Peak command % |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| 0d1c482 | Old 2D | 59.89 | 59.6 | 0/3481 | 9978 | 10030 | 4194 | 8 |
| 0d1c482 | Old stereo | 59.88 | 59.7 | 0/3483 | 9977 | 10454 | 4194 | 15 |
| 0d1c482 | New stereo | 59.85 | 59.0 | 2/3480 | 9124 | 8254 | 4194 | 19 |
| 963a972 | Old 2D | 59.89 | 59.7 | 0/3481 | 9978 | 10030 | 4194 | 8 |
| 963a972 | Old stereo | 59.89 | 59.7 | 0/3482 | 9978 | 10454 | 4194 | 15 |
| 963a972 | New stereo | 59.89 | 59.7 | 0/3485 | 9118 | 8205 | 4194 | 19 |

Before the change, loading all six wing models together coincided with
20.78 and 20.84 ms frames under the loading card on New 3DS. At 60 Hz
both models now use the existing staged loader. The host test checks
finishing after each partial prefix of zero through five wing models.
Both New returns were playable at 1008 ms versus 1008 and 1009 ms before.
The New profile still requested CPU speedup and L2, used draw distance
740 and kept full Cogs. Old kept draw distance 320. No sampled commands
were skipped. No changes to formats, network messages or game clocks.

Both installers passed the same 8362-file RomFS comparison, including
the TMD, NCCH and IVFC checks. The 963a972 package retains the legacy
64 MiB profile. The build emitted no source warnings. The toolchain
linker warned about the missing GNU stack note in crtn.o.

| File | SHA-256 |
|---|---|
| Previous CIA | `e0fae2153060eab46cb66c95a0c5bd1f11cb8df0e36644311f7aab9f2871e341` |
| 963a972 CIA | `46993ccf02433a64756de0e951428b104991cd4e66f32a58d065abdcc7ebfc2d` |
| Tested NCCH from 963a972 | `6c4d444691004659eb7943d05db52dc325477822afc4787165c0b7adb16d3b87` |
| 963a972 3DSX | `7134fc49806db3b21ffecd212f000a0ceeb137710552cbdee38f1208f4424ff4` |

**Old 3DS capacity checks at 963a972.** An isolated loopback fixture
supplied 48 moving peers in Central, two appearances, one 5 Hz position
stream per avatar. It filled the remote table on all three Central
visits and cleared the crowd for each street. The live draw path picks
the nearest eight. These are simulated messages, not 48 human players.
The separate stress script draws every model directly and bypasses
that selection. Timings below exclude the first reporting window.

| Route | Target | Mean fps | Minimum | Late/starts | Heap | Linear | VRAM | Peak command % |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Stress to 64, stereo | 60 | 52.40 | 29.8 | 232/1632 | 7396 | 11188 | 4194 | 71 |
| 48 peers plus HQ, stereo | 60 | 59.76 | 54.5 | 5/5094 | 9150 | 10857 | 4194 | 24 |
| 48 peers, stereo | 60 | 59.89 | 59.6 | 0/3484 | 9974 | 10857 | 4194 | 24 |
| 48 peers, 2D | 60 | 59.88 | 59.7 | 0/3481 | 9977 | 10857 | 4194 | 12 |
| 48 peers, stereo | 30 | 29.98 | 29.8 | 0/1746 | 9116 | 9169 | 4194 | 28 |

The first sample recorded two late starts at 60 and one at 30.
The 30 fps path still uses the original non-staged butterfly setup.

The first capacity script exceeded the 191-character filter. Its final
prefix matched extra steps and the expected four-zone route assertion
failed. A separate check verified all eight crossings including four
Loopy Lane HQ door transitions. All five late starts occurred around
those doors. One occurred before cover as the HQ leaves loaded.
The longest gap was five refreshes entering 2742. Interior work still
needs attention. The first two loopback senders also reported writes
during emulator shutdown. The later sender stops at test completion.

A shorter filter restored the original street route. The stand-alone
stress run stayed on time through the windows ending at 16 Toons.
From the window ending at 32 it fell behind, reaching about 30 fps
with 64, then recovered after the stress actors were removed.
The 60 fps setting is a target, with no universal lock demonstrated.

### 2026-12-12, Old 60 street returns and crossplay

Compared the full install at d3cf6c0 with df90f53, 71707bf, 3672f28 and 5d48d22. All
device-mode tests used the same Azahar installation, isolated SD, bundled
data and DSP, muted and closed between launches. They measure emulator
behavior. Native 3DS frame times and production district behavior are
still unverified.

**Street changes.** The local fixture used a returning Toon, Loopy Lane
and Punchline Place. Each trip ended in the playground using touch and
then the D-pad. Each build completed both returns. Hitches are frames
of at least 50 ms. The four times below run from cover to playable, in
travel order. Startup is excluded from late counts. All other intervals,
including the loading card, count.

| Old 60 build | Mean fps | Minimum | Late/starts | Longest in refreshes | Hitches | Playable ms |
|---|---:|---:|---:|---:|---:|---|
| d3cf6c0 | 59.49 | 55.9 | 7/2444 | 5 | 4 | 523, 732, 330, 734 |
| df90f53 | 59.65 | 56.9 | 7/2450 | 4 | 1 | 523, 717, 314, 716 |
| 71707bf | 59.68 | 57.9 | 8/2451 | 3 | 0 | 501, 715, 298, 719 |

The new run shortened the worst stall but still missed refreshes. The
street preview read both exteriors and all four anchor tables. Under
memory pressure or a late worker the normal file reader remains available.
Only the optional wings in the bundled Old 60 loading card stage their
uploads. A ready scene finishes the remaining sets before reveal.

**Host comparisons.** Verified 577 anchor files including the boot copy,
with all 128 block lookups compared against the previous search. Across
17 street files, 488 blocks, 3,395 flats and 13,168 boxes decoded identically.
The parser made 5,907 reads compared with 51,225. Both versions rejected
seven damaged samples. Snapshot tests covered empty, small, limit and
oversized files, wrong paths and one-time ownership after unlink.
Wing tests covered incomplete models, forced completion, cancellation
and no partial rendering.

A paired renderer replay of the identity transform optimization matched
530,688 ordered draws including matrix upload bits across 5,760 camera
frames and three eye positions. Model setups fell from 213,932 to 171,061
and buffer binds from 213,828 to 169,721. The final renderer replay passed
12,441 ordered submissions in 37 zones, 768 matrix cases and both vertex
layouts. The 16-view sweep found no additional missing foreground chunk
within 48 units and no change in interest IDs. As in the previous sweep,
the uncapped host model had three New memory peaks per rate above the
texture budget. This model omits device admission and retirement fences.

**Private tutorial and street guards.** On a disposable loopback district
the first world-only test used an unplayed Toon. Its tutorial instance
isolated it from the browser in the playground. Creating a returning Toon
first let the travel test exercise both streets on df90f53. A five-client
run on 71707bf then checked live badge changes and both returns. The
Loopy Lane load recorded a 62.94 ms frame, including 11.62 ms waiting for
the last submitted frame in Zone::unload. That fence protects old meshes.

With a fresh Toon and the full front end, 71707bf completed the Flunky
battle and then stayed at HQ. The test was stopped after the failure
was captured. The game compared street 61001 to local 20001 and suppressed
all street exits. The test driver was also facing the wrong side of HQ.
At 3672f28 the driver approaches from outside, and the game converts the
server zone through the active tutorial map before checking the branch.
The host test checks the player's street, another allocation, a tutorial
interior, clearing the mapping, ordinary cells and a Cog floor. All five
tutorial senders and generated script checks passed.

The new full launch made a Toon, chose Play it, took task 101, defeated
the Flunky, entered HQ through its real door, took task 110 and went out
again. The script completed the Shticker Book and SpeedChat interactions,
the district sent allDone, the HUD returned and zone 2000 became playable
in 718 ms. This test positions the Toon near each interaction. It does
not check manual navigation. The heaviest 392.84 ms pause occurred while
creating the Toon on the body page. The first HQ visit and UI page
changes also exceeded 50 ms. The complete tutorial is not a 60 fps lock.

**Network.** Both the stock two-client test and the private Groups
district used loopback only. The stock pair tested movement, stops,
SpeedChat, emotes, animation, zone changes and reconnect. The Groups run
paired Chromium, a host 3DS client and desktop, iOS and Android Python
clients on this Mac. All agreed on badges, roster changes, handoff and
final removal. The three Python clients each led once, and disconnect
and same-Toon rejoin removed and restored badges. The web client changed
to VR and back. The stock hash remained 547155168 and all five copies of
groups.dc matched. Host platform and Groups suites passed, including late
Join responses, travel cancellation and protocol numbering. At 3672f28
the network suite passed 391 descriptor vectors, login, remote movement,
two clients, ordinary reconnect and dynamic-zone reconnect.

**Packaging.** The final packaged code is 5d48d22. The linker reported the
devkitARM crtn.o GNU-stack warning, with no warnings in game source. The
full CIA contains 8,362 RomFS files including 8,197 game files, 164 boot
files and one marker. TMD, NCCH, RomFS and IVFC checks passed. Its startup
profile is 268 MHz, no L2, Legacy 64 MB, with DSP. The build uses the same
bake and the same network definitions. The title tested was extracted
from the verified CIA.

**Occupied streets.** During a later five-client test on the same
loopback district, one block in Loopy Lane and two in Punchline Place
were Cog-owned. On 3672f28 the synchronous building loads recorded
217.28 and 434.56 ms frames under the loading card. With 5d48d22 the
Cog models and sign use unbuffered absolute reads before their existing
contiguous payload read. The same two loads recorded 167.18 and
367.70 ms. Both runs reported the same 30 models in order with identical
triangle, batch, texture and linear memory counts. No building load
failed. The four cover-to-playable times were 504, 717, 587 and 715 ms
before and 497, 716, 536 and 716 ms after. These are single observations.
The occupied streets still exceed the refresh budget. Never compare these
with the empty fixture as if they were the same workload. A host replay
with address and undefined-behavior sanitizers compared the two stdio
modes on 82 building and sign models. All 410 seeks and 12,428,680 bytes
matched. Both live runs completed both playground returns, saw both
browser headset changes and cleared remote state at disconnect.

The strict frame report at 58a7f2c requires a single completed 60 fps
run, captures off, all seven motion steps after startup and no late
starts. Tests reject switches, missing coverage, shots, truncated runs
and late stress windows. It correctly rejected the 71707bf 64-Toon
stress test and the shortened New route without a right turn. At
3672f28 the performance and host suites passed again, including
30/60 player movement, both TTC HQ probes, 576 installed point tables,
three sets of 441 floor samples and the two-eye GPU retirement cases.

**Controls and fidelity.** The first control launch was stopped before
testing because macOS marked the hidden application active. The retry
passed the mute and background checks. On the final title, the D-pad and
A changed 30 to 60, touch returned it to 30, and a separate change to
60 persisted into the next launch. SELECT showed Old 3DS, 59.8/60 fps
and zero late starts in the captured 60-start window. Both closed TTC HQ
entrances had visible teal leaves, bars and surrounding brickwork in both
eyes. The mid and far playground views also had separate left and right
captures. The option was returned to 30 before the default-rate check.
Memory for the renderer and the network protocol were unchanged by the
stdio change. The sampled heap varies with live scene state.

The complete CIA SHA-256 is
`f6c0a53a1f7aa34c08616bc50d78be932babf121f3f604e071e9d2ea7929c935`.
The corresponding development 3DSX SHA-256 is
`52017156fc961dafee8dd4678e3bc7581b0a48accfc6ca67f4e873b977b5e14b`.

**Final movement results.** On 5d48d22 Old 60 the seven-step motion
check returned 59.80 fps and 0/780 late after startup. Maximum stereo
with the same steps, strides and eight extra Toons returned 59.82 and
0/1,141. The separate crowd route recorded no late starts in 720
intervals with 8, 16, 32 and 48 synthetic Toons. At 64 it recorded 11
late out of 169 and 56.07 fps with a lowest sample of 53.8, then one
late start in the following walk window. Those stress actors all draw
deliberately. They do not represent a measured 64-player network session.
The restored Old 30 target recorded 0/570 late after startup. The New
profile requested CPU speedup and L2.
The New 60 stereo motion and stride check returned 0/960 late and
59.82 fps after startup. New 30 recorded 0/570 late at 29.91 fps
after startup with eight extra Toons.

The Old 60 four-Cog fixture with maximum stereo completed Sound,
Drop and the rounds check. Its 3,178 intervals after startup included
two late starts. Mean fps was 59.77 and the worst interval was two
refreshes. The private district and Azahar were closed. Azahar settings
matched the original backup byte for byte and the scratch DSP and
test server files were gone.

**Azahar measurements.** Mean and minimum fps use all one-second samples,
including startup. Late starts and the longest gap in refreshes exclude only
the first sample. The last three columns are peak heap and minimum free
linear memory and VRAM, all sampled in KiB. Screen captures, mixed rates
and avatar construction are functional checks. Their numbers include time
spent writing screenshots or building models. A step label is the current
step at sample end.

| Build | Device and target | Exercise | Mean | Min | Late/starts | Gap | Heap | Linear | VRAM |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|
| d3cf6c0 | Old 60 | Four Cog battle | 59.72 | 57.1 | 2/3178 | 2 | 7565 | 9355 | 4194 |
| d3cf6c0 | Old 60 | Motion + 8 to 64 | 59.63 | 57.6 | 5/1856 | 2 | 6309 | 11444 | 4194 |
| d3cf6c0 | Old 60 stereo | Motion + 8 | 59.78 | 59.1 | 0/1141 | 1 | 6295 | 11444 | 4194 |
| d3cf6c0 | New 60 stereo | Motion | 59.77 | 59.1 | 0/840 | 1 | 6794 | 10547 | 4194 |
| d3cf6c0 | Old 30 | Motion + 8 | 29.93 | 29.9 | 0/570 | 2 | 6601 | 9756 | 4194 |
| d3cf6c0 | Old 60 | Street fixture | 59.49 | 55.9 | 7/2444 | 5 | 9061 | 11737 | 4194 |
| df90f53 | Old 60 | Motion + 8 to 64 | 59.59 | 56.8 | 6/1855 | 2 | 6314 | 11444 | 4194 |
| df90f53 | Old 60 | Street fixture | 59.65 | 56.9 | 7/2450 | 4 | 9081 | 11737 | 4194 |
| df90f53 | Old 60 | New Toon, wrong route | 59.49 | 42.9 | 3/3403 | 9 | 7562 | 11475 | 4194 |
| df90f53 | Old 60 | Two clients | 59.72 | 57.1 | 6/3472 | 4 | 10292 | 10360 | 4194 |
| 71707bf | Old 60 | Motion + 8 to 64 | 59.50 | 56.7 | 9/1852 | 2 | 6310 | 11444 | 4194 |
| 71707bf | Old 60 | Four Cog battle | 59.77 | 58.9 | 1/3179 | 2 | 7819 | 9355 | 4194 |
| 71707bf | Old 60 stereo | Motion + 8 | 59.77 | 58.8 | 0/1141 | 1 | 6667 | 11355 | 4194 |
| 71707bf | New 60 stereo | Motion | 59.75 | 58.7 | 0/840 | 1 | 7560 | 10547 | 4194 |
| 71707bf | Old 60 | Street fixture | 59.68 | 57.9 | 8/2451 | 3 | 9148 | 11737 | 4194 |
| 71707bf | Old 60 | Five clients | 59.66 | 57.0 | 11/3470 | 4 | 9930 | 10286 | 4194 |
| 71707bf | Old 60 | Tutorial blocked | 59.42 | 37.9 | 16/13890 | 23 | 10594 | 10128 | 4194 |
| 3672f28 | Old 60 | Fresh tutorial | 59.17 | 37.9 | 22/9796 | 23 | 10594 | 10128 | 4194 |
| 3672f28 | Old 60 | Five clients | 59.13 | 36.3 | 11/3440 | 26 | 9930 | 10710 | 4194 |
| 5d48d22 | Old 60 | Five clients | 59.19 | 37.9 | 11/3442 | 22 | 9501 | 10710 | 4194 |
| 5d48d22 | Old 60 stereo | Four Cog battle | 59.72 | 56.9 | 2/3178 | 2 | 7820 | 9355 | 4194 |
| 5d48d22 | Old 60 | Meter capture | 59.50 | 58.9 | 0/120 | 1 | 6314 | 11444 | 4194 |
| 5d48d22 | Old 60 | Motion | 59.74 | 58.9 | 0/780 | 1 | 6314 | 11444 | 4194 |
| 5d48d22 | Old 60 stereo | HQ captures | 59.29 | 50.4 | 3/4118 | 10 | 7919 | 11479 | 4194 |
| 5d48d22 | Old 60 | Motion + 8 to 64 | 59.40 | 53.8 | 12/1849 | 2 | 7396 | 11444 | 4194 |
| 5d48d22 | New 30 | Motion + 8 | 29.93 | 29.9 | 0/570 | 2 | 6477 | 9042 | 4194 |
| 5d48d22 | New 60 stereo | Motion | 59.75 | 58.6 | 0/960 | 1 | 6387 | 9042 | 4194 |
| 5d48d22 | Old 30 | Motion + 8 | 29.93 | 29.9 | 0/570 | 2 | 6361 | 9756 | 4194 |
| 5d48d22 | Old 60 stereo | Motion + 8 | 59.77 | 58.7 | 0/1141 | 1 | 6310 | 11444 | 4194 |
| 5d48d22 | Old 30/60 | Pad + touch | 34.63 | 27.5 | 4/141 | 10 | 7064 | 10506 | 4194 |
| 5d48d22 | Old 60/30 | Save 30 | 38.83 | 29.4 | 1/59 | 4 | 6295 | 10506 | 4194 |
| 5d48d22 | Old 30/60 | Save 60 | 44.63 | 30.1 | 2/103 | 10 | 6637 | 11257 | 4194 |

### 2026-12-12, Old 3DS frame budget and stereo

All game timing results here are from Azahar with isolated SD directories.
Each launch used the muted, hidden app bundle and closed before the next.
The connectivity tests used local fixtures. A physical console and the
production shard remain unverified. A 60 fps target does not guarantee an
uninterrupted refresh on the device.

**Scenery and actors.** Two development 3DSX runs used the same SD bake,
camera inputs and disabled captures, first the previous build and then
the new detail and visibility settings before the shorter shaders.
Across 13 ordinary motion samples after startup the renderer averaged
124.69 then 67.54 draws, 13,580 then 9,533 triangles, 107 then 57 texture
binds and 3.32 then 2.53 emulated CPU ms. Both started 780 frames with
zero late. Across the complete warm script, including artificial loads
through 64 actors, late starts fell from 91/1,770 to 5/1,857. Separate
64-actor windows averaged 30.2 then 58.1 fps. These deliberately exceed
the normal visible peer count. None of the performance changes reduce the
number of peers or the animation clock.

**Image checks.** In the same TTC mid and far cameras the shorter shaders
changed 19 and 41 of 96,000 pixels respectively versus the preceding
visibility build. Only one pixel changed by 16 or more channel levels.
Checked both eyes at full slider, the textured outside HQ door, the ramp
and a distant Cashbot HQ view. The comparison across eight fixed views also
covered Silly Street and Donald's Dock. A distant fence loses sharpness
at the lighter detail level. Screenshot writes and scripted moves between
zones are deliberately included only in the capture rows below.

**Host checks.** The 16-location sweep ran 14,400 camera frames and
8,000 additional frames switching profiles during streaming. The floor
underfoot remained high detail. No visible foreground chunk within 48
units was lost against the matching reference. Server interest IDs
remained identical during switches. The old profile at 60 averaged
69 world draws and 9,440 triangles before individual batch culling,
the new one 61 and 8,885, and the pressure setting 57 and 8,629.
At 240 units the shorter horizon removed 458 further distant chunk
submissions for about three triangles saved per frame. Kept 320.
The host-only model of unrestricted publication still exceeded 8 MiB
of zone textures for three New samples at each rate on Loopy Lane.
It omits device admission and retirement fences. This remains a New
hardware check. Old profiles stayed below that limit.

The renderer stub replayed 12,441 ordered submissions in 37 zones.
Combiner setups fell from 10,577 to 1,732 and model setups from 5,424
to 4,321 across all meshes. The conservative bounds check covered
2,712 nonempty meshes with both relative and absolute indices. Zone
validation passed 1,014 floor samples and 426 malformed fixtures.
Four TTC orbit runs had zero missing resident chunks across 3,600
samples. The anchor parser matched 577 current and 115 legacy files.
Host animation tests covered 2,442 clips, 79,234 key pairs, 143,500
loop checks, 8,100 stereo poses and jittered 5 Hz movement. The host
UI test matched 512 rounded highlights with zero warm trigonometric
calls. The performance and round host suites passed.

**Packaged tests.** Timing runs disable screenshots. Tables use all
one-second samples for average and minimum fps. Late/start counts exclude
the first sample, which includes boot. Hitches count profiler records
at or above 50 ms. The maximum is the largest logged hitch.
Memory is peak regular heap used, minimum linear free and minimum VRAM
free in KiB. Development runs used silent mode.
The full installers exercised DSP with the emulator output muted.
CIA rows are the first package before sound read-ahead. Final rows
use the same bake with read-ahead enabled on Old 60.

| Old 60 unless specified | Samples | Mean | Min | Late/starts | Hitches | Max ms | Heap | Linear | VRAM |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Development reference motion | 32 | 56.97 | 29.9 | 91/1770 | 0 | 0 | 5375 | 10268 | 4194 |
| Development motion 1 | 32 | 59.55 | 56.8 | 8/1853 | 0 | 0 | 4934 | 11956 | 4194 |
| Development motion 2 | 32 | 59.64 | 56.8 | 5/1857 | 0 | 0 | 5004 | 11956 | 4194 |
| Reference views (capture) | 120 | 58.71 | 15.1 | 17/7035 | 17 | 834.85 | 5473 | 10804 | 4194 |
| Lighter views (capture) | 120 | 58.80 | 16.4 | 16/7043 | 15 | 751.28 | 5437 | 12328 | 4194 |
| Shader views (capture) | 90 | 58.40 | 17.9 | 15/5255 | 14 | 1453.87 | 5509 | 11407 | 4194 |
| Stereo views (capture) | 15 | 59.17 | 50.9 | 1/831 | 2 | 176.18 | 4935 | 11956 | 4194 |
| CIA 30 to 60 (capture) | 3 | 44.63 | 30.1 | 2/103 | 5 | 138.47 | 6346 | 11315 | 4194 |
| CIA motion and stress | 32 | 59.52 | 56.8 | 8/1853 | 0 | 0 | 6314 | 11444 | 4194 |
| CIA stereo motion | 20 | 59.78 | 59.1 | 0/1141 | 0 | 0 | 6310 | 11444 | 4194 |
| CIA New 60 stereo | 15 | 59.81 | 59.5 | 0/840 | 0 | 0 | 7560 | 10547 | 4194 |
| CIA street returns | 42 | 59.43 | 55.9 | 10/2441 | 4 | 79.64 | 9061 | 11737 | 4194 |
| CIA four Cogs | 54 | 59.45 | 55.9 | 18/3165 | 0 | 0 | 7566 | 9355 | 4194 |
| CIA debug (capture) | 3 | 59.60 | 59.2 | 0/120 | 1 | 126.32 | 6309 | 11444 | 4194 |
| CIA 60 to 30 | 3 | 38.50 | 29.4 | 1/59 | 2 | 68.73 | 6294 | 10506 | 4194 |
| CIA Old 30 motion | 20 | 29.93 | 29.9 | 0/570 | 0 | 0 | 6602 | 9756 | 4194 |
| Final motion and stress | 32 | 59.57 | 57.6 | 7/1854 | 0 | 0 | 6310 | 11444 | 4194 |
| Final four Cogs | 54 | 59.72 | 57.1 | 2/3178 | 0 | 0 | 7820 | 9355 | 4194 |
| Final street returns | 42 | 59.46 | 55.9 | 9/2442 | 4 | 79.59 | 9022 | 11737 | 4194 |
| Final stereo motion | 20 | 59.77 | 58.9 | 0/1141 | 0 | 0 | 6309 | 11444 | 4194 |
| Final stereo four Cogs | 54 | 59.72 | 57.1 | 2/3178 | 0 | 0 | 7819 | 9355 | 4194 |

**Final installer.** With the DSP running, ordinary movement averaged
59.8 fps at 2.57 emulated CPU ms with 0/780 late starts. The 8, 16, 32
and 48 synthetic actor windows averaged 59.77 fps with 0/720 late. The
64-actor test averaged 57.73 with 6/174 late and a further late start in
the following walk sample. The live visibility limit remains eight peers.
Full-slider movement including eight actors had 0/1,141 late starts.
The SELECT display showed 59.8/60 and 0/60 late during the HUD check.

In a local four-Cog battle with movies and sound, the largest sampled
audio work fell from 21.6 to 0.1 ms after the worker began reading the
next effect. Late starts fell from 18/3,165 to 2/3,178. The final run
averaged 59.77 fps after warmup with a 58.8 low. Peak regular heap grew
by 254 KiB. The separate full-slider battle also had 2/3,178 late
starts and no logged hitch. ASan and UBSan checks matched all 175 eligible short sound
files byte for byte, with separate cancellation, generation reuse,
zero-length and oversize tests.

The local travel fixture confirmed both returns to TTC from Loopy Lane
and Punchline Place by touch and pad. The final load-to-playable times
were 732 and 736 ms. All four logged hitches followed loading cover,
with a maximum of 79.59 ms. No parse failure, reconnect or crash.
Test real SD latency, loaded districts and both eyes on a physical unit
before drawing conclusions about a lock. Azahar GPU readings around
0.5 ms cannot establish hardware cost.

The single-install build retained Legacy 64 MB, 268 MHz, no L2 at boot
and the existing 8,197 game and 164 boot files plus the full-game marker.
Verified the CIA content hashes and RomFS against the source tree.
Tested the extracted title from that CIA. Game code ends at `6009108`.
The CIA is 1,267,360,704 bytes with SHA-256
`a9e702da52ff0d78f34068b6d7b2157fdfdcfe98324b05e26471551fce4ad441`.

### 2026-12-12, timed healing and consecutive HQ frames

These follow-up measurements use Old 3DS mode in Azahar. No physical
console, deployed shard or user account was involved. The installable CIA
and the development 3DSX in the entry below are unchanged. Azahar was
muted, hidden and closed after each run. The original profile matched
byte for byte at the end.

**Healing.** The unmodified development 3DSX at 60 used a copy of the
complete SD data and a loopback server. A local fixture ran the stock
SafeZoneManagerAI enter/exit methods and DistributedToonAI healing
methods from the reference checkout, with an asyncio timer in place of
the Panda task manager. The original 30-second interval was preserved.
There was one enter event. From -1 the server sent HP totals 0, 1, 2 and
3 at elapsed times 30.00, 60.00, 90.00 and 120.01 seconds. The client sent
Sad at -1 and Happy at +1 while standing still. The bottom-screen captures
showed the frown at -1 and 0, then positive Laff. Walking and running did
not reassert Sad. This checks one healing sequence on the reference logic.
The affected account on the deployed server still needs confirmation.

**Shadow.** A separate diagnostic 3DSX sampled the previous frame after
the GPU fence. The only rebuilt objects were main and autotest. It used
a second pose with drop shadows disabled as a control. No capture hook or
control rendering was added to the shipping code. A loopback character
stood at TTC node b (17.5, 7.6, 4.03) with normal idle animation. The
camera looked from (22.5, 16.5, 8.2) to (17.5, 7.6, 5.2).

For each target, sampled 360 consecutive frames with shadows and 360
control frames. Each sample was the green channel of a 96 by 48 rectangle
starting at (152,128). Of 3,108 stable control pixels above 100, 920
darkened by at least 8 at the median with shadows. At both 30 and 60,
919 stayed dark in every frame. One value at (204,152) near a moving
foot varied. No full shadow dropout. Both sets of 360 frames had 360
distinct samples. The measurement covers that viewpoint and character.
Other angles, actors, walking and real-device depth precision remain open.

All reported windows include image writes and diagnostic capture overhead.
Memory figures are KiB. The last columns give regular heap peak and minimum
free linear memory and VRAM.

| Old mode test | n | Mean fps | Min | Hitches | Worst ms | Heap | Linear | VRAM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Timed healing and capture, 60 | 107 | 58.92 | 36.8 | 18 | 125.66 | 6186 | 9990 | 4194 |
| Shadow and control, 30 | 35 | 29.72 | 26.7 | 6 | 142.23 | 6629 | 10194 | 4194 |
| Shadow and control, 60 | 35 | 59.23 | 53.8 | 6 | 119.07 | 6630 | 10194 | 4194 |

### 2026-12-12, animation, Laff, shadows and optional 60 fps

Runtime through 2b21633 on top of 6a1fec0. The one-install build uses the
same game data, title ID 000400000F7A3D00 and Old 268 MHz Legacy 64 MB
profile. New 3DS requests CPU speedup and L2. The devkitARM build with
`make -j3` reported ELF text/data/BSS 2466944/143488/1370348 bytes and the
existing GNU stack warning. Built via `tools/release/build_one_scan_cia.sh`
with DATA pointing at the previous complete bake. On creation and again
using `tools/release/verify_content.py --extract`, all 8,362 RomFS files,
TMD, NCCH RomFS and IVFC hashes passed. The two SHA-256 values are

* Standalone CIA (1267352512 bytes)
  `f1e569596af52dc9e78a4fd58e74a95cc444d63046ca4bad15d8cb1c9ca2eaba`
* Developer 3DSX
  `8502db189d67ff78da19e50145774bba7114831e6b2a9bbefdc648e942a6d71d`

**Host results**

* With TT_DATA set to the current bake, `bash tools/perf_test/round_host.sh`
  passed 25 checks. `bash tools/perf_test/run.sh` passed, including the
  pacing report and capture parity. The mock VBlank test detected exactly
  one forced overrun in 3,600 frames. Tested suspension, counter wrap,
  failed submission, saved values, missing files and malformed input.
* `python3 -B tools/anim_test/run.py` under ASan and UBSan compared 79,234
  frame pairs from 2,442 clips, 143,500 loop samples, 4,076 resident
  comparisons and 8,100 cached poses at 30 and 60 Hz with both eyes.
  Checked 5 Hz peer movement with jitter, turns, reverse, stops, slot reuse,
  tunnels and scripted poses. The admission test peaked at 4,000,128 bytes
  of linear memory. The optional regular heap arena uses 1,600 KiB plus
  its index. The current 78 motion files fit in 1,581,184 bytes.
* In a separate host replay with the real Toon cache, the prior local run
  went backward on 120 of 300 frames with a one-frame worker delay. Cached
  playback matched the expected source time on 4,500 samples at 30 Hz and
  9,000 at 60 Hz across local run, walk, reverse, remote run and NPC idle
  with 1, 2 and 4 frame delays. No draw-time file reads or extra linear
  allocations for those clips. A further 900,000 mixed-rate samples
  matched, alternating 29.91 and 59.82 Hz every 109 frames and injecting
  50 ms and 100 ms steps every 73 and 181 frames respectively. Streaming fallback can still hold a pose
  while waiting for a new pair.
* `tools/collision_test/run.sh` passed terrain and assembled TTC checks.
  Both rates reached both indexed HQ triggers and matched the original
  jump arc at shared timestamps. A separate 120,000-frame 30 Hz TTC
  comparison matched movement, door probes, network poses and camera
  bit for bit with FP contraction disabled. With native Mac contraction
  the largest difference was 0.000081 units or less. Measured opaque mesh
  overlap under a 1.3-unit disk on the HQ approach at (12,35) and (12,39).
  The previous flat card intersected at 5.4% and 4.6% of sampled points.
  Slope projection reduced both to zero. The four flat entrances were
  clear before and after. This test cannot identify a particular live NPC.
* `tools/nettest/run_tests.sh` passed 391 DC vectors, two clients, estate,
  and reconnect from static and dynamic zones. A local web browser and the
  sanitizer-built C++ client passed `tests/crossplay-local.mjs` with dog
  DNA, reciprocal motion and stops, SpeedChat, emote, animation, travel,
  return and reconnect. No DC changes. `tools/perf_test/laff_loopback.py`
  passed its in-memory self-test.
* Controller navigation passed 194 checks. The options handler was also
  exercised with Debug visible and hidden. Host tests for Toon Escape,
  diving, Cog Thief, vines and racing checked taps between ticks and time
  scaling. Reference checks included 405 Toon Escape frames and 12 courses,
  150 diving frames, 18 Cog Thief cases, 40 vine jumps and six 300-frame
  kart traces. Worst kart deviation was 0.02491 against a 0.04 tolerance.

**Emulation only**

Azahar with the verified extracted CIA unless noted, muted and hidden
during tests and closed between launches. The blank SD profile lacks DSP firmware, so those runs
used silent mode. The 3DSX reported unavailable DSP memory. Networking
used local fixtures. These are arithmetic means and minima of all reported
one-second windows, including startup, load cards, capture and mixed-rate
windows. Hitches are profiler events. The last three columns are peak
regular heap use and minimum free linear memory and VRAM in KiB.


| Profile and test | n | Mean fps | Min | Hitches | Worst hitch ms | Heap | Linear | VRAM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Old 6a1fec0, four HQ views | 99 | 29.85 | 26.8 | 4 | 142.76 | 4727 | 11026 | 4194 |
| Old dev preview, pad and touch captures | 6 | 34.45 | 26.9 | 8 | 142.45 | 5359 | 11018 | 4194 |
| Old dev preview, 30 to 60 | 3 | 48.60 | 30.1 | 2 | 66.6 | 5360 | 11018 | 4194 |
| Old dev preview, motion and stress 60 | 32 | 56.97 | 29.9 | 0 | 0 | 5375 | 10268 | 4194 |
| Old dev 3DSX, both street returns 30 | 43 | 28.61 | 15.4 | 15 | 549.25 | 5819 | 12168 | 4194 |
| Old, switch 30 to 60 with capture | 3 | 44.43 | 29.5 | 5 | 142.42 | 6311 | 11018 | 4194 |
| Old, motion and stress 60 | 32 | 56.98 | 29.9 | 0 | 0 | 6672 | 10268 | 4194 |
| Old, Laff and travel captures 30 | 44 | 29.63 | 26.0 | 11 | 171.72 | 9073 | 10745 | 4194 |
| Old, Laff reconnect 30 | 20 | 29.95 | 29.9 | 0 | 0 | 8453 | 12005 | 4194 |
| Old, both connected returns 60 | 42 | 59.27 | 53.9 | 7 | 79.64 | 9073 | 10745 | 4194 |
| Old, four Cogs 60 | 54 | 59.78 | 57.9 | 0 | 0 | 8679 | 8933 | 4194 |
| New, stereo movement 60 | 15 | 59.75 | 58.7 | 0 | 0 | 7334 | 11060 | 4194 |
| Old, eight offline arrivals with captures 60 | 73 | 58.14 | 50.0 | 22 | 189.07 | 7820 | 11069 | 4194 |
| Old, legacy SD and DSP travel 30 | 42 | 29.78 | 28.0 | 8 | 96.27 | 9104 | 10529 | 4194 |
| Old, switch 60 to 30 | 3 | 38.40 | 29.4 | 2 | 76.72 | 6311 | 11018 | 4194 |
| Old, four HQ views and two ramps 30 | 149 | 29.84 | 26.8 | 6 | 158.71 | 6327 | 11026 | 4194 |
| Old, four Cogs 30 | 54 | 29.92 | 29.9 | 0 | 0 | 8776 | 8933 | 4194 |
| New, stereo legacy SD and DSP travel 30 | 42 | 29.79 | 28.0 | 8 | 96.32 | 9574 | 9893 | 4194 |
| Old, loopback character near HQ 30 | 29 | 29.74 | 27.0 | 2 | 142.19 | 7871 | 10194 | 4194 |

The touch toggle in Options & Districts saved 60, survived a relaunch
and later saved 30. The preview 3DSX also toggled with the D-Pad and
returned to 30 by touch. Use `tools/perf_test/frame_report.py` to inspect
the pacing lines in a completed autotest log. They count late frame
intervals, including those spent loading and writing images.

* `only idle,run forward,run + turn right,running jump,walk (B),camera orbit (L),reverse,stride:,stress`
  with `shots off` on Old. The 13 post-startup samples before stress averaged
  59.82 fps, low 59.8 with 0 late in 780 starts. The 8, 16, 32 and 48
  synthetic Toon steps added 720 starts without a miss. The 64-Toon
  developer load reached 1,025 draws and about 53k triangles. It averaged
  30.2 with 89 late in 91 starts, with two more late starts on exit.
  Ordinary peer drawing still has the eight-nearest cap. New with full
  stereo averaged 59.83 after startup, low 59.8 and zero late in 840
  starts in its separate movement script without stress.
* `tools/perf_test/four_cogs.py --movies` verified both attack requests,
  effects, both movie acknowledgements, rewards and exit at each rate.
  At 60 the 53 windows after startup averaged 59.81 fps, low 59.8
  and zero late in 3,180 starts. The 30 fps comparison had zero late
  in 1,590 starts after startup.
* The accelerated Laff loopback fixture saw Sad at -1 and Happy at +1.
  Healing went through 0 to 1 then 27/42, including after defeat on a
  return. Five enter/exit calls covered TTC, 2226, TTC, 2301 and TTC.
  A forced drop at -1 re-registered with a new manager on reconnect.
  Both street returns showed 27/42. No live server or user account was used.
* Both connected returns took 724 ms from cover to playable at 60 with
  no capture. Nine of 2,434 post-startup intervals were late. The largest
  logged hitch was 79.64 ms in the place change. `travel.py --titles`
  confirmed eight arrivals, all four HQ endpoints, touch and D-Pad
  Playground actions and both interior map titles. In Old mode with
  legacy SD files and DSP, nominal 30, both returns took 754 ms. The
  preceding candidate measured 753 and 752 ms. New requested speedup
  and L2 with slider 1.00. Both profiles using the existing SD reported
  mapped DSP memory, ndspInit OK, music and sound effects. Output was
  muted, so there was no listening test.
* Four TTC corner views retained the teal doors. Three top screens were
  pixel identical to the previous build. In the fourth, 207 RGB pixels
  changed, confined to the feet and shadow (x 172 to 225, y 151 to 178).
  Two extra ramp views showed a shadow. A temporary loopback fixture
  generated DistributedMickey at b to b in 2000. Both the meet shot
  facing the HQ and a close pose facing the character showed the same
  grounded shadow. Static shots cannot rule out intermittent flicker.
  Azahar closed after each run and the original settings matched byte
  for byte at the end.

**Needs hardware check.** On a physical Old and New 3DS, check sustained
motion, heat, full-stereo pacing, DSP sound, HOME Close, actual SD latency,
the specific HQ corner flicker and the reported persistent sad state with
the affected account. The emulator cannot establish a guaranteed 60 fps
lock. No binary upload, public release or live deployment.

### 2026-12-12, near textures, HUD and travel pacing

Runtime through d6cad72, atlas recipe dc74a27 and suite 186b2d6. Built with
devkitARM and citro3d 1.7.1. ELF text/data/BSS 2457344/143488/1369452 bytes.
The startup object still emits the GNU stack note warning. The new CIA is
1267348416 bytes with program ID 000400000F7A3D00 and SHA-256
`552c4782c32f32b24c447b4d0bee57e66966e569b178c393eac83541c4c1761e`.
The developer 3DSX has SHA-256
`e238c891ff62591e15f4f7496abed7ac86fc6af54a2796d7779bb9d5a223d0b7`.
Verified the Old 268 MHz / Legacy / 64 MB profile, DSP and VRAM mappings,
New speedup service, TMD and RomFS hashes, and every one of 8362 files
on creation and again when extracting the NCCH for Azahar.

**Host.** All 23 round_host checks and perf_test/run.sh passed with the
new data, including VBlank overruns, worker timeout, prop cancellation,
concurrent timing, file fallbacks, Laff gaps, stereo names, travel and
capture selection. With ASan and UBSan the threaded destination comparison
matched normal loading in 37 zones, including trigger records, collision
counts and 441 cell probes per zone. A separate host test cleared the first byte of
the embedded TTC1 collision magic in a temporary copy of 2000.tz. Normal
and prepared loads both rejected the bad data in eight cycles, each followed
by a successful prepared load of 2200.tz. A fresh sanitizer build paired with
the web client via tests/crossplay-local.mjs on loopback. Dog DNA, movement
both ways, stops, SpeedChat, emotes, animation, travel, return and reconnect
passed. No change to DC files or network code.

**Bakes.** Replayed 23 accepted zones byte for byte, ran all three
test_near_detail.py tests with the complete data and compared against
the previous CIA. 1681 native crops and 149 signs changed in 673 chunks.
The signs went from 922112 to 1958144 texels in existing pages.
80048920 neighboring pixels across four mip levels decoded identically.
The 23 zones kept their combined 447812736 bytes, geometry and draw
budgets. All 37 kept their visibility, trigger, collision and floor
sections. The TTC playground retained its previous HQ door fix.

**Zone tests.** Six format tests passed. All 37 final zones passed the
sanitized loader and floor tests, with 1014 floor samples and 426
malformed files. Retain tests passed. For both device profiles, the
host TTC camera test found zero missing resident chunks in 900 samples
on each of two completion schedules. Peaks were 132 draws and 14984
triangles on Old, 136 and 14999 on New. Plans matched the previous
data for eight views in TTC, Silly Street and Donald's Dock. This does
not rule out missing meshes with slower storage.

**Azahar.** Muted background app, one process per run. FPS columns are
mean and minimum logged windows. Memory is sampled peak regular heap
and minimum free linear and VRAM in KiB. Hitches include screenshot reads
where enabled. Empty cards have no external game data or DSP firmware.
Older cards retain both. Local fixtures only.

| Profile and workload | Samples | FPS | Low | Hitches | Heap | Linear free | VRAM free |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Old, older data, cache trial | 42 | 29.43 | 20.4 | 7 | 7441 | 10529 | 4194 |
| Old, older data, prop trial | 42 | 29.56 | 24.9 | 8 | 7441 | 10529 | 4194 |
| Old, older data, table trial | 42 | 29.72 | 26.6 | 7 | 7441 | 10529 | 4194 |
| Old, older data, travel with DSP | 42 | 29.76 | 27.9 | 8 | 7505 | 10529 | 4194 |
| Old, empty, travel with captures | 42 | 29.60 | 26.0 | 12 | 7474 | 10745 | 4194 |
| Old, empty, TTC and HQ | 44 | 29.87 | 26.9 | 2 | 6043 | 11001 | 4194 |
| New, older data, same views in stereo | 45 | 29.75 | 25.8 | 2 | 6505 | 11139 | 4194 |
| Old, empty, four Cogs and rewards | 54 | 29.91 | 29.9 | 0 | 7175 | 8933 | 4194 |
| Old, developer 3DSX on older data | 43 | 28.63 | 15.4 | 16 | 4634 | 12168 | 4194 |
| Old, empty, HQ entry and exit, travel | 73 | 29.36 | 25.7 | 22 | 6220 | 11069 | 4194 |
| New, older data, travel with DSP in stereo | 42 | 29.78 | 28.0 | 8 | 7973 | 9893 | 4194 |
| Old, empty, Silly Street and Dock views | 70 | 29.71 | 25.0 | 8 | 6247 | 11147 | 4194 |

The first three Old trials used the earlier CIA's game data with new
executables. The first added pacing, HUD layout and a 1536 KiB cache.
The second added prop streaming and building snapshots. The third
prepared destination tables on departure. Their worst travel stalls
were 463.95, 196.55 and 146.43 ms. The finished CIA also prepared raw
collision and cached the building shell. The older-card Old run loaded
1624368 bytes in 542 ms at boot using 1600 KiB of extra regular heap.
The minimum free linear memory and VRAM matched the previous CIA.

Old mode, local travel with DSP and screenshots off, previous CIA
49b2a857 vs this CIA. Times in milliseconds. Playable is measured from
loading cover until the stream is ready. It excludes the teleport movies.

| Route | Previous playable | Current playable | Previous worst cover frame | Current worst cover frame |
| --- | ---: | ---: | ---: | ---: |
| Loopy Lane | 985 | 558 | 498.24 | 96.31 |
| Playground by touch | 1356 | 753 | 555.99 | 62.89 |
| Punchline Place | 621 | 370 | 287.97 | 79.53 |
| Playground by pad | 1354 | 752 | 555.37 | 62.88 |

The previous 43 samples averaged 28.56 fps with a low of 12.0. This
run had no recorded hitches during play or departure. All eight were
on cover or arrival. The empty-card capture run reached playable after
741 ms on both returns. Captures themselves can cause extra hitches.
The development 3DSX used external data and completed both returns
in 971 and 1005 ms. Its results use different scenery.

TTC near and the HQ exterior were byte-identical to the previous top
screen captures on Old and in both eyes on New. The close-up showed a
teal double door with vents. The bottom screen changed at the Laff digits.
New mode requested CPU speedup and L2 and used its longer view distance.
Both online returns completed in full stereo. The Old offline route
also reached all eight expected arrivals with four correct HQ door
endpoints and matching interior map titles. The Old battle fixture ran
both movies, acknowledged the reward and exited to play without a
logged hitch.

These are local emulator and host results. Physical installation, hardware
frame pacing, actual audio, HOME Close during a read, sustained play on
slower storage and live crossplay still need hardware checks.

### 2026-12-12, complete single-install CIA

Built the ARM client at 0fd6455 and used the one-scan packaging changes in
7679a8f. ELF text/data/BSS were 2448272/143476/1367008 bytes. The linker
warning about the GNU stack note in the startup object remains. The CIA is
1267340224 bytes, SHA-256
`49b2a85712badb62f99fdc1e21dce18e9d7f9329d69daec25acea0a31b99c7b0`.
Program ID 000400000F7A3D00 matches the previous CIA. Verified the 268 MHz,
Legacy, 64 MB profile, DSP and VRAM mappings and New 3DS speedup service.

Verified all 8197 data files, 164 boot files and the full-game marker
against the final inputs, including 37 zone and minimap sets, 539 interior
sets, the TTC point file at both runtime paths, updated Toon heads and lashes,
and rental suit textures. Verified TMD, NCCH RomFS and IVFC hashes and
rejected simulated single-bit changes to the superblock and file data.
This checks consistency, not signatures. The staging tests passed, as did
round_host.sh on the packaged data and the worker open and data path tests
under AddressSanitizer and UndefinedBehaviorSanitizer.

Ran the verified NCCH extracted from this CIA in muted, hidden Azahar.
The empty profile had test commands and local connection settings but no
game assets or DSP firmware. It selected silent mode. The older profile
retained its original SD assets and firmware. Every CIA run reported
bundled game data. Memory columns are peak heap and minimum free linear
and VRAM in KiB. FPS values are the mean and low of logged samples.

| Mode and workload | Samples | FPS | Low | Hitches | Heap | Linear free | VRAM free |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Old, empty, TTC and HQ | 44 | 29.84 | 26.9 | 2 | 4443 | 11001 | 4194 |
| New, older data, same views, stereo | 45 | 29.72 | 25.3 | 2 | 4905 | 11139 | 4194 |
| Old, empty, online returns with captures | 44 | 28.26 | 11.0 | 15 | 5787 | 10478 | 4194 |
| Old, empty, two battle rounds | 54 | 29.89 | 29.4 | 0 | 5575 | 8933 | 4194 |
| Old, older data, online returns with DSP | 43 | 28.56 | 12.0 | 13 | 5905 | 10529 | 4194 |

In the Old profile, the top screen at the exterior Toon HQ close-up
matched the detailed reference byte for byte. Both New stereo images
showed teal doors and a readable sign with the older data still on SD.
New requested CPU speedup and L2 with slider 1.00. Both runs with DSP
firmware logged music and SFX playback. Output was muted throughout.

The loopback fixture exercised the touch return from Loopy Lane and
the pad return from Punchline Place, with two completed teleports and
no disconnect or crash on each run. The zone loader reported playable
times of 1309/1342 ms with captures and 1356/1354 ms on the older card
profile without captures. These exclude parts of the teleport sequence.
The separate four-Cog fixture completed two rounds, acknowledged both
movies and the reward, then returned to play.

Compatibility check outside the delivery package, Azahar Old mode:
the rebuilt developer 3DSX selected development mode and completed
both returns on the original SD data. Over 43 samples it averaged
28.41 fps, low 15.0, 16 hitches, peak heap 4352 KiB, minimum linear
free 12168 KiB and minimum VRAM free 4194 KiB. Both playable times
were 1038 ms. This used different assets than the CIA.

These tests used local fixtures. Installation on a real console, physical
frame pacing, audio quality, live crossplay and real storage latency still
need hardware checks.

### 2026-12-12, visual update and legacy SD compatibility

Built CIA and 3DSX at client 238c2b6. The optional TTC pipeline is
c67922a. The CIA retained its legacy 268 MHz, 64 MB profile with DSP
mapping. No source warnings. The startup object still lacks a GNU stack
note. ELF text/data/BSS in bytes were 2447592/143476/1367000.

Azahar Old mode, extracted CIA, identical six poses in TTC. The first
four were ttc_near, ttc_mid, ttc_far and ttc_tree. The final two were
the outside of Toon HQ and a close view of the doors. Each run recorded
99 frame rate samples, averaging 29.76 fps with a low of 26.6 and six
hitch entries. Memory columns show peak heap and minimum free linear
and VRAM in KiB. UI time is the mean of the profiler's UI averages.

| Client and SD | UI ms | Heap | Linear free | VRAM free |
| --- | ---: | ---: | ---: | ---: |
| ce8cc6c with old v2 | 1.10 | 3183 | 14198 | 4194 |
| ce8cc6c with previous v3 TTC | 1.09 | 3833 | 11965 | 4194 |
| 238c2b6 with visual update | 0.46 | 3874 | 11445 | 4194 |

The first run used the regular profile with DSP. The two v3 runs used
a temporary SD copy without DSP firmware, so both ran silent. An initial
custom path attempt was stopped before the comparison because custom
storage was off. All settings restored. Use the two v3 rows for timing.
The Map destination faces now submit 11 quads in place of 328 strips.
The buttons and single-line tags reserve 32 and 1 KiB of linear memory.
The map key and sprite tests passed, as did the existing strip fallback.

The exterior HQ lettering, shutters, brick edges and shop doors were
distinct in the updated captures. On the six equally framed views,
masked grayscale Laplacian variance (near_views.detail) was 1.91,
1.34, 1.58, 1.77, 4.67 and 2.77 times the old v2 capture respectively.
These are local contrast measurements. They do not measure visual quality.
The HQ crop has less high-frequency contrast than the previous v3 bake
but lower reconstruction error relative to its source.

The four tunnel tiles grew from 10752 to 36864 total texels on existing
pages. Source alignment retained the HQ margins. File size stayed
10256128 bytes. Compared with the previous v3 zone, all far meshes,
positions, indices, colors, collision, triggers and draw counts matched.
Of adjacent tiles checked on the six pages, 39 texels differed in RGB
at the last mip due to shared ETC blocks. Alpha and the first three
mips of adjacent tiles matched. Four pipeline tests passed. Door probes,
13 floor samples and 12 malformed cases passed. ASan/UBSan camera sweeps
had zero missing resident chunks over 900 positions per profile and
schedule, both alternating and next-frame reads. Draw/triangle peaks
were 132/14984 Old and 136/14999 New, unchanged from the v3 control.

Compared 86 pairs of old and current Toon parts. Legacy eye, pupil and
open lash slots were recovered without changing the current parts.
Older lashes hide on blink because the closed shape is absent. Legacy
ground flags matched 26 near batches across five playgrounds. Host
animation, transition, memory, battle effects and network suites passed.
All 391 descriptor vectors passed. The local browser and host 3DS client
exchanged movement, stops, dog DNA, SpeedChat, emotes and animation,
then traveled, returned and reconnected. No live shard was involved.

Additional Azahar runs with the new executables. Memory in KiB as above.

| Mode and scenario | Mean fps | Low | Heap | Linear free | VRAM free |
| --- | ---: | ---: | ---: | ---: | ---: |
| Old CIA, online travel with captures | 27.78 | 6.6 | 5169 | 10512 | 4194 |
| New 3DSX, stereo tree and tunnel | 29.67 | 25.3 | 3621 | 11849 | 4194 |
| Old CIA, older SD, run and near view | 29.78 | 26.9 | 2456 | 14168 | 4194 |

On the isolated SD image, Loopy Lane by touch and Punchline Place by
pad both returned online to TTC. The 43 travel samples include four
loads, 20 hitch records and screenshot I/O. The lowest window includes
a 1258 ms covered place change. Arrival was playable after 2345 and
2312 ms respectively. New mode requested speedup and L2, reported
740 draw distance and full Cogs, and captured distinct frames for both
eyes with the slider at 1.00. The 3DSX ran silent. The older SD run
used the extracted CIA and logged DSP music and effects with Azahar
muted. Each of those last two runs logged two hitches.

Repeated the Old mode online route with screenshots off and identical
updated SD data on each extracted CIA. Each produced 43 samples and
completed both returns. One earlier attempt stopped at startup when the
helper could not confirm an inactive emulator. The retry ran hidden.

| Client | Mean fps | Low | Hitches | Heap | Linear free | VRAM free | Return by touch / pad, ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| ce8cc6c | 27.92 | 6.6 | 17 | 5060 | 10482 | 4194 | 2344 / 2311 |
| 238c2b6 | 28.00 | 6.6 | 14 | 5027 | 10512 | 4194 | 2345 / 2312 |

The transition cost is present with either executable on the updated
data. The earlier v2 run took 1023 / 1064 ms on a different SD profile.

Needs hardware check on Old and New for load times, SD throughput,
moving ground and signs, eyelids, stereo comfort, sound, busy maps and
frame pacing. No console or live service verification.

### 2026-12-12, online Playground return and legacy TTC exterior

Built CIA and 3DSX from ce8cc6c. The previous build's fault address and
return address matched a null animation name passed to strcmp during
teleport cover. Reproduced the invalid read on the host under ASan.
The sender test now checks that the covered frame sends nothing and
TeleportOut and TeleportIn still reach the wire. Host network, local
browser crossplay, transition, animation, battle and memory checks passed.

In Azahar Old mode with the older SD data, the extracted CIA connected
to a local fixture. Playground returned from Loopy Lane (2226, touch)
and Punchline Place (2301, pad) to TTC (2000). Both reached teleport
completion with a new online interest. The initial test expected the
Loopy branch ID 2200. The actual tunnel exits into cell 2226. The
corrected checker passed the capture and rejected seven altered logs.
The 43 frame rate samples averaged 28.35 fps with a low of 15.8 across
travel and loading. Hitches remain. DSP music and effects started with
the emulator muted. A second run using the 3DSX and
`tools/perf_test/loopy.py --playground OUT` passed both returns
with zero emulator panics. The 3DSX logged unavailable DSP memory
and ran in silent mode.

Separate Old mode captures showed teal doors at both outside TTC HQ
entrances with the v2 zone. Close textures still look soft. The 49
samples averaged 29.84 fps with a low of 26.8. On the host the runtime
filter removed one opaque batch each from v2 near and the bundled
fallback, and none from v3. Center rays reached textured surfaces
on both doors at each available level of detail. No hardware test.
Check the exact SD version, both entrances, warp, sound and frame
pacing on Old and New hardware.

### 2026-12-12, mixed client and storage checks

Built the CIA and 3DSX from client code 63d3283. The CIA profile check
reported Legacy, 268 MHz, no L2 at startup, 64 MB and DSP access. The ELF
has 2438880 bytes of text, 143476 data and 1366968 BSS. The toolchain
startup object still warns about a missing GNU stack note.

The host network suite passed 391 descriptor vectors. The sibling web
test `node tests/crossplay-local.mjs` used headless Chromium, a loopback
district and the host C++ client. It checked dog DNA, moving positions,
reset, stop, heading, SpeedChat, animation messages, travel from TTC to
Donald's Dock and back, then reconnect using the same Toon. A separate
local run coalesced peer fields into message 121 over 25 ms and passed
the same checks. Older clients paired with the opposite current client
also passed the shorter spawn, movement and disconnect test.

The 37-zone host sweep checked 1014 floor samples and 426 damaged files.
On the same 64 delayed-read TTC schedules as the prior build, 141 of
57600 samples lacked an in-cone mesh, down from 200. See the Old and
New breakdown below. No new emulator, hardware or live server test.
Check real frame pacing, audio and gameplay on both models.

### 2026-12-12, Old playground turn coverage

Host simulation against 08728c9 with staged TTC 2000.tz and mocked 3DS
jobs. The five camera orbits at 2 degrees per frame with one FIFO job
completed every 1 through 16 frames went from 105 to 46 Old frames
missing at least one in-cone mesh out of 14400. New stayed at 49.
Batched completions stayed at 13 Old and 33 New. Across 1522 runs
including reverse turns, alternate speeds, headings, shifted completions
and nearby positions, 69 improved and none had more missing frames.
Read counts, requested bytes and close detail matched in every run.
Slow reads can still expose missing chunks.

The synthetic FIFO order test caught the original ordering. The updated
fence, retain and two-schedule TTC orbit tests passed with ASan and
UBSan. Old and New each passed both 900-frame orbit schedules with zero
misses. The zone translation unit compiled for ARM with warnings as
errors. No emulator or device run here. FPS, heap, linear memory and
VRAM require hardware checks.

### 2026-12-12, merged GPU retirement and loading changes

The host performance suite passed, including street input parity with
capture on and off, and wait plus sync reporting. ASan and UBSan retain
and TTC orbit checks passed on the staged 2000.tz. Old and New each
had 0/900 samples missing a resident chunk, peaking at 132 and 136 draws
and 14984 and 14999 triangles respectively. Seven changed translation
units compiled for ARM. A separate mock with immediate staged reads,
two eyes and delayed frees found no premature frees. That schedule
showed one missing frame in 900 for each profile at (101, -117), also
seen on 74045fc. No emulator or hardware run here. Frame times, heap,
linear memory and VRAM still require hardware measurement.

### 2026-12-12, exterior door landings on 3260780 plus the walk-out change

The host C++17 `ttc_links` test passed under ASan and UBSan on refreshed
and October SD data. An independent host sweep of 564 staged exterior
door triggers and 563 October triggers found floor and no wall push over
0.1 units or trigger overlap at the endpoint with the player's 2.8-unit
capsule. With some streets still on the October data, the previous camera
ray sent 52 exits onto missing floor and Dock HQ door 0 to a floor 14 units below. The refreshed
headings now stay intact. Only Dock HQ door 0 and 1200 blocks 17 and 18
needed a lateral adjustment. October Dock HQ data has duplicate decal
anchors, so both doors share a safe fallback until the points are refreshed.
No live AI, Azahar or console run. Old and New 3DS frame time, heap, linear
memory and VRAM need hardware checks.

### 2026-12-12, far cover integration from 3260780 and 3a759f3

Host C++17 with ASan and UBSan passed the retain cache, autotest capture
parity and [TTC orbit](../qa/oldperf/FLICKER.md) checks. The six zone
unit tests passed, along with the runtime checks for refreshed 2000
and 1000. On 900 orbit samples per profile, Old peaked at 909,576 geometry
bytes, 7,044,096 texture bytes, 132 draws and 14,984 triangles. New peaked
at 925,884 bytes, 7,579,328 bytes, 136 draws and 14,999 triangles.
These are separate maxima from the host planner. The retain and capture
tests and the orbit counts also passed after aligning tracing to the last
eye, checking loader capacity before eviction, and deferring over-budget
reads while an upload or retired mesh still occupies space. No Azahar or console
run of this integration. FPS, heap, linear memory and VRAM need hardware checks.

### 2026-12-12, kart shop door pairing on 1baa048 plus the routing change

The host C++17 `tools/perf_test/ttc_links.cpp` regression failed on 1baa048
when leaving zone 8501. With the fix it passed under ASan and UBSan on
the local SD test copy. Both 8000 and 8501 used indices 1 and 2. Ordinary
single-digit block triggers stayed unindexed. A separate host probe checked
all four walk-out endpoints for floor, wall push and trigger overlap using
the October Speedway and shop collision files. No live AI, Azahar or console
run. Old and New 3DS frame time, heap, linear memory and VRAM need hardware checks.

## How to run the automated pass

1. Create an empty file `sdmc:/3ds/toontown3ds/autotest`. In Azahar that is
   `~/Library/Application Support/Azahar/sdmc/3ds/toontown3ds/autotest`.
2. Boot the `.3dsx` or the installed `.cia`. The script (`source/core/autotest.cpp`)
   drives input for about 40 s.
3. It writes one `stats:` line per second to `log.txt` and dumps render targets as
   `shot_*.bin`.
4. Decode the dumps with:
   ```bash
   .venv/bin/python -I tools/dev/decode_shot.py <path>/shot_*.bin --out-dir /tmp/shots
   ```

## Entries

### 2026-10-23 — Phase 0 skeleton
- **Target:** none.
- **Result:** not built. devkitPro was not installed on the dev machine.

### 2026-10-23 — Phase 1, `.3dsx`
- **Target:** Azahar 2123.3, Old 3DS mode, 1× resolution, Vulkan.
- **Result:** PASS. The full autotest passes, with no panics in the Azahar log.
- **FPS (top):** locked at 29.9–30.0 for the whole run (`C3D_FrameRate(30)`).
- **Memory:**

  | Pool | Measured |
  |---|---|
  | Heap | 133 KB used of 24 MB |
  | Linear | 19.9 MB free of 24 MB (about 4 MB used: models 2.0 MB + cmdbuf 512 KB + citro2d/system) |
  | VRAM | 4.1 MB free |

- **Scene:** TTC terrain, gazebo, 3 mailboxes and the local toon. Base cost is 42
  draws and 1,912 tris.
- **CPU per frame (emulated):**

  | Stress toons | CPU | Draws | Tris |
  |---|---|---|---|
  | 0 | 3.5 ms | | |
  | 8 | 6.0 ms | | |
  | 16 | 8.5 ms | | |
  | 32 | 13.4 ms | 490 | 21.5k |
  | 48 | 18.3 ms | 714 | 31.2k |
  | 64 | 23.3 ms | 938 | 41k |

  That is about 0.30 ms CPU per extra 611-tri, 14-batch toon.
- **Issues:**
  - Fixed: the default 256 KB command buffer overflowed (svcBreak PANIC) at about
    700 draws/frame. The vertex-buffer config is now bound once per model, the
    command buffer is 512 KB, and there is a 90% guard. 64 toons now use 52% of it.
  - Fixed: Debug-tab text re-parsed every frame cost about 2 ms CPU. It is now
    cached and refreshed every 10 frames.
  - Fixed: Map markers drawn with `C2D_DrawCircleSolid` did not appear after the
    3D pass (citro2d proctex path). They are now squares. Also added
    `Renderer::endWorld()` to reset alpha test and depth map before citro2d.
  - Fixed: the Map arrow was too equilateral to read its direction.
  - Expected (Phase 1): no collision. The toon walks through the raised plaza
    (z≈3–4) on a flat z=0 plane.
- **Checks:**
  - Movement speeds match upstream: 20 units/s forward, 10 back, ×0.4 walking with B.
  - Tank turning, L/R orbit, touch tabs, D-pad tabs and the toon colour picker
    (tint uniforms) all verified via logs and render-target dumps.

### 2026-10-23 — Phase 1, `.cia`
- **Target:** Azahar 2123.3, Old 3DS mode.
- **Result:** PASS. It installs with `azahar -i`, boots from NAND, the RomFS loads,
  SD logging works, and the full autotest passes.
- **Fixed in the RSF:** an invalid `AffinityMaskExt` key, a duplicate
  `FileSystemAccess`, `RomFs: RootPath`, and a missing `MemoryType: Application`.
  Without that last one Azahar hit "Unreachable code" in kernel memory setup.

### 2026-10-23 — Phase 1, `.3dsx`
- **Target:** Azahar 2126.2, Old 3DS mode.
- **Result:** PASS. The regression pass after the emulator update ran clean.
- **CPU:** 2.1 ms idle and 8.1 ms at 32 toons (vs 3.5 / 13.4 ms on 2123.3, with the
  same build).

### 2026-10-23 — Phase 2 integration (DNA playground, animation, collision, audio, SpeedChat, ETC1)
- **Target:** Azahar 2126.2, Old 3DS mode, `.3dsx`, run with `tools/dev/azahar_test.sh`.
- **Result:** PASS. The full autotest passes, with no panics.
- **Scene:** the whole TTC playground assembled from DNA (`ttc_sz.ttm`) plus the animated
  local toon:

  | Measure | Value |
  |---|---|
  | Tris / draws | 13.3k tris, 171 draws |
  | Command buffer | 13% |
  | FPS | 29.9 |
  | CPU (emulated) | 3.8 ms |
  | Heap | 452 KB |
  | Linear | 19.0 MB free of 24 MB |

- **Zone file:** `ttc_sz.ttm` is 2.0 MB in linear memory with ETC1/ETC1A4 textures
  (was 3.7 MB at 16 bpp).
- **Animation:** neutral/walk/run/jump-idle/wave morph between per-part 12 fps frames.
  Parts compose correctly in render-target dumps.
- **Collision:** `ttc_sz.ttc` (1226 tris, 76 capsules, 17 triggers, 115 KB heap).
  - Ground follows the terrain: 3.3 on the prop base at spawn, 4.0 on the plaza,
    0 on the grass.
  - Walls stop and slide the toon.
  - The camera pulls in front of walls.
- **64 animated stress toons:** 1067 draws, 52k tris, 69% command buffer, 30 fps,
  18 ms CPU (emulated).
- **Audio:** NDSP OK and the TTC music streams (Azahar needs a placeholder
  `sdmc:/3ds/dspfirm.cdc`; real hardware needs a real dump).
- **Issues:** one sample at 26.9 fps during the reverse step. Possibly a music-stream
  read hitch; watch for it.
- **SpeedChat tab and nametag:** draw correctly. The "Toon" nametag sits over the head.

### 2026-10-23 — Phase 4 (DNA toons, front end, NPCs/treasures, HUD, zone change)
- **Target:** Azahar 2126.2, Old 3DS mode, local Open Toontown server.
- **DNA toons:** 4 bots of different species/gender/size render with their own heads,
  clothing and lashes. Parts stream in on the loader thread at 29.9–30 fps (was 7.8 fps
  with synchronous loads). LOD 250 is used beyond ~45 units.
- **Front end (`autotest_fe`):** a new account → Make-a-Toon (cat girl, colour,
  shirt) → "Brown Cat" created, tutorial skipped, in zone 2000. Every screen was checked
  in the dumps.
- **NPCs:** Fisherman Freddy and two Party Planners at their DNA anchors, with nametags.
- **Treasures:** 5 parsed. The grab request is sent; the AI refuses it at full laff, as
  upstream does.
- **HUD:** laff meter + jellybean jar from the server stats.
- **Zone change:** Gag Shop door → zone 2519 through the quiet zone on the real
  server, and the shop clerks generate. Tested with stand-in interior files; the real
  interiors are pending. Tunnel 2132 resolves, and "not installed" shows a toast.
- **Performance:** 166–171 draws, 13.1–13.3k tris, 30 fps, heap 1.9 MB (incl. a 1 MB
  socket buffer), linear 18 MB free.

### 2026-10-23 — Streets, interiors, all playgrounds, teleport
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **TTC playground from `2000.tz`:** 87–89 draws (was 171 as one model).
- **Silly Street (2100):** in through the tunnel and confirmed by the server as zone
  2132. 41 draws / 5.6k tris at the entrance. The toon walks out of the tunnel mouth
  facing the street.
- **Gag Shop interior (2519, Antigravity bake):** through the door, then back out to the
  playground. Clerk Clara and Clerk Clark stand at their anchors.
- **Teleport (Map tab):** TTC → Donald's Dock → Daisy Gardens → The Brrrgh. Each hood
  loads in about 0.5 s and plays its own music, and the server confirms each zone. The
  Brrrgh runs at 139 draws / 10.3k tris.
- **Caveat:** the host Mac was busy during these runs, so the fps samples are noisy.

### 2026-10-23 — All interiors (Antigravity: 536 buildings)
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **Interior zone formula fixed** to upstream `zone - zone % 100 + 500 + block`
  (`DistributedBuildingAI.getExteriorAndInteriorZoneId`). The exit target is
  `zone - zone % 100 - 500`.
- **Silly Street building 70:** street cell 2154 → zone **2670**. The shopkeeper Dan
  Dribbles generates at his anchor. The way out returns to street 2100, and cell
  tracking then sets the interest to cell 2114 (20 zones).
- **SD data set:** about 147 MB of interiors (536 zones; the 265 legacy aliases are
  not installed).

### 2026-10-23 — All exterior zones from `.tz` v2 (Codex streets2)
- **Target:** Azahar 2126.2, Old 3DS mode, local server. Codex's bake of all 25
  exterior zones with budgeted near/far LOD and DNA sign text.
- **TTC playground (`2000.tz` v2):** 88–90 draws / 10.4k tris. Sign lettering renders
  on the landmark buildings.
- **Gag Shop 2519:** in and back out.
- **Silly Street (cell 2132):** 44 draws / 5.2k tris. Building 70 → interior 2670, and
  back to street 2100.
- **Teleport:** Donald's Dock (`1000.tz`) at 79 draws / 13.7k tris, then Daisy Gardens
  and The Brrrgh load. No PANIC, and no command-buffer guard hits.
- **Known issue (fixed below):** zone loads ran on the main thread, about 0.4–1.5 s
  (2100.tz took 1.46 s). During a load the fps dropped to 6–18 for about a second.

### 2026-10-23 — Asynchronous chunk streaming
- **What changed.** `Zone` reads chunks on a loader thread (core 0, priority 0x31) into
  staging models, and the main thread swaps them in. A chunk changing LOD keeps drawing
  its old LOD until the new one arrives. Per-index validation moved from an SD scan at
  load time into `Model::loadFrom`, in memory.
- **Header load (parse + validation):**
  - 2000.tz: 535 → 90 ms
  - 2100.tz: 1.46 s → 0.25 s
  - 1000.tz, 5000.tz, 3000.tz: 127–145 ms
- **Arrival.** `Place::finishLoading` blocks until the first visible set is resident,
  which takes 0.36–0.80 s. Arrivals have no pop-in, and the whole transition is 0.4–0.9 s.
- **Walking.** Running across TTC holds 29–30 fps; before, it dipped to 20–23 fps while
  chunks streamed. Zone changes still drop the fps for about one second.

### 2026-10-23 — Classic characters (Antigravity chars bake)
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **TTC:** the AI generates DistributedMickey (class 67) with `setWalk a->b`. Mickey
  loads in 0.18 s (`mickey_800` plus neutral and walk clips) and walks his graph. The
  "meet mickey" autotest shot shows him animated, with his nametag and drop shadow.
  The playground holds 29.9 fps at 101 draws / 13.3k tris.
- **Other playgrounds:** Daisy (DG, class 72, 17-node graph) and Pluto (BR, class 81)
  spawn and walk. Donald at the wheel (DD, class 80) is received but hidden, because
  the boat it rides is not implemented.
- No PANIC.

### 2026-10-24 — Zone transition fades
- **What changed.** Every zone change (door, tunnel, teleport) now fades the top screen
  to black over 0.4 s. For a door or tunnel, the toon keeps walking forward during the
  fade. The zone loads behind a fully black frame, then the screen fades back in.
- **Azahar, Old 3DS mode:** all 9 zone changes of the autotest succeed:
  - TTC ↔ Gag Shop
  - TTC → Silly Street → building 70 and back
  - teleports to DD, DG and BR
- No PANIC.

### 2026-10-24 — Street cogs: path search and net parse (host only, no Azahar)
- **Target:** PC (clang++, macOS arm64), not a 3DS build: `tools/suit_test/run.sh` and the
  `tools/nettest` single-client scenario. `make -j4` also builds with zero warnings in `source/`.
- **suit_path vs libtoontown:** 17 streets, 6,800 random queries (5,329 with a path). All
  paths, all 452,391 legs and 1.3 M walk positions match `panda3d.toontown`
  (`DNAStorage.getSuitPath`, `SuitLegList`); 0 failures. 0.65 s total on the PC.
- **nettest:** descriptor vectors 621 checked, 0 failed (includes DistributedSuit/Planner).
  A fake-server planner plus Flunky generate and update in the client; the events carry
  the right fields. `tools/nettest/build.sh` did not link (`toon_dna.cpp` missing); fixed.
- **Not tested:** cogs on screen (Azahar), frame cost, SD load, hardware. The runtime
  (`world/suits.*`) is untested beyond compiling.

### 2026-10-24 — Boat, minimaps, Gags tab, stairs, street cogs, chatter merge
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **Boat (DD).** The AI's DistributedBoat state cycles, and the ship sails `dd-e-w` /
  `dd-w-e` with Donald at the wheel aboard. The static boat was removed from `1000.tz`.
  The "see boat" shot shows it. Riding the deck is not yet implemented.
- **Minimaps.** All 25 `.tmap` files load (256×256 ETC1). The TTC, DD, DG and BR Map
  tab shots show the baked image with the player arrow.
- **Gags tab.** Shows the server inventory for a new toon (Cupcake 1, Squirting
  Flower 1, 2/20 gags) and experience toward the next level.
- **Stairs.** Running down the steps from the TTC spawn (z 3.3 → 0) no longer switches
  to the jump/fall clip; only a real jump does.
- **Street cogs (Silly Street).** The AI generates cogs, the suit planner names street
  2100, and paths are rebuilt (e.g. 204 legs). Placeholder boxes walk about 4.8 u/s
  along the street with "Short Change Level 1" nametags. 29.9 fps.
- **Chatter merge.** The host test passes. In-game chatter has not been seen yet: the
  AI's chatter timer did not fire during the run.
- No PANIC.

### 2026-10-24 — Fishing, sounds, profiler, shop, boat riding (wave 2 merges)
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **Fishing (TTC pond).** The toon walks onto a fishing spot (`.pts` anchor), sits, and
  the rod appears with the fishing panel. A cast at 78 % power lands the bob 21.8 units
  out, and a bite catches a Five Star Fish (57 oz, practice mode). B leaves the spot.
  Stock Open Toontown generates the pond but no DistributedFishingSpot, so the catch is
  rolled locally with FishGlobals' rules and nothing is credited. 29.9 fps.
- **Gag Shop clerk.** Touching Clerk Clara sends avatarEnter. The AI answers setMovie
  mode 3 (NO_MONEY) for a toon with 0 jellybeans, which is correct, so the purchase
  panel was not exercised.
- **Profiler.** At the fishing spot the main thread is busy for 3.2 ms of the 33.4 ms
  frame, of which zone drawing is 1.2 ms.
- **Sounds.** Music and ambience load per place. Door, teleport and chat sounds are
  wired in but have not been listened to (the emulator runs muted).
- **Boat.** The boat model and deck load asynchronously ("boat: model ready"). The
  autotest's deck drop missed (it landed in the water), so boarding is still untested.
- No PANIC.

### 2026-10-24 — First street battle against the stock AI
- **Target:** Azahar 2126.2, Old 3DS mode, local server, Silly Street.
- **Battle flow, all against the real AI:**
  - The toon bumps a walking Cold Caller (level 3), and requestBattle → DistributedBattle
    generates at the battle cell (−190, −220).
  - FaceOff, then faceOffDone, then WaitForInput.
  - Our requestAttack: Cupcake (throw L0), then Squirting Flower (squirt L0). Each
    PlayMovie (5.2 s) is followed by movieDone.
  - Out of gags, the toon passes (track 98) for 4 rounds while the cog attacks.
  - The toon reaches 0 laff: setState Resume, the battle object goes away, and the toon
    goes sad and teleports back to the TTC playground. This is the correct outcome for a
    15-laff toon against a level-3 cog.
- **Display.** The bottom panel shows the cog (name, level, HP bar), the gag grid with
  counts, and Pass/Run. Damage numbers pop over the fighters (−6 on the toon).
- **Performance.** 29.9 fps throughout; the main thread is busy for 3.0–3.1 ms of the
  33.4 ms frame.
- **Not yet:**
  - real cog models and animations: placeholder boxes until Codex's bake lands
  - a reward screen: we lost this fight
  - multi-toon battles and joining someone else's fight
- No PANIC.

### 2026-10-24 — Trolley and the Catching game, end to end
- **Target:** Azahar 2126.2, Old 3DS mode, local server started with
  `AI_MINIGAME_ID=8 tools/server/start.sh` (forces Catch).
- **Flow, all against the stock AI:**
  - The toon walks into the TTC trolley sphere, sends requestBoard, and gets fillSlot
    (seat 0). The countdown shows as a toast.
  - setMinigameZone(61000, 8), then setParent(hidden) and changeZone(61000).
  - DistributedCatchGame (class 131) generates. We send setAvatarJoined, show the rules
    for 4 s, then send setAvatarReady.
  - setGameStart. The schedule is 24 drops, 18 of them apples, identical to upstream
    (host-tested in `tools/catch_test`).
  - With the autotest steering, the toon catches 18 of 18 (claimCatch each) and then
    sends reportDone.
  - setGameExit, then setAvatarExited.
  - PurchaseManager (class 176) pays 13 jellybeans. We send requestExit, the AI answers
    setPurchaseExit, and we send setInventory(done=1).
  - changeZone(2000) teleports us back to the playground, and the jar shows 13.
- **Rendering.** The treehouse stage draws at 1,870 tris with the fruit models;
  29.9 fps.
- **Not yet:**
  - other minigames: aborted at once, which pays 1–7 beans
  - the trolley car does not drive (static in the zone bake)
  - sit/eat animations
  - cogs walking on the catch stage
  - the gag purchase screen
- No PANIC.

### 2026-10-24 — Cog HQ courtyards (Antigravity coghq bake)
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **Autotest teleports into all four courtyards**, each confirmed by the server:
  - Sellbot HQ 11000
  - Cashbot HQ 12000
  - Lawbot HQ 13000
  - Bossbot HQ 10000

  Each loads in 0.18–0.37 s (`.tz` v2, 25–147 chunks) and holds 29.9 fps at 41–44
  draws / 3.7–4.1k tris.
- **Known issues:**
  - Cashbot HQ shows horizontal line artefacts near the drop point (−48 z). It looks
    like a thin far-LOD sliver; needs a look at the bake.
  - The Sellbot drop point faces a wall.
  - The street → HQ tunnels (5300, 9200, 3300) and the HQ doors (`cogdoor_*`) are wired
    in `place.cpp` but not driven by the autotest yet.
- No PANIC.

### 2026-10-24 — ToonTasks from an HQ Officer
- **Target:** Azahar 2126.2, Old 3DS mode, local server.
- **Flow:**
  1. Teleport into TTC Toon HQ (2520), where 4 HQ Officers generate at their desk
     anchors.
  2. Walking into one sends avatarEnter.
  3. The AI answers setMovie ASSIGN (mode 4: quest, reward, toNpc), and the dialog
     pages show on the bottom screen and in the officer's balloon.
  4. Done sends setMovieDone, and the AI clears.
  5. setQuests arrives, and the Toon tab lists the task: "WANTED — a Flunky".
- **Progress text.** The progress counter text is not shown yet for this quest type.
- **Autotest.** It can now start mid-script: `AUTOTEST_FROM="toon hq" tools/dev/azahar_test.sh ...`.
- No PANIC.

### 2026-10-24 — Gag purchase, a won battle, riding the boat
- **Target:** Azahar 2126.2, Old 3DS mode, local server. Each case was started part-way
  with `AUTOTEST_FROM`.
- **Gag Shop.**
  1. Clerk Clara answers avatarEnter with setMovie START.
  2. The panel opens with 26 beans and 0/20 gags.
  3. We buy 12 (6 Cupcakes, 6 Squirting Flowers), and Done sends setInventory(done=1).
  4. The AI completes it (mode 2): 14 beans left, and the inventory is resent.
- **Battle won.**
  1. On Silly Street, the toon bumps a level-1 Short Change.
  2. Two Cupcake throws defeat it, followed by Reward, rewardDone and Resume.
  3. The cog HP bar now drops with each hit, because the AI only resends setHP after
     the battle.
- **Boat.**
  - The toon dropped mid-deck boards: `onPlatform` is set, and the toon is carried along
    the dd-w-e path while its heading turns (60 → 30° over 3 s).
  - The earlier failure was the autotest drop point: the deck floor spans boat-local
    y 2..18, not the origin.
- No PANIC.

### 2026-10-24 — Whispers with the PC bot
- **Setup.** `tools/server/smoke_test.py --whisper 100` whispers phrase 100 to every toon in
  view every 5 s.
- **Received.** The 3DS client receives every whisper (`net: whisper 100 from 100000039`)
  and turns it into a top-screen toast.
- **Sending.** The Chat tab header's "To:" button cycles through the toons in view; a
  SpeedChat pick then goes as setWhisperSCFrom to that toon only, with no public balloon.
  Sending was not exercised by the autotest.

### 2026-10-24 — All implemented minigames, real Cogs, tailor, toon battle clips
- **Target:** Azahar 2126.2, Old 3DS mode (muted from now on), local server with
  `AI_MINIGAME_ID=<id>`. Every game was reached by riding the TTC trolley, and none
  crashed. Beans are the PurchaseManager payout.

  | Game (id) | Result |
  |---|---|
  | Cannon (2) | Autoplay fired at (rot −5.6°, ang 68.8°) and hit the tower: **22 beans**. |
  | Tug of War (7) | The cog fell in the water: **16 beans**. Fixed: `reportPlayerReady` was sent before setGameStart, so the AI never sent Go and paid 1. |
  | Ring (5) | 16/16 rings: **21 beans**. |
  | Maze (6) | 3 beans. Autoplay does not steer, so this matches the treasures picked up. |
  | Match Minnie (11) | **8 beans**. Fixed: an invalid `bonusGlowCard` sent the stock AI into a crashing `logSuspicious` path, and the client never sent reportDone on the timer. |
  | Diving (9) | **15 beans** (one chest recovered). |
  | Jungle Vines (12) | 1 bean. Fixed: `setNewVine` sent our money as the avId. Autoplay still never catches a vine, so the result is unchanged. |
- **Real Cogs.** Bodies, heads, department suits and hand tints draw on Silly Street
  (Pencil Pusher walking) and in the 'cog showcase' step.
- **Toon battle clips.** throw, pushbutton, cringe and victory play on the local toon.
- **Tailor (2521).** Tammy the Tailor opens the Clothing Store panel; Done sends
  finished=2.
- **Stock AI bug.** If a client disconnects with a tailor session open, the AI dies
  (`DistributedNPCTailorAI.__handleUnexpectedExit` TypeError). The autotest now always
  cancels before it ends.
- **Full regression.** All 55 steps passed with Cog buildings, the factory and the
  mint/office merged.

### 2026-10-24 — Elevators into Cog HQ facilities; AI dev test mode
- **Dev test mode.** `AI_DEV=1 tools/server/start.sh` uses `tools/server/ai_dev.py`, which
  patches the stock AI in memory and leaves `ref/` untouched:
  - relaxes ToontownAccessAI and the elevator laff and Cog suit checks
  - tops player toons up to 60 laff and 40 beans
- **Factory boarding.** In Sellbot factory exterior 11200, the toon steps onto elevator 0
  (`elevator_origin_0`, from the new `tools/pipeline/coghq_elevators.py` anchors). Then:
  1. requestBoard is accepted.
  2. setFactoryInteriorZone(61000) arrives, and the client sends setParent(hidden) and
     changeZone(61000).
  3. The AI creates the factory (DistributedFactoryAI, factory 11500), and the client
    loads `factory.ttm` and the entity models.
- **Status (honest):** the factory, Cog interior and mint/office runtimes are thin stubs.
  - The toon is not placed at the entrance, and there is no factory collision.
  - Entities are drawn static.
  - Inside, the camera still shows the HQ.
  - Cog building elevators now hand off when their doors close with us aboard (the
    interior zone from the building block), but that path has not been exercised.

### 2026-10-24 — Estates: client merged, server side missing
- **Server side missing.** Copilot's estate client is merged, but stock Open Toontown
  never generates an EstateManager. `toontown/estate/EstateManagerAI.py`,
  `DistributedEstateAI.py` and `DistributedHouseAI.py` are empty 5-line classes.
- **Home button.** Map → Home now says "Estates aren't available on this server". The
  estate, house, closet and pet code is unexercised until a server implements estates.
- **Assets.** The estate models were baked without textures; this needs a rebake.

### Not yet tested
- Real hardware (Old or New 3DS).
- Stereo 3D toggle. Code path exists; untested in emulator.
- New 3DS mode and the C-stick.
- Sleep/HOME-menu resume.


### 2026-10-24 — animrt: streamed Toon clips and runtime feature hooks (host/build only)

- **Target/build:** branch `animrt`, devkitARM 3DSX build with
  `DEVKITPRO=$HOME/devkitpro DEVKITARM=$HOME/devkitpro/devkitARM make -j4`.
  Zero warnings in source; toolchain crtn.o emits its GNU-stack linker warning.
  No Azahar or hardware run, per task instructions. FPS, device heap/linear/VRAM
  and frame timings are **not measured**.
- **ASan/UBSan:** new `tools/anim_test/run.py` passes playback reverse/subrange/
  hold/restart/seek, source-loop periods, timestamp wrap and all 25 emote mappings.
  Real Anim/ToonCache with host GPU/model stubs passes synchronized attachment/
  vertex samples, shared frame pairs, generation cancellation, sparse fallback,
  malformed/truncated TTA rejection, GPU-safe reuse, no streaming linear allocations
  and cap admission. Synthetic peak **4,000,128 bytes**, hard cap **4,194,304**;
  fixed active/staging pool **589,824**, stream attachments **6,912** heap bytes,
  neutral attachments up to **4,608**, loader stack **32,768** regular-heap bytes.
  These are cache bounds and host allocation observations, not device measurements.
- **Network:** 391 descriptor vectors; single client, two clients and reconnect all
  pass, including emote access/send/receive, invalid IDs, delayed timestamp bounds,
  duplicate input and clear sentinel. DC hash stays **547155168**.
- **Existing conformance:** Catch (398 drops/110 suit walks), Cannon (150 shots),
  Tug (288 forces), Ring (18 patterns), Maze (100 collisions), Diving (150 frames),
  Pairing (6 seeds), Vine (20 swings/40 jumps), fishing, Toon DNA (20,000 random
  cases and 19,584 creation builds), shop (20,000), tailor, classic characters,
  projection (405 points), zone format units (5), and terrain + assembled TTC
  collision all pass. Collision reference work was redirected through this
  worktree's `ref/ref/resources`; Python used `-I -B` for shared imports.
- **Generation:** clip/timing and SpeedChat tables regenerate byte-identically;
  dcgen output also matches byte-for-byte. Source audit checks 653 BAM headers,
  including 10 sparse Bow/Curtsy combinations.
- **Unavailable suites:** full suit-path tests need the missing server Panda fork
  (`panda3d.toontown`); full zone-integrity tests need the external baked TZ set.
  Zone format units and the pure Catch suit-walk schedule comparison did run.
- **Runtime handoff:** see `docs/design/toon_anims.md`, final implemented-runtime
  section and six-step Azahar checklist. Install the full anims SD Toon set;
  verify 30 fps/<=6 ms animation, <=4 MiB Toon cache and <=24 MiB total linear,
  local + eight remotes, all emotes and sparse parts, fishing/trolley/minigames,
  teleport and battle clips. Precise new hand props, facial assets and teleport
  hole/clipping choreography remain separate asset work and are not claimed tested.

## 2026-10-24 — merges (animrt, racing, golf, battlefx, shtiker) and the Sellbot factory as a real level

Azahar, Old 3DS mode, muted, against the local stock server (`AI_DEV=1`). Builds at main
`c7ecc22`…`HEAD` (this entry), zero warnings in `source/`.

- **15 fps regression (animrt) fixed.** `ToonCache::pump()` called `C3D_FrameSync()` at the
  loop top, a second vsync wait per frame next to `C3D_FrameBegin(SYNCDRAW)`: 15.0 fps with
  29 ms in the "audio" lap. pump now runs right after FrameBegin (which already fenced the
  previous GPU frame): 29.9 fps in TTC; 26–30 fps during emote/clip shots (the dips are the
  ~100 ms shot dumps). Racing's own build held 29.9 fps.
- **Emotes (animrt):** autotest `emote: 0 wave`, `6 dance`, `13 bow`, `12 belly flop`,
  `9 applause` all play (dev AI grants the 25 emotes); screenshots show each pose.
- **Battle FX (battlefx):** in a Silly Street fight (0.25 s shot series) the tart sits in
  the toon's right hand (JNT `def_joint_right_hold` on the drawn torso) and lands on the
  Cog's chest with the purple tart splat during the pie-small react. The Cog-death burst is
  now upstream's `explosion.bam` (0.4, eye billboard, 0.6 s) instead of a screen-filling
  kapow. Effects are small at the current fixed battle camera (MovieCamera port pending,
  Antigravity task `battlecam`).
- **Golf (golf):** Acorn Acres loads; the `golf: board` helper did not seat the toon in a
  kart on the stock server (no golf log lines) — open; to re-test with the golf author's
  checklist (`docs/design/golf.md`).
- **Sellbot factory (`world/level.*`, bake_level.py):**
  - Interior is SelbotLegFactory as 94 zone chunks (worst visible set 10,065 tris / 84
    draws / 748 KB textures); entrance placement (20.7, 21.2, 3.7) matches
    FactoryLevelMgr's first InterestingLocation (20, 21, 0).
  - Visibility interest follows the zone underfoot (4–6 zones); the entrance door
    (CogDoorHandShake, DistributedDoorEntity) opens on contact, blocks while closed, and its
    VisibilityExtender shows the Lobby; the Lobby desk collision stops the toon as upstream.
  - Lobby Cold Callers / Mover & Shaker / Name Dropper generate as DistributedFactorySuit,
    walk their GoonPathData paths and are drawn as real Cogs. Touching one sent
    `DistributedFactorySuit.requestBattle`; the level battle generated on its spec battle
    cell (20.8, 157.4) with all three cell cogs joining (faceoff taunt "Hold it, Toon!").
    With the dev gag pouch the toon won (Reward → Resume, stays in the factory); dead cogs
    vanish (a stale nametag fixed afterwards: cogs in a battle are left to world/battle.*).
  - The entrance-hall button (CogDoor_Button) is a floor the toon stands on; stepping on it
    sends requestInteract and the AI's "playing" state sinks it and turns it green.
  - 26.9–29.9 fps inside, heap 2.9–3.9 MB, linear free 17.9 MB.
  - Not yet: stompers, lifts, barrels, goons, crates, gears/conveyor/paint mixers, the
    foreman and the factory end; mint / DA office / country-club rooms on the same runtime.

## 2026-10-24 — Sellbot factory, every entity and the end (world/level.*)

Azahar Old 3DS, muted, stock server with `AI_DEV=1` (plus `AI_DEV_STRONG=1` and
`AI_DEV_WEAK_COGS=1` for the foreman run). `AUTOTEST_ONLY="go factory,factory: …"`.

- **Buttons:** stand on the entrance-hall button → `requestInteract` → it sinks and turns
  green (AI "playing").
- **Stompers (zone 17):** the motions run from the level start; standing beside 20001
  squishes for 3 laff per stomp (`setOuch`), with Toon.enterSquish and a 4 s stun.
- **Lift 10041:** rides 43.8 → 208.8 with the toon within ~1 unit of the floor;
  `setAvatarEnter`/`Leave` once each way (hysteresis).
- **Barrels (warehouse):** `requestGrab` → `setGrab` by us → the barrel greys (the AI adds
  the gags).
- **Gears (lava room):** standing on a vertical gear's rim (z 66.6).
- **Paint mixer:** carried.
- **Conveyor:** carried at exactly 2 units/s.
- **Goons:** a catwalk goon's radar zaps for 7 laff (beam flashes red); dropping onto a goon's
  head stuns it (collapse pose), on entering only.
- **The end:** walking into the foreman's cell (skelecog Head Hunter level 9, now drawn as a
  robot body with its tie) starts the cell battle; it ends in `FactoryReward` (now mapped to
  Reward, like Building/Mint/Stage/CountryClubReward), `setDefeated` arrives, and the toon
  teleports to the Sellbot HQ courtyard 11000 (FactoryInterior.handleFactoryWinEvent).
  Without weak cogs a lone dev toon (137 laff, level-5 gags) lost to the foreman group,
  which is a four-toon fight upstream: sad → courtyard, also as upstream.
- **Performance:** 26–30 fps throughout (the dips are the 1 s / 0.25 s screenshot series),
  heap 3.9 MB, linear free 14–18 MB.
- **Autotest:** helpers now trigger on a step's first frame (`stepBegan`) instead of
  `stepTime() < 0.05`, which a screenshot stall could skip.
- **Still open in the factory:** crates and grids, crusher cells, cut scene, ambient sounds,
  the foreman-confronted message.

## 2026-10-24 — Cashbot mint floors (multi-room levels, world/level.*)

Azahar Old 3DS, muted, stock server with `AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1`
(weak Cogs now also revive with 1 HP). `AUTOTEST_ONLY="go mint,mint: …"`: board the Coin Mint
elevator in the Cashbot HQ courtyard (`elevator_origin_1`).

- **Floors load from the layout bake.** Floors 0 (7 rooms), 10 (9), 14 (10) and 17 (11 rooms,
  21 pieces, 20 door frames) came up. The server's room ids matched the baked `MintLayout`
  every time, the toon spawned on room 0's entrance point, and one interest went out
  (`[2, mint zone, every room's zone]`).
- **Walk (floor 10).** The toon was teleported through all 17 pieces in order. Each room and
  hallway was detected from its floor (`toonEnterRoom`) and the ±1 / ±2 window followed.
  Hallways, door frames and the next room line up, as the bake predicted.
- **Battles.** Mint skelecogs (level 11–12) on their battle cells, `MintReward`.
- **The end (floor 17).** The supervisor's cell battle ends in `MintReward`; `setDefeated`
  sends the toon back to Cashbot HQ 12000 (`handleMintWinEvent`). Leaving the facility
  now works even when the target is the HQ still loaded underneath it.
- **Going sad.** Without weak revives a lone toon lost to the supervisor's group (four
  toons upstream). It was teleported to Donald's Dreamland 9000, which is
  `getSafeZoneId(defaultZone)` as upstream (the AI sets `defaultZone` to Cashbot HQ). This
  replaced our old "current hood" rule, which left a sad toon inside the facility.
- **Performance.** Worst view 5,055 tris / 87 draws (floor 10). 26.7 fps mean over the
  walk with a screenshot every second; the 109 ms `dplace` maxima are the shot dumps (the
  factory runs show the same). Heap 4.1 MB, linear free 10.5–15 MB.
- **Not yet run.** DA office (stage) and country-club floors: they are baked and load
  through the same code, but entering them (Lawbot lobby elevators, Bossbot golf karts)
  is untested.

## 2026-10-24 — DA offices and country clubs (same floor runtime)

Azahar Old 3DS, `AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1` (strong toons now get every
gag track; autoplay picks sound against groups).

- **DA office.** The DA Office A elevator (13200, `elevator_origin_0`) leads to
  `stage_13300_2_0` (5 rooms). All 9 pieces were walked and detected.
- **Floor elevator.** The guard battle was won in one sound round, then `requestBoard`
  and a seat (`fillSlot`, seat 0). A sad toon is refused (reason 2, min laff), as upstream.
  The ride to the next floor (`setStageZone`, now carried by `FacilityNextFloor` because the
  AI deletes the old stage at once) is **not yet seen in Azahar**.
- **Country club.** A Bossbot golf kart (`DistributedCogKart.setPosHpr`) boards to
  `club_10600_3_0` (5 rooms). All 9 pieces were walked and detected, after piece detection
  switched to the floor nearest the feet (tunnel floors reach into rooms).

### 2026-10-24 — bosses2 VP implementation (runtime 8b972d6)

- **Platform/build:** macOS host ASan/UBSan and devkitARM Old-3DS-target build.
  `DEVKITPRO=$HOME/devkitpro DEVKITARM=$HOME/devkitpro/devkitARM make -j4` passed,
  zero compiler warnings in source. The toolchain still emits its crtn.o
  `.note.GNU-stack` linker warning. ELF text/data/bss: 1,237,800 / 44,116 /
  235,200 bytes; combined 1,517,116, below the 4 MiB code/static cap.
- **Boss host tests:** `sh tools/boss_test/run.sh` passed. 87 independent Panda DC
  vectors, nested barrier lists, eight-toon membership, truncated/oversized field
  rejection, damage recovery, swept pie collision/flight, phase/barrier policy and
  cage ending. The recording transport exercises the actual Client's exact
  hitBoss(1), clsend senders, membership/phase denial, healing, pie-stock handling,
  BattleFinal reserve barrier, round placement and static-lobby reconnect.
- **Existing regressions:** network unit (391 descriptor vectors), single client,
  two clients and disconnect/reconnect passed. All 27 suites recorded by
  `tools/boss_test/regressions.py` passed: 17 minigame suites, battle FX, book,
  fishing, animation/cache, zone format, shop, Cog buildings, tailor, classic
  character and ToonDNA. DNA: 46,106 netstrings and 19,584 Make-A-Toon builds.
  The animation harness was updated to model FrameBegin's documented GPU fence
  before pump; protected runtime cache/avatar code is unchanged. Its peak was
  4,000,128 bytes, within the 4 MiB shared cache budget.
- **Extra host checks:** projection 405 grid points, zero failures. Terrain
  collision: 400 Panda floor queries, 200 camera segments, 300 random walks /
  90,000 frames; zero mismatches/tunnels/penetrations outside tolerance. ASan/UBSan
  passed. Scratch/reference files stayed under this worktree's sdmc-out.
- **VP assets:** 12 models, 96 clips, four collision files, three metadata files;
  all 115 outputs and the manifest byte-identical across two complete processes.
  Weighted skinning is checked against Panda within 0.001 units. Decoded-asset
  offscreen preview inspected: VP body/torso/head/treads assemble correctly.
  `asset_check.py` passed magic/version/vertex-order, animation variation,
  metadata/count/hash and aggregate-budget checks.
- **Asset budget:** geometry + active/pending largest clip sets 5,409,224 bytes
  (6 MiB cap); textures 364,000 bytes (8 MiB cap); combined 5,773,224 linear bytes,
  excluding existing shared actor/UI/audio pools. Collision heap incl. stamps
  31,568; clip attachment pair <=13,824 heap bytes. Unique models: 2,588 triangles,
  42 batches. SD disk set 26,098,096 bytes. See design/boss_assets.json for hashes
  and per-model/per-clip costs.
- **FPS / full-app heap-linear-VRAM / GPU timing:** N/A on the host. Azahar and
  hardware were deliberately not run. No live stock-server boss victory is
  claimed tested. Approximate combat hit volumes, condensed cinematics, normal
  toon costumes and local-only cosmetic pie flight are documented limitations.
  Old 3DS Azahar entry/round/pie/reward/return, production suit/merit requirements,
  multiplayer behavior, SD failure/reconnect and peak draw/memory checks remain
  required; use the exact checklist in design/bosses.md before claiming gameplay
  verification.
- **Local evidence:** sdmc-out/bosses2/{build,host,nettests,determinism,asset_check}.log,
  regressions/results.json, collision/test.log, projection.log, vp_preview.png.


### 2026-10-24 — bosses3 Cashbot CFO (runtime 9a6fc86)

- **Platform:** macOS host tests and devkitARM cross-build only. Azahar, hardware,
  a live CFO server session and a live victory were deliberately not run. FPS,
  animation CPU time, whole-app heap/linear/VRAM and command-buffer peaks are
  unmeasured; do not treat these checks as gameplay/performance validation.
- **Build:** the required DEVKITPRO/DEVKITARM `make -j4` passed, with zero warnings
  in source/. The existing devkitARM crtn.o GNU-stack linker warning remains.
  ELF text 1,342,384, data 51,444, BSS 333,744; sum **1,727,572 bytes** (<4 MiB).
- **Boss host suite:** Panda supplies 148 independent required/RAM/custom wire
  vectors. Pure decoders pass every truncated prefix transactionally. Tests cover
  crane bounds/physics, normalized impact, goon radar/head contact and damage
  parsing. Real Client tests pass exact cable/impact payloads, ownership/phase/
  membership rejection, full required+OTHER child generation and truncated
  regeneration, smoothing reset, helmet ownership, one-shot reward confirmation,
  battle orientation, child leaving and static CFO-lobby reconnect. ASan/UBSan
  and -Wall/-Wextra/-Werror are enabled.
- **Baked collision:** ASan/UBSan host reader passes all 13 stock CFO teleport,
  Cog-round and crane-round positions. First vault ground is -0.0015, second
  vault ground 0.0126 (expected zero, tolerance .25). Collision heap **12,348**.
- **Network:** tools/nettest/run_tests.sh passed on local port 7398: 391 independent
  descriptor vectors, single-client login/zone/heartbeat, two-client visibility,
  and disconnect/reconnect. No EJECT or test failure.
- **Existing regressions:** all 29 suites in tools/boss_test/regressions.py passed:
  17 minigames, battle FX/camera, book, fishing, animation streaming/playback,
  facility runtime, Toon DNA, zone unit tests, shop, Cog building, tailor and
  classic characters. Separate racing and estate contracts passed (estate's
  hardcoded reference path was redirected in memory to this worktree's ref/ref).
  Projection passed 405 grid points with zero failures.
- **Assets:** two independent complete CFO bakes produced byte-identical manifests
  and all **115** referenced outputs (16 models, 96 clips, collision, anchor and
  Resistance NPC DNA). Re-baking VP with the shared code preserved all **115**
  original hashes in docs/design/boss_assets.json. Header/hash/animation-variation
  validators pass for both bosses. The first QA pass caught a tread-prefix/report
  refactor error; corrected before these final reproducibility checks.
- **Budget:** new model geometry **194,132**, largest four-part clip **2,004,480**,
  model+active/pending clips+1.75 MiB goon reserve **6,038,100** (<6,291,456),
  new textures **658,688**, including goon texture allowance **789,760** (<8 MiB).
  Attachment records add at most 13,824 regular-heap bytes for the clip pair.
  SD set **20,207,009** bytes. Unique model inventory: 4,918 tris / 80 batches;
  actual instanced frame costs still require Azahar/hardware measurement.
- **Reused assets:** no goons were rebaked. The ignored existing facility goon
  files are not present in this worktree. Install the existing level/props model,
  walk/collapse/recovery clips and cone with the main data set; runtime validates
  actual headers and enforces a 1.5 MiB aggregate goon-clip cap before use.
- **Visual QA:** decoded TTM/TTA actor and arena offscreen previews inspected.
  Correct part attachments and a visible floor/vault environment. The preview's
  detached-camera issue was fixed before inspecting the arena. These are Panda
  decode previews, not screenshots of the 3DS renderer.
- **Required next validation:** docs/design/bosses.md has exact dev flags, assets,
  controls, production entry requirements, two-client ownership/throws/helmet,
  goon/treasure, 500-damage ending/reward and Old 3DS memory/performance checks.
  Autotest labels cfo: board / rounds / cranes / end record one-second shot series;
  they issue physical controls/guarded requests and never force damage/phases.
- **Evidence:** sdmc-out/bosses3/{build_final,boss_tests_final,net_tests,
  cfo_collision,asset_check,vp_asset_check,preview}.log, determinism.json,
  elf_size.txt, cfo_preview.png, cfo_arena_preview.png and regressions/results.json.

### 2026-10-24 — bosses4 Lawbot CJ (runtime 26987be, final follow-up on branch)

- Platform: macOS host ASan/UBSan + devkitARM build only. **Azahar/hardware not
  run, per task instruction.** FPS, runtime heap/linear/VRAM and frame GPU/CPU
  measurements are therefore unavailable. Do not infer a live CJ win from this.
- Build: `DEVKITPRO=$HOME/devkitpro DEVKITARM=$HOME/devkitpro/devkitARM make -j4`
  passes, zero warnings in source/. Inherited crtn.o missing GNU-stack linker
  warning remains. ELF text/data/BSS: 1,397,096 / 51,444 / 617,560 bytes in the
  final build; total 2,066,100 (<4 MiB).
- `sh tools/boss_test/run.sh`: PASS with ASan/UBSan and strict host warnings.
  177 independent Panda fields; required/OTHER child enter streams; every
  truncated prefix leaves CJ snapshots unchanged; class/index limits, owner/
  phase/ammo/reload guards, exact hitChair/index and hitBoss(1), barriers,
  ballistic/scale/gavel logic, summon bitmask updates and both battle poses.
  Actual CJ TTC loads 265 triangles, 0 caps, 3 triggers, 32×51 grid, 48,440 bytes
  heap. Seven floor queries at stock entry, both initial Cog sides, solo cannon,
  witness and courtroom points all return -0.0252 (within 0.25 of zero).
- `PORT=7498 bash tools/nettest/run_tests.sh`: PASS. 391 generated descriptor
  vectors, unit packing, single-client login/zone, remote suit, two clients,
  heartbeat and forced reconnect all pass. DC hash remains 547155168.
- `python -I -B tools/boss_test/regressions.py`: 33 suites PASS, covering the
  original 29 plus level games, estates, racing and the current factory/LevelSpec
  contract. The extra standalone factory test initially failed because it still
  required removed factory.h/FCT1. Its runner now checks the current Level API,
  bakes two real upstream TLV specs to local scratch and executes the existing
  ASan/UBSan LevelSpec reader/room-placement test. No protected runtime/baker
  source changed. Factory test reads 572 real factory entities and the mint room.
- Asset validation: CJ 116/116 file hashes and TTA shape/vertex/attachment
  checks PASS; 16 TTM, 96 TTA, TTC + BPA1/CJS1/BND1. Two independent final CJ
  processes produced identical manifests and every file SHA256. VP/CFO rebakes
  match their committed manifests exactly, 115/115 hashes each. CJ final manifest
  is docs/design/cj_assets.json; no existing VP/CFO asset changed.
- CJ measured bytes: models 192,110 geometry; largest four-part clip 1,609,920;
  geometry + largest active/pending pair 3,411,950; reserved runtime cap aggregate
  3,592,110; textures 785,664; disk 16,528,929. Manifest unique geometry is
  6,773 triangles / 64 batches. This is not the instanced worst-frame total.
- Decoded native TTM/TTA previews checked for attached boss parts and textures.
  Courtroom/scale previews use native decoded models; actual 3DS camera and
  conservative collision volumes still require Azahar inspection. UI error/B
  return and GPU-fenced clip publication are built, not emulator-verified.
- Intentional visual simplifications: condensed introduction/travel, shared
  Big Wig juror visuals instead of random suit/propeller movies, simplified
  seated/tilting chairs and evidence collision volumes; no bespoke CJ audio.
  CEO remains a plan, now with exact own field lists and types/flags.
- Evidence: ignored sdmc-out/bosses4/{build,boss_tests,nettests,regressions,
  cj_collision,cj_asset_check,vp_asset_check,cfo_asset_check,preview}.log,
  cj_first_manifest.json, cj_repeat_final.log, vp_rebake.log, cfo_rebake.log,
  regressions/results.json, cj_{preview,arena_preview,scale_preview}.png.
- Mandatory main-agent checks: docs/design/bosses.md “CJ verification and
  main-agent handoff” lists elevator/seat race, both Cog sides/reserves, two-client
  cannon ownership/ammo/chairs, evidence weight/bonus, scale alignment, all hazard
  codes/HP, real victory/summon/promotion, loss/sadness/reconnect/second encounter,
  missing assets and eight-toon Old 3DS memory/frame/command peaks. Use autotest
  `from cj: board` for the four shot-series stages, then a manual production run.

## 2026-10-24 — merges: battle cinematics, VP, room games, CFO, CJ, CEO (checkpoint)

Azahar Old 3DS, muted, `AI_DEV=1 AI_DEV_STRONG=1` (+ `AI_DEV_WEAK_COGS=1` for bosses).

- **Battle cinematics.** After the merge every movie shot looked at the street's origin
  (`BattleCamera::sample` took the battle centre from `actorPos(battleId)`). With
  `Battle::center`, trap (four rounds), lure (quicksand swallowing the lured Cog) and heal
  movies frame the fight; the victory dance plays. Sound and drop are not yet seen.
- **VP.** `DistributedVPElevatorAI` overrides `checkBoard` (REJECT_PROMOTION), so `ai_dev.py`
  now patches the VP/BB/club elevator subclasses. Lobby 11100 → board →
  `Elevator` / `Introduction` / `BattleOne`.
  - The lobby anchor was read from SD every frame (input 30+ ms, ~15 fps); it is now read
    once.
  - The lone dev toon lost the Cog round: weak Cogs didn't reach boss rounds (fixed on
    `bosses5` in `ai_dev.py`), and autoplay wasted rounds on trap and lure (now only when
    forced). A rerun is pending.
- **CFO.** Lobby 12100 → board → `Elevator` / `Introduction` / `BattleOne`; the same round
  loss as the VP. The cranes are not yet reached.
- **Room games.** Each test step goes to the game's spec position (bringing its zone into
  view), then to the live object.
  - Found live: the factory crate, the DA office laser field and security camera, the
    country-club mole field and golf green. This club floor has no maze.
  - Crates and the mole hills render.
  - Not yet seen: the laser grid and golf holes in the shots; any game being played.
- **CJ / CEO.** Merged; not yet run in Azahar. The CEO is Codex's checkpoint: it builds clean
  and the net and boss tests pass.

## 2026-10-24 — transitions (doors, tunnels, teleports) after the merge

Azahar Old 3DS, `AUTOTEST_FROM="move: door" AUTOTEST_UNTIL="see boat"`.

- **Doors.** In and out of the TTC Gag Shop (2519 ↔ 2000), and a Silly Street building
  (2132 → 2671), run as door transitions with the fade.
- **Teleport.** "see cog" → 2100 plays the teleport-out / in path.
- **Tunnels: broken camera / track origin.**
  - `move: tunnel` starts 2000 → 2132, but the camera ends up inside the terrain (all-green
    frames).
  - Cause: `Transition::computeTunnelOrigin` uses the `.pts` point of the trigger owner,
    `linktunnel_tt_2132_DNARoot` at (−68.4, −202.6). The toon is in that tunnel's
    `tunnel_trigger` at about (23, −167), about 97 units away. All TTC street tunnels show the
    same ~97-unit offset.
  - Upstream tracks are relative to the tunnel model's `tunnel_origin` node, not the DNA
    root, so every zone's `.pts` needs `tunnel_origin` anchors per link tunnel (zone /
    street bakers), then a re-bake.
- **Not yet seen:** `move: teleport` from the map tab (cut off by the run's end).
- **Tunnel origin fixed.** `bake_zone.write_points` now writes `<tunnel>_origin` from the
  tunnel model's `tunnel_origin` node. All 25 zones were refreshed with
  `bake_street.py --zone all --points-only` (56 origins), plus the RomFS `ttc_sz.pts`, and
  `Transition` prefers that point.
  - 2000 → 2132 now walks into the tunnel with the camera outside, then comes out on the
    Silly Street side, as upstream.
  - Still open: about 4 s after arriving, the toon entered building 2670 (`door out start`
    with an unnamed exit). Find what walks it into that door trigger.
  - Note: `make` does not repack RomFS when a data file changes; delete the `.3dsx` to
    force it.

## 2026-10-25 — boss runs, the "crashes", test-harness fixes

- **The VP "crashes" were the test harness.** Two `azahar_test.sh` runs overlapped. The older
  run's exit trap ran `pkill -9` on every Azahar, killing the newer run's emulator, and the
  newer run had backed up the first run's *test* config as the user's. The user's Azahar
  settings (volume 0.6, New 3DS, 4x, layout 4) were restored from the last clean backup.
  `azahar_test.sh` now takes a lock (one run at a time) and restores on INT/TERM/HUP, with an
  interruptible wait.
- **CPU faults** on the main thread are now logged (`core/crash.*`: type, pc, fault address,
  registers), since Azahar runs without its exception handler.
- **VP.** Lobby → elevator → `Introduction` → `BattleOne`.
  - In one run the lone dev toon won the round, then `RollToBattleTwo` → `PrepareBattleTwo` →
    `BattleTwo`. That run was cut by the harness bug above.
  - In the next run it lost `BattleOne`. Cogs survived repeated all-hitting sound rounds,
    so the `AI_DEV_WEAK_COGS` clamp still does not reach the VP round's Cogs on the running
    server.
  - Dev AI: strong toons now get the 80-gag pouch (autoplay had run out of attack gags and
    healed every round).
- **CEO (checkpoint build).** Lobby 10100 → board → arena collision loaded → the banquet
  battle joined; the round was lost the same way. Antigravity's reviewed CEO is now merged
  (`42c9f14`); not yet re-run.

## 2026-10-25 — Cogdominium runtime, branch cogdo (host/build only)

- Build: prescribed devkitARM `make -j4`, based on 42c9f14; zero source warnings.
  External crtn.o emits the toolchain's GNU-stack linker warning.
- Platform: host sanitizer suites and offline Panda decoding. **Azahar and hardware
  were not run**, per task instruction. FPS, live heap/linear/VRAM and frame time:
  not measured; no claim of a tested live Cogdo victory or proven frame budget.
- `tools/cogdo_test/run.sh`: PASS. 77 Panda field vectors/every truncated prefix,
  nine real Client object streams, four inherited elevator/battle/building classes,
  phase/member/owner guards, per-toon barrel grabs and victor callback. Six seeded
  full maps/spawns, 3,600 exact walking/drop frames, cooler ordering, collision
  navigation, difficulty sentinel, bounded crane physics. All five collision meshes
  load; the maze has continuous ground from entrance to exit.
- Required `tools/nettest/run_tests.sh`: ALL NET TESTS PASSED. Required
  `tools/boss_test/run.sh`: parser/logic and real Client PASS. All 33 existing
  regression suites in `tools/cogdo_test/regressions.py`: PASS.
- Assets: 40 files (including manifest) byte-identical across independent baker
  processes. Every TTM header, batch index and texture bound validated. Offscreen
  decoded maze, suite, exterior and barrel previews compared with source models.
- Unique largest resident model group: maze geometry 350,748 B and textures
  739,136 B; 10,650 triangles / 92 batches before actors. Maximum floor collision
  allocation 30,492 B. Final .text+.rodata+.data+.bss = 2,401,560 B (<4 MiB).
  Runtime static Cogdo controller = 196,608 B. These are bake/link measurements.
- Flying is unsupported, without a fabricated course. Crane and boardroom are
  forced prototypes only. Barrel state handling is tested, but this pinned AI
  does not naturally route to BarrelRoomIntro. Full controls, actual server flow,
  simplifications, budgets and the required Azahar checklist: docs/design/cogdo.md.

## 2026-10-25 — Field offices end to end; street interest; polish merge runs (Azahar, Old 3DS)

- Build: main after 7c0045b plus this change; `make -j4`, zero warnings in `source/`. Azahar,
  Old 3DS mode, unattended `tools/dev/azahar_test.sh`; stock server with
  `AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1 AI_DEV_COGDO=1`.
- **Field offices (`cogdo:` steps): PASS end to end.** Board block 6 on 2100 → ride to 2606 →
  `WaitForAllToonsInside` → maze (seed, 14 Cogs, 9 coolers; gags picked up and thrown, hits
  logged) → open maze exit → `setGameFinish` → executive suite battle won → `Reward` → back
  to street cell 2108 → `setVictorReady` sent at once (AI: no victor timeout).
  26.2–27.1 fps average (shot series running), worst 148 draws / 13.7k tris on the street,
  61 draws / 7.5k tris in the suite; heap 3.2–3.6 MB, linear free 14.3–17.4 MB.
- Four bugs found and fixed on the way:
  - **Street interest lacked the branch zone.** `changeStreetCell` (and `changeZone` into a
    street cell) sent only the cell + vis list. Upstream `Street.doEnterZone` puts
    `getBranchZone` first: it holds every `DistributedBuilding`, so after the first cell change
    every building (and its suit/cogdo state) left the client. Both paths now include it.
  - **Building pool of 16.** Street 2100 has 43 blocks; the field offices never got a slot.
    Now 64 buildings / 32 elevators; a full pool is logged.
  - **The interior join.** `setToons` is not a required field and the AI sends it only after
    everybody joined, so waiting to see ourselves in it deadlocked `WaitForAllToonsInside`.
    Like upstream's announceGenerate, an interior in our own zone now counts as ours.
  - **Victor ready.** The return used `changeZone(cell)` without the branch zone, so the
    building never arrived and the AI ejected us as "suspicious" after 30 s (fixed by the first
    item). Also: elevator `emptySlotN` is now parsed as the DC's `u32,i8,i16,i16` for every class
    (pinned by `TT_SIG`).
- **Crates: PASS.** The first two faces were refused by `CrushableEntityGrid.checkPush`
  (`setReject` now logged); side 3 was accepted: `setMoveTo` (3,6) then (3,9). Fixed: a reject
  never released the push, so a refused crate could not be pushed again, and a later push could
  be ended by the previous move's finished lerp. The autotest now tries the next face every 3 s.
- **Polish merge chain:**
  - street: door → clerk → interior door → tunnel → arrival → street door → teleport → battle
    movies for throw / trap / lure / sound / drop / heal: PASS. The door after the tunnel is the
    autotest's own step, not a bounce; its doId 0 is because the cell change was 0.1 s earlier.
  - DA office lasers: `hit` per tile on two fields, hazard fired: PASS.
  - Country club: mole field `setGameStart` (60 s, target 7) and golf `acceptJoin`: PASS.
  - fps: 27–30 on steps without screenshot series, about 20 with them (each dump costs about
    100 ms; the ~113 ms "cpu" lines alternate with ~4 ms ones).

## 2026-10-25 — Name shop merge (branch names), Azahar Old 3DS

- Build: main 3ceab52 (the `names` merge) plus a harness option; `make -j4`, zero warnings in
  `source/`. `tools/name_test/run_test.sh`, `tools/nettest/run_tests.sh` (twice, with the
  original tight -20..500 ms emote window restored) pass. Stock server, `AI_DEV=1`.
- `AUTOTEST_FE=1 tools/dev/azahar_test.sh ...` (new: the harness writes `autotest_fe` with
  the same from/until/only lines).
- **Delete toon: PASS.** The confirmation modal shows the toon's name; `requestRemoveAvatar` →
  "updated avatar list (0 toons)", slot 1 becomes "Make a Toon".
- **Typed name: PASS.** "Little Pepper" passes the NameCheck port; `setNameTyped` →
  `nameTypedResponse status=1` (pending: this server has no approver, `status = 1 # TODO`); the
  toon plays as its default "Brown Cat" while the wish name waits, as upstream.
- **Pick-A-Name: PASS** (second run with the typed step left out):
  `namePatternAnswer status=1`, the toon plays as "Frizzy" at once.
- Name-shop screens: four columns with < / > and toggles, Shuffle, Type Name / Pick Name, the
  name in the header. Front-end UI steps log no stats lines; create / first world steps
  27–30 fps, heap 3.4 MB, linear free 14.9 MB.


## 2026-10-25 — clerks branch: host/build/offscreen verification

- **Scope:** native Pet/Kart/Fisherman/Party sessions, seed generation, owner pet/
  kart resends, exact ordinary/holiday fish quotes, confirmation UI, real-anchor
  diagnostics and streamed kart preview. No Azahar, hardware, live AI, push or
  merge was run for this task. Emulator/hardware functionality remains unverified.
- **Build:** required devkitARM `make -j4` succeeds, zero warnings in `source/`.
  The external toolchain `crtn.o` still emits its GNU-stack linker warning.
  DC regenerated with isolated stock Python; hash remains 547155168.
- **Clerk ASan/UBSan:** 1,530 real PetUtil vectors across six safezones (DNA,
  suggested name, trait seed, exact cost), 5,000 real KartDNA prices/ownership
  cases, 1,000 real FishTank totals, real NPCToons SELL mode constants: PASS.
  Real Client every truncated movie/seed/11 owner-field prefix, wrong avatar/
  NPC class, expiry, funds, reset, holiday update/truncation/removal and ordered
  terminal/CLEAR: PASS. Real Client/Connection with Panda/DC-packed optional fake
  clerk fixtures (`stock` empty seeds, `offers` six seeds), every new outgoing RPC,
  NewsManager generate, authoritative pet/kart/ticket resends: PASS, no EJECT.
  Positive adoption/return/fish-credit fixture results do not claim stock support.
- **Existing suites:** 39 PASS, including baseline nettest (unit/Panda vectors,
  login, two clients, suit spawn/path updates, heartbeat, reconnect), shop 20,000
  cases, tailor, book, fishing, animation, toon DNA, zones, estates/racing,
  facility/factory/cog building, all 17 trolley logic suites, name, transition,
  terrain+assembled collision, boss and Cogdo. Local runner copies fix existing
  worktree resource assumptions and missing name_tables.cpp link inputs; protected
  runtime/test files are unchanged.
- **One unavailable legacy suite:** suit-path ground truth needs the absent
  `tools/server/.venv` Panda3D fork (`panda3d.toontown`). Isolated local runner
  reports exit 77. No other checkout was accessed to borrow it. This is not a PASS;
  the all-host-tests requirement cannot be fully verified in this environment.
- **Assets:** 198 original kart body/component TTMs + manifest, 3,783,884 bytes.
  Every header/batch/index/texture/budget/hash passes. Fresh-process rebake of all
  199 outputs, including manifest, is byte-identical. Independent decoded TTM
  offscreen image inspected for all three bodies and attachments; no Azahar.
- **Budgets:** worst resident equipped body by independent component maxima:
  body0 1,231 triangles / 21 batches / 25,018 B geometry / 223,648 B textures;
  body1 1,161 / 21 / 24,214 / 252,288;
  body2 1,141 / 24 / 24,526 / 207,264. Seven models maximum; enforced aggregate
  caps 512 KiB geometry and 1 MiB textures. Fixed protocol sizes: 56 B movie,
  100 B session, 36 B profile, 896 B FIFO (ARM static assertions).
  ELF text/data/bss = 1,641,552 / 53,764 / 904,560 = 2,599,876 B (<4 MiB).
- **Runtime FPS/frame time, heap, linear and VRAM:** not measured; no emulator or
  hardware run was permitted. Main agent must log those in Old 3DS mode.
- **Stock-source limits:** empty Doodle offers and missing pet create/delete
  methods; no AI fishManager for positive sales; parties disabled. Stock expected
  paths are pet cancel modes 1→11→0, empty fisherman 3→0, party 6→0. Kart purchases
  work in AI if funded, end 1→2→0, tickets change only by owner resend.
- **Azahar handoff:** install committed `clerks/karts/` SD kit; run five `clerk:`
  labels and manually verify confirmations/cancel, live ticket updates, all body/
  accessory/paint previews, no-assets hint, timeout/zone-exit cleanup and pet Toon
  tab. Exact zones, DNA anchors, logs and unsupported positive paths are in
  `docs/design/clerks.md`. Do not expect stock adoption, fish credit or parties.

### 2026-10-25 — perf host/build verification (no emulator/hardware)

- Native devkitARM make -j4 succeeds, zero source warnings; linker emits its
  existing third-party crtn.o executable-stack note.
- Perf harness passes: exclusive/wait/capture/hitch attribution, 10,000 equivalent
  render matrices, stable nearest-six ties/health, exact text/cache invalidation,
  572-entity factory spec/cache, bounded asynchronous descriptor lifecycle and
  405 projection points. ASan/UBSan used for lifecycle/cache/profiler/parser tests.
- Host final sample: matrix 8.77→5.40 ns (1.62x); factory 128-entity preparation
  7346.6→304.8 ns (24.10x); Cogdo selection 293.0→125.3 ns (2.34x).
  Shared-instance tint/texture/VBO state calls 128→1; unchanged 80-label parses
  800000→80. These are host measurements, not native frame-time claims.
- 41 existing suites PASS, including interior-life byte-identical rebakes.
  Suit ground-truth suite UNAVAILABLE (77): own server Panda3D fork is absent;
  no other checkout was accessed to borrow it. All-host-pass requirement remains
  unverified for that dependency. Individual logs/results retained in sdmc-out/perf.
- Base ELF text/data/bss 1664592/56380/908832 B; optimized
  1704432/100180/968840 B, total 2773452 B (<4 MiB). Main prologue frame
  18144→77552 B within unchanged 256 KiB stack. Heap/linear reservations remain
  24/24 MiB, VRAM capacity 6 MiB. Runtime peaks and FPS are unmeasured.
- No Azahar or hardware was run (task prohibition). Main agent must execute the
  exact labels and A/B procedure in docs/design/performance.md and append real
  fps, busy/max, heap/linear/VRAM, draw/state counters and visual comparison.

### 2026-10-25 — padnav host/build verification (no emulator/hardware)

- Branch `padnav`: button navigation for every bottom-screen panel
  (`docs/design/pad_navigation.md`). Native devkitARM `make -j4` succeeds with zero
  warnings in `source/` (only the toolchain's crtn.o executable-stack linker note).
- `tools/padnav_test/run.sh` (ASan/UBSan): 118 checks, 0 failures — focus moves, wraps,
  disabled skips, half-open touch, quiet rebuilds, and every panel's focus table.
- All other host suites pass, except `tools/suit_test/run.sh`, which is UNAVAILABLE (77):
  it needs `tools/server/.venv` with panda3d.toontown, as in the perf entry.
  `tools/perf_test` needed its `3ds.h` stub extended with the new `pad:` step keys.
- Not run in Azahar or on hardware (task prohibition). fps, heap, linear and VRAM are
  unmeasured. The main agent must run the `pad:` steps and check the `padnav:` log lines
  listed in `docs/design/pad_navigation.md`.

### 2026-10-25/26 — QA pass 2 and targeted passes (Azahar, Old 3DS mode)

Build: main after the qafix/cogattacks/padnav merges (pass 2 ran the older 14:06 build).
Server: stock Open Toontown with `AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1 AI_DEV_COGDO=1`.

- **Pass 2 (whole world script, 7 chunks)** found and led to fixes for:
  - Toon HQ talk never starting: a touch made during the teleport-in latched the NPC as handled
    (also clerks and tailors).
  - Going sad in a facility left the level active: an empty world with the battle's Cogs in the
    playground. Transitions now end any active facility.
  - Facility room battles showing "Cogs defeated: 0": upstream only plays the victory dance there.
  - Gaps in interiors and facilities showed sky blue; they are now DefaultBackgroundColor grey.
  - The debug CPU figure was citro3d's GPU-queue-inclusive time (100+ ms); it is now profiler busy time.
  - The kart shop door loop (8000 <-> 8501 every 3 s): its door points have no `_0`.
  - The autotest factory goon/entity/battle steps tested nothing after the crate room. Laff now
    carries correctly: dev-strong toons are healed on reaching a playground or Cog HQ.
- **Pass A (targeted):**
  - Verified: HQ talk starts (officer assigns a quest: QUEST_MOVIE_ASSIGN), Match Minnie with
    real garden-sign cards (lifecycle `mgpass: start/end/score/purchase exit/returned id 11`),
    the new laff meter, fisherman and party clerks, HQ / pet shop / door leaves / knock-knock
    steps, and the speedway starting block.
  - Golf had never worked: `DistributedGolfKart.setState` (string,i16) was read without its
    timestamp, so every kart generate failed. Fixed; every incoming message is now checked
    (`net: PARSE` log lines).
  - Not covered: Cog attack movies (1 HP dev Cogs die before attacking) and swimming (the step
    filtered out its teleport; it now teleports itself).
- **Pass B (factory → DA office):**
  - Verified: the factory is complete. Button, stomper, lift, barrel, gear, mixer, conveyor, door,
    crate pushes (two refusals, then setMoveTo), goon zap and stun, a room battle, the foreman, and
    `level: left for zone 11000`.
  - From the Cog building step on, Azahar was CPU-starved by parallel agent builds. Astron ejected
    it four times for heartbeat timeouts (345), so the mint / DA office results are invalid and
    must be rerun alone.
- Frame stats (emulator, not representative of hardware): factory battle 23.5–26.9 fps, busy 11–16 ms,
  81–95 draws, 6.5–7.2k tris; heap 4.0 MB, linear free 12.5 MB, VRAM free 4.2 MB. TTC HQ
  29.9 fps, busy 4.8 ms.

## 2026-10-25 — racing2 host/build/asset verification (no Azahar)

Build: racing2 runtime corresponding to the commit containing this entry;
ELF SHA-256 `edc611991c425d8d8a7fef20e1cc6c1c16e370dd370b28e57e34ef6a3403695c`.
Native `DEVKITPRO=$HOME/devkitpro DEVKITARM=$HOME/devkitpro/devkitARM make -j4`
passed with zero warnings in source/. The linker retains the existing devkitARM
crtn.o GNU-stack note. ELF: text 1,776,848 B, data 105,324 B, BSS 988,440 B;
combined 2,870,612 B, below the 4 MiB code/static budget.

Platform: macOS host plus native cross-build. Old/New 3DS emulator/hardware:
**not run**, per task instruction. FPS, runtime heap/linear/VRAM high-water marks:
**not measured**. No claim of an emulator-tested race or server payout is made.

- `bash tools/racing_test/run.sh` PASS, ASan/UBSan: actual pinned
  DistributedVehicle.__watchControls run with stock Panda Euler physics versus
  six native 300-frame cases; maximum component difference 0.024902565.
- Actual pinned Piejectile.__updatePhysics with stock Panda versus two native
  90-frame targeted/untargeted cases: PASS, maximum difference 0.000976438.
- Forward/reverse/grid-line lap behavior, wrong way, 14 exact outgoing sender
  packets versus Panda DC packing, ownership/race guards, truncated result/shot
  transactions and bounded 16-shot queue: PASS. DC hash remains 547155168.
- All 12 original tracks: native collision/surface queries match 4,800 independent
  original Panda floor rays, including legitimate no-floor samples: PASS.
- Diagnostic steering, actual original Screwball collision, gravity and stock
  kart physics complete three laps at 71.6 / 141.6 / 211.6 seconds, without moving
  the kart directly or assigning laps/results. 211.6 is within the stock 240-second
  qualifying limit; it does not prove a live server's 20-ticket Practice award.
- Fresh isolated processes rebaked 634 binary assets byte-identically. Generated
  original seat/wheel/sound timing table also compares byte-identically after its
  final timing addition. Hashes/budgets: docs/design/racing_assets.json.
- Full existing `tools/perf_test/regressions.py`: 41 PASS, one UNAVAILABLE (suit,
  exit 77, because tools/server/.venv with panda3d.toontown is absent). This
  unavailable reference test is not counted as PASS. No unrelated test is hidden.
- Additional tools/perf_test/run.sh and tools/cog_attacks_test/run_test.sh PASS.
- git diff --check PASS. No protected game/boss/level/cogdo/interior-life/toon-cache/
  battle implementation files were edited; no Azahar, push or merge was run.

Measured offline maxima: track 6,201 triangles / 28 batches (independent maxima),
261,142 B geometry / 382,464 B textures. Four equipped kart component sets plus
largest track plus shared props: conservative 387,932 B geometry / 1,425,024 B
textures, within zone sub-budgets. Maximum TTC plus TRC runtime heap allocation:
458,080 B. ToonCache retains its existing 4 MiB hard cap. These are asset costs,
not full-frame or total-process measurements. Four co-located karts/toons/gags can
exceed the provisional 15k/150 frame envelope; validate actual culling and Old 3DS
performance before accepting that target. Exact install, expected log lines,
manual multiplayer/gag/Circuit checks and remaining visual gaps are in
`docs/design/racing.md`'s Azahar checklist.

## 2026-10-27 - Linux rig: front end and Toontorial against the live server (Azahar)

Build: `claude/work` at the commit containing this entry, devkitARM 16.1.0 (devkitpro/devkitarm
image layers), zero warnings in source/. Emulator: Azahar 2126.2 Linux AppImage under Xvfb,
**Old 3DS mode**, 1x, software GL. Server: local stock Open Toontown (`setup_linux.sh`; astrond
built from Astron master, Panda fork 0661574). SD data: fresh `bake_sd_all.sh` (992 MB).
Not hardware; GPU timing is not representative. Audio silent (no DSP firmware).

- **Front end** (`autotest_fe`): title (original logo), connect, Pick-a-Toon, Make-a-Toon
  species/body/colour/clothes/Pick-a-Name/typed name, create, Skip, TTC.
  TTC after entry: 29.9 fps, cpu 4.8 ms, 88-94 draws, 10.5-12.1k tris, heap 3.5 MB,
  linear free 15.4-15.7 MB, VRAM free 4.2 MB.
- **Server unreachable**: Backoff screen now reads "Can't reach the server"; title shows
  `127.0.0.1:7198`. 30 fps.
- **Toontorial** (`autotest_fe` + `tutorial`): Tom's interior and Mickey's intro, Tom's quest,
  door to the street, Flunky battle (throw, squirt, reward), HQ Harry, HQ back door, tunnel,
  `allDone`, Toontown Central. Three stalls were found and fixed on the way (reward
  acknowledgement, Flunky id not cleared, tunnel target 0 vs the exit guard). Street:
  27-30 fps, 25 draws, 7.3k tris. TTC after: 29.9-30 fps, 83 draws, 11.2k tris, cmdbuf 12%.
- **Offline world script** (no server): moves, tabs, padnav: 27-30 fps, 172 draws,
  13.3k tris, heap 3.3 MB, linear free 18.8 MB, VRAM free 4.2 MB.
- **Online world script** (`autotest`, `AI_MINIGAME_ID=8`), steps 0-163 in three chunks:
  every step ran; teleports arrived in 2519, 1000 (boat + swim), 5000, 3000, 11000-13000,
  10000; factory boarded (`elevator: riding to zone 61001`) after restoring the elevator
  anchors, and every factory entity step logged its action. The test toon (15 laff, no
  gags) went sad in the street battle and the factory battle. TTC 29.9 fps / 156 draws /
  14.6k tris; 64 stress toons 29.9 fps / 955 draws / 57.8k tris; factory 21-30 fps with
  screenshots on. Heap ≤ 4.0 MB, linear free ≥ 13.8 MB, VRAM free 4.2 MB.
- Issues left: none blocking in these flows; see docs/PROGRESS.md "Known issues".

## 2026-10-27 (later) - Linux rig: SD v3 zones/pooled interiors, factory, Cog building win

Build: `claude/work` at the commits of this entry, devkitARM 16.1.0, zero warnings in source/.
Emulator: Azahar 2126.2 Linux AppImage under Xvfb, **Old 3DS mode**, 1x, OpenGL (llvmpipe).
Server: local stock Open Toontown with `AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1
AI_MINIGAME_ID=8`. SD data: the 2026-10-27 bake, repacked to TZ v3 + pooled interiors
(603 MB). Not hardware; GPU timing is not representative. Audio silent.

- **TZ v3 / pooled interiors**: 2000, 1000, 5000, 3000, 1100, 2100-2300 stream from v3 files;
  interiors 2519, 2521, 2522, 8501, 2625 load from `textures.ttp` (2519: 21 textures,
  262 KB linear, 267-284 ms load vs ~200 ms before; inside the door fade). Screenshots of
  DG, the Gag Shop, pet shop, kart shop and tailor show correct textures. Host zone_test
  (C++ loader) passes on 2100/2000 as v2 and v3, including the new pool corruption cases.
- **Factory** (`go factory` .. `factory: exit`, shots off): every entity step, room battle,
  foreman won (`level: 11500 defeated -> zone 11000`), back in Sellbot HQ. 26-30 fps,
  heap 4.0 MB, linear free 11.9-13.4 MB, VRAM free 4.2 MB. Before the fix, each Cog death
  hitched 275-292 ms (`largest dact`, lose model loaded on the main thread).
- **Cog building** (1100, 3 floors): three battles, two interior elevator rides, reward,
  back on 1108, `cog building 401000063: victor ready`. 29.9 fps in the interior, cpu 4 ms,
  heap 3.3 MB, linear free 17.7 MB. No hitch in any battle (before: ~140 ms at every
  face-off). Three earlier runs were stuck on floor 1 (elevator never matched / never
  boarded / boarded while opening) and were then ejected for heartbeat timeouts (345).
- **Clerk camera**: Gag Shop and tailor sessions frame the clerk over the toon's shoulder
  (screenshots); the kart session in the script closes too quickly to show it.
- Host suites rerun: nettest (all), zone_test (2100, 2000, unit), cog_attacks_test,
  padnav_test (118 checks), battle_validate (3.94 MB of 4 MiB).
- **Cashbot mint** (`go mint` .. `mint: boss`, after a Cog building chunk): boarded
  (`elevator: riding to zone 61000`), all 12 pieces walked, room battle, boss won
  (`level: 12500 defeated -> zone 12000`). 29.9-30.6 fps walking and fighting (dips to 14
  at entry and 5.5 for one second in the post-win zone load, both behind the loading
  fade); heap 3.6 MB, linear free 9.5-16.1 MB, VRAM free 4.2 MB.
- **Heartbeat ejections (345)**: five runs. Log clock vs wall clock: in the facilities the
  emulator averaged ~35% of real time (DA office: 182 emulated s in ~520 real s), so the
  client's 10 s (emulated) heartbeats arrived more than 60 real seconds apart. Rig limit, not
  a client bug; the local server now takes `ASTRON_HEARTBEAT_TIMEOUT_MS` for such runs.
- **DA office** (`go da office` ..): boarded (`elevator: riding to zone 61000`), floor walked,
  laser field (3 tile hits, hazard fired), security camera, room battle. 30 fps, 87 draws,
  10.4k tris, heap 3.5 MB, linear free 9.2 MB. The next-floor step found no floor elevator
  (the toon never moved), then the run was ejected (345) at the boss step with a 300 s
  heartbeat timeout: emulated time had stopped for over 5 minutes.
- A street load still takes 1.0-1.3 s on the main thread (inside the teleport fade).

## 2026-10-27 (round 4) - DA office won, dynamic-zone reconnect (Azahar 2126.2, Old 3DS, Linux/Xvfb)

Build `20d4701`, live local server (`AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1 AI_MINIGAME_ID=8`,
`ASTRON_HEARTBEAT_TIMEOUT_MS=300000`).

- **Last round's DA office result was invalid.** Its log shows `connection closed by server`
  8 s after boarding (Astron 345, the rig's emulated-time stall), then a reconnect *into zone
  61000*: the AI had already deleted that stage, so the "floor" had no Cogs, no elevator and
  incoming bytes stayed flat (8902 B) for the rest of the run. The "missing floor elevator"
  was this, not an elevator bug.
- **Forced drop** (`drop at da office: lasers`): `zone 61024 is dynamic and dies with us;
  rejoining at zone 13200`, reconnect in 2 s, `rejoined at zone 13200`, teleport into the
  Lawbot courtyard, controllable (screenshot). No crash or PARSE line.
- **DA office end to end** (`go da office` .. `da office: boss`): floor 1 walked, lasers,
  security camera, room battle won, `requestBoard floor elevator` → seat 0 → `riding to the
  next floor, zone 61048` → floor 2's elevator → zone 61054 → boss battle (Legal Eagles) won
  in two rounds → `StageReward` → `level: 13300 defeated -> zone 13000`. 26-30 fps
  (10 fps for one second at a floor load, behind the elevator fade), 15-68 draws, ≤ 8.0k
  tris, heap 3.4-4.0 MB, linear free 9.5-16 MB, VRAM free 4.2 MB. No PARSE/EJECT lines.
- Found there: the Lawbot HQ arrival started 68 units up and fell (the reset used the DA
  office's collision); fixed in `20d4701`.
- nettest: all pass, with a new dynamic-zone drop case.

## 2026-10-27 (round 5) - country club, Cogdominium, Speedway race (Azahar 2126.2, Old 3DS, Linux/Xvfb)

Live local server (`AI_DEV=1 AI_DEV_STRONG=1 AI_DEV_WEAK_COGS=1 AI_MINIGAME_ID=8`,
`ASTRON_HEARTBEAT_TIMEOUT_MS=300000`), SD data from the 2026-10-27 bake (TZ v3), `shots off`.

- **Country club** (build `2189004`, `go country club` .. `club: exit`): kart to zone 61000,
  floor 1 walked (maze, moles, golf green), room battle won, floor elevators 61018 → 61024 →
  61030 → 61036 (floor 5), president-room battle won in three movies, `CountryClubReward`,
  `level: 10600 defeated -> zone 10000`. About 30 fps; up to 177 draws / 14.2k tris; heap
  3.9 MB, linear free >= 11.0 MB, VRAM free 4.2 MB. Floor changes: 0.2 s + 0.4 s main-thread
  hitches (`.tlf` and rooms), inside the elevator panel. The driver rode floors 2-4 without
  walking them (elevators are never locked); now explicit in `8db542f`.
- **Cogdominium** (build `8db542f`): field office 2103 block 3 → maze (seed 14 Cogs, 9 coolers;
  throws, Cog hits, exit) → suite battle won → `BuildingReward` → `victor ready` →
  `becomingToonFromCogdo`. 30 fps, 57 draws, 9.3k tris, heap 3.6 MB, linear free 14.5 MB.
  Then a 345 (emulated time ~9 min behind wall time); the reconnect rejoined street 2103.
- **Speedway, before the fix** (build `8db542f`): Practice race on Screwball Stadium, the kart
  averaged ~20 u/s, never finished a lap; the AI ended the race after ~5 min (kickSlowRacers).
  Cause: flat 10% wall friction per contact frame (fixed in `7c1eae7`).
- **Speedway, a drop mid-race** (build `7c1eae7`): a 345 in the rules phase; after the reconnect
  the client rebuilt the dead race and acked its barrier → Astron 117 eject. Fixed in `183e02b`.
- **Speedway, after both fixes** (build `183e02b`): owned kart → Practice block → barriers →
  laps at 41.7 s and 41.8 s (lap 1 includes the grid) → lap 3 → authoritative result → back in
  8000 with 20 tickets. 29.9 fps average, 25.0 minimum; ≤ 55 draws / 9.0k tris; heap 3.4-3.5 MB,
  linear free 17.3 MB. No PARSE/EJECT lines.
- Host: racing_test (all parts, now with wall-contact vectors and the disconnect reset),
  nettest (all 5 groups) pass.
- **Sellbot VP, three attempts** (builds `bfafa3f`, `17438b9` (Null audio sink), `9252e56`): every
  one hit the rig's emulated-clock stall within seconds of the lobby or of `boss: phase Elevator`
  in office 61049 (one: boarding ≈ 20:07, Astron 345 at 20:20:07, ~5 s of emulated time between).
  Boss assets loaded (388 KB linear, 28.6 KB collision heap; 0.34 s load hitch at office entry).
  No boss round was reached; VP/CFO/CJ/CEO stay unverified in an emulator.

## 2026-10-28 - bottom-screen UI pass (Azahar 2126.2, Old 3DS, Linux/Xvfb)

Shared local server on 7198 (another agent's, `AI_DEV_STRONG`), fresh accounts per run. SD data:
the perf tree's 2026-10-27 set (no `interiors/`), plus `.tmap` minimaps baked for this pass
(`bake_minimap.py`, all 26 exterior zones) into a private overlay dir. Bottom screens decoded
from render-target dumps.

- **Map tab / book Map page** (builds `aa9c67e`..`25910eb`): TTC, Silly Street, Donald's Dock
  and Daisy Gardens show the baked map, the anchor markers (HQ, shops, trolley, fishing,
  tunnels) and the legend; Silly Street shows "Playground". A fresh toon (no
  `setTeleportAccess` entries) saw every other hood greyed and Go Home greyed (no
  EstateManager on the stock server). Autotest runs keep hoods open: `move: teleport` (DD) and
  `teleport DG` worked. Map tab 29.9 fps, 115 draws, 11.9k tris, heap 3.2 MB, linear free
  15.6 MB, VRAM free 4.2 MB.
- **Toon tab**: a finished task reads "COMPLETE!  Ride on the trolley / Return to: HQ Officer /
  Toon HQ, Any Street, Any Neighborhood".
- **Options page**: Stereo, Detail, Music, Sound, Quit; the Debug/Test-toon rows are hidden
  until SELECT. padnav_test 137 checks pass (GCC 12 host build).
- **Street battle** (Silly Street, Telemarketer / Penny Pincher): the battle panel through
  FaceOff, input and trap/lure movies; 26.7 fps, 85 draws.
- **Trolley gag purchase** (Catching game, 18/18): gag icons in every cell, full-bag shading.
- **Front end** (`AUTOTEST_FE=1`): title, Pick-a-Toon, all five Make-a-Toon steps, Name Shop
  check boxes, typed name accepted (`nameTypedResponse status=1`), Toontorial choice, world.
- Two of nine runs hit the rig's known emulated-clock stall (log stops mid-script under host
  load); both reruns completed. The gag-shop door step could not enter because this data set
  has no `interiors/`.

## 2026-10-28 (round 8) - Linux rig: SpeedChat MY TASKS, battle Cog cards / reward, front-end pills

Build: `claude/work-ui` at the commits of this entry, devkitARM 16.1.0, zero warnings in source/.
Emulator: Azahar 2126.2 Linux AppImage under Xvfb, **Old 3DS mode**, software GL. Server: the
shared stock Open Toontown on 7198 (runs `AI_DEV_WEAK_COGS`). SD data: the claude/Toontown-3ds
full bake. Not hardware.

- TTC, SpeedChat steps: 29.9 fps idle/run, heap 3.2 MB, linear free 16.0 MB, VRAM free 4.2 MB.
  `net: chat tx sc 100`, `net: chat tx sctask 110/1000/1000/0`.
- Silly Street battle: 18-22 fps while shooting every 0.25 s (about 109 ms per shot); draws
  61-68, tris 8.7-9.4k, cmdbuf 12%. Reward panel and Cog cards seen.
- Front end (fresh account): all screens. No PARSE/EJECT/crash lines in any run.

## 2026-10-29 (UI round 13) - Linux rig: battle Fire/SOS panels, ToontownTimer, indoor Map

Build: `claude/work-ui` at the commits of this entry, devkitARM 16.1.0, zero warnings in source/.
Emulator: Azahar 2126.2 Linux AppImage under Xvfb, **Old 3DS mode**, software GL. Server: the
shared stock Open Toontown on 7198 (`AI_DEV_WEAK_COGS`, every toon strong). SD data: the
claude/Toontown-3ds full bake. Not hardware. Shots every second cost ~109 ms each, so the fps
below are with shots on.

- Street battle (`AUTOTEST_FROM="see cog" AUTOTEST_ONLY="see cog,pad: battle"`): Fire/Pass/Run/SOS
  block, SOS panel (empty and with demo cards, page 2), Fire panel, B back, pad attack sent.
  27 fps, 55 draws, 7.5k tris, cmdbuf 5-12%, heap 3.4 MB, linear free 15.6 MB, VRAM free 4.2 MB.
- Trolley / Catching game: ToontownTimer clock 54 → 0 (red under 6). 27 fps, heap 3.2 MB, linear
  free 15.6 MB. Purchase, return, Gag Shop door entered, shop opened and cancelled.
- Gag Shop interior: Map tab shows the TTC map, legend and the arrow at the shop door.
- Toon HQ: quest dialog pages, fitted balloons; HQ choice; Toon tab task card.
- Front end (`AUTOTEST_FE=1`): all screens. No PARSE / EJECT / crash lines in any run.
- Host: padnav_test 154 checks, battle_cam_test (GCC 12).
- Fishing (TTC practice spot): fishingGui dock / jar / bucket / Cast / Exit; pad cast (hold A) and
  a touch drag cast (`fish: touch cast`, power 0.73, angle 32, landed in the pond, fish caught).

## 2026-10-29 (UI round 14) - Linux rig: SpeedChat frame, book icons, corner timers, Hop off

Build: `claude/work-ui` at the commits of this entry, devkitARM 16.1.0 (`/tmp/rootfs/opt/devkitpro`),
zero warnings in source/. Emulator: Azahar 2126.2 Linux AppImage under Xvfb, **Old 3DS mode**,
software GL. Server: the shared stock Open Toontown on 7198. SD data: the claude/Toontown-3ds full
bake. Not hardware. Shots on (about 100 ms each), so fps dips on shot frames.

- TTC tabs / SpeedChat / book by pad: 29.8-30.0 fps, cpu 3.6-5.6 ms, draws 123, tris 12.7k,
  heap 3.2 MB, linear free 15.6 MB, VRAM free 4.2 MB.
- Book pages, emotes, treasure, Mickey, fishing, trolley, Catching game, purchase, Gag Shop door,
  shop, clerks (one 420 s run): no PARSE / EJECT / crash.
- Trolley: `padnav: info activate button` → `trolley: requestExit` → `trolley: off`; re-board OK.
  Purchase: 28.2 fps, draws 32, clock on the top screen.
- Street battle: clock top-right, SOS / Fire demo panels, round played out.
- Gag Shop: clock top-right (116 s), shop panel header without the timer label.
- Front end: all screens. Host padnav_test 154 checks.

## 2026-10-29 (UI round 15) - Linux rig: Pick-A-Toon / Make-A-Toon art, purchase sign and jar

Build: `claude/work-ui` at the commits of this entry, devkitARM 16.1.0 (`/tmp/rootfs/opt/devkitpro`),
zero warnings in source/. Emulator: Azahar 2126.2 Linux AppImage under Xvfb, **Old 3DS mode**,
software GL. Server: the shared stock Open Toontown on 7198, fresh tokens. SD data: the
claude/Toontown-3ds full bake. Not hardware. Shots on.

- Front end, fresh account: title, Pick-A-Toon (six empty squares), tap square 1 -> Make-A-Toon,
  species / body / colour / clothes (shuffle arrow) / name shop / typed name, create, Toontorial
  skip, TTC. 29.9 fps in the front end (27.0 on shot frames), heap 3.3 MB, linear free 19.1 MB in
  the front end, 15.4 MB in TTC after entry (14.7 MB before the art was freed).
- Front end, account with a Toon: head, name, Name Your Toon!, trashcan; Y -> delete dialog ->
  Delete (`padnav: pick activate delete 0`); then the empty-square path.
- Trolley -> Catching game -> purchase panel; Gag Shop -> clerk -> shop panel by pad: plank, jar,
  PurchScrn buttons. Toon / Gags tab and book Gags page jar icons. No PARSE / EJECT / crash.
- Host padnav_test 154 checks (GCC 12).

## 2026-10-29 (UI round 21) - Linux rig: Make-A-Toon room, loading screen, BodyShop / ColorShop frames

Build: `claude/work-ui` at the commits of this entry, devkitARM 16.1.0 (`/tmp/dkp/root/opt/devkitpro`),
zero warnings in source/. Emulator: Azahar 2126.2 Linux AppImage under Xvfb, **Old 3DS mode**,
software GL. Server: the shared stock Open Toontown on 7198, fresh tokens. SD data: the
claude/Toontown-3ds full bake. Not hardware. Shots on.

- Front end, fresh account: all 22 FE steps; every Make-A-Toon step in its room (room load 160-294
  ms emulated, first frame of the step). Colour step: 30 fps, 26 draws, 982 tris, heap 3.3 MB, linear
  free 18.2 MB. TTC after entry: 29.9 fps, 95 draws, 12.1k tris, heap 3.3 MB, linear free 15.5 MB,
  VRAM free 4.2 MB.
- Closed port: retry dialog shows the error and countdown; Back is reachable.
- World: clerks + tailor by pad (`clerk:`, `tailor visit`, `pad: tailor`), steps 0-69 UI tour,
  `see cog` + `pad: battle` picker, `grab treasure` .. `trolley: purchase`. No PARSE / EJECT / crash.

## 2026-10-30 - render quality: near tiles, far colour meshes, ground split

Build: `cursor/render-quality-2097`, devkitARM r68 / gcc 16.1.0, libctru 2.7.0, citro3d 1.7.1.
`make -j6` produced `toontown3ds.3dsx` with no warnings in `source/`. Host `g++ -Werror`
compiled `source/world/zone.cpp` (it includes `render/quality.h`). **No Azahar run and no
hardware run.** Azahar 2127.0-alpha3's AppImage does not start on this Ubuntu 24.04 image:
it needs Qt 6.8 and FFmpeg 7 (`libavcodec.so.61`); the image has Qt 6.4 and FFmpeg 6.
Do not read the bake numbers below as frame times.

- Ground split unit test: 80-unit ground cut to edges ≤ 20, vertical wall kept, a 609-unit
  ground triangle cut under the cap. `rewrite_ground_ttm.py` on `romfs/baked/ttc_sz.ttm`:
  411 ground triangles split, longest ground edge 608.8 → 19.99, textures byte-identical,
  `validate_ttm` passed. The fallback mesh is now 16,649 triangles (the whole playground is
  one model). Streamed zones stay inside the 15k plan.
- `bake_street.py` for 2000, 2100, and 1000 (`--separate-boat`). Far meshes are vertex
  coloured (0 texture bytes). Planned resident maxima, sampling Old near 160 and New near
  260, all sit on the 150-draw cap and under 15k triangles / 6 MiB geometry / 8 MiB
  textures. Zone 2000 near ground edges after quantization are ≤ 19.99. Figures are in
  `docs/design/streets.md`. Output is under gitignored `sdmc-out/`.
- Host `zone_test` (g++ -Werror, the real `zone.cpp`) on those three `.tz` files: every
  floor sample, PVS transition, geometry/texture budget, trigger and 30,000 `cellAt`
  queries passed. `c++` on this image is clang without libc++ headers, so the stock
  `tools/zone_test/run.py` driver did not compile; the same sources were built with g++.

## 2026-10-30 - far hill cards, 130-draw cap, Cog HQ rebake

Build: `cursor/render-quality-2097`. Host only. No Azahar and no hardware. The
earlier Azahar soak (29.9 fps, 12 minutes, stereo) was on the parent of this
follow-up. `python -m unittest tools/pipeline/test_far_color.py
tools/pipeline/test_ground_split.py`: 8 tests OK.

- TTC far hills: `BG5_*` cards stay textured. A Panda preview of `2000.tz` `--lod low`
  shows painted hill silhouettes behind the gag shop and past the speedway tunnel.
  Zone 2000 far mesh is 78 draws / 11,525 tris (26 hill-card tris); planned view
  130 draws / 14,898 tris.
- All 37 street, playground, tutorial and Cog HQ zones rebaked. Maxima: far mesh
  126 draws (zone 6000) and 11,964 tris (zone 11200); planned view 130 draws and
  15,000 tris (zones 10000 and 10100). Donald's Dock planned view is 130 draws /
  12,872 tris. Zone 17000 landed on grid 192 (116 far draws; it was 197 at grid 128).
  None exceed 130 draws, 15,000 tris, 6 MiB geometry or 8 MiB textures. Figures are
  in `docs/design/streets.md`. Output stays under gitignored `sdmc-out/`.
- RomFS `ttc_sz.ttm` rewritten from the pre-split blob: 14,609 triangles, longest
  ground edge cap 30, 37,297 verts, 157 batches. The streamed edge cap is still 20.

## 2026-10-30 - render overhaul verified in Azahar; near chunks first (`d57dfd4`, `89df721`)

Azahar 2126.2, Linux/Xvfb, Old 3DS (and `NEW3DS=1`), 3DSX + this tree's bake of all 37 zones
(`bake_street.py` / `bake_coghq.py`, data in `/workspace/toontown/claude-x/render-data`).
Shots, logs and the full report: `/workspace/shots/3ds-render-1030/` (`REPORT.md`).

- `AUTOTEST_ONLY=view:` (8 fixed spots, offline): 29.9 fps in every view on both models,
  CPU 3.3-4.1 ms (before 2.7-3.5), 85-149 draws, 4.7-13k tris, linear free ≥ 14,433K
  (before ≥ 16,201K), VRAM free 4,194K unchanged. Profile logged:
  `render: Old 3DS profile far 520 draw 440 lod 160/185 must 48 fog 110-400` /
  `New 3DS ... 900 740 260/290 must 64 180-680`.
- Found on `ef52035`: at `ttc_mid` the chunk under the toon was refused by the 130-draw upgrade
  cap (it counts chunks behind the camera) while chunks 114+ units away went high, so Toon Hall
  drew half as the bloated far mesh. Fixed by `Quality::lodMust` (upgrade first, 150 draws).
  Host planner over all 37 zones: worst plan 150 draws / 15,000 tris / 5.9 MB textures.
- Soak, online (2.25.74.62:7198, token alex-3ds, existing toon "Peach Dog"), stereo slider 1.0,
  shots on, 655 s emulated: tabs, book, trolley → Toon Slingshot → purchase, doors, tunnel,
  Cog battle, teleport, swim, views. 0 crash / PANIC / EJECT / PARSE, linear free min 9,821K
  (≈4 MB held after the battle, as in the r4 soak). Its fps is dominated by screenshot dumps.
- Soak, offline, mono, `shots off`, 463 s emulated (same route minus the trolley): fps ≥ 29.5 in
  90% of seconds and ≥ 25 in 97%. The dips are zone entries (first chunks now ~1.0-1.1 s,
  bigger near chunks). Linear free min 13,289K. No crash.
- A later online mono soak was blocked by the server: login, then districts, timed out on every
  reconnect.
- `make`: zero warnings in source/. `test_far_color` + `test_ground_split`: 8 OK. `zone_test` not
  run (no host C++ compiler on this box).
- Not done: real hardware (frame time on PICA200, the ground-split fix for missing near ground,
  stereo fps, SD load time).

## 2026-10-30 - view budget, upload slices, Donald's Dock sign letters

Build: rebased onto `render/overhaul-1030` (which already had `d57dfd4`'s 150-draw
near envelope). Host only. No Azahar and no hardware. The numbers below that name
a frame, a hitch, or an fps are the user's Azahar soak of `ef52035` (the before).
The 147-149 draw samples are that same soak's reading of the 150-draw envelope.
The after column is this host's `Zone::update` plan plus a cone the same width as
`Zone::draw`, a few degrees wider than the real frustum, so an Azahar draw count
should come out lower. `make -j6` linked `toontown3ds.3dsx` with no warnings in
`source/` (the pre-existing GNU-stack linker note only). `python -m unittest
tools/pipeline/test_far_color.py tools/pipeline/test_ground_split.py`: 9 tests OK.
Host `g++ -Werror` of `tools/zone_test/zone_test.cpp` plus `zone.cpp` on zones
2000, 1000 and 2100: floor samples, PVS, budgets, triggers and 30,000 `cellAt`
queries passed, and both Toon Hall halves stay at the near mesh on Old and New.

| View | Before (`ef52035`, Azahar) | After (host plan) |
|---|---|---|
| ttc_mid | About 69 draws submitted. Toon Hall split: one half far (no MICKEY TOON sign, no door, untextured columns). 29.9 fps. | Both hall chunks (g10, g11) near, Old and New. Cone submits 90 draws / 7,409 tris. 50 more draws stay resident behind the camera and are not submitted. |
| dd_near | One sample at 133 draws while loading. Hitch 54 ms (was 38). | Plan submits 126 draws / 9,146 tris, Old and New. `draw` stops at 130 so the overlap sample cannot add the next chunk. |
| dd_far | Far-right building's sign texture gone. An earlier nearest-first plan reached 147-149 draws. | Plan submits 128 draws / 12,968 tris. g6 stays far and keeps 14 letter triangles on `phase_3_palette_2tmlc_1`. |
| street_near | Hitch 183 ms (was 137). fps 7.9 Old / 4.8 New during that frame. | Plan submits 95 draws / 6,313 tris. Arrival no longer blocks in `finishLoading`. |

Uploads: the loader thread only reads. The main thread pumps about 10 ms of
GPU upload per `Zone::update`. Boss and cogdo still call `finishLoading`, which
still blocks. A street or playground arrival keeps the black frame up and
presents each slice. `Place::load` (header and collision) is still one frame,
so this does not claim the arrival frame is under 33 ms until Azahar times it.
Zone 1000 rebake: far worst 50 draws / 11,443 tris, planned 129 / 12,968,
`sign_triangles` 268, file 3,537,536 bytes, under the memory caps. Output stays
gitignored. The other 36 zones were not rebaked; their far meshes still drop
letters until the next full bake.

CPU: no separate 0.5 ms trim. The extra time on `ef52035` is the nearer meshes.
This change stops submitting chunks outside the cone (50 draws on ttc_mid).
## 2026-10-30 - fast streaming: retain cache, one-shot loads, loading screen

Build: `cursor/fast-streaming-0b72` off `cursor/render-quality-2097`. Host `g++ -std=c++17
-Wall -Wextra -Werror -fsanitize=address,undefined` compiled `source/world/zone.cpp` and
`source/world/collision.cpp` with `tools/zone_test/retain_test.cpp`. **No Azahar run and no
hardware run.** This image has no devkitARM, so `make` of the `.3dsx` was not run, and
Azahar 2127 still needs Qt 6.8 and FFmpeg 7. Do not read the host timings as 3DS frame times.
There are no before/after screenshots.

- Retain test (`retain: hidden chunks stay resident...`): two visgroups 600 units apart.
  Walking from one to the other kept both resident (54 + 54 geometry bytes) and
  `detailReloads` did not increase on the way back. `triangles()` stayed 1 (the hidden
  chunk is not submitted). With the retain budget cut to one chunk (54 bytes), the older
  chunk was evicted and the return trip did reload (`detailReloads` 2 → 3). A v2 chunk
  with an empty far mesh: standing at the origin kept LOD 0; stepping to 200 units
  (past `lodKeep` 185, inside the 440 draw distance) kept LOD 0. The far mesh was
  not loaded over it (`highParked` stayed false, `loadsQueued` unchanged,
  `triangles()` stayed 1). Stepping back did not reload. `warmAround` of the neighbour then loaded it on the
  next `update` without counting it in `triangles()`.
- Host I/O profile of the rewritten `romfs/baked/ttc_sz.ttm` (`python3 -I tools/dev/profile_load.py`),
  page cache warm, 30 repeats, after the 130-draw hill-card rebake:

  | Path | Reads | Bytes | Time |
  |---|---|---|---|
  | Per texture (header, batches, tex table, verts, indices, 114 textures) | 119 | 2,219,726 | 182 µs |
  | One GPU span | 1 | 2,219,008 | 194 µs |

  On a warm page cache the microseconds are noise (about 1×). The SD-relevant result
  is 119 reads collapsing to one.

  The file is 2,228,352 bytes, 157 batches, 14,609 triangles, 37,297 vertices,
  684,406 geometry bytes, 1,526,016 texture bytes, flags 0 (batch-relative indices;
  this RomFS mesh is not rewritten). Warm cache hides seek latency. On an SD card
  the 119 reads are the stall; the loader now issues one read of that span. Textures
  in the file are already Morton-tiled. `ttm.write` now sets header flags bit 0 and
  stores absolute indices when the model has ≤ 65,535 vertices (checked on a
  one-triangle bake: flags 1, indices 0,1,2).
- On device, `Model::loadFrom` and `Zone::load` add to `tt::loadprof` and the zone
  transition writes `sdmc:/3ds/toontown3ds/load_profile.txt` plus a `load: zone ...
  stream N ms, playable N ms` line. Those numbers are not available from this host.

## 2026-10-30 - hardware-bug fixes, devkitARM compile

Build: `cursor/fast-streaming-0b72` rebased on `ef52035` (`cursor/render-quality-2097`).
Draw cap stays `Zone::kDrawBudget` 130. **No Azahar and no hardware.** Azahar 2127
still needs Qt 6.8 and FFmpeg 7 on this Ubuntu image. Do not read the compile as a
frame-time or a play-through. The streaming entry above said this image had no
devkitARM; that is superseded here.

Toolchain: devkitARM gcc 16.1.0, libctru 2.7.0, citro3d 1.7.1, citro2d 1.7.0, installed
under `/opt/devkitpro` (the official CDN returned 403; packages came from the
Leseratte mirror, and crtls were built from devkitPro commit `1c0c102`). `makerom`
0.18.4 and `bannertool` 1.2.0 (linux-x86_64) are on `$(DEVKITPRO)/tools/bin`.

```
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make cia
```

Both succeeded. `toontown3ds.3dsx` is 11 MB, `toontown3ds.elf` is 33 MB,
`toontown3ds.cia` is 9.8 MB. Zero warnings in `source/`. The linker still prints the
existing devkitARM `crtn.o` note about a missing `.note.GNU-stack` section. The
loading screen's `Models` type was a nested class in the header and a different
type in an anonymous namespace, so `zone_load_screen.cpp` did not compile;
`ZoneLoadScreen::Models` is now the nested class, and `<new>` supplies `std::nothrow`.
`uint32_t` is `unsigned long` in this newlib, so the load-profile `printf`s cast to
`unsigned`. The host retain test was rebuilt with the same `g++ -Werror` line and
printed `retain: hidden chunks stay resident, parked detail returns without a reload`.

Checked against the pinned Open Toontown sources (commit `2b366a23`, fetched read-only;
`ref/open-toontown` is an empty gitlink here):

- Squirt: `DistributedBattleBaseAI.__makeMovie` sends `setMovie` then
  `setState('PlayMovie')`. `movieDone` is ignored unless the FSM is already in
  PlayMovie, and a failed send used to be marked delivered. The client now rebuilds
  the movie if `setMovie` arrives late and resends `movieDone` once a second until
  the phase changes. A squirt with no resolved suit still shows a miss. The spray
  cue (`squirt_flower_hit` / `squirt_glass_hit` / `squirt_gun_hit`) plays when the
  projectile leaves, and a miss plays the miss cue. Suit attacks announce
  `CogAttackInfo.name`. `encntr_general_bg` starts with the battle and the place
  track returns when it ends. Those `.tsnd` files are the SD bake
  (`bake_audio.py` `BATTLE_ASSETS`); this tree does not contain them.
- Run: `OTPGlobals.ToonForwardSlowSpeed` is 6, not `0.4 * 20`. B at full stick was
  exactly `RunCutOff` (8) and `Toon.setSpeed` uses `>=`, so walk played the run cycle.
- Tunnel: exits use the collided feet. The unpushed probe is used only when it does
  not cross a camera wall. Ending a battle inside a trigger does not zone-change
  until the toon has walked clear of it.
- Toon HQ exit: the walk-out is local -Y. If that camera ray hits within 6 units and
  +Y is open, the door heading is flipped 180 degrees before the toon is placed.
- Doors: both baked leaves swing about the origin. The old hinge offsets
  (3.591, 0, 3.913) and (-3.577, 0, 3.073) are gone.
- Desk: `TTLocalizer.LeaderboardTitle` is `Toon Platoon` with no question mark
  (`DistributedHQInterior.buildTitleRow`, SignFont / MickeyFont). The client string
  was already that. MickeyFont is not in the RomFS font set (only ImpressBT), so the
  title is still ImpressBT. No extra character was added.
- LOD: remote toons inside 120 units stay at LOD 500. The local DNA look is pinned
  and is not released when `inZone()` goes false.

## 2026-10-30 - rebase onto the view budget, MickeyFont in RomFS

Build: `cursor/fast-streaming-0b72` rebased onto `a6f33b0` (`cursor/view-budget-2097`).
Parent of the streaming commit is that view-budget commit. Draw cap stays 130.
**No Azahar and no hardware.** Azahar 2127 still needs Qt 6.8 and FFmpeg 7. Host
microseconds are not 3DS frame times. There are no baked `.tz` files in this tree,
so `tools/zone_test/zone_test.cpp` was compiled with `g++ -Werror` but not run on
2000/1000/2100.

```
g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make cia
```

The retain test printed `retain: hidden chunks stay resident, parked detail returns without a reload`.
A v2 chunk that already has its near mesh stays at LOD 0 past `lodKeep`; the far
mesh is not loaded over it. `make -j4` and `make cia` succeeded. `toontown3ds.3dsx`
is 11 MB, `toontown3ds.elf` is 33 MB, `toontown3ds.cia` is 9.8 MB. Zero warnings in
`source/`. The linker still prints the existing `crtn.o` note about a missing
`.note.GNU-stack` section.

How the two branches meet:

- A chunk that already has its near mesh keeps that mesh when it leaves the cone.
  `Zone::draw` submits the cone, nearest first, and stops at 130 draws and 15k
  triangles. Culled near meshes count toward the retain budget (Old 3DS 6/8 MiB)
  and are evicted only when that budget is full; the far mesh is then allowed to
  load. They are not swapped in while the near mesh is still resident.
- The loader thread calls `ModelStaging::read` (one span of vertices, indices and
  inline textures). The main thread `pump`s about 10 ms of GPU upload per
  `Zone::update`. Zone jobs do not call `Model::loadFrom`, so a chunk is not
  uploaded twice. Street and playground arrival keeps the loading card and does
  not call `finishLoading`. Boss and cogdo still call `finishLoading`; each
  `update` inside it only uploads a slice.
- The gameplay fixes from `ce06773` are still in the tree (squirt `movieDone`
  retry, battle music hook, LOD pin, B walk speeds, tunnel latch, HQ heading
  flip, door swing).

MickeyFont: `tools/pipeline/bake_mickey_font.py` rasterized
`phase_3/models/fonts/MickeyFont.bam` (resources `d00df01`) through the palette
`phase_3_palette_2tmlc_1.rgb` into `romfs/baked/fonts/mickey.bcfnt` (33,276 bytes,
49 glyphs, 256×256 A4, cell 31×31, baseline 23). The bam has no lowercase.
`a-z` map onto `A-Z`, which is what Panda's TextNode does with this StaticTextFont,
so the desk string `Toon Platoon` is drawn in the sign letters. The sheet is A4,
so the fill and the dark outline are one silhouette tinted by the title colour
`(0.5, 0.75, 0.7)`. The stock two-tone stroke is the texture luminance and is
not a separate pass. The HQ title uses this font; other UI text stays ImpressBT.
`ref/resources` is an empty gitlink here, so the bake was run from a temporary
copy of those two files. The earlier desk note in this log (ImpressBT only) is
superseded by this entry.

## 2026-10-30 - warm ring, in-cone far meshes, 12 MB headroom

Integrated Azahar of #2 + #5 + #7 + #6 at `7e4b6dd` failed on Old and New 3DS
(street card never finished, distant scenery dropped, card held for the warm
ring, New street free memory 6.2-6.7 MB). This entry is the host and devkitARM
check of the fix on top of that commit. **No Azahar and no hardware.** Azahar
2127 still needs Qt 6.8 and FFmpeg 7. The 8f1ca83 / 2f40267 SHAs are not in this
clone; the same two rules are implemented here.

```
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -I source \
  -c -o /tmp/zone_test.o tools/zone_test/zone_test.cpp
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make cia
```

`/tmp/retain_test` printed:

```
cone: at hall lod 0/1 draws 131 tris 131
cone: at shop lod 1/0 draws 2 tris 2
retain: hidden chunks stay resident, parked detail returns without a reload
retain: warm uploads publish, in-cone far meshes are not dropped
```

The host loader no longer marks a chunk resident inside `queueLoad`. `completeLoads()`
publishes the queued read, which is what `update()` does on device when a job
finishes. A warm upload stays resident, `warming()` stays true until that publish,
and shrinking the retain cap during preload does not evict the warm hold. The next
update evicts it and does not queue it again. A 130-draw hall plus a one-draw shop
in the cone submits 131 draws (the shop is not skipped). Walking onto the shop
demotes the hall to its far mesh (2 draws). There are no baked `.tz` files here, so
`tools/zone_test/zone_test.cpp` was compiled with `-Werror` and not run on
2000/1000/2100.

`make -j4` and `make cia` succeeded with zero warnings in `source/`.
`toontown3ds.3dsx` is 11 MB, `toontown3ds.elf` is 33 MB, `toontown3ds.cia` is 9.8 MB.
The linker still prints the existing `crtn.o` note about a missing
`.note.GNU-stack` section.

What changed:

- A finished warm-ring upload is kept. `makeRoom` does not evict a warm hold while
  preload is in progress, and `warmAround` only queues chunks that fit in the
  retain budget including bytes already in flight.
- `Place::streamReady` is the cone plan (`!loading()`). The card drops then. The
  per-frame `Place::update` keeps warming the ring. `finishLoading` (boss / cogdo)
  also waits for the cone only.
- Inside the cone, `Zone::draw` submits every resident chunk. The 130-draw / 15k
  cap still decides near upgrades. A resident near mesh inside `lodKeep` stays.
  Past `lodKeep`, it is demoted to the far mesh when it no longer fits, and that
  far read is allowed to replace it. A near mesh outside the cone is still not
  replaced by the far blob.
- Retain is 4 MiB geometry / 4 MiB textures on Old 3DS and 5 / 5 MiB on New 3DS.
  On device, non-cone chunks are evicted while `linearSpaceFree()` is under 12 MB.
  In-cone chunks are not evicted to make that floor. Not measured on Azahar.
## 2026-10-30 - follow-camera sphere cast (host only)

- **Target:** host `g++` (Ubuntu 13.3.0), `tools/collision_test/run_camera_sphere.sh`.
  Not Azahar and not hardware. This VM has no `DEVKITARM`, so `source/world/player.cpp`
  was not cross-compiled and no frame, heap, or VRAM numbers exist for this change.
- **Result:** PASS, 0 failures. A 1.75-radius sphere stops short of a camera wall
  (`t=0.325` on a 10-unit segment; the centre ray still reports `t=0.5`). A prop beside
  the ray and a wall in the next 8-unit cell, both misses for the centre ray, are hits
  (`t=0.40373` and `t=0.21870`). A WALL-flag slab is ignored. An infinite camera plane
  matches the wall, including a start already inside the solid half (`t=0`). Approach
  from outside the grid is `t=0.43750`.
- **Not claimed:** the follow camera on a 3DS or in Azahar. `Renderer::kNear` is still
  1.0 (comment only). The zone baker and terrain meshes were not touched.
- **How to verify in Azahar (Old 3DS) or on hardware:**
  1. `make` with devkitARM. Expect zero warnings in `source/`.
  2. Stand against a TTC building and an interior wall. Orbit with L/R. The lens should
     stop short of the surface, then ease back out once the way is clear. A blurry
     solid should not fill one side of the view.
  3. Raise the 3D slider. Both eyes share `kNear` through `Mtx_PerspStereoTilt`. The
     wall should stay outside the frustum corners.
  4. Talk to an NPC. The shot should still look at the NPC; the lens pulls in only
     when a camera solid lies between the head and the desired eye.

## 2026-10-30 - card reads the far mesh, dock signs stay near

Build: `cursor/cone-card-bytes-0b72` on `integ/r6` (`929719b`). Host `g++` and
devkitARM only. **No Azahar and no hardware.** Azahar 2127 still needs Qt 6.8 and
FFmpeg 7. There are no baked `.tz` files in this tree, so `tools/zone_test/zone_test.cpp`
was compiled with `g++ -Werror` and not run on 2000/1000/2100. The 3.17 s / 1.8 s
card times are the user's Azahar numbers for `929719b`; this host does not remeasure them.

```
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -I source \
  -c -o /tmp/zone_test.o tools/zone_test/zone_test.cpp
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
```

`/tmp/retain_test` printed:

```
cone: at hall lod 0/1 draws 131 tris 131
cone: at shop lod 1/0 draws 2 tris 2
retain: hidden chunks stay resident, parked detail returns without a reload
retain: warm uploads publish, in-cone far meshes are not dropped
card: far mesh drops the card, near streams after
sign: lod ground/filler/letters 0/1/0 draws 17 tris 17
cell: no camera lod 0/1/-1 draws 120 tris 120
```

`make -j4` linked `toontown3ds.3dsx` (11 MB) and `toontown3ds.elf` (33 MB) with
zero warnings in `source/`. The linker still prints the existing `crtn.o` note
about a missing `.note.GNU-stack` section. `make cia` stops in
`tools/banner/build.sh` because `ref/resources` is an empty gitlink here. The
CIA was packed with the makefile's `makerom` line from that elf and the committed
`meta/banner.bnr`. `toontown3ds.cia` is 11 MB.

What changed, and why this default:

- The profiled cost is the SD read (~330 ms per ~500 KB near chunk). Upload is
  4-6 ms/frame. Packing cone chunks together would only remove seeks. Another
  compressor needs a decoder this runtime does not have, and the textures are
  already ETC1. Splitting textures off the geometry would drop the card onto an
  untextured frame, and sign letters are a texture. The v2 file already stores a
  vertex-coloured far mesh. The card (`Place::streamReady` / `Zone::cardPending`)
  now waits for that far mesh of each in-cone chunk. The loader does not start a
  near read until those far meshes are resident, so a 500 KB near job cannot
  occupy a slot the card still needs. Near upgrades, including sign letters,
  continue on the loader thread after the card, in the same upload slices.
  `finishLoading` (boss / cogdo) still waits for the full plan. This host cannot
  say the 2100 card is now ≤2 s or the 1000 card ≤1.5 s; that needs the baked
  zones and Azahar.
- Donald's Dock letters. A chunk with a decal on `palette_2tmlc` (MickeyFont) is
  a sign. On Old 3DS `lodNear` is 160, which left the far-right building on the
  far mesh (14 faint triangles). A sign inside the cone and inside twice
  `lodNear` (320 Old / 520 New) now takes a near slot ahead of a generic chunk.
  It still stops at 130 draws, 15k triangles and the retain cap. The host fixture
  puts the sign at 200 (past 160) and a 120-draw filler at 80: the sign stays at
  lod 0, the filler at lod 1, 17 draws. Toon Hall is still both halves near
  (the earlier cone lines: hall lod 0, 131 draws with the shop).
- `zone_test.cpp:52` is a real host failure, not a new cone limit. With no camera
  the points loop counts the whole cell. Near upgrades stop at 130 draws / 15k
  triangles, then the remaining far meshes were added with no ceiling, so the
  cell could pass the file's 150-draw / 15k-triangle far-set cap. The device
  calls `setCamera` before `update`, and that path still draws every in-cone
  chunk. The no-camera plan now leaves out a chunk whose far mesh would pass
  15k triangles or 150 draws. The assert is unchanged. The host fixture is three
  chunks of 80 near / 40 far: resident lods 0, 1, and not loaded, 120 draws and
  120 triangles.

## 2026-10-31 - near reads overlap the far card, dock signs fit the cap

Build: `cursor/cone-card-bytes-0b72` on `integ/r6`, on top of `aa080b2`. Host
`g++` / `clang++` and devkitARM only. **No Azahar and no hardware.** There are
no baked `.tz` files in this tree, so `tools/zone_test/zone_test.cpp` was
compiled with `g++ -Werror` and not run on 1000/2000/2100. The 2.47 s / 1.57 s
card times and the faint Old 3DS dock sign are the user's Azahar notes for
`aa080b2`; this host does not remeasure them.

```
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
clang++ -std=c++17 -stdlib=libstdc++ -Wall -Wextra -Werror -Wunused-const-variable \
  -fno-rtti -fno-exceptions -I source -c -o /tmp/zone_clang.o source/world/zone.cpp
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -I source \
  -c -o /tmp/zone_test.o tools/zone_test/zone_test.cpp
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
```

`/tmp/retain_test` printed:

```
cone: at hall lod 0/1 draws 131 tris 131
cone: at shop lod 1/0 draws 2 tris 2
retain: hidden chunks stay resident, parked detail returns without a reload
retain: warm uploads publish, in-cone far meshes are not dropped
card: far mesh drops the card, near streams after
sign: lod ground/filler/letters 0/1/0 draws 17 tris 17
cell: no camera lod 0/1/-1 draws 120 tris 120
overlap: card 0 queued 2 lod 1/-1
sign: room lod 0/1/0/-1 draws 17 tex 64
keep: walked lod 1/0 draws 100 tris 100
```

`make -j4` linked `toontown3ds.3dsx` (11 MB) and `toontown3ds.elf` (33 MB) with
zero warnings in `source/`. The linker still prints the existing `crtn.o` note
about a missing `.note.GNU-stack` section. `make cia` stops in
`tools/banner/build.sh` because `ref/resources` is an empty gitlink here. The
CIA was packed with the makefile's `makerom` line from that elf and the committed
`meta/banner.bnr`. `toontown3ds.cia` is 11 MB.

What changed, and why this default:

- Near reads are no longer gated on every in-cone far mesh. The walk is the cell
  underfoot, then `lodMust`, then screen-space size, then distance. A chunk that
  already has its far mesh queues its near read before a smaller chunk's far
  read. One new near read is started per frame, and one near upload is published
  per frame, so four far-to-near swaps do not land on the frame the card drops.
  The card-drop frame also laps the place section before it returns; that tail
  was what the profiler called `other`. `finishLoading` still waits for the full
  plan. This host cannot say full detail is back to r6's ~6.1 s, or that the
  ~133 ms hitch is gone; that needs Azahar.
- The card waits for the in-cone prefix whose projected area is 80% of the cone,
  always including the cell and `lodMust`, plus any chunk at least 20% of the
  largest. That is the byte cut for the 2 s / 1.5 s targets: the tail of small
  props is not on the critical path. Prefetching the destination during the
  teleport would read it in the departure zone, and packing far meshes together
  only removes seeks; the measured cost is sequential SD throughput. The host
  fixture is a large chunk with an empty far mesh in front of a small one: the
  large chunk's near read is queued in the same update as the small chunk's far
  read, and the card does not wait on the small chunk.
- Donald's Dock letters. Sign priority already skipped `lodNear`; it still had
  to pass `fits`, and the running texture total included out-of-cone far meshes
  plus generic near upgrades (Old retain is 4 MiB, the draw cap is 130). Those
  out-of-cone far textures are no longer charged against the upgrade. If a sign
  still does not fit, the smallest generic near mesh (not the cell, not
  `lodMust`, not a sign already taken) is demoted until it does. The host
  fixture sets retain textures to 5,500 bytes, puts a 5,440-byte texture behind
  the camera, and a 120-draw filler inside `lodNear`: the sign stays at lod 0,
  the filler at lod 1, the hidden chunk is not loaded, 17 draws and 64 bytes of
  texture. Toon Hall is still the cone lines above (hall lod 0, 131 draws).
- `kLinearHeadroom` (12 MiB) now lives next to the device upload budget, which
  is the only code that reads it. Host `clang++ -Wunused-const-variable -Werror`
  compiles `zone.cpp` clean. The 12 MiB floor is unchanged.
- `zone_test.cpp:52` still cannot be run here (no `1000.tz`). The failure mode
  after the first sample is a near mesh already resident inside `lodKeep`: the
  points loop does not unload, and `keepNear` bypassed the 15k / 150 ceiling.
  With no camera that ceiling now applies to `keepNear` too. The camera path is
  unchanged, so Toon Hall can still sit past 130 draws. The host fixture walks
  from a 90-draw near mesh to a chunk 100 units away and lands at lods 1/0,
  100 draws, 100 triangles. The assert in `zone_test.cpp` is unchanged.

## 2026-10-31 - close chunks read near, in-view meshes stay up

Build: `cursor/cone-card-bytes-0b72` on `integ/r6`, on top of `22a83f5`. Host
`g++` / `clang++` and devkitARM only. **No Azahar and no hardware.** There are
no baked `.tz` files in this tree, so `tools/zone_test/zone_test.cpp` was
compiled with `g++ -Werror` and not run on 1000/2000/2100. The Round 8 Azahar
notes for `22a83f5` (Old 2100 card 1969 ms, 1000 cards 1366/1367 ms, crisp Old
DD sign, and the six failures below) are the user's measurements. This host
does not remeasure them.

```
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
clang++ -std=c++17 -stdlib=libstdc++ -Wall -Wextra -Werror -Wunused-const-variable \
  -fno-rtti -fno-exceptions -I source -c -o /tmp/zone_clang.o source/world/zone.cpp
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -I source \
  -c -o /tmp/zone_test.o tools/zone_test/zone_test.cpp
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
```

`make -j4` linked `toontown3ds.3dsx` (11 MB) and `toontown3ds.elf` (33 MB) with
zero warnings in `source/`. The linker still prints the existing `crtn.o` note
about a missing `.note.GNU-stack` section. No CIA was packed in this pass.

`/tmp/retain_test` printed:

```
cone: at hall lod 0/1 draws 131 tris 131
cone: at shop lod 1/0 draws 2 tris 2
retain: hidden chunks stay resident, parked detail returns without a reload
retain: warm uploads publish, in-cone far meshes are not dropped
card: cell reads near, distant far still drops the card
sign: lod ground/filler/letters 0/1/0 draws 17 tris 17
cell: no camera lod 0/1/-1 draws 120 tris 120
overlap: card 1 queued 2 lod -1/-1
sign: room lod 0/1/0/-1 draws 17 tex 64
keep: walked lod 1/0 draws 100 tris 100
cap: old lod 1/-1 draws 136 tris 136
cap: new draws 136 tris 136
sign: crowd lod 0/1/1/0 draws 18
hold: shown lod 0 queued 4
hold: published lod 0/1 draws 41
```

What changed, and why this default:

- An in-view mesh is not evicted and not swapped for an empty lod. `makeRoom`
  and the 12 MiB loop skip a chunk `draw` can submit. A demotion to the far
  mesh queues that read and keeps the shown mesh (`keepHigh`) until the upload
  is published. The Old 2100 drop from 73 draws to 28 was that hole. This host
  cannot say the street no longer blobs.
- The cell and any chunk inside `lodMust` whose plan is the near mesh skip the
  far read. Distant chunks still read far first, and those far reads take
  loader slots before the close near reads, so the card is not stuck behind a
  500 KB near mesh. One distant near upgrade is still started per frame.
- The card prefix is the distant in-cone chunks walked by projected area until
  80% of that area, plus a chunk at least 20% of the largest. `lodMust` is not
  forced in. New's larger lod radius was the extra card bytes. This host cannot
  say the New 2100 card is now ≤2 s.
- `ModelStaging::pump` copies and flushes each texture in 64 KB slices inside
  the 10 ms budget. The 133 ms hitch was one 566 KB near upload finishing in a
  single pump. This host cannot time that on Azahar.
- Sign demotion runs for the one letter chunk with the largest projected area.
  The host crowd is ground plus three signs past `lodNear`: only the large one
  is near (lods 0/1/1/0, 18 draws). Donald's Dock's single on-screen building
  is still the sign fixture (lods 0/1/0, 17 draws).
- Near upgrades still stop at 130 draws. The running total, far meshes
  included, now stops at 150 draws and 15k triangles on the camera path as
  well. `keepNear` bypasses 130 only for a resident mesh inside `lodMust`, and
  only up to 150. The host cap fixture is eight chunks of 20 near / 16 far:
  lods end `…/1/-1`, 136 draws on Old and on New. `zone_test.cpp:144` is
  unchanged and was not run (no `1000.tz`). Toon Hall is still the cone line
  above (hall lod 0, 131 draws with the shop far mesh).

## 2026-10-31 - shown meshes stay up, uploads slice, two signs

Build: `cursor/cone-card-bytes-0b72` on `integ/r6`, on top of `85d5d9d`. Host
`g++` / `clang++` and devkitARM only. **No Azahar and no hardware.** There are
no baked `.tz` files in this tree, so `tools/zone_test/zone_test.cpp` was
compiled with `g++ -Werror` and not run on 1000/2000/2100/12000. The Round 9
Azahar notes for `85d5d9d` (2100 card 1568 ms Old / 1233 ms New, 1000 card
731 ms, dd_far host draws 67, and the five failures below) are the user's
measurements. This host does not remeasure them.

```
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
clang++ -std=c++17 -stdlib=libstdc++ -Wall -Wextra -Werror -Wunused-const-variable \
  -fno-rtti -fno-exceptions -I source -c -o /tmp/zone_clang.o source/world/zone.cpp
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -I source \
  -c -o /tmp/zone_test.o tools/zone_test/zone_test.cpp
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM make -j4
```

`make -j4` linked `toontown3ds.3dsx` and `toontown3ds.elf` with zero warnings in
`source/`. The linker still prints the existing `crtn.o` note about a missing
`.note.GNU-stack` section. No CIA was packed in this pass.

`/tmp/retain_test` printed:

```
cone: at hall lod 0/1 draws 131 tris 131
cone: at shop lod 1/0 draws 2 tris 2
retain: hidden chunks stay resident, parked detail returns without a reload
retain: warm uploads publish, in-cone far meshes are not dropped
card: cell reads near, distant far still drops the card
sign: lod ground/filler/letters 0/1/0 draws 17 tris 17
cell: no camera lod 0/1/-1 draws 120 tris 120
overlap: card 1 queued 2 lod -1/-1
sign: room lod 0/1/0/-1 draws 17 tex 64
keep: walked lod 1/0 draws 100 tris 100
cap: old lod 1/-1 draws 136 tris 136
cap: new draws 136 tris 136
sign: crowd lod 0/0/1/0 draws 32
hold: shown lod 0 queued 4
hold: published lod 0/1 draws 41
blob: card draws 96 resident 8
blob: after walk draws 96 queued 12
sign: landmark lod 0/1/0 draws 17 tex 64
once: queued 3
tri: lod 0/1 draws 11 tris 12001
```

What changed, and why this default:

- The cap was booking the planned near cost. After the card, walking into
  `lodNear` cleared published fars from the cone while those nears were still
  queued, and `draw` / `recount` then submitted only the chunks that remained.
  The live total is the mesh on screen. A published far stays in the cone, and
  is not evicted, until its near replacement is published. The host street is
  eight chunks: 96 draws at the card, still 96 after the walk, with a near read
  queued and every lod unchanged (`blob:` lines). This host cannot say the
  Azahar 2100 view stays at 70 draws.
- `ModelStaging::pump` copies and flushes vertices and indices in 64 KB slices,
  same as textures, and returns after allocating the buffers so the copy is not
  in that call. A tick that does not move during memcpy still ends the pump
  after one 64 KB slice; `Zone::update` then spends no more of the 10 ms budget
  that frame. The hitch log threshold is 50 ms (`prof: hitch`). This host cannot
  time the post-card frame on Azahar.
- Sign rank is letter-batch count times projected area, divided by draws. The
  denser sign is upgraded first; a second sign is upgraded only if it still
  fits 130 draws and the retain cap. The host crowd is now lods 0/0/1/0 (32
  draws): the large sign and the closer small sign, not only the large one.
  The landmark fixture is a close building with one decal and a farther
  all-letter sign under an 80-byte texture cap: lods 0/1/0, the far sign near,
  17 draws, 64 bytes of texture. Donald's Dock was not remeasured.
- Both caps apply to the submitted set. `keepNear` requires the 15k triangle
  cap as well as 150 draws. `recount` and `draw` skip a chunk that would pass
  either cap, and they do not submit a v2 chunk the plan dropped. The host tri
  fixture is 10 draws / 12,000 tris near: the second chunk stays far (lods
  0/1, 11 draws, 12,001 tris). `zone_test` matches `2000.tz`, `1000.tz` and
  `2100.tz` by path suffix, so `12000.tz` no longer takes the hall camera, and
  the 2100 check includes `street_far`. Those files are not in this tree.
- A choice-0 chunk outside the card reads its near mesh only. A chunk that
  already has a read in flight is not queued at the other lod. The host once
  fixture queues 3 reads (cell near, tail near, card far) and one more after
  the card far publishes (the card's near). The overlap fixture is unchanged:
  the distant card chunk still reads far first (`queued 2`).

## 2026-10-31 - Round 11 streaming (host / devkitARM only)

Branch `cursor/cone-card-bytes-0b72`. **No Azahar run** in this pass.

```
DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM nice -n 19 make -j4
g++ -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions -fsanitize=address,undefined -I source \
  -o /tmp/retain_test tools/zone_test/retain_test.cpp source/world/zone.cpp \
  source/world/collision.cpp && /tmp/retain_test
```

`make -j4` linked `toontown3ds.3dsx` with zero warnings in `source/`.

`/tmp/retain_test` (when built on a host with libstdc++):

```
jump: card draws 128 floor 102
jump: min draws 128 after replan
once: queued 3
blob: card draws 96 resident 8
blob: after walk draws 96 queued 12
```

Round 11 changes: far stand-ins stay in-cone through replan until near publish;
choice-0 reads far-first outside cell/`lodMust`; ~2 s eviction pin on planned
chunks and in-flight reads; recount/draw admit near before far (stand-ins before
generic far under 150 draws); Old signPick chunks get `setTextureLodBias(-1)`;
8 ms upload budget and two publishes per update; `run.py` no longer requires
three floor walk points.


## 2026-11-02 - 3ds-toons lane round 3 (Azahar headless, Old + New 3DS)

Branch `claude/3ds-toons-interiors` (PR #11). Local server on port 31300. Azahar via
the lane's headless scripts (Xvfb, null audio). Emulator timing only; no hardware run.

| Run | Model | Result | fps (last stats) | heap / linear free / VRAM free |
|---|---|---|---|---|
| Full Make-a-Toon, Toontorial, TTC (tut3_old) | Old | flow complete, no faults or PARSE lines | 29.9 | 3329K / 15778K / 4194K |
| Same (tut3_new) | New | flow complete; Tom's angry, sad and surprised eyes seen | 29.9 | 3328K / 15778K / 4194K |
| Interiors, 47 poses (int1/int2_new) | New | every room type matches the Old sweep; sign lettering correct | 29.9 | 1819K / 18849K / 4194K |
| GUI sweep, 59 steps (gui_new) | New | tabs, SpeedChat, every book page, quest posters | 29.9 | 3451K / 14125K / 4194K |
| Cog showcase, 32 types + splats (cogs_new) | New | splat colours right; most heads missing (cache bug, fixed in 772cb18) | 29.9 | 2195K / 14571K / 4194K |
| Cog showcase after 772cb18 (cogs2_old) | Old | all 32 types with heads, eviction logged | 29.9 | 2195K / 14679K / 4194K |
| Toon showcase, 34 heads (toons_old/new, toons2_old) | Old + New | every species with its DNA clothes | 25-27 while loading | 2207K / 14669K / 4194K |

Fixed this round: QuestPoster art, Cog-death explosion flipbook, squirt hit splat, white
splat bake, Cog head and clip cache eviction. The Cog showcase draws 141-150 draws and
16.5k triangles with 4 Cogs plus all splats in view (test-only load above the envelope).

## 2026-11-02 - 3ds-toons lane round 4 (Azahar headless, Old + New 3DS)

Branch `claude/3ds-toons-interiors` (PR #11) at 7a9e1b5 (merge of origin/feature/3ds-visual-fixes 3433d79).
Local server on port 31300, zone data from lane B's current bake. Emulator timing only; no hardware run.

| Run | Model | Result | fps (last stats) | heap / linear free / VRAM free |
|---|---|---|---|---|
| Online interiors with the AI's NPCs, 20 poses (npc_old) | Old | every TTC room type plus MM, DL and DD rooms; every clerk, HQ officer and Toon Hall NPC present with nametag, DNA colours and clothes | 29.9 | 3098K / 16844K / 4194K |
| Same (npc_new) | New | matches Old view for view | 29.9 | |
| Full Make-a-Toon, Toontorial, TTC (tut5_old) | Old | flow complete, no faults or PARSE lines | 29.9 | 3329K / 14835K / 4194K |
| Same (tut5_new) | New | flow complete, no faults | 29.9 | 3330K / 14835K / 4194K |
| Cog showcase, 32 types (cogs3_new, r3w build) | New | every type with its head after 772cb18 | 29.9 | 2195K / 14678K / 4194K |
| Fishing (fish2_old / fish2_new, r3w build) | Old + New | cast, bite, catch card, bucket and jar art | 29.0 | 3451K / 13672K / 4194K |
| Toon showcase close, 34 heads (toons2_new) | New | every species with DNA colours and clothes; grey default body only for about 1 s while parts load | 29.9 | |

Not changed this round: no code fix was needed. Open: no hardware run; expression muzzles are not swapped (no QuestScript uses them).

## 2026-11-20 - 3ds-visual QA-20261119-19 fixes (Azahar headless, Old + New 3DS)

Branch `feature/3ds-visual-fixes`, app built at 8dc7ff5 (C++ unchanged after it). Azahar on
Xvfb (software GL), offline autotest `view:` / `pose:` steps, no server. Emulator timing only;
no hardware run. Evidence: `/workspace/shots/3ds-visual/r59-qa/`.

| Run | Model | Result | fps (settled) | heap / linear free / VRAM free |
|---|---|---|---|---|
| Fidelity gate, 8 views (gate3, `tools/fidelity/run_gate.sh`) | Old + New | compare_views exit 1: 5 PASS; ttc_near / street_near / dd_near texture detail 635 / 468 / 411 < 1.3x r11 (785 / 482 / 471); street_near Old 74 draws < 0.9 x New 84 | 29.9 | 2.4-2.6 MB / 11.5-13.6 MB / 4194K (Old) |
| Tunnel + DG/DL HQ sign poses (`tools/fidelity/poses/tunnels_hq_signs.txt`) | Old + New | all 10 poses shot | 29.9 | |
| Gag tab, no server (gagmem) | Old | `inventory_gui.ttm` 384 KB linear, resident from boot; 17.9 MB linear free after boot, 14.75 MB in the playground (2.75 MB over the 12 MiB street floor) | 27.9 | 3.6 MB / 14.75 MB / 4194K |

- Near detail: the stock assets rendered at the same camera and lens
  (`tools/fidelity/stock_detail.py --fovy 55`) score 382 / 205 / 225, so the captures already
  hold 1.66x / 2.28x / 1.83x the stock Laplacian detail and match the stock frames by eye.
  The 1.3x r11 bar asks for more detail than the source textures have; not claimed.
- street_near draws: Old keeps chunks 6 and 54 at their far mesh (past Old's lodNear 160;
  their near atlases would pass Old's 6 MiB texture retain), New draws them near. Frames are
  identical (SSIM 1.000, 0.0% pixels differ). Not claimed.
- Facility (31 rooms) and boss (4) sweeps: every frame passes `sweep_check.py`. The void
  measure ignores background gaps under 3 px: stock Panda blends M_dual foliage edges over the
  background while the bake alpha-tests them, which had failed 9 Bossbot hedge / tree frames
  at +5-7% void with no geometry missing.

## 2026-11-22 QA-20261119-84 ruling (a): zone 2100 c150, ttc/dd KNOWN GAP (Azahar Old + New, emulator)

- Build: toontown3ds.3dsx c74217ac (source unchanged since 04560e4). Data: 2100.tz rebaked with c150
  (r1.0, 150%, t0, clamped); 2000 / 1000 unsharpened. Old 3DS and New 3DS modes, emulator, fresh views.
- fps / heap / linear / VRAM at the view steps (gate4 logs): ~29-30 fps, heap ~8089K, linfree ~11361K,
  vramfree ~4194K (ttc_tree step, Old log line); full logs in the lane QA pack.
- street_near: (a) 271 = 1.39x stock, (b) 1.16x, (c) 1.11x, (d) 0.92x: all four pass.
- ttc_near (1.09x / 0.62x / 1.01x / 1.49x) and dd_near (1.12x / 0.66x / 1.03x / 1.11x) are held at their
  KNOWN GAP floors, not waived (`docs/3ds-near-detail.md`).
- Issue: ttc_tree tile ssim 0.786 (min 0.85): Old and New sampled different phases of the pet shop window
  fish loop. Not caused by this change (2100 only); gate exit 1. Open.
- Facility (31 rooms) and boss (4) sweeps re-run fresh: all pass. groups.dc hash unchanged.

## 2026-11-23 ttc_tree fish phase pinned on view/pose steps (Azahar Old + New, emulator)

- Build: toontown3ds.3dsx sha256 a8d32845fb332edee0cb21ddd53d41c857ddb84c20d5b5ea5b00a28ddeb816b6
  (source 581360c). `AnimProps::holdTime(0)` on autotest labels `view:` and `pose:` only.
  Logs show one `animprops: autotest hold 0.000s` per view step. Audio null (no /dev/snd, volume 0).
  Emulator only. No hardware numbers.
- Cause, unfixed binary 742653b0caa37684, same zone 2000: official ttc_tree grabs (both 7993 ms
  into the step) ssim 0.994, min tile 0.823 (tile 5), px>30 0.36%. Masking the differing box
  (local analysis only) makes ssim 1.000 and min tile 1.000. The differing pixels are the
  pet-shop fish bowl and the sign under it. Numbers in `qa/ttc-tree-cause.txt`.
- Pinned ttc_tree, three captures: oldp1 vs newp1 and oldp2 vs newp1 both ssim 0.999227,
  min tile 0.970837 (tile 13), px>30 0.028%. oldp1 vs oldp2 is identical. The fish bowl has
  0 px >8. Residual 80 px are the pet-shop sign (x 262-289, y 69-77) plus one pixel at
  (220, 162); the same residual on both Old runs.
- Full gate run 1 (`tools/fidelity/run_gate.sh`, 550 s, logs in `qa/gate1/`): compare_views
  exit 1. ttc_tree PASS ssim 0.999 min tile 0.971 draws 115/115. street_near frames are
  identical and the draw waiver applies (Old far chunks 6/54, 74/84 draws). The stock check
  fails: street_near PNG matches STOCK_PIN, ttc_near and dd_near do not (llvmpipe, two
  renders byte-identical to each other, clock and extra frames do not change them). Because
  the stock dir is rejected, the official log does not score the near columns and does not
  print the KNOWN GAP lines.
- Scoring the same shots against that local stock anyway (not the official result, see
  `qa/gate1/columns-stock-pin-bypassed.txt`): street_near (a) 271 = 1.39x stock and above r11
  167, (b) 1.16x, (c) 1.11x, (d) 0.92x, all four pass. ttc_near (a) 442 holds the floor,
  (b) 0.58x fails 0.62, (d) 1.50x fails 1.49. dd_near (a) rounds to 257 and fails floor 258
  (raw 256.877, stable across the last six grabs, Old and New equal); (b) 0.66x and (d) 1.11x
  hold. The KNOWN GAP lines do print in that bypassed score, and the view fails.
- fps at the view steps ~28-30 after the first hitch. ttc_near Old: heap 5869K, linfree 14395K,
  vramfree 4194K once streaming settled. Not a hardware measurement.
- Facility sweep: 31 rooms, 340 frames, all PASS. Boss sweep: vp/cfo/cj/ceo, 64 frames, all PASS.
  `qa/sweeps.txt`. groups.dc is not in the pinned open-toontown tree, so
  7430afc3ffd9cd9beb9ef1b8e7e135fccf16b4a283200ca19601551eabbd5039 was not confirmed
  (`qa/groups-dc.txt`).
- The overall gate is not green. Runs 2 and 3 were still in progress when this entry was written.

- Gate 2 (WIP, stopped for usage cap): compare_views exit 1, same stock-pin failure. ttc_tree ssim 0.999 min tile 0.971. Logs in qa/gate2/. Gate 3 was still running and is not in this commit.

## 2026-11-23 box gates and sweeps on 53b7805 (Azahar Old and New 3DS mode, Linux/Xvfb, emulator)
- Source 53b780561562657a7f4f0efe05f6f3425fa59906, app sha256 d29e005392b6520e4fa69ce7e5ff364ca4fa1017efc141314fa43a470a41f33c,
  TT_RESOURCES d00df01af876cc9c5d1a22329f394a9a50245e9c. No code change since 53b7805.
- Stock on this box matches STOCK_PIN (ttc_near, street_near, dd_near PNGs and render_sha256), so the
  official scorer accepts it. The cloud llvmpipe stock mismatch is a rig difference.
- Full gate three times (`tools/fidelity/run_gate.sh`): run_gate.sh exit 0 and compare_views exit 0 each
  time, every view PASS. Old and New ttc_near / dd_near frames were byte-identical across the three runs.
  ttc_near (a) 442.5 (b) 0.617 (d) 1.494; dd_near (a) 257.7 (b) 0.656 (d) 1.111; street_near (a) 270.5
  (b) 1.16x (c) 1.11x (d) 0.92x. Both KNOWN GAP lines printed. The cloud misses (ttc b 0.58, ttc d 1.50,
  dd a 257) were scored against the cloud's own stock and do not reproduce here. Margin to the QA-84
  floors is near zero by construction (the floors are these sweep values).
- Facility sweep (levelsweep.py, data baked on the box from this source): 31 rooms, 0 failing frames,
  sweep_check re-score exit 0. Boss sweep (bosssweep.py): vp / cfo / cj / ceo 16 frames each, PASS,
  re-score exit 0.
- groups.dc: not part of this build (DC hash 547155168 is otp.dc + toon.dc). Reference
  /workspace/toontown/dc-ref/groups.dc is 7430afc3ffd9cd9beb9ef1b8e7e135fccf16b4a283200ca19601551eabbd5039.
- fps / heap / linear / VRAM: not captured this time; the Azahar logs were lost when the box restarted
  and wiped /tmp. Not a hardware measurement.

## 2026-11-24 box gates x3 on 2307354 and QA-20261119-145 (Azahar Old and New 3DS mode, Linux/Xvfb, emulator)
- Source 2307354d79e7e2038d80f940dda26a4c5a33bf76, app sha256 c02a4ff228925c711c6c3fe832d2bd00b2fe11628c0610b528ba0c99f92a2bb8,
  TT_RESOURCES d00df01af876cc9c5d1a22329f394a9a50245e9c, zones 2000 3dec9118, 2100 e8044019, 1000 9cbbae17.
- Three full runs of `tools/fidelity/run_gate.sh` (23:45, 00:50, 02:14 EST): exit 0 under the scorer of
  that tip, which still let the KNOWN GAP floors pass ttc_near / dd_near. Frames byte-identical across runs.
- Old and New, every view: 29.9 fps, cpu 3.4 to 5.1 ms, heap 2420K to 2605K, linear free 11455K to 13631K,
  VRAM free 4194K. ttc_far Old shows 130 draws / 15025 tris at shot time (the gates lane's qa/r4/stats-table.md).
- QA-20261119-145: the floors are unratified, so the scorer now scores ttc_near and dd_near on the full QA-19
  bar and they FAIL. Rescored on the same frames (no source/ change, same app binary): compare_views exit 1.
  ttc_near (a) 442.499893 (1.085069x stock 407.808092) vs 530.150520 / r11 491, (b) 0.617313x vs 1.0x,
  (d) 1.493757x; dd_near (a) 257.717437 (1.116648x stock 230.795694) vs 300.034402 / r11 281, (b) 0.655692x
  vs 1.0x, (d) 1.110967x. Every other view PASS, street_near (a) 270.526130 (b) 1.159746x (c) 1.112548x
  (d) 0.915739x. The 2026-11-23 entry above rounded these; the raw values here supersede it.

## 2026-11-24 box gates x3 on 38d16d1 (anisotropic ground LOD bias), Azahar Old and New 3DS mode, Linux/Xvfb, emulator
- Source 38d16d1004c01b5099ff6d1af94f302304050506, app sha256 12fad941186dc1f7c606195db4278d74b4b0159983d30aaf464332611abae44d,
  TT_RESOURCES d00df01af876cc9c5d1a22329f394a9a50245e9c, zones rebaked from this source: 2000 a857e452, 1000 45ba5e7f, 2100 d4df25be.
- Three full runs of `tools/fidelity/run_gate.sh`: exit 1 each, frames identical across runs. Gate is RED.
  ttc_near FAIL (a) 471.100549 (1.155202x stock 407.808092) vs 530.150520 / r11 491, (b) 0.950467x vs 1.0x;
  (c) 1.032209x, (d) 1.486996x pass. dd_near FAIL (a) 257.717437 (1.116648x stock 230.795694) vs 300.034402 / r11 281,
  (b) 0.655692x vs 1.0x. Every other view PASS. Cause of the remaining gap: the gates lane's qa/r6/cause.md
  (gag shop awning edge-on mean mip; (a) at 1.3x stock needs sharpening).
- Old and New, every view: 29.9 fps, heap, linear free and VRAM free unchanged from the 2307354 runs
  (cpu ms within 0.01). Facility sweep 31 rooms and boss sweep vp / cfo / cj / ceo PASS, re-score exit 0.
- Not a hardware measurement.

## 2026-11-25 QA-20261119-168 playground bake trials (Azahar Old 3DS, Linux/Xvfb)

- App sha256 `12fad941186dc1f7c606195db4278d74b4b0159983d30aaf464332611abae44d`.
  Stock resources `d00df01af876cc9c5d1a22329f394a9a50245e9c`. The regular baker
  reproduced both trial assets byte for byte. TTC `2000.tz` sha256
  `fa4469ed0e74da66be84f40bbf900d4a079bf30c2278c6f8e8d52d264bda5c51`.
  Donald's Dock `1000.tz` sha256
  `1966565bad01dc6c513e7bee83c50956ce6db7f854fa2458cc4228c1f44e3390`.
- TTC near candidate scored (a) 544.638032, 1.335525x stock, (b) 1.683675x
  with the awning-cell mask, (c) 1.112454x and (d) 1.484834x. At 29.9 fps,
  heap used 2425K, linear free was 12540K and VRAM free was 4194K.
- Donald's Dock near candidate scored (a) 308.579908, 1.337026x stock, (b)
  1.259791x with the awning-cell mask, (c) 1.128516x and (d) 1.466600x. At
  29.9 fps, heap used 2420K, linear free was 13631K and VRAM free was 4194K.
- These isolated trials checked the near-view texture columns. The lane's
  `qa/QA-R7-PACK.md` records the full Old/New gate, sweeps and comparison crops.

## 2026-12-11 Old 3DS performance baseline, 21cabb52

Host only: `python3 -I -B tools/perf_test/old_assets.py` on the read-only
3ds-visual SD data (TTC 3dec9118). Validated 18 TTC chunks and checked
144 Cog clip pairs. Four regular C bodies plus four heads: 33 batches,
1816 triangles full, 1396 low. See `qa/oldperf/BASELINE.md` for asset
counts, provenance and limitations. Recounted three archived Old Azahar
runs at 198a68e2: TTC 21.4 to 30.0 fps, sampled heap used up to 9248 KiB,
linear free as low as 10664 KiB, VRAM free 4194 KiB, first near frames
277.66 to 327.80 ms. No new emulator or hardware run (2.4G free on the
shared volume). No current live battle or load-to-control measurements.

### Battle startup audit, 117b319 plus prop changes

On the same SD sample, the two init paths now reference 40 prop model/clip
files instead of 50, 496768 instead of 557440 file bytes. The ten removed
loads account for 56222 bytes of vertex, index, texture and morph payload
by TTM/TTA headers. Checked the five movie lookup tables against the
remaining loads. Locked devkitARM `-fsyntax-only -Wall -Wextra -Werror`
on both battle sources returned 0. No frame or memory measurements on
device; low disk still prevents builds and emulator verification.

### TTC first-frame review, 394dcee plus startup changes

Locked devkitARM syntax-only check of main, sky and laff_meter returned
0 with warnings as errors. Checked the two `sky.setZone` calls: the first
is at boot on empty models, the other follows the frame fence before either
eye. Only `tt` has separate cloud files in the shipped RomFS. Initial sky,
map and laff reads moved to setup, not eliminated. Cold startup, gameplay
frame times and memory peaks still need measurement. No new Azahar run.

### Old street walker cap, fd1443b plus actor selection

Locked devkitARM syntax-only review of main and suits returned 0 with
warnings as errors. Checked that selection follows battle overrides,
precedes shadows and runs once for both eyes. Only path walkers compete
for the eight slots. Contact and network state do not read the draw flag.
Dense street turns, labels, shadows, battle visibility, frame time and
memory on both profiles remain unverified at 2.4G free disk.

### Device profiles, 15484e2 plus Cog LOD

Locked devkitARM syntax-only checks of main and suits, plus compile-time
assertions for Old low, New full, distance order and Old fog bounds,
returned 0. Rechecked the SD sample: 144 paired clips and all 12 model
variants per profile, with matching head tracks. Across all six body types
the neutral, walk and defeat frame buffers would occupy 2810032 bytes low
vs 6591952 full, excluding attack clips and models. No timing, visual,
memory high-water or packaged exheader result yet.

### Shared battle clip pool, c31c338 plus cache changes

Locked host `tools/perf_test/asset_batch.cpp` with the fake loader returned
0 (160 destinations, four simultaneous, 41 pumps). Checked pending state
before and after replacing a loaded animation, a head observed only after
replacement while another job is pending, cancellation and a deliberate
`bad.tta` failure. Locked ARM syntax check of suits and main returned 0.
`old_assets.py` gives a conservative frame payload ceiling of 6008000 bytes
for Old low bodies with eight shared actions vs 41702448 for full bodies
with ten per body. Counts all baked actions as candidates, including ones
the runtime may never request. Not a measured peak or a no-OOM guarantee.
Actual repeated four-Cog battles and hardware timings remain outstanding.

### 2026-12-11 focused checks at c723ca1

`qa/oldperf/host-checks.txt` records devkitARM syntax-only review of all
six changed translation units, host batch assertions, Old/New/Old profile
and place override checks, nearest-eight selection and SD asset counts.
The scratch profile test initially needed `<initializer_list>`; the saved
fixture and the focused checks exited 0. No new fps, heap, linear or VRAM
measurements. `qa/oldperf/AFTER.md` lists the static deltas and open checks.

### 2026-12-11 TTC log analysis at 9864e78 plus ttc_stats.py

Replayed the six archived Azahar r7 logs from build `198a68e2` through
`tools/perf_test/ttc_stats.py`. Across three runs per profile, 150 fixed
pose samples each: Old 21.4 to 30.0 fps, New 22.3 to 30.0 fps. Both
peaked at 9248 KiB sampled heap used and bottomed at 4194 KiB VRAM free.
Minimum linear free was 10664 KiB Old and 10103 KiB New. Each run had
one TTC hitch over 100 ms. Checked rejection of missing SHA, joined logs,
missing end marker, missing view, unpaired stats and malformed hitch.
An in-memory 100.00 ms substitution did not count as over 100 ms.
`old_assets.py` output matched `qa/oldperf/host-checks.txt` byte for byte.
These are historical and static checks only. Disk below 4 GB prevented
new builds and emulator measurements.

### 2026-12-11 Old 3DS host regressions at f92d76a plus asset checks

The three ground-split tests and 34 synthetic fidelity scorer tests returned
OK. The far-color suite did not start: the installed Panda 1.10.15 is for
Python 3.9, separate from the NumPy and Pillow environment. No game frames
were scored. The SD manifest regenerated `suit_assets.h` byte for byte.
All 32 heads had geometry and all 126 populated attack entries resolved for
both profiles, including skeletons. Checked the 24 body models for clothing
and hand tint or tie slots, and regular clips for head attachments. The
extended `old_assets.py` rejected 48 in-memory omissions (24 texture slot,
12 hand tint and 12 attachment cases). The original counts did not change.
No native build, Azahar, hardware, fps, heap, linear or VRAM measurement.

### 2026-12-11 Old 3DS timing fixtures at 71a2fa9 plus host stub repairs

On the clean tip, a temporary Panda3D 1.10.15 wheel for Python 3.13
unblocked the far-color suite. All 66 Python fixtures returned OK. The
host profiler identified a simulated 125.00 ms load hitch. The capture
test initially failed to compile because its stub redefined the pad
tables' host touch type and lacked the tutorial skip setter.

After repairing the stubs, the sanitized host replay compared the real
autotest parser with capture on and off through movement, the Cog attack
series, SOS touch and back, and four TTC views. The two runners agreed on
inputs, script labels, step time and completion. Disabling capture hid all
pending shots. No gameplay, screenshot, Azahar, hardware, fps, heap, linear
or VRAM result. The shared disk remained below the 4 GB build threshold.

### 2026-12-11, Round 5 on 17071b7, Playground

Locked host C++17 `tools/perf_test/hood.cpp` exited 0 for all 17 streets,
their cell and interior ranges and canonicalization boundaries. No device,
fps, memory or input replay data. See `qa/oldperf/ZONE-FIX.md`.

### 2026-12-11, Round 5 on c49840b, TTC links

Locked host `tools/perf_test/ttc_links.cpp` linked with `source/world/collision.cpp`
against the 3ds-visual SD data directory. All 105 door triggers had interior
returns, all 10 tunnels had reverse links, including the previously ignored
Speedway sphere. All eight HQ exits had floors and no wall push or immediate
trigger at the walk-out endpoint. Also checked RomFS TTC (9 doors, 4 tunnels).
The fixture does not simulate a failed file read, movie or online server.
The original trap is unconfirmed. No emulator, hardware, fps or memory result.

### 2026-12-11, Round 5 on 70a996b, owner laff

`tools/perf_test/owner.cpp` with the host nettest sources exercised Client.
The old reader accepted an incomplete generate. After the guard the fixture
needed the stock 32-byte summons default. The corrected run exited 0: 27/42,
signed -1, independent updates, incomplete zero rejected, genuine zero
accepted and stale stats cleared. Stock toon.dc and requiredOwner both put
signed max before current. No live laff, frame or memory measurements.

### 2026-12-11, Round 5 on fd87966, Loopy Lane interest

`tools/perf_test/street_interest.cpp` built against the host nettest sources.
The recording transport saw 2200, 2226 and the seven other visible cells of
the shared 2200.tz entry PVS, no duplicate packet for an unchanged list,
and the same nine zones on replay. A same-cell callback previously got
discarded even while waiting for zone entry. Offline has no AI or battle
authority. No live Cog count, battle, device fps or memory measurement.

### 2026-12-11, Round 5 on 05f72ca, local animation

`python3 -I tools/anim_test/run.py` under the native lock with ASan/UBSan
exited 0 after updating the catalog count and host stubs. Under slot pressure
the local Toon recovered a temporarily missing walk file and switched to run
with no new frame-time linear allocations. Simulated peak 4,000,128 bytes.
No device timing, memory reading or gameplay capture.

### 2026-12-11, Round 5 on 81551ce, scenery and stream fences

Old Azahar offline baseline 21cabb52, 100 percent clock, hardware shaders,
accurate multiplication, Null audio. `r5-before` movement captures show
missing scenery on orbit. `r5-before-timing` (shots off) completed all four
fixed TTC views: 50 samples, 24.9 to 30.0 fps, max heap 7469 KiB, min free
linear 10664 KiB and VRAM 4194 KiB, 33 hitches up to 67.54 ms. Initial idle
separately hit 277.66 ms. No DSP firmware in the isolated SD.

After changes, locked CIA and 3DSX builds succeeded, no source warnings.
Host retain_test exited 0, including the first-mesh wait, 96 draws before
and after walking with pending uploads, and 128 draws through a replan.
Corrected old coverage assertions that expected missing far geometry and
kept the test eye low enough for the current gameplay lens. No device test.

### 2026-12-11, Round 5 on 187ba97, camera coverage

Old Azahar `r5-stream` still had an open foreground on the run and trees
against sky on orbit (27.9 to 28.9 fps during orbit, heap up to 7325 KiB,
linear free down to 10541 KiB, VRAM free 4194 KiB). The new 38 to 30
degree camera fixture failed before the replan change, then the complete
locked host retention test exited 0. Both native packages rebuilt.
Old Azahar `r5-cone`: first coverage ready after a 3215 ms wait, forward
28.9 to 29.9 fps, orbit 27.9 to 28.9, heap up to 9252 KiB, linear free
down to 10902 KiB, VRAM free 4194 KiB in those steps. Run foreground now
covered. Orbit still shows distant isolated trees. No hardware result.

### 2026-12-11, Round 5 on b36855c, stereo world labels

Host projection test: 405 grid points, 18 stereo distances, zero failures.
Locked native build and Old Azahar `r5-eyes`, slider 1.00: the run label
and head center near x=175 on the left and x=224 on the right. Forward
28.9 to 29.9 fps, peak heap 6076 KiB, minimum free linear 12205 KiB and
VRAM 4194 KiB. Physical slider, comfort and indicator still need hardware.

### 2026-12-11, Round 5 on 6d7cc6a, DSP mapping

The previous CIA had no DSP range in its ARM11 kernel descriptors.
After the locked native rebuild `python3 -I tools/perf_test/cia_profile.py
toontown3ds.cia` found 0xff81ff00 followed by 0xff81ff80, `dsp::DSP`,
Legacy 64 MB, no L2 and the stock clock. Check mapping, ndspInit, music
and SFX playback logs on a console with its own DSP firmware. No audible
or hardware verification, fps or memory measurement from the package check.

### 2026-12-11, Round 5 on 2f902f1, loopback battle

Old Azahar 100 percent, no firmware, Null output. Test fixture sends the
pinned required fields for one 15/15 Toon and four active opponents.
`r5-battle-shot` shows four target cards and bodies, but the camera cuts
off heads and labels crowd the top edge. Run-step samples 16.0 to 19.3 fps,
heap up to 3696 KiB, linear free down to 12298 KiB, VRAM free 4194 KiB.
Another timed run stopped before the script finished under heavy host load.
Baseline 21cabb52 completed at 17.72 fps mean, heap up to 9359 KiB,
linear free down to 12295 KiB and VRAM free 4194 KiB. A repeated SD open
on silent frames was in the actors interval. The encounter now attempts
music only once and skips the request with no working audio.
Locked rebuild and `r5-final-battle`: 19 input windows, 27.4 to 29.9 fps,
mean 29.72, three hitches at 73.36, 67.01 and 66.94 ms. Heap up to
9653 KiB, linear free down to 12298 KiB and VRAM free 4194 KiB. Player
logged 15/15. This is an input round only, not an attack or console test.

### 2026-12-11, Round 5 product timing, Old Azahar

`qa/oldperf/after-timing.txt` on 2f902f1: 10 movement samples at 27.9
to 29.9 fps, 49 fixed at 27.9 to 29.9 fps, heap up to 9252 KiB, linear
free down to 10867 KiB and VRAM free 4194 KiB. Boot to scripted idle
8.131 s. The 3DSX reported DSP memory unavailable, perm 0. Final d251bfd
changed only the online battle music branch after that TTC run; its
`final-battle.txt` confirms all four participants. See BASELINE.md
and AFTER.md for time windows, sample counts and test limitations.

### 2026-12-11, d251bfd, Old and New Azahar fixed views

Direct render targets, offline `view:` sequence, Null sink, 100 percent.
Both completed eight views. Old low Cog profile: 121 windows at 2.0 to
30.7 fps, max heap 9454 KiB, min linear free 11238 KiB, VRAM free 4194 KiB.
New full profile: 120 windows at 5.1 to 30.2 fps, heap 9441 KiB, linear
free 10888 KiB, VRAM free 4194 KiB. Includes loads and capture I/O.
Reviewed both screens including boot, loading and three near crops per
mode. The shop doors have painted panels, but street edges are soft.
The pinned stock comparison exited 1 for low near and off-edge detail
in TTC and Donald's Dock on both profiles. See `qa/oldperf/visual-r5.txt`.

### 2026-12-11, round 5 focused host replay and Loopy Lane HQ

At e6003b3 `bash tools/perf_test/round_host.sh` under the native lock
exited 0 for the hood, TTC links, owner, interest and projection tests.
These host tests have no device frame or memory measurements.

`d251bfd` Old Azahar `r5-hq`, offline Null audio, six `oldperf_hq.txt`
poses, all completed. Across all poses including loads and screenshots:
4.5 to 30.2 fps, peak heap 8383 KiB, min free linear 11024 KiB and
VRAM 4194 KiB. Reviewed both screens. The three exterior door shots
have cyan panels. Both interior views have the diagram. Pose 5 has a gray
wedge near the ceiling. The tire tunnel has a dark textured recess.
The back door view stayed at 14.9 to 15.0 fps after its first window,
109 draws, 9445 triangles and 29.79 ms in place. See `qa/oldperf/FLICKER.md`.

On e6003b3 plus the empty-marker guard, rebuilt CIA and 3DSX with
`-g0`, checked CIA profile, repeated the first four poses (`r5-hq-after`).
No C++ source warnings. Shader assembler newline and crtn.o linker warnings.
Old Azahar finished. Pose 4: 25 samples at 27.0 to 30.0 fps, last 15 mean
29.92 vs 14.98 before. Both runs peaked at 3255 KiB heap for that pose,
min free linear 11024 KiB and VRAM 4194 KiB. Same chunk plan and final
109 draws, 9445 triangles. Last window 0.57 ms in place. Not a device test.
The first four top-screen PNG hashes match between builds. The new
`tools/perf_test/loopy_hq.cpp` pressure assertion failed against d251bfd
and retained the empty marker for 120 updates at 90 zone draws after
the fix. The full host `retain_test.cpp` also exited 0.

### 2026-12-11 EST: Old travel replay

`d4f89e5` plus opt-in `travel:` steps, 3DSX SHA-256
`814aef7bda348723df3f0634b798386169ba8cc216aaa40a9dc90233684c89c7`.
CIA profile checked. Old Azahar offline, Null sink, `r6-travel`: 77 windows
including loads and dumps, 0.6 to 30.7 fps, peak heap 9457 KiB and minimum
linear / VRAM free 10278 / 4194 KiB. `travel.py` checked eight loads,
four door endpoints and two Playground actions. Wrong hood, swapped
endpoint, wrong zone and incomplete log mutations all rejected. Reviewed
all ten pairs of PNGs decoded with Pillow. Storefronts after both exits,
gazebo on both returns, no bounce, blank interior label. TTC playable
4818 / 4785 ms, including 3020 ms of streaming each. No console result.

`5c43138`, Old Azahar loopback `tools/perf_test/loopy.py`, Null sink,
`r6-loopy`: 16 windows including load and dumps, 4.4 to 30.0 fps, peak
heap 9415 KiB, minimum free linear / VRAM 9955 / 4194 KiB. The server
fixture sent 27/42 and only generated a walker on interest in 2225 and
2200. The actual client sent two zones then nine at 2226, built the
351 to 358 path and loaded suitC_low and head_f. Reviewed three pairs:
27/42 in the pocket and a Cog up the street. Its label overlaps the
player name. No stock planner, human account, contact or battle tested.

`966e9cd` plus paired window reads, Old Azahar `r6-stride`, Null sink,
`AUTOTEST_ONLY=idle,stride:`. 3DSX d866f9f2, five windows including
quarter-second dumps, 17.8 to 29.9 fps, peak heap 8087 KiB, minimum free
linear / VRAM 11808 / 4194 KiB. Reviewed all 13 pairs. Alternating feet
in walk and run, feet apart at stop. The first run frame still looks
neutral during the clip change. Not evidence of hardware cadence.
`tools/anim_test/run.py` ASan/UBSan exit 0, including adjacent, wrapped
and clamped vertices and attachments, peak simulated linear 4000128 bytes.

2026-12-11, `f0ae941` plus bounded TZ3 reads, 3DSX 89a8fdde, Old
Azahar Null sink `r6-pool`. The motion script in qa/oldperf/FLICKER.md
finished, all three pairs reviewed. Foreground wait 959 ms. 12 windows
including dumps: 25.9 to 29.9 fps, peak heap 3771 KiB, minimum free
linear / VRAM 10294 / 4194 KiB. Run ground present. Orbit still shows
a gap below trees on the left. `zone_reads.py` checked pooled texture
order against reconstructed standalone data in 300 models across
2000, 2200, 2300, 2100 and 1000. No real SD or hardware measurement.

2026-12-11, Old Azahar offline Null sink, `c8cf7c0` plus orbit work.
12 windows each including captures. Peak heap 3771 KiB, minimum free
VRAM 4194 KiB. All three screen pairs per build reviewed:

| Run | fps range | min free linear KiB | Entrance at capture |
| --- | --- | ---: | --- |
| r6-trace (diagnostic only) | 25.9 to 29.9 | 10294 | left missing |
| r6-prio (pin age, coverage priority) | 25.9 to 29.9 | 9752 | left missing |
| r6-lead (speculation, upgrade delay) | 26.0 to 29.9 | 10986 | present |
| r6-turn (no speculation, fenced eviction) | 26.9 to 29.9 | 10986 | present |
| r6-orbit (single dump trace, 111a994e) | 26.9 to 29.9 | 10986 | present |

`r6-orbit` logged `1:1/0*`, but `0:x/1` still pending. Three 67 ms
waits and two 142 ms capture hitches. No continuous coverage claim.
Host Loopy marker and extended retain suite exited 0. Packaged CIA
f89712c2: 268 MHz, no L2, Legacy 64 MB, DSP service and RW mapping
verified by `cia_profile.py`. No console DSP or stereo check.

2026-12-11 `b468f73`, Old Azahar 100 percent, Null sink, shots off
after boot. Both boot pairs reviewed. `r6-timing`: 61 windows, idle
29.80 fps, motion 29.50, four views 29.84, peak heap / minimum free
linear / VRAM 3771 / 10598 / 4194 KiB. Seven hitches up to 67.64 ms.
`r6-battle`: timed 20 WaitForInput windows with four suits on loopback,
29.79 fps, 4599 / 12298 / 4194 KiB. 73.90 ms HUD hitch, separate
66.83 ms entry hitch. No movie or audio result. Logs and sample
boundaries in `qa/oldperf/AFTER.md`. `round_host.sh` exited 0 including
all five checks, 405 projection points. No hardware results.

2026-12-11, Old Azahar 100 percent with Null audio, checkout `88f349a`,
3DSX from `b468f73`. Offline `r7-travel` finished. The 77 windows
including loads and screenshots ranged from 0.6 to 30.7 fps, peak
heap 4033 KiB, minimum free linear / VRAM 10483 / 4194 KiB. Reviewed
ten screen pairs and enlarged crops. Both HQ exits show storefronts
and both Playground actions show TTC at the gazebo. Blank Map title
inside 2742. Longest frame during a transition 1738.02 ms. The
`travel.py` check returned 0 on the raw log and the selected lines
in `qa/oldperf/r7-travel.txt`. No online or console result.

2026-12-11, Old Azahar 100 percent, Null audio, `9295aa0` with the
two-round loopback fixture on the `b468f73` 3DSX. `r7-movies` returned
0. Boot pair reviewed. The 46 active samples averaged 29.62 fps with
peak heap / minimum free linear / VRAM 4990 / 9572 / 4194 KiB. Both
movies and Reward acknowledged. Worst active hitch 72.72 ms, then
100.43 ms after exit. Nine damaged log variants rejected. Replayed
the original four timing logs unchanged. No stock server or console.

2026-12-11, Old Azahar 100 percent, Xvfb and Null audio, installed
CIAs `r7-cia` (f89712c2) and `r7-cover` (447b1503, checkout `04e283c`
plus read-only VRAM). Used `tools/dev/azahar_cia_test.sh` offline
with `AUTOTEST_ONLY=idle,run forward,running jump`, 28 s. Both had six
samples from 26.9 to 29.9 fps including capture, peak heap / minimum
free linear / VRAM 3771 / 11808 / 4194 KiB. Reviewed four pairs. Old
dumps black despite successful writes, 1024 unmapped reads in fwrite.
After mapping, boot art and TTC at the Speedway entrance, no such
reads. Both logged DSP memory mapped then ndspInit failed 0xD880A7FA.
No firmware on this isolated SD. No hardware or playback result.

2026-12-11, `r7-before-movies`, 21cabb52 rebuilt to the original
1ed28d78 3DSX hash. Old Azahar 100 percent, Null output. Two scripted
rounds using the same fixture as r7-movies, boot pair reviewed. From
active input to exit 45 samples averaged 16.99 fps, peak heap / minimum
free linear / VRAM 10569 / 9216 / 4194 KiB. 65 hitches over 100 ms,
worst 108.49 ms. First logged hitch after exit was 67.03 ms vs 100.43
ms on b468f73. All nine bad traces rejected. No hardware result.

2026-12-11, Old and New Azahar, Xvfb, Null output, full SD bake.
Reviewed all pairs and stock near crops. Ranges include captures
and loading, so use separate timing logs for frame budget checks.

| Run | 3DSX | windows | fps | peak heap KiB | min linear free KiB | min VRAM free KiB |
| --- | --- | ---: | --- | ---: | ---: | ---: |
| r7-old | 111a994e | 121 | 3.0 to 30.2 | 3890 | 11512 | 4194 |
| r7-new | 111a994e | 120 | 5.1 to 30.2 | 3892 | 10953 | 4194 |
| r7-base Old, interrupted | 1ed28d78 | 35 | 22.3 to 29.9 | 9248 | 11326 | 4194 |
| r7-dock Old, targeted | 1ed28d78 | 25 | 8.9 to 30.0 | 9440 | 13631 | 4194 |

Both product runs finished eight views. The original baseline run
ended after TTC near and mid captures. Repeated Dock near alone.
Both near images matched the Old product pixel for pixel. The
unchanged scorer exited 1 for TTC and Dock texture and off-edge
detail on both profiles. Pinned stock accepted, SSIM at least
0.999227. See `qa/oldperf/visual-r7.txt`. The Old/New near doors and
crates have visible textures. Small details remain soft.

Host only, `eb83dee`, isolated archive of tools and source with the
shared reference linked read-only and stock Panda3D 1.10.15. Ran
`flock /workspace/.native-build.lock nice -n 15 bash tools/perf_test/run.sh`.
Exit 0 including profiler, renderer state, text, selection, profiles,
hood, asset batch, factory TLV, facility, projection and capture parity.
No host timing interpreted as 3DS performance.

### 2026-12-12 Old 3DS loading card (970fc59 plus fix)

Host only. Compiled with `c++ -std=c++17 -Isource -fsanitize=address,undefined tools/zone_test/retain_test.cpp source/world/{zone,collision}.cpp -o /tmp/old3ds-retain`
and ran `/tmp/old3ds-retain`. A card chunk with an empty far mesh failed
the new check before the fix. All assertions passed after the fix, including
the real far substitute, draw caps and camera jump. No Azahar or hardware
measurements of fps, memory, load time or visible coverage in this check.

### 2026-12-12 Platform client from 859c54f on 6077578

Host only. `PY=.venv/bin/python bash tools/platform_test/run.sh` with
Panda3D 1.10.15 passed 149 badge checks and all DC checks including 2668
unchanged stock IDs and the stock hello hash. Compiled
`tools/perf_test/extensions.cpp` with the owner test sources and flags
from `tools/perf_test/round_host.sh` plus ASan/UBSan. Verified stock
silence, opt-in announcement once, and fallback after a missing manager.
No live server, Azahar, fps, memory or hardware results for this port.

### 2026-12-12 Optional Groups from 55c858d and badge integration

Host only. `bash tools/groups_test/run.sh` passed 68 Python tests and
the C++ fixture. The Groups DC digest matched
`7430afc3ffd9cd9beb9ef1b8e7e135fccf16b4a283200ca19601551eabbd5039`.
`bash tools/padnav_test/run.sh` passed 156 checks and
`bash tools/ui_size/run.sh` measured 104904 bytes on ARM, within the
112 KiB limit. `make -j6` exposed two boss nametag call sites missing
the badge client. Both now compile. Live manager behavior, visual output,
fps and runtime memory on hardware remain unmeasured.

### 2026-12-12 Configuration log privacy on 6381f1e

The new host-only `config` check in `tools/perf_test/round_host.sh`
caught the fixture sentinel in a log line before the fix. It passed after
the fix, including both extension defaults and explicit opt-ins. No
server or device was involved. Frame and memory metrics do not apply.

### 2026-12-12 Remote suit label lifetime on 2eada7b

Repro for a local session with two disguised remote players in view:
use different names and levels, turn stereo on and compare both tags
after the second player's tag is queued. Both eyes should retain the
correct names and levels. Previously the renderer retained pointers to
the same expired stack buffer. The per-remote replacement uses 4608
bytes for 48 entries. This scenario still needs an emulator and hardware
check. No fps or runtime memory results.

`make -j6` built the 3DSX with no source warnings. The linker warned
about crtn.o missing .note.GNU-stack. On the host, all seven
`tools/perf_test/round_host.sh` checks passed against the installed SD
data, including 405 projection points. `python3 -I tools/anim_test/run.py`
passed with a 4000128-byte cache peak. The Loopy HQ host fixture retained
its marker across 120 pressure ticks at 75 draws.

### 2026-12-12 Groups travel cancellation on d426d78

The ASan/UBSan host client fixture `tools/perf_test/extensions.cpp` passed
late friend replies after successful and failed leave, queued Map travel
on leave, and manual travel superseding a pending friend response.
`make -j6` built the 3DSX. The same crtn.o linker warning remains. No
hardware, fps, memory or live manager checks for these paths.

### 2026-12-12 | Butterfly fallback, host check on 995a170

`c++ -std=c++17 -Wall -Wextra -Werror -O2 -Isource -iquote tools/perf_test/wings tools/perf_test/butterflies.cpp source/world/butterflies.cpp -o /tmp/tt-wings && /tmp/tt-wings`
passed, including with `-fsanitize=address,undefined`. In the missing-model
case the host fixture counts six model attempts, zero clip attempts and zero
slot reads. The old Azahar TTC log had six failed model and twelve failed clip
loads. Checked valid pairs, either missing clip, mismatched vertex counts,
the final flight instant, landing, repeated zone calls and reload. Target
timing, memory, emulator and hardware results pending.

### 2026-12-12 | Old 3DS UI strips, host comparison on 6adc7fd

Baseline Old-mode Azahar CIA log for the map reports 1.50 ms average UI,
29.9 fps, 2456 KiB heap, 14676 KiB linear free and 4194 KiB VRAM free.
The fixed layer cache adds 3316 bytes of static storage. No texture or
linear allocation. On this Mac, 20000 iterations of the map row and home
button strip calculations with a stub draw sink took 4.330 to 5.053 us
per frame before caching and 0.789 to 0.843 us after caching. This only
measures strip generation. No target frame rate improvement is inferred.
`clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Itools/perf_test/stubs -Isource tools/perf_test/ui_strips.cpp -o /tmp/tt-ui-strips && /tmp/tt-ui-strips`
matched all 2300 draw sequences byte for byte, including cache eviction,
narrow widths and oversized fallback. The same test passed with
`-fsanitize=address,undefined`. Updated emulator and device results pending.
### 2026-12-12 | Zone CPU comparisons, 6adc7fd to 0511120

Host only, using the existing Azahar SD zone files. Build both revisions with
the same harness from 0511120. From each checkout run
`c++ -std=c++17 -O2 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -I source tools/zone_test/frame_cost.cpp source/world/zone.cpp source/world/collision.cpp -o /tmp/frame_cost`
and `/tmp/frame_cost "$ZONES" 10 > trace.txt`, with ZONES set to the zones directory.
The 2400 lines at both revisions had identical SHA256
`0bcaf97e808c43c53b0ce08c963e0302092e2ec9f2e75922251c7ca7d0acb7f3`.
This checks Old and New profiles during arrivals and camera sweeps, preserving
plan entries, submitted flags, draw and triangle counts, geometry and texture
bytes, queued reads and card state. No new persistent fields or scratch arrays.

One local comparison of 3000 timed host frames per case, in ns per update,
host draw selection and simulated publication combined. No GPU or SD timings.

| Old profile | Still before | Still after | Orbit before | Orbit after |
| --- | ---: | ---: | ---: | ---: |
| TTC x -82 | 2388 | 622 | 3366 | 996 |
| TTC x 76 | 4044 | 924 | 3795 | 1062 |
| Silly Street | 7951 | 1163 | 8411 | 1328 |
| Donald's Dock | 1653 | 449 | 1815 | 548 |

`python tools/zone_test/run.py --unit` passed all five format tests.
The same module's `run_real` with the installed zones 2000, 2100, 2200, 2300
and 1000 passed ASan/UBSan, 150000 grid comparisons, budgets, callbacks,
transitions, trigger and malformed-data checks. Updated Azahar and Old 3DS
hardware fps, heap, linear and VRAM measurements are pending.

### 2026-12-12 | Movie sound effect reads, based on 4618cad

The Old profile movie trace contained six hitches whose largest category was
actors, including the first Sound gag and both Cog defeat cue windows. Those
timestamps alone cannot isolate audio from other actor work. On each first
load the mono TSND reader now consumes the header, channel and block context
together. The standard path has two fread calls and zero seeks per effect,
down from four reads and two seeks. Sample data still goes straight into the
same linear allocation. Playback and cache lifetime are unchanged.

Host check from the repository root, with AUDIO set to the installed audio
directory on SD.

```sh
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isource -fsanitize=address,undefined tools/perf_test/sfx_prefix.cpp -o /tmp/sfx-prefix
/tmp/sfx-prefix romfs/baked/audio/*.tsnd "$AUDIO"/*.tsnd
```

All 175 single-block mono effects, 18 in ROM and 157 on SD, used the sequential
path. Headers, channel coefficients, ADPCM context and sample bytes matched
the prior reads. All 160 truncated canonical prefixes and the nonstandard offset
fixtures passed, as did the music prefill test. devkitARM compiled audio.cpp
with warnings as errors. The object gained 100 bytes of text, data and BSS
stayed identical, and loadSfx stack usage fell from 208 to 200 bytes.
Updated Azahar and Old 3DS hardware fps, heap, linear and VRAM are pending.

### 2026-12-12 | Staged battle movie cues, based on dea0ff6

In the prior Old profile emulator replay, the PoundKey and RubberStamp hitches
occurred at their 1300 ms cue offsets. The 100.27 ms frame followed the Cog
defeat spin cue, and the 66.84 ms frame followed the second defeat cue. Timing
alignment suggested testing the first-use SFX reads separately from rendering.

Host replay of the reader with ASan and UBSan, from the checkout root with
AUDIO set to the absolute installed audio directory.

```sh
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isource -fsanitize=address,undefined tools/perf_test/sfx_stage.cpp -o /tmp/sfx-stage
/tmp/sfx-stage romfs/baked/audio/*.tsnd
(cd "$AUDIO" && /tmp/sfx-stage *.tsnd)
```

Both staged and early playback reads matched complete prefixes and payloads
on 18 ROM effects and 157 SD effects. Cancellation at each stage, allocation
failure, missing files, duplicate requests and truncated payloads passed.
The whistle took five ticks, hangup twelve, rubber stamp eleven, Cog death
thirteen and falling apart seven. The corresponding available lead times at
30 fps are 9, 39, 39, 24 and 126 ticks.

All five changed translation units compiled for ARM with warnings as errors.
Audio BSS increased 268 bytes. The sole pending effect uses its final linear
allocation up to 256 KiB, within the 2 MiB audio admission budget for staged
reads. No worker thread, timing, network or movie duration changes. Updated
Old 3DS emulator and hardware fps, heap, linear and VRAM are pending.

## 2026-12-12 Old Azahar, interior Map fallback

3DSX `d585163b` on `8c0869c` plus the title fix. The host fixture failed
on the previous 2742 lookup. `round_host.sh` completed all five checks
after the change. `travel.py --titles` rejected the earlier r7 PNGs,
then verified eight arrivals, four endpoints, both Playground actions
and the two Loopy Lane labels in `dec12-travel`. Inspected ten pairs
and enlarged label crops. The indoor camera is still close to the Toon.
77 windows including transitions and screenshots, 0.6 to 30.7 fps,
peak sampled heap 4033 KiB, minimum free linear/VRAM 10483/4194 KiB.
Both returns to TTC reported 2746 ms to playable. Worst frame 1737.98 ms
during loading. No console, Book or online door test.

### 2026-12-12 audio source and block checks

Host `8c0869c`, `tools/pipeline/audio_validate.py`, silent decode.
TTC and creation music, footsteps, click and both door sounds matched
the expected block states. See `qa/oldperf/audio-assets.txt` for SNR
against source and paths. No frame, memory or physical DSP measurement.

### 2026-12-12 Old Azahar, battle exit

`dec12-exit`, 3DSX `4c190644` includes the local gait change. Replayed
`four_cogs.py --movies` against the private loopback fixture. No gameplay
captures, Null audio. Both movie acknowledgements and reward received.
46 active samples at 29.62 fps mean, 13 hitches, largest 67.30 ms.
Peak sampled heap 4990 KiB, linear/VRAM free minima 9572/4194 KiB.
The single post-exit hitch measured 67.00 ms versus 100.43 ms previously.
A discarded headroom experiment also measured 100.43 ms. The retained
change removes a VBlank wait on a non-owning clip list, not the pose
publication fence. Host parser checks covered no hitches, exactly 100,
100.01 ms and a missing return window. Hardware and server AI still owed.

### 2026-12-12 Old Azahar, walk to run

`dec12-stride`, same `4c190644` 3DSX. Reviewed 13 pairs and enlarged
`switch.png` against `r6-stride`. The earlier first run shot shows both
feet planted and arms at rest. This run has one foot up, alternating
strides and neutral after stopping. Three capture-heavy windows at
17.9 to 20.0 fps, 3328 KiB peak sampled heap, minimum free linear/VRAM
11808/4194 KiB. Do not use these shots for gameplay timings. The updated
`tools/anim_test/run.py` fixture failed against `72f343d` at the first
run request. ASan/UBSan on the new code checked vertex and attachment
keys through queuing, staging and publication, reverse switch and stop.
Simulated linear peak 4000128 bytes. Real SD latency still unmeasured.

### 2026-12-12 Old Azahar, 2838581 TTC repeat

`dec12-ttc`, 100 percent, Null sink, 3DSX `4c190644`, no gameplay
captures. Boot to first step 5925 ms. Motion 29.50 fps mean in ten
windows, four TTC poses 29.84 in 49. Seven hitches, largest 67.64 ms.
Sampled heap peak 3771 KiB, minimum free linear/VRAM 10598/4194 KiB.
Completed with zero logged emulator panics. This excludes live travel,
online crowds, DSP and device latency. See `qa/oldperf/AFTER.md`.

### 2026-12-12 allocator samples during play

DevkitARM, parent 0ceab84 plus the Debug sampling change. Compiled the six
changed ARM units with warnings as errors. After compilation, run
`bash tools/perf_test/memory_calls.sh` with DEVKITARM set. The old main
object failed at three heap and VRAM sample sites each. The revised main
keeps two each for boot and automated stats. One each in Ui::drawDebug
behind the text refresh, zero in the boss and Cogdo frame owners.
At 30 fps with Debug hidden that removes 30 calls each per second to
mallinfo, linearSpaceFree and vramSpaceFree from panel preparation.
No emulator or console timings or memory peaks measured in this check.
On a console, toggle SELECT and compare the Debug limits to the boot log.

### 2026-12-12 guarded linear free list

DevkitARM, parent a2b0ad5 plus the linear snapshot change.
The linked libctru MemPool::GetFreeSpace loop follows next pointers
through the free list. The zone, debug and stats snapshots now take
the same lock as actor allocation and release before any eviction.
Compiled all four updated ARM objects with warnings as errors.
`bash tools/perf_test/memory_calls.sh` rejected the prior unguarded
zone object and passed the revised objects. Inspected the ARM snapshot
function for lock, read and unlock order. The audio prefetch still
checks free space inside its own allocation guard. Old, New and fallback
profile checks passed with ASan and UBSan. No emulator or hardware frame
time or heap samples measured by this static check. Exercise camera turns
and street arrivals with active background loads on a real system.

### 2026-12-12 TTC Toon HQ black door regression

Host only, e447876 plus the ray check. Run
`python3 -I -B tools/perf_test/ttc_doors.py /path/to/zones/2000.tz`.
The older TZ v2 (SHA-256 prefix b7d24cf395d9) failed both near rays.
At z=7, door 0 (x=24.8) had solid black at y=24.658 ahead of the
textured door at 24.702. Door 1 (x=37.5, opposite direction) had
black at y=37.499 ahead of 37.457. Both came from g10 batch 8, layer 1.
The two far rays already hit textured geometry first. The fresh bake
(2bfbd65b5b99) passed all four. The first opaque hits were textured
in g11, y=24.702 and 24.587 for near and far door 0, and y=37.457
and 37.470 for door 1. These rays test geometry order at the two
entrances. Texture contents, animated doors, frame rates, memory and
actual device output still need a separate check.

## 2026-12-12 battle held prop cache, host only

Based on `999f3fb`. `sh tools/battle_fx_test/run_test.sh` passed.
A counting loader saw zero file attempts on neutral, walk and run,
one on a matching Sound pose across both eyes and a second attack,
and one for a missing file across 75 stereo frames. The next attack
retried the missing file. Filling and replacing all six slots retained
the most recently used track. Per slot, 24 bytes for the torso key,
a clip ID and an attack timestamp replace the 80 byte file path.
First reads of real clips are still synchronous. Old and New 3DS
emulator and hardware FPS, heap, linear and VRAM remain unmeasured.

## 2026-12-12 sequential JNT1 reads, host only

Based on `afb792e`. `sh tools/battle_fx_test/run_test.sh <toon-dir>/*.jnt`
checked both hand names and every frame against raw baked bytes on 528
input paths, including 192 copies from the temporary test overlay.
The 336 distinct paths passed under ASan and UBSan. A second host fixture
moved the name table to byte 64 and the samples to byte 256. The seek
fallback matched the standard Sound track. Truncated names and a partial
last frame failed cleanly. The largest observed file was 9632 bytes.
The loader requests a temporary 10 KiB stdio buffer until close.
First opens can still block. No Old or New 3DS emulator or hardware
results yet for FPS, heap, linear or VRAM.

## 2026-12-12 JNT1 frame rate validation, host only

Based on `8c62422`. `sh tools/battle_fx_test/run_test.sh` passed.
One frame loaded at 12 FPS, then zero, negative, both infinities, NaN
and maximum finite float rates failed and left the track unloaded.
A final valid load succeeded. No Old or New 3DS emulator or hardware
FPS, heap, linear or VRAM measurements.

## 2026-12-12 JNT1 section ranges, host only

Based on `7429a7e`. `sh tools/battle_fx_test/run_test.sh <motion-dir>/*.jnt`
passed on 192 baked tracks, also under ASan and UBSan. Synthetic cases
rejected header and table collisions, overflowed offsets and lengths,
and a short file claiming 700 frames. A complete 700 frame file,
a relocated name table and samples placed directly before the table
all loaded. No Old or New 3DS emulator, hardware FPS, heap, linear or
VRAM measurements.

## 2026-12-12 device pairing, host only

Source based on `582c37b`. Ran `bash tools/device_pairing_test/run.sh`
with DEVKITARM, TT_WEB_ROOT and NODE configured. The ARMv6K compile passed
with warnings as errors. ASan and UBSan passed on the host. The 104-byte
host state model exercised both link guards, pending and delayed replies,
stale responses, cancellation, malformed fields, expiry, a clock moving
backward, send failures, state cleanup and one-time delivery.

The optional in-process account service test passed. A pending request was
denied, the browser approved the displayed code, and the Python backend
resolved both grants to one account. The device grant and ticket could
not be reused. No account transport is enabled on Old or New 3DS. No
emulator, console, network TLS, FPS, heap, linear or VRAM measurements.

### 2026-12-12 Old Azahar, zone metadata reads

`dec12-load`, 3DSX `7ab15cb9` (`596490c` plus the `b18aaed` zone change),
offline travel route, no new C++ warnings. All eight arrivals, door
endpoints and both Playground actions passed `travel.py`. Zone open
752 to 233 ms on streets and 368 to 121 ms in TTC; playable 1040 to
2548 ms per arrival. Worst loading frame 1377.85 ms. Reviewed all eight
top pairs against `dec12-travel`: same scenes, Toon pose phase differs.
`round_host.sh` six checks and the retain suite exited 0.

### 2026-12-12 Old Azahar, turning cover

`dec12-orbit-{base,far,cover}` and `dec12-motion-a`, 3DSX `8353722d`
for `458cbd0`, TTC motion script. In-cone hole frames: orbit 29 of 57
(trace only), 25 of 57 (floor only), 0 of 59 (cover); run, run and
turn, and B walk 0 of 208. Fps mean 29.35 to 29.64, linear free minimum
10986 to 10263 KiB, VRAM free 4194 KiB. Capture frames reviewed side by
side. `dec12-cover-movies`: two loopback rounds, 29.62 fps mean, 0 over
100 ms, linear free minimum 8863 KiB. `dec12-cover-travel`: eight
arrivals and both interior titles pass, same playable times. Hardware
turning, stock AI and DSP still owed.

### 2026-12-12 stereo nametag placement, host and ARM objects

Based on `74045fc`. The existing `combo-online` Loopy Lane pair already
separates the Toon and Cog. Moving the Cog sideways in a synthetic case
left a three-pixel gap in the center view but a one-pixel overlap on the
left. The Cog now uses the raised row in both eyes. The Laff popup string
also stays in scope until the text cache reads it.

Host ASan and UBSan passed `tools/perf_test/nametags.cpp` and
`source/ui/test/projection_test.cpp` (405 grid points). A temporary host
Citro2D stub compared 1,004 synthetic frames against the base, including
32 speakers overflowing the glyph cache. All 8,077 mono text draws matched.
All 16,276 stereo text draws kept their original order, strings, colors
and X positions. Only nametag Y changed, with both eyes on the same row.
The stub counted 125 parses versus 150 with separate eye preparation.

Both changed translation units compiled for ARMv6K at -O2 with -Werror.
GCC -fstack-usage reported 119,376 to 119,120 bytes for main and 768 to
736 + 136 for draw and its eye helper, 152 bytes less combined.
No ROM, new emulator run, hardware, FPS, heap, linear or VRAM measurements.

### 2026-12-12 Host and ARM11, animation sampling

Compared with `74045fc`. A three-part Toon cache hit now samples each
part once, down from twice, and keeps each caller's own interpolation.
`python3 -B tools/anim_test/run.py` passed ASan and UBSan with 143,500
streamed and 4,076 resident exact key and blend comparisons, 256 shared
poses, fallback and stride tests. Peak simulated linear usage stayed at
4,000,128 bytes. A separate host comparison used all 416 Toon TTA files
in the Old 3DS QA SD merge. Across 9,152 samples, paired vertex data,
attachment matrices, resident keys and blend weights matched byte for
byte (combined SHA-256 `2ad3791ff6742c157f4bafd8eb07f3f4b49837d08e97d5dda74ceb45e8da5433`).

Host clang -O2 median of five runs of 500,000 three-part cache hits,
alternating owners within one throw window, fell from 79.46 to 47.05 ns
for loops and 54.66 to 40.29 ns for one-shots. The ARMv6K -O2 build of
both changed units passed with warnings as errors. Integer remainder
calls in anim.o fell from three to zero. Combined object text grew by
104 bytes with no extra data or BSS. No emulator or console run here.
Old and New 3DS FPS, heap, linear and VRAM remain unmeasured for this change.

### 2026-12-12 Old Azahar, battle camera syncs

`r2-a-movies` / `r2-b-movies`, 3DSX `703996fd` (`789cc33`, hitch lines
name syncs) and `713a4fc2` (`c844e53`, retire list), loopback four-Cog
fixture, two rounds, no stock AI, no DSP. Active hitches 12 to 3, none
over 100 ms, mean 29.64 to 29.81 fps, exit hitch gone, linear free
minimum 8863 KiB both, VRAM free 4194 KiB. TTC motion: same fps windows,
0 of 269 traced hole frames, orbit and run captures reviewed (pet shop
fish only). `r2-b-travel`: eight arrivals, doors, both Playground actions
and interior titles pass. Retain suite and `round_host.sh` exited 0.
CIA `299a887d` profile: 268 MHz, no L2, Legacy 64 MB, DSP, VRAM RO.
Hardware battle frame rate still owed.

`r2-c-movies` / `r2-c-travel`, 3DSX `4072e8c3` (`ccb89c2`): timer clock at
startup, street graph behind the card. Two rounds 29.83 fps mean, 3 hitches,
slowest 56.30 ms, linear free minimum 8863 KiB. Travel passes; the 2200
graph loads in the 2226 cover phase. CIA `94495ac3`, crtn.o warning only.

### 2026-12-12 Old and New 3DS, host regression and package checks

Client code `53f7fac`, including the upstream integrations through
`20b7e41`. The added GPU lifetime fixture ran on `0f00944`. The earlier
Azahar results above are for other builds. No GUI opened in this pass.
Console frame rate, loading time, actual heap, linear and VRAM usage,
audio and stereo comfort need a hardware check.

* Compared `06c197e` with `74045fc` in an instrumented ASan and UBSan host
  build across 37 local zones. Per profile, 1,010 cells with 128 updates
  each gave 387,840 center and offset-eye passes. Admission decisions,
  resident and planned state, far order and submitted IDs matched byte
  for byte. The test varied lens, placement distance, extra visibility
  and publication timing. Calls to screenRank fell from 25,378,633 to
  3,807,042 on Old and 23,829,347 to 3,631,275 on New. The change uses
  1 KiB of bounded stack scratch during sorting. These counts isolate
  the sorting change. The later pan fix intentionally changes residency.
* Ran `tools/zone_test/retain_test.cpp` and `tools/zone_test/ttc_orbit.cpp`
  with zone.cpp, collision.cpp and address and undefined behavior
  sanitizers. Narrowing only the lens reduced draws from eight to four.
  The invalid lens fallback restored eight. In TTC the earlier alternating
  completions passed. Moving publication before the next update exposed
  one missing mesh per profile at (101, -117). With `857d20f` each schedule
  passed all 900 samples per profile. Old peaks were 909,576 geometry
  bytes, 7,044,096 texture bytes, 132 draws and 14,984 triangles. New
  peaks were 925,884 bytes, 7,579,328 bytes, 136 and 14,999. All four
  peaks per profile stayed unchanged.
* A local mock of the device upload path checked focus at each resident
  sign during turns. It saw 5,997 selected and 17,939 regular cases on
  Old and 23,931 regular cases on New with no stale selection. This
  checks assignments only. Inspect lettering and the plaza in motion.
* In a separate TTC stress run the mock completed either all queued
  reads or just the oldest one every 1 to 16 updates during the orbit.
  Against the same mock before the pan fix, frames with a missing
  in-cone mesh fell from 575 to 200 of 57,600. Completing all reads
  every 12 updates still missed 3/900 Old and 6/900 New. Real SD read
  time and the pixel coverage of a missing mesh remain unknown.
* `bash tools/perf_test/run.sh` passed, including both-eye submission
  tracking, replacement charges over two updates, all eight retirement
  slots and a ninth optional or urgent eviction. Compiled gpu_sync.cpp
  for ARM with TT_PROFILE=0 and 1. Both objects call C3D_FrameSync.
  Only the enabled one references svcGetSystemTick and noteSync.
* The zone unit checks and run_real in `tools/zone_test/run.py` passed
  37 zones, 1,014 floor samples and 426 malformed cases. A local door
  traversal checked 564 triggers with three adjusted paths. The host
  round, animation, battle effects and local network suites passed,
  including 405 projection checks, 49 gags, 391 descriptor vectors,
  two clients, Go Home and reconnection from a dynamic zone.
* `make -j1`, `make cia`, `tools/perf_test/cia_profile.py` and
  `tools/perf_test/memory_calls.sh` passed. Legacy 64 MB, 268 MHz and
  DSP mappings retained. ELF text, data and BSS total 3,948,364 bytes.
  Only the toolchain crtn.o GNU stack warning remained.

### 2026-12-12 Remote movement, host and ARM11

Based on `08728c9` with the `dfc02a1` client header and decoder overlaid
for testing. The original remote handler played a movement clip after
a stationary teleport to Y=150. The new handler snaps heading and
position together and clears derived velocity. Tunnel arrivals face
the local client's direction and finish at local Y=5. Reused slots
lose the previous occupant's tunnel and battle state.

`tools/anim_test/run.py` passed with ASan and UBSan. The new harness
exercises the real RemoteToons handler, with simulated network state,
animation and GPU calls. It checked a delayed reset, heading wrap, 150
frames of irregular updates and idle, large jumps, both tunnel directions,
despawn, reconnect, reparenting, battle and minigame placement. A separate
offline check joined the `dfc02a1` wire fixture to the handler. The reset
and XYH packet produced (1, -2), 30 degrees and neutral on the next frame.
The truncated reset emitted no event. ARMv6K -O2 compilation of the
remote unit passed with warnings as errors. No console, emulator, live
crossplay, FPS, heap, linear or VRAM measurement in this pass.


### 2026-12-14 Occupied streets, stereo and animation, Azahar

Packaged titles on isolated test storage. The starting point checks used
the previous local one-install package. Each new title passed the 268 MHz,
64 MiB profile and content verification against all 8,362 files. Old and New
are emulator modes. Hardware frame pacing, stereo comfort, HOME resume and
actual DSP output need hardware checks. The table records completion of the
script, including negative controls. A completed route can fail an assertion.

Mean and minimum FPS include startup. Late starts and longest gap in refreshes exclude the first sample. Memory is sampled peak heap and minimum free linear and VRAM in KiB. Cmd shows peak sampled command use in percent. Screenshots include capture time.

| Test | Device and target | Mean | Min | Late/starts | Gap | Heap | Linear | VRAM | Cmd | Skipped | Shots | Complete |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 4232e5f occupied-before | Old 60 | 59.00 | 40.9 | 11/2423 | 19 | 9148 | 11731 | 4194 | 11 | 0 | 0 | yes |
| 4232e5f occupied-new-before | New 60 | 58.85 | 37.4 | 12/2417 | 22 | 9114 | 9927 | 4194 | 12 | 0 | 0 | yes |
| 4232e5f stereo-before | Old 60 3D 1.00 | 55.19 | 29.9 | 115/1328 | 2 | 6309 | 11444 | 4194 | 81 | 0 | 0 | PANIC: |
| 5b5e2e7 stereo-fix-old | Old 60 3D 1.00 | 52.23 | 29.7 | 243/1619 | 2 | 7396 | 11188 | 4194 | 70 | 0 | 0 | yes |
| 5b5e2e7 stereo-fix-new | New 60 3D 1.00 | 51.28 | 28.2 | 268/1590 | 3 | 6478 | 8786 | 4194 | 74 | 0 | 0 | yes |
| 5b5e2e7 stereo-fix-old30 | Old 30 3D 1.00 | 29.68 | 28.3 | 7/478 | 3 | 6361 | 10378 | 4194 | 74 | 0 | 0 | yes |
| 5b5e2e7 stereo-capture | Old 60 3D 1.00 | 43.90 | 29.4 | 269/691 | 3 | 6314 | 11188 | 4194 | 72 | 0 | 5 | yes |
| fe3df25 occupied-after | Old 60 | 59.72 | 57.9 | 6/2453 | 3 | 9148 | 11481 | 4194 | 7 | 0 | 0 | yes |
| fe3df25 occupied-new-after | New 60 | 59.55 | 57.9 | 11/2447 | 3 | 9113 | 9875 | 4194 | 8 | 0 | 0 | yes |
| fe3df25 occupied-default | Old 30 | 29.97 | 29.5 | 3/1230 | 3 | 9115 | 9936 | 4194 | 8 | 0 | 0 | yes |
| fe3df25 turnover-after | Old 60 | 59.63 | 56.9 | 9/2449 | 4 | 9148 | 11055 | 4194 | 7 | 0 | 0 | yes |
| 3ddef21 depth-max | Old 60 3D 1.00 | 43.52 | 26.2 | 267/688 | 3 | 6310 | 11188 | 4194 | 72 | 0 | 5 | yes |
| 3ddef21 depth-half | Old 60 3D 0.50 | 43.52 | 24.6 | 267/689 | 3 | 6314 | 11188 | 4194 | 72 | 0 | 5 | yes |
| 3ddef21 depth-mono | Old 60 | 59.08 | 54.8 | 11/949 | 2 | 6310 | 11188 | 4194 | 36 | 0 | 4 | yes |
| 3ddef21 depth-new | New 60 3D 1.00 | 43.55 | 27.0 | 267/689 | 3 | 6478 | 10294 | 4194 | 76 | 0 | 5 | yes |
| 3ddef21 packed-before | Old 60 | 59.58 | 56.9 | 10/2449 | 4 | 9022 | 11252 | 4194 | 20 | 0 | 0 | yes |
| 8817bf9 packed-all | Old 60 | 59.53 | 56.3 | 11/2447 | 4 | 9148 | 11295 | 4194 | 29 | 0 | 0 | yes |
| 8817bf9 turnover-fix | Old 60 | 59.64 | 56.9 | 9/2449 | 4 | 9148 | 11055 | 4194 | 7 | 0 | 0 | yes |
| 8817bf9 i1-motion | Old 60 | 59.56 | 55.7 | 7/1854 | 2 | 6314 | 11188 | 4194 | 36 | 0 | 0 | yes |

The initial full-slider 48 to 64 Toon transition hit svcBreak at 0026f818.
The matching ELF resolves the call at 0026f814 to GPUCMD_AddInternal.
The frame statistic still reported 81% at 48 actors. With a 768 KiB buffer
and live space checks, Old 60 submitted 1,902 draws in the two views at 64
actors. New 60 submitted 2,042. Both finished with no sampled skips. At
64 actors the stereo rate settled near 30. This is an artificial load far
beyond the eight visible remote players. It does not demonstrate a 60 lock.
The 8817bf9 motion run missed seven starts including stress and did not pass
the strict gate. A subsequent launch failed the hidden-window check and was
closed. No performance data from that launch.

Before adjusting depth, horizontal translation measured 49 pixels on the
player and 54 on distant scenery in the 64-actor captures. Full slider now
gives 10 and 12 on Old and New. Half slider gives 5 and 6. At zero the right
eye is omitted. Five lenses, 101 slider settings, 11 distances and 405
ordinary grid points passed the host projection test. Captures include SD
write time. They are for visual comparison only.

Loopback `loopy.py --occupied` starts at 27/42 Laff. It delivers a Field
Office at 2200 block 41 and two Sales buildings at 2300 blocks 3 and 37.
Both playground returns completed by touch and D-pad. Before staging, Old
showed 150.42 and 317.60 ms frames on those loading cards. New showed
167.15 and 367.67 ms. No such hitches were logged after staging on either
60 run. Old time to playable changed from 484/467 to 497/482 ms and New
from 474/566 to 466/466 ms. The 30 run had a separate 54 ms frame as the
Punchline view opened. All required model reads preceded the card drop.

The old `--turnover` trace restored a Toon storefront during a transfer
between Cog owners. The corrected test requires one direct change, a true
release and a takeover on each street. Block 37 stays occupied throughout.
The packed negative control failed the expected-count check at 16 on both
streets. The new trace showed 28 and 21 replacements before reveal in 833
and 696 ms. Loopy Lane logged 57.69 and 70.16 ms hitches with all blocks
occupied. The mask change and further rendering work follow this comparison.

Host performance, projection, player rate, map navigation, fence and real
baked-zone checks passed. The shop client first timed out in a district
without a tutorial manager. Explicit fixture skip passed stock and offers.
The separate device-pairing contract needs Node with Argon2 support. Node
22 lacked it. The pinned Node 24.24.0 passed the offline contract.

### 2026-12-14 Old 3DS street geometry and install compatibility

Same Azahar version, muted and closed after each replay. Full content CIA
verified and title content extracted for each executable. The two streets
use 28 and 21 simultaneously occupied blocks on local loopback. Each also
returns to TTC, once with touch and once with the pad. For CPU comparisons
below, take the mean of the last two one-second samples in each named street
before the teleport control. Capture runs are separate.

| Old 60, mono | Loopy draws | CPU ms | Punchline draws | CPU ms | Whole route late / starts after startup |
|---|---:|---:|---:|---:|---:|
| 8817bf9 | 637 | 12.06 | 516 | 10.14 | 11/2447 |
| e97248b | 595 | 11.30 | 502 | 9.76 | 12/2448 |
| f18148c | 515 | 9.94 | 422 | 8.40 | 12/2449 |

No sampled model skips. The last two builds peaked at 28% and 24% of the
command buffer respectively. Inspected the two street shots and both
return controls. Both street bottom screens matched exactly. The top
screens show the same building shapes, windows and doors, with differences
in the moving Flunky, Toon and sky. These numbers describe emulation only.
The separate e97248b seven-step Old 60 movement test passed the strict gate
on 780 starts after startup. Adding 8 to 64 synthetic Toons and the stride
steps gave 7/1854 late starts. Stereo with 64 synthetic Toons still dips
to about 30 fps. With full depth and all street blocks occupied, Loopy
used 21.21 ms then 18.54 ms and Punchline used 18.13 ms then 15.45 ms
on e97248b and f18148c respectively.

The signed vertex bound test checked 720,000 transformed corners including
moving doors. A separate winding test rejected 60,245 of 120,000 random
placements and checked the sign of each rejected face for both shifted
eyes. Older, two-sided, bent and mixed-winding assets take the full path.
The sanitized mask replay matched 42,208 cases, 34,657,645 triangles and
1,635,302 collapses over the 660 near and 660 far meshes on 17 streets.

At b612539, the bundled Old 60 build loaded the same trolley once during
both returns. All six TTC prop files were staged on each return and the
maps loaded before reveal. Removing suit_wall_0.ttm from a separate copy
of the SD data left both Punchline replacements intact on the bundled title.
The same revision's 3DSX retained the original building for block 37 and
replaced block 3. Restoring the file brought back both replacements. All
three replays completed both trips. The bundled run had 8/2452 late starts
after startup. The SD-only path still showed longer I/O stalls.

The full network fixture rebuilt 1628 vectors with zero mismatches.
Missing and truncated fixtures were rejected. All six local client checks
passed, including reconnect from a dynamic zone. No DC or server changes.

### 2026-12-14 Old 3DS street pacing and five-client checks

The packaged game at 0d1c482 passed the content and profile checks against
8,362 files. Ran the extracted NCCH on a separate Azahar card with the
Old 3DS profile. Timing runs use shots off. Mean FPS includes startup.
Late and total starts exclude the first reporting window. A late start
at 60 spans more than one emulated refresh. Hardware needs a separate check.

| Route at 60 | Mean FPS | Late / measured | Longest gap in refreshes | Peak sampled command use |
|---|---:|---:|---:|---:|
| Offline movement, seven steps | 59.76 | 0 / 780 | 1 | 4% |
| Two streets, three occupied blocks | 59.88 | 0 / 2460 | 1 | 7% |
| Two streets, all 49 occupied | 59.88 | 0 / 2462 | 1 | 18% |
| All 49 occupied, full slider | 59.84 | 2 / 2460 | 2 | 35% |
| Five clients, movement then both streets | 59.87 | 0 / 3480 | 1 | 8% |

Both street routes enter Loopy Lane and Punchline Place through tunnels.
Each returns to TTC once by touch and once by pad. All four arrivals
staged the map and the opening music blocks in each route. Each TTC
return staged all six prop files. No sampled skips. Both full-slider
misses occurred in the first 300 ms after the Loopy Lane tunnel exit.
The trace reported 17.09 and 16.71 ms busy. This is a failing case for
the street pacing check. Plain and fully occupied mono passes succeeded.

At full occupancy, the same settled samples as the preceding table gave
385 draws and 7.80 ms CPU on Loopy Lane, 352 and 7.23 ms on Punchline
Place. At full stereo those were 772 and 14.14 ms, 704 and 13.12 ms.
The ASan and UBSan replay completed 42,208 cases on 660 near and 660 far
models from 17 street files. It covered 34,657,645 triangles and 1,635,302
collapses. This replay checks geometry changes independently of timing.

The mixed run used the ARM title, a browser and three Python protocol
peers for desktop, iOS and Android on a local district. All three saw
the browser, handheld and both VR badge changes. The browser saw both
departures and returns, then removed the departing handheld and peers.
The combined run's idle sample overlapped startup. Check its street
times with --check-streets-60 and use the separate seven-step log for
--check-60. No physical phones, headset or console in that test.

The separate Options and display checks passed on the same CIA. The pad
changed 30 to 60 and touch restored 30. After enabling 60 by touch and
relaunching, SELECT showed 59.8/60 and 0/60 late. Both TTC HQ entrances
had textured teal panels and windows in each eye at full depth. Switching
back to 30 and relaunching gave 0/390 late starts on the same movement
route. All 18 host suites passed at 0d1c482.

A guest finished the tutorial before the final cache changes, at 53c7071.
At 0d1c482 the first exterior exit reached the last cloud at 34 ms from
cover instead of 107 ms. Playable time stayed at 238 ms. Make-A-Toon still
stalled for up to 492 ms when switching rooms. The client entered HQ after
the battle reward. Under severe host load the local server reported two
heartbeat timeouts. Reconnect restarted the tutorial, so that attempt
did not complete. The test used the normal server heartbeat settings.

A fresh guest on the same packaged code and normal heartbeat timeout
then completed character creation, both quest scripts, the Flunky reward,
HQ exit, SpeedChat, allDone, HUD restoration and arrival in zone 2000.
No reconnect on this retry. Cover to the final cloud measured 35 ms
on both exits. The complete run averaged 59.13 fps with 24/9750 late
starts after startup, including character creation and script changes.
The first full-slider movement check had zero misses but only recorded
idle in the startup sample. An independent repeat passed --check-60
with all seven steps represented and 0/780 late starts.

### 2026-12-28 | 3ds-render | overlapping Cog ownership

Baseline 247dea43 and the block-local keep test, macOS host. Rebuilt
the shared Cog exteriors and 2200/2300 sidecars from pinned resources
d00df01a using Panda 1.10.15. Replayed the locally installed TZ2 meshes
with the 28 and 21 occupied blocks. The previous mask differed from the
union of single-owner masks on 1,308 near and 621 far triangles in forward
order. Reversing the owners changed 1,665/124,279 near and 786/49,006
far triangles. Both comparisons now have zero differences. The new
reference failed on the old client. ASan and UBSan passed 3,696 cases,
4,660,896 triangles, 224,250 collapses (previously 221,728), including
restoring the original indices. The two-owner 2311 near/far sample
took 597/290 then 757/333 microseconds per revision in separate host
runs of 100 iterations. The mask is cached between revisions. These
are host CPU samples under load, not frame timings. Both ARM builds
linked. ELF text/data/bss totaled 4,081,036 then 4,081,068 bytes.
No device FPS or heap, linear or VRAM sample from these tests.

### 2026-12-29 | 3ds-render | elevator poses

Compared the pinned DistributedBuilding, DistributedSuitInterior,
ElevatorUtils and ElevatorConstants with the native code. Sampled
Panda 1.10.15 LerpPosInterval at nine quarter-second positions. At one
second the normal street opening was 100% and interior opening 50%.
Both now match stock at 68.75%. The entrance ride totals 4 seconds
before opening, previously 4.5. The entrance stays open through Battle
and closes at Resting. Both eyes now use drawMs. No change to the network
acknowledgement delay. ASan and UBSan elevator_pose passed including
HQ durations, wrapping time, all 15 valid floor panels and wait states.

Measured installed TTM batch and triangle counts before changing the
panels. With both cabs and all five lights visible, the maximum across
the three room layouts changes from 30 to 38 batches and 1,880 to 1,896
triangles. These are separate maxima for static room plus elevators only.
The extra lights already resided in memory. The ARM build passed, with
ELF text/data/bss 4,081,452 bytes. This is host and build evidence.
Device FPS and memory, boarding, reserves and stereo captures still due.

### 2026-12-29 | 3ds-render | top overlays and clip depth

Baseline 247dea43, Azahar 12bde37 Old 3DS, software GPU, muted,
offline, isolated offscreen profile, 30 fps target. Three direct
launch probes did not reach the game. Other active sessions were
left alone. The isolated app bundle did boot. Decoded nonblack boot
targets at 400x240 and 320x240. Boot and idle attempts both reported
4,657 KiB heap used, 16,997 KiB linear and 3,181 KiB VRAM free,
279 ms foreground wait. No boot FPS sample. The longer baseline
logged 30.5 emulated fps including startup, 104 draws, 14,034 tris,
4,659 KiB heap used, 15,203 KiB linear and 4,194 KiB VRAM free.
Next idle window had 30 starts and zero late. Stopped during idle
due to software rendering speed. No motion or hardware timing.

On e4a6ae58 the expanded projection test had 18 failures for nine
clipped anchors and their outputs. Fixed build passed all 405 grid
points and boundary checks. The deferred overlay probe passed mono
and stereo target selection, flush and depth restoration. A HUD
element formerly submitted to one eye now submits to two at nonzero
separation. Empty HUDs skip it. World text uses the per-eye lens.
ARM make passed, text/data/bss 4,083,852 bytes.

Host checks passed for nametags, nametag_edge, map_controls, map_key,
laff_labels, ui_corners, ui_strips, quality, placed_bounds, flat_facing,
legacy_hq, batch_bounds, 12 camera cases, 194 pad navigation checks and
renderer replay (859 draws across 2200 and 2300, 65,536 actor matrices,
street elevator depth in both eyes). The first batch_bounds compile
used the wrong stubs. Reran with tools/anim_test/stubs. Pipeline tests
passed for ground_split (3), far_color (29), near_detail (2, full bake
skipped) and ttc_detail (4). Synthetic compare_views passed 34 checks
after installing SciPy in the local environment. No stock image score
or device timing from these tests.

### 2026-12-29 | 3ds-render | bottom tab text

Compared b4387ab2 with the revised layout using the shipped ImpressBT
metrics (31 px cell height, line feed 30). The 62 px laff pocket
begins at y 176. Two profile cells and the log began at x 8 inside
that band and the offline control hint ran from y 172 to 185.
All four now clear the pocket at x 66 or higher. All 15 timing cells
have separate width limits. A 12-W whisper target with its prefix
measured 118.68 px for 84 available, now fit to 84. Race labels fit
the remaining 138 px. No input rectangles changed. ASan and UBSan
pad navigation passed 348 checks (194 before adding the label checks).
ARM make passed with 4,084,060 bytes of text/data/bss. No FPS or
memory sample for this host check.

### 2026-12-29 | 3ds-render | speech and wide labels

The old word breaker ignored unspaced input and measured the system
face while the renderer used ImpressBT. With the shipped 21-unit W
and 31-high cell at 0.45 scale, 60 W glyphs took one 548.71 px line.
Now all 60 fit four lines, widest 155.47 px (limit 160). Host ASan
and UBSan passed speech_wrap including explicit breaks, capacity,
invalid sequences, multibyte boundaries, fitting a badge and long
toasts. Rechecked nametags, nametag_edge and text_cache (640,000
repeated labels, 64 parses under the test stub). ARM make passed,
text/data/bss 4,084,812 bytes. No hardware timing or memory sample.

### 2026-12-29 | 3ds-render | cold-start stereo captures

On aa197de8 plus the opt-in "only rendercheck:" script, host autotest
passed at 10, 30 and 60 Hz, including input order and at least two
frames per shot. Existing capture checks passed (4 views, 140 attack
shots, one run, one touch). The preliminary make cia passed and
cia_profile confirmed the Old 268 MHz 64 MB profile and VRAM mapping.
15,262,656 bytes, ELF text/data/bss 4,085,060. No installation.

Old Azahar 12bde37, 1x software, mute, isolated development SD, offline,
full slider, 30 target. Decoded 11 3DSX images including boot, both
eyes and bottom for Map, Toon and Debug. The two Aqua Dog labels
shift with the body. The Toon hint and Debug log clear the pocket.
Profiling cells were empty before the first sampling window. Boot
4,657 KiB heap used, 16,997 KiB linear and 3,181 KiB VRAM free.
Debug shows 5,190 KiB heap used, 16,171 KiB linear and 4,194 KiB VRAM
free, 208 draws and 27,994 triangles across two eyes. No elapsed
FPS window. These cold shots have coarse terrain and high contrast
streaks on the awning with the older TZ2 data. No conclusion on
hardware filtering, live HUDs or Cog scenes from this offline pass.

### 2026-12-29 | 3ds-render | foreground under the draw caps

Ran view_sweep against the 37-zone development set at 590e7e1e and
with the new far priority. Of 14,400 rows, only Loopy Lane New60 at
40 degrees changed. A large distant box displaced foreground chunk
10. Now chunks 10 and 11 fit in place of 3. Submissions went from
8 chunks, 50 draws, 14,685 triangles to 9, 52, 14,351. Relative to
Ref60, New60 losses fell from 25 to 23 and close losses from 1 to 0.
Close lower-detail counts rose from 7 to 8. All Old rows identical.
Old30 mean/p95/max draws 65/98/150 and triangles 10150/14388/14999.
Old60 draws 62/97/150 and triangles 9796/13729/14672. Zero accounting
differences or cap overruns. Some misses and skips remain, including
25 misses and 113 skips over 1,440 Old30 samples.

Three timed runs each failed before and passed after. Host user CPU
0.07 s per sweep in all six at 0.01 s precision. Elapsed ranged
1.36 to 3.58 s before and 0.16 to 0.23 s after on a shared host.
No timing improvement inferred. ASan and UBSan view_sweep, retain_test
and ttc_orbit passed. Across 3,600 TTC samples no resident chunk
was missing. Peak geometry Old 845,802 bytes and New 881,442, both
3,076,384 texture bytes, 119 draws and 14,663 triangles. No hardware
FPS or allocator readings. make -j3 cia and cia_profile passed, 268 MHz,
no L2, Legacy 64 MB, DSP and VRAM mapping. ELF text/data/bss 4,085,308
bytes, CIA 15,262,656 bytes. No installation or upload.

### 2026-12-29 | 3ds-render | head clearance at the near plane

LocalAvatar.initCameraPositions looks 1.5 units ahead at head height.
Player::cameraDistance promised head clearance but measured to this
target. At feet 27.606,27.823,4 in TTC one turn reported 3.996 units
with the eye only 2.496 from the head. A sweep of 100 offsets on both
sides of the HQ wall and 90 angles per offset had 6,668 positions
inside the existing 2.5-unit hide radius. Wrong visibility decisions
fell from 1,318 to 0 out of 18,000. Wrong distances at 0.0002 tolerance
fell from 18,000 to 0. This is an input sweep, not a count of visible
artifacts. The near plane and camera sweep radius are unchanged.

Original player_rate passed, expanded test failed on 791d48e0, then
passed on both TZ2 and freshly baked TZ3 with ASan and UBSan at
30 and 60 Hz. Includes colliding orbits, disguised scripted shots,
zero Laff, recovery, jumps, wall contacts and both trigger indices.
Jump apex unchanged at 4.0811 and 4.0833. cogbldg_test passed.
make -j3 cia and cia_profile passed with the baseline memory and
CPU flags. ELF text/data/bss 4,085,684 bytes, CIA 15,262,656 bytes.
No hardware frame or memory sample from the host tests.

### 2026-12-29 | 3ds-render | stock art and texture sampling

Rebaked 2000 with bake_street --separate-boat from the pinned resources
d00df01a. Near TTM texture table counts, including shared references,
were 33 single-level records of 56 in TZ2, 0 of 115 in TZ3. The new
awning records have five levels at 128x128. All three model upload paths
set linear sampling and linear mip filtering for multilevel textures.
The game code and its sampling biases were left unchanged in this check.

Used production Player and collision on both bakes to recover the same
center eye (0,-31.8125,7.1955452), target (0,-18.5,7.1955452), 40.2
degree vertical field of view. Rendered pinned art and DNA at 400x240
in offscreen Panda 1.10.15 TinyDisplay. Panda created default ground
and shadow bins. This static reference omits the avatar and sky,
uses a different renderer and is outside the pinned fidelity gate.

791d48e0, TZ3, standalone 3DSX test in Old Azahar 12bde37, software
1x, offline, muted, full slider, 30 target. Decoded all 11 captures.
Boot foreground wait 957 ms, heap 4,659 KiB used, linear 15,536 KiB
and VRAM 3,181 KiB free. Debug during streaming showed heap 6,065 KiB
used, linear 15,013 KiB and VRAM 4,194 KiB free, 216 draws and 24,685
triangles across two eyes. No complete timing interval. Compared with
590e7e1e on TZ2, the shop signs show lettering and the high-contrast
black streak is gone. The paving changes from solid to tiled after Map.
Place::streamReady allows near upgrades after coverage. The reference
still has sharper signs and more cannon detail. No global filter change.

The fresh TTC substitution in the same 37-zone set repeated the
view_sweep failure before and pass after. New60 lost/close 23/1 to
21/0. No other trace row changed. Old30 draws 68/112/150, triangles
9867/14011/14999, 25 misses and 121 skips. Old60 draws 61/106/150,
triangles 9370/13482/14672. TTC orbit passed both schedules on both
profiles with 0/3,600 missing. Old peaks 909,576 geometry bytes,
7,044,096 texture bytes, 132 draws and 14,984 triangles. New peaks
925,884 bytes, 7,579,328 bytes, 136 draws and 14,999 triangles.

### 2026-12-29 | 3ds-render | matched movement

Azahar 12bde37 Old, 1x software, clock 100%, GPU timing simulation
off, muted, offline 3DSX, slider 0, 30 target. Same fresh TTC on
247dea43 and a8e3c764. Both completed "only run forward" with the
following in-game measurements. The emulator ran slower than real
time. Boot for both was 957 ms foreground wait, heap 4,659 KiB used,
linear 15,536 KiB and VRAM 3,181 KiB free.

| Window | Emulated fps both | Late/starts both | CPU ms before/after | GPU ms both | Draws/tris both | Heap used KiB before/after | Linear/VRAM free KiB both |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Startup | 30.8 | 1/31 | 0.00/0.00 | 0.52 | 114/13377 | 6008/5564 | 14321/4194 |
| y 19.5 | 29.9 | 0/30 | 3.36/3.38 | 0.50 | 124/13998 | 4984/4984 | 12750/4194 |
| y 39.6 | 29.9 | 0/30 | 3.77/3.79 | 0.50 | 124/13998 | 4663/4663 | 12393/4194 |

The startup gap was 129 then 130 VBlanks. Both later windows had a
maximum gap of two. Both command buffers reported 5%, skipped 0.
The subsequent dump took 108.79 ms with a seven-VBlank gap on each
build. The bottom RGB captures matched and 16 of 96,000 top pixels
differed. This short sample cannot establish sustained hardware timing.

Final make -j3 cia yielded SHA256
04154909e27c2eaa9abac9ed410bb70958050a156dc838f6c3c678f9185e8136.
DevkitARM 16.1.0 reported its crtn.o GNU stack note warning.

### 2026-12-29 | 3ds-render | matched close-up

Built two temporary 3DSX test variants from 791d48e0 and a8e3c764.
Only shortened the first two pose holds in the scratch copy of the
autotest driver from 25 s to 0.12 s. No changes to shipping camera
logic, projection, assets or CIA. Same isolated Old Azahar, software
1x, 30 target, full slider, mute and offline. Both boots reported 957
ms foreground wait, heap 4,659 KiB used, linear 15,536 KiB and VRAM
3,181 KiB free. Too short for a complete FPS window.

The TTC spawn posed at (0,-20,0) with heading zero, target
(0,-18.5,7.1955452). At eye (0,-21.25,7.1955452) the old build drew a
cut head filling the lower center and an isolated name against the sky.
Both disappeared after the fix. RGB pixels changed in 16,237 left and
16,301 right positions, zero on the bottom. At eye (0,-31.8125,7.1955452)
all three images matched pixel for pixel, with both body and name back.

### 2026-12-29 | 3ds-render review | Cog elevator fields and first control

On 5375b8d7 a production reader probe with two active Cogs and an empty
reserve list retained zero active Cogs. The corrected reader retains two.
The new cog_elevator host replay passed under ASan and UBSan, including
a promotion without a Joining state, repeated updates, a clock rollover
and every truncated prefix of the roster. Elevator and interior records
changed from 124/172 to 124/160 host bytes. ARM 3DSX linked at 4,086,196
bytes text + data + BSS, up from 4,085,684. The panel changes tint, with
the same mesh submissions. This replay does not measure GPU time.

Azahar 12bde37, portable offscreen, software 1x, muted, Old at 30, offline.
A direct launch did not start the game, so there were no samples. Launch
Services started the 247dea43 control on a scratch TTC v3 bake with new
animated props and no map sidecar. Boot foreground 957 ms, heap 4,668 KiB
used, linear 14,880 and VRAM 3,181 KiB free. Startup 30.8 emulated fps,
1/31 late. Both subsequent run-forward windows 29.9 fps, 0/60 late,
CPU 3.42/3.83 ms, GPU 0.50 ms, 127 draws, 14,065 triangles, 5% commands.
Last memory sample 4,672/11,738/4,194 KiB in the same order. Screenshot
108.79 ms. Excluded this run from the matched comparison.

### 2026-12-29 | 3ds-render review | Street handover

Production pumpAssets with 49 synthetic occupied blocks and resident
mesh stubs yielded 50 facades on overlap and 48 in waitForVictors.
Both must be 49. The revised replay checks both orders, a timestamp
wrap, the tie break, exact handoff times with and without visible
victors, the Toon door, an absent landmark, pending assets and sparse
TSB IDs. The masks still use real geometry in the separate street replay.

Five alternating host CPU runs of 100,000 pumps each on the same input
gave medians 2.087 us before, 2.304 us with arbitration alone, 0.822 us
with the 128-byte lookup. The ranges were 2.055 to 2.108, 2.296 to
2.336 and 0.821 to 0.833 us respectively. Initial unpaired host probes
varied from 0.911 to 3.529 us under changing system load. No ARM timing
is inferred. A scratch test first lacked a matrix stub, then included
the added test twice. Both harness errors were fixed before measurement.

Azahar 12bde37 Old software 1x muted offline at 30, 247dea43, restored
map and TTC v3. An initial start was skipped because another Azahar
was active. The retry booted in 957 emulated ms at 4,667 KiB heap used,
15,102 KiB linear and 3,181 KiB VRAM free. A host build overlapped startup
and was paused. A timeout ended the run after 528 wall seconds, before
a complete fps sample was flushed. Excluded from pacing comparisons.

ASan and UBSan passed the handover fixture, real field readers and both
orders of the real masks in 3,696 cases, 4,660,896 triangles and 224,250
collapses. These are host checks, without GPU or device memory samples.

### 2026-12-29 | 3ds-render review | Floor sequence and camera

A new host replay uses the production interior, synthetic cab anchors
and a stubbed asset worker. The first test link needed a worker poll
stub. With that included, ASan and UBSan passed four floor entries,
a repeated middle layout, a stale exit seat, rotation by 90 degrees,
duplicate state application, shutdown and re-entry. The camera looks
back at the cab from local Y 14. The 18 quarter-second height samples,
including rollover, passed against the ElevatorUtils intervals. These
checks do not verify rendering, gameplay timing or a network session.

The checked-in door orbit samples both signs of the 0.1 to 10 unit
diagonal offsets from (31.006,31.223,4) at four-degree heading steps.
Of 18,000 poses, 6,506 were at most 2.5 units from the head. Baseline
247dea43 missed 18,000 distances and 1,218 visibility decisions on
this grid. The branch missed zero on both TTC data sets. The prior
1,318 count did not specify its grid and is not reproduced here.
The 30 and 60 Hz controller suite passed with jump peaks 4.0811 and
4.0833. No device FPS or memory samples for these host replays.

### 2026-12-29 | 3ds-render review | Duplicate minigame actors

Compiled the minigame branch, visible selection condition and common
actor calls extracted from main.cpp with recording host stand-ins.
Exercised three externally placed participants and a separate smoothed
case. In each case the number of calls to each of Suits::draw and
RemoteToons::draw fell from two to one in mono, four to two in stereo.
The stereo placement calls for the three participants fell from six to
three. The shared visible selection ran once in both modes. These are
function counts, not GPU batch counts or timing samples. No device
metrics or multiplayer minigame captures were obtained here.

### 2026-12-29 | 3ds-render review | Stereo healing and damage

Both popup sites projected the fighter but passed zero instead of
the resulting depth. At depth 10 with a full slider and a one-unit
near plane that gave zero separation where the world has 9.6 pixels.
The two eye shifts now match the projected point with foreground
priority retained. The projection host test passed 405 grid points
and the lens, slider and depth sweep with ASan, UBSan and warnings
as errors. Invalid horizontal or vertical coordinates now preserve
all caller outputs. No stereo battle capture or device timing here.

### 2026-12-29 | 3ds-render review | Elevator capture and outside map

Offscreen Old Azahar 12bde37, software 1x, full slider, muted, offline.
A temporary 3DSX based on 6de78b86 loaded the real first room, two
cabs and five floors of lights through the production batch. Supplied
a synthetic Elevator state and fixed elapsed time at 4/5/6 seconds
for the three rendercheck shots. Hid the local actor and its shadow.
The comparison does not exercise joining a live building.

Eleven images including boot, three pairs of eyes and both screens
were written. Boot 957 ms, heap 4,667 KiB used, linear 15,102 and VRAM
3,181 KiB free. The capture window included startup and writes of
158.92 ms. It recorded 8.8 emulated fps, 4/9 late, CPU 107.75 and
GPU 0.67 ms, 66 draws and 3,150 triangles for stereo. Heap 6,047,
linear free 13,560 and VRAM free 4,194 KiB. The last write took
202.18 ms. Wall time was 532.79 seconds. Exclude from motion timings.

Compared the rising and falling green-channel edges of the opening
using the median over rows 167 through 200. At 5 seconds the Panda
reference had edges at 135 and 263. Left eye 131/257, right 141/267.
At 6 seconds Panda 106/291, left 102/286 and right 112/296. The
stereo midpoint of each edge was within one pixel of the reference.
This checks door travel in one view. Raster filtering still differs.

The fixture also showed a retained exterior map. A scratch host replay
of the map block with two remote markers under ASan and UBSan showed
that a rider at X 5 overwrote the street X 35 and both remotes leaked
onto the street. After the fix the arrow stays at 35 with zero rider
markers. It hides on direct entry and a different branch. On return
outside X 90 and both markers resume. The scratch array count produced
a Clang extension warning in the first harness. No input changes.

### 2026-12-29 | 3ds-render review | Independent verification

Compared 247dea43, incoming 5375b8d7 and the reviewed branch. A clean
export of the base source and a worktree build of the incoming branch
both passed make -j3 cia and cia_profile. ARM text + data + BSS totaled
4,081,036 and 4,085,684 bytes. Package sizes 15,258,560 and 15,262,656
bytes. Both profiles were Old, 268 MHz, no L2, Legacy 64 MB, DSP and
read-only VRAM mapping. All ARM links warned about the devkitARM 16.1
crtn.o GNU stack note. No diagnostics from client source.

Rebaked shared Cog exteriors, 2200 and 2300 sidecars and 2000 with
separate boat in scratch from the pinned resource tree d00df01a.
Compared building and ride code with 2b366a23. Using the installed
meshes and new sidecars reproduced 1,308/621 near/far differences
from the union of single-block masks and 1,665/786 on reversing the
order at baseline. The branch had zero for both comparisons. Both
versions passed their own plain and sanitized reference replays.
Across 100 revisions on 2311, host CPU samples changed from 640.4/287.7
to 634.1/274.7 us near/far. This is insufficient to establish a speed
change. The independent old projection run had nine accepted invalid
points and nine output mutations, versus zero in the revised test.

Three unsanitized runs per version on each data set took 0.09 seconds
user CPU each at 0.01 second precision. Installed elapsed times were
0.17 to 0.23 s before, 0.14 to 0.24 after. New TTC times were 0.15 to
0.21 before and 0.14 to 0.19 after. Only Loopy New60 at 40 degrees
changed in each 14,400-row comparison. Baseline failed with foreground
loss, 8 chunks, 50 draws, 14,685 triangles. The branch passed with
9 chunks, 52 draws, 14,351 triangles. Every Old row matched. No
accounting discrepancies or cap violations in the scene sweeps.

Final sanitizer checks passed with the installed and new TTC bakes.
Old30 draws mean/p95/max were 65/98/150 and 68/112/150, triangles
10,150/14,388/14,999 and 9,867/14,011/14,999. Miss/skip counts
25/113 and 25/121 per 1,440. Old60 draws 62/97/150 and 61/106/150,
triangles 9,796/13,729/14,672 and 9,370/13,482/14,672. Miss/skip
49/210 and 49/230 per 2,880. TTC orbit had zero missing resident
chunks in 3,600 steps per bake. Old peaks were 845,802 geometry and
3,076,384 texture bytes with 119 draws and 14,663 triangles, versus
909,576 and 7,044,096 bytes with 132 draws and 14,984 triangles.

Passed nametags, elevator_pose, speech_wrap, placed_bounds, flat_facing,
quality, legacy_hq, top_overlay, ui_corners, ui_strips, text_cache,
batch_bounds, laff_labels, nametag_edge, map_key, map_controls,
projection, autotest, player_rate, padnav (348), camera sphere (12),
cogbldg_test, renderer (859 ordered street draws and 65,536 matrices),
retain_test, view_sweep, ttc_orbit, hidden_replay and cog_room. The
first scratch autotest compile used the wrong include order and a
premature TTC check ran before the bake existed. Both passed on rerun.
Confirmed 60 wide glyphs wrapped from 548.71 pixels to four lines with
a 155.47 pixel maximum. Text cache resolved 640,000 labels in 64 parses
under its stub. The pipeline suites passed ground_split (3), far_color
(29), near_detail (2, full-world hash case skipped), ttc_detail (4)
and synthetic compare_views (34, with SciPy in temporary storage).
No official fidelity score. No device FPS or memory from host tests.

Reassembled TTC offscreen at the branch camera with Panda 1.10.15
TinyDisplay. Rechecked the packed texture table with the correct
48-byte record stride after discarding a scratch 32-byte probe.
TZ2 had 33 of 56 near records with one level, v3 had 0 of 115.
The branch's earlier paired shots differ by 16 RGB pixels on top
and none below in motion. At the 1.25-unit fixed pose the differences
were 16,237/16,301 left/right pixels and zero below. At normal distance
all three matched. These are fresh pixel comparisons on existing
captures, not new timing runs. Reviewed both eyes and the Map, Toon
and Debug panels separately. The old awning streak and missing sign
detail are visible on TZ2. Fresh sign text is still softer than Panda.

The normal door at one second matched Panda at 0.6875 in nine interval
samples. Measured bottom, middle and boss room plus two cabs with one
lamp each at 30/1,569, 26/474 and 27/1,880 batches/triangles. Five
lamps per cab yield 38/1,585, 34/490 and 35/1,896. The seven extracted
leaf and light nodes have identity transforms. Recorded stock-asset
reference views for each module at 4, 5 and 6 seconds with both cabs.

The 6de78b86 ARM build produced a 15,262,656 byte CIA. Its ELF totaled
4,089,836 bytes. The profile check confirmed the same Old system flags
and VRAM permissions as the baseline. The preceding incremental 3DSX
build linked during review. The CIA build recompiled the final headers,
entry point and balloon code. Repeated both map harnesses with a
constexpr count under -Werror plus ASan and UBSan. Outputs matched.

Final debc1b86 make -j3 cia and cia_profile passed. The CIA was
15,262,656 bytes. ELF text 2,555,248, data 142,240 and BSS 1,393,540,
total 4,091,028 bytes, 103,276 below 4 MiB. Old 268 MHz, no L2,
Legacy 64 MB, DSP, read-only VRAM mapping. Only the crtn.o linker
warning. No installation, distribution or hardware timing claim.

### 2026-12-29 | 3ds-render review | Matched motion on final code

Used the same fresh scratch TTC v3 set for 247dea43 and debc1b86,
including the same animated props and absence of a minimap sidecar.
This pair supersedes the initial exclusion of the first control for
motion only. It does not verify the restored map. Old Azahar 12bde37,
portable, muted, offline, software 1x, slider zero, target 30, GPU
timing simulation off. The two wall times were 126.34 and 1,007.49
seconds on a shared host under very different load. Compare emulated
counters only. Both reported 957 ms foreground, 4,668 KiB heap used,
14,880 KiB linear free and 3,181 KiB VRAM free at boot. Both startup
windows were 30.8 emulated fps with 1/31 late.

In the next two one-second windows both builds logged 29.9 fps, 0/60
late starts, 127 draws, 14,065 triangles, 5% command buffer, no skips
and 0.50 ms GPU. CPU samples went from 3.42/3.83 to 3.44/3.81 ms.
Last motion readings for both were 4,672 KiB heap used, 11,738 linear
free and 4,194 VRAM free. The later screenshot went from 108.79 to
125.50 ms. Both boot and run RGB images matched at every pixel on
both screens. Neither run establishes physical 3DS pacing. The game
and portable emulator were closed and build outputs removed.

### 2026-12-29 | 3ds-render final pass | Field Office takeover

At 623fd989 the reader grouped becomingCogdo with cogdo. In the
resident replay the new office was visible at 0 and 6,799 ms. A cold
normal landmark was still unrequested at 100 ms. The first scratch
probe failed its later boundary assertion because it left the landmark
unrequested until that very step. The permanent replay separates
pending and settled cases. DistributedBuilding.animToCogdo and
animToSuit in 2b366a23 both use 85% of eight seconds.

The field reader and Cog contract tests passed. The two new handoffs
keep 48 other facades at 6,799 ms, 49 at 6,800 ms if ready and 48 if
pending. Returning to the existing office does not start another drop.
Rebaked the shared exterior and 2200/2300 sidecars with d00df01a and
Panda 1.10.15. On installed meshes the two-street replay passed 3,696
cases, 4,660,896 triangles and 224,250 collapsed. Five interleaved
100,000-pump runs with 49 resident blocks gave host CPU medians of
0.835 us incoming, 0.876 us on the first fix and 0.780 us after taking
the stable Suit path first. No GPU, console memory or FPS measurement.

### 2026-12-29 | 3ds-render final pass | Remote elevator seats

Replayed a four-floor trip with riders in slots 1 and 3, a 90 degree
entrance and two repeated middle layouts. In the 623fd989 replay the
remote in slot 3 had no override on any floor and stayed at the fixture
origin. The production room and RemoteToons replay now puts that peer
at X -3, 7, 7 and 17 respectively, Y 4.5, Z 3.1, heading 270. It
selects looping neutral and releases the pose in Battle. ASan and UBSan
passed. This exercises the roster, transforms and override, without a
live peer, emulator timing or console memory figures.

### 2026-12-29 | 3ds-render final pass | Clean builds and regressions

Compared archived lane baseline 247dea43 with 231ddb7d. Incoming code
for this pass was 623fd989. Built both ends from clean outputs with
`make clean` and `make -j3 cia`. Both 3DSX and development CIA builds
passed. Both passed `tools/perf_test/cia_profile.py` at 268 MHz, no L2,
Legacy 64 MB, DSP and read-only VRAM. Four assembler end-of-comment
warnings from shader embedding and the devkitARM 16.1.0 crtn.o GNU
stack warning on both. No C++ warnings. Rechecked final package size,
profile and ELF directly. No CIA installation or distribution.

| Revision | CIA bytes | Text | Data | BSS | Sum |
| --- | ---: | ---: | ---: | ---: | ---: |
| 247dea43 | 15,258,560 | 2,545,384 | 142,240 | 1,393,412 | 4,081,036 |
| 231ddb7d | 15,262,656 | 2,555,840 | 142,240 | 1,393,540 | 4,091,620 |

Replayed the same 49-block fixture in five interleaved runs of
100,000 resident updates per revision. Median host CPU times in us
were 2.072 baseline, 0.827 incoming, 0.810 final. Overlap and victory
counts were 50/48 baseline and 49/49 on both later versions. A two-ID
active roster without reserves stored zero IDs on baseline and two on
final. The production field test also passed truncation, promotions,
repeats and exit timing. Ran the room and ownership tests with ASan
and UBSan. Replayed collisions and masking on 69 near and 69 far
models from 2200 and 2300 with rebuilt sidecars. Reversing packed
owners changed 1,665 near and 786 far triangles on baseline. The
difference from the union of individual masks was 1,308/621. Both
checks yielded 0/0 on final. 2311 mask revision CPU samples over 100
iterations went from 1,818.1/827.9 to 1,860.3/838.3 us near/far on
this host. Correct masking collapsed 6,130/2,029 triangles there,
up from 6,094/1,994. No mask speedup claimed.

Matched the nine quarter-second positions against a new Panda 1.10.15
easeOut interval. The one-second fraction was 0.6875. Verified the 18
ride heights, 15 panel configurations, wrapping timestamps and boundaries
with elevator_pose. Read the installed TTM headers for the first, middle
and boss rooms with two cabs and both leaves each. One light each cost
30/1,569, 26/474 and 27/1,880 batches/triangles. With five each the
totals were 38/1,585, 34/490 and 35/1,896. Checked both anchors against
TCB for all three rooms and identity transforms for the seven moving
or tinted nodes per cab. Rendered all three modules at 4, 5 and 6 seconds
from the original BAMs using Panda TinyDisplay.

Recompiled the map logic and minigame call sites from both versions
with stub actors, ASan and UBSan. Fixed a variable array warning in
the scratch stub by giving it a constexpr limit and repeated both.
On 2311 a rider at X 5 replaced the cached street X 35 with two
peer markers on baseline. Final retained 35 and showed no room peers,
hid the arrow on direct entry or a branch mismatch, and resumed at
36 with two peers outside. For each of placed and smoothed players,
the non-driving stereo path went from four calls per group to two
for both Cogs and remotes, and from two placement queries to one.

UI and rendering host checks passed for nametags, speech_wrap,
placed_bounds, flat_facing, quality, legacy_hq, top_overlay,
ui_corners, ui_strips, text_cache, batch_bounds, laff_labels,
nametag_edge, map_key, map_controls and projection. A 548.71 px word
wrapped into four lines at most 155.47 px wide. Baseline accepted nine
anchors inside the near plane and overwrote nine sets of outputs.
Final rejected all nine without mutation and passed 405 grid points.
Passed 348 pad checks, 12 sphere casts, 30/60 Hz remote motion and
pose resets. The first autotest compile found the real front-end header
before the stub. Corrected the include order. The script replay passed
four TTC views, 140 attack shots, one run and one battle touch using
stubs. Renderer tests passed stereo state, 859 ordered draws on two
streets, 65,536 actor matrices and street elevator depth in both eyes.

Pipeline tests passed ground_split (3), far_color (29), near_detail
(2), ttc_detail (4) and test_compare_views (34). Skipped the optional
full-world hash test, which needs a matching full detail bake. The
first TTC bake stopped at missing Pillow. Retried with dependencies
in scratch storage. Rendered the three stock near views at 55 degrees
with TinyDisplay. Detail scores rounded to 778 TTC, 554 street, 533
Dock. Replayed the controller at spawn and rendered the original TTC
assets with vertical FOV 40.2, eye (0, -31.8125, 7.1955452), target
(0, -18.5, 7.1955452). These references do not certify the official
pinned fidelity gate. No device FPS or device memory for host tests.

### 2026-12-29 | 3ds-render final pass | Matched motion with map

Old Azahar 12bde37, 1x software, GPU timing simulation off, zero
slider, 30 target. Used isolated, muted, offline, offscreen profiles
and the clean 3DSX files. The initial -platform launch argument was
rejected before boot, so that attempt has no counters. Set the
offscreen Qt environment and checked the private storage paths.
Used the installed TZ2 TTC and map, with the same restricted SD set
on both runs. The logs report six absent butterfly wing sets. The
offline path does not draw those network actors. DSP was unavailable
in the 3DSX session. No live traffic or installed file changes.

| Measurement | 247dea43 | 231ddb7d |
| --- | ---: | ---: |
| Foreground wait in ms | 279 | 279 |
| Boot heap used, linear free, VRAM free in KiB | 4,656 / 17,327 / 3,181 | 4,656 / 17,327 / 3,181 |
| Startup fps, late starts | 30.5, 1/31 | 30.5, 1/31 |
| Next two windows in fps | 29.9 / 29.9 | 29.9 / 29.9 |
| Late starts in those two windows | 0/60 | 0/60 |
| CPU samples in ms | 3.64 / 2.92 | 3.63 / 2.96 |
| Reported GPU in ms | 0.50 | 0.50 |
| Draws, triangles, command buffer | 101 / 13,949 / 5% | 101 / 13,949 / 5% |
| Motion heap used, linear free, VRAM free in KiB | 4,657 / 15,711 / 4,194 | 4,657 / 15,711 / 4,194 |
| Later screenshot cost in ms | 108.79 | 108.79 |
| Wall seconds from launch to stop | 1,190 | 501 |

Compared decoded RGB pixels. Both boot images and the run map were
identical. Five of 96,000 run top pixels differed, two in the scene
and three near the glove. Maximum channel difference 32. Cause
unisolated. The previous exact-match claim does not hold for this
pair. These timings exclude screenshot writes from ordinary motion.
Wall time reflects contention on the shared host. Hardware frame
time remains unknown.

### 2026-12-29 | 3ds-render final pass | First room in stereo

Built a separate scratch 3DSX from the 231ddb7d objects and recompiled
the entry point and interior with fixture access. Linked with the same
crtn.o warning. Supplied an offline five-floor Elevator, finished the
asset batch at the fence, hid the local actor and held the shared
door and camera clock at 4, 5 and 6 seconds. No fixture in the CIA.
The first floor was ready at all three times. Captured both eyes and
the lower panels with the same isolated Old software profile at full
slider. Direct entry showed the map without an arrow. No live riders.

Over rows 167 through 200 the median green edge columns at 5 seconds
were 131/257 left and 141/267 right against Panda 135/263. At 6
seconds they were 102/286 and 112/296 against Panda 106/291. The four
stereo midpoint errors were +1, -1, +1 and 0 pixels. Boot foreground
279 ms, 4,656 KiB heap used, 17,327 linear and 3,181 VRAM free. The
capture window included a 526.70 ms forced load and 158.85 to 158.93 ms
writes. It reported 7.9 emulated fps, 4/8 late starts, CPU 0.00, GPU
0.66 ms, 68 draws and 3,154 triangles across both eyes. Heap 4,880
KiB used, 16,101 linear and 4,194 VRAM free. Exclude this fixture
from motion timings. Wall time from launch to stop was 301 seconds.

Separately measured clearing poses plus synchronizing the same floor
with and without the new remote placement. Five interleaved runs of
200,000 updates per configuration, median host CPU in us. With one
remote, 623fd989 to 231ddb7d went from 0.03342 to 0.06274. With seven
it went from 0.03760 to 0.17724. Checked every pose flag. This measures
the added CPU work in isolation, without a device, drawing or network.

### 2026-12-29 | 3ds-render final pass | Streaming and camera

Ran retain_test, player_rate, ttc_orbit and view_sweep with ASan and
UBSan. Compared optimized baseline and final traces using the installed
37-zone directory, then substituted a fresh TTC from bake_street.py
with --zone 2000 --separate-boat. The baker passed. Counts from TZ and
TTM headers were 33 of 56 near records with only level zero on TZ2
(7,558,400 bytes) and 0 of 115 on TZ3 (10,256,128 bytes). The end-to-end
detail hash check needs more than these files. The legacy set stayed
in place.

On both datasets the 18,000-pose controller replay found 6,506 poses
inside 2.5 units. Baseline distances disagreed with the eye to head
distance 18,000 times with 1,218 wrong visibility decisions. Final
had zero for both. The 30 and 60 Hz motion, jump, low Laff, recovery,
wall and two door tests passed on both. Alternating and next-frame
orbits each ran 900 samples on Old and New with zero missing resident
chunks, 3,600 samples per dataset. Old peak geometry/texture bytes
were 845,802/3,076,384 installed and 909,576/7,044,096 rebuilt.

Each baseline sweep failed for one lost foreground chunk. Both final
sweeps passed with no reported budget violations or close losses.
One row of 14,400 changed in each pair, Loopy New60 at 40 degrees,
50 draws and 14,685 triangles with two skips to 52 and 14,351 with
none. No Old rows changed between code versions. For Old30 on the
fresh bake the average/p95/peak scene estimates were 68/112/150 draws
and 9,867/14,011/14,999 triangles. It counted 25 missing and 121
skipped chunk observations across 1,440 samples, versus 25 and 113
on installed data. Fresh Old60 peaked at 150 draws and 14,672
triangles. These host measurements cover planned world submissions,
without the rest of a rendered frame. No hardware FPS or memory claim.

### 2026-12-29 | 3ds-render final pass | TTC stereo and UI

Used the same 231ddb7d 3DSX, Old Azahar software configuration and
full slider. The control used the installed 2000.tz and points, the
second run the new zone and points. Both used the same map, animated
props and trolley sidecars. Each wrote 11 images, including boot and
three stereo pairs with their lower panels. Across all five completed
runs, verified sizes, nonblank output, offline mode, Old profile,
software renderer, private SD and GPU timing setting for 41 captures.
Local PNGs and filtered counters are in sdmc-out/render-audit/final.
The short panel scripts finished before a full FPS window. Both show
0/0 intervals in Debug. Do not use the displayed zero as a frame rate.
The partial frames include stereo writes of about 159 ms each.

| Measurement | TZ2 control | Fresh TZ3 |
| --- | ---: | ---: |
| Foreground wait in ms | 279 | 957 |
| Boot heap used, linear free, VRAM free in KiB | 4,658 / 16,777 / 3,181 | 4,660 / 15,248 / 3,181 |
| Debug heap used, linear free, VRAM free in KiB | 5,190 / 15,951 / 4,194 | 6,065 / 14,725 / 4,194 |
| Stereo Debug draws / triangles | 220 / 28,426 | 228 / 25,117 |
| Wall seconds from launch to stop | 141 | 114 |

Counted pixels with every channel below 32 in x 300..384, y 68..89.
The first awning sample changed from 159/149 left/right to 0/0.
For the left sign, x 45..99, y 78..105, all channels above 210 went
from 0/0 to 331/307. In the Toon sample the control had a green strip
on the paving, 403/360 pixels with green more than 8 above red and 20
above blue in x 280..384, y 143..156. The new bake had zero there
in all three pairs. This checks these crops only. On TZ3 the paving
was plain in Map and Toon and tiled by Debug as detail arrived. Signs
were still softer than the Panda reference. The reference is static
and omits the player and sky. Kept linear minification, magnification
and mip interpolation. The Map and Toon bottom images matched across
packs, while Debug differed at 2,217 pixels. The name tracked each eye
and the control hint and Debug lines were clear of the laff pocket in
these samples. No sustained timing, live takeover or physical stereo
claim. All private emulator processes were closed.

### 2026-12-31 | 3DS rendering QA fixes | Host regressions

Linux x86-64, client f32147f5, Clang 21 with ASan and UBSan. All five
regressions in `docs/qa-fixes-3ds-render.md` passed. The production field
reader handled rejected rider lists, tick ties and wrap, clock sync and
victory generation order. The street replay passed ownership, boarding,
clocks, closed doors and 42,208 mask cases on all 17 streets. The room
replay passed four floors with sparse seats. Remote placement, per-eye
Cannon positions, Tug of War and the main-loop order passed. The renderer
replayed 12,693 ordered draws across 37 zones and matched 65,536 actor
matrices. No device FPS, heap, linear or VRAM measurements on the host.

### 2026-12-31 | 3DS rendering QA fixes | Linux suites and 3DSX builds

Ran native commands under the exclusive native build lock using isolated
scratch trees. The fixed client source matches f32147f5. The optimized
street and Cog room replays matched the sanitizer checks above.

- All 48 checks in `tools/perf_test/round_host.sh` passed. The 30/60 Hz
  player test counted 6,506 of 18,000 door poses inside 2.5 units. The
  alternating and next-frame TTC orbits missed no resident chunks across
  3,600 Old and New samples. The 14,400-frame sweep reported zero close
  losses and zero submission count differences. Loopy had three simulated
  texture peaks above 8 MiB at each New rate, up to 9,060 KiB at 30 and
  8,374 KiB at 60. All Old rows stayed within budget. The host's
  `completeLoads()` omits device admission and GPU fences.
- `tools/perf_test/run.sh` passed, including the capture sequence for four
  TTC views, 140 attack shots, a run and a battle touch. The zone suite
  passed six format tests and 37 zones with 975 floor samples and 444
  malformed files. The suit suite compared 7,207,208 poses with no errors.
- Network tests passed 1,628 DC vectors, local two-client and reconnect
  cases. The remaining host suites passed, including collision, pad
  navigation (348 checks), avatar, battle, building, boss, clerk, estate,
  racing, golf and other minigame tests. The ARM UI probe measured 104,888
  bytes against 112 KiB. No physical device, live server or emulator run.
- Ground splitting, far colour, near detail, TTC detail and fidelity
  comparison tests passed 72 cases. The optional `TT_DETAIL_ZONES` hash
  test was skipped. The available 37-zone pack is a different bake from
  the 23-zone reference. No visual fidelity result follows from these runs.

Used `make clean` and `make -j3` with devkitARM 16.1.0 for each client.
Both passed `tools/perf_test/memory_calls.sh`. ELF text + data + BSS rose
from 4,092,020 to 4,093,028 bytes, leaving 101,276 bytes below 4 MiB.
Both builds printed four assembler end-of-comment warnings for generated
shader data and a missing GNU-stack note warning for the toolchain's
`crtn.o`.

The full build used a scratch copy of the Linux data pack with the factory,
mint, office and interior prop fixtures regenerated from the pinned sources.
The previous fish and star props differed from fresh bakes. The interior
suite passed with the regenerated models. The seven release tests passed,
including a real 3DSX round trip. Full verification compared the executable,
icon, 8,470 game files, 164 boot files and marker in 39 directories,
1,137,393,112 payload bytes.

| 3DSX | Bytes | SHA-256 |
| --- | ---: | --- |
| 37bfefa0 development | 15,681,056 | `277c2427ef3d482d560af6d110e20ce6a01828e01cdb6251eda4ee507e721de7` |
| Fixed development | 15,680,956 | `592c771b16b327987d5f65e3cdff9db5ba6ed095989191c3260fe83d6319afde` |
| Fixed full game | 1,140,802,440 | `b901a1ecafdc1c9156c7b4fdf1a74b0cabd2b3bd1e96ed2d8a04107fc6d65f4d` |

After the Python lint fixes, reran the estate, tailor, golf, facility,
racing contract, minigame order and release checks under the lock. The
full package matched byte for byte. Ruff and mypy passed for eight Python
files, ShellCheck passed for the two changed shell scripts and
`git diff --check` passed. No DC file changed.

Separately baked zone 2200 with `TT_ATLAS_WORLD_DETAIL=1` and
`--separate-boat` using Panda3D 1.10.15, NumPy 2.6.0 and Pillow 13.0.0.
Both this bake and the packaged zone passed `tz.validate` at 23,998,720
bytes. Their SHA-256 prefixes were `bd2ddaa302ce` and `b582deb14f26`,
respectively. The optional 23-zone test expects `d533af8d8638` for this
zone. Its reference data was unavailable. Kept the scratch bake separate
and left the expected hashes unchanged.

### 2027-01-01 | Cog street and floor pictures | Linux host suites and 3DSX build

Linux x86-64, Clang 21 with ASan and UBSan, source 8fa177ec. Host and
build checks only: no emulator, hardware, FPS, heap, linear or VRAM run.

`tools/perf_test/cog_scene/run.sh` draws with the production renderer into
a 300 x 180 picture using 24-bit floats and 24-bit reversed depth. A pixel
counts as contested when two parallel surfaces are within 0.25 units, and
as lost when they are under 0.015 apart or the farther one wins.

| Scene | Frames | Contested pixels | Lost |
| --- | ---: | ---: | ---: |
| Synthetic street, eight distances, three quality settings | 144 | 1,881,906 | 0 |
| Interior floors, four-floor ride | 160 | 128,048 | 0 |
| 17 shipped streets, 488 takeable blocks | 1,289 | 4,229,066 | 0 |

The same run passed the depth state of every draw, one matrix upload per
model and eye with that frame's door positions, blended cards in front of
and behind a facade, a pending owner change, and a failed texture upload
with a nonrecursive lock. The source check covered the main-loop order and
39 guard scopes. Undoing each of these alone failed the test: flat
separation, door separation, decal lift, guard scope, room prefetch,
complete-floor rule, facade order and depth function.

All host C++ suites passed except `suit_test`, which did not run: it needs
the `panda3d.toontown` module, not installed on this machine. The maze and
ring references ran with an empty `panda3d.otp` stand-in. The optional
`TT_DETAIL_ZONES` hash test was skipped.
`round_host.sh`, `perf_test/run.sh` and the street and room replays with
and without sanitizers passed on a full data pack. The mint and office
specs and two interior props were baked fresh for their suites.
`tools/boss_test/ai_dev_test.py` failed with a fixture lacking
`requestDelete`. It fails the same way at 256da9e5.

`make -j3` with devkitARM 16.1.0 had no source warnings. The linker printed
its usual GNU-stack note for `crtn.o`. ELF text + data + BSS is 4,096,852
bytes, 97,452 below 4 MiB. `memory_calls.sh` and the 104,888 byte UI size
check passed. Development 3DSX: 15,684,568 bytes, SHA-256
`71f56d25e4b66c686fc3f1ba4cc029a368bf9326a6c4e52793c8afbc1e3c9ef1`.
The largest street has 401 flats to separate at load. The Loopy view sweep
repeated the earlier New-only texture peaks (9,060 KiB at 30 and 8,374 KiB
at 60) with every Old row within budget.
