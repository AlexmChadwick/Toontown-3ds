#pragma once

#include "game/race_logic.h"
#include "game/race_tables.h"
#include <algorithm>

namespace tt::racegame {

inline int validLane(int lane) {
    return lane >= 0 && lane < kNumLanes ? lane : 0;
}

// DistributedRaceGame.moveCamera in board coordinates. Bound positions before
// adding the look-ahead distances, including when a chance card crosses finish.
inline void boardCamera(const int (&positions)[kNumLanes], int racers, int lane, float (&view)[6]) {
    static_assert(kNumberToWin >= 6 && kNumberToWin < kNumPlaces);
    lane = validLane(lane);
    racers = std::clamp(racers, 1, kNumLanes);
    const auto place = [&](int i) { return std::clamp(positions[i], 0, kNumberToWin); };
    int leader = 0;
    for (int i = 1; i < racers; ++i)
        if (place(i) > place(leader)) leader = i;

    const int own = place(lane);
    const int best = place(leader);
    const float* behind = kLanePosHpr[lane][std::min(own, kNumberToWin - 4)];
    const float* ahead = own + 4 >= best + 1 ? kLanePosHpr[lane][std::min(own + 4, kNumberToWin)]
                                            : kLanePosHpr[leader][std::min(best + 1, kNumberToWin)];
    const float* target = kLanePosHpr[lane][std::min(own, kNumberToWin - 6)];
    const float fraction = float(best) / float(kNumberToWin);
    view[0] = ahead[0] + 0.8f * (ahead[0] - behind[0]);
    view[1] = ahead[1] + 0.8f * (ahead[1] - behind[1]);
    view[2] = ahead[2] + (10.0f * fraction + (1.0f - fraction) * 22.0f);
    for (int i = 0; i < 3; ++i) view[i + 3] = target[i];
}

} // namespace tt::racegame
