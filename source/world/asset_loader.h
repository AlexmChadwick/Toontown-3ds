// Small shared background loader for single baked files (.ttm models, .tta clips, .jnt tracks,
// whole small data files).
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

#include "render/anim.h"
#include "render/model.h"
#include "world/jnt_track.h"

namespace tt::world {

using LoadTicket = u32; // 0 = invalid
constexpr LoadTicket kNoTicket = 0;

enum class LoadStatus : u8 { Invalid, Pending, Ready, Failed };

class AssetLoader {
public:
    static constexpr int kSlots = 24; // fixed queue: one cchar spawn needs 5

    // Starts the thread (idempotent). Without a thread the work runs from pump().
    static void init();
    // Cancels everything and joins the thread. Call before the linear heap is torn down.
    static void shutdown();

    // Queue a file; kNoTicket when every slot is busy (try again next frame).
    static LoadTicket requestModel(const char* path);
    static LoadTicket requestAnim(const char* path);
    static LoadTicket requestJnt(const char* path);
    // A whole file (at most 1 MiB) into a heap buffer; see world/file_ahead.h.
    static LoadTicket requestBytes(const char* path);
    // The front of a file: `headBytes` (at most 128) first, then `sizer(head, fileSize)` more
    // bytes in total (0: just the head). At most 1 MiB. See Zone::prefetch.
    using HeadSizer = u32 (*)(const uint8_t* head, u32 fileSize);
    static LoadTicket requestHead(const char* path, u32 headBytes, HeadSizer sizer);
    // Whether a file exists (one SD stat on the loader thread); see Place::probeExitsNear.
    static LoadTicket requestExists(const char* path);

    static LoadStatus poll(LoadTicket t);
    // Ready -> moves the staged data into `dst` and frees the ticket. `dst` must be empty:
    // its old contents would land in the freed slot (and only be released by that slot's
    // next load). Failed tickets are freed by cancel().
    static bool takeModel(LoadTicket t, render::Model& dst);
    static bool takeAnim(LoadTicket t, render::Anim& dst);
    static bool takeJnt(LoadTicket t, JntTrack& dst);
    // Ready -> the caller owns `data` (free()); nullptr with size 0 when the file is absent.
    static bool takeBytes(LoadTicket t, uint8_t*& data, u32& size);
    // Ready -> the caller owns `data` (free()), `size` bytes from the start of a `fileSize`
    // byte file; nullptr with size 0 when the file is absent.
    static bool takeHead(LoadTicket t, uint8_t*& data, u32& size, u32& fileSize);
    static bool takeExists(LoadTicket t, bool& exists);
    // Frees the ticket; a load in flight is discarded by the loader thread.
    static void cancel(LoadTicket t);
    // Read ahead, then needed now: takes `t` into the empty `dst`, waiting up to `maxMs` for a
    // read still in flight; otherwise (no ticket, failed, too slow) frees it and reads `path` on
    // this thread as before. Clears `t`. False when `dst` is still empty.
    static bool finishModel(LoadTicket& t, render::Model& dst, const char* path, u32 maxMs = 2000);

    // Number of queued + loading slots (debug).
    static int pending();
};

} // namespace tt::world
