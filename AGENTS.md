# AGENTS.md — Toontown 3DS

Guidance for humans and AI agents working on this repo. Read fully before changing
code. When a decision here changes, update this file in the same change.

## 1. What this project is (and is not)

A **native C++ Nintendo 3DS client** that speaks the Astron client protocol to an
**unmodified Open Toontown server** (Astron + UberDOG + AI, sv1.0.47.38). It renders
pre-baked versions of the original assets.

It is **not** a port of Panda3D, it does not embed Python, and it does not run the
upstream client code. The upstream Python is a **specification** that we read and
re-implement in a small, focused way.

Toolchain: devkitARM, libctru, citro3d, citro2d, picasso. Output: `.3dsx` and `.cia`.
Nothing else is linked unless it is added to this file with a justification.

## 2. Upstream facts (verified in Phase 0)

These come from `ref/open-toontown` (code) and `ref/resources` (assets), both cloned
on 2026-10-23.

### Assets
- **8.6k files, 668 MB.** File counts:
  - 3980 `.bam` (BAM v6.24)
  - 2560 `.jpg`, 792 `.rgb` (SGI), plus a few `.png` (textures; alpha often in a separate `.rgb`)
  - 1034 `.ogg` (audio)
  - 93 text `.dna` files
- **Stock `panda3d==1.10.15` loads these `.bam` files.** This is why the asset pipeline
  runs offline in Python and the runtime never sees `.bam`.
- **DNA is text.** `storage*.dna` maps a `code` to a node in a `.bam` (for example
  `store_node ["wall" "wall_lg_brick_ur"]`).
  - Zone files place props, landmark/flat buildings, walls, windows, cornices, doors,
    signs and so on.
  - Street files (`phase_5/dna/toontown_central_2100.dna` and others) are split into
    **visgroups** with explicit `vis [...]` lists. That is a ready-made potentially-visible
    set (PVS) and our streaming unit.
  - Buildings are assembled procedurally from DNA (`flat_building` = wall stacks + windows
    + cornice). Upstream does this in C++ `libtoontown` (not in the repos), so **we
    re-implement DNA assembly in the offline baker.**
- **Measured model costs:**

  | Asset | Tris | Other |
  |---|---|---|
  | `toontown_central.bam` (playground base terrain) | 1205 | 52 geoms, 22 textures |
  | DNA props and buildings on top | | about 70 props, 8 landmarks, 5 flats |
  | `gagShop_TT.bam` | 772 | 85 geoms, 25 textures (3.5 MB raw) |
  | Toon, dog M-shorts, LOD 1000 | about 1490 (legs 590, torso 470, head 430) | |
  | Toon, LOD 250 | about 390 | |

  - The **85 geoms** in the gag shop make it draw-call bound, so baking must merge
    batches and atlas textures.
  - Toon skeleton: legs have **11 joints**, which fits a PICA200 uniform bone palette.
  - Animations run at 24 fps (for example run = 16 frames, neutral = 50 frames).
  - Toons are three separate actors (head, torso, legs) attached at joints, with
    per-species and per-size variants.

### Network (Astron client protocol)
- Client agent: TCP **7198**. Every message is framed as a `u16 length` prefix followed
  by the body. Little endian throughout.
- `CLIENT_HELLO(1)`: `u32 dcHash, string "sv1.0.47.38"`.
  - The DC hash is **547155168**, computed by Panda's `DCFile.getHash()` over `otp.dc`
    then `toon.dc`.
  - **Never hand-edit IDs.** All class and field numbers come from
    `tools/dcgen/dcgen.py` → `source/net/dc_generated.h`.
- **Login.** `AstronLoginManager` (doId **4670**, the only anonymous uberdog) handles it.
  - Send `requestLogin(token)`. The server replies `loginResponse(JSON blob)`.
  - A dev server accepts any token and auto-creates the account.
  - One request may be outstanding at a time. Violations, bad DNA and duplicate logins
    are **ejected** by the server.
- **Avatars.**
  - Before asking for the list: `addInterest(4618, zone 3)` → `requestAvatarList` →
    `PotentialAvatar[]`.
  - `createAvatar(15-byte DNA netString, slot)`
  - `requestPlayAvatar(avId)` → `CLIENT_ENTER_OBJECT_REQUIRED_OTHER_OWNER (173)` for our
    `DistributedToon` (class 65).
  - Reconnect by avatar ID. If the selected Toon is gone, show Pick-A-Toon
    again even if a different Toon now occupies the same slot.
- **Districts.** `DistributedDistrict`s appear under interest (4618, 3).
- **Entering a zone.** For example the TTC playground, zone 2000:
  `CLIENT_OBJECT_LOCATION(avId, shard, 2000)`, then interest (shard, 2), then
  interest (shard, 2000).
- **Movement.** These fields are `ownsend broadcast`:
  - `setSmPosHpr` (90): X/Y/Z as `int16/10`, H/P/R as `int16%360/10`, T in 16-bit
    centiseconds. Send it at **5 Hz** while moving.
  - `setSmStop` (81): send it when movement stops.
  - `setAnimState("run"|"walk"|"neutral", int16/1000 multiplier, T)` (479).
- **Heartbeat.** Send `CLIENT_HEARTBEAT(5)` every 10 s. The server times out at 60 s.
- **Anti-cheat.** Sending any field that is not `clsend`, or not `ownsend` on our own
  object, gets us disconnected. The client must whitelist outgoing fields at compile
  time.

## 3. Hardware targets and budgets

The baseline is **Old 3DS**:

- 268 MHz ARM11, effectively one core.
- PICA200 GPU.
- 64 MB app memory (`SystemMode 64MB`, APPMEMTYPE 0).
- 6 MB VRAM.

New 3DS requests `osSetSpeedupEnable(true)` (804 MHz + L2) after a positive APT check.
Nothing may *depend* on the request succeeding. Keep the 268 MHz CIA baseline.

### Memory budget (Old 3DS, enforced in `source/core/memory.*`)

| Pool | Budget | Holds |
|---|---|---|
| Code + static data | ≤ 4 MB | `.text`/`.data`/`.bss` (watch the `.map` file) |
| Regular heap (`__ctru_heap_size`) | 24 MB | game state, net buffers, decompression scratch, UI |
| Linear heap (`__ctru_linear_heap_size`) | 24 MB | vertex/index buffers, textures, cmd buffers, audio buffers |
| VRAM | 6 MB | render targets (top RGBA8 + D24S8 ≈ 0.75 MB) + hottest textures |
| Headroom | ≥ 10 MB | system, HBL, fragmentation |

Sub-budgets inside linear memory (asset streaming enforces them; each is a hard fail in
debug builds):

| Sub-budget | Size |
|---|---|
| Current zone geometry | 6 MB |
| Current zone textures | 8 MB |
| Toons (local + up to 8 remote, shared parts) | 4 MB |
| UI + font atlas | 2 MB |
| Audio | 2 MB (music streamed, never fully resident) |
| Reserve | 2 MB |

**Measure, don't guess.** The bottom-screen debug overlay always shows heap, linear and
VRAM usage plus frame time. Sample free lists on Debug text refresh and use the
actual boot allocations for the displayed limits. Keep boot and autotest samples
independent. Every Azahar or hardware test logs those numbers in
`docs/test-log.md`.

### Frame budget
- **Default 30 fps** on both models, with a 33.3 ms budget. The optional
  60 fps target allows about 16.7 ms. Keep SYNCDRAW, the GPU fence and
  VBlank shutdown checks in both modes. Keep game and network timing
  independent of the draw rate. Compare ordinary motion separately from
  scene changes, screenshot writes and the synthetic 64-Toon load.
- **Rough GPU envelope** to validate in Phase 1: ≤ 15k triangles and ≤ 150 draw calls
per frame on the top screen. When a camera is set, world chunks spend the
130-draw and 15k-triangle caps (`Zone::kDrawBudget`) on what that frame submits,
in view and nearer first (`Quality::lodMust` is that near band: 48 Old at 30, 24 or 16 Old at 60, 64 New),
so a chunk behind the toon cannot take Toon Hall's budget. Memory caps still
cover the whole cell. With no camera the same caps cover the cell (host tests).
The playground and Cog HQ baker raises the grid until the far view fits 130 draws.
- **CPU per frame:** ≤ 6 ms for animation and skinning, ≤ 3 ms for networking.
- **Draw distance:** `source/render/quality.h`. Old 3DS at 30 draws to 440 and fogs from
  110 to 400, with the far plane at 520 so the sky is fog colour rather than a clip
  edge. New 3DS (detected with `APT_CheckNew3DS`) draws to
  740 and fogs from 180 to 680, far plane 900. High LOD is eligible inside 160 (Old at 30) or
  260 (New). Far meshes provide cover around nearby upgrades. Streets still stream by
  DNA visgroup. A chunk past the profile draw distance is not loaded. Donald's Dock
  white fog and underwater fog stay owned by `world/water.cpp`.
  Toon hoods match upstream's DefaultCameraFar 400. Cog HQ hoods (not facilities or
  interiors) use upstream's camera far instead, with no fog: Sellbot 900, Cashbot 2000,
  Lawbot and Bossbot 3000; Acorn Acres and Goofy Speedway 8000 (SpeedwayCameraFar;
  Acorn Acres keeps its underwater fog) (`render::setPlaceFar`, `world::cameraFar`).
  Their in-view chunks past the baked 760 PVS join as far meshes under the same frame caps. Warm
  rings keep the device radius. Re-baking the HQs with a 2000 vis radius was rejected:
  every cell then saw the whole yard and the far mesh coarsened to voxel 32.

### Old 3DS at 60 fps

- Load the saved rate before the initial zone plan. At 60 on Old hardware
  use 320 draw distance, 96 to 280 fog and 520 far. Keep fixed place far
  overrides, water fog and game lenses. Set the near / keep / must radii
  to 52 / 68 / 24. Optional upgrades have soft limits of 80 draws and 8,500
  triangles. Close geometry, existing cover and hard admission caps still
  take priority. At 60 fps both devices share a single 3 ms zone upload
  budget across main place updates between fences. Keep the 8 ms budget
  at 30. Use the same baked meshes, collision and server interests as before.
  Do not depend on a second asset pack.
- Two consecutive full one-second windows of play in one place at one rate
  with at least eight starts and three late starts each tighten the radii to
  28 / 44 / 16 and optional limits to 56 / 6,000. Exclude windows overlapping
  the front end, book, travel, captures or a resume from HOME or sleep.
  Keep this detail level until a place change, return to the front end or rate switch.
  Keep the horizon fixed and replan even if the camera is stationary.
  Report measured starts and late counts on Debug. No skipped simulation,
  player motion or input steps.
- Old hardware prepares conservative batch boxes from original indices on
  the loader thread at both rates to support changing rates in place.
  Each box uses 24 extra heap bytes. The Old 60 renderer tests them per eye
  only on untransformed zone geometry. Missing boxes draw normally. The
  fast vertex shaders reuse the per-eye clip matrix and the regular shader
  pair remains available. Never mix the two transform conventions.
- Place reads the anchor sidecar once for NPCs, doors and fishing. Save the
  latest load profile to SD at orderly shutdown to keep the write outside
  travel. Frame diagnostics report actual submissions separately from zone
  estimates. In ordinary play, append gameplay pacing totals to the existing
  five-window profile record. Use complete eligible intervals at one target,
  independent of the CPU loop count. Keep detailed autotest output separate.
  Run `tools/perf_test/view_sweep.cpp` against a full data set
  after changes to detail or streaming.
- Keep 64 part records within the 4 MiB linear Toon cache cap. Select
  ordinary name tags with the visible remote Toons. Keep live speech, map
  markers and network updates independent of that draw selection.
- At 60 fps on either model, queue a short sound read behind visible assets.
  Use the GPU frame target independently of the scenery profile. At 30 fps
  keep the open-only preview and incremental main-thread reads. The main
  thread allocates 256 KiB plus 512 bytes on the regular heap. The worker
  owns the buffer through any in-flight cancellation and closes the file.
  Keep the backing bytes alive until the memory stream closes. Reuse the
  usual incremental validator and fall back to normal cue loading on failure.

