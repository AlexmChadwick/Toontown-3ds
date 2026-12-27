// Drive the production pond controller, gesture handling and network fields
// with a fixed clock. Only the asset, audio and drawing backends are simulated.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

// Seed the same client and place snapshots used by the main loop.
#define private public
#include "net/client.h"
#include "world/place.h"
#undef private
#include "net/msg_types.h"
#include "ui/fish_photo.h"
#include "ui/theme.h"
#include "world/fishing.h"

namespace {
int models, sounds, splashes;
bool submitted, missingAssets;
float rippleHeight;
u32 now;
}

void C3D_FrameSync() { submitted = false; }

namespace tt::log {
void write(const char*, ...) {}
}
namespace tt::net::plat {
uint32_t nowMs() { return now; }
}
namespace tt::render {
Model::~Model() { unload(); }
bool Model::load(const char* path) {
    assert(!loaded());
    if (missingAssets && std::strstr(path, "ripples")) return false;
    vertices_ = new char[1];
    textures_ = new C3D_Tex[1]{};
    numTextures_ = 1;
    numBatches_ = std::strstr(path, "ripples") ? 24 : 1;
    ++models;
    submitted = true;
    return true;
}
void Model::unload() {
    if (!loaded()) return;
    assert(!submitted); // a fence must precede model retirement
    delete[] static_cast<char*>(vertices_);
    delete[] textures_;
    textures_ = nullptr;
    numTextures_ = 0;
    vertices_ = nullptr;
    --models;
}
C2D_Font uiFont() { return nullptr; }
void Renderer::drawModel(Model& model, const C3D_Mtx& world, const Tints*, const C3D_Tex* const*, const BatchBounds*) {
    assert(model.loaded());
    if (model.numBatches() == 24) rippleHeight = world.r[2].w;
    submitted = true;
}
}
namespace tt::ui::theme {
void sky(float, float) {}
void roundRect(float, float, float, float, float, u32, float) {}
void paper(float, float, float, float, float, u32, u32, float) {}
}
namespace tt::audio {
SfxId loadSfx(const char* path) {
    if (missingAssets && std::strstr(path, "splash2")) return kInvalidSfx;
    return sounds++;
}
void freeSfx(SfxId id) {
    assert(id >= 0 && sounds > 0);
    --sounds;
}
VoiceHandle playSfx(SfxId id, float, float, bool) {
    assert(id >= 0 && id < sounds);
    ++splashes;
    return 1;
}
}
namespace tt::world {
Zone::~Zone() = default;
void ToonAvatar::playAction(ToonAnim clip, ClipMode, float, float, float, bool, float) {
    torsoValid_ = true;
    torso_.torsoKey = "torso_ms_500";
    torso_.anim = clip;
}
}

