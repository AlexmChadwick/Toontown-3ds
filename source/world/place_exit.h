#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "world/collision.h"
#include "world/tutorial_zones.h"

namespace tt::world {

struct Exit {
    enum Kind : uint8_t { None, Tunnel, Door } kind = None;
    uint32_t targetZone = 0;
    char name[64] = {};
    int doorIndex = -1;
};

inline bool tunnelTrigger(const CollTrigger& t) {
    return !strncmp(t.owner, "linktunnel_", 11) &&
           (!strcmp(t.name, "tunnel_trigger") || !strcmp(t.name, "tunnel_sphere"));
}

inline Exit resolveExit(uint32_t zone, bool interior, const CollTrigger& t) {
    Exit e;
    const bool door = strstr(t.name, "door") && strstr(t.name, "trigger");
    const char* name = t.owner;
    if (interior) {
        if (!door) return {};
        name = t.name;
        e.kind = Exit::Door;
        e.targetZone = TutorialZones::isTutorialPlace(zone) ? kTutorialStreet : zone - zone % 100 - 500;
    } else if (tunnelTrigger(t)) {
        // HoodMgr.addLinkTunnelHooks: linktunnel_<hood>_<zone>_DNARoot.
        const char* sep = strchr(t.owner + 11, '_');
        if (!sep || sep[1] < '0' || sep[1] > '9') return {};
        e.kind = Exit::Tunnel;
        e.targetZone = strtoul(sep + 1, nullptr, 10);
    } else if (door && (!strncmp(name, "sz", 2) || !strncmp(name, "tb", 2))) {
        const uint32_t block = strtoul(name + 2, nullptr, 10);
        if (!block || block >= 100) return {};
        e.kind = Exit::Door;
        e.targetZone = zone - zone % 100 + 500 + block;
    } else if (door && !strncmp(name, "cogdoor_", 8)) {
        e.targetZone = strtoul(name + 8, nullptr, 10);
        if (!e.targetZone) return {};
        e.kind = Exit::Door;
    } else {
        return {};
    }
    // HQ: door_trigger_N outside, door_trigger_BLOCK_N inside.
    if (e.kind == Exit::Door && !strncmp(t.name, "door_trigger_", 13)) {
        const char* digit = strrchr(t.name, '_') + 1;
        // KartShopBuildingAI pairs doors 1 and 2. The shop model omits the block
        // and its triggers face opposite DistributedDoor's door_origin_N anchors.
        if (interior && zone == 8501 && digit == t.name + 13 && (*digit == '1' || *digit == '2') && !digit[1]) {
            e.doorIndex = *digit - '0';
            name = e.doorIndex == 1 ? "door_origin_1" : "door_origin_2";
        } else if ((!interior || digit > t.name + 13) && *digit >= '0' && *digit <= '9' && !digit[1]) {
            e.doorIndex = *digit - '0';
        }
    }
    snprintf(e.name, sizeof(e.name), "%s", name);
    return e;
}

} // namespace tt::world
