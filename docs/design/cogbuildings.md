# Cog buildings

This client treats a Cog building as a server-owned state machine layered over the
street's existing DNA.  The wire declarations are in
`ref/open-toontown/etc/toon.dc:1597-1634` and the generated ids are emitted in
`source/net/dc_generated.h:1014-1162`.

## Building takeover

`DistributedBuilding` sends `setBlock(uint16,uint32)`, `setSuitData(int8,int8,int8)`,
`setVictorList(uint32[])`, and `setState(string,int16)` (`toon`, `suit`,
`becomingSuit`, or `becomingToon`).  The client retains the block, department/level
data, victor ids, and the timestamp in `net::CogBuilding` (`track` is `ord(dept)`).

## Street look in `suit` state

Upstream `setToSuit` stashes every `tb<block>:` node (the Toon landmark and the block's
flats, doors and signs included). libtoontown (`dnaBuildings.cxx`) has already built the
Cog version: per Toon flat an `sb<block>:` node with a random `suit_wall` scaled to the
flat's width and wall height plus `suit_door` when the flat had a door, and an `sb` origin
at the landmark's `suit_building_origin`. `setupSuitBuilding` puts
`suit_landmark_<dept><level>` there (one model per department), hangs `suit_sign` with
"<title>, Inc.\n<department>" in the suit font on `sign_origin`, and `loadElevator` puts
the phase_4 elevator (department icon on the cab, one light per floor) on the
landmark's `*_door_origin`.

`tools/pipeline/bake_cog_exterior.py` bakes the shared pieces to `data/cogbldg`
(`suit_landmark_{c,l,m,s}.ttm`, `suit_wall_{0..9}.ttm`, `suit_door.ttm`,
`cog_icon_{c,l,m,s}.ttm`, `cogdo_wall_{0..9}.ttm`, `suit_exterior.bin` TCX1 anchors) and
per street `data/zones/<zone>.tsb` (TSB1 version 2: per takeable block the suit origin, the Cog flats and
hide / keep boxes) plus `<zone>_cogsign.ttm` (every block's sign for each department and its field office sign).

The assembler records the NodePath of each DNA flat by node identity. Repeated
names in a block make Panda search order ambiguous. Loopy Lane block 4 had
a 20-unit wall where the DNA called for 10 and left a gap at the next join.
For existing TSB2 files the loader checks the street, flat count and checksum
of each block ID, row count and flat records in file order. It verifies
every block has a complete permutation before moving any rows. It keeps
each DNA entry's width, height, wall and door while recovering the placement.
The table uses one byte per flat. Regenerate it with
`python3 -I tools/pipeline/legacy_cog_flats.py OLD/zones NEW/zones` after
running `bake_cog_exterior.py --zone streets` into NEW. Keep the old files
as inputs. Corrected and unknown arrays pass through unchanged.

The renderer draws both sides of the replacement wall cards and landmark
shells. The camera can see their backs around street corners. Each eye
still tests placed bounds independently. Before masking the street the
renderer checks both frusta and prepares a single ordered list of runs for
each batch crossing the near plane. Inside triangles use the original
indices. Only crossings that survive side and far rejection need vertices
in the shared 64 KiB ring. A 64-bit cross product rejects each collapsed
triangle after rounding, including either half of a clipped quad. Signs
and elevator decals retain facing tests.

The street mesh is baked flat. The Zone hook tests each original Toon
triangle against the hide boxes, excluding the base and keep boxes around
props and neighboring buildings. Near meshes use all three corners and far
meshes use the centroid. On the first hit, Model::setHidden saves the
chunk's indices and batch counts on the heap (two bytes per index and four
per batch). It packs surviving triangles in their original order, skips
empty draws and restores the saved data before applying a new mask.
The revision changes only after success. If a backup allocation fails or
the renderer runs out of vertices or run records, the zone restores every
eligible chunk and draws the original street for both eyes. The next frame
can retry the same ownership revision. Replacement models never pass
through this hook.

Door exits of a Cog-owned block are ignored,
and boarding uses the elevator. The Toon block's collision stays (the Cog landmark covers
it). `tools/cog_preview.py` (agent tooling) compares the bake with a stock-style render.

## Street look of a field office (`cogdo` state)

`setToCogdo` stashes the same `tb<block>:` nodes and shows the `cb<block>:` flats that
libtoontown built next to the `sb` ones (`setup_cogdo_flat_building`: a random `cogdo_wall`
from `tt_m_ara_cbe_walls` per Toon flat, plus `suit_door`). `setupCogdo` puts
`tt_m_ara_cbe_fieldOfficeMoverShaker` (every department) 15.463 along the `sb` origin, hangs
`field_office_sign` reading "<title> Field Office" (or "COG Field Office") on its
`sign_origin`, and `loadElevator(cogdo=True)` puts `tt_m_ara_csa_elevatorB` on its door. The
whole building, flats and sign included, is colour scaled 0.6. The field office with its
elevator is `data/cogdo/shell.ttm` (`bake_cogdo.py`), the walls are
`data/cogbldg/cogdo_wall_{0..9}.ttm`, and each block's field office sign is the fifth sign
in `<zone>_cogsign.ttm` (TSB version 2); the runtime draws them on the same suit origin and
hides the Toon block like a Cog building.

