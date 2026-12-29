# Old 3DS performance review

Compared 247dea43 with runtime a3341cab. See the [test log](test-log.md)
for the intermediate builds, methods, negative tests and device limits.

| Old 30 measurement | Base | Final |
| --- | ---: | ---: |
| Scenery draws, 1440 installed host views | 92505 | 44513 |
| Scenery triangles | 14406893 | 10109550 |
| Main-thread storage reads for 20 completed effect previews | 131 | 0 |
| Simulated upload work, three updates between fences | 24 ms | 8 ms |
| ARM text, data and BSS, bytes | 4081036 | 4082748 |

Old uses per-eye batch bounds, shared upload time and short effect
reads on the worker with a full regular heap. The picker now renews
uploads after a successful frame begin. Pathless Cogs can enter battle
without loading the street graph. With live SD data on a full-heap Old
device, battle entry can stage a 49408-byte music prefix while play
continues. A miss can still delay playback or require a synchronous read.

The review fixed the installed Loopy Lane foreground loss and made
the streaming memory check include queued replacements. On a fresh
Loopy bake, New 30 and 60 peak resident textures fell from 9060/8374
to 7632/7837 KiB. Old 30 stayed at 7639 KiB. No memory limit changed.
A cached lens calculation reduced median host zone CPU time 7.3% in
isolation. The separate admission fix added 1.1% in its own comparison.

All 44 host checks passed with both data sets. The performance suite,
37-zone renderer, 17-street reference, battle camera and effects passed.
The local CIA passed the 268 MHz Legacy 64 MB profile check.

In Old Azahar the base and c03245a8 each had 0/30 late starts in
one settled TTC second. Draws fell from 104 to 62 and guest CPU from
3.48 to 3.01 ms. The four-Cog test used a cold loopback fixture.
The earlier graph read disappeared but record-to-join times were
64 ms before, 0 ms just after that change and 71 ms on the final
build. That interval is variable. The final build staged 49248 music
payload bytes, logged one startup miss and 0/30 late starts in its
first settled window. The host timeout ended the run before four
windows flushed. Two Sound clips used neutral poses.

Verify sustained motion, both eyes, doors, travel, full movies,
audio timing, memory and PICA cost on hardware. These samples
cannot establish a 30 fps lock or hitch-free transitions.
