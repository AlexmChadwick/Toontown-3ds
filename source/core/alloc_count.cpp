#include "core/alloc_count.h"

#include <reent.h>
#include <cstddef>

namespace {

struct _reent* gMainReent = nullptr;
uint32_t gMain = 0;
uint32_t gOther = 0;

inline void count(struct _reent* r) {
    if (r == gMainReent) {
        __atomic_fetch_add(&gMain, 1u, __ATOMIC_RELAXED);
    } else {
        __atomic_fetch_add(&gOther, 1u, __ATOMIC_RELAXED);
    }
}

} // namespace

extern "C" {

void* __real__malloc_r(struct _reent* r, size_t n);
void* __real__calloc_r(struct _reent* r, size_t n, size_t sz);
void* __real__realloc_r(struct _reent* r, void* p, size_t n);
void* __real__memalign_r(struct _reent* r, size_t align, size_t n);

void* __wrap__malloc_r(struct _reent* r, size_t n) {
    count(r);
    return __real__malloc_r(r, n);
}

void* __wrap__calloc_r(struct _reent* r, size_t n, size_t sz) {
    count(r);
    return __real__calloc_r(r, n, sz);
}

void* __wrap__realloc_r(struct _reent* r, void* p, size_t n) {
    count(r);
    return __real__realloc_r(r, p, n);
}

void* __wrap__memalign_r(struct _reent* r, size_t align, size_t n) {
    count(r);
    return __real__memalign_r(r, align, n);
}

} // extern "C"

namespace tt::alloc {

void init() { gMainReent = _REENT; }

Counts counts() {
    Counts c;
    c.main = __atomic_load_n(&gMain, __ATOMIC_RELAXED);
    c.other = __atomic_load_n(&gOther, __ATOMIC_RELAXED);
    return c;
}

} // namespace tt::alloc