Font pages are alpha-only (`F_alpha`) textures; `extract.texture_pixels` takes their grey
channel as the mask. It used to read them as alpha 255, which baked every sign letter as a
solid block.

## Cog HQ elevators

The HQ zone bakes hold only the HQ model; each DistributedElevator's `setupElevator` loads
its own model (factory: phase_4 elevator at setEntranceId's pos/hpr, scale 1.05, no light
panel; mint and DA office: `mintElevator` at `elevator_origin_<n>` plus the destination in
the suit font on `ElevatorFrameFront_<n>`; the VP / CFO / CJ / CEO lobbies: their elevator on
`elevator_locator`, VP turned 180). Without them the doorways were holes (sky through the DA
office doors, a black void in the CFO lobby). `tools/pipeline/bake_hq_elevators.py` writes the
frame and both doors per type and a `<zone>.thq` placement list (THQ1);
`CogBuildings::drawHqElevators` draws one while its elevator object exists, doors at
(+-width, 0, 0) closed and 0 open over ElevatorData's open / close time.

## Elevator and hand-off

`DistributedElevator` declares `setBldgDoId`, `setState`, eight `fillSlot` and
`emptySlot` pairs, `requestBoard`, `requestExit`, and `setElevatorTripId`
(`toon.dc:1906-1930`). The street controller requests boarding in
`waitEmpty` or `waitCountdown`. A local seat and a closing or closed car
select the building's interior zone once per visit. Loading the street
again clears the destination latch. The interior controller owns
`DistributedElevatorInt` during `Resting`. Exterior doors take two seconds to open or close.
The street indicator uses `DistributedElevatorExt.setFloor` independently
of the rider's interior count. A negative value turns all lamps grey.
Both cabs highlight the current floor and omit unavailable floors.

## Interior floors

`DistributedSuitInterior` supplies `setZoneId`, `setExtZoneId`, `setDistBldgDoId`,
`setNumFloors`, `setToons`, `setSuits`, and `setState`
(`toon.dc:1623-1637`).  The client stores the lists and state in
`net::CogInterior`, loads the reusable phase-7 floor module, and treats the
server-provided zone as dynamic: no `Place` file is required.  The authoritative
sequence is `WaitForAllToonsInside -> Elevator -> Battle -> ReservesJoining ->
BattleDone -> Resting -> Reward -> Off`, matching
`ref/open-toontown/toontown/building/DistributedSuitInteriorAI.py:76-188`.

## Battles and endings

`DistributedBattleBldg` inherits `DistributedBattleBase` without extra DC fields
(`toon.dc:911-918`).  It therefore reuses `world::Battle`'s member, movie,
experience, and reward protocol; the building-specific camera and floor reward
presentation remain a follow-up visual layer. On `Reward`, wait for the battle
and transition to finish before consuming the return to `extZoneId`. The
street controller restores the original block when its suit ownership
ends. The client sends `setVictorReady` only for a listed victor while
the building waits for victors. The server controls the return to `toon`.

## Assets

`tools/pipeline/bake_cogbldg.py` reads the stock phase-7 suit interior modules and
phase-11 Lawbot elevator, writing `sdmc-out/3ds/toontown3ds/data/cogbldg/`.
The baker emits `elevator.ttm`, `floor_0.ttm` through `floor_2.ttm`, and
`manifest.json` (its `shell_{c,l,m,s}.ttm` copies of the interior room are no longer read:
the street look comes from `bake_cog_exterior.py`); it fails if a file exceeds the 15,000-triangle
or 150-batch envelope from `AGENTS.md:130-134`.

## Playable interior path

The client acknowledges the interior on generation. The decoder counts
entries into `Elevator` in wire order, starting at floor zero on the first
ride. Repeated state snapshots keep the same floor. Each arrival releases
the old seat and enables one spawn at the new entrance. The first, middle
and last rooms use layouts 0, 1 and 2 respectively. A single floor uses
layout 0. Each layout has its own collision and elevator anchors.

The ride and opening take 6.5 seconds before `elevatorDone`. An unsuccessful
send remains pending. Clearing interest locally also releases the floor
assets, collision and seat, even without a separate leaving event.

Run `bash tools/cogbldg_test/run.sh` from the repository root. Set
`TT_DATA` to the installed SD data directory for the baked floor and
Loopy Lane wall restoration checks.

Autotest labels are `cog_floor`, `cog_battle`, and `cog_exit`.
