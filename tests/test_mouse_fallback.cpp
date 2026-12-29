// tests/test_mouse_fallback.cpp — Regression test for WndProc mouse-wheel fallback
// Ensures:
//   1) Raw Input registrations (e.g. truekeys / larp-more-better / suspect) are never touched.
//   2) Inactive wheel capture is 100% pass-through to original WndProc.
//   3) Active fallback captures WM_MOUSEWHEEL deltas and suppresses original WndProc weapon scroll.
//   4) Primary Raw Input recent timestamp prevents double-counting.
//   5) Hot-reload (uninstall -> chained sibling WndProc messages -> reinstall) reuses StubPage cleanly.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "hook_stub.h"

using namespace ostim;

namespace {

static int g_origWheelCalls = 0;
static int g_origWheelSum   = 0;
static int g_origUser1Calls = 0;
static int g_siblingCalls   = 0;
static WNDPROC g_siblingPrev = nullptr;

static LRESULT CALLBACK origTestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEWHEEL) {
        ++g_origWheelCalls;
        g_origWheelSum += static_cast<SHORT>(HIWORD(wp));
        return 42;
    }
    if (msg == WM_USER + 1) {
        ++g_origUser1Calls;
        return 99;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK siblingSubclassWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ++g_siblingCalls;
    return CallWindowProcW(g_siblingPrev, hwnd, msg, wp, lp);
}

static std::vector<RAWINPUTDEVICE> snapshotRawInput() {
    UINT count = 0;
    UINT r = GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE));
    assert(r == 0 || r == static_cast<UINT>(-1));
    if (count == 0) return {};
    std::vector<RAWINPUTDEVICE> out(count);
    UINT got = GetRegisteredRawInputDevices(out.data(), &count, sizeof(RAWINPUTDEVICE));
    assert(got == count);
    return out;
}

static void fail(const char* msg) {
    std::fprintf(stderr, "FAIL: %s\n", msg);
    std::exit(1);
}

#define CHECK(cond, msg) do { if (!(cond)) fail(msg); } while (0)

}  // namespace

