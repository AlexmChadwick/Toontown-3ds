# 3DS frame timing and crossplay, December 15, 2026

Azahar on macOS, isolated SD profiles, hidden and muted. The test runner
checks launch state and restores preferences when it closes each instance.
Old and New refer to the emulated hardware profile. A slider of 1.00 uses
both eyes. A slider of 0 is flat. These measurements cannot establish the
frame rate, audio quality, SD latency or GPU budget on a physical console.

## Tested build

The complete CIA was built from 76aee0db2c19092528f5ea754780486fb4e703c6.
The source hashes were checked again after compilation. The full-game
marker, 164 boot files and 8,197 game files passed verification against the
bake. The verifier checked the TMD, NCCH RomFS and IVFC hashes, then extracted
the title used for emulator tests. The CIA has a 64 MB Legacy profile with
DSP access. New 3DS requests its faster CPU and L2 at runtime.

| File | SHA-256 |
|---|---|
| Complete CIA | `94a365941b68d594a43592c0a71ea2c4699a3e560a965233900bb6a2ac5a5c2b` |
| Extracted title | `cca773faff648e620849fe64ae4339c9f28ae786954e2120a55484fb0a7483a8` |
| Separate development 3DSX | `7b04fc15a6e7897ceb190ee26496824dd93a57b44bf3ac144bbfedd560a5f67f` |

## Routes

- The 48-peer routes use the compiled client with local scripted peers.
  The network keeps all 48 remote slots. Normal drawing selects nearby
  actors. The stress route forces 8, 16, 32, 48 and 64 actors through the
  renderer and is deliberately separate. On 6efc6df the 32-actor step
  dropped below 60. The 48 and 64 steps ran close to 30.
- `hour15-full48`, `loopy60`, `street`, `full60`, `flat60`, `full30`,
  `new60`, `repeat60` and `crowd` runs cover travel with remote players.
  The extended route includes Loopy Lane and Punchline Place, returns by
  touch and pad, plus both Central HQ entrances. The `hq` routes check
  both doors from launch. `hqbefore`, `hqafter` and `hqeyes` add crowds.
  Runs with screenshots record both eyes when stereo is active.
- `ref60` was invalid because the sender failed to start. In `ref60b` the
  walk unexpectedly entered HQ without a matching server handoff. The
  revised route in `ref60c` kept the walk outside but still hit the Toon
  part limit. `rides60` and `max60` use the expanded 64-record table with
  the original 4 MiB linear limit. `lowfull` and `replay` deliberately
  enter 2520 after movement and repeated avatar replacements. These
  require the ordinary heap preview when less than 9 MiB linear is free.
- `turn` orbits the camera on Loopy Lane. `views` includes Central,
  street and Dock views. `health` and `travel` include Laff values
  -1, 0, 1 and 27. `reconnect` deliberately drops the connection.
  `battle` holds a battle and `movies` plays the four-Cog sequence.
- `oldsd` runs the full title with stale SD data present. `hq-sd` instead
  runs the standalone 3DSX with mutable SD data. The development launch
  on this emulator lacks DSP memory and shows long stalls. It is excluded
  from installer performance results. `rate` uses two setting changes.
  `persist-30` changes once and `resume` uses the saved value on relaunch.
  The early dock resume run restored 60 but had no complete idle sample
  after startup. In a9483aa idle increased from 2 to 2.5 seconds.
- `pass16-intro` and `pass16-school` create a Toon and play the tutorial
  in a private district. `pass16-mixed` joins a real browser plus three
  protocol peers identifying as Mac, Android and iOS. The browser changes
  from web to VR and back. The compiled handheld returns from 2226 and
  2301, then leaves. This checks badge changes, interests and departures.
  It does not exercise a physical headset or all native clients.
- The `ref`, `split`, `pulse` and `dock` prefixes distinguish successive
  builds. The table includes earlier regressions, failed fixtures and
  screenshot runs. Startup, switching, writes and forced rendering stress
  are reported separately from normal timing. See the [device test steps](../README.md)
  for motion, both street returns, cold HQ and the on-screen counter.

## What changed between runs

- Allow the first loading card and outdoor sky to use separate refreshes.
  Reuse immutable HQ door bytes across the street and playground. At
  60 fps share a 3 ms upload slice between fences. At 30 start zone work
  once GX completes and retain the wait for the next synchronized draw.
