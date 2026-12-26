// Street cog battles, client side: the DistributedBattle state machine (docs/design/combat.md
// sections 3 to 7, "Client implementation status"). It decides what the local toon is doing in a
// fight, sends the clsend fields at the right moments, places and animates the participants
// (placeholder visuals: poses, hops, tint flashes, damage numbers) and answers the bottom-screen
// battle panel (ui/battle_panel.*).
//
// No 3DS headers: this file is built for the host by tools/nettest (against the fake server's
// scripted battle) as well as for the 3DS. Drawing lives elsewhere: main.cpp copies the poses
// into world/suits.* and world/remote_toons.*, moves the local player and reads the camera.
//
// Lifecycle:  Idle -> Requested (requestBattle sent, or toonRequestJoin) -> FaceOff -> Waiting /
//             Input / Chosen / Movie rounds -> Reward -> Idle (setState Resume, or the battle
//             object / our membership going away).
#pragma once

#include <cstdint>

#include "net/client.h"
#include "world/suit_path.h"
#include "world/battle_camera.h"

namespace tt::world {

class BattleFx;

// ToonAnim values (world/toon_avatar.h; main.cpp static_asserts they match).
constexpr uint8_t kBattleAnimNeutral = 0;
constexpr uint8_t kBattleAnimWalk = 1;
constexpr uint8_t kBattleAnimRun = 2;
constexpr uint8_t kBattleAnimAttack = 4; // the wave clip: gags without their own clip yet
// Battle clips (bake_toon.py ANIMS; loaded for the local toon by ToonClipSet, kBattleClipNames).
constexpr uint8_t kBattleAnimClip0 = 10;
enum BattleClip : uint8_t {
    kClipThrow = 0,
    kClipPushButton,
    kClipCringe,
    kClipSidestep,
    kClipVictory,
    kClipLose,
    // [cog attacks] Toon reactions
    kClipConked,
    kClipSidestepRight,
    kClipDuck,
    kClipSlipForward,
    kClipSlipBackward,
    // Gag clips (Movie*.py): Toon-Up, Trap, Lure, Sound, Squirt (toonAttackClip)
    kClipTickle,
    kClipSmooch,
    kClipHappyDance,
    kClipSprinkleDust,
    kClipJuggle,
    kClipClimb,
    kClipToss,
    kClipBattlecast,
    kClipHoldMagnet,
    kClipHypnotize,
    kClipSound,
    kClipSpit,
    kClipWaterGun,
    kClipHoldBottle,
    kClipFirehose,
    kNumBattleClips
};
extern const char* const kBattleClipNames[kNumBattleClips];
// The Toon's clip for a gag (track, level), as the stock movies play it.
BattleClip toonAttackClip(int track, int level);
// Cog battle clips (suit bake; BattleActorPose::clipArg = attack index for kSuitAnimAttack).
constexpr uint8_t kSuitAnimReactPie = 10, kSuitAnimReactSquirt = 11, kSuitAnimAttack = 12, kSuitAnimLose = 13,
                  kSuitAnimDodge = 14;

// ToontownBattleGlobals track ids and BattleBase special values.
enum BattleTrack : int { kTrackHeal = 0, kTrackTrap, kTrackLure, kTrackSound, kTrackThrow, kTrackSquirt, kTrackDrop };
constexpr int kAttackPass = 98;  // BattleBase.PASS
constexpr int kAttackSos = 99, kAttackNpcSos = 97, kAttackPetSos = 96, kAttackFire = 100; // SOS, NPCSOS, PETSOS, FIRE
constexpr int kAttackNone = -1;  // NO_ATTACK

// BattleBase.attackAffectsGroup(track, level) (AvPropTargetCat[AvPropTarget[track]][level]).
inline bool attackAffectsGroup(int track, int level) {
    // ToontownBattleGlobals.AvPropTargetCat[AvPropTarget[track]][level]
    static const uint8_t kCat[4][7] = {{0, 1, 0, 1, 0, 1, 1}, {0, 0, 0, 0, 0, 0, 0}, {1, 1, 1, 1, 1, 1, 1}, {0, 0, 0, 0, 0, 0, 1}};
    static const uint8_t kTarget[7] = {0, 3, 0, 2, 3, 3, 3};
    if (track < 0 || track > 6 || level < 0 || level > 6) return false;
    return kCat[kTarget[track]][level] != 0;
}

// A participant's pose for this frame.
struct BattleActorPose {
    uint32_t doId;
    float x, y, z, h;   // feet, heading (degrees)
    float hop;          // extra height while attacking (shadow stays on the ground)
    float scale;        // 1 = normal
    float joinScale;    // cogs: boss battle entrance scale (showSuitsJoining), 1 once grown
    float flash;        // 0..1 hit tint
    uint8_t anim;       // kBattleAnim* (toons) or SuitAnim / kSuitAnim* (cogs)
    int8_t clipArg;     // cogs: the attack index for kSuitAnimAttack
    uint32_t clipStartMs; // when this clip started (one-shots play from here)
    bool hidden;
};

// Floating text over an actor (damage numbers, misses): world position of the spawn point.
struct BattlePopup {
    float x, y, z;
    float age;          // seconds
    float rise;         // screen pixels per second to float up (0 = stay put)
    char text[40];      // a damage number, or a line said in a movie ("Hi Peach! Glad to help!")
    uint32_t color;     // ABGR, as ui::Balloons takes it
};

enum class BattlePhase : uint8_t {
    Idle,       // not fighting
    Requested,  // requestBattle / toonRequestJoin sent, waiting for the AI
    FaceOff,    // cog and toon walk to their slots
    Waiting,    // between rounds, or we are pending (joined after the round started)
    Input,      // WaitForInput and we may choose
    Chosen,     // we chose (or timed out): waiting for the others / the movie
    Movie,      // PlayMovie
    Reward,     // the victory panel
};

struct BattleCogView {
    uint32_t doId;
    char name[28];  // "Flunky"
    int level;      // displayed level
    int hp, maxHp;  // maxHp 0 = not known yet (drawn full: a Cog joins at full health)
    bool active, lured, trapped;
    char code[4];   // SuitDNA head code ("f", "tbc"); empty until the DNA arrives
    bool skelecog;
};
constexpr int kBattleToonCards = 4; // net::kBattleToons (a battle holds four toons)
struct BattleToonView {
    uint32_t doId;
    char name[24];
    bool active, running, local;
    // TownBattleToonPanel's laff meter: broadcast setHp / setMaxHp (maxHp 0 = not known yet),
    // the head species and head colour from the toon's DNA.
    int hp, maxHp;
    int species;     // world::Species
    float rgb[3];
    // This round's pick (setChosenToonAttacks): kChoiceNone until the toon chooses, else
    // kChoiceGag (chosenTrack / chosenLevel), kChoicePass or kChoiceSos.
    enum Choice : uint8_t { kChoiceNone, kChoiceGag, kChoicePass, kChoiceSos, kChoiceFire } choice;
    int8_t chosenTrack, chosenLevel;
};
struct BattleRewardRow {
    int track;
    int earned, orig;
};
// What the bottom-screen panel shows.
struct BattleView {
    BattlePhase phase = BattlePhase::Idle;
    int secondsLeft = -1;          // WaitForInput countdown (20 s), -1 = none
    int numCogs = 0;
    BattleCogView cogs[net::kBattleSuits];
    int numToons = 0;
    BattleToonView toons[net::kBattleToons];
    bool canRun = false;
    const char* status = "";       // one line under the title
    int numRewardRows = 0;
    BattleRewardRow reward[7];
    int cogsDefeated = 0;
    // A facility battle that is not the floor's last (DistributedLevelBattle 'Reward'): upstream
    // only plays the victory dance; no experience is sent and RewardPanel is not shown.
    bool floorReward = false;
    bool rewardSent = false;
    // ---- tutorial ----
    // DistributedBattleTutorial: InventoryNew.show with tutorialFlag points arrows at the
    // throw and squirt buttons under "Click a gag to attack" (TTLocalizer.InventoryClickToAttack).
    bool tutorialArrows = false;
    // Movie.playTutorialReward's TTDialog (MovieTutorialReward1 / 2) over the RewardPanel, or null.
    const char* tutorialDialog = nullptr;
    // ---- end tutorial ----
    // InventoryNew's battle buttons: Fire needs a pink slip (setPinkSlips); SOS lists our
    // Rescued Toons (setNPCFriendsDict: NPC id, calls left). The tutorial hides both.
    int pinkSlips = 0;
    bool canSos = false, canFire = false;
    int numSosCards = 0;
    struct SosCard {
        uint16_t npcId;
        uint8_t count;
    } sosCards[16] = {};
};

// One step of the round's movie in the order Movie.py plays it, as Battle::buildMovie timed it
// (ms after the movie starts), so the battle camera frames exactly what is on screen.
struct BattleMovieStep {
    enum Kind : uint8_t { kToonGag, kSpecial, kSuit } kind;
    uint32_t startMs, durMs;
    uint32_t who, target;  // doIds (target 0 = none / group)
    int8_t track, level;   // kToonGag: the gag played (an SOS Toon's own gag too); kSuit: level = attack
    bool group;            // kSuit: every toon is a target
};

// What the panel asks for.
struct BattleAction {
    // NpcSos: call Rescued Toon `target` (an NPC id). Fire: pink-slip the cog `target`.
    enum Kind : uint8_t { None, Attack, Pass, Run, Continue, NpcSos, Fire } kind = None;
    int track = 0, level = 0;
    uint32_t target = 0; // cog doId (toon doId for single target heals); 0 for group attacks
};

// Where a cog is right now (world/suits.*), for cogs that join an existing fight.
struct CogPoseSource {
    bool (*pose)(void* user, uint32_t doId, float* x, float* y, float* z, float* h) = nullptr;
    void* user = nullptr;
    // DistributedBattleFinal: a joiner leaves the boss at scale joinHeight / height and grows to 1
    // over 1.5 s starting 1.5 s into its walk (0: no entrance scale).
    float joinHeight = 0.0f;
};
// DistributedBattleFinal.showSuitsJoining: a boss battle's joining Cogs walk out of the boss
// cog (setPos(bossCog, 0, 0, 0)), not from where their actors stand. user: float[3] position.
constexpr float kBossJoinHeight = 3.8f; // suit.setScale(3.8 / suit.height)
inline bool bossCogOrigin(void* user, uint32_t, float* x, float* y, float* z, float* h) {
    const float* p = static_cast<const float*>(user);
    *x = p[0], *y = p[1], *z = p[2], *h = 0.0f;
    return true;
}

class Battle {
public:
    static constexpr int kMaxPopups = 12;
    static constexpr int kMaxFx = 72;

