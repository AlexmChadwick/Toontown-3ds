#include "core/read_snapshot.h"
#include <cassert>
#include <cstring>
#include <unistd.h>

static void test(size_t size) {
    char path[] = "/tmp/tt-trip.XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    unsigned char block[512];
    for (size_t i = 0; i < sizeof(block); ++i) block[i] = (i * 19) & 255;
    for (size_t pos = 0; pos < size; pos += sizeof(block)) {
        size_t n = size - pos;
        if (n > sizeof(block)) n = sizeof(block);
        assert(write(fd, block, n) == (ssize_t)n);
    }
    assert(close(fd) == 0);
    tt::data::SnapshotBytes staging, handoff;
    const bool fits = size && size <= 256 * 1024;
    const bool room = size && size <= 512 * 1024;
    assert(staging.readInterior(path) == room);
    assert(staging.matches(path) == room);
    assert(!staging.readInterior(path));
    assert(!staging.matches("2521.ttm"));
    staging.reset();
    assert(staging.read(path, 1024 * 1024) == fits);
    staging.reset();
    assert(staging.read(path) == fits);
    staging.reset();
    assert(!handoff.take(staging));
    using Input = tt::data::ReadSnapshot;
    Input direct(path, &staging, Input::OnMiss::Stream);
    assert(direct.get() && fileno(direct.get()) >= 0);
    assert(staging.read(path) == fits);
    assert(handoff.take(staging) == fits);
    assert(!handoff.take(staging));
    tt::data::ReadSnapshot input(path);
    FILE* f = input.get();
    assert(f && !unlink(path));
    assert(!tt::data::ReadSnapshot(path).get());
    char missing[64];
    std::snprintf(missing, sizeof(missing), "%s.other", path);
    assert(!Input(missing, &handoff, Input::OnMiss::Stream).get());
    Input staged(path, &handoff, Input::OnMiss::Stream);
    assert(bool(staged.get()) == fits);
    assert(!tt::data::ReadSnapshot(path, &handoff).get());
    assert(ftell(f) == 0);
    if (size) {
        assert(fseek(f, -1, SEEK_END) == 0);
        assert(fgetc(f) == block[(size - 1) % sizeof(block)]);
        assert(fgetc(f) == EOF);
        rewind(f);
    }
    unsigned char actual[512];
    for (size_t pos = 0; pos < size; pos += sizeof(block)) {
        size_t n = size - pos;
        if (n > sizeof(block)) n = sizeof(block);
        assert(fread(actual, 1, n, f) == n && !memcmp(actual, block, n));
        if (fits) assert(fread(actual, 1, n, staged.get()) == n && !memcmp(actual, block, n));
    }
    assert(fgetc(f) == EOF);
}

int main() {
    test(0);
    test(13);
    test(16512); // 256 x 128 minimap
    test(32896); // 256 x 256 minimap
    test(85192);
    test(256 * 1024);
    test(256 * 1024 + 1);
    test(396672);
    test(512 * 1024);
    test(512 * 1024 + 1);
}
