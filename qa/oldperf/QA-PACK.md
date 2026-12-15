05da06815c6adc3c42a28a7021252afd3b57d153

# Old 3DS performance evidence, 2026-12-12

**Partial. No hardware sign-off.** Old Azahar timings are not cycle
accurate. With far cover, no traced frame of the TTC motion script had a
visible chunk without a mesh (267 frames; 29 of 57 orbit frames before).
Street and TTC arrivals reach play 234 to 535 ms sooner. Battle camera
cuts no longer wait for the GPU inside zone streaming: active round
hitches fell from 12 to 3, slowest 56.30 ms ([syncs](r2-sync.txt)).
Battle movie frames still reach 197 draws and 16.3k triangles, over the
150 / 15k envelope; console GPU time there is unmeasured. Two scripted
rounds completed on loopback. Real stereo, sound, sustained frame rate and
a stock-server fight remain unverified.
With the 3D slider up (as in Alex's video) Old Azahar submits 254 to 266
draws and 28k triangles per TTC frame and frame CPU rises from 4.9 to 7.5
ms. The bottom screen redrew about 700 citro2d strips every frame; its
static bands are now cached in VRAM, cutting bottom UI CPU from 1.48 to
0.29 ms per frame ([UI and stereo](r3-ui.txt)). Zone streaming no
longer repeats unchanged recounts: its per-frame CPU fell from 0.78 to
0.24 ms idle and 0.60 to 0.15 ms in movie rounds ([recount](r3-memo.txt)).
citro3d's 30 fps setting moved its frame counter only on every second
vblank, so any frame over 33.3 ms showed at 66.7 ms (15 fps), which fits
the 15 to 20 fps seen on hardware. Frames now pace at two vblanks with
citro3d at 60: with 30 or 38 ms of forced extra work Old Azahar runs at
20 fps instead of 15, and unforced play stays at 29.9 ([pacing](r4-pace.txt)).
With the slider up the right eye no longer walks the scene again: it
copies the left eye's GPU commands and rewrites only the projection.
Old Azahar stereo idle CPU fell from 5.73 to 3.82 ms (mono 3.31) and
four-Cog stereo rounds from 6.62 to 5.26 ms; all 24 fixed-view stereo
frames are byte-identical to the previous build ([stereo](r5-stereo.txt)).
The console GPU still draws both eyes.
Six passes of the offline travel route end every step with the same heap,
linear and VRAM free memory from the second pass on: no drift across 36
zone changes in Old Azahar ([soak](r6-soak.txt)).
Held gag props no longer read their joint track from SD while drawing:
each Sound movie start had two frames of 56 and 50 ms (a failed open
retried every movie plus the first read), and six battles in a row now
log none. The main thread makes under one heap allocation per frame on
average in TTC and four-Cog rounds ([JNT and allocations](r8-jnt-alloc.txt)).
Some Old Azahar battle runs stop sending heartbeats for minutes. Guest
time stops with them and gdbstub dumps show normal frames, so this looks
like an emulator pause on this box, not a client hang. A watchdog thread
now logs and flushes the main thread's last section if no frame begins for
3 s, so a real console stall leaves evidence ([watchdog](r8-watchdog.txt)).
The battle panel redrew its Cog cards and gag grid every frame (1.40 ms
of bottom UI per battle frame); both are cached VRAM bands now, so the
bottom UI costs 0.23 ms and four-Cog frame CPU fell from 4.88 to 3.89 ms
in Old Azahar ([battle UI](r8-battle-ui.txt)).
Zone chunks no longer go through citro3d draw by draw every frame: each
chunk pass's GPU words are recorded once and copied on later frames,
checked against the registers citro3d writes for a batch. In Old Azahar
the zone draw fell from 1.88 to 0.48 ms in TTC and from 1.75 to 0.50 ms
in four-Cog rounds (fixture frame CPU 3.96 to 2.72 ms). Every fixed
view frame, mono and stereo, is byte-identical to the previous build
apart from the loading card's random tip ([spans](r9-spans.txt)). The
GPU draws the same commands, so console GPU time is unchanged.
Make-a-Toon read each shop's room on the main thread when it changed
shop: frames of 160 to 443 ms in Old Azahar (front-end script against
the loopback fake server, not stock AI). The next shop, the smoke frames
and, from Pick-a-Toon, the room and first shop are now read ahead on the
asset loader: no shop change logs a hitch and entry is one 111 ms frame
(was 395). Frames show the same rooms ([front end](d13-frontend.txt)).
The Toontorial entry loaded Tutorial Tom's interior on the first world
frame with the last Make-a-Toon frame frozen on screen for 617 ms in Old
Azahar. The loading card now shows for that load (the read is unchanged,
the card adds its usual 110 ms cover frame). Timed against the loopback
fake server's new TutorialManager, not stock AI ([Toontorial](d13-tutorial.txt)).
Game threads no longer write log.txt themselves: lines queue in memory and
a writer thread puts them on the SD card about once a second. Before, a
line could wait for an SD write on the main thread, or behind a loader
thread's write. The emulator charges little for those writes (worst log
call 461 to 336 us), so the console gain is unmeasured ([log writer](d13-log-writer.txt)).
Toon, Cog and animated prop draws now copy their recorded batch commands
like zone chunks do, instead of walking citro3d per batch. Old Azahar frame
CPU with 16 extra Toons 5.48 to 3.46 ms, with 8 Toons 3.72 to 2.63 ms;
same draws, triangles and frames ([morph spans](d13-morph-spans.txt)).
Every other untinted model draw (Cog heads, battle props, interiors) now
copies recorded batch commands the same way. Old Azahar four-Cog Cog
drawing 0.37 to 0.27 ms, same draws; view captures byte-identical
([draw spans](d13-draw-spans.txt)).
Every transition's loading card read its three RomFS models on its first
frame, which froze that frame about 127 ms in Old Azahar. They are now read
on the loader during the departure movie: 8 of 8 travel cards show with no
read and no frame over 100 ms on the card ([card read-ahead](d13-card-ahead.txt)).
Door and tunnel triggers asked the SD card whether the destination is installed
every time, and the minimap was read on the first fade-in frame. The answers are
now remembered and the map is read on a card frame: in Old Azahar travel the
three 41 ms map frames and the repeat-trigger frames (67 and 33 ms) are gone; a
first trigger to a new zone still pays its stat ([trigger and map](d14-trigger-map.txt)).
Walking into a Toon HQ read its door leaves from RomFS on the walk-in frame
(110 ms frame in Old Azahar). Each place's HQ doors are now read on its load
frame behind the card: walk-in 110 to 67 ms, card-drop after leaving the HQ
122 to 91 ms; two other load frames rose about 30 ms without running that code
([HQ doors](d14-hq-doors.txt)).
Hitch lines now name the main-thread file opens of the frame. They showed the
first fade-in frame after every load writing `load_profile.txt` (51 ms of a
91 ms street frame in Old Azahar); that report stays in the log only, and no
arrival on the travel route now logs a 50 ms frame ([fade-in file](d14-fade-file.txt)).
The Toontorial entry's loading card read its three models on its first frame
(174.6 ms in Old Azahar); they are now read on the loader from the Make-a-Toon
name step, and that frame no longer logs a hitch ([Toontorial card](d14-tutorial-card.txt)).
The connecting scroll, Pick-a-Toon's art and Make-a-Toon's buttons were read on
the main thread on their screens' first frames (43, 57 and 60 ms in Old Azahar),
and the scroll again on the Create! frame (59 ms); they are now read on the
loader ahead of those screens ([front-end art](d14-frontend-art.txt)).
Each place load read the TTC butterflies (about 700 ms), the street and
playground animated props (290 to 420 ms) and, after any interior, the sky
(134 ms) on the main thread while the card was frozen; they are now read on the
loader or kept resident. Old Azahar TTC load frame 1428 to 438 ms, Loopy Lane
after the HQ 1212 to 635 ms ([load frames](d14-load-frame.txt)).
After the place streamed in, the per-zone systems reread files the client
already had (the zone's points twice, the Cog building data in about 5,000
small reads, the field office shell and anchor, a missing HQ elevator file,
the knock-knock doors); each is now read once or kept. Old Azahar Loopy Lane
after the HQ 635 to 384 ms, TTC 438 to 366 ms, Punchline Place 626 to 459 ms
([zone sync](d14-zone-sync.txt)). The trolley car now stays resident through its
hood instead of being read again on every playground arrival: TTC 366 to 269 ms.
An interior's model is read on the loader during the door movie instead of on
the card frame, and the street stops queuing chunk reads once the departure
movie starts (only an uncovered chunk in view still reads), so the card frame's
unload does not wait on one: HQ interior 509 / 425 to 192 / 192 ms
([interior read ahead](d14-interior-ahead.txt)). The door trigger frame stats
one interior file instead of two (83.6 to 50.1 ms) and the interior card frame
drops to 158 ms. In an Old 3DS battle the zone leaves 70 draws and 3000
triangles of its caps for Cogs, Toons, props, shadows and nametags (measured
50 to 71 draws): four-Cog movie rounds 150.4 to 124.3 draws mean, peak 197 to
157 (still over 150 in 5 of 62 windows), triangles peak 16,264 to 14,252.
Cogs whose parts are still streaming are held instead of drawn as coloured
placeholder boxes ([door and battle](d14-door-battle.txt)). Reopening a street or
the playground skips the per-mesh header reads and reuses the kept metadata
block (two zones, at most 2 MiB of heap): street re-entry load frame 351 / 368
to 251 / 251 ms, TTC re-entry 276 to 209 ms ([zone reopen](d14-zone-reopen.txt)).
On a street's first arrival the mesh header checks now run on the zone loader
thread: Loopy Lane load frame 626.6 to 509.6 ms, Punchline Place 425.9 to
325.7 ms ([mesh checks](d14-zone-models-loader.txt)).
A tunnel into a street cell now reads the street's own animated props and Cog
building data (they were missing after a tunnel, the Loopy Lane trash can
showed again), and both stay through the street's interiors: street walk-out
load frame 250 to 167 ms, HQ interior 158 to 141 ms
([street branch](d14-street-branch.txt)).
The small per-zone files a street arrival reads (.tsb, .tsp, .kkd, .tap,
.tmap, the cogdo shell) are now read on the loader during the departure
movie: Loopy Lane tunnel load frame 576 to 302 ms, Punchline Place 359 to
217 ms, Toontown Central return 199 to 150 ms ([file ahead](d15-file-ahead.txt)).
Each place's anchor points and an interior's collision are read the same way,
and the .tz existence answer is kept per file: HQ interior card 141 to 75 ms,
street walk-out 167 to 83 ms, Loopy Lane tunnel 302 to 226 ms, Punchline
Place 217 to 150 ms ([place ahead](d15-place-ahead.txt)).
Door and tunnel targets near the Toon are checked on the loader before the
trigger fires (the first HQ door and the Punchline tunnel trigger frames no
longer pass 50 ms), and the loading card's first frame no longer waits for
the GPU when nothing drew the zone since the last fence: HQ interior card
75 to 58 ms, Punchline Place 150 to 134 ms, Toontown Central return 117 to
100 ms ([exit probe](d15-exit-probe.txt)).
Every Azahar number before round 27 ran with audio silent. With a stand-in
dspfirm.cdc (DSPFIRM) audio plays in Azahar, and it showed music and sound
stalls: 77 to 86 ms at each street / interior music start, 188 / 192 ms on
Toontown Central returns, 50 to 134 ms in the four-Cog battle and 210 ms at
Make-a-Toon's first room drop. Music now opens and prefills on its stream
thread without the main thread waiting, and battle, Cog attack and
Make-a-Toon sounds load on the shared loader (read ahead where the name is
known): no music or sound frame passes 50 ms in those runs, battle fps
window minimum 26.9 to 29.9 ([audio](d15-audio.txt)).
Fishing read its rod, bob, line, ripples, splash sounds, panel art, pole
hand tracks and fish photos on the main thread: a 303 ms frame when the
Toon sat down, 58 to 75 ms frames at each new pole clip and 93 ms at the
catch. They now load on the shared loader, read ahead as the Toon nears a
spot: 8 such frames to 0 in the fishing steps ([fishing](d15-fishing.txt)).
Arriving in Donald's Dock read the boat sounds (one per frame), the boat
deck, both pier collision files and the swim sounds on the main thread: a
172 ms frame and four 50 to 84 ms frames. They now load on the shared
loader: 5 such frames to 0 ([boat](d15-boat.txt)).
The knock-knock door sounds loaded synchronously in the first street's
arrival frame; they are now read ahead with the street's .kkd during the
departure movie (Loopy Lane tunnel frame 284.5 to 225.7 ms, [boat](d15-boat.txt)).
A street or playground arrival opened its .tz twice on the main thread to
read the header, chunk table and metadata. That front block is now read on
the shared loader during the departure movie (only the header and chunk
table on a re-entry whose block is kept), so the arrival frame opens it zero
times: Loopy Lane validate 93 to 1 ms, re-entries 11 to 27 to 1 ms, the
walk-out and TTC return frames under 50 ms ([zone front](d15-zone-front.txt)).
Every street arrival matched building anchors by formatting and scanning
names for 128 block numbers (7 to 9 ms); one pass over the points now
gives the same anchors in under 1 ms, and the Punchline Place arrival
frame no longer hitches ([anchors](d15-anchors.txt)).
In an Old 3DS battle the zone left a fixed 70 draws for everything else,
and drop movies reached 155 draws. The reserve now follows what the last
frame drew outside the zone (up to 80): four-Cog peak 155 to 148 draws,
same scenery in same-camera frames ([battle reserve](d15-battle-reserve.txt)).
Autotest stats now also print the largest frame of each second and how
many frames passed 150 draws or 15k triangles. Old Azahar four-Cog movies
have two single frames at 153 / 154 draws (a prop appears one frame before
the reserve rises), and the TTC playground arrival view is 15,368 triangles
every frame (zone 14,539 plus sky and Toon), 2.5% over the envelope; neither
was trimmed ([peaks](d15-peaks.txt)).
With 8 Toons in view in TTC the Old frame is about 246 draws / 19.4k
triangles. Letting the zone leave room for them outside battle dropped
visible scenery (sky through the hills, ground holes with more Toons), so
it was not adopted ([crowd](d15-crowd.txt)).
World play now logs a `window:` line every 10 s (fps, slowest second,
frames of 50 ms or more, draws, memory), so a plain console session's
log.txt holds its own numbers ([window lines](d15-window.txt)); a HOME
or sleep gap starts a fresh window instead of reading as a slow second.

