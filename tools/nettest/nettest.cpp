// Host-side test harness for source/net (builds with clang++ on macOS/Linux,
// no libctru). See tools/nettest/run_tests.sh.
//
//   nettest unit <dc_vectors.bin>         datagram + descriptor-table tests
//   nettest client [options]              run the real Client/Connection
//       --host H --port P --token T --seconds S
//       --expect-zone        fail unless we reached InZone and saw a moving toon
//       --fake-server        check the Walker emote and timing from fake_server.py
//       --expect-reconnect   fail unless we got back InZone after a drop
//       --estate             exercise Go Home and EstateManager removal on loopback
//       --social-peer ID     local Groups server only, join the named peer's test group
//       --social-trio        require desktop, iOS and Android on the same roster
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "net/client.h"
#include "net/connection.h"
#include "net/datagram.h"
#include "net/net_platform.h"

using namespace tt::net;

static int gFailures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            printf("CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++gFailures;                                                         \
        }                                                                        \
    } while (0)

// ---------------------------------------------------------------- unit tests
namespace {

struct CountingVisitor : FieldVisitor {
    int ints = 0, uints = 0, floats = 0, bytes = 0, arrays = 0;
    void onInt(int64_t) override { ++ints; }
    void onUint(uint64_t) override { ++uints; }
    void onFloat(double) override { ++floats; }
    void onBytes(uint8_t, Bytes) override { ++bytes; }
    void onArrayBegin() override { ++arrays; }
};

void testDatagram() {
    uint8_t buf[64];
    DatagramWriter w(buf, sizeof(buf));
    w.u8(0x12);
    w.u16(0x3456);
    w.u32(0x789abcde);
    w.i16(-2);
    w.u64(0x0102030405060708ull);
    w.string("hi");
    w.f64(1.5);
    CHECK(w.ok());
    CHECK(w.size() == 1 + 2 + 4 + 2 + 8 + 4 + 8);
    CHECK(buf[1] == 0x56 && buf[2] == 0x34); // little endian

    DatagramReader r(buf, w.size());
    CHECK(r.u8() == 0x12);
    CHECK(r.u16() == 0x3456);
    CHECK(r.u32() == 0x789abcde);
    CHECK(r.i16() == -2);
    CHECK(r.u64() == 0x0102030405060708ull);
    char s[8];
    r.string(s, sizeof(s));
    CHECK(strcmp(s, "hi") == 0);
    CHECK(r.f64() == 1.5);
    CHECK(r.ok() && r.remaining() == 0);
    CHECK(r.u8() == 0 && !r.ok()); // underflow is sticky
    CHECK(r.u32() == 0 && !r.ok());

    // Writer overflow is sticky too.
    DatagramWriter small(buf, 3);
    small.u16(1);
    small.u16(2);
    CHECK(!small.ok());
    CHECK(small.size() == 2);

    // A truncated string length must not read past the end.
    uint8_t bad[] = {10, 0, 'a', 'b'};
    DatagramReader rb(bad, sizeof(bad));
    Bytes b = rb.blob();
    CHECK(!rb.ok() && b.data == nullptr);
}

void testTables() {
    // Required lists come straight from Panda; sanity check the ones we rely on.
    const tt::dc::ClassDesc* toon = findClass(tt::dc::DistributedToon::kClassId);
    CHECK(toon != nullptr);
    if (toon) {
        CHECK(toon->otherCount > 0 && toon->ownerCount >= toon->otherCount);
        CHECK(requiredOther(*toon)[0] == tt::dc::DistributedToon::k_setName);
        bool hasDna = false;
        for (int i = 0; i < toon->otherCount; ++i) hasDna |= requiredOther(*toon)[i] == tt::dc::DistributedToon::k_setDNAString;
        CHECK(hasDna);
        CHECK(classHasField(*toon, tt::dc::DistributedSmoothNode::k_setSmPosHpr));
        CHECK(!classHasField(*toon, tt::dc::AstronLoginManager::k_requestLogin));
        printf("DistributedToon: %d fields, %d required (other view), %d required (owner view)\n",
               toon->memberCount, toon->otherCount, toon->ownerCount);
    }
    for (int i = 1; i < tt::dc::kNumFields; ++i) CHECK(tt::dc::kFields[i - 1].id < tt::dc::kFields[i].id);
    CHECK(findField(65535) == nullptr);
    CHECK(tt::dc::AstronLoginManager::k_setNamePattern == 352);
    CHECK(tt::dc::AstronLoginManager::k_namePatternAnswer == 353);
    CHECK(tt::dc::AstronLoginManager::k_setNameTyped == 354);
    CHECK(tt::dc::AstronLoginManager::k_nameTypedResponse == 355);
    CHECK(tt::dc::AstronLoginManager::k_acknowledgeAvatarName == 356);
    CHECK(tt::dc::AstronLoginManager::k_acknowledgeAvatarNameResponse == 357);
    CHECK(tt::dc::AstronLoginManager::k_requestRemoveAvatar == 358);
    uint8_t junk[4] = {};
    DatagramReader r(junk, 4);
    CHECK(!skipField(r, 65535) && !r.ok());
}

int testVectors(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        printf("cannot open %s\n", path);
        return 1;
    }
    std::vector<uint8_t> data;
    uint8_t chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) data.insert(data.end(), chunk, chunk + n);
    CHECK(!ferror(f));
    fclose(f);

    DatagramReader all(data.data(), uint32_t(data.size()));
    int count = 0, bad = 0;
    while (all.ok() && all.remaining() > 0) {
        uint16_t id = all.u16();
        uint16_t len = all.u16();
        Bytes v = all.fixed(len);
        if (!all.ok()) break;
        // skip, with exact length, and readField agrees
        DatagramReader r(v.data, v.len);
        bool ok = skipField(r, id) && r.ok() && r.remaining() == 0;
        DatagramReader r2(v.data, v.len);
        CountingVisitor cv;
        ok = ok && readField(r2, id, cv) && r2.remaining() == 0;
        // one byte short must fail cleanly (when non-empty)
        if (len > 0) {
            DatagramReader r3(v.data, uint32_t(len - 1));
            skipField(r3, id);
            ok = ok && !r3.ok();
        }
        if (!ok) {
            printf("vector FAIL field %u (%s) len %u\n", id, fieldName(id), len);
            ++bad;
        }
        ++count;
    }
    CHECK(all.ok() && all.remaining() == 0);
    printf("descriptor vectors: %d checked, %d failed\n", count, bad);
    gFailures += bad;
    CHECK(count > 300);
    return 0;
}

