// Small shared background loader for single baked files (.ttm models, .tta clips).
//
// A fixed pool of slots; the loader thread (prio 0x31, core 0, like ToonCache's) reads a
// queued file into the slot's STAGING Model/Anim; the main thread polls the ticket and
// swaps the staging object into its own (Model::swap / Anim::swap, no GPU work, no
// allocation). Draw nothing until ready.
//
// Linear memory: Model::load / Anim::load take tt::mem::LinearGuard themselves around the
// short alloc/free calls and never hold it across file IO, so the main thread's own
// linear allocations (audio, UI, toon cache) interleave safely.
//
// Main thread only: request*, poll, take*, cancel. Tickets carry a generation, so a stale
// ticket (already taken or cancelled) is simply invalid.
#pragma once

#include <3ds.h>
#include <memory>

#include "core/model_snapshot.h"
#include "render/anim.h"
#include "render/model.h"

namespace tt::world {

using LoadTicket = u32; // 0 = invalid
constexpr LoadTicket kNoTicket = 0;

enum class LoadStatus : u8 { Invalid, Pending, Ready, Failed };

class AssetLoader {
public:
    static constexpr int kSlots = 24; // fixed queue: one cchar spawn needs 5

    // Starts the thread (idempotent). Optional callers can check availability first.
    static void init();
    static bool available();
    // Cancels everything and joins the thread. Call before the linear heap is torn down.
    static void shutdown();

    // Queue a file; kNoTicket when every slot is busy (try again next frame).
    // With no worker, stage this file synchronously under the same ticket.
    static LoadTicket requestModel(const char* path);
    // Transfer matching bytes only when a slot accepts this exact path.
    // A queued or in-flight ticket owns the bytes through cancellation.
    static LoadTicket requestModel(const char* path, data::ModelSnapshot& snapshot);
    static LoadTicket requestAnim(const char* path);
    // Optional SD lookahead, serviced after model and animation requests.
    // No ticket without a running worker. takeOpen transfers the descriptor
    // to the caller, or returns -1. Cancel any ticket that was not taken.
    static LoadTicket requestOpen(const char* path);

    // A read-only destination test on the same low-priority queue. The
    // worker receives only a zone number, never a reference to live state.
    using ZoneCheck = bool (*)(u32);
    static LoadTicket requestZoneCheck(u32 zone, ZoneCheck check);
    static int takeOpen(LoadTicket t);

    // Optional small-file read, same low priority as an open. One sound
    // lookahead owns the ticket. The main thread allocates the backing
    // store and the slot retains it through in-flight cancellation.
    struct FileBytes {
        std::unique_ptr<u8[]> data;
        size_t size = 0;
        static constexpr size_t capacity = 256 * 1024 + 512;
    };
    static LoadTicket requestRead(const char* path);
    static bool takeRead(LoadTicket t, FileBytes& out);

    // Optional stream lookahead at the same priority. On success the caller
    // owns both the exact count-byte buffer and the descriptor positioned
    // immediately after it. On -1, out is unchanged and the ticket can
    // still be cancelled. A short file fails the request.
    static constexpr size_t kMaxPrefixBytes = 64 * 1024;
    static LoadTicket requestPrefix(const char* path, size_t count);
    static int takePrefix(LoadTicket t, FileBytes& out);

    static LoadStatus poll(LoadTicket t);
    // Ready -> moves the staged data into `dst` and frees the ticket. `dst` must be empty:
    // its old contents would land in the freed slot (and only be released by that slot's
    // next load). Failed tickets are freed by cancel().
    static bool takeModel(LoadTicket t, render::Model& dst);
    static bool takeAnim(LoadTicket t, render::Anim& dst);
    // Frees the ticket; a load in flight is discarded by the loader thread.
    static void cancel(LoadTicket t);

    // Number of queued + loading slots (debug).
    static int pending();
};

} // namespace tt::world
