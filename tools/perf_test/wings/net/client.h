#pragma once
#include <cstdint>
namespace tt::net {
constexpr int kMaxButterflies = 40;
struct Butterfly {
    bool active = false;
    int state = 1, playground = 0, area = 0, cur = 0, dest = 1;
    uint32_t doId = 6, startMs = 0;
    float seconds = 5;
};
class Client {
public:
    Butterfly slots[kMaxButterflies];
    mutable unsigned reads = 0;
    const Butterfly& butterflySlot(int i) const { ++reads; return slots[i]; }
};
}