int main() {
    const HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc   = &origTestWndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = L"OStimMouseFallbackTestWnd";
    if (!RegisterClassW(&wc)) fail("RegisterClassW failed");

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"OStimMouseFallbackTest",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        100, 100, 640, 480,
        nullptr, nullptr, hInst, nullptr);
    if (!hwnd) fail("CreateWindowExW failed");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);

    // Pump initial creation/paint messages.
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Register Raw Input for generic mouse (simulates truekeys / larp-more-better / suspect / SDL3).
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage     = 0x02;
    rid.dwFlags     = RIDEV_INPUTSINK;
    rid.hwndTarget  = hwnd;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        fail("RegisterRawInputDevices failed");
    }
    const auto beforeRid = snapshotRawInput();
    CHECK(beforeRid.size() == 1, "Expected exactly 1 registered Raw Input device before install");
    CHECK(beforeRid[0].usUsagePage == 0x01 && beforeRid[0].usUsage == 0x02 &&
          beforeRid[0].dwFlags == RIDEV_INPUTSINK && beforeRid[0].hwndTarget == hwnd,
          "Unexpected initial Raw Input registration");

    // Install hooks.
    hooks::kb_filter::install();
    CHECK(hooks::kb_filter::isLlMouseInstalled(), "isLlMouseInstalled() must be true after install");

    hooks::kb_filter::setWheelCapture(true);
    (void)hooks::kb_filter::consumeWheelDelta();
    hooks::kb_filter::setWheelCapture(false);

    // Assert 1: GetRegisteredRawInputDevices() must be bit-for-bit identical.
    const auto afterRid = snapshotRawInput();
    CHECK(afterRid.size() == beforeRid.size(), "Raw Input device count changed after install!");
    CHECK(std::memcmp(afterRid.data(), beforeRid.data(),
                      beforeRid.size() * sizeof(RAWINPUTDEVICE)) == 0,
          "Raw Input registration was altered by kb_filter::install()!");
    std::printf("[PASS] Assert 1: Raw Input registrations untouched\n");

    // Assert 2: Inactive wheel capture is 100% pass-through.
    g_origWheelCalls = 0;
    g_origWheelSum   = 0;
    LRESULT resPass = SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<SHORT>(120))), 0);
    CHECK(resPass == 42, "Inactive WM_MOUSEWHEEL should return original WndProc result");
    CHECK(g_origWheelCalls == 1 && g_origWheelSum == 120, "Inactive WM_MOUSEWHEEL did not reach original WndProc");
    CHECK(hooks::kb_filter::consumeWheelDelta() == 0, "Inactive WM_MOUSEWHEEL should not populate wheelDelta");
    std::printf("[PASS] Assert 2: Inactive wheel capture passes through cleanly\n");

    // Assert 3: Active fallback captures WM_MOUSEWHEEL (+120 and -240 -> net -120) and suppresses original.
    g_origWheelCalls = 0;
    g_origWheelSum   = 0;
    hooks::kb_filter::g_lastRawWheelMs.store(0, std::memory_order_relaxed);
    hooks::kb_filter::g_lastPeekWheelMs.store(0, std::memory_order_relaxed);
    hooks::kb_filter::g_lastWndWheelMs.store(0, std::memory_order_relaxed);
    const uint32_t cntBefore = hooks::kb_filter::g_llWheelCount.load(std::memory_order_relaxed);
    hooks::kb_filter::g_forceInputFallback.store(true, std::memory_order_relaxed);
    hooks::kb_filter::setWheelCapture(true);

    LRESULT r1 = SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<SHORT>(120))), 0);
    Sleep(35);  // Distinct tick beyond 20ms WM_INPUT/WM_MOUSEWHEEL dedup window
    LRESULT r2 = SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<SHORT>(-240))), 0);
    const int netDelta = hooks::kb_filter::consumeWheelDelta();
    const uint32_t cntAfter = hooks::kb_filter::g_llWheelCount.load(std::memory_order_relaxed);

    CHECK(r1 == 0 && r2 == 0, "Active WM_MOUSEWHEEL should be swallowed (return 0)");
    CHECK(g_origWheelCalls == 0, "Original WndProc should receive 0 WM_MOUSEWHEEL calls while capture is active");
    CHECK(netDelta == -120, "Expected net captured wheel delta == -120");
    CHECK((cntAfter - cntBefore) == 2u, "Expected g_llWheelCount to increment by 2");
    std::printf("[PASS] Assert 3: Active fallback captures wheel deltas & suppresses weapon scroll\n");

    // Assert 4: Primary Raw Input recent timestamp prevents double-counting.
    Sleep(35);
    hooks::kb_filter::g_forceInputFallback.store(false, std::memory_order_relaxed);
    hooks::kb_filter::g_lastRawWheelMs.store(GetTickCount64(), std::memory_order_relaxed);
    LRESULT r3 = SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<SHORT>(120))), 0);
    CHECK(r3 == 0, "Active WM_MOUSEWHEEL should still suppress original while zooming");
    CHECK(hooks::kb_filter::consumeWheelDelta() == 0, "Recent Raw Input wheel must prevent fallback double-counting");
    std::printf("[PASS] Assert 4: Primary Raw Input timestamp deduplicates wheel events\n");

    // Assert 5: Hot-reload + chained sibling subclass safety.
    hooks::kb_filter::setWheelCapture(false);
    g_siblingPrev = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&siblingSubclassWndProc)));
    CHECK(g_siblingPrev != nullptr, "Failed to install sibling subclass on top of trampoline");

    hooks::kb_filter::StubPage* pageBefore = hooks::kb_filter::findExistingStubPage();
    CHECK(pageBefore != nullptr, "Expected StubPage to exist before uninstall");
    const uint32_t slotsBefore = pageBefore->count;

    // Simulate DLL unload: activeHook nulled, trampoline stays mapped and tail-jumps to origTestWndProc.
    hooks::kb_filter::uninstall(true);
    CHECK(!hooks::kb_filter::isLlMouseInstalled(), "isLlMouseInstalled() must be false after uninstall");

    g_origWheelCalls = 0;
    g_origWheelSum   = 0;
    g_origUser1Calls = 0;
    g_siblingCalls   = 0;
    LRESULT u1 = SendMessageW(hwnd, WM_USER + 1, 0, 0);
    LRESULT uw = SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<SHORT>(120))), 0);
    CHECK(u1 == 99 && g_origUser1Calls == 1, "WM_USER+1 did not pass through unloaded trampoline to original");
    CHECK(uw == 42 && g_origWheelCalls == 1 && g_origWheelSum == 120, "WM_MOUSEWHEEL did not pass through unloaded trampoline");
    CHECK(g_siblingCalls == 2, "Sibling subclass should have seen both messages");

    // Reinstall (simulating hot-reload): must reuse existing WndProc StubSlot cleanly.
    hooks::kb_filter::install();
    CHECK(hooks::kb_filter::isLlMouseInstalled(), "isLlMouseInstalled() must be true after hot-reload reinstall");
    CHECK(pageBefore->count == slotsBefore, "Hot-reload must reuse existing WndProc StubSlot without leaking slots");

    // Verify fallback capture works again after reinstall (and still passes through sibling subclass).
    Sleep(35);
    g_origWheelCalls = 0;
    hooks::kb_filter::g_forceInputFallback.store(true, std::memory_order_relaxed);
    hooks::kb_filter::g_lastRawWheelMs.store(0, std::memory_order_relaxed);
    hooks::kb_filter::g_lastPeekWheelMs.store(0, std::memory_order_relaxed);
    hooks::kb_filter::g_lastWndWheelMs.store(0, std::memory_order_relaxed);
    hooks::kb_filter::setWheelCapture(true);
    const int sibBefore = g_siblingCalls;
    LRESULT rr = SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<SHORT>(120))), 0);
    const int reloadedDelta = hooks::kb_filter::consumeWheelDelta();
    CHECK(rr == 0 && reloadedDelta == 120 && g_origWheelCalls == 0, "Fallback capture failed after hot-reload reinstall");
    CHECK(g_siblingCalls == sibBefore + 1, "Sibling subclass should remain in chain after reinstall");

    // Final Raw Input check after reload cycle.
    const auto finalRid = snapshotRawInput();
    CHECK(finalRid.size() == beforeRid.size() &&
          std::memcmp(finalRid.data(), beforeRid.data(),
                      beforeRid.size() * sizeof(RAWINPUTDEVICE)) == 0,
          "Raw Input registration changed after hot-reload cycle!");
    std::printf("[PASS] Assert 5: Hot-reload + chained sibling subclass safety verified\n");

    hooks::kb_filter::uninstall(true);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, hInst);
    std::printf("ALL 5 MOUSE FALLBACK TESTS PASSED!\n");
    return 0;
}
