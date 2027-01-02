# Toontown 3DS feature audit

Audited on 2026-12-30 at `ece8a5b2` against Open Toontown
`2b366a23c8535573b24ce1b77474b5700f474630`, the repository's submodule pin.
`etc/Configrc.prc:23` specifies `sv1.0.47.38`. The stock `otp.dc` and
`toon.dc` hash is 547155168. Stock paths below start at
`ref/open-toontown/toontown/`. Client paths start at `source/` unless
they begin with `tools/`, `tests/` or `docs/`.

**Implemented** means the native path covers the named action, including
the server exchange where required. **Partial** means there is a usable
subset or a specific blocker. **Missing** means no playable path was found.
A descriptor, asset, script label or simulated reward alone earns no credit.
The tables assume the appropriate baked files are installed. They describe
source coverage, with server limitations called out separately. They do
not certify visual parity, device performance or a live multiplayer win.
Historical runs in `docs/test-log.md` used development settings in some cases.

## Changes since the audit

The 109 ratings include 53 Implemented, 25 Partial and 31 Missing.

All eight HQ rides now retain the assigned destination across a seat
clear or full send queue. Facilities, VP and CFO restore the Toon to
render when the scene is ready. CJ and CEO keep the Toon visible.
See the [boarding protocol and Linux replay](design/bosses.md#entry-authority-and-departure)
and [checks for each QA finding](qa-fixes-3ds-gap.md).

The disguise page now uses the stock part masks and shows full readiness
at level 50. Its hints point to the Factory for Sellbot parts and to
ToonTasks for the other three suits. See `tools/gen_disguise_tables.py`,
`ui/book_pages/page_disguise.cpp` and `tools/book_test/disguise_draw.cpp`.
These are display changes. The server still decides who can board.

## Places, tasks and services

Stock `toonbase/ToontownGlobals.py` (`HoodHierarchy`) and
`toonbase/TTLocalizerEnglish.py:82-105` supply the branches and names.
`tools/pipeline/street_catalog.py` and `tools/pipeline/bake_street.py`
cover all 17 street branches. `world/place.cpp`, `world/zone.cpp` and
`net/client.cpp` (`changeStreetCell`) connect them to traversal, streaming
and server interests. A place rating covers access and navigation. Activities
in those places have their own ratings.

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Login, pick, create, name, delete and reconnect | Implemented | `game/front_end.cpp`, `game/name_check.cpp`, `net/client.cpp` implement the avatar flow and reconnect by avatar ID. See stock `makeatoon/` and `login/`. |
| Toontorial and Tutorial Terrace | Implemented | `world/tutorial.cpp`, `world/tutorial_zones.h`, `net/client_tutorial.cpp` and `quest/script_player.cpp` handle tutorial instances, dialogue and skip. See stock `tutorial/`. |
| Toontown Central 2000, Silly Street 2100, Loopy Lane 2200, Punchline Place 2300 | Implemented | `street_catalog.py` TT, `world/butterflies.cpp` and `world/anim_props.cpp`. |
| Donald's Dock 1000, Barnacle Boulevard 1100, Seaweed Street 1200, Lighthouse Lane 1300 | Implemented | `street_catalog.py` DD, `world/boat.cpp` and `world/water.cpp` include ferry and swimming. |
| The Brrrgh 3000, Walrus Way 3100, Sleet Street 3200, Polar Place 3300 | Implemented | `street_catalog.py` BR, `world/br_snow.cpp` and the Polar Place link at cell 3326 in `tools/pipeline/coghq_catalog.py:44`. |
| Minnie's Melodyland 4000, Alto Avenue 4100, Baritone Boulevard 4200, Tenor Terrace 4300 | Implemented | `street_catalog.py` MM and `world/sky.cpp`. |
| Daisy Gardens 5000, Elm Street 5100, Maple Street 5200, Oak Street 5300 | Implemented | `street_catalog.py` DG and `world/dg_flower.cpp` include the interactive flower. Oak Street connects to Sellbot HQ. |
| Donald's Dreamland 9000, Lullaby Lane 9100, Pajama Place 9200 | Implemented | `street_catalog.py` DL and `world/anim_props.cpp`. Stock has two streets here. Pajama Place connects to Cashbot HQ. |
| Chip 'n Dale's Acorn Acres 6000 and MiniGolf 17000 | Implemented | `street_catalog.py` OZ/GZ, `world/waterfall.cpp` and `world/water.cpp`. The golf zone links to Bossbot HQ. |
| Picnic table games | Missing | `tools/pipeline/runtime_props.py` places tables and solids. `main.cpp` has no controller for Checkers, Chinese Checkers or Find Four. See stock `safezone/DistributedPicnicTable.py`. |
| Goofy Speedway 8000 | Implemented | `street_catalog.py` GS, `world/gs_blimp.cpp` and `world/gs_leaderboard.cpp` include pad signs and standings. |
| Interiors, doors, landmarks and tailor | Implemented | `tools/pipeline/bake_interior.py`, `world/transition.cpp`, `world/interior_life.cpp`, `ui/tailor_panel.cpp` cover traversal, knock-knock doors and clothing selection. See stock `building/DistributedDoor.py`. |
| Map travel and district selection | Partial | `ui/book_pages/page_map.cpp` and `main.cpp` handle teleport access. `ui/book_pages/page_options.cpp` lists districts without a stock district switch action. |
| Toon HQ officers, task offers, track choice and turn-in | Implemented | Stock `toon/DistributedNPCToonAI.py` and `quest/QuestManagerAI.py`. `quest/quest_talk.cpp` handles assignment, choices, rejection and completion. `ui/quest_panel.cpp` and `main.cpp` send choices and movie acknowledgements. |
| Toon HQ Toon Platoon leaderboard | Implemented | Stock `building/DistributedHQInteriorAI.py`. `net/client_interior.cpp` decodes the leader list and `world/interior_life.cpp` displays it. |
| ToonTask chains, progress, rewards and posters | Partial | Stock `quest/Quests.py`. `quest/quest_data.cpp`, `quest/quest_text.cpp`, `net/quest_net.cpp` and `ui/book_pages/page_quests.cpp` cover visits, delivery, recovery, Cogs, buildings, facilities, help and training. Friend, phone and mailbox objectives have text but lack the full actions below. The AI owns credit. |
| Fishing, bucket, selling, album and trophies | Partial | `world/fishing.cpp`, `world/fish_logic.cpp`, `net/client_clerks.cpp` and `ui/book_pages/page_fish.cpp` cover casts, catches and clerk/album data. Stock `ai/ToontownAIRepository.py:405-406` returns no spots. Practice cannot persist fish, earn sale beans or advance the collection. |
| Fish Bingo | Missing | Stock `fishing/DistributedPondBingoManager.py` has no board or claim action in `ui/fishing_panel.cpp` or `world/fishing.cpp`. |

## Battle and gag inventory

Stock `toonbase/ToontownBattleGlobals.py` defines `Levels`, damage and
`AvPropTargetCat`. `ui/gag_data.cpp` has all 49 names, thresholds, carry
limits and damage ranges. `ui/battle_panel.cpp` checks access, XP and stock.
`world/battle.cpp` selects targets and sends `requestAttack` through
`net/client.cpp`. Rows rate using owned gags, with names in level order.

| Feature | Status | Levels 1 through 7 or scope | Evidence and remaining gap |
|---|---|---|---|
| Gag shop and trolley restock | Implemented | Buy levels 1 to 6, undo cart changes, pay and exit | Stock `toon/InventoryBase.py` and `toon/DistributedNPCClerkAI.py`. `ui/shop_rules.cpp`, `ui/shop_panel.cpp` and `ui/minigame_purchase_panel.cpp` preserve earned level 7 counts in the 49-byte inventory. Level 7 is intentionally off sale. |
| Street battles | Implemented | Contact, join, attack, pass, run, movies, rewards, sad return | Stock `battle/DistributedBattleBaseAI.py`. `world/battle.cpp`, `world/battle_camera.cpp`, `world/cog_attacks.cpp` and `main.cpp` drive the loop. |
| Toon-Up | Partial | Feather, Megaphone, Lipstick, Bamboo Cane, Pixie Dust, Juggling Balls, High Dive | All seven present. `BattlePanel::targetFor` automatically uses the first eligible teammate for single heals. No choice of injured ally. See `battle/MovieHeal.py` and `world/battle_movies.cpp`. |
| Trap | Implemented | Banana Peel, Rake, Marbles, Quicksand, Trapdoor, TNT, Railroad | `BattlePanel::usable` checks traps and lure. `world/battle_movies.cpp` includes the train. See `battle/MovieTrap.py`. |
| Lure | Implemented | $1 Bill, Small Magnet, $5 Bill, Big Magnet, $10 Bill, Hypno-goggles, Presentation | `world/battle.cpp` (`attackAffectsGroup`) and `world/battle_movies.cpp` cover single and group lure. See `battle/MovieLure.py`. |
| Sound | Implemented | Bike Horn, Whistle, Bugle, Aoogah, Elephant Trunk, Foghorn, Opera Singer | All group attacks in `attackAffectsGroup` and `world/battle_movies.cpp`. See `battle/MovieSound.py`. |
| Throw | Implemented | Cupcake, Fruit Pie Slice, Cream Pie Slice, Whole Fruit Pie, Whole Cream Pie, Birthday Cake, Wedding Cake | `world/battle_fx.cpp` and `attackAffectsGroup` include the level 7 group attack. See `battle/MovieThrow.py`. |
| Squirt | Implemented | Squirting Flower, Glass of Water, Squirt Gun, Seltzer Bottle, Fire Hose, Storm Cloud, Geyser | `world/battle_fx.cpp` and `world/battle.cpp` cover spray, impacts and the group Geyser. See `battle/MovieSquirt.py`. |
| Drop | Implemented | Flower Pot, Sandbag, Anvil, Big Weight, Safe, Grand Piano, Toontanic | `world/battle_movies.cpp` includes the ship and `attackAffectsGroup` selects all Cogs for it. See `battle/MovieDrop.py`. |
| Organic gag cultivation | Missing | Tree planting, care and harvesting | No estate gag tree interaction in `world/estate.cpp`. See stock `estate/DistributedGagTree.py`. |

## Trolley

Stock `minigame/MinigameCreatorAI.py:72-89` selects the distributed game
classes. Names and IDs follow `toonbase/TTLocalizerEnglish.py` and
`toonbase/ToontownGlobals.py`. `game/minigame_session.cpp` dispatches IDs
1 through 16. Game filenames below are relative to `source/game/`.
These ratings cover the playable game and its messages. They do not imply
every score or remote animation was tested with four players.

The [stock AI replays](../tools/minigame_test/README.md) and
[Old 3DS loopback rides](test-log.md#2026-12-31-trolley-protocol-in-old-3ds-azahar)
cover QA-20261119-1465 rows 31, 34, 36, 38, 39, 40 and 43. The replays
use stock DC payloads. The rides use a simulated peer and purchase manager.

Stock AI accepts client reports on trust: hits, impact times, force
magnitudes, recoveries, landing coordinates, glow indices and Cog contacts.
It computes points from those reports and sends awards through the purchase
manager. A returned score or a matching broadcast proves the message
exchange only, not independent validation of the report.

| Feature | Status | Native path and gap |
|---|---|---|
| Boarding, rules, game, payout purchase and return | Implemented | `world/trolley.cpp`, `minigame_session.cpp` and `net/client.cpp` handle stock `safezone/DistributedTrolleyAI.py` and `minigame/DistributedMinigameAI.py`. `docs/dec20-trolley-runs.md` covers two short rides. |
| 1 Race Game | Implemented | `race_game.cpp` sends choices and receives chance squares and server choices. |
| 2 Cannon Game | Implemented | `cannon_game.cpp` waits for the local fire confirmation and reports fire time plus flight duration. The AI confirmed 66.54 s for a 61.25 s launch in Azahar. |
| 3 Tag Game | Implemented | `tag_game.cpp` handles tag changes and treasure requests. |
| 4 Match Minnie | Implemented | `pattern_game.cpp` handles pattern playback, button input and results. |
| 5 Ring Game | Implemented | `ring_game.cpp` sends hits in order and counts server group clears. `minigame_session.cpp` shows the purchase award. The two-player ride displayed 15 of 16 team clears. |
| 6 Maze Game | Implemented | `maze_game.cpp` reports treasure and suit collisions. |
| 7 Tug-of-War | Implemented | `tug_game.cpp` uses the AI game type, shared shuffle, assigned side, signed offsets and server result. The AI subtracts the left force from the right. Within a team the 3DS keeps shuffle order instead of sorting by hand height. |
| 8 Catching Game | Implemented | `catch_logic.cpp` and `minigame_session.cpp` schedule drops and send claims and completion. |
| 9 Treasure Dive | Implemented | `diving_game.cpp` keeps one chest per player, reports carrying status and applies grabs, drops and recovery to the affected chest. The two-player replay covers fish and crab hits and a peer recovery. |
| 10 Toon Slingshot | Implemented | `target_game.cpp` and `minigame_session.cpp` wait for the field seed before readying. The replay checks seeds 0 and 1234. The AI scored a seed-zero landing at (10, 229) for 21 points. |
| 11 Toon Memory Game | Implemented | `pairing_game.cpp` clears a pending flip when any Toon wins that card. The AI ignored a duplicate on card 1 and accepted the next local request on card 2. |
| 12 Jungle Vines | Implemented | `vine_game.cpp` reports jumps, grabs, falls and the last vine. |
| 13 Ice Slide | Implemented | `ice_game.cpp` handles shots, penalties, end positions and scoring. |
| 14 Cog Thief | Implemented | `cog_thief_game.cpp`, `cog_thief_logic.cpp` and `net/client.cpp` follow AI goals and resets, report pie and Toon hits, and apply carry, drop and theft in order. Cogs approach goals in straight lines. The ride ended with three barrels after one confirmed theft. The solo helper cannot verify multiplayer awards. |
| 15 Toon Escape | Implemented | `two_d_game.cpp` handles platform sections, enemies, treasure and victory. |
| 16 Photo Fun | Implemented | `photo_game.cpp` handles photo scores and film depletion. `onAIScore` maps each broadcast avatar id to its participant slot for per-player bonus scores. The mapped scores are not displayed: `PhotoGame::line` prints film, time, heading and tilt only, and `score()` (`photo_game.h:41`) has no caller (QA-20261119-1963 finding 5). |
| 100 Trolley Tracks | Missing | `net/dc_generated.h` describes `DistributedTravelGame` but `minigame_session.cpp` has no route voting or metagame controller. See stock `minigame/DistributedTravelGameAI.py`. The template is a development class. |

## Estates, sports and parties

| Feature | Status | Stock contract, client evidence and gap |
|---|---|---|
| Go Home, estate grounds and house doors | Partial | `main.cpp` and `Client::requestHome` support a fixture reply and six plots. `world/estate.cpp:47-55` tests within ten units of the origin, away from every plot at Y = 18 or -18. `net/client.cpp` keeps a single door ID without matching it to the owner's plot. Stock `estate/EstateManagerAI.py` is a stub. |
| House interior, closet and accessories | Partial | `world/estate.cpp` loads a fixed shell. `net/client.cpp` skips wallpaper and window blobs. `ui/closet_panel.cpp` resends the current DNA. Missing full outfit, surface and trunk editors from `estate/DistributedHouseInterior.py`, `ClosetGUI.py` and `TrunkGUI.py`. |
| Furniture and attic | Missing | `Client::applyFurnitureField` stores poses, but `world/estate.cpp` draws four fixed models. No player can select or place a server item or use the attic as in `estate/DistributedFurnitureManager.py`. |
| Gardening | Missing | No planting, jellybean recipes, watering, harvesting, selling, statues or tool progression in `world/estate.cpp`. See `estate/DistributedGarden.py`, `DistributedFlower.py` and `DistributedGagTree.py`. |
| Doodles and pet shop | Partial | `net/client_clerks.cpp`, `ui/service_clerk_panel.cpp` and `world/pets.cpp` cover offers, adoption requests and a tinted pet model. `Pets::update` is empty. No care, training or selectable battle trick. `pets/PetManagerAI.py` returns empty offers. |
| Cattlelog, phone, orders and gifts | Missing | No shopping or delivery path matching `catalog/CatalogScreen.py` or `estate/DistributedPhone.py` in `world/estate.cpp` or `net/client.cpp`. `catalog/CatalogManagerAI.py` also leaves delivery empty. |
| Mailbox | Missing | No action to open the mailbox, view deliveries or accept an item. `net/client.cpp` records an ID and has unused enter and exit helpers. Separately, `estate/DistributedMailboxAI.py` is a stub. |
| Bank | Partial | `ui/service_clerk_panel.cpp:366-368` displays the bank balance from `net/client.cpp`. Estate transfers are rated separately. |
| Kart purchase, accessories, pads and results | Partial | `net/client_clerks.cpp:341-359` buys bodies and accessories. `net/client_racing.cpp` and `world/racing.cpp` cover pads, tickets and results. No controls to equip or delete owned accessories as in `shtiker/KartPage.py:343-349`. |
| Speedway Practice, Toon Battle and Circuit | Partial | `world/racing.cpp` and `world/racing_logic.cpp` cover steering, laps, gags, results and next race. Wall response approximates stock physics. Multiplayer series and payout need a live check. See `racing/DistributedRaceAI.py` and `docs/design/racing.md`. |
| Chip 'n Dale's mini golf | Partial | `net/client_golf.cpp`, `world/golf.cpp` and `game/golf_logic.cpp` handle karts, courses, peer turns, swings, replay and rewards. Trajectories still differ on layouts 12, 14 and 32 per `docs/dec21-golf-runs.md`. See `golf/DistributedGolfHoleAI.py`. |
| Party planner | Missing | `ui/service_clerk_panel.cpp:390` and `net/client_clerks.cpp:378-381` only decline. There is no plan or purchase flow. The pinned `uberdog/DistributedPartyManagerAI.py` also disables purchases through `canBuyParties`. |
| Hosting, invitations, attendance and party games | Missing | No party place or activities in `main.cpp` or `world/place.cpp` for `parties/PartyPlanner.py` and `parties/DistributedParty.py`. Stock `ai/ToontownAIRepository.py` also returns no party hats. |

## Cog buildings, headquarters and bosses

Stock `coghq/DistributedCogHQDoorAI.py` checks locked doors and sets
the disguise on exit. `world/transition.cpp`, `net/client.cpp`,
`tools/pipeline/bake_coghq.py` and `tools/pipeline/bake_hq_elevators.py`
handle the physical route and door exchange. Numbers for facility variants
identify layouts. The actual ride must use the server's dynamic zone.

| Feature | Status | Stock contract, client evidence and gap |
|---|---|---|
| Cog buildings | Implemented | `world/cog_buildings.cpp`, `world/cog_interior.cpp` and `main.cpp` handle takeovers, seats, floors, battles, reserves and victor return. See `building/DistributedSuitInteriorAI.py`. The street elevator uses its building and seat, separate from targeted HQ rides. |
| Cogdominiums and Field Offices | Partial | `world/cogdo_runtime.cpp` and `world/cogdo_maze.cpp` support the maze and suite battle used by `cogdominium/DistributedCogdoInteriorAI.py`. Flying is absent, crane and boardroom are development paths. See `docs/design/cogdo.md`. |
| Sellbot courtyard 11000, lobby 11100, factory approach 11200 | Implemented | `coghq/SellbotCogHQLoader.py`, `tools/pipeline/bake_coghq.py` and `world/transition.cpp` cover Oak Street, the tunnels and lobby. |
| Sellbot Factory 11500, front and side | Partial | `coghq/DistributedFactoryAI.py`. `world/level.cpp` and `world/level_games.cpp` implement the factory, switches, crates, lifts and foreman. `CogBuildings::update` could lose the assigned zone after seat clearing. |
| Cashbot yard 12000 and lobby 12100 | Implemented | `coghq/CashbotCogHQLoader.py`, `world/cashbot_trains.cpp` and `world/transition.cpp` cover the train yard and lobby. |
| Cashbot Coin, Dollar and Bullion Mints 12500, 12600, 12700 | Partial | `coghq/DistributedMintAI.py`. `net/client.cpp` maps all three entrances. `tools/pipeline/bake_facility_floors.py`, `net/client_level.cpp` and `world/level.cpp` supply rooms, hazards and battles. At baseline a cleared seat could discard the Mint assignment. |
| Lawbot plaza 13000, lobby 13100 and office exterior 13200 | Implemented | `coghq/LawbotCogHQLoader.py`, `tools/pipeline/bake_coghq.py` and `world/transition.cpp` cover the two plaza door destinations. |
| Lawbot DA Offices A to D, 13300 to 13600 | Partial | `coghq/LawOfficeManagerAI.py:20,43-48` creates the stage. `coghq/DistributedStageAI.py:40,115` drives rooms and floor changes. `world/level.cpp`, `world/level_games.cpp` and `net/client_level.cpp` cover floors, lasers, cameras and battles. At baseline the exterior elevator could lose the assignment. |
| Bossbot hub 10000 and lobby 10100 | Implemented | `coghq/BossbotCogHQLoader.py`, `tools/pipeline/bake_coghq.py` and `world/transition.cpp` cover the MiniGolf tunnel and lobby. |
| Bossbot Cog Golf, Front Three, Middle Six, Back Nine 10500 to 10700 | Partial | `coghq/DistributedCountryClubAI.py`. `world/level.cpp`, `world/level_games.cpp` and `net/client_level.cpp` handle mazes, moles, greens, floors and battles. At baseline a cleared kart seat could discard the assignment. |
| Stock boarding parties | Missing | `building/DistributedBoardingPartyAI.py` defines invitations, acceptance, kick, leave, group board and Go. `net/client.cpp` has individual elevator requests. No stock party controller or invite UI. See `hood/CashbotHQDataAI.py` for party creation. |
| Sellbot VP | Partial | `suit/DistributedSellbotBossAI.py`. `world/boss_battle.cpp`, `world/boss_logic.cpp` and `net/client_boss.cpp` cover two Cog rounds, cage, pies, hatch stuns and reward. At baseline seat clearing could prevent entry. The introduction omits the Toon walk-in (`docs/design/bosses.md`). |
| Cashbot CFO | Partial | `suit/DistributedCashbotBossAI.py`. `world/boss_battle.cpp`, `world/cfo_mechanics.cpp` and `net/client_cfo.cpp` cover Cogs, crane, goons, safes and reward confirmation. The CFO shared the VP entry bug at baseline. `world/cfo_logic.cpp` approximates the cable and the earned unite lacks a use action. |
| Lawbot CJ | Partial | `suit/DistributedLawbotBossAI.py`. `world/cj_battle.cpp`, `world/cj_logic.cpp` and `net/client_cj.cpp` implement boarding, Cogs, jury cannons, evidence and scales. Chair hits use simplified boxes. No action to spend the resulting summons. |
| Bossbot CEO | Partial | `suit/DistributedBossbotBossAI.py`. `world/ceo_battle.cpp`, `world/ceo_logic.cpp` and `net/client_ceo.cpp` handle waiters, belts, feeding, diner fights, water, golf and pink slips. Only eight nearest seated diners are displayed. Full multiplayer serving through payout needs verification. |

### Boarding and progression

1. Stock `building/DistributedBossElevatorAI.py:20-40`,
   `coghq/DistributedFactoryElevatorExtAI.py:32-33`,
   `DistributedMintElevatorExtAI.py:40-42`,
   `DistributedLawOfficeElevatorExtAI.py:32-33` and
   `DistributedCogKartAI.py:42-44` send a destination to each rider.
   `building/DistributedElevatorAI.py:144-151` immediately broadcasts
   `fillSlotN(0, 0)`. Forced group travel also sends a targeted zone.
2. `Client::applyCogElevatorField` accepts a normal assignment only on
   the requested or confirmed elevator. At the audit revision `CogBuildings::update` required
   `aboard` and `BossBattle::board` required a seat for a regular VP/CFO
   trip. Both could run after the seat cleared. `CjBattle::board` and
   `CeoBattle::board` already used the targeted message. A seat by itself
   must never manufacture an HQ destination.

| Feature | Status | Stock contract, client evidence and gap |
|---|---|---|
| Suit parts and disguises | Partial | `net/client_book.cpp` receives masks. `world/suits.cpp`, `world/remote_toons.cpp` and `main.cpp` render full or rental suits. At baseline `ui/book_pages/page_disguise.cpp` counted low contiguous bits. With the actual `coghq/CogDisguiseGlobals.py` masks it showed 5/10 Sellbot, 9/12 Cashbot, 11/14 Lawbot and 17/17 Bossbot for complete suits. Its hints also missed `quest/Quests.py` suit part rewards. |
| Merits, Cogbucks, Jury Notices, Stock Options and promotions | Partial | `ui/disguise_tables.h` and `page_disguise.cpp` show rank and thresholds. At baseline both required a positive threshold to say ready. A level 50 top suit needs zero. Stock `toon/DistributedToonAI.py:1420-1426` accepts merits at or above the requirement. This display error is independent of server admission. |
| VP SOS cards | Implemented | `net/client_book.cpp`, `ui/book_pages/page_sos.cpp`, `ui/battle_panel.cpp` and `world/battle.cpp` list rescued Toons and call an eligible NPC by ID. See `shtiker/NPCFriendPage.py` and `battle/MovieNPCSOS.py`. |
| CFO unites | Missing | `BossBattle::frame` confirms a reward. No owned charge list, Resistance menu or `reqSCResistance` sender in `net/client.cpp` or `ui/chat_menu.cpp`. See `speedchat/TTSCResistanceMenu.py` and `toon/DistributedToonAI.py`. |
| CJ summons | Partial | `net/client_boss.cpp` receives and counts summons. `ui/book_pages/page_cogs.cpp` lacks the single Cog, building and invasion use dialog of `shtiker/SummonCogDialog.py`. |
| CEO pink slips | Implemented | `net/client_boss.cpp` receives stock. `ui/battle_panel.cpp` and `world/battle.cpp` choose a live Cog and issue Fire. See `battle/MovieFire.py`. |

## Social play

| Feature | Status | Stock contract, client evidence and gap |
|---|---|---|
| SpeedChat, task phrases and nearby whispers | Implemented | `ui/chat_menu.cpp`, `render/ui.cpp` (`cycleWhisper`), `main.cpp` and `net/client_friends.cpp` route speech or a private phrase to a visible Toon. |
| Friends, invitations and visits | Partial | Stock `friends/FriendsListPanel.py` and `friends/FriendInviter.py`. `net/client_friends.cpp` implements requests, replies, status and teleport queries. `main.cpp` shows invites but lacks a roster, invite/answer/remove controls and unrestricted friend visits. The pin lacks the expected FriendManager. |
| True Friends and typed chat | Missing | No secret exchange or free text composer in `ui/chat_menu.cpp` or `render/ui.cpp`. See `friends/ToontownFriendSecret.py`. |
| Groups extension | Implemented | `net/groups_client.cpp` and `ui/book_pages/page_groups.cpp` provide create, browse, join, leave and conditional travel. `docs/design/groups.md` requires `groups=1` and TTGroupsManager 4722. Stock lacks that service. Cross-district joins still require manual travel. This extension is independent of stock boarding parties. |

## Cog gallery and district news

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Cog gallery | Partial | `net/client_book.cpp:86-118` decodes counts, status and unlocks. `ui/book_pages/page_cogs.cpp:102-128` shows heads, quotas and earned flags but lacks the stock search controls. |
| Active Cog radar | Missing | The earned flag gives no location results. Compare `shtiker/SuitPage.py:298,523`. |
| Active building radar | Missing | No department building lookup or results as in `shtiker/SuitPage.py:562`. |
| Invasion notices | Missing | No start, progress or end notices from `ai/NewsManager.py:61`. These describe district events independently of a player's CJ summons. |

## Seasonal activities and access

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Scavenger hunts | Missing | No target phrase listener or hunt attempt as in `ai/DistributedScavengerHuntTarget.py:16,38`. |
| Trick-or-treating | Missing | No Halloween target interaction as in `ai/DistributedTrickOrTreatTarget.py:6`. |
| Winter caroling | Missing | No caroling phrase or target response as in `ai/DistributedWinterCarolingTarget.py:6,17`. |
| Silly Meter | Missing | No phase or running state display matching `ai/DistributedSillyMeterMgr.py:14-29`. The scientist in `world/zone_actors.cpp` is scenery. |
| Event calendar | Missing | No calendar page as in `shtiker/EventsPage.py:23`. A fishing modifier in `net/client_clerks.cpp` supplies no schedule. |

During `SELLBOT_NERF_HOLIDAY`, the stock Sellbot door bypasses the
complete paid suit requirement but still checks zone access
(`coghq/DistributedSellbotHQDoorAI.py:34-54`). The VP elevator clears
both laff and promotion rejections (`building/DistributedVPElevatorAI.py:14-23`).
The AI decides admission. `world/suits.cpp:286-294` chooses a full or
rental look from the part mask and type alone, without paid status or
holiday state.

## Codes and estate activities

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Code redemption | Missing | No code form in `ui/book_pages/page_options.cpp` or exchange matching `shtiker/OptionsPage.py:466` and `coderedemption/TTCodeRedemptionMgr.py:26-32`. The pinned `coderedemption/TTCodeRedemptionMgrAI.py:4` is also a stub. |
| Estate cannon | Missing | No enter, aim or fire action in `world/estate.cpp` as in `estate/DistributedCannon.py:214,513`. The trolley cannon is separate. |
| Estate fireworks | Missing | No trigger or fireworks show in `world/estate.cpp` as in `estate/DistributedFireworksCannon.py:62-80`. Both activities also depend on estate generation, absent on this pin. |

## Player decisions

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Discard a Just For Fun task | Missing | No discard control in `ui/book_pages/page_quests.cpp` for `shtiker/QuestPage.py:171-175` and `toon/DistributedToonAI.py:1664-1681`. |
| Change a submitted attack | Missing | `ui/battle_panel.cpp` locks the choice after submission. No `UN_ATTACK` path to reopen it as in `battle/DistributedBattleBaseAI.py:1054-1063`. |
| Call a friend for battle help | Missing | `world/battle.cpp` offers NPC SOS cards only. The player SOS request in `battle/DistributedBattleBaseAI.py:1028` needs a friend target. |
| Trolley Play Again | Missing | `ui/minigame_purchase_panel.cpp:147` offers exit without `shtiker/PurchaseManagerAI.py:173`'s repeat ride request. Trolley Tracks voting is separate. |

## Playground activities and character events

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Picnic basket seats | Missing | No join or leave action as in `safezone/DistributedPicnicBasket.py:118,278`. `hood/OZHoodDataAI.py:49,149,175` creates baskets separately from game tables. |
| Melodyland piano | Missing | No floor trigger, speed or direction control from `safezone/DistributedMMPiano.py:99-111` and `safezone/DistributedMMPianoAI.py:27,37`. The pinned startup in `hood/MMHoodDataAI.py:19-30` does not spawn a piano. |
| Playground laff treasure pickup | Implemented | `main.cpp:3586-3593` requests a grab on contact. Stock `safezone/DistributedSZTreasureAI.py:8-22` checks laff and applies healing. |
| Classic character walks and speech | Implemented | `net/client.cpp` decodes walk and chat events. `world/cchar.cpp:519-567,640-651` and `main.cpp:3316,3768,4560` run paths and show speech balloons. These are character events, separate from looping scenery in `world/anim_props.cpp`. |
| Emotes | Implemented | `main.cpp:2297-2318,2896` starts an allowed emote from the menu, plays the clip and sends its end. |

## Book records and banking

| Feature | Status | Client evidence and gap against stock |
|---|---|---|
| Gag inventory, training frames and experience | Implemented | `ui/book_pages/page_inventory.cpp:17-40` passes counts, XP and the training mask to `ui/gag_table.cpp:26-84`. `net/client_book.cpp:80` reads track progress. |
| Kart history and trophies | Implemented | `net/client_book.cpp:183-198` and `ui/book_pages/page_trophies.cpp:42-62` show tickets, qualifications, wins, Grand Prix wins and earned cups. |
| Golf trophies and cups | Implemented | `net/client_book.cpp` decodes golf history. `ui/book_pages/page_trophies.cpp:64-86` derives trophies, championship cups and course statistics. |
| Estate bank transfers | Missing | The clerk shows the balance, but no deposit or withdrawal controls match `estate/BankGUI.py` in `world/estate.cpp` or the native panels. |
