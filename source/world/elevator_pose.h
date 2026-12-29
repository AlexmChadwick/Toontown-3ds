#pragma once

#include <cstdint>
#include <cstring>

namespace tt::world {

// ElevatorUtils uses Panda's easeOut for both directions. The normal
// cab takes two seconds. HQ models carry their own durations in THQ.
inline float doorProgress(float seconds, float duration) {
    if (seconds <= 0.0f) return 0.0f;
    if (seconds >= duration) return 1.0f;
    const float t = seconds / duration;
    return t * (3.0f - t * t) * 0.5f;
}

// ElevatorUtils.getRideElevatorInterval, normal cab. The downward and
// upward offsets ease out. Each return to the centre is linear.
inline float rideHeight(uint32_t start, uint32_t frame) {
    const float t = int32_t(frame - start) / 1000.0f;
    if (t < 1) return 4 - .2f * doorProgress(t - .5f, .5f);
    if (t < 1.5f) return 3.8f + .4f * (t - 1);
    if (t < 3) return 4 + .2f * doorProgress(t - 2.5f, .5f);
    return t < 4 ? 4.2f - .2f * (t - 3) : 4;
}

inline float elevatorOpen(const char* state, uint32_t start, uint32_t frame,
                          float openSeconds = 2.0f, float closeSeconds = 2.0f) {
    const float seconds = int32_t(frame - start) / 1000.0f;
    if (!strcmp(state, "opening")) return doorProgress(seconds, openSeconds);
    if (!strcmp(state, "closing")) return 1.0f - doorProgress(seconds, closeSeconds);
    return !strcmp(state, "waitEmpty") || !strcmp(state, "waitCountdown") ? 1.0f : 0.0f;
}

// DistributedSuitInterior finishes the entrance interval on exit. The
// entrance stays open through battle. enterResting closes it.
inline float entranceOpen(const char* state, uint32_t start, uint32_t frame) {
    if (strcmp(state, "Elevator"))
        return !strcmp(state, "Battle") || !strcmp(state, "BattleDone") || !strcmp(state, "ReservesJoining")
                   ? 1.0f : 0.0f;
    // Wait and lerp durations in getRideElevatorInterval total four seconds.
    return doorProgress(int32_t(frame - start) / 1000.0f - 4.0f, 2.0f);
}

// Reserves leave through the exit cab. It stays open until Battle resumes,
// then waits SUIT_LEAVE_ELEVATOR_TIME before the normal two-second close.
inline float reserveDoorOpen(bool closing, uint32_t start, uint32_t frame) {
    const float seconds = int32_t(frame - start) / 1000.0f;
    return closing ? 1.0f - doorProgress(seconds - 2.0f, 2.0f) : doorProgress(seconds, 2.0f);
}

// DistributedSuitInterior.setElevatorLights. Only existing floors have a light.
inline float floorLight(int index, int floor, int count) {
    if (index < 0 || index >= count || index >= 5) return 0.0f;
    return index == floor ? 1.0f : 0.5f;
}

} // namespace tt::world
