#include "core/gpu_sync.h"
#include "world/golf.h"
#include "game/golf_layouts.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "net/net_platform.h"

namespace tt::world {

void GolfSession::shutdown() {
    // A network event may replace resources before this frame's GPU fence.
    if (hole_.loaded() || kart_.loaded() || ballModel_.loaded()) ::tt::gpu::fenceForZoneLoad();
    assetBatch_.clear();
    hole_.unload();
    ballModel_.unload();
    kart_.unload();
    active_ = false;
    courseId_ = aimStart_ = missed_ = 0;
    if (physicsTicket_) AssetLoader::cancel(physicsTicket_);
    physicsTicket_ = 0;
    physics_.clear();
    movie_.reset();
    leaving_ = physicsReady_ = processing_ = false;
    returnPending_ = 0;
    // begin() reuses this session, including after an early exit during a swing.
    sentJoined_ = sentCourseReady_ = sentRewardDone_ = false;
    sentHoleReady_ = sentTee_ = swung_ = false;
    holeId_ = recordedSeq_ = playedSeq_ = retryMs_ = 0;
    waitingMovie_ = canSwing_ = false;
}

void GolfSession::begin(net::Client&, uint32_t zone, int8_t courseId, uint32_t nowMs) {
    shutdown();
    active_ = true;
    zone_ = zone;
    startedMs_ = nowMs;
    snprintf(title_, sizeof(title_), "Chip 'n Dale MiniGolf");
    snprintf(lines_[0], sizeof(lines_[0]), "Course %d  |  A: swing", int(courseId));
    snprintf(lines_[1], sizeof(lines_[1]), "Circle pad: aim / power");
    snprintf(lines_[2], sizeof(lines_[2]), "B: leave course");
    TT_LOG("golf: zone %u course %d", unsigned(zone), int(courseId));
}

void GolfSession::loadHole(int holeId) {
    char path[128];
    // bake_golf / bake_golf_physics: each HoleInfo entry has its own terrain and physics bake
    // with only its blockers.
    snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/golf/hole_%d.ttm", holeId);
    assetBatch_.loadOrRetry(hole_, path);
    if (!ballModel_.loaded()) assetBatch_.loadOrRetry(ballModel_, "sdmc:/3ds/toontown3ds/data/level/props/golf_ball.ttm");
    if (physicsTicket_) AssetLoader::cancel(physicsTicket_);
    physics_.clear();
    snprintf(physicsPath_, sizeof(physicsPath_), "sdmc:/3ds/toontown3ds/data/golf/hole_%d.gph", holeId);
    if (!movie_) movie_.reset(new (std::nothrow) golf::Movie);
    physicsTicket_ = AssetLoader::requestRead(physicsPath_);
    physicsReady_ = !physicsTicket_ && physics_.load(physicsPath_);
    ballX_ = ballY_ = aim_ = 0;
    ballZ_ = .25f;
    power_ = 50;
    swung_ = false;
    if (const auto* layout = golf::layout(holeId)) {
        ballX_ = layout->x;
        ballY_ = layout->y;
        ballZ_ = layout->z;
        aim_ = atan2f(layout->cupX - ballX_, layout->cupY - ballY_) * (180.0f / 3.14159265f);
    }
    TT_LOG("golf: loading hole %d", holeId);
}

void GolfSession::setText() {
    if (canSwing_) snprintf(lines_[0], sizeof(lines_[0]), "%s  %us", missed_ ? "Swing to stay!" : "Your turn!  A: swing", seconds_);
    else snprintf(lines_[0], sizeof(lines_[0]), "%s", leaving_ ? "Leaving the course..." :
             (waitingMovie_ || swung_ || processing_) ? "Watching the shot" : "Waiting for your turn");
    snprintf(lines_[1], sizeof(lines_[1]), "Aim %3.0f  Power %2.1f", aim_, power_);
    snprintf(lines_[2], sizeof(lines_[2]), "B: exit to Acorn Acres");
}

void GolfSession::ready(net::Client& client) {
    if (leaving_ || returnPending_ || !courseId_ || !client.golfCourse()) return;
    if (!sentJoined_) sentJoined_ = client.sendGolfJoined();
    if (sentJoined_ && !sentCourseReady_) sentCourseReady_ = client.sendGolfReadyCourse();
    if (!sentCourseReady_ || sentHoleReady_ || !holeId_ || assetBatch_.pending(&hole_)) return;
    if (physicsTicket_) {
        if (AssetLoader::poll(physicsTicket_) == LoadStatus::Pending) return;
        AssetLoader::FileBytes data;
        if (AssetLoader::takeRead(physicsTicket_, data)) {
            physicsReady_ = physics_.loadBytes(data.data.get(), data.size);
        } else {
            AssetLoader::cancel(physicsTicket_);
            // A legacy layout may exceed the worker's small file limit.
            physicsReady_ = physics_.load(physicsPath_);
        }
        physicsTicket_ = 0;
    }
    const auto* h = client.golfHole();
    if (!h || h->doId != holeId_) return;
    if (!physicsReady_) TT_LOG("golf: missing physics %s", physicsPath_);
    if (!physicsReady_ || !hole_.loaded() || !movie_ || !golf::layout(h->holeId)) {
        TT_LOG("golf: course data unavailable, leaving");
        leaving_ = client.sendGolfExitCourse();
        return;
    }
    sentHoleReady_ = client.sendGolfReadyHole();
    TT_LOG("golf: hole ready=%d", int(sentHoleReady_));
}

void GolfSession::handleEvent(const net::Event& ev, net::Client& client, uint32_t nowMs) {
    if (ev.type == net::EventType::GolfKartUp || ev.type == net::EventType::GolfKartState) {
        if (!kart_.loaded())
            assetBatch_.loadOrRetry(kart_, "sdmc:/3ds/toontown3ds/data/golf/golf_cart3.ttm");
        return;
    }
    if (ev.type == net::EventType::GolfZone && !active_) {
        begin(client, ev.doId, client.golfKart() ? client.golfKart()->courseId : -1, nowMs);
        client.changeZone(ev.doId);
        TT_LOG("golf: change zone %u", unsigned(ev.doId));
        return;
    }
    if (!active_) return;
    if (ev.type == net::EventType::GolfCourseUp) {
        courseId_ = ev.doId;
        ready(client);
        TT_LOG("golf: course handshake joined=%d ready=%d", int(sentJoined_), int(sentCourseReady_));
    } else if (ev.type == net::EventType::GolfHoleUp) {
        // Even a repeated hole has a fresh tee choice and can record cycle zero.
        const net::GolfHole* h = client.golfHole();
        if (!h || h->doId != ev.doId) return;
        sentTee_ = waitingMovie_ = canSwing_ = false;
        recordedSeq_ = playedSeq_ = retryMs_ = 0;
        holeId_ = h->doId;
        loadHole(h->holeId);
        sentHoleReady_ = processing_ = false;
        preparingSeq_ = 0;
        ready(client);
        setText();
    } else if (ev.type == net::EventType::GolfCourseExit) {
        if (ev.doId == courseId_) {
            returnPending_ = returnZone_;
            TT_LOG("golf: exit received");
        }
    } else if (ev.type == net::EventType::GolfCourseState && client.golfCourse() &&
               (client.golfCourse()->exiting || client.golfCourse()->reward)) {
        if (client.golfCourse()->reward && !sentRewardDone_) {
            sentRewardDone_ = client.sendGolfDoneReward();
            TT_LOG("golf: reward done=%d", int(sentRewardDone_));
        }
        if (client.golfCourse()->exiting) {
            returnPending_ = returnZone_;
            TT_LOG("golf: exit received");
        }
    }
}

void GolfSession::acceptShot(net::Client& client, const net::GolfHole& h, uint32_t nowMs) {
    if (!sentHoleReady_ || leaving_ || returnPending_) return;
    const auto me = client.avatarId();
    if (h.choosingTee && h.currentGolfer == static_cast<int>(me) && !sentTee_) {
        sentTee_ = client.sendGolfTee(0);
        TT_LOG("golf: tee selected=%d", int(sentTee_));
    }
    if (!h.recordPending) {
        retryMs_ = 0;
        processing_ = false;
    }
    if (h.recordPending && h.recordSeq != recordedSeq_) {
        // DistributedGolfHoleAI sends assignRecordSwing only to the chosen
        // recorder. The avatar in it is the golfer, who can be a peer.
        if (retryMs_ && int32_t(nowMs - retryMs_) < 0) return;
        const auto* layout = golf::layout(h.holeId);
        if (!layout || !h.recordAvatar) return;
        auto& movie = *movie_;
        if (preparingSeq_ != h.recordSeq) {
            preparingSeq_ = h.recordSeq;
            processing_ = true;
            originX_ = ballX_; originY_ = ballY_; originZ_ = ballZ_;
            golf::Ball start;
            start.x = h.ballX;
            start.y = h.ballY;
            start.z = h.ballZ;
            reduction_ = {};
            recording_.start(movie, physics_, start, static_cast<float>(h.recordPower), h.recordDirX,
                             h.recordDirY, layout->cupX, layout->cupY, layout->cupZ);
        }
        if (processing_) {
            // Keep the 90 Hz simulation independent of the display rate.
            // Never redo a finished shot when the transport is full.
            const uint32_t startMs = net::plat::nowMs();
            do {
                if (recording_.advance(movie, physics_, 8) && reduction_.advance(movie, 64)) {
                    processing_ = false;
                    break;
                }
            } while (net::plat::nowMs() - startMs < 2);
            if (processing_) return;
        }
        if (!client.sendGolfMovie(h.recordCycleMs, h.recordAvatar, movie)) {
            retryMs_ = nowMs + 250;
            return;
        }
        retryMs_ = 0;
        recordedSeq_ = h.recordSeq;
        // The server echoes the movie to everyone except its recorder.
        if (h.recordAvatar == me && movie.count) {
            const auto& end = movie.frames[movie.count > 1 ? movie.count - 2 : 0];
            ballX_ = end.x;
            ballY_ = end.y;
            ballZ_ = end.z;
        }
    } else if (h.swingSeq != playedSeq_) {
        playedSeq_ = h.swingSeq;
        originX_ = ballX_; originY_ = ballY_; originZ_ = ballZ_;
        movie_->count = h.pathCount;
        movie_->spinCount = h.spinCount;
        for (unsigned i = 0; i < h.spinCount; ++i) {
            const auto& v = h.spin[i];
            movie_->spin[i] = {v.x, v.y, v.z, v.frame};
        }
        movie_->ballInFrame = h.ballInFrame;
        movie_->touchedFrame = h.touchedFrame;
        movie_->firstTouchedFrame = h.firstTouchedFrame;
        for (unsigned i = 0; i < h.pathCount; ++i) {
            const auto& sample = h.path[i];
            movie_->frameIds[i] = sample.frame;
            auto& b = movie_->frames[i];
            b.x = sample.x; b.y = sample.y; b.z = sample.z;
        }
        if (h.movieAvatar == me) {
            ballX_ = h.ballX;
            ballY_ = h.ballY;
            ballZ_ = h.ballZ;
        }
    } else {
        return;
    }
    // Every participant belongs to the playback barrier, even spectators.
    waitingMovie_ = true;
    swung_ = false;
    swingMs_ = nowMs;
    const unsigned end = movie_->count ? movie_->frameIds[movie_->count - 1] : 0;
    playbackMs_ = std::max(1200u, (std::min(end, 2100u) * 1000 + 89) / 90);
    rotation_ = Quat_Identity();
    spinStep_ = 0;
    playback(0);
}

void GolfSession::playback(uint32_t elapsed) {
    if (!movie_->count) return;
    const auto& m = *movie_;
    const float frame = elapsed * 0.09f;
    // Advance once per 90 Hz physics step, before drawing either eye. Bound
    // catch-up after suspend and leave scoring entirely on the position path.
    const unsigned step = std::min(unsigned(frame), unsigned(m.frameIds[m.count - 1]));
    if (step > spinStep_ + 9) spinStep_ = step - 9;
    while (spinStep_ < step) {
        const auto v = golf::spinAt(m, spinStep_++ + 0.5f);
        const float speed = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
        if (speed > 0.0001f && std::isfinite(speed)) {
            const auto axis = FVec3_New(v.x / speed, v.y / speed, v.z / speed);
            rotation_ = Quat_Normalize(Quat_Rotate(rotation_, axis, speed / 90.0f, false));
        }
    }
    unsigned i = 0;
    while (i + 1 < m.count && m.frameIds[i + 1] <= frame) ++i;
    view_ = m.frames[i];
    if (i + 1 == m.count || m.frameIds[i + 1] <= m.frameIds[i]) return;
    const float w = std::max(0.0f, frame - m.frameIds[i]) / (m.frameIds[i + 1] - m.frameIds[i]);
    view_.x += (m.frames[i + 1].x - view_.x) * w;
    view_.y += (m.frames[i + 1].y - view_.y) * w;
    view_.z += (m.frames[i + 1].z - view_.z) * w;
}

void GolfSession::update(net::Client& client, const circlePosition& pad, uint32_t keysDown, float dt, uint32_t nowMs) {
    if (!active_ || leaving_ || returnPending_) return;
    if (!sentCourseReady_ || !sentHoleReady_) ready(client);
    const auto* h = client.golfHole();
    if (h && (h->doId != holeId_ || !sentHoleReady_)) h = nullptr;
    // Several hole fields can arrive together. Consume the latest snapshot
    // once per update so event dispatch cannot spend a second physics slice.
    if (h) acceptShot(client, *h, nowMs);
    const bool turn = h && h->turnOpen && h->currentGolfer == static_cast<int>(client.avatarId()) &&
                      !swung_ && !waitingMovie_ && !processing_;
    if (turn && !canSwing_) aimStart_ = nowMs;
    canSwing_ = turn;
    const uint32_t elapsed = std::min<uint32_t>(60000, nowMs - aimStart_);
    if (canSwing_) {
        seconds_ = 60 - elapsed / 1000;
        aim_ += static_cast<float>(pad.dx) * dt * 0.08f;
        power_ = std::clamp(power_ + static_cast<float>(pad.dy) * dt * 0.01f, 1.0f, 100.0f);
    }
    const bool timeout = canSwing_ && elapsed == 60000 && !(keysDown & KEY_A);
    if ((keysDown & KEY_B) || (timeout && missed_)) {
        leaving_ = client.sendGolfExitCourse();
        if (leaving_) canSwing_ = false;
        TT_LOG("golf: exit requested");
    } else if (canSwing_ && ((keysDown & KEY_A) || timeout)) {
        const float a = aim_ * 3.14159265f / 180.0f;
        const float dx = sinf(a), dy = cosf(a);
        swung_ = client.sendGolfSwing(nowMs - startedMs_, static_cast<int32_t>(power_), ballX_, ballY_,
                                      ballZ_, dx, dy, uint16_t(elapsed / 10));
        if (swung_) {
            canSwing_ = false;
            missed_ = timeout ? missed_ + 1 : 0;
        }
        TT_LOG("golf: swing requested=%d", int(swung_));
    }
    if (waitingMovie_) playback(nowMs - swingMs_);
    if (h && waitingMovie_ && nowMs - swingMs_ >= playbackMs_ && client.sendGolfTurnDone()) {
        waitingMovie_ = false;
        TT_LOG("golf: playback acknowledged");
    }
    setText();
}

void GolfSession::draw(render::Renderer& renderer) {
    if (!active_ || !hole_.loaded()) return;
    C3D_Mtx m;
    Mtx_Identity(&m);
    renderer.drawModel(hole_, m);
    if (!ballModel_.loaded()) return;
    const float* lo = ballModel_.boundsMin();
    const float* hi = ballModel_.boundsMax();
    const float diameter = std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2]));
    if (diameter <= 0) return;
    const float scale = 0.5f / diameter;
    if (waitingMovie_) Mtx_FromQuat(&m, rotation_);
    Mtx_Translate(&m, waitingMovie_ ? view_.x : ballX_, waitingMovie_ ? view_.y : ballY_,
                  waitingMovie_ ? view_.z : ballZ_, false);
    Mtx_Scale(&m, scale, scale, scale);
    Mtx_Translate(&m, -0.5f * (lo[0] + hi[0]), -0.5f * (lo[1] + hi[1]), -0.5f * (lo[2] + hi[2]), true);
    renderer.drawModel(ballModel_, m);
}

