#include "net/racing_state.h" // ---- racing2 ----
#include "net/pairing_answers.h" // qafix: ordered card answers
// Astron/Open Toontown protocol client: the login -> avatar -> zone state
// machine and the remote-toon table the game reads (AGENTS.md section 2,
// "Network"; milestones M3.1-M3.4).
//
// Usage from the main loop (main thread only; nothing here is thread safe):
//
//     static tt::net::Connection gConn;     // owns the net thread + rings
//     static tt::net::Client gNet;
//     gConn.init();                         // once (socInit, thread, 144 KB rings)
//     gNet.start(gConn, cfg);               // once (allocates the 64 KB rx buffer)
//     every frame:  gNet.update(nowMs);  while (gNet.pollEvent(ev)) {...}
//                   if (gNet.inZone()) { gNet.sendPosHpr(...) at 5 Hz while moving,
//                                        gNet.sendStop() when stopping, ... }
//     exit:         gNet.stop(); gConn.shutdown();
//
// The client reconnects with exponential backoff (1 s .. 30 s) on connection
// loss, eject or timeout, and redoes the whole HELLO/login/zone sequence.
//
// Avatar selection has two modes (ClientConfig::manualAvatar):
//   automatic (default; the autotest and tools/nettest use it): play the toon in
//       cfg.slot, or create cfg.dna when the account is empty.
//   manual (the front end, source/game/front_end.*): the state machine stops in
//       State::ChooseAvatar with the account's toons exposed (numAvatars/avatarAt).
//       The UI then calls chooseAvatar(id) or createAvatar(dna, slot), or
//       disconnect() to back out to the title. After a reconnect the client
//       re-plays the toon chosen earlier without asking again.
// A toon created in this session gets TutorialManager.requestSkipTutorial once
// after requestPlayAvatar (docs/design/ui.md section 2.1, step 4), in both modes.
#pragma once

#include <cstdint>

namespace tt::golf { struct Movie; }

// ---- clerks protocol ----
#include "net/clerks_state.h"
// ---- end clerks ----
#include "game/cog_thief_logic.h"
#include "net/connection.h"
#include "net/datagram.h"
#include "net/platform_badge.h"
#include "net/quest_net.h"
#include "net/book_net.h"
#include "net/groups_logic.h"
#include "net/boss_state.h"
#include "net/cj_state.h"
// ---- cogdo protocol ----
#include "net/cogdo_state.h"
// ---- end cogdo protocol ----
#include "net/ceo_state.h"
// ---- tutorial ----
#include "world/tutorial_zones.h"
// ---- end tutorial ----

namespace tt::net {

constexpr int kDnaSize = 15;          // ToonDNA.makeNetString()
constexpr int kMaxRemoteToons = 48;   // table size; the game draws the nearest 8
constexpr int kMaxDistricts = 8;
constexpr int kMaxAvatars = 6;        // PotentialAvatar slots
constexpr int kNameLen = 32;
constexpr int kAnimLen = 24;
constexpr int kChatLen = 96;
constexpr int kEventQueue = 256;

constexpr uint32_t kTtcPlayground = 2000;
constexpr uint32_t kParentHidden = 1; // OTPGlobals.SPHidden
constexpr uint32_t kParentRender = 2; // OTPGlobals.SPRender (DistributedNode.setParent)
constexpr uint32_t kParentDonaldsBoat = 3; // ToontownGlobals.SPDonaldsBoat (DistributedBoat.generate)

struct RemoteToon {
    uint32_t doId;
    uint32_t parentId, zoneId;
    char name[kNameLen];
    uint8_t dna[kDnaSize]; // ToonDNA net string (valid when hasDna)
    bool hasDna;
    bool moving;           // false after setSmStop
    // Latest pose, Panda units/degrees (H in [0, 360)).
    float x, y, z, h, p, r;
    uint32_t sampleMs;     // local clock time the pose was sampled on the sender
    uint32_t lastUpdateTick; // local clock time we received it (nowMs passed to update)
    char animState[kAnimLen]; // "neutral", "run", "walk", "Happy", ...
    float animRate;
    int16_t emoteId, emoteStamp;
    uint32_t emoteMs, emoteSerial;
    uint32_t parentToken;  // setParent: 3 = Donald's boat (pose is boat-local), 2 = render, 1 = hidden, 0 = unset
    char chat[kChatLen];   // last setTalk text (empty when the last chat was SpeedChat)
    int32_t scIndex;       // last setSC phrase index, or -1 when the last chat was typed
    uint32_t chatMs;
    int16_t hp, maxHp;     // broadcast setHp/setMaxHp (friends detail panel); 0 until received
    int8_t cogIndex;       // setCogIndex: the department of its Cog suit, -1 when not disguised
    uint8_t cogTypes[4];   // setCogTypes / setCogParts (required broadcast): which suit it wears
    uint8_t cogLevels[4];  // setCogLevels: its disguise nametag's level - 1
    uint32_t cogParts[4];
    // Transition fields (setTunnelIn / setTunnelOut)
    float tunnelStartX, tunnelStartY;
    float tunnelEndX;
    float tunnelX, tunnelY, tunnelZ, tunnelH;
    int16_t tunnelTs;
    bool active;
};

enum class EventType : uint8_t {
    Spawn,        // a remote toon entered our zone (fields already filled)
    Despawn,      // left; the RemoteToon slot is no longer valid
    Pose,         // new position sample (also flagged: RemoteToon::lastUpdateTick)
    Emote,        // timestamped setEmoteState (RemoteToon emote fields)
    Anim,         // animState/animRate changed
    TunnelIn,     // remote toon arrived through tunnel (setTunnelIn)
    TunnelOut,    // remote toon departed through tunnel (setTunnelOut)
    Name,
    Dna,
    Chat,         // RemoteToon::chat updated
    EnteredZone,  // we are in the playground and may send movement
    LeftZone,     // connection lost or ejected; all remote toons were despawned
    NpcSpawn,     // an NPC toon generated (npcs(); doId)
    NpcDespawn,
    TreasureSpawn, // a treasure generated (treasures(); doId)
    TreasureGone,  // grabbed or deleted
    Stats,         // our laff/jellybeans changed (ownStats())
    CCharSpawn,    // a classic character generated (findCChar(doId))
    CCharWalk,     // setWalk: new path leg (CChar src/dst/walkStartMs)
    CCharChat,     // setChat: chatter message (category, msgIndex, avatarDoId)
    CCharGone,
    BoatSpawn,     // Donald's Dock DistributedBoat generated (boat())
    BoatState,     // setState: new BoatState + stateStartMs
    BoatGone,
    SuitSpawn,     // a street cog generated (findSuit(doId)); fields filled
    SuitUpdate,    // path endpoints / position / state / hp changed
    SuitGone,      // left our interest or deleted; the Suit slot is no longer valid
    SuitPlannerUp, // a DistributedSuitPlanner generated (suitPlannerZone(doId))
    ShopMovie,     // a gag shop clerk sent setMovie (shopMovie(); doId = clerk)
    TailorMovie,   // a clothing-store tailor sent setMovie (tailorMovie(); doId = tailor)
    // ---- fishing (docs/design/fishing.md) ----
    FishPondUp,     // a DistributedFishingPond generated (fishingPond())
    FishSpotSpawn,  // a DistributedFishingSpot generated (findFishSpot(doId))
    FishSpotGone,
    FishOccupied,   // setOccupied: FishingSpot::occupant changed (0 = free)
    FishMovie,      // setMovie on a spot: lastFishMovie()
    FishReject,     // rejectEnter: the AI refused our requestEnter
    FishSold,       // sellFishComplete (fishSellResult())
    FishStats,      // our rod / fish tank changed (ownFish())
    // ---- battle events (docs/design/combat.md sections 4-7); doId = the battle's doId ----
    BattleSpawn,      // a DistributedBattle generated (findBattle(doId)); members and state are filled
    BattleMembers,    // setMembers changed
    BattleState,      // setState (name, timestamp)
    BattleMovie,      // setMovie with movieHasBeenMade = 1 (the decoded round is in Battle::movie)
    BattleExperience, // setBattleExperience (Battle::exp)
    BattleAdjust,     // adjust(ts): move to the new slots, then adjustDone
    BattleGone,       // the battle object left our interest or was deleted
    CogBuildingUp,     // DistributedBuilding generated
    CogBuildingState,  // building state/data/victors changed
    CogElevatorUp,     // DistributedElevator generated or updated
    CogInteriorUp,     // DistributedSuitInterior generated or updated
    CogInteriorState,  // floor interior state/lists changed
    CogInteriorGone,
    CogBuildingGone,
    LevelUp,          // a DistributedLevel (factory, mint/stage/country club room) generated
    LevelState,       // ... a field of it changed (setZoneIds, setDefeated, ...)
    LevelGone,
    FacilityUp,       // DistributedMint / Stage / CountryClub (the floor) generated or changed
    FacilityGone,
    FacilityNextFloor, // setStageZone / setCountryClubZone (arg: the next floor's zone); the AI
                       // deletes the floor object right after, so the zone travels in the event
    LevelSuitUp,      // DistributedFactorySuit / MintSuit / StageSuit generated (client_level.cpp)
    LevelSuitState,   // setConfrontToon / setReturn / setHP / setReserve ...
    LevelSuitGone,
    LevelBlockerState, // BattleBlocker generated or changed
    EstateManagerUp, EstateZone, EstateUp, EstateState, HouseUp, HouseState,
    HouseInteriorUp, FurnitureUp, FurnitureState, PetUp, PetState, EstateGone, PetGone,
    ClosetUp, ClosetGone, MailboxUp, BankUp,
    BattleJoinDenied, // denyLocalToonJoin
    SuitDenied,       // DistributedSuit.denyBattle (doId = the cog we bumped into)
    SuitBrushOff,     // setBrushOff: the cog says no (doId = the cog)
    // ---- trolley and minigames (docs/design/trolley.md); Event::arg carries the extra value ----
    TrolleyUp,          // the playground's DistributedTrolley generated (trolley())
    TrolleyState,       // setState: trolley()->state / stateStartMs changed
    TrolleyFill,        // fillSlotN(avId != 0): doId = avId, arg = seat index 0..3
    TrolleyEmpty,       // emptySlotN(avId != 0): doId = avId, arg = seat index
    TrolleyReject,      // rejectBoard (we could not board)
    TrolleyMinigameZone, // setMinigameZone: doId = dynamic zone id, arg = minigame id
    TrolleyGone,
    GolfKartUp, GolfKartState, GolfZone,
    GolfCourseUp, GolfCourseState, GolfHoleUp, GolfHoleState,
    GolfCourseExit,     // local exit, doId = course even after its object leaves
    MinigameUp,         // a DistributedMinigame (any game) generated (minigame())
    MinigameReady,      // setGameReady
    // [interior life]
    HQLeaderboard,
    HQTutorial,
    KnockKnockInteract,
    KnockKnockState,
    KnockKnockGone,
    // [end interior life]
    MinigameStart,      // setGameStart (minigame()->gameStartMs)
    MinigameExit,       // setGameExit
    MinigameAbort,      // setGameAbort
    MinigameGone,
    CatchCaught,        // DistributedCatchGame.setObjectCaught: doId = avId, arg = objNum
    CatchEveryoneDone,  // DistributedCatchGame.setEveryoneDone
    CatchHitBySuit,     // DistributedCatchGame.hitBySuit from another player: doId = avId
    // ---- Cannon (DistributedCannonGame) ----
    CannonUpdatePosition,
    CannonWillFire,
    CannonLandedInWater,
    // ---- Tug of War (DistributedTugOfWarGame) ----
    TugGoSignal,
    TugStopSignal,
    TugGameType,
    TugPosition,
    TugRemoteKeyRate,
    // ---- Ring (DistributedRingGame) ----
    RingGroupResults,
    // ---- Maze (DistributedMazeGame) ----
    MazeTreasureGrabbed,
    MazeAllTreasuresTaken,
    MazeHitBySuit,
    // ---- Pairing (DistributedPairingGame) ----
    PairingOpenCardResult,
    PairingEveryoneDone,
    // ---- Diving (DistributedDivingGame) ----
    DivingTreasureGrabbed,
    DivingIncrementScore,
    DivingFishSpawn,
    DivingCrabMoving,
    DivingTreasureDropped,
    DivingPerformFishCollision,
    DivingPerformCrabCollision,
    // ---- Vine (DistributedVineGame) ----
    VineSetVineSections,
    VineSetScore,
    VineAllAtEnd,
    VineTreasureGrabbed,
    // ---- Target (DistributedTargetGame) ----
    TargetSetSeed,
    TargetRoundDone,
    TargetSingleScore,
    TargetGameDone,
    // ---- Cog Thief (DistributedCogThiefGame) ----
    CogThiefUpdateGoal,
    CogThiefCarryBarrel,
    CogThiefDropBarrel,
    CogThiefBarrelStolen,
    // ---- Two-D (DistributedTwoDGame) ----
    TwoDSetSections,
    TwoDTreasureGrabbed, // doId = avId, arg = section << 8 | treasure
    TwoDEveryoneDone,
    // ---- games2 ----
    TwoDEnemyShot,       // doId = avId, arg = section << 24 | enemy << 16 | health (clamped to 16 bits)
    TwoDVictoryScore,    // doId = avId, arg = bonus
    TwoDToonAction,      // doId = avId, arg = kTwoDShoot..kTwoDVictory (toon broadcasts)
    // ---- games2 ----
    // ---- Tag (DistributedTagGame) ----
    TagSetIt,
    TagTreasureScore,
    // ---- Pattern (DistributedPatternGame) ----
    PatternSetPattern,
    PatternSetPlayerPatterns,
    PatternRemoteButton,
    // ---- Ice (DistributedIceGame) ----
    IceMatchAndRound,
    IceNewState,
    IceTireInputs, IceFinalPositions, IceScores, // qafix: authoritative round payloads
    IceTimerStart,
    IceAvatarChoice,
    IceTreasureGrabbed,
    IcePenaltyGrabbed,
    // ---- Race (DistributedRaceGame) ----
    RaceTimerStart,
    RaceAvatarChose,
    RaceChancePositions,
    RaceServerChoices,
    // ---- Photo (DistributedPhotoGame) ----
    PhotoNewAIScore,    // doId = avId, arg = assignment << 24 | score in hundredths (games2)
    PurchaseUp,         // a PurchaseManager / NewbiePurchaseManager generated (purchase())
    PurchaseStates,     // setPlayerStates changed
    PurchaseExit,       // setPurchaseExit
    PurchaseGone,
    // ---- Goofy Speedway kart racing (docs/design/racing.md) ----
    RacingPadUp, RacingPadState, RacingBlockUp, RacingBlockState,
    RacingRaceUp, RacingRaceState, RacingVehicleUp, RacingVehicleState,
    RacingGone,
    // ---- quests (docs/design/quests.md) ----
    NpcMovie,      // an NPC setMovie arrived: pollNpcMovie() (doId = the NPC object)
    NpcFree,       // an NPC sent freeAvatar to us: leave the dialog (doId = the NPC object)
    Quests,        // ownQuests() changed
    // ---- tutorial (net/client_tutorial.cpp, docs/design/tutorial.md) ----
    TutorialEnter,    // TutorialManager.enterTutorial: tutorialZones() are set, entering the shop zone
    TutorialInterior, // DistributedTutorialInterior generated (tutorialInterior())
    DoorReply,        // a door answered our requestEnter (pollDoorReply())
    BlockerMovie,     // DistributedNPCBlocker.setMovie (pollBlockerMovie())
    // ---- end tutorial ----
    ClearSmoothing, // discard remote pose history before the next Pose (doId = toon)
};

// ---- games2 ----: EventType::TwoDToonAction arguments (DistributedTwoDGame toon broadcasts).
enum TwoDToonActionCode : int32_t { kTwoDShoot = 0, kTwoDHitByEnemy, kTwoDFellDown, kTwoDSquished, kTwoDVictory };
// ---- games2 ----

struct Event {
    EventType type;
    uint32_t doId;
    int32_t arg = 0;
};

enum class State : uint8_t {
    Idle, Connecting, Hello, Login, Districts, AvatarList, ChooseAvatar, CreateAvatar, PlayAvatar,
    EnterZone, InZone, ChangingZone, Backoff, Failed,
};
const char* stateName(State s);

// NPC toons (DistributedNPCToonBase family: shopkeepers, Fisherman, Party Planners...).
// Upstream parents them to the zone node npc_origin_<posIndex> (Fisherman:
// npc_fisherman_origin_<posIndex>; Party Planner: party_person_left/right by parity).
struct NpcToon {
    uint32_t doId;
    uint16_t classId;
    char name[kNameLen];
    uint8_t dna[kDnaSize];
    bool hasDna;
    uint8_t posIndex;
    bool questGiver;   // DistributedNPCToon family: avatarEnter starts a ToonTask conversation
    bool special;      // DistributedNPCSpecialQuestGiver (its own chooseQuest/setMovie field ids)
    bool active;
};
constexpr int kMaxNpcs = 16;

// Treasures (DistributedTreasure family): walk into one to grab it (+laff).
struct Treasure {
    uint32_t doId;
    uint16_t classId; // DistributedTTTreasure, DistributedDDTreasure, ... (picks the model)
    float x, y, z;
    bool active;
};
constexpr int kMaxTreasures = 16;

// Classic characters (DistributedCCharBase family: Mickey, Minnie, ...). The class id
// picks the character; setWalk(src, dst, ts) names a leg of its walk graph.
struct CChar {
    uint32_t doId;
    uint16_t classId;
    char src[8], dst[8];
    uint32_t walkStartMs; // local plat::nowMs() at which the leg started (from ts)
    uint32_t chatCategory;
    uint32_t chatMsgIndex;
    uint32_t chatAvatarDoId;
    uint32_t chipId;
    float offsetX, offsetY;
    bool hasFollowChip;
    bool active;
};
constexpr int kMaxCChars = 4;

// Playground butterflies (DistributedButterfly; the AI spawns 24 in TTC, 36 in DG). setArea
// names the ButterflyGlobals point table; setState(state, cur, dest, flight seconds, ts):
// 1 flying cur -> dest from startMs, 2 landed on cur, 0 off.
struct Butterfly {
    uint32_t doId = 0;
    int16_t playground = 0, area = 0;
    int8_t state = 0;
    uint8_t cur = 0, dest = 0;
    float seconds = 0;
    uint32_t startMs = 0;
    bool active = false;
};
constexpr int kMaxButterflies = 40;

// Daisy Gardens' big flower (DistributedDGFlower): setHeight(z) raises it; avatarEnter /
// avatarExit (clsend) as our toon enters or leaves its trigger sphere.
struct DGFlower {
    uint32_t doId = 0;
    float height = 2.0f; // DistributedDGFlowerAI.MIN_HEIGHT, the model's start z
    uint32_t heightMs = 0;
    bool active = false;
};

// Goofy Speedway's race leader boards (DistributedLeaderBoard): setPosHpr places the text
// surface; setDisplay (a pickled (track, period, [(time, name), ...])) fills its rows.
struct GsLeaderBoard {
    static constexpr int kRows = 10;
    uint32_t doId = 0;
    float pos[3] = {}, hpr[3] = {};
    char track[48] = "Track Title";
    char period[32] = "Period Title";
    char names[kRows][72] = {};
    char times[kRows][40] = {};
    uint32_t version = 0; // bumped on every setDisplay
    bool active = false;
};
constexpr int kMaxLeaderBoards = 4;

// DistributedToonInterior (and DistributedToonHallInterior): setSavedBy, the Toons who won the
// building back (DistributedToonInterior.buildTrophy frames over the trophy_origin).
struct ToonInteriorTrophies {
    static constexpr int kMax = 8;
    struct Saved {
        uint32_t avId = 0;
        char name[32] = {};
        uint8_t dna[kDnaSize] = {};
        bool hasDna = false;
    } saved[kMax];
    uint32_t doId = 0, zoneId = 0;
    int count = 0;
    uint32_t version = 0; // bumped on every setSavedBy
    bool active = false;
};

// Donald's Dock boat (DistributedBoat, zone 1000). setState(string, int16 ts): the AI
// cycles DockedEast -10s-> SailingWest -20s-> DockedWest -10s-> SailingEast -20s-> ...
enum class BoatState : uint8_t { Off, DockedEast, SailingWest, DockedWest, SailingEast };
struct Boat {
    uint32_t doId;
    BoatState state;
    uint32_t stateStartMs; // local plat::nowMs() at which the state began (from ts)
    bool active;
};

enum class CogBuildingState : uint8_t { Unknown, Toon, Suit, BecomingSuit, BecomingToon, Other, Cogdo };
struct CogBuilding {
    bool cogdoVictory = false; // ---- cogdo: actual waitForVictorsFromCogdo state ----
    bool suitVictory = false;  // waitForVictors: a won Cog building waits for its victors
    uint32_t doId = 0, block = 0, interiorZoneId = 0;
    int8_t track = -1, difficulty = -1, numFloors = -1;
    CogBuildingState state = CogBuildingState::Unknown;
    uint32_t stateStartMs = 0;
    uint32_t victors[8] = {};
    uint8_t numVictors = 0;
    bool active = false;
};
// DistributedBuildingMgrAI makes one DistributedBuilding per DNA block in the branch zone;
// the largest street (toontown_central_2100 and friends) has 43 blocks.
constexpr int kMaxCogBuildings = 64;

struct CogElevator {
    uint32_t doId = 0, buildingDoId = 0, tripId = 0;
    char state[20] = {};
    uint32_t stateStartMs = 0;
    uint32_t slots[8] = {};
    uint8_t slotFlags[8] = {};
    uint8_t minLaff = 0;
    // Cog HQ facility elevators (factory / mint / DA office): which anchor they stand at
    // (setEntranceId, or setMintId mapped to its origin).
    uint16_t classId = 0;
    int8_t origin = -1;
    // DistributedCogKart (Bossbot HQ golf karts to the country clubs): placed by setPosHpr.
    float x = 0, y = 0, z = 0, h = 0;
    bool hasPose = false;
    uint32_t rejectAvatar = 0;
    uint8_t rejectReason = 0;
    uint32_t rejectSerial = 0;
    bool active = false;
};
// Every suit building and field office on a street has an exterior elevator.
constexpr int kMaxCogElevators = 32;

struct CogInterior {
    uint32_t doId = 0, zoneId = 0, extZoneId = 0, buildingDoId = 0;
    int8_t numFloors = 0;
    uint32_t toons[8] = {};
    uint8_t numToons = 0;
    uint32_t suits[8] = {};
    uint32_t suitLevels[8] = {};
    uint16_t suitHp[8] = {};
    uint8_t numSuits = 0;
    char state[24] = {};
    uint32_t stateStartMs = 0;
    bool active = false;
};
constexpr int kMaxCogInteriors = 2;

// ---- facility levels (client_level.cpp, docs/design/levels.md) ----
// A DistributedLevel: the Sellbot factory, or one room of a mint / stage / country club floor.
struct LevelObj {
    uint32_t doId = 0, levelZoneId = 0, startMs = 0;
    uint16_t classId = 0;
    uint16_t levelId = 0;    // DistributedFactory.setFactoryId, or a room's setRoomId
    uint16_t facilityId = 0; // a room's setMintId / setStageId / setCountryClubId
    uint8_t roomNum = 0;     // a room's setRoomNum: its index among the floor's rooms and hallways
    uint32_t zoneIds[128] = {};
    uint16_t numZones = 0;
    uint32_t suits[32] = {};
    uint8_t numSuits = 0;
    uint32_t reserveSuits[32] = {};
    uint8_t numReserveSuits = 0;
    uint8_t entranceId = 0; // DistributedLevel.setEntranceId (entrancePoint entities' entranceId)
    uint32_t playerIds[4] = {}; // DistributedLevel.setPlayerIds: entrance placement order
    uint8_t numPlayers = 0;
    uint32_t confronted = 0; // setForemanConfronted / setBossConfronted: the toon facing the boss
    bool defeated = false, active = false;
    bool isRoom() const { return facilityId != 0; }
};
constexpr int kMaxLevels = 16;
// The floor object of a multi-room facility; its rooms are LevelObjs (setRoomDoIds order).
enum class FacilityKind : uint8_t { Mint, Stage, CountryClub };
struct Facility {
    uint32_t doId = 0, zoneId = 0;
    FacilityKind kind = FacilityKind::Mint;
    uint16_t facilityId = 0, layoutIndex = 0;
    uint8_t floorNum = 0;
    uint32_t roomDoIds[kMaxLevels] = {};
    uint8_t numRooms = 0;
    bool active = false;
};
// DistributedElevatorFloor (DA offices) / DistributedClubElevator (country clubs): the elevator to
// the next floor, latched onto a room's elevatorMarker entity (setLatch: the marker's doId).
struct LevelElevator {
    uint32_t doId = 0, latch = 0;
    bool club = false;       // DistributedClubElevator (ELEVATOR_COUNTRY_CLUB timings)
    bool locked = true;      // setLocked: closed until the floor's last battle is won
    char state[16] = {};     // DistributedElevatorFSM.setState: Opening, WaitEmpty, Closing, ...
    uint32_t stateMs = 0;
    uint32_t slots[8] = {};
    bool active = false;
};
constexpr int kMaxLevelElevators = 4;

// ---- facility level Cogs and battle blockers (client_level.cpp, docs/design/levels.md) ----
// DistributedFactorySuit (and its Mint/Stage subclasses): the spec cogId names its spawn pose,
// path and battle cell in the level's TLV (world/level.*); the client walks it locally.
struct LevelSuit {
    uint32_t doId = 0, levelDoId = 0, cogId = 0;
    char name[4] = {};      // SuitDNA head code
    char dept = 0;
    int16_t levelDist = 0, hp = 0;
    uint8_t skelecog = 0;
    bool reserve = false;   // setReserve: waits off stage until it joins a battle
    bool hasDna = false;
    uint32_t confrontToon = 0; // setConfrontToon: chase this toon (0 = none)
    uint32_t returnSerial = 0; // bumped by setReturn
    uint32_t chaseSerial = 0;  // bumped by setConfrontToon
    bool active = false;
};
constexpr int kMaxLevelSuits = 64; // a whole mint / stage / country club floor
// BattleBlocker (and DistributedLaserField): a sphere of spec 'radius' at its entity; walking
// in starts the battle of its cell's cogs, or joins the running one (BattleBlocker.startBattle).
struct LevelBlocker {
    uint32_t doId = 0, levelDoId = 0, entId = 0, battleId = 0;
    uint32_t suits[8] = {};
    uint8_t numSuits = 0;
    bool blockerActive = false, finished = false, active = false;
};
constexpr int kMaxLevelBlockers = 32;
// Distributed level entities the level runtime animates (doors now; see client_level.cpp).
struct LevelEntityObj {
    uint32_t doId = 0, levelDoId = 0, entId = 0;
    uint16_t classId = 0;
    uint8_t state = 0;     // DistributedDoorEntity.setDoorState: FourState index
    uint32_t stateMs = 0;  // local time the state began (its network timestamp)
    uint16_t locks = 0;    // setLocksState: 4 bits per lock (LockBase FourState index)
    uint32_t locksMs[3] = {}; // local time each lock's state last changed
    uint8_t fromState = 0;   // DistributedLift.setStateTransition(toState -> state, fromState, ...)
    uint32_t arrivalMs = 0;  // ... arrival time (local)
    uint8_t movie = 0;       // DistributedStomper.setMovie mode (StomperGlobals STOMPER_*)
    uint32_t movieMs = 0;    // ... and its local start time
    char stateName[12] = {}; // DistributedInteractiveEntity.setState: "off" / "attract" / "playing"
    uint32_t avatarId = 0;   // setAvatarInteract: the toon on the switch; DistributedBarrelBase.setGrab
    uint32_t grabMs = 0;     // DistributedBarrelBase.setGrab: when (local)
    bool grabbedByUs = false;
    float pauseTime = 0;     // DistributedGoon.setMovie(mode -> movie, avId -> avatarId, pauseTime, ts -> movieMs)
    bool crushed = false;    // DistributedCrushableEntity.setCrushed
    uint32_t crushedMs = 0;  // when the last setCrushed arrived
    // ---- level games (world/level_games.*) ----
    uint32_t battleId = 0;
    uint32_t suits[8] = {};
    uint8_t numSuits = 0;
    bool blockerActive = false;
    bool finished = false;

