// Main-thread stall watchdog. A small thread (prio 0x28, above the main thread so a busy
// loop cannot starve it; it sleeps 500 ms between looks) logs and flushes when no frame has
// begun for 3 s while VBlank is live: the last profiler section the main thread finished
// and whether it sits in a GPU wait. The log is otherwise flushed only when a line is
// written, so a hung main thread used to leave nothing after its last buffered second.
#pragma once

#include <cstdint>

namespace tt::watchdog {

#ifdef __3DS__
void start();
void stop();
// Main thread, once per frame.
void beat();
#else
inline void start() {}
inline void stop() {}
inline void beat() {}
#endif

} // namespace tt::watchdog