    void reset();

    // The local toon touched a walking cog (world/suits.* touching()): sends requestBattle with the
    // cog's pose and starts waiting. toon* is where we stood (the battle walk starts there).
    bool requestBattle(net::Client& client, uint32_t cogDoId, float cogX, float cogY, float cogZ, float cogH,
                       float toonX, float toonY, float toonZ, float toonH, uint32_t nowMs);
    // Facility cogs (DistributedFactorySuit.requestBattle, world/level.*): local* is the cog's
    // pose in its parent entity's space, as upstream sends it.
    bool requestLevelBattle(net::Client& client, uint32_t cogDoId, float localX, float localY, float localZ,
                            float localH, float toonX, float toonY, float toonZ, float toonH, uint32_t nowMs);
    // Walking into another toon's fight (lockout radius 9): toonRequestJoin. Call every frame.
    void checkJoin(net::Client& client, float toonX, float toonY, float toonZ, float toonH, uint32_t nowMs);
    // Join one battle now, wherever it is (a level battle blocker: BattleBlocker.startBattle).
    bool requestJoin(net::Client& client, uint32_t battleId, float toonX, float toonY, float toonZ, float toonH,
                     uint32_t nowMs);
    bool idle() const { return phase_ == BattlePhase::Idle; }

    void handleEvent(const net::Event& ev, net::Client& client, uint32_t nowMs);
    void update(net::Client& client, uint32_t nowMs, float dt, const CogPoseSource& cogs);
    // The panel's choice (only honoured in WaitForInput / Reward).
    void perform(net::Client& client, const BattleAction& a, uint32_t nowMs);
    // Test hook (also used by the unattended autotest): pick the first usable gag and cog ourselves.
    // forcedTrack: a gag track 0..6, -1 for the normal choice, or kAutoPass to pass every round.
    static constexpr int kAutoPass = 7;
    void setAutoPlay(bool on, int forcedTrack = -1) { autoPlay_ = on; forcedTrack_ = forcedTrack; }
    void setAutoDelay(uint32_t ms) { autoDelayMs_ = ms ? ms : 700; } // test-only: the pick's wait
    void setForcedTrack(int track) { forcedTrack_ = track; }
    int forcedTrack() const { return forcedTrack_; }