- Prepare indoor models, boat and trolley assets, sounds and matching
  doors during departure. Keep the normal load path on a miss. In a
  crowded HQ, prepare file bytes and create the model after releasing
  the outside scene. In `replay` this path cost one additional covered
  refresh and avoided the late start seen in `lowfull`.
- Prepare the next character creation room and tutorial assets while
  the player is still choosing. On 74ca79b the five room swaps took
  0 to 1 ms. Two late starts remained at the tutorial map and HQ board.
  76aee0d preloads the map and star from immutable data. This took the
  observed travel cache from 1,629,148 to 1,706,204 bytes on the 24 MiB
  heap profile.
- Check signed Laff when choosing walking and jumping, preserve updates for
  all remote Toons and keep ordinary labels attached to selected actors.
  Speech and map markers remain independent of the actor draw budget.

## Checks on 76aee0d

The `steady` runs check saved 60 fps, relaunch and stale SD data. The
`tour` runs use the same Old and New setup as the earlier routes. On both
profiles the 48-peer trip took 5,163 frame intervals after startup with
zero late starts. Old used draw distance 320 and New used 740. The two
HQ visits on the Old profile took 26 and 25 ms between the loading card
and playable state. The two Central returns took 702 ms each. These
intervals include time behind the card and are separate from frame time.

In the low-memory `replay`, the earlier validator expected a 2-second
idle. Rechecking the original log with the 2.5-second script selected
by title hash passed. This included 17 avatar replacements before
entry and one ordinary heap interior preview. The last three readings
before entry each showed 8,264 KiB free linear memory. The first area
was playable after 40 ms and the return after 887 ms. Each subsequent
measured interval spanned one refresh.

The `hqfinal` visual run produced 23 images. Both eyes showed textured
teal doors on both sides of Central HQ. Both interiors, exits, the map
and the two loading screens rendered. Ordinary tags from unselected
actors are gone. Some names can still overlap behind the nearest
Toons in the deliberately packed doorway. The run includes six late
starts during capture writes and is excluded from the timing results.

Host checks ran separately against the final source. All 18 suites
passed, including frame reporting, the read cache, scene loading,
networking, Groups, device pairing, pad navigation, the book, tutorial,
collision, animation, battles, fishing, racing and other activities.
The three separate endurance harness suites passed 19 tests. Four
earlier launch attempts (`gate-persist-30`, `labels`, `steady-crowd` and `tour-crowd-30`)
stopped before starting Azahar due to host load. They produced no game
logs. Only completed launches are represented in the table.

In the last private district run, `pass16-finaltoon` reached Central after
creating a Toon and playing through the tutorial shop, street and HQ. The
five wardrobe changes all took less than one reported millisecond each.
The map and leaderboard loaded without the two earlier late starts.
The last handoff from character creation to the world still had a single
late start during the music change. The profiler recorded 24.19 ms in
the front end update and 25.38 ms busy. After startup, the entire route
had 1 late start in 9,779, including 0 in 7,200 measured tutorial play
starts. The earlier run on 4c683ee had 17 in 9,927. Server response
timing affects the number of measured windows.

The final `pass16-finalplay` private session recorded 3,541 starts after
startup with no misses. It passed the strict two-street check, including
the final partial window. The browser tracked the handheld leaving and
rejoining Central twice. It also checked both headset badge changes and
the removal of departing clients. The separate district checks passed
for platform, Groups and disconnect. Every temporary server process
closed after the test. The Groups definitions were byte-identical in
all five local clients.

The `returntest` series covers the default 30 fps profile and signed
Laff. The 30 fps route with 48 simulated peers took 2,583 frame starts
after the first window. All spanned at most two display refreshes.
It retained the 440-unit Old 3DS view distance. The startup window
had one late start out of 31.

On the final signed Laff trip, 2,580 starts after startup were on time.
The forced loss test passed with 1,080 on time. The client sent Sad
at -1, reconnected at -1, and sent Happy after crossing zero to 1.
The last heal brought Laff to 27.

Across eight fixed-target Old 3DS stereo runs of 76aee0d at 60 without
screenshots, the 607 reporting windows after startup include 36,426
frame starts and one late start. These are the low-memory replay, saved
rate relaunch, stale SD, crowded travel, new Toon, mixed district,
signed Laff and reconnect tests. The twelve final logs also include
New 3DS, the default 30 fps, a rate change and stereo captures.
The stress and development 3DSX timings come from earlier builds.