- Branch: `perf/old-3ds`
- Product: `05da06815c6adc3c42a28a7021252afd3b57d153` (3DSX `69f7c331`, CIA `8bb3ea10`)
- Previous product: `1a6bda0a9b26288b88e0e27062d204d8659f281e` (3DSX `336fc66f`, CIA `678b2524`)
- Earlier product: `94b6bd35913a255d2f8a9496c03f5fcd9af84c65` (3DSX `08bbc0bc`, CIA `b3bfc40f`)
- Earlier product: `bf1adcdb9495cbc006accea725660f2cddcad27f` (3DSX `3c4de510`, CIA `08e9a93b`)
- Earlier product: `ee64c074b1246955b5074a81eb83029a9acf933d` (3DSX `c481ba6b`, CIA `980759e7`)
- Earlier product: `165157c2b9e9418592d493ea798e589e6f716105` (3DSX `fe36611f`, CIA `3cc6b5d9`)
- Earlier product: `7c71fefc8be21a14fc0eaed3d8a73d0853018ced` (3DSX `1cc2b1e4`, CIA `e1ffdb6e`)
- Earlier product: `1487379fafe6e3faaa5cf074bec2eb16e80bbf24` (3DSX `a1962f08`, CIA `b42117d5`)
- Earlier product: `f048c4e227d8c97b9317c1081f236aa02b4cd576` (3DSX `229c24bd`, CIA `5ef188c9`)
- Earlier product: `214a2c68afd6ac0a288a922bcf6bee4b45a3921d` (3DSX `b7e0c8c9`, CIA `ca37b9ed`)
- Earlier product: `c7f9a8312bc1fa9197727db358f69991aea3c610` (3DSX `d09ab522`, CIA `cabd5eec`)
- Earlier product: `cda3e7510a14ce87944ccbac63a3aecc3191d193` (3DSX `973df331`, CIA `f0cf9f3b`)
- Earlier product: `e6e6730e23d99fc6db4cb4fcb72280133e10838d` (3DSX `4a6e970f`, CIA `84e86da6`)
- Earlier product: `d1fd717afb56c5bf7548a3055ba208c8d3b9b301` (3DSX `91fca381`, CIA `bc14f96d`)
- Earlier product: `ba6b443e10c2224fd6bfeca9597512661e09e8e9` (3DSX `52840cc0`, CIA `9f75aae6`)
- Earlier product: `3823673dbfa1a36dfd9e8a1ee935519b648e55ee` (3DSX `22311788`, CIA `bad9a468`)
- Earlier product: `8e8166488e5f90e242e7913ac2613392642024f6` (3DSX `91d1d546`, CIA `d6f62d9a`)
- Earlier product: `44842f76745a3f45480ab8edd743aae7fe1e44d9` (3DSX `b91cddc7`, CIA `d5a4bb12`)
- Earlier product: `f0dcb75df2244e9d98eb171a7afd72556ac182b3` (3DSX `439859df`, CIA `a9575138`)
- `toontown3ds.3dsx` SHA-256: `08bbc0bc6baca3f865b4f71bf42a49a4abc819681855f1ea78d5db29ddd99f05`
- `toontown3ds.cia` SHA-256: `b3bfc40fbe1caed2fa1c1344293e8f12577300c5da229f18da8df0a8e761c30e`
- Earlier product: `d297e2999364c58f383ec9dba519c1bcc262073a` (3DSX `ef98a853`, CIA `a2bbfc09`)
- Earlier product: `c76a11f47cb63251310deafebd8670218906e8b9` (3DSX `988a672f`, CIA `cede453d`)
- Earlier product: `3c877bc751fd289f66660bb1d7f2e7ee354c9567` (3DSX `bb3b7741`, CIA `84e1b661`)
- Earlier product: `817493a1bf070b89be971281318e4cbadf98693c` (3DSX `750e300c`, CIA `e97be4f9`)
- Earlier product: `a9beab3a23e6a1b237ce9b4d486afa5b017dd544` (3DSX `1a3f72ad`, CIA `d6de28b9`)
- Earlier product: `62edaa4ccc52c96b7e6ce9e8a1b61ad61c4919af` (3DSX `b7426353`, CIA `237132f4`)
- Earlier product: `e3ee1932fe5d9c612518c17a6f9905a691d9cd3f` (3DSX `7e0dfc23`, CIA `e935ff1c`)
- Earlier product: `085ed01c39dd105ed58783bc60a3003ea83f3997` (3DSX `c4c39c8b`, CIA `78238b12`)
- Earlier product: `17a14ff8ab1e687f0735809c3b8e79f3d925256b` (3DSX `602c5364`, CIA `33b58c2c`)
- Earlier product: `a7840ec6c3d094c8245dd19d40f4fa355ba2a8c7` (3DSX `80b39e48`, CIA `c900ab9b`)
- Earlier product: `2eceee5be0287e8be279f5e5a44b0321003c9d86` (3DSX `d0df7744`, CIA `69bb0822`)
- Earlier product: `a6c4f6859737937ebe0abfb49b69d08f6f1c3ea4` (3DSX `2fbe4d89`, CIA `17e4be60`)
- Earlier product: `61e41e2877c29981eaef849d4482b45cdeb5b689` (3DSX `0d448a05`, CIA `1366b40c`)
- Earlier product: `2a1a0438e0a8bab11f1f7d7a6a224eb7cc0334b4` (3DSX `6a3c01be`, CIA `060ea5ca`)
- Earlier product: `7ce0b7cfb1e231745579cba0079745551977a7c5` (3DSX `101225c6`, CIA `b8be2a0b`)
- Earlier product: `80668a28153a6947f91d6d3fe0840060a5af54de` (3DSX `a8e6cecf`, CIA `f4a17d6b`)
- Earlier product: `b4294a6375e7c910727eb42f6ca4f9b4c3523a80` (3DSX `f437bb8b`, CIA `012cacaa`)
- Earlier product: `aab45470975592dbfc05b233c075285e032ccbdd` (3DSX `6c26c31c`, CIA `60d4190b`)
- Earlier product: `7ddf92a2825a5678c55f4c02ab27b03a4ab9ea6c` (3DSX `792d36f6`, CIA `10f30a30`)
- Earlier product: `915b12b4cde09f3f6a1bcda87692375fd0d76078` (3DSX `c02d6c41`, CIA `9b75d3a7`)
- Earlier product: `065dcfa5abbef31cba83b738de6767f16321128e` (3DSX `443d17ed`, CIA `7ab1841c`)
- Earlier product: `ff1c0c8dd70e29e5436e6bdd5e507f1f52a725f9` (3DSX `6b8dc01c`, CIA `52f24822`)
- Earlier product: `12beef31c0338b6affe6d3f217131ec1b4ab980b` (3DSX `2697e296`, CIA `33fa29bb`)
- Earlier product: `ccb89c20d2515c04c629782ba9211b7bfbb6377f` (3DSX `4072e8c3`, CIA `94495ac3`)
- Earlier product: `c844e53705b738b18da345c7be9fa0e55ba421c8` (3DSX `713a4fc2`, CIA `299a887d`)
- Earlier product: `458cbd06bc80111710e86cd9d45206662ea63c46` (3DSX `8353722d`, CIA `ab74faca`)
- Older product: `28385815b71ec5436176214baa214fb16be1a39a` (3DSX `4c190644`, CIA `01fc0350`)
- Baseline: `21cabb52bd467bcd82822ddc494fa45b569c37b4`
- Round 7 product: `eb83deee750d61e5b4b2ec9b7a0f167279b85a7a`
- The earlier timings use client `b468f73`. The CIA adds read-only VRAM for captures in `eb83dee`. The 3DSX hash stayed the same for that change.
- Earlier timing evidence: `88f349a2e42b5a3d1602c59deb5a0e46d6049a5c`
- Pack tip: `git log -1 --format=%H -- qa/oldperf/QA-PACK.md` on this branch.
- Round 7 `toontown3ds.cia` SHA-256: `447b15035cab39fa9dbe48d3fdba9601e5477be85089b942b80edd1964e661bb`
- Round 7 `toontown3ds.3dsx` SHA-256: `111a994e7d0e5319f625bb089040cdd50ad47d7268d72466cd383d16d6a769a5`

