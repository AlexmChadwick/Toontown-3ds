#include "core/gpu_sync.h"
#include "game/minigame_session.h"
#include "world/toon_dna.h"
#include "world/toon_avatar.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "net/dc_generated.h"

namespace tt::game {

namespace {

// This client's avIdList index in the minigame (0 when it is not listed).
int mySlot(const net::Client& client) {
    const net::Minigame* mg = client.minigame();
    if (!mg) return 0;
    for (int i = 0; i < mg->numParticipants && i < net::kMinigamePlayers; ++i)
        if (mg->participants[i] == client.avatarId()) return i;
    return 0;
}

constexpr const char* kDir = "sdmc:/3ds/toontown3ds/data/minigames/";
constexpr u16 kRaceGameId = 1;      // ToontownGlobals.RaceGameId
constexpr u16 kCannonGameId = 2;    // ToontownGlobals.CannonGameId
constexpr u16 kTagGameId = 3;       // ToontownGlobals.TagGameId
constexpr u16 kPatternGameId = 4;   // ToontownGlobals.PatternGameId
constexpr u16 kRingGameId = 5;      // ToontownGlobals.RingGameId
constexpr u16 kMazeGameId = 6;      // ToontownGlobals.MazeGameId
constexpr u16 kTugGameId = 7;       // ToontownGlobals.TugOfWarGameId
constexpr u16 kCatchGameId = 8;     // ToontownGlobals.CatchGameId
constexpr u16 kDivingGameId = 9;    // ToontownGlobals.DivingGameId
constexpr u16 kTargetGameId = 10;   // ToontownGlobals.TargetGameId
constexpr u16 kPairingGameId = 11;  // ToontownGlobals.PairingGameId
constexpr u16 kVineGameId = 12;     // ToontownGlobals.VineGameId
constexpr u16 kIceGameId = 13;      // ToontownGlobals.IceGameId
constexpr u16 kCogThiefGameId = 14; // ToontownGlobals.CogThiefGameId
constexpr u16 kTwoDGameId = 15;     // ToontownGlobals.TwoDGameId
constexpr u16 kPhotoGameId = 16;    // ToontownGlobals.PhotoGameId

constexpr float kRulesSec = 4.0f;   // our rules screen
constexpr float kToonCatchRadius = 0.7f;
constexpr float kToonReach = 3.5f;


float lerpf(float a, float b, float t) { return a + (b - a) * t; }

} // namespace

void MinigameSession::setPhase(Phase p) {
    phase_ = p;
    phaseMs_ = 0;
}

void MinigameSession::unloadCatch() {
    ground_.unload();
    for (auto& o : objects_) o.unload();
}

void MinigameSession::unloadCurrent() {
    // Purchase models share the Catch batch, even on non-Catch rides.
    // Forget completed paths and cancel staged loads before retiring models.
    assetBatch_.clear();
    ::tt::gpu::fenceForZoneLoad();
    rewardStage_.unload();
    roomStage_.unload();
    stageTime_ = -1.0f;
    if (isCatch_) unloadCatch();
    if (isCannon_) cannon_.shutdown();
    if (isTug_) tug_.shutdown();
    if (isRing_) ring_.shutdown();
    if (isMaze_) maze_.shutdown();
    if (isPairing_) pairing_.shutdown();
    if (isDiving_) diving_.shutdown();
    if (isVine_) vine_.shutdown();
    if (isTarget_) target_.shutdown();
    if (isCogThief_) cogThief_.shutdown();
    if (isTwoD_) twoD_.shutdown();
    if (isTag_) tag_.shutdown();
    if (isPattern_) pattern_.shutdown();
    if (isIce_) ice_.shutdown();
    if (isRace_) race_.shutdown();
    if (isPhoto_) photo_.shutdown();
    purchasePanel_.close();
}

void MinigameSession::shutdown() {
    unloadCurrent();
    purchasePanel_.shutdown();
    phase_ = Phase::Off;
}

void MinigameSession::begin(net::Client& client, u32 zone, u16 gameId, u32 homeHood, u32 nowMs) {
    unloadCurrent();
    zone_ = zone;
    gameId_ = gameId;
    home_ = homeHood;
    startedGame_ = endedGame_ = completedPurchase_ = false;

    isCatch_ = (gameId == kCatchGameId);
    isCannon_ = (gameId == kCannonGameId);
    isTug_ = (gameId == kTugGameId);
    isRing_ = (gameId == kRingGameId);
    isMaze_ = (gameId == kMazeGameId);
    isPairing_ = (gameId == kPairingGameId);
    isDiving_ = (gameId == kDivingGameId);
    isVine_ = (gameId == kVineGameId);
    isTarget_ = (gameId == kTargetGameId);
    isCogThief_ = (gameId == kCogThiefGameId);
    isTwoD_ = (gameId == kTwoDGameId);
    isTag_ = (gameId == kTagGameId);
    isPattern_ = (gameId == kPatternGameId);
    isIce_ = (gameId == kIceGameId);
    isRace_ = (gameId == kRaceGameId);
    isPhoto_ = (gameId == kPhotoGameId);

    joinedSent_ = readySent_ = doneSent_ = exitedSent_ = purchaseExitSent_ = false;
    fruitsCaught_ = anvilsHit_ = 0;
    returnHood_ = 0;

    // Trolley.handlePlayMinigame: setParent(SPHidden), then hood's quiet zone.
    client.sendSetParent(1);
    client.changeZone(zone);
    setPhase(Phase::Joining);
    phaseMs_ = nowMs;

    const char* gName = isCatch_ ? "Catching Game"
                      : isCannon_ ? "Cannon Game"
                      : isTug_ ? "Tug-of-War"
                      : isRing_ ? "Ring Game"
                      : isMaze_ ? "Maze Game"
                      : isPairing_ ? "Toon Memory Game"
                      : isDiving_ ? "Treasure Dive"
                      : isVine_ ? "Jungle Vines"
                      : isTarget_ ? "Toon Slingshot"
                      : isCogThief_ ? "Cog Thief"
                      : isTwoD_ ? "Toon Escape"
                      : isTag_ ? "Tag Game"
                      : isPattern_ ? "Match Minnie"
                      : isIce_ ? "Ice Slide"
                      : isRace_ ? "Race Game"
                      : isPhoto_ ? "Photo Fun"
                      : "Trolley game";
    snprintf(title_, sizeof(title_), "%s", gName);
    snprintf(lines_[0], sizeof(lines_[0]), "Off to the game...");
    lines_[1][0] = lines_[2][0] = 0;

    TT_LOG("minigame: game %u (%s) in zone %lu (home %lu)", unsigned(gameId), gName,
           static_cast<unsigned long>(zone), static_cast<unsigned long>(homeHood));
}

void MinigameSession::loadCatch(int numPlayers) {
    char path[96];
    snprintf(path, sizeof(path), "%scatch_ground_%d.ttm", kDir, numPlayers < 2 ? 2 : numPlayers > 4 ? 4 : numPlayers);
    assetBatch_.load(ground_, path);
    for (int i = 0; i < catchgame::kNumDropTypes; i++) {
        snprintf(path, sizeof(path), "%scatch_%s.ttm", kDir, catchgame::dropTypeName(i));
        assetBatch_.load(objects_[i], path);
    }
}

void MinigameSession::handleEvent(const net::Event& ev, net::Client& client, u32 nowMs) {
    using net::EventType;
    if (phase_ == Phase::Off) return;
    const net::Minigame* mg = client.minigame();

    switch (ev.type) {
    case EventType::MinigameUp:
        if (!mg) break;
        if (!joinedSent_ && client.sendMinigameJoined()) joinedSent_ = true;

        if (isCatch_) {
            double diff = 0;
            const u32 hood = mg->trolleyZone - mg->trolleyZone % 1000;
            static const u32 kSafeZones[6] = {2000, 1000, 5000, 4000, 3000, 9000};
            for (int i = 0; i < 6; i++)
                if (kSafeZones[i] == hood) diff = i / 5.0;
            if (mg->difficultyOverride != net::kNoDifficultyOverride) diff = mg->difficultyOverride / 65536.0;
            sched_.init(mg->doId, hood ? hood : home_, mg->numParticipants, diff);
            loadCatch(mg->numParticipants);
            nextDrop_ = 0;
            for (Live& l : live_) l = Live{};
            int idx = 0;
            for (int i = 0; i < mg->numParticipants; i++)
                if (mg->participants[i] == client.avatarId()) idx = i;
            tx_ = (idx - (mg->numParticipants - 1) * 0.5f) * 4.0f;
            ty_ = 0;
            th_ = 180.0f;
            speed_ = 0;
            stunned_ = eating_ = 0;
            snprintf(lines_[0], sizeof(lines_[0]), "Catch the falling %ss!", catchgame::dropTypeName(sched_.fruit));
            snprintf(lines_[1], sizeof(lines_[1]), "Watch out for the anvils.");
            snprintf(lines_[2], sizeof(lines_[2]), "Circle Pad: run");
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isCannon_) {
            cannon_.init(client, nowMs, autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isTug_) {
            tug_.init(client, nowMs, autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isRing_) {
            ring_.init(client, nowMs, autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isMaze_) {
            maze_.init(client, nowMs, autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isPairing_) {
            pairing_.init(client, nowMs, autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isDiving_) {
            diving_.init(client, nowMs, autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isVine_) {
            vine_.init(client, nowMs, autoPlay_);
            {
                // calcToonOffset: def_joint_left_hold in 'swing' frame 86 by legs x torso size (stock Actor,
                // tools/pipeline/bake_toon.py's parts), times OTPGlobals.toonBodyScales.
                static constexpr float kHold[3][3][3] = {
                    {{-0.83f, 0.12f, 3.90f}, {-0.83f, 0.22f, 3.47f}, {-0.65f, 1.06f, 3.76f}},
                    {{-0.78f, 0.12f, 4.35f}, {-0.78f, 0.22f, 3.92f}, {-0.60f, 1.06f, 4.20f}},
                    {{-0.93f, -0.60f, 4.80f}, {-0.91f, -0.50f, 4.36f}, {-0.74f, 0.35f, 4.66f}}};
                world::ToonDna dna;
                int legs = 1, torso = 1;
                float scale = 1.0f;
                if (world::parseNetString(client.avatarDna(), net::kDnaSize, &dna)) {
                    legs = dna.legs < 3 ? dna.legs : 1;
                    torso = dna.torso < 6 ? dna.torso % 3 : (dna.torso < 9 ? dna.torso - 6 : 1);
                    scale = world::bodyScale(dna);
                }
                const float* hold = kHold[legs][torso];
                vine_.setHandOffset(hold[0] * scale, hold[1] * scale, hold[2] * scale);
            }
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isTarget_) {
            target_.prepare(kDir, *mg);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isCogThief_) {
            cogThief_.init(kDir, mg->safezone(), mg->numParticipants, mySlot(client));
            cogThief_.chooseSuitTypes(mg->doId);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isTwoD_) {
            twoD_.init(kDir, home_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isTag_) {
            tag_.init(kDir, mg->tagItAvId ? mg->tagItAvId : client.avatarId());
            tag_.setAutoPlay(autoPlay_);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isPattern_) {
            pattern_.init(kDir);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isIce_) {
            ice_.init(kDir, mg->numParticipants, mySlot(client), mg->doId, mg->trolleyZone - mg->trolleyZone % 1000);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isRace_) {
            race_.init(kDir);
            // DistributedRaceGame: each toon runs in the lane of its avIdList index.
            for (int i = 0; i < mg->numParticipants && i < racegame::kNumLanes; ++i)
                if (mg->participants[i] == client.avatarId()) race_.setLane(i);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else if (isPhoto_) {
            // ---- games2 ----: PhotoGameBase seeds assignments with its distributed object id.
            photo_.init(kDir, home_, mg->doId);
            setPhase(Phase::Rules);
            phaseMs_ = nowMs;
        } else {
            // Unsupported minigame: abort it (AI pays 1..7 jellybeans).
            client.sendMinigameExit();
            snprintf(lines_[0], sizeof(lines_[0]), "This game isn't on the 3DS yet.");
            snprintf(lines_[1], sizeof(lines_[1]), "You still get a few jellybeans!");
            setPhase(Phase::Done);
            phaseMs_ = nowMs;
        }
        break;

    case EventType::MinigameStart:
        startedGame_ = true;
        TT_LOG("mgpass: start id %u", unsigned(gameId_));
        setPhase(Phase::Play);
        phaseMs_ = nowMs;
        TT_LOG("minigame: game %u starts", unsigned(gameId_));
        break;

    case EventType::CatchEveryoneDone:
        snprintf(lines_[0], sizeof(lines_[0]), "You caught %d of %d!", fruitsCaught_, sched_.numFruits);
        lines_[1][0] = 0;
        break;

    case EventType::MinigameExit:
    case EventType::MinigameAbort:
        endedGame_ = true;
        TT_LOG("mgpass: result id %u: %.70s / %.70s", unsigned(gameId_), line(0), line(1));
        TT_LOG("mgpass: end id %u aborted %u", unsigned(gameId_), unsigned(ev.type == EventType::MinigameAbort));
        if (ev.type == EventType::MinigameExit && !exitedSent_ && client.sendMinigameExited()) exitedSent_ = true;
        // The game's scene stays resident through the purchase (upstream keeps the last frame
        // until the purchase step is over); it is unloaded when we leave (Phase::Leaving).
        setPhase(Phase::Purchase);
        phaseMs_ = nowMs;
        snprintf(lines_[1], sizeof(lines_[1]), "Counting jellybeans...");
        stageTime_ = -1.0f;
        celebrate_ = false;
        if (!rewardStage_.loaded()) assetBatch_.load(rewardStage_, "sdmc:/3ds/toontown3ds/data/minigames/purchase_reward.ttm");
        if (!roomStage_.loaded()) assetBatch_.load(roomStage_, "sdmc:/3ds/toontown3ds/data/minigames/purchase_room.ttm");
        break;

    case EventType::PurchaseUp: {
        const net::Purchase* p = client.purchase();
        uint32_t earnedBeans = 0;
        if (p) {
            for (int i = 0; i < net::kMinigamePlayers; i++) {
                if (p->playerIds[i] == client.avatarId()) {
                    earnedBeans = p->minigamePoints[i];
                    snprintf(lines_[1], sizeof(lines_[1]), "You earned %u jellybeans!", unsigned(earnedBeans));
                }
            }
        }
        {
            // enterReward's celebrate: the Toons with the winning points jump.
            uint32_t best = 0;
            for (int i = 0; p && i < net::kMinigamePlayers; i++)
                if (p->playerIds[i] && p->minigamePoints[i] > best) best = p->minigamePoints[i];
            celebrate_ = earnedBeans == best;
            stageTime_ = 0.0f;
        }
        TT_LOG("mgpass: score id %u beans %lu (server)", unsigned(gameId_), static_cast<unsigned long>(earnedBeans));
        setPhase(Phase::Purchase);
        phaseMs_ = nowMs;
        purchasePanel_.init();
        const uint32_t deadlineMs = p && p->deadlineMs ? p->deadlineMs : nowMs + net::kPurchaseCountdownMs;
        purchasePanel_.open(client, earnedBeans, deadlineMs, nowMs);
        break;
    }

    case EventType::PurchaseExit:
        if (!client.sendPurchaseInventory(purchasePanel_.cart().inv, purchasePanel_.cart().money)) break;
        completedPurchase_ = true;
        TT_LOG("mgpass: purchase exit id %u acknowledged, inventory submitted", unsigned(gameId_));
        purchasePanel_.close();
        setPhase(Phase::Leaving);
        phaseMs_ = nowMs;
        break;

    case EventType::TugGameType:
        if (isTug_ && mg && ev.doId == mg->doId) tug_.arrange(*mg);
        break;

    case EventType::TugStopSignal:
        if (isTug_ && mg && ev.doId == mg->doId) tug_.finish(mg->tugResult);
        break;

    case EventType::RingGroupResults:
        if (isRing_ && mg && ev.doId == mg->doId) ring_.groupResult(uint8_t(ev.arg));
        break;

    case EventType::TargetSetSeed:
        if (isTarget_ && mg && ev.doId == mg->doId) target_.prepare(kDir, *mg);
        break;

    case EventType::TargetSingleScore:
        if (isTarget_) target_.onScore(ev, client.avatarId());
        break;

    case EventType::TargetRoundDone:
        if (isTarget_) {
            target_.nextRound();
            doneSent_ = false;
            setPhase(Phase::Play);
            phaseMs_ = nowMs;
        }
        break;

    case EventType::TagSetIt:
        if (isTag_ && mg) tag_.setIt(mg->tagItAvId);
        break;

    case EventType::VineSetScore:
        if (isVine_) vine_.onScore(ev, client.avatarId());
        break;

    case EventType::PatternSetPlayerPatterns:
        if (isPattern_ && mg) pattern_.onResults(ev, mySlot(client), client.avatarId());
        break;

    case EventType::MazeTreasureGrabbed:
        if (isMaze_) maze_.onTreasureGrabbed(ev.doId, uint32_t(ev.arg)); // setTreasureGrabbed(avId, n)
        break;

    case EventType::RaceServerChoices:
        if (isRace_ && mg)
            race_.onSetServerChoices(mg->raceServerChoices, mg->raceServerPositions, mg->raceServerRewards,
                                     mg->raceServerChoiceCount, mg->numParticipants);
        break;

    case EventType::PatternSetPattern:
        if (isPattern_ && mg) pattern_.onSetPattern(mg->patternSeq, mg->patternSeqLen);
        break;

    case EventType::IceNewState:
    case EventType::IceTireInputs:
    case EventType::IceFinalPositions:
    case EventType::IceScores:
    case EventType::IceTreasureGrabbed:
    case EventType::IcePenaltyGrabbed:
        if (isIce_ && mg) ice_.onServer(ev, *mg);
        break;

    case EventType::IceMatchAndRound:
        if (isIce_ && mg) ice_.onSetMatchAndRound(static_cast<uint8_t>(mg->iceMatch), static_cast<uint8_t>(mg->iceRound));
        break;

    case EventType::RaceChancePositions:
        if (isRace_ && mg) race_.onSetChancePositions(mg->raceChancePositions, mg->numParticipants);
        break;

    // ---- games2 ----
    case EventType::TwoDSetSections:
        if (isTwoD_) twoD_.handleSetSections(client);
        break;
    case EventType::TwoDTreasureGrabbed:
        if (isTwoD_) twoD_.handleTreasureGrabbed(ev.doId, uint8_t(ev.arg >> 8), uint8_t(ev.arg));
        break;
    case EventType::TwoDEnemyShot:
        if (isTwoD_) twoD_.handleEnemyShot(uint8_t(ev.arg >> 24), uint8_t(ev.arg >> 16), uint16_t(ev.arg));
        break;
    case EventType::TwoDVictoryScore:
        if (isTwoD_) twoD_.handleVictoryScore(uint8_t(ev.arg));
        break;
    case EventType::TwoDEveryoneDone:
        if (isTwoD_) twoD_.handleEveryoneDone();
        break;
    case EventType::PhotoNewAIScore:
        if (isPhoto_) photo_.onAIScore(ev.doId, uint8_t(ev.arg >> 24), float(ev.arg & 0xffffff) / 100.0f);
        break;
    case EventType::DivingTreasureGrabbed:
    case EventType::DivingTreasureDropped:
    case EventType::DivingIncrementScore:
    case EventType::DivingPerformFishCollision:
    case EventType::DivingPerformCrabCollision:
        if (isDiving_) diving_.onServer(ev, client);
        break;
    case EventType::DivingCrabMoving:
        // doId = the setCrabMoving timestamp, arg packed by net/client.cpp.
        if (isDiving_) {
            const uint32_t a = uint32_t(ev.arg);
            diving_.moveCrab(int(a & 0xfu), client.networkToLocal(int16_t(uint16_t(ev.doId)), nowMs),
                             int((a >> 4) & 0xfu), int((a >> 8) & 0xfu), int(int16_t(uint16_t(a >> 16))),
                             (a >> 12) & 1u ? -1 : 1);
        }
        break;
    case EventType::DivingFishSpawn:
        // arg = spawnerId << 16 | fishcode (net/client.cpp). The lane offset is only in the latest
        // minigame state, which is the spawn that just arrived unless two land in one frame.
        if (isDiving_) {
            diving_.spawnFish(uint32_t(ev.arg) & 0xffffu, uint32_t(ev.arg) >> 16,
                              mg ? mg->divingFishSpawnOffset : 0u);
        }
        break;
    // ---- games2 ----

    default:
        break;
    }
}

void MinigameSession::update(net::Client& client, const circlePosition& pad, float dt, u32 nowMs) {
    if (phase_ == Phase::Off) return;
    const float inPhase = static_cast<s32>(nowMs - phaseMs_) / 1000.0f;
    if (client.state() == net::State::Backoff || client.state() == net::State::Failed ||
        client.state() == net::State::Idle) {
        TT_LOG("mgpass: disconnect id %u (incomplete)", unsigned(gameId_));
        shutdown();
        return;
    }
    if (onStage() && stageTime_ >= 0.0f) stageTime_ += dt;
    u32 kDown = hidKeysDown();
    // Test-only physical button presses: use each game's regular input/sender path.
    const bool autoPress = autoPlay_ && phase_ == Phase::Play && int(inPhase * 2) != int((inPhase - dt) * 2);
    if (autoPress && (isTarget_ || isCogThief_ || isTwoD_ || isTag_ || isIce_ || isPhoto_)) kDown |= KEY_A;

    switch (phase_) {
    case Phase::Rules:
        if (isTarget_ && !target_.fieldReady()) break;
        if (inPhase > kRulesSec && !loadingAssets() && !readySent_ && client.sendMinigameReady()) {
            readySent_ = true;
            setPhase(Phase::WaitStart);
            phaseMs_ = nowMs;
            snprintf(lines_[2], sizeof(lines_[2]), "Waiting for the other toons...");
        }
        break;

    case Phase::Play: {
        const net::Minigame* mg = client.minigame();
        if (!mg) break;

        if (isCannon_) {
            cannon_.update(client, pad, kDown, dt, nowMs);
            if (cannon_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isTug_) {
            tug_.update(client, pad, kDown, dt, nowMs);
            if (tug_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isRing_) {
            ring_.update(client, pad, kDown, dt, nowMs);
            if (ring_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isMaze_) {
            maze_.update(client, pad, kDown, dt, nowMs);
            if (maze_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isPairing_) {
            pairing_.update(client, pad, kDown, dt, nowMs);
            if (pairing_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isDiving_) {
            diving_.update(client, pad, kDown, dt, nowMs);
            if (diving_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isVine_) {
            vine_.update(client, pad, kDown, dt, nowMs);
            if (vine_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isTarget_) {
            target_.update(client, pad, kDown, dt, nowMs);
            if (target_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isCogThief_) {
            cogThief_.update(client, pad, kDown, dt, nowMs);
            if (cogThief_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isTwoD_) {
            // ---- games2 ----
            twoD_.setAutoPlay(autoPlay_);
            // ---- games2 ----
            twoD_.update(client, pad, kDown, dt, nowMs);
            if (twoD_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isTag_) {
            tag_.update(client, pad, kDown, dt, nowMs);
            if (tag_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isPattern_) {
            pattern_.setAutoPlay(autoPlay_);
            pattern_.update(client, pad, kDown, dt, nowMs);
            if (pattern_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isIce_) {
            ice_.update(client, pad, kDown, dt, nowMs);
            if (ice_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isRace_) {
            race_.update(client, pad, kDown, dt, nowMs, autoPress);
            if (race_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isPhoto_) {
            photo_.update(client, pad, kDown, hidKeysHeld(), dt, nowMs, autoPlay_);
            if (photo_.isDone() && !doneSent_) {
                doneSent_ = true;
                setPhase(Phase::Done);
                phaseMs_ = nowMs;
            }
            break;
        }

        if (isCatch_) {
            const double t = static_cast<s32>(nowMs - mg->gameStartMs) / 1000.0;
            float ax = pad.dx / 156.0f, ay = pad.dy / 156.0f;
            if (autoPlay_) {
                float best = 1e9f;
                for (const Live& l : live_) {
                    if (l.num < 0 || l.caught || !catchgame::dropTypeGood(sched_.drops[l.num].type) || l.z >= best) continue;
                    best = l.z;
                    const float dx = l.x - tx_, dy = l.y - ty_, d = sqrtf(dx * dx + dy * dy);
                    ax = d > 0.3f ? dx / d : 0.0f;
                    ay = d > 0.3f ? dy / d : 0.0f;
                }
            }
            if(eating_>0) eating_-=dt;
            const float mag = sqrtf(ax * ax + ay * ay);
            speed_ = 0;
            if (stunned_ > 0) {
                stunned_ -= dt;
            } else if (mag > 0.15f) {
                const float sp = static_cast<float>(sched_.toonSpeed) * (mag > 1 ? 1 : mag);
                tx_ += ax / mag * sp * dt;
                ty_ += ay / mag * sp * dt;
                th_ = atan2f(-ax, ay) * 180.0f / 3.14159265f;
                speed_ = sp;
            }
            const float hw = static_cast<float>(sched_.stageHalfWidth), hh = static_cast<float>(sched_.stageHalfHeight);
            tx_ = tx_ < -hw ? -hw : tx_ > hw ? hw : tx_;
            ty_ = ty_ < -hh ? -hh : ty_ > hh ? hh : ty_;

            while (nextDrop_ < sched_.numDrops && sched_.drops[nextDrop_].t <= t) {
                const catchgame::Drop& d = sched_.drops[nextDrop_];
                for (Live& l : live_) {
                    if (l.num >= 0) continue;
                    double x, y;
                    sched_.grid2world(d.gx, d.gy, &x, &y);
                    l.num = nextDrop_;
                    l.spawnT = d.t;
                    l.x = static_cast<float>(x), l.y = static_cast<float>(y);
                    l.h = static_cast<float>(d.spin * 360.0);
                    l.caught = false;
                    break;
                }
                nextDrop_++;
            }

            for (Live& l : live_) {
                if (l.num < 0) continue;
                const catchgame::Drop& d = sched_.drops[l.num];
                const double z = sched_.objectZ(d.type, t - l.spawnT);
                l.z = static_cast<float>(z);
                if (z < 0 || l.caught) {
                    if (z < 0) l.num = -1;
                    continue;
                }
                const bool good = catchgame::dropTypeGood(d.type);
                float r = 1.0f;
                if (good) r *= lerpf(1.0f, 1.3f, static_cast<float>(sched_.difficulty));
                const float dx = l.x - tx_, dy = l.y - ty_;
                if (z < kToonReach && dx * dx + dy * dy < (r + kToonCatchRadius) * (r + kToonCatchRadius) && stunned_ <= 0) {
                    l.caught = true;
                    client.sendCatchClaim(static_cast<u32>(l.num), d.type);
                    if (good) {
                        fruitsCaught_++;
                        eating_=16/24.0f;
                    } else {
                        anvilsHit_++;
                        stunned_ = 44/42.0f; // CatchGameToonSD inclusive frame-12 fall interval
                    }
                    snprintf(lines_[0], sizeof(lines_[0]), "Caught %d of %d", fruitsCaught_, sched_.numFruits);
                }
            }

            if (!doneSent_ && nextDrop_ >= sched_.numDrops && sched_.numDrops > 0) {
                const catchgame::Drop& last = sched_.drops[sched_.numDrops - 1];
                if (t > last.t + sched_.fallDuration(last.type) && client.sendCatchDone()) {
                    doneSent_ = true;
                    setPhase(Phase::Done);
                    phaseMs_ = nowMs;
                    TT_LOG("minigame: catch done, %d of %d fruits, %d anvils", fruitsCaught_, sched_.numFruits, anvilsHit_);
                }
            }
            const int left = static_cast<int>(catchgame::kGameDuration - t);
            snprintf(lines_[2], sizeof(lines_[2]), "Time: %d", left > 0 ? left : 0);
        }
        break;
    }

    case Phase::Leaving:
        if (inPhase > 0.5f) {
            returnHood_ = home_;
            unloadCurrent();
            setPhase(Phase::Off);
            TT_LOG("mgpass: returned id %u", unsigned(gameId_));
        }
        break;

    case Phase::Purchase:
        // A requestExit is not setPurchaseExit. Stay here until the server's
        // reply, then submit inventory(done=1) before returning to the playground.
        if (autoPlay_ && inPhase > 3 && purchasePanel_.active()) purchasePanel_.finish(false);
        purchasePanel_.update(client, nowMs);
        if (purchasePanel_.active()) {
            touchPosition touch;
            hidTouchRead(&touch);
            purchasePanel_.handleInput(kDown, touch);
        }
        break;

    default:
        // No timed escape into the world with a live game or purchase object.
        break;
    }

    if (phaseMs_ == 0) phaseMs_ = nowMs;
}

u32 MinigameSession::popReturn() {
    const u32 h = returnHood_;
    returnHood_ = 0;
    return h;
}

namespace {
// base.camLens.setFov(h) across the 4:3 window, as the vertical angle the top screen keeps
// (DefaultCameraFov 52 -> Renderer::kFovYDeg 40.2).
float pandaFovY(float horizontalDeg) {
    constexpr float kDegToRad = 0.0174532925f;
    return 2.0f * std::atan(std::tan(horizontalDeg * 0.5f * kDegToRad) * 0.75f) / kDegToRad;
}
// base.camLens.setFov(h) kept horizontal across the 400 x 240 top screen.
float pandaFovYWide(float horizontalDeg) {
    constexpr float kDegToRad = 0.0174532925f;
    return 2.0f * std::atan(std::tan(horizontalDeg * 0.5f * kDegToRad) * (240.0f / 400.0f)) / kDegToRad;
}
} // namespace

void MinigameSession::applyWorld(render::Renderer& renderer) {
    releaseWorld(renderer); // games that set nothing still get the renderer defaults
    // ToonBase's DefaultBackgroundColor (0.3 grey) shows wherever a game draws nothing: the hood's
    // sky is gone with the place (Jungle Vines blends its half-alpha backdrop over it). Race Game's
    // onstage sets its board green.
    renderer.setBackground(isRace_ ? 0x30CA00FF : 0x4C4C4CFF);
    if (onStage()) {
        // enterPurchase: base.setBackgroundColor(0.05, 0.14, 0.4); the default lens throughout.
        if (!rewardStage()) renderer.setBackground(0x0D2466FF);
        return;
    }
    // The games whose onstage sets its own lens (and whose camera here is the stock one).
    float fov = 0.0f;
    if (isPattern_) fov = 24.66f;                                  // DistributedPatternGame.onstage
    else if (isTug_) fov = 60.0f + 2.0f * float(tug_.numPlayers()); // DistributedTugOfWarGame.initCamera
    else if (isRing_) fov = 80.0f;                                 // DistributedRingGame.onstage
    else if (isDiving_) fov = 45.0f;                               // DistributedDivingGame.onstage
    else if (isTarget_) fov = 80.0f;                               // DistributedTargetGame.onstage / enterFly
    if (fov > 0.0f) {
        // Treasure Dive's reef walls frame the 4:3 window edge to edge: on the wider top screen
        // the same vertical angle showed past them, so it keeps the stock horizontal 45 instead.
        renderer.setFovY(isDiving_ ? pandaFovYWide(fov) : pandaFovY(fov));
        worldFov_ = true;
    }
    if (isTarget_) {
        // onstage: setFar(FOGDISTGROUND 600), background and linear fog AMB_COLOR (0.75, 0.8, 1).
        renderer.setFarPlane(600.0f);
        renderer.setBackground(0xBFCCFFFF);
        renderer.setFog(0.75f, 0.8f, 1.0f, 0.1f, 600.0f);
        worldFog_ = true;
    } else if (isCannon_) {
        renderer.setFarPlane(CannonGame::kFarPlane);
    } else if (isRing_) {
        renderer.setFarPlane(RingGame::kFarPlane);
        renderer.setBackground(RingGame::kWaterBackground);
        renderer.setFog(RingGame::kWaterColor[0], RingGame::kWaterColor[1], RingGame::kWaterColor[2],
                        RingGame::kFogStart, RingGame::kFogEnd);
        worldFog_ = true;
    }
}

void MinigameSession::releaseWorld(render::Renderer& renderer) {
    renderer.setFarPlane(0.0f);
    if (worldFov_) {
        renderer.setFovY(0.0f);
        worldFov_ = false;
    }
    if (worldFog_) {
        renderer.clearFog();
        worldFog_ = false;
    }
}

void MinigameSession::toonPose(float* x, float* y, float* z, float* h) const {
    if (onStage()) {
        // enterReward: toonPositions[toonLayouts[0][0]] = -0.25 for one Toon, at (x, 1, -2.5), hpr 0.
        *x = -0.25f;
        *y = 1.0f;
        *z = -2.5f;
        *h = 0.0f;
        return;
    }
    if (isCannon_) {
        cannon_.toonPose(x, y, z, h);
    } else if (isTug_) {
        tug_.toonPose(x, y, z, h);
    } else if (isRing_) {
        ring_.toonPose(x, y, z, h);
    } else if (isMaze_) {
        maze_.toonPose(x, y, z, h);
    } else if (isPairing_) {
        pairing_.toonPose(x, y, z, h);
    } else if (isDiving_) {
        diving_.toonPose(x, y, z, h);
    } else if (isVine_) {
        vine_.toonPose(x, y, z, h);
    } else if (isTarget_) {
        target_.toonPose(x, y, z, h);
    } else if (isCogThief_) {
        cogThief_.toonPose(x, y, z, h);
    } else if (isTwoD_) {
        twoD_.toonPose(x, y, z, h);
    } else if (isTag_) {
        tag_.toonPose(x, y, z, h);
    } else if (isPattern_) {
        pattern_.toonPose(x, y, z, h);
    } else if (isIce_) {
        ice_.toonPose(x, y, z, h);
    } else if (isRace_) {
        race_.toonPose(x, y, z, h);
    } else if (isPhoto_) {
        photo_.toonPose(x, y, z, h);
    } else {
        *x = tx_;
        *y = ty_;
        *z = 0.0f;
        *h = th_;
    }
}

int MinigameSession::placedPlayers(const net::Client& client, uint32_t nowMs, MinigamePlayer* out, int max) const {
    const net::Minigame* mg = client.minigame();
    if (!mg || !inGame()) return 0;
    int n = 0;
    // The other participants in avIdList order, skipping ourselves. 'place' writes the pose of
    // participant i and returns false when the game does not place it (nothing is consumed then).
    auto forOthers = [&](auto place) {
        for (int i = 0; i < mg->numParticipants && n < max; ++i) {
            if (mg->participants[i] == client.avatarId()) continue;
            MinigamePlayer p{};
            p.doId = mg->participants[i];
            if (place(i, p)) out[n++] = p;
        }
    };
    if (isRace_) {
        // DistributedRaceGame.positionInPlace: everyone stands on their own lane (avIdList index).
        forOthers([&](int lane, MinigamePlayer& p) {
            race_.lanePose(lane, &p.x, &p.y, &p.z, &p.h);
            return true;
        });
    } else if (isPattern_) {
        // DistributedPatternGame.getBackRowPos: the others stand in the back row, ordered by
        // remoteAvIdList, facing the camera.
        constexpr float kBackRowHome[3] = {3.0f, 11.0f, 0.0f};
        constexpr float kBackRowXSpacing = 1.8f;
        const int spots = mg->numParticipants - 1;
        int index = 0;
        forOthers([&](int, MinigamePlayer& p) {
            p.x = kBackRowHome[0] + kBackRowXSpacing * float(index) - kBackRowXSpacing * float(spots - 1) / 2.0f;
            p.y = kBackRowHome[1];
            p.z = kBackRowHome[2];
            p.h = 180.0f; // makeToonLookatCamera: the camera is in front of the stage
            ++index;
            return true;
        });
    } else if (isCannon_) {
        // DistributedCannonGame: each toon is in its own cannon (cannonLocationDict by avIdList index,
        // head at the barrel end) until its shot; setCannonWillFire starts the flight at fireTime, a game
        // time. The game clock is local time since setGameStart's timestamp.
        const float gameNow = static_cast<int32_t>(nowMs - mg->gameStartMs) / 1000.0f;
        forOthers([&](int i, MinigamePlayer& p) {
            const cannongame::RemoteToon rt = cannongame::remoteToon(
                cannongame::cannonX(i, mg->numParticipants), mg->cannonZRot[i], mg->cannonAngle[i],
                mg->cannonFired[i], gameNow - mg->cannonFireTime[i], cannon_.towerPos());
            p.x = rt.pos.x;
            p.y = rt.pos.y;
            p.z = rt.pos.z;
            p.h = rt.heading;
            return true;
        });
    } else if (isTug_) {
        forOthers([&](int i, MinigamePlayer& p) { return tug_.playerPose(i, p); });
    } else if (isVine_) {
        // DistributedVineGame.toonInfo: the reported vine state of each other toon.
        forOthers([&](int i, MinigamePlayer& p) {
            p.y = 0.0f; // the track is the x-z plane (VineToonState)
            return vine_.remotePose(mg->vineRemote[i], nowMs, &p.x, &p.z, &p.h);
        });
    } else if (isIce_) {
        // DistributedIceGame.setGameReady: every toon rides its own tire (the tires are simulated on
        // every client from the same setTireInputs). The heading is the last launch direction sent.
        forOthers([&](int i, MinigamePlayer& p) {
            ice_.tirePose(i, &p.x, &p.y);
            p.z = 0.8f; // IceGame::toonPose
            p.h = mg->iceChoicesDir[i];
            return true;
        });
    }
    // Photo Fun places nobody: DistributedPhotoGame.onstage only loads the local toon into the tripod.
    return n;
}

int MinigameSession::cogs(MinigameCog* out, int max) const {
    if (phase_ != Phase::Play && phase_ != Phase::Rules) return 0;
    if (isMaze_) return maze_.cogs(out, max);
    if (isCogThief_) return cogThief_.cogs(out, max);
    if (isTug_) return tug_.cogs(out, max);
    if (isTwoD_) return twoD_.cogs(out, max);
    return 0;
}

bool MinigameSession::toonRunning() const {
    if (isCannon_) return cannon_.toonRunning();
    if (isTug_) return tug_.toonRunning();
    if (isRing_) return ring_.toonRunning();
    if (isMaze_) return maze_.toonRunning();
    if (isPairing_) return pairing_.toonRunning();
    if (isDiving_) return diving_.toonRunning();
    if (isVine_) return vine_.toonRunning();
    if (isRace_) return race_.toonRunning();
    return speed_ > 0.5f;
}

void MinigameSession::camera(C3D_FVec* eye, C3D_FVec* target) const {
    if (onStage()) {
        // enterReward: camera.setPos(0, 16, 2), lookAt(0, 0, 0.75); enterPurchase keeps it.
        *eye = FVec3_New(0.0f, 16.0f, 2.0f);
        *target = FVec3_New(0.0f, 0.0f, 0.75f);
        return;
    }
    if (isCannon_) {
        cannon_.camera(eye, target);
    } else if (isTug_) {
        tug_.camera(eye, target);
    } else if (isRing_) {
        ring_.camera(eye, target);
    } else if (isMaze_) {
        maze_.camera(eye, target);
    } else if (isPairing_) {
        pairing_.camera(eye, target);
    } else if (isDiving_) {
        diving_.camera(eye, target);
    } else if (isVine_) {
        vine_.camera(eye, target);
    } else if (isTarget_) {
        target_.camera(eye, target);
    } else if (isCogThief_) {
        cogThief_.camera(eye, target);
    } else if (isTwoD_) {
        twoD_.camera(eye, target);
    } else if (isTag_) {
        tag_.camera(eye, target);
    } else if (isPattern_) {
        pattern_.camera(eye, target);
    } else if (isIce_) {
        ice_.camera(eye, target);
    } else if (isRace_) {
        race_.camera(eye, target);
    } else if (isPhoto_) {
        photo_.camera(eye, target);
    } else {
        const float back = 29.36f, up = 28.17f, pitch = 35.0f * 3.14159265f / 180.0f;
        *eye = FVec3_New(0.0f, -back, up);
        *target = FVec3_New(0.0f, -back + cosf(pitch) * 40.0f, up - sinf(pitch) * 40.0f);
    }
}

const char* MinigameSession::line(int i) const {
    if (phase_ == Phase::Purchase || phase_ == Phase::Leaving || phase_ == Phase::Joining) {
        return (i >= 0 && i < 3) ? lines_[i] : "";
    }
    if (isCannon_) return cannon_.line(i);
    if (isTug_) return tug_.line(i);
    if (isRing_) return ring_.line(i);
    if (isMaze_) return maze_.line(i);
    if (isPairing_) return pairing_.line(i);
    if (isDiving_) return diving_.line(i);
    if (isVine_) return vine_.line(i);
    if (isTarget_) return target_.line(i);
    if (isCogThief_) return cogThief_.line(i);
    if (isTwoD_) return twoD_.line(i);
    if (isTag_) return tag_.line(i);
    if (isPattern_) return pattern_.line(i);
    if (isIce_) return ice_.line(i);
    if (isRace_) return race_.line(i);
    if (isPhoto_) return photo_.line(i);
    return (i >= 0 && i < 3) ? lines_[i] : "";
}

void MinigameSession::draw2D(const net::Client& client, C3D_RenderTarget* target) {
    if (isTarget_ && inScene()) {
        // DistributedTargetGame's FogOverlay: a white screen card, opaque by fogVis * 0.5 in a cloud.
        const float a = target_.fogOverlay();
        if (a > 0.0f) C2D_DrawRectSolid(0.0f, 0.0f, 0.0f, 400.0f, 240.0f, C2D_Color32f(1.0f, 1.0f, 1.0f, a));
        return;
    }
    if (!isRace_ || !inScene()) return;
    struct Ctx {
        const net::Client* client;
        const net::Minigame* mg;
    } ctx = {&client, client.minigame()};
    race_.draw2D(
        target,
        [](int lane, void* p) -> const char* {
            const Ctx* c = static_cast<const Ctx*>(p);
            if (!c->mg || lane < 0 || lane >= c->mg->numParticipants) return nullptr;
            return c->client->avatarName(c->mg->participants[lane]);
        },
        &ctx);
}

void MinigameSession::draw(render::Renderer& renderer) {
    if (!inScene()) return;
    if (onStage()) {
        // Purchase: the game's scene is gone (offstage); the reward street, then the purchase room.
        render::Model& stage = rewardStage() ? rewardStage_ : roomStage_;
        if (stage.loaded()) {
            C3D_Mtx m;
            Mtx_Identity(&m);
            renderer.drawModel(stage, m);
        }
        return;
    }

    if (isCannon_) {
        cannon_.draw(renderer);
        return;
    }
    if (isTug_) {
        tug_.draw(renderer);
        return;
    }
    if (isRing_) {
        ring_.draw(renderer);
        return;
    }
    if (isMaze_) {
        maze_.draw(renderer);
        return;
    }
    if (isPairing_) {
        pairing_.draw(renderer);
        return;
    }
    if (isDiving_) {
        diving_.draw(renderer);
        return;
    }
    if (isVine_) {
        vine_.draw(renderer);
        return;
    }
    if (isTarget_) {
        target_.draw(renderer);
        return;
    }
    if (isCogThief_) {
        cogThief_.draw(renderer);
        return;
    }
    if (isTwoD_) {
        twoD_.draw(renderer);
        return;
    }
    if (isTag_) {
        tag_.draw(renderer);
        return;
    }
    if (isPattern_) {
        pattern_.draw(renderer);
        return;
    }
    if (isIce_) {
        ice_.draw(renderer);
        return;
    }
    if (isRace_) {
        race_.draw(renderer);
        return;
    }
    if (isPhoto_) {
        photo_.draw(renderer);
        return;
    }

    if (isCatch_) {
        C3D_Mtx m;
        Mtx_Identity(&m);
        if (ground_.loaded()) renderer.drawModel(ground_, m);
        for (const Live& l : live_) {
            if (l.num < 0 || l.caught) continue;
            render::Model& model = objects_[sched_.drops[l.num].type];
            if (!model.loaded()) continue;
            Mtx_Identity(&m);
            Mtx_Translate(&m, l.x, l.y, l.z, true);
            Mtx_RotateZ(&m, l.h * 3.14159265f / 180.0f, true);
            renderer.drawModel(model, m);
        }
    }
}

void MinigameSession::drawHeld(render::Renderer& renderer, const world::ToonAvatar& toon) {
    if (isTarget_) target_.drawHeld(renderer, toon);
}

const char* MinigameSession::toonNetworkState() const {
    if(isCatch_) return stunned_>0?"off":eating_>0?"CatchEating":"Catching";
    if(isRing_ || isDiving_ || (isCannon_ && cannon_.toonRunning())) return "swim";
    return "off";
}

void MinigameSession::applyAnimation(world::ToonAvatar& avatar) const {
    using namespace world;
    avatar.setHeadOnly(false);avatar.setBodyPose();
    if(onStage()) { // enterReward: neutral, then the winners' 'jump' at the celebrate task
        if(celebrate_ && stageTime_>=kCelebrateSeconds) avatar.playAction(kAnimJump,ClipMode::Once);
        else avatar.play(kAnimNeutral,1);
        return;
    }
    if(isCannon_) { cannon_.applyAnimation(avatar);return; }
    if(isTug_) { tug_.applyAnimation(avatar);return; }
    // Ring: Toon.enterSwim loops 'swim' with the geometry at P -89 (lying flat, head forward).
    // Diving: DivingGameToonSD's 'dive' (Toon.enterDive) loops 'swim' upright, geometry at z -2.
    if(isRing_) { avatar.playAction(kAnimSwim,ClipMode::Loop);avatar.setBodyPose(-89.0f);return; }
    if(isTarget_) { // enterPrelaunch SitStart, enterFly swim, enterFall jumpAirborne, enterBouncing neutral
        switch(target_.flightMode()) {
        case targetgame::FlightMode::Aim: avatar.playAction(kAnimSit,ClipMode::Loop);return;
        case targetgame::FlightMode::Fly: avatar.playAction(kAnimSwim,ClipMode::Loop);avatar.setBodyPose(-89.0f);return;
        case targetgame::FlightMode::Fall: avatar.playAction(kAnimJumpIdle,ClipMode::Loop);return;
        default: avatar.play(kAnimNeutral,1);return;
        }
    }
    // Jungle Vines: SwingVine.setupSwingAnim* plays 'swing' in step with the held vine; airborne
    // Toons are posed at JumpingFrame.
    if(isVine_) { avatar.hold(kAnimSwing,vine_.swingFrame()/24.0f);return; }
    if(isDiving_) { avatar.playAction(kAnimSwim,ClipMode::Loop);avatar.setBodyPose(0.0f,-2.0f,diving_.toonRoll());return; }
    if(isCatch_) {
        if(stunned_>0) {
            avatar.playAction(kAnimSlipForward,ClipMode::Once,42/24.0f,12/24.0f,55/24.0f);
            avatar.seek(44/42.0f-stunned_);return;
        }
        avatar.playAction(eating_>0?(toonRunning()?kAnimCatchEatnrun:kAnimCatchEatneutral):
            (toonRunning()?kAnimCatchRun:kAnimCatchNeutral),ClipMode::Loop);
        return;
    }
    avatar.play(toonRunning()?kAnimRun:kAnimNeutral,1);
}

} // namespace tt::game
