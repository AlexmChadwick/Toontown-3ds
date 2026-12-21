# December 21 packaged golf and FPS verification

The candidate source is f576c6d1ad1a7e23521df03214eac38f435fa35d. The intermediate
a30239f run is labeled spin24. All other rows use f576c6d. All are Azahar tests.
Old and New describe emulated hardware, with stereo at the maximum slider.
All launches used muted audio and hidden application windows. The CIA tests
had mapped DSP. The standalone 3DSX entered silent mode.
Physical playback, display cadence, real console performance, HOME and sleep
recovery remain unverified.

## Reproduction

1. Build with make and the single installer script in tools/release. Validate
   the CIA using tools/release/verify_content.py and extract its title for
   the emulator. The 8,398 payload files matched the prior bake. There was a
   devkitARM crtn.o GNU stack linker warning and no project source warnings.
2. Run tools/perf_test/round_host.sh with TT_DATA set to the staged data.
   All 43 checks passed, including the host 30 and 60 FPS fence replay, player
   movement, both HQ triggers, visibility sweeps, interop and golf turn tests.
   Compile tools/golf_test/golf_test.cpp with source/game/golf_logic.cpp,
   -Isource -std=c++17 and address and undefined behavior sanitizers. This
   passed after correcting a test assumption. Cup contact is recorded in
   postStep just before the disabled frame is trimmed and its timestamp can
   equal the resulting count.
3. Run three golf turns on layout 12, including recording for another player,
   or receive the first recording back as the other player on turn two.
   The receive fixture reuses the handheld's first movie under a peer ID.
   Verify the clock, avatar, common objects, acknowledgements and return
   to Acorn Acres. Test score positions separately on the host. Replay
   the maximum 120 position and 80 spin entries, an older zero spin track
   of length 120 and a one-point rewind. The stock client indexes two samples as playback starts.
   A one-point recording now sends a second stationary sample in both tracks.
   The server keeps the same penultimate position.
4. Repeat the 2226 and 2301 street returns, both HQ doors, a four-Cog fight,
   a synthetic crowd and the New 3DS movement sequence. For timing use
   screenshot writes off and tools/perf_test/frame_report.py samples.
   Separate screenshot writes, initial windows and rate changes.

## Measurements

FPS is the number of frame submissions divided by elapsed time. The old loop
counter could credit a second update at a zone handoff. Late counts compare
frame begins to the intended VBlank interval. Neither measure proves that
each frame appeared on the display. Mean, minimum and maximum describe
reporting windows after startup, excluding rate switches. CPU and GPU are
peak sampled milliseconds. Heap is peak usage, linear and VRAM are minimum
free KiB. Cmd is peak command buffer usage. Worst gap is in VBlanks.
The screenshot column counts logged writes. Resource peaks and minima include
startup and rate changes. Loading durations and arrival animations are separate
from the pacing results.

| Run | Profile | Target | Mean | Min | Max | Submitted | Late / starts | Worst gap | Startup late | CPU ms | GPU ms | Heap | Linear | VRAM | Cmd % | Shots |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| roll24-battle | Old | 60 | 59.8 | 59.8 | 59.8 | 1080 | 0/1080 | 1 | 2/60 | 6.08 | 0.7 | 7761 | 10361 | 4194 | 10 | 0 |
| roll24-battle-30 | Old | 30 | 29.9 | 29.9 | 29.9 | 570 | 0/570 | 2 | 1/31 | 8.4 | 0.71 | 7812 | 9552 | 4194 | 16 | 0 |
| roll24-crowd-short | Old | 60 | 59.82 | 59.4 | 60.1 | 3542 | 0/3542 | 1 | 2/59 | 9.29 | 0.72 | 9215 | 10857 | 4194 | 20 | 0 |
| roll24-hq | Old | 60 | 59.81 | 59.7 | 60.0 | 2220 | 0/2220 | 1 | 2/60 | 4.81 | 0.72 | 7927 | 11164 | 4194 | 9 | 0 |
| roll24-hqpic | Old | 60 | 58.42 | 50.7 | 60.5 | 2185 | 6/2185 | 10 | 2/60 | 7.57 | 0.72 | 7927 | 11164 | 4194 | 9 | 23 |
| roll24-move-new | New | 60 | 59.82 | 59.8 | 59.9 | 780 | 0/780 | 1 | 2/60 | 5.52 | 0.7 | 6781 | 8672 | 4194 | 11 | 0 |
| roll24-oldsd | Old | 60 | 59.81 | 59.7 | 60.0 | 2221 | 0/2221 | 1 | 2/60 | 4.81 | 0.71 | 7927 | 11164 | 4194 | 9 | 0 |
| roll24-oldsd-sd | Old | 60 | 56.22 | 13.7 | 59.9 | 2178 | 8/2178 | 72 | 2/60 | 59.26 | 0.68 | 6082 | 11676 | 4194 | 9 | 0 |
| roll24-rate | Old | 60 | 59.85 | 59.8 | 59.9 | 120 | 0/120 | 1 | 3/57 | 8.11 | 0.68 | 6454 | 10250 | 4194 | 12 | 0 |
| roll24-receive | Old | 30 | 29.9 | 29.9 | 30.0 | 2011 | 0/2011 | 2 | 1/31 | 5.91 | 0.73 | 8428 | 10211 | 4194 | 12 | 0 |
| roll24-send | Old | 60 | 59.81 | 59.8 | 60.0 | 3900 | 0/3900 | 1 | 2/60 | 4.4 | 0.71 | 8756 | 11020 | 4194 | 9 | 0 |
| roll24-travel | Old | 60 | 59.81 | 59.7 | 60.0 | 2580 | 0/2580 | 1 | 2/60 | 4.4 | 0.71 | 9213 | 11020 | 4194 | 9 | 0 |
| spin24-golf | Old | 60 | 59.8 | 59.8 | 60.0 | 3901 | 0/3901 | 1 | 2/59 | 4.37 | 0.71 | 8930 | 11020 | 4194 | 9 | 0 |
| parity21-roll24bplay | Old | 60 | 59.82 | 59.5 | 60.0 | 3541 | 0/3541 | 1 | 2/59 | 7.8 | 0.72 | 9223 | 10467 | 4194 | 15 | 0 |

