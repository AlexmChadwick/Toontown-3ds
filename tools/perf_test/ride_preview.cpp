// Pass the zones directory from a full bake. Exercise real snapshot reads
// and the shared asset worker one step at a time without a GPU or threads.
#include <cstdio>
static bool cursorUnavailable;
static FILE* openCursor(void* buffer, size_t length, const char* mode) {
    return cursorUnavailable ? nullptr : fmemopen(buffer, length, mode);
}
#define fmemopen openCursor
#include "world/ride_preview.h"
#include "world/playground_sounds.h"
#undef fmemopen
#include "world/asset_loader.cpp"

#include <cassert>
#include <filesystem>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace tt::world;
using Loader = AssetLoader;
void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}

static const char* expected;
static unsigned reads;
static bool reject;
static LoadTicket cancelReading;

static bool compare(FILE* stream, unsigned offset, const char* path) {
    assert(!offset && !std::strcmp(path, expected) && fileno(stream) == -1);
    ++reads;
    if (cancelReading) Loader::cancel(cancelReading);
    // The worker still owns the stream and all its bytes after cancel.
    FILE* original = std::fopen(path, "rb");
    assert(original && !std::fseek(stream, offset, SEEK_SET));
    unsigned char a[4096], b[4096];
    size_t n;
    do {
        n = std::fread(a, 1, sizeof(a), stream);
        assert(std::fread(b, 1, sizeof(b), original) == n && !std::memcmp(a, b, n));
    } while (n);
    assert(std::feof(original) && std::feof(stream));
    std::fclose(original);
    return !reject;
}

struct Car {
    bool direct = false;
    bool load(const char* path) {
        assert(!std::strcmp(path, expected));
        direct = true;
        return true;
    }
    bool loadFrom(FILE* stream, unsigned offset, const char* path) { return compare(stream, offset, path); }
};

static void checkCar(RidePreview& rides, unsigned zone, bool staged, bool fail = false) {
    char path[80];
    RidePreview::trolleyPath(zone, path);
    expected = path;
    reads = 0;
    reject = fail;
    Car car;
    assert(tt::data::loadModelSnapshot(car, path, rides.trolley));
    assert(!rides.trolley && reads == unsigned(staged) && car.direct == (!staged || fail));
    reject = false;
}

// Full bakes use different texture sizes. Oversize cars must take the
// normal file path while the boat and piers remain independently usable.
static void checkBakedCar(RidePreview& rides, unsigned zone) {
    char path[80];
    RidePreview::trolleyPath(zone, path);
    const auto bytes = fs::file_size(path);
    assert(bytes > 0);
    const bool fits = bytes <= 256 * 1024;
    assert(bool(rides.trolley) == fits);
    checkCar(rides, zone, fits);
}