    uint8_t gridNumX = 0, gridNumY = 0;
    uint8_t fieldData[144] = {};
    uint8_t fieldDataLen = 0;
    uint8_t success = 0;
    bool activeLF = true;
    char gridGame[16] = {};

    uint8_t targetHash = 0;
    bool targetSet = false; // DistributedSecurityCamera.setTarget arrived (no beam before it)

    uint8_t crateSide = 0;
    float movePos[6] = {};
    uint32_t moveAvId = 0;
    bool moving = false;
    uint32_t moveStartMs = 0;
    bool pushAccepted = false;
    bool pushRejected = false;

    float pathPts[6] = {};

    uint32_t roomDoId = 0;
    uint32_t gameStartMs = 0;
    bool gameOver = false;

    uint8_t molesWhackedTarget = 0;
    uint16_t gameDuration = 0;
    int16_t score = 0;
    bool pityWin = false;
    uint8_t gameStartSeq = 0; // setGameStart count (mole field, maze; a mole restart resends it)
    // updateMole(index, WHACKED) / reportToonHitByBomb(avId, index, ts) (DistributedMaze:
    // toonFinished(avId, place -> index, lastToon -> status)), oldest first; the reader
    // keeps its own count of moleEventSeq.
    struct MoleEvent {
        uint32_t avId; // 0: updateMole
        int8_t index;
        int8_t status;
        int32_t ts;
    } moleEvents[8] = {};
    uint16_t moleEventSeq = 0;

