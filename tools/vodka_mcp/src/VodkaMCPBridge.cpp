// tools/vodka_mcp/src/VodkaMCPBridge.cpp
// Standalone ViceHook .asi plugin providing a low-latency Named Pipe IPC bridge
// (\\.\pipe\VodkaMCPBridge) for external automation CLI and MCP server.
//
// Capabilities (v1.4.3):
//   - Full 128-bit entity IDs ("0xA:0xB") in STATUS & PEDS + SEH-guarded live bone world positions
//   - Drift-free scripted MCP camera (CAM_FRAME, CAM_SET, CAM_FOCUS, CAM_RELEASE) with skin-surface
//     macro DoF autofocus and wall/vehicle occlusion clamping (avoid_wall=1)
//   - Foliage-aware spatial recon (PROBE_POINT, SCAN_AREA, FIND_SPOT) + deterministic SET_TIME / SET_WEATHER
//   - Zero-focus in-process ViceHook KEY dispatch, timed KEY_HOLD (NtUserGetAsyncKeyState),
//     offscreen OVERLAY_SHOT capture, camera-forward BRING_NPC, and MEASURE_FPS telemetry
//
// Completely independent of OStimGTA.asi — works with any GTA VI / VODKA mod.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "main.h"
#include "nativecaller.h"
#include "natives.h"

namespace {

using namespace ostim;

static constexpr const wchar_t* kPipeName    = L"\\\\.\\pipe\\VodkaMCPBridge";
static constexpr const char*    kVersion     = "1.4.3";
static constexpr float          kPi          = 3.14159265358979323846f;
static constexpr float          kDeg2Rad     = kPi / 180.0f;
static constexpr float          kRad2Deg     = 180.0f / kPi;
static constexpr uint32_t       kBuild1021   = 1794606036u;
static constexpr uint32_t       kImage1021   = 0x0B06D000u;

// Verified GTA VI 1.0.2.1 RVAs for read-only live bone world position lookup (guarded by sig check + SEH).
static constexpr uint32_t kResolvePedRva = 0x0526E340u;
static constexpr uint32_t kBoneIndexRva  = 0x000746E0u;
static constexpr uint32_t kWorldPosRva   = 0x04FB4F10u;

static constexpr uint8_t kResolvePedSig[6] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
static constexpr uint8_t kBoneIndexSig[8]  = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
static constexpr uint8_t kWorldPosSig[8]   = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68, 0xC5, 0xF8};

// MSVC std::vector<KeyboardHandler> layout in ViceHook.dll (3 pointers: first, last, end)
struct VhHandlerVec {
    KeyboardHandler* first;
    KeyboardHandler* last;
    KeyboardHandler* end;
};

static VhHandlerVec* g_vhKeyVec = nullptr;
static bool          g_vhKeyVecTried = false;

static bool isReadableRange(const void* ptr, size_t bytes);

// =============================================================================
//  Zero-Focus Synthetic Key State Hold (win32u!NtUserGetAsyncKeyState detour)
//  Allows holding arbitrary VK keys (e.g. FreeCam WASD/QE/Arrows/Shift/Alt)
//  for timed durations completely in the background with zero focus steal,
//  zero OS input pollution, and automatic expiry + clean restore on unload.
// =============================================================================
struct SyntheticKeyHook {
    using NtAsyncKeyFn = SHORT(WINAPI*)(int);
    static constexpr size_t kPatchLen = 16;  // exact instruction boundary for win32u syscall stub (mov r10,rcx; mov eax,imm; test byte [7FFE0308],1)

    std::atomic<ULONGLONG> holdUntilMs[256]{};
    std::atomic<bool>      installed{false};
    std::atomic<LONG>      inFlight{0};
    uint8_t*               target = nullptr;
    uint8_t*               tramp  = nullptr;
    uint8_t                origBytes[kPatchLen]{};
};

static SyntheticKeyHook g_synthKey{};

static SHORT WINAPI synthNtUserGetAsyncKeyState(int vk) {
    g_synthKey.inFlight.fetch_add(1, std::memory_order_acquire);
    SHORT res = 0;
    if (vk >= 0 && vk < 256) {
        const ULONGLONG until = g_synthKey.holdUntilMs[vk].load(std::memory_order_relaxed);
        if (until != 0) {
            if (GetTickCount64() < until) {
                g_synthKey.inFlight.fetch_sub(1, std::memory_order_release);
                return static_cast<SHORT>(0x8000);
            }
            g_synthKey.holdUntilMs[vk].store(0, std::memory_order_relaxed);
        }
    }
    auto origFn = reinterpret_cast<SyntheticKeyHook::NtAsyncKeyFn>(g_synthKey.tramp);
    if (origFn) {
        res = origFn(vk);
    }
    g_synthKey.inFlight.fetch_sub(1, std::memory_order_release);
    return res;
}

static bool installSynthKeyHook() {
    if (g_synthKey.installed.load(std::memory_order_acquire)) return true;
    HMODULE w32u = GetModuleHandleW(L"win32u.dll");
    if (!w32u) w32u = LoadLibraryW(L"win32u.dll");
    if (!w32u) return false;
    auto* target = reinterpret_cast<uint8_t*>(GetProcAddress(w32u, "NtUserGetAsyncKeyState"));
    if (!target || !isReadableRange(target, SyntheticKeyHook::kPatchLen)) return false;

    // Verify clean standard Windows x64 syscall stub:
    //   0..2 : 4C 8B D1                 mov r10, rcx
    //   3..7 : B8 xx xx 00 00           mov eax, sysno
    //   8..15: F6 04 25 08 03 FE 7F 01  test byte ptr [7FFE0308h], 1
    if (!(target[0] == 0x4C && target[1] == 0x8B && target[2] == 0xD1 &&
          target[3] == 0xB8 && target[8] == 0xF6 && target[9] == 0x04 && target[10] == 0x25)) {
        logLine("[VodkaMCPBridge] NtUserGetAsyncKeyState prologue unexpected; skipping KEY_HOLD hook");
        return false;
    }

    auto* tramp = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) return false;

    std::memcpy(g_synthKey.origBytes, target, SyntheticKeyHook::kPatchLen);
    std::memcpy(tramp, g_synthKey.origBytes, SyntheticKeyHook::kPatchLen);
    // Trampoline tail: FF 25 00 00 00 00 <abs64 resumeAddr>
    tramp[SyntheticKeyHook::kPatchLen + 0] = 0xFF;
    tramp[SyntheticKeyHook::kPatchLen + 1] = 0x25;
    tramp[SyntheticKeyHook::kPatchLen + 2] = 0x00;
    tramp[SyntheticKeyHook::kPatchLen + 3] = 0x00;
    tramp[SyntheticKeyHook::kPatchLen + 4] = 0x00;
    tramp[SyntheticKeyHook::kPatchLen + 5] = 0x00;
    const uint64_t resumeAddr = reinterpret_cast<uint64_t>(target + SyntheticKeyHook::kPatchLen);
    std::memcpy(tramp + SyntheticKeyHook::kPatchLen + 6, &resumeAddr, 8);
    FlushInstructionCache(GetCurrentProcess(), tramp, 64);

    g_synthKey.target = target;
    g_synthKey.tramp  = tramp;

    uint8_t detour[SyntheticKeyHook::kPatchLen];
    std::memset(detour, 0x90, sizeof(detour));
    detour[0] = 0xFF; detour[1] = 0x25;
    detour[2] = 0x00; detour[3] = 0x00; detour[4] = 0x00; detour[5] = 0x00;
    const uint64_t hookAddr = reinterpret_cast<uint64_t>(&synthNtUserGetAsyncKeyState);
    std::memcpy(detour + 6, &hookAddr, 8);

    DWORD oldProt = 0;
    if (!VirtualProtect(target, SyntheticKeyHook::kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_synthKey.target = nullptr;
        g_synthKey.tramp  = nullptr;
        return false;
    }
    std::memcpy(target, detour, SyntheticKeyHook::kPatchLen);
    DWORD dummy = 0;
    VirtualProtect(target, SyntheticKeyHook::kPatchLen, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), target, SyntheticKeyHook::kPatchLen);

    g_synthKey.installed.store(true, std::memory_order_release);
    logLine("[VodkaMCPBridge] installed zero-focus KEY_HOLD hook on win32u!NtUserGetAsyncKeyState");
    return true;
}

static void clearAllSynthKeys() {
    for (int i = 0; i < 256; ++i) {
        g_synthKey.holdUntilMs[i].store(0, std::memory_order_relaxed);
    }
}