## 4. Architecture

```
source/
  main.cpp          app lifecycle, main loop (elapsed time, render every two vblanks or every vblank)
  core/             memory budgets, logging (to sdmc:/3ds/toontown3ds/log.txt), timing, config
  render/           citro3d world renderer (top), citro2d UI renderer (bottom), texture/mesh cache
  world/            baked-zone loader + streamer, collision (ground + walls), camera, toon controller
  anim/             skeletal animation (baked joint tracks, GPU skinning, LOD)        [Phase 1-2]
  net/              socket thread, Astron framing, datagram pack/unpack, dc_generated.h,
                    DO table (doId → object), login/avatar/zone state machine        [Phase 3]
  ui/               bottom-screen panels: status, minimap, chat stub, settings      [Phase 1-2]
shaders/            .v.pica (static mesh, skinned mesh, ui)
tools/pipeline/     offline asset baker (Python + stock panda3d)
tools/dcgen/        DC → C++ header generator
```

Key decisions:

1. **Offline everything.** `.bam`, `.dna`, `.jpg`/`.rgb` and `.ogg` are all converted on
   the PC into our own formats. The runtime has no DNA parser, no BAM reader, no JPEG or
   Vorbis decoder, and no DC parser.
   - DC: a generated header holds IDs and the hash.
   - Each received class gets a **generated field-skip table**, so unknown fields in
     `ENTER_OBJECT_*_OTHER` can be skipped safely. This is added in Phase 3 by extending
     dcgen.
2. **Baked zone format (`.tz`, little endian, versioned).**
   - Contents: a header, a texture table (PICA-native formats, pre-tiled), mesh chunks
     per cell, a collision mesh per cell, spawn/landmark points, and minimap data.
   - Cells: playgrounds are split into a uniform grid. Streets use DNA visgroups.
   - Each chunk is one contiguous blob that can be read straight into `linearAlloc`
     memory.
   - **TZ v3** (current) stores each distinct texture payload once in a per-file pool;
     chunk TTMs point into it (`docs/design/streets.md`). Interiors share one
     `interiors/textures.ttp` (pooled TTM v2, `tools/pipeline/ttm_pool.py`). Never let a
     baker copy the same atlas page into every chunk file again: that doubled the SD set.
