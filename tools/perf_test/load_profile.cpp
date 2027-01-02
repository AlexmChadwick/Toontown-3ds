#include "core/load_profile.h"
#include <cassert>
#include <thread>

int main() {
    namespace p = tt::loadprof;
    auto worker = [] {
        for (int i = 0; i < 8192; ++i) {
            p::addRead(524288, 7);
            p::addParse(2);
            p::addTexUpload(3);
        }
    };
    std::thread zone(worker), props(worker);
    for (int i = 0; i < 1024; ++i) {
        const auto c = p::snapshot();
        assert(c.readBytes == c.readCalls * 524288ULL && c.readUs == c.readCalls * 7);
        assert(c.texUs == c.texCount * 3);
    }
    zone.join();
    props.join();
    const auto c = p::snapshot();
    assert(c.readBytes == 8589934592ULL && c.readCalls == 16384);
    assert(c.texUs == 49152 && c.texCount == 16384 && c.parseUs == 32768);
    p::noteZone("2200.tz");
    char report[640];
    assert(std::strstr(p::report(report, sizeof(report)), "zone: 2200.tz"));
}