## Matched Old Azahar measurements

| Metric | Before | After |
| --- | ---: | ---: |
| TTC movement mean fps / approximate ms | 28.12 / 35.65 | 29.50 / 33.93 |
| Movement hitches at least 50 ms | 18 | 4 |
| TTC fixed views mean fps / approximate ms | 29.26 / 34.23 | 29.84 / 33.52 |
| Fixed view hitches at least 50 ms | 33 | 3 |
| Offline boot log to first scripted step | 5.122 s | 5.925 s |
| Four-Cog input mean fps / approximate ms | 17.72 / 56.90 | 29.79 / 33.57 |
| Input hitches at least 50 ms / over 100 ms | 223 / 14 | 1 / 0 |
| Slowest logged input frame | 107.18 ms | 73.90 ms |
| Two scripted rounds, mean fps / approximate ms | 16.99 / 59.34 | 29.62 / 33.78 |
| Active round hitches at least 50 ms / over 100 ms | 521 / 65 | 13 / 0 |
| Slowest logged active frame | 108.49 ms | 67.30 ms |
| First hitch after leaving | 67.03 ms | 67.00 ms |
| Active peak heap / min linear free, KiB | 10569 / 9216 | 4990 / 9572 |
| Sampled offline peak heap / min linear free, KiB | 9287 / 10664 | 3771 / 10598 |
| Sampled input peak heap / min linear free, KiB | 9359 / 12295 | 4599 / 12298 |

