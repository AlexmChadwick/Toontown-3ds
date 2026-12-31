# QA-20261119-1465 verification

The [feature audit](feature-gap-3ds.md) keeps the original 84 rows in order.
The new rows start at 85. The review used Open Toontown
`2b366a23c8535573b24ce1b77474b5700f474630` and the native client on
`claude/feature-gap-3ds-r2-20261230`. Findings 1 through 17 correct the
audit. The seven Partial trolley games, estate door and kart accessory
gaps remain gameplay work. Findings 18 through 20 change the client.

## Findings and checks

Numbers in the first column refer to the report. A source check compares
the reachable player action and messages with the named stock code. For
runtime results and emulator limits see the [test log](test-log.md).
Follow-up `84ae513e` checks one arrival per trip, no dropped events and
independent request and generated-seat cases for findings 18, 20 and 26.

| Finding | Commit | Check |
|---|---|---|
| 1 | `aecb9a30` | Row 31. Compare the launch value in `cannon_game.cpp` with the AI's absolute landing clock for a late shot. |
| 2 | `aecb9a30` | Row 34. Compare team successes and the perfect player bonus in `ring_logic.cpp` with `DistributedRingGameAI`. |
| 3 | `aecb9a30` | Row 36. Trace the ready side and Cog opponent in `tug_game.cpp` against the AI's two Toon teams. |
| 4 | `aecb9a30` | Row 38. Check chest count for two players, a collision while carrying and recovery of a single chest. |
| 5 | `aecb9a30` | Row 39. Follow the initial layout in `minigame_session.cpp` through the later target seed event, including zero. |
| 6 | `aecb9a30` | Row 40. Trace a remote winner of a contested flip through the AI's duplicate guard and the client's pending card. |
| 7 | `aecb9a30` | Row 43. Compare actual throw calls and locally lost barrels with the AI's hit, goal, drop and theft messages. |
| 8 | `eed4fe6b` | Row 55. Trace clerk purchase and look for the equip and delete controls in stock `KartPage`. |
| 9 | `eed4fe6b` | Row 47. Compare the ten-unit origin check with the six plot positions and the single stored door ID. |
| 10 | `eed4fe6b` | Row 49. Follow furniture poses into the fixed interior draw list and check for placement or attic input. |
| 11 | `eed4fe6b` | Row 53. Search callers of mailbox helpers for open, view and accept actions. |
| 12 | `eed4fe6b` | Row 58. Check the decline-only clerk reply separately from the stock party purchase switch. |
| 13 | `110fda57` | Rows 85 to 88. Compare book counts and earned flags with both active searches in `SuitPage` and notices in `NewsManager`. |
| 14 | `e1a7bcd8` | Rows 89 to 93. Check three target activities, the meter and calendar. Compare Sellbot door and VP holiday checks with the suit renderer. |
| 15 | `2e610adb` | Rows 94 to 96. Check options and estate input against the code exchange and the two estate cannon controllers. |
| 16 | `ad4002df` | Rows 97 to 100. Compare quest, attack, friend SOS and purchase controls with stock discard, change, help and repeat actions. |
| 17 | `5c7fca39` | Review the opening, branch rows and two remaining boarding items against the removed text. Recount status cells and preserve row order. |
| 18 | `73cfed2f` | `tools/boss_test/run.sh` runs two Mint IDs in both allocation orders, clears the local seat, pumps, rejects the stale ID and rides the requested one. Also check exit, rejection, removal, replacement and forced travel. |
| 19 | `bb2c88fa` | The same host test pumps after clearing, completes both interests, registers VP or CFO early, blocks the render send and asserts render before pose. Use `elevator_replay.py --clear-first --ready` on the six hidden routes to check the scene hooks. |
| 20 | `a4f56263` | Block each of five sends after a clear and update. Compare the exact wire prefix, retry and complete once. Reject zero, duplicate and wrong-handle acknowledgements. |
| 21 | `5a4c11a8` | Rows 5 and 67. Check cell 3326 in `coghq_catalog.py`, stage creation in `LawOfficeManagerAI` and progression in `DistributedStageAI`. |
| 22 | `807d6627` | Rows 10, 101 and 102. Compare basket seats, the three table games and piano input with the two hood startup paths. |
| 23 | `6e3920b5` | Rows 103 to 105. Trace treasure contact, character events and emote start and end through `main.cpp`. |
| 24 | `778e820b` | Rows 54 and 106 to 109. Follow inventory and trophy records into the pages. Check the clerk's balance separately from deposit and withdrawal controls. |
| 25 | `00d4dfea` | Deliver a truncated destination and a valid zone with an extra byte to a seated rider. Neither can start a trip. |
| 26 | `40826bde` | Run `elevator_client.inc` via the boss suite. Compare clear orders, advance 5.1 seconds, disconnect before assignment and on either side of quiet completion, then regenerate the same ID after reconnect. |
| 27 | `618492df` | `tools/book_test/run.sh` draws the production disguise page with recorded text, pip fills and meter widths for sparse complete and incomplete suits at levels 49 and 50. |
| 28 | `0e0b8f4b` | `tools/boss_test/ai_dev_test.py` checks an independent set of four generator names before rounds 1 to 3 in normal and weak modes. |
| 29 | `ed0bd919` | Follow both dated combat notes in `AGENTS.md` to the December 30 entry runs. Confirm the log distinguishes arrival from combat. |

