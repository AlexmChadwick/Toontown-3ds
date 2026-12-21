#include "game/golf_logic.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tt::golf {
namespace {
constexpr float kStep = 1.0f / 90.0f;
constexpr float kRadius = 0.25f;
constexpr float kGravity = -25.0f;
constexpr float kBallMass = 0.5f;
constexpr float kInvMass = 1.0f / kBallMass;
constexpr float kInvInertia = 1.0f / (0.4f * kBallMass * kRadius * kRadius);
// Panda enables dContactSoftCFM but not dContactSoftERP for golf. Use
// PhysicsWorldBase.setupSimulation's world ERP, not the unused surface ERP.
constexpr float kContactErp = 0.8f;
constexpr float kContactCfm = 1.0e-5f;
constexpr int kQuickStepIterations = 8;
// dWorldQuickStep's default SOR factor.  Golf never changes it after world
// creation, so this is the ODE 0.x default rather than a tuning parameter.
constexpr float kQuickStepSor = 1.3f;
constexpr int kMaxContacts = 64;
constexpr float kRestMotionSq = 0.002f;
struct FileHeader { char magic[4]; uint16_t version, reserved; uint32_t triangles; };
struct FileTriangle { float p[9]; uint8_t surface; uint8_t reserved[3]; };
static_assert(sizeof(FileTriangle) == 40, "gph triangle layout");
float dot(float ax, float ay, float az, float bx, float by, float bz) { return ax * bx + ay * by + az * bz; }
void cross(float ax, float ay, float az, float bx, float by, float bz, float& x, float& y, float& z) { x=ay*bz-az*by; y=az*bx-ax*bz; z=ax*by-ay*bx; }
void closest(const Triangle& t, float px, float py, float pz, float& x, float& y, float& z) {
    const float* a=t.p; const float* b=t.p+3; const float* c=t.p+6;
    float abx=b[0]-a[0],aby=b[1]-a[1],abz=b[2]-a[2],acx=c[0]-a[0],acy=c[1]-a[1],acz=c[2]-a[2],apx=px-a[0],apy=py-a[1],apz=pz-a[2];
    float d1=dot(abx,aby,abz,apx,apy,apz),d2=dot(acx,acy,acz,apx,apy,apz); if(d1<=0&&d2<=0){x=a[0];y=a[1];z=a[2];return;}
    float bpx=px-b[0],bpy=py-b[1],bpz=pz-b[2],d3=dot(abx,aby,abz,bpx,bpy,bpz),d4=dot(acx,acy,acz,bpx,bpy,bpz); if(d3>=0&&d4<=d3){x=b[0];y=b[1];z=b[2];return;}
    float vc=d1*d4-d3*d2; if(vc<=0&&d1>=0&&d3<=0){float v=d1/(d1-d3);x=a[0]+v*abx;y=a[1]+v*aby;z=a[2]+v*abz;return;}
    float cpx=px-c[0],cpy=py-c[1],cpz=pz-c[2],d5=dot(abx,aby,abz,cpx,cpy,cpz),d6=dot(acx,acy,acz,cpx,cpy,cpz); if(d6>=0&&d5<=d6){x=c[0];y=c[1];z=c[2];return;}
    float vb=d5*d2-d1*d6; if(vb<=0&&d2>=0&&d6<=0){float w=d2/(d2-d6);x=a[0]+w*acx;y=a[1]+w*acy;z=a[2]+w*acz;return;}
    float va=d3*d6-d5*d4; if(va<=0&&d4-d3>=0&&d5-d6>=0){float w=(d4-d3)/((d4-d3)+(d5-d6));x=b[0]+w*(c[0]-b[0]);y=b[1]+w*(c[1]-b[1]);z=b[2]+w*(c[2]-b[2]);return;}
    float inv=1.0f/(va+vb+vc),v=vb*inv,w=vc*inv;x=a[0]+abx*v+acx*w;y=a[1]+aby*v+acy*w;z=a[2]+abz*v+acz*w;
}
}
Physics::~Physics(){clear();}
void Physics::beginShot() {
    missingRaySteps_ = 0;
    haveRay_ = rayHit_ = rayHitGrass_ = rayOnSlick_ = outOfBoundsReset_ = false;
    touchingCup_ = belowBallCup_ = touchingGrass_ = false;
}
void Physics::clear() {
    std::free(triangles_);
    triangles_ = nullptr;
    count_ = capacity_ = 0;
    haveNearby_ = false;
    beginShot();
}
bool Physics::addTriangle(const Triangle& t) {
    if (count_ == capacity_) {
        const uint32_t n = capacity_ ? capacity_ * 2 : 64;
        auto* p = static_cast<Triangle*>(std::realloc(triangles_, n * sizeof(Triangle)));
        if (!p) return false;
        triangles_ = p;
        capacity_ = n;
    }
    triangles_[count_++] = t;
    haveNearby_ = false;
    return true;
}