### Dec 12 additions, product `458cbd0`

| Metric (Old Azahar) | `2838581` | `458cbd0` |
| --- | ---: | ---: |
| Street zone open (2200, 2300), ms | 752 | 233 |
| TTC zone open, ms | 368 | 121 |
| To playable: 2226 / 2200 / 2301 / 2000, ms | 1943 / 3083 / 1575 / 2746 | 1408 / 2548 / 1040 / 2512 |
| Longest loading frame, ms | 1737.98 | 1377.85 |
| TTC orbit frames with a visible chunk lacking a mesh | 29 of 57 | 0 of 59 |
| Same, run, run and turn, B walk | not traced | 0 of 208 |
| TTC motion min linear free, KiB | 10986 | 10263 |
| Two scripted rounds mean fps / over 100 ms / slowest | 29.62 / 0 / 67.30 | 29.62 / 0 / 73.45 |
| Two scripted rounds min linear free, KiB | 9572 | 8863 |

`b18aaed` reads TZ metadata through an unbuffered handle with one prefix
read per model: through the loader's 128 KiB stdio buffer every small seek
refilled a block ([load](dec12-load.txt)). `3a759f3` keeps the far mesh of
visible chunks behind the camera as cover outside the retain budget, down
to 8 MiB linear free ([orbit](dec12-orbit.txt)). Both runs are offline;
the movie row uses the loopback fixture. The two load and orbit columns
use separate builds of the same SD bake. The loading frames are behind the
loading card; small SD models still cost 60 to 117 ms each there.

