#pragma once

// Issue #35: the story script can submit a fresh companion outfit roughly every
// 300 ms even after a successful Kind-3 removal. The scene watcher only retries
// three times and doesn't run for standalone controls. Refuse external applies
// while OStim owns the wardrobe, but let its asynchronous changes complete.
#include "types.h"

#ifndef OSTIM_PENGVIN
#include "hook_stub.h"
#include <iterator>

namespace ostim::outfit_guard {
using hooks::job_hook::JobStubPage;
using hooks::job_hook::Slot;

// GTA VI 1.0.2.1. Copy whole instructions only, before RIP-relative addressing.
inline constexpr uint32_t kEcsOffset = 0x9C;
inline constexpr uint8_t requestEntry[] = {
    0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xEC,0x80,0,0,0,0x48,0x89,0xCF
};
inline constexpr uint8_t outfitEntry[] = {
    0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xEC,8,1,0,0
};

// Reuse the job slot's trampoline, chain handling and reload protocol. These
// callbacks replace the call and decide whether to forward to the trampoline.
template<bool EightArgs>
inline void build(JobStubPage* h, uint64_t magic, uintptr_t target, size_t len, uint64_t chain) {
    using namespace hooks::pose_hook;
    hooks::job_hook::buildJobStub(h, magic, target, len, chain);
    uint8_t* p = h->stub;
    constexpr uint8_t frame = EightArgs ? 0x48 : 0x28;
    emitBytes(p, {0x48,0x83,0xEC,frame}); // sub rsp, frame
    emitBytes(p, {0xF0,0xFF,0x05}); emitRel32(p, &h->inFlight);
    emitBytes(p, {0x48,0x8B,0x05}); emitRel32(p, &h->activeHook);
    emitBytes(p, {0x48,0x85,0xC0,0x75,0x07}); // if detached, call original
    emitBytes(p, {0x48,0x8B,0x05}); emitRel32(p, &h->tramp);
    if constexpr (EightArgs) {
        // Copy args 5..8 from caller stack to outgoing stack above shadow space.
        emitBytes(p, {0x0F,0x10,0x44,0x24,0x70, 0x0F,0x10,0x8C,0x24,0x80,0,0,0});
        emitBytes(p, {0x0F,0x11,0x44,0x24,0x20, 0x0F,0x11,0x4C,0x24,0x30});
    }
    emitBytes(p, {0xFF,0xD0,0xF0,0xFF,0x0D}); emitRel32(p, &h->inFlight);
    emitBytes(p, {0x48,0x83,0xC4,frame,0xC3});
    constexpr uint8_t allocSmall = ((frame / 8 - 1) << 4) | 2;
    const uint8_t unwind[] = {1,4,1,0,4,allocSmall,0,0};
    std::memcpy(h->unwind, unwind, sizeof(unwind));
    h->rf.EndAddress = h->rf.BeginAddress + static_cast<DWORD>(p - h->stub);
}

inline Slot request{"__OSTIMGTA_REQ_APPLY_V1", 0x315145524754534FULL, 0x027782F0,
                    sizeof(requestEntry), requestEntry, nullptr, build<false>};
inline Slot outfit{"__OSTIMGTA_OUTFIT_V1", 0x3154554F4754534FULL, 0x02778520,
                   sizeof(outfitEntry), outfitEntry, nullptr, build<true>};

// Kind-3 requests can complete out of order, on another thread. Keep the full
// handle until completion, and expire abandoned requests after 15 seconds.
struct Request {
    std::atomic<uint64_t> ticket{}; // submission tick (high), request handle (low)
    std::atomic<uint64_t> owner{}; // ECS handle (high), completion thread (low)

    static bool expired(uint64_t value) {
        return !value || GetTickCount() - DWORD(value >> 32) >= 15000;
    }
};
// Script handles and scene membership belong to the script fiber. Engine
// callbacks only read the published CPed/ECS pair and atomic request state.
struct Actor {
    Ped handle{};
    bool scene = false;
    std::atomic<uintptr_t> cped{};
    std::atomic<uint32_t> ecs{};
    Request pending[8];

