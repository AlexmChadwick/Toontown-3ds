#pragma once

#include "ui/tabs.h"

namespace tt::ui {

// Persistent UI-controlled settings the game reads each frame.
struct State {
    int tab = kTabMap;
    bool stereo = true; // follows the 3D slider (one eye at 0); Options page can turn it off
    int stressToons = 0; // extra toon instances for the M1.6 stress test
    int colorTarget = 0; // 0 body, 1 shirt, 2 shorts
    int bodyColor = 17;  // index into kToonColors (ToonDNA.allColorsList)
    int shirtColor = 2;
    int bottomColor = 18;
    // Map tab teleport: hood zone id the player tapped (main clears it), 0 = none.
    unsigned teleportRequest = 0;
    bool teleportFromMap = false; // the request came from the Map: send checkTeleportAccess first
    bool playgroundRequest = false; // resolve against the live place
    bool homeRequest = false;
    // Chat tab: SpeedChat goes to this toon as a whisper (0 = say it out loud).
    unsigned whisperTo = 0;
    bool debugOverlay = false;
    int lodBias = 0;
    int musicVol = 80;
    int sfxVol = 100;
    bool quitRequested = false;
    // Groups page commands, consumed once by the main loop. 0 means nothing to send.
    uint8_t groupsCmd = 0;
    uint8_t groupsKind = 0;
    uint8_t groupsTarget = 0;
    uint32_t groupsId = 0;
    bool infoButtonPressed = false; // the info panel's button (Context::infoButton) was pressed
};

} // namespace tt::ui