bool Physics::loadBytes(const uint8_t* data, std::size_t size) {
    clear();
    FileHeader h;
    if (!data || size < sizeof(h)) return false;
    std::memcpy(&h, data, sizeof(h));
    if (std::memcmp(h.magic, "GPH1", 4) || h.version != 1 || !h.triangles || h.triangles > 20000 ||
        h.triangles > (size - sizeof(h)) / sizeof(FileTriangle)) return false;
    triangles_ = static_cast<Triangle*>(std::malloc(h.triangles * sizeof(Triangle)));
    if (!triangles_) return false;
    capacity_ = h.triangles;
    data += sizeof(h);
    for (; count_ < capacity_; ++count_, data += sizeof(FileTriangle)) {
        FileTriangle in;
        std::memcpy(&in, data, sizeof(in));
        if (in.surface > uint8_t(Surface::Slick)) {
            clear();
            return false;
        }
        Triangle& t = triangles_[count_];
        std::memcpy(t.p, in.p, sizeof(t.p));
        t.surface = static_cast<Surface>(in.surface);
    }
    return true;
}

bool Physics::load(const char* path) {
    clear();
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    // Fallback without the shared worker. Use a single payload read.
    FileHeader h;
    bool ok = std::fread(&h, sizeof(h), 1, f) == 1 && h.triangles && h.triangles <= 20000;
    if (ok) {
        const size_t bytes = sizeof(FileTriangle) * h.triangles;
        auto* data = static_cast<uint8_t*>(std::malloc(sizeof(h) + bytes));
        ok = false;
        if (data) {
            std::memcpy(data, &h, sizeof(h));
            ok = std::fread(data + sizeof(h), 1, bytes, f) == bytes && loadBytes(data, sizeof(h) + bytes);
            std::free(data);
        }
    }
    std::fclose(f);
    return ok;
}
void swing(Ball& b,float power,float x,float y){float l=std::sqrt(x*x+y*y);if(l<.001f)return;x/=l;y/=l;b.vx=x*power/3;b.vy=y*power/3;b.vz=0;b.wx=b.wy=b.wz=0;b.resting=false;}
namespace {

struct Contact {
    float nx, ny, nz;
    float x, y, z;
    float depth;
    Surface surface;
    float normalImpulse;
    float tangent1Impulse;
    float tangent2Impulse;
};

struct SurfaceParams { float mu, bounce, bounceVelocity, dampen; };

// PhysicsWorldBase.setupSimulation's ball (surface 1) entries.
SurfaceParams surfaceParams(Surface surface) {
    switch (surface) {
    case Surface::Grass: return {80.0f, 0.15f, 0.1f, 0.35f / 1.2f};
    case Surface::Hard:  return {1500.0f, 0.9f, 0.01f, 0.001f / 1.2f};
    case Surface::Cup:   return {150.0f, 0.0f, 99.1f, 1.0f / 1.2f};
    case Surface::Slick: return {150.0f, 0.0f, 99.1f, 0.001f / 1.2f};
    }
    return {0, 0, 0, 0};
}

void normalize(float& x, float& y, float& z) {
    const float lengthSq = dot(x, y, z, x, y, z);
    if (lengthSq <= 1.0e-12f) { x = 1; y = 0; z = 0; return; }
    const float inverse = 1.0f / std::sqrt(lengthSq);
    x *= inverse; y *= inverse; z *= inverse;
}

void tangentBasis(float nx, float ny, float nz, float& tx, float& ty, float& tz,
                  float& ux, float& uy, float& uz) {
    // dPlaneSpace, used by ODE's contact-joint setup when no fdir1 is set.
    // Its axes matter because QuickStep clamps each friction row separately.
    if (std::fabs(nz) > 0.70710678f) {
        const float a = ny * ny + nz * nz;
        const float k = 1.0f / std::sqrt(a);
        tx = 0.0f; ty = -nz * k; tz = ny * k;
        ux = a * k; uy = -nx * tz; uz = nx * ty;
    } else {
        const float a = nx * nx + ny * ny;
        const float k = 1.0f / std::sqrt(a);
        tx = -ny * k; ty = nx * k; tz = 0.0f;
        ux = -nz * ty; uy = nz * tx; uz = a * k;
    }
}

float contactVelocity(const Ball& ball, const Contact& contact, float tx, float ty, float tz) {
    // dJointCreateContact uses dContactGeom::pos as its anchor.  For an edge
    // contact this is the closest mesh point, not the point at -radius*n.
    const float rx = contact.x - ball.x, ry = contact.y - ball.y, rz = contact.z - ball.z;
    float ax, ay, az;
    cross(ball.wx, ball.wy, ball.wz, rx, ry, rz, ax, ay, az);
    return dot(ball.vx + ax, ball.vy + ay, ball.vz + az, tx, ty, tz);
}

float effectiveMass(const Ball& ball, const Contact& contact, float tx, float ty, float tz) {
    const float rx = contact.x - ball.x, ry = contact.y - ball.y, rz = contact.z - ball.z;
    float cx, cy, cz;
    cross(rx, ry, rz, tx, ty, tz, cx, cy, cz);
    return kInvMass + kInvInertia * dot(cx, cy, cz, cx, cy, cz) + kContactCfm / kStep;
}

void applyImpulse(Ball& ball, const Contact& contact, float tx, float ty, float tz, float impulse) {
    ball.vx += tx * impulse * kInvMass;
    ball.vy += ty * impulse * kInvMass;
    ball.vz += tz * impulse * kInvMass;
    const float rx = contact.x - ball.x, ry = contact.y - ball.y, rz = contact.z - ball.z;
    float ax, ay, az;
    cross(rx, ry, rz, tx * impulse, ty * impulse, tz * impulse, ax, ay, az);
    ball.wx += ax * kInvInertia;
    ball.wy += ay * kInvInertia;
    ball.wz += az * kInvInertia;
}

// The ball ray in GolfHoleBase points straight down for 50 units.  We only need
// its grass/hard hit used by postStep's small height correction, not ODE ray
// contact joints.  The test is deliberately independent of triangle winding.
bool rayFloor(const Triangle& triangle, float x, float y, float z, float& hitZ) {
    const float* a = triangle.p;
    const float abx = triangle.p[3] - a[0], aby = triangle.p[4] - a[1], abz = triangle.p[5] - a[2];
    const float acx = triangle.p[6] - a[0], acy = triangle.p[7] - a[1], acz = triangle.p[8] - a[2];
    const float determinant = abx * acy - aby * acx;
    if (std::fabs(determinant) < 1.0e-7f) return false;
    const float px = x - a[0], py = y - a[1];
    const float u = (px * acy - py * acx) / determinant;
    const float v = (abx * py - aby * px) / determinant;
    if (u < 0.0f || v < 0.0f || u + v > 1.0f) return false;
    const float planeZ = a[2] + u * abz + v * acz;
    if (planeZ > z || planeZ < z - 50.0f) return false;
    hitZ = planeZ;
    return true;
}

} // namespace