    uint16_t boardsLeft = 0;
    uint8_t golfJoinSeq = 0, golfDoneSeq = 0; // acceptJoin / signalDone counts
    bool golfSuccess = false;
    // Bust-a-Cog (world/bust_a_cog.*): startBoard (to us), boardCleared, helpOthers, informGag,
    // setTimerStart. Each event bumps its count; the game keeps its own.
    uint8_t bacBoard[9 * 15][3] = {}; // posX, posZ, typeIndex
    uint8_t bacBoardLen = 0;
    uint8_t bacPattern[16] = {};
    uint8_t bacPatternLen = 0;
    uint8_t bacBoardSeq = 0, bacClearedSeq = 0, bacHelpSeq = 0, bacGagSeq = 0, bacTimerSeq = 0;
    uint32_t bacHelpAvId = 0;
    uint8_t bacGagTrack = 0, bacGagLevel = 0;
    uint16_t bacTimeTotal = 0;
    uint32_t bacTimeStartMs = 0;
    uint8_t bacTotal = 0, bacClosed = 0; // scoreData
    uint32_t joinedToons[4] = {};
    uint8_t numJoinedToons = 0;
    // ---- end level games ----
    bool active = false;
};
constexpr int kMaxLevelEntities = 128;
// ---- end facility levels ----

struct EstateHouse {
    uint32_t doId = 0, avatarId = 0;
    char name[kNameLen] = {};
    uint8_t pos = 0, type = 0, gardenPos = 0, color = 0;
    bool active = false;
};
constexpr int kMaxEstateHouses = 6;
struct Estate {
    uint32_t doId = 0, zoneId = 0;
    uint8_t estateType = 0, closestHouse = 0xff;
    uint32_t slotToons[kMaxEstateHouses] = {};
    EstateHouse houses[kMaxEstateHouses] = {};
    bool ready = false, active = false;
};
struct HouseInterior {
    uint32_t doId = 0, houseId = 0;
    uint8_t houseIndex = 0;
    bool active = false;
};
struct EstateFurniture {
    uint32_t doId = 0, itemId = 0;
    float x = 0, y = 0, z = 0, h = 0, p = 0, r = 0;
    uint8_t mode = 0;
    bool active = false;
};
constexpr int kMaxEstateFurniture = 48;
struct Pet {
    uint32_t doId = 0, ownerId = 0, traitSeed = 0, safeZone = 0;
    char name[kNameLen] = {};
    int8_t head = -1, ears = -1, nose = -1, tail = -1, body = 0, color = 0, colorScale = 4,
           eyeColor = 0, gender = 0;
    float x = 0, y = 0, z = 0, h = 0;
    bool active = false;
};
constexpr int kMaxPets = 8;
struct Closet {
    uint32_t doId = 0, ownerId = 0;
    bool active = false;
};
// Street cogs (DistributedSuit; docs/design/combat.md section 3). The AI never broadcasts a
// position: it sends the endpoints of a path through the street's suit graph, the leg the
// path was at and when, and a path state. source/world/suits.* rebuilds the walk.
struct Suit {
    uint32_t doId;
    uint32_t zoneId;        // visgroup zone it is in now (setLocation)
    char name[4];           // SuitDNA head code ("f", "tbc", ...); "" until setDNAString
    char dept;              // 'c' 'l' 'm' 's'
    int16_t levelDist;      // setLevelDist: level index into the suit's hp/level tables
    int16_t hp;
    uint8_t skelecog, skeleRevives;
    uint32_t spDoId;        // the suit planner that owns it
    uint16_t pathStart, pathEnd, pathMinLen, pathMaxLen; // setPathEndpoints (DNA point indices)
    uint16_t pathIndex;     // setPathPosition: leg index ...
    uint32_t pathPosMs;     // ... that was current at this local plat::nowMs()
    int8_t pathState;       // 0 stop, 1 walk, 2 fly away, 3 battle, 4 victory dance then fly away
    bool hasDna;
    bool active;
    // ---- tutorial ----
    bool tutorial;          // DistributedTutorialSuit: walks its own loop (world/tutorial.*), no path
    // ---- end tutorial ----
};
constexpr int kMaxSuits = 96; // the VP generates ~36 at once, the CFO 75 (cogs and skelecogs per round plus reserves)
struct SuitPlanner {
    uint32_t doId;
    uint32_t zoneId;        // DistributedSuitPlanner.setZoneId: the street branch (2100, ...)
    bool active;
};
constexpr int kMaxSuitPlanners = 2;

// ---- shop (gag shop clerks; docs/design/shop.md) ----
// NPCToons.PURCHASE_MOVIE_* modes of DistributedNPCClerk.setMovie(mode, npcId, avId, timestamp).
constexpr uint8_t kPurchaseMovieClear = 0;
constexpr uint8_t kPurchaseMovieStart = 1;
constexpr uint8_t kPurchaseMovieComplete = 2;
constexpr uint8_t kPurchaseMovieNoMoney = 3;
constexpr uint8_t kPurchaseMovieTimeout = 8;
constexpr uint32_t kPurchaseCountdownMs = 120000; // PurchaseManagerConstants.PURCHASE_COUNTDOWN_TIME
constexpr uint32_t kClerkCountdownMs = 120000; // NPCToons.CLERK_COUNTDOWN_TIME
// Latest setMovie of the clerk we are dealing with (only movies about us or CLEAR are kept).
struct ShopMovie {
    uint32_t clerkDoId = 0;
    uint8_t mode = kPurchaseMovieClear;
    uint32_t npcId = 0;
    uint32_t avId = 0;
    uint32_t deadlineMs = 0; // local clock: START time + kClerkCountdownMs (the AI times out then)
    uint32_t seq = 0;        // bumps on every setMovie
};
// NPCToons.PURCHASE_MOVIE_* modes of DistributedNPCTailor.setMovie(mode, npcId, avId, timestamp).
constexpr uint8_t kTailorMovieClear = 0;
constexpr uint8_t kTailorMovieStart = 1;
constexpr uint8_t kTailorMovieComplete = 2;
constexpr uint8_t kTailorMovieNoMoney = 3;
constexpr uint8_t kTailorMovieTimeout = 8;
constexpr uint8_t kTailorMovieStartBrowse = 9;
constexpr uint8_t kTailorMovieStartNoRoom = 10;
constexpr uint32_t kTailorCountdownMs = 300000; // NPCToons.TAILOR_COUNTDOWN_TIME
constexpr uint8_t kTailorWhichShirt = 1;  // ClosetGlobals.SHIRT
constexpr uint8_t kTailorWhichShorts = 2; // ClosetGlobals.SHORTS
struct TailorMovie {
    uint32_t tailorDoId = 0;
    uint8_t mode = kTailorMovieClear;
    uint32_t npcId = 0;
    uint32_t avId = 0;
    uint32_t deadlineMs = 0;
    uint32_t seq = 0;
};
// ---- fishing (DistributedFishingPond / DistributedFishingSpot; docs/design/fishing.md) ----
// The ponds and spots are generated by the AI in the playground zone. Stock Open Toontown
// (sv1.0.47.38) generates ponds only: findFishingSpots() is a TODO and DistributedFishingSpotAI
// is an empty class, so against it no spot ever arrives and source/world/fishing.* runs its
// local mode. Everything below is exercised only when a server provides spots.
struct FishingPond {
    uint32_t doId;
    uint32_t area; // setArea: the canonical zone id of the pond (2000 for the TTC playground)
    bool active;
};
struct FishingSpot {
    uint32_t doId;
    uint32_t pondDoId;
    float x, y, z, h, p, r; // setPosHpr (zone space, Panda degrees)
    uint32_t occupant;      // avatar doId, 0 = free (setOccupied)
    bool active;
};
constexpr int kMaxFishSpots = 8;
// FishGlobals movie modes / item codes (toontown/fishing/FishGlobals.py:6-20).
enum FishMode : uint8_t { kFishNoMovie = 0, kFishEnterMovie, kFishExitMovie, kFishCastMovie, kFishPullInMovie };
enum FishCode : uint8_t {
    kFishNothing = 0, kFishQuestItem = 1, kFishItem = 2, kFishJellybean = 3, kFishBoot = 4, kFishGag = 5,
    kFishOverTankLimit = 8, kFishItemNewEntry = 9, kFishItemNewRecord = 10,
};
struct FishMovieMsg {
    uint32_t spotDoId;
    uint8_t mode, code;
    uint16_t item1, item2, item3; // PullIn: fish (genus, species, weight in ounces) / jellybean amount in item1
    float power;                  // 0..1 (CastMovie)
    float heading;                // degrees, local to the spot (CastMovie)
    uint32_t seq;                 // increments with every message
};
// Owner-view fishing data of our toon (setFishingRod / setMaxFishTank / setFishTank).
constexpr int kMaxFishTank = 40;
struct OwnFish {
    uint8_t rod = 0;
    uint8_t maxTank = 20;
    uint8_t tankCount = 0;
    uint8_t genus[kMaxFishTank] = {};
    uint8_t species[kMaxFishTank] = {};
    uint16_t weight[kMaxFishTank] = {}; // ounces
};
// ---- street battles: DistributedBattle (docs/design/combat.md sections 4 to 7) ----
// Members are stored by index into suits[] / toons[] (doIds); the role lists are bit masks
// over those indices (setMembers sends each as a string of digits).
constexpr int kBattleSuits = 4;
constexpr int kBattleToons = 4;
constexpr int kMaxBattles = 4;     // our fight plus whatever is in sight
constexpr int kMaxDeathGroups = 8; // setBattleExperience deathList: 4 bytes each

enum class BattleStateId : uint8_t {
    None, Off, FaceOff, WaitForJoin, WaitForInput, MakeMovie, PlayMovie, Reward, Resume, Other,
};

// One toon attack of setMovie: toonIdx (index into BattleMovie::toons), track/level
// (ToontownBattleGlobals; -1 = no attack, -3 = pass), target (suit index, toon index for heals,
// -1 = group), the damage per suit (index = suit index into BattleMovie::suits) and the suits
// (bit per index) that died from it.
struct BattleToonAttack {
    int8_t toonIdx, track, level;
    int32_t target;
    int16_t hp[kBattleSuits];
    uint8_t numHp;
    int16_t accBonus, hpBonus;
    int8_t died, revive;
};
// One suit attack of setMovie: suitIdx, attack (index into that cog's attack list, -1 = none), the
// target toon index (-1 = all), damage per toon index, bit per toon index that died.
struct BattleSuitAttack {
    int8_t suitIdx, attack, target;
    int16_t hp[kBattleToons];
    uint8_t numHp;
    int8_t toonDied, beforeToons, taunt;
};
struct BattleMovie {
    bool active;
    uint8_t numToons, numSuits;
    uint32_t toons[kBattleToons], suits[kBattleSuits];
    BattleToonAttack toonAttacks[4];
    BattleSuitAttack suitAttacks[4];
};
struct BattleExpToon {
    int32_t id;                // -1 = empty block
    int16_t origExp[7], earnedExp[7];
};
struct BattleExperience {
    BattleExpToon toons[4];
    uint8_t numDeathGroups;
    uint8_t deaths[kMaxDeathGroups][4]; // suitHeadTypes index, level, toon bits, flags
};
struct Battle {
    // DistributedBattleFinal adds boss ownership and an independent reserve barrier.
    uint32_t bossId;
    uint8_t bossRound;
    uint8_t bossSide;
    BossBarrier bossBarriers[BossState::kMaxBarriers];
    int numBossBarriers;
    uint32_t doId;
    uint32_t zoneId;
    uint32_t levelDoId;        // setLevelDoId: facility battles (DistributedLevelBattle), else 0
    uint32_t battleCellId;     // setBattleCellId: the level spec battle cell it sits on
    float x, y, z;             // setPosition: the battle cell
    float sx, sy, sz;          // setInitialSuitPos: where the first cog touched us
    BattleStateId state;
    char stateName[20];
    uint32_t stateMs;          // local plat::nowMs() the state began (from its timestamp)
    uint32_t stateSeq;         // bumped by every setState
    uint8_t numSuits, numToons;
    uint32_t suits[kBattleSuits];
    uint32_t toons[kBattleToons];
    uint8_t suitsJoining, suitsPending, suitsActive, suitsLured; // masks over suits[]
    int8_t suitTrap[kBattleSuits];                               // trap level, -1 = none
    uint8_t toonsJoining, toonsPending, toonsActive, toonsRunning; // masks over toons[]
    uint32_t membersSeq;
    BattleMovie movie;
    uint32_t movieSeq;         // bumped whenever setMovie arrives with an active movie
    BattleExperience exp;
    uint32_t expSeq;
    // setChosenToonAttacks (sent after every requestAttack while choosing): each active toon's
    // pick, for TownBattleToonPanel. Track as the AI sends it: -1 none, -2 un-chose, 0..6 a gag,
    // 98 PASS, 99 / 97 / 96 SOS, 100 FIRE. chosenStateSeq = stateSeq it arrived under.
    uint8_t numChosen;
    uint32_t chosenIds[kBattleToons];
    int16_t chosenTrack[kBattleToons], chosenLevel[kBattleToons];
    uint32_t chosenStateSeq;
    uint32_t adjustSeq;
    uint32_t adjustMs;         // local time of the last adjust(ts)
    bool active;
};
// ---- trolley and minigame objects (docs/design/trolley.md) ----
// DistributedTrolley (class 86): one per playground, in the hood zone. setState(string, ts)
// moves it through entering -> waitEmpty -> waitCountdown -> leaving; fillSlotN/emptySlotN
// seat up to four toons. `slot` holds the avatar sitting (or still climbing out) in each seat.
enum class TrolleyState : uint8_t { Off, Entering, WaitEmpty, WaitCountdown, Leaving };
constexpr int kTrolleySeats = 4;
struct Trolley {
    uint32_t doId;
    TrolleyState state;
    uint32_t stateStartMs; // local plat::nowMs() at which the state began (from ts)
    uint32_t slot[kTrolleySeats];
    bool active;
};
constexpr int kGolfSeats = 4;
constexpr int kGolfMaxGolfers = 4;
// GZHoodDataAI makes one DistributedGolfKart per DNA golf_kart_<course>_<n> node (nine).
constexpr int kMaxGolfKarts = 9;
struct GolfKart {
    uint32_t doId = 0, golfZone = 0;
    int8_t courseId = -1;
    float x = 0, y = 0, z = 0, h = 0, p = 0, r = 0;
    int16_t color[3] = {255, 255, 255}; // setColor (required)
    uint32_t slots[kGolfSeats] = {};
    char state[20] = {};
    uint32_t stateMs = 0;
    bool active = false;
};
struct GolfCourse {
    uint32_t doId = 0, currentHoleDoId = 0;
    int8_t courseId = -1, currentHole = -1;
    uint32_t golfers[kGolfMaxGolfers] = {};
    int numGolfers = 0;
    int16_t scores[kGolfMaxGolfers] = {};
    int numScores = 0;
    int8_t numHoles = 0, par = 0;
    bool reward = false, exiting = false, active = false;
};
constexpr uint16_t kGolfMovieSamples = 120, kGolfSpinSamples = 80;
struct GolfSample {
    uint16_t frame;
    float x, y, z;
};
struct GolfHole {
    uint32_t doId = 0, courseDoId = 0;
    int8_t holeId = -1;
    uint32_t cycleLengthMs = 10000;
    uint32_t golfers[kGolfMaxGolfers] = {};
    int numGolfers = 0, currentGolfer = 0;
    uint8_t tee = 0;
    float ballX = 0, ballY = 0, ballZ = 0;
    // assignRecordSwing is sent only to the elected recorder.  The native client
    // records the supplied shot and answers with ballMovie2AI; it never invents
    // ballInHole.
    uint32_t recordAvatar = 0, recordCycleMs = 0, recordSeq = 0;
    float recordDirX = 0, recordDirY = 0;
    int32_t recordPower = 0;
    uint16_t recordCommonBytes = 0;
    uint8_t recordCommon[512] = {};
    bool recordPending = false, choosingTee = false, turnOpen = false;
    uint32_t swingSeq = 0, movieAvatar = 0;
    GolfSample path[kGolfMovieSamples] = {}, spin[kGolfSpinSamples] = {};
    uint16_t pathCount = 0, spinCount = 0;
    uint16_t ballInFrame = 0, touchedFrame = 0, firstTouchedFrame = 0;
    bool active = false;
};
// DistributedMinigame (any of the 17 games; the DO lives in the dynamic zone the trolley
// handed us). Game-specific required fields are skipped through the generated tables.
constexpr int kMinigamePlayers = 4;
constexpr int32_t kNoDifficultyOverride = 2147483647; // MinigameGlobals.NoDifficultyOverride
struct Minigame {
    uint32_t doId;
    uint16_t classId;
    uint32_t participants[kMinigamePlayers];
    int numParticipants;
    uint32_t trolleyZone;
    int32_t difficultyOverride; // raw int32 (value / 65536), kNoDifficultyOverride when unset
    int32_t zoneOverride;       // -1 = none
    bool gameReady;
    bool started;
    uint32_t gameStartMs;       // local plat::nowMs() of setGameStart's timestamp
    bool exitMsg;
    bool aborted;
    bool active;

    // ---- game-specific minigame state ----
    // MinigameGlobals.getSafezoneId / getDifficulty, including forced games.
    uint32_t safezone() const {
        return zoneOverride > 0 ? uint32_t(zoneOverride) : trolleyZone / 1000 * 1000;
    }
    float difficulty() const {
        if (difficultyOverride != kNoDifficultyOverride) return difficultyOverride / 65536.0f;
        constexpr uint32_t zones[] = {2000, 1000, 5000, 4000, 3000, 9000};
        for (int i = 0; i < 6; ++i)
            if (zones[i] == safezone()) return i / 5.0f;
        return 0;
    }

    // Cannon:
    float cannonZRot[kMinigamePlayers] = {};
    // Every cannon starts at CANNON_ANGLE_MIN (cannonPositionDict = [0, ANGLE_MIN], DistributedCannonGame.py).
    float cannonAngle[kMinigamePlayers] = {10.0f, 10.0f, 10.0f, 10.0f};
    float cannonFireTime[kMinigamePlayers] = {};
    float cannonLandTime = 0.0f;
    uint32_t cannonLandedAv = 0;
    // true once setCannonWillFire arrived for the participant (DistributedCannonGame.cannonPositionDict)
    bool cannonFired[kMinigamePlayers] = {};

    // Tug of War:
    enum class TugResult { None, Win, Loss, Tie };
    TugResult tugResult = TugResult::None;
    bool tugTypeReceived = false;
    uint8_t tugGameType = 0;
    uint8_t tugSuitType = 1;
    float tugOffsets[kMinigamePlayers] = {};
    float tugSuitOffset = 0.0f;
    bool tugGo = false;
    bool tugStopped = false;

    // Ring:
    int16_t ringTimeBase = 0;
    int8_t ringColorIndices[4] = {-1, -1, -1, -1};
    uint8_t ringGroupResult = 0;

    // Maze:
    uint32_t mazeGrabbedAv = 0;
    uint32_t mazeGrabbedTreasure = 0;
    bool mazeAllTaken = false;

    // Pairing:
    // ---- qafix: per-message payloads, consumed once by PairingGame ----
    PairingAnswers pairingAnswers;
    // ---- end qafix ----
    uint32_t pairingDeckSeed = 0;
    uint8_t pairingMaxOpenCards = 2;
    int16_t pairingCardToTurnUp = -1;
    uint32_t pairingOpenAvId = 0;
    int16_t pairingMatchingCard = -1;
    int8_t pairingPoints = 0;
    int16_t pairingCardsToTurnDown[4] = {-1, -1, -1, -1};
    int pairingTurnDownCount = 0;
    bool pairingEveryoneDone = false;