Minimum free VRAM was 4194 KiB. The startup wait shifts work out of
initial movement. This is not login to control or a street transition.
The [offline run](dec12-ttc.txt) and [two rounds](dec12-exit.txt) use
`2838581`. The earlier [input-only hold](r6-battle.txt) uses `b468f73`.
With no DSP, the old battle loop repeatedly opened
the encounter track from SD. Now a working audio system gets a single
attempt per encounter. Do not extrapolate this gain to working DSP.

Run `python3 -I tools/perf_test/round_stats.py qa/oldperf/{before-timing,dec12-ttc,before-battle,r6-battle,r7-before-movies,r7-movies,dec12-exit}.txt`
in Bash. See [before](BASELINE.md) and [after](AFTER.md) for sampling
windows, bake, clock and limitations. Each timing log starts with the
checkout or matching product SHA. See the corresponding product hashes for reused builds.
The input comparison holds WaitForInput. Its separate visual capture
has four targets but cuts off the tops of heads and crowds labels.

The second comparison replays Sound, four Cog replies, another Sound
and four defeats. Both [baseline](r7-before-movies.txt) and
[product](dec12-exit.txt) acknowledge both movies and the reward.
The test measures from active input to exit. The [previous run](r7-movies.txt)
had a 100.43 ms camera change after leaving. `dbec026` removes a
redundant wait when clearing a non-owning list of clip IDs. The new
run had one 67.00 ms post-exit hitch. There are no gameplay captures in these timing
windows. Both tests use scripted loopback opponents with no stock AI.

### Loopy Lane back door, round 5

The `9eb199c` change stops eviction of zero-byte mesh markers.
At the second door in cell 2216 the last 15 fixed-camera windows averaged
**14.98 fps [before](before-hq.txt) and 29.92 fps [after](after-hq.txt)**.
The final place update averaged 29.79 vs 0.57 ms. All four top pose PNGs
were byte-identical across the change. See [repro and residual hitches](FLICKER.md).
Those two door timings predate the pooled read and turn changes.
None of these figures establish performance on a console.

## What changed

The client removes redundant battle prop reads and moves initial sky, map
and laff reads to setup. APT selects low Cog bodies and matching clips on
Old, full on New, with Old as the fallback. Old limits ordinary street
walkers to the nearest eight eligible actors. Battles, scripted actors,
contact and networking do not use this limit. Both profiles share eight
attack/reaction slots and wait for replacement assets before drawing them.
The CIA settings already requested 64 MB, 268 MHz and no L2. The 3DSX
depends on its loader.

| Evidence | Before | After |
| --- | ---: | ---: |
| Battle props at startup, requests / file bytes | 50 / 557440 | 40 / 496768 |
| Four type C bodies with heads, triangles / batches | 1816 / 33 | 1396 / 33 |
| Old base morph frame bytes, six bodies | 6591952 | 2810032 |
| Old morph frame ceiling including actions, bytes | 41702448 | 6008000 |

These four rows are static counts. The ceiling is not an allocation
measurement. The archived runs used a different TTC bake from the static
sample. They cannot establish a speedup. See [baseline](BASELINE.md),
[after and outstanding checks](AFTER.md), [product host checks](host-checks.txt),
[host regressions](host-regressions.txt) and [archive replay](replay-checks.txt).
Each log starts with the checkout used for that check. The replay identifies
the older emulator SHA separately.