## Emulator logs

Each row uses one complete emulator log. The first timing window and every rate change appear separately in the boundary column as late/starts. Mean and Min report historical main-loop iterations per second across the other windows, grouped by target. Before QA-20261119-842 the FPS counter included reveal-only iterations and failed frame starts. The separate late/starts measurements used GPU start intervals and remain unchanged. Gap counts display refreshes. Heap is the sampled peak, linear and VRAM are sampled free minima in KiB. Cmd is peak sampled command use in percent. Capture timing includes writes. Completion indicates the script reached its end. See the notes for fixture failures and exceptions.

| Run | Build | Model, fps, slider | Mean | Min | Late/starts | Gap | Boundary | Heap | Linear | VRAM | Cmd | Shots | Complete |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| hour15-full48 | 963a972 | Old 60 / 1.00 | 59.76 | 54.5 | 5/5094 | 5 | 2/59 | 9150 | 10857 | 4194 | 24 | 0 | yes |
| loopy60 | fca3de1 | Old 60 / 1.00 | 59.86 | 57.9 | 4/5099 | 2 | 2/59 | 9199 | 10332 | 4194 | 24 | 0 | yes |
| central60 | fca3de1 | Old 60 / 1.00 | 59.86 | 58.9 | 2/2219 | 2 | 2/60 | 7612 | 11164 | 4194 | 9 | 0 | yes |
| street | fe58b74 | Old 60 / 1.00 | 59.90 | 58.9 | 1/5103 | 2 | 3/58 | 9199 | 10857 | 4194 | 24 | 0 | yes |
| cold | fe58b74 | Old 60 / 1.00 | 59.91 | 59.7 | 0/2220 | 1 | 2/59 | 7366 | 11164 | 4194 | 9 | 0 | yes |
| photos | fe58b74 | Old 60 / 1.00 | 58.46 | 50.8 | 6/2166 | 10 | 2/59 | 7850 | 11164 | 4194 | 9 | 23 | yes |
| full60 | 6efc6df | Old 60 / 1.00 | 59.91 | 59.6 | 0/5104 | 1 | 2/59 | 9199 | 10332 | 4194 | 24 | 0 | yes |
| hq60 | 6efc6df | Old 60 / 1.00 | 59.91 | 59.7 | 0/2220 | 1 | 2/60 | 7366 | 11164 | 4194 | 9 | 0 | yes |
| flat60 | 6efc6df | Old 60 / 0 | 59.91 | 59.7 | 0/5102 | 1 | 2/59 | 9481 | 10857 | 4194 | 12 | 0 | yes |
| full30 | 6efc6df | Old 30 / 1.00 | 29.99 | 29.5 | 1/2555 | 4 | 1/31 | 9199 | 9117 | 4194 | 28 | 0 | yes |
| new60 | 6efc6df | New 60 / 1.00 | 59.86 | 57.8 | 4/5102 | 2 | 3/58 | 9198 | 8455 | 4194 | 28 | 0 | yes |
| health | 6efc6df | Old 60 / 1.00 | 59.91 | 59.8 | 0/2580 | 1 | 2/60 | 9261 | 11020 | 4194 | 9 | 0 | yes |
| repeat60 | 6efc6df | Old 60 / 1.00 | 59.91 | 59.6 | 0/5104 | 1 | 2/59 | 9199 | 10857 | 4194 | 24 | 0 | yes |
| ref-battle | 6efc6df | Old 60 / 1.00 | 59.81 | 59.8 | 0/1080 | 1 | 3/58 | 7629 | 10361 | 4194 | 9 | 0 | yes |
| ref-movies | 6efc6df | Old 60 / 1.00 | 59.77 | 58.8 | 2/3178 | 2 | 2/59 | 7868 | 9099 | 4194 | 14 | 0 | yes |
| ref-reconnect | 6efc6df | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/59 | 8358 | 12061 | 4194 | 5 | 0 | yes |
| ref-stress | 6efc6df | Old 60 / 1.00 | 51.52 | 29.6 | 232/1449 | 2 | 2/59 | 6362 | 11188 | 4194 | 71 | 0 | yes |
| ref-turn | 6efc6df | Old 60 / 1.00 | 59.87 | 59.8 | 0/1260 | 1 | 2/59 | 7344 | 11419 | 4194 | 7 | 0 | yes |
| ref-hqpic | 6efc6df | Old 60 / 1.00 | 58.46 | 50.8 | 6/2166 | 10 | 2/60 | 7850 | 11164 | 4194 | 9 | 23 | yes |
| ref-views | 6efc6df | Old 60 / 1.00 | 59.72 | 48.9 | 7/7068 | 4 | 2/59 | 7727 | 12089 | 4194 | 9 | 0 | yes |
| ref-rate | 6efc6df | Old 60 / 1.00 | 59.83 | 59.8 | 0/180 | 1 | 3/57, 1/25 | 6347 | 10250 | 4194 | 12 | 0 | yes |
| ref-rate | 6efc6df | Old 30 / 1.00 | - | - | 0/0 | - | 1/29 | 6347 | 10250 | 4194 | 12 | 0 | yes |
| ref-oldsd | 6efc6df | Old 60 / 1.00 | 59.91 | 59.8 | 0/2220 | 1 | 2/59 | 7366 | 11164 | 4194 | 9 | 0 | yes |
| ref60 | 6efc6df | Old 60 / 1.00 | 59.80 | 59.8 | 0/10800 | 1 | 2/59 | 8591 | 11188 | 4194 | 10 | 0 | invalid fixture, reconnect wait |
| ref60b | 6efc6df | Old 60 / 1.00 | 59.81 | 57.0 | 1/10797 | 5 | 2/59 | 8640 | 8651 | 4194 | 24 | 0 | invalid fixture, reconnect wait, part limit |
| split-crowd-30 | 99b1cc4 | Old 30 / 1.00 | 29.99 | 29.8 | 1/2555 | 4 | 1/31 | 9199 | 9117 | 4194 | 28 | 0 | yes |
| split-crowd-new | 99b1cc4 | New 60 / 1.00 | 59.91 | 59.6 | 0/5106 | 1 | 2/59 | 9198 | 8455 | 4194 | 28 | 0 | yes |
| split-crowd | 99b1cc4 | Old 60 / 1.00 | 59.91 | 59.6 | 0/5104 | 1 | 2/59 | 9199 | 10332 | 4194 | 24 | 0 | yes |
| split-crowd-flat | 99b1cc4 | Old 60 / 0 | 59.91 | 59.7 | 0/5102 | 1 | 2/59 | 9481 | 10857 | 4194 | 12 | 0 | yes |
| split-hq | 99b1cc4 | Old 60 / 1.00 | 59.91 | 59.6 | 0/2221 | 1 | 2/60 | 7797 | 11164 | 4194 | 9 | 0 | yes |
| rides60 | b3a4e49 | Old 60 / 1.00 | 59.82 | 59.5 | 0/10803 | 1 | 2/59 | 8642 | 8205 | 4194 | 25 | 0 | yes |
| pulse-crowd-30 | b3a4e49 | Old 30 / 1.00 | 29.99 | 29.8 | 1/2555 | 4 | 1/31 | 9162 | 9117 | 4194 | 28 | 0 | yes |
| pulse-movies | b3a4e49 | Old 60 / 1.00 | 59.81 | 59.7 | 0/3180 | 1 | 3/59 | 7871 | 9099 | 4194 | 14 | 0 | yes |
| pulse-views | b3a4e49 | Old 60 / 1.00 | 59.78 | 55.8 | 3/7075 | 4 | 2/59 | 7727 | 12089 | 4194 | 9 | 0 | yes |
| pulse-hqpic | b3a4e49 | Old 60 / 1.00 | 58.22 | 49.9 | 6/2216 | 11 | 2/59 | 8334 | 11164 | 4194 | 9 | 23 | yes |
| pulse-travel | b3a4e49 | Old 60 / 1.00 | 59.90 | 59.7 | 0/2580 | 1 | 2/59 | 9263 | 11020 | 4194 | 9 | 0 | yes |
| pulse-reconnect | b3a4e49 | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 | 8358 | 12061 | 4194 | 5 | 0 | yes |
| pulse-crowd-new | b3a4e49 | New 60 / 1.00 | 59.91 | 59.6 | 0/5106 | 1 | 2/59 | 9161 | 8455 | 4194 | 28 | 0 | yes |
| pulse-crowd | b3a4e49 | Old 60 / 1.00 | 59.91 | 59.6 | 0/5103 | 1 | 2/59 | 9161 | 10857 | 4194 | 24 | 0 | yes |
| pulse-turnpic | b3a4e49 | Old 60 / 1.00 | 58.17 | 50.9 | 3/1186 | 11 | 2/59 | 7344 | 11381 | 4194 | 7 | 14 | yes |
| pulse-rate | b3a4e49 | Old 60 / 1.00 | 59.83 | 59.7 | 0/180 | 1 | 3/58, 1/25 | 6344 | 10250 | 4194 | 12 | 0 | yes |
| pulse-rate | b3a4e49 | Old 30 / 1.00 | - | - | 0/0 | - | 1/29 | 6344 | 10250 | 4194 | 12 | 0 | yes |
| pulse-oldsd | b3a4e49 | Old 60 / 1.00 | 59.91 | 59.7 | 0/2220 | 1 | 2/60 | 7797 | 11164 | 4194 | 9 | 0 | yes |
| ref60c | 6efc6df | Old 60 / 1.00 | 59.82 | 59.4 | 0/10803 | 1 | 3/58 | 8641 | 8674 | 4194 | 24 | 0 | part limit |
| hqbefore | b3a4e49 | Old 60 / 1.00 | 59.91 | 59.4 | 0/2341 | 1 | 2/59 | 9078 | 8264 | 4194 | 24 | 0 | yes |
| hqafter | 4c683ee | Old 60 / 1.00 | 59.92 | 59.4 | 0/2341 | 1 | 2/59 | 9130 | 8264 | 4194 | 24 | 0 | yes |
| dock-crowd-30 | 4c683ee | Old 30 / 1.00 | 30.01 | 29.8 | 0/2555 | 2 | 1/31 | 9213 | 9117 | 4194 | 28 | 0 | yes |
| dock-movies | 4c683ee | Old 60 / 1.00 | 59.81 | 59.7 | 0/3180 | 1 | 2/59 | 7711 | 9099 | 4194 | 14 | 0 | yes |
| dock-views | 4c683ee | Old 60 / 1.00 | 59.82 | 59.7 | 0/7080 | 1 | 2/60 | 9133 | 12089 | 4194 | 9 | 0 | yes |
| dock-battle | 4c683ee | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/59 | 7678 | 10361 | 4194 | 9 | 0 | yes |
| dock-crowd | 4c683ee | Old 60 / 1.00 | 59.90 | 59.6 | 0/5103 | 1 | 2/59 | 9209 | 10857 | 4194 | 24 | 0 | yes |
| dock-crowd-new | 4c683ee | New 60 / 1.00 | 59.91 | 59.7 | 0/5106 | 1 | 2/60 | 9210 | 8455 | 4194 | 28 | 0 | yes |
| dock-crowd-flat | 4c683ee | Old 60 / 0 | 59.91 | 59.7 | 0/5102 | 1 | 2/60 | 9529 | 10311 | 4194 | 12 | 0 | yes |
| dock-travel | 4c683ee | Old 60 / 1.00 | 59.91 | 59.8 | 0/2580 | 1 | 2/60 | 9131 | 11020 | 4194 | 9 | 0 | yes |
| dock-hq-sd | 4c683ee | Old 60 / 1.00 | 54.73 | 0.8 | 12/2148 | 78 | 2/60 | 5442 | 11676 | 4194 | 9 | 0 | yes |
| dock-reconnect | 4c683ee | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/60 | 8406 | 12061 | 4194 | 5 | 0 | yes |
| dock-persist-30 | 4c683ee | Old 30 / 1.00 | - | - | 0/0 | - | 2/31 | 6443 | 11059 | 4194 | 12 | 0 | yes |
| dock-persist-30 | 4c683ee | Old 60 / 1.00 | 59.90 | 59.9 | 0/60 | 1 | 1/55 | 6443 | 11059 | 4194 | 12 | 0 | yes |
| dock-resume | 4c683ee | Old 60 / 1.00 | 59.82 | 59.8 | 0/780 | 1 | 2/60 | 6406 | 11188 | 4194 | 8 | 0 | yes |
| dock-rate | 4c683ee | Old 60 / 1.00 | 59.83 | 59.8 | 0/180 | 1 | 3/57, 1/25 | 6391 | 10250 | 4194 | 12 | 0 | yes |
| dock-rate | 4c683ee | Old 30 / 1.00 | - | - | 0/0 | - | 1/29 | 6391 | 10250 | 4194 | 12 | 0 | yes |
| hqeyes | 4c683ee | Old 60 / 1.00 | 58.66 | 50.9 | 6/2293 | 10 | 2/59 | 8695 | 8264 | 4194 | 24 | 23 | yes |
| max60 | 4c683ee | Old 60 / 1.00 | 59.83 | 59.5 | 0/10803 | 1 | 2/59 | 8691 | 8205 | 4194 | 25 | 0 | yes |
| pass16-intro | 4c683ee | Old 60 / 1.00 | 59.27 | 37.9 | 17/9927 | 23 | 2/60 | 10691 | 9872 | 4194 | 8 | 0 | yes |
| lowfull | 4c683ee | Old 60 / 1.00 | 59.83 | 59.5 | 1/11221 | 2 | 2/59 | 8799 | 8240 | 4194 | 24 | 0 | yes |
| pass16-school | 74ca79b | Old 60 / 1.00 | 59.82 | 58.7 | 2/10078 | 2 | 2/60 | 10741 | 9872 | 4194 | 8 | 0 | yes |
| pass16-mixed | 74ca79b | Old 60 / 1.00 | 59.89 | 59.7 | 0/3541 | 1 | 2/59 | 9135 | 10467 | 4194 | 15 | 0 | yes |
| replay | 76aee0d | Old 60 / 1.00 | 59.83 | 59.6 | 0/11283 | 1 | 2/59 | 9235 | 8240 | 4194 | 21 | 0 | yes |
| steady-persist-30 | 76aee0d | Old 30 / 1.00 | - | - | 0/0 | - | 2/31 | 6523 | 11059 | 4194 | 12 | 0 | yes |
| steady-persist-30 | 76aee0d | Old 60 / 1.00 | 59.90 | 59.9 | 0/60 | 1 | 1/55 | 6523 | 11059 | 4194 | 12 | 0 | yes |
| steady-resume | 76aee0d | Old 60 / 1.00 | 59.81 | 59.8 | 0/780 | 1 | 2/59 | 6490 | 11188 | 4194 | 8 | 0 | yes |
| steady-oldsd | 76aee0d | Old 60 / 1.00 | 59.91 | 59.7 | 0/2220 | 1 | 2/60 | 7925 | 11164 | 4194 | 9 | 0 | yes |
| hqfinal | 76aee0d | Old 60 / 1.00 | 58.73 | 50.9 | 6/2356 | 10 | 2/59 | 9226 | 8264 | 4194 | 21 | 23 | yes |
| tour-crowd | 76aee0d | Old 60 / 1.00 | 59.91 | 59.7 | 0/5163 | 1 | 2/59 | 9254 | 10374 | 4194 | 20 | 0 | yes |
| tour-crowd-new | 76aee0d | New 60 / 1.00 | 59.91 | 59.6 | 0/5163 | 1 | 2/60 | 9406 | 8343 | 4194 | 25 | 0 | yes |
| pass16-finaltoon | 76aee0d | Old 60 / 1.00 | 59.82 | 58.7 | 1/9779 | 2 | 2/60 | 10821 | 9872 | 4194 | 8 | 0 | yes |
| pass16-finalplay | 76aee0d | Old 60 / 1.00 | 59.89 | 59.7 | 0/3541 | 1 | 2/59 | 9218 | 10467 | 4194 | 15 | 0 | yes |
| returntest-crowd-30 | 76aee0d | Old 30 / 1.00 | 30.00 | 29.8 | 0/2583 | 2 | 1/31 | 9954 | 9117 | 4194 | 25 | 0 | yes |
| returntest-travel | 76aee0d | Old 60 / 1.00 | 59.90 | 59.8 | 0/2580 | 1 | 2/60 | 9053 | 11020 | 4194 | 9 | 0 | yes |
| returntest-reconnect | 76aee0d | Old 60 / 1.00 | 59.80 | 59.8 | 0/1080 | 1 | 2/59 | 8487 | 12061 | 4194 | 5 | 0 | yes |
