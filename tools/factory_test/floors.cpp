// Exercise the TLF1 admission checks without citro3d or an SD mount.
#include "world/facility_floor.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using namespace tt::world;

static void limits() {
    FloorHeader h{};
    std::memcpy(h.magic, "TLF1", 4);
    h.version = 1;
    h.kind = 1;
    h.facilityId = 13300;
    h.layoutIndex = 3;
    h.floor = 2;
    h.numPieces = 2 * LevelSpec::kMaxRooms - 1;
    h.numDoorFrames = kMaxDoorFrames;
    h.numFloorTris = kMaxFloorTris;
    h.piecesOffset = sizeof(h);
    h.doorFramesOffset = h.piecesOffset + h.numPieces * sizeof(FloorPiece);
    h.floorTrisOffset = h.doorFramesOffset + h.numDoorFrames * sizeof(FloorDoor);
    h.collisionOffset = h.floorTrisOffset + h.numFloorTris * sizeof(FloorTriRecord);
    h.collisionSize = kMaxFloorBytes - h.collisionOffset;
    h.fileSize = kMaxFloorBytes;
    auto admitted = [](const FloorHeader& header) {
        return validFloorHeader(header, header.fileSize, LevelSpec::kMaxRooms, 1, 13300, 3, 2);
    };
    assert(admitted(h));
    assert(!validFloorHeader(h, h.fileSize - 1, LevelSpec::kMaxRooms, 1, 13300, 3, 2));
    assert(!validFloorHeader(h, h.fileSize, LevelSpec::kMaxRooms, 1, 13300, 3, 1));
    assert(!validFloorHeader(h, h.fileSize, LevelSpec::kMaxRooms + 1, 1, 13300, 3, 2));
    FloorHeader bad = h;
    ++bad.numDoorFrames;
    assert(!admitted(bad));
    bad = h;
    ++bad.collisionSize;
    ++bad.fileSize;
    assert(!admitted(bad));
    bad = h;
    bad.numFloorTris = UINT32_MAX;
    assert(!admitted(bad));
    bad = h;
    bad.floorTrisOffset = UINT32_MAX - 3;
    assert(!admitted(bad));
    bad = h;
    --bad.doorFramesOffset;
    assert(!admitted(bad));
    FloorPiece piece{};
    std::strcpy(piece.name, "lobby");
    assert(validFloorPiece(piece, 0));
    assert(!validFloorPiece(piece, 1));
    piece.roomNum = 1;
    assert(!validFloorPiece(piece, 1));
    piece.roomId = -1;
    piece.isHallway = 1;
    assert(validFloorPiece(piece, 1));
}

static void checkFloor(const char* path) {
    FILE* file = std::fopen(path, "rb");
    assert(file && std::fseek(file, 0, SEEK_END) == 0);
    const long size = std::ftell(file);
    std::rewind(file);
    FloorHeader h{};
    assert(std::fread(&h, sizeof(h), 1, file) == 1);
    const int rooms = (h.numPieces + 1) / 2;
    assert(validFloorHeader(h, size, rooms, h.kind, h.facilityId, h.layoutIndex, h.floor));
    assert(std::fseek(file, h.piecesOffset, SEEK_SET) == 0);
    for (int i = 0; i < h.numPieces; ++i) {
        FloorPiece p{};
        assert(std::fread(&p, sizeof(p), 1, file) == 1 && validFloorPiece(p, i));
    }
    assert(std::fseek(file, h.doorFramesOffset, SEEK_SET) == 0);
    for (int i = 0; i < h.numDoorFrames; ++i) {
        FloorDoor d{};
        assert(std::fread(&d, sizeof(d), 1, file) == 1 && d.roomNum < h.numPieces);
    }
    assert(std::fseek(file, h.floorTrisOffset, SEEK_SET) == 0);
    for (uint32_t i = 0; i < h.numFloorTris; ++i) {
        FloorTriRecord tri{};
        assert(std::fread(&tri, sizeof(tri), 1, file) == 1 && tri.roomNum < h.numPieces);
    }
    std::fclose(file);
}

int main(int argc, char** argv) {
    limits();
    for (int i = 1; i < argc; ++i) checkFloor(argv[i]);
    std::printf("TLF1 limits and %d installed floors: PASS\n", argc - 1);
}