static void checkTickets() {
    RidePreview rides;
    rides.prepare(1000);
    Loader::init();
    tt::render::Model::readSnapshot = compare;
    tt::render::Model model;
    const auto* east = RidePreview::kPiers[0];
    const auto* west = RidePreview::kPiers[1];
    // Similar names cannot consume each other's bytes.
    auto other = Loader::requestModel(west, rides.piers[0]);
    assert(other && step() && Loader::takeModel(other, model) && rides.piers[0]);
    auto a = Loader::requestModel(east, rides.piers[0]);
    auto b = Loader::requestModel(west, rides.piers[1]);
    auto c = Loader::requestModel(RidePreview::kBoat, rides.boat);
    assert(a && b && c && !rides.boat && !rides.piers[0] && !rides.piers[1]);
    rides.prepare(3000); // leaving DD cannot change the queued jobs
    reads = 0;
    expected = east;
    assert(step() && Loader::takeModel(a, model) && !Loader::takeModel(a, model));
    expected = west;
    cancelReading = b;
    assert(step() && Loader::poll(b) == LoadStatus::Invalid);
    cancelReading = kNoTicket;
    expected = RidePreview::kBoat;
    reject = true; // staged parser failure falls back to the ordinary loader
    assert(step() && Loader::takeModel(c, model) && reads == 3);
    reject = false;
    checkBakedCar(rides, 3000);

    rides.prepare(1000);
    LoadTicket full[Loader::kSlots];
    for (auto& ticket : full) {
        ticket = Loader::requestModel("busy");
        assert(ticket);
    }
    assert(!Loader::requestModel(RidePreview::kBoat, rides.boat) && rides.boat);
    for (auto ticket : full) Loader::cancel(ticket);
    c = Loader::requestModel(RidePreview::kBoat, rides.boat);
    assert(c && !rides.boat);
    Loader::cancel(c);
    assert(!step() && Loader::poll(c) == LoadStatus::Invalid);
    a = Loader::requestModel(east, rides.piers[0]);
    expected = east;
    assert(a && step() && Loader::poll(a) == LoadStatus::Ready);
    Loader::cancel(a);
    b = Loader::requestModel(west, rides.piers[1]);
    assert(b);
    Loader::shutdown();
    assert(Loader::poll(b) == LoadStatus::Invalid);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const auto zones = fs::canonical(argv[1]);
    char dir[] = "/tmp/tt-rides.XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    const fs::path target("sdmc:/3ds/toontown3ds/data/zones");
    fs::create_directories(target.parent_path());
    fs::create_directory_symlink(zones, target);
    const auto audio = target.parent_path() / "audio";
    fs::create_directory_symlink(zones.parent_path() / "audio", audio);
    auto sounds = [](unsigned zone, int expected) {
        PlaygroundSounds preview;
        preview.prepare(zone);
        int count = 0;
        for (int i = 0; i < 3; ++i)
            if (preview.swim[i].matches(PlaygroundSounds::kWater[i])) ++count;
        const auto list = PlaygroundSounds::ambient(zone);
        for (int i = 0; i < list.count; ++i)
            if (preview.outside[i].matches(list.paths[i])) ++count;
        assert(count == expected);
    };
    sounds(1000, 0);
    RidePreview rides;
    rides.prepare(1000); // SD mode, even with all files present
    assert(!rides.trolley && !rides.piers[0] && !rides.piers[1] && !rides.boat);
    tt::data::bundled = true;
    sounds(1000, 4);
    sounds(2000, 0);
    sounds(3000, 3);
    sounds(5000, 4);
    sounds(6000, 3);
    sounds(1101, 0);
    assert(fs::remove(audio));
    for (auto zone : {1000, 3000, 4000, 5000, 9000}) {
        rides.prepare(zone, 2000);
        assert(bool(rides.boat) == (zone == 1000));
        checkBakedCar(rides, zone);
        rides.prepare(zone, zone);
        assert(!rides.trolley);
        if (zone == 1000) assert(rides.boat && rides.piers[0] && rides.piers[1]);
    }
    rides.prepare(1000);
    checkCar(rides, 5000, false); // exact destination
    for (auto zone : {0, 2000, 1100, 2520, 6000, 8000, 11000}) {
        rides.prepare(1000);
        rides.prepare(zone);
        assert(!rides.trolley && !rides.piers[0] && !rides.piers[1] && !rides.boat);
    }
    checkTickets();
    // Replace only the temporary symlink. The original bake stays read-only.
    assert(fs::remove(target) && fs::create_directory(target));
    rides.prepare(1000);
    checkCar(rides, 1000, false);
    auto file = [](const char* name, size_t size, unsigned version) {
        FILE* f = std::fopen(name, "wb");
        assert(f && std::fwrite("TTM1", 1, 4, f) == 4 && std::fputc(version, f) != EOF);
        assert(!std::fclose(f) && !truncate(name, size));
    };
    char path[80];
    RidePreview::trolleyPath(1000, path);
    file(path, 256 * 1024 + 1, 1);
    file(RidePreview::kBoat, 64 * 1024 + 1, 1);
    file(RidePreview::kPiers[0], 32 * 1024 + 1, 1);
    file(RidePreview::kPiers[1], 32 * 1024, 1);
    rides.prepare(1000);
    assert(!rides.trolley && !rides.boat && !rides.piers[0] && rides.piers[1]);
    checkCar(rides, 1000, false);
    file(path, 304512, 1);
    rides.prepare(1000);
    checkCar(rides, 1000, false);
    file(path, 256 * 1024, 1);
    rides.prepare(1000);
    checkCar(rides, 1000, true);
    rides.prepare(1000);
    checkCar(rides, 1000, true, true);
    rides.prepare(1000);
    cursorUnavailable = true;
    checkCar(rides, 1000, false);
    cursorUnavailable = false;
    file(path, 256 * 1024, 2);
    rides.prepare(1000);
    assert(rides.trolley);
    checkCar(rides, 1000, false); // pooled meshes need the regular pool resolver
    file(path, 5, 1);
    rides.prepare(1000);
    checkCar(rides, 1000, false); // incomplete header
    assert(!chdir("/"));
    fs::remove_all(dir);
    std::puts("Ride preview: trolley, piers, boat, fallback, retarget, queue ownership and limits PASS");
}