static void uninstallSynthKeyHook() {
    clearAllSynthKeys();
    if (!g_synthKey.installed.exchange(false, std::memory_order_acq_rel)) return;
    if (g_synthKey.target) {
        DWORD oldProt = 0;
        if (VirtualProtect(g_synthKey.target, SyntheticKeyHook::kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            std::memcpy(g_synthKey.target, g_synthKey.origBytes, SyntheticKeyHook::kPatchLen);
            DWORD dummy = 0;
            VirtualProtect(g_synthKey.target, SyntheticKeyHook::kPatchLen, oldProt, &dummy);
            FlushInstructionCache(GetCurrentProcess(), g_synthKey.target, SyntheticKeyHook::kPatchLen);
        }
    }
    for (int i = 0; i < 100 && g_synthKey.inFlight.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(1);
    }
    if (g_synthKey.tramp) {
        VirtualFree(g_synthKey.tramp, 0, MEM_RELEASE);
        g_synthKey.tramp = nullptr;
    }
    g_synthKey.target = nullptr;
}

static void dummyVerifyKeyHandler(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL) {}

static bool isReadableRange(const void* ptr, size_t bytes) {
    if (!ptr) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD p = mbi.Protect & 0xFF;
    const bool readable = (p == PAGE_READONLY || p == PAGE_READWRITE || p == PAGE_WRITECOPY ||
                           p == PAGE_EXECUTE_READ || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY);
    if (!readable || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const uintptr_t start = reinterpret_cast<uintptr_t>(ptr);
    const uintptr_t regEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return (start + bytes) <= regEnd;
}

static bool isExecutablePtr(uintptr_t addr) {
    if (addr < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD p = mbi.Protect & 0xFF;
    return (p == PAGE_EXECUTE || p == PAGE_EXECUTE_READ || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY) &&
           !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
}

// Pure-C SEH helpers for read-only bone world positions on GTA VI 1.0.2.1 (never hold C++ objects in __try!)
static uintptr_t g_gameBase     = 0;
static int       g_skelProbeSt  = 0;  // 0=uninit, 1=ready, -1=unavailable

static bool guardedReadPtr(uintptr_t addr, uintptr_t* out) {
    if (addr < 0x10000 || !out) return false;
    __try {
        *out = *reinterpret_cast<const uintptr_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool guardedMatchSigOrJump(uintptr_t addr, const uint8_t* sig, size_t len) {
    if (!isReadableRange(reinterpret_cast<const void*>(addr), len)) return false;
    uint8_t cur[16] = {};
    __try {
        std::memcpy(cur, reinterpret_cast<const void*>(addr), len);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (std::memcmp(cur, sig, len) == 0) return true;
    if (cur[0] == 0xE9 && len >= 5) {
        int32_t rel = 0;
        std::memcpy(&rel, cur + 1, 4);
        const uintptr_t dst = static_cast<uintptr_t>(static_cast<intptr_t>(addr + 5) + static_cast<intptr_t>(rel));
        return isExecutablePtr(dst);
    }
    return false;
}

static bool ensureBoneLookupReady() {
    if (g_skelProbeSt != 0) return g_skelProbeSt == 1;
    if (getGameVersion() != kBuild1021) {
        g_skelProbeSt = -1;
        return false;
    }
    g_gameBase = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_gameBase) {
        g_skelProbeSt = -1;
        return false;
    }
    const bool ok =
        guardedMatchSigOrJump(g_gameBase + kResolvePedRva, kResolvePedSig, sizeof(kResolvePedSig)) &&
        guardedMatchSigOrJump(g_gameBase + kBoneIndexRva,  kBoneIndexSig,  sizeof(kBoneIndexSig)) &&
        guardedMatchSigOrJump(g_gameBase + kWorldPosRva,   kWorldPosSig,   sizeof(kWorldPosSig));
    g_skelProbeSt = ok ? 1 : -1;
    if (ok) {
        logLine("[VodkaMCPBridge] live skeleton bone-world lookup active (GTA VI 1.0.2.1)");
    }
    return ok;
}

static uintptr_t guardedResolvePedRaw(const Entity* ent) {
    if (!g_gameBase || !ent) return 0;
    __try {
        return reinterpret_cast<uintptr_t(__fastcall*)(const void*)>(g_gameBase + kResolvePedRva)(ent);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static uintptr_t guardedGetSkelObjRaw(uintptr_t cped) {
    if (!g_gameBase || cped < 0x10000) return 0;
    uintptr_t vt = 0, fn = 0;
    if (!guardedReadPtr(cped, &vt) || vt < g_gameBase || vt >= g_gameBase + kImage1021) return 0;
    if (!guardedReadPtr(vt + 0xA8, &fn) || fn < g_gameBase || fn >= g_gameBase + kImage1021) return 0;
    __try {
        return reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(fn)(cped);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static int guardedBoneIndexRaw(uintptr_t skelObj, uint32_t hash) {
    if (!g_gameBase || skelObj < 0x10000) return -1;
    int idx = -1;
    __try {
        if (!reinterpret_cast<bool(__fastcall*)(uintptr_t, uint32_t, int*)>(
                g_gameBase + kBoneIndexRva)(skelObj, hash, &idx)) {
            idx = -1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        idx = -1;
    }
    return idx;
}

struct alignas(16) Vec4Aligned {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

static bool guardedBoneWorldPosRaw(uintptr_t skelObj, int boneIdx, Vector3* outPos) {
    if (!g_gameBase || skelObj < 0x10000 || boneIdx < 0 || !outPos) return false;
    Vec4Aligned v{};
    __try {
        reinterpret_cast<void(__fastcall*)(uintptr_t, Vec4Aligned*, int)>(
            g_gameBase + kWorldPosRva)(skelObj, &v, boneIdx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z)) return false;
    if (std::fabs(v.x) < 0.001f && std::fabs(v.y) < 0.001f && std::fabs(v.z) < 0.001f) return false;
    outPos->x = v.x;
    outPos->y = v.y;
    outPos->z = v.z;
    return true;
}

static bool getPedBoneByName(Ped ped, const char* boneName, Vector3& outPos) {
    if (!ped.valid() || !boneName || !*boneName || !ensureBoneLookupReady()) return false;
    const uintptr_t cped = guardedResolvePedRaw(&ped);
    if (cped < 0x10000) return false;
    const uintptr_t skelObj = guardedGetSkelObjRaw(cped);
    if (skelObj < 0x10000) return false;
    const int idx = guardedBoneIndexRaw(skelObj, joaat(boneName));
    if (idx < 0) return false;
    return guardedBoneWorldPosRaw(skelObj, idx, &outPos);
}

static bool verifyVhHandlerVec(VhHandlerVec* cand) {
    if (!isReadableRange(cand, sizeof(VhHandlerVec))) return false;
    auto countOf = [](VhHandlerVec* v) -> intptr_t {
        if (!v->first && !v->last) return 0;
        if (v->last < v->first || v->end < v->last) return -1;
        const intptr_t n = v->last - v->first;
        if (n < 0 || n > 128) return -1;
        return n;
    };
    const intptr_t before = countOf(cand);
    if (before < 0) return false;

    keyboardHandlerRegister(dummyVerifyKeyHandler);
    const intptr_t afterReg = countOf(cand);
    bool found = false;
    if (afterReg == before + 1 && isReadableRange(cand->first, static_cast<size_t>(afterReg) * sizeof(KeyboardHandler))) {
        for (intptr_t i = 0; i < afterReg; ++i) {
            if (cand->first[i] == dummyVerifyKeyHandler) {
                found = true;
                break;
            }
        }
    }
    keyboardHandlerUnregister(dummyVerifyKeyHandler);
    const intptr_t afterUnreg = countOf(cand);
    return found && (afterUnreg == before);
}

static VhHandlerVec* resolveVhKeyboardVec() {
    if (g_vhKeyVecTried) return g_vhKeyVec;
    g_vhKeyVecTried = true;

    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return nullptr;
    auto* fn = reinterpret_cast<const uint8_t*>(GetProcAddress(vh, "keyboardHandlerRegister"));
    if (!fn || !isReadableRange(fn, 192)) return nullptr;

    for (size_t i = 0; i + 7 <= 192; ++i) {
        if ((fn[i] == 0x48 || fn[i] == 0x4C) && fn[i + 1] == 0x8D && ((fn[i + 2] & 0xC7) == 0x05)) {
            int32_t disp = 0;
            std::memcpy(&disp, fn + i + 3, sizeof(disp));
            const uintptr_t target = reinterpret_cast<uintptr_t>(fn + i + 7) + static_cast<intptr_t>(disp);
            auto* cand = reinterpret_cast<VhHandlerVec*>(target);
            if (verifyVhHandlerVec(cand)) {
                g_vhKeyVec = cand;
                logLine("[VodkaMCPBridge] resolved ViceHook keyboard handler vector (zero-focus KEY ready)");
                return g_vhKeyVec;
            }
        }
    }
    logLine("[VodkaMCPBridge] WARNING: could not resolve ViceHook keyboard handler vector");
    return nullptr;
}

static std::atomic<bool> g_stopping{false};

static volatile char* g_vhOverlayShotFlag      = nullptr;
static bool           g_vhOverlayShotFlagTried = false;

static volatile char* resolveVhOverlayShotFlag() {
    if (g_vhOverlayShotFlagTried) return g_vhOverlayShotFlag;
    g_vhOverlayShotFlagTried = true;

    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return nullptr;
    const auto base = reinterpret_cast<uintptr_t>(vh);
    if (!isReadableRange(reinterpret_cast<const void*>(base), sizeof(IMAGE_DOS_HEADER))) return nullptr;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (!isReadableRange(nt, sizeof(IMAGE_NT_HEADERS)) || nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;

    const auto* secs = IMAGE_FIRST_SECTION(nt);
    const WORD nsec = nt->FileHeader.NumberOfSections;
    uintptr_t textS = 0, textE = 0, rdataS = 0, rdataE = 0, dataS = 0, dataE = 0;
    for (WORD i = 0; i < nsec; ++i) {
        const uintptr_t s = base + secs[i].VirtualAddress;
        const uintptr_t e = s + (secs[i].Misc.VirtualSize ? secs[i].Misc.VirtualSize : secs[i].SizeOfRawData);
        if (std::memcmp(secs[i].Name, ".text", 5) == 0)       { textS = s; textE = e; }
        else if (std::memcmp(secs[i].Name, ".rdata", 6) == 0) { rdataS = s; rdataE = e; }
        else if (std::memcmp(secs[i].Name, ".data", 5) == 0)  { dataS = s; dataE = e; }
    }
    if (!textS || !rdataS || !dataS) return nullptr;

    static constexpr char kMarker[] = "overlay: tracking game window %p (lazy ownerless overlay)";
    const size_t markerLen = sizeof(kMarker) - 1;
    uintptr_t markerAddr = 0;
    for (uintptr_t p = rdataS; p + markerLen <= rdataE; ++p) {
        if (std::memcmp(reinterpret_cast<const void*>(p), kMarker, markerLen) == 0) {
            markerAddr = p;
            break;
        }
    }
    if (!markerAddr) return nullptr;

    const auto* code = reinterpret_cast<const uint8_t*>(textS);
    const size_t codeLen = static_cast<size_t>(textE - textS);
    for (size_t i = 0; i + 7 <= codeLen; ++i) {
        if ((code[i] == 0x48 || code[i] == 0x4C) && code[i + 1] == 0x8D && ((code[i + 2] & 0xC7) == 0x05)) {
            int32_t disp = 0;
            std::memcpy(&disp, code + i + 3, sizeof(disp));
            const uintptr_t target = (textS + i + 7) + static_cast<intptr_t>(disp);
            if (target == markerAddr) {
                for (size_t j = i + 7; j + 7 <= codeLen && j < i + 40; ++j) {
                    if (code[j] == 0x0F && code[j + 1] == 0xB6 && ((code[j + 2] & 0xC7) == 0x05)) {
                        int32_t fdisp = 0;
                        std::memcpy(&fdisp, code + j + 3, sizeof(fdisp));
                        const uintptr_t flagAddr = (textS + j + 7) + static_cast<intptr_t>(fdisp);
                        if (flagAddr >= dataS && flagAddr < dataE) {
                            g_vhOverlayShotFlag = reinterpret_cast<volatile char*>(flagAddr);
                            logLine("[VodkaMCPBridge] resolved ViceHook overlayshot flag (zero-focus OVERLAY_SHOT ready)");
                            return g_vhOverlayShotFlag;
                        }
                    }
                }
            }
        }
    }
    logLine("[VodkaMCPBridge] WARNING: could not resolve ViceHook overlayshot flag");
    return nullptr;
}

static std::string handleOverlayShot() {
    volatile char* flag = resolveVhOverlayShotFlag();
    if (!flag) {
        return "{\"ok\":false,\"error\":\"ViceHook overlayshot flag unavailable\"}";
    }
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return "{\"ok\":false,\"error\":\"ViceHook.dll not found\"}";
    wchar_t modPath[MAX_PATH] = {};
    if (!GetModuleFileNameW(vh, modPath, MAX_PATH)) {
        return "{\"ok\":false,\"error\":\"GetModuleFileNameW failed\"}";
    }
    std::wstring modsDir(modPath);
    const size_t slash = modsDir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) modsDir.resize(slash);
    const std::wstring pngPath = modsDir + L"\\ViceOverlay.png";
    const std::wstring logPath = modsDir + L"\\ViceHook.log";

    DeleteFileW(pngPath.c_str());

    LONGLONG prevLogSize = 0;
    {
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(logPath.c_str(), GetFileExInfoStandard, &fad)) {
            LARGE_INTEGER li{};
            li.LowPart  = fad.nFileSizeLow;
            li.HighPart = static_cast<LONG>(fad.nFileSizeHigh);
            prevLogSize = li.QuadPart;
        }
    }

    InterlockedExchange8(flag, 1);

    // Wait up to 360ms for ViceHook overlay thread to consume the flag
    bool consumed = false;
    for (int i = 0; i < 24; ++i) {
        Sleep(15);
        if (g_stopping.load(std::memory_order_acquire)) break;
        if (*flag == 0) {
            consumed = true;
            break;
        }
    }
    if (!consumed) {
        InterlockedExchange8(flag, 0);
        return "{\"ok\":true,\"saved\":false,\"reason\":\"no_active_overlay\"}";
    }

    // Wait up to 480ms for ViceHook to finish flushing ViceOverlay.png and logging its coords
    int ox = 0, oy = 0, ow = 0, oh = 0;
    bool parsedCoords = false;
    bool notSaved = false;
    for (int i = 0; i < 32; ++i) {
        if (g_stopping.load(std::memory_order_acquire)) break;
        HANDLE hf = CreateFileW(logPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER sz{};
            if (GetFileSizeEx(hf, &sz) && sz.QuadPart > prevLogSize) {
                const LONGLONG delta = std::min<LONGLONG>(sz.QuadPart - prevLogSize, 16384);
                LARGE_INTEGER seekPos{};
                seekPos.QuadPart = sz.QuadPart - delta;
                if (SetFilePointerEx(hf, seekPos, nullptr, FILE_BEGIN)) {
                    std::string tail(static_cast<size_t>(delta), '\0');
                    DWORD nr = 0;
                    if (ReadFile(hf, tail.data(), static_cast<DWORD>(delta), &nr, nullptr) && nr > 0) {
                        tail.resize(nr);
                        const size_t pSaved = tail.rfind("overlay: saved ViceOverlay.png, ");
                        if (pSaved != std::string::npos) {
                            if (sscanf_s(tail.c_str() + pSaved,
                                         "overlay: saved ViceOverlay.png, %dx%d at %d,%d",
                                         &ow, &oh, &ox, &oy) == 4) {
                                parsedCoords = true;
                            }
                        } else if (tail.rfind("overlay: ViceOverlay.png not saved") != std::string::npos) {
                            notSaved = true;
                        }
                    }
                }
            }
            CloseHandle(hf);
        }
        if (notSaved) {
            return "{\"ok\":true,\"saved\":false,\"reason\":\"vicehook_not_saved\"}";
        }
        if (parsedCoords && GetFileAttributesW(pngPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            break;
        }
        Sleep(15);
    }

    if (GetFileAttributesW(pngPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return "{\"ok\":true,\"saved\":false,\"reason\":\"png_not_found\"}";
    }

    int u8len = WideCharToMultiByte(CP_UTF8, 0, pngPath.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string u8Path(u8len > 1 ? static_cast<size_t>(u8len - 1) : 0, '\0');
    if (u8len > 1) {
        WideCharToMultiByte(CP_UTF8, 0, pngPath.c_str(), -1, u8Path.data(), u8len, nullptr, nullptr);
    }
    std::string escPath;
    escPath.reserve(u8Path.size() + 16);
    for (char c : u8Path) {
        if (c == '\\' || c == '"') escPath.push_back('\\');
        escPath.push_back(c);
    }
    char buf[768];
    std::snprintf(buf, sizeof(buf),
                  "{\"ok\":true,\"saved\":true,\"path\":\"%s\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}",
                  escPath.c_str(), ox, oy, ow, oh);
    return buf;
}

static HMODULE           g_module     = nullptr;
static HANDLE            g_pipeThread = nullptr;
static HANDLE            g_stopEvent  = nullptr;
static HANDLE            g_reqEvent   = nullptr;
static HANDLE            g_respEvent  = nullptr;
static std::atomic<bool> g_pendingReload{false};
static std::atomic<bool> g_fiberTicked{false};
static ULONGLONG         g_startMs    = 0;

static std::mutex  g_cmdMutex;
static bool        g_hasPendingCmd = false;
static std::string g_pendingCmd;
static std::string g_cmdResponse;

static std::string toLowerCopy(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static std::string formatEntityId(Entity e) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "0x%llX:0x%llX",
                  static_cast<unsigned long long>(e.a),
                  static_cast<unsigned long long>(e.b));
    return buf;
}

static std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

static std::string jsonError(const std::string& msg) {
    return std::string("{\"ok\":false,\"error\":\"") + jsonEscape(msg) + "\"}";
}

static std::vector<std::string> splitTokens(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream iss(line);
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

static std::unordered_map<std::string, std::string> parseKvArgs(const std::vector<std::string>& toks, size_t startIdx) {
    std::unordered_map<std::string, std::string> kv;
    for (size_t i = startIdx; i < toks.size(); ++i) {
        const size_t eq = toks[i].find('=');
        if (eq != std::string::npos && eq > 0) {
            kv[toLowerCopy(toks[i].substr(0, eq))] = toks[i].substr(eq + 1);
        }
    }
    return kv;
}

static float kvFloat(const std::unordered_map<std::string, std::string>& kv, const char* key, float defVal) {
    auto it = kv.find(key);
    if (it == kv.end() || it->second.empty()) return defVal;
    char* end = nullptr;
    const float v = std::strtof(it->second.c_str(), &end);
    return (end != it->second.c_str() && std::isfinite(v)) ? v : defVal;
}

static bool kvHas(const std::unordered_map<std::string, std::string>& kv, const char* key) {
    auto it = kv.find(key);
    return it != kv.end() && !it->second.empty();
}

static std::string kvStr(const std::unordered_map<std::string, std::string>& kv, const char* key, const char* defVal) {
    auto it = kv.find(key);
    return (it != kv.end() && !it->second.empty()) ? it->second : std::string(defVal);
}

static bool kvBool(const std::unordered_map<std::string, std::string>& kv, const char* key, bool defVal) {
    auto it = kv.find(key);
    if (it == kv.end() || it->second.empty()) return defVal;
    const std::string v = toLowerCopy(it->second);
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    return defVal;
}

static uint64_t parseModelKey(const std::string& s) {
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        return std::strtoull(s.c_str(), nullptr, 16);
    }
    bool allDigits = !s.empty();
    for (char c : s) {
        if (c < '0' || c > '9') { allDigits = false; break; }
    }
    if (allDigits) {
        return std::strtoull(s.c_str(), nullptr, 10);
    }
    return modelKey64(s.c_str());
}

static float wrapPi(float rad) {
    while (rad >  kPi) rad -= 2.0f * kPi;
    while (rad < -kPi) rad += 2.0f * kPi;
    return rad;
}

static float vecDist3(Vector3 a, Vector3 b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct NearbyPedInfo {
    Ped      ped{};
    float    dist    = 0.0f;
    Vector3  pos{};
    float    heading = 0.0f;
    uint64_t model   = 0;
    bool     male    = false;
    bool     alive   = false;
};

static std::vector<NearbyPedInfo> collectNearbyPeds(Ped player, float maxRadius = 50.0f, size_t maxCount = 16) {
    std::vector<NearbyPedInfo> nearby;
    if (!player.valid() || !nat::doesEntityExist(player)) return nearby;
    const Vector3 pos = nat::getEntityCoords(player);
    nat::forEachNearbyPed(player, [&](Ped p) {
        if (!p.valid() || p == player) return;
        if (!nat::doesEntityExist(p) || !nat::isPedHuman(p)) return;
        const bool pAlive = !nat::isPedDeadOrDying(p, TRUE);
        const Vector3 pp = nat::getEntityCoords(p);
        const float d = vecDist3(pp, pos);
        if (d <= maxRadius) {
            NearbyPedInfo info;
            info.ped     = p;
            info.dist    = d;
            info.pos     = pp;
            info.heading = nat::getEntityHeading(p);
            info.model   = nat::getEntityModel(p);
            info.male    = nat::isPedMale(p);
            info.alive   = pAlive;
            nearby.push_back(info);
        }
    });
    std::sort(nearby.begin(), nearby.end(),
              [](const NearbyPedInfo& a, const NearbyPedInfo& b) { return a.dist < b.dist; });
    if (nearby.size() > maxCount) nearby.resize(maxCount);
    return nearby;
}

// Resolves a human-friendly or exact 128-bit ped selector:
//   "player" / "p0" / "self"
//   "nearest" / "partner" / "p1"
//   "nearest_female" / "female" / "f"
//   "nearest_male" / "male" / "m"
//   "nearby:<idx>" (0-based index into distance-sorted nearby_peds)
//   "0x<A>:0x<B>" or "0x<B>" (exact entity ID or unique low 64-bit B handle)
static bool resolvePedSelector(const std::string& rawSel, Ped& outPed, std::string* outErr = nullptr) {
    const std::string sel = toLowerCopy(rawSel);
    if (sel.empty() || sel == "none" || sel == "null") {
        outPed = Ped{};
        return false;
    }

    const Ped player = nat::playerPedId();
    const bool playerOk = player.valid() && nat::doesEntityExist(player);
    if (sel == "player" || sel == "p0" || sel == "self") {
        if (!playerOk) {
            if (outErr) *outErr = "player ped not ready";
            return false;
        }
        outPed = player;
        return true;
    }

    if (!playerOk) {
        if (outErr) *outErr = "player ped not ready";
        return false;
    }
    const auto nearby = collectNearbyPeds(player, 60.0f, 32);

    if (sel == "nearest" || sel == "partner" || sel == "p1") {
        for (const auto& n : nearby) {
            if (n.alive) { outPed = n.ped; return true; }
        }
        if (!nearby.empty()) { outPed = nearby[0].ped; return true; }
        if (outErr) *outErr = "no nearby human NPC found";
        return false;
    }
    if (sel == "nearest_female" || sel == "female" || sel == "f") {
        for (const auto& n : nearby) {
            if (n.alive && !n.male) { outPed = n.ped; return true; }
        }
        if (outErr) *outErr = "no nearby living female NPC found";
        return false;
    }
    if (sel == "nearest_male" || sel == "male" || sel == "m") {
        for (const auto& n : nearby) {
            if (n.alive && n.male) { outPed = n.ped; return true; }
        }
        if (outErr) *outErr = "no nearby living male NPC found";
        return false;
    }
    if (sel.rfind("nearby:", 0) == 0) {
        const long idx = std::strtol(sel.c_str() + 7, nullptr, 10);
        if (idx >= 0 && static_cast<size_t>(idx) < nearby.size()) {
            outPed = nearby[static_cast<size_t>(idx)].ped;
            return true;
        }
        if (outErr) *outErr = "nearby index out of range: " + rawSel;
        return false;
    }

    // Parse "0xA:0xB" or single hex "0xB"
    const size_t colon = sel.find(':');
    if (colon != std::string::npos) {
        const uint64_t a = std::strtoull(sel.substr(0, colon).c_str(), nullptr, 16);
        const uint64_t b = std::strtoull(sel.substr(colon + 1).c_str(), nullptr, 16);
        Ped cand{a, b};
        if (cand.valid() && nat::doesEntityExist(cand)) {
            outPed = cand;
            return true;
        }
        if (outErr) *outErr = "entity handle does not exist: " + rawSel;
        return false;
    }

    // Single hex value: match against player.b, nearby.b, or model key
    const uint64_t val = std::strtoull(sel.c_str(), nullptr, 16);
    if (val != 0) {
        if (player.b == val || player.a == val) {
            outPed = player;
            return true;
        }
        for (const auto& n : nearby) {
            if (n.ped.b == val || n.model == val) {
                outPed = n.ped;
                return true;
            }
        }
    }

    if (outErr) *outErr = "could not resolve ped selector: " + rawSel;
    return false;
}

// Queries world-space anchor point for a ped body part (uses live GTA VI 1.0.2.1 skeleton when available,
// with automatic fallback to entity coords + ergonomic offset on unknown builds).
static Vector3 getPedPartWorldPos(Ped ped, const std::string& rawPart, bool* outUsedLiveSkel = nullptr) {
    if (outUsedLiveSkel) *outUsedLiveSkel = false;
    const Vector3 base = nat::getEntityCoords(ped);
    const std::string p = toLowerCopy(rawPart);

    auto tryBone = [&](const char* name, Vector3& dst) -> bool {
        if (getPedBoneByName(ped, name, dst)) {
            if (outUsedLiveSkel) *outUsedLiveSkel = true;
            return true;
        }
        return false;
    };

    Vector3 pos{};
    if (p == "head" || p == "face") {
        if (tryBone("skel_head", pos)) return pos;
        return Vector3{base.x, base.y, base.z + 0.62f};
    }
    if (p == "neck") {
        if (tryBone("skel_neck0", pos) || tryBone("skel_head", pos)) return pos;
        return Vector3{base.x, base.y, base.z + 0.50f};
    }
    if (p == "chest" || p == "torso" || p == "breasts") {
        if (tryBone("skel_spine3", pos) || tryBone("skel_spine2", pos)) return pos;
        return Vector3{base.x, base.y, base.z + 0.30f};
    }
    if (p == "belly" || p == "waist") {
        if (tryBone("skel_spine1", pos) || tryBone("skel_pelvis", pos)) return pos;
        return Vector3{base.x, base.y, base.z + 0.10f};
    }
    if (p == "pelvis" || p == "groin" || p == "hips" || p == "vulva") {
        if (tryBone("skel_pelvis", pos)) return pos;
        return base;
    }
    if (p == "thighs" || p == "legs") {
        Vector3 l{}, r{};
        const bool okL = tryBone("skel_l_thigh", l);
        const bool okR = tryBone("skel_r_thigh", r);
        if (okL && okR) return Vector3{0.5f * (l.x + r.x), 0.5f * (l.y + r.y), 0.5f * (l.z + r.z) - 0.08f};
        if (okL) return l;
        if (okR) return r;
        return Vector3{base.x, base.y, base.z - 0.18f};
    }
    if (p == "knees") {
        Vector3 l{}, r{};
        const bool okL = tryBone("skel_l_calf", l);
        const bool okR = tryBone("skel_r_calf", r);
        if (okL && okR) return Vector3{0.5f * (l.x + r.x), 0.5f * (l.y + r.y), 0.5f * (l.z + r.z)};
        return Vector3{base.x, base.y, base.z - 0.45f};
    }
    if (p == "floor" || p == "ground" || p == "feet") {
        Vector3 ref = base;
        tryBone("skel_pelvis", ref);
        float gz = base.z - 0.85f;
        if (nat::getGroundZAndNormal(Vector3{ref.x, ref.y, ref.z + 0.45f}, gz, nullptr) &&
            std::isfinite(gz) && std::fabs(gz - ref.z) < 3.0f) {
            return Vector3{ref.x, ref.y, gz + 0.02f};
        }
        return Vector3{ref.x, ref.y, base.z - 0.85f};
    }
    if (p == "body" || p == "center" || p == "auto" || p.empty()) {
        Vector3 pelv{}, sp3{};
        const bool okP = tryBone("skel_pelvis", pelv);
        const bool okS = tryBone("skel_spine3", sp3);
        if (okP && okS) {
            return Vector3{0.5f * (pelv.x + sp3.x), 0.5f * (pelv.y + sp3.y), 0.5f * (pelv.z + sp3.z)};
        }
        if (okP) return pelv;
        return Vector3{base.x, base.y, base.z + 0.12f};
    }

    // Raw bone name fallback (e.g. "skel_l_thigh", "skel_r_hand", etc.)
    if (tryBone(p.c_str(), pos)) return pos;
    return base;
}

// =============================================================================
//  Direct Scripted MCP Camera Controller (Drift-Free Framing + Native DoF Autofocus)
// =============================================================================

enum class McpTrackMode : uint8_t {
    Static = 0,  // Frozen camPos + camRot (autofocus still updates live on target!)
    Aim    = 1,  // Frozen camPos, continuous live aim + autofocus on target
    Full   = 2,  // Continuous live orbit position + aim + autofocus following moving peds
};

enum class McpFocusMode : uint8_t {
    Auto   = 0,  // Exact distance to target(s); if dofStrength > 0.01 applies bokeh keeping BOTH peds sharp, else tack-sharp
    Sharp  = 1,  // Exact focusDist + zero blur (eliminates GTA VI close-up foreground blur!)
    Bokeh  = 2,  // Auto-focus on target(s) with smooth photographic background bokeh
    Manual = 3,  // Explicit manual focusDist + dofStrength (ideal for DoF bokeh verification tests)
};

struct McpCamState {
    bool         active        = false;
    bool         rotIsDegrees  = false;
    bool         rotUnitsKnown = false;
    Cam          cam           = -1;

    // Framing targets
    bool         hasPed1       = false;
    bool         hasPed2       = false;
    Ped          ped1{};
    Ped          ped2{};
    std::string  ped1Sel;
    std::string  ped2Sel;
    std::string  part1         = "auto";
    std::string  part2         = "auto";
    float        bias          = 0.5f;   // 0=ped1, 0.5=midpoint, 1=ped2
    Vector3      targetOffset{};         // world offset added to computed target

    // Camera geometry
    bool         directMode    = false;  // true for CAM_SET, false for CAM_FRAME
    float        dist          = 0.0f;   // <=0 means auto-fit
    float        azimuthDeg    = 0.0f;
    float        elevDeg       = 12.0f;
    bool         worldAzimuth  = false;
    float        fovDeg        = 40.0f;
    float        rollDeg       = 0.0f;
    float        nearClip      = 0.04f;
    bool         avoidWall     = true;
    McpTrackMode trackMode     = McpTrackMode::Aim;

    // Live evaluated pose
    Vector3      camPos{};
    Vector3      targetPos{};
    float        yawRad        = 0.0f;
    float        pitchRad      = 0.0f;
    bool         usedLiveSkel  = false;
    bool         wallClamped   = false;
    float        lastPairSpanM = 0.0f;

    // Focus / DoF
    McpFocusMode focusMode     = McpFocusMode::Auto;
    float        manualFocusM  = 1.5f;
    float        dofStrength   = 0.0f;
    float        lastFocusDist = 1.5f;
    float        lastNearIn    = 0.10f;
    float        lastFarIn     = 200.0f;
    bool         lastDofActive = false;
};

static McpCamState g_mcpCam{};

static void ensureRotUnitsDetected() {
    if (g_mcpCam.rotUnitsKnown) return;
    const Vector3 r = nat::getFinalRenderedCamRot(2);
    if (std::isfinite(r.x + r.z) && (std::fabs(r.x) > 1e-4f || std::fabs(r.z) > 1e-4f)) {
        g_mcpCam.rotIsDegrees  = (std::fabs(r.x) > 3.2f || std::fabs(r.z) > 6.4f);
        g_mcpCam.rotUnitsKnown = true;
    } else {
        // Verified default on GTA VI 1.0.2.1: radians
        g_mcpCam.rotIsDegrees = false;
    }
}

static float toGameAngle(float rad) {
    return g_mcpCam.rotIsDegrees ? (rad * kRad2Deg) : rad;
}

static void releaseMcpCam() {
    if (g_mcpCam.cam >= 0) {
        if (nat::doesCamExist(g_mcpCam.cam)) {
            nat::setCamDofParamsSafe(g_mcpCam.cam, 0.05f, 0.10f, 200.0f, 400.0f, 0.0f, false);
            nat::setCamActive(g_mcpCam.cam, false);
            nat::destroyCam(g_mcpCam.cam, false);
        }
        g_mcpCam.cam = -1;
    }
    if (g_mcpCam.active) {
        nat::renderScriptCams(false, false, 0, true, false, 0);
        nat::clearFocus();
    }
    g_mcpCam.active = false;
}

static bool ensureMcpCamCreated() {
    if (g_mcpCam.cam >= 0 && nat::doesCamExist(g_mcpCam.cam)) {
        return true;
    }
    const Hash candidates[2] = {
        joaat("DEFAULT_SCRIPTED_CAMERA"),
        joaat("DEFAULT_SCRIPTED_FLY_CAMERA"),
    };
    for (Hash h : candidates) {
        const Cam c = nat::createCamera(h, false);
        if (c >= 0 && nat::doesCamExist(c)) {
            g_mcpCam.cam = c;
            nat::setCamActive(g_mcpCam.cam, true);
            nat::renderScriptCams(true, false, 0, true, false, 0);
            return true;
        }
    }
    return false;
}

static void computeLookAngles(Vector3 from, Vector3 to, float& outYawRad, float& outPitchRad) {
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float dz = to.z - from.z;
    const float horiz = std::sqrt(dx * dx + dy * dy);
    if (horiz > 1e-5f) {
        outYawRad = std::atan2(-dx, dy);
    }
    const float len = std::sqrt(horiz * horiz + dz * dz);
    if (len > 1e-5f) {
        outPitchRad = std::asin(std::clamp(dz / len, -0.9995f, 0.9995f));
    }
}

static float estimatePartSurfaceFocusBiasM(const std::string& rawPart) {
    const std::string p = toLowerCopy(rawPart);
    // Bone pivots (SKEL_Head between ears, SKEL_Spine3 inside ribcage) sit 6..10cm BEHIND the front skin surface!
    // At macro distance (~0.35-0.55m), GTA VI's physical thin-lens DoF blurs eyes/nose/chest if focus lands on the bone center.
    if (p == "face" || p == "head") return 0.095f;
    if (p == "chest" || p == "torso" || p == "breasts") return 0.095f;
    if (p == "belly" || p == "waist" || p == "pelvis" || p == "groin" || p == "vulva" || p == "hips") return 0.075f;
    if (p == "neck") return 0.055f;
    if (p == "thighs" || p == "legs") return 0.065f;
    return 0.0f;
}

static void applyMcpCamDof(float pairDepthHalfSpanM) {
    if (g_mcpCam.cam < 0 || !nat::doesCamExist(g_mcpCam.cam)) return;

    float focusDist = std::clamp(g_mcpCam.manualFocusM, 0.15f, 100.0f);
    if (g_mcpCam.focusMode != McpFocusMode::Manual) {
        const float liveD = vecDist3(g_mcpCam.camPos, g_mcpCam.targetPos);
        if (std::isfinite(liveD) && liveD >= 0.08f) {
            float surfaceBias = 0.0f;
            if (!g_mcpCam.directMode && g_mcpCam.hasPed1) {
                surfaceBias = estimatePartSurfaceFocusBiasM(g_mcpCam.part1);
                if (g_mcpCam.hasPed2) surfaceBias *= 0.45f;
                // Keep bias well inside safe distance margin
                surfaceBias = std::min(surfaceBias, std::max(0.0f, liveD - 0.16f));
            }
            focusDist = std::clamp(liveD - surfaceBias, 0.15f, 100.0f);
        }
    }
    g_mcpCam.lastFocusDist = focusDist;

    float effStr = std::clamp(g_mcpCam.dofStrength, 0.0f, 1.0f);
    if (g_mcpCam.focusMode == McpFocusMode::Sharp) {
        effStr = 0.0f;
    } else if (g_mcpCam.focusMode == McpFocusMode::Bokeh && effStr <= 0.01f) {
        effStr = 0.65f;
    }

    nat::setCamFocusDistanceSafe(g_mcpCam.cam, focusDist);
    nat::setCamMotionBlurStrength(g_mcpCam.cam, 0.0f);

    if (effStr <= 0.01f) {
        // Explicit neutral deep-focus plane + exact focusDist eliminates GTA VI close-up foreground blur!
        nat::setCamDofParamsSafe(g_mcpCam.cam, 0.01f, 0.05f, 200.0f, 400.0f, 0.0f, false);
        g_mcpCam.lastNearIn    = 0.05f;
        g_mcpCam.lastFarIn     = 200.0f;
        g_mcpCam.lastDofActive = false;
        return;
    }

    // Photographic DoF plane computation — when framing 2 characters, widens sharp zone to keep BOTH crisp!
    const float safeFov   = std::clamp(g_mcpCam.fovDeg, 15.0f, 100.0f);
    const float fovFactor = std::clamp(safeFov / 55.0f, 0.45f, 1.45f);
    const float baseHalf  = std::max(0.10f, focusDist * (0.42f - 0.30f * effStr) * fovFactor);
    const float sharpHalf = (g_mcpCam.focusMode == McpFocusMode::Manual)
                                ? baseHalf
                                : std::max(baseHalf, pairDepthHalfSpanM + 0.14f);
    const float transBand = std::max(0.22f, focusDist * (1.20f - 0.70f * effStr) * fovFactor);

    const float nearIn  = std::max(0.05f, focusDist - sharpHalf);
    const float nearOut = std::max(0.01f, nearIn - transBand * 0.55f);
    const float farIn   = std::max(nearIn + 0.10f, focusDist + sharpHalf);
    const float farOut  = std::max(farIn + 0.30f, farIn + transBand * 1.45f);

    nat::setCamDofParamsSafe(g_mcpCam.cam, nearOut, nearIn, farIn, farOut, effStr, effStr >= 0.45f);
    g_mcpCam.lastNearIn    = nearIn;
    g_mcpCam.lastFarIn     = farIn;
    g_mcpCam.lastDofActive = true;
}

static bool evaluateAndApplyMcpCam(bool forcePlace) {
    if (!g_mcpCam.active) return false;
    if (!ensureMcpCamCreated()) return false;
    ensureRotUnitsDetected();

    float pairDepthHalfSpanM = 0.0f;

    if (!g_mcpCam.directMode && g_mcpCam.hasPed1 && g_mcpCam.ped1.valid() && nat::doesEntityExist(g_mcpCam.ped1)) {
        bool skel1 = false, skel2 = false;
        const Vector3 p1 = getPedPartWorldPos(g_mcpCam.ped1, g_mcpCam.part1, &skel1);
        const bool ok2 = g_mcpCam.hasPed2 && g_mcpCam.ped2.valid() && nat::doesEntityExist(g_mcpCam.ped2);
        const Vector3 p2 = ok2 ? getPedPartWorldPos(g_mcpCam.ped2, g_mcpCam.part2, &skel2) : p1;
        g_mcpCam.usedLiveSkel = skel1 || skel2;

        const float b = std::clamp(g_mcpCam.bias, 0.0f, 1.0f);
        const Vector3 rawTarget = ok2
            ? Vector3{p1.x + (p2.x - p1.x) * b, p1.y + (p2.y - p1.y) * b, p1.z + (p2.z - p1.z) * b}
            : p1;
        const Vector3 liveTarget{
            rawTarget.x + g_mcpCam.targetOffset.x,
            rawTarget.y + g_mcpCam.targetOffset.y,
            rawTarget.z + g_mcpCam.targetOffset.z
        };
        g_mcpCam.targetPos = liveTarget;

        const float pairSep = ok2 ? vecDist3(p1, p2) : 0.0f;
        g_mcpCam.lastPairSpanM = pairSep;

        const bool updatePos = forcePlace || (g_mcpCam.trackMode == McpTrackMode::Full);
        const bool updateAim = forcePlace || (g_mcpCam.trackMode != McpTrackMode::Static);

        if (updatePos) {
            float refAzRad = 0.0f;
            if (!g_mcpCam.worldAzimuth) {
                if (ok2) {
                    const float dx = p2.x - p1.x;
                    const float dy = p2.y - p1.y;
                    if (dx * dx + dy * dy > 0.0025f) {
                        // pairYaw = direction from ped1 -> ped2; refAz = pairYaw - pi/2 puts ped1 on LEFT, ped2 on RIGHT!
                        const float pairYaw = std::atan2(-dx, dy);
                        refAzRad = wrapPi(pairYaw - 0.5f * kPi);
                    } else {
                        const float h = nat::getEntityHeading(g_mcpCam.ped1);
                        refAzRad = g_mcpCam.rotIsDegrees ? (h * kDeg2Rad) : h;
                    }
                } else {
                    // Single character: azimuth=0 places camera directly in front looking straight at the character!
                    const float h = nat::getEntityHeading(g_mcpCam.ped1);
                    refAzRad = g_mcpCam.rotIsDegrees ? (h * kDeg2Rad) : h;
                }
            }
            const float azRad   = wrapPi(refAzRad + g_mcpCam.azimuthDeg * kDeg2Rad);
            const float elevRad = std::clamp(g_mcpCam.elevDeg * kDeg2Rad, -89.0f * kDeg2Rad, 89.0f * kDeg2Rad);

            float useDist = g_mcpCam.dist;
            if (useDist <= 0.01f) {
                const float vFovRad = std::clamp(g_mcpCam.fovDeg, 15.0f, 95.0f) * kDeg2Rad;
                const float aspect  = nat::getScreenAspectRatio(16.0f / 9.0f);
                const float hFovRad = 2.0f * std::atan(std::tan(vFovRad * 0.5f) * aspect);
                const std::string lp = toLowerCopy(g_mcpCam.part1);
                const bool tightPart = (lp == "head" || lp == "face" || lp == "pelvis" || lp == "groin" ||
                                        lp == "vulva" || lp == "chest" || lp == "floor" || lp == "ground");
                const float span = ok2
                    ? (tightPart ? std::max(0.32f, pairSep * 0.58f + 0.25f)
                                 : std::max(0.65f, pairSep * 0.65f + 0.48f))
                    : (tightPart ? 0.30f : 0.72f);
                const float limFov = std::min(vFovRad, hFovRad);
                useDist = std::clamp(span / std::max(0.10f, std::tan(limFov * 0.42f)), 0.50f, 9.0f);
            }

            const float ce = std::cos(elevRad);
            const float se = std::sin(elevRad);
            const Vector3 camOut{-std::sin(azRad) * ce, std::cos(azRad) * ce, se};
            Vector3 desiredCam{
                liveTarget.x + camOut.x * useDist,
                liveTarget.y + camOut.y * useDist,
                liveTarget.z + camOut.z * useDist
            };
            g_mcpCam.wallClamped = false;
            if (g_mcpCam.avoidWall && useDist > 0.30f) {
                // Physical LOS probe from target -> desiredCam (flags: world | vehicles | objects)
                const Vector3 probeFrom{
                    liveTarget.x + camOut.x * 0.14f,
                    liveTarget.y + camOut.y * 0.14f,
                    liveTarget.z + camOut.z * 0.14f
                };
                const int sh = nat::startSyncLosProbe(probeFrom, desiredCam, 1 | 2 | 16, g_mcpCam.ped1, 7);
                if (sh != 0) {
                    bool hit = false;
                    Vector3 hitPos{}, hitNorm{};
                    Entity hitEnt{};
                    nat::getShapeTestResult(sh, hit, hitPos, hitNorm, hitEnt, false);
                    if (hit && std::isfinite(hitPos.x + hitPos.y + hitPos.z)) {
                        const float hd = vecDist3(liveTarget, hitPos);
                        if (hd > 0.25f && hd < useDist - 0.06f) {
                            const float safeD = std::max(0.28f, hd - 0.14f);
                            desiredCam = Vector3{
                                liveTarget.x + camOut.x * safeD,
                                liveTarget.y + camOut.y * safeD,
                                liveTarget.z + camOut.z * safeD
                            };
                            g_mcpCam.wallClamped = true;
                        }
                    }
                }
            }
            g_mcpCam.camPos = desiredCam;
        }

        if (updateAim) {
            computeLookAngles(g_mcpCam.camPos, g_mcpCam.targetPos, g_mcpCam.yawRad, g_mcpCam.pitchRad);
        }

        if (ok2) {
            const float cp = std::cos(g_mcpCam.pitchRad);
            const Vector3 lookDir{
                -std::sin(g_mcpCam.yawRad) * cp,
                 std::cos(g_mcpCam.yawRad) * cp,
                 std::sin(g_mcpCam.pitchRad)
            };
            const float proj = (p2.x - p1.x) * lookDir.x + (p2.y - p1.y) * lookDir.y + (p2.z - p1.z) * lookDir.z;
            pairDepthHalfSpanM = std::fabs(proj) * 0.5f;
        }
    } else if (g_mcpCam.hasPed1 && g_mcpCam.ped1.valid() && nat::doesEntityExist(g_mcpCam.ped1)) {
        // Direct mode (CAM_SET) with optional ped target autofocus (via CAM_FOCUS ped1=...)
        const Vector3 p1 = getPedPartWorldPos(g_mcpCam.ped1, g_mcpCam.part1, &g_mcpCam.usedLiveSkel);
        const bool ok2 = g_mcpCam.hasPed2 && g_mcpCam.ped2.valid() && nat::doesEntityExist(g_mcpCam.ped2);
        const Vector3 p2 = ok2 ? getPedPartWorldPos(g_mcpCam.ped2, g_mcpCam.part2, nullptr) : p1;
        g_mcpCam.targetPos = ok2
            ? Vector3{0.5f * (p1.x + p2.x), 0.5f * (p1.y + p2.y), 0.5f * (p1.z + p2.z)}
            : p1;
        if (ok2) {
            pairDepthHalfSpanM = vecDist3(p1, p2) * 0.5f;
        }
    }

    if (!nat::isCamRendering(g_mcpCam.cam)) {
        nat::setCamActive(g_mcpCam.cam, true);
        nat::renderScriptCams(true, false, 0, true, false, 0);
    }

    nat::setCamCoord(g_mcpCam.cam, g_mcpCam.camPos, false);
    nat::setCamRot(g_mcpCam.cam,
                   Vector3{toGameAngle(g_mcpCam.pitchRad),
                           toGameAngle(g_mcpCam.rollDeg * kDeg2Rad),
                           toGameAngle(g_mcpCam.yawRad)},
                   2, false);
    nat::setCamFov(g_mcpCam.cam, std::clamp(g_mcpCam.fovDeg, 10.0f, 110.0f));
    nat::setCamNearClip(g_mcpCam.cam, std::clamp(g_mcpCam.nearClip, 0.01f, 0.50f));
    nat::setFocusPosAndVel(g_mcpCam.targetPos, Vector3{0.0f, 0.0f, 0.0f});

    applyMcpCamDof(pairDepthHalfSpanM);
    return true;
}

static std::string buildMcpCamJson(bool includeOk) {
    const float curDist = vecDist3(g_mcpCam.camPos, g_mcpCam.targetPos);
    const char* trackStr = (g_mcpCam.trackMode == McpTrackMode::Full) ? "full"
                         : (g_mcpCam.trackMode == McpTrackMode::Aim)  ? "aim" : "static";
    const char* focusStr = (g_mcpCam.focusMode == McpFocusMode::Sharp)  ? "sharp"
                         : (g_mcpCam.focusMode == McpFocusMode::Bokeh)  ? "bokeh"
                         : (g_mcpCam.focusMode == McpFocusMode::Manual) ? "manual" : "auto";
    char buf[1024];
    std::snprintf(
        buf, sizeof(buf),
        "%s\"active\":%s,\"cam_pos\":[%.3f,%.3f,%.3f],\"target\":[%.3f,%.3f,%.3f],"
        "\"cam_rot_deg\":[%.2f,%.2f,%.2f],\"fov\":%.2f,\"dist\":%.3f,"
        "\"focus_mode\":\"%s\",\"focus_dist\":%.3f,\"dof_strength\":%.2f,"
        "\"dof_active\":%s,\"near_in\":%.3f,\"far_in\":%.3f,"
        "\"track\":\"%s\",\"bone_mode\":\"%s\",\"wall_clamped\":%s,"
        "\"ped1_id\":\"%s\",\"ped2_id\":\"%s\",\"pair_span_m\":%.3f}",
        includeOk ? "{\"ok\":true," : "{",
        g_mcpCam.active ? "true" : "false",
        g_mcpCam.camPos.x, g_mcpCam.camPos.y, g_mcpCam.camPos.z,
        g_mcpCam.targetPos.x, g_mcpCam.targetPos.y, g_mcpCam.targetPos.z,
        g_mcpCam.pitchRad * kRad2Deg, g_mcpCam.rollDeg, g_mcpCam.yawRad * kRad2Deg,
        g_mcpCam.fovDeg, curDist,
        focusStr, g_mcpCam.lastFocusDist, g_mcpCam.dofStrength,
        g_mcpCam.lastDofActive ? "true" : "false", g_mcpCam.lastNearIn, g_mcpCam.lastFarIn,
        trackStr, g_mcpCam.usedLiveSkel ? "live_skel" : "entity_fallback",
        g_mcpCam.wallClamped ? "true" : "false",
        g_mcpCam.hasPed1 ? formatEntityId(g_mcpCam.ped1).c_str() : "",
        g_mcpCam.hasPed2 ? formatEntityId(g_mcpCam.ped2).c_str() : "",
        g_mcpCam.lastPairSpanM);
    return buf;
}

static McpFocusMode parseFocusMode(const std::string& raw, McpFocusMode defVal) {
    const std::string s = toLowerCopy(raw);
    if (s == "auto")   return McpFocusMode::Auto;
    if (s == "sharp" || s == "off" || s == "none") return McpFocusMode::Sharp;
    if (s == "bokeh" || s == "portrait" || s == "shallow") return McpFocusMode::Bokeh;
    if (s == "manual") return McpFocusMode::Manual;
    return defVal;
}

static McpTrackMode parseTrackMode(const std::string& raw, McpTrackMode defVal) {
    const std::string s = toLowerCopy(raw);
    if (s == "0" || s == "false" || s == "static" || s == "lock" || s == "off") return McpTrackMode::Static;
    if (s == "aim" || s == "look" || s == "pivot") return McpTrackMode::Aim;
    if (s == "1" || s == "true" || s == "full" || s == "follow" || s == "on") return McpTrackMode::Full;
    return defVal;
}

static std::string handleCamFrame(const std::vector<std::string>& toks) {
    auto kv = parseKvArgs(toks, 1);
    const std::string ped1Sel = kvStr(kv, "ped1", "player");
    const std::string ped2Sel = kvStr(kv, "ped2", "");

    Ped p1{};
    std::string err;
    if (!resolvePedSelector(ped1Sel, p1, &err)) {
        return jsonError("ped1: " + err);
    }

    Ped p2{};
    bool hasP2 = false;
    if (!ped2Sel.empty() && toLowerCopy(ped2Sel) != "none" && toLowerCopy(ped2Sel) != "null") {
        if (!resolvePedSelector(ped2Sel, p2, &err)) {
            return jsonError("ped2: " + err);
        }
        hasP2 = (p2 != p1);
    }

    const std::string part  = kvStr(kv, "part", "auto");
    const std::string part2 = kvStr(kv, "part2", part.c_str());

    g_mcpCam.active       = true;
    g_mcpCam.directMode   = false;
    g_mcpCam.hasPed1      = true;
    g_mcpCam.hasPed2      = hasP2;
    g_mcpCam.ped1         = p1;
    g_mcpCam.ped2         = p2;
    g_mcpCam.ped1Sel      = ped1Sel;
    g_mcpCam.ped2Sel      = hasP2 ? ped2Sel : "";
    g_mcpCam.part1        = part;
    g_mcpCam.part2        = part2;
    g_mcpCam.bias         = std::clamp(kvFloat(kv, "bias", 0.5f), 0.0f, 1.0f);
    g_mcpCam.targetOffset = Vector3{kvFloat(kv, "off_x", 0.0f),
                                    kvFloat(kv, "off_y", 0.0f),
                                    kvFloat(kv, "off_z", 0.0f)};
    g_mcpCam.dist         = kvFloat(kv, "dist", 0.0f);
    g_mcpCam.azimuthDeg   = kvFloat(kv, "azimuth", kvFloat(kv, "az", 0.0f));
    g_mcpCam.elevDeg      = kvFloat(kv, "elev", kvFloat(kv, "elevation", 12.0f));
    g_mcpCam.worldAzimuth = kvBool(kv, "world_az", false);
    g_mcpCam.fovDeg       = std::clamp(kvFloat(kv, "fov", 40.0f), 10.0f, 110.0f);
    g_mcpCam.rollDeg      = std::clamp(kvFloat(kv, "roll", 0.0f), -45.0f, 45.0f);
    g_mcpCam.nearClip     = std::clamp(kvFloat(kv, "near_clip", 0.04f), 0.01f, 0.50f);
    g_mcpCam.avoidWall    = kvBool(kv, "avoid_wall", true);
    g_mcpCam.trackMode    = parseTrackMode(kvStr(kv, "track", "aim"), McpTrackMode::Aim);

    const float manualDist = kvFloat(kv, "focus_dist", 0.0f);
    const std::string fmRaw = kvStr(kv, "focus", (manualDist > 0.01f) ? "manual" : "auto");
    g_mcpCam.focusMode    = parseFocusMode(fmRaw, McpFocusMode::Auto);
    g_mcpCam.manualFocusM = (manualDist > 0.01f) ? manualDist : 1.5f;
    g_mcpCam.dofStrength  = std::clamp(kvFloat(kv, "dof", (g_mcpCam.focusMode == McpFocusMode::Bokeh) ? 0.65f : 0.0f),
                                       0.0f, 1.0f);

    if (!evaluateAndApplyMcpCam(/*forcePlace=*/true)) {
        releaseMcpCam();
        return jsonError("failed to create scripted MCP camera");
    }
    return buildMcpCamJson(true);
}

static std::string handleCamSet(const std::vector<std::string>& toks) {
    auto kv = parseKvArgs(toks, 1);
    if (!kvHas(kv, "x") || !kvHas(kv, "y") || !kvHas(kv, "z")) {
        return jsonError("usage: CAM_SET x=<x> y=<y> z=<z> [tx=<tx> ty=<ty> tz=<tz>] [yaw=<deg> pitch=<deg>] [fov=40] [focus=auto|sharp|bokeh|manual] [dof=0]");
    }
    const Vector3 pos{kvFloat(kv, "x", 0.0f), kvFloat(kv, "y", 0.0f), kvFloat(kv, "z", 0.0f)};
    g_mcpCam.active     = true;
    g_mcpCam.directMode = true;
    g_mcpCam.hasPed1    = false;
    g_mcpCam.hasPed2    = false;
    g_mcpCam.camPos     = pos;
    g_mcpCam.fovDeg     = std::clamp(kvFloat(kv, "fov", 40.0f), 10.0f, 110.0f);
    g_mcpCam.rollDeg    = std::clamp(kvFloat(kv, "roll", 0.0f), -45.0f, 45.0f);
    g_mcpCam.nearClip   = std::clamp(kvFloat(kv, "near_clip", 0.04f), 0.01f, 0.50f);
    g_mcpCam.trackMode  = McpTrackMode::Static;

    if (kvHas(kv, "tx") && kvHas(kv, "ty") && kvHas(kv, "tz")) {
        g_mcpCam.targetPos = Vector3{kvFloat(kv, "tx", pos.x), kvFloat(kv, "ty", pos.y + 1.0f), kvFloat(kv, "tz", pos.z)};
        computeLookAngles(g_mcpCam.camPos, g_mcpCam.targetPos, g_mcpCam.yawRad, g_mcpCam.pitchRad);
    } else {
        g_mcpCam.yawRad   = wrapPi(kvFloat(kv, "yaw", 0.0f) * kDeg2Rad);
        g_mcpCam.pitchRad = std::clamp(kvFloat(kv, "pitch", 0.0f) * kDeg2Rad, -89.0f * kDeg2Rad, 89.0f * kDeg2Rad);
        const float cp = std::cos(g_mcpCam.pitchRad);
        g_mcpCam.targetPos = Vector3{
            pos.x - std::sin(g_mcpCam.yawRad) * cp * 2.0f,
            pos.y + std::cos(g_mcpCam.yawRad) * cp * 2.0f,
            pos.z + std::sin(g_mcpCam.pitchRad) * 2.0f
        };
    }

    const float manualDist = kvFloat(kv, "focus_dist", 0.0f);
    const std::string fmRaw = kvStr(kv, "focus", (manualDist > 0.01f) ? "manual" : "auto");
    g_mcpCam.focusMode    = parseFocusMode(fmRaw, McpFocusMode::Auto);
    g_mcpCam.manualFocusM = (manualDist > 0.01f) ? manualDist : vecDist3(g_mcpCam.camPos, g_mcpCam.targetPos);
    g_mcpCam.dofStrength  = std::clamp(kvFloat(kv, "dof", (g_mcpCam.focusMode == McpFocusMode::Bokeh) ? 0.65f : 0.0f),
                                       0.0f, 1.0f);

    if (!evaluateAndApplyMcpCam(/*forcePlace=*/true)) {
        releaseMcpCam();
        return jsonError("failed to create scripted MCP camera");
    }
    return buildMcpCamJson(true);
}

static std::string handleCamFocus(const std::vector<std::string>& toks) {
    if (!g_mcpCam.active || g_mcpCam.cam < 0 || !nat::doesCamExist(g_mcpCam.cam)) {
        return jsonError("MCP camera is not active (call CAM_FRAME or CAM_SET first)");
    }
    auto kv = parseKvArgs(toks, 1);

    if (kvHas(kv, "ped1")) {
        Ped p1{};
        std::string err;
        if (!resolvePedSelector(kvStr(kv, "ped1", ""), p1, &err)) {
            return jsonError("ped1: " + err);
        }
        g_mcpCam.hasPed1 = true;
        g_mcpCam.ped1    = p1;
        g_mcpCam.part1   = kvStr(kv, "part", g_mcpCam.part1.c_str());
        if (kvHas(kv, "ped2")) {
            const std::string s2 = kvStr(kv, "ped2", "");
            if (toLowerCopy(s2) == "none" || toLowerCopy(s2) == "null") {
                g_mcpCam.hasPed2 = false;
            } else {
                Ped p2{};
                if (!resolvePedSelector(s2, p2, &err)) return jsonError("ped2: " + err);
                g_mcpCam.hasPed2 = (p2 != p1);
                g_mcpCam.ped2    = p2;
                g_mcpCam.part2   = kvStr(kv, "part2", g_mcpCam.part1.c_str());
            }
        }
    }

    if (kvHas(kv, "focus_dist")) {
        g_mcpCam.manualFocusM = std::clamp(kvFloat(kv, "focus_dist", g_mcpCam.lastFocusDist), 0.15f, 100.0f);
        if (!kvHas(kv, "mode") && !kvHas(kv, "focus")) {
            g_mcpCam.focusMode = McpFocusMode::Manual;
        }
    }
    if (kvHas(kv, "mode") || kvHas(kv, "focus")) {
        const std::string m = kvHas(kv, "mode") ? kvStr(kv, "mode", "auto") : kvStr(kv, "focus", "auto");
        g_mcpCam.focusMode = parseFocusMode(m, g_mcpCam.focusMode);
    }
    if (kvHas(kv, "dof")) {
        g_mcpCam.dofStrength = std::clamp(kvFloat(kv, "dof", g_mcpCam.dofStrength), 0.0f, 1.0f);
    } else if (g_mcpCam.focusMode == McpFocusMode::Bokeh && g_mcpCam.dofStrength <= 0.01f) {
        g_mcpCam.dofStrength = 0.65f;
    } else if (g_mcpCam.focusMode == McpFocusMode::Sharp) {
        g_mcpCam.dofStrength = 0.0f;
    }

    evaluateAndApplyMcpCam(/*forcePlace=*/false);
    return buildMcpCamJson(true);
}

// =============================================================================
//  Spatial Environment, Terrain, Obstacle/Vehicle & Lighting Reconnaissance
// =============================================================================

struct SunModel {
    int         hour             = 12;
    int         minute           = 0;
    Vector3     dir{0.0f, -0.5f, 0.86f};
    float       elevDeg          = 60.0f;
    float       azDeg            = 180.0f;
    float       faceHeadingDeg   = 180.0f;  // GTA entity heading that faces directly INTO the sun
    float       intensity        = 1.35f;
    bool        isNight          = false;
    bool        isGoldenHour     = false;
    const char* timeOfDay        = "day";
};

static SunModel computeSunModel() {
    SunModel s{};
    if (!nat::getClockTimeSafe(s.hour, s.minute)) {
        s.hour   = nat::getClockHours();
        s.minute = 0;
    }
    const float hourF = std::clamp(static_cast<float>(s.hour) + static_cast<float>(s.minute) / 60.0f, 0.0f, 24.0f);
    s.isNight      = (hourF < 5.75f || hourF >= 20.5f);
    s.isGoldenHour = !s.isNight && ((hourF >= 17.5f && hourF < 20.5f) || (hourF >= 5.75f && hourF < 8.0f));
    if (s.isNight) {
        s.dir       = Vector3{0.25f, 0.35f, 0.90f};
        s.intensity = 0.16f;
        s.timeOfDay = "night";
    } else {
        const float dayT  = std::clamp((hourF - 6.0f) / 14.0f, 0.0f, 1.0f);
        const float sunAz = (0.5f - dayT) * kPi;
        const float sunEl = std::max(0.22f, std::sin(dayT * kPi) * 1.18f);
        const float ce    = std::cos(sunEl);
        s.dir = Vector3{std::sin(sunAz) * ce, -std::cos(sunAz) * ce * 0.85f, std::sin(sunEl)};
        s.intensity = s.isGoldenHour ? 1.05f : 1.35f;
        s.timeOfDay = s.isGoldenHour ? "golden_hour" : "day";
    }
    const float len = std::sqrt(s.dir.x * s.dir.x + s.dir.y * s.dir.y + s.dir.z * s.dir.z);
    if (len > 1e-4f) {
        s.dir.x /= len; s.dir.y /= len; s.dir.z /= len;
    }
    s.elevDeg = std::asin(std::clamp(s.dir.z, -1.0f, 1.0f)) * kRad2Deg;
    s.azDeg   = std::atan2(s.dir.x, s.dir.y) * kRad2Deg;
    // GTA heading: forward = (-sin(hdg), cos(hdg)) -> facing sun means hdg = atan2(-dir.x, dir.y)
    float fh = std::atan2(-s.dir.x, s.dir.y) * kRad2Deg;
    if (fh < 0.0f) fh += 360.0f;
    s.faceHeadingDeg = fh;
    return s;
}

struct RaySample {
    const char* dirName  = "";
    float       distM    = 0.0f;
    const char* hitKind  = "clear";  // "clear" | "world" | "vehicle" | "prop"
    Vector3     hitPos{};
};

struct DetectedVehicle {
    Entity  ent{};
    Vector3 pos{};
    float   distM = 0.0f;
};

struct PointEval {
    bool        valid        = false;
    float       x            = 0.0f;
    float       y            = 0.0f;
    float       z            = 0.0f;
    Vector3     normal{0.0f, 0.0f, 1.0f};
    float       slopeDeg     = 0.0f;
    float       roughnessCm  = 0.0f;
    float       clearanceM   = 0.0f;
    bool        hitVehicle   = false;
    bool        openSky      = true;
    float       ceilingM     = 18.0f;
    bool        isInterior   = false;
    bool        isOutside    = true;
    bool        directSun    = false;
    float       shadowDistM  = 28.0f;
    float       lightLevel   = 0.0f;
    const char* lightTag     = "night";
    float       distFromRef  = 0.0f;
    float       score        = -100.0f;
    RaySample   rays[8]{};
};

static PointEval evaluateSpot(float x,
                              float y,
                              float refZ,
                              Vector3 originRef,
                              Entity ignorePed,
                              const SunModel& sun,
                              float clearProbeM,
                              bool preferSun,
                              bool collectFullRays,
                              std::vector<DetectedVehicle>* outVehicles = nullptr) {
    PointEval ev{};
    ev.x = x;
    ev.y = y;
    const float dx0 = x - originRef.x;
    const float dy0 = y - originRef.y;
    ev.distFromRef = std::sqrt(dx0 * dx0 + dy0 * dy0);

    float gz = refZ;
    Vector3 gn{0.0f, 0.0f, 1.0f};
    if (!nat::getGroundZAndNormal(Vector3{x, y, refZ + 3.5f}, gz, &gn)) {
        if (!nat::getGroundZAndNormal(Vector3{x, y, refZ + 12.0f}, gz, &gn)) {
            return ev;
        }
    }
    if (!std::isfinite(gz) || std::fabs(gz - refZ) > 12.0f) return ev;

    const float nLen = std::sqrt(gn.x * gn.x + gn.y * gn.y + gn.z * gn.z);
    if (nLen > 1e-4f) { gn.x /= nLen; gn.y /= nLen; gn.z /= nLen; }
    else              { gn = Vector3{0.0f, 0.0f, 1.0f}; }

    ev.valid    = true;
    ev.z        = gz;
    ev.normal   = gn;
    ev.slopeDeg = std::acos(std::clamp(gn.z, -1.0f, 1.0f)) * kRad2Deg;

    // 1. Local terrain roughness (detect curbs, stairs, ledges within +/-0.9m)
    static constexpr float kRoughOff[4][2] = {{0.9f, 0.0f}, {-0.9f, 0.0f}, {0.0f, 0.9f}, {0.0f, -0.9f}};
    float maxDz = 0.0f;
    for (int i = 0; i < 4; ++i) {
        float nz = gz;
        if (nat::getGroundZAndNormal(Vector3{x + kRoughOff[i][0], y + kRoughOff[i][1], gz + 2.0f}, nz, nullptr) &&
            std::isfinite(nz)) {
            maxDz = std::max(maxDz, std::fabs(nz - gz));
        } else {
            maxDz = std::max(maxDz, 0.40f);
        }
    }
    ev.roughnessCm = maxDz * 100.0f;

    // 2. Vertical open-sky / ceiling check FIRST (distinguishes open MLO courtyards from covered interiors!)
    constexpr int kObstacleFlags = 1 | 2 | 16 | 256;  // world geometry + vehicles + props/objects + foliage/vegetation
    {
        const Vector3 from{x, y, gz + 0.45f};
        const Vector3 to{x, y, gz + 18.0f};
        const int sh = nat::startSyncLosProbe(from, to, kObstacleFlags, ignorePed, 7);
        if (sh != 0) {
            bool hit = false;
            Vector3 hp{}, hn{};
            Entity he{};
            nat::getShapeTestResult(sh, hit, hp, hn, he, false);
            if (hit && std::isfinite(hp.z)) {
                ev.openSky  = false;
                ev.ceilingM = std::max(0.0f, hp.z - gz);
            } else {
                ev.openSky  = true;
                ev.ceilingM = 18.0f;
            }
        }
    }

    // 3. Interior & outside classification (open-sky MLO courtyards are outdoor, not covered interiors!)
    bool outsideFlag = true;
    const bool rawInterior = nat::isEntityOrCoordsInterior(Entity{}, Vector3{x, y, gz + 0.55f}, outsideFlag);
    ev.isInterior = rawInterior && !ev.openSky;
    ev.isOutside  = (outsideFlag || ev.openSky) && !ev.isInterior;

    // 4. 8-direction horizontal obstacle & vehicle clearance radar (two heights: knee/bumper + chest)
    static constexpr const char* kDirNames[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    static constexpr float kDirVec[8][2] = {
        { 0.0f,        1.0f       },
        { 0.70710678f, 0.70710678f},
        { 1.0f,        0.0f       },
        { 0.70710678f,-0.70710678f},
        { 0.0f,       -1.0f       },
        {-0.70710678f,-0.70710678f},
        {-1.0f,        0.0f       },
        {-0.70710678f, 0.70710678f},
    };
    const float probeLen = std::clamp(clearProbeM, 2.0f, 8.0f);
    const float heights[2] = {gz + 0.52f, gz + 1.32f};
    float minClear = probeLen;

    for (int d = 0; d < 8; ++d) {
        float dirMin = probeLen;
        const char* dirKind = "clear";
        Vector3 dirHitPos{x + kDirVec[d][0] * probeLen, y + kDirVec[d][1] * probeLen, heights[0]};
        for (int h = 0; h < 2; ++h) {
            const Vector3 from{x, y, heights[h]};
            const Vector3 to{x + kDirVec[d][0] * probeLen, y + kDirVec[d][1] * probeLen, heights[h]};
            const int sh = nat::startSyncLosProbe(from, to, kObstacleFlags, ignorePed, 7);
            if (sh == 0) continue;
            bool hit = false;
            Vector3 hp{}, hn{};
            Entity he{};
            nat::getShapeTestResult(sh, hit, hp, hn, he, false);
            if (!hit || !std::isfinite(hp.x + hp.y + hp.z)) continue;
            const float dist2d = std::hypot(hp.x - x, hp.y - y);
            constexpr uint64_t kIsEntityAVehicleHash = 0x591AA8A19538FFC0ull; // GTA V 0x6AC7003FA6E5575E
            const bool isVeh = he.valid() && nativeExists(kIsEntityAVehicleHash) &&
                               (vh::invoke<BOOL>(kIsEntityAVehicleHash, he) != FALSE);
            if (isVeh) {
                ev.hitVehicle = true;
                if (outVehicles) {
                    bool seen = false;
                    for (const auto& dv : *outVehicles) {
                        if (dv.ent == he) { seen = true; break; }
                    }
                    if (!seen && outVehicles->size() < 12) {
                        const Vector3 vp = nat::getEntityCoords(he);
                        outVehicles->push_back(DetectedVehicle{he, vp, vecDist3(vp, originRef)});
                    }
                }
            }
            if (dist2d < dirMin) {
                dirMin    = dist2d;
                dirHitPos = hp;
                dirKind   = isVeh ? "vehicle" : (he.valid() ? "prop" : "world");
            }
        }
        if (dirMin < minClear) minClear = dirMin;
        if (collectFullRays) {
            ev.rays[d] = RaySample{kDirNames[d], dirMin, dirKind, dirHitPos};
        }
    }
    ev.clearanceM = minClear;

    // 5. Physical sun-raycast direct sunlight vs shadow check
    ev.directSun   = false;
    ev.shadowDistM = 28.0f;
    if (!sun.isNight && !ev.isInterior && sun.elevDeg > 5.0f) {
        const Vector3 sFrom{x, y, gz + 0.95f};
        const Vector3 sTo{
            x + sun.dir.x * 28.0f,
            y + sun.dir.y * 28.0f,
            gz + 0.95f + sun.dir.z * 28.0f
        };
        const int sh = nat::startSyncLosProbe(sFrom, sTo, kObstacleFlags, ignorePed, 7);
        if (sh != 0) {
            bool hit = false;
            Vector3 hp{}, hn{};
            Entity he{};
            nat::getShapeTestResult(sh, hit, hp, hn, he, false);
            if (!hit) {
                ev.directSun = true;
            } else if (std::isfinite(hp.x + hp.y + hp.z)) {
                ev.shadowDistM = vecDist3(sFrom, hp);
            }
        }
    }

    // 6. Lighting level & human-readable tag
    if (ev.isInterior) {
        ev.lightLevel = 0.35f;
        ev.lightTag   = "interior";
    } else if (sun.isNight) {
        ev.lightLevel = ev.openSky ? 0.12f : 0.08f;
        ev.lightTag   = "night";
    } else if (ev.directSun) {
        ev.lightLevel = sun.isGoldenHour ? 0.72f : 0.96f;
        ev.lightTag   = sun.isGoldenHour ? "golden_sun" : "bright_sun";
    } else if (ev.openSky) {
        ev.lightLevel = sun.isGoldenHour ? 0.30f : 0.42f;
        ev.lightTag   = "open_shade";
    } else {
        ev.lightLevel = 0.20f;
        ev.lightTag   = "covered_shade";
    }

    // 7. Composite quality score (0..100) for choosing clean flat sunlit testing spots
    float sc = 50.0f;
    sc += std::clamp(ev.clearanceM, 0.0f, 4.5f) * 8.0f;  // up to +36
    if (ev.hitVehicle)      sc -= 26.0f;
    if (ev.clearanceM < 1.3f) sc -= 35.0f;
    if (ev.slopeDeg <= 3.5f) sc += 10.0f;
    else                     sc -= std::min(35.0f, (ev.slopeDeg - 3.5f) * 2.4f);
    if (ev.roughnessCm <= 6.0f) sc += 8.0f;
    else                        sc -= std::min(30.0f, (ev.roughnessCm - 6.0f) * 0.9f);
    if (ev.openSky)         sc += 10.0f;
    else                    sc -= 18.0f;
    if (ev.isInterior)      sc -= 25.0f;
    if (preferSun) {
        if (ev.directSun)   sc += 18.0f;
        else if (!sun.isNight) sc -= 12.0f;
    }
    sc -= std::min(12.0f, ev.distFromRef * 0.45f);
    ev.score = std::clamp(sc, 0.0f, 100.0f);
    return ev;
}

static std::string formatSpotJson(const PointEval& ev) {
    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "{\"pos\":[%.2f,%.2f,%.2f],\"normal\":[%.2f,%.2f,%.2f],\"slope_deg\":%.1f,"
        "\"roughness_cm\":%.1f,\"clearance_m\":%.2f,\"near_vehicle\":%s,"
        "\"open_sky\":%s,\"ceiling_m\":%.1f,\"interior\":%s,\"outside\":%s,"
        "\"direct_sun\":%s,\"shadow_dist_m\":%.1f,\"light_level\":%.2f,\"light_tag\":\"%s\","
        "\"dist_from_player\":%.2f,\"score\":%.1f}",
        ev.x, ev.y, ev.z,
        ev.normal.x, ev.normal.y, ev.normal.z, ev.slopeDeg,
        ev.roughnessCm, ev.clearanceM, ev.hitVehicle ? "true" : "false",
        ev.openSky ? "true" : "false", ev.ceilingM,
        ev.isInterior ? "true" : "false", ev.isOutside ? "true" : "false",
        ev.directSun ? "true" : "false", ev.shadowDistM,
        ev.lightLevel, ev.lightTag, ev.distFromRef, ev.score);
    return buf;
}

static std::string formatSunJson(const SunModel& sun) {
    char buf[256];
    std::snprintf(
        buf, sizeof(buf),
        "{\"clock\":[%d,%d],\"time_of_day\":\"%s\",\"sun_dir\":[%.3f,%.3f,%.3f],"
        "\"sun_elev_deg\":%.1f,\"sun_az_deg\":%.1f,\"sun_face_heading\":%.1f,\"sun_intensity\":%.2f}",
        sun.hour, sun.minute, sun.timeOfDay,
        sun.dir.x, sun.dir.y, sun.dir.z,
        sun.elevDeg, sun.azDeg, sun.faceHeadingDeg, sun.intensity);
    return buf;
}

static std::string handleProbePoint(const std::vector<std::string>& toks) {
    const Ped player = nat::playerPedId();
    if (!player.valid() || !nat::doesEntityExist(player)) {
        return jsonError("player ped not ready");
    }
    const Vector3 pPos = nat::getEntityCoords(player);
    auto kv = parseKvArgs(toks, 1);
    const float x = kvFloat(kv, "x", pPos.x);
    const float y = kvFloat(kv, "y", pPos.y);
    const float z = kvFloat(kv, "z", pPos.z);
    const float r = std::clamp(kvFloat(kv, "radius", 4.5f), 2.0f, 8.0f);

    const SunModel sun = computeSunModel();
    std::vector<DetectedVehicle> vehs;
    const PointEval ev = evaluateSpot(x, y, z, pPos, player, sun, r, true, /*collectFullRays=*/true, &vehs);
    if (!ev.valid) {
        return jsonError("could not resolve ground at specified coordinates");
    }

    std::string out = "{\"ok\":true,\"environment\":";
    out += formatSunJson(sun);
    out += ",\"point\":";
    out += formatSpotJson(ev);
    out += ",\"radar\":[";
    for (int i = 0; i < 8; ++i) {
        char rb[160];
        std::snprintf(rb, sizeof(rb), "%s{\"dir\":\"%s\",\"dist_m\":%.2f,\"hit\":\"%s\"}",
                      (i > 0 ? "," : ""), ev.rays[i].dirName, ev.rays[i].distM, ev.rays[i].hitKind);
        out += rb;
    }
    out += "],\"vehicles\":[";
    for (size_t i = 0; i < vehs.size(); ++i) {
        char vb[160];
        std::snprintf(vb, sizeof(vb), "%s{\"id\":\"%s\",\"pos\":[%.2f,%.2f,%.2f],\"dist_m\":%.2f}",
                      (i > 0 ? "," : ""), formatEntityId(vehs[i].ent).c_str(),
                      vehs[i].pos.x, vehs[i].pos.y, vehs[i].pos.z, vehs[i].distM);
        out += vb;
    }
    out += "]}";
    return out;
}

static std::string runAreaScan(const std::unordered_map<std::string, std::string>& kv,
                               bool teleportBest,
                               bool faceSunOnTp) {
    const Ped player = nat::playerPedId();
    if (!player.valid() || !nat::doesEntityExist(player)) {
        return jsonError("player ped not ready");
    }
    const Vector3 pPos = nat::getEntityCoords(player);
    const float cx         = kvFloat(kv, "x", pPos.x);
    const float cy         = kvFloat(kv, "y", pPos.y);
    const float radius     = std::clamp(kvFloat(kv, "radius", 15.0f), 3.0f, 35.0f);
    float       step       = std::clamp(kvFloat(kv, "step", 3.0f), 1.5f, 8.0f);
    const float minClear   = std::clamp(kvFloat(kv, "min_clear", 2.2f), 1.0f, 6.0f);
    const bool  preferSun  = kvBool(kv, "prefer_sun", true);

    // Keep grid <= 11x11 (<=121 points) so the entire physical scan completes in <40ms on fiber
    int halfN = static_cast<int>(std::floor(radius / step));
    if (halfN > 5) {
        halfN = 5;
        step  = radius / 5.0f;
    }
    if (halfN < 1) halfN = 1;
    const int gridN = 2 * halfN + 1;

    const SunModel sun = computeSunModel();
    std::vector<DetectedVehicle> vehs;
    const PointEval playerSpot = evaluateSpot(pPos.x, pPos.y, pPos.z, pPos, player, sun,
                                              std::max(3.5f, minClear + 1.0f), preferSun, false, &vehs);

    std::vector<PointEval> grid(static_cast<size_t>(gridN * gridN));
    std::vector<int> validIdx;
    validIdx.reserve(grid.size());

    float zMin = 1e9f, zMax = -1e9f;
    int flatCnt = 0, openCnt = 0, sunCnt = 0;

    for (int gy = 0; gy < gridN; ++gy) {
        for (int gx = 0; gx < gridN; ++gx) {
            const float ox = static_cast<float>(gx - halfN) * step;
            const float oy = static_cast<float>(gy - halfN) * step;
            if (ox * ox + oy * oy > (radius + step * 0.35f) * (radius + step * 0.35f)) continue;
            const int idx = gy * gridN + gx;
            PointEval ev = evaluateSpot(cx + ox, cy + oy, pPos.z, pPos, player, sun,
                                        std::max(3.5f, minClear + 1.0f), preferSun, false, &vehs);
            grid[static_cast<size_t>(idx)] = ev;
            if (ev.valid) {
                validIdx.push_back(idx);
                zMin = std::min(zMin, ev.z);
                zMax = std::max(zMax, ev.z);
                if (ev.slopeDeg <= 5.0f && ev.roughnessCm <= 8.0f) ++flatCnt;
                if (ev.openSky)   ++openCnt;
                if (ev.directSun) ++sunCnt;
            }
        }
    }

    std::sort(validIdx.begin(), validIdx.end(),
              [&](int a, int b) { return grid[static_cast<size_t>(a)].score > grid[static_cast<size_t>(b)].score; });

    // Pick top-5 well-separated candidate spots (at least 2.2m apart so the caller gets diverse choices)
    std::vector<int> bestIndices;
    for (int idx : validIdx) {
        const auto& c = grid[static_cast<size_t>(idx)];
        bool tooClose = false;
        for (int bi : bestIndices) {
            const auto& b = grid[static_cast<size_t>(bi)];
            if (std::hypot(c.x - b.x, c.y - b.y) < std::max(2.0f, step * 0.85f)) {
                tooClose = true;
                break;
            }
        }
        if (!tooClose) {
            bestIndices.push_back(idx);
            if (bestIndices.size() >= 5) break;
        }
    }
    if (bestIndices.empty() && !validIdx.empty()) {
        bestIndices.push_back(validIdx[0]);
    }

    const int topIdx = bestIndices.empty() ? -1 : bestIndices[0];

    bool didTp = false;
    Vector3 tpAfterPos = pPos;
    float   tpAfterHdg = nat::getEntityHeading(player);
    if (teleportBest && topIdx >= 0) {
        const auto& best = grid[static_cast<size_t>(topIdx)];
        nat::setEntityCoords(player, Vector3{best.x, best.y, best.z + 0.05f}, false, false, false, false, -1.0f);
        if (faceSunOnTp) {
            ensureRotUnitsDetected();
            const float faceHdg = g_mcpCam.rotIsDegrees ? sun.faceHeadingDeg : (sun.faceHeadingDeg * kDeg2Rad);
            nat::setEntityHeading(player, faceHdg);
        }
        tpAfterPos = nat::getEntityCoords(player);
        tpAfterHdg = nat::getEntityHeading(player);
        didTp = true;
    }

    // Build compact north-up ASCII map (gy = gridN-1 -> 0 so North (+Y) is TOP, East (+X) is RIGHT!)
    std::string asciiMap;
    for (int gy = gridN - 1; gy >= 0; --gy) {
        if (gy < gridN - 1) asciiMap += "\\n";
        for (int gx = 0; gx < gridN; ++gx) {
            const int idx = gy * gridN + gx;
            const auto& ev = grid[static_cast<size_t>(idx)];
            char ch = ' ';
            if (ev.valid) {
                if (idx == topIdx)                            ch = '*';
                else if (gx == halfN && gy == halfN)          ch = '@';
                else if (ev.hitVehicle && ev.clearanceM < minClear) ch = 'V';
                else if (ev.isInterior || !ev.openSky)        ch = 'R';
                else if (ev.clearanceM < 1.35f)               ch = '#';
                else if (ev.slopeDeg > 7.0f || ev.roughnessCm > 12.0f) ch = '^';
                else if (ev.directSun)                        ch = 'S';
                else                                          ch = '.';
            }
            asciiMap.push_back(ch);
        }
    }

    const int nValid = static_cast<int>(validIdx.size());
    const float invN = (nValid > 0) ? (100.0f / static_cast<float>(nValid)) : 0.0f;

    std::string out = "{\"ok\":true,\"environment\":";
    out += formatSunJson(sun);
    out += ",\"player_spot\":";
    out += playerSpot.valid ? formatSpotJson(playerSpot) : "null";

    char sumBuf[320];
    std::snprintf(
        sumBuf, sizeof(sumBuf),
        ",\"terrain_summary\":{\"center\":[%.2f,%.2f],\"radius_m\":%.1f,\"step_m\":%.2f,\"grid_n\":%d,"
        "\"samples\":%d,\"z_min\":%.2f,\"z_max\":%.2f,\"flat_pct\":%.0f,\"open_sky_pct\":%.0f,"
        "\"sunlit_pct\":%.0f,\"vehicles_detected\":%zu}",
        cx, cy, radius, step, gridN, nValid,
        (nValid > 0 ? zMin : pPos.z), (nValid > 0 ? zMax : pPos.z),
        static_cast<float>(flatCnt) * invN,
        static_cast<float>(openCnt) * invN,
        static_cast<float>(sunCnt) * invN,
        vehs.size());
    out += sumBuf;

    out += ",\"best_spots\":[";
    for (size_t i = 0; i < bestIndices.size(); ++i) {
        if (i > 0) out += ",";
        out += formatSpotJson(grid[static_cast<size_t>(bestIndices[i])]);
    }
    out += "],\"vehicles\":[";
    std::sort(vehs.begin(), vehs.end(),
              [](const DetectedVehicle& a, const DetectedVehicle& b) { return a.distM < b.distM; });
    for (size_t i = 0; i < vehs.size(); ++i) {
        char vb[160];
        std::snprintf(vb, sizeof(vb), "%s{\"id\":\"%s\",\"pos\":[%.2f,%.2f,%.2f],\"dist_m\":%.2f}",
                      (i > 0 ? "," : ""), formatEntityId(vehs[i].ent).c_str(),
                      vehs[i].pos.x, vehs[i].pos.y, vehs[i].pos.z, vehs[i].distM);
        out += vb;
    }
    out += "],\"ascii_legend\":\"*=best @=center S=flat+sun .=flat+shade V=vehicle #=obstacle ^=slope/curb R=roof/interior (North=top,East=right)\"";
    out += ",\"ascii_map\":\"";
    out += asciiMap;
    out += "\"";
    if (didTp) {
        char tpBuf[160];
        std::snprintf(tpBuf, sizeof(tpBuf),
                      ",\"teleported\":true,\"new_pos\":[%.3f,%.3f,%.3f],\"new_heading\":%.1f",
                      tpAfterPos.x, tpAfterPos.y, tpAfterPos.z, tpAfterHdg);
        out += tpBuf;
    }
    out += "}";
    return out;
}

static std::string handlePeds() {
    const Ped player = nat::playerPedId();
    if (!player.valid() || !nat::doesEntityExist(player)) {
        return jsonError("player ped not ready");
    }
    const Vector3 pPos = nat::getEntityCoords(player);
    const auto nearby = collectNearbyPeds(player, 60.0f, 16);

    auto appendPedJson = [](std::string& out, Ped p, const char* role, float dist,
                            Vector3 pos, float hdg, uint64_t model, bool male, bool alive) {
        bool skelOk = false;
        const Vector3 head = getPedPartWorldPos(p, "head", &skelOk);
        const Vector3 pelv = getPedPartWorldPos(p, "pelvis", nullptr);
        char pbuf[512];
        std::snprintf(
            pbuf, sizeof(pbuf),
            "{\"id\":\"%s\",\"role\":\"%s\",\"dist\":%.2f,\"pos\":[%.3f,%.3f,%.3f],"
            "\"heading\":%.2f,\"model\":\"0x%016llX\",\"male\":%s,\"alive\":%s,"
            "\"head\":[%.3f,%.3f,%.3f],\"pelvis\":[%.3f,%.3f,%.3f],\"live_skel\":%s}",
            formatEntityId(p).c_str(), role, dist,
            pos.x, pos.y, pos.z, hdg,
            static_cast<unsigned long long>(model),
            male ? "true" : "false", alive ? "true" : "false",
            head.x, head.y, head.z, pelv.x, pelv.y, pelv.z,
            skelOk ? "true" : "false");
        out += pbuf;
    };

    std::string out = "{\"ok\":true,\"peds\":[";
    appendPedJson(out, player, "player", 0.0f, pPos, nat::getEntityHeading(player),
                  nat::getEntityModel(player), nat::isPedMale(player), !nat::isPedDeadOrDying(player, TRUE));
    for (size_t i = 0; i < nearby.size(); ++i) {
        out += ",";
        char role[24];
        std::snprintf(role, sizeof(role), "nearby:%zu", i);
        appendPedJson(out, nearby[i].ped, role, nearby[i].dist, nearby[i].pos,
                      nearby[i].heading, nearby[i].model, nearby[i].male, nearby[i].alive);
    }
    out += "]}";
    return out;
}

static std::string handleStatus() {
    const Ped player = nat::playerPedId();
    const bool exists = player.valid() && nat::doesEntityExist(player);
    Vector3 pos{0.0f, 0.0f, 0.0f};
    float heading = 0.0f;
    bool alive = false;
    uint64_t model = 0;

    if (exists) {
        pos     = nat::getEntityCoords(player);
        heading = nat::getEntityHeading(player);
        alive   = !nat::isPedDeadOrDying(player, TRUE);
        model   = nat::getEntityModel(player);
    }

    const bool nonZeroPos = (std::fabs(pos.x) > 0.01f || std::fabs(pos.y) > 0.01f || std::fabs(pos.z) > 0.01f);
    const bool ingame = exists && nonZeroPos;

    Vector3 camPos = nat::getFinalRenderedCamCoord();
    Vector3 camRot = nat::getFinalRenderedCamRot(2);
    float   camFov = nat::getFinalRenderedCamFov();
    int clkH = 12, clkM = 0;
    nat::getClockTimeSafe(clkH, clkM);

    std::vector<NearbyPedInfo> nearby;
    if (ingame) {
        nearby = collectNearbyPeds(player, 50.0f, 8);
    }

    const ULONGLONG uptime = GetTickCount64() - g_startMs;
    char buf[1024];
    std::snprintf(
        buf, sizeof(buf),
        "{\"ok\":true,\"mod\":\"VodkaMCPBridge\",\"version\":\"%s\",\"ingame\":%s,"
        "\"player_ped\":\"%s\",\"alive\":%s,\"model\":\"0x%016llX\","
        "\"pos\":[%.3f,%.3f,%.3f],\"heading\":%.2f,"
        "\"cam_pos\":[%.3f,%.3f,%.3f],\"cam_rot\":[%.2f,%.2f,%.2f],\"cam_fov\":%.2f,"
        "\"clock\":[%d,%d],\"uptime_ms\":%llu,\"game_ver\":%u,\"hook_ver\":%u,"
        "\"mcp_cam\":%s,\"nearby_peds\":[",
        kVersion,
        ingame ? "true" : "false",
        formatEntityId(player).c_str(),
        alive ? "true" : "false",
        static_cast<unsigned long long>(model),
        pos.x, pos.y, pos.z,
        heading,
        camPos.x, camPos.y, camPos.z,
        camRot.x, camRot.y, camRot.z,
        camFov,
        clkH, clkM,
        static_cast<unsigned long long>(uptime),
        getGameVersion(),
        getHookVersion(),
        buildMcpCamJson(false).c_str());

    std::string out(buf);
    for (size_t i = 0; i < nearby.size(); ++i) {
        char pbuf[288];
        std::snprintf(
            pbuf, sizeof(pbuf),
            "%s{\"id\":\"%s\",\"dist\":%.2f,\"pos\":[%.2f,%.2f,%.2f],\"heading\":%.1f,\"male\":%s,\"alive\":%s}",
            (i > 0 ? "," : ""),
            formatEntityId(nearby[i].ped).c_str(),
            nearby[i].dist,
            nearby[i].pos.x, nearby[i].pos.y, nearby[i].pos.z,
            nearby[i].heading,
            nearby[i].male ? "true" : "false",
            nearby[i].alive ? "true" : "false");
        out += pbuf;
    }
    out += "]}";
    return out;
}

static std::string handleTp(const std::vector<std::string>& toks, bool relative) {
    const Ped player = nat::playerPedId();
    if (!player.valid() || !nat::doesEntityExist(player)) {
        return jsonError("player ped not ready");
    }
    if (toks.size() < 4) {
        return jsonError("usage: TP <x> <y> <z> [heading]");
    }
    float x = std::strtof(toks[1].c_str(), nullptr);
    float y = std::strtof(toks[2].c_str(), nullptr);
    float z = std::strtof(toks[3].c_str(), nullptr);
    if (relative) {
        Vector3 cur = nat::getEntityCoords(player);
        x += cur.x;
        y += cur.y;
        z += cur.z;
    }
    nat::setEntityCoords(player, Vector3{x, y, z}, false, false, false, false, -1.0f);
    if (toks.size() >= 5) {
        float h = std::strtof(toks[4].c_str(), nullptr);
        nat::setEntityHeading(player, h);
    }
    Vector3 after = nat::getEntityCoords(player);
    float hAfter  = nat::getEntityHeading(player);
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "{\"ok\":true,\"pos\":[%.3f,%.3f,%.3f],\"heading\":%.2f}",
                  after.x, after.y, after.z, hAfter);
    return buf;
}

static std::string handleBringNpc(const std::vector<std::string>& toks) {
    const Ped player = nat::playerPedId();
    if (!player.valid() || !nat::doesEntityExist(player)) {
        return jsonError("player ped not ready");
    }
    const float radius = (toks.size() >= 2) ? std::strtof(toks[1].c_str(), nullptr) : 45.0f;
    const float dist   = (toks.size() >= 3) ? std::strtof(toks[2].c_str(), nullptr) : 1.5f;

    const Vector3 pPos = nat::getEntityCoords(player);
    const float   pHdg = nat::getEntityHeading(player);

    Ped   bestPed{};
    float bestDist = radius + 1.0f;
    nat::forEachNearbyPed(player, [&](Ped p) {
        if (!p.valid() || p == player) return;
        if (!nat::doesEntityExist(p) || !nat::isPedHuman(p)) return;
        if (nat::isPedDeadOrDying(p, TRUE)) return;
        const Vector3 pp = nat::getEntityCoords(p);
        const float d  = vecDist3(pp, pPos);
        if (d < bestDist) {
            bestDist = d;
            bestPed  = p;
        }
    });

    if (!bestPed.valid()) {
        return jsonError("no living human NPC found within radius");
    }

    ensureRotUnitsDetected();
    const Vector3 camRot = nat::getFinalRenderedCamRot(2);
    const float rad = g_mcpCam.rotIsDegrees ? (camRot.z * kDeg2Rad) : camRot.z;
    const Vector3 target{
        pPos.x - std::sin(rad) * dist,
        pPos.y + std::cos(rad) * dist,
        pPos.z
    };
    const float playerHdg  = g_mcpCam.rotIsDegrees ? (rad / kDeg2Rad) : rad;
    const float faceRad    = wrapPi(rad + kPi);
    const float facePlayer = g_mcpCam.rotIsDegrees ? (faceRad / kDeg2Rad) : faceRad;
    nat::setEntityHeading(player, playerHdg);
    nat::clearPedTasksImmediately(bestPed);
    nat::setEntityCoords(bestPed, target, false, false, false, false, -1.0f);
    nat::setEntityHeading(bestPed, facePlayer);
    nat::taskStandStill(bestPed, 15000);

    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "{\"ok\":true,\"id\":\"%s\",\"male\":%s,\"pos\":[%.3f,%.3f,%.3f]}",
                  formatEntityId(bestPed).c_str(),
                  nat::isPedMale(bestPed) ? "true" : "false",
                  target.x, target.y, target.z);
    return buf;
}

static std::string handleSpawn(const std::vector<std::string>& toks, bool isVehicle) {
    const Ped player = nat::playerPedId();
    if (!player.valid() || !nat::doesEntityExist(player)) {
        return jsonError("player ped not ready");
    }
    if (toks.size() < 2) {
        return jsonError("usage: SPAWN_PED/SPAWN_VEH <model_or_hex> [dist]");
    }
    const uint64_t key = parseModelKey(toks[1]);
    const float dist   = (toks.size() >= 3) ? std::strtof(toks[2].c_str(), nullptr)
                                            : (isVehicle ? 4.5f : 1.8f);
    const Vector3 pPos = nat::getEntityCoords(player);
    const float   pHdg = nat::getEntityHeading(player);
    const float   rad  = pHdg * kDeg2Rad;
    const Vector3 target{
        pPos.x - std::sin(rad) * dist,
        pPos.y + std::cos(rad) * dist,
        pPos.z
    };

    if (isVehicle) {
        Vehicle out{};
        if (!spawnVehicle(key, target, pHdg, &out)) {
            return jsonError("spawnVehicle failed (check model key / ViceHook.log)");
        }
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "{\"ok\":true,\"id\":\"%s\",\"model\":\"0x%016llX\",\"pos\":[%.3f,%.3f,%.3f]}",
                      formatEntityId(out).c_str(), static_cast<unsigned long long>(key),
                      target.x, target.y, target.z);
        return buf;
    } else {
        Ped out{};
        const float facePlayer = std::fmod(pHdg + 180.0f, 360.0f);
        if (!spawnPed(key, target, facePlayer, &out)) {
            return jsonError("spawnPed failed (check model key / ViceHook.log)");
        }
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "{\"ok\":true,\"id\":\"%s\",\"model\":\"0x%016llX\",\"pos\":[%.3f,%.3f,%.3f]}",
                      formatEntityId(out).c_str(), static_cast<unsigned long long>(key),
                      target.x, target.y, target.z);
        return buf;
    }
}

struct NativeTestEntry {
    uint64_t hash = 0;
    uint64_t args[4]{};
    int      argc = 0;
};
static std::vector<NativeTestEntry> g_nativeTicks;

static uint64_t invokeNativeTest(const NativeTestEntry& e) {
    nativeInit(e.hash);
    for (int i = 0; i < e.argc; ++i) {
        nativePush64(e.args[i]);
    }
    uint64_t* res = nativeCall();
    return res ? *res : 0ull;
}

static bool      g_lockClock = false;
static int       g_lockClockH = 13, g_lockClockM = 0, g_lockClockS = 0;
static ULONGLONG g_lastClockLockMs = 0;

static std::string dispatchCommandOnFiber(const std::string& rawCmd) {
    std::string cmd = rawCmd;
    while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == '\n' || cmd.back() == ' ')) {
        cmd.pop_back();
    }
    if (cmd.empty()) return jsonError("empty command");

    auto toks = splitTokens(cmd);
    if (toks.empty()) return jsonError("empty command");

    std::string verb = toks[0];
    for (char& c : verb) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }

    if (verb == "PING") {
        return std::string("{\"ok\":true,\"mod\":\"VodkaMCPBridge\",\"version\":\"") + kVersion + "\"}";
    }
    if (verb == "MEASURE_FPS") {
        int durMs = (toks.size() >= 2) ? std::atoi(toks[1].c_str()) : 2500;
        if (durMs < 300) durMs = 300;
        if (durMs > 10000) durMs = 10000;
        LARGE_INTEGER freq{}, tStart{}, tPrev{}, tNow{};
        QueryPerformanceFrequency(&freq);
        const double invFreqMs = 1000.0 / static_cast<double>(freq.QuadPart);
        // 1 warmup frame so prior command overhead does not skew dt[0]
        WAIT(0);
        if (g_stopping.load(std::memory_order_acquire)) return jsonError("stopping");
        QueryPerformanceCounter(&tStart);
        tPrev = tStart;
        std::vector<double> dts;
        dts.reserve(512);
        double elapsedMs = 0.0;
        while (!g_stopping.load(std::memory_order_acquire)) {
            WAIT(0);
            QueryPerformanceCounter(&tNow);
            const double dtMs = static_cast<double>(tNow.QuadPart - tPrev.QuadPart) * invFreqMs;
            tPrev = tNow;
            if (dtMs > 0.05) dts.push_back(dtMs);
            elapsedMs = static_cast<double>(tNow.QuadPart - tStart.QuadPart) * invFreqMs;
            if (elapsedMs >= static_cast<double>(durMs)) break;
        }
        const size_t n = dts.size();
        const double avgFps = (elapsedMs > 0.0 && n > 0) ? (static_cast<double>(n) * 1000.0 / elapsedMs) : 0.0;
        double maxFrameMs = 0.0;
        double p95FrameMs = 0.0;
        if (n > 0) {
            std::sort(dts.begin(), dts.end());
            maxFrameMs = dts.back();
            const size_t p95Idx = std::min(n - 1, static_cast<size_t>(static_cast<double>(n) * 0.95));
            p95FrameMs = dts[p95Idx];
        }
        const double minFps = (maxFrameMs > 0.0) ? (1000.0 / maxFrameMs) : 0.0;
        const double p5Fps  = (p95FrameMs > 0.0) ? (1000.0 / p95FrameMs) : 0.0;
        char buf[256];
        std::snprintf(
            buf, sizeof(buf),
            "{\"ok\":true,\"frames\":%zu,\"elapsed_ms\":%.1f,\"avg_fps\":%.2f,\"p5_fps\":%.2f,\"min_fps\":%.2f,\"max_frame_ms\":%.2f}",
            n, elapsedMs, avgFps, p5Fps, minFps, maxFrameMs);
        return buf;
    }
    if (verb == "STATUS") {
        return handleStatus();
    }
    if (verb == "PEDS") {
        return handlePeds();
    }
    if (verb == "CAM_FRAME") {
        return handleCamFrame(toks);
    }
    if (verb == "CAM_SET") {
        return handleCamSet(toks);
    }
    if (verb == "CAM_FOCUS") {
        return handleCamFocus(toks);
    }
    if (verb == "CAM_RELEASE") {
        releaseMcpCam();
        return "{\"ok\":true,\"released\":true}";
    }
    if (verb == "PROBE_POINT") {
        return handleProbePoint(toks);
    }
    if (verb == "SCAN_AREA") {
        auto kv = parseKvArgs(toks, 1);
        return runAreaScan(kv, /*teleportBest=*/false, /*faceSunOnTp=*/false);
    }
    if (verb == "FIND_SPOT") {
        auto kv = parseKvArgs(toks, 1);
        return runAreaScan(kv, kvBool(kv, "tp", true), kvBool(kv, "face_sun", true));
    }
    if (verb == "TP") {
        return handleTp(toks, false);
    }
    if (verb == "TP_REL") {
        return handleTp(toks, true);
    }
    if (verb == "BRING_NPC") {
        return handleBringNpc(toks);
    }
    if (verb == "SPAWN_PED") {
        return handleSpawn(toks, false);
    }
    if (verb == "SPAWN_VEH") {
        return handleSpawn(toks, true);
    }
    if (verb == "NOTIFY") {
        size_t sp = cmd.find(' ');
        std::string msg = (sp != std::string::npos) ? cmd.substr(sp + 1) : "";
        showNotification(msg.c_str());
        return "{\"ok\":true}";
    }
    if (verb == "SET_INVINCIBLE") {
        const Ped player = nat::playerPedId();
        if (!player.valid() || !nat::doesEntityExist(player)) return jsonError("player ped not ready");
        bool on = (toks.size() >= 2 && toks[1] != "0" && toks[1] != "false");
        nat::setEntityInvincible(player, on);
        return std::string("{\"ok\":true,\"invincible\":") + (on ? "true" : "false") + "}";
    }
    if (verb == "FREEZE") {
        const Ped player = nat::playerPedId();
        if (!player.valid() || !nat::doesEntityExist(player)) return jsonError("player ped not ready");
        bool on = (toks.size() >= 2 && toks[1] != "0" && toks[1] != "false");
        nat::freezeEntityPosition(player, on);
        return std::string("{\"ok\":true,\"frozen\":") + (on ? "true" : "false") + "}";
    }
    if (verb == "SET_TIME") {
        if (toks.size() < 2) return jsonError("usage: SET_TIME <hour> [minute=0] [second=0] [lock=0]");
        const int h = std::clamp(std::atoi(toks[1].c_str()), 0, 23);
        const int m = (toks.size() >= 3) ? std::clamp(std::atoi(toks[2].c_str()), 0, 59) : 0;
        const int s = (toks.size() >= 4) ? std::clamp(std::atoi(toks[3].c_str()), 0, 59) : 0;
        const bool lock = (toks.size() >= 5 && toks[4] != "0" && toks[4] != "false");
        constexpr uint64_t kSetClockTimeHash = 0x04D21127C5AD3A60ull;
        if (!nativeExists(kSetClockTimeHash)) return jsonError("SET_CLOCK_TIME native unavailable");
        vh::invoke<void>(kSetClockTimeHash, h, m, s, FALSE);
        g_lockClock = lock;
        g_lockClockH = h; g_lockClockM = m; g_lockClockS = s;
        g_lastClockLockMs = GetTickCount64();
        char buf[160];
        std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"clock\":[%d,%d,%d],\"locked\":%s}",
                      h, m, s, lock ? "true" : "false");
        return buf;
    }
    if (verb == "SET_WEATHER") {
        if (toks.size() < 2) return jsonError("usage: SET_WEATHER <EXTRASUNNY|CLEAR|CLOUDS|OVERCAST|RAIN|...>");
        constexpr uint64_t kSetWeatherHash = 0x01F6A4A5A6E8B0E5ull;
        if (!nativeExists(kSetWeatherHash)) return jsonError("SET_WEATHER_TYPE native unavailable");
        std::string wname = toks[1];
        uint32_t wh = 0;
        if (wname.size() > 2 && wname[0] == '0' && (wname[1] == 'x' || wname[1] == 'X')) {
            wh = static_cast<uint32_t>(std::strtoul(wname.c_str(), nullptr, 16));
        } else {
            // Standard RAGE lowercase JOAAT hash
            for (char c : wname) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                wh += static_cast<uint8_t>(c);
                wh += (wh << 10);
                wh ^= (wh >> 6);
            }
            wh += (wh << 3);
            wh ^= (wh >> 11);
            wh += (wh << 15);
        }
        vh::invoke<void>(kSetWeatherHash, static_cast<Hash>(wh), TRUE, TRUE, FALSE, 0.0f, FALSE, FALSE);
        char buf[192];
        std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"weather\":\"%s\",\"hash\":\"0x%08X\"}",
                      jsonEscape(wname).c_str(), wh);
        return buf;
    }
    if (verb == "KEY") {
        if (toks.size() < 2) {
            return jsonError("usage: KEY <vk> [hold_ms] [repeat] [gap_ms] [extended] [alt]");
        }
        VhHandlerVec* vec = resolveVhKeyboardVec();
        if (!vec) {
            return jsonError("ViceHook keyboard handler vector unavailable");
        }
        const DWORD vk       = static_cast<DWORD>(std::strtoul(toks[1].c_str(), nullptr, 0));
        const DWORD holdMs   = (toks.size() >= 3) ? static_cast<DWORD>(std::max(10L, std::strtol(toks[2].c_str(), nullptr, 10))) : 60;
        const int   repeat   = (toks.size() >= 4) ? std::max(1, std::atoi(toks[3].c_str())) : 1;
        const DWORD gapMs    = (toks.size() >= 5) ? static_cast<DWORD>(std::max(10L, std::strtol(toks[4].c_str(), nullptr, 10))) : 80;
        const BOOL  extended = (toks.size() >= 6 && toks[5] != "0" && toks[5] != "false") ? TRUE : FALSE;
        const BOOL  withAlt  = (toks.size() >= 7 && toks[6] != "0" && toks[6] != "false") ? TRUE : FALSE;
        const BYTE  scan     = static_cast<BYTE>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFF);

        auto snapshotHandlers = [vec]() -> std::vector<KeyboardHandler> {
            std::vector<KeyboardHandler> out;
            if (!vec->first || !vec->last || vec->last < vec->first) return out;
            const intptr_t n = vec->last - vec->first;
            if (n <= 0 || n > 128) return out;
            if (!isReadableRange(vec->first, static_cast<size_t>(n) * sizeof(KeyboardHandler))) return out;
            out.reserve(static_cast<size_t>(n));
            for (intptr_t i = 0; i < n; ++i) {
                KeyboardHandler h = vec->first[i];
                if (h && h != dummyVerifyKeyHandler) out.push_back(h);
            }
            return out;
        };

        size_t dispatched = 0;
        for (int r = 0; r < repeat; ++r) {
            auto handlersDown = snapshotHandlers();
            dispatched = handlersDown.size();
            for (KeyboardHandler h : handlersDown) {
                h(vk, 1, scan, extended, withAlt, FALSE, FALSE);
            }
            WAIT(holdMs);
            if (g_stopping.load(std::memory_order_acquire)) break;
            auto handlersUp = snapshotHandlers();
            for (KeyboardHandler h : handlersUp) {
                h(vk, 1, scan, extended, withAlt, TRUE, TRUE);
            }
            if (r + 1 < repeat) {
                WAIT(gapMs);
                if (g_stopping.load(std::memory_order_acquire)) break;
            }
        }
        char buf[256];
        std::snprintf(
            buf, sizeof(buf),
            "{\"ok\":true,\"mode\":\"bridge_vh_dispatch\",\"vk\":%lu,\"handlers\":%zu,\"hold_ms\":%lu,\"repeat\":%d}",
            static_cast<unsigned long>(vk), dispatched, static_cast<unsigned long>(holdMs), repeat);
        return buf;
    }
    if (verb == "KEY_HOLD") {
        if (toks.size() < 2) {
            return jsonError("usage: KEY_HOLD <vk|clear> [duration_ms=400]");
        }
        if (toLowerCopy(toks[1]) == "clear") {
            clearAllSynthKeys();
            return "{\"ok\":true,\"cleared\":true}";
        }
        if (!installSynthKeyHook()) {
            return jsonError("failed to install win32u!NtUserGetAsyncKeyState KEY_HOLD hook");
        }
        const DWORD vk = static_cast<DWORD>(std::strtoul(toks[1].c_str(), nullptr, 0));
        if (vk >= 256) {
            return jsonError("vk out of range (0..255)");
        }
        const long durMs = (toks.size() >= 3) ? std::clamp(std::strtol(toks[2].c_str(), nullptr, 10), 0L, 15000L) : 400L;
        if (durMs <= 0) {
            g_synthKey.holdUntilMs[vk].store(0, std::memory_order_release);
        } else {
            g_synthKey.holdUntilMs[vk].store(GetTickCount64() + static_cast<ULONGLONG>(durMs), std::memory_order_release);
        }
        char buf[192];
        std::snprintf(buf, sizeof(buf),
                      "{\"ok\":true,\"mode\":\"bridge_nt_key_hold\",\"vk\":%lu,\"duration_ms\":%ld}",
                      static_cast<unsigned long>(vk), durMs);
        return buf;
    }
    if (verb == "BLIPS") {
        // Probe & control active radar/world blips via MAP::_GET_RADAR_BLIPS_BY_CATEGORY (0x85C1827BF34DD7A0)
        constexpr uint64_t kGetRadarBlips   = 0x85C1827BF34DD7A0ull;
        constexpr uint64_t kDoesBlipExist   = 0xBF7F4C4E327D05E8ull;
        constexpr uint64_t kGetBlipCoords   = 0x684259FCDFE3CE68ull;
        constexpr uint64_t kSetBlipScale    = 0x84D05DA82C78BBE9ull;
        constexpr uint64_t kSetBlipScale2d  = 0xD46FFD61197283D9ull;
        constexpr uint64_t kSetObjActive    = 0x08D576189DCC9F68ull;
        constexpr uint64_t kOverridePos     = 0x054A6C54798FC8A8ull;
        constexpr uint64_t kClearBlip       = 0xD1E674FEFE46D735ull;
        if (!nativeExists(kGetRadarBlips)) return jsonError("_GET_RADAR_BLIPS_BY_CATEGORY unavailable");

        alignas(16) uint64_t bufs[8][8] = {};
        vh::invoke<void>(kGetRadarBlips,
                         reinterpret_cast<Any>(bufs[0]), reinterpret_cast<Any>(bufs[1]),
                         reinterpret_cast<Any>(bufs[2]), reinterpret_cast<Any>(bufs[3]),
                         reinterpret_cast<Any>(bufs[4]), reinterpret_cast<Any>(bufs[5]),
                         reinterpret_cast<Any>(bufs[6]), reinterpret_cast<Any>(bufs[7]));

        struct BlipRec { int cat; int handle; Vector3 pos; };
        std::vector<BlipRec> blips;
        std::ostringstream dbgInfo;
        for (int c = 0; c < 8; ++c) {
            const uintptr_t arr = static_cast<uintptr_t>(bufs[c][0]);
            if (c) dbgInfo << ",";
            char cb[96];
            if (!isReadableRange(reinterpret_cast<const void*>(arr), 0x30)) {
                std::snprintf(cb, sizeof(cb), "[%d:0x%llx]", c, static_cast<unsigned long long>(arr));
                dbgInfo << cb;
                continue;
            }
            const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
            const uint64_t count = q[2];
            std::snprintf(cb, sizeof(cb), "[%d:n=%llu,q5=0x%llx]", c,
                          static_cast<unsigned long long>(count),
                          static_cast<unsigned long long>(q[5]));
            dbgInfo << cb;
            if (count == 0 || count > 256) continue;
            const uint8_t* base = reinterpret_cast<const uint8_t*>(arr + 0x28);
            if (!isReadableRange(base, static_cast<size_t>(count) * 8)) continue;
            const uint32_t* d32 = reinterpret_cast<const uint32_t*>(base);
            const uint64_t* d64 = reinterpret_cast<const uint64_t*>(base);
            bool use32 = true;
            if (count >= 2 && d32[0] != 0 && d32[1] == 0 && d64[1] != 0) {
                use32 = false;
            }
            for (uint64_t i = 0; i < count; ++i) {
                int h = use32 ? static_cast<int>(d32[i]) : static_cast<int>(d64[i]);
                if (h != 0) {
                    Vector3 p{};
                    if (nativeExists(kGetBlipCoords)) p = vh::invoke<Vector3>(kGetBlipCoords, h);
                    blips.push_back({c, h, p});
                }
            }
        }

        std::string sub = (toks.size() >= 2) ? toLowerCopy(toks[1]) : "list";
        if (sub == "list") {
            std::ostringstream oss;
            oss << "{\"ok\":true,\"count\":" << blips.size() << ",\"raw\":\"" << jsonEscape(dbgInfo.str()) << "\",\"blips\":[";
            for (size_t i = 0; i < blips.size(); ++i) {
                if (i) oss << ",";
                char b[160];
                std::snprintf(b, sizeof(b), "{\"cat\":%d,\"id\":%d,\"pos\":[%.1f,%.1f,%.1f]}",
                              blips[i].cat, blips[i].handle, blips[i].pos.x, blips[i].pos.y, blips[i].pos.z);
                oss << b;
            }
            oss << "]}";
            return oss.str();
        }
        int affected = 0;
        if (sub == "scale" && toks.size() >= 3) {
            float sc = static_cast<float>(std::atof(toks[2].c_str()));
            for (const auto& r : blips) {
                if (vh::invoke<BOOL>(kSetBlipScale, r.handle, sc) != FALSE) ++affected;
            }
        } else if (sub == "scale2d" && toks.size() >= 3) {
            float sc = static_cast<float>(std::atof(toks[2].c_str()));
            for (const auto& r : blips) {
                if (vh::invoke<BOOL>(kSetBlipScale2d, r.handle, sc, sc) != FALSE) ++affected;
            }
        } else if (sub == "obj" && toks.size() >= 3) {
            BOOL on = (toks[2] != "0") ? TRUE : FALSE;
            for (const auto& r : blips) {
                if (vh::invoke<BOOL>(kSetObjActive, r.handle, on) != FALSE) ++affected;
            }
        } else if (sub == "pos_hide") {
            Vector3 farAway{0.0f, 0.0f, -5000.0f};
            for (const auto& r : blips) {
                if (vh::invoke<BOOL>(kOverridePos, r.handle, TRUE, farAway) != FALSE) ++affected;
            }
        } else if (sub == "pos_restore") {
            Vector3 zero{0.0f, 0.0f, 0.0f};
            for (const auto& r : blips) {
                if (vh::invoke<BOOL>(kOverridePos, r.handle, FALSE, zero) != FALSE) ++affected;
            }
        } else if (sub == "clear_one" && toks.size() >= 3) {
            int h = std::atoi(toks[2].c_str());
            if (vh::invoke<BOOL>(kClearBlip, h) != FALSE) ++affected;
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"op\":\"%s\",\"total\":%zu,\"affected\":%d}",
                      jsonEscape(sub).c_str(), blips.size(), affected);
        return buf;
    }
    if (verb == "NATIVE_CALL" || verb == "NATIVE_TICK") {
        if (toks.size() < 2) {
            return jsonError("usage: NATIVE_CALL <hexHash> [args...] | NATIVE_TICK <hexHash|clear> [args...]");
        }
        if (verb == "NATIVE_TICK" && toLowerCopy(toks[1]) == "clear") {
            g_nativeTicks.clear();
            return "{\"ok\":true,\"cleared\":true}";
        }
        const uint64_t hash = std::strtoull(toks[1].c_str(), nullptr, 16);
        if (!hash) return jsonError("invalid hex native hash");
        if (!nativeExists(hash)) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "{\"ok\":false,\"hash\":\"0x%016llX\",\"exists\":false,\"error\":\"native not found\"}",
                          static_cast<unsigned long long>(hash));
            return buf;
        }
        NativeTestEntry e{};
        e.hash = hash;
        for (size_t i = 2; i < toks.size() && e.argc < 4; ++i) {
            const std::string& a = toks[i];
            if (a.size() >= 2 && a[0] == 'f' && a[1] == ':') {
                float fv = static_cast<float>(std::atof(a.c_str() + 2));
                uint64_t bits = 0;
                std::memcpy(&bits, &fv, sizeof(float));
                e.args[e.argc++] = bits;
            } else {
                e.args[e.argc++] = std::strtoull(a.c_str(), nullptr, 0);
            }
        }
        if (verb == "NATIVE_TICK") {
            bool updated = false;
            for (auto& existing : g_nativeTicks) {
                if (existing.hash == hash) {
                    existing = e;
                    updated = true;
                    break;
                }
            }
            if (!updated) g_nativeTicks.push_back(e);
            invokeNativeTest(e);
            char buf[192];
            std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"mode\":\"tick\",\"hash\":\"0x%016llX\",\"argc\":%d,\"active_ticks\":%zu}",
                          static_cast<unsigned long long>(hash), e.argc, g_nativeTicks.size());
            return buf;
        }
        const uint64_t ret = invokeNativeTest(e);
        char buf[192];
        std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"mode\":\"once\",\"hash\":\"0x%016llX\",\"argc\":%d,\"ret\":\"0x%016llX\"}",
                      static_cast<unsigned long long>(hash), e.argc, static_cast<unsigned long long>(ret));
        return buf;
    }
    if (verb == "RELOAD") {
        g_nativeTicks.clear();
        clearAllSynthKeys();
        releaseMcpCam();
        g_pendingReload.store(true, std::memory_order_release);
        return "{\"ok\":true,\"reloading\":true}";
    }
    return jsonError("unknown command: " + verb);
}