    int numMovieSteps() const { return numSteps_; }
    // buildMovie records each step here (public for the camera host test).
    void addStep(BattleMovieStep::Kind kind, uint32_t start, uint32_t dur, uint32_t who, uint32_t target, int track,
                 int level, bool group = false) {
        if (numSteps_ < kMaxSteps)
            steps_[numSteps_++] = BattleMovieStep{kind, start, dur, who, target, int8_t(track), int8_t(level), group};
    }
    const BattleMovieStep& movieStep(int i) const { return steps_[i]; }

    BattleCamera& camera() { return camera_; }
    const BattleCamera& camera() const { return camera_; }

    // ---- state for main.cpp ----
    bool active() const { return phase_ != BattlePhase::Idle; }      // lock the toon, stop broadcasting
    bool inBattle() const { return phase_ > BattlePhase::Requested; } // positions and camera are ours
    BattlePhase phase() const { return phase_; }
    uint32_t battleId() const { return battleId_; }
    bool localSentFaceOff() const { return faceOffSent_; }
    // One-shot message for a toast ("That cog is busy"), nullptr when none.
    const char* popMessage();
    // True once after a battle ended with our toon at 0 laff (main teleports to the playground).
    bool popWentSad();

    int numSuitPoses() const { return numSuitPoses_; }
    const BattleActorPose& suitPose(int i) const { return suitPoses_[i]; }
    int numToonPoses() const { return numToonPoses_; }
    const BattleActorPose& toonPose(int i) const { return toonPoses_[i]; }
    bool localPose(BattleActorPose* out) const;
    int numPopups() const { return numPopups_; }
    const BattlePopup& popup(int i) const { return popups_[i]; }
    // Fixed orbit camera (BattleCamDefaultPos/Hpr, pulled back a little for our 55 degree FOV).
    void cameraEye(float* x, float* y, float* z) const;
    void cameraTarget(float* x, float* y, float* z) const;