The [66 Python fixtures](pipeline-checks.txt) and
[five focused C++ checks](timing-fixtures.txt) cover mesh and scoring
logic, hitch reporting, capture controls, asset replacement and selection.
The script produced identical inputs and step times with screenshots
disabled. These checks did not render a frame or time a live fight.

## Hardware reports and remaining gaps

- C `c49840b`: both Playground actions read the current place. Stock
  Loopy Lane is 2200, Punchline Place is 2300. Both resolve to 2000.
  The [hood fixture](ZONE-FIX.md) checks 3400 suffix cases. The original
  trip to 4000 was not reproduced.
- D `70a996b`: preserve both door indices, recognize the Speedway sphere
  and recover off the threshold on a failed load. Checked 105 exterior
  doors, 10 tunnel links and eight HQ walk-out endpoints in TTC. Collision
  fixtures do not replay a server door request. The [offline travel
  run](r7-travel.txt) completed eight arrivals, including both exits from
  2742 and touch and pad returns to 2000. Both TTC loads took 2745 ms to
  playable. Place changes paused for up to 1738.02 ms. The Map title
  was blank inside HQ. `3e9e8b4` falls back to the street for unnamed
  buildings. `travel.py --titles` rejected those older captures and
  confirmed both Loopy Lane labels on [Dec 12 travel](dec12-travel.txt) with the same
  eight arrivals. Both TTC loads took 2746 ms. The longest loading
  frame still took 1737.98 ms. Book and online return need testing.
- E `fd87966`: discard incomplete owner snapshots, reset stale laff and
  preserve signed HP. Tested real zero separately from a truncated zero.
- F `05f72ca`: retain street interest on same-cell entry and reconnect.
  Recorded the branch and eight visible cells at 2226. A live suit
  planner is still needed. In the loopback test `966e9cd`, interest in
  2225 brought in one walker while the owner showed 27/42. Its label
  overlapped another label. Offline play does not create server Cogs.
- G `81551ce`: reserve a local stream within the existing pool, prioritize
  it and retry failed walk/run reads. `python3 -I tools/anim_test/run.py`
  exercised slot pressure and recovery with ASan/UBSan. `f0ae941`
  groups adjacent key reads. The first run capture still looked neutral.
  `2838581` holds the published local stride while switching gaits.
  The [stride check](dec12-stride.txt) compares old and new walk-to-run frames.
  The new first run shot has a foot raised. The host test checks the
  vertex and attachment keys before and after publication.
- H, A, I `187ba97`, `b36855c`: first coverage, deferred mesh retirement,
  diagram bias, finer replans and far substitutes. `c8cf7c0` skips unrelated
  data between pooled reads. `b468f73` prioritizes uncovered meshes and
  avoids waiting for unused hidden meshes. [Orbit](r6-orbit.txt) shows
  chunk 1 drawn at far detail, chunk 0 pending. The physical wall flash
  is still unconfirmed. The gray wedge above the HQ diagram in pose 5
  aligns with a nearby triangle crossing the near plane. See [flicker](FLICKER.md).
  `3a759f3`: in-cone near detail filled Old's 6 MiB texture retain and
  the device headroom loop evicted every non-cone mesh under 12 MiB free,
  so nothing behind the camera was resident. Far cover: 0 of 267 traced
  motion frames with an in-cone hole, 29 of 57 orbit frames before.
  The [Old/New comparison](visual-r7.txt) exited 1. Both profiles fell
  below pinned texture and off-edge floors for TTC and Dock near.
- J `6d7cc6a`: per-eye horizontal label displacement follows projected
  depth. Stereo display follows the option, not slider transitions.
  Projection grid and 18 stereo distances checked. In `r5-eyes` the
  name and head move together between x about 175 and 224.
- K `2f902f1`: map DSP RAM in the standard CIA and check it at startup.
  `python3 -I tools/perf_test/cia_profile.py toontown3ds.cia` confirmed
  268 MHz, no L2, Legacy 64 MB and DSP RW descriptors. The emulator
  3DSX reported permission 0. [Installed CIA](r7-cia.txt) mapped DSP
  RAM but ndspInit failed 0xD880A7FA with no firmware on the isolated
  SD. Both runs were silent. `eb83dee` corrected black CIA screenshot
  dumps by mapping VRAM read-only. It did not change gameplay textures.
  [Silent host decode](audio-assets.txt) verified the block and loop
  states of both music tracks tested and five effects. Actual DSP
  channel playback still needs console logs and a listening check.

Run `flock /workspace/.native-build.lock nice -n 15 bash tools/perf_test/round_host.sh` with `TT_DATA` set to the full SD
bake for the [five host checks](r6-host.txt) (six since `b18aaed`, adding `zone_open`). Compile `loopy_hq.cpp`
with `-std=c++17 -Isource source/world/zone.cpp source/world/collision.cpp`
and supply `zones/2200.tz` from the logged bake for the marker regression.
Tests and caveats by build are in [the test log](../../docs/test-log.md).
Lane captures are under `/workspace/tt-agents/codex-3ds-oldperf/`.
See `r5-hq`, `r5-eyes`, `r6-loopy`, `r6-stride`, `r6-orbit`,
`r7-travel`, `r7-cover`, `r7-old` and `r7-new`.
The round 7 `-g0` build had no C++ source warnings. The shader assembler
warned about a newline, the linker about `crtn.o`. The Dec 12 build
had the same linker warning, no C++ warnings and text/data/BSS of
2398764/143624/1349888 bytes. Its CIA profile check confirmed Legacy
64 MB, 268 MHz, no L2, DSP RAM read/write and VRAM read-only. The
`458cbd0` build: same linker warning only, text/data/BSS
2400268/143624/1349888, same CIA profile result.

