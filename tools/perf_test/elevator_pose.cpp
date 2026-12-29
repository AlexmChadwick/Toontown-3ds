#include "world/elevator_pose.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    using namespace tt::world;
    // Panda 1.10.15 LerpPosInterval, unit translation, duration 2,
    // blendType='easeOut', sampled every quarter second.
    constexpr float positions[] = {0, .1865234375f, .3671875f, .5361328125f, .6875f,
                                   .8154296875f, .9140625f, .9775390625f, 1};
    constexpr uint32_t start = UINT32_MAX - 900;
    constexpr float ride[] = {4, 4, 4, 3.8625f, 3.8f, 3.9f, 4, 4, 4, 4, 4, 4.1375f,
                              4.2f, 4.15f, 4.1f, 4.05f, 4, 4};
    for (unsigned i = 0; i < sizeof(ride) / sizeof(*ride); ++i)
        assert(std::fabs(rideHeight(start, start + i * 250) - ride[i]) < 1e-5f);
    for (unsigned i = 0; i < 9; ++i) {
        const float p = positions[i];
        assert(elevatorOpen("opening", start, start + i * 250) == p);
        assert(elevatorOpen("closing", start, start + i * 250) == 1 - p);
        assert(elevatorOpen("opening", start, start + i * 500, 4, 3) == p);
        assert(elevatorOpen("closing", start, start + i * 375, 4, 3) == 1 - p);
        assert(entranceOpen("Elevator", start, start + 4000 + i * 250) == p);
    }
    assert(elevatorOpen("opening", start, start - 1) == 0);
    assert(elevatorOpen("closing", start, start - 1) == 1);
    assert(elevatorOpen("opening", start, start + 5000) == 1);
    assert(elevatorOpen("closing", start, start + 5000) == 0);
    assert(elevatorOpen("waitEmpty", 0, 0) == 1);
    assert(elevatorOpen("waitCountdown", 0, 0) == 1);
    assert(elevatorOpen("closed", 0, 0) == 0);
    assert(elevatorOpen("", 0, 0) == 0);
    assert(entranceOpen("Battle", 0, 0) == 1);
    assert(entranceOpen("ReservesJoining", 0, 0) == 1);
    assert(entranceOpen("Resting", 0, 0) == 0);
    for (int floors = 1; floors <= 5; ++floors) {
        for (int current = 0; current < floors; ++current) {
            for (int i = 0; i < 6; ++i)
                assert(floorLight(i, current, floors) == (i == current ? 1 : i < floors ? .5f : 0));
        }
    }
    puts("Elevator poses, interval boundaries, wrapping clock and 15 floor panels passed");
}
