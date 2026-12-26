#include "ui/panel_owner.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using namespace tt::ui;

int main() {
    struct Panel {
        bool PanelRequests::*request;
        PanelOwner owner;
        const char* name;
    };
    constexpr Panel priority[] = {
        {&PanelRequests::battle, PanelOwner::Battle, "battle"},
        {&PanelRequests::purchase, PanelOwner::Purchase, "purchase"},
        {&PanelRequests::info, PanelOwner::Info, "trolley/minigame"},
        {&PanelRequests::talk, PanelOwner::Talk, "quest"},
        {&PanelRequests::clerk, PanelOwner::Clerk, "clerk"},
        {&PanelRequests::shop, PanelOwner::Shop, "shop"},
        {&PanelRequests::tailor, PanelOwner::Tailor, "tailor"},
        {&PanelRequests::closet, PanelOwner::Closet, "closet"},
        {&PanelRequests::fishing, PanelOwner::Fishing, "fishing"},
        {&PanelRequests::book, PanelOwner::Book, "book"},
    };
    constexpr unsigned count = sizeof(priority) / sizeof(priority[0]);
    for (unsigned mask = 0; mask < (1u << count); ++mask) {
        PanelRequests requests;
        PanelOwner expected = PanelOwner::Tabs;
        const char* name = "tabs";
        for (unsigned i = count; i > 0; --i) {
            const Panel& panel = priority[i - 1];
            if (mask & (1u << (i - 1))) {
                requests.*panel.request = true;
                expected = panel.owner;
                name = panel.name;
            }
        }
        const PanelOwner owner = choosePanel(requests);
        assert(owner == expected);
        assert(std::strcmp(panelName(owner), name) == 0);
    }
    std::puts("panel ownership: 1024 request combinations passed");
}