## HARDWARE-OWED

Alex: use a real Old 3DS or original 2DS at stock clock with stereo off,
both Cog asset sets installed and a local test server. Keep the SD card,
route and camera the same for both builds. Record CIA and 3DSX separately.

1. Save `sdmc:/3ds/toontown3ds/log.txt` before each relaunch; startup
   truncates it. Record `boot: heaps`, retries and `boot: Old 3DS`.
   Expect `cogs low` on the new build. Note any device detection failure.
2. Time a cold launch with a returning Toon to first movement in TTC.
   Separately time entry from a street to control in zone 2000. Target
   under 20 s. Keep the `load: zone 2000` lines of log.txt (they hold
   the load profile) for that transition. Neither measures cold launch. Check first-time creation
   and Toontorial separately so player input time is not counted as I/O.
3. Press SELECT in TTC for Debug. Walk and turn through the plaza for
   at least a minute. Record fps, highest heap used, lowest linear and
   VRAM free. Aim for steady 30 fps. Record every `hitch total` over
   100 ms with its largest section. Include entry and camera turns.
4. Confirm four opponents on screen and in battle records, not just a
   script label. Check 30 fps and zero frames over 100 ms during input,
   attacks, reactions and defeats. Keep `prof: [play]` and `battle:`
   lines. Manual profiler windows are sampled every five windows, not
   a continuous fps trace. Use external video if the battle panel hides
   Debug. Mark unavailable readings as missing.
5. Repeat battles across body types, rotate past crowds and return to
   TTC without restarting. Watch for missing heads, frozen clips, stray
   shadows or labels, shrinking free memory, failed loads, hangs and
   crashes. Save the last log, location and steps for each failure.
6. Use both maps by touch and pad in 2200 and 2300. Check the destination
   log and actual arrival. Try both doors into and out of 2742, then all
   TTC tunnels offline and online. Watch for another transition without
   moving. Orbit at the pond, both door flats and the interior wall.
7. Compare the same Toon's laff to the local server before and after
   reconnect. Enter 2226 through the tunnel, check live walking Cogs,
   contact and combat. Alternate run and B walk under crowd pressure.
