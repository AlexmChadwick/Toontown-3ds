// Exercise the production startup hook with page and contiguous allocation limits.
#include <cassert>
#include <cstdio>
#include "core/memory.cpp"

u32 __ctru_heap, __ctru_linear_heap;
char* fake_heap_start;
char* fake_heap_end;
void mappableInit(u32, u32) {}

using namespace tt::mem;
constexpr u32 mib = 1024 * 1024;
static u32 remaining, heapLimit, linearLimit, committed;
static bool unknown;
int svcGetResourceLimitLimitValues(s64* value, Handle, int*, int) {
    *value = 64 * mib;
    return 0;
}
int svcGetResourceLimitCurrentValues(s64* value, Handle, int*, int) {
    if (unknown) return -1;
    *value = 64 * mib - remaining;
    return 0;
}
int svcControlMemory(u32* out, u32, int, u32 bytes, int op, MemPerm) {
    assert(bytes && !(bytes % 4096) && bytes <= 24 * mib);
    const bool linear = op == MEMOP_ALLOC_LINEAR;
    if (bytes > (linear ? linearLimit : heapLimit) || bytes > remaining - committed) return -1;
    committed += bytes;
    *out = linear ? 0x14000000 : OS_HEAP_AREA_BEGIN;
    return 0;
}
static HeapReport boot(u32 available, u32 heap = kHeapBudget, u32 linear = kLinearBudget) {
    remaining = available + 256 * 1024;
    committed = 0;
    heapLimit = heap;
    linearLimit = linear;
    __ctru_heap_size = kHeapBudget;
    __ctru_linear_heap_size = kLinearBudget;
    gAllocFailures = 0;
    __system_allocateHeaps();
    auto report = heapReport();
    assert(report.heap + report.linear == committed);
    assert(bool(report.heap) == bool(__ctru_heap) && bool(report.linear) == bool(__ctru_linear_heap));
    return report;
}
int main() {
    for (u32 available = 4096; available <= 60 * mib; available += 4096) {
        const auto report = boot(available);
        assert(!report.allocFailures && committed <= available);
        assert((report.heap >= kMinHeap && report.linear >= kMinLinear) ==
               (available >= kMinHeap + kMinLinear));
        if (available >= 48 * mib) assert(committed == 48 * mib);
    }
    auto report = boot(33 * mib, kMinHeap, kMinLinear);
    assert(report.heap == kMinHeap && report.linear == kMinLinear && report.allocFailures == 6);
    report = boot(48 * mib, 0, 0);
    assert(!committed && report.allocFailures == 48);
    unknown = true;
    report = boot(48 * mib);
    assert(!report.remainingAtBoot && committed == 48 * mib);
    puts("PASS boot split, kernel retries and unavailable resource counters");
}