    // Diving:
    uint32_t divingGrabbedAv = 0;
    uint32_t divingGrabbedChest = 0;
    uint32_t divingScoreAv = 0;
    uint32_t divingScoreNewSpot = 0;
    int16_t divingFishSpawnTs = 0;
    uint32_t divingFishSpawnCode = 0;
    uint32_t divingFishSpawnerId = 0;
    uint16_t divingFishSpawnOffset = 0;
    uint32_t divingCrabId = 0;
    int8_t divingCrabRand1 = 0;
    int8_t divingCrabRand2 = 0;
    int16_t divingCrabX = 0;
    int8_t divingCrabDir = 0;

    // Vine:
    uint8_t vineSections[8] = {};
    int vineSectionCount = 0;
    uint32_t vineScoreAv = 0;
    uint32_t vineScoreVal = 0;
    bool vineAllAtEnd = false;
    uint32_t vineGrabbedAv = 0;
    uint32_t vineGrabbedTreasure = 0;
    // The reported state of every participant (DistributedVineGame.toonInfo), by participant index:
    // setNewVine / setNewVineT (attached), setJumpingFromVine, setFallingFromVine and setFallingFromMidair.
    // arrivalMs is the local time the message arrived; the poses are extrapolated from it.
    struct VineRemote {
        enum class Mode : uint8_t { None, Attached, Jumping, Falling };
        Mode mode = Mode::None;
        int8_t vineIndex = -1;
        float vineT = 0.0f;
        int8_t climbDir = 0;
        bool facingRight = true;
        float posX = 0.0f, posZ = 0.0f, velX = 0.0f, velZ = 0.0f;
        uint32_t arrivalMs = 0;
    };
    VineRemote vineRemote[kMinigamePlayers];

    // Target:
    uint32_t targetSeed = 0;
    bool targetSeedReceived = false;
    bool targetRoundDone = false;
    uint16_t targetSingleScore = 0;
    uint32_t targetSingleAvId = 0;
    bool targetGameDone = false;

    // Cog Thief:
    static constexpr int kThiefCapacity = 64;
    cogthief::Command thiefCommands[kThiefCapacity] = {};
    int thiefHead = 0, thiefCount = 0;

    // ---- games2 ----
    // Two-D: setSectionsSelected (twoDSectionInfo[]). The caps are above every
    // ToonBlitzGlobals pool (game/two_d_game.cpp checks them against two_d_tables.h).
    static constexpr int kTwoDMaxSections = 8;
    static constexpr int kTwoDMaxEnemies = 8;
    static constexpr int kTwoDMaxTreasures = 24;
    static constexpr int kTwoDMaxSpawns = 8;
    static constexpr int kTwoDMaxStompers = 8;
    struct TwoDSectionData {
        uint8_t sectionIndex = 0;
        uint8_t numEnemies = 0;
        uint8_t enemyIndices[kTwoDMaxEnemies] = {};
        uint8_t numTreasures = 0;
        uint8_t treasureIndices[kTwoDMaxTreasures] = {};
        uint8_t treasureValues[kTwoDMaxTreasures] = {};
        uint8_t numSpawns = 0;
        uint8_t spawnIndices[kTwoDMaxSpawns] = {};
        uint8_t numStompers = 0;
        uint8_t stomperIndices[kTwoDMaxStompers] = {};
    };
    TwoDSectionData twoDSections[kTwoDMaxSections] = {};
    int twoDSectionCount = 0;
    uint32_t twoDGrabbedAv = 0;
    uint8_t twoDGrabbedSection = 0;
    uint8_t twoDGrabbedTreasure = 0;
    bool twoDEveryoneDone = false;
    // ---- games2 ----

    // Tag:
    uint32_t tagItAvId = 0;
    uint16_t tagTreasureScores[kMinigamePlayers] = {};

    // Pattern:
    uint8_t patternSeq[16] = {};
    int patternSeqLen = 0;
    uint32_t patternFastestAvId = 0;
    uint32_t patternRemoteButtonAv = 0;
    uint8_t patternRemoteButtonIdx = 0;
    uint8_t patternRemoteButtonWrong = 0;

    // Ice Slide:
    int iceInputCount = 0, icePositionCount = 0, iceScoreCount = 0; // qafix
    float iceFinalPositions[4][3] = {};
    int16_t iceScores[4] = {};
    int8_t iceMatch = 0;
    int8_t iceRound = 0;
    char iceState[32] = {};
    int16_t iceTimerStart = 0;
    float iceChoicesForce[kMinigamePlayers] = {};
    float iceChoicesDir[kMinigamePlayers] = {};
    uint32_t iceGrabbedAv = 0;
    uint32_t iceGrabbedItem = 0;

    // Race:
    int16_t raceTimerStart = 0;
    uint32_t raceAvatarChose = 0;
    uint8_t raceChancePositions[kMinigamePlayers] = {};
    int8_t raceServerChoices[kMinigamePlayers * 4] = {};
    uint8_t raceServerPositions[kMinigamePlayers * 4] = {};
    int8_t raceServerRewards[kMinigamePlayers * 4] = {};
    int raceServerChoiceCount = 0;

    // Photo Fun:
    uint32_t photoScoreAv = 0;
    uint8_t photoScoreAssignment = 0;
    float photoScoreStars = 0.0f;
};
// PurchaseManager (176) / NewbiePurchaseManager (177): generated in the minigame's zone when
// the game ends. minigamePoints[i] is the payout of playerIds[i] (already added to the toon).
struct Purchase {
    uint32_t doId;
    uint16_t classId;
    uint32_t playerIds[kMinigamePlayers];
    uint8_t minigamePoints[kMinigamePlayers];
    uint8_t playerMoney[kMinigamePlayers]; // before the payout
    uint8_t playerStates[kMinigamePlayers];
    uint32_t deadlineMs; // local deadline reconstructed from PurchaseManager.setCountdown
    bool exitMsg;
    bool active;
};



// Our toon's owner-view stats (DistributedToon setHp/setMaxHp/setMoney/...).
struct OwnStats {
    int16_t hp = 15, maxHp = 15;
    int16_t money = 0, maxMoney = 40, bankMoney = 0;
    uint32_t defaultZone = 2000; // setDefaultZone: the playground a sad toon returns to
    // toonUp / takeDamage (DistributedToon.showHpText): the clamped change and when it came; the world
    // floats "+n" / "-n" over our Toon for 1.95 s
    int16_t hpTextValue = 0;
    uint32_t hpTextMs = 0;
    // Gags (owner-only DistributedToon fields; tracks in ToontownBattleGlobals order).
    uint16_t experience[7] = {};
    uint8_t inventory[7][7] = {}; // count per track, level
    uint8_t trackAccess[7] = {0, 0, 0, 0, 1, 1, 0};
    uint8_t maxCarry = 20;
    uint8_t emoteAccess[25] = {};
    bool hasEmotes = false;
    bool hasGags = false; // setInventory received
    // setTeleportAccess / setHoodsVisited, one bit per hood id / 1000 (2000 TTC = bit 2, the Cog
    // HQs 10000-13000 = bits 10-13). The Map page teleports only to hoods in teleportAccess.
    uint32_t teleportAccess = 0;
    uint32_t hoodsVisited = 1u << 2; // toon.dc default [2000]
    bool hasTeleportAccess = false;  // setTeleportAccess received (offline: no gating)
};

// ===================== friends / whispers (docs/design/friends.md) =====================
// Implemented in client_friends.cpp. Self-contained: own types, own event queue.
constexpr int kMaxFriends = 50;        // OTPGlobals.MaxFriends
constexpr int kWhisperLogLen = 16;
constexpr int kWhisperTextLen = 96;

struct FriendInfo {
    uint32_t doId;
    uint8_t code;          // FriendEntry.friendCode (bit 0 = open chat)
    bool nearby;           // visible in our interest right now (so definitely online)
    bool hasName, hasDna;  // learned from the friend's own DistributedToon this session
    char name[kNameLen];
    uint8_t dna[kDnaSize];
};

enum class RequestState : uint8_t {
    Idle,
    Checking,     // friendQuery sent, waiting for friendConsidering
    Asking,       // invitee is considering; waiting for friendResponse
    Yes, No,      // final answers
    NotAvailable, // friendConsidering 0 / no answer
    Already, Self, Ignored, NotAccepting, OtherTooMany, TooMany, Maybe,
    WentAway,     // target left our zone first
    NoManager,    // this server has no FriendManager object
};
struct FriendRequest {
    RequestState state = RequestState::Idle;
    uint32_t targetId = 0;
    char targetName[kNameLen] = {};
    int32_t context = 0;
    uint32_t sinceMs = 0;
};
// An invitation someone sent us (FriendManager.inviteeFriendQuery).
struct FriendInvite {
    bool active = false;
    uint32_t inviterId = 0;
    char name[kNameLen] = {};
    uint8_t dna[kDnaSize] = {};
    bool hasDna = false;
    int32_t context = 0;
    uint32_t sinceMs = 0;
};
enum class WhisperKind : uint8_t { SpeedChat, Custom, Emote, Typed, System, Outgoing, ToonTask };
struct Whisper {
    uint32_t fromId;       // sender (ourselves for Outgoing)
    uint32_t toId;         // recipient (ourselves for incoming)
    WhisperKind kind;
    uint16_t index;        // SpeedChat/custom/emote index (the UI decodes it); 0 for Typed/System
    char name[kNameLen];   // the other party
    char text[kWhisperTextLen]; // Typed, System and ToonTask text; empty for index-only kinds
    uint32_t ms;
};
struct TeleportResult {
    bool valid = false;
    uint32_t avId = 0;
    int8_t available = 0;  // 0 busy, 1 ok, 2 ignored
    uint32_t shardId = 0, hoodId = 0, zoneId = 0;
    uint32_t ms = 0;
};
enum class FriendEventType : uint8_t {
    ListChanged,      // setFriendsList arrived, or a friend's name/dna/nearby state changed
    InviteIn,         // pendingInvite() is set
    InviteCancelled,  // the inviter withdrew (pendingInvite() cleared)
    RequestUpdate,    // friendRequest().state changed
    Whisper,          // use whisperFor(event) to resolve the message; doId = sender
    TeleportResult,   // teleportResult() updated
    TeleportAsked,    // someone sent us teleportQuery (we answered automatically); doId = requester
    Notify,           // friendsNotify: doId = who, see notifyStatus()
};
struct FriendEvent {
    FriendEventType type;
    uint16_t logSerial;
    uint32_t doId;
};
// State (kept in Client::friends_).
struct FriendsState {
    uint32_t managerId = 0;                 // a FriendManager object we have seen (0 = none)
    FriendInfo list[kMaxFriends] = {};
    int numFriends = 0;
    FriendRequest request;
    FriendInvite invite;
    Whisper log[kWhisperLogLen] = {};
    int logHead = 0, logCount = 0;          // ring; logHead = oldest
    TeleportResult teleport;
    int8_t notifyStatus = 0;
    uint16_t logSerial = 0;
    FriendEvent events[32] = {};
    uint32_t evHead = 0, evTail = 0;
    uint32_t teleportAskId = 0;             // the toon our last teleportQuery went to
};
// ===================== end friends types =====================

struct ClientConfig {
    const char* host = "127.0.0.1";
    uint16_t port = 7198;
    const char* playToken = "dev";      // dev servers accept any token
    // ToonDNA net string: 't', head dss, torso ms, legs m, boy, shirt/sleeve/
    // shorts 0/0, arm/glove/leg/head colours 1/0/1/1. Colours must be in
    // ToonDNA.defaultBoyColorList or the AI rewrites them ("AvatarHackWarning").
    uint8_t dna[kDnaSize] = {'t', 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1};
    uint8_t slot = 0;                   // createAvatar position when the list is empty
    uint32_t zoneId = kTtcPlayground;
    // false: pick/create the toon automatically (dna/slot above). true: stop in
    // State::ChooseAvatar and wait for chooseAvatar()/createAvatar().
    bool manualAvatar = false;
    bool badges = false;
    bool groups = false;
};

struct District {
    uint32_t doId;
    char name[kNameLen];
    bool available;
    bool active;
};

// AstronLoginManagerUD nameState values (docs/design/ui.md section 2.1).
enum class NameState : uint8_t { Locked = 0, Open = 1, Pending = 2, Approved = 3, Rejected = 4 };

struct PotentialAvatar {
    uint32_t id;
    char name[kNameLen];
    uint8_t dna[kDnaSize];
    bool hasDna;           // dna holds a full 15-byte net string
    uint8_t slot;          // avPosition, 0..kMaxAvatars-1
    uint8_t nameState;     // NameState
};

class Client {
public:
    bool start(Transport& transport, const ClientConfig& cfg);
    void stop();                        // graceful CLIENT_DISCONNECT
    void update(uint32_t nowMs);        // pump messages, advance the state machine

    State state() const { return state_; }
    bool inZone() const { return state_ == State::InZone; }
    // Human-readable reason for the last failure/eject/retry ("" when none). Stays
    // set until we reach the zone or clearError(); the UI shows it as a notice.
    const char* lastError() const { return error_; }
    void clearError() { error_ = ""; }
    uint16_t lastEjectCode() const { return ejectCode_; } // 0 when the last failure was not an eject
    // Failed and will not retry (logged in elsewhere, version mismatch, ...). connect() starts over.
    bool fatal() const { return state_ == State::Failed; }
    // One-line description of what the client is doing, for a loading screen.
    const char* progressText() const;
    // Milliseconds until the next reconnect attempt (State::Backoff), else 0.
    uint32_t retryInMs() const;

    // ---- manual avatar selection (ClientConfig::manualAvatar) ----
    // The account's toons; valid from State::ChooseAvatar on (until the next reconnect).
    bool avatarListReady() const { return state_ == State::ChooseAvatar; }
    int numAvatars() const { return numAvatars_; }
    const PotentialAvatar& avatarAt(int i) const { return avatars_[i]; }
    const PotentialAvatar* avatarInSlot(uint8_t slot) const;
    // Plays one of the listed toons. Only in State::ChooseAvatar; false otherwise.
    bool chooseAvatar(uint32_t avId);
    // Creates a toon in an empty slot (< kMaxAvatars) and plays it. dna must pass
    // ToonDNA.isValidNetString (checked here: the server ejects bad DNA). Only in
    // State::ChooseAvatar; false (nothing sent) otherwise.
    bool createAvatar(const uint8_t dna[kDnaSize], uint8_t slot);

    // ---- avatar naming and management ----
    void setPendingPatternName(int16_t p1, uint8_t f1, int16_t p2, uint8_t f2,
                               int16_t p3, uint8_t f3, int16_t p4, uint8_t f4);
    void setPendingTypedName(const char* name);
    void clearPendingName();

    bool sendSetNamePattern(uint32_t avId, int16_t p1, uint8_t f1, int16_t p2, uint8_t f2,
                            int16_t p3, uint8_t f3, int16_t p4, uint8_t f4);
    bool sendSetNameTyped(uint32_t avId, const char* name);
    bool sendAcknowledgeAvatarName(uint32_t avId);
    bool sendRequestRemoveAvatar(uint32_t avId);

