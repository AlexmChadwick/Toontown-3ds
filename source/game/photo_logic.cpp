#include "game/photo_logic.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace tt::photogame {

namespace {

struct CPythonRNG {
    static constexpr int N = 624;
    static constexpr int M = 397;
    static constexpr uint32_t MATRIX_A = 0x9908b0dfUL;
    static constexpr uint32_t UPPER_MASK = 0x80000000UL;
    static constexpr uint32_t LOWER_MASK = 0x7fffffffUL;

    uint32_t mt[N] = {};
    int mti = N + 1;

    void seed(uint32_t s) {
        mt[0] = 19650218UL;
        for (int i = 1; i < N; ++i) {
            mt[i] = (1812433253UL * (mt[i - 1] ^ (mt[i - 1] >> 30)) + i);
        }

        uint32_t key[1] = { s };
        int i = 1, j = 0;
        for (int k = N; k > 0; --k) {
            mt[i] = ((mt[i] ^ ((mt[i - 1] ^ (mt[i - 1] >> 30)) * 1664525UL)) + key[j] + j);
            i++; j++;
            if (i >= N) { mt[0] = mt[N - 1]; i = 1; }
            if (j >= 1) j = 0;
        }
        for (int k = N - 1; k > 0; --k) {
            mt[i] = ((mt[i] ^ ((mt[i - 1] ^ (mt[i - 1] >> 30)) * 1566083941UL)) - i);
            i++;
            if (i >= N) { mt[0] = mt[N - 1]; i = 1; }
        }
        mt[0] = 0x80000000UL;
        mti = N;
    }

    uint32_t genrand_int32() {
        uint32_t y;
        static const uint32_t mag01[2] = { 0x0UL, MATRIX_A };

        if (mti >= N) {
            int kk;
            for (kk = 0; kk < N - M; kk++) {
                y = (mt[kk] & UPPER_MASK) | (mt[kk + 1] & LOWER_MASK);
                mt[kk] = mt[kk + M] ^ (y >> 1) ^ mag01[y & 0x1UL];
            }
            for (; kk < N - 1; kk++) {
                y = (mt[kk] & UPPER_MASK) | (mt[kk + 1] & LOWER_MASK);
                mt[kk] = mt[kk + (M - N)] ^ (y >> 1) ^ mag01[y & 0x1UL];
            }
            y = (mt[N - 1] & UPPER_MASK) | (mt[0] & LOWER_MASK);
            mt[N - 1] = mt[M - 1] ^ (y >> 1) ^ mag01[y & 0x1UL];
            mti = 0;
        }

        y = mt[mti++];
        y ^= (y >> 11);
        y ^= (y << 7) & 0x9d2c5680UL;
        y ^= (y << 15) & 0xefc60000UL;
        y ^= (y >> 18);
        return y;
    }

    uint32_t getrandbits(int k) {
        if (k <= 0) return 0;
        return genrand_int32() >> (32 - k);
    }

    uint32_t randbelow(uint32_t n) {
        if (n <= 1) return 0;
        int k = 0;
        uint32_t temp = n;
        while (temp > 0) {
            k++;
            temp >>= 1;
        }
        uint32_t r = getrandbits(k);
        while (r >= n) {
            r = getrandbits(k);
        }
        return r;
    }
};

} // namespace

void Simulation::init(int players, uint32_t hoodId, uint32_t seed) {
    numPlayers = (players >= 1 && players <= kMaxPlayers) ? players : 1;
    safezoneId = hoodId;
    const auto* data = getHoodPhotoData(hoodId);
    maxFilm = data ? data->filmCount : 32;
    isDone = false;
    for (int i = 0; i < kMaxPlayers; ++i) {
        filmUsed[i] = 0;
        scores[i] = 0;
    }
    for (int a = 0; a < kOnscreenAssignments; ++a) {
        assignments[a].subjectIndex = a;
        assignments[a].poseName[0] = '\0';
        assignments[a].highScorer = -1;
        for (int p = 0; p < kMaxPlayers; ++p) {
            assignments[a].playerScores[p] = assignments[a].attempts[p] = 0.0f;
        }
    }
    generateAssignments(seed);
}