namespace {

// DistributedGolfKart.setColor: main_body takes the colour; cart_base a colour scale with the
// same hue at a third of the saturation (its hand-rolled HSV round trip, quirks kept).
void kartTints(const net::GolfKart& k, render::Tints* t) {
    t->setAll(1, 1, 1);
    const float red = k.color[0] / 255.0f, green = k.color[1] / 255.0f, blue = k.color[2] / 255.0f;
    t->rgba[1][0] = red; t->rgba[1][1] = green; t->rgba[1][2] = blue;
    float h = 0, s = 0, v = 0;
    if (red >= green && red > blue) {
        s = (red - blue) / red; v = red;
        h = green > blue ? (green - blue) / (red - blue) : (green - blue) / (red - green);
    } else if (green >= blue) {
        if (green <= 0.0f) return; // black: Python divides by zero here; keep white
        s = (green - blue) / green; v = green;
        h = red > blue ? 2 + (blue - red) / (green - blue) : 2 + (blue - red) / (green - red);
    } else {
        s = red > green ? (blue - green) / blue : (blue - red) / blue;
        h = red > green ? 4 + (red - green) / (blue - green) : 4 + (red - green) / (blue - red);
        v = blue;
    }
    if (!std::isfinite(h)) return;
    if (h < 0) h = (h * 60 + 360) / 60;
    s /= 3;
    float r = v, g = v, b = v;
    if (s != 0) {
        const int i = static_cast<int>(h);
        const float f = h - i, p = v * (1 - s), q = v * (1 - s * f), u = v * (1 - s * (1 - f));
        switch (i) {
        case 0: r = v; g = u; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = u; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = u; g = p; b = v; break;
        case 5: r = v; g = p; b = q; break;
        default: break; // Python leaves the input colour for other sectors
        }
    }
    t->rgba[2][0] = r; t->rgba[2][1] = g; t->rgba[2][2] = b;
}

// The kart's place on its parking spot: 'entering' rises from 10 below over 5 s, 'leaving'
// drives 45 units along heading - 90 over 5 s and stays there (trolleyEnter/ExitTrack).
void kartPos(const net::GolfKart& k, uint32_t nowMs, float* x, float* y, float* z) {
    *x = k.x; *y = k.y; *z = k.z;
    const float t = std::min(1.0f, static_cast<float>(nowMs - k.stateMs) / 5000.0f);
    if (!strcmp(k.state, "entering")) {
        *z = k.z - 10.0f * (1.0f - t);
    } else if (!strcmp(k.state, "leaving")) {
        const float a = (k.h - 90.0f) * 3.14159265f / 180.0f;
        *x += cosf(a) * 45.0f * t;
        *y += sinf(a) * 45.0f * t;
    }
}

} // namespace