uint32_t Physics::candidates(float x, float y) {
    constexpr float reach = 1.5f;
    // Both the ball and downward ray stay inside this XY box. Leave a
    // second radius of slack at triangle edges. Keep the original order
    // even where surfaces overlap and the solver consumes 64 contacts.
    constexpr float extent = reach + 2 * kRadius;
    if (haveNearby_ && std::fabs(x - centerX_) <= reach && std::fabs(y - centerY_) <= reach)
        return nearbyCount_ <= kNearLimit ? nearbyCount_ : count_;
    centerX_ = x;
    centerY_ = y;
    haveNearby_ = true;
    nearbyCount_ = 0;
    const float x0 = x - extent, x1 = x + extent;
    const float y0 = y - extent, y1 = y + extent;
    for (uint32_t i = 0; i < count_; ++i) {
        const float* p = triangles_[i].p;
        if ((p[0] < x0 && p[3] < x0 && p[6] < x0) ||
            (p[0] > x1 && p[3] > x1 && p[6] > x1) ||
            (p[1] < y0 && p[4] < y0 && p[7] < y0) ||
            (p[1] > y1 && p[4] > y1 && p[7] > y1)) continue;
        if (nearbyCount_ == kNearLimit || i > UINT16_MAX) {
            nearbyCount_ = kNearLimit + 1;
            return count_;
        }
        nearby_[nearbyCount_++] = static_cast<uint16_t>(i);
    }
    return nearbyCount_;
}