    int namePatternResult() const { return namePatternResult_; }
    int nameTypedResult() const { return nameTypedResult_; }
    // Graceful CLIENT_DISCONNECT and back to State::Idle (the "back to title"
    // path). Keeps the buffers; connect() starts a fresh session with the same config.
    void disconnect();
    bool connect();
    // Drop the connection and go through the normal retry path, keeping the chosen toon
    // and zone (after sleep, when the socket is known to be dead).
    void forceReconnect(const char* why);
    // ToontownGlobals.DynamicZonesBegin: zones allocated per facility floor / minigame / estate.
    static constexpr uint32_t kDynamicZonesBegin = 61000;
    // Once, after a reconnect that could not rejoin a dynamic zone: the static zone the session
    // is now in, so the world can follow (the old place is gone on the server).
    bool takeRelocation(uint32_t* zone);
    // True when the toon being played was created in this session.
    bool playingNewAvatar() const { return newAvatarId_ != 0 && newAvatarId_ == avatarId_; }
    bool tutorialSkipSent() const { return skipTutorialSent_; }
    // skipTutorialResponse: -1 not answered yet, 0 refused, 1 ok.
    int tutorialSkipResult() const { return skipTutorialResult_; }
    // ---- tutorial (net/client_tutorial.cpp, docs/design/tutorial.md) ----
    // What a toon created in this session does first. Skip (the default, and the automatic
    // mode's): TutorialManager.requestSkipTutorial, then Toontown Central. Play: the client
    // enters no zone until TutorialManager.enterTutorial names Tutorial Tom's interior
    // (ToontownClientRepository.enterTutorialQuestion -> requestTutorial).
    enum class TutorialChoice : uint8_t { Skip, Play };
    void setTutorialChoice(TutorialChoice choice);
    TutorialChoice tutorialChoice() const { return tutorialChoice_; }
    // The four dynamic zones of our tutorial (inactive before enterTutorial and after allDone).
    const world::TutorialZones& tutorialZones() const { return tutorialZones_; }
    bool inTutorial() const { return tutorialZones_.active(); }
    bool tutorialFinished() const { return tutorialDone_; }
    // TutorialManager.allDone (TutorialStreet.handleEnterTunnel -> 'stopTutorial'); the zones are
    // forgotten (ZoneUtil.overrideOff).
    bool sendTutorialAllDone();
    struct TutorialInterior {
        uint32_t doId;
        uint32_t zoneId;   // setZoneIdAndBlock (the dynamic shop zone)
        uint16_t block;
        uint32_t npcDoId;  // setTutorialNpcId: Tutorial Tom's DistributedNPCToon
        bool active;
    };
    const TutorialInterior& tutorialInterior() const { return tutorialInterior_; }
    // DistributedDoor.setOtherZoneIdAndDoId / rejectEnter(FADoorCodes), sent to us after requestEnter.
    struct DoorReply {
        uint32_t doorDoId;
        uint32_t otherZone; // the zone behind the door (dynamic in the tutorial)
        uint32_t otherDoId;
        uint8_t rejectCode; // FADoorCodes value when rejected
        bool rejected;
    };
    bool pollDoorReply(DoorReply& out);
    static constexpr uint8_t kDoorInterrupted = 255; // local only, outside FADoorCodes
    bool takeDoorAnswer(uint32_t door, bool expired, DoorReply& out);
    void queueDoorExit(uint32_t door);
    // DistributedNPCBlocker.setMovie(mode, npcId, avId, timestamp).
    struct BlockerMovie {
        uint32_t npcDoId;
        uint8_t mode; // NPCToons.BLOCKER_MOVIE_CLEAR 0 / START 1 / TIMEOUT 8
        uint32_t npcId;
        uint32_t avId;
    };
    bool pollBlockerMovie(BlockerMovie& out);
    // DistributedNPCBlocker.handleCollisionSphereEnter -> DistributedNPCToonBase.avatarEnter.
    bool sendBlockerAvatarEnter(uint32_t npcDoId);
    uint32_t tutorialSuitId() const { return tutorialSuitId_; }
    bool isTutorialBattle(uint32_t battleDoId) const { return battleDoId != 0 && battleDoId == tutorialBattleId_; }
    // ---- end tutorial ----
    uint32_t avatarId() const { return avatarId_; }
    uint32_t shardId() const { return shardId_; }
    const char* avatarName() const { return ownName_; }
    const char* avatarName(uint32_t doId) const;
    bool avatarPos(uint32_t doId, float* x, float* y, float* z) const;
    const uint8_t* avatarDna() const { return ownDna_; }
    const char* districtName() const;
    bool timeSynced() const { return timeSynced_; }

    // Remote toons (doId != ours). Iterate 0..kMaxRemoteToons and test active.
    const RemoteToon& remoteToonSlot(int i) const { return toons_[i]; }
    const RemoteToon* findToon(uint32_t doId) const;
    int numRemoteToons() const { return numToons_; }
    bool pollEvent(Event& out);
    uint32_t droppedEvents() const { return droppedEvents_; }

    // Local avatar updates (InZone only; return false otherwise). Angles in
    // degrees, positions in Panda units.
    bool sendPosHpr(float x, float y, float z, float h, float p, float r);
    bool sendStop();
    // DistributedNode.setParent on our avatar: kParentRender or kParentDonaldsBoat. The pose sent
    // afterwards must be in that parent's frame (DistributedSmoothNode).
    bool sendSetParent(uint32_t token);
    void sendCheckTeleportAccess(uint32_t hoodId); // MapPage.__buttonCallback, before a teleport
    // Our world position for chat targeting when the pose we send is parent-local.
    void setOwnWorldPos(float x, float y, float z) { ownX_ = x, ownY_ = y, ownZ_ = z; }
    // name must be a ToontownGlobals.ToonAnimStates state (e.g. "run", "jumpAirborne"), not a clip.
    bool sendAnimState(const char* name, float rate);
    bool sendSquish(uint8_t damage);
    // The network clock in seconds (ClockDelta.getRealNetworkTime(bits=32) / 100); meaningful
    // once timeSynced().
    double networkSeconds(uint32_t nowMs) const;
    // Zone change through the quiet zone (QuietZoneState): location + interest to zone 1,
    // drop the old zone's objects, then location + interest to `zoneId` (+ `visZones` for
    // streets: [branch] + visgroup vis list). Load the new zone's geometry BEFORE calling
    // (DNA-anchored objects generate as soon as the interest opens). InZone again (and an
    // EnteredZone event) when the server confirms. Only valid while inZone().
    static constexpr int kMaxVisZones = 24;
    bool changeZone(uint32_t zoneId, const uint32_t* visZones = nullptr, int numVisZones = 0);
    bool changingZone() const { return state_ == State::ChangingZone; }
    // Moving between visgroups of a street (Street.py doEnterZone): location + interest on
    // [cell] + vis zones directly, no quiet zone. Only while inZone().
    bool changeStreetCell(uint32_t cellZone, const uint16_t* visZones, int numVisZones);
    uint32_t zoneId() const { return cfg_.zoneId; }

    // SpeedChat phrase (DistributedPlayer.setSC, ownsend broadcast).
    bool sendSpeedChat(uint16_t msgIndex);
    bool sendSCToontask(uint32_t taskId, uint32_t toNpc, uint32_t progress, uint8_t msgIndex);
    bool sendEmote(int id, float multiplier=1);
    bool sendSplashEffect(float x, float y, float z);
    // ---- Transitions (source/world/transition.*, docs/design/transitions.md) ----
    bool sendTunnelOut(float startX, float startY, float x, float y, float z, float h);
    bool sendTunnelIn(float endX, float x, float y, float z, float h);
    bool sendDoorRequestEnter(uint32_t doorDoId);
    bool sendDoorRequestExit(uint32_t doorDoId);
    // ---- End Transitions ----
    // DistributedTreasure.requestGrab (clsend): the AI answers with setGrab(avId) or setReject.
    bool sendRequestGrab(uint32_t treasureDoId);

    const NpcToon& npcSlot(int i) const { return npcs_[i]; }
    const NpcToon* findNpc(uint32_t doId) const;
    const CChar* findCChar(uint32_t doId) const;
    const Butterfly& butterflySlot(int i) const { return butterflies_[i]; }
    const DGFlower* dgFlower() const { return dgFlower_.active ? &dgFlower_ : nullptr; }
    const GsLeaderBoard& leaderBoardSlot(int i) const { return leaderBoards_[i]; }
    const ToonInteriorTrophies* toonInterior() const { return toonInterior_.active ? &toonInterior_ : nullptr; }
    bool sendDGFlowerTouch(bool enter);
    const Boat* boat() const { return boat_.active ? &boat_ : nullptr; }
    // ---- cogdo protocol ----
    bool cogdoParticipant() const;
    const CogdoState* cogdoInterior() const;
    const CogdoState* cogdoGame() const;
    const CogdoState* findCogdo(uint32_t id) const;
    const CogdoState& cogdoSlot(int index) const { return cogdoObjects_[index]; }
    enum class CogdoInteriorAction { Joined, Elevator, Reserves, BarrelIntro, BarrelReward, LeaveBarrels };
    bool sendCogdoInterior(CogdoInteriorAction action);
    bool sendCogdoReady();
    bool sendCogdoVictor(uint32_t building);
    // DistributedBuilding.setVictorReady while a won Cog building waits for us (waitForVictors).
    bool sendVictorReady(uint32_t building);
    bool sendCogdoAction(uint8_t action, uint32_t data = 0);
    bool sendCogdoGag(float x, float y, float heading);
    bool sendCogdoSuit(uint8_t type, uint8_t serial, bool hitByGag);
    bool sendCogdoPickup(uint16_t index, uint8_t type = 0);
    bool sendCogdoCooler(uint8_t index);
    bool sendCogdoBarrel(uint32_t id);
    bool sendCogdoCable(uint32_t id, uint8_t sequence, float armY, float heading, const float links[3][3]);
    bool sendCogdoBag(uint32_t id, bool grab);
    enum class CogdoBagAction { Pose, Floor, Free, Initial };
    bool sendCogdoBagMotion(uint32_t id, CogdoBagAction action, float x, float y, float z, float h);
    // ---- end cogdo protocol ----
    const CogBuilding& cogBuildingSlot(int i) const { return cogBuildings_[i]; }
    const CogElevator& cogElevatorSlot(int i) const { return cogElevators_[i]; }
    const CogInterior* cogInterior() const { return cogInterior_.active ? &cogInterior_ : nullptr; }
    // ---- facility levels (client_level.cpp) ----
    const LevelObj* levelObj(uint32_t doId) const;
    const LevelObj& levelSlot(int n) const { return levels_[n]; }
    const Facility* facility() const { return facility_.active ? &facility_ : nullptr; }
    const LevelElevator& levelElevatorSlot(int n) const { return levelElevators_[n]; }
    bool sendLevelElevatorBoard(uint32_t doId); // DistributedElevatorFSM.requestBoard
    const LevelSuit& levelSuitSlot(int n) const { return levelSuits_[n]; }
    const LevelSuit* findLevelSuit(uint32_t doId) const;
    // Name / level / HP of any cog we know: a street DistributedSuit or a level cog.
    struct CogIdentity {
        char name[4];
        int16_t levelDist;
        int16_t hp;
        bool hasDna;
        bool skelecog;
    };
    bool cogIdentity(uint32_t doId, CogIdentity* out) const;
    const LevelBlocker& levelBlockerSlot(int n) const { return levelBlockers_[n]; }
    const LevelEntityObj& levelEntitySlot(int n) const { return levelEntities_[n]; }
    bool sendLevelDoorOpen(uint32_t doId); // DistributedDoorEntity.requestOpen (we bumped the door)
    bool sendLevelInteract(uint32_t doId, bool enter); // DistributedSwitch requestInteract / requestExit
    bool sendLevelOuch(uint32_t levelDoId, uint8_t penalty); // DistributedLevel.setOuch (hazard damage)
    bool sendLevelLiftRider(uint32_t doId, bool enter); // DistributedLift setAvatarEnter / setAvatarLeave
    bool sendLevelBarrelGrab(uint32_t doId);            // DistributedBarrelBase.requestGrab
    // DistributedGoon: our toon walked into its radar / landed on its head (walk-track time).
    bool sendLevelGoonBattle(uint32_t doId, float pauseTime);
    bool sendLevelGoonStunned(uint32_t doId, float pauseTime);
    // DistributedLevel.setVisibility: location stays the level zone, interest is the level zone,
    // the UberZone and the visible zones (ids from setZoneIds), like sendSetZoneMsg.
    bool setLevelVisibility(uint32_t levelZone, const uint32_t* zones, int count);
    // DistributedFactorySuit.requestBattle: pos/hpr in the cog's parent-entity space (the AI
    // only keeps them as confrontPos; level battles sit on the cog's battle cell).
    bool sendLevelSuitBattle(uint32_t doId, float x, float y, float z, float h);
    bool sendLevelSuitAlert(uint32_t doId);   // setAlert(our avId): a chase cog saw us
    bool sendLevelSuitStrayed(uint32_t doId); // setStrayed: chased more than 10 from its spawn
    // ---- level games (world/level_games.*) ----
    bool sendLaserHit(uint32_t doId, int8_t newX, int8_t newY, int8_t oldX, int8_t oldY);
    bool sendLaserTrapFire(uint32_t doId);
    bool sendCameraTrapFire(uint32_t doId);
    bool sendCratePush(uint32_t doId, uint8_t side);
    bool sendCrateDone(uint32_t doId);
    bool sendMazeTriggered(uint32_t doId);
    bool sendMazeFinished(uint32_t doId);
    bool sendMazeDamage(uint32_t doId);
    bool sendMoleTriggered(uint32_t doId);
    bool sendMoleWhacked(uint32_t doId, int8_t moleIndex, int16_t popupNum);
    bool sendMoleBomb(uint32_t doId, int8_t moleIndex, int16_t popupNum, int32_t ts);
    bool sendMoleDamage(uint32_t doId);
    bool sendGolfJoin(uint32_t doId);
    bool sendGolfLeave(uint32_t doId);
    bool sendGolfBoard(uint32_t doId, uint8_t index);
    // ---- end level games ----
    // World pose of a level battle cell (world/level.*): applied to level battles on generate.
    using LevelBattlePlacer = bool (*)(void* user, uint32_t levelDoId, uint32_t cellId, float* x, float* y,
                                       float* z, float* h);
    void setLevelBattlePlacer(LevelBattlePlacer fn, void* user) { levelBattlePlacer_ = fn; levelBattlePlacerUser_ = user; }
    // ---- end facility levels ----
    bool requestHome();
    void cancelHome() { homePending_ = homeFailed_ = false; }
    bool takeHomeFailure() {
        const bool failed = homeFailed_;
        homeFailed_ = false;
        return failed;
    }
    bool sendEstateClientReady(uint32_t doId);
    bool sendHouseEnter(uint32_t doId);
    bool sendHouseExit(uint32_t doId);
    bool sendClosetEnter(uint32_t doId);
    bool sendClosetDNA(uint32_t doId, const uint8_t dna[kDnaSize], int8_t finished, uint8_t which);
    bool sendClosetExit(uint32_t doId);
    bool sendMailboxEnter(uint32_t doId);
    bool sendMailboxExit(uint32_t doId);
    bool sendBankEnter(uint32_t doId);
    bool sendBankExit(uint32_t doId);
    const Estate* estate() const { return estate_.active ? &estate_ : nullptr; }
    const HouseInterior* houseInterior() const { return houseInterior_.active ? &houseInterior_ : nullptr; }
    const EstateFurniture& estateFurnitureSlot(int i) const { return furniture_[i]; }
    const Pet& petSlot(int i) const { return pets_[i]; }
    const Closet* closet() const { return closet_.active ? &closet_ : nullptr; }
    uint32_t houseDoorDoId() const { return houseDoorDoId_; }
    struct NetDoor {
        uint32_t doId = 0;
        uint32_t zoneId = 0;
        uint32_t block = 0;
        uint8_t doorType = 0;
        uint8_t doorIndex = 0;
    };
    static constexpr size_t kMaxDoors = 32;
    uint32_t findDoor(uint32_t block, uint8_t doorIndex = 0) const;
    // A Cog HQ door of this zone (DistributedCogHQDoor / SellbotHQDoor, trigger owner
    // cogdoor_<dest>_<doorIndex>): matched by door index, as their blocks are 0 or the index.
    uint32_t findCogDoor(uint8_t doorIndex) const;
    bool knowsDoor(uint32_t doId) const;
    const CogBuilding* findCogBuilding(uint32_t doId) const;
    const CogElevator* findCogElevator(uint32_t doId) const;
    // Start one server-directed HQ trip after processing this frame's messages.
    bool rideCogHqElevator();
    // A hidden rider must return to render before moving, even after early avatarEnter.
    bool restoreHqParent(bool sceneReady);
    bool hqRidePending() const { return hqRide_.destination != 0; }
    bool sendCogElevatorBoard(uint32_t doId);
    bool sendCogElevatorExit(uint32_t doId);
    bool sendCogInteriorBuildingExit(uint32_t doId);
    bool sendCogInteriorAvatarJoined(uint32_t doId);
    bool sendCogInteriorElevatorDone(uint32_t doId);
    bool sendCogInteriorReserveJoinDone(uint32_t doId);
    const Suit* findSuit(uint32_t doId) const;
    const Suit& suitSlot(int i) const { return suits_[i]; }
    // Branch zone of the suit planner with this doId (0 when unknown).
    uint32_t suitPlannerZone(uint32_t doId) const;
    const Treasure& treasureSlot(int i) const { return treasures_[i]; }
    const OwnStats& ownStats() const { return ownStats_; }
    bool hasEstateManager() const { return estateManagerDoId_ != 0; }
    const OwnBookStats& ownBook() const { return ownBook_; }
    // DistributedToon.setCogIndex on our toon: the Cog suit's department, -1 when not disguised.
    int8_t ownCogIndex() const { return ownCogIndex_; }
    const District* districts() const { return districts_; }
    int numDistricts() const { return kMaxDistricts; }

    // [interior life]
    struct HQLeaderEntry {
        uint32_t avId = 0;
        char name[32] = {};
        uint32_t score = 0;
    };

    struct HQLeaderboardState {
        bool active = false;
        uint32_t doId = 0;
        uint32_t zoneId = 0;
        uint16_t block = 0;
        uint8_t tutorial = 0;
        int numLeaders = 0;
        HQLeaderEntry leaders[10] = {};
        uint32_t revision = 0; // bumped on every board or tutorial change
    };