void Simulation::generateAssignments(uint32_t seed) {
    const auto* data = getHoodPhotoData(safezoneId);
    if (!data || data->numPaths == 0) return;

    CPythonRNG rng;
    rng.seed(seed);

    int count = 0;
    while (count < kOnscreenAssignments) {
        int subIdx = rng.randbelow(data->numPaths);
        int animSetIdx = data->paths[subIdx].animSetIndex;
        const auto& pSet = data->poseSets[animSetIdx];

        const char* poseName = nullptr;
        while (!poseName) {
            int poseIdx = rng.randbelow(pSet.numPoses);
            poseName = pSet.poses[poseIdx].name;
        }

        // Check duplicate
        bool dup = false;
        for (int i = 0; i < count; ++i) {
            if (assignments[i].subjectIndex == subIdx &&
                std::strcmp(assignments[i].poseName, poseName) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            assignments[count].subjectIndex = subIdx;
            std::strncpy(assignments[count].poseName, poseName, sizeof(assignments[count].poseName) - 1);
            assignments[count].poseName[sizeof(assignments[count].poseName) - 1] = '\0';
            count++;
        }
    }
}

void Simulation::getSubjectPose(int subjectIndex, float gameTime, SubjectPose& outPose) const {
    const auto* data = getHoodPhotoData(safezoneId);
    if (!data || subjectIndex < 0 || subjectIndex >= data->numPaths) {
        outPose = SubjectPose{};
        return;
    }

    const auto& pathInfo = data->paths[subjectIndex];
    int nPoints = pathInfo.numPoints;
    if (nPoints <= 1) {
        outPose.x = pathInfo.points[0].x;
        outPose.y = pathInfo.points[0].y;
        outPose.z = pathInfo.points[0].z;
        outPose.h = 0.0f;
        std::strcpy(outPose.poseName, "neutral");
        outPose.interest = 1.0f;
        return;
    }

    // Upstream generateToonTrack picks a random move mode and an optional emote
    // from the subject's own sets for each path segment, then regenerates the
    // track each loop. We drive the same sets deterministically: segment g uses
    // move mode g % numMoveModes and emote option g % numEmoteOptions, so every
    // assignable pose appears within a few loops and every target can score.
    const auto& pSet = data->poseSets[pathInfo.animSetIndex];
    const PoseOption* moveModes[8];
    int numMoveModes = 0;
    const PoseOption* emoteOptions[8];
    int numEmoteOptions = 0;
    for (int i = 0; i < pSet.numPoses; ++i) {
        const PoseOption& o = pSet.poses[i];
        if (o.interest >= 1.5f) {
            if (numEmoteOptions < 8) emoteOptions[numEmoteOptions++] = &o;
        } else if (o.name && numMoveModes < 8) {
            moveModes[numMoveModes++] = &o;
        }
    }
    // Fallbacks for a set with no named move mode or no emote entries at all.
    static const PoseOption kFallbackMove{"walk", 1.0f, 1.0f};
    static const PoseOption kFallbackEmote{nullptr, 1.0f, 2.0f};
    if (numMoveModes == 0) moveModes[numMoveModes++] = &kFallbackMove;
    if (numEmoteOptions == 0) emoteOptions[numEmoteOptions++] = &kFallbackEmote;

    // Walk the segment schedule from t=0 until the active segment. Each segment
    // is at least ~1.2 s, so a 120 s game needs at most ~100 iterations.
    float acc = 0.0f;
    int globalSeg = 0;
    constexpr int kMaxSegs = 4096;
    for (int iter = 0; iter < kMaxSegs; ++iter, ++globalSeg) {
        const int segIdx = globalSeg % nPoints;
        const int nextIdx = (segIdx + 1) % nPoints;
        const PoseOption* mm = moveModes[globalSeg % numMoveModes];
        const PoseOption* em = emoteOptions[globalSeg % numEmoteOptions];

        const bool isSwim = mm->name && std::strcmp(mm->name, "swim") == 0;
        const float turnT = isSwim ? 0.0f : 0.2f;
        const auto& pA = pathInfo.points[segIdx];
        const auto& pB = pathInfo.points[nextIdx];
        const float dx = pB.x - pA.x;
        const float dy = pB.y - pA.y;
        const float dz = pB.z - pA.z;
        const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        // Stock: pointTime = distance * 0.25, then * the move mode's speed multiplier.
        float moveT = dist * 0.25f * mm->weight;
        if (moveT < 1.0f) moveT = 1.0f;
        const float emoteT = em->name ? 2.0f : 0.0f;
        const float segTotal = turnT + moveT + emoteT;

        if (gameTime < acc + segTotal || iter == kMaxSegs - 1) {
            const float segT = gameTime - acc;
            float heading = std::atan2(-dx, dy) * 57.2957795f;
            if (heading < 0.0f) heading += 360.0f;
            outPose.h = heading;

            if (segT < turnT) {
                // Turning in place at A, about to play the move mode.
                outPose.x = pA.x;
                outPose.y = pA.y;
                outPose.z = pA.z;
                std::strncpy(outPose.poseName, mm->name, sizeof(outPose.poseName) - 1);
                outPose.poseName[sizeof(outPose.poseName) - 1] = '\0';
                outPose.interest = mm->interest;
            } else if (segT < turnT + moveT) {
                // Moving from A to B playing the move mode.
                const float frac = (segT - turnT) / moveT;
                outPose.x = pA.x + dx * frac;
                outPose.y = pA.y + dy * frac;
                outPose.z = pA.z + dz * frac;
                std::strncpy(outPose.poseName, mm->name, sizeof(outPose.poseName) - 1);
                outPose.poseName[sizeof(outPose.poseName) - 1] = '\0';
                outPose.interest = mm->interest;
            } else {
                // Playing the emote at B. em->name is non-null here (emoteT > 0).
                outPose.x = pB.x;
                outPose.y = pB.y;
                outPose.z = pB.z;
                std::strncpy(outPose.poseName, em->name, sizeof(outPose.poseName) - 1);
                outPose.poseName[sizeof(outPose.poseName) - 1] = '\0';
                outPose.interest = em->interest;
            }
            return;
        }
        acc += segTotal;
    }

    // Unreachable: the loop always returns on its last iteration.
    outPose = SubjectPose{};
}

PhotoShotResult Simulation::evaluateShot(int playerIdx, float camX, float camY, float camZ, float camH, float camP, float gameTime) {
    PhotoShotResult res;
    if (playerIdx < 0 || playerIdx >= numPlayers || isDone) {
        return res;
    }

    filmUsed[playerIdx]++;
    if (filmUsed[playerIdx] >= maxFilm) {
        calculateScores();
        isDone = true;
    }

    const auto* data = getHoodPhotoData(safezoneId);
    if (!data || data->numPaths == 0) return res;

    float radH = camH * 0.0174532925f;
    float radP = camP * 0.0174532925f;
    float camFwdX = -std::sin(radH) * std::cos(radP);
    float camFwdY =  std::cos(radH) * std::cos(radP);
    float camFwdZ =  std::sin(radP);

    int bestSubject = -1;
    float bestQualityDist = 999.0f;
    SubjectPose bestPose;
    int bestScore = 0;

    for (int s = 0; s < data->numPaths; ++s) {
        SubjectPose pose;
        getSubjectPose(s, gameTime, pose);

        float dx = pose.x - camX;
        float dy = pose.y - camY;
        float dz = (pose.z + 2.5f) - camZ;
        float dotFwd = dx * camFwdX + dy * camFwdY + dz * camFwdZ;

        if (dotFwd > 5.0f && dotFwd < 150.0f) {
            float distSq = dx * dx + dy * dy + dz * dz;
            float perpSq = distSq - dotFwd * dotFwd;
            if (perpSq < 0.0f) perpSq = 0.0f;
            float perp = std::sqrt(perpSq);

            // Bounding cone check (within viewfinder angle ~15 degrees)
            float maxPerp = dotFwd * 0.35f;
            if (perp < maxPerp && perp < bestQualityDist) {
                bestQualityDist = perp;
                bestSubject = s;
                bestPose = pose;

                // Upstream quality
                int quality = 1;
                if (perp < 2.0f) quality = 15;
                else if (perp < 4.5f) quality = 10;
                else if (perp < 8.0f) quality = 5;

                // Upstream angle:
                float a1 = std::fmod(camH, 360.0f);
                if (a1 < 0.0f) a1 += 360.0f;
                float a2 = std::fmod(pose.h, 360.0f);
                if (a2 < 0.0f) a2 += 360.0f;
                float angle = std::fabs(std::fmod(a1 + 180.0f - a2, 360.0f) - 180.0f);

                int score = 0;
                if (angle >= 135.0f) score += 2;
                else if (angle >= 90.0f) score += 1;
                else if (angle <= 60.0f) score -= 1;

                score += static_cast<int>(pose.interest);

                if (quality >= 5) {
                    score += 1;
                    if (quality >= 10) {
                        score += 1;
                        if (quality >= 15) {
                            score += 1;
                        }
                    }
                }
                score -= 2;
                if (score > kNumStars) score = kNumStars;
                if (score <= 0) score = 1;

                bestScore = score;
            }
        }
    }

    if (bestSubject >= 0) {
        res.hitSubject = true;
        res.subjectIndex = bestSubject;
        const size_t poseLength = std::strlen(bestPose.poseName);
        const size_t copyLength = std::min(poseLength, sizeof(res.poseName) - 1);
        std::memcpy(res.poseName, bestPose.poseName, copyLength);
        res.poseName[copyLength] = '\0';
        res.stars = static_cast<float>(bestScore);

        // Check matching assignment
        for (int a = 0; a < kOnscreenAssignments; ++a) {
            if (assignments[a].subjectIndex == bestSubject &&
                std::strcmp(assignments[a].poseName, bestPose.poseName) == 0) {
                res.assignmentIndex = a;
                res.newHighScore = recordAttempt(playerIdx, a, res.stars);
                break;
            }
        }
    }

    return res;
}

const char* poseLabel(const char* clip) {
    // Every clip in PhotoGameGlobals.py ANIMATIONS and MOVEMODES.
    static constexpr const char* kLabels[][2] = {
        {"wave", "Waving"},
        {"walk", "Walking"},
        {"run", "Running"},
        {"slip-forward", "Slipping"},
        {"shrug", "Shrugging"},
        {"sad-walk", "Walking sadly"},
        {"swim", "Swimming"},
        {"jump", "Jumping"},
        {"running-jump", "Running jump"},
        {"bow", "Bowing"},
        {"happy-dance", "Dancing"},
        {"angry", "Angry"},
        {"applause", "Clapping"},
        {"confused", "Confused"},
        {"catch-run", "Running to catch"},
    };
    for (const auto& entry : kLabels)
        if (!std::strcmp(entry[0], clip)) return entry[1];
    return clip;
}

void Simulation::targetLabel(int index, char (&label)[64]) const {
    const auto& target = assignments[index];
    std::snprintf(label, sizeof(label), "L/R %d/%d  Toon %d  %s", index + 1, kOnscreenAssignments,
                  target.subjectIndex + 1, poseLabel(target.poseName));
}

bool Simulation::recordAttempt(int playerIdx, int assignmentIdx, float stars) {
    if (playerIdx < 0 || playerIdx >= numPlayers || assignmentIdx < 0 || assignmentIdx >= kOnscreenAssignments)
        return false;
    auto& target = assignments[assignmentIdx];
    if (stars <= target.playerScores[playerIdx] || stars <= target.attempts[playerIdx]) return false;
    target.attempts[playerIdx] = stars;
    return true;
}

bool Simulation::submitAIScore(int playerIdx, int assignmentIdx, float stars) {
    if (assignmentIdx < 0 || assignmentIdx >= kOnscreenAssignments || stars > kNumStars) return false;
    if (playerIdx < 0 || playerIdx >= numPlayers) return false;

    if (stars > assignments[assignmentIdx].playerScores[playerIdx]) {
        assignments[assignmentIdx].playerScores[playerIdx] = stars;
        int high = assignments[assignmentIdx].highScorer;
        if (high == -1 || stars > assignments[assignmentIdx].playerScores[high]) {
            assignments[assignmentIdx].highScorer = playerIdx;
        }
        calculateScores();
        return true;
    }
    return false;
}

void Simulation::calculateScores() {
    float playerBonus[kMaxPlayers] = {};
    float teamScore = 0.0f;

    for (int a = 0; a < kOnscreenAssignments; ++a) {
        int high = assignments[a].highScorer;
        if (high != -1) {
            float highestScore = assignments[a].playerScores[high];
            teamScore += highestScore;
            playerBonus[high] += 1.0f;
        }
    }

    for (int i = 0; i < numPlayers; ++i) {
        scores[i] = static_cast<int>(std::round(teamScore + playerBonus[i]));
    }
}

namespace {

float clampUnit(float v) {
    return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
}

float wrapDegrees(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

constexpr float kRadToDeg = 57.2957795f;
// evaluateShot counts a subject inside a cone of slope 0.35 and range (5, 150); aim well inside it.
constexpr float kAutoAlignDeg = 2.5f;
constexpr float kAutoMinDist = 6.0f;
constexpr float kAutoMaxDist = 120.0f;
// Proportional steering: a full-scale stick command at 10 degrees of error.
constexpr float kAutoGainPerDeg = 0.1f;
// evaluateShot aims at pose.z + 2.5 (the subject's head).
constexpr float kSubjectHeadZ = 2.5f;

} // namespace

void stepSwivel(Swivel& sw, float turn, float tilt, float dt) {
    sw.h += kPhotoRotationVel * clampUnit(turn) * dt;
    sw.p += kPhotoAngleVel * clampUnit(tilt) * dt;
    if (sw.p < kPhotoAngleMin) sw.p = kPhotoAngleMin;
    if (sw.p > kPhotoAngleMax) sw.p = kPhotoAngleMax;
    sw.h = wrapDegrees(sw.h);
}

bool planAutoShot(const Simulation& sim, float eyeX, float eyeY, float eyeZ, Swivel& sw, float gameTime, float dt) {
    const auto* data = getHoodPhotoData(sim.safezoneId);
    if (!data || data->numPaths == 0) return false;

    int best = -1;
    float bestH = 0.0f;
    float bestP = 0.0f;
    float bestCost = 1.0e9f;
    for (int s = 0; s < data->numPaths; ++s) {
        SubjectPose pose;
        sim.getSubjectPose(s, gameTime, pose);

        bool matches = false;
        for (int a = 0; a < kOnscreenAssignments && !matches; ++a) {
            matches = sim.assignments[a].subjectIndex == s &&
                      std::strcmp(sim.assignments[a].poseName, pose.poseName) == 0;
        }
        if (!matches) continue;

        const float dx = pose.x - eyeX;
        const float dy = pose.y - eyeY;
        const float dz = (pose.z + kSubjectHeadZ) - eyeZ;
        const float horiz = std::sqrt(dx * dx + dy * dy);
        const float dist = std::sqrt(horiz * horiz + dz * dz);
        if (dist < kAutoMinDist || dist > kAutoMaxDist) continue;

        const float desH = std::atan2(-dx, dy) * kRadToDeg; // inverse of the forward vector in evaluateShot
        const float desP = std::atan2(dz, horiz) * kRadToDeg;
        if (desP < kPhotoAngleMin || desP > kPhotoAngleMax) continue; // the swivel cannot reach it

        const float cost = std::fabs(wrapDegrees(desH - sw.h)) + std::fabs(desP - sw.p);
        if (cost < bestCost) {
            bestCost = cost;
            best = s;
            bestH = desH;
            bestP = desP;
        }
    }
    if (best < 0) return false;

    stepSwivel(sw, wrapDegrees(bestH - sw.h) * kAutoGainPerDeg, (bestP - sw.p) * kAutoGainPerDeg, dt);
    return std::fabs(wrapDegrees(bestH - sw.h)) <= kAutoAlignDeg && std::fabs(bestP - sw.p) <= kAutoAlignDeg;
}

} // namespace tt::photogame