void Physics::simulate(Ball& ball) {
    if (ball.resting) return;

    // autoCollide obtains both ray hits and sphere contacts before quickStep.
    const float startX = ball.x, startY = ball.y, startZ = ball.z;
    touchingCup_ = belowBallCup_ = touchingGrass_ = false;
    rayHit_ = false;
    rayHitGrass_ = false;
    rayOnSlick_ = false;

    Contact contacts[kMaxContacts] = {};
    int contactCount = 0;
    float strongestDampen = 0.0f;
    const uint32_t nearBall = candidates(startX, startY);
    for (uint32_t i = 0; i < nearBall && contactCount < kMaxContacts; ++i) {
        const Triangle& triangle = candidate(i);
        float qx, qy, qz;
        closest(triangle, ball.x, ball.y, ball.z, qx, qy, qz);
        float dx = ball.x - qx, dy = ball.y - qy, dz = ball.z - qz;
        const float distanceSq = dot(dx, dy, dz, dx, dy, dz);
        if (distanceSq > kRadius * kRadius) continue;
        const float distance = std::sqrt(distanceSq);
        // dCollideSTL keeps the triangle's face normal for every contact,
        // including a closest point on an edge or vertex.  It does *not* use
        // the radial point-to-sphere normal there.  That distinction is
        // material at the three-contact hard-wall corner on hole 6: ODE
        // reports three +X normals with distinct depths.
        float nx, ny, nz;
        cross(triangle.p[3] - triangle.p[0], triangle.p[4] - triangle.p[1], triangle.p[5] - triangle.p[2],
              triangle.p[6] - triangle.p[0], triangle.p[7] - triangle.p[1], triangle.p[8] - triangle.p[2],
              nx, ny, nz);
        normalize(nx, ny, nz);
        // The mesh is one-sided. At edges, project the radial overlap
        // onto the face normal used by the ODE sphere/trimesh contact.
        const float height = dot(dx, dy, dz, nx, ny, nz);
        if (height < 0.0f) continue;
        Contact& contact = contacts[contactCount++];
        contact.nx = nx; contact.ny = ny; contact.nz = nz;
        contact.x = qx; contact.y = qy; contact.z = qz;
        contact.depth = (kRadius - distance) * height / std::max(1.0e-8f, distance);
        contact.surface = triangle.surface;
        const SurfaceParams params = surfaceParams(triangle.surface);
        if (params.dampen > strongestDampen) strongestDampen = params.dampen;
    }

    // OdeSimpleSpace reports the later-created hard trimesh before the grass
    // trimeshes.  QuickStep preserves that contact-joint row order, which is
    // observable when a ball hits a wall while still touching the green.
    // GPH stores surfaces in bake order (grass first), so restore the ODE
    // ordering before building the PGS rows.
    for (int i = 1; i < contactCount; ++i) {
        Contact value = contacts[i];
        const int valueOrder = value.surface == Surface::Hard ? 0 : 1;
        int j = i;
        while (j > 0 && (contacts[j - 1].surface == Surface::Hard ? 0 : 1) > valueOrder) {
            contacts[j] = contacts[j - 1];
            --j;
        }
        contacts[j] = value;
    }

    // dWorldQuickStep first applies gravity/forces, solves its contact rows eight
    // times, then advances the body.  The recorder's swing force is represented
    // by recordRaw's one-step velocity change.
    ball.vz += kGravity * kStep;
    for (int iteration = 0; iteration < kQuickStepIterations; ++iteration) {
        for (int i = 0; i < contactCount; ++i) {
            Contact& contact = contacts[i];
            const SurfaceParams params = surfaceParams(contact.surface);
            const float normalVelocity = dot(ball.vx, ball.vy, ball.vz,
                                             contact.nx, contact.ny, contact.nz);
            float targetVelocity = kContactErp * contact.depth / kStep;
            if (normalVelocity < -params.bounceVelocity)
                targetVelocity = std::max(targetVelocity, -params.bounce * normalVelocity);
            const float mass = effectiveMass(ball, contact, contact.nx, contact.ny, contact.nz);
            float delta = kQuickStepSor * (targetVelocity - normalVelocity -
                                           contact.normalImpulse * kContactCfm / kStep) / mass;
            const float oldNormal = contact.normalImpulse;
            contact.normalImpulse = std::max(0.0f, oldNormal + delta);
            applyImpulse(ball, contact, contact.nx, contact.ny, contact.nz,
                         contact.normalImpulse - oldNormal);

            float tx, ty, tz, ux, uy, uz;
            tangentBasis(contact.nx, contact.ny, contact.nz, tx, ty, tz, ux, uy, uz);
            const float maxFriction = params.mu * contact.normalImpulse;
            const float tangentMass = effectiveMass(ball, contact, tx, ty, tz);
            const float vt1 = contactVelocity(ball, contact, tx, ty, tz);
            const float oldTangent1 = contact.tangent1Impulse;
            contact.tangent1Impulse = std::max(-maxFriction, std::min(maxFriction,
                oldTangent1 - kQuickStepSor * (vt1 + oldTangent1 * kContactCfm / kStep) / tangentMass));
            applyImpulse(ball, contact, tx, ty, tz, contact.tangent1Impulse - oldTangent1);
            const float vt2 = contactVelocity(ball, contact, ux, uy, uz);
            const float oldTangent2 = contact.tangent2Impulse;
            contact.tangent2Impulse = std::max(-maxFriction, std::min(maxFriction,
                oldTangent2 - kQuickStepSor * (vt2 + oldTangent2 * kContactCfm / kStep) / tangentMass));
            applyImpulse(ball, contact, ux, uy, uz, contact.tangent2Impulse - oldTangent2);
        }
    }
    ball.x += ball.vx * kStep;
    ball.y += ball.vy * kStep;
    ball.z += ball.vz * kStep;

    // The cup's first sphere contact determines the low-contact marker.
    // Its proximity test for slowing the ball is a separate condition.
    for (int i = 0; i < contactCount; ++i) {
        if (contacts[i].surface == Surface::Cup && !touchingCup_) {
            touchingCup_ = true;
            belowBallCup_ = contacts[i].z < ball.z - 0.05f;
        }
        if (contacts[i].surface == Surface::Grass) touchingGrass_ = true;
    }

    // GolfHoleBase.postStep pins the ball ray's grass/hard contact just above
    // the surface whenever the sphere has numerically sunk beneath it.
    float rayZ = -1.0e30f;
    for (uint32_t i = 0; i < nearBall; ++i) {
        const Triangle& triangle = candidate(i);
        float hitZ;
        if (rayFloor(triangle, startX, startY, startZ, hitZ)) {
            rayHit_ = true;
            // postStep walks every ray contact.  greenIn and onSlick are not
            // properties of just the nearest triangle: overlapping cup/grass
            // and hard/grass meshes report both contacts to ODE.
            if (triangle.surface == Surface::Grass) rayHitGrass_ = true;
            if (triangle.surface == Surface::Slick || triangle.surface == Surface::Hard)
                rayOnSlick_ = true;
            if (triangle.surface == Surface::Grass || triangle.surface == Surface::Hard)
                rayZ = std::max(rayZ, hitZ);
        }
    }
    if (rayHit_) {
        haveRay_ = true;
        missingRaySteps_ = 0;
        if (ball.z < rayZ + 0.2f) {
            ball.x = startX;
            ball.y = startY;
            ball.z = rayZ + 0.245f;
        }
    } else if (haveRay_) {
        ++missingRaySteps_;
        // GolfHoleBase lets the OOB ray miss for 270 ticks, then restores its
        // earlier recording[greenIn] checkpoint.  The recorder holds that
        // fixed-size history and consumes this signal below.
        if (missingRaySteps_ > 270) {
            outOfBoundsReset_ = true;
            missingRaySteps_ = 0;
        }
    }

    // OdeWorld.applyDampening is a per-second coefficient, applied after each
    // QuickStep.  Only the ball's current surface pair contributes here.
    if (strongestDampen > 0.0f) {
        const float factor = std::max(0.0f, 1.0f - strongestDampen * kStep);
        ball.vx *= factor; ball.vy *= factor; ball.vz *= factor;
        ball.wx *= factor; ball.wy *= factor; ball.wz *= factor;
    }
}
bool Physics::takeOutOfBoundsReset() {
    const bool reset = outOfBoundsReset_;
    outOfBoundsReset_ = false;
    return reset;
}
void step(Ball& b,float dt){if(b.resting)return;b.vz+=kGravity*dt;b.x+=b.vx*dt;b.y+=b.vy*dt;b.z+=b.vz*dt;if(b.z<=kRadius){b.z=kRadius;if(std::fabs(b.vz)>.25f)b.vz=-b.vz*.15f;else b.vz=0;b.vx*=.986f;b.vy*=.986f;if(std::fabs(b.vx)+std::fabs(b.vy)+std::fabs(b.vz)<.03f){b.vx=b.vy=b.vz=0;b.resting=true;}}}
bool inCup(const Ball&b,float x,float y,float z){float dx=b.x-x,dy=b.y-y,dz=b.z-z;return dx*dx+dy*dy+dz*dz<=.375f*.375f;}
static bool predictable(const Movie& m, uint16_t prev, uint16_t cur, uint16_t next,
                        double error, bool angular) {
    const int first = m.frameIds[prev], last = m.frameIds[next];
    if (last <= first) return false;
    const double from = double(last - m.frameIds[cur]) / double(last - first);
    const double to = 1.0 - from;
    auto near = [=](float a, float b, float c) {
        return std::fabs(a * from + c * to - b) <= error;
    };
    const Ball& a = m.frames[prev];
    const Ball& b = m.frames[cur];
    const Ball& c = m.frames[next];
    if (angular) return near(a.wx, b.wx, c.wx) && near(a.wy, b.wy, c.wy) && near(a.wz, b.wz, c.wz);
    return near(a.x, b.x, c.x) && near(a.y, b.y, c.y) && near(a.z, b.z, c.z);
}