void GolfSession::drawKart(render::Renderer& renderer, const net::Client& client) {
    if (!kart_.loaded()) return;
    const uint32_t nowMs = net::plat::nowMs();
    for (int i = 0; i < net::kMaxGolfKarts; ++i) {
        const net::GolfKart* k = client.golfKartAt(i);
        if (!k) continue;
        float x, y, z;
        kartPos(*k, nowMs, &x, &y, &z);
        C3D_Mtx m;
        Mtx_Identity(&m);
        Mtx_Translate(&m, x, y, z, true);
        Mtx_RotateZ(&m, k->h * 3.14159265f / 180.0f, true);
        render::Tints tints;
        kartTints(*k, &tints);
        renderer.drawModel(kart_, m, &tints);
    }
}

void GolfSession::camera(C3D_FVec* eye, C3D_FVec* target) const {
    const float a = aim_ * 3.14159265f / 180.0f;
    const float dx = sinf(a), dy = cosf(a);
    const float x = waitingMovie_ ? view_.x : ballX_;
    const float y = waitingMovie_ ? view_.y : ballY_;
    const float z = waitingMovie_ ? view_.z : ballZ_;
    *eye = FVec3_New(x - dx * 14, y - dy * 14, z + 9);
    *target = FVec3_New(x + dx * 11, y + dy * 11, z);
}

void GolfSession::toonPose(float* x, float* y, float* z, float* h) const {
    // Stand beside the ball and stay at the tee while the camera follows it.
    const float a = aim_ * 3.14159265f / 180.0f;
    *x = (waitingMovie_ ? originX_ : ballX_) - cosf(a) * 2.0f;
    *y = (waitingMovie_ ? originY_ : ballY_) + sinf(a) * 2.0f;
    *z = (waitingMovie_ ? originZ_ : ballZ_) - 0.25f;
    *h = -aim_;
}

uint32_t GolfSession::popReturn() {
    uint32_t r = returnPending_;
    returnPending_ = 0;
    return r;
}

} // namespace tt::world