namespace {
using namespace tt;
using View = ui::FishingView;
world::Fishing pond;
world::Player player;
world::ToonAvatar avatar;
world::Place place;
ui::FishingPanel panel;

const View& view() {
    assert(pond.active() && pond.view());
    return *pond.view();
}

void tick(float dt = 0.03f, u32 down = 0, u32 held = 0, bool canEnter = true) {
    now += u32(dt * 1000);
    world::Input in{{0, 0}, {5, 4}, held, down};
    const bool active = pond.active();
    pond.handleInput(in, dt, now, canEnter);
    if (active || pond.active()) {
        assert(!in.held && !in.down && !in.cstick.dx && !in.cstick.dy);
    }
}

void touch(u32 down, u32 held, u16 x, u16 y) {
    panel.handleInput(down, held, {x, y});
    pond.setTouch(panel.touch());
    panel.clearTouchEvents();
    tick();
}

void charge(float seconds) {
    tick(0.03f, KEY_A, KEY_A);
    assert(view().phase == View::kCharging && view().result == View::kNone);
    tick(seconds, 0, KEY_A);
    assert(view().power >= 0 && view().power <= 1);
    tick();
}

void idle() {
    assert(!pond.active() && !pond.view());
    panel.close();
    assert(!panel.touch().dragging && !panel.touch().exit);
    assert(!models && !sounds && !world::JntTrack::live && !submitted);
}

void sharedArt() {
    assert(ui::drawFishPhoto(0, 0, 0, 10, 10, 0));
    assert(ui::drawFishTrophy(1, 0, 0, 10, 0));
    assert(models == 2);
    C3D_FrameSync();
    ui::fishPhotosFrame();
    assert(models == 2);
    assert(ui::drawFishPhoto(2, 0, 0, 10, 10, 0) && models == 2);
    C3D_FrameSync();
    ui::fishPhotosFrame();
    // One frame without a catch or the album, including loading screens.
    C3D_FrameSync();
    ui::fishPhotosFrame();
    assert(!models);
    ui::releaseFishPhotos();
}

void sit() {
    player.reset(-81, 10, 0, 0);
    tick(0.03f, KEY_A, KEY_A);
    assert(view().practice && view().phase == View::kEntering && !view().tank);
    assert(view().tankMax == 20 && view().result == View::kNone);
    panel.draw(view(), 240);
    assert(models == (missingAssets ? 4 : 5) && sounds == (missingAssets ? 1 : 2));
    tick(1.7f);
    assert(view().phase == View::kReady);
    pond.applyAnimation(avatar);
}

void practice() {
    pond.init(&player, nullptr);
    pond.setZone(place);
    assert(pond.numSpots() == 1);
    player.reset(-81, 10, 0, 0);
    tick(0.03f, 0, 0, false);
    idle();
    sit();

    charge(0.04f);
    assert(view().phase == View::kReady && !view().power && !splashes);
    tick(1, 0, KEY_DLEFT);
    assert(view().aim == view().aimMax);
    tick(2, 0, KEY_DRIGHT);
    assert(view().aim == -view().aimMax);
    touch(KEY_TOUCH, KEY_TOUCH, 160, 122);
    touch(0, KEY_TOUCH, 90, 130);
    assert(view().power == 1 && view().aim == -view().aimMax);
    touch(0, 0, 0, 0);
    assert(view().phase == View::kCasting && world::JntTrack::live == 1);
    tick(1.5f);
    assert(view().phase == View::kWaiting && splashes == 1);
    render::Renderer renderer;
    pond.draw(renderer);
    assert(std::fabs(rippleHeight - (place.fishingSpot(0).z + world::fish::waterLevel(2000) + 0.025f)) < 1e-5f);
    tick(1.3f);
    assert(view().phase == View::kReady && !view().tank); // missed the pond

    // A new touch resets the aim. B cancels either kind of charge.
    touch(KEY_TOUCH, KEY_TOUCH, 160, 122);
    tick(0.03f, KEY_B);
    touch(0, 0, 0, 0);
    assert(view().phase == View::kReady && !view().aim);
    tick(0.03f, KEY_A, KEY_A);
    tick(0.03f, KEY_B, KEY_A);
    assert(view().phase == View::kReady);

    int count = 0;
    for (int i = 0; i < 50 && count < 20; ++i) {
        charge(0.9f);
        assert(view().phase == View::kCasting);
        tick(1.5f);
        assert(view().phase == View::kWaiting);
        tick(6);
        assert(view().phase == View::kReeling && view().tank == count);
        tick(8);
        if (view().result == View::kFish) ++count;
        assert(view().phase == View::kResult && view().tank == count && view().beans == -1);
        tick();
        assert(view().tank == count);
    }
    assert(count == 20);
    const int before = splashes;
    charge(2);
    assert(view().phase == View::kReady && view().result == View::kTankFull);
    assert(view().tank == 20 && splashes == before);
    unsigned revision = view().revision;
    tick(0.03f, KEY_B);
    assert(view().phase == View::kLeaving);
    tick(1.5f);
    idle();
    tick(); // walking back outside the trigger rearms it

    for (int i = 0; i < 8; ++i) {
        missingAssets = i % 2;
        sit();
        charge(0.9f);
        tick(1.5f);
        tick(6);
        tick(8);
        assert(view().phase == View::kResult);
        assert(view().revision > revision);
        revision = view().revision;
        touch(KEY_TOUCH, KEY_TOUCH, 160, 122);
        if (i % 2) pond.setZone(place);
        else pond.cancel();
        pond.cancel();
        idle();
        player.reset(-81, 5, 0, 0);
        tick();
    }
    missingAssets = false;
    sit();
    charge(0.9f);
    tick(1.5f);
    charge(0.9f); // a recast cancels the first bite timer
    tick(1.5f);
    tick(6);
    assert(view().phase == View::kReeling && !view().tank);
    tick(0.03f, KEY_B);
    assert(view().phase == View::kLeaving && !view().tank);
    tick(1.5f);
    idle();
    tick();

    sit();
    charge(0.9f);
    touch(KEY_TOUCH, KEY_TOUCH, 296, 182);
    touch(0, 0, 0, 0);
    assert(view().phase == View::kLeaving);
    pond.shutdown();
    pond.shutdown();
    idle();
}

namespace spot = dc::DistributedFishingSpot;
namespace toon = dc::DistributedToon;
constexpr u32 kSpot = 700;
net::Client client;

struct Wire : net::Transport {
    bool blocked = false;
    int enters = 0, casts = 0, exits = 0, power = 0, heading = 0;
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    u32 session() const override { return 1; }
    const char* lastError() const override { return ""; }
    void setHeartbeat(bool) override {}
    int recvMessage(u8*, u32) override { return 0; }
    bool sendMessage(const u8* data, u32 length) override {
        if (blocked) return false;
        net::DatagramReader r(data, length);
        assert(r.u16() == net::msg::CLIENT_OBJECT_SET_FIELD && r.u32() == kSpot);
        switch (r.u16()) {
        case spot::k_requestEnter: ++enters; break;
        case spot::k_requestExit: ++exits; break;
        case spot::k_doCast:
            ++casts;
            power = r.u8();
            heading = r.i16();
            break;
        default: assert(false);
        }
        assert(r.ok() && !r.remaining());
        return true;
    }
} wire;

void dispatch() {
    net::Event event;
    while (client.pollEvent(event)) pond.handleEvent(event);
}

void ownerBucket() {
    u8 bytes[256] = {};
    const auto& fish = client.ownFish();
    auto update = [&](u16 field, u32 length) {
        net::DatagramReader r(bytes, length);
        return client.applyOwnFishField(r, field) && r.ok() && !r.remaining();
    };
    bytes[0] = 3;
    assert(update(toon::k_setFishingRod, 1) && !update(toon::k_setFishingRod, 0));
    bytes[0] = 255;
    assert(update(toon::k_setMaxFishTank, 1) && !update(toon::k_setMaxFishTank, 0));
    assert(fish.rod == 3 && fish.maxTank == net::kMaxFishTank);

    auto tank = [&](int count, int species, int weightBytes) {
        net::DatagramWriter w(bytes, sizeof(bytes));
        u8 items[100] = {1, 2};
        w.blob(items, count);
        w.blob(items, species);
        w.blob(items, weightBytes);
        assert(w.ok());
        return w.size();
    };
    assert(update(toon::k_setFishTank, tank(41, 41, 82)));
    assert(fish.tankCount == 40 && fish.weight[0] == 513);
    dispatch();
    const u32 len = tank(1, 1, 2);
    for (u32 i = 0; i < len; ++i) assert(!update(toon::k_setFishTank, i));
    assert(!update(toon::k_setFishTank, tank(2, 1, 4)));
    assert(!update(toon::k_setFishTank, tank(1, 1, 3)));
    net::Event event;
    assert(!client.pollEvent(event) && fish.tankCount == 40);
    assert(update(toon::k_setFishTank, tank(1, 1, 2)));
    assert(fish.tankCount == 1 && fish.genus[1] == 0);
    assert(update(toon::k_setFishTank, tank(0, 0, 0)));
    assert(!fish.tankCount && !fish.weight[0] && fish.rod == 3 && fish.maxTank == 40);
    dispatch();
}

void occupied(u32 id) {
    u8 bytes[4];
    net::DatagramWriter w(bytes, sizeof(bytes));
    w.u32(id);
    net::DatagramReader r(bytes, sizeof(bytes));
    assert(client.handleFishingField(r, kSpot, spot::k_setOccupied) && r.ok());
    dispatch();
}

void movie(u8 code, u32 id = kSpot, u8 mode = net::kFishPullInMovie) {
    u8 bytes[11] = {};
    net::DatagramWriter w(bytes, sizeof(bytes));
    w.u8(mode);
    w.u8(code);
    w.u16(0);
    w.u16(1);
    w.u16(32);
    w.u8(0);
    w.i16(0);
    net::DatagramReader r(bytes, sizeof(bytes));
    assert(client.handleFishingField(r, id, spot::k_setMovie) && r.ok() && !r.remaining());
}

void request() {
    auto& s = client.fishSpots_[0];
    s = {};
    s.doId = kSpot;
    s.x = -81;
    s.y = 10;
    s.active = true;
    const int before = wire.enters;
    player.reset(-81, 5, 0, 0);
    tick();
    player.reset(-81, 10, 0, 0);
    tick();
    assert(wire.enters == before + 1);
    idle(); // no models or panel until the server confirms the request
}

void server() {
    client.transport_ = &wire;
    client.avatarId_ = 42;
    client.state_ = net::State::InZone;
    pond.init(&player, &client);
    pond.setZone(place);
    ownerBucket();
    // Practice remains local even when online with a full owner bucket.
    client.ownFish_.tankCount = client.ownFish_.maxTank = 1;
    sit();
    charge(0.9f);
    assert(view().phase == View::kCasting && !wire.casts);
    pond.cancel();
    idle();

    now = UINT32_MAX - 1000;
    request();
    tick(3.1f);
    wire.blocked = true;
    occupied(client.avatarId());
    tick();
    assert(!wire.exits);
    wire.blocked = false;
    tick();
    tick();
    assert(wire.exits == 1);
    idle(); // timed out across clock wrap, late grant released exactly once
    request();
    pond.handleEvent({net::EventType::FishReject, kSpot});
    occupied(client.avatarId());
    idle();
    request();
    occupied(client.avatarId());
    assert(!view().practice && view().tank == 1 && view().tankMax == 1);
    u8 bytes[12] = {};
    net::DatagramReader shortOccupant(bytes, 3), shortPose(bytes, 11);
    assert(client.handleFishingField(shortOccupant, kSpot, spot::k_setOccupied));
    assert(client.handleFishingField(shortPose, kSpot, spot::k_setPosHpr));
    assert(!shortOccupant.ok() && !shortPose.ok());
    assert(client.findFishSpot(kSpot)->occupant == client.avatarId() && client.findFishSpot(kSpot)->x == -81);
    tick(1.7f);
    charge(1);
    assert(view().result == View::kBroke && !wire.casts);
    client.ownStats_.money = 4;
    charge(1);
    assert(view().result == View::kTankFull && !wire.casts);
    client.ownFish_.tankCount = 0;
    wire.blocked = true;
    charge(1);
    assert(view().phase == View::kReady && !wire.casts);
    wire.blocked = false;
    tick(1, 0, KEY_DRIGHT);
    charge(2);
    assert(wire.casts == 1 && wire.power == 255 && wire.heading == -5000);
    tick(1.5f);
    assert(view().phase == View::kWaiting && view().beans == 4);
    tick(world::fish::kCastTimeout);
    assert(view().phase == View::kReady && !view().timeoutFrac);
    movie(net::kFishBoot);
    dispatch();
    assert(view().phase == View::kReady);

    charge(0.9f);
    movie(net::kFishOverTankLimit);
    dispatch();
    assert(view().result == View::kTankFull && view().phase == View::kReady && !view().tank);
    charge(0.9f);
    tick(1.5f);
    movie(net::kFishItemNewRecord);
    auto& other = client.fishSpots_[1];
    other.active = true;
    other.doId = kSpot + 1;
    other.occupant = 100;
    movie(net::kFishBoot, other.doId);
    dispatch();
    assert(view().phase == View::kReeling);
    movie(net::kFishBoot); // duplicate pull cannot replace the pending fish
    dispatch();
    tick(8);
    assert(view().result == View::kFish && view().newRecord && view().newEntry);
    assert(!view().tank && view().beans == 4);
    client.ownFish_.tankCount = 1;
    tick();
    assert(view().tank == 1);
    wire.blocked = true;
    tick(0.03f, KEY_B);
    assert(view().phase == View::kResult);
    wire.blocked = false;
    tick(0.03f, KEY_B);
    pond.cancel();
    assert(wire.exits == 2 && client.ownFish().tankCount == 1);
    idle();

    // Forced cancellation frees the models even when the send is blocked.
    request();
    occupied(client.avatarId());
    wire.blocked = true;
    pond.cancel();
    tick();
    idle();
    wire.blocked = false;
    tick();
    tick();
    assert(wire.exits == 3);

    request();
    occupied(client.avatarId());
    wire.blocked = true;
    pond.cancel();
    occupied(100);
    wire.blocked = false;
    tick();
    idle();
    assert(wire.exits == 3);

    for (int i = 0; i < 5; ++i) {
        request();
        occupied(client.avatarId());
        if (i == 0) occupied(100);
        if (i == 1) movie(0, kSpot, net::kFishExitMovie);
        if (i == 2) client.handleFishingLeaving(kSpot);
        if (i == 3) {
            client.state_ = net::State::ChangingZone;
            pond.handleEvent({net::EventType::LeftZone, 0});
            idle();
            client.state_ = net::State::InZone;
        }
        if (i == 4) client.state_ = net::State::Backoff;
        dispatch();
        if (i != 3) tick(1.5f);
        idle();
        assert(wire.exits == 3);
    }
    pond.shutdown();
}
} // namespace

int main() {
    assert(panel.init());
    place.zoneId_ = 2000;
    place.anchors_.numSpots = 1;
    place.anchors_.spots[0] = {-81, 10, -3.285f, 0};
    practice();
    server();
    sharedArt();
    panel.shutdown();
    puts("Fishing sessions passed");
}