    void clear() {
        cped.store(0);
        handle = {};
        for (auto& r : pending) r.ticket.store(0);
    }
};
inline Actor actors[16]; // room for a full eight-actor cast plus standalone controls
inline bool (*inScene)(Ped) = nullptr;

inline Actor* find(uintptr_t ped) {
    if (ped) for (auto& a : actors) if (a.cped.load() == ped) return &a;
    return nullptr;
}

inline void release(Ped ped) {
    for (auto& a : actors) if (a.handle == ped) a.clear();
}

inline void hold(Ped ped, uintptr_t cped, uint32_t ecs, bool scene) {
    Actor* slot = nullptr;
    for (auto& a : actors) {
        if (a.handle == ped || a.cped.load() == cped) {
            if (a.handle == ped && a.cped.load() == cped && a.ecs.load() == ecs) {
                a.scene = scene;
                return; // staged changes may still have requests in flight
            }
            a.clear();
        }
        if (!slot && !a.handle.valid()) slot = &a;
    }
    if (!slot) return; // leave existing guards and the scene retry fallback intact
    slot->handle = ped;
    slot->scene = scene;
    slot->ecs.store(ecs);
    slot->cped.store(cped);
}

inline Request* remember(uintptr_t ped, uint32_t ecs, uint32_t id) {
    auto* actor = find(ped);
    if (!actor || ecs != actor->ecs.load()) return nullptr;
    for (auto& r : actor->pending) {
        if (r.owner.load() || !Request::expired(r.ticket.load())) continue;
        r.ticket.store((uint64_t(GetTickCount()) << 32) | id);
        return &r;
    }
    actor->clear(); // fail open rather than block our own change
    return nullptr;
}

using RequestFn = uint8_t (*)(uintptr_t, uint32_t, uintptr_t, uintptr_t);
using OutfitFn = uint8_t (*)(uintptr_t, uintptr_t, uint8_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

inline uint64_t completionOwner(uint32_t ecs) {
    return (uint64_t(ecs) << 32) | GetCurrentThreadId();
}

inline uint8_t applyRequest(uintptr_t ped, uint32_t id, uintptr_t ok, uintptr_t fail) {
    auto orig = reinterpret_cast<RequestFn>(request.stub->tramp);
    auto* actor = find(ped);
    if (!actor) return orig(ped, id, ok, fail);
    const auto owner = completionOwner(actor->ecs.load());
    for (auto& r : actor->pending) {
        auto ticket = r.ticket.load();
        if (uint32_t(ticket) != id || Request::expired(ticket)) continue;
        uint64_t idle = 0;
        if (!r.owner.compare_exchange_strong(idle, owner)) continue;
        // Streaming completion synchronously invokes APPLY_OUTFIT on this thread.
        __try {
            if (r.ticket.compare_exchange_strong(ticket, 0)) return orig(ped, id, ok, fail);
        } __finally {
            r.owner.store(0);
        }
    }
    return orig(ped, id, ok, fail);
}

inline uint8_t applyOutfit(uintptr_t ped, uintptr_t look, uint8_t mode, uintptr_t d,
                           uintptr_t e, uintptr_t f, uintptr_t g, uintptr_t i) {
    // Fail open on unreadable or recycled CPeds.
    auto* actor = find(ped);
    uint32_t ecs{};
    if (actor && hooks::guardedPeek(ped + kEcsOffset, &ecs, sizeof(ecs)) &&
        ecs && ecs == actor->ecs.load() && ped == actor->cped.load()) {
        const auto owner = completionOwner(ecs);
        const bool own = std::any_of(std::begin(actor->pending), std::end(actor->pending),
                                     [owner](const Request& r) { return r.owner.load() == owner; });
        if (!own) return 0; // normal engine refusal, caller releases the request
    }
    return reinterpret_cast<OutfitFn>(outfit.stub->tramp)(ped, look, mode, d, e, f, g, i);
}

inline bool install(uintptr_t base) {
    using namespace hooks::job_hook;
    if (!installSlot(request, base, reinterpret_cast<JobCallback>(&applyRequest))) return false;
    if (installSlot(outfit, base, reinterpret_cast<JobCallback>(&applyOutfit))) return true;
    detachSlot(request, 0, true);
    return false;
}

inline void shutdown(bool terminating) {
    hooks::job_hook::detachSlot(outfit, 0, !terminating);
    hooks::job_hook::detachSlot(request, 0, !terminating);
    for (auto& a : actors) a.clear();
}
} // namespace ostim::outfit_guard
#else
namespace ostim::outfit_guard {
inline void release(Ped) {}
}
#endif