static std::string executeOnFiber(const std::string& cmd) {
    if (g_stopping.load(std::memory_order_acquire)) {
        return jsonError("bridge stopping");
    }
    {
        std::string trimmed = cmd;
        while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == '\n' || trimmed.back() == ' ')) {
            trimmed.pop_back();
        }
        std::string up = trimmed;
        for (char& c : up) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        if (up == "OVERLAY_SHOT") {
            return handleOverlayShot();
        }
    }
    if (!g_fiberTicked.load(std::memory_order_acquire)) {
        std::string up = cmd;
        while (!up.empty() && (up.back() == '\r' || up.back() == '\n' || up.back() == ' ')) up.pop_back();
        for (char& c : up) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        if (up == "PING") {
            return std::string("{\"ok\":true,\"mod\":\"VodkaMCPBridge\",\"version\":\"") + kVersion +
                   "\",\"fiber_ready\":false}";
        }
        if (up == "STATUS") {
            return std::string("{\"ok\":true,\"mod\":\"VodkaMCPBridge\",\"version\":\"") + kVersion +
                   "\",\"ingame\":false,\"fiber_ready\":false}";
        }
        return jsonError("game script fiber not running yet (still in menu/loading)");
    }
    {
        std::lock_guard<std::mutex> lk(g_cmdMutex);
        g_pendingCmd    = cmd;
        g_cmdResponse.clear();
        g_hasPendingCmd = true;
        ResetEvent(g_respEvent);
    }
    SetEvent(g_reqEvent);

    HANDLE waits[2] = {g_respEvent, g_stopEvent};
    DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 5000);
    if (wr == WAIT_OBJECT_0) {
        std::lock_guard<std::mutex> lk(g_cmdMutex);
        return g_cmdResponse;
    }
    if (wr == WAIT_OBJECT_0 + 1) {
        return jsonError("bridge stopping");
    }
    {
        std::lock_guard<std::mutex> lk(g_cmdMutex);
        g_hasPendingCmd = false;
    }
    return jsonError("timeout waiting for game script fiber");
}

