// Drive real RemoteToons events and record the clip and heading sent to draw.
#include "world/remote_toons.h"
#include "net/net_platform.h"
#include "ui/speedchat_data.h"
#include "world/suits.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

static tt::net::RemoteToon peer;
static int tags, chats;
static tt::world::ToonLod requestedLod;
static tt::world::ToonDna requestedDna;
static bool heard[tt::net::kMaxRemoteToons];
static bool named[tt::net::kMaxRemoteToons];
namespace tt::net {
const RemoteToon* Client::findToon(uint32_t id) const { return id==peer.doId ? &peer : nullptr; }
uint8_t Client::badgePlatformFor(uint32_t id) const { return id % 5 + 1; }
uint32_t plat::nowMs() { return 1000; }
}
namespace tt::sc {
const char* phraseText(uint16_t) { return ""; }
}
namespace tt::ui {
void Balloons::begin() { numSpeakers_ = 0; }
void Balloons::addSpeaker(float,float,const char* name,const char* phrase,float age,float,u32,bool,u8 badge) {
    if (full()) return;
    ++numSpeakers_;
    if (!std::strcmp(name,"Local")) return;
    int i;
    assert(std::sscanf(name, "R%d", &i) == 1 && i >= 0 && i < net::kMaxRemoteToons);
    assert(badge == (100+i)%5+1);
    if (showingSpeech(phrase,age)) { ++chats; heard[i] = true; }
    else { ++tags; named[i] = true; }
}
}
namespace tt::render {
Model::~Model() = default;
Anim::~Anim() = default;
}
namespace tt::world {
const char* disguiseCode(int,const uint8_t[4],const uint32_t[4],bool*) { return nullptr; }
bool ToonLook::ready() const { return valid(); }
bool ToonCache::acquire(const ToonDna& dna, ToonLod lod, ToonLook*) {
    requestedLod = lod;
    requestedDna = dna;
    return true;
}
void ToonCache::release(ToonLook*) {}
void ToonAvatar::play(ToonAnim a,float r) { anim_=a; rate_=r; }
void ToonAvatar::playAction(ToonAnim a,ClipMode,float r,float,float,bool,float) { play(a,r); }
void ToonAvatar::update(float) {}
void ToonAvatar::cancel() { play(kAnimNeutral,1); }
bool ToonAvatar::playEmote(int,float) { return false; }
void ToonAvatar::draw(render::Renderer&,const C3D_Mtx&,const render::Tints*) const {}
}

