// MSVC x64: cl /std:c++20 /EHa /Isrc /Isdk tests\test_outfit_guard.cpp user32.lib
#include "outfit_guard.h"
#include <cassert>
#include <thread>

using namespace ostim::outfit_guard;

static uint8_t forward(uintptr_t, uintptr_t look, uint8_t mode, uintptr_t d,
                       uintptr_t e, uintptr_t f, uintptr_t g, uintptr_t i) {
    assert(look == 2 && mode == 3 && d == 4 && e == 5 && f == 6 && g == 7 && i == 8);
    return 42;
}

static uint8_t dress(uintptr_t ped) {
    return reinterpret_cast<OutfitFn>(&outfit.stub->stub[0])(ped, 2, 3, 4, 5, 6, 7, 8);
}

static uint8_t complete(uintptr_t ped, uint32_t, uintptr_t ok, uintptr_t fail) {
    assert(ok == 11 && fail == 12);
    std::thread other([=] { assert(dress(ped) == 0); });
    other.join();
    return dress(ped);
}

static void mock(Slot& slot, uintptr_t orig, void* callback) {
    slot.stub = static_cast<JobStubPage*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT,
                                                      PAGE_EXECUTE_READWRITE));
    assert(slot.stub);
    slot.build(slot.stub, slot.magic, reinterpret_cast<uintptr_t>(slot.origBytes), slot.patchLen, orig);
    slot.stub->activeHook = callback;
    FlushInstructionCache(GetCurrentProcess(), slot.stub, 4096);
}

int main() {
    mock(outfit, reinterpret_cast<uintptr_t>(forward), reinterpret_cast<void*>(applyOutfit));
    mock(request, reinterpret_cast<uintptr_t>(complete), reinterpret_cast<void*>(applyRequest));
    uint32_t actor[40]{};
    auto ped = reinterpret_cast<uintptr_t>(actor);
    auto submit = reinterpret_cast<RequestFn>(&request.stub->stub[0]);
    const Ped partner{1, 2};
    actor[39] = 77;
    hold(partner, ped, 77, true);
    assert(dress(ped) == 0 && dress(ped + 4) == 42);
    uint32_t second[40]{};
    second[39] = 88;
    auto other = reinterpret_cast<uintptr_t>(second);
    hold(Ped{3, 4}, other, 88, true);
    assert(!remember(ped, 78, 1)); // recycled actor cannot register a request
    remember(ped, 77, 1);
    remember(ped, 77, 9);
    hold(partner, ped, 77, true);
    assert(submit(other, 9, 11, 12) == 0);
    assert(submit(ped, 2, 11, 12) == 0);
    assert(submit(ped, 9, 11, 12) == 42);
    assert(submit(ped, 9, 11, 12) == 0);
    assert(submit(ped, 1, 11, 12) == 42);
    auto& pending = find(ped)->pending;
    pending[0].owner.store(completionOwner(76)); // previous actor still completing
    assert(dress(ped) == 0);
    pending[0].owner.store(0);
    actor[39]++;
    assert(dress(ped) == 42); // recycled CPed
    actor[39]--;
    release(partner);
    assert(dress(ped) == 42 && dress(other) == 0);
    hold(partner, ped, 77, true);
    shutdown(false);
    hold(partner, ped, 77, true);
    assert(dress(ped) == 42); // detached stub still chains
    assert(!request.stub->inFlight && !outfit.stub->inFlight);
    VirtualFree(request.stub, 0, MEM_RELEASE);
    VirtualFree(outfit.stub, 0, MEM_RELEASE);
}