void testClock() {
    Client c; // unsynced: delta 0
    uint32_t now = 123456;
    int16_t ts = c.networkTime(now);
    CHECK(ts == int16_t(12346 & 0xffff));
    CHECK(c.networkToLocal(ts, now) == now);
    // 1.5 s in the past, across a 16-bit wrap
    uint32_t later = 700000;
    int16_t past = c.networkTime(later - 1500);
    uint32_t local = c.networkToLocal(past, later);
    CHECK(local + 1500 >= later - 10 && local + 1500 <= later + 10);
}

// ---------------------------------------------------------------- client run
struct Options {
    const char* host = "127.0.0.1";
    int port = 7298;
    const char* token = "nettest";
    int seconds = 15;
    bool expectZone = false;
    bool fakeServer = false;
    bool expectReconnect = false;
    bool dynamicHop = false; // after entering, move into dynamic zone 61000 (a facility floor)
    bool estate = false;
    uint32_t socialPeer = 0;
    bool trio = false;
};

// The first real Toon in a fresh district may have the same ID as Walker.
// Only fake_server.py scripts that Toon's emote and local delivery time.
bool validEmote(bool fakeServer, uint32_t id, int emote, int32_t ageMs) {
    if (emote < 0 || emote >= 25) return false;
    if (!fakeServer) return true;
    return (id != 100000001 || emote == 24) && ageMs >= -20 && ageMs < 500;
}

