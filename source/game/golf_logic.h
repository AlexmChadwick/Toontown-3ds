#pragma once

#include <cstdint>
#include <cstddef>

namespace tt::golf {

struct Ball {
    float x = 0, y = 0, z = 0.25f;
    float vx = 0, vy = 0, vz = 0;
    // ODE keeps angular state; grass friction exchanges it with linear motion.
    float wx = 0, wy = 0, wz = 0;
    bool resting = true;
};

enum class Surface : uint8_t { Grass = 0, Hard = 2, Cup = 3, Slick = 4 };
struct Triangle { float p[9]; Surface surface; };

// GPH1 is produced by tools/pipeline/bake_golf_physics.py.  It contains only
// collision triangles: unlike TTM it has no textures or render data.
class Physics {
public:
    Physics() = default;
    ~Physics();
    Physics(const Physics&) = delete;
    bool load(const char* path);
    bool loadBytes(const uint8_t* data, std::size_t size);
    void clear();
    bool addTriangle(const Triangle& triangle); // host tests and generated fixtures
    // Bounded ODE QuickStep-compatible sphere/trimesh step.  The contact list
    // and solver rows are fixed-size, so a swing cannot allocate per frame.
    void beginShot();
    void simulate(Ball& ball);
    bool touchingCup() const { return touchingCup_; }
    bool belowBallCup() const { return belowBallCup_; }
    bool touchingGrass() const { return touchingGrass_; }
    // These flags describe the ray pass made by the most recent simulate().
    // GolfHoleBase owns the recording history, so it also owns OOB recovery.
    bool rayHit() const { return rayHit_; }
    bool rayHitGrass() const { return rayHitGrass_; }
    bool rayOnSlick() const { return rayOnSlick_; }
    bool takeOutOfBoundsReset();
    uint32_t triangleCount() const { return count_; }

private:
    // Reuse nearby triangles across 90 Hz samples without allocating
    // during a swing. A dense patch falls back to the complete course.
    static constexpr uint32_t kNearLimit = 192;
    uint16_t nearby_[kNearLimit];
    float centerX_ = 0, centerY_ = 0;
    bool haveNearby_ = false;
    uint32_t nearbyCount_ = 0;
    uint32_t candidates(float x, float y);
    const Triangle& candidate(uint32_t i) const {
        return triangles_[nearbyCount_ <= kNearLimit ? nearby_[i] : i];
    }

    Triangle* triangles_ = nullptr;
    uint32_t count_ = 0, capacity_ = 0;
    bool touchingCup_ = false;
    bool belowBallCup_ = false;
    bool touchingGrass_ = false;
    uint16_t missingRaySteps_ = 0;
    bool haveRay_ = false;
    bool rayHit_ = false;
    bool rayHitGrass_ = false;
    bool rayOnSlick_ = false;
    bool outOfBoundsReset_ = false;
};

// GolfHoleBase records at most 2,100 90 Hz samples, then reduces the movie to
// the visible trajectory points before sending it to the AI.
constexpr int kMaxMovieFrames = 2100;
constexpr int kMaxSpinFrames = 80;
struct Spin {
    float x, y, z;
    uint16_t frame;
};

struct Movie {
    Ball frames[kMaxMovieFrames] = {};
    uint16_t frameIds[kMaxMovieFrames] = {};
    uint16_t count = 0;
    uint16_t ballInFrame = 0, touchedFrame = 0, firstTouchedFrame = 0;
    Spin spin[kMaxSpinFrames] = {};
    uint16_t spinCount = 0;
    // Part of the session's heap allocation. Shared by the two passes.
    uint16_t retained[kMaxMovieFrames] = {};
};

// Match the stock independent angular and position tracks. A slice is
// bounded even for a long recording with many changes in angular velocity.
struct Reduction {
    bool advance(Movie& movie, unsigned budget);
private:
    double tolerance_ = 1.5;
    uint16_t count_ = 0, read_ = 1, write_ = 1;
    bool angular_ = true, firstPass_ = true, keepNext_ = false, done_ = false;
};

// Keep the same movie and physics world between slices. start settles the
// ball once. advance returns true when the raw movie is ready for reduction.
struct Recording {
    void start(Movie& movie, Physics& physics, const Ball& initial, float power, float x, float y,
               float cupX, float cupY, float cupZ);
    bool advance(Movie& movie, Physics& physics, unsigned steps);

private:
    Ball ball_{}, lastGrassVelocity_{};
    float cupX_ = 0, cupY_ = 0, cupZ_ = 0;
    int greenIn_ = 0, resetAt_ = kMaxMovieFrames;
    uint16_t inCount_ = 0, lastGrass_ = 0;
    uint8_t resetCount_ = 0, ballRocket_ = 0;
    bool haveGreenIn_ = false, didHoleBreak_ = false, done_ = true;
};

// Deterministic 90 Hz approximation of the stock PhysicsWorldBase ball flight.
void swing(Ball& ball, float power, float dirX, float dirY);
void step(Ball& ball, float dt);
bool inCup(const Ball& ball, float cupX, float cupY, float cupZ);
// Compact an existing recording in place. The first and last samples remain.
void reduceMovie(Movie& movie);
// Linearly interpolated world angular velocity in radians per second.
Spin spinAt(const Movie& movie, float frame);
void recordRaw(Movie& movie, Physics& physics, const Ball& start, float power, float dirX, float dirY,
               float cupX, float cupY, float cupZ);
void recordSwing(Movie& movie, Physics& physics, const Ball& start, float power, float dirX, float dirY,
                 float cupX, float cupY, float cupZ);

} // namespace tt::golf