bool Reduction::advance(Movie& m, unsigned budget) {
    if (done_ || !budget) return done_;
    if (!m.count) {
        m.spinCount = 0;
        done_ = true;
        return true;
    }
    while (budget) {
        if (!count_) {
            count_ = m.count;
            m.retained[0] = 0;
        }
        // GolfHoleBase removes elements while iterating a Python list. Each
        // removal therefore skips the next entry for this pass. Keep indices
        // so both tracks can sample the original motion before compacting it.
        while (read_ < count_ && budget) {
            --budget;
            const uint16_t cur = firstPass_ ? read_ : m.retained[read_];
            ++read_;
            if (!keepNext_ && read_ < count_ &&
                predictable(m, m.retained[write_ - 1], cur, firstPass_ ? read_ : m.retained[read_],
                            tolerance_, angular_)) {
                keepNext_ = true;
                continue;
            }
            keepNext_ = false;
            m.retained[write_++] = cur;
        }
        if (read_ < count_) return false;
        const unsigned removed = count_ - write_;
        count_ = write_;
        read_ = write_ = 1;
        firstPass_ = keepNext_ = false;
        if (removed > 5) {
            // Only the position reducer resets its tolerance after a big pass.
            if (!angular_) tolerance_ = 0.05;
            continue;
        }
        if (count_ > (angular_ ? kMaxSpinFrames : 120)) {
            tolerance_ *= 1.25;
            continue;
        }
        if (angular_) {
            m.spinCount = count_;
            for (unsigned i = 0; i < count_; ++i) {
                const unsigned j = m.retained[i];
                const Ball& b = m.frames[j];
                m.spin[i] = {b.wx, b.wy, b.wz, m.frameIds[j]};
            }
            angular_ = false;
            firstPass_ = true;
            count_ = 0;
            tolerance_ = 0.05;
            continue;
        }
        for (unsigned i = 0; i < count_; ++i) {
            const unsigned j = m.retained[i];
            m.frames[i] = m.frames[j];
            m.frameIds[i] = m.frameIds[j];
        }
        m.count = count_;
        done_ = true;
        return true;
    }
    return false;
}