static DWORD WINAPI pipeServerThread(LPVOID) {
    HANDLE ovEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ovEvent) return 0;

    while (!g_stopping.load(std::memory_order_acquire)) {
        HANDLE hPipe = CreateNamedPipeW(
            kPipeName,
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            1,
            16384,
            16384,
            1000,
            nullptr);
        if (hPipe == INVALID_HANDLE_VALUE) {
            if (WaitForSingleObject(g_stopEvent, 200) == WAIT_OBJECT_0) break;
            continue;
        }

        OVERLAPPED ov{};
        ov.hEvent = ovEvent;
        ResetEvent(ovEvent);

        BOOL connected = ConnectNamedPipe(hPipe, &ov);
        if (!connected) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                HANDLE waits[2] = {ovEvent, g_stopEvent};
                DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                if (wr != WAIT_OBJECT_0) {
                    CancelIoEx(hPipe, &ov);
                    CloseHandle(hPipe);
                    break;
                }
                DWORD dummy = 0;
                connected = GetOverlappedResult(hPipe, &ov, &dummy, FALSE);
            } else if (err == ERROR_PIPE_CONNECTED) {
                connected = TRUE;
            }
        }

        if (connected && !g_stopping.load(std::memory_order_acquire)) {
            std::string reqBuf;
            char tmp[2048];
            while (!g_stopping.load(std::memory_order_acquire)) {
                OVERLAPPED rov{};
                rov.hEvent = ovEvent;
                ResetEvent(ovEvent);
                DWORD bytesRead = 0;
                BOOL ok = ReadFile(hPipe, tmp, sizeof(tmp), &bytesRead, &rov);
                if (!ok) {
                    DWORD err = GetLastError();
                    if (err == ERROR_IO_PENDING) {
                        HANDLE waits[2] = {ovEvent, g_stopEvent};
                        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 3000);
                        if (wr != WAIT_OBJECT_0) {
                            CancelIoEx(hPipe, &rov);
                            break;
                        }
                        if (!GetOverlappedResult(hPipe, &rov, &bytesRead, FALSE)) break;
                    } else {
                        break;
                    }
                }
                if (bytesRead == 0) break;
                reqBuf.append(tmp, bytesRead);
                if (reqBuf.find('\n') != std::string::npos || reqBuf.size() > 8192) break;
            }

            if (!reqBuf.empty()) {
                size_t nl = reqBuf.find('\n');
                std::string line = (nl != std::string::npos) ? reqBuf.substr(0, nl) : reqBuf;
                std::string resp = executeOnFiber(line) + "\n";

                OVERLAPPED wov{};
                wov.hEvent = ovEvent;
                ResetEvent(ovEvent);
                DWORD written = 0;
                BOOL wok = WriteFile(hPipe, resp.data(), static_cast<DWORD>(resp.size()), &written, &wov);
                if (!wok && GetLastError() == ERROR_IO_PENDING) {
                    HANDLE waits[2] = {ovEvent, g_stopEvent};
                    if (WaitForMultipleObjects(2, waits, FALSE, 2000) == WAIT_OBJECT_0) {
                        GetOverlappedResult(hPipe, &wov, &written, FALSE);
                    } else {
                        CancelIoEx(hPipe, &wov);
                    }
                }
                FlushFileBuffers(hPipe);
            }
        }

        DisconnectNamedPipe(hPipe);
        CloseHandle(hPipe);
    }

    CloseHandle(ovEvent);
    return 0;
}

