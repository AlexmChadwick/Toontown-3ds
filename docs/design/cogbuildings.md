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

The street keeps one facade per block even when two object IDs overlap.
The newest server tick wins, with the higher ID breaking ties
(`net::newerCogOwner`). Compare `stateTick`, never `stateStartMs`: the local
time shifts by a few ms with the frame that read the message. Ticks widen
past the 16-bit wrap once the clock is synced. Before that only their wire
bits are compared, and the first sync widens the stored ones.

One elevator per block is usable: the owner's, once the owner's own facade is
published (`CogBuildings::cabSlot`). Boarding, countdown clocks and the drawn
cab doors all ask that. The sender also refuses a replaced building's
elevator. When the Toon door is gone but its replacement is loading or
missing, the Toon mesh stays, there is no cab, and touching the door says it
is closed (`closesDoor`).

The victory run is decided once, after the whole generate or setState has
parsed, since setVictorList may follow setState. Generating the same
transition again keeps that decision. During
`waitForVictors` the cab stays closed and its panel is dim. The return
to the original storefront follows the opening, any visible victory run
and the first half of the eight-second transformation. Takeover switches
at the end of the 6.8 second drop. Both becomingSuit and becomingCogdo
queue their models during the drop. Keep the Toon mesh until the batch
settles. BecomingCogdoFromCogdo retains the existing office throughout.
The static replacement does not
animate the drop, squash or bounce of individual building meshes.

## Street look in `suit` state

Upstream `setToSuit` stashes every `tb<block>:` node (the Toon landmark and the block's
flats, doors and signs included). libtoontown (`dnaBuildings.cxx`) has already built the
Cog version: per Toon flat an `sb<block>:` node with a random `suit_wall` scaled to the
flat's width and wall height plus `suit_door` when the flat had a door, and an `sb` origin
at the landmark's `suit_building_origin`. `setupSuitBuilding` puts
`suit_landmark_<dept><level>` there (one model per department), hangs `suit_sign` with
"<title>, Inc.\n<department>" in the suit font on `sign_origin`, and `loadElevator` puts
the phase_4 elevator (department icon and one light per floor, with setFloor selecting the bright light) on the
landmark's `*_door_origin`.

`tools/pipeline/bake_cog_exterior.py` bakes the shared pieces to `data/cogbldg`
(`suit_landmark_{c,l,m,s}.ttm`, `suit_wall_{0..9}.ttm`, `suit_door.ttm`,
`cog_icon_{c,l,m,s}.ttm`, `cogdo_wall_{0..9}.ttm`, `suit_exterior.bin` TCX1 anchors) and
per street `data/zones/<zone>.tsb` (TSB1 version 2: per takeable block the suit origin, the Cog flats and
hide / keep boxes) plus `<zone>_cogsign.ttm` (every block's sign for each department and its field office sign).
The street mesh is baked flat, so `world::CogBuildings` hides the Toon block through a
`Zone` draw hook: `Model::setHidden` collapses each chunk triangle whose corners lie in a
hide box (not on its floor, not inside a keep box around a DNA prop or a neighbouring
building) into a degenerate one, keeping the original indices on the heap. No draws are
added; far meshes test the triangle centroid. Door exits of a Cog-owned block are ignored,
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
(`toon.dc:1906-1930`).  `CogBuildings::update` applies the same sphere-style
contact rule as the trolley and sends `requestBoard` once per contact.  The server
owns the countdown and slot assignment.  When the interior object is generated,
the client acknowledges `setAvatarJoined`; `elevatorDone` is sent after the
interior elevator state, and `reserveJoinDone` after reserve joining.

## Interior floors

`DistributedSuitInterior` supplies `setZoneId`, `setExtZoneId`, `setDistBldgDoId`,
`setNumFloors`, `setToons`, `setSuits`, and `setState`
(`toon.dc:1623-1637`).  The client stores the lists and state in
`net::CogInterior`, loads the reusable phase-7 floor module, and treats the
server-provided zone as dynamic: no `Place` file is required.  The authoritative
floor starts with `WaitForAllToonsInside` and `Elevator`. During `Battle`
the AI can promote reserves by sending `setSuits` without an explicit
`ReservesJoining` update. Compare the old reserve IDs with the new
active IDs. Open the exit cab on promotion and start the delayed close
on the next `Battle` update.

## Battles and endings

`DistributedBattleBldg` inherits `DistributedBattleBase` without extra DC fields
(`toon.dc:911-918`).  It therefore reuses `world::Battle`'s member, movie,
experience, and reward protocol; the building-specific camera and floor reward
presentation remain a follow-up visual layer.  After the final floor, the AI sends
the reward state and later removes the interior/elevator objects.  The client then
returns control to the normal street and the server places the toon beside the
building door.  `DistributedBuildingAI` schedules the return transition in
`ref/open-toontown/toontown/building/DistributedBuildingAI.py:380-404`.

## Assets

`tools/pipeline/bake_cogbldg.py` reads the stock phase-7 suit interior modules and
phase-11 Lawbot elevator, writing `sdmc-out/3ds/toontown3ds/data/cogbldg/`.
The baker emits `elevator.ttm`, `floor_0.ttm` through `floor_2.ttm`, and
`manifest.json` (its `shell_{c,l,m,s}.ttm` copies of the interior room are no longer read:
the street look comes from `bake_cog_exterior.py`); it fails if a file exceeds the 15,000-triangle
or 150-batch envelope from `AGENTS.md:130-134`.

## Playable interior path

Each generated floor also has a TTC collision file. On `DistributedSuitInterior`
creation the client acknowledges the avatar. Each new ride selects the
entrance seat from the Toon roster and positions the camera relative to the
entrance. The follow camera resumes after the ride. Only floor changes
select a room and replace the collision. The shared battle state machine
gets the first active Cog. The ride acknowledgement timer is independent
of the four-second camera motion and two-second door opening. The server owns the floor reward and street exit transition.

Autotest labels are `cog_floor`, `cog_battle`, and `cog_exit`.