3. **Baked mesh data.**
   - Positions are quantized to `int16`; UVs use `int16` or `u8`.
   - Vertex color is `u8×4`.
   - Indices are `u16`, as triangle lists or strips.
   - Batches are merged per texture after atlasing. The ≤150 draw calls per frame target
     drives this.
   - Far meshes (`street_lod.simplify`) cluster vertices per voxel to the mean of the
     corners in it, never to the voxel centre. When the uniform voxel would pass 2 units,
     corners on up-facing faces only (split ground, roof middles) take a coarser lattice
     (twice the uniform, at least 24) so walls, rocks and buildings keep a finer one: the
     20-unit ground split had pushed Acorn Acres to 16 and Cashbot / Lawbot HQ to 48.
     Plain far meshes fold two-sided faces into the one-sided draw like the near atlas.
     A merged corner takes the area-weighted mean colour of the corners that landed on
     it (Cashbot's lit stair treads had made a white band). Blended cards whose visible
     texels are all near black (drop shadows) are left out of far meshes: forced to
     alpha test they were black wedges (Toon HQ's shadow under the brim). Soft blended cards (under
     a fifth of the visible texels opaque: Dreamland's clouds, glass) stay blended on their own texture: alpha tested they were
     grey slabs in the sky. Up-facing faces
     under 40 square units keep a far body texture (the HQ brim); larger ones stay
     coloured as ground. An upright alpha-cut strip that repeats along a wrapping u
     stays a textured card when it would otherwise be coloured (Bossbot's hedges had
     become black slabs). Each far body page carries a white tile, and the chunk's
     vertex-coloured opaque faces ride on it (`merge_white`), so textured far bodies
     cost no draw; when decal pages do not fit, bodies alone are kept (at most 3 MiB of
     far pages per view). Lawbot's skyline had been grey slabs. A ground-limited grid
     zone is re-binned with ground cut at the grid lines (`split_grid(straight=True)`),
     and its far seam corners merge along those lines with one mapping for every chunk
     (`street_lod.seam_line_moves`), so the edge stays on the near neighbour's line.
     Pinned seam strips were half of Cashbot HQ's far triangles (voxel 16, the vault
     stairs a slab; now 0.75). The ground lattice is chosen from 24/32/48 by the least
     ground + 8 x detail voxel.
4. **Textures.**
   - Max 128×128 for props and buildings, 256×256 for terrain and atlases, mipmapped.
   - Streamed zones (`bake_street.py`, `street_atlas.build_local`) give each chunk
     its own near atlas pages (128 to 512 px; opaque ETC1 and alpha ETC1A4 apart).
     A tile holds only the UV rectangle that chunk samples, sized by screen need:
     0.5 texel per top-screen pixel at the closest walkable floor point (eye height,
     distance clamped 12..160), capped by the source, multiples of 16 up to 240,
     8px gutter, four per-tile mips, skyline packed. Near tiles are not sharpened by default;
     `bake_street.NEAR_SHARPEN` opts a zone into a clamped unsharp mask after resampling.
     The clamp uses the 3x3 local range of the bilinear resample (QA-20261119-84).
     Zone 2100 uses 150%; Donald's Dock and TTC use 400% within the existing
     high-pass and overshoot ceilings (QA-20261119-168). TTC preserves the
     resampled colours within two texels of cutout edges. Its standalone ground
     textures with upstream anisotropy apply a 150% clamped mask to each detailed
     mip with wrapped borders, keeping the terminal mean level. Ground textures stay standalone
     at 256 only where atlasing their repeats would multiply triangles. PICA mips
     stop at 8x8 and clamp there, so a repeating standalone texture's last level is
     its mean colour (alpha keeps its pattern): otherwise a pattern repeated along a
     face seen edge-on strobes (the TTC gag shop awning streak) where PC averages it. A small
     repeating texture on mostly non-ground faces is stored as 2x2 copies (UVs / 2), so
     it has one more real level before that mean one: awnings keep their stripes at range.
     That choice is per triangle (a clamped axis must stay inside 0..1), so one texture can
     be 2x2 for the TTC trolley valance and single for the gag shop end cap that leaves it. A shared
     64px-tile page (the old scheme, still used by Cog HQs) shrank 256px palettes
     such as the TTC tunnel rock to 64px and cost a draw per nine tiles. The far mesh samples those textures into
     vertex colour, so a long PVS fits the 8 MiB copy budget. Alpha cutouts
     (balloons, palm fronds, tree leaves) and decals (windows, doors, shop signs)
     with unit UVs keep their texture on one small per-chunk far atlas page (16px
     tiles, two mips, 64/128/256 page): a corner texel of a cutout is clear, so its
     vertex-coloured copy vanished on Old 3DS past 160. Each far tile is a crop of the palette rectangle the chunk
     samples (a whole palette in 16px made Daisy Gardens' daisies grey-green), shrunk with
     alpha-weighted mips, and the page keeps source culling (all two-sided, Elm Street's
     awning backs floated over the houses). Textured far attempts go down to a 1 unit voxel. Wall-like cutouts that repeat along u
     (fences, hedges) keep a full-width wrapping row of that page, so the TTC fence
     is not a flat salmon band past 160. Far decals are not voxel
     snapped (they z-fought), sign letters keep priority, and far hill cards are
     128px so far pages still fit Old's 4 MiB texture retain with Toon Hall's near
     mesh. The default of `street_atlas.build` is still the 32px single-mip page
     used by cog HQs. The RomFS playground mesh stays at 128 because the whole
     playground is one resident model and a 256px set does not fit the 8 MiB
     texture budget. Runtime filtering is linear,
     plus a linear mip when the texture has more than one level. PICA has no anisotropic
     filtering: a streamed-zone standalone ground texture whose source asks for
     anisotropic_degree > 1 (the hood ground set: TTC cobbles, grass, trolley paving; DD
     boardwalk) sets batch flags bit1, and the runtime samples it one mip finer
     (`kAnisoLodBias` -1, `Model::applyAnisoLodBias`). An extra 2x level 0 does not do this:
     mip choice is measured against level 0, so it only renumbers the same texels.
   - The optional TTC bake uses `TT_ATLAS_TTC_DETAIL=1` with
     `tools/pipeline/bake_street.py --zone 2000 --separate-boat --out DATA/zones`.
     The 96px tunnel signs stay within their existing near pages and fall back
     if a page fails to pack. The HQ door crops align with source pixels.
     Keep the four mips, 8px gutters, far geometry and page budgets unchanged.
     For pre-v3 near playground chunks only, the staging reader restores the
     ground sampler flag on six known grass and paving textures. Exclude
     street reuse, other materials and far LODs.
   - Format by use:
     - **ETC1** for opaque textures.
     - **ETC1A4** when there is alpha.
     - **RGBA4** for UI.
     - **L8/A8** for Toontown's 1-channel palettes. `avatar_palette_1lmla` is an alpha
       mask, so the original "colorable" textures stay small.
   - Tiling and encoding happen offline (port the tex3ds approach; do not shell out to
     the runtime).
   - **Current:** textures are ETC1/ETC1A4 by default (`tools/pipeline/etc1.py`), and
     1–2 channel textures stay L8/LA8/A8. `TT_ETC1=0` restores 16 bpp for A/B tests.
   - **Phase 1 status (historical):** the baker (`tools/pipeline/ttm.py`) emitted 16 bpp formats only:
     RGB565, RGBA5551 (binary alpha), RGBA4, LA8, L8, A8. Each has a full mip chain down
     to 8×8. ETC1/ETC1A4 (4/8 bpp) is a planned Phase 2 follow-up, since TTC textures alone
     are about 1.5 MB at 16 bpp.
   - **Texture orientation:** rows are stored top row first, untiled order = image file
     order. This matches tex3ds; the first row in memory samples as t=1, which equals
     Panda's v=1.
   - **Panda `TransparencyAttrib.M_dual`** is baked as alpha test (>0.5) instead of
     sorted blending.
   - **"Draw in front"** (eyes over face, pupils over eyes) uses a per-batch `layer`
     that adds a depth bias (`kLayerDepthBias` in `render/renderer.cpp`).
5. **Toons.**
   - Some early standalone SD head and eyelash files lack eye slot tags.
     Restore only complete recognized sets at load time. Preserve vertex
     order and authored slots. Legacy open-only lashes hide during a blink.
   - Runtime animation catalog: 67 stable clip IDs (52-66 are the battle gag clips of the Movie*.py tracks), shared model/clothing cache,
     bounded two-frame active/staging windows (12 three-part groups, 576 KiB).
     The linear Toon cache has a hard 4 MiB admission limit. Call `ToonCache::pump`
     after the previous frame's fence and before drawing. With a full regular
     heap, an optional 1,600 KiB arena plus its index holds neutral, walk and
     run files for loaded parts. Only the loader adds bytes. Rotate a window
     at most once per GPU frame, including stereo. Other clips and cache
     misses still stream from storage. Battle `playClip` uses this same pool. See `docs/design/toon_anims.md` for controls, hooks and validation.
   - Animation tracks are baked per (species head, torso size, legs size) at a reduced
     rate (12 fps, interpolated), for a minimum set: neutral, walk, run, jump.
   - Skinning runs on the GPU, with ≤ 20 bones per draw (PICA has 96 float uniforms;
     4×3 matrices).
   - Color (DNA `armColor`, `legColor`, `headColor`) is a per-draw uniform. Clothes come
     from an atlas.
   - The local toon and every toon inside the 120-unit far plane use LOD 500. LOD 250
     is only past that plane. There is no LOD 1000 asset. The local look is pinned
     in the 4 MiB cache and is not released on a quiet-zone change.
   - Holding B uses OTPGlobals slow speeds (forward 6, reverse 2.5, rotate 33), which
     stay under RunCutOff 8 so the walk cycle plays. Full run stays the run cycle at
     rate 1, matching Toon.setSpeed.
   - Door leaves rotate about the baked hinge. An extra hinge translation made them
     slide. When leaving an interior, check the landing with the player's capsule.
     Keep the authored heading if possible. A narrow landing can end one unit
     nearer the door center. Only reverse for a clear landing at threshold height.
   - Battle music is `encntr_general_bg` while a battle is active. Attempt it
     once on entry with working audio. Never probe SD every silent frame.
     `tools/perf_test/four_cogs.py` holds an isolated four-Cog input round
     for timings. Its optional `--movies` replays two scripted rounds with
     four Cog replies and four defeats. Neither mode runs stock AI. Retry
     `movieDone` once after one second in PlayMovie. Each duplicate delays
     the AI's five second fallback while it waits for another player.
     Failed queue attempts do not count. Squirt plays its spray when the water leaves.
     An opening Sound gag, delayed Cog attacks and defeat cues can request
     one effect ahead. After frame submission audio::update does one open,
     metadata read or 16 KiB payload read on the main thread. No new voice
     or cache slot is reserved. Keep actual playback on its original event,
     with synchronous fallback and cancellation on battle reset.
   - The HQ desk title is the string `Toon Platoon` in MickeyFont
     (`romfs/baked/fonts/mickey.bcfnt`). That sign font has no lowercase, and
     TextNode draws a-z with the A-Z glyphs, so the title reads as capitals.
6. **Threads.**
   - The main thread runs simulation and rendering at prio 0x30.
   - The net thread is a blocking socket with a ring buffer, prio 0x31, on core 0.
     Never core 1 unless New 3DS is checked and the code is guarded.
   - The optional streaming I/O thread reads from SDMC or RomFS into preallocated
     buffers. No allocation happens off the main thread.
   - The APT hook pauses the sim and net heartbeat logic correctly on HOME and sleep.
     Heartbeats keep flowing while suspended where possible; otherwise we reconnect.
7. **Storage.** Keep the small boot set in RomFS. Development builds can
   stream from `sdmc:/3ds/toontown3ds/data/`. A standalone CIA with
   `romfs:/full-game` streams game data only from `romfs:/data/`, including
   worker opens and existence checks. Keep settings, saves and firmware
   external. Verify standalone builds with an empty game data directory
   and with older data still present.
   With the full 24 MiB heap, preload up to 1680 KiB of immutable travel
   assets in ordinary memory before starting workers. This includes the
   tutorial map and HQ star. Development builds may cache only immutable
   boot art under `romfs:/baked/`, up to 640 KiB. Keep SD reads live.
   Only the full CIA may prepare destination metadata and raw collision
   during departure.
   Accept a matching completed job only. Keep validation of collision data,
   live state and network interests on the main thread. Skip RomFS teardown
   when a timed-out worker could still hold a stream.
   One shared model ticket can prepare an inline model of up to 1 MiB
   when at least 9 MiB linear is free. Preserve the 8 MiB street reserve.
   If that ticket is unavailable, a bundled interior can stage up to
   512 KiB in ordinary memory and upload after retiring the old scene.
   At 60 fps give the destination card a separate frame when needed.
   Take only the exact destination after the scene fence. Keep collision
   checks on the main thread and synchronous fallback on a miss.
   An exterior preview can prepare ride models (384 KiB), sounds (192 KiB)
   and a matched HQ pair (96 KiB per pair) in ordinary memory. Validate
   both doors together. On a miss read at most one 12 KiB part per covered
   frame. Reopen a fresh read-only cursor for repeat visits. Discard rejected
   parts. The sky must be ready before the first reveal.
8. **Render rules.**
   - Every target is cleared every frame (`C3D_RenderTargetClear` / `C2D_TargetClear`).
   - Keep the standard CIA read-only VRAM mapping for CPU render-target dumps.
     A successful write can contain only zeros if this mapping is absent.
     Verify both screens with `tools/perf_test/cia_profile.py --capture`.
   - Call `C2D_Prepare()` before 2D drawing after any custom shader use.
   - Use one `tt::gpu::frameBegin`/`tt::gpu::frameEnd` pair per frame.
     Count vblanks at 60 Hz and space frame starts one tick apart at 60
     and at least two at 30. Only fence submitted work. Zone loading may
     start after the GX queue drains. Leave the refresh wait to the next
     synchronized frame begin. Trolley teardown and mascot removal use
     this same fence before unloading models. Clear the shared purchase
     batch on every game exit, including rides without Catch.
     Recheck the internal queue wait against
     citro3d 1.7.1 before changing library versions.
   - Load the initial TTC sky and minimap with the place and the shared laff atlas
     during UI setup. `Sky::setZone` replaces GPU data: call it only at boot or
     after `C3D_FrameBegin(C3D_FRAME_SYNCDRAW)` before drawing either eye.
   - **Sky.** Toon hoods draw their `Hood.skyFile` dome first (`world/sky.*`,
     `Renderer::drawSky`, RomFS `baked/sky/` from `tools/pipeline/bake_sky.py`): TT_sky with its
     two cloud groups turning at h / -0.8 h, BR_sky for The Brrrgh and Donald's Dock, MM_sky,
     DL_sky, and cog_sky in the Sellbot courtyard and factory exterior only. It is centred on the
     camera at world z 0, scaled inside the far plane, with no depth and no fog (Donald's Dock
     fogs it, as DDHood.setWhiteFog). The clear and the draw-distance fog take the hood's horizon
     colour. The other Cog HQ places' own sky boxes, which the zone bake stashes, bake in world space
     to `hq<zone>.ttm` and draw first with no depth, scaled about the eye into the far plane.
     Fixed-camera autotest steps (`view:`, `pose:`) hold the clouds at their start heading.
   - In world play `gfxSet3D` follows the stereo option, enabled by default.
     A zero slider keeps capability enabled but spends one world pass. At
     nonzero separation, nametags use the horizontal projection row of each
     eye and the speaker's clip depth. Reject anchors outside PICA's
     [-w, 0] depth interval. Project clocks and board text with that
     eye's lens. Draw HUD, minigame overlays and fades at screen depth
     on every active eye. Flush each overlay before restoring depth
     writes. Mono-only scenes disable stereo.

## 5. Dual-screen and control design

The shared Map and Book key uses the same silhouettes as the map. Keep
the marker footprint at eight pixels and preserve the touch and pad tables.
Tab and destination faces share a 32 KiB linear atlas painted once during
UI setup. Standard single-line name labels use a 1 KiB three-slice sprite
inside the shared stereo layout. Both have geometry fallbacks if the
texture allocation fails. Keep speech and multiline labels independent.
For ordinary remote names, try the lowest clear row within 52 pixels
above the anchor if both the normal lift and lateral nudge fail. Keep
the same row and horizontal adjustment in both eyes. If no row fits,
omit that name for this frame. Keep the body, map and live speech.
Measure speech with the same font used for drawing. Wrap long words
between UTF-8 characters within the 160 px line. Fit wide names inside
the plate after reserving its badge. The bottom screen's timing cells,
log and Toon controls hint must clear the 62 px laff pocket below y 176.

**Top screen (400×240).** Shows only the 3D world, nametags over toons, and a minimal
HUD (laff meter, a toast for incoming chat).

**Bottom screen (320×240, touch).** It is never blank and never a mirror of the top
screen. Tabs along the bottom edge:

| Tab | Contents |
|---|---|
| Map | minimap: top-down baked image of the zone, our arrow, other toons as dots |
| Chat | SpeedChat-style tree menu (touch); typed chat comes later |
| Toon | name, laff, jellybeans, DNA preview |
| Gags | later phase; a placeholder in Phase 1-2 |
| Settings | stereo on/off, LOD bias, server address, debug overlay |
| Debug | memory, frame time, net RTT/bandwidth (default on during development) |

**Controls:**

| Input | Action |
|---|---|
| Circle Pad | move (forward/back = walk/run by magnitude; left/right = turn, Toontown-style tank controls) |
| L / R | rotate the camera around the toon; double tap recenters |
| A | jump |
| B | hold to walk slowly or cancel |
| X | toggle the chat tab |
| Y | toggle the map tab |
| D-Pad | UI navigation on the bottom screen (for players who don't use touch) |
| START | menu; SELECT: debug overlay |
| C-Stick / ZL / ZR (New 3DS, optional) | free camera orbit / zoom |

The game must be fully playable without the New 3DS extras.

**Pad navigation** (`docs/design/pad_navigation.md`). Every bottom-screen control is reachable
with buttons through `ui/focus.*` and the per-panel focus tables in `ui/pad_tables.*` (host
tested by `tools/padnav_test/`).
- On the Map, Toon and Setup tabs nothing is focused until D-Up or D-Down is pressed, so A
  still jumps; B lets go of the focus.
- Panels that own the screen (`ui/panel_owner.h`) take the D-Pad; A presses the focused
  control and touch moves the focus.
- B closes the book; L / R turn book pages and cycle the battle target.
- Every focus change and press is logged as `padnav: <panel> focus <n>` /
  `padnav: <panel> activate <id>`.

## 6. Phase plan and milestones

Each phase ends with a stop-and-report: test-log entries plus an update to this file.

**Phase 0 — Analysis + skeleton.** Status: done.
- This file.
- A skeleton that clears both screens and shows memory stats.
- The Makefile (3dsx + cia), the RSF and `dcgen`.

**Phase 1 — Renderer skeleton.** Status: done in Azahar (Old 3DS mode). Not yet run on
hardware. See `docs/test-log.md`.
- M1.1 ✅ The build runs in Azahar in Old 3DS mode. Baseline: 133 KB heap, about
  4 MB linear, 30 fps locked.
- M1.2 ✅ World shader (`shaders/world.v.pica`), `.ttm` models loaded from RomFS, a
  follow camera and tank controls. The baked-model format is `.ttm`, not `.tz`; zone
  chunking (`.tz`) arrives with M2.1.
- M1.3 ✅ `bake_model.py` handles the TTC terrain, the gazebo and the mailbox. Textures
  are 16 bpp, not yet ETC1 (follow-up below).
- M1.4 ✅ The dog/M/shorts toon at LOD 500, posed at frame 0 of `neutral`. Body, shirt
  and shorts colours apply through tint uniforms. The Toon tab picks colours.
- M1.5 ✅ Five tabs: Map with markers, Chat placeholder, Toon colours, Setup (stereo
  toggle, stress count) and Debug (cached text).
- M1.6 ✅ (emulator only) Stress test up to 64 toons: 938 draws, 41k tris, 52%
  command buffer, 30 fps held. About 0.3 ms CPU per toon (emulated; varies ±40% by
  Azahar version). **The section 3 envelope stays provisional until it is measured on
  hardware.**
- Follow-ups carried into Phase 2:
  - ETC1 texture encoding.
  - Real hardware measurements.
  - A test of the stereo toggle.
  - Sleep/HOME resume test.
  - Why `C2D_DrawCircleSolid` (proctex) fails after the 3D pass.

Lessons recorded for agents:
- **Camera and the near plane.** The follow camera is LocalAvatar position 0: camHeight =
  max(toon height, 3), eye 3 camHeight behind at head height, look-at 1.5 ahead, level. It
  sweeps a 1.75-unit sphere from the
  toon's head to the ideal eye (`CollisionWorld::cameraSphereCast`) and eases the boom
  back out only. Pull-in is instant. `Renderer::kNear` stays 1.0: closer, and the PICA200
  clipper shatters triangles that cross the near plane; the sphere is what keeps walls
  outside the near-plane corners (about 1.32 at the stock fov, 1.53 at the old 55, with the stereo slider maxed).
  Do not shrink `kNear`, and do not raise it without raising `kCamClearance` in
  `world/player.cpp`. Both eyes share that near plane. NPC talk uses the same
  pull-in and keeps its own look-at. Measure the local 2.5-unit hide
  distance from the head to the eye, independent of the aim point. Use
  the same visibility decision for both eyes and the ordinary name.
  Keep live speech and the separately drawn kart driver.
- **Command buffer.** The citro3d command buffer overflows into an svcBreak PANIC.
  Keep per-draw state changes minimal: one `BufInfo` per model (indices are rebased to
  absolute at load). Keep 768 KiB for both eyes. A 512 KiB buffer overflowed on
  the jump from 48 to 64 synthetic Toons at full stereo. Use `GPUCMD_GetBuffer`
  in words for the current segment, with space for the HUD and frame end, both
  at model entry and during long batch runs. `C3D_GetCmdBufUsage()` is only a
  frame statistic. The previous sample was still 81% when the crash occurred.
- **State leaks into citro2d.** `C2D_Prepare()` does not reset alpha test or the depth
  map. Call `Renderer::endWorld()` before any citro2d drawing.
- **Text is expensive.** Parsing citro2d text costs milliseconds of CPU; cache
  `C2D_Text` for anything not changing every frame.
- **Verify without a human.** Touch `sdmc:/3ds/toontown3ds/autotest` to run the
  scripted pass. Render-target dumps and `tools/dev/decode_shot.py` give screenshots
  that don't depend on the host screen.
- **One Azahar run at a time.** `tools/dev/azahar_test.sh` takes a lock and restores the user's
  Azahar config on exit (including INT/TERM).
  - Overlapping runs once killed each other's emulator (it looked like app crashes) and left
    the user's config in test mode.
  - `make` does not repack RomFS when only a data file changes; delete the `.3dsx`.
  - Plain `make` keeps the small development 3DSX. The optional
    `tools/release/build_full_3dsx.py` uses the single CIA staging rules
    and compares all embedded files. Keep read-ahead gated on the full-game
    marker so mutable SD data retains the development path.
  - Never rebuild while Azahar runs the tree's `.3dsx`: the emulator reads RomFS from that
    file on demand, so a relink mid-run feeds the test shifted data. Copy it first
    (`cp toontown3ds.3dsx /tmp/run.3dsx; tools/dev/azahar_test.sh /tmp/run.3dsx ...`).
- **Main-thread stack.** It is 256 KB (`__stacksize__` in `main.cpp`). `main()` keeps a 16 KB
  frame of subsystems; the 32 KB default crashed at startup (PC 0).
- **CPU faults** on the main thread are logged by `core/crash.*` (type, pc, fault address,
  registers).
- **Street interest includes the branch zone** (`Street.doEnterZone`): the cell, its vis list
  and `zone - zone % 100`, which holds every `DistributedBuilding`. Without it, buildings,
  doors and field offices vanish on the first cell change.
- **No teleports while busy.** Teleports are refused on the trolley, in a minigame or its gag
  purchase, and in battle (the book is disabled there upstream). Leaving mid-purchase stranded
  the session for the rest of the game.
- **Check what the stock AI really creates before building a feature.** `EstateManagerAI`,
  `DistributedPhoneAI`, `DistributedMailboxAI`, `DistributedTrunkAI` and `CatalogManagerAI` are
  stubs on this server, so estates, the catalog, mail and accessories cannot run. The `catalog`
  branch is parked unmerged.
- **Bakes are order-independent.** Every asset must bake to the same bytes alone or in a batch.
  Dynamic (`.ttf`) fonts need a fresh copy per sign; process-wide caches key on content.
- **QA by play-through.** Run the world script in chunks split at `go ...` steps (each facility
  from boarding) with `AI_MINIGAME_ID=8`, and review the logs and every shot. Fix root causes
  first: one stuck panel or session can fake dozens of "wrong place" shots.
- **Emulator time must keep up with real time.** Run Azahar passes alone: parallel builds,
  host suites or App Nap (a hidden Azahar window) slow emulated time. The client's 10 s
  heartbeats then arrive minutes apart, and Astron ejects it with code 345. That fakes
  "connection closed by server" bugs. `azahar_test.sh` turns App Nap off for the run, and
  agent builds run under `nice -n 19`. Compare log time with real time before blaming the client.
  On the Linux/Xvfb rig (software GL) facilities run at ~25-40% speed even alone; start the
  server with `ASTRON_HEARTBEAT_TIMEOUT_MS=300000` for those passes.
- **3DS sockets differ from Azahar** (`net/net_platform.cpp`). SOC has no POLLERR/POLLHUP: 0x08
  is POLLWRNORM (the real "writable" bit, which libctru's poll.h calls POLLERR) and 0x10 is
  POLLWRBAND (libctru's POLLOUT). `getsockopt(SO_ERROR)` returns the raw SOC -26 after a good
  connect (libctru#412). Connect completion is decided by calling `connect()` again (0 / EISCONN),
  never by SO_ERROR or POLLERR. Every connect failure names its step, errno and revents on screen
  and in log.txt.
- **Every hand-parsed field needs a layout check, and every handled class must be in the
  table.** Golf was dead twice over:
  - `DistributedGolfKart.setState` was read without its i16 timestamp.
  - The golf classes were missing from dcgen's `TABLE_CLASSES`, so `findClass()` dropped
    every generate.

  `net: PARSE ...` now logs any message a handler reads only partly or past its end.
- **Labels are not tests.** Several autotest steps (`cog building: *`) existed without driver
  code. A step must log what it did and fail visibly when its target is absent.
- **Fixed asset caches must evict.** `SuitActors` once kept 12 Cog heads and 10 battle clips per
  body until exit, so Cogs went headless after 12 types in one session. Re-point the least
  recently used slot through the asset batch (it frees the old data at the fence) and draw
  nothing from that slot until then.
- Old 3DS selects up to eight nearby street path walkers before body, shadow and label
  submission. Mono uses the view cone; stereo shares one distance list. Battle overrides
  and scripted actors bypass the walker limit. Never use the draw list for collision,
  battle contact, network interest or simulation.
- `Quality::cogLod()` uses the baked low body set on Old and full on New, including
  skeletons, disguises and defeat models. Install both sets. Keep the matching suffix
  on every morph clip. Heads and the local Toon stay at their existing detail.
- Attack and reaction clips share eight LRU slots across all six Cog bodies, keyed
  by body and clip name. Neutral, walk and defeat clips stay with the body. On
  replacement, check the batch destination rather than waiting for a draw to see
  an unloaded model: a head or clip can be offscreen for the whole replacement.
- Attack and reaction clips share eight LRU slots across all six Cog bodies, keyed
  by body and clip name. Neutral, walk and defeat clips stay with the body. On
  replacement, check the batch destination rather than waiting for a draw to see
  an unloaded model: a head or clip can be offscreen for the whole replacement.
- **Check battle props against their source node types.** `explosion.bam` is a 10-frame
  SequenceNode (one batch per frame, `Renderer::setOnlyBatch`), squirt hits use the splat actor
  (`splash-from-splat`), not `splash.bam`, and props that upstream recolours with `setColor` must
  bake white (the splat's own ColorAttrib is dark navy).
- **Codex helpers cannot commit.** The Codex sandbox cannot write `.git`. That includes a
  worktree's metadata in the main checkout. Give Codex a standalone clone; the main agent reviews,
  commits and fetches the branch.

**Phase 2 — Playground + movement.** Status: mostly done in Azahar (Old 3DS); see
`docs/test-log.md`.
- ✅ M2.1 `bake_zone.py` (`dna.py` + `assemble.py`) builds the full TTC playground:
  12.7k tris, 157 batches, 1.5 MB ETC1 textures.
- ✅ M2.2 `bake_collision.py` writes the `.ttc` file; `world/collision.*` does
  GravityWalker-style slide, ground and camera ray.
- ✅ M2.3 controller and camera.
- ✅ M2.4 per-part vertex animation (`.tta`, `shaders/morph.v.pica`,
  `world/toon_avatar.*`).
- ✅ M2.6 audio: DSP-ADPCM `.tsnd`, `audio/audio.*`, music streaming plus footsteps.
  The CIA needs both `dsp::DSP` and the read/write 1ff00000..1ff7ffff
  mapping. Verify the packaged exheader with `tools/perf_test/cia_profile.py`.
  Audio logs mapping, ndsp initialization and first playing channels separately.
- Open:
  - M2.5 baked minimap image (the map shows markers only).
  - Per-visgroup chunking and atlasing of zones (TTC is one 157-batch model).
  - Sign text.
  - DNA-driven species and clothing for remote toons (the bake is done; the runtime
    still uses the default dog).

**Phase 3 — Networking.** Status: M3.1–M3.4 work against the real Open Toontown server
from Azahar (`tools/server/`), with a PC bot as the second player:
- login, auto-created toon, zone 2000
- remote toons spawn, move, animate and get nametags
- our pose, anim states and SpeedChat are seen by the other client
- M3.5 is partial: reconnect exists, but there is no bandwidth readout or
  HOME/sleep test yet.
- **Anim state rule:** `setAnimState` takes **state** names from
  `ToontownGlobals.ToonAnimStates` ("run" for all ground locomotion, "jumpAirborne",
  ...), never clip names. An invalid name makes stock Open Toontown's AI crash in
  `banManager` and takes the whole district down. `Client::sendAnimState` whitelists
  names.

**Phase 4 — Playground life + front end.** Status: in Azahar (Old 3DS) against the real
server.
- ✅ **DNA-driven toons.** `world/toon_cache.*` shares parts and clothing by DNA, with
  LRU in the 4 MB budget. Loading runs on a **loader thread**: libctru's `linearAlloc`
  is not thread-safe, so every runtime linear alloc/free holds `tt::mem::LinearGuard`,
  and toons draw the resident default body until their parts are ready.
  Free list reads need the same lock. Use `tt::mem::linearFreeBytes()` for
  snapshots, or `linearSpaceFree()` inside an existing LinearGuard.
- ✅ **Front end** (`game/front_end.*`). Title → connect → Pick-a-Toon → 5-step
  Make-a-Toon → Toontorial → playground (an account's first Toon goes straight into the
  Toontorial; later Toons get Enter / Skip, and only Skip sends `requestSkipTutorial`). The
  `autotest_fe` trigger drives the whole flow.
- ✅ **Zone objects.** NPC toons stand at the DNA anchors listed in the `.pts`
  sidecar of `bake_zone.py`. Treasures can be grabbed (the AI refuses at full laff:
  `validAvatar` requires hp < maxHp). Our laff and jellybeans drive `ui/hud.*`.
- ✅ **Zone changes.**
  - `Client::changeZone`: quiet zone, then the target zone, with a vis list for
    streets.
  - `world/place.*` resolves zone files by id and finds tunnel/door exits from
    collision triggers.
  - Trigger tests must use GravityWalker's event sphere (centre r − 0.1, radius
    r × 1.04), because door triggers are flush with walls.
- ✅ **Sleep/HOME.** An APT hook flushes the log; on wake the client force-reconnects
  and rejoins the same toon and zone.
- ✅ **Every exterior zone streams from `.tz`** (`world/zone.*`, TZ v1 and v2). All 25
  playgrounds and streets are baked by `bake_street.py` with per-visgroup near/far LOD,
  PVS, floor zone ids, triggers, `.pts` anchors and DNA sign lettering (`sign_text.py`).
  Chunks stream on a loader thread (`Zone` jobs swapped in by `update`).
  Every visible set fits 117 draws / 15,000 tris / 810 KB geometry; the per-zone table
  is in `docs/design/streets.md`. Street cell changes come from floor zone ids
  (`Client::changeStreetCell`).
  Chunks outside the camera cone keep a resident near mesh until the retain
  budget evicts them. That mesh is not replaced by the far blob, and it is not
  submitted. Only the cell's visible set (its vis list plus extra-visible zones) is
  drawn: a warm-ring or previous-cell far mesh that happens to be in view is not (Old
  3DS once showed a house floating over Silly Street's fence that New had evicted).
  Inside the cone every chunk that fits is drawn, at least at its
  far mesh. Old 60 uses the additional soft upgrade limits in section 3. Near upgrades stop at 130 draws (`Zone::kDrawBudget`). The submitted
  set also stops at 150 draws and 15,000 triangles. A resident near mesh inside
  `lodMust` may stay up to that 150 (Toon Hall). `lodKeep` does not bypass the
  cap. `Zone::draw` does not skip an in-cone chunk the plan kept. With no camera
  the whole cell stays inside 15,000 triangles and 150 draws (the file's far-set
  cap); a chunk that would pass it is not loaded.
  The loading card waits for a first mesh in the cell underfoot, the in-cone
  `lodMust` band and the distant projected-area prefix (`Zone::cardPending`).
  The cell and close street chunks selected for near read it directly. Other
  playground grid chunks read far first. Cover missing chunks before detail
  upgrades. Replan within the 4 degree camera margin or 4 units of eye travel.
  Initial TTC queues during setup and waits up to 4 s for first coverage.
  A profiled near chunk is about 500 KB and about 330 ms of SD read.
  A mesh that is already in view is not evicted or swapped out until its
  replacement is uploaded and published. First publication needs no wait.
  Replaced, evicted and parked meshes of the main place go to an
  eight-slot retire list freed at `Zone::frameFence` after FrameBegin, so
  their buffers stay valid without a VBlank wait inside `Zone::update`
  (a battle camera cut evicting the last view's chunks cost a 67 ms frame
  per sync). Count retired bytes toward free linear memory for the next
  upload. Keep replacements charged to zone limits until the fence.
  If the list fills, defer optional work and allow one frameSync for
  urgent coverage. Free a mesh at once if neither eye used it since the
  last fence. Track both eyes independently of `drawnLast`. Profiler
  hitch lines name any frameSync in the frame (`sync <ms> x<n> at <pc>`).
  Resolve the pc with `arm-none-eabi-addr2line -f -e toontown3ds.elf`.
  Pump uncovered chunks before upgrades. During playground
  turns, delay distant near upgrades over a real far substitute until six
  updates after the last turn replan. Keep close detail and coverage live.
  On Old 3DS, give distant offscreen playground meshes in the forward
  half of a turn up to twice their size rank for cover reads. Keep the
  order of visible and close meshes and the New 3DS plan unchanged.
  While an upgrade is paused on a single-zone plan, an idle loader may
  fill one missing far mesh after the card clears. Keep the usual cover,
  linear memory and slot limits. The warm ring still waits for detail.
  Empty LODs are completion markers. A zero-byte far marker cannot release
  the loading card while a real near mesh is planned for that card chunk.
  Neither retain eviction nor the
  linear headroom loop can recover any memory by dropping one. Keep the
  marker and skip the GPU wait unless replacing a real allocation.
  The frame cap counts that shown mesh,
  not the near mesh that is still loading, so a published far stays in the cone
  while its near read is in flight. Vertex, index and texture upload are sliced
  at 64 KB inside the 10 ms pump budget. A clock that does not move during the
  copy still ends the pump after one slice, and frames at or above 50 ms log a
  hitch. Up to two on-screen signs (letter decals on `palette_2tmlc`, ranked by
  letter-batch screen density, out to twice `lodNear`) may take a near mesh.
  The denser sign is first. Each still has to fit the retain cap and 130 draws.
  Out-of-cone far textures do not count against that fit, and only the generic
  near mesh blocking that sign is demoted. Other letter chunks stay on the
  `lodNear` test. Choice-0 chunks outside the cell and `lodMust` read far first
  and keep that far on screen until the near mesh publishes, including chunks
  first planned after the card drops. Near-plan chunks and in-flight reads are
  pinned against retain eviction for about 2 s. Only visible plans refresh
  the near pin. The submitted set admits every
  near mesh before far meshes; when the 150-draw cap bites, generic far scenery
  drops before near draws or sign stand-ins. When the visible set exceeds
  either submission cap, give far cover within 48 units of the last planned
  player position priority within each far group. Keep stand-ins first,
  then screen area and the chunk ID tie-break within each distance band.
  When the set fits, preserve the original area order.
  Up to two picked signs on Old 3DS
  sample only their sign-letter textures (palette_2tmlc) one mip finer.
  Refresh resident signs when the selection changes and restore the original
  filtering for a sign that leaves the pair. Biasing the whole chunk caused
  aliasing on Toon Hall's plaza tiles. GPU upload stays near
  8 ms and at most two mesh publishes run per `Place::update`. Near upgrades stop
  at 130 draws. Before an in-cone chunk is dropped for the frame caps, earlier near chunks (not
  the cell, farthest first) step down to far: lodMust near meshes had spent Daisy Gardens' 15k
  triangles and its hedge backdrop vanished. `warmAround` fills a ring outside the cone after the cone is at its chosen LOD; a finished warm
  upload is kept, and eviction does not drop a warm hold while that preload is
  in progress. The ring
  only queues chunks that fit in the retain budget. Retain is 2 MiB geometry /
  6 MiB textures on Old 3DS and 3 / 7 MiB on New 3DS (a cone's geometry stays
  under 1 MB; the chunk-local near atlases need the texture side). Out-of-cone far
  meshes leave the plan's cap before any near upgrade. Zone chunks draw the opaque
  batches of every chunk first, then the blended ones (`Renderer::setBlendPass`),
  so a sign split across chunks keeps its letters. Zone textures may be 512 px.
  On device the guarded `tt::mem::linearFreeBytes()` check normally trims
  offscreen meshes below 12 MiB free. Visible-set far meshes behind the camera
  can use spare zone space for cover while at least 8 MiB remains free.
  Count pending reads and resident meshes together, reclassifying both on a turn.
  The allowance is 1 MiB geometry and 2 MiB textures on Old, 1 and 1 on New,
  within the 6 / 8 MiB zone limits. New can use idle ordinary retain space for
  more far reads under the 12 MiB rule. Trim protected cover last for critical
  in-view reads or below 8 MiB free. Optional trims wait for the usual GPU fence.
  Keep orbit tracing off in timing runs with `shots off`.
  `Zone::load` reads its metadata through a separate unbuffered handle. Small seeks
  through the loader's 128 KiB stdio buffer refilled a whole block each. The loader thread reads a chunk's
  vertex, index and inline-texture span in one shot (`ModelStaging::read`).
  Keep that span inside the chunk: TZ3 pool pages live in the same file
  beyond unrelated chunks. Read adjacent pages straight into staging and
  seek over gaps. The main thread uploads within the 8 ms pump budget.
  Street and playground arrival does not call `finishLoading`. `finishLoading`
  (boss / cogdo) waits for the full cone plan, not the card and not the warm ring.
  Textures are already tiled at bake time, and new bakes store absolute indices
  (TTM header flags bit 0) when the model fits in 16-bit indices.
- ✅ **All 536 building interiors** (`bake_interior.py`, `docs/design/interiors.md`),
  entered with the upstream zone formula `zone - zone%100 + 500 + block`.
- ✅ **Classic characters** (`world/cchar.*`, `docs/design/chars.md`). Mickey, Minnie,
  Goofy, Daisy, Donald, Pluto, Chip and Dale (plus costume variants) are generated by the
  AI as `DistributedCCharBase` subclasses; the class id picks the baked actor. `setWalk`
  legs replay CharWalkState's interval quirks, seeked by the server timestamp.
  - Walk graphs: `bake_char.py` writes JSON, and `char_paths_bin.py` converts it to
    `.tcp` binaries.
  - Not yet done:
    - Dale's `setFollowChip` orbit
    - `setChat` chatter
    - Donald at the wheel rides the moving `DistributedBoat` (`world/boat.*`, `docs/design/boat.md`);
      the local toon rides it too (deck collision, `setParent` 3) and the boat has bell/foghorn/creak/lap
      sounds. The shared audio preview loads one ferry sound at a time, with
      the two departure cues first. The two pier ramps (`1000_pier_*`) are drawn and walkable at
      DistributedBoat's pitch per boat state (raised with no boat)
    - Character and boat models now load on the shared background loader
      (`world/asset_loader.*`: fixed slots, thread prio 0x31, staging `Model`/`Anim` swapped in by the
      main thread; never hold `LinearGuard` around `Model::load`)
- ✅ **Facility levels** (`world/level.*`, `net/client_level.cpp`, `docs/design/levels.md`).
  - The Sellbot factory runs end to end.
  - Every mint / DA office / country-club floor is baked by the stock upstream layout
    code (`bake_facility_floors.py`, `.tlf`). The rooms merge into one floor-space
    `LevelSpec`, and each room's `.tz` is drawn with its placement.
  - Cashbot mints are tested end to end in Azahar. Stage and club entry are still open.
- ✅ **Street battles** (`world/battle.*`, `ui/battle_panel.*`): cog contact, the whole
  DistributedBattle flow, a gag picker from the inventory, placeholder movie effects, and
  going sad back to the playground.
- ✅ **Trolley and minigames** (`world/trolley.*`, `game/minigame_session.*`,
  `game/catch_logic.*`): boarding, the minigame framework, the Catching game, and the
  PurchaseManager exit. Other games are aborted (the AI pays 1–7 beans).
  `AI_MINIGAME_ID=<id> tools/server/start.sh` forces a game.
- ✅ **Fishing** (practice mode; the stock AI spawns no spots), the **Gag Shop clerk**,
  **boat riding**, **minimaps**, the **Gags tab**, a **frame profiler** (Debug tab),
  and **sounds** (doors, teleport, place music, ambience).
- ✅ **Place transitions** (`world/transition.*`, `docs/design/transitions.md`):
  - door, tunnel and teleport movies, plus death
  - tunnels run from the tunnel model's `tunnel_origin`, and doors from `.pts` door anchors
  - `requestEnter` with the real `DistributedDoor`
- ✅ **Cog bosses** (`world/boss_*`, `docs/design/bosses.md`): VP, CFO, CJ and CEO.
  - In Azahar the VP and CFO board and reach their first Cog rounds, and the VP reached
    `BattleTwo` once.
  - The pie / crane / court / golf phases are not yet seen.
- ✅ **Battle cinematics** (`world/battle_camera.*`, `world/battle_movies.*`):
  MovieCamera and every gag track.
- ✅ **Facility room games** (`world/level_games.*`, `docs/design/level_games.md`): laser fields,
  security cameras, crates, mazes, mole fields and golf greens.
- ✅ **Cogdominiums** (`world/cogdo_*`, `docs/design/cogdo.md`): field offices with the maze
  game (crane / boardroom only behind `AI_DEV_COGDO_GAME`; flying is unsupported, since
  there are no assets).
- ✅ **Name shop** (`docs/design/names.md`): Pick-A-Name, typed names, name states, deleting
  toons.
- ✅ **Interior life** (`docs/design/interior_life.md`): the HQ leaderboard, the pet shop fish,
  door leaves, knock-knock doors (real `KnockKnockDoorSphere`s from `bake_knock_doors.py`) and
  landmark interior signs.
- ✅ **Service clerks** (`docs/design/clerks.md`): pet shop, kart shop, fisherman, party planner.
- ✅ **Swimming** (`world/water.*`): Donald's Dock and Acorn Acres, with the
  DDPlayground/OZPlayground depths, the swim state, splash and sounds. `Renderer::setFog` gives
  linear PICA fog (DD white fog, underwater blue).
- ✅ **HUD**: the real laff meter (`bake_laff_meter.py`: species head in the head colour, eyes,
  teeth, frown, numbers). Jellybeans show on the Toon tab and the book's Gags page, as upstream
  has no jar on the HUD.
- ✅ **Cog attack movies** (`world/cog_attacks.*`, `docs/design/cog_attacks.md`): per-attack
  timing, props, sounds and toon reactions, seen in Azahar.
- ✅ **Kart racing** (`racing2`, `docs/design/racing.md`): stock purchase, Practice boarding and
  barriers are seen in Azahar. Lap counting on the device is being verified.
- ✅ **Multi-floor Cog buildings**: interior elevators (`DistributedElevatorInt`), countdown and
  boarding. Merged, not yet run in Azahar.
- ✅ **Toon Escape and Photo Fun** are real games (`games2`). All 16 trolley games run their
  lifecycle against the stock AI (`tools/dev/minigame_pass.sh`). A visual-fidelity pass per game is
  in progress.
- **Toontorial** (`docs/design/tutorial.md`): the protocol, scripts and baked zones are in. On the
  device the tutorial place does not load yet (under investigation).
- **Golf**: the protocol is fixed. ODE-parity ball physics is in progress on the `golf2` branch
  and is not merged.
- **Cross-play** with Toontown Mobile: the contract is in `docs/design/crossplay.md`; two-client
  tests are pending.
- Next:
  - finish the items above
  - a real hardware run

**Phase 2 — original plan.**
- M2.1: A DNA baker for the TTC playground (`toontown_central_sz.dna` + storage files)
  that assembles props, landmarks and flat buildings, then merges, atlases and grids
  them.
- M2.2: Collision. Bake floor and wall polygons from the `.bam` collision nodes and DNA
  collide nodes. Add a ground raycast, capsule-vs-wall sliding and a jump arc.
- M2.3: Toon controller with upstream speeds (`otp/otpbase/OTPGlobals.py`: forward 16, reverse
  8 units/s, rotate 80 °/s, × ToonSpeedFactor) and a third-person camera that avoids walls.
- M2.4: Skinned animation (neutral, walk, run) with blending.
- M2.5: Minimap image baked from a top-down render, plus the Map tab.
- M2.6: Audio. NDSP and the TTC music, baked to IMA-ADPCM or PCM16 and streamed from SD.

**Phase 3 — Networking.**
- M3.1: Socket thread, framing, HELLO and heartbeat. Connects to a local Open Toontown
  server.
- M3.2: Login with a token, avatar list, create a toon from fixed DNA, play the avatar.
- M3.3: District discovery, then enter zone 2000. Remote toons generate from
  `ENTER_OBJECT_REQUIRED_OTHER` (DNA → baked parts) and leave on `OBJECT_LEAVING`.
- M3.4: Send `setSmPosHpr`/`setSmStop`/`setAnimState`. Apply remote smoothing (buffered
  interpolation about 200 ms behind the timestamp).
- M3.5: Robustness. Handle disconnect/EJECT with a reconnect UI and backoff. Survive
  HOME/sleep. Cap the number of visible remote toons (8, nearest first). Report
  bandwidth.

**Later:** more zones, street visgroup streaming, the tutorial path, SpeedChat,
combat/gags, shops, tasks, pets, the full name shop, and stereo polish.

## 7. Explicitly NOT in early phases (0–3)

- Panda3D, Python, any embedded interpreter, a runtime DNA/BAM/DC parser.
- Battles, cogs, gags, toon-up, the inventory system, quests/ToonTasks, NPC
  interaction, shops, the catalog, estates, pets, fishing, gardening, racing, golf,
  minigames, trolley, parties, cog HQs, boss battles, friends lists, whispers, typed
  chat, the name shop (toons keep the server default name).
- The tutorial is the default for a new Toon (docs/design/tutorial.md); `skip` in autotest_fe keeps
  the old skip path for regressions.
- Street zones (2100 and others), interiors, doors, tunnels between zones. Only the TTC
  playground (2000) is in scope.
- Particles (`.ptf`), dynamic shadows (a blob shadow quad is fine), the full lighting
  model.
- Music beyond one looped track. SFX other than footsteps and jump.
- Stereoscopic 3D beyond the opt-in toggle.
- Online play against public servers. Development targets a local server you run.

## 8. Asset pipeline (offline)

```
ref/resources/*.bam ─┐
ref/resources/*.dna ─┼─► tools/pipeline (Python 3.12 + panda3d 1.10.15)
ref/resources/*.jpg ─┘      ├─ dna.py        DNA text parser + storage resolver   [P2]
                            ├─ assemble.py   DNA → Panda scene graph (flat buildings etc.) [P2]
                            ├─ bake_model.py flatten, merge, quantize, collision extract [P1]
                            ├─ textures.py   resize, atlas, ETC1/ETC1A4/RGBA4/L8, tile  [P1]
                            ├─ anim.py       joint tracks → baked palettes             [P2]
                            └─ audio.py      ogg → IMA-ADPCM / PCM16 (bcwav-like)      [P2]
                                    │
                                    ▼
                      sdmc-out/3ds/toontown3ds/data/{zones,toons,audio}/*.tz|.tt|.ta
                      romfs/baked/ (boot set)
```

- **Python rule.** Run Python with `-I`. Use only stock wheels. Every tool is
  deterministic (same input gives byte-identical output) and prints a budget report.
- **Budgets fail the bake.** The baker fails if a zone exceeds its sub-budget, and
  `tools/pipeline/inspect_bam.py` gives quick stats.
- **Formats are versioned.** Every format starts with a magic and a version. The runtime
  refuses mismatches with a clear on-screen error, never a crash.

### Pipeline tools (Phase 1)

| Tool | Purpose |
|---|---|
| `tools/pipeline/bake_model.py` | static `.bam` → `.ttm` |
| `tools/pipeline/bake_toon.py` | head/torso/legs actors posed at one frame → `.ttm`, with tint slots |
| `tools/pipeline/preview_ttm.py` | decodes a `.ttm`, including untiling, and renders it with Panda offscreen. Use it to check every format change **before** touching the 3DS loader |
| `tools/pipeline/ttm.py` | format spec and writer; the C++ mirror is `source/render/model.cpp` |
| `tools/pipeline/bake_zone.py` | DNA zone → `.ttm` (`dna.py` parser + storage, `assemble.py` placement rules) |
| `tools/pipeline/bake_collision.py` | `.bam`/DNA → `.ttc` collision (spec in `collide.py`) |
| `tools/pipeline/bake_toon.py` | toon parts and anims (`.ttm` + `.tta`, spec in `tta.py`), clothing `.ttx`; SD set in `sdmc-out/` |
| `tools/pipeline/bake_audio.py` | `.ogg` → `.tsnd` (DSP-ADPCM / PCM16; spec in `audio_tsnd.py`) |
| `tools/pipeline/bake_level.py`, `bake_level_props.py` | facility levels (factory, mint / stage / country-club rooms) → `.tz` + `.tlv` (spec in `tlv.py`), and their moving props |
| `tools/pipeline/bake_facility_floors.py` | every mint / DA office / country-club floor, assembled by the stock upstream layout code → `.tlf` (`docs/design/levels.md`) |
| `tools/dcgen/dcgen.py` | DC → `source/net/dc_generated.h` (IDs, hash, field descriptors) |
| `tools/gen_speedchat.py`, `tools/gen_toon_tables.py` | generated SpeedChat and ToonDNA tables |
| `tools/server/` | local Open Toontown server (`setup.sh` on macOS, `setup_linux.sh` on Linux x86_64, `start.sh`, `stop.sh`, `smoke_test.py` bot) |
| `tools/pipeline/ttm_pool.py` | one shared `textures.ttp` per model directory (interiors), TTM v2; `tz.py <files>` repacks `.tz` to v3 |
| `tools/dev/azahar_test.sh` | unattended Old 3DS emulator pass (restores the user's Azahar config) |
| `tools/dev/make_sd_package.sh` | assembles `dist/sd/` (3DSX + SD data set + placeholder `server.txt`) for the SD card; rsync, no network |
| `tools/pipeline/bake_sky.py` | the hood skies (TT_sky + its two cloud groups, BR_sky, MM_sky, DL_sky, cog_sky) → `romfs/baked/sky/*.ttm` |
| `tools/pipeline/bake_cog_exterior.py` | the street look of a Cog-owned building: suit landmarks, suit walls / door, cab icons (`data/cogbldg`), cogdo walls for field offices, per street `<zone>.tsb` hide boxes + Cog flats and `<zone>_cogsign.ttm` signs (Cog building and field office) (`docs/design/cogbuildings.md`) |
| `tools/pipeline/bake_hq_elevators.py` | the Cog HQ elevators upstream loads at run time (factory, mint / DA office with their sign text, VP / CFO / CJ / CEO lobby elevators) → `data/cogbldg/hqelev_*` + per zone `<zone>.thq` / `<zone>_hqsign.ttm`; drawn while the server's elevator exists (`docs/design/cogbuildings.md`) |
| `tools/pipeline/bake_waterfall.py` | Acorn Acres' waterfall (an Actor OZSafeZoneLoader adds at run time) → `data/zones/6000_waterfall.ttm`; `world/waterfall.*` scrolls its texture through the world shader's `uvShift` (`Renderer::setUvShift`) at the anim's 0.42 v per second |
| `tools/pipeline/bake_moving_props.py` | called by `bake_street.py`: pulls the playground movers out of the static zone into their own `.ttm` (trolley cars, Donald's Dock piers, Goofy Speedway's GS_blimp, which `world/gs_blimp.*` flies on GSPlayground's 360 s circle). Goofy Speedway's three leader boards get the AI's cycling `setDisplay` text from `world/gs_leaderboard.*` (projected 2D text, like the HQ interior board), and the twelve race tunnel signs get DistributedRacePad's track / race type / deposit / qualify / countdown text there too (`tools/gen_gs_tunnel_signs.py` -> `source/world/gs_tunnel_signs.h`) |
| `tools/pipeline/bake_race_town.py` | City Circuit / Blizzard Boulevard towns (DistributedRace.loadUrbanTrack's DNA) → ignored SD `data/racing/town_<A|B>_<n>.ttm` + `.trt` index; `world/race_town.*` streams showBuildings' window around the kart; `bake_racing.py` writes each urban track's polySurface8 skyline as `<track>_bg.ttm` (`docs/design/racing.md`) |
| `tools/pipeline/bake_cashbot_train.py` | Cashbot HQ's freight trains (safezone/Train.py: the locomotive and three car types, each on its own `street_atlas.build_local` pages) → `data/zones/12000_train_*.ttm`; `world/cashbot_trains.*` replays each track's runs from the network clock (`random.seed(track + run)` through `world/py_random.h`), squishes the Toon a train meets (`squish(10)`, ownsend) and pushes it off the track |
| `tools/pipeline/bake_br_snow.py` | The Brrrgh's falling snow (BRSafeZoneLoader starts snowdisk.ptf on the camera in the playground) → `data/zones/3000_snow.ttm`, one 64 x 64 x 30 tile of snowflake_particle cards at the emitter's live density (sized and faded as random moments of their 4.5 s life); `world/br_snow.*` draws 2 x 2 world-anchored tiles around the camera, scrolling down at the mean fall speed |
| `tools/pipeline/anim_props.py` | called by `bake_street.py`: DNA animated props as the stock client runs them with no holiday. Interactive props (street hydrants / mailboxes / trash cans) stay static but are posed at their hood's `idle0` frame 0 (InteractiveAnimatedProp.enter), not the bind pose. `animated_prop_generic_*` props (they loop), the TTC Toon HQ periscope / telescope (frame-range tracks), each playground pet shop's window fish (PetShopFishAnimatedProp loops `swim`) and Dreamland's SleepingHydrantAnimatedProp (its Sz bob baked as a 2 pi s loop) leave the chunks (collision kept): `data/animprops/<stem>.ttm` + `.tta` (12 fps, long clips down to 4 fps under 800 KB) and `zones/<zone>.tap`; `world/anim_props.*` draws the nearest in-view ones (10 / 6,000 triangles at most) with `drawMorph`. Fixed-camera autotest steps (`view:` / `pose:`) call `holdTime(0)` so Old and New grabs share one frame; the phase otherwise follows the 3DS system tick, which drifts from the step's log clock |
| `tools/pipeline/runtime_props.py` | called by `bake_street.py`: playground props and collision a distributed object adds at run time (Acorn Acres' DistributedPicnicTable game tables at the DNA `game_table_<n>` spots, and the seat / tablecloth spheres of those and the picnic tables) |
| `tools/pipeline/bake_dg_flower.py` | Daisy Gardens' big flower (DistributedDGFlower loads DG_flower-mod at run time) → `data/zones/5000_flower.ttm`; `world/dg_flower.*` spins it, raises it to the AI's `setHeight` and sends `avatarEnter` / `avatarExit` from its trigger sphere |
| `tools/pipeline/bake_butterfly.py`, `tools/gen_butterfly_points.py` | the TTC / DG butterflies (DistributedButterfly): six wing-set models with flutter / land tracks → `data/butterfly/`, and ButterflyGlobals' points → `source/world/butterfly_points.h` (`docs/design/butterflies.md`) |
| `tools/pipeline/bake_suit_paths.py` | street DNA → `.tsp` suit point/edge graph (spec in the file; cogs walk it, `source/world/suit_path.*`) |
| `tools/pipeline/bake_suit_placeholder.py` | the `romfs/baked/suit_placeholder.ttm` stand-in cog box |
| `tools/pipeline/bake_timer_clock.py`, `bake_fishing_gui.py`, `bake_book_tabs.py`, `bake_purchase_gui.py`, `bake_pick_a_toon.py`, `bake_mat_gui.py` (shared `ui_atlas.py`) | ToontownTimer's alarm clock, fishingGui's cast interface, the Shtiker Book page tab icons, the purchase screens' sign plank and bean jar, AvatarChooser's background, squares and trashcan, and Make-A-Toon's round, gender and shuffle buttons → RomFS `.ttm` atlases plus generated `source/ui/*_atlas.h` geometry |
| `tools/pipeline/bake_fish_photos.py` | FishPhoto's picture of each fish genus (FishFileDict's actor, lens and placement, the clip frame where it arrives near full size) plus the jellybean jar, old boot and quest package → `romfs/baked/fish_photos.ttm` + `source/ui/fish_photo_atlas.h`; the HUD draws FishPanel / itemGui over the world after a catch (`ui/fish_photo.*`) |
| `tools/pipeline/bake_fish_trophies.py`, `bake_fishing_ripples.py` | FishPage's seven FishingTrophy statues / bowls → `romfs/baked/fish_trophies.ttm` + `source/ui/fish_trophy_atlas.h` (the album's trophy row); the bob's Ripples flipbook → SD `data/fishing/ripples.ttm` |
| `tools/pipeline/bake_quest_poster.py` | QuestPoster's art (stickerbook_gui questCard / questPictureFrame, the trolley, package, building and cog icons) → `romfs/baked/quest_poster.ttm` + `source/ui/quest_poster_atlas.h`, and each quest NPC's species and head colour from NPCToons DNA → `source/ui/quest_npc_heads.h` (drawn with the laff-meter heads) |
| `tools/pipeline/bake_loading_screen.py` | ToontownLoadingScreen's art: progress-background's radial `bg` as a 3D quad (`loading_bg.ttm`, drawn behind the front-end Toon) and toon_council's scroll for the TOON TIP (`loading_gui.ttm` + `source/ui/loading_atlas.h`); tips in `source/game/loading_tips.h` |
| `tools/pipeline/bake_mat_room.py` | Make-A-Toon's room (`tt_m_ara_mat_room`): floor / background / spotlight plus each shop's walls and props → pooled `romfs/baked/mat_room/` (TTM v2 + `textures.ttp`), and the roomDrop / roomSquish / propSquish joint tracks → `source/ui/mat_room_tracks.h`; drawn behind the Toon with MakeAToon's camera |
| `tools/fidelity/` | the Old vs New 3DS gate (`run_gate.sh` -> `views_run.sh` + `az_grab_wrapper.sh` + `view_grabs.py` in Azahar, scored by `compare_views.py`, from Codex af25ec7 with the QA-20261119-19 ruling of 2026-11-20 and QA-20261119-74: near detail (`near_views.detail`, stock and 3DS both scored without the toon / nametag column x 165-245) must reach 1.3x the stock render and 1.0x r11 (491 / 167 / 281 masked); for ttc_near / dd_near only, the gag shop awning cell x 280-320 y 0-40 is also masked for the r11 floor (375 / 212) and (b), never for 1.3x stock (QA-20261119-168), and against sharpening halos (QA-20261119-84) 3 px off-edge detail >= 1.0x stock, sigma 1.5 high-pass amplitude <= 1.2x stock and mean edge overshoot <= 1.5x stock (`near_views.py`, all four printed per near view); the stock counts only with the `stock_meta.json` that `stock_detail.py` writes, whose lens and poses must equal main.cpp `kViewFovYDeg` / `kViews`, whose PNG hashes must match, and whose TT_RESOURCES commit (rechecked with git), render-script hash and PNG bytes must equal `compare_views.STOCK_PIN` (the render is byte-deterministic); the Old >= 0.9x New draw check is waived only for street_near, only for byte-identical frames and only with `--plan` naming the chunks Old keeps far; each column prints PASS or FAIL; the three `_near` `view:` steps pin the 55 degree lens their r11 detail baseline was shot with (the others keep the game lens their sky boxes were set on), and `Zone::setCamera` takes that lens for its cone), `poses_run.sh` (autotest `pose:` shots from a `poses/*.txt` list), `stock_detail.py` (near-view texture detail of the stock assets at the game camera), and the offline facility / boss sweeps (`levelsweep.py`, `bosssweep.py`: stock scene vs bake, `sweep-manifest.json` with per-frame void / black / white / flat checks from `sweep_check.py`, exit 1 on a failing frame; `sweep_check.py <manifest>` re-scores every frame from the sheet PNGs) |
| `tools/zone_test/view_plan.cpp` | host dump of what Old and New 3DS plan and draw at each autotest `view:` camera (one view, or several walked in order on one zone) |
| `tools/pipeline/bake_golf_physics.py` | golf BAM collision nodes → versioned `.gph` meshes (grass, slick, cup, hard) |
| `tools/gen_suit_tables.py` | upstream cog tables → `source/world/suit_tables.h` |
| `tools/shop_test/` | gag shop rules and inventory blob vs the real upstream `InventoryBase` (`docs/design/shop.md`) |
| Host tests | `tools/suit_test/` (suit paths vs the real libtoontown), `tools/nettest/`, `tools/collision_test/`, `tools/toon_dna_test/`, `tools/padnav_test/` (focus model and panel focus tables), `source/ui/test/` |

## 9. Verification rules

- Every meaningful change is tested in **Azahar in Old 3DS mode**. It is installed at
  `/Applications/Azahar.app`; logs go to `~/Library/Application Support/Azahar/log`.
- When possible, test on real hardware too. Azahar's GPU timing is **not**
  representative; only hardware numbers count for the frame budget.
- **Log every test** in `docs/test-log.md` with:
  - the date and build
  - Old or New 3DS, and emulator or hardware
  - fps
  - heap, linear and VRAM usage
  - any issues
- Never claim a feature works without a test-log entry.
- `make` must build with zero warnings in `source/` (third-party excluded).

## 10. Conventions

- **C++17.** No exceptions, no RTTI, no iostreams, and no STL containers that allocate
  in per-frame paths. Use fixed pools and arenas, all in `namespace tt`. 4-space indent.
- Files are named `snake_case`. Types are `PascalCase`, functions `camelCase`,
  constants `kName`.
- **Licensing.** `ref/` holds pinned submodules: never vendor their files into the
  tree. Baked Disney assets may be committed under `romfs/baked/` (the owner's
  decision, 2026-10-23). They stay outside the MIT license; keep
  `THIRD_PARTY_NOTICES.md` current when adding upstream-derived code or data.
- Keep this file current. A decision that is not written here does not exist.

## 11. Later-feature boss work (2026-10-24)

The Sellbot VP has a native `world/boss_battle.*` place controller, reached through
one grouped main-loop hook. It follows AI phases, uses the public Battle API for
both Cog rounds, then runs bounded local pie/gear pools. New boss senders are
clsend-only and guarded by membership/phase; BattleFinal reserve barriers belong
to their battle object. The DC hash is still 547155168. Disconnects during the VP
reconnect to static SellbotLobby, not the abandoned dynamic office.

`tools/pipeline/bake_boss.py` writes the ignored SD `data/boss/` set: four morph
parts, 96 clips, arena/elevator, separate cage/ramps/collision, pie/gear props,
lobby anchor and rescued-NPC DNA. TTA/TTM keep their existing versions; new BPA1,
BSC1 and BND1 metadata are versioned. Stable float64 weighted skinning avoids
Panda's cross-process accumulation noise. The shared loader keeps one active
four-part clip set and at most one pending set, publishing after the GPU fence.
Geometry plus the largest clip pair is 5,409,224 bytes; textures are 364,000 bytes.

This is host/build-verified work, **not Azahar- or hardware-verified**. CEO remains an implementation plan; CFO and CJ are covered in sections 12–13. Full
contract, supported visual simplifications, asset manifest and mandatory Azahar
checks are in `docs/design/bosses.md` and `docs/design/boss_assets.json`.


## 12. Cashbot CFO runtime (2026-10-24)

BossBattle also owns Cashbot CFO encounters, using its existing main-loop hook.
`net/client_cfo.cpp` / `cfo_state.cpp` decode independent CFO crane/safe/goon/
treasure objects into fixed pools (4/9/16/32), with transactional publication and
clsend-only, phase/member/owner-guarded senders. `world/cfo_logic.*` and
`cfo_mechanics.*` implement bounded crane physics, goons, physical throws,
helmet ownership, gear attacks, the ending and explicit Resistance reward
confirmation. The Cog round reuses public Battle movies/camera. Reconnect goes
to static CashbotLobby 12100; successful return goes to CashbotHQ 12000.

`bake_boss.py --cfo` shares deterministic BossCog extraction with VP, adds native
CFO models/clips and reuses the unchanged level/props goon bakes. Both vaults are
resident together because measured geometry fits the budget. Models and active/
pending clips plus the goon reserve are admitted below 6 MiB, textures below
8 MiB. Goons have a 1.5 MiB aggregate clip cap; CFO four-part clip cap is 2,004,480
bytes. Missing/corrupt assets show an error with B return. No protected level,
Toon-cache/avatar, battle-camera/movie, game or book code was changed.

This work is host/build verified only. No Azahar or live CFO victory is claimed.
Exact asset budgets, controls, simplifications, CJ/CEO field contracts and the
mandatory Azahar checks are in docs/design/bosses.md and cfo_assets.json.


## 13. Lawbot CJ runtime (2026-10-24)

BossBattle's existing frame hook dispatches Lawbot encounters to `CjBattle`.
Its lobby anchor is cached once at zone entry. A targeted CJ elevator destination
remains valid when the AI clears its seat in the same TCP turn. The independent
VP/CFO `BossBattle::board` implementation is unchanged. CJ child pools are bounded
8/12/8/10 (cannons/chairs/gavels/lawyers); incoming snapshots publish transactionally.
The real jury round uses guarded, owner-only ballistic shots and waits for the
AI's LOAD before firing again. Defense evidence sends hitBoss(1), never the
unused DC-only pan methods or client healBoss. Scale damage/weight, prosecution
healing, bonus, summon inventory and promotions remain server-owned.

`bake_boss.py --cj` adds 16 models, 96 clips and CJS1/BPA1/BND1 metadata under
ignored SD data/boss. Existing VP/CFO output hashes are unchanged. CJ model
geometry plus the largest active/pending clip pair is 3,411,950 bytes; runtime
reserves 3,592,110 bytes, textures 785,664 bytes. Collision uses 48,440 heap bytes.
No protected level/game/toon/battle-camera/movie or main transition files changed.

This is host/build verified only: no Azahar, live CJ victory or hardware frame
budget is claimed. Exact simplifications, controls, CEO field plan and required
Azahar checks are in docs/design/bosses.md; complete hashes in cj_assets.json.

## 14. Cogdominium runtime (2026-10-25)

`CogdoRuntime` owns a frame while our toon belongs to DistributedCogdoInterior.
Its marked main/client/building hooks preserve existing facility and boss paths.
The pinned stock server chooses one maze and then an executive-suite battle;
all departments use the Mover & Shaker shell. Flying is unsupported (no shipped
level models); crane and boardroom are opt-in forced prototypes only. Barrels
have incoming-state support, but this AI revision does not naturally route to
BarrelRoomIntro. Never invent a successful gate, floor, laff or SOS award.

The worktree-local Cogdo baker uses stock fast-simplification==0.2.0 (installed
outside the linked .venv), architectural-face preservation, ETC1 with three
workers, and independent-process hash verification. The self-contained SD kit
is committed explicitly under sdmc-out/3ds/toontown3ds/data/cogdo; that exception
includes only the Cogdo kit, not other generated SD data. The runtime validates
CGM1/CGW1/CGP1/BND1 metadata and streams one model group at a time. Maze geometry
is 350,748 bytes, textures 739,136 bytes. Six nearest render Cogs share the
existing actor pool; all 64 possible simulations and 256 memo slots are bounded.

`tools/cogdo_test/run.sh` checks Panda field/truncation vectors, the real Client,
seeded cells/spawns, exact walking and boss-drop RNG, cooler indexing, navigation,
crane bounds, collision and budgets. Make and host tests are verified only;
Azahar, live victory, multiplayer timing and hardware budgets remain mandatory
main-agent checks in docs/design/cogdo.md. No protected level/boss/toon/battle
camera/movie/transition files were edited.

### Service clerks (clerks branch, 2026-10-25)

- `docs/design/clerks.md` specifies pet/kart/fisherman/party sessions. Native panels
  use bounded ordered movies, AI deadlines and authoritative owner resends. SELL
  NOFISH=3/TROPHY=4 must not be confused with PARTY modes. No local grants.
- This pinned PetManagerAI sends empty offers and lacks create/delete methods;
  party canBuyParties is false; fishManager is absent from the AI repository.
  Native exposes these limitations without inventing services. Host fixtures for
  positive sales/adoption are explicitly separate from stock-server behavior.
- Kart previews compose seven or fewer original LOD1 components through the shared
  loader after the GPU fence, bounded to 512 KiB geometry / 1 MiB textures. The
  generated SD preview kit at `sdmc-out/3ds/toontown3ds/data/clerks/karts/` may be
  committed as the owner's requested completed asset delivery, like the Cogdo kit;
  its Disney-derived contents remain outside MIT. Install it at the same SD path.
- Pet seed generation is CPython Random/PetUtil compatible, validated independently
  across all six hoods. Existing estate Doodle geometry gains authoritative palette
  tint; variant Doodle geometry is outside this change.
- Host verification and offscreen decoded-asset checks are recorded in test-log.
  No emulator/hardware claim is made: this task explicitly prohibited Azahar.

### Performance profiling and bounded streaming (perf, 2026-10-25)

Every frame owner separates update/draw/load publication/UI/GPU wait/audio; tails
are `other`. Screenshot I/O is `shot`; autotest `shots off` disables dumps without
changing inputs/timings. Frames >=100 ms log a hitch immediately. Compare corrected
profiler baselines: former early-owner busy included wait and capture I/O could
inflate dplace. Stats count actual uniform/texture/VBO API calls.

Renderer state reuse preserves ordered draws and invalidates at shader/morph and
world/2D boundaries. Fixed exact text keys retain original C2D glyph buffers.
Facility draw data depends on immutable spec revision; dynamic gameplay stays live.
Model/anim batches use the shared loader's existing 24 slots, <=4 active per batch,
and publish/replace/free GPU data only at the completed-frame fence. Facility entry
holds the entrance with a loading indicator until initial chunks/props complete;
later PVS streaming does not freeze movement. Do not add an IO-thread allocation
or LinearGuard around file reads. Native timings/resident peaks remain unmeasured;
see docs/design/performance.md for host evidence, fixed costs and required Azahar
A/B checks. This task prohibited emulator execution.

### Toontorial protocol and assets (tutorial, 2026-10-26)

New avatars take the Toontorial by default, as upstream NameShop: the first Toon goes straight
in, later Toons get Enter / Skip (B goes back, never skips). TutorialManager's runtime-allocated zones are never baked by id: `world/tutorial_zones.h`
maps them to canonical 20000/20001/20501/20502 assets at the client boundary and translates
destinations back before Astron location updates. `tools/gen_quest_scripts.py` emits the five
stock tutorial QuestScripts and rejects unrecognised source data. `tools/tutorial_test/run.sh`
checks the generated scripts, tutorial sender signatures/clsend keywords, and zone mapping.
See `docs/design/tutorial.md` for bake commands, command presentation and the required
emulator verification; host/build checks do not establish a live tutorial play-through.

### Goofy Speedway racing runtime (racing2, 2026-10-25)

- `docs/design/racing.md` records the stock purchase, boarding, barrier, physics,
  lap, KartDNA, gag, results and return contracts. All ownership, tickets and
  results remain authoritative. Solo Practice is allowed by the pinned AI.
- `tools/racing_test/run.sh` checks the actual upstream control/pie methods with
  Panda physics, native lap/grid behavior, all outgoing DC packings and original
  track collision. No emulator/hardware result is implied by those host tests.
- TRC1 stores the original 4,000-point forward/reverse curve, unsorted original
  start locators, gag positions and exact floor tags. Never substitute pad collision
  for track collision or invent a midpoint checkpoint that upstream does not enforce.
- Four bounded KartDNA instances reuse the clerk component loader, with all three
  original LODs and generated seat/wheel anchors. Models publish at the shared
  frame fence. Hard asset/ToonCache budgets remain in effect.
- The requested completed racing asset delivery is committed explicitly under
  `sdmc-out/3ds/toontown3ds/data/racing/`, following the Cogdo/clerk SD kit precedent.
  Those 638 Disney-derived binaries are excluded from MIT; see
  `THIRD_PARTY_NOTICES.md` and the per-file racing_assets.json SHA-256 manifest.
- Full-frame Old 3DS 30 FPS, stereo, memory high-water marks and live stock-server
  payout are pending the main agent's Azahar/hardware pass. Rigid wheels, the
  unavailable-in-the-51-clip-catalog feedPet flourish and presentation/audio gaps
  are listed explicitly in racing.md; do not claim complete visual parity.

### Optional platform badges

Use `badges=1` in server.txt only with TTPlatformManager at 4721.
The default client sends no badge traffic. The optional `platform=`
override sets the reported platform for testing. Keep the stock
CLIENT_HELLO hash 547155168. Run `PY=.venv/bin/python bash tools/platform_test/run.sh`.
Request a peer again when they reappear. Drop their badge on departure
and ignore pushes while absent or waiting to send a fresh request.

### Optional Groups page

The tenth book page uses TTGroupsManager at 4722. Enable with
`groups=1` only on a server with that manager. The wire requires
otp.dc, toon.dc, platform.dc and groups.dc in that order even if badges
are off in the client. Run `bash tools/groups_test/run.sh` for the DC,
wire, layout and host checks. See docs/design/groups.md.

### Account pairing

`net/device_pairing.h` is a dormant account flow. Keep it separate from the
stock development login, saved settings, logs, screenshots and reconnect path.
Require verified account and game transports before any device integration.
See `docs/design/device_pairing.md` and `bash tools/device_pairing_test/run.sh`.


### Street replacements and stereo, December 14

The network controls ownership, boarding and rewards. Keep exterior presentation
in `CogBuildings::pumpAssets` after the frame fence. The fixed 38 paths cover
all departments and walls, with four in flight. Publish a new facade only after
the batch settles. Reuse the old facade across a live department change.
A missing wall must retain the original building. Clear the batch before
unloading its destination models. Check all these cases with
`tools/perf_test/loopy.py` using separate `--occupied`, `--turnover` and
`--packed` runs. The last route tests all 49 takeable Toon blocks across
two streets. The masks must cover up to the full network slot count.

The tilted world projection uses `render/stereo.h` for a maximum full-slider
separation of 12 logical pixels, independent of the camera lens. Keep the
same near plane and project the name and speech text using the corresponding
eye row. Check both eye captures and include the zero-slider case.

Street hide masks combine the individual masks of all occupied blocks.
A keep box excludes geometry from its own block only. Swapping network
slot order must leave the same near and far indices. Check both orders
and restoration with tools/perf_test/hidden_replay.sh.

Use one frame timestamp for both eyes of Cog elevators. Normal doors
take two seconds in each direction with Panda easeOut. Use the baked
durations for HQ doors. Keep the entrance open during battle and close
it at Resting. Both interior panels show the existing floors, with only
the current one lit. Keep network acknowledgements independent.

Street cab lamps use DistributedElevatorExt.setFloor (zero based, -1
clears the panel). In an interior the two ID arrays in setSuits are
active Cogs and reserves. A reserve entering the active list during
Battle opens the exit doors. Stock sends no ReservesJoining state in
that sequence. On the next Battle, hold two seconds before closing.
Keep the visual interval independent of boarding and acknowledgements.
Replay this path with tools/perf_test/cog_elevator.cpp.

Draw Cog street facades before the place in each eye
(`CogBuildings::drawFacades`). Blended street cards test depth without
writing it, so a facade drawn after them covers the cards in front of it.
HQ elevators and golf karts stay after the place. The TSB bake puts
overlapping flats and their doors in one plane. `separateFlats` moves each
wall and door out in 0.04 steps once per street load. The elevator art does
the same with its floor lights, department icon and kick plates:
`render/cog_decals.h` lifts them 0.03 at load. Prefer a real offset to a
depth bias for these, since a bias shows an icon through a far cab's doors.

Keep the three Cog floor rooms resident for the visit, about 220 KB. Load
the next floor's room during the current one, and draw a floor complete
or not at all. Never call `unload`, `load` or `linearFreeBytes` while
holding a `LinearGuard`: the lock is not recursive.
`tools/perf_test/cog_scene/run.sh` checks the main-loop order, every
guard scope and the rasterized pictures of a street and its floors. Set
TT_DATA to include all 17 shipped streets.

Resolve one street facade per TSB block before publishing either eye.
Prefer the newest server tick (`stateTick`, not local milliseconds) and
use the larger object ID for exact ties. Admit boarding, clocks and open
cab doors only through `CogBuildings::cabSlot`, so a replaced building or
one whose facade is loading or missing has no cab. Keep the suit exterior with closed doors during waitForVictors.
For static meshes, change the facade at the stock handoff. On takeover
this is 6.8 seconds after the drop starts for both regular Cog buildings
and Field Offices. Queue the replacement during the drop. A Field Office
returning to the same shell after victory does not drop again. On victory it is after the
two-second opening, the one-second run if a victor is present, and four
seconds of the transformation. Use the same timing for the Toon door.

Each interior ride uses each rider's original setToons slot on elevator-in.
Preserve empty slots. Place remote riders before their animation update
using the one-frame pose override. Release them on leaving Elevator.
The camera faces the cab from local (0,14,4), with the four-second
ElevatorUtils height interval. Do not consume a spawn in the waiting
state or carry an outbound seat onto the next floor. The old place's
sky, fog and outdoor movers stay off during the ride. Exercise the
floor sequence with the cog_room replay in hidden_replay.sh.

In a minigame place externally driven participants once before the
first eye's selection. `placeExternal` publishes the drawn pose, so call it
after `RemoteToons::update` and never from the eye loop. Use the same selected Toons and floor contacts
in both eyes. Submit remote Toons and Cogs only in the common actor
passes. Keep the purchase stage's suppression of Toon names and shadows.

Keep healing and damage numbers at the clip depth of their world
anchors in both eyes. Use foreground priority only for the label
ordering. Screen-space HUD elements still have zero disparity.

During a dynamic Cog floor the street remains resident. Freeze the
map arrow at the last exterior position on the same street branch.
Without a matching outside sample hide the arrow. Keep interior rider
coordinates off the street map and resume tracking on return.