void testEmoteChecks() {
    CHECK(validEmote(false, 100000001, 0, 750));
    CHECK(!validEmote(false, 100000001, -1, 0));
    CHECK(!validEmote(false, 100000001, 25, 0));
    CHECK(!validEmote(true, 100000001, 0, 0));
    CHECK(validEmote(true, 100000001, 24, -20));
    CHECK(validEmote(true, 100000002, 0, 499));
    CHECK(!validEmote(true, 100000001, 24, -21));
    CHECK(!validEmote(true, 100000001, 24, 500));
}

void testConnectionQuitIdle() {
    // QA-20261119-1930 finding 6: disconnect() followed by shutdown() while no
    // socket was ever opened must not cost an extra idle cycle in
    // Connection::run. The old loop saw quit_ and wantDisconnect_ together,
    // skipped the drain (fd_ < 0), slept one full sleepMs(20) and only then
    // broke, so every trial took at least 20 ms. The fixed loop breaks on that
    // first wake. Take the fastest of several trials so the phase of the net
    // thread's 20 ms idle cycle cannot make the fixed loop look slow.
    uint32_t best = UINT32_MAX;
    for (int trial = 0; trial < 12; ++trial) {
        Connection c;
        CHECK(c.init());
        const uint32_t start = plat::nowMs();
        c.disconnect();
        c.shutdown();
        const uint32_t elapsed = plat::nowMs() - start;
        if (elapsed < best) best = elapsed;
    }
    printf("connection quit+disconnect with no socket: fastest shutdown %u ms\n", unsigned(best));
    CHECK(best < 15);
}

// Drive the real badge and Groups clients. The peer flips WEB -> VR -> WEB,
// creates a building group, then leaves the handheld as leader.
struct SocialCheck {
    int stage = 0;
    uint32_t joined = 0;
    bool paired = false;
    bool full = false;
    bool handedOff = false;

    bool tick(Client& client, const Options& options) {
        if (!client.inZone()) return false;
        const uint32_t peer = options.socialPeer;
        if (!client.groups().watchWanted) client.groupsWatch(true);
        const uint8_t sequence[] = {kPlatformWeb, kPlatformVr, kPlatformWeb};
        if (stage < 3 && client.badgePlatformFor(peer) == sequence[stage]) {
            ++stage;
            TT_LOG("social: peer badge step %d", stage);
        }
        if (stage != 3) return false;
        const auto& board = client.groups();
        if (!joined) {
            for (int i = 0; i < board.count; ++i) {
                const auto& g = board.groups[i];
                if (g.leader != peer || g.kind != tt::groups::kBuilding || g.hood != 2000 ||
                    g.maxSize != (options.trio ? 5 : 2) || g.memberCount != 1) continue;
                joined = g.id;
                client.groupsCommand(tt::groups::kCmdJoin, 0, 0, joined);
                break;
            }
            return false;
        }
        const int index = board.indexOf(joined);
        if (index < 0) return handedOff;
        const auto& g = board.groups[index];
        if (!paired && g.memberCount == 2 && g.members[0] == peer && g.members[1] == client.avatarId()) {
            TT_LOG("social: both peers in group");
            paired = true;
        }
        if (paired && !full && g.full()) {
            if (options.trio) {
                if (g.memberCount != 5 || g.members[0] != peer || g.members[1] != client.avatarId()) return false;
                const auto desktop = client.badgePlatformFor(g.members[2]);
                if (desktop != kPlatformMac && desktop != kPlatformWindows && desktop != kPlatformLinux) return false;
                if (client.badgePlatformFor(g.members[3]) != kPlatformIos ||
                    client.badgePlatformFor(g.members[4]) != kPlatformAndroid) return false;
                TT_LOG("social: roster %u %u %u", unsigned(g.members[2]), unsigned(g.members[3]), unsigned(g.members[4]));
            }
            full = true;
        }
        if (full && !handedOff && g.leader == client.avatarId() && g.memberCount == 1) {
            TT_LOG("social: handheld became leader");
            handedOff = true;
            client.groupsCommand(tt::groups::kCmdLeave, 0, 0, joined);
        }
        return false;
    }
};

