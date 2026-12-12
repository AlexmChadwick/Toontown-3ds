#include "world/hood.h"
#include "quest/quest_text.h"
#include <cassert>
#include <cstring>

int main() {
    using tt::world::hoodOf;
    using tt::quest::placeTitle;
    assert(!strcmp(placeTitle(2742), "Loopy Lane"));
    assert(!placeTitle(0));
    for (unsigned i = 0; i < tt::quest::kNumZoneTitles; ++i) {
        const auto& row = tt::quest::kZoneTitles[i];
        if (row.zone % 1000 < 500) continue;
        const char* title = tt::quest::str(row.title);
        const char* expected = *title ? title : placeTitle(tt::quest::branchZone(row.zone));
        const char* actual = placeTitle(row.zone);
        if (expected) assert(actual && *actual && !strcmp(actual, expected));
        else assert(!actual);
    }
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