    struct KnockKnockDoorState {
        bool active = false;
        uint32_t doId = 0;
        uint16_t propId = 0;
        uint32_t avatarId = 0;
        char state[32] = {};
        int16_t timestamp = 0;
        uint32_t stateMs = 0;   // local time the state began (from the network timestamp)
        uint32_t serial = 0;    // bumped on every setState
    };

    const HQLeaderboardState& hqLeaderboard() const { return hqLeaderboard_; }
    // DistributedPetshopInterior present in our zone (the interior fish swims while it is).
    bool petshopInterior() const { return petshopInteriorDoId_ != 0; }
    const KnockKnockDoorState* findKnockKnockDoor(uint32_t doId) const;
    const KnockKnockDoorState* findKnockKnockDoorByPropId(uint16_t propId) const;
    bool sendKnockKnockInteract(uint32_t doId);
    bool sendKnockKnockExit(uint32_t doId);
    static bool decodeLeaderboardPickle(const uint8_t* data, size_t len, HQLeaderboardState& out);
    // [end interior life]

    // ---- clerks: service-shop interfaces ----
    bool sendServiceClerkEnter(uint32_t id);
    bool pollClerkMovie(ClerkMovie& movie);
    bool clerksOpen(ClerkKind kind) const;
    bool sendPetAdopt(uint8_t index, uint32_t name);
    bool sendPetReturn();
    bool sendServiceFishSale(bool sell);
    bool sendClerkKartBody(uint8_t body);
    bool sendClerkKartAccessory(uint8_t accessory);
    bool sendServiceClerkDone();
    int clerkFishTotal() const;
    const ClerkSession& clerkSession() const { return clerkSession_; }
    const ClerkProfile& clerkProfile() const { return clerkProfile_; }
    // DistributedNPCScientist shows only while the Silly Meter holiday runs (Toon Hall flats otherwise).
    bool sillyMeterHoliday() const { return sillyMeterHoliday_; }
    // ---- end clerks ----
    // ---- shop (additive section; keep together) ----
    // DistributedNPCToonBase.avatarEnter (clsend) at a clerk: the AI answers setMovie START (we
    // may shop for kClerkCountdownMs), NO_MONEY, or freeAvatar when it is busy.
    bool sendClerkAvatarEnter(uint32_t clerkDoId);
    // DistributedNPCClerk.setInventory(blob, money, done) with the 49-byte InventoryBase net
    // string. Only while a START movie for us is open on that clerk. done=1 completes the
    // purchase (the AI validates, then resends our setInventory/setMoney); done=0 is the
    // upstream per-purchase sync and is not needed by this client.
    bool sendClerkSetInventory(uint32_t clerkDoId, const uint8_t inv[7][7], int16_t money, bool done);
    const ShopMovie& shopMovie() const { return shopMovie_; }
    bool shopOpenFor(uint32_t clerkDoId) const {
        return shopMovie_.mode == kPurchaseMovieStart && shopMovie_.avId == avatarId_ && avatarId_ != 0 &&
               shopMovie_.clerkDoId == clerkDoId;
    }
    // DistributedNPCToonBase.avatarEnter at a tailor and DistributedNPCTailor.setDNA.
    bool sendTailorAvatarEnter(uint32_t tailorDoId);
    bool sendTailorDNA(uint32_t tailorDoId, const uint8_t dna[kDnaSize], int8_t finished, uint8_t which);
    const TailorMovie& tailorMovie() const { return tailorMovie_; }
    bool tailorOpenFor(uint32_t tailorDoId) const {
        return tailorMovie_.mode != kTailorMovieClear && tailorMovie_.mode != kTailorMovieComplete &&
               tailorMovie_.mode != kTailorMovieTimeout && tailorMovie_.mode != kTailorMovieNoMoney &&
               tailorMovie_.avId == avatarId_ && avatarId_ != 0 && tailorMovie_.tailorDoId == tailorDoId;
    }
    // ---- fishing (docs/design/fishing.md; implemented in the "fishing" section of client.cpp) ----
    const FishingPond* fishingPond() const { return pond_.active ? &pond_ : nullptr; }
    const FishingSpot& fishSpotSlot(int i) const { return fishSpots_[i]; }
    const FishingSpot* findFishSpot(uint32_t doId) const;
    const FishMovieMsg& lastFishMovie() const { return fishMovie_; }
    // sellFishComplete(trophyResult, numFishCaught) of the last answer.
    bool fishSellTrophy() const { return fishSellTrophy_; }
    uint16_t fishSellCount() const { return fishSellCount_; }
    const OwnFish& ownFish() const { return ownFish_; }
    // clsend fields of DistributedFishingSpot / Pond. False (nothing sent) unless InZone.
    bool sendFishRequestEnter(uint32_t spotDoId);
    bool sendFishRequestExit(uint32_t spotDoId);
    bool sendFishCast(uint32_t spotDoId, float power01, float headingDeg);
    bool sendFishSell(uint32_t spotDoId);
    bool sendFishHitTarget(uint32_t pondDoId, uint32_t targetDoId);
    // ---- battle section (docs/design/combat.md sections 3 to 7) ----
    // DistributedSuit.requestBattle(x, y, z, h, p, r): our toon touched this cog; the arguments are
    // the cog's position and heading. The AI answers with a DistributedBattle or denyBattle.
    bool sendRequestBattle(uint32_t suitDoId, float x, float y, float z, float h, float p, float r);
    const Battle* findBattle(uint32_t doId) const;
    const Battle& battleSlot(int i) const { return battles_[i]; }
    // The battle whose member list holds our toon (nullptr when we are not fighting).
    const Battle* localBattle() const;
    // DistributedToon.setBattleId of our toon (the AI also sets it to our own doId briefly).
    uint32_t ownBattleId() const { return ownBattleId_; }
    // clsend fields of DistributedBattle. All need InZone and return false otherwise.
    bool sendBattleFaceOffDone(uint32_t battleId);
    bool sendBattleRequestRun(uint32_t battleId);
    bool sendBattleTimeout(uint32_t battleId);
    bool sendBattleAdjustDone(uint32_t battleId);
    bool sendBattleMovieDone(uint32_t battleId);
    bool sendBattleRewardDone(uint32_t battleId);
    bool sendBattleRequestJoin(uint32_t battleId, float x, float y, float z); // relative to the battle
    bool sendBattleJoinDone(uint32_t battleId, uint32_t avId);
    // track/level from ToontownBattleGlobals; av = target cog doId (-1 for group attacks).
    // PASS is (98, -1, -1).
    bool sendBattleRequestAttack(uint32_t battleId, int8_t track, int8_t level, int32_t av);
    // ---- trolley and minigames (docs/design/trolley.md) ----
    const Trolley* trolley() const { return trolley_.active ? &trolley_ : nullptr; }
    // ---- qafix ----
    bool popPairingAnswer(PairingAnswer& answer) { return minigame_.pairingAnswers.pop(answer); }
    // ---- end qafix ----
    const Minigame* minigame() const { return minigame_.active ? &minigame_ : nullptr; }
    const Purchase* purchase() const { return purchase_.active ? &purchase_ : nullptr; }
    // DistributedTrolley.requestBoard / requestExit (clsend). False when there is no trolley.
    bool sendTrolleyBoard();
    bool sendTrolleyExit();
    // ---- golf (docs/design/golf.md) ----
    // The kart that sent our golf zone, else the one we sit in, else none.
    const GolfKart* golfKart() const;
    // Every generated kart, for drawing and boarding (nullptr for a free slot).
    const GolfKart* golfKartAt(int i) const {
        return (i >= 0 && i < kMaxGolfKarts && golfKarts_[i].active) ? &golfKarts_[i] : nullptr;
    }
    const GolfCourse* golfCourse() const { return golfCourse_.active ? &golfCourse_ : nullptr; }
    const GolfHole* golfHole() const { return golfHole_.active ? &golfHole_ : nullptr; }
    bool sendGolfKartBoard(uint32_t kartDoId);
    bool sendGolfKartExit();
    bool sendGolfReadyCourse();
    bool sendGolfJoined();
    bool sendGolfReadyHole();
    bool sendGolfExitCourse();
    bool sendGolfDoneReward();
    bool sendGolfTee(uint8_t tee);
    bool sendGolfSwing(uint32_t elapsedMs, int32_t power, float x, float y, float z, float dirX, float dirY,
                       uint16_t aimCentis = 0);
    bool sendGolfMovie(uint32_t cycleMs, uint32_t avatar, const golf::Movie& movie);
    bool sendGolfTurnDone();
    bool sendGolfBallInHole();
    // DistributedMinigame base protocol (all clsend; docs/design/trolley.md 2.2).
    bool sendMinigameJoined();   // as soon as the DO exists
    bool sendMinigameReady();    // after the rules screen
    bool sendMinigameExited();   // after setGameExit, normal exits only
    bool sendMinigameExit();     // requestExit: abort the game now (pays 1..7 beans)
    // DistributedCatchGame.
    bool sendCatchClaim(uint32_t objNum, uint32_t typeId);
    bool sendCatchDone();
    bool sendCatchHitBySuit(uint32_t avId);
    // DistributedCannonGame.
    bool sendCannonPosition(float zRot, float angle);
    bool sendCannonLit(float zRot, float angle);
    bool sendCannonToonWillLandInWater(float landTime);
    // DistributedTugOfWarGame.
    bool sendTugPlayerReady(uint8_t side);
    bool sendTugKeyRate(uint32_t rate, float force);
    bool sendTugEndOfContest(uint8_t losingSide);
    bool sendTugNewAvIdList(const uint32_t* avIds, int count);
    // DistributedRingGame.
    bool sendRingToonGotRing(uint8_t success);
    // DistributedMazeGame.
    bool sendMazeClaimTreasure(uint32_t treasureNum);
    bool sendMazeHitBySuit(uint32_t avId, int16_t ts);
    // DistributedPairingGame.
    bool sendPairingOpenCard(int16_t deckIndex, int16_t bonusGlowCard);
    bool sendPairingDone();
    // DistributedDivingGame.
    bool sendDivingPickupTreasure(uint32_t chestId);
    bool sendDivingTreasureRecovered();
    bool sendDivingFishCollision(uint32_t avId, uint32_t spawnId, uint32_t spawnerId, const char* status);
    bool sendDivingCrabCollision(uint32_t avId, const char* status);
    bool sendDivingGetCrabMoving(uint32_t crabId, int16_t crabX, int8_t dir);
    // DistributedVineGame.
    bool sendVineNewVine(uint32_t avId, int8_t vineIndex, float vineT, int8_t facingRight);
    bool sendVineNewVineT(uint32_t avId, float vineT, int8_t climbDir);
    bool sendVineJumpingFromVine(uint32_t avId, int8_t vineIndex, int8_t facingRight, float posX, float posZ,
                                 float velX, float velZ);
    // DistributedVineGame.d_setFallingFromVine / d_setFallingFromMidair: knocked off by a spider (2) or bat (3).
    bool sendVineFallingFromVine(uint32_t avId, int8_t vineIndex, int8_t facingRight, float posX, float posZ, float velX,
                                 float velZ, int8_t fallingInfo);
    bool sendVineFallingFromMidair(uint32_t avId, int8_t facingRight, float posX, float posZ, float velX, float velZ,
                                   int8_t fallingInfo);
    bool sendVineReachedEndVine(int8_t vineIndex);
    bool sendVineClaimTreasure(uint32_t treasureNum);
    // DistributedTargetGame.
    bool sendTargetScore(int32_t scoreX, int32_t scoreY);
    bool sendTargetPlayerDone();
    // DistributedCogThiefGame.
    bool popCogThiefCommand(cogthief::Command& command) {
        auto& m = minigame_;
        if (!m.thiefCount) return false;
        command = m.thiefCommands[m.thiefHead];
        m.thiefHead = (m.thiefHead + 1) % Minigame::kThiefCapacity;
        --m.thiefCount;
        return true;
    }
    bool sendCogThiefPie(int32_t timestamp, float x, float y, float z, float h);
    bool sendCogThiefHitBySuit(uint32_t avId, int32_t timestamp, int8_t suitNum, float x, float y, float z);
    bool sendCogThiefPieHitSuit(uint32_t avId, int32_t timestamp, int8_t suitNum, float x, float y, float z);
    bool sendCogThiefHitBarrel(int32_t clientStamp, int8_t cogIndex, int8_t barrelIndex, float x, float y, float z);
    bool sendCogThiefAtReturnPos(int32_t clientStamp, int8_t cogIndex, int8_t barrelIndex);
    // DistributedTwoDGame.
    // ---- games2 ----
    int minigameTwoDSectionCount() const { return minigame_.twoDSectionCount; }
    const Minigame::TwoDSectionData& minigameTwoDSection(int i) const { return minigame_.twoDSections[i]; }
    uint32_t minigameTwoDGrabbedAv() const { return minigame_.twoDGrabbedAv; }
    uint8_t minigameTwoDGrabbedSection() const { return minigame_.twoDGrabbedSection; }
    uint8_t minigameTwoDGrabbedTreasure() const { return minigame_.twoDGrabbedTreasure; }
    bool minigameTwoDEveryoneDone() const { return minigame_.twoDEveryoneDone; }
    bool sendTwoDShootGun(uint32_t avId, int16_t ts);
    // ---- games2 ----
    bool sendTwoDClaimTreasure(uint8_t sectionIndex, uint8_t treasureIndex);
    bool sendTwoDClaimEnemyShot(uint8_t sectionIndex, uint8_t enemyIndex);
    bool sendTwoDReportDone();
    bool sendTwoDHitByEnemy(uint32_t avId, int16_t ts);
    bool sendTwoDFellDown(uint32_t avId, int16_t ts);
    bool sendTwoDSquished(uint32_t avId, int16_t ts);
    bool sendTwoDVictory(uint32_t avId, int16_t ts);
    // DistributedTagGame.
    bool sendTag(uint32_t taggedAvId);
    // DistributedPatternGame.
    bool sendPatternReady();
    bool sendPatternButton(uint8_t index, uint8_t wrong);
    bool sendPatternResult(const uint8_t* pattern, uint8_t len, uint16_t totalTimeMs);
    // DistributedIceGame.
    bool sendIceChoice(float force, float direction);
    bool sendIceEndingPositions(const float* coords, int count);
    bool sendIceScoringMovieDone();
    bool sendIceClaimTreasure(uint8_t n);
    bool sendIceClaimPenalty(uint8_t n);
    // DistributedRaceGame.
    bool sendRaceChoice(uint8_t choice);
    const RacingPad& racingPadSlot(int i) const { return racingPads_[i]; }
    const RacingBlock& racingBlockSlot(int i) const { return racingBlocks_[i]; }
    const RacingVehicle& racingVehicleSlot(int i) const { return racingVehicles_[i]; }
    const RacingRace* racingRace() const { return racingRace_.active ? &racingRace_ : nullptr; }
    bool sendRacingEnter(uint32_t blockDoId, bool paid = false);
    bool sendRacingExit(uint32_t blockDoId);
    bool sendRacingMovieDone(uint32_t blockDoId);
    bool sendRacingControl(uint32_t vehicleDoId);
    bool sendRacingPark(uint32_t vehicleDoId);
    bool sendRacingInput(uint32_t vehicleDoId, int8_t input);
    bool sendRacingThrow(uint32_t raceDoId, float x, float y, float z);
    bool sendRacingGag(uint32_t raceDoId, uint8_t track, uint8_t level, uint8_t count);
    // ---- racing2 ----
    bool sendRaceBarrier(uint16_t context);
    bool sendRaceKart();
    bool sendRaceProgress(int8_t laps, float fraction, uint32_t nowMs);
    bool sendRaceLeave();
    bool sendRaceVehiclePose(uint32_t vehicle, float x, float y, float z, float h, float p, float r, uint32_t nowMs);
    bool sendRaceHazardHit(uint32_t hazard, uint32_t nowMs);
    const RacingHazard& racingHazardSlot(int index) const { return racingHazards_[index]; }
    // ---- end racing2 ----
    // DistributedPhotoGame.
    // ---- games2 ----
    uint32_t minigamePhotoScoreAv() const { return minigame_.photoScoreAv; }
    uint8_t minigamePhotoScoreAssignment() const { return minigame_.photoScoreAssignment; }
    float minigamePhotoScoreStars() const { return minigame_.photoScoreStars; }
    // ---- games2 ----
    bool sendPhotoScore(uint8_t subjectIndex, const char* pose, float score);
    bool sendPhotoFilmOut();
    // PurchaseManager: requestExit ("Back to Playground"), then setInventory(done=1) after
    // setPurchaseExit with the inventory and money the server last told us (the payout is
    // already in ownStats().money). False when there is no purchase manager.
    bool sendPurchaseExit();
    bool sendPurchaseInventory();
    bool sendPurchaseInventory(const uint8_t inv[7][7], int16_t money);
    // ==== quests (docs/design/quests.md) begin ====
    const OwnQuests& ownQuests() const { return ownQuests_; }
    // Oldest unread setMovie addressed to anyone in the zone (the game filters on avId).
    bool pollNpcMovie(NpcMovie& out);
    // DistributedNPCToonBase.avatarEnter (clsend): the toon walked into the NPC's sphere. Quest
    // givers only; the AI answers with setMovie. There is no avatarExit on NPC toons.
    bool sendNpcAvatarEnter(uint32_t npcDoId);
    // chooseQuest(uint16): a questId from the offered choices, 0 = cancel.
    bool sendChooseQuest(uint32_t npcDoId, uint16_t questId);
    // chooseTrack(int8): a track from the offered tracks, -1 = cancel.
    bool sendChooseTrack(uint32_t npcDoId, int8_t track);
    // setMovieDone (clsend): the dialog finished; the AI frees the NPC.
    bool sendNpcMovieDone(uint32_t npcDoId);
    // DistributedToon.requestDeleteQuest (ownsend): the AI only honors "just for fun" quests.
    bool sendDeleteQuest(int index);
    // ==== quests end ====
    // ===================== friends / whispers (docs/design/friends.md) =====================
    // Whispers and teleport queries only reach toons we currently see (Astron ejects updates to
    // unseen objects), so every send below checks findToon(). friendsAvailable() is false on
    // the stock server (no FriendManager is ever generated): requestFriend() then sets
    // RequestState::NoManager and sends nothing.
    bool friendsAvailable() const { return friends_.managerId != 0; }
    int numFriends() const { return friends_.numFriends; }
    const FriendInfo& friendAt(int i) const { return friends_.list[i]; }
    const FriendInfo* findFriend(uint32_t doId) const;
    bool isFriend(uint32_t doId) const { return findFriend(doId) != nullptr; }
    bool sendWhisperSC(uint32_t toDoId, uint16_t msgIndex);
    // setWhisperSCToontaskFrom; `text` is our decoded phrase for the outgoing log line.
    bool sendWhisperSCToontask(uint32_t toDoId, uint32_t taskId, uint32_t toNpc, uint32_t progress, uint8_t msgIndex,
                               const char* text);
    bool requestFriend(uint32_t avId);
    void cancelFriendRequest();          // cancelFriendQuery when in flight, then back to Idle
    void clearFriendRequest() { friends_.request = FriendRequest(); }
    const FriendRequest& friendRequest() const { return friends_.request; }
    const FriendInvite* pendingInvite() const { return friends_.invite.active ? &friends_.invite : nullptr; }
    bool answerInvite(bool accept);
    int numWhispers() const { return friends_.logCount; }
    const Whisper* whisperFor(const FriendEvent& event) const;
    const Whisper& whisperAt(int i) const { return friends_.log[(friends_.logHead + i) % kWhisperLogLen]; } // 0 = oldest
    bool sendTeleportQuery(uint32_t avId);
    void sendTeleportGiveup(uint32_t avId);
    const TeleportResult& teleportResult() const { return friends_.teleport; }
    void clearTeleportResult() { friends_.teleport = TeleportResult(); }
    int8_t notifyStatus() const { return friends_.notifyStatus; }
    bool pollFriendEvent(FriendEvent& out);
    // ===================== end friends API =====================