    void fillView(const net::Client& client, uint32_t nowMs, BattleView* out) const;

    void setFx(BattleFx* fx) { battleFx_ = fx; }
    bool actorPos(uint32_t doId, float* x, float* y, float* z, float* h, bool* isToon = nullptr) const;
    // [cog attacks]
    const char* actorCogCode(uint32_t doId) const;
    // The battle's own node: its centre on the ground and heading (DistributedBattleBase.setPosHpr).
    void center(float* x, float* y, float* z, float* h) const { *x = bx_, *y = by_, *z = bz_, *h = bh_; }
    float actorHeight(uint32_t doId) const; // nametag height (Suit.height for Cogs); 0 if unknown
    // ---- tutorial ----
    // DistributedBattleTutorial: no input timer (startTimer hides it and the AI never times the
    // round out) and its reward is Movie.playTutorialReward, which world/tutorial.* plays; that
    // movie's end (handleRewardDone) sends rewardDone through finishTutorialReward().
    bool tutorialBattle() const { return tutorial_; }
    bool tutorialRewardPending() const { return tutorial_ && phase_ == BattlePhase::Reward && !rewardSent_; }
    void finishTutorialReward(net::Client& client);
    // ---- end tutorial ----

private:
    struct Actor {
        bool used = false, isToon = false;
        uint32_t doId = 0;
        float x = 0, y = 0, z = 0, h = 0;       // displayed
        float fx = 0, fy = 0, fh = 0;           // move origin
        float tx = 0, ty = 0, th = 0;           // move target
        uint32_t moveStartMs = 0;
        float moveDur = 0;                      // seconds
        bool hasTarget = false;
        bool moving = false;
        float height = 5.0f;                    // nametag / popup height
        bool joinPending = false, joinSent = false;
        uint32_t joinAtMs = 0;
        // Movie effects.
        uint32_t attackStart = 0, attackEnd = 0;
        uint32_t flashEnd = 0;
        uint32_t dieStart = 0;
        bool dying = false, hidden = false;
        // Cogs: damage shown by this battle's movies since the AI last sent setHP (upstream
        // lowers suit.currHP locally; the AI only resends it after the battle).
        int damage = 0;
        int8_t attackTrack = -1;     // toons: gag of the current attack; cogs: attack index
        int8_t attackLevel = 0;      // toons: the gag level (picks the Movie*.py clip)
        int8_t reactTrack = -1;      // cogs: the gag track that hit them (pie vs squirt react)
        uint32_t clipStartMs = 0;
        uint32_t reactUntil = 0;     // toons: cringe (hit) / sidestep (miss) until then
        bool reactHit = false;
        // [cog attacks]
        char cogCode[8] = {};
        int8_t reactClip = -1;
        int baseHp = -1;
        uint32_t faceUntil = 0;
        float faceH = 0;
        float joinScale = 1.0f;      // boss battle entrance: scale until joinGrowMs, then grows to 1
        uint32_t joinGrowMs = 0;
    };
    // kFxSay: `value` indexes says_ (a line over `who`); kFxGesture: the throw clip toward `other`
    // with no gag prop (MovieFire's pink slip).
    enum FxKind : uint8_t { kFxAttack, kFxHit, kFxMiss, kFxHeal, kFxDie, kFxSay, kFxGesture };
    struct Fx {
        uint32_t at;     // ms after the movie started
        uint8_t kind;
        uint32_t who;    // actor doId
        uint32_t other;  // target doId (attacks)
        int16_t value;   // damage / heal / attack length in ms
        int8_t track;    // attacks: gag track (ToontownBattleGlobals), -1 for cogs
        int8_t level;    // gag level (0..6), or suit attack index
    };

