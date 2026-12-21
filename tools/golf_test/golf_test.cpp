#include <cassert>
#include <initializer_list>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game/golf_logic.h"

namespace {
using tt::golf::Movie;
using tt::golf::Ball;

// Repeated erase mirrors GolfHoleBase.processRecording mutating a list during iteration.
bool predictable(const Movie& movie, uint16_t index, double error) {
    if (!index || index + 1 >= movie.count) return false;
    const uint16_t first = movie.frameIds[index - 1];
    const uint16_t last = movie.frameIds[index + 1];
    if (last == first) return false;
    const double t = double(last - movie.frameIds[index]) / double(last - first);
    const Ball& a = movie.frames[index - 1]; const Ball& b = movie.frames[index]; const Ball& c = movie.frames[index + 1];
    return std::fabs((a.x * t + c.x * (1 - t)) - b.x) <= error &&
           std::fabs((a.y * t + c.y * (1 - t)) - b.y) <= error &&
           std::fabs((a.z * t + c.z * (1 - t)) - b.z) <= error;
}
void repeatedErase(Movie& movie) {
    double multiplier = 1.0;
    for (;;) {
        uint16_t removed = 0;
        for (uint16_t i = 1; i + 1 < movie.count;) {
            if (!predictable(movie, i, .05 * multiplier)) { ++i; continue; }
            for (uint16_t j = i; j + 1 < movie.count; ++j) {
                movie.frames[j] = movie.frames[j + 1]; movie.frameIds[j] = movie.frameIds[j + 1];
            }
            --movie.count; ++removed; ++i;
        }
        if (removed > 5) multiplier = 1.0;
        else if (movie.count > 120) multiplier *= 1.25;
        else break;
    }
}

void checkStagedLayout() {
    using namespace tt::golf;
    Physics physics;
    uint8_t bytes[52] = {'G', 'P', 'H', '1', 1, 0, 0, 0, 1};
    const float xyz[] = {-1,-1,0, 1,-1,0, 0,1,0};
    std::memcpy(bytes + 12, xyz, sizeof(xyz));
    assert(!physics.loadBytes(nullptr, 0));
    assert(!physics.loadBytes(bytes, sizeof(bytes) - 1));
    assert(physics.loadBytes(bytes, sizeof(bytes)));
    Ball ball;
    ball.resting = false;
    physics.simulate(ball);
    assert(physics.rayHitGrass());
    bytes[48] = 255;
    assert(!physics.loadBytes(bytes, sizeof(bytes)));
    physics.simulate(ball);
    assert(!physics.rayHit());
}

void checkNearby() {
    using namespace tt::golf;
    Physics physics;
    const Triangle landing = {{7, -1, 0, 9, -1, 0, 8, 1, 0}, Surface::Grass};
    Ball ball;
    ball.z = 2;
    ball.resting = false;
    physics.simulate(ball);
    assert(!physics.rayHit());
    assert(physics.addTriangle(landing));
    // Collision detection precedes motion. Crossing the search margin
    // moves the ray's origin at the start of the following step.
    ball.vx = 8 * 90;
    physics.simulate(ball);
    assert(!physics.rayHit());
    ball.vx = 0;
    physics.simulate(ball);
    assert(physics.rayHitGrass() && !physics.rayOnSlick());
    physics.clear();
    physics.simulate(ball);
    assert(!physics.rayHit());
    // A triangle added at the same location must invalidate the empty list.
    Triangle hard = landing;
    hard.surface = Surface::Hard;
    assert(physics.addTriangle(hard));
    physics.simulate(ball);
    assert(physics.rayOnSlick() && !physics.rayHitGrass());
    // Even a dense patch must test every surface, in the original order.
    for (int i = 0; i < 256; ++i) assert(physics.addTriangle(hard));
    assert(physics.addTriangle(landing));
    for (int i = 0; i < 2; ++i) {
        physics.simulate(ball);
        assert(physics.rayHitGrass() && physics.rayOnSlick());
    }
}

void checkSpinSlices() {
    // The angular track has breakpoints where the position track is flat.
    // Compare small slices and the full reducer including long recordings.
    for (unsigned budget : {1u, 7u, 64u, 2100u}) {
        Movie m;
        m.count = tt::golf::kMaxMovieFrames;
        for (int i = 0; i < m.count; ++i) {
            m.frameIds[i] = i;
            auto& b = m.frames[i];
            b.wx = i % 2 ? 120.0f : -100.0f;
            b.wy = i % 37;
            b.wz = i % 19;
        }
        tt::golf::Reduction reduction;
        assert(!reduction.advance(m, 0));
        unsigned calls = 0;
        while (!reduction.advance(m, budget)) assert(++calls < 200000);
        assert(reduction.advance(m, 0));
        assert(m.spinCount >= 2 && m.spinCount <= tt::golf::kMaxSpinFrames);
        assert(!m.spin[0].frame && m.spin[m.spinCount - 1].frame == 2099);
        for (int i = 0; i < m.spinCount; ++i) {
            const auto& v = m.spin[i];
            assert(!i || m.spin[i - 1].frame < v.frame);
            assert(v.x == (v.frame % 2 ? 120.0f : -100.0f));
            assert(v.y == v.frame % 37 && v.z == v.frame % 19);
        }
        assert(m.frameIds[0] == 0 && m.frameIds[m.count - 1] == 2099);
    }
    Movie m;
    m.count = 9;
    for (int i = 0; i < 9; ++i) m.frameIds[i] = i;
    m.frames[4].wz = 60;
    tt::golf::reduceMovie(m);
    bool found = false;
    for (int i = 0; i < m.spinCount; ++i)
        if (m.spin[i].frame == 4 && m.spin[i].z == 60) found = true;
    assert(found);
    Movie track;
    assert(tt::golf::spinAt(track, 0).x == 0);
    track.spinCount = 3;
    track.spin[0] = {0, 0, 0, 0};
    track.spin[1] = {10, -5, 2, 5};
    track.spin[2] = {0, 0, 0, 15};
    const auto half = tt::golf::spinAt(track, 2.5f);
    assert(half.x == 5 && half.y == -2.5f && half.z == 1);
    assert(tt::golf::spinAt(track, 5).x == 10);
    assert(tt::golf::spinAt(track, 10).x == 5);
    assert(tt::golf::spinAt(track, 15).x == 0);
}

void checkReduction() {
    Movie a, b;
    for (int n : {0, 1, 2, 3, 17, 119, 120, 121, 256, tt::golf::kMaxMovieFrames}) {
        a.count = n;
        a.ballInFrame = n / 2;
        for (int i = 0; i < n; ++i) {
            a.frameIds[i] = i * 2 + (i % 9 == 1 ? -2 : 0);
            a.frames[i].x = i * .037f;
            a.frames[i].y = (i % 13) * .0625f;
            a.frames[i].z = i % 17 ? .25f : 1.0f;
            a.frames[i].vx = i;
        }
        b = a;
        repeatedErase(a);
        tt::golf::reduceMovie(b);
        assert(a.count == b.count && a.ballInFrame == b.ballInFrame);
        for (int i = 0; i < a.count; ++i) {
            assert(a.frameIds[i] == b.frameIds[i]);
            assert(a.frames[i].x == b.frames[i].x && a.frames[i].y == b.frames[i].y);
            assert(a.frames[i].z == b.frames[i].z && a.frames[i].vx == b.frames[i].vx);
        }
    }
}

void checkSlices(tt::golf::Physics& physics, const Movie& expected, const Ball& initial,
                 float power, float cupY, bool expectRewind = false) {
    using namespace tt::golf;
    Movie sliced;
    Recording recording;
    // Interrupt a different shot. A restart must clear the partial history.
    recording.start(sliced, physics, initial, 10, 1, 0, 0, 0, 0);
    assert(!recording.advance(sliced, physics, 7) && sliced.count == 7);
    for (unsigned budget : {1U, 13U, 64U}) {
        recording.start(sliced, physics, initial, power, 0, 1, 0, cupY, 0);
        assert(sliced.count == 0 && sliced.ballInFrame == 0);
        bool rewound = false;
        for (unsigned calls = 0;; ++calls) {
            assert(calls < 4U * kMaxMovieFrames);
            const unsigned previous = sliced.count;
            assert(!recording.advance(sliced, physics, 0) && sliced.count == previous);
            const bool done = recording.advance(sliced, physics, budget);
            assert(sliced.count <= previous + budget);
            if (sliced.count < previous) rewound = true;
            if (done) break;
        }
        assert(rewound == expectRewind);
        assert(recording.advance(sliced, physics, 0));
        assert(recording.advance(sliced, physics, 1));
        assert(sliced.count == expected.count && sliced.ballInFrame == expected.ballInFrame);
        assert(sliced.touchedFrame == expected.touchedFrame);
        assert(sliced.firstTouchedFrame == expected.firstTouchedFrame);
        for (int i = 0; i < sliced.count; ++i) {
            assert(sliced.frameIds[i] == expected.frameIds[i]);
            const Ball& a = sliced.frames[i];
            const Ball& b = expected.frames[i];
            assert(a.x == b.x && a.y == b.y && a.z == b.z && a.resting == b.resting);
            assert(a.vx == b.vx && a.vy == b.vy && a.vz == b.vz);
            assert(a.wx == b.wx && a.wy == b.wy && a.wz == b.wz);
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    const bool reduced = argc == 12 && std::strcmp(argv[1], "--movie") == 0;
    if (argc == 12 && (reduced || std::strcmp(argv[1], "--record") == 0)) {
        tt::golf::Physics physics;
        if (!physics.load(argv[2])) return 2;
        tt::golf::Ball start;
        start.x = std::strtof(argv[3], nullptr);
        start.y = std::strtof(argv[4], nullptr);
        start.z = std::strtof(argv[5], nullptr);
        const float power = std::strtof(argv[6], nullptr);
        const float dirX = std::strtof(argv[7], nullptr);
        const float dirY = std::strtof(argv[8], nullptr);
        const float cupX = std::strtof(argv[9], nullptr);
        const float cupY = std::strtof(argv[10], nullptr);
        const float cupZ = std::strtof(argv[11], nullptr);
        tt::golf::Movie movie;
        // The ODE reference retains its pre-processRecording samples for
        // integration parity.  Runtime callers use recordSwing(), which then
        // applies the same movie reduction before sending to the AI.
        const auto record = reduced ? tt::golf::recordSwing : tt::golf::recordRaw;
        record(movie, physics, start, power, dirX, dirY, cupX, cupY, cupZ);
        std::printf("inCup %u\n", movie.ballInFrame ? 1U : 0U);
        for (uint16_t i = 0; i < movie.count; ++i) {
            const tt::golf::Ball& ball = movie.frames[i];
            std::printf("%u %.9g %.9g %.9g\n", movie.frameIds[i], ball.x, ball.y, ball.z);
        }
        return 0;
    }
    checkReduction();
    checkSpinSlices();
    checkStagedLayout();
    checkNearby();
    tt::golf::Ball b;
    tt::golf::swing(b, 6.0f, 0.0f, 1.0f);
    for (int i = 0; i < 900 && !b.resting; ++i) tt::golf::step(b, 1.0f / 90.0f);
    assert(b.resting);
    assert(b.y > 1.0f);
    assert(std::fabs(b.x) < 0.01f);
    assert(tt::golf::inCup(b, b.x, b.y, b.z));
    tt::golf::Physics physics;
    tt::golf::Triangle floor = {{-100, -100, 0, 100, -100, 0, 0, 100, 0}, tt::golf::Surface::Grass};
    assert(physics.addTriangle(floor));
    tt::golf::Movie movie;
    tt::golf::Ball start;
    tt::golf::recordSwing(movie, physics, start, 2.0f, 0.0f, 1.0f, 0.0f, 999.0f, 0.0f);
    assert(movie.count >= 2 && movie.count <= 120);

    // Stationary grass is disabled on sample 52. The returned recording
    // ends at 51, with no residual velocity carried over from a prior stroke.
    start.vx = 10.0f;
    start.wz = 99.0f;
    tt::golf::recordRaw(movie, physics, start, 0, 0, 1, 0, 999, 0);
    assert(movie.count == 52 && movie.frameIds[51] == 51);
    assert(movie.frames[0].vx == 0 && movie.frames[0].wz == 0);
    checkSlices(physics, movie, start, 0, 999);

    // A hard shot off a short green rewinds across multiple slice boundaries.
    tt::golf::Physics edge;
    assert(edge.addTriangle({{-4, -4, 0, 4, -4, 0, 0, 4, 0}, tt::golf::Surface::Grass}));
    tt::golf::recordRaw(movie, edge, start, 100, 0, 1, 0, 999, 0);
    checkSlices(edge, movie, start, 100, 999, true);

    // Empty space preserves the settling step's vertical velocity and stops
    // at the stock cap. The reducer must keep both endpoints.
    tt::golf::Physics empty;
    tt::golf::recordRaw(movie, empty, start, 0, 0, 1, 0, 999, 0);
    assert(movie.count == 2100 && movie.frameIds[2099] == 2099);
    checkSlices(empty, movie, start, 0, 999);
    assert(std::fabs(movie.frames[0].z - movie.frames[1].z - 50.0f / 8100) < 1e-6f);
    const float lastZ = movie.frames[2099].z;
    tt::golf::recordSwing(movie, empty, start, 0, 0, 1, 0, 999, 0);
    assert(movie.count > 2 && movie.count <= 120);
    assert(movie.frameIds[0] == 0 && movie.frameIds[movie.count - 1] == 2099);
    assert(movie.frames[movie.count - 1].z == lastZ);

    // A downward ray can hit the green beneath a cup without the sphere
    // touching any grass. Only actual grass contact cancels the cup marker.
    tt::golf::Physics cup;
    auto bottom = floor;
    bottom.surface = tt::golf::Surface::Cup;
    assert(cup.addTriangle(bottom));
    floor.p[2] = floor.p[5] = floor.p[8] = -1;
    assert(cup.addTriangle(floor));
    start.z = 2;
    tt::golf::recordRaw(movie, cup, start, 0, 0, 1, 0, 0, 0);
    // postStep records contact before the final disabled sample is trimmed.
    assert(movie.touchedFrame == movie.count && movie.firstTouchedFrame == 0);
    assert(movie.ballInFrame > 0 && movie.ballInFrame < movie.count);
    assert(cup.rayHitGrass() && !cup.touchingGrass());
    checkSlices(cup, movie, start, 0, 0);
    tt::golf::recordRaw(movie, physics, start, 0, 0, 1, 0, 0, 0);
    assert(!movie.ballInFrame && !movie.firstTouchedFrame && !movie.touchedFrame && !movie.spinCount);
    start.z = -0.1f;
    start.resting = false;
    physics.simulate(start);
    assert(!physics.touchingGrass() && start.z < -0.1f);
    std::printf("golf physics: deterministic 90Hz flight, GPH triangle contact, movie recording\n");
    return 0;
}