    // ===================== platform badges (client_platform.cpp) =====================
    // Our own platform (N3DS unless platform.txt overrides it); a change while in a zone is
    // re-sent. badgePlatformFor() is the platform whose badge goes on that toon's nametag, or
    // kPlatformUnknown for none (same platform, unknown, our own toon, or no manager).
    void setOwnPlatform(uint8_t p);
    uint8_t ownPlatform() const { return platform_.own; }
    uint8_t badgePlatformFor(uint32_t avId) const;
    bool platformSupported() const { return cfg_.badges && !platform_.unsupported; }
    // ===================== end platform badges API =====================
    // Groups (docs/design/groups.md). Adopts global DoId 4722 once logged in or in a
    // zone. Astron does not ENTER uberdogs. Board traffic is sent only while the page
    // is open and the client is in a zone.
    const groups::GroupsState& groups() const { return groups_; }
    void groupsWatch(bool on);
    void groupsCommand(uint8_t cmd, uint8_t kind, uint8_t target, uint32_t id);
    // Join asked the main loop to travel. fromMap sends checkTeleportAccess first.
    void groupsCancelTravel();
    bool groupsTakeTravel(uint32_t& zone, bool& fromMap);
    // A teleportQuery started by a join got its teleportResponse.
    void groupsOnTeleportResult();

    // Clock: 16-bit centisecond network time (direct ClockDelta, bits=16).
    int16_t networkTime(uint32_t nowMs) const;
    uint32_t networkToLocal(int16_t networkTime, uint32_t nowMs) const;

    // Traffic counters (message bodies, excluding the u16 length prefix).
    uint32_t bytesIn() const { return bytesIn_; }
    uint32_t bytesOut() const { return bytesOut_; }
    uint32_t messagesIn() const { return msgsIn_; }
    uint32_t messagesOut() const { return msgsOut_; }

private:
    void setState(State s);
    void syncSafeZone();
    void setSafeZone(bool entering);
    void fail(const char* why, bool retry);
    void beginConnect();
    void onSessionStart();
    void resetWorld();
    void handleMessage(DatagramReader& r);
    void handleEnter(DatagramReader& r, uint16_t type);
    void handleSetField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    void handleLeaving(uint32_t doId);
    void handleInterestDone(uint32_t context, uint16_t handle);
    void handleLoginManagerField(DatagramReader& r, uint16_t fieldId);
    void onAvatarList();
    void playAvatar(const PotentialAvatar& pa);
    void maybeSkipTutorial();
    // ---- tutorial ----
    bool handleTutorialEnter(uint32_t doId, uint16_t classId, uint32_t zone, DatagramReader& r, const uint16_t* req,
                             uint16_t reqCount, bool other);
    bool handleTutorialField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool tutorialHoldsZone() const;
    void maybeRequestTutorial();
    void enterTutorialZone();
    void sendRequestTutorial();
    void sendTutorialToonArrived();
    void clearTutorialObjects();
    void resetTutorialSession();
    // ---- end tutorial ----
    bool applyToonField(RemoteToon& t, DatagramReader& r, uint16_t fieldId);
    bool applyOwnField(DatagramReader& r, uint16_t fieldId);
    bool applyDistrictField(District& d, DatagramReader& r, uint16_t fieldId);
    void maybePickDistrict();
    void enterZone();
    void maybeFinishEnterZone();
    void pushEvent(EventType type, uint32_t doId);
    bool handleRacingEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                           uint16_t reqCount, bool other);
    bool handleRacingField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    void clearRacing();
    bool raceParticipant() const; // ---- racing2 ----
    bool decodeRacingField(DatagramReader& r, uint32_t id, uint16_t field);
    RemoteToon* toonById(uint32_t doId);
    District* districtById(uint32_t doId);

    // Outgoing. sendUpdate() is reachable only via the TT_NET_SEND_* macros in
    // client.cpp, which static_assert the clsend/ownsend whitelist.
    DatagramWriter beginMessage(uint16_t type);
    void beginUpdate(DatagramWriter& w, uint32_t doId, uint16_t fieldId);
    bool finish(DatagramWriter& w);
    void sendHello();
    bool finishInterest(DatagramWriter& w, uint32_t& context);
    bool sendAddInterest(uint32_t& context, uint16_t handle, uint32_t parent, uint32_t zone);
    bool sendAddInterestMultiple(uint32_t& context, uint16_t handle, uint32_t parent, const uint32_t* zones, int n);
    bool sendPlaceInterest(uint32_t zone);
    void dropZoneObjects();
    uint32_t targetZone_ = 0;
    uint32_t lastStaticZone_ = 0; // the latest zone below kDynamicZonesBegin we were in
    uint32_t relocatedZone_ = 0;  // see takeRelocation
    uint32_t visZones_[kMaxVisZones] = {};
    int numVisZones_ = 0;
    bool streetInterestRetry_ = false;
    uint32_t quietCtx_ = 0;
    enum class TravelStep : uint8_t { Idle, QuietLocation, QuietInterest, WaitQuiet, Location, Interest, WaitZone };
    TravelStep travelStep_ = TravelStep::Idle;
    void pumpTravel();
    bool sendSetLocation(uint32_t doId, uint32_t parent, uint32_t zone);
    void sendRequestLogin();
    void sendRequestAvatarList();
    void sendCreateAvatar(const uint8_t* dna, uint8_t slot);
    void sendRequestSkipTutorial();
    void sendRequestPlayAvatar(uint32_t avId);
    void sendRequestServerTime();

    Transport* transport_ = nullptr;
    ClientConfig cfg_;
    char host_[64] = {};
    char token_[128] = {};
    State state_ = State::Idle;
    const char* error_ = "";
    char errorBuf_[160] = {};
    uint16_t ejectCode_ = 0;
    uint32_t now_ = 0;
    uint32_t stateSince_ = 0;
    uint32_t session_ = 0;
    uint32_t backoffUntil_ = 0;
    uint32_t backoffMs_ = 0;
    bool everConnected_ = false; // a session started since start()/connect(): Backoff wording
    bool fatal_ = false;

    RacingPad racingPads_[kMaxRacingPads] = {};
    RacingBlock racingBlocks_[kMaxRacingBlocks] = {};
    RacingVehicle racingVehicles_[kMaxRacingVehicles] = {};
    RacingRace racingRace_{};
    bool racingGenerating_ = false;
    RacingHazard racingHazards_[32]; // ---- racing2 ----

    uint8_t* rx_ = nullptr;             // 64 KB message scratch (heap, once)
    uint8_t tx_[1024];