    // geometry
    void toWorld(float lx, float ly, float* wx, float* wy) const;
    void fromWorld(float wx, float wy, float* lx, float* ly) const;
    void begin(net::Client& client, const net::Battle& nb, const CogPoseSource& cogs, uint32_t nowMs);
    void leave(net::Client& client, bool sad);
    void syncMembers(net::Client& client, const net::Battle& nb, const CogPoseSource& cogs, uint32_t nowMs);
    void retarget(const net::Battle& nb, uint32_t nowMs);
    void goTo(Actor& a, float tx, float ty, float th, float speed, uint32_t startMs, float durOverride);
    void onState(net::Client& client, const net::Battle& nb, uint32_t nowMs);
    void startMovie(net::Client& client, const net::Battle& nb, uint32_t nowMs);
    void buildMovie(const net::Client& client, const net::BattleMovie& m);
    void runFx(uint32_t nowMs);
    void addFx(uint32_t at, uint8_t kind, uint32_t who, uint32_t other, int value, int track = -1, int level = 0);
    void addPopup(const Actor& a, const char* text, uint32_t color, uint32_t nowMs, uint32_t lifeMs = 1600,
                  float rise = 28.0f);
    void computePoses(uint32_t nowMs);
    void autoPick(net::Client& client, const net::Battle& nb);
    Actor* findActor(uint32_t doId);
    int memberIndex(const uint32_t* list, int n, uint32_t doId) const;
    static int memberIndex_(const Actor* arr, uint32_t doId); // index of doId in a 4-slot actor array, or -1

