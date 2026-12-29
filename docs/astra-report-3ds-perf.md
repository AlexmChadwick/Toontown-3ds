# Old 3DS performance work, December 2026

Baseline 247dea43 through 4c26d4e7. For methods and limitations see
[the test log](test-log.md). Measurements below use the same inputs
on each side of a comparison.

| Old 30 check | Before | After |
| --- | ---: | ---: |
| Zone draws, 1440 host views | 92505 | 44499 |
| Zone triangles, same views | 14406893 | 10105714 |
| Main-thread preview file reads, 20 eligible cues | 131 | 0 |
| Simulated upload work, three updates between fences | 24 ms | 8 ms |
| Azahar settled TTC idle, draws / CPU ms | 104 / 3.48 | 62 / 3.01 |
| Azahar four-Cog record to join | 69 ms | 31 ms |

Old now uses the staged per-eye batch boxes at both rates and shares
the 30 fps upload allowance across the loading card and reveal. On a
full Old heap, short effect reads can use the worker at 30, adding
262656 regular heap bytes per accepted ticket. A Cog entering battle
without a path can skip the planner graph read. Walkers keep the
fallback cell and the final pose when leaving a walk.

The performance suite, 44 host checks with refreshed Loopy data,
17-street path reference and 268 MHz, 64 MB CIA profile passed. ARM
text/data/BSS grew 440 bytes to 4081476. Both revisions had one New 60
foreground loss on the installed legacy Loopy file. A fresh TZ3 bake
removed that loss. Simulated New texture peaks exceeded the device
budget on three samples at each rate. Old 30 stayed within budget.

The isolated Old Azahar run used software rendering and null audio.
Both idle samples recorded 29.9 fps and 0/30 late starts after boot.
The loopback battle joined without the earlier 66.96 ms hitch on the
repeat. Both had 0/90 late starts after startup. The first second of
the repeat still included a startup miss. The test
covered the start of a Sound movie with two missing animation clips.
Measure sustained motion, both eyes, travel and door latency, full
movies, audio sync and PICA time on an Old 3DS before claiming a lock.