## Results

Across six Old 60 runs of the packaged build there were 0 late starts in
16,863 intervals after startup. The 281 windows averaged 59.81 FPS with a
range of 59.4 to 60.1. Startup had 12 late starts in 358. The two Old 30
runs averaged 29.90 FPS with 0/2,581 late and 2/62 at startup. The New 60
movement run requested the faster CPU and L2 and averaged 59.82 FPS with
0/780 late and 2/60 at startup. These totals exclude the intermediate build,
rate changes, both older card runs and screenshots. No physical console was connected.

Both exterior HQ entries had teal doors and brick textures in both eyes.
Both entries and exits completed. The capture run wrote two boot images and
21 more images in seven groups. After startup there were six late starts and
a maximum gap of ten VBlanks in complete windows. The same route
without screenshots had 0/2,220 late. The rate test went from 60 to 30 by
D-pad then back to 60 by touch. Each switch window had one late start,
1/29 and 1/57 respectively. Both had a maximum gap of four VBlanks.
Both steady windows in the rate row were at 60. The 30 FPS switch window
was the sole 30 FPS sample in this run.

The first mixed test timed out waiting for the handheld. The host load
guard prevented emulator launch. The repeat paired the extracted title
with a browser and desktop, iOS and Android Python protocol peers in a
fresh local district. The browser tracked both street departures and
returns to Central and removed all four peers on departure. All three
Python peers saw both headset status changes. Central took 702 and 708 ms
to load during the mixed returns. Both full sequences took 5,401 ms.
All 18 timed transitions in this comparison had prepared metadata or an
interior ready. Cold fallback loading can take longer.

## Older SD data

Both runs used a test card with 8,197 development data files. The Central
zone file and the three HQ interior files matched the packaged versions.
The standalone 3DSX (roll24-oldsd-sd) reached both exits but failed the
pacing and audio checks. DSP memory was unavailable in Azahar. Unprepared
Central returns took 2,442 and 2,458 ms to load. The longest gap after
startup was 72 VBlanks. Startup reached 219 VBlanks. The lowest average
was 13.7 FPS in a 1.537 second reporting window.

With the same card, the extracted CIA (roll24-oldsd) selected bundled data
and logged DSP initialization, music and sound effects. Both crossings
passed. Central loaded in 872 and 871 ms. There were no late starts after
startup in 2,221 intervals. The application was muted for these checks.
The development path lacks the immutable file prefetch used by the CIA.

## Scope

The independent host comparison covered 324 shots on all 36 layouts, both
before the receiver change and again on the final source. Every raw position,
ball-in-cup marker, reduced count and scored position matched the 9a50f54
client. The 5,151 retained angular samples matched the original
processAVRecording on the same input. This isolates the change to recording and presentation. The
underlying ODE trajectory differences on layouts 12, 14 and 32 remain.
Motion on the handheld uses a fixed 90 Hz spin step with bounded catch-up
after long pauses. The ball returns to its default orientation after playback.
Game inputs, the 30 FPS default, the optional 60 FPS profile and the wire
descriptors stayed unchanged. The district checks use local test clients.
