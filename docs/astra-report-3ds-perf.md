# Old 3DS performance verification

Compared the existing work at 0fc12ab4 with d6543d37. The [test log](test-log.md)
records the intermediate builds and the earlier lane work.

| Old 30 measurement | Before | After |
| --- | ---: | ---: |
| Host camera sphere cast, ns | 1278.83 | 486.56 |
| Host zone frame, ns | 2585.56 | 2448.79 |
| ARM text, data and BSS, bytes | 4082748 | 4085276 |

The camera rejects triangles outside the sweep. Zone planning reuses
player distances for one replan. Timings are medians of seven alternating
arm64 Mac pairs of 28800 samples. All 171552 collision results and 14400
view trace rows matched. The ARM stack estimate for Zone::update rose
by 1016 bytes. These timings exclude the new approach query and storage.

Old Azahar ran the local CIA content offscreen in software at 100% CPU,
mono and silent. The 100.66 ms gag shop contact hitch did not recur in the
two runs with a matching worker check for live SD files. A scripted
return without any approach still logged 50.22 ms. Compared with 8518ebe2, the final
build prepared travel music and read the exterior map under the card.
Each measurement below is one run.

| Cover to playable, guest ms | Before | Final |
| --- | ---: | ---: |
| Enter gag shop | 417 | 318 |
| Return to TTC | 764 | 714 |
| Silly Street | 920 | 854 |

The 69.18 and 56.26 ms street hitches at reveal did not recur.
A 40-VBlank gap remained under the card. Settled TTC running and
Silly Street movement had 0/60 and 0/90 late starts at 29.9 fps.

The first long four-Cog run completed all four replies, then failed
when the fixture's wall clock advanced far ahead of the emulator.
a4fd45bc adds an optional guest clock to the fixture. On the same CIA
the rerun completed both movies, four defeats, reward and exit. It
recorded 0/1590 late starts after startup, including the return to play.
The second Sound action logged one 53.46 ms iteration including 29.67 ms
of wait and 20.04 ms of actor drawing.

All four clean devkitPro CIA builds passed the 268 MHz Legacy 64 MB
profile check. The performance suite and all 44 host checks passed on
each build. See the test log for the renderer, audio, battle, reference
and sanitizer tests. No CIA was published.

Verify sustained pacing, PICA cost, stereo, actual SD latency, sound
timing and the visibility of stalls on physical Old 3DS hardware.