8. On a stereo Old 3DS, enable 3D and sweep the slider repeatedly.
   Check the indicator and label alignment at multiple distances.
   For audio use the console's own DSP firmware. Keep `audio: DSP memory
   mapped`, `audio: ndspInit OK`, `audio: DSP music playing` and
   `audio: DSP SFX playing` logs. Check actual sound and sleep resume.
9. Repeat step 3 with the 3D slider at maximum, then at zero, same route.
   Record Debug `fps`, `cpu` and `gpu` for both. On the console `gpu` is
   the real drawing time (Azahar reports a fixed 0.5 ms). Stereo doubles
   the GPU's world pass; since `915b12b` the CPU builds it once and copies
   it for the right eye, so stereo `cpu` should sit close to mono. If `gpu`
   is the larger figure the cost is triangles and draws. With 3D on, check
   that both eyes show the same scene with no missing or flashing objects
   at the screen edges (the right eye replays the left eye's commands).
   Also note fps with the Map tab open against the Toon tab; both bottom
   bands are now cached images.
10. In step 3 and 4 lines, note whether slow stretches read about 20 fps
   (frames of 50 ms) rather than 15 fps (66.7 ms). Before this build any
   frame over 33.3 ms showed at 15 fps. Also note whether movement looks
   smooth when the rate moves between 30 and 20.
11. After every console session, search `log.txt` for `watchdog:` lines.
   Each names how long no frame began, the last profiler section the main
   thread finished and whether it sat in a GPU wait (`frameSync` or
   `frameBegin`). Send those lines with the session notes; none were seen
   in Old Azahar outside a forced test.
12. Make a new Toon from Pick-a-Toon through all five Make-a-Toon shops
   and back once. Note any pause when tapping an empty square or Next,
   whether each shop drops in smoothly with its puff of smoke, and the
   `frontend: mat room` lines (`read ahead` means no main-thread read).
13. Make a new Toon and choose to play the Toontorial. Note how long the
   loading card ('Loading the building...') stays up before Tutorial Tom's
   shop appears, and the `place: zone 20502 loaded in <ms>` log line.
14. After a session with turning and street changes, check `log.txt` for
   `log: dropped` lines (there should be none) and whether turning or
   walking into new street sections feels smoother than the previous
   build. Send the log either way.
15. In a crowded spot (several Toons in view) and in a four-Cog battle,
   note fps against the previous build and watch for any Toon or Cog
   drawn with the wrong colours, clothes or eyes, or parts missing.
16. During a four-Cog battle and inside a building, watch for any Cog head,
   gag prop or interior piece that is missing, flickers or shows the wrong
   texture compared with the previous build.
17. Walk through a few doors and tunnels and time the loading card: it
   should appear without a pause after the fade, and the card's logo, scroll
   and tip text must be complete on its first frame.
18. Walk into a door or tunnel you have not used yet this session, then the
   same one again: neither should stutter as the walk-in starts. After each
   arrival the Map tab must show the new place's map at once.
19. Walk into both doors of a Toon HQ from the street and walk out of each:
   the HQ's own door leaves must swing open on every door with the right
   leaf on each side, and the walk-in must not pause.
20. After every arrival (street, playground, interior) the first moments
   of the fade-in must not stutter. Record any `hitch total` line from
   the play and its `file` field: it names the file the main thread was
   opening in that frame.
21. Create a new Toon online and choose the Toontorial: after Create! the
   loading card must appear complete (logo, scroll, tip, bar) without a
   pause before it. Record any `hitch total` line around `[fe: create]`.
22. From the title, press Play online and go through Pick-a-Toon into
   Make-a-Toon: the Connecting scroll, the Pick-a-Toon squares and the
   Make-a-Toon arrow buttons must each appear complete on their first frame
   with no pause. Record any `hitch total` line from `[fe: play online]` to
   `[fe: make a toon]`.
23. Walk from Toontown Central into Loopy Lane, into the Toon HQ and back
   out: time each loading card from its first frame to the street, and check
   that the sky and clouds are back outside, the hydrants, mailboxes and trash
   cans wiggle, and the HQ periscope and butterflies appear within about a
   second of arrival with no pop of missing geometry after that.
24. On a street with a Cog building or field office, walk into a Toon
   building and back out, then out to the playground and back: the Cog
   building and field office must look the same each time, knock-knock doors
   must still answer, fishing spots must still work and the trolley must
   stand at its station in the playground. Time each loading card.
25. Walk into the Loopy Lane Toon HQ and other Toon buildings right after
   arriving on the street and again after standing a while: the interior must
   appear complete when its card drops, and its card should be shorter than
   the street's. Time both. Leave by a tunnel and a door while turning the
   camera: no hole may open in the street during the departure movie.
26. Fight a four-Cog battle on a street and watch the debug overlay: draws
   should stay near 150 or below during gag and Cog attack movies (the
   overlay's draw count; Old Azahar peaks at 157), no Cog may appear as a
   coloured box or without its head when the battle starts, no street
   building may vanish or turn into a coarse far mesh near the battle, and
   the frame rate should hold. Walk into a Toon building door: the step onto
   the door should not pause before the door movie starts.
27. Walk from Toontown Central into Loopy Lane, into a Toon building and back
   out, then back to the playground, twice. The second and later arrivals on
   the street and in the playground should hold the loading card for less
   time than the first; time both. Check heap on the debug overlay stays near
   4.5 MB, and that walls, floors and doors still collide after re-entry.
28. Walk from Toontown Central into a street you have not visited this
   session (Loopy Lane, then Punchline Place). Time the loading card and
   watch for a freeze when it appears; after it drops, every street sign
   should show its letters and no building or chunk may be missing.
29. Walk from Toontown Central through the tunnel to Loopy Lane: the trash
   cans, hydrants and mailboxes along the street should animate. If a Cog
   building stands on the street, it must show the Cog look (not the Toon
   building) after the tunnel too. Then go into the Toon HQ and back out:
   time the loading card both ways; the props and Cog buildings must still
   be there after walking out.
30. Walk through the tunnel from Toontown Central to Loopy Lane, then to
   Punchline Place, then press Playground: time each loading card and
   watch for a freeze when it appears. On each street the minimap, the
   animated hydrants / mailboxes / trash cans, the Cogs walking their paths
   and the knock-knock doors must all work as before.
31. Walk into a Toon HQ from a street and back out twice: time each
   loading card and watch for a freeze when it appears. Inside, the door
   back out, the walls (no walking through them) and the HQ clerks must
   work; outside, the Toon must stand at the HQ front door as before.
32. Walk up to a Toon HQ door and a tunnel you have not used yet this
   session and go through: the step into the trigger must not stutter.
   Then watch each loading card as it appears (HQ in and out, a tunnel,
   Playground) for flicker or garbage geometry on its first frame (the
   GPU wait there is now skipped when nothing drew the old zone since the
   last frame).
33. With sound on (dspfirm.cdc installed): walk Toontown Central to a
   street, into a Toon HQ and back out, and back to the playground. Music
   must change at each place with no stutter as it starts and no gap or
   garbled start. Then fight four Cogs with a Sound gag: every gag, hit,
   Cog attack and Cog defeat sound must play, close to its moment (the
   first gag sound of a session may come about a frame or two late, it is
   read on the loader now). In Make-a-Toon, each room drop must make its
   crash sound with no stutter.
34. Walk up to a fishing spot in Toontown Central and sit down: no stutter
   as the Toon sits, the rod must appear in the hand (not floating at the
   dock edge for more than a moment), and the bottom screen must show the
   fishing panel art. Cast until a catch: the splash must sound when the
   bob lands, and the catch panel must show the fish photo with no stutter.
35. In Donald's Dock, arrive by teleport and stand on the dock while the boat
   sails: no stutter after the loading card, the bell, foghorn, creak and lap
   sounds must play, both pier ramps must tilt and be walkable, and the Toon
   must be able to stand on the boat deck. Jump into the water: the splash,
   stroke and underwater sounds must play with no stutter.
36. Go Toontown Central to Loopy Lane by tunnel, into the Toon HQ and back
   out, then press Playground, and repeat once: time each loading card and
   watch for a freeze as it appears and as it goes away. On arrival the
   street and playground must be whole (no missing chunks, walls and floors
   solid, Toon on the ground), and a second visit must look the same as the
   first.
37. On a street that has Cog buildings (online), walk in from the playground
   and from a Toon HQ: no stutter on the arrival frame, each Cog building
   shows its Cog look (suit walls, door, elevator) at its own block, and a
   Cog building's elevator can be boarded as before.
38. In a four-Cog street or playground battle, watch the drop and sound
   movies: no stutter when a prop drops in, and the playground buildings,
   trees and fences behind the Cogs stay drawn as before.
39. Stand in Toontown Central with several other Toons near you (up to
   eight): note fps and stutter against standing alone at the same spot.
   Old Azahar draws about 246 draws / 19.4k triangles there, past the
   150 / 15k envelope; if it drops below 30 fps, say so.
40. For every console session above, send `log.txt`: world play now logs a
   `window: [play]` line every 10 s (fps, lowest 1 s fps, frames of 50 ms
   or more, longest frame, draws, triangles, lowest linear free). These are
   the console numbers the emulator cannot give
   ([window lines](d15-window.txt)).
41. Press HOME during world play, wait about 30 s, return; then close the lid
   for about 30 s and open it. log.txt should show `window: resumed after`
   about 30000 ms each time, and the next `window:` line should read near
   30 fps with no slow frame from the gap. Say if either is missing.
