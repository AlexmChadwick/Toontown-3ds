#include "world/hood.h"
#include <cassert>

int main() {
    using tt::world::hoodOf;
    // ToontownGlobals.HoodHierarchy, including every possible visgroup and block.
    const struct { unsigned street, playground; } streets[] = {
        {2100, 2000}, {2200, 2000}, {2300, 2000},
        {1100, 1000}, {1200, 1000}, {1300, 1000},
        {5100, 5000}, {5200, 5000}, {5300, 5000},
        {4100, 4000}, {4200, 4000}, {4300, 4000},
        {3100, 3000}, {3200, 3000}, {3300, 3000},
        {9100, 9000}, {9200, 9000},
    };
    for (auto [street, playground] : streets) {
        for (unsigned n = 0; n < 100; ++n) {
            assert(hoodOf(street + n) == playground);
            assert(hoodOf(street + 500 + n) == playground);
        }
    }
    assert(hoodOf(0) == 0);
    assert(hoodOf(20501) == 2000);
    assert(hoodOf(22221) == 2000);
    assert(hoodOf(23999) == 8000);
    assert(hoodOf(60999) == 2000);
    assert(hoodOf(61000) == 61000);
}