    // Session state.
    uint32_t nextContext_ = 1;
    uint32_t districtCtx_ = 0, uberCtx_ = 0, zoneCtx_ = 0;
    bool districtsDone_ = false, uberDone_ = false, zoneDone_ = false;
    uint32_t zoneReadyMs_ = 0;
    District districts_[kMaxDistricts];
    PotentialAvatar avatars_[kMaxAvatars];
    int numAvatars_ = 0;
    uint32_t avatarId_ = 0;
    bool ownerReceived_ = false;
    uint32_t shardId_ = 0;
    char ownName_[kNameLen] = {};
    float ownX_ = 0.0f, ownY_ = 0.0f, ownZ_ = 0.0f;
    OwnStats ownStats_{};
    NpcToon npcs_[kMaxNpcs] = {};
    Treasure treasures_[kMaxTreasures] = {};
    CChar cchars_[kMaxCChars] = {};
    // client_butterfly.cpp
    Butterfly butterflies_[kMaxButterflies] = {};
    DGFlower dgFlower_ = {};
    GsLeaderBoard leaderBoards_[kMaxLeaderBoards] = {};
    ToonInteriorTrophies toonInterior_ = {};
    bool handleButterflyEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                              uint16_t reqCount, bool other);
    bool handleButterflyField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool applyButterflyField(Butterfly& b, DatagramReader& r, uint16_t fieldId);
    bool butterflyLeft(uint32_t doId);
    void clearButterflies();
    bool handleCCharEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                          bool other);
    bool applyCCharField(CChar& c, DatagramReader& r, uint16_t fieldId);
    Boat boat_ = {};
    bool applyBoatField(Boat& b, DatagramReader& r, uint16_t fieldId);
    void handleBoatEnter(uint32_t doId, DatagramReader& r, const uint16_t* req, uint16_t reqCount, bool other);
    bool handleNpcEnter(const dc::ClassDesc& cls, uint32_t doId, uint16_t classId, DatagramReader& r,
                        const uint16_t* req, uint16_t reqCount, bool other);
    bool handleTreasureEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                             bool other);
    void handleClerkMovie(DatagramReader& r, uint32_t doId);
    bool applyNpcField(NpcToon& n, DatagramReader& r, uint16_t fieldId);
    // quests section: see client.cpp
    static constexpr int kMovieQueue = 8;
    OwnQuests ownQuests_{};
    OwnBookStats ownBook_{};
    NpcMovie movies_[kMovieQueue];
    uint32_t movieHead_ = 0, movieTail_ = 0;
    bool handleNpcField(NpcToon& n, DatagramReader& r, uint16_t fieldId);
    bool applyTreasureField(Treasure& t, DatagramReader& r, uint16_t fieldId);
    Suit suits_[kMaxSuits] = {};
    SuitPlanner planners_[kMaxSuitPlanners] = {};
    bool handleSuitEnter(uint32_t doId, uint32_t zone, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                         bool other);
    bool applySuitField(Suit& s, DatagramReader& r, uint16_t fieldId);
    void clearSuits();
    // ---- clerks: fixed session, ordered movies, authoritative owner state ----
    bool handleClerksField(DatagramReader& reader, uint32_t id, uint16_t field);
    bool handleClerksEnter(uint32_t id, uint16_t classId, DatagramReader& reader,
                          const uint16_t* required, uint16_t count, bool other);
    uint32_t clerkNewsManager_ = 0;
    bool clerkFishHoliday_ = false;
    bool sillyMeterHoliday_ = false; // NewsManager lists SILLYMETER(_EXT)_HOLIDAY
    bool clerksOwnField(DatagramReader& reader, uint16_t field);
    void resetClerks(bool owner = true);
    ClerkSession clerkSession_;
    ClerkProfile clerkProfile_;
    ClerkMovie clerkMovies_[kClerkMovieQueue];
    uint32_t clerkHead_ = 0, clerkTail_ = 0;
    // ---- end clerks ----
    ShopMovie shopMovie_{};
    TailorMovie tailorMovie_{};
    void handleTailorMovie(DatagramReader& r, uint32_t doId);
    // ---- Cog buildings (docs/design/cogbuildings.md; additive to the battle parser) ----
    // ---- cogdo protocol ----
    bool handleCogdoEnter(uint32_t id, uint16_t classId, DatagramReader& reader,
                          const uint16_t* required, uint16_t count, bool other);
    bool handleCogdoField(DatagramReader& reader, uint32_t id, uint16_t field);
    void cogdoLeaving(uint32_t id);
    void clearCogdo();
    CogdoState cogdoObjects_[kMaxCogdoObjects];
    // ---- end cogdo protocol ----
    bool handleCogBuildingEnter(uint32_t doId, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                                bool other);
    bool handleCogElevatorEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                                uint16_t reqCount, bool other);
    bool handleCogInteriorEnter(uint32_t doId, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                                bool other);
    bool applyCogBuildingField(CogBuilding& b, DatagramReader& r, uint16_t fieldId);
    bool applyCogElevatorField(CogElevator& e, DatagramReader& r, uint16_t fieldId);
    bool applyCogInteriorField(CogInterior& i, DatagramReader& r, uint16_t fieldId);
    bool handleCogField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    void clearCogObjects();
    bool handleEstateEnter(uint32_t doId, uint16_t classId, DatagramReader& r,
                           const uint16_t* req, uint16_t reqCount, bool other);
    bool handleEstateField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool applyEstateField(Estate& e, DatagramReader& r, uint16_t fieldId);
    bool applyHouseField(EstateHouse& h, DatagramReader& r, uint16_t fieldId);
    bool applyHouseInteriorField(HouseInterior& h, DatagramReader& r, uint16_t fieldId);
    bool applyFurnitureField(EstateFurniture& f, DatagramReader& r, uint16_t fieldId);
    bool applyPetField(Pet& p, DatagramReader& r, uint16_t fieldId);
    void clearEstateObjects();
    // ---- fishing (see the "fishing" section of client.cpp) ----
    FishingPond pond_ = {};
    FishingSpot fishSpots_[kMaxFishSpots] = {};
    FishMovieMsg fishMovie_ = {};
    bool fishSellTrophy_ = false;
    uint16_t fishSellCount_ = 0;
    OwnFish ownFish_;
    bool handleFishingEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                            uint16_t reqCount, bool other);
    bool applyFishSpotField(FishingSpot& s, DatagramReader& r, uint16_t fieldId);
    bool handleFishingField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool applyOwnFishField(DatagramReader& r, uint16_t fieldId);
    void handleFishingLeaving(uint32_t doId);
    void clearFishing();
    // ---- battle section: DistributedBattle parse state ----
    Battle battles_[kMaxBattles] = {};
    CogBuilding cogBuildings_[kMaxCogBuildings] = {};
    // A seat clear can precede the directed field by several network updates.
    struct HqRide {
        uint32_t elevator = 0, destination = 0;
        bool seated = false, forced = false;
    } hqRide_;
    bool hqHidden_ = false;
    void cancelHqBoarding(uint32_t elevator);
    CogElevator cogElevators_[kMaxCogElevators] = {};
    CogInterior cogInterior_{};
    LevelObj levels_[kMaxLevels] = {};
    Facility facility_{};
    LevelElevator levelElevators_[kMaxLevelElevators] = {};
    LevelSuit levelSuits_[kMaxLevelSuits] = {};
    LevelBattlePlacer levelBattlePlacer_ = nullptr;
    void* levelBattlePlacerUser_ = nullptr;
    LevelBlocker levelBlockers_[kMaxLevelBlockers] = {};
    LevelEntityObj levelEntities_[kMaxLevelEntities] = {};
    uint32_t estateManagerDoId_ = 0;
    uint32_t homeSentMs_ = 0;
    bool homePending_ = false, homeFailed_ = false;
    Estate estate_{};
    HouseInterior houseInterior_{};
    Closet closet_{};
    uint32_t mailboxDoId_ = 0, bankDoId_ = 0;
    uint32_t houseDoorDoId_ = 0;
    NetDoor doors_[kMaxDoors] = {};
    size_t numDoors_ = 0;
    uint32_t pendingDoorExit_ = 0;
    // [interior life]
    static constexpr size_t kMaxKnockKnockDoors = 64; // one per toon building; streets have up to 43
    uint32_t petshopInteriorDoId_ = 0;
    HQLeaderboardState hqLeaderboard_ = {};
    KnockKnockDoorState knockKnockDoors_[kMaxKnockKnockDoors] = {};

    bool handleInteriorEnter(uint32_t doId, uint16_t classId, DatagramReader& r,
                             const uint16_t* req, uint16_t reqCount, bool other);
    bool handleInteriorField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool handleInteriorLeaving(uint32_t doId);
    void clearInteriorObjects();
    // [end interior life]
    EstateFurniture furniture_[kMaxEstateFurniture] = {};
    Pet pets_[kMaxPets] = {};
    uint32_t ownBattleId_ = 0;
    bool handleBattleEnter(uint32_t doId, uint32_t zone, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                           bool other);
    bool applyBattleField(Battle& b, DatagramReader& r, uint16_t fieldId, bool live);
    bool parseBattleMembers(Battle& b, DatagramReader& r);
    bool parseBattleMovie(Battle& b, DatagramReader& r);
    bool parseBattleExperience(Battle& b, DatagramReader& r);
    bool parseChosenToonAttacks(Battle& b, DatagramReader& r);
    void clearBattles();
    // ---- trolley and minigames ----
    Trolley trolley_ = {};
    GolfKart golfKarts_[kMaxGolfKarts] = {};
    uint32_t golfZoneKart_ = 0; // doId of the kart whose setGolfZone we followed
    GolfCourse golfCourse_ = {};
    GolfHole golfHole_ = {};
    Minigame minigame_ = {};
    Purchase purchase_ = {};
    bool handleTrolleyEnter(uint32_t doId, DatagramReader& r, const uint16_t* req, uint16_t reqCount, bool other);
    bool handleMinigameEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                             uint16_t reqCount, bool other);
    bool handlePurchaseEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                             uint16_t reqCount, bool other);
    bool applyTrolleyField(Trolley& t, DatagramReader& r, uint16_t fieldId, bool announce);
    bool applyMinigameField(Minigame& m, DatagramReader& r, uint16_t fieldId, bool announce);
    bool applyPurchaseField(Purchase& p, DatagramReader& r, uint16_t fieldId, bool announce);
    // Field update for the trolley / minigame / purchase DO `doId`; false when it is none of them.
    bool handleTrolleyField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool handleTrolleyLeaving(uint32_t doId);
    void clearTrolleyObjects();
    bool handleGolfEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                         uint16_t reqCount, bool other);
    bool applyGolfKartField(GolfKart& k, DatagramReader& r, uint16_t fieldId, bool announce);
    bool applyGolfCourseField(GolfCourse& c, DatagramReader& r, uint16_t fieldId, bool announce);
    bool applyGolfHoleField(GolfHole& h, DatagramReader& r, uint16_t fieldId, bool announce);
    bool handleGolfField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool handleGolfLeaving(uint32_t doId);
    bool handleLevelEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req, uint16_t reqCount,
                          bool other);
    bool handleLevelField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool handleLevelLeaving(uint32_t doId);
    void clearLevelObjects();
    bool applyLevelSuitField(LevelSuit& s, DatagramReader& r, uint16_t fieldId);
    bool applyLevelBlockerField(LevelBlocker& b, DatagramReader& r, uint16_t fieldId);
    bool applyLevelEntityField(LevelEntityObj& e, DatagramReader& r, uint16_t fieldId);
    bool applyLevelObjField(LevelObj& l, DatagramReader& r, uint16_t fieldId);
    bool applyFacilityField(Facility& f, DatagramReader& r, uint16_t fieldId);
    bool applyLevelElevatorField(LevelElevator& e, DatagramReader& r, uint16_t fieldId);
    void clearGolfObjects();
    void pushEventArg(EventType type, uint32_t doId, int32_t arg);
    uint8_t ownDna_[kDnaSize] = {};
    uint32_t timeManagerId_ = 0;
    uint32_t safeZoneManagerId_ = 0; // management interest, survives place changes
    bool safeZoneEntered_ = false;
    bool safeZoneRetry_ = false;
    uint32_t tutorialManagerId_ = 0;
    // Survive reconnects (not reset by resetWorld): which toon to re-play, and the
    // once-per-new-toon tutorial skip.
    uint32_t rejoinAvatarId_ = 0;
    uint32_t newAvatarId_ = 0;
    uint8_t pendingDna_[kDnaSize] = {};
    uint8_t pendingNameAction_ = 0; // 0 = default, 1 = pattern, 2 = typed
    int16_t pendingPattern_[4] = {-1, -1, -1, -1};
    uint8_t pendingPatternFlags_[4] = {1, 1, 1, 0};
    char pendingPatternName_[kNameLen] = {};
    char pendingTypedName_[kNameLen] = {};
    uint32_t pendingAckAvId_ = 0;
    int namePatternResult_ = -1;
    int nameTypedResult_ = -1;
    bool skipTutorialSent_ = false;
    int skipTutorialResult_ = -1;
    // ---- tutorial (survives reconnects with the new toon, like skipTutorialSent_) ----
    // NameShop / OTPClientRepository: a new Toon plays the Toontorial unless the player skips it
    TutorialChoice tutorialChoice_ = TutorialChoice::Play;
    bool tutorialRequested_ = false;  // requestTutorial sent this session
    bool tutorialArrivedSent_ = false; // toonArrived sent for these zones
    bool tutorialDone_ = false;       // allDone sent
    int ownTutorialAck_ = -1;         // DistributedToon.setTutorialAck from the owner view (-1 = not yet)
    int8_t ownCogIndex_ = -1;         // DistributedToon.setCogIndex (broadcast ram)
    world::TutorialZones tutorialZones_{};
    TutorialInterior tutorialInterior_{};
    uint32_t tutorialSuitId_ = 0;
    uint32_t tutorialBattleId_ = 0;
    static constexpr int kTutorialQueue = 4;
    DoorReply doorReplies_[kTutorialQueue] = {};
    uint32_t doorReplyHead_ = 0, doorReplyTail_ = 0;
    BlockerMovie blockerMovies_[kTutorialQueue] = {};
    uint32_t blockerHead_ = 0, blockerTail_ = 0;
    // ---- end tutorial ----
    uint8_t timeContext_ = 0;
    uint32_t timeRequestMs_ = 0;
    int64_t clockDeltaMs_ = 0;          // local - network, in ms
    bool timeSynced_ = false;

    RemoteToon toons_[kMaxRemoteToons];
    int numToons_ = 0;
    uint32_t toonOverflow_ = 0;

    // ===================== platform badges (client_platform.cpp) =====================
    struct PlatformState {
        PlatformBook book;
        uint8_t own = kPlatformN3ds;
        bool announced = false;       // setMyPlatform sent this session
        bool sentThisSession = false; // any send to the manager since the last reset
        bool unsupported = false;     // the server ejected us for using it (kept across sessions)
        uint32_t lastFlushMs = 0;
        uint32_t answers = 0;         // setPlatforms received this session
        uint16_t lookups = 0;        // ids sent since the last full watch refresh
    };
    PlatformState platform_;
    // Handles queued messages; false once one ended the session (eject, fatal error).
    bool pumpMessages();
    void platformReset();
    void platformUpdate();
    void platformNoteToon(uint32_t avId);
    bool platformHandleSetField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    void platformHandleEject(uint16_t code, const char* reason);
    // ===================== end platform badges (private) =====================

    // ===================== friends (client_friends.cpp) =====================
    FriendsState friends_;
    groups::GroupsState groups_;
    void groupsReset();
    void groupsNoteGenerate(uint32_t doId);
    bool groupsLive() const;
    void groupsEnsure(bool entered = false);
    bool groupsHandleSetField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool groupsSendContext();
    void groupsSendBoardRequest();
    void groupsName(groups::GroupView& g) const;
    void groupsResult(uint8_t op, uint8_t code, uint32_t groupId);
    bool friendsHandleEnter(const dc::ClassDesc& cls, DatagramReader& r, uint32_t doId, const uint16_t* req,
                            uint16_t reqCount, bool other);
    bool friendsHandleSetField(DatagramReader& r, uint32_t doId, uint16_t fieldId);
    bool friendsOwnField(DatagramReader& r, uint16_t fieldId);
    void friendsNoteToon(const RemoteToon& t);
    void friendsHandleLeaving(uint32_t doId);
    void friendsUpdate();
    void friendsReset();
    void friendsPush(FriendEventType type, uint32_t doId);
    void friendsLogWhisper(uint32_t otherId, WhisperKind kind, uint16_t index, const char* text,
                           const char* nameIfUnknown = nullptr);
    void friendsSetRequest(RequestState s);
    const char* friendsNameOf(uint32_t doId) const;
    void friendsAnswerTeleportQuery(uint32_t requesterId);
    // ===================== end friends (private) =====================

    Event events_[kEventQueue];
    uint32_t evHead_ = 0, evTail_ = 0;
    uint32_t leftZoneBoundary_ = 0;
    bool leftZonePending_ = false;
    // The course can be deleted in the same receive batch as the exit.
    uint32_t pendingGolfExit_ = 0, golfExitBoundary_ = 0;
    // A dropped state change can leave a peer walking Sad after healing.
    // Preserve one refresh per active slot at the full queue's boundary.
    static_assert(kMaxRemoteToons <= 64);
    uint64_t pendingAnims_ = 0;
    uint32_t animBoundary_ = 0;
    uint32_t droppedEvents_ = 0;
    // Parse checks (checkParsed): one log per class / field id.
    void checkParsed(const DatagramReader& r, uint32_t bodyStart, bool isField, uint16_t id);
    uint8_t parseWarnedClasses_[1024 / 8] = {};
    uint8_t parseWarnedFields_[8192 / 8] = {};

    uint32_t bytesIn_ = 0, bytesOut_ = 0, msgsIn_ = 0, msgsOut_ = 0;
    // ===================== boss protocol (client_boss.cpp) =====================
public:
    const CeoChild& ceoChildSlot(int slot) const { return ceoChildren_[slot]; }
    const CeoChild* findCeoChild(uint32_t id) const;
    bool sendCeoControl(uint32_t id, bool enter, bool hit = false);
    bool sendCeoClear(uint32_t id);
    bool sendCeoAim(uint32_t id, uint8_t sequence, float heading);
    bool sendCeoWater(uint32_t id, const float endpoints[6]);
    bool sendCeoWaterHit(uint32_t id, uint8_t damage);
    bool sendCeoGolf(uint32_t id, uint8_t power, float angle, uint8_t sequence);
    bool sendCeoBallHit(uint32_t id, uint8_t damage);
    bool sendCeoFood(int8_t belt, int8_t slot, uint32_t sequence, bool toonup = false);
    bool sendCeoServe(uint32_t table, uint8_t seat);
    enum class CeoTableAction { Reached, Hit, Away };
    bool sendCeoTable(uint8_t index, CeoTableAction action);
    bool sendCeoZap(float x, float y, float z, float heading, uint8_t attack);
    const BossState* boss() const { return boss_.active ? &boss_ : nullptr; }
    uint16_t bossPies() const { return bossPies_; }
    unsigned bossSummonsCount() const;
    uint8_t bossPinkSlips() const { return bossPinkSlips_; }
    uint8_t bossPieType() const { return bossPieType_; }
    const CjChild& cjChildSlot(int index) const { return cjChildren_[index]; }
    const CjChild* findCjChild(uint32_t doId) const;
    enum class CjCannonAction { Enter, Leave, Aim, Fire, Landed };
    bool sendCjCannon(uint32_t cannonId, CjCannonAction action, float rotation = 0, float elevation = 10);
    bool sendCjChair(uint32_t cannonId, uint8_t chairIndex);
    enum class CjEvidence { Witness, Defense, Toon, Lawyer };
    bool sendCjEvidence(CjEvidence action, uint32_t target = 0);
    bool sendCjZap(float x, float y, float z, float heading, uint8_t attack);
    const CfoChild& cfoChildSlot(int index) const { return cfoChildren_[index]; }
    const CfoChild* findCfoChild(uint32_t doId) const;
    bool sendCfoControl(uint32_t craneId, bool control);
    bool sendCfoClear(uint32_t craneId);
    bool sendCfoCable(uint32_t craneId, uint8_t sequence, float y, float h, const float links[3][3]);
    enum class CfoAction { Grab, Drop, Floor, Free, Hit, Initial, Stun, Battle, Treasure, Destroy };
    bool sendCfoObject(uint32_t objectId, CfoAction action, float value = 0,
                       float x = 0, float y = 0, float z = 0, float heading = 0);
    bool sendCfoPose(uint32_t objectId, float x, float y, float z, float heading);
    bool sendCfoReward();
    bool spendBossPie();
    bool sendBossEnter();
    bool sendBossExit();
    bool sendBossNear(bool near);
    bool sendBossBarrier(uint16_t context);
    bool sendBossBattleBarrier(uint32_t battleId, uint16_t context);
    bool sendVpTouchCage();
    bool sendVpHitInsides();
    bool sendVpHit();
    bool sendVpFinalPie();
    bool sendVpHitToon(uint32_t toonId);
    bool sendBossZap(float x, float y, float z, float heading, float directionX,
                     float directionY, uint8_t attack);
private:
    bool handleBossEnter(uint32_t doId, uint16_t classId, DatagramReader& reader,
                         const uint16_t* required, uint16_t count, bool other);
    bool handleBossField(DatagramReader& reader, uint32_t doId, uint16_t fieldId);
    bool bossOwnField(DatagramReader& reader, uint16_t fieldId);
    bool bossBattleField(Battle& battle, DatagramReader& reader, uint16_t fieldId);
    void positionBossBattle(Battle& battle);
    bool bossParticipant() const;
    bool handleCjEnter(uint32_t doId, uint16_t classId, DatagramReader& reader,
                       const uint16_t* required, uint16_t count, bool other);
    bool handleCjField(DatagramReader& reader, uint32_t doId, uint16_t fieldId);
    bool cjParticipant(const char* phase) const;
    CjChild* cjChild(uint32_t doId);
    CjChild cjChildren_[kMaxCjChildren];
    bool handleCfoEnter(uint32_t doId, uint16_t classId, DatagramReader& reader,
                        const uint16_t* required, uint16_t count, bool other);
    bool handleCfoField(DatagramReader& reader, uint32_t doId, uint16_t fieldId);
    void bossLeaving(uint32_t doId);
    void resetBoss();
    bool cfoParticipant() const;
    CfoChild* cfoChild(uint32_t doId);
    CfoChild cfoChildren_[kMaxCfoChildren];
    bool cfoRewardSent_ = false;
    bool handleCeoEnter(uint32_t id, uint16_t classId, DatagramReader& reader,
                        const uint16_t* required, uint16_t count, bool other);
    bool handleCeoField(DatagramReader& reader, uint32_t id, uint16_t field);
    bool ceoParticipant(const char* phase) const;
    CeoChild* ceoChild(uint32_t id);
    CeoChild ceoChildren_[kMaxCeoChildren];
    BossState boss_;
    uint16_t bossPies_ = 0;
    uint8_t bossPieType_ = 0;
    uint8_t bossPinkSlips_ = 0;
    uint8_t bossSummons_[32] = {}; // Owner inventory, updated only by the AI.
    // ===================== end boss protocol =====================

};

} // namespace tt::net
