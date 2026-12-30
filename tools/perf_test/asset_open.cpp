// Drive the real worker one job at a time. Observe descriptor ownership,
// short reads and cancellation before the worker publishes.
#include "world/asset_loader.h"
#include "world/exit_probe.h"
#include "audio/sfx_stage.h"
#include <vector>
#include <new>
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
static size_t readLimit = 0;
static bool failRead = false;

// Count the preview buffers, the loader's only array allocations.
static unsigned buffers;
static bool failBuffer = false;
void* operator new[](size_t size, const std::nothrow_t&) noexcept {
    ++buffers;
    return failBuffer ? nullptr : malloc(size);
}
void operator delete[](void* p) noexcept { free(p); }
void operator delete[](void* p, size_t) noexcept { free(p); }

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

static ssize_t limitedRead(int fd, void* data, size_t count) {
    if (failRead) { errno = EIO; return -1; }
    return read(fd, data, readLimit && count > readLimit ? readLimit : count);
}

#define open observedOpen
#define read limitedRead
#include "world/asset_loader.cpp"
#undef read
#undef open

void tt::crash::installForThisThread() {}
void tt::log::write(const char*, ...) {}

static void checkClosed() {
    assert(observed >= 0 && fcntl(observed, F_GETFD) == -1 && errno == EBADF);
}

static void checkPrefix(const char* path) {
    constexpr size_t count = 160 + 3 * 16416;
    std::vector<u8> data(Loader::kMaxPrefixBytes);
    for (size_t i = 0; i < data.size(); ++i) data[i] = u8(i * 11 + 7);
    const int file = open(path, O_WRONLY | O_TRUNC);
    assert(file >= 0 && write(file, data.data(), data.size()) == ssize_t(data.size()) && close(file) == 0);
    assert(!Loader::requestPrefix(path, 0) && !Loader::requestPrefix(path, data.size() + 1));
    Loader::FileBytes out;
    auto ticket = Loader::requestPrefix(path, count);
    auto cue = Loader::requestRead(path);
    auto model = Loader::requestModel("model.ttm");
    assert(ticket && cue && model && Loader::takePrefix(ticket, out) == -1);
    assert(step() && Loader::poll(model) == LoadStatus::Ready);
    Loader::cancel(model);
    readLimit = 257;
    assert(step() && Loader::poll(ticket) == LoadStatus::Ready && Loader::poll(cue) == LoadStatus::Pending);
    readLimit = 0;
    assert(!Loader::takeRead(ticket, out) && Loader::takeOpen(ticket) == -1);
    int fd = Loader::takePrefix(ticket, out);
    assert(fd >= 0 && fd == observed && out.size == count && !memcmp(data.data(), out.data.get(), count));
    assert(lseek(fd, 0, SEEK_CUR) == off_t(count));
    assert(step() && Loader::takePrefix(cue, out) == -1);
    Loader::cancel(cue);
    auto exact = Loader::requestPrefix(path, data.size());
    assert(exact && step() && Loader::poll(exact) == LoadStatus::Ready);
    Loader::cancel(ticket);
    assert(Loader::takePrefix(ticket, out) == -1 && Loader::poll(exact) == LoadStatus::Ready);
    Loader::cancel(exact);
    checkClosed();
    u8 next;
    assert(read(fd, &next, 1) == 1 && next == data[count] && close(fd) == 0);
    assert(out.size == count && !memcmp(data.data(), out.data.get(), count));

    auto queued = Loader::requestPrefix(path, count);
    Loader::cancel(queued);
    assert(!step() && Loader::takePrefix(queued, out) == -1);
    cancelDuringOpen = Loader::requestPrefix(path, count);
    assert(step() && Loader::poll(cancelDuringOpen) == LoadStatus::Invalid);
    checkClosed();
    cancelDuringOpen = kNoTicket;
    auto error = Loader::requestPrefix(path, count);
    failRead = true;
    assert(step() && Loader::poll(error) == LoadStatus::Failed && Loader::takePrefix(error, out) == -1);
    failRead = false;
    checkClosed();
    Loader::cancel(error);
    assert(truncate(path, count - 1) == 0);
    auto shortFile = Loader::requestPrefix(path, count);
    assert(step() && Loader::poll(shortFile) == LoadStatus::Failed && Loader::takePrefix(shortFile, out) == -1);
    checkClosed();
    Loader::cancel(shortFile);
    assert(Loader::poll(shortFile) == LoadStatus::Invalid && out.size == count);
}

