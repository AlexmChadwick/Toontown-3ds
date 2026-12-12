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
namespace tt::net {
const RemoteToon* Client::findToon(uint32_t id) const { return id==peer.doId ? &peer : nullptr; }
uint8_t Client::badgePlatformFor(uint32_t) const { return 0; }
uint32_t plat::nowMs() { return 1000; }
}
namespace tt::sc {
const char* phraseText(uint16_t) { return ""; }
}
namespace tt::ui {
void Balloons::addSpeaker(float,float,const char*,const char*,float,float,u32,bool,u8) {}
}
namespace tt::world {
const char* disguiseCode(int,const uint8_t[4],const uint32_t[4],bool*) { return nullptr; }
bool ToonCache::acquire(const ToonDna&,ToonLod,ToonLook*) { return false; }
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
        float pos[4];
        assert(actors.shadowPositions(pos,1)==1);
        assert(near(pos[0],x) && near(pos[1],y) && near(pos[2],z));
        actors.draw(renderer,x,y);
        assert(near(submittedHeading,h*3.14159265f/180));
    };
    auto anim=[&]() { return actors.avatar(peer.doId)->anim(); };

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
    assert(anim()==kAnimNeutral);
    std::puts("PASS remote smoothing, reset, idle, teleport, tunnel, slot reuse, reconnect and scripted poses");
}