static void scriptMain() {
    g_startMs = GetTickCount64();
    g_fiberTicked.store(true, std::memory_order_release);
    logLine("[VodkaMCPBridge] v1.4.2 started (pipe: \\\\.\\pipe\\VodkaMCPBridge, CAM_FRAME + Surface-Biased Macro DoF + SCAN_AREA/FIND_SPOT + SET_TIME/SET_WEATHER + KEY_HOLD + OVERLAY_SHOT ready)");
    resolveVhKeyboardVec();
    resolveVhOverlayShotFlag();

    while (!g_stopping.load(std::memory_order_acquire)) {
        WAIT(g_nativeTicks.empty() ? 10 : 0);
        if (g_stopping.load(std::memory_order_acquire)) break;

        for (const auto& nt : g_nativeTicks) {
            invokeNativeTest(nt);
        }

        // Continuously hold drift-free MCP scripted camera + live target tracking & DoF autofocus
        if (g_mcpCam.active) {
            evaluateAndApplyMcpCam(/*forcePlace=*/false);
        }
        if (g_lockClock) {
            const ULONGLONG nowMs = GetTickCount64();
            if (nowMs - g_lastClockLockMs >= 4000) {
                g_lastClockLockMs = nowMs;
                constexpr uint64_t kSetClockTimeHash = 0x04D21127C5AD3A60ull;
                if (nativeExists(kSetClockTimeHash)) {
                    vh::invoke<void>(kSetClockTimeHash, g_lockClockH, g_lockClockM, g_lockClockS, FALSE);
                }
            }
        }

        std::string cmd;
        bool hasCmd = false;
        {
            std::lock_guard<std::mutex> lk(g_cmdMutex);
            if (g_hasPendingCmd) {
                cmd = g_pendingCmd;
                g_hasPendingCmd = false;
                hasCmd = true;
            }
        }
        if (hasCmd) {
            std::string resp = dispatchCommandOnFiber(cmd);
            {
                std::lock_guard<std::mutex> lk(g_cmdMutex);
                g_cmdResponse = std::move(resp);
            }
            SetEvent(g_respEvent);
        }

        if (g_pendingReload.exchange(false, std::memory_order_acq_rel)) {
            releaseMcpCam();
            WAIT(50);
            HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
            if (vh) {
                using ReloadFn = void (*)();
                auto fn = reinterpret_cast<ReloadFn>(GetProcAddress(vh, "requestPluginReload"));
                if (fn) {
                    logLine("[VodkaMCPBridge] requesting ViceHook plugin reload");
                    fn();
                }
            }
        }
    }

    releaseMcpCam();
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_module   = hModule;
        g_stopping.store(false, std::memory_order_release);
        g_pendingReload.store(false, std::memory_order_release);
        g_fiberTicked.store(false, std::memory_order_release);
        g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        g_reqEvent  = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_respEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        g_pipeThread = CreateThread(nullptr, 0, pipeServerThread, nullptr, 0, nullptr);
        scriptRegister(hModule, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        uninstallSynthKeyHook();
        g_stopping.store(true, std::memory_order_release);
        if (g_stopEvent) SetEvent(g_stopEvent);
        if (g_pipeThread) {
            WaitForSingleObject(g_pipeThread, 1500);
            CloseHandle(g_pipeThread);
            g_pipeThread = nullptr;
        }
        scriptUnregister(hModule);
        if (g_stopEvent) { CloseHandle(g_stopEvent); g_stopEvent = nullptr; }
        if (g_reqEvent)  { CloseHandle(g_reqEvent);  g_reqEvent  = nullptr; }
        if (g_respEvent) { CloseHandle(g_respEvent); g_respEvent = nullptr; }
    }
    return TRUE;
}
