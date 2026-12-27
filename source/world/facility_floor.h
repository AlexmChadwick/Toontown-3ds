#pragma once

#include <cstdint>
#include <cstring>

#include "world/level_spec.h"

namespace tt::world {

// bake_facility_floors.py TLF1 (one facility floor).
struct FloorHeader {
    char magic[4];
    uint16_t version, kind;
    uint32_t facilityId;
    uint16_t layoutIndex, floor, numPieces, numDoorFrames;
    uint32_t numFloorTris, piecesOffset, doorFramesOffset, floorTrisOffset, collisionOffset, collisionSize,
        fileSize;
};
static_assert(sizeof(FloorHeader) == 48, "must match bake_facility_floors.py HEADER");
struct FloorPiece {
    char name[48];
    uint16_t roomNum;
    uint8_t isHallway, pad;
    int16_t roomId;
    uint16_t pad2;
    float mat[12], lo[3], hi[3];
};
static_assert(sizeof(FloorPiece) == 128, "must match bake_facility_floors.py PIECE");
struct FloorDoor {
    uint16_t roomNum, style;
    float mat[12];
};
static_assert(sizeof(FloorDoor) == 52, "must match bake_facility_floors.py DOOR");
struct FloorTriRecord {
    uint16_t roomNum, pad;
    float v[9];
};
static_assert(sizeof(FloorTriRecord) == 40, "must match bake_facility_floors.py FLOOR_TRI");

constexpr int kMaxDoorFrames = 32;
// The largest of the 168 stock floors is 386304 bytes with at most
// 852 floor triangles. Bound the embedded collision and triangle allocations.
constexpr uint32_t kMaxFloorBytes = 512 * 1024;
constexpr uint32_t kMaxFloorTris = 1024;

inline bool validFloorHeader(const FloorHeader& h, long size, int rooms, uint16_t kind,
                             uint16_t facilityId, uint16_t layout, uint8_t floor) {
    if (size < long(sizeof(h)) || size > long(kMaxFloorBytes) || h.fileSize != uint32_t(size) ||
        std::memcmp(h.magic, "TLF1", 4) || h.version != 1 || h.kind != kind || h.facilityId != facilityId ||
        h.layoutIndex != layout || h.floor != floor || rooms < 1 || rooms > LevelSpec::kMaxRooms ||
        h.numPieces != 2 * rooms - 1 || h.numDoorFrames > kMaxDoorFrames ||
        !h.numFloorTris || h.numFloorTris > kMaxFloorTris || !h.collisionSize) return false;

    // Widen before adding. On ARM, size_t and the disk offsets are both 32 bits.
    return h.piecesOffset >= sizeof(h) &&
           uint64_t(h.piecesOffset) + h.numPieces * sizeof(FloorPiece) <= h.doorFramesOffset &&
           uint64_t(h.doorFramesOffset) + h.numDoorFrames * sizeof(FloorDoor) <= h.floorTrisOffset &&
           uint64_t(h.floorTrisOffset) + h.numFloorTris * sizeof(FloorTriRecord) <= h.collisionOffset &&
           uint64_t(h.collisionOffset) + h.collisionSize == h.fileSize;
}

inline bool validFloorPiece(const FloorPiece& p, int index) {
    return p.roomNum == index && p.isHallway == (index & 1) && (p.roomId < 0) == bool(p.isHallway) &&
           p.name[0] && !p.name[sizeof(p.name) - 1];
}
} // namespace tt::world