Spin spinAt(const Movie& m, float frame) {
    if (m.spinCount < 2 || frame < m.spin[0].frame || frame >= m.spin[m.spinCount - 1].frame) return {};
    unsigned i = 1;
    while (i < m.spinCount && frame >= m.spin[i].frame) ++i;
    if (i == m.spinCount) return {};
    const Spin& a = m.spin[i - 1];
    const Spin& b = m.spin[i];
    const float t = (frame - a.frame) / (b.frame - a.frame);
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.frame};
}

void reduceMovie(Movie& movie) {
    Reduction reduction;
    while (!reduction.advance(movie, kMaxMovieFrames)) {}
}

void Recording::start(Movie& m, Physics& p, const Ball& initial, float power, float x, float y,
                      float cupX, float cupY, float cupZ) {
    *this = Recording{};
    done_ = false;
    cupX_ = cupX;
    cupY_ = cupY;
    cupZ_ = cupZ;
    // Only the prefix below count is valid. Each recorded sample writes
    // the ball and frame ID together, including after a rewind.
    m.count = m.spinCount = m.ballInFrame = m.touchedFrame = m.firstTouchedFrame = 0;
    Ball& b = ball_;
    b = initial;
    b.resting = false;
    b.vx = b.vy = b.vz = 0.0f;
    b.wx = b.wy = b.wz = 0.0f;
    // trackRecordBodyFlight first settles a stationary sphere, then adds
    // a horizontal force for one step. Preserve gravity and contact velocity.
    p.beginShot();
    p.simulate(b);
    b.vx += x * power / 3.0f;
    b.vy += y * power / 3.0f;
}