int runClient(const Options& o) {
    Connection conn;
    if (!conn.init()) {
        printf("connection init failed: %s\n", conn.lastError());
        return 1;
    }
    Client client;
    ClientConfig cfg;
    cfg.host = o.host;
    cfg.port = uint16_t(o.port);
    cfg.playToken = o.token;
    cfg.groups = cfg.badges = o.socialPeer != 0;
    SocialCheck social;
    bool socialDone = false;
    client.start(conn, cfg);
    // The loopback playground has no TutorialManager. Choose the stock skip path
    // for new avatars, matching the fixture's acknowledged returning avatars.
    client.setTutorialChoice(Client::TutorialChoice::Skip);

    uint32_t start = plat::nowMs();
    uint32_t lastSend = 0;
    int spawns = 0, despawns = 0, poses = 0, anims = 0, chats = 0, zoneEntries = 0, leftZone = 0;
    bool sentAnim = false;
    int emotes=0;bool sentEmote=false;
    float angle = 0.0f;
    uint32_t maxUpdateUs = 0;
    bool hopped = false;
    uint32_t relocatedTo = 0;
    while (plat::nowMs() - start < uint32_t(o.seconds) * 1000u) {
        uint32_t now = plat::nowMs();
        uint32_t t0 = now;
        client.update(now);
        uint32_t dt = plat::nowMs() - t0;
        if (dt * 1000 > maxUpdateUs) maxUpdateUs = dt * 1000;

        if(client.inZone() && client.ownStats().hasEmotes && !sentEmote) {
            CHECK(!client.sendEmote(25));CHECK(!client.sendEmote(-2));
            CHECK(!client.sendEmote(0,NAN));
            CHECK(client.sendEmote(0));CHECK(client.sendEmote(-1));sentEmote=true;
        }
        if (o.dynamicHop && !hopped && client.inZone() && zoneEntries == 1 && client.zoneId() == 2000)
            hopped = client.changeZone(61000);
        uint32_t relocated = 0;
        if (client.takeRelocation(&relocated)) {
            relocatedTo = relocated;
            TT_LOG("test: RELOCATED to zone %u", unsigned(relocated));
        }
        Event ev;
        while (client.pollEvent(ev)) {
            const RemoteToon* t = client.findToon(ev.doId);
            switch (ev.type) {
            case EventType::Spawn:
                ++spawns;
                if (t) {
                    TT_LOG("test: SPAWN %u \"%s\" dna[0..3]=%c,%u,%u,%u pos (%.1f, %.1f, %.1f) h %.1f anim %s x%.2f parent %u",
                           unsigned(t->doId), t->name, t->dna[0], t->dna[1], t->dna[2], t->dna[3], t->x, t->y,
                           t->z, t->h, t->animState, t->animRate, unsigned(t->parentToken));
                }
                break;
            case EventType::Despawn: ++despawns; TT_LOG("test: DESPAWN %u", unsigned(ev.doId)); break;
            case EventType::ClearSmoothing:
                TT_LOG("test: reset pose %u", unsigned(ev.doId));
                break;
            case EventType::Pose:
                if (++poses % 25 == 1 && t) {
                    TT_LOG("test: pose #%d %u (%.1f, %.1f, %.1f) h %.1f sample age %d ms", poses,
                           unsigned(t->doId), t->x, t->y, t->z, t->h, int(now - t->sampleMs));
                }
                break;
            case EventType::Emote:
                CHECK(t);
                if (t) {
                    const int32_t ageMs = int32_t(now - t->emoteMs);
                    CHECK(validEmote(o.fakeServer, t->doId, t->emoteId, ageMs));
                    TT_LOG("test: emote %u id %d age %d ms", unsigned(t->doId), int(t->emoteId), int(ageMs));
                    ++emotes;
                }
                break;
            case EventType::Anim:
                ++anims;
                if (t) TT_LOG("test: anim %u %s x%.2f", unsigned(t->doId), t->animState, t->animRate);
                break;
            case EventType::Chat:
                ++chats;
                if (t) TT_LOG("test: chat %u \"%s\": %s", unsigned(t->doId), t->name, t->chat);
                // A SpeedChat sent after a stop identifies the peer's latest
                // position even when the fixture Walker produces other poses.
                if (t && t->scIndex >= 0) {
                    TT_LOG("test: peer %u sc %d pose %.1f %.1f %.1f h %.1f moving %d", unsigned(t->doId),
                           int(t->scIndex), t->x, t->y, t->z, t->h, int(t->moving));
                }
                break;
            case EventType::EnteredZone:
                ++zoneEntries;
                if (o.estate && zoneEntries == 1) {
                    CHECK(client.zoneId() == 2000);
                    CHECK(client.hasEstateManager());
                    CHECK(client.requestHome());
                } else if (o.estate && zoneEntries == 2) {
                    CHECK(client.zoneId() == 61000);
                    CHECK(!client.hasEstateManager());
                    const auto before = client.messagesOut();
                    CHECK(!client.requestHome());
                    CHECK(client.messagesOut() == before);
                }
                TT_LOG("test: ENTERED ZONE as %u \"%s\" in \"%s\", %d toons, time synced %d",
                       unsigned(client.avatarId()), client.avatarName(), client.districtName(),
                       client.numRemoteToons(), int(client.timeSynced()));
                sentAnim = false;sentEmote=false;
                break;
            case EventType::LeftZone: ++leftZone; TT_LOG("test: LEFT ZONE"); break;
            case EventType::SuitPlannerUp:
                TT_LOG("test: SUITPLANNER %u street %u", unsigned(ev.doId), unsigned(client.suitPlannerZone(ev.doId)));
                break;
            case EventType::SuitSpawn:
            case EventType::SuitUpdate:
                if (const Suit* su = client.findSuit(ev.doId)) {
                    TT_LOG("test: SUIT %s %u \"%s\" dept %c lvlDist %d hp %d sp %u path %u->%u len %u..%u leg %u state %d zone %u",
                           ev.type == EventType::SuitSpawn ? "spawn" : "update", unsigned(su->doId), su->name, su->dept,
                           int(su->levelDist), int(su->hp), unsigned(su->spDoId), unsigned(su->pathStart),
                           unsigned(su->pathEnd), unsigned(su->pathMinLen), unsigned(su->pathMaxLen),
                           unsigned(su->pathIndex), int(su->pathState), unsigned(su->zoneId));
                }
                break;
            case EventType::SuitGone: TT_LOG("test: SUIT gone %u", unsigned(ev.doId)); break;
            default: break;
            }
        }

        if (o.estate && zoneEntries >= 2) break;
        if (o.socialPeer && social.tick(client, o)) {
            socialDone = true;
            client.groupsWatch(false);
            break;
        }
        // Our toon walks a small circle at 5 Hz.
        if (client.inZone()) {
            if (!sentAnim) sentAnim = client.sendAnimState("run", 1.0f);
            if (now - lastSend >= 200) {
                lastSend = now;
                angle += 0.1f;
                client.sendPosHpr(5.0f * std::cos(angle), 5.0f * std::sin(angle), 4.0f,
                                  angle * 57.29578f + 90.0f, 0.0f, 0.0f);
            }
        }
        plat::sleepMs(33); // ~30 Hz like the game loop
    }
    if (client.inZone()) {
        client.sendStop();
        client.sendAnimState("neutral", 1.0f);
    }
    client.update(plat::nowMs());
    plat::sleepMs(100);
    TT_LOG("test: summary state=%s zoneEntries=%d leftZone=%d spawns=%d despawns=%d poses=%d anims=%d chats=%d "
           "toons=%d msgsIn=%u bytesIn=%u msgsOut=%u bytesOut=%u droppedEvents=%u maxUpdate=%u us err=\"%s\"",
           stateName(client.state()), zoneEntries, leftZone, spawns, despawns, poses, anims, chats,
           client.numRemoteToons(), client.messagesIn(), client.bytesIn(), client.messagesOut(), client.bytesOut(),
           client.droppedEvents(), maxUpdateUs, client.lastError());
    client.stop();
    plat::sleepMs(100);
    if (o.fakeServer && o.expectZone && o.seconds >= 6) CHECK(emotes > 0);
    conn.shutdown();

    int rc = 0;
    if (o.expectZone && (zoneEntries < 1 || spawns < 1 || poses < 10)) {
        printf("FAIL: expected to enter the zone and see a moving toon\n");
        rc = 1;
    }
    if (o.dynamicHop && (!hopped || relocatedTo != 2000)) {
        printf("FAIL: a drop in dynamic zone 61000 should rejoin at 2000 (hopped %d, relocated %u)\n", int(hopped),
               unsigned(relocatedTo));
        rc = 1;
    }
    if (o.expectReconnect && (zoneEntries < 2 || leftZone < 1)) {
        printf("FAIL: expected a drop and a successful re-entry\n");
        rc = 1;
    }
    if (o.estate) CHECK(zoneEntries == 2 && leftZone == 0);
    if (o.socialPeer) CHECK(socialDone && zoneEntries == 1 && leftZone == 0 && client.droppedEvents() == 0);
    return rc || gFailures?1:0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && strcmp(argv[1], "unit") == 0) {
        testDatagram();
        testTables();
        testClock();
        testEmoteChecks();
        testConnectionQuitIdle();
        CHECK(testVectors(argv[2]) == 0);
        printf("unit tests: %s (%d failures)\n", gFailures ? "FAIL" : "PASS", gFailures);
        return gFailures ? 1 : 0;
    }
    if (argc >= 2 && strcmp(argv[1], "client") == 0) {
        Options o;
        for (int i = 2; i < argc; ++i) {
            if (!strcmp(argv[i], "--host") && i + 1 < argc) o.host = argv[++i];
            else if (!strcmp(argv[i], "--port") && i + 1 < argc) o.port = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--token") && i + 1 < argc) o.token = argv[++i];
            else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) o.seconds = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--expect-zone")) o.expectZone = true;
            else if (!strcmp(argv[i], "--fake-server")) o.fakeServer = true;
            else if (!strcmp(argv[i], "--expect-reconnect")) o.expectReconnect = true;
            else if (!strcmp(argv[i], "--dynamic-hop")) o.dynamicHop = true;
            else if (!strcmp(argv[i], "--estate")) o.estate = true;
            else if (!strcmp(argv[i], "--social-trio")) o.trio = true;
            else if (!strcmp(argv[i], "--social-peer")) {
                if (++i == argc) return 2;
                char* end = nullptr;
                const unsigned long id = std::strtoul(argv[i], &end, 10);
                if (!id || id > UINT32_MAX || *end) return 2;
                o.socialPeer = uint32_t(id);
            }
        }
        if (o.trio && !o.socialPeer) return 2;
        if (o.fakeServer && (strcmp(o.host, "127.0.0.1") || o.socialPeer)) return 2;
        if (o.socialPeer && (strcmp(o.host, "127.0.0.1") || o.estate || o.dynamicHop || o.expectReconnect || o.expectZone))
            return 2;
        if (o.estate && (strcmp(o.host, "127.0.0.1") || o.dynamicHop || o.expectReconnect || o.expectZone)) return 2;
        int rc = runClient(o);
        printf("client test: %s\n", rc ? "FAIL" : "PASS");
        return rc;
    }
    printf("usage: nettest unit <dc_vectors.bin> | nettest client [--host H] [--port P] [--token T] "
           "[--seconds S] [--expect-zone] [--expect-reconnect] [--fake-server] [--estate] [--social-peer ID [--social-trio]]\n");
    return 2;
}
