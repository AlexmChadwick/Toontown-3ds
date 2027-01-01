#include <cassert>
#include <cstdio>
#include <cstring>

#include "game/photo_logic.h"

// Every assigned target must be performable: the subject has to play the assigned
// pose at some point within the hood's time limit, or evaluateShot can never match
// it. Sample each subject's track finely enough to catch the shortest phase (the
// 0.2 s turn shares its move mode name with the >=1 s move that follows).
static void checkAllTargetsScorable() {
    static const uint32_t kHoods[] = {1000, 2000, 3000, 4000, 5000, 9000};
    for (uint32_t hood : kHoods) {
        const auto* data = tt::photogame::getHoodPhotoData(hood);
        assert(data);
        const float timeLimit = static_cast<float>(data->timeLimit);
        for (uint32_t seed = 1; seed <= 200; ++seed) {
            tt::photogame::Simulation sim;
            sim.init(1, hood, seed * 2654435761u);
            for (int a = 0; a < tt::photogame::kOnscreenAssignments; ++a) {
                const int subject = sim.assignments[a].subjectIndex;
                const char* want = sim.assignments[a].poseName;
                assert(want[0]);
                bool performed = false;
                tt::photogame::SubjectPose pose;
                for (float t = 0.0f; t <= timeLimit && !performed; t += 0.05f) {
                    sim.getSubjectPose(subject, t, pose);
                    if (std::strcmp(pose.poseName, want) == 0) performed = true;
                }
                if (!performed) {
                    std::fprintf(stderr, "hood %u seed %u: Toon %d never plays \"%s\"\n", hood, seed,
                                 subject + 1, want);
                    assert(performed);
                }
            }
        }
        std::printf("hood %u: all targets scorable across 200 seeds\n", hood);
    }
}

int main() {
    checkAllTargetsScorable();
    tt::photogame::Simulation first;
    tt::photogame::Simulation second;
    first.init(1, 2000, 0x12345678);
    second.init(1, 2000, 0x12345678);
    for (int i = 0; i < tt::photogame::kOnscreenAssignments; ++i) {
        assert(first.assignments[i].subjectIndex == second.assignments[i].subjectIndex);
        assert(!std::strcmp(first.assignments[i].poseName, second.assignments[i].poseName));
    }
    tt::photogame::SubjectPose pose;
    first.getSubjectPose(first.assignments[0].subjectIndex, 0.0f, pose);
    assert(pose.poseName[0]);
    // A shot must consume exactly one frame of film, and an AI score only improves an assignment.
    const int film = first.filmUsed[0];
    first.evaluateShot(0, 0.0f, 50.0f, 27.0f, -87.8752f, -0.378549f, 0.0f);
    assert(first.filmUsed[0] == film + 1);
    assert(first.submitAIScore(0, 0, 3.0f));
    assert(!first.submitAIScore(0, 0, 2.0f));
    return 0;
}
