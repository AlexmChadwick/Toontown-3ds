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
    update(toon::k_setHp, 8);
    update(toon::k_setMaxHp, 40);
    assert(client.ownStats().hp == 8 && client.ownStats().maxHp == 40);
    client.ownerReceived_ = false;
    bytes[hpOffset] = 0;
    generate(w.size() - 1);
    assert(!client.ownerReceived_ && client.ownStats().hp == 8 && client.ownStats().maxHp == 40);
    generate(w.size());
    assert(client.ownerReceived_ && client.ownStats().hp == 0);
    client.resetWorld();
    assert(client.ownStats().hp == OwnStats{}.hp);
    puts("Owner fields: required order, signed HP, updates, truncated snapshot and reset checked");
}