// Read real short effects through the worker, close the descriptor,
// then exercise the regular TSND parser and foreground publication path.
static bool compareCue(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f);
    tt::audio::SfxPrefix prefix;
    assert(tt::audio::readSfxPrefix(f, prefix));
    const auto& h = prefix.header;
    if (h.channels!=1 || h.numBlocks!=1 || h.blockBytes>256*1024) {
        fclose(f);
        return false;
    }
    std::vector<u8> expected(h.blockBytes);
    assert(fread(expected.data(),1,expected.size(),f)==expected.size());
    fclose(f);
    auto ticket = Loader::requestRead(path);
    assert(ticket && step());
    Loader::FileBytes b;
    assert(Loader::takeRead(ticket,b));
    checkClosed();
    tt::audio::SfxStage stage;
    stage.queue("test.tsnd");
    stage.file = fmemopen(b.data.get(),b.size,"rb");
    assert(stage.file);
    setvbuf(stage.file,nullptr,_IONBF,0);
    while (!stage.ready()) {
        assert(stage.advance([](const auto& header) { return static_cast<u8*>(malloc(header.blockBytes)); }));
    }
    assert(!stage.file && !memcmp(&prefix,&stage.prefix,sizeof(prefix)));
    b = {};
    u8* data = stage.release();
    assert(!memcmp(data,expected.data(),expected.size()));
    free(data);
    return true;
}

// Drive the same queue used by audio and models. Each invocation stands
// for the original live file test, on either the caller or the worker.
static unsigned checks;
static u32 checkedZone;
static bool installed;
static ExitProbe* cancelDuringCheck;
static bool checkZone(u32 zone) {
    ++checks;
    checkedZone = zone;
    if (cancelDuringCheck) cancelDuringCheck->cancel();
    return installed;
}

static void checkExits() {
    ExitProbe probe;
    installed = true;
    assert(!Loader::requestZoneCheck(0, checkZone) && !Loader::requestZoneCheck(2519, nullptr));
    assert(probe.due(0));
    probe.approach(2000, 2519, 0, checkZone);
    assert(!probe.due(99) && probe.due(100) && !checks);
    auto visible = Loader::requestModel("visible");
    assert(step() && !checks && Loader::poll(visible) == LoadStatus::Ready);
    Loader::cancel(visible);
    assert(step() && checks == 1 && checkedZone == 2519);
    probe.approach(2000, 2519, 100, checkZone);
    assert(!step() && probe.available(2000, 2519, 150, checkZone) && checks == 1);
    // Consumed exactly once. A miss must still see a new installation.
    installed = false;
    assert(!probe.available(2000, 2519, 151, checkZone) && checks == 2);
    probe.approach(2000, 2519, 200, checkZone);
    assert(step() && checks == 3);
    installed = true;
    assert(probe.available(2000, 2519, 350, checkZone) && checks == 4);
    for (int miss = 0; miss < 4; ++miss) {
        const unsigned before = checks;
        installed = true;
        probe.approach(2000, 2519, 400, checkZone);
        if (miss != 0) assert(step());
        installed = false;
        const u32 from = miss == 1 ? 2100 : 2000;
        const u32 to = miss == 2 ? 2132 : 2519;
        assert(!probe.available(from, to, miss == 3 ? 1901 : 500, checkZone));
        assert(checkedZone == to && checks == before + (miss ? 2 : 1) && !step());
    }
    probe.approach(2000, 2519, 10, checkZone);
    probe.approach(2000, 2132, 110, checkZone);
    assert(step() && checkedZone == 2132 && !step());
    probe.approach(2000, 2132, 1800, checkZone);
    assert(!step()); // expired while remaining nearby
    probe.approach(2000, 0, 1900, checkZone);
    assert(!step());
    cancelDuringCheck = &probe;
    probe.approach(2000, 2519, 2000, checkZone);
    assert(step() && !Loader::pending());
    cancelDuringCheck = nullptr;
    installed = true;
    probe.approach(2000, 2519, 0xffffffd0u, checkZone);
    const unsigned before = checks;
    assert(!probe.due(0) && probe.due(100) && step());
    assert(probe.available(2000, 2519, 100, checkZone) && checks == before + 1);
    puts("Exit availability: priority, one-use match, retarget, cancellation, expiry and fallback passed");
}

