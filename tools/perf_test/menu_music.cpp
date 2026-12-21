#include "game/menu_music.h"

#include <cassert>

int main() {
    using namespace tt::game;
    using S = FrontScreen;
    using T = MenuTrack;
    auto expect = [](S page, T active, T next) {
        const auto cues = menuMusic(page);
        assert(cues.playing == active && cues.preview == next);
    };
    assert(waitForTheme(T::Theme, false, false, 0));
    assert(waitForTheme(T::Theme, false, false, 299));
    assert(!waitForTheme(T::Theme, false, false, 300));
    assert(!waitForTheme(T::Theme, false, true, 2));
    assert(!waitForTheme(T::Theme, true, false, 1));
    assert(!waitForTheme(T::Create, false, false, 1));
    expect(S::Title, T::Theme, T::World);
    expect(S::Connecting, T::Theme, T::Create);
    expect(S::Pick, T::Theme, T::Create);
    expect(S::Make, T::Create, T::Theme);
    expect(S::TutorialChoice, T::Theme, T::Create); // B returns to Make
    expect(S::Entering, T::Theme, T::World);
    expect(S::Error, T::Theme, T::None);
    // Selecting a Toon must replace the preview without restarting the theme.
    assert(menuMusic(S::Pick).playing == menuMusic(S::Entering).playing);
    assert(menuMusic(S::Make).preview == menuMusic(S::Entering).playing);
}