bool Recording::advance(Movie& m, Physics& p, unsigned steps) {
    Ball& b = ball_;
    // Charge each sample attempt, including work discarded by OOB recovery.
    // The raw count is also the next frame ID, even after a rewind.
    while (!done_ && steps) {
        --steps;
        const uint16_t frame = m.count;
        m.frames[m.count] = b;
        m.frameIds[m.count++] = frame;
        if (b.resting || m.count == kMaxMovieFrames) {
            done_ = true;
            break;
        }
        // GolfHoleBase.record, not ODE auto-disable (which stock explicitly
        // turns off), decides that a stationary grass ball is done.
        if (frame > 50 && frame % 13 == 0) {
            const Ball& past5 = m.frames[m.count - 12];
            const Ball& past10 = m.frames[m.count - 35];
            const float d5x = b.x - past5.x, d5y = b.y - past5.y, d5z = b.z - past5.z;
            const float d10x = b.x - past10.x, d10y = b.y - past10.y, d10z = b.z - past10.z;
            if (d5x*d5x + d5y*d5y + d5z*d5z < kRestMotionSq &&
                d10x*d10x + d10y*d10y + d10z*d10z < kRestMotionSq &&
                p.rayHit() && !p.rayOnSlick()) {
                // Stock slices to lastFrameEnabled, excluding the sample
                // on which record() first disabled the ball.
                --m.count;
                done_ = true;
                break;
            }
        }
        p.simulate(b);
        if (p.touchingCup()) {
            m.touchedFrame = m.count;
            if (m.firstTouchedFrame < lastGrass_) m.firstTouchedFrame = m.count;
        }
        if (p.belowBallCup() && !m.ballInFrame) m.ballInFrame = m.count;
        if (p.touchingCup() && !didHoleBreak_ && inCup(b, cupX_, cupY_, cupZ_)) {
            b.vx *= 0.5f; b.vy *= 0.5f; b.vz *= 0.5f;
            b.wx *= 0.5f; b.wy *= 0.5f; b.wz *= 0.5f;
            didHoleBreak_ = true;
            continue;
        }
        if (p.touchingGrass()) {
            m.ballInFrame = 0;
            lastGrass_ = m.count;
        }
        if (p.rayHit()) ++inCount_;
        else inCount_ = 0;
        if (ballRocket_ && inCount_ > 1) {
            --ballRocket_;
            b.vx *= 2.0f;
            b.vy *= 2.0f;
            b.vz *= 2.0f;
        }
        if (p.rayHitGrass()) {
            // postStep sees self.frame after record() advanced it.  m.count is
            // therefore the exact slot that the following record will occupy.
            greenIn_ = int(m.count);
            haveGreenIn_ = true;
            lastGrassVelocity_ = b;
        }
        if (p.takeOutOfBoundsReset() && haveGreenIn_) {
            if (greenIn_ > 2) greenIn_ -= 2;
            if (greenIn_ > resetAt_) greenIn_ = resetAt_ - 10;
            if (resetCount_ > 3) greenIn_ = 0;
            if (greenIn_ < 0) greenIn_ = 0;
            ++resetCount_;
            b = m.frames[uint16_t(greenIn_)];
            b.z += 0.27f;
            b.wx = b.wy = b.wz = 0.0f;
            if (resetCount_ < 3) {
                b.vx = 0.5f * lastGrassVelocity_.vx;
                b.vy = 0.5f * lastGrassVelocity_.vy;
                b.vz = 0.5f * lastGrassVelocity_.vz;
                ++ballRocket_;
            } else {
                b.vx = b.vy = b.vz = 0.0f;
                b.resting = true;
            }
            // GolfHoleBase slices both recordings and resets self.frame here.
            m.count = uint16_t(greenIn_);
            if (m.firstTouchedFrame > m.count) m.firstTouchedFrame = 0;
            if (lastGrass_ > m.count) lastGrass_ = 0;
            resetAt_ = greenIn_;
        }
    }
    return done_;
}

void recordRaw(Movie& m, Physics& p, const Ball& start, float power, float x, float y,
               float cupX, float cupY, float cupZ) {
    Recording recording;
    recording.start(m, p, start, power, x, y, cupX, cupY, cupZ);
    while (!recording.advance(m, p, kMaxMovieFrames)) {}
}

void recordSwing(Movie&m,Physics&p,const Ball&start,float power,float x,float y,float cupX,float cupY,float cupZ){recordRaw(m,p,start,power,x,y,cupX,cupY,cupZ);reduceMovie(m);}
} // namespace tt::golf
