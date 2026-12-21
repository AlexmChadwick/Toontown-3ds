#pragma once

#include <cstdint>

namespace tt::game {

enum class FrontScreen : uint8_t { Title, Connecting, Pick, Make, TutorialChoice, Entering, Error };
enum class MenuTrack : uint8_t { None, Theme, Create, World };

struct MenuMusic {
    MenuTrack playing = MenuTrack::None;
    MenuTrack preview = MenuTrack::None;
};

// Only one low-priority music ticket fits alongside the room preview.
// The title can enter offline immediately. A picker or creator can
// enter online only after the server acknowledges the selected Toon.
constexpr MenuMusic menuMusic(FrontScreen screen) {
    using Track = MenuTrack;
    switch (screen) {
    case FrontScreen::Title:
    case FrontScreen::Entering:
        return {Track::Theme, Track::World};
    case FrontScreen::Make:
        return {Track::Create, Track::Theme};
    case FrontScreen::Error:
        return {Track::Theme, Track::None};
    default:
        return {Track::Theme, Track::Create};
    }
}

} // namespace tt::game