int main(int argc, char** argv) {
    char path[] = "/tmp/asset-open.XXXXXX";
    int file = mkstemp(path);
    assert(file >= 0 && write(file, "x", 1) == 1 && close(file) == 0);
    assert(!Loader::requestOpen(path)); // no worker
    assert(!Loader::requestPrefix(path, 1));
    assert(!Loader::requestZoneCheck(2519, checkZone));
    Loader::init();
    checkExits();
    tt::data::bundled = true;
    auto missingAudio = Loader::requestOpen("sdmc:/3ds/toontown3ds/data/audio/missing.tsnd");
    assert(missingAudio && step() && redirected && Loader::poll(missingAudio) == LoadStatus::Failed);
    Loader::cancel(missingAudio);
    tt::data::bundled = false;
    char longName[113];
    memset(longName, 'x', sizeof(longName) - 1);
    longName[112] = 0;
    assert(!Loader::requestOpen(nullptr) && !Loader::requestOpen("") && !Loader::requestOpen(longName));
    assert(!Loader::requestPrefix(nullptr, 1) && !Loader::requestPrefix("", 1) && !Loader::requestPrefix(longName, 1));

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

    // A staged read and a descriptor are distinct. Neither may consume
    // the other's ticket. The bytes outlive both cancellation and reuse.
    Loader::FileBytes fileBytes;
    auto content = Loader::requestRead(path);
    assert(content && step() && Loader::poll(content) == LoadStatus::Ready);
    checkClosed();
    assert(Loader::takeOpen(content) == -1 && Loader::takeRead(content, fileBytes));
    assert(fileBytes.size == 1 && fileBytes.data[0] == 'x');
    assert(!Loader::takeRead(content,fileBytes));
    auto readNext = Loader::requestRead(path);
    Loader::cancel(readNext);
    assert(!step() && !Loader::takeRead(readNext,fileBytes));
    cancelDuringOpen = Loader::requestRead(path);
    assert(step() && Loader::poll(cancelDuringOpen) == LoadStatus::Invalid);
    checkClosed();
    cancelDuringOpen = kNoTicket;
    readNext = Loader::requestRead(path);
    assert(step());
    Loader::cancel(readNext);
    assert(fileBytes.size == 1 && fileBytes.data[0] == 'x');
    auto onlyOpen = Loader::requestOpen(path);
    assert(step() && !Loader::takeRead(onlyOpen,fileBytes) && Loader::takePrefix(onlyOpen,fileBytes) == -1);
    Loader::cancel(onlyOpen);
    checkClosed();
    char other[] = "/tmp/asset-read.XXXXXX";
    int empty = mkstemp(other);
    assert(empty >= 0);
    for (int size : {0, int(Loader::FileBytes::capacity), int(Loader::FileBytes::capacity+1)}) {
        assert(ftruncate(empty, size) == 0);
        auto large = Loader::requestRead(other);
        assert(large && step() && Loader::poll(large) == LoadStatus::Failed);
        checkClosed();
        Loader::cancel(large);
    }
    assert(close(empty) == 0);
    checkPrefix(other);
    assert(unlink(other) == 0);

    LoadTicket full[Loader::kSlots];
    for (auto& t : full) { t = Loader::requestModel("busy"); assert(t); }
    buffers = 0;
    assert(!Loader::requestOpen(path) && !Loader::requestRead(path) && !Loader::requestPrefix(path, 1));
    assert(!Loader::requestPrefix(path, Loader::kMaxPrefixBytes) && !buffers);
    // One free slot is enough, and a failed allocation must leave it free.
    Loader::cancel(full[7]);
    failBuffer = true;
    assert(!Loader::requestRead(path) && !Loader::requestPrefix(path, 1) && buffers == 2);
    failBuffer = false;
    full[7] = Loader::requestRead(path);
    assert(full[7] && buffers == 3 && !Loader::requestPrefix(path, 1) && buffers == 3);
    ExitProbe blocked;
    const unsigned before = checks;
    blocked.approach(2000, 2519, 0, checkZone);
    assert(blocked.available(2000, 2519, 100, checkZone) && checks == before + 1);
    for (auto t : full) Loader::cancel(t);
    auto last = Loader::requestOpen(path);
    assert(step() && Loader::poll(last) == LoadStatus::Ready);
    int lastOpen = observed;
    auto lastPrefix = Loader::requestPrefix(path, 1);
    assert(step() && Loader::poll(lastPrefix) == LoadStatus::Ready);
    assert(unlink(path) == 0);
    Loader::shutdown();
    checkClosed();
    assert(fcntl(lastOpen, F_GETFD) == -1 && errno == EBADF);
    char byte;
    assert(read(owned, &byte, 1) == 1 && byte == 'x' && close(owned) == 0);
    Loader::init();
    assert(Loader::takePrefix(lastPrefix, fileBytes) == -1);
    auto missing = Loader::requestOpen(path);
    Loader::cancel(last);
    assert(missing != last && Loader::poll(last) == LoadStatus::Invalid);
    assert(step() && Loader::poll(missing) == LoadStatus::Failed && Loader::takeOpen(missing) == -1);
    Loader::cancel(missing);
    assert(Loader::poll(missing) == LoadStatus::Invalid && !step());
    int compared=0;
    for (int i=1;i<argc;++i) compared+=compareCue(argv[i]);
    if (argc>1) {
        assert(compared);
        printf("Worker reads matched %d short sound effects\n",compared);
    }
    Loader::shutdown();

    // Required models and clips must settle without an external pump.
    // Optional lookahead stays disabled until the worker returns.
    failLoaderThread = true;
    Loader::init();
    assert(!Loader::available() && !Loader::requestOpen(path) && !Loader::requestRead(path));
    assert(!Loader::requestPrefix(path, 12));
    assert(!blocked.due(200) && !Loader::requestZoneCheck(2519, checkZone));
    for (int i = 0; i < Loader::kSlots * 2; ++i) {
        const auto m = Loader::requestModel("stage");
        const auto a = Loader::requestAnim("neutral");
        assert(m && a && !Loader::pending());
        assert(Loader::poll(m) == LoadStatus::Ready && Loader::poll(a) == LoadStatus::Ready);
        tt::render::Model stage;
        tt::render::Anim neutral;
        assert(Loader::takeModel(m, stage));
        if (i % 2) Loader::cancel(a);
        else assert(Loader::takeAnim(a, neutral));
        assert(Loader::poll(m) == LoadStatus::Invalid && Loader::poll(a) == LoadStatus::Invalid);
    }
    Loader::shutdown();
    failLoaderThread = false;
    Loader::init();
    const auto restored = Loader::requestModel("worker");
    assert(Loader::available() && Loader::poll(restored) == LoadStatus::Pending);
    assert(step() && Loader::poll(restored) == LoadStatus::Ready);
    Loader::shutdown();
}