## Implemented rows checked against the client

The source review covered all 46 Implemented rows. Counting each feature
row once gives 109 entries, including 32 Partial and 31 Missing. These
numbers exclude table headers. Paths below are relative to `source/`
unless they start with `tools/`.

| Audit rows | Player path checked |
|---|---|
| 1 | `game/front_end.cpp` selects and removes by ID, submits typed or patterned names and creates a slot. `net/client.cpp` handles login and reselects only the matching ID in `onAvatarList`. |
| 2 | `net/client_tutorial.cpp` requests the instance and reports arrival and completion. `world/tutorial_zones.h` maps its four IDs. `world/tutorial.cpp` advances the script and `net/client.cpp` handles skip. |
| 3 to 9, 11 | Checked each hood and its branches in `tools/pipeline/street_catalog.py` against the 26 zone files and `world/place.cpp`, `world/transition.cpp` and `Client::changeStreetCell`. Checked TTC butterflies, Dock deck and swim states, Brrrgh snow, Melodyland sky, `DGFlower` touch, Dreamland props, Acorn Acres water and the golf link, Speedway tunnel signs and standings. |
| 12 | `world/transition.cpp` requests doors. `world/interior_life.cpp` sends knock-knock entry and exit. `ui/tailor_panel.cpp` submits the selected DNA. |
| 14, 15 | `quest/quest_talk.cpp` queues choices and movie completion for dispatch in `main.cpp`. `net/client_interior.cpp` updates the leader list drawn by `world/interior_life.cpp`. |
| 19 | `ui/shop_rules.cpp` validates the cart. `ui/shop_panel.cpp` and `game/minigame_session.cpp` submit the 49 inventory bytes through their respective clerks and purchase managers. |
| 20 | `world/battle.cpp` sends contact, join, attack, pass, run, movie and reward messages. `main.cpp` handles `popWentSad`. |
| 22 to 27 | Regenerated `ui/gag_data.h` and `.cpp` from stock and compared both files byte for byte. Compared all seven target rows in `attackAffectsGroup` with `AvPropTarget` and `AvPropTargetCat`. Checked inventory, XP, trap and lure checks in `ui/battle_panel.cpp`, target submission in `world/battle.cpp` and the six tracks in `world/battle_movies.cpp` and `world/battle_fx.cpp`. |
| 29 | `world/trolley.cpp` boards and exits. `game/minigame_session.cpp` handles rules, ready, game dispatch, purchase and exit. `main.cpp` consumes the return. |
| 30, 32, 33, 35 | Checked race choices and chance positions, tag changes and grabs, pattern input and results, and maze treasure and hit reports in the corresponding game controllers and session event dispatch. |
| 37, 41, 42 | Checked scheduled Catch claims and completion in the session, vine motion and last-vine claims in `game/vine_game.cpp`, and Ice inputs, penalties, positions and scoring acknowledgement in `game/ice_game.cpp`. |
| 44, 45 | `game/two_d_game.cpp` sends section claims and victory. `game/photo_game.cpp` submits shots and film depletion. The session consumes accepted scores. |
| 60 | `world/cog_buildings.cpp` checks building, closing state and seat. `world/cog_interior.cpp` handles floors and reserves. `main.cpp` returns the victor and reports readiness. |
| 62, 64, 66, 68 | Matched all ten exterior and lobby files and their door destinations to `tools/pipeline/coghq_catalog.py`, `world/transition.cpp` and the door sender. The four tunnel edges reach cells 5316, 9252, 3326 and zone 17000. |
| 77, 80 | Checked book and boss field consumers, SOS listing, and the battle panel's NPC selection and Fire target. `world/battle.cpp` sends the NPC ID or live Cog ID with the correct attack code. |
| 81, 84 | Traced the whisper target and preset or task phrase into `net/client_friends.cpp`. Checked the Groups page commands in `main.cpp` through board, create, join, leave and same-district travel in `net/groups_client.cpp`. |
| 103 to 105 | Checked contact to `sendRequestGrab`, walk and speech events to `world/cchar.cpp`, and the emote menu, clip and completion sender in `main.cpp`. |
| 106 to 108 | Followed counts, training bits and XP to `ui/gag_table.cpp`, and the two sports histories to kart records and golf cups in `ui/book_pages/page_trophies.cpp`. |
