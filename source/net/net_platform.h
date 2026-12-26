// Thin platform layer for the net code: monotonic time, a mutex, one thread and
// TCP sockets. The 3DS build uses libctru (soc:U BSD sockets, LightLock,
// threadCreate); the host build (tools/nettest) uses POSIX. Everything else in
// source/net is platform independent so the protocol code is testable on a PC.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#ifdef __3DS__
// The umbrella header: only it wraps libctru in extern "C".
#include <3ds.h>
#else
#include <pthread.h>
#endif

namespace tt::net::plat {

uint32_t nowMs();             // monotonic milliseconds (wraps after 49 days)
void sleepMs(uint32_t ms);

class Mutex {
public:
    Mutex();
    ~Mutex();
    void lock();
    void unlock();
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

private:
#ifdef __3DS__
    LightLock lock_;
#else
    pthread_mutex_t lock_;
#endif
};

class LockGuard {
public:
    explicit LockGuard(Mutex& m) : m_(m) { m_.lock(); }
    ~LockGuard() { m_.unlock(); }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;

private:
    Mutex& m_;
};

class Thread {
public:
    using Fn = void (*)(void*);
    // prio/core are only used on 3DS (0x18..0x3F, lower = more urgent).
    bool start(Fn fn, void* arg, int prio, int core, size_t stackSize);
    bool join(); // 3DS: bounded (500 ms); false = still running, leave its data alone
    bool running() const { return started_; }

private:
#ifdef __3DS__
    ::Thread thread_ = nullptr;
#else
    pthread_t thread_{};
#endif
    bool started_ = false;
};

// Socket service lifetime (soc:U on 3DS needs a 0x1000-aligned work buffer).
bool socketsInit();
void socketsExit();

// Blocking-with-timeout TCP connect; the returned socket is non-blocking.
// Returns -1 on failure; err then names the failing step, errno and poll revents
// ("Couldn't connect: connect-recheck errno 113 (revents 0x08)").
// abort (optional): polled every ~10 ms; set it to give up early (app exit).
int tcpConnect(const char* host, uint16_t port, uint32_t timeoutMs, const char** err,
               const std::atomic<bool>* abort = nullptr);
// Waits until the socket is readable (or, if wantWrite, writable). Returns a mask of
// kTcpReadable / kTcpWritable, 0 on timeout. Errors and hang-ups count as readable, so
// the next recv reports them.
constexpr int kTcpReadable = 1, kTcpWritable = 2;
int tcpWait(int fd, bool wantWrite, int timeoutMs);
// > 0 bytes moved; 0 would block; -1 closed by peer or error.
int tcpRecv(int fd, void* buf, int len);
int tcpSend(int fd, const void* buf, int len);
// Step + errno of the last tcpRecv / tcpSend failure ("recv errno 104"), "" if none.
const char* tcpLastIoError();
void tcpClose(int fd);

} // namespace tt::net::plat