int main() {
    using namespace tt::world;
    using tt::net::EventType;
    static tt::net::Client net;
    RemoteToons actors;
    tt::render::Renderer renderer;
    constexpr float dt=1.f/30;
    auto event=[&](EventType e) { actors.handleEvent({e,peer.doId},net); };
    auto spawn=[&](u32 id) {
        peer={};
        peer.doId=id;
        peer.parentToken=tt::net::kParentRender;
        std::strcpy(peer.animState,"run");
        peer.animRate=1;
        event(EventType::Spawn);
        assert(actors.count()==1);
    };
    auto near=[](float a,float b) { return std::fabs(a-b)<.001f; };
    auto checkPose=[&](float x,float y,float z,float h) {
        float pos[4*RemoteToons::kMax];
        const auto visible=actors.selectVisible(x,y);
        assert(actors.shadowPositions(pos,visible)==1);
        assert(near(pos[0],x) && near(pos[1],y) && near(pos[2],z));
        actors.draw(renderer,visible);
        assert(near(submittedHeading,h*3.14159265f/180));
    };
    auto anim=[&]() { return actors.avatar(peer.doId)->anim(); };

    {
        static ToonCache cache;
        actors.init(&cache);
        spawn(1);
        assert(requestedLod == ToonLod::High && requestedDna.head == 0);
        peer.hasDna = true;
        ToonDna dna;
        dna.head = 12;
        makeNetString(dna, peer.dna);
        event(EventType::Dna);
        assert(requestedDna.head == 12);
        peer.dna[1] = 255;
        event(EventType::Dna);
        auto checkLod = [&](float distance, ToonLod expected) {
            actors.selectVisible(distance, 0);
            actors.update(dt);
            assert(requestedLod == expected && requestedDna.head == 12);
        };
        checkLod(120, ToonLod::High);
        checkLod(121, ToonLod::Low);
        checkLod(100, ToonLod::Low);
        checkLod(99, ToonLod::High);
        actors.clear();
        actors.init(nullptr);
    }
    spawn(1);
    peer.y=4;
    event(EventType::Pose);
    actors.update(dt);
    checkPose(0,4*(1-std::exp(-dt/.1f)),0,0);
    assert(anim()==kAnimWalk);
    // A reset can arrive a frame before the new coordinates. Stop following
    // the old target, snap exactly once, then resume the normal 5 Hz smoothing.
    event(EventType::ClearSmoothing);
    actors.update(dt);
    checkPose(0,4*(1-std::exp(-dt/.1f)),0,0);
    assert(anim()==kAnimNeutral);
    peer.y=8;
    peer.h=359;
    event(EventType::Pose);
    actors.update(dt);
    checkPose(0,8,0,-1);
    assert(anim()==kAnimNeutral);
    peer.h=1;
    peer.y=12;
    event(EventType::Pose);
    actors.update(dt);
    const float k=1-std::exp(-dt/.1f);
    checkPose(0,8+4*k,0,-1+2*k);
    assert(anim()==kAnimWalk);
    for (int i=0;i<75;++i) actors.update(dt);
    assert(anim()==kAnimNeutral);
    // Large moves still snap without an explicit reset.
    peer.h=0;
    peer.y=150;
    event(EventType::Pose);
    actors.update(dt);
    assert(anim()==kAnimNeutral);
    checkPose(0,150,0,0);
    peer.x=80;
    peer.h=90;
    event(EventType::Pose);
    actors.update(dt);
    checkPose(80,150,0,90);
    assert(anim()==kAnimNeutral);
    peer.tunnelH=90;
    peer.tunnelX=100;
    peer.tunnelY=-30;
    peer.tunnelZ=10;
    peer.tunnelEndX=2;
    event(EventType::TunnelIn);
    actors.update(1.8f);
    assert(!actors.selectVisible(0,0).project[0]);
    actors.draw(renderer,0,0);
    assert(near(submittedHeading,22.5f*3.14159265f/180));
    actors.update(1.25f);
    checkPose(101,-28,10.025f,90);
    actors.update(.31f);
    checkPose(95,-28,10.025f,90);
    actors.update(dt);
    checkPose(95,-28,10.025f,90);
    assert(anim()==kAnimNeutral);
    // A newer sample received during arrival wins when the movie releases
    // the pose, including when its reset was received in the same pump.
    event(EventType::TunnelIn);
    event(EventType::ClearSmoothing);
    peer.x=99; peer.y=-30; peer.z=10; peer.h=5;
    event(EventType::Pose);
    actors.update(3.36f);
    checkPose(95,-28,10.025f,90);
    actors.update(dt);
    checkPose(99,-30,10,5);
    assert(anim()==kAnimNeutral);

    peer.tunnelStartX=9;
    peer.tunnelStartY=-6;
    event(EventType::TunnelOut);
    actors.update(2.2f);
    const float pivot=23/std::sqrt(2.f);
    checkPose(106+pivot,-44-pivot,10.025f,135);
    actors.update(dt);
    checkPose(106+pivot,-44-pivot,10.025f,135);

    // Depart while the movie still owns the pose. The next player may
    // immediately reuse this slot, including after a lost connection.
    for (auto exit : {EventType::Despawn,EventType::LeftZone}) {
        event(EventType::TunnelOut);
        actors.update(dt);
        event(exit);
        assert(actors.count()==0);
        spawn(peer.doId+1);
        actors.update(dt);
        checkPose(0,0,0,0);
        assert(anim()==kAnimNeutral);
    }
    // A reset cannot displace a battle movie or a minigame-owned position.
    actors.setBattlePose(peer.doId,4,5,0,0,kAnimThrow,false,0);
    peer.x=9;
    event(EventType::ClearSmoothing);
    event(EventType::Pose);
    actors.update(dt);
    checkPose(4,5,0,0);
    assert(anim()==kAnimThrow);
    actors.clearBattlePoses();
    actors.update(dt);
    checkPose(9,0,0,0);
    actors.placeExternal(peer.doId,9,4,0,0);
    peer.x=20;
    event(EventType::ClearSmoothing);
    event(EventType::Pose);
    actors.update(dt);
    checkPose(9,4*k,0,0);
    // Irregular delivery, including two updates before the same draw, must
    // keep the latest target and let the gait settle when broadcasts cease.
    event(EventType::LeftZone);
    // A full crowd still casts only the eight shadows belonging to drawn
    // bodies. Map markers and network slots are not limited by this cap.
    actors.clear();
    for (int i=0;i<tt::net::kMaxRemoteToons;++i) {
        peer={};
        peer.doId=100+i;
        std::snprintf(peer.name, sizeof(peer.name), "R%d", i);
        peer.parentToken=tt::net::kParentRender;
        peer.x=float(tt::net::kMaxRemoteToons-i);
        event(EventType::Spawn);
    }
    actors.update(dt);
    const auto nearest=actors.selectVisible(0,0);
    float shadows[4*RemoteToons::kMax];
    assert(actors.shadowPositions(shadows,nearest)==RemoteToons::kMax);
    for (int i=0;i<RemoteToons::kMax;++i) {
        assert(near(shadows[4*i],float(i+1)));
        assert(nearest.project[i]);
    }
    float markers[2*tt::net::kMaxRemoteToons];
    assert(actors.mapPositions(markers,tt::net::kMaxRemoteToons)==tt::net::kMaxRemoteToons);
    // Project the whole crowd into view. A change in the visible set
    // must update the tags immediately without silencing other players.
    tt::ui::Balloons labels{};
    C3D_Mtx flat{};
    flat.r[3].w=1;
    auto collect=[&](int expectedChats) {
        labels.begin();
        tags=chats=0;
        std::memset(named,0,sizeof(named));
        actors.addBalloons(labels,flat,flat,net);
        assert(tags==RemoteToons::kMax && chats==expectedChats);
    };
    collect(0);
    assert(!named[0] && named[tt::net::kMaxRemoteToons-1]);
    actors.say(100,"Hello");
    collect(1);
    actors.update(tt::ui::Balloons::kHoldSec+.2f);
    collect(1);
    actors.update(tt::ui::Balloons::kFadeSec);
    collect(0);
    actors.selectVisible(float(tt::net::kMaxRemoteToons),0);
    collect(0);
    assert(named[0] && !named[tt::net::kMaxRemoteToons-1]);
    assert(actors.mapPositions(markers,tt::net::kMaxRemoteToons)==tt::net::kMaxRemoteToons);
    auto capacity = [&](int speakers) {
        for (float eye : {48.f, 0.f}) {
            actors.selectVisible(eye,0);
            labels.begin();
            labels.addSpeaker(0,0,"Local",nullptr,0);
            tags=chats=0;
            std::memset(heard,0,sizeof(heard));
            actors.addBalloons(labels,flat,flat,net);
            assert(labels.full() && chats==speakers && tags==31-speakers);
            for (int i=0;i<tt::net::kMaxRemoteToons;++i)
                assert(heard[i] == (i>=8 && i<8+speakers));
        }
    };
    for (int i=8;i<33;++i) actors.say(100+i,"Hello");
    capacity(25);
    actors.update(tt::ui::Balloons::kHoldSec+.2f);
    capacity(25);
    for (int i=33;i<48;++i) actors.say(100+i,"Hello");
    capacity(31);
    actors.selectVisible(48,0);
    std::puts("PASS local label, active and fading speech, selection changes and overflow");
    std::strcpy(peer.animState,"swim");
    event(EventType::Anim);
    assert(!actors.selectVisible(0,0).project[0]);
    actors.clear();
    spawn(20);
    float shown=0;
    for (int i=0;i<150;++i) {
        if (i==0 || i==7 || i==12 || i==20 || i==33) {
            peer.y+=3;
            event(EventType::Pose);
            if (i==33) {
                peer.y+=3;
                event(EventType::Pose);
            }
        }
        actors.update(dt);
        shown+=(peer.y-shown)*k;
        checkPose(0,shown,0,0);
    }
    assert(anim()==kAnimNeutral);
    peer.parentToken=tt::net::kParentDonaldsBoat;
    peer.y=2;
    event(EventType::Pose);
    actors.update(dt);
    checkPose(0,2,0,0);
    assert(!actors.selectVisible(0,0).project[0]);
    assert(anim()==kAnimNeutral);
    // A 5 Hz sender at constant velocity should not restart the gait on every
    // packet. Keep the old positions exactly even while the clip is stabilized.
    for (int hz : {30, 60}) {
        const int interval = hz / 5;
        const float step = 1.f / hz;
        const float gain = 1.f - std::exp(-step/.1f);
        for (float speed : {6.0f, 7.5f, 8.0f, 8.5f, 9.0f, 20.0f, -2.5f}) {
            for (int jitter : {0, 1}) {
                event(EventType::LeftZone);
                spawn(peer.doId + 1);
                shown = 0;
                for (int frame = 0; frame < 12 * hz; ++frame) {
                    const int packet = frame / interval;
                    if (frame % interval == jitter * (packet % 2)) {
                        peer.y = std::round(speed * packet * 2) / 10;
                        if (speed < 0) peer.h = packet % 2 ? 0 : 8;
                        event(EventType::Pose);
                    }
                    actors.update(step);
                    shown += (peer.y - shown) * gain;
                    float pos[2];
                    assert(actors.mapPositions(pos, 1) == 1 && near(pos[1], shown));
                    if (frame >= 2 * hz) {
                        assert(anim() == (speed >= 8 ? kAnimRun : kAnimWalk));
                        assert(actors.avatar(peer.doId)->rate() == (speed < 0 ? -1 : 1));
                    }
                }
                event(EventType::ClearSmoothing);
                actors.update(step);
                assert(anim() == kAnimNeutral);
                peer.y += 0.5f;
                event(EventType::Pose);
                actors.update(step);
                assert(anim() == kAnimNeutral);
            }
        }
    }
    std::puts("PASS steady 5 Hz walk, run and turning reverse at 30/60 fps with delivery jitter");
    std::puts("PASS remote smoothing, reset, idle, teleport, tunnel, slot reuse, reconnect and scripted poses");
}
