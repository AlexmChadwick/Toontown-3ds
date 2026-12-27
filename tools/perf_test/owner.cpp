// Host-only: exercise the real owner generate and updates without a socket.
#include <cassert>
#include <cstdio>
#define private public
#include "net/client.h"
#undef private
#include "net/msg_types.h"

using namespace tt::net;
namespace toon = tt::dc::DistributedToon;

int main() {
    static Client client;
    client.avatarId_ = 123;
    uint8_t bytes[8192] = {}, blank[1024] = {};
    DatagramWriter w(bytes, sizeof(bytes));
    w.u32(client.avatarId_);
    w.u32(0);
    w.u32(0);
    w.u16(toon::kClassId);
    const auto& cls = *findClass(toon::kClassId);
    int hpOffset = 0;
    for (int i = 0; i < cls.ownerCount; ++i) {
        const auto id = requiredOwner(cls)[i];
        if (id == toon::k_setMaxHp) {
            assert(i + 1 < cls.ownerCount && requiredOwner(cls)[i + 1] == toon::k_setHp);
            w.i16(42);
        } else if (id == toon::k_setHp) {
            hpOffset = w.size();
            w.i16(27);
        } else if (id == toon::k_setCogSummonsEarned) {
            w.blob(blank, 32); // toon.dc default
        } else if (id == toon::k_setDNAString) {
            w.blob(blank, kDnaSize);
        } else {
            DatagramReader field(blank, sizeof(blank));
            assert(skipField(field, id));
            w.bytes(blank, field.pos());
        }
    }
    w.u16(0);
    assert(w.ok() && hpOffset);
    auto generate = [&](unsigned len) {
        DatagramReader r(bytes, len);
        client.handleEnter(r, msg::CLIENT_ENTER_OBJECT_REQUIRED_OTHER_OWNER);
    };
    generate(w.size());
    assert(client.ownerReceived_ && client.ownStats().hp == 27 && client.ownStats().maxHp == 42);
    auto update = [&](uint16_t id, int16_t value) {
        uint8_t payload[2];
        DatagramWriter field(payload, sizeof(payload));
        field.i16(value);
        DatagramReader reader(payload, 2);
        client.handleSetField(reader, client.avatarId_, id);
        assert(reader.ok() && !reader.remaining());
    };
    update(toon::k_setHp, -1);
    assert(client.ownStats().hp == -1);
    client.now_ = 30000;
    update(toon::k_toonUp, 1);
    assert(client.ownStats().hp == 0 && !client.ownStats().hpTextMs);
    update(toon::k_setHp, 0); // same total from the AI, never apply the gain twice
    client.now_ += 30000;
    update(toon::k_toonUp, 1);
    assert(client.ownStats().hp == 1 && client.ownStats().hpTextValue == 1);
    assert(client.ownStats().hpTextMs == client.now_);
    update(toon::k_setHp, 1);
    assert(client.ownStats().hp == 1);
    update(toon::k_setHp, -1);
    update(toon::k_toonUp, 3); // recovery past zero uses the full gain
    assert(client.ownStats().hp == 3 && client.ownStats().hpTextValue == 3);
    update(toon::k_setHp, 41);
    update(toon::k_toonUp, 3);
    assert(client.ownStats().hp == 42 && client.ownStats().hpTextValue == 1);
    update(toon::k_takeDamage, 4);
    assert(client.ownStats().hp == 38 && client.ownStats().hpTextValue == -4);
    update(toon::k_setHp, 8);
    update(toon::k_setMaxHp, 40);
    assert(client.ownStats().hp == 8 && client.ownStats().maxHp == 40);
    client.ownerReceived_ = false;
    bytes[hpOffset] = 0;
    client.ownFish_.tankCount = 1;
    client.ownFish_.weight[0] = 37;
    generate(w.size() - 1);
    assert(!client.ownerReceived_ && client.ownStats().hp == 8 && client.ownStats().maxHp == 40);
    assert(client.ownFish().tankCount == 1 && client.ownFish().weight[0] == 37);
    generate(w.size());
    assert(client.ownerReceived_ && client.ownStats().hp == 0);
    assert(!client.ownFish().tankCount && !client.ownFish().weight[0]);
    // Zone changes keep the owner's profile. A reconnect can select another toon.
    client.ownName_[0] = 'A';
    client.ownDna_[0] = 1;
    client.ownCogIndex_ = 3;
    client.ownFish_.tankCount = 2;
    client.ownFish_.maxTank = 40;
    client.dropZoneObjects();
    assert(client.ownCogIndex() == 3 && client.ownFish().tankCount == 2);

    auto door = [&](uint32_t id) {
        auto& d = client.doors_[client.numDoors_++];
        d.doId = id;
        d.block = 42;
        d.doorIndex = 1;
        d.doorType = 7;
    };
    door(100);
    assert(client.findDoor(42, 1) == 100 && client.knowsDoor(100));
    client.setOwnWorldPos(1, 2, 3);
    client.fishMovie_.spotDoId = 55;
    client.fishSellCount_ = 2;
    client.fishSellTrophy_ = true;
    client.resetWorld();
    door(101);
    assert(client.findDoor(42, 1) == 101 && client.findCogDoor(1) == 101);
    assert(!client.knowsDoor(100));
    assert(!client.avatarName()[0] && !client.avatarDna()[0]);
    assert(!client.ownX_ && !client.ownY_ && !client.ownZ_);
    assert(client.ownCogIndex() == -1 && !client.ownFish().tankCount);
    assert(client.ownFish().maxTank == OwnFish{}.maxTank);
    assert(!client.lastFishMovie().spotDoId && !client.fishSellCount() && !client.fishSellTrophy());
    assert(client.ownStats().hp == OwnStats{}.hp);
    puts("Owner fields: required order, signed HP, updates, truncated snapshot and reset checked");
}