    BattlePhase phase_ = BattlePhase::Idle;
    uint32_t battleId_ = 0;
    uint32_t doneBattle_ = 0;      // a battle we left; ignore it until its object is gone
    uint32_t requestMs_ = 0;
    uint32_t cooldownUntilMs_ = 0;
    uint32_t joinCooldownMs_ = 0;
    uint32_t nowMs_ = 0;
    float reqX_ = 0, reqY_ = 0, reqZ_ = 0, reqH_ = 0; // where the toon stood when it started
    bool joining_ = false;

    // geometry of the battle node
    float bx_ = 0, by_ = 0, bz_ = 0, bh_ = 0;
    uint32_t localId_ = 0;

    Actor suits_[net::kBattleSuits];
    Actor toons_[net::kBattleToons];

    // what we have already reacted to
    uint32_t seenMembers_ = 0, seenState_ = 0, seenAdjust_ = 0, seenMovie_ = 0;
    uint8_t seenToonsJoining_ = 0, seenSuitsJoining_ = 0;
    net::BattleStateId state_ = net::BattleStateId::None;

    // timers (local ms)
    uint32_t faceOffStartMs_ = 0, faceOffEndMs_ = 0;
    bool faceOffSent_ = false;
    uint32_t inputEndMs_ = 0;
    bool chose_ = false;
    bool timeoutSent_ = false;
    uint32_t adjustDoneAtMs_ = 0;
    bool adjustPending_ = false;
    uint32_t rewardStartMs_ = 0;
    bool rewardSent_ = false;
    bool running_ = false;
    bool autoPlay_ = false;
    uint32_t autoAtMs_ = 0;
    uint32_t autoDelayMs_ = 700;
    bool wentSad_ = false;
    const char* message_ = nullptr;
    bool tauntShown_ = false;

    // movie
    static constexpr int kMaxSteps = 8, kMaxSays = 8;
    BattleMovieStep steps_[kMaxSteps] = {};
    int numSteps_ = 0;
    char says_[kMaxSays][40] = {};
    int numSays_ = 0;
    int addSay(const char* text);
    Fx fx_[kMaxFx];
    int numFx_ = 0, fxCursor_ = 0;
    uint32_t movieStartMs_ = 0, movieEndMs_ = 0;
    uint32_t movieRetryMs_ = 0; // last movieDone attempt; resent while PlayMovie ignores the first
    bool movieSent_ = false;
    bool moviePlaying_ = false;
    BattleFx* battleFx_ = nullptr;

    BattlePopup popups_[kMaxPopups];
    uint32_t popupStartMs_[kMaxPopups] = {};
    uint32_t popupLifeMs_[kMaxPopups] = {};
    int numPopups_ = 0;

    bool finalBattle_ = false;
    BattleActorPose suitPoses_[net::kBattleSuits];
    BattleActorPose toonPoses_[net::kBattleToons];
    int numSuitPoses_ = 0, numToonPoses_ = 0;

    BattleCamera camera_;
    uint32_t round_ = 0;
    int forcedTrack_ = -1;
    // ---- tutorial ----
    bool tutorial_ = false;
    // ---- end tutorial ----
};

} // namespace tt::world
