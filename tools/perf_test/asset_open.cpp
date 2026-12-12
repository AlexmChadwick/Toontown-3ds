// Drive the real worker one job at a time. Intercept open only to observe
// descriptor ownership and exercise cancellation before the worker publishes.
#include "world/asset_loader.h"
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

using namespace tt::world;
using Loader = AssetLoader;
static int observed = -1;
static bool redirected = false;
static LoadTicket cancelDuringOpen = kNoTicket;

static int observedOpen(const char* name, int flags) {
    assert(flags == O_RDONLY);
    if (!strcmp(name, "romfs:/data/audio/missing.tsnd")) {
        redirected = true;
        return -1;
    }
    assert(strcmp(name, "sdmc:/3ds/toontown3ds/data/audio/missing.tsnd"));
    observed = open(name, flags);
    if (cancelDuringOpen) Loader::cancel(cancelDuringOpen);
    return observed;
}

#define open observedOpen
#include "world/asset_loader.cpp"
#undef open

void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}

static void checkClosed() {
    assert(observed >= 0 && fcntl(observed, F_GETFD) == -1 && errno == EBADF);
}

int main() {
    char path[] = "/tmp/asset-open.XXXXXX";
    int file = mkstemp(path);
    assert(file >= 0 && write(file, "x", 1) == 1 && close(file) == 0);
    assert(!Loader::requestOpen(path)); // no worker
    Loader::init();
    tt::data::bundled = true;
    auto missingAudio = Loader::requestOpen("sdmc:/3ds/toontown3ds/data/audio/missing.tsnd");
    assert(missingAudio && step() && redirected && Loader::poll(missingAudio) == LoadStatus::Failed);
    Loader::cancel(missingAudio);
    tt::data::bundled = false;
    char longName[113];
    memset(longName, 'x', sizeof(longName) - 1);
    longName[112] = 0;
    assert(!Loader::requestOpen(nullptr) && !Loader::requestOpen("") && !Loader::requestOpen(longName));

    auto first = Loader::requestOpen(path);
    auto model = Loader::requestModel("model.ttm");
    auto queued = Loader::requestOpen(path);
    auto anim = Loader::requestAnim("clip.tta");
    assert(Loader::pending() == 4 && Loader::takeOpen(first) == -1);
    assert(step() && Loader::poll(model) == LoadStatus::Ready && Loader::takeOpen(model) == -1);
    assert(step() && Loader::poll(anim) == LoadStatus::Ready && observed == -1);
    Loader::cancel(model);
    Loader::cancel(anim);
    assert(step() && Loader::poll(first) == LoadStatus::Ready && Loader::poll(queued) == LoadStatus::Pending);
    Loader::cancel(queued);
    assert(!step());
    int owned = Loader::takeOpen(first);
    assert(owned >= 0 && owned == observed && Loader::takeOpen(first) == -1);

    auto next = Loader::requestOpen(path);
    assert(next != first && step());
    Loader::cancel(first);
    assert(Loader::takeOpen(first) == -1 && Loader::poll(next) == LoadStatus::Ready);
    Loader::cancel(next);
    checkClosed();
    assert(Loader::takeOpen(next) == -1);

    cancelDuringOpen = Loader::requestOpen(path);
    assert(step() && Loader::poll(cancelDuringOpen) == LoadStatus::Invalid);
    checkClosed();
    cancelDuringOpen = kNoTicket;

    LoadTicket full[Loader::kSlots];
    for (auto& t : full) { t = Loader::requestModel("busy"); assert(t); }
    assert(!Loader::requestOpen(path));
    for (auto t : full) Loader::cancel(t);
    auto last = Loader::requestOpen(path);
    assert(step() && Loader::poll(last) == LoadStatus::Ready);
    assert(unlink(path) == 0);
    Loader::shutdown();
    checkClosed();
    char byte;
    assert(read(owned, &byte, 1) == 1 && byte == 'x' && close(owned) == 0);
    Loader::init();
    auto missing = Loader::requestOpen(path);
    Loader::cancel(last);
    assert(missing != last && Loader::poll(last) == LoadStatus::Invalid);
    assert(step() && Loader::poll(missing) == LoadStatus::Failed && Loader::takeOpen(missing) == -1);
    Loader::cancel(missing);
    assert(Loader::poll(missing) == LoadStatus::Invalid && !step());
    Loader::shutdown();
}
