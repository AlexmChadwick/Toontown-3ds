#include "world/legacy_hq.h"
#include <cassert>
struct Point { char name[64]; float x, y, z, h; };
int main() {
    Point p[] = {
        {"tb42:toon_landmark_hqTT_DNARoot/door_1", -384.765f, 88, -0.002f, -360},
        {"tb42:toon_landmark_hqTT_DNARoot/door_0", -384.752f, 70, -0.002f, -180},
        {"tb42:toon_landmark_hqTT_DNARoot/door_1_door_origin", -384.765f, 88, -0.002f, -360},
        {"tb43:toon_landmark_hqTT_DNARoot/door_0", -384.752f, 70, -0.002f, -180},
    };
    assert(!tt::world::repairLegacyHq(p, 1));
    assert(tt::world::repairLegacyHq(p, 4) == 1);
    assert(!tt::world::repairLegacyHq(p, 4));
    assert(p[3].h == -180);
    assert(p[0].h == -180 && p[1].h == 0 && p[2].h == p[0].h);
    for (int i = 0; i < 3; ++i)
        assert(fabsf(p[i].x + 385) < 0.002f && fabsf(p[i].z) < 0.002f);
    assert(p[0].y == 88 && p[1].y == 70);
}
