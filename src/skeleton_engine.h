// src/skeleton_engine.h — GTA VI (1.0.2.1) crSkeleton inspector, JSON dumper, auto-calibrating
// character basis retargeter, and lock-free triple-buffered multi-actor pose playback engine.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <type_traits>
#include <vector>

#include "addr_resolver.h"
#include "contact_tracks.h"
#include "hair_floor_collider.h"
#include "hook_stub.h"
#include "diag_switch.h"
#include "natives.h"
#include "oanim.h"

namespace ostim::skel {

// ============================================================================
//  Verified GTA VI 1.0.2.1 (VODKA) Engine RVAs & Build Fingerprint
// ============================================================================
static constexpr uint32_t kBuildStamp       = 1794606036u;
static constexpr uint32_t kImageSize        = 0x0B06D000u;

// Known-build values; replaced only by applyResolvedAddresses() on an opted-in unknown build.
inline uint32_t           kResolvePedRva    = 0x0526E340u;
inline uint32_t           kBoneIndexRva     = 0x000746E0u;
static constexpr uint32_t kSkelPoseRva      = 0x04DA5740u;
inline uint32_t           kSkelUpdateRva    = 0x04DA4DB0u;
inline uint32_t           kWorldPosRva      = 0x04FB4F10u;
inline uint32_t           kWorldRotRva      = 0x05129280u;

static constexpr int      kMaxActors        = 8;
static constexpr int      kMaxMappedBones   = 96;
static constexpr int      kMaxSkelParts     = 48;
static constexpr int      kMaxSkelBones     = 4096;

struct SigSpec {
    uint32_t rva;
    uint8_t  len;
    uint8_t  bytes[20];
};

inline SigSpec kResolvePedSig = {
    kResolvePedRva, 6, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8}
};
inline SigSpec kBoneIndexSig = {
    kBoneIndexRva, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
                        0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38}
};
inline SigSpec kSkelUpdateSig = {
    kSkelUpdateRva, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x81,
                         0xD4, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x7E, 0x4A}
};
inline SigSpec kWorldPosSig = {
    kWorldPosRva, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68, 0xC5, 0xF8,
                       0x29, 0x74, 0x24, 0x50, 0x41, 0x83, 0xF8, 0xFF}
};
inline SigSpec kWorldRotSig = {
    kWorldRotRva, 16, {0x56, 0x57, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00,
                       0x00, 0xC5, 0x78, 0x29, 0x8C, 0x24, 0x80, 0x00}
};

// ============================================================================
//  Pure-C SEH Wrappers (NO C++ objects with destructors inside __try!)
// ============================================================================
inline uintptr_t         g_base          = 0;
inline int               g_initState     = 0;  // 0=uninitialized, 1=ok, -1=failed
inline std::atomic<int>  g_poseFaults{0};
inline std::atomic<bool> g_enablePenetrationAim{true};
inline std::atomic<bool> g_enableContactIK{true};
inline std::atomic<bool> g_useContactTracks{true};

inline uint32_t          g_imageSize     = kImageSize;

inline bool inImage(uintptr_t a) {
    return g_base != 0 && a >= g_base && a < g_base + g_imageSize;
}

template <class T>
inline bool rd(uintptr_t addr, T& out) {
    return hooks::guardedPeek(addr, &out, sizeof(T));
}

inline void skelLog(const char* msg) {
    if (!msg) return;
    logLine(msg);
    OutputDebugStringA(msg);
    OutputDebugStringA("\n");
}

inline bool sigMatchesOrDetoured(const uint8_t* p, const uint8_t* sig, size_t len, bool* outDetoured = nullptr) {
    if (outDetoured) *outDetoured = false;
    if (!p || !sig || len == 0 || len > 20) return false;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
    uint8_t cur[20] = {};
    if (!hooks::guardedPeek(addr, cur, len)) return false;
    if (std::memcmp(cur, sig, len) == 0) return true;

    // 5-byte near jump detour: E9 <rel32> (VISF / larp_loader::detour / MinHook / etc.)
    if (cur[0] == 0xE9) {
        uint8_t j5[5] = {};
        if (len >= 5) {
            std::memcpy(j5, cur, 5);
        } else if (!hooks::guardedPeek(addr, j5, 5)) {
            return false;
        }
        int32_t rel = 0;
        std::memcpy(&rel, j5 + 1, 4);
        const uintptr_t dest = static_cast<uintptr_t>(
            static_cast<intptr_t>(addr + 5) + static_cast<intptr_t>(rel));
        if (hooks::isExecutable(dest, 1)) {
            if (outDetoured) *outDetoured = true;
            return true;
        }
        return false;
    }

    // 14-byte absolute jump detour: FF 25 00 00 00 00 <abs64>
    if (len >= 6 && cur[0] == 0xFF && cur[1] == 0x25 &&
        cur[2] == 0x00 && cur[3] == 0x00 && cur[4] == 0x00 && cur[5] == 0x00) {
        uint8_t j14[14] = {};
        if (len >= 14) {
            std::memcpy(j14, cur, 14);
        } else if (!hooks::guardedPeek(addr, j14, 14)) {
            return false;
        }
        uint64_t dest = 0;
        std::memcpy(&dest, j14 + 6, 8);
        if (hooks::isExecutable(static_cast<uintptr_t>(dest), 1)) {
            if (outDetoured) *outDetoured = true;
            return true;
        }
        return false;
    }

    return false;
}

inline bool sigMatches(const SigSpec& s, bool* outDetoured = nullptr) {
    if (outDetoured) *outDetoured = false;
    if (g_base == 0) return false;
    return sigMatchesOrDetoured(
        reinterpret_cast<const uint8_t*>(g_base + s.rva), s.bytes, s.len, outDetoured);
}

inline bool guardedReadCString(uintptr_t ptr, char* out, size_t maxLen) {
    if (!out || maxLen == 0) return false;
    out[0] = '\0';
    if (ptr < 0x10000) return false;
    __try {
        const char* src = reinterpret_cast<const char*>(ptr);
        size_t i = 0;
        for (; i + 1 < maxLen; ++i) {
            const char c = src[i];
            out[i] = c;
            if (c == '\0') return true;
            if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) {
                out[0] = '\0';
                return false;
            }
        }
        out[maxLen - 1] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

inline bool guardedWriteFloat(uintptr_t addr, float val) {
    if (addr < 0x10000 || (addr & 3u) != 0) return false;
    __try {
        *reinterpret_cast<float*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline uintptr_t guardedResolvePed(const Entity* ent) {
    if (!g_base || !ent) return 0;
    __try {
        return reinterpret_cast<uintptr_t(__fastcall*)(const void*)>(g_base + kResolvePedRva)(ent);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

inline uintptr_t guardedVtableGetSkel(uintptr_t fn, uintptr_t cped) {
    if (!fn || !cped) return 0;
    __try {
        return reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(fn)(cped);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

inline int guardedBoneIndex(uintptr_t skelObj, uint32_t hash) {
    if (!g_base || skelObj < 0x10000) return -1;
    int idx = -1;
    __try {
        if (!reinterpret_cast<bool(__fastcall*)(uintptr_t, uint32_t, int*)>(
                g_base + kBoneIndexRva)(skelObj, hash, &idx)) {
            idx = -1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        idx = -1;
    }
    return idx;
}

inline std::atomic<uintptr_t> g_skelUpdateDirect{0};

#ifndef OSTIM_PENGVIN
// Build a tiny direct-call trampoline for crSkeleton::Update (kSkelUpdateRva) that executes the
// verified 14-byte position-independent prologue and jumps to +0x0E (jle +0x4A).
// Why: Third-party body-scaling mods (e.g. bbc_mods.dll) hook crSkeleton::Update to multiply bone
// scales in-place. The game's SkeletonPose pass already invoked that hook ONCE before our post-hook
// runs; calling g_base+kSkelUpdateRva 1-4 more times for our internal object-matrix recomputes
// (pose, body physics, gaze, POV head-hide) would re-trigger the third-party hook and compound
// Lucia's body scaling (S^2..S^5) on every frame! Calling the direct trampoline preserves 1x
// third-party scaling regardless of mod load order without touching or modifying any other mod's hook.
inline void initSkelUpdateDirectTrampoline(bool detoured) {
    if (g_skelUpdateDirect.load(std::memory_order_acquire) != 0) return;
    if (!g_base || kSkelUpdateRva == 0) return;
    const uintptr_t target = g_base + kSkelUpdateRva;
    uint8_t cur[16] = {};
    if (!hooks::guardedPeek(target, cur, sizeof(cur))) return;
    // Verify bytes +0x0E..+0x0F match the known jle +0x4A right after the 14-byte prologue.
    if (cur[14] != kSkelUpdateSig.bytes[14] || cur[15] != kSkelUpdateSig.bytes[15]) return;
    const bool cleanProlog = (std::memcmp(cur, kSkelUpdateSig.bytes, 14) == 0);
    if (!cleanProlog && !detoured) return;

    void* mem = VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) return;
    auto* code = static_cast<uint8_t*>(mem);
    std::memcpy(code, kSkelUpdateSig.bytes, 14);
    code[14] = 0xFF;
    code[15] = 0x25;
    code[16] = 0x00;
    code[17] = 0x00;
    code[18] = 0x00;
    code[19] = 0x00;
    const uint64_t resumeAddr = static_cast<uint64_t>(target + 14);
    std::memcpy(code + 20, &resumeAddr, 8);
    FlushInstructionCache(GetCurrentProcess(), code, 28);
    g_skelUpdateDirect.store(reinterpret_cast<uintptr_t>(code), std::memory_order_release);
    skelLog("[OStimGTA] skel::init: SkelUpdate direct-recompute trampoline ready (third-party scale-hook safe)");
}
#endif

#ifdef OSTIM_HEADLESS_SIM
namespace sim {
inline double g_nowSec = 0.0;
using SkelUpdateFn = void(*)(uintptr_t skelObj);
using WorldPosFn   = bool(*)(uintptr_t skelObj, int boneIdx, float out[3]);
using WorldRotFn   = bool(*)(uintptr_t skelObj, int boneIdx, float out[4]);
inline SkelUpdateFn g_skelUpdateFn = nullptr;
inline WorldPosFn   g_worldPosFn   = nullptr;
inline WorldRotFn   g_worldRotFn   = nullptr;
}  // namespace sim
#endif

inline void guardedSkelUpdate(uintptr_t skelObj) {
#ifdef OSTIM_HEADLESS_SIM
    if (sim::g_skelUpdateFn && skelObj) sim::g_skelUpdateFn(skelObj);
    return;
#else
    if (!g_base || skelObj < 0x10000) return;
    const uintptr_t direct = g_skelUpdateDirect.load(std::memory_order_acquire);
    const uintptr_t fnAddr = direct ? direct : (g_base + kSkelUpdateRva);
    __try {
        reinterpret_cast<void(__fastcall*)(uintptr_t)>(fnAddr)(skelObj);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_poseFaults.fetch_add(1, std::memory_order_relaxed);
    }
#endif
}

struct alignas(16) Vec4Aligned { float x = 0, y = 0, z = 0, w = 0; };

inline bool guardedWorldPos(uintptr_t skelObj, int boneIdx, float out[3]) {
#ifdef OSTIM_HEADLESS_SIM
    return (sim::g_worldPosFn && skelObj && boneIdx >= 0) ? sim::g_worldPosFn(skelObj, boneIdx, out) : false;
#else
    if (!g_base || skelObj < 0x10000 || boneIdx < 0) return false;
    Vec4Aligned v{};
    __try {
        reinterpret_cast<void(__fastcall*)(uintptr_t, Vec4Aligned*, int)>(
            g_base + kWorldPosRva)(skelObj, &v, boneIdx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z)) return false;
    out[0] = v.x; out[1] = v.y; out[2] = v.z;
    return true;
#endif
}

inline bool guardedWorldRot(uintptr_t skelObj, int boneIdx, float out[4]) {
#ifdef OSTIM_HEADLESS_SIM
    return (sim::g_worldRotFn && skelObj && boneIdx >= 0) ? sim::g_worldRotFn(skelObj, boneIdx, out) : false;
#else
    if (!g_base || skelObj < 0x10000 || boneIdx < 0) return false;
    Vec4Aligned v{};
    __try {
        reinterpret_cast<void(__fastcall*)(uintptr_t, Vec4Aligned*, int)>(
            g_base + kWorldRotRva)(skelObj, &v, boneIdx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z + v.w)) return false;
    out[0] = v.x; out[1] = v.y; out[2] = v.z; out[3] = v.w;
    return true;
#endif
}

inline bool guardedWriteFrameBone(uintptr_t frame,
                                  uintptr_t map,
                                  int boneIdx,
                                  int maxBones,
                                  size_t frameLimitBytes,
                                  const float* localQ,
                                  const float* localT,
                                  int* outWroteQ = nullptr,
                                  int* outWroteT = nullptr,
                                  uint16_t* outSrcWordQ = nullptr,
                                  uint16_t* outSrcWordT = nullptr) {
    if (frame < 0x10000 || map < 0x10000 || (frame & 15u) != 0) return false;
    if (boneIdx < 0 || boneIdx >= maxBones) return false;
    __try {
        const uint16_t* m = reinterpret_cast<const uint16_t*>(map + static_cast<size_t>(boneIdx) * 12);
        const uint16_t tOff = m[0];
        const uint16_t rOff = m[1];
        // NEVER overwrite 0xFFFFFFFF sentinel slots (shared across all unauthored bones in crFrame!)
        if (localT && tOff != 0xFFFFu) {
            const uint16_t ti = static_cast<uint16_t>(tOff & 0x7FFFu);
            const size_t byteOff = static_cast<size_t>(ti) * 4;
            if (byteOff < 0x10000u && (frameLimitBytes == 0 || byteOff + 16 <= frameLimitBytes)) {
                uint32_t* ft = reinterpret_cast<uint32_t*>(frame + byteOff);
                if (ft[0] != 0xFFFFFFFFu) {
                    std::memcpy(ft, localT, 12);
                    if (outWroteT) *outWroteT = 1;
                    if (outSrcWordT) *outSrcWordT = ti;
                }
            }
        }
        if (localQ && rOff != 0xFFFFu) {
            const uint16_t ri = static_cast<uint16_t>(rOff & 0x7FFFu);
            const size_t byteOff = static_cast<size_t>(ri) * 4;
            if (byteOff < 0x10000u && (frameLimitBytes == 0 || byteOff + 16 <= frameLimitBytes)) {
                uint32_t* fq = reinterpret_cast<uint32_t*>(frame + byteOff);
                if (fq[0] != 0xFFFFFFFFu) {
                    std::memcpy(fq, localQ, 16);
                    if (outWroteQ) *outWroteQ = 1;
                    if (outSrcWordQ) *outSrcWordQ = ri;
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Pure-C SEH helper to patch a mapped subset CopyJob destination frame (plain == 0, e.g. M:1584
// hair/lashes/cloth frame) using the exact pair table format verified in 0x04F180ED..0x04F1815D:
//   uint16_t vec4Groups; followed by vec4Groups * 4 pairs of { uint16_t srcWordIdx, uint16_t dstWordIdx }.
struct FrameOverrideEntry {
    uint16_t srcWordIdx;
    uint8_t  isQuat;  // 1 = 16B quat, 0 = 12B trans
    uint8_t  pad;
    float    val[4];
};

struct MappedCopyDiag {
    uint16_t v4Groups = 0;
    uint16_t scGroups = 0;
    uint16_t pSrc[3]  = {};
    uint16_t pDst[3]  = {};
};

inline int guardedPatchMappedCopyFrame(uintptr_t toFrame,
                                       size_t toLimBytes,
                                       uintptr_t pairMapPtr,
                                       const FrameOverrideEntry* ov,
                                       int ovCount,
                                       const uint16_t* ovLookup,
                                       int lookupWords,
                                       MappedCopyDiag* outDiag = nullptr) {
    if (toFrame < 0x10000 || pairMapPtr < 0x10000 || (toFrame & 15u) != 0 || toLimBytes < 16) return 0;
    if (!ov || ovCount <= 0) return 0;
    int hits = 0;
    __try {
        const uint16_t* p = reinterpret_cast<const uint16_t*>(pairMapPtr);
        const uint16_t vec4Groups = *p++;
        if (outDiag) outDiag->v4Groups = vec4Groups;
        if (vec4Groups > 512) return 0;
        const int totalPairs = static_cast<int>(vec4Groups) * 4;
        for (int idx = 0; idx < totalPairs; ++idx) {
            const uint16_t srcIdx = p[0];
            const uint16_t dstIdx = p[1];
            p += 2;
            if (outDiag && idx < 3) {
                outDiag->pSrc[idx] = srcIdx;
                outDiag->pDst[idx] = dstIdx;
            }
            const size_t dstOff = static_cast<size_t>(dstIdx) * 4;
            if (dstOff + 16 > toLimBytes) continue;
            if (srcIdx >= lookupWords) continue;
            const int k = static_cast<int>(ovLookup[srcIdx]) - 1;
            if (k >= 0 && k < ovCount && ov[k].srcWordIdx == srcIdx) {
                uint32_t* dst = reinterpret_cast<uint32_t*>(toFrame + dstOff);
                if (dst[0] != 0xFFFFFFFFu) {
                    std::memcpy(dst, ov[k].val, ov[k].isQuat ? 16 : 12);
                    ++hits;
                }
            }
        }
        if (outDiag) outDiag->scGroups = *p;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return hits;
    }
    return hits;
}

// ============================================================================
//  Vector & Quaternion Math Helpers
// ============================================================================
namespace math {

inline void qconj(const float q[4], float out[4]) {
    out[0] = -q[0]; out[1] = -q[1]; out[2] = -q[2]; out[3] = q[3];
}

inline void qmul(const float a[4], const float b[4], float out[4]) {
    const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    out[0] = x; out[1] = y; out[2] = z; out[3] = w;
}

inline void qrot(const float q[4], const float v[3], float out[3]) {
    const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    out[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    out[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    out[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}

inline float vdot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline void vcross(const float a[3], const float b[3], float out[3]) {
    const float x = a[1] * b[2] - a[2] * b[1];
    const float y = a[2] * b[0] - a[0] * b[2];
    const float z = a[0] * b[1] - a[1] * b[0];
    out[0] = x; out[1] = y; out[2] = z;
}

inline float vlen(const float v[3]) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

inline bool vnorm(float v[3]) {
    const float l = vlen(v);
    if (l < 1e-6f || !std::isfinite(l)) return false;
    const float inv = 1.0f / l;
    v[0] *= inv; v[1] *= inv; v[2] *= inv;
    return true;
}

// Shortest-arc unit quaternion rotating direction `fromDir` onto `toDir`.
inline void shortestArcQuat(const float fromDir[3], const float toDir[3], float outQ[4]) {
    float a[3] = {fromDir[0], fromDir[1], fromDir[2]};
    float b[3] = {toDir[0], toDir[1], toDir[2]};
    if (!vnorm(a) || !vnorm(b)) {
        outQ[0] = 0.0f; outQ[1] = 0.0f; outQ[2] = 0.0f; outQ[3] = 1.0f;
        return;
    }
    const float d = vdot(a, b);
    if (d > 0.999999f) {
        outQ[0] = 0.0f; outQ[1] = 0.0f; outQ[2] = 0.0f; outQ[3] = 1.0f;
        return;
    }
    if (d < -0.999999f) {
        float ortho[3] = {1.0f, 0.0f, 0.0f};
        if (std::fabs(a[0]) > 0.9f) { ortho[0] = 0.0f; ortho[1] = 1.0f; ortho[2] = 0.0f; }
        float ax[3];
        vcross(a, ortho, ax);
        vnorm(ax);
        outQ[0] = ax[0]; outQ[1] = ax[1]; outQ[2] = ax[2]; outQ[3] = 0.0f;
        return;
    }
    float c[3];
    vcross(a, b, c);
    outQ[0] = c[0];
    outQ[1] = c[1];
    outQ[2] = c[2];
    outQ[3] = 1.0f + d;
    qmath::normalize(outQ);
}

// Converts an orthonormal 3x3 basis with columns [R, F, U] into unit quaternion xyzw.
inline void basisColsToQuat(const float R[3], const float F[3], const float U[3], float q[4]) {
    const float m00 = R[0], m01 = F[0], m02 = U[0];
    const float m10 = R[1], m11 = F[1], m12 = U[1];
    const float m20 = R[2], m21 = F[2], m22 = U[2];
    const float trace = m00 + m11 + m22;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q[3] = 0.25f * s;
        q[0] = (m21 - m12) / s;
        q[1] = (m02 - m20) / s;
        q[2] = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q[3] = (m21 - m12) / s;
        q[0] = 0.25f * s;
        q[1] = (m01 + m10) / s;
        q[2] = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q[3] = (m02 - m20) / s;
        q[0] = (m01 + m10) / s;
        q[1] = 0.25f * s;
        q[2] = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q[3] = (m10 - m01) / s;
        q[0] = (m02 + m20) / s;
        q[1] = (m12 + m21) / s;
        q[2] = 0.25f * s;
    }
    qmath::normalize(q);
}

// Computes unit quaternion rotating orthonormal basis (srcFwd, srcSide) onto (dstFwd, dstSide)
// via R = D * S^T -> basisColsToQuat, falling back to shortestArcQuat if degenerate.
inline void twoVecAlignQuat(const float srcFwd[3], const float srcSide[3],
                            const float dstFwd[3], const float dstSide[3],
                            float outQ[4]) {
    float sx[3] = {srcFwd[0], srcFwd[1], srcFwd[2]};
    float dx[3] = {dstFwd[0], dstFwd[1], dstFwd[2]};
    if (!vnorm(sx) || !vnorm(dx)) {
        shortestArcQuat(srcFwd, dstFwd, outQ);
        return;
    }
    const float sDot = vdot(srcSide, sx);
    float sy[3] = {
        srcSide[0] - sDot * sx[0],
        srcSide[1] - sDot * sx[1],
        srcSide[2] - sDot * sx[2],
    };
    const float dDot = vdot(dstSide, dx);
    float dy[3] = {
        dstSide[0] - dDot * dx[0],
        dstSide[1] - dDot * dx[1],
        dstSide[2] - dDot * dx[2],
    };
    if (!vnorm(sy) || !vnorm(dy)) {
        shortestArcQuat(srcFwd, dstFwd, outQ);
        return;
    }
    float sz[3], dz[3];
    vcross(sx, sy, sz);
    vcross(dx, dy, dz);
    if (!vnorm(sz) || !vnorm(dz)) {
        shortestArcQuat(srcFwd, dstFwd, outQ);
        return;
    }
    // Columns of R = D * S^T: R_col_j[i] = dx[i]*sx[j] + dy[i]*sy[j] + dz[i]*sz[j]
    float R0[3], R1[3], R2[3];
    for (int i = 0; i < 3; ++i) {
        R0[i] = dx[i] * sx[0] + dy[i] * sy[0] + dz[i] * sz[0];
        R1[i] = dx[i] * sx[1] + dy[i] * sy[1] + dz[i] * sz[1];
        R2[i] = dx[i] * sx[2] + dy[i] * sy[2] + dz[i] * sz[2];
    }
    basisColsToQuat(R0, R1, R2, outQ);
}

inline float smoothstep(float e0, float e1, float x) {
    const float denom = e1 - e0;
    const float t = (std::fabs(denom) > 1e-8f) ? std::clamp((x - e0) / denom, 0.0f, 1.0f) : 0.0f;
    return t * t * (3.0f - 2.0f * t);
}

inline void closestPointOnSegment(const float p[3],
                                  const float a[3],
                                  const float b[3],
                                  float outCp[3],
                                  float& outT) {
    const float ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const float l2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
    if (l2 < 1e-10f) {
        outCp[0] = a[0]; outCp[1] = a[1]; outCp[2] = a[2];
        outT = 0.0f;
        return;
    }
    const float ap[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    const float t = std::clamp((ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / l2, 0.0f, 1.0f);
    outT = t;
    outCp[0] = a[0] + t * ab[0];
    outCp[1] = a[1] + t * ab[1];
    outCp[2] = a[2] + t * ab[2];
}

// Exact minimum distance & closest points between segments [p1,q1] and [p2,q2] (Ericson RTCD).
inline float segSegClosest(const float p1[3], const float q1[3],
                           const float p2[3], const float q2[3],
                           float& outS, float& outT,
                           float outC1[3], float outC2[3]) {
    const float d1[3] = {q1[0] - p1[0], q1[1] - p1[1], q1[2] - p1[2]};
    const float d2[3] = {q2[0] - p2[0], q2[1] - p2[1], q2[2] - p2[2]};
    const float r[3]  = {p1[0] - p2[0], p1[1] - p2[1], p1[2] - p2[2]};
    const float a = vdot(d1, d1);
    const float e = vdot(d2, d2);
    const float f = vdot(d2, r);
    constexpr float kEps = 1e-10f;

    float s = 0.0f;
    float t = 0.0f;
    if (a <= kEps && e <= kEps) {
        s = 0.0f;
        t = 0.0f;
    } else if (a <= kEps) {
        s = 0.0f;
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const float c = vdot(d1, r);
        if (e <= kEps) {
            t = 0.0f;
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const float b = vdot(d1, d2);
            const float denom = a * e - b * b;
            if (denom > 1e-12f) {
                s = std::clamp((b * f - c * e) / denom, 0.0f, 1.0f);
            } else {
                s = 0.0f;
            }
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    outS = s;
    outT = t;
    outC1[0] = p1[0] + s * d1[0];
    outC1[1] = p1[1] + s * d1[1];
    outC1[2] = p1[2] + s * d1[2];
    outC2[0] = p2[0] + t * d2[0];
    outC2[1] = p2[1] + t * d2[1];
    outC2[2] = p2[2] + t * d2[2];
    const float diff[3] = {outC1[0] - outC2[0], outC1[1] - outC2[1], outC1[2] - outC2[2]};
    return vlen(diff);
}

inline double qpcSeconds() {
#ifdef OSTIM_HEADLESS_SIM
    return sim::g_nowSec;
#else
    static double invFreq = 0.0;
    if (invFreq == 0.0) {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        invFreq = (f.QuadPart > 0) ? (1.0 / static_cast<double>(f.QuadPart)) : 0.0;
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) * invFreq;
#endif
}

}  // namespace math

}  // namespace ostim::skel

#include "self_touch.h"       // fingertips of the own hand on the own skin
#include "body_sdf.h"         // zero-alloc calibrated anisotropic GTA VI & source Body SDF (part==0, clothed+nude)
#include "hand_contact_ik.h"  // intent-preserving partial-contact hand IK, hard SDF anti-clipping & 15-phalanx finger solver
#include "penis_grip_physics.h" // bidirectional hand-driven 13-DOF Cosserat elastic 6-bone penis solver (zero feedback!)
#include "shaft_ik.h"         // analytic 6-bone shaft spline, compliant 2H BJ/HJ coordinator & symmetric aperture wrap
#include "ppa_engine.h"          // procedural penis animations (3D inertia, erection, spline flex, climax throb, thrust impact)
#include "body_physics.h"        // 3D spring-damper + relative-gravity soft-tissue body physics + breathing/spasms
#include "soft_tissue_contact.h" // biomechanical soft-tissue contact conformance (scrotum splay, belly+flanks, pec/breast/glute/thigh)

namespace ostim::skel {

// ============================================================================
//  crSkeleton & crSkeletonData Inspector
// ============================================================================
struct SkelView {
    uintptr_t obj        = 0;
    uintptr_t buf        = 0;
    uint32_t  partCount  = 0;
    uint32_t  n0         = 0;
    uint32_t  totalBones = 0;
    int32_t   n          = 0;  // posed slots

    uintptr_t slotTab() const { return buf + static_cast<size_t>(2 * n + 1) * 48; }
};

struct RawBoneData {
    float    defRot[4];      // +0x00
    float    defTrans[3];    // +0x10
    uint32_t boneId;         // +0x1C
    float    defScale[3];    // +0x20
    uint32_t pad2C;          // +0x2C
    uintptr_t namePtr;       // +0x30
    uint64_t pad38;          // +0x38
    uint32_t dofs;           // +0x40
    uint16_t pad44;          // +0x44
    int16_t  parentIndex;    // +0x46
    uint16_t index;          // +0x48
    uint8_t  pad4A[6];       // +0x4A..0x4F
};
static_assert(sizeof(RawBoneData) == 0x50, "crBoneData stride must be 0x50 (80 bytes)");

struct BoneInfo {
    int         globalIndex = -1;
    int         partIndex   = 0;
    int         slotIndex   = -1;
    int         parentIndex = -1;
    uint32_t    boneId      = 0;
    uint32_t    nameJoaat   = 0;
    uint32_t    dofs        = 0;
    std::string name;
    float       defRot[4]   = {0.0f, 0.0f, 0.0f, 1.0f};
    float       defTrans[3] = {0.0f, 0.0f, 0.0f};
    float       defScale[3] = {1.0f, 1.0f, 1.0f};
    float       bindObjRot[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float       bindObjPos[3] = {0.0f, 0.0f, 0.0f};
};

struct CalibratedBasis {
    float right[3]         = {1.0f, 0.0f, 0.0f};
    float forward[3]       = {0.0f, 1.0f, 0.0f};
    float up[3]            = {0.0f, 0.0f, 1.0f};
    float qBasis[4]        = {0.0f, 0.0f, 0.0f, 1.0f};
    float qBasisInv[4]     = {0.0f, 0.0f, 0.0f, 1.0f};
    float gtaPelvisHeight  = 0.95f;
    float hipToPelvChar[3] = {0.0f, 0.0f, 0.0f};
    float hipToSole        = 0.96f;
    float bindHeadHeight   = 1.6487f;
    float bindMouthHeight  = 1.6340f;
    float sceneScale       = 0.96f;
    float alignScale       = 1.0f;
    float toeForwardDot    = 0.0f;
    bool  calibrated       = false;
};

// Points every engine address at its signature-resolved value (0 = feature off). Unknown builds only.
inline void applyResolvedAddresses(const addr::Resolution& r) {
    g_imageSize    = r.imageSize;
    kResolvePedRva = kResolvePedSig.rva = r.rva[addr::ResolvePed];
    kBoneIndexRva  = kBoneIndexSig.rva  = r.rva[addr::BoneIndex];
    kSkelUpdateRva = kSkelUpdateSig.rva = r.rva[addr::SkelUpdate];
    kWorldPosRva   = kWorldPosSig.rva   = r.rva[addr::WorldPos];
    kWorldRotRva   = kWorldRotSig.rva   = r.rva[addr::WorldRot];
    hooks::pose_hook::kSkelPoseRva       = r.rva[addr::SkelPose];
    hooks::job_hook::g_poseJob.rva       = r.forFeature(addr::kFrameSync, addr::PoseJob);
    hooks::job_hook::g_copyJob.rva       = r.forFeature(addr::kFrameSync, addr::CopyJob);
    hooks::job_hook::g_hairCollectJob.rva = r.rva[addr::HairCollect];
    hooks::expr_hook::kExprProcessAllRva = r.rva[addr::ExprProcessAll];
}

inline bool init(uintptr_t gameBase, bool allowSignatureResolve = false) {
    if (g_initState != 0) return g_initState > 0;
    g_initState = -1;
    g_base      = gameBase;
    uint32_t pe = 0, stamp = 0, imgSize = 0;
    if (!g_base || !rd(g_base + 0x3C, pe) || pe < 0x40 || pe > 0x1000 ||
        !rd(g_base + pe + 8, stamp) || !rd(g_base + pe + 0x18 + 0x38, imgSize)) {
        skelLog("[OStimGTA] skel::init FAILED: invalid gameBase or PE header");
        return false;
    }
    if (stamp != kBuildStamp || imgSize != kImageSize) {
        char buf[192];
        std::snprintf(buf, sizeof(buf),
                      "[OStimGTA] skel::init FAILED: build mismatch (stamp=%u imgSize=0x%08X, expected %u / 0x%08X)",
                      stamp, imgSize, kBuildStamp, kImageSize);
        skelLog(buf);
        if (addr::resolve(g_base, allowSignatureResolve, &skelLog) != addr::Decision::SignatureResolved) return false;
        applyResolvedAddresses(addr::g_resolution);
        if (!sigMatchesOrDetoured(reinterpret_cast<const uint8_t*>(g_base + hooks::pose_hook::kSkelPoseRva),
                                  hooks::pose_hook::kOrigProlog, hooks::pose_hook::kPatchSize)) {
            skelLog("[OStimGTA] skel::init FAILED: SkelPose prologue mismatch at the resolved address");
            return false;
        }
    }

    if (addr::g_resolution.decision == addr::Decision::Undecided) {
        addr::resolve(g_base, allowSignatureResolve, &skelLog);  // known build: fills the address table (cloth hook needs it)
    }

    struct NamedSig {
        const char*    name;
        const SigSpec* spec;
    };
    const NamedSig kChecks[5] = {
        {"ResolvePed", &kResolvePedSig},
        {"BoneIndex",  &kBoneIndexSig},
        {"SkelUpdate", &kSkelUpdateSig},
        {"WorldPos",   &kWorldPosSig},
        {"WorldRot",   &kWorldRotSig},
    };
    for (const auto& c : kChecks) {
        bool detoured = false;
        if (!sigMatches(*c.spec, &detoured)) {
            uint8_t b[8] = {};
            hooks::guardedPeek(g_base + c.spec->rva, b, sizeof(b));
            char buf[224];
            std::snprintf(buf, sizeof(buf),
                          "[OStimGTA] skel::init FAILED: %s (RVA 0x%08X) prologue mismatch (%02X %02X %02X %02X %02X %02X %02X %02X)",
                          c.name, c.spec->rva, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
            skelLog(buf);
            return false;
        }
        if (detoured) {
            uint8_t b[6] = {};
            hooks::guardedPeek(g_base + c.spec->rva, b, sizeof(b));
            char buf[192];
            std::snprintf(buf, sizeof(buf),
                          "[OStimGTA] skel::init: %s (RVA 0x%08X) detoured by another mod (%02X %02X %02X %02X %02X %02X), accepting",
                          c.name, c.spec->rva, b[0], b[1], b[2], b[3], b[4], b[5]);
            skelLog(buf);
        }
#ifndef OSTIM_PENGVIN
        if (c.spec == &kSkelUpdateSig) {
            initSkelUpdateDirectTrampoline(detoured);
        }
#endif
    }
    g_initState = 1;
    return true;
}

inline bool isReady() { return g_initState > 0; }

inline uintptr_t resolvePed(Ped ped) {
    if (!isReady() || !ped.valid()) return 0;
    return guardedResolvePed(&ped);
}

// ============================================================================
//  GTA VI Uniform Entity Body Size (CPed + 0x40 & 3 Owned Matrices)
// ============================================================================
inline float readPedBodySize(uintptr_t cped) {
    if (cped < 0x10000) return 0.0f;
    float m[16] = {};
    if (!hooks::guardedPeek(cped + 0x40, m, sizeof(m))) return 0.0f;
    const float w1 = m[7];
    const float w2 = m[11];
    if (!std::isfinite(w1) || !std::isfinite(w2) ||
        std::fabs(w1) > 0.30f || std::fabs(w2) > 0.30f ||
        std::fabs(w1 - w2) > 1e-4f) {
        return 0.0f;
    }
    return 1.0f + w1;
}

inline bool writePedBodySize(uintptr_t cped, float targetScale) {
    if (cped < 0x10000 || !std::isfinite(targetScale)) return false;
    const float clamped = std::clamp(targetScale, 0.80f, 1.25f);
    const float want    = clamped - 1.0f;

    float pm[16] = {};
    if (!hooks::guardedPeek(cped + 0x40, pm, sizeof(pm))) return false;
    const float pw1 = pm[7];
    const float pw2 = pm[11];
    if (!std::isfinite(pw1) || !std::isfinite(pw2) ||
        std::fabs(pw1) > 0.30f || std::fabs(pw2) > 0.30f ||
        std::fabs(pw1 - pw2) > 1e-4f) {
        return false;
    }

    uintptr_t oa = 0, ob = 0;
    rd(cped + 0x28, oa);
    rd(cped + 0x38, ob);
    const uintptr_t mats[4] = {
        cped + 0x40,
        (oa > 0x10000) ? (oa + 0x160) : 0,
        (oa > 0x10000) ? (oa + 0x1E0) : 0,
        (ob > 0x10000) ? (ob + 0x50)  : 0,
    };

    for (int k = 0; k < 4; ++k) {
        const uintptr_t addr = mats[k];
        if (addr <= 0x10000) continue;
        float m[16] = {};
        if (k == 0) {
            std::memcpy(m, pm, sizeof(m));
        } else {
            // guardedPeek is already SEH-protected (__try/__except); avoid VirtualQuery syscalls on hot tick!
            if (!hooks::guardedPeek(addr, m, sizeof(m))) continue;
            const float w1 = m[7];
            const float w2 = m[11];
            if (!std::isfinite(w1) || !std::isfinite(w2) ||
                std::fabs(w1) > 0.30f || std::fabs(w2) > 0.30f ||
                std::fabs(w1 - w2) > 1e-4f) {
                continue;
            }
            if (std::fabs(m[12] - pm[12]) > 1.0f ||
                std::fabs(m[13] - pm[13]) > 1.0f ||
                std::fabs(m[14] - pm[14]) > 1.0f) {
                continue;
            }
        }
        if (std::fabs(m[7] - want) >= 1e-5f || std::fabs(m[11] - want) >= 1e-5f) {
            guardedWriteFloat(addr + 0x1C, want);
            guardedWriteFloat(addr + 0x2C, want);
        }
    }
    return true;
}

// Reload-safe pure-SEH backup of original body sizes for active scene peds (restored on DLL reload)
struct BodySizeBackupSlot {
    std::atomic<uintptr_t> cped{0};
    std::atomic<float>     origSize{1.0f};
    std::atomic<float>     appliedScale{1.0f};
};
inline BodySizeBackupSlot g_bodySizeBackup[kMaxActors];

inline void clearAllOrigBodySizeForReload() {
    for (int i = 0; i < kMaxActors; ++i) {
        g_bodySizeBackup[i].cped.store(0, std::memory_order_release);
    }
}

inline void restoreAllOrigBodySizesOnUnload() {
    for (int i = 0; i < kMaxActors; ++i) {
        const uintptr_t cped = g_bodySizeBackup[i].cped.exchange(0, std::memory_order_acq_rel);
        if (cped > 0x10000) {
            const float orig    = g_bodySizeBackup[i].origSize.load(std::memory_order_relaxed);
            const float applied = g_bodySizeBackup[i].appliedScale.load(std::memory_order_relaxed);
            if (std::isfinite(orig) && orig >= 0.70f && orig <= 1.30f &&
                std::isfinite(applied) && applied >= 0.70f && applied <= 1.30f) {
                // Verify cped memory still holds our scaled ped (guards against freed/reused heap)
                const float curScale = readPedBodySize(cped);
                if (curScale > 0.0f && std::fabs(curScale - applied) < 0.005f) {
                    writePedBodySize(cped, orig);
                }
            }
        }
    }
}

inline float readPedBodySizeByHandle(Ped ped) {
    const uintptr_t cped = resolvePed(ped);
    return (cped != 0) ? readPedBodySize(cped) : 0.0f;
}

inline bool writePedBodySizeByHandle(Ped ped, float targetScale) {
    const uintptr_t cped = resolvePed(ped);
    if (cped <= 0x10000 || !std::isfinite(targetScale)) return false;

    const float clamped = std::clamp(targetScale, 0.80f, 1.25f);
    int foundIdx = -1;
    int freeIdx  = -1;
    for (int i = 0; i < kMaxActors; ++i) {
        const uintptr_t cur = g_bodySizeBackup[i].cped.load(std::memory_order_relaxed);
        if (cur == cped) {
            foundIdx = i;
            break;
        }
        if (cur == 0 && freeIdx < 0) freeIdx = i;
    }

    float capturedOrig = 0.0f;
    if (foundIdx < 0 && freeIdx >= 0) {
        const float curSize = readPedBodySize(cped);
        if (curSize >= 0.70f && curSize <= 1.30f && std::fabs(clamped - curSize) > 1e-4f) {
            capturedOrig = curSize;
        }
    }

    const bool ok = writePedBodySize(cped, clamped);
    if (ok) {
        if (foundIdx >= 0) {
            const float orig = g_bodySizeBackup[foundIdx].origSize.load(std::memory_order_relaxed);
            if (std::fabs(clamped - orig) <= 1e-4f) {
                g_bodySizeBackup[foundIdx].cped.store(0, std::memory_order_release);
            } else {
                g_bodySizeBackup[foundIdx].appliedScale.store(clamped, std::memory_order_release);
            }
        } else if (freeIdx >= 0 && capturedOrig > 0.0f) {
            g_bodySizeBackup[freeIdx].origSize.store(capturedOrig, std::memory_order_relaxed);
            g_bodySizeBackup[freeIdx].appliedScale.store(clamped, std::memory_order_relaxed);
            g_bodySizeBackup[freeIdx].cped.store(cped, std::memory_order_release);
        }
    }
    return ok;
}

inline bool openSkeletonFromCPed(uintptr_t cped, SkelView& s) {
    s = {};
    if (!isReady() || cped < 0x10000) return false;
    uintptr_t vt = 0, fn = 0;
    if (!rd(cped, vt) || !inImage(vt) || !rd(vt + 0xA8, fn) || !inImage(fn)) return false;
    const uintptr_t obj = guardedVtableGetSkel(fn, cped);
    if (obj < 0x10000) return false;

    if (!rd(obj + 0x00, s.buf) || !rd(obj + 0x14, s.partCount) ||
        !rd(obj + 0x1D0, s.n0) || !rd(obj + 0x1D4, s.totalBones) || !rd(obj + 0x1D8, s.n)) {
        return false;
    }
    if (s.n <= 0 || s.n > 2048 || s.totalBones == 0 || s.totalBones > kMaxSkelBones ||
        s.partCount == 0 || s.partCount > kMaxSkelParts || s.n0 > s.totalBones) {
        return false;
    }
    const size_t minBufBytes = static_cast<size_t>(2 * s.n + 1) * 48 + static_cast<size_t>(s.totalBones) * 2;
    if (!hooks::isReadable(s.buf, minBufBytes)) return false;
    s.obj = obj;
    return true;
}

inline bool openSkeleton(Ped ped, SkelView& s) {
    const uintptr_t cped = resolvePed(ped);
    return cped != 0 && openSkeletonFromCPed(cped, s);
}

inline int boneIndexByName(uintptr_t skelObj, const char* name) {
    if (!isReady() || !name || !*name) return -1;
    return guardedBoneIndex(skelObj, joaat(name));
}

inline int slotOfBone(const SkelView& s, int boneIdx) {
    if (boneIdx < 0 || boneIdx >= static_cast<int>(s.totalBones)) return -1;
    int16_t slot = -1;
    if (!rd(s.slotTab() + static_cast<size_t>(boneIdx) * 2, slot)) return -1;
    if (slot < 0 || slot >= s.n) return -1;
    return static_cast<int>(slot);
}

inline int parentOfBone(const SkelView& s, int boneIdx) {
    if (boneIdx < 0 || boneIdx >= static_cast<int>(s.totalBones)) return -1;
    int16_t par = -1;
    if (boneIdx < static_cast<int>(s.n0)) {
        uintptr_t sd = 0, parTab = 0;
        if (rd(s.obj + 0x18, sd) && sd > 0x10000 && rd(sd + 0x40, parTab) && parTab > 0x10000) {
            rd(parTab + static_cast<size_t>(boneIdx) * 2, par);
        }
    } else {
        uintptr_t extraPar = 0;
        if (rd(s.obj + 0x198, extraPar) && extraPar > 0x10000) {
            rd(extraPar + static_cast<size_t>(boneIdx - static_cast<int>(s.n0)) * 2, par);
        }
    }
    return static_cast<int>(par);
}

// Reads all bones across all crSkeletonData parts and computes object-space bind pose transforms.
inline bool readFullBindPose(const SkelView& s, std::vector<BoneInfo>& outBones) {
    outBones.clear();
    outBones.resize(s.totalBones);

    uint32_t cursor = 0;
    for (uint32_t part = 0; part < s.partCount && cursor < s.totalBones; ++part) {
        uintptr_t sd = 0;
        if (!rd(s.obj + 0x18 + static_cast<size_t>(part) * 8, sd) || sd < 0x10000) continue;
        uintptr_t bonesPtr = 0;
        uint16_t  numBones = 0;
        if (!rd(sd + 0x28, bonesPtr) || bonesPtr < 0x10000 || !rd(sd + 0x6C, numBones)) continue;
        if (numBones == 0 || numBones > kMaxSkelBones) continue;

        for (uint16_t bi = 0; bi < numBones && cursor < s.totalBones; ++bi, ++cursor) {
            RawBoneData raw{};
            if (!rd(bonesPtr + static_cast<size_t>(bi) * sizeof(RawBoneData), raw)) continue;

            BoneInfo& b = outBones[cursor];
            b.globalIndex = static_cast<int>(cursor);
            b.partIndex   = static_cast<int>(part);
            b.slotIndex   = slotOfBone(s, static_cast<int>(cursor));
            b.parentIndex = parentOfBone(s, static_cast<int>(cursor));
            b.boneId      = raw.boneId;
            b.dofs        = raw.dofs;

            char nameBuf[128] = {};
            if (guardedReadCString(raw.namePtr, nameBuf, sizeof(nameBuf)) && nameBuf[0] != '\0') {
                b.name      = nameBuf;
                b.nameJoaat = joaat(nameBuf);
            }

            for (int k = 0; k < 4; ++k) b.defRot[k]   = std::isfinite(raw.defRot[k]) ? raw.defRot[k] : (k == 3 ? 1.0f : 0.0f);
            for (int k = 0; k < 3; ++k) b.defTrans[k] = std::isfinite(raw.defTrans[k]) ? raw.defTrans[k] : 0.0f;
            for (int k = 0; k < 3; ++k) b.defScale[k] = std::isfinite(raw.defScale[k]) ? raw.defScale[k] : 1.0f;
            qmath::normalize(b.defRot);
        }
    }

    if (cursor == 0) return false;

    // Memoized DFS to compute object-space bind rotations & positions cleanly regardless of parent order.
    std::vector<uint8_t> state(s.totalBones, 0);  // 0=unvisited, 1=visiting, 2=done
    auto computeObj = [&](auto&& self, int idx, int depth) -> void {
        if (idx < 0 || idx >= static_cast<int>(s.totalBones)) return;
        if (state[idx] == 2 || state[idx] == 1 || depth > 64) return;
        state[idx] = 1;
        BoneInfo& b = outBones[idx];
        const int p = b.parentIndex;
        if (p < 0 || p >= static_cast<int>(s.totalBones) || p == idx) {
            std::memcpy(b.bindObjRot, b.defRot, 16);
            std::memcpy(b.bindObjPos, b.defTrans, 12);
        } else {
            self(self, p, depth + 1);
            const BoneInfo& par = outBones[p];
            math::qmul(par.bindObjRot, b.defRot, b.bindObjRot);
            qmath::normalize(b.bindObjRot);
            float rotatedT[3];
            math::qrot(par.bindObjRot, b.defTrans, rotatedT);
            b.bindObjPos[0] = par.bindObjPos[0] + rotatedT[0];
            b.bindObjPos[1] = par.bindObjPos[1] + rotatedT[1];
            b.bindObjPos[2] = par.bindObjPos[2] + rotatedT[2];
        }
        state[idx] = 2;
    };

    for (uint32_t i = 0; i < s.totalBones; ++i) {
        computeObj(computeObj, static_cast<int>(i), 0);
    }
    return true;
}

// Auto-calibrates GTA VI character basis C ([Right, Forward, Up]) & measures pelvisHeight from live bind pose.
inline CalibratedBasis calibrateCharacterBasis(const SkelView& s, const std::vector<BoneInfo>& bones) {
    CalibratedBasis cb{};

    auto findBone = [&](const char* name) -> int {
        const int ix = boneIndexByName(s.obj, name);
        if (ix >= 0 && ix < static_cast<int>(bones.size())) return ix;
        const uint32_t h = joaat(name);
        for (const BoneInfo& b : bones) {
            if (b.nameJoaat == h) return b.globalIndex;
        }
        return -1;
    };

    const int iPelvis = findBone("skel_pelvis");
    const int iHead   = findBone("skel_head");
    const int iLThigh = findBone("skel_l_thigh");
    const int iRThigh = findBone("skel_r_thigh");
    const int iLArm   = findBone("skel_l_upperarm");
    const int iRArm   = findBone("skel_r_upperarm");
    const int iLFoot  = findBone("skel_l_foot");
    const int iRFoot  = findBone("skel_r_foot");
    int iLToe = findBone("skel_l_toe0");
    if (iLToe < 0) iLToe = findBone("skel_l_toe");
    int iRToe = findBone("skel_r_toe0");
    if (iRToe < 0) iRToe = findBone("skel_r_toe");

    // 1. Up vector: snap to exact cardinal vertical (0,0,±1) to eliminate spine-lean pitch tilt
    float U[3] = {0.0f, 0.0f, 1.0f};
    if (iPelvis >= 0 && iHead >= 0) {
        const float dz = bones[iHead].bindObjPos[2] - bones[iPelvis].bindObjPos[2];
        if (dz < -0.05f) U[2] = -1.0f;
    }

    // 2. Right vector: L_thigh -> R_thigh (fallback: L_upperarm -> R_upperarm), projected horizontal
    float R[3] = {1.0f, 0.0f, 0.0f};
    if (iLThigh >= 0 && iRThigh >= 0) {
        for (int k = 0; k < 3; ++k) R[k] = bones[iRThigh].bindObjPos[k] - bones[iLThigh].bindObjPos[k];
    } else if (iLArm >= 0 && iRArm >= 0) {
        for (int k = 0; k < 3; ++k) R[k] = bones[iRArm].bindObjPos[k] - bones[iLArm].bindObjPos[k];
    }
    const float rProj = math::vdot(R, U);
    for (int k = 0; k < 3; ++k) R[k] -= U[k] * rProj;
    if (!math::vnorm(R)) {
        R[0] = 1.0f; R[1] = 0.0f; R[2] = 0.0f;
    }

    // 3. Forward = Up x Right (right-handed: X=Right, Y=Forward, Z=Up => Z x X = Y)
    float F[3] = {0.0f, 1.0f, 0.0f};
    math::vcross(U, R, F);
    if (!math::vnorm(F)) {
        F[0] = 0.0f; F[1] = 1.0f; F[2] = 0.0f;
    }

    // Cross-check Forward against foot -> toe vector
    float toeDir[3] = {0.0f, 0.0f, 0.0f};
    int toeCount = 0;
    if (iLFoot >= 0 && iLToe >= 0) {
        for (int k = 0; k < 3; ++k) toeDir[k] += bones[iLToe].bindObjPos[k] - bones[iLFoot].bindObjPos[k];
        ++toeCount;
    }
    if (iRFoot >= 0 && iRToe >= 0) {
        for (int k = 0; k < 3; ++k) toeDir[k] += bones[iRToe].bindObjPos[k] - bones[iRFoot].bindObjPos[k];
        ++toeCount;
    }
    if (toeCount > 0 && math::vnorm(toeDir)) {
        cb.toeForwardDot = math::vdot(F, toeDir);
        if (cb.toeForwardDot < -0.15f) {
            // Flip F and R together to maintain right-handed determinant +1
            for (int k = 0; k < 3; ++k) { F[k] = -F[k]; R[k] = -R[k]; }
            cb.toeForwardDot = -cb.toeForwardDot;
        }
    }

    // Final re-orthogonalization: R = F x U
    math::vcross(F, U, R);
    math::vnorm(R);

    std::memcpy(cb.right, R, 12);
    std::memcpy(cb.forward, F, 12);
    std::memcpy(cb.up, U, 12);
    math::basisColsToQuat(R, F, U, cb.qBasis);
    math::qconj(cb.qBasis, cb.qBasisInv);

    // Measure GTA VI pelvis height & hip-mid pivot above true ground plane (sole):
    // Prefer IK_L/R_Foot (sits directly on ground z=-1.00m), else Toe0 - 0.036m, else Foot - 0.098m.
    const int iLIkFoot = findBone("ik_l_foot");
    const int iRIkFoot = findBone("ik_r_foot");
    if (iPelvis >= 0) {
        const float pU = math::vdot(bones[iPelvis].bindObjPos, U);
        float hipMid[3] = {
            bones[iPelvis].bindObjPos[0],
            bones[iPelvis].bindObjPos[1],
            bones[iPelvis].bindObjPos[2],
        };
        if (iLThigh >= 0 && iRThigh >= 0) {
            for (int k = 0; k < 3; ++k) {
                hipMid[k] = 0.5f * (bones[iLThigh].bindObjPos[k] + bones[iRThigh].bindObjPos[k]);
            }
        }
        const float hipToPelvObj[3] = {
            bones[iPelvis].bindObjPos[0] - hipMid[0],
            bones[iPelvis].bindObjPos[1] - hipMid[1],
            bones[iPelvis].bindObjPos[2] - hipMid[2],
        };
        math::qrot(cb.qBasisInv, hipToPelvObj, cb.hipToPelvChar);

        float groundU  = pU - 1.00f;
        bool  hasGnd   = false;
        if (iLIkFoot >= 0 && iRIkFoot >= 0) {
            groundU = std::min(math::vdot(bones[iLIkFoot].bindObjPos, U),
                               math::vdot(bones[iRIkFoot].bindObjPos, U));
            hasGnd = true;
        } else if (iLIkFoot >= 0) {
            groundU = math::vdot(bones[iLIkFoot].bindObjPos, U);
            hasGnd = true;
        } else if (iRIkFoot >= 0) {
            groundU = math::vdot(bones[iRIkFoot].bindObjPos, U);
            hasGnd = true;
        } else if (iLToe >= 0 || iRToe >= 0) {
            float tu = (iLToe >= 0 && iRToe >= 0)
                           ? std::min(math::vdot(bones[iLToe].bindObjPos, U),
                                      math::vdot(bones[iRToe].bindObjPos, U))
                           : math::vdot(bones[(iLToe >= 0) ? iLToe : iRToe].bindObjPos, U);
            groundU = tu - 0.036f;
            hasGnd = true;
        } else if (iLFoot >= 0 || iRFoot >= 0) {
            float fu = (iLFoot >= 0 && iRFoot >= 0)
                           ? std::min(math::vdot(bones[iLFoot].bindObjPos, U),
                                      math::vdot(bones[iRFoot].bindObjPos, U))
                           : math::vdot(bones[(iLFoot >= 0) ? iLFoot : iRFoot].bindObjPos, U);
            groundU = fu - 0.098f;
            hasGnd = true;
        }
        if (hasGnd) {
            const float h = pU - groundU;
            if (std::isfinite(h) && h > 0.40f && h < 1.65f) {
                cb.gtaPelvisHeight = h;
            }
            const float hs = math::vdot(hipMid, U) - groundU;
            if (std::isfinite(hs) && hs >= 0.40f && hs <= 1.60f) {
                cb.hipToSole = hs;
            } else {
                cb.hipToSole = cb.gtaPelvisHeight;
            }
        } else {
            cb.hipToSole = cb.gtaPelvisHeight;
        }

        // Measure unscaled bind head & mouth heights above sole for Skyrim height normalization
        if (iHead >= 0) {
            const float hh = math::vdot(bones[iHead].bindObjPos, U) - groundU;
            if (std::isfinite(hh) && hh >= 1.10f && hh <= 2.20f) {
                cb.bindHeadHeight = hh;
            }
        }
        int iLipUp = findBone("fb_retargeting_c_lipupper");
        if (iLipUp < 0) iLipUp = findBone("fb_c_lipupper");
        int iLipLo = findBone("fb_retargeting_c_liplower");
        if (iLipLo < 0) iLipLo = findBone("fb_c_liplower");
        if (iLipUp >= 0 && iLipLo >= 0) {
            const float mh = 0.5f * (math::vdot(bones[iLipUp].bindObjPos, U) +
                                     math::vdot(bones[iLipLo].bindObjPos, U)) - groundU;
            if (std::isfinite(mh) && mh >= 1.05f && mh <= 2.15f) {
                cb.bindMouthHeight = mh;
            } else {
                cb.bindMouthHeight = cb.bindHeadHeight - 0.015f;
            }
        } else {
            cb.bindMouthHeight = cb.bindHeadHeight - 0.015f;
        }
    }
    cb.calibrated = (iPelvis >= 0 && iHead >= 0);
    return cb;
}

// ============================================================================
//  Runtime Skeleton JSON Dumper
// ============================================================================
inline std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out;
}

inline bool dumpSkeletonToJson(Ped ped, const std::string& outPath, int* outBoneCount = nullptr) {
    if (outBoneCount) *outBoneCount = 0;
    SkelView sv{};
    if (!openSkeleton(ped, sv)) return false;

    std::vector<BoneInfo> bones;
    if (!readFullBindPose(sv, bones)) return false;

    const CalibratedBasis basis = calibrateCharacterBasis(sv, bones);
    const uint64_t modelKey     = nat::getEntityModel(ped);
    const bool isMale           = nat::isPedMale(ped);

    std::ofstream f(outPath, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return false;

    char line[512];
    f << "{\n";
    std::snprintf(line, sizeof(line),
                  "  \"modelKey\": \"0x%016llX\",\n"
                  "  \"isMale\": %s,\n"
                  "  \"partCount\": %u,\n"
                  "  \"n0\": %u,\n"
                  "  \"totalBones\": %u,\n"
                  "  \"posedSlots\": %d,\n",
                  static_cast<unsigned long long>(modelKey),
                  isMale ? "true" : "false",
                  sv.partCount, sv.n0, sv.totalBones, sv.n);
    f << line;

    std::snprintf(line, sizeof(line),
                  "  \"basis\": {\n"
                  "    \"calibrated\": %s,\n"
                  "    \"gtaPelvisHeight\": %.6f,\n"
                  "    \"toeForwardDot\": %.6f,\n"
                  "    \"right\": [%.6f, %.6f, %.6f],\n"
                  "    \"forward\": [%.6f, %.6f, %.6f],\n"
                  "    \"up\": [%.6f, %.6f, %.6f],\n"
                  "    \"qBasis\": [%.6f, %.6f, %.6f, %.6f]\n"
                  "  },\n",
                  basis.calibrated ? "true" : "false",
                  basis.gtaPelvisHeight, basis.toeForwardDot,
                  basis.right[0], basis.right[1], basis.right[2],
                  basis.forward[0], basis.forward[1], basis.forward[2],
                  basis.up[0], basis.up[1], basis.up[2],
                  basis.qBasis[0], basis.qBasis[1], basis.qBasis[2], basis.qBasis[3]);
    f << line;

    f << "  \"bones\": [\n";
    for (size_t i = 0; i < bones.size(); ++i) {
        const BoneInfo& b = bones[i];
        std::snprintf(line, sizeof(line),
                      "    {\"index\": %d, \"part\": %d, \"slot\": %d, \"parent\": %d, "
                      "\"name\": \"%s\", \"joaat\": \"0x%08X\", \"boneId\": %u, \"dofs\": %u, "
                      "\"defQ\": [%.6f, %.6f, %.6f, %.6f], "
                      "\"defT\": [%.6f, %.6f, %.6f], "
                      "\"defS\": [%.6f, %.6f, %.6f], "
                      "\"bindObjQ\": [%.6f, %.6f, %.6f, %.6f], "
                      "\"bindObjP\": [%.6f, %.6f, %.6f]}%s\n",
                      b.globalIndex, b.partIndex, b.slotIndex, b.parentIndex,
                      jsonEscape(b.name).c_str(), b.nameJoaat, b.boneId, b.dofs,
                      b.defRot[0], b.defRot[1], b.defRot[2], b.defRot[3],
                      b.defTrans[0], b.defTrans[1], b.defTrans[2],
                      b.defScale[0], b.defScale[1], b.defScale[2],
                      b.bindObjRot[0], b.bindObjRot[1], b.bindObjRot[2], b.bindObjRot[3],
                      b.bindObjPos[0], b.bindObjPos[1], b.bindObjPos[2],
                      (i + 1 < bones.size()) ? "," : "");
        f << line;
    }
    f << "  ]\n}\n";
    f.flush();

    if (outBoneCount) *outBoneCount = static_cast<int>(bones.size());
    return f.good();
}

// ============================================================================
//  Lock-Free Triple-Buffered Multi-Actor Pose Playback Engine (up to 8 Actors)
// ============================================================================
struct MappedBoneEntry {
    int16_t boneIdx                  = -1;
    int16_t slotIdx                  = -1;
    int16_t parentBoneIdx            = -1;
    int16_t parentSlotIdx            = -1;
    int16_t mappedAncestorEntry      = -1;  // nearest mapped ancestor in ActorPoseSlot::bones[], or -1
    int16_t depth                    = 0;
    uint8_t oanimSlotA               = 0;
    uint8_t oanimSlotB               = 0;
    uint8_t isSpineBone              = 0;
    float   blendT                   = 0.0f;
    float   qBindObj[4]              = {0.0f, 0.0f, 0.0f, 1.0f};  // effective bind obj rot (incl. arm rest-align)
    float   qParentBindObj[4]        = {0.0f, 0.0f, 0.0f, 1.0f};
    float   qRelFromAncestorBind[4]  = {0.0f, 0.0f, 0.0f, 1.0f};  // inv(ancestor.bindObjRot) * parent.bindObjRot
};

enum class PenisTargetMode : uint8_t {
    None    = 0,  // no explicit sexual action (strict close-range <0.16m oral fallback only)
    Oral    = 1,  // blowjob / deepthroat / facefuck / 69 -> aim at closest oral giver mouth
    Handjob = 2,  // handjob / masturbation -> aim at closest gripping palm (NEVER mouth!)
    Other   = 3,  // footjob / thighjob / etc. -> pure sosBend (NEVER mouth!)
    Vaginal = 4,  // vaginalsex -> aim at the target actor's pelvis opening, on top of sosBend (NEVER mouth!)
    Anal    = 5,  // analsex    -> same, second opening
    Boobjob = 6,  // boobjob / titfuck -> aim into live female cleavage midpoint + gentle inward breast squeeze
};

struct FacialControlState {
    float           jawOpen         = 0.0f;  // 0..1
    float           oralJawExtra    = 0.0f;  // 0..1 additive FB_Jaw + synchronous lip parting for oral giver
    float           eyeYaw          = 0.0f;  // -1..1 (radians scaled inside pose callback)
    float           eyePitch        = 0.0f;  // -1..1
    float           blink           = 0.0f;  // 0..1
    float           brow            = 0.0f;  // -1..1
    float           tongueOut       = 0.0f;  // 0..1 (protruded only when moodDrivesJaw == true)
    float           mouthActionFrom = 0.0f;  // timed 0..1 fade of "scene action uses this mouth" (kiss/oral), see body_ik.h
    float           mouthActionTo   = 0.0f;
    double          mouthActionSec  = 0.0;
    bool            moodDrivesJaw   = false;
    bool            isGivingOral    = false;
    bool            isReceivingOral = false;
    PenisTargetMode penisTargetMode = PenisTargetMode::None;
    int8_t          penisTargetIdx  = -1;   // Vaginal/Anal: receiver's index in ActivePoseState::actors (set by publishAll)
    int8_t          oralTargetIdx   = -1;   // Oral giver: explicit receiver actor index for MMF/multi-actor accuracy (-1 = auto)
    float           excitement01    = 0.0f; // 0..1 arousal for PPA erection/throb & breathing/spasms
    float           stamina01       = 1.0f; // 0..1 actor stamina (1=fresh, 0.15=fatigued)
    bool            isClimaxing     = false;
    bool            isAfterglow     = false;
    bool            eyeGazeLocked   = false;  // true when Auto-Eye Contact or explicit scene gaze owns eyeball orientation
    bool            lowerUndressed  = false;  // true when lower clothing is off (or VicePeds nude custom model)
    int8_t          erectionOverride = 0;     // 0=Auto (PPA), 1=Force Erect, 2=Force Flaccid
};

// Erect shaft shape shared by the apply pass and the penetration aim solver
static constexpr float kErectShaftLenMult = 1.50f;                  // child translations k=1..5 (Skyrim SOS scale, constant length)
static constexpr float kErectGirthScale[3] = {1.12f, 1.15f, 1.15f}; // bone scale on k=1 (cascades to k=2..5)
static constexpr float kErectBendFrac[4]  = {0.85f, 0.07f, 0.05f, 0.03f};

// ============================================================================
//  Penetration aim tuning (Vaginal / Anal): the only place with these numbers
// ============================================================================
struct PenetrationSite {
    float point[3];  // opening, meters from the hip-joint midpoint: right, forward, up
    float dir[3];    // unit direction into the body
};
// Positions are given for a body whose hip joints are kRefHipSpan apart and scale with the receiver's own hip span.
static constexpr float kRefHipSpan = 0.18586f;
// GTA female: crotch bottom GM_L01_C_Pelvis_CM = (0, +0.016, -0.070) from the hip midpoint, the opening ~1 cm in front
// of it. The old point (0, -0.012, -0.060) was Skyrim anatomy (3BA Pussy02) and lands on the GTA perineum, 3.8 cm too far
// back: the shaft went in next to the anus in missionary / reverse cowgirl scenes.
static constexpr PenetrationSite kVaginalSite = {{0.0f, 0.022f, -0.066f}, {0.0f, 0.0697565f, 0.9975641f}};
static constexpr PenetrationSite kAnalSite    = {{0.0f, -0.082f, -0.024f}, {0.0f, 0.5299193f, 0.8480481f}};
static constexpr float kPenInnerFrac      = 0.50f;  // part of the inserted length used as the lever along dir
static constexpr float kPenRangeFull      = 0.05f;  // opening beyond the tip: full aim up to here (m) ...
static constexpr float kPenRangeZero      = 0.15f;  // ... none from here on
static constexpr float kPenFacingZero     = 0.0f;   // cos(angle between shaft target line and dir): none below ...
static constexpr float kPenFacingFull     = 0.35f;  // ... full above
static constexpr float kPenMaxPitchDeg    = 70.0f;  // correction limits on top of sosBend (reverse cowgirl needs -30..-60)
static constexpr float kPenMaxYawDeg      = 20.0f;
static constexpr float kPenFadeDeg        = 35.0f;  // wanted correction this far past a limit = target not plausible
// Anterior belly wall ceiling (+Y in receiver hipQ, scaled by hipSpan/kRefHipSpan):
// GTA female pubic front GM_L01_C_Pelvis_CF is at +0.085m, lower belly BM_Stomach_low at +0.095m;
// +0.055m leaves ~3.0-3.5cm margin for glans radius (~18mm) + PPA arch/1-frame thrust velocity while
// staying >2cm in front of the natural canal centerline (+0.034m at full insertion).
static constexpr float kPenBellyMaxY      = 0.055f;

struct PenisRig {
    static constexpr int kBoneCount = 6;
    int16_t parentBoneIdx         = -1;  // exact parent of MH_C_PenisBase (e.g. SKEL_Pelvis)
    int16_t boneIdx[kBoneCount]   = {-1, -1, -1, -1, -1, -1};
    int16_t slotIdx[kBoneCount]   = {-1, -1, -1, -1, -1, -1};
    float   defAngleZ[kBoneCount] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float   defRot[kBoneCount][4] = {
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };
    float   defTrans[kBoneCount][3] = {};
    float   baseFromHipChar[3]      = {0.0f, 0.085f, -0.032f};       // bind char offset of MH_C_PenisBase from hip midpoint
    float   qParLocalToChar[4]      = {0.0f, 0.0f, 0.0f, 1.0f};      // qBasisInv * parent.bindObjRot (parent local -> char)
    bool    hasAnalyticFrame        = false;
    int16_t scrotumBoneIdx  = -1;
    int16_t scrotumSlot     = -1;
    float   scrotumDefQ[4]  = {0.0f, 0.0f, 0.0f, 1.0f};
    float   scrotumDefT[3]  = {0.0f, 0.0f, 0.0f};
    float   shaftLen        = 0.0f;  // erect base -> tip chord, meters at entityScale 1
    float   chordOffsetDeg  = 0.0f;  // erect chord pitch = chordOffsetDeg + chordSlope * commanded pitch
    float   chordSlope      = 1.0f;
    float   extBaseLenMult  = 1.0f;  // external bone-scale mod multiplier captured before Step 3b (e.g. bbc_mods/Kerosene)
    float   extBaseGirth[3] = {1.0f, 1.0f, 1.0f};
    bool    extScaleCaptured = false;
    bool    hasPenis = false;
    int     sosBend  = 0;      // -10 = flaccid, -9..+9 = erect (pitch = sosBend * 8 + 5 deg)
    bool    isMale   = false;
};

static constexpr int kContactNodeCount  = 30;
static constexpr int kContactJointCount = 25;

enum ContactJoint : uint8_t {
    CJOINT_L_PALM   = 22,
    CJOINT_R_PALM   = 23,
    CJOINT_HEAD_TOP = 24,
};

struct ContactNode {
    int8_t  parNode        = -1;
    uint8_t slotA          = 0;
    uint8_t slotB          = 0;
    bool    isSpineRoot    = false;
    bool    isPelvis       = false;
    bool    validBone      = false;
    float   blendT         = 0.0f;
    float   defT[3]        = {0.0f, 0.0f, 0.0f};
    float   qEffBindObj[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};

struct ContactSpineLerp {
    int8_t nodeA = -1;  // -1 = HipMid (0.5*(nodeP[22]+nodeP[26])), else ContactNode index [3..12]
    int8_t nodeB = -1;
    float  alpha = 0.0f;
};

struct ContactRigCache {
    ContactNode      nodes[kContactNodeCount];
    ContactSpineLerp spineMap[4] = {
        { 3,  3, 0.0f},  // SLOT_SPINE0
        { 6,  6, 0.0f},  // SLOT_SPINE1
        { 9,  9, 0.0f},  // SLOT_SPINE2
        {12, 12, 0.0f},  // SLOT_NECK
    };
    float       lPalmDefT[3]    = {0.0f, 0.0f, 0.0f};
    float       rPalmDefT[3]    = {0.0f, 0.0f, 0.0f};
    float       armLenL[2]      = {0.0f, 0.0f};
    float       armLenR[2]      = {0.0f, 0.0f};
    float       headCrownOffset = 0.14f;
    selftouch::Rig          touch;
    sdf::BodySdfRig         bodySdf{};
    handik::HandLandmarkRig handRig{};
    float                   mouthRelHead[3] = {0.0f, 0.115f, -0.015f};  // lips from SKEL_Head at bind, char space (unscaled)
    bool                    valid           = false;
};

// Canonical Skyrim spine height fractions along [HipMid -> Neck] (0.0 -> 0.6296m):
// Spine0 = 8.55%, Spine1 = 27.94%, Spine2 = 50.24%, Neck = 100.0%
static constexpr float kSkySpineFracs[4]   = {0.0855f, 0.2794f, 0.5024f, 1.0000f};
// Canonical Skyrim shoulder positions relative to HipMid (meters at Skyrim scale 1.0)
static constexpr float kSkyLShldrRelHip[3] = {-0.1858f, -0.1118f, +0.5342f};
static constexpr float kSkyRShldrRelHip[3] = {+0.1858f, -0.1118f, +0.5342f};
static constexpr float kClavTargetBlendW   = 0.85f;

// Fix #2 helper: height-proportional spine blend weights for SKEL_Spine0..6
inline void computeSpineHeightBlend(float boneCharZ,
                                    float hipCharZ,
                                    float neckCharZ,
                                    size_t spineIdx,
                                    size_t spineCount,
                                    uint8_t& outSlotA,
                                    uint8_t& outSlotB,
                                    float& outBlendT) {
    const float torsoH = neckCharZ - hipCharZ;
    if (std::isfinite(torsoH) && torsoH > 0.05f) {
        const float hf = (boneCharZ - hipCharZ) / torsoH;
        if (hf <= kSkySpineFracs[0]) {
            outSlotA  = static_cast<uint8_t>(SLOT_SPINE0);
            outSlotB  = static_cast<uint8_t>(SLOT_SPINE0);
            outBlendT = 0.0f;
        } else if (hf <= kSkySpineFracs[1]) {
            outSlotA  = static_cast<uint8_t>(SLOT_SPINE0);
            outSlotB  = static_cast<uint8_t>(SLOT_SPINE1);
            outBlendT = (hf - kSkySpineFracs[0]) / (kSkySpineFracs[1] - kSkySpineFracs[0]);
        } else if (hf <= kSkySpineFracs[2]) {
            outSlotA  = static_cast<uint8_t>(SLOT_SPINE1);
            outSlotB  = static_cast<uint8_t>(SLOT_SPINE2);
            outBlendT = (hf - kSkySpineFracs[1]) / (kSkySpineFracs[2] - kSkySpineFracs[1]);
        } else {
            outSlotA  = static_cast<uint8_t>(SLOT_SPINE2);
            outSlotB  = static_cast<uint8_t>(SLOT_SPINE2);
            outBlendT = 0.0f;
        }
        return;
    }
    const float u = (spineCount > 1) ? (static_cast<float>(spineIdx) / static_cast<float>(spineCount - 1)) : 0.0f;
    if (u <= 0.5f) {
        outSlotA  = static_cast<uint8_t>(SLOT_SPINE0);
        outSlotB  = static_cast<uint8_t>(SLOT_SPINE1);
        outBlendT = u * 2.0f;
    } else {
        outSlotA  = static_cast<uint8_t>(SLOT_SPINE1);
        outSlotB  = static_cast<uint8_t>(SLOT_SPINE2);
        outBlendT = (u - 0.5f) * 2.0f;
    }
}

// Fix #3 helper: target-shoulder clavicle rest alignment (post-spine align, scale-invariant)
inline bool computeTargetClavicleAlignGta(const float qBasis[4],
                                         const float qBasisInv[4],
                                         const float qAlignSpineGta[4],
                                         const float spinePivotObj[3],
                                         const float hipMidObj[3],
                                         const float clavBindObj[3],
                                         const float uarmBindObj[3],
                                         const float skyShldrRelHip[3],
                                         float normH,
                                         float blendW,
                                         float outQ[4]) {
    outQ[0] = 0.0f; outQ[1] = 0.0f; outQ[2] = 0.0f; outQ[3] = 1.0f;
    if (!std::isfinite(normH) || normH < 0.25f) return false;

    float vRawObj[3] = {
        uarmBindObj[0] - clavBindObj[0],
        uarmBindObj[1] - clavBindObj[1],
        uarmBindObj[2] - clavBindObj[2],
    };
    if (!math::vnorm(vRawObj)) return false;
    float vRawChar[3];
    math::qrot(qBasisInv, vRawObj, vRawChar);

    // Clavicle root position after qAlignSpineGta pivots SKEL_Spine0..6 around spinePivotObj
    const float dClavObj[3] = {
        clavBindObj[0] - spinePivotObj[0],
        clavBindObj[1] - spinePivotObj[1],
        clavBindObj[2] - spinePivotObj[2],
    };
    float rotDClavObj[3];
    math::qrot(qAlignSpineGta, dClavObj, rotDClavObj);
    const float clavRelObj[3] = {
        (spinePivotObj[0] + rotDClavObj[0]) - hipMidObj[0],
        (spinePivotObj[1] + rotDClavObj[1]) - hipMidObj[1],
        (spinePivotObj[2] + rotDClavObj[2]) - hipMidObj[2],
    };
    float clavRelChar[3];
    math::qrot(qBasisInv, clavRelObj, clavRelChar);

    float vTgtChar[3] = {
        skyShldrRelHip[0] * normH - clavRelChar[0],
        skyShldrRelHip[1] * normH - clavRelChar[1],
        skyShldrRelHip[2] * normH - clavRelChar[2],
    };
    if (!math::vnorm(vTgtChar)) return false;

    const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float qFull[4], qBl[4], tmp[4];
    math::shortestArcQuat(vRawChar, vTgtChar, qFull);
    qmath::slerp(idQ, qFull, std::clamp(blendW, 0.0f, 1.0f), qBl);
    math::qmul(qBasis, qBl, tmp);
    math::qmul(tmp, qBasisInv, outQ);
    qmath::normalize(outQ);
    return true;
}

// Fix #1 helper: build 0-bias height-matched spine lerp table for ContactRigCache
inline void buildContactSpineMap(const int8_t* chainNodes,
                                 const float* chainFracs,
                                 int chainCount,
                                 ContactSpineLerp outMap[4]) {
    if (!chainNodes || !chainFracs || chainCount < 2) {
        outMap[0] = { 3,  3, 0.0f};
        outMap[1] = { 6,  6, 0.0f};
        outMap[2] = { 9,  9, 0.0f};
        outMap[3] = {12, 12, 0.0f};
        return;
    }
    for (int si = 0; si < 4; ++si) {
        const float targetFrac = kSkySpineFracs[si];
        bool placed = false;
        for (int idx = 0; idx < chainCount - 1; ++idx) {
            const float z0 = chainFracs[idx];
            const float z1 = chainFracs[idx + 1];
            if (z1 >= targetFrac - 1e-6f) {
                const float denom = z1 - z0;
                const float alpha = (denom > 1e-6f)
                                        ? std::clamp((targetFrac - z0) / denom, 0.0f, 1.0f)
                                        : 0.0f;
                outMap[si] = {chainNodes[idx], chainNodes[idx + 1], alpha};
                placed = true;
                break;
            }
        }
        if (!placed) {
            outMap[si] = {chainNodes[chainCount - 1], chainNodes[chainCount - 1], 0.0f};
        }
    }
}

// Helper-bone expressions learned from the game's own poses (see _pose_rec/gen_rules.py).
namespace helper_rules {
#include "helper_rules.inc"
}

inline std::atomic<uint32_t> g_helperRuleApplied{0}, g_helperRuleClamped{0}, g_helperFrameWrites{0};

// Rotation-from-bind log vector of a local rotation (own frame), as _pose_rec/fit_rules.py computes it.
inline bool relLog(const float defQ[4], const float q[4], float out[3]) {
    if (!std::isfinite(q[0] + q[1] + q[2] + q[3])) return false;
    float inv[4], r[4];
    math::qconj(defQ, inv);
    math::qmul(inv, q, r);
    if (r[3] < 0.0f) { r[0] = -r[0]; r[1] = -r[1]; r[2] = -r[2]; r[3] = -r[3]; }
    const float sn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    const float k  = sn > 1e-8f ? 2.0f * std::atan2(sn, r[3]) / sn : 2.0f;
    out[0] = r[0] * k; out[1] = r[1] * k; out[2] = r[2] * k;
    return true;
}

// Evaluates ONLY the pose-driven delta of learned rule `ri` relative to bind pose (x = 0),
// stripping out the static constant intercept W[j*nf + 0] (which encodes Lucia's static body shape).
// Output: outQ = local rotation delta (identity at x=0), outT = local translation delta (0 at x=0).
inline bool evalHelperRuleDelta(int ri, const float drvLog[][3], const bool drvOk[],
                                float outQ[4], float outT[3], bool countClamp = true) {
    const helper_rules::HelperRule& R = helper_rules::kHelperRules[ri];
    float x[6];
    int   m = 0;
    for (int j = 0; j < 2; ++j) {
        const int d = R.drv[j];
        if (d < 0) continue;
        if (d >= helper_rules::kHelperDriverCount || !drvOk[d]) return false;
        for (int c = 0; c < 3; ++c, ++m) {
            const float v  = drvLog[d][c];
            const float cl = std::clamp(v, R.lo[m], R.hi[m]);
            if (countClamp && cl != v) g_helperRuleClamped.fetch_add(1u, std::memory_order_relaxed);
            x[m] = cl;
        }
    }
    float f[40];
    int   nf = 0;
    f[nf++] = 1.0f;
    for (int i = 0; i < m; ++i) {
        const float v = x[i];
        f[nf++] = (v > 0.0f)  ? v          : 0.0f;
        f[nf++] = (v < 0.0f)  ? v          : 0.0f;
        f[nf++] = (v > 0.6f)  ? (v - 0.6f) : 0.0f;
        f[nf++] = (v < -0.6f) ? (v + 0.6f) : 0.0f;
        f[nf++] = (v > 1.2f)  ? (v - 1.2f) : 0.0f;
        f[nf++] = (v < -1.2f) ? (v + 1.2f) : 0.0f;
    }
    const float* W = helper_rules::kHelperCoefs + R.coefOff;
    float o[6], o0[6];
    for (int j = 0; j < 6; ++j) {
        o0[j] = W[j * nf];
        float acc = o0[j];
        for (int i = 1; i < nf; ++i) acc += f[i] * W[j * nf + i];
        o[j] = acc;
    }
    // Bound both o(x) and o(0) by the recorded limits (+20%) before differencing so extreme
    // poses stay safe while x == 0 yields an exact zero delta (preserving any ped's own body shape).
    auto clampVec3 = [](float v[3], float maxLen) {
        const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (len > maxLen && len > 0.0f) {
            const float k = maxLen / len;
            v[0] *= k; v[1] *= k; v[2] *= k;
        }
    };
    clampVec3(o,      R.maxRot);
    clampVec3(o + 3,  R.maxT);
    clampVec3(o0,     R.maxRot);
    clampVec3(o0 + 3, R.maxT);
    if (!std::isfinite(o[0] + o[1] + o[2] + o[3] + o[4] + o[5] +
                       o0[0] + o0[1] + o0[2] + o0[3] + o0[4] + o0[5])) {
        return false;
    }
    auto expRot = [](const float r[3], float q[4]) {
        const float ang = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        if (ang > 1e-7f) {
            const float sn = std::sin(0.5f * ang) / ang;
            q[0] = r[0] * sn; q[1] = r[1] * sn; q[2] = r[2] * sn; q[3] = std::cos(0.5f * ang);
        } else {
            q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
        }
    };
    float q0[4], q1[4], q0Inv[4];
    expRot(o0, q0);
    expRot(o,  q1);
    math::qconj(q0, q0Inv);
    math::qmul(q0Inv, q1, outQ);
    qmath::normalize(outQ);
    outT[0] = o[3] - o0[3];
    outT[1] = o[4] - o0[4];
    outT[2] = o[5] - o0[5];

    // Prevent extreme lumbar flexion/extension and out-of-distribution shoulder/back bends (e.g. Forcefull /
    // Sims 4 WW clips with deep lumbar arch or high clavicle angles) from firing quadratic helper spikes!
    // Smooth tanh caps preserve natural subtle motion at normal bends while eliminating tenting/gouging.
    if (R.bone) {
        auto capVecLenTanh = [&](float maxLen) {
            const float len = std::sqrt(outT[0] * outT[0] + outT[1] * outT[1] + outT[2] * outT[2]);
            if (len > 1e-5f) {
                const float capped = maxLen * std::tanh(len / maxLen);
                const float sc     = capped / len;
                outT[0] *= sc; outT[1] *= sc; outT[2] *= sc;
            }
        };
        if (R.bone[0] == 'b' && R.bone[3] == 's' && std::strcmp(R.bone, "bm_stomach") == 0) {
            constexpr float kMaxStomachY = 0.012f;  // +-1.2 cm max symmetric belly push/pull
            const float absY = std::fabs(outT[1]);
            if (absY > 1e-5f) {
                const float cappedY = (outT[1] >= 0.0f ? 1.0f : -1.0f) * kMaxStomachY * std::tanh(absY / kMaxStomachY);
                const float scale   = cappedY / outT[1];
                outT[0] *= scale;
                outT[1]  = cappedY;
                outT[2] *= scale;
                const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                float qScaled[4];
                qmath::slerp(idQ, outQ, scale, qScaled);
                std::memcpy(outQ, qScaled, 16);
            }
        } else if (R.bone[0] == 'b' && R.bone[1] == 'm' && R.bone[2] == '_') {
            if (std::strcmp(R.bone, "bm_rearspine1") == 0) {
                capVecLenTanh(0.018f);
            } else if (std::strcmp(R.bone, "bm_l_deltoidfront") == 0 ||
                       std::strcmp(R.bone, "bm_r_deltoidfront") == 0) {
                capVecLenTanh(0.032f);
            } else if (std::strcmp(R.bone, "bm_l_armpit") == 0 ||
                       std::strcmp(R.bone, "bm_r_armpit") == 0) {
                capVecLenTanh(0.028f);
            } else if (std::strcmp(R.bone, "bm_l_scapula") == 0 ||
                       std::strcmp(R.bone, "bm_r_scapula") == 0) {
                capVecLenTanh(0.024f);
            }
        } else if (R.bone[0] == 'm' && R.bone[1] == 'h' &&
                   (std::strcmp(R.bone, "mh_l_elbowlower") == 0 ||
                    std::strcmp(R.bone, "mh_r_elbowlower") == 0)) {
            // V7.9: Prevent pronated hands from yanking mh_*_elbowlower >12mm sideways out of the elbow crease
            constexpr float kMaxElbowLowerZ = 0.012f;
            const float absZ = std::fabs(outT[2]);
            if (absZ > 1e-5f) {
                outT[2] = (outT[2] >= 0.0f ? 1.0f : -1.0f) * kMaxElbowLowerZ * std::tanh(absZ / kMaxElbowLowerZ);
            }
        } else if (R.bone[0] == 'g' && R.bone[1] == 'm' && R.bone[2] == '_' &&
                   (std::strcmp(R.bone, "gm_l01_c_spine1_cf") == 0 ||
                    std::strcmp(R.bone, "gm_u01_c_spine0_cf") == 0 ||
                    std::strcmp(R.bone, "gm_u01_c_spine1_cf") == 0 ||
                    std::strcmp(R.bone, "gm_u01_c_spine3_cf") == 0)) {
            constexpr float kMaxGmFrontOutY = 0.014f;  // +1.4 cm max garment front belly push
            if (outT[1] > 1e-5f) {
                const float cappedY = kMaxGmFrontOutY * std::tanh(outT[1] / kMaxGmFrontOutY);
                const float scale   = cappedY / outT[1];
                outT[0] *= scale;
                outT[1]  = cappedY;
                outT[2] *= scale;
                const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                float qScaled[4];
                qmath::slerp(idQ, outQ, scale, qScaled);
                std::memcpy(outQ, qScaled, 16);
            }
        }
    }
    return true;
}

struct ActorPoseSlot {
    bool      active           = false;
    uintptr_t skelObj          = 0;
    int       posedSlots       = 0;
    int       totalBones       = 0;

    // Calibrated character basis, hip pivot & height scale
    float     qBasis[4]              = {0.0f, 0.0f, 0.0f, 1.0f};
    float     qBasisInv[4]           = {0.0f, 0.0f, 0.0f, 1.0f};
    float     qSpineExtraSkyChar[4]  = {0.0f, 0.0f, 0.0f, 1.0f};  // extra +0.50x spine align (Skyrim only -> 1.00x total!)
    float     gtaPelvisHeight        = 1.02f;

    // Bind-time live morph bone slots + squared axis-projection matrices R2[c][a] (maps local dst[8..10] -> char axes!)
    enum MorphBoneId : uint8_t {
        MB_PELVIS = 0, MB_L_PELVIS, MB_R_PELVIS, MB_L_BUTT, MB_R_BUTT,
        MB_STOM_LOW, MB_STOM_MID, MB_STOM_UP, MB_SPINE2, MB_L_SPINE2, MB_R_SPINE2,
        MB_SPINE4, MB_L_PEC, MB_R_PEC, MB_L_BREAST, MB_R_BREAST,
        MB_L_THIGH, MB_R_THIGH, MB_L_CALF, MB_R_CALF,
        MB_L_UARM, MB_R_UARM, MB_L_FARM, MB_R_FARM, MB_HEAD,
        MB_COUNT
    };
    struct MorphBoneSlot {
        int16_t slotIdx = -1;
        float   defT[3] = {0.0f, 0.0f, 0.0f};
        float   r2[3][3] = {{1,0,0},{0,1,0},{0,0,1}};  // R_bind[c][a]^2
        float   qParBindToChar[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    };
    MorphBoneSlot morphBones[MB_COUNT];
    float     hipToPelvChar[3] = {0.0f, 0.0f, 0.0f};
    float     hipToSole        = 0.96f;
    float     bindHeadHeight   = 1.6487f;
    float     bindMouthHeight  = 1.6340f;
    float     entityScale      = 1.0f;   // active GTA VI Body Size S_ent applied to CPed
    float     actorScale       = 1.0f;   // Skyrim SceneActorDef::scale (e.g. 1.03 M, 1.00 F)
    float     sceneScale       = 0.96f;  // shared isotropic scene scale
    float     alignScale       = 1.0f;

    // Root hierarchy (SKEL_Pelvis and SKEL_Spine_Root are siblings under SKEL_ROOT in GTA VI!)
    int16_t   rootBoneIdx        = -1;
    int16_t   rootSlot           = -1;
    float     rootBindT[3]       = {0.0f, 0.0f, 0.0f};
    float     rootBindRot[4]     = {0.0f, 0.0f, 0.0f, 1.0f};

    int16_t   spineRootBoneIdx       = -1;
    int16_t   spineRootSlot          = -1;
    float     spineRootBindT[3]      = {0.0f, 0.0f, 0.0f};
    float     spineRootBindRot[4]    = {0.0f, 0.0f, 0.0f, 1.0f};
    float     spineRootBindObjQ[4]   = {0.0f, 0.0f, 0.0f, 1.0f};
    float     spineRootParBindObjQ[4]= {0.0f, 0.0f, 0.0f, 1.0f};

    int16_t   pelvisBoneIdx      = -1;
    int16_t   pelvisSlot         = -1;
    float     pelvisBindT[3]     = {0.0f, 0.0f, 0.0f};

    // Watch_Root [534] is a direct child of SKEL_ROOT driven by pre-pose expressions;
    // re-attach it to left wrist after SkeletonUpdate so watches stay on the wrist!
    int16_t   watchRootBoneIdx   = -1;
    int16_t   watchRootSlot      = -1;
    int16_t   lWristSlot         = -1;

    // Forearm twist rig per side (0 = L, 1 = R): the pronation the retarget puts into SKEL_*_Forearm is moved to the
    // hand and spread over RB_*_Wrist01..03 / MH_*_Wrist, so the elbow (a hinge in GTA) no longer wrings like a sweet
    // wrapper. Positions of hand and fingers are unchanged: the twist axis runs through the hand joint.
    static constexpr int kMaxTwistRolls = 4;
    struct TwistRig {
        int16_t uArmSlot  = -1;
        int16_t fArmSlot  = -1;
        int16_t handSlot  = -1;
        float   fArmDefQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float   handDefQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float   axis[3]     = {1.0f, 0.0f, 0.0f};  // forearm -> hand, forearm local
        float   uAxis[3]    = {1.0f, 0.0f, 0.0f};  // upperarm -> forearm, upperarm local
        float   bendY[3]    = {0.0f, 1.0f, 0.0f};  // unit bend direction of forearm at rest, perp to uAxis
        float   bendZ[3]    = {0.0f, 0.0f, 1.0f};  // cross(uAxis, bendY)
        int     rollCount   = 0;
        int16_t rollSlot[kMaxTwistRolls] = {};
        uint8_t rollHasFemaleRule[kMaxTwistRolls] = {};
        float   rollFrac[kMaxTwistRolls] = {};
        float   rollDefQ[kMaxTwistRolls][4] = {};
        float   rollDefT[kMaxTwistRolls][3] = {};
    };
    TwistRig  twist[2];

    // Mapped bone chain (sorted topologically parent-before-child)
    int             boneCount  = 0;
    MappedBoneEntry bones[kMaxMappedBones];

    // Facial bone slots & indices for additive expressions (+ crFrame writeback)
    int16_t   retargetJawBoneIdx   = -1;
    int16_t   retargetJawSlot      = -1;
    int16_t   jawBoneIdx           = -1;  // FB_Jaw (LOD0 jaw, additive oral opening boost on top of FaceEngine)
    int16_t   jawSlot              = -1;
    float     jawOpenAxisLocal[3]  = {1.0f, 0.0f, 0.0f};
    int16_t   lipUpperBoneIdx      = -1;  // FB_C_LipUpper (for oral penis-to-mouth aim)
    int16_t   lipLowerBoneIdx      = -1;  // FB_C_LipLower
    int16_t   teethTopBoneIdx      = -1;  // FB_Teeth_Main_Top (true upper maxillary mouth-center landmark, unaffected by retargeting jaw!)
    int16_t   teethBotBoneIdx      = -1;  // FB_Teeth_Main_Bot (child of FB_Jaw — tracks the REAL visual lower jaw/lips!)
    int16_t   headBoneIdx          = -1;  // SKEL_Head
    int16_t   torsoBoneIdx         = -1;  // SKEL_Neck0 / SKEL_Spine3 upper-chest bone for POV torso-relative yaw clamp
    int16_t   neck1BoneIdx         = -1;  // SKEL_Neck1 (or Neck2 fallback) world bone for POV neck-avoidance cone
    int16_t   headSlotIdx          = -1;  // SKEL_Neck1 (flat neck-base plane) slot for POV head hide
    int16_t   neck2SlotIdx         = -1;  // SKEL_Neck2 (collapses upper neck + head flat inside Neck1 plane)
    int16_t   lHandBoneIdx         = -1;  // SKEL_L_Hand (fallback for palm aim)
    int16_t   rHandBoneIdx         = -1;  // SKEL_R_Hand
    int16_t   lThumbBoneIdx        = -1;  // SKEL_L_Finger02 (thumb tip -> finger ring center)
    int16_t   rThumbBoneIdx        = -1;  // SKEL_R_Finger02
    int16_t   lIndexBoneIdx        = -1;  // SKEL_L_Finger12 (index mid phalanx)
    int16_t   rIndexBoneIdx        = -1;  // SKEL_R_Finger12
    int16_t   lMidFingerBoneIdx    = -1;  // SKEL_L_Finger22 (middle mid phalanx)
    int16_t   rMidFingerBoneIdx    = -1;  // SKEL_R_Finger22
    int16_t   lBreastMidBoneIdx    = -1;  // SEC_L_Mid_Breast (for Boobjob cleavage target)
    int16_t   rBreastMidBoneIdx    = -1;  // SEC_R_Mid_Breast
    // Key body bones + skin radii for Auto Ground-Floor Lift (prevents bed/chair scenes from sinking into asphalt)
    static constexpr int kMaxFloorBones = 16;
    int16_t   floorBoneCount                 = 0;
    int16_t   floorBoneIdx[kMaxFloorBones]   = {};
    float     floorBoneRad[kMaxFloorBones]   = {};
    // Synchronous non-FB_Jaw lip bones (upper/lower/corners) for genuine wide oral lip parting
    static constexpr int kMaxOralLipBones = 24;
    int16_t   oralLipCount                        = 0;
    int16_t   oralLipBoneIdx[kMaxOralLipBones]    = {};
    int16_t   oralLipSlot[kMaxOralLipBones]       = {};
    float     oralLipDeltaT[kMaxOralLipBones][3]  = {};  // parent-local translation delta at oralJawExtra=1.0
    int16_t   lEyeBoneIdx          = -1;
    int16_t   lEyeSlot           = -1;
    int16_t   rEyeBoneIdx        = -1;
    int16_t   rEyeSlot           = -1;
    float     lEyeDefQ[4]        = {0.0f, 0.0f, 0.0f, 1.0f};
    float     rEyeDefQ[4]        = {0.0f, 0.0f, 0.0f, 1.0f};
    int16_t   lLidBoneIdx        = -1;
    int16_t   lLidUpperSlot      = -1;
    int16_t   rLidBoneIdx        = -1;
    int16_t   rLidUpperSlot      = -1;
    bool      lidIsRetarget      = false;  // FB_Retargeting_* uses local +Y up; fb_l_lid_upper uses +Z
    float     lLidBindT[3]       = {0.0f, 0.0f, 0.0f};
    float     rLidBindT[3]       = {0.0f, 0.0f, 0.0f};
    int16_t   lBrowBoneIdx       = -1;
    int16_t   lBrowSlot          = -1;
    int16_t   rBrowBoneIdx       = -1;
    int16_t   rBrowSlot          = -1;
    float     lBrowBindT[3]      = {0.0f, 0.0f, 0.0f};
    float     rBrowBindT[3]      = {0.0f, 0.0f, 0.0f};
    int16_t   tongueBoneIdx[3]   = {-1, -1, -1};
    int16_t   tongueSlot[3]      = {-1, -1, -1};
    float     tongueDefT[3][3]   = {
        {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
    };
    float     tongueDefQ[3][4]   = {
        {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f},
    };

    // Active clip & crossfade source (raw pointers kept alive by ActivePoseState::keepAlive[])
    const OAnimClip* clip      = nullptr;
    const OAnimClip* prevClip  = nullptr;

    // Continuous playback clock (anchor-based so pose thread evaluates at full render FPS)
    double    anchorQpcSec     = 0.0;
    float     anchorClipTime   = 0.0f;
    float     prevClipTime     = 0.0f;
    float     prevSpeed        = 1.0f;
    bool      prevLooping      = true;
    double    fadeStartQpcSec  = 0.0;
    float     fadeDurationSec  = 0.0f;
    float     speed            = 1.0f;
    bool      looping          = true;
    bool      playing          = true;

    // Per-actor alignment offsets & entity-anchored root tracking (shared 1:1 world space across all actors)
    float     offsetX            = 0.0f;
    float     offsetY            = 0.0f;
    float     heightOffset       = 0.0f;
    bool      useEntityRootPos   = false;
    float     entityRootChar[3]  = {0.0f, 0.0f, 0.98f};  // static mean target pelvis in canonical char space (scaled + hip-pivot)

    // Scene-local offset & yaw relative to sceneOrigin/sceneRad (actor.offset + live Alignment Editor)
    float     sceneLocalOff[3]   = {0.0f, 0.0f, 0.0f};
    float     sceneLocalYawRad   = 0.0f;
    float     tiltQ[4]           = {0.0f, 0.0f, 0.0f, 1.0f};  // user whole-body tilt about the hips (character space)
    bool      hasTilt            = false;

    // Baked contacts of the active scene/speed (immortal data, see contact_tracks.h) and this actor's slot in it;
    // prev* belong to prevClip and fade out with it
    const contacts::Track* contactTrack     = nullptr;
    const contacts::Track* prevContactTrack = nullptr;
    int8_t                 sceneSlot        = -1;
    int8_t                 prevSceneSlot    = -1;

    FacialControlState facial{};
    PenisRig           penis{};
    ContactRigCache    contactRig{};
    // Hip & limb frames used for penetration aim and 80+ FPS OCum/OSweat zone tracking
    int16_t   aimHipBoneIdx[2]     = {-1, -1};                  // SKEL_L_Thigh, SKEL_R_Thigh
    int16_t   thighKneeBoneIdx[2]  = {-1, -1};                  // SKEL_L_Calf, SKEL_R_Calf
    int16_t   chestBoneIdx         = -1;                        // SKEL_Spine4 -> SKEL_Spine5 -> SKEL_Spine3 (breasts/sternum)
    int16_t   bellyBoneIdx         = -1;                        // SKEL_Spine1 -> SKEL_Spine2 -> SKEL_Spine0 (navel/abdomen; direct parent of BM_Stomach)
    int16_t   bellyMidSoftBoneIdx  = -1;                        // BM_Stomach (tracks live mid-belly breathing for Belly zone!)
    int16_t   bellyLowSoftBoneIdx  = -1;                        // BM_Stomach_low (tracks live lower-belly breathing for Pelvis zone!)
    int16_t   backBoneIdx          = -1;                        // SKEL_Spine4 -> SKEL_Spine3 -> SKEL_Spine5 (mid/upper back)
    int16_t   neckZoneBoneIdx      = -1;                        // SKEL_Neck1  -> SKEL_Neck0  -> SKEL_Neck2  (mid-neck)
    int16_t   lClavicleBoneIdx     = -1;                        // SKEL_L_Clavicle
    int16_t   rClavicleBoneIdx     = -1;                        // SKEL_R_Clavicle
    int16_t   lUpperArmBoneIdx     = -1;                        // SKEL_L_UpperArm
    int16_t   rUpperArmBoneIdx     = -1;                        // SKEL_R_UpperArm
    int16_t   limbProxBoneIdx[4]   = {-1, -1, -1, -1};          // [0]=L_Calf, [1]=R_Calf, [2]=L_Forearm, [3]=R_Forearm
    int16_t   limbDistBoneIdx[4]   = {-1, -1, -1, -1};          // [0]=L_Foot, [1]=R_Foot, [2]=L_Hand,    [3]=R_Hand
    float     aimPelvBindToChar[4] = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_Pelvis world rot * this = character axes
    float     headBindToChar[4]    = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_Head world rot * this = character axes (R,F,U) in world
    float     torsoBindToChar[4]   = {0.0f, 0.0f, 0.0f, 1.0f}; // Upper-chest world rot * this = character axes (R,F,U) in world
    float     chestBindToChar[4]   = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_Spine4/5 world rot * this = character axes
    float     bellyBindToChar[4]   = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_Spine1/2 world rot * this = character axes
    float     bellyMidBindCharOff[3]  = {0.0f, 0.0f, 0.0f};    // Bind offset (BM_Stomach - SKEL_Spine1) in character frame
    float     pelvisLowBindCharOff[3] = {0.0f, 0.0f, 0.0f};    // Bind offset (BM_Stomach_low - SKEL_Pelvis) in character frame
    float     backBindToChar[4]    = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_Spine4/3 world rot * this = character axes
    float     neckBindToChar[4]    = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_Neck1/0  world rot * this = character axes
    float     lClavBindToChar[4]   = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_L_Clavicle world rot * this = character axes
    float     rClavBindToChar[4]   = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_R_Clavicle world rot * this = character axes
    float     lThighBindToChar[4]  = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_L_Thigh world rot * this = character axes (R,F,U) in world
    float     rThighBindToChar[4]  = {0.0f, 0.0f, 0.0f, 1.0f}; // SKEL_R_Thigh world rot * this = character axes (R,F,U) in world
    float     limbLocalRefFwd[4][3] = {                         // Bone-local unit vector orthogonal to (proxBindPos - distBindPos)
        {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
    };
    bool      hasThighBindRot      = false;

    // Soft-tissue & garment-morph bones (SEC_*, BM_*, MH_*, RB_*, GM_* — excluding penis/scrotum):
    //   - SEC_*/BM_*/MH_*/RB_* (isGarment=0): hold this ped's captured morphed rest rot+trans (+ zero-intercept
    //     pose delta for female helper rules) + EMA damp scale (tau=0.40s)
    //   - GM_* (isGarment=1): EMA damp runtime rot+trans+scale (tau=0.40s) (+ zero-intercept pose delta on female)
    static constexpr int kMaxSoftBones = 600;
    int16_t   softBoneCount                    = 0;
    int16_t   softBoneSlot[kMaxSoftBones]      = {};
    int16_t   softBoneRule[kMaxSoftBones]      = {};
    int16_t   softBoneIdx[kMaxSoftBones]       = {};  // global bone index (frame map)
    uint32_t  softBoneHash[kMaxSoftBones]      = {};  // JOAAT bone name hash (for preserving rest shape across rebinds)
    int16_t   helperDrvSlot[helper_rules::kHelperDriverCount] = {};
    float     helperDrvDefQ[helper_rules::kHelperDriverCount][4] = {};
    uint8_t   softBoneIsGarment[kMaxSoftBones] = {};
    uint8_t   softBoneIsBelly[kMaxSoftBones]   = {};
    float     softBoneDefQ[kMaxSoftBones][4]   = {};  // pose-neutral morphed rest local rot (fallback: crSkeletonData defRot)
    float     softBoneDefT[kMaxSoftBones][3]   = {};  // pose-neutral morphed rest local trans (fallback: crSkeletonData defTrans)

    BodyPhysicsRig            bodyPhys{};
    stcp::SoftTissueContactRig softContact{};
};
static_assert(std::is_trivially_destructible_v<ActorPoseSlot>,
              "ActorPoseSlot must be trivially destructible for in-place reset");

inline void computeTargetPelvChar(const ActorPoseSlot& a,
                                  const float rootPos[3],
                                  const float rootRotDelta[4],
                                  float out[3]) {
    const float S       = (a.entityScale > 0.25f) ? a.entityScale : 1.0f;
    const float worldSc = a.sceneScale * a.actorScale * a.alignScale;
    const float scaledHtp[3] = {
        a.hipToPelvChar[0] * S,
        a.hipToPelvChar[1] * S,
        a.hipToPelvChar[2] * S,
    };
    float pivChar[3];
    math::qrot(rootRotDelta, scaledHtp, pivChar);
    out[0] = rootPos[0] * worldSc + pivChar[0];
    out[1] = rootPos[1] * worldSc + pivChar[1];
    out[2] = rootPos[2] * worldSc + pivChar[2];
}

struct ActivePoseState {
    uint32_t      publishGen = 0;
    uint32_t      sceneGen   = 0;  // Increments ONLY on structural scene/clip/scale/transform/mode changes (never on 40Hz facial updates!)
    int           actorCount = 0;
    ActorPoseSlot actors[kMaxActors];
    // Retains ownership of all referenced OAnimClip objects for this buffer's lifetime
    std::shared_ptr<const OAnimClip> keepAlive[kMaxActors * 2];
};

inline ActivePoseState*              g_ring[3]    = {nullptr, nullptr, nullptr};
inline std::atomic<ActivePoseState*> g_liveState{nullptr};
inline std::atomic<uint32_t>         g_publishGen{0};
inline std::atomic<uint32_t>         g_sceneGen{1};
inline int                           g_nextRing   = 0;

// On-demand live in-game hand/breast diagnostic snapshot (zero overhead when idle).
// Triggered by %TEMP%\OStimGTA_diag_req.txt -> written to %TEMP%\OStimGTA_diag_hand.json.
struct LiveDiagActor {
    bool   valid            = false;
    bool   isMale           = false;
    float  entityScale      = 1.0f;
    float  sceneLocalYawRad = 0.0f;
    handik::LiveHandDiagHand hand[2]{};
    // Live post-STCP world bone positions (meters):
    // [0..1] L/R Hand, [2..4] L F00/01/02, [5..7] R F00/01/02,
    // [8..11] L Full/Mid/Top/Bot Breast, [12..15] R Full/Mid/Top/Bot Breast, [16..17] PH_L/R_Breast
    bool   hasBone[18]   = {};
    float  bonePos[18][3]= {};
    // Live worldSdf breast ellipsoids [L, R]
    bool   hasSdfBreast  = false;
    float  sdfBrCtr[2][3]= {};
    float  sdfBrRad[2][3]= {};
    float  liveTipClrBr[2] = {999.0f, 999.0f};
    int    liveTipSide[2]  = {-1, -1};
    // Live STCP breast zone & pole deltas
    float  stcpDispLoc[2][3]   = {};
    float  stcpScaleLoc[2][3]  = {{1,1,1},{1,1,1}};
    float  stcpPoleLoc[2][3][3]= {};
};
struct LiveDiagSnapshot {
    double        capturedSec = 0.0;
    int           actorCount  = 0;
    LiveDiagActor actors[kMaxActors]{};
};
inline std::atomic<int> g_liveDiagState{0};  // 0=idle, 1=requested, 2=capturing, 3=ready
inline LiveDiagSnapshot g_liveDiagSnap{};

// On-demand multi-frame breast/hand physics trace (zero overhead when idle; lazy heap buffer).
static constexpr int kMaxLiveTraceFrames = 420;
struct LiveTraceFrame {
    double tSec = 0.0;
    float  dt   = 0.0f;
    float  chestPosW[3]       = {};
    float  chestQuatW[4]      = {0.0f, 0.0f, 0.0f, 1.0f};
    // Female L/R [Full, Mid, Top, Bot] breast positions in chest-local mm
    float  brChMm[2][4][3]    = {};
    uint8_t brValid[2][4]     = {};
    // BodyPhysics & STCP deltas
    float  bodyPhysT[2][3]    = {};  // mm
    float  stcpDisp[2][3]     = {};  // mm
    float  stcpTiltDeg[2]     = {};
    float  stcpScale[2][3]    = {{1,1,1},{1,1,1}};
    float  poleLoc[2][3][3]   = {};  // mm
    float  hold[2]            = {};
    int    samples[2]         = {};
    float  effPenMm[2]        = {};
    // Closest touching partner hand wrist & index-tip in chest-local mm
    uint8_t handValid[2]      = {};
    float  handChMm[2][3]     = {};
    float  idxTipChMm[2][3]   = {};
};
inline std::atomic<int> g_liveTraceMode{0};    // 0=single-shot hand diag, 1=multi-frame trace
inline int              g_liveTraceTarget = 0; // requested frame count (1..kMaxLiveTraceFrames)
inline int              g_liveTraceCount  = 0;
inline double           g_liveTraceLastSec = 0.0;
inline LiveTraceFrame*  g_liveTraceFrames = nullptr;

inline uint32_t effectiveSceneGen(const ActivePoseState* st) {
    if (!st) return 0u;
    return (st->sceneGen != 0u) ? st->sceneGen : st->publishGen;
}

inline ActivePoseState* acquireWriteBuffer() {
    if (!g_ring[0]) {
        for (int i = 0; i < 3; ++i) g_ring[i] = new ActivePoseState();
    }
    ActivePoseState* buf = g_ring[g_nextRing];
    g_nextRing = (g_nextRing + 1) % 3;
    return buf;
}

inline void publishState(ActivePoseState* buf, bool bumpSceneGen = true) {
    buf->publishGen = g_publishGen.fetch_add(1u, std::memory_order_relaxed) + 1u;
    buf->sceneGen   = bumpSceneGen
                          ? (g_sceneGen.fetch_add(1u, std::memory_order_relaxed) + 1u)
                          : g_sceneGen.load(std::memory_order_relaxed);
    g_liveState.store(buf, std::memory_order_release);
}

inline void clearAllActors() {
    ActivePoseState* buf = acquireWriteBuffer();
    buf->actorCount = 0;
    for (int i = 0; i < kMaxActors; ++i) {
        buf->actors[i].active = false;
        buf->actors[i].skelObj = 0;
        buf->actors[i].clip = nullptr;
        buf->actors[i].prevClip = nullptr;
    }
    for (auto& sp : buf->keepAlive) sp.reset();
    publishState(buf);
}

// Evaluates current playback time of an ActorPoseSlot at QPC timestamp `nowSec`.
inline float evalActorClipTime(const ActorPoseSlot& a, double nowSec) {
    if (!a.clip) return 0.0f;
    const float dur = a.clip->duration();
    float t = a.anchorClipTime;
    if (a.playing) {
        t += static_cast<float>(nowSec - a.anchorQpcSec) * a.speed;
    }
    if (a.looping && dur > 1e-4f) {
        t = std::fmod(t, dur);
        if (t < 0.0f) t += dur;
    } else {
        t = std::clamp(t, 0.0f, dur);
    }
    return t;
}

// ============================================================================
//  Bone Mapping Builder (binds a Ped's live crSkeleton to an ActorPoseSlot)
// ============================================================================
struct DirectSlotMap {
    OAnimSlot   slot;
    const char* primary;
    const char* fallback;
};

static constexpr DirectSlotMap kDirectBoneMap[] = {
    {SLOT_PELVIS,     "skel_pelvis",     nullptr},
    {SLOT_HEAD,       "skel_head",       nullptr},

    {SLOT_L_CLAVICLE, "skel_l_clavicle", nullptr},
    {SLOT_L_UPPERARM, "skel_l_upperarm", nullptr},
    {SLOT_L_FOREARM,  "skel_l_forearm",  nullptr},
    {SLOT_L_HAND,     "skel_l_hand",     nullptr},

    {SLOT_R_CLAVICLE, "skel_r_clavicle", nullptr},
    {SLOT_R_UPPERARM, "skel_r_upperarm", nullptr},
    {SLOT_R_FOREARM,  "skel_r_forearm",  nullptr},
    {SLOT_R_HAND,     "skel_r_hand",     nullptr},

    {SLOT_L_THIGH,    "skel_l_thigh",    nullptr},
    {SLOT_L_CALF,     "skel_l_calf",     nullptr},
    {SLOT_L_FOOT,     "skel_l_foot",     nullptr},
    {SLOT_L_TOE0,     "skel_l_toe0",     "skel_l_toe"},

    {SLOT_R_THIGH,    "skel_r_thigh",    nullptr},
    {SLOT_R_CALF,     "skel_r_calf",     nullptr},
    {SLOT_R_FOOT,     "skel_r_foot",     nullptr},
    {SLOT_R_TOE0,     "skel_r_toe0",     "skel_r_toe"},

    // Left fingers (RAGE naming: finger00..02=thumb; finger10/20/30/40 are palm metacarpals —
    // leave them unmapped so they inherit SKEL_L_Hand rigidly, and map phalanges to *1..*3!)
    {SLOT_L_THUMB0,   "skel_l_finger00", "skel_l_thumb0"},
    {SLOT_L_THUMB1,   "skel_l_finger01", "skel_l_thumb1"},
    {SLOT_L_THUMB2,   "skel_l_finger02", "skel_l_thumb2"},
    {SLOT_L_INDEX0,   "skel_l_finger11", "skel_l_index0"},
    {SLOT_L_INDEX1,   "skel_l_finger12", "skel_l_index1"},
    {SLOT_L_INDEX2,   "skel_l_finger13", "skel_l_index2"},
    {SLOT_L_MIDDLE0,  "skel_l_finger21", "skel_l_middle0"},
    {SLOT_L_MIDDLE1,  "skel_l_finger22", "skel_l_middle1"},
    {SLOT_L_MIDDLE2,  "skel_l_finger23", "skel_l_middle2"},
    {SLOT_L_RING0,    "skel_l_finger31", "skel_l_ring0"},
    {SLOT_L_RING1,    "skel_l_finger32", "skel_l_ring1"},
    {SLOT_L_RING2,    "skel_l_finger33", "skel_l_ring2"},
    {SLOT_L_PINKY0,   "skel_l_finger41", "skel_l_pinky0"},
    {SLOT_L_PINKY1,   "skel_l_finger42", "skel_l_pinky1"},
    {SLOT_L_PINKY2,   "skel_l_finger43", "skel_l_pinky2"},

    // Right fingers
    {SLOT_R_THUMB0,   "skel_r_finger00", "skel_r_thumb0"},
    {SLOT_R_THUMB1,   "skel_r_finger01", "skel_r_thumb1"},
    {SLOT_R_THUMB2,   "skel_r_finger02", "skel_r_thumb2"},
    {SLOT_R_INDEX0,   "skel_r_finger11", "skel_r_index0"},
    {SLOT_R_INDEX1,   "skel_r_finger12", "skel_r_index1"},
    {SLOT_R_INDEX2,   "skel_r_finger13", "skel_r_index2"},
    {SLOT_R_MIDDLE0,  "skel_r_finger21", "skel_r_middle0"},
    {SLOT_R_MIDDLE1,  "skel_r_finger22", "skel_r_middle1"},
    {SLOT_R_MIDDLE2,  "skel_r_finger23", "skel_r_middle2"},
    {SLOT_R_RING0,    "skel_r_finger31", "skel_r_ring0"},
    {SLOT_R_RING1,    "skel_r_finger32", "skel_r_ring1"},
    {SLOT_R_RING2,    "skel_r_finger33", "skel_r_ring2"},
    {SLOT_R_PINKY0,   "skel_r_finger41", "skel_r_pinky0"},
    {SLOT_R_PINKY1,   "skel_r_finger42", "skel_r_pinky1"},
    {SLOT_R_PINKY2,   "skel_r_finger43", "skel_r_pinky2"},
};

// Tip chord of the erect shaft for this rig: the bones sit slightly off-axis, so the chord is not the commanded pitch.
inline void measureErectShaft(PenisRig& p) {
    if (!p.hasPenis) return;
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    auto chord = [&](float pitchDeg, float& outDeg, float& outLen) {
        float x = 0.0f, y = 0.0f, sx = 1.0f, sy = 1.0f;
        float ang = (90.0f + kErectBendFrac[0] * pitchDeg) * kDegToRad;
        for (int k = 1; k < PenisRig::kBoneCount; ++k) {
            if (p.slotIdx[k] < 0) continue;
            const float tx = p.defTrans[k][0] * kErectShaftLenMult * sx;
            const float ty = p.defTrans[k][1] * 0.35f * sy;  // Corona S-kink fix: damp flaccid perpendicular offset!
            x += std::cos(ang) * tx - std::sin(ang) * ty;
            y += std::sin(ang) * tx + std::cos(ang) * ty;
            if (k < 4) ang += kErectBendFrac[k] * pitchDeg * kDegToRad;
            if (k == 1) { sx = kErectGirthScale[0]; sy = kErectGirthScale[1]; }
        }
        outDeg = std::atan2(y, x) / kDegToRad - 90.0f;
        outLen = std::sqrt(x * x + y * y);
    };
    float d0 = 0.0f, d1 = 0.0f, len = 0.0f;
    chord(-45.0f, d0, len);
    chord(+45.0f, d1, len);
    const float slope = (d1 - d0) / 90.0f;
    if (!std::isfinite(d0 + d1 + len) || len < 0.05f || slope < 0.5f || slope > 1.5f) return;  // shaftLen 0 = no aim
    p.shaftLen       = len;
    p.chordSlope     = slope;
    p.chordOffsetDeg = 0.5f * (d0 + d1);
}

inline bool bindActorSkeletonFromBones(const SkelView& sv,
                                       const std::vector<BoneInfo>& allBones,
                                       bool isMale,
                                       ActorPoseSlot& outSlot,
                                       CalibratedBasis* outBasis = nullptr,
                                       const ActorPoseSlot* prevSamePed = nullptr) {
    new (&outSlot) ActorPoseSlot();  // In-place reset avoids 8.5 KB temporary on script fiber stack
    if (allBones.empty() || sv.n <= 0) return false;

    const CalibratedBasis basis = calibrateCharacterBasis(sv, allBones);
    if (outBasis) *outBasis = basis;

    outSlot.skelObj         = sv.obj;
    outSlot.posedSlots      = sv.n;
    outSlot.totalBones      = static_cast<int>(sv.totalBones);
    outSlot.gtaPelvisHeight = basis.gtaPelvisHeight;
    outSlot.hipToSole       = basis.hipToSole;
    outSlot.bindHeadHeight  = basis.bindHeadHeight;
    outSlot.bindMouthHeight = basis.bindMouthHeight;
    outSlot.sceneScale      = basis.sceneScale;
    outSlot.alignScale      = basis.alignScale;
    std::memcpy(outSlot.hipToPelvChar, basis.hipToPelvChar, 12);
    std::memcpy(outSlot.qBasis, basis.qBasis, 16);
    std::memcpy(outSlot.qBasisInv, basis.qBasisInv, 16);

    auto findBoneByNameList = [&](const char* nm) -> int {
        if (!nm || !*nm) return -1;
        if (isReady() && sv.obj >= 0x10000) {
            const int ix = boneIndexByName(sv.obj, nm);
            if (ix >= 0 && ix < static_cast<int>(allBones.size())) return ix;
        }
        const uint32_t h = joaat(nm);
        for (const BoneInfo& b : allBones) {
            if (b.nameJoaat == h) return b.globalIndex;
        }
        return -1;
    };
    auto findBone = [&](const char* primary, const char* fallback = nullptr) -> int {
        if (primary) {
            const int ix = findBoneByNameList(primary);
            if (ix >= 0) return ix;
        }
        if (fallback) {
            const int ix = findBoneByNameList(fallback);
            if (ix >= 0) return ix;
        }
        return -1;
    };

    // Capture SKEL_ROOT & SKEL_Spine_Root (siblings of SKEL_Pelvis under SKEL_ROOT)
    if (const int iRoot = findBone("skel_root"); iRoot >= 0) {
        outSlot.rootBoneIdx = static_cast<int16_t>(iRoot);
        outSlot.rootSlot    = static_cast<int16_t>(allBones[iRoot].slotIndex);
        std::memcpy(outSlot.rootBindT, allBones[iRoot].defTrans, 12);
        std::memcpy(outSlot.rootBindRot, allBones[iRoot].defRot, 16);
    }
    if (const int iSpRoot = findBone("skel_spine_root"); iSpRoot >= 0) {
        outSlot.spineRootBoneIdx = static_cast<int16_t>(iSpRoot);
        outSlot.spineRootSlot    = static_cast<int16_t>(allBones[iSpRoot].slotIndex);
        std::memcpy(outSlot.spineRootBindT, allBones[iSpRoot].defTrans, 12);
        std::memcpy(outSlot.spineRootBindRot, allBones[iSpRoot].defRot, 16);
        std::memcpy(outSlot.spineRootBindObjQ, allBones[iSpRoot].bindObjRot, 16);
        const int spPar = allBones[iSpRoot].parentIndex;
        if (spPar >= 0 && spPar < static_cast<int>(allBones.size())) {
            std::memcpy(outSlot.spineRootParBindObjQ, allBones[spPar].bindObjRot, 16);
        }
    }

    // Compute per-limb rest-pose alignment quaternions in GTA object space so GTA VI's wide 49° A-pose
    // arms match Skyrim's natural ~12° hanging-arm canonical bind pose (eliminates ~40° arm/shoulder offset).
    auto computeLimbAlignGta = [&](const char* parentName, const char* childName,
                                   float skyX, float skyY, float skyZ, float outQ[4]) {
        outQ[0] = 0.0f; outQ[1] = 0.0f; outQ[2] = 0.0f; outQ[3] = 1.0f;
        const int ip = findBone(parentName);
        const int ic = findBone(childName);
        if (ip < 0 || ic < 0) return;
        float vGta[3] = {
            allBones[ic].bindObjPos[0] - allBones[ip].bindObjPos[0],
            allBones[ic].bindObjPos[1] - allBones[ip].bindObjPos[1],
            allBones[ic].bindObjPos[2] - allBones[ip].bindObjPos[2],
        };
        if (!math::vnorm(vGta)) return;
        float vCan[3];
        math::qrot(basis.qBasisInv, vGta, vCan);
        const float vSky[3] = {skyX, skyY, skyZ};
        float qAlignChar[4], tmp[4];
        math::shortestArcQuat(vCan, vSky, qAlignChar);
        math::qmul(basis.qBasis, qAlignChar, tmp);
        math::qmul(tmp, basis.qBasisInv, outQ);
        qmath::normalize(outQ);
    };

    // 2-vector basis alignment for UpperArm, Forearm, and Hand (eliminates elbow/palm roll & wrist bend error)
    const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    auto computeTwoVecAlignGta = [&](const char* fwdFrom, const char* fwdTo,
                                     const char* sideFrom, const char* sideTo,
                                     const float skyFwd[3], const float skySide[3],
                                     float outQ[4]) -> bool {
        outQ[0] = 0.0f; outQ[1] = 0.0f; outQ[2] = 0.0f; outQ[3] = 1.0f;
        const int iFF = findBone(fwdFrom);
        const int iFT = findBone(fwdTo);
        if (iFF < 0 || iFT < 0) return false;
        float vFwdGta[3] = {
            allBones[iFT].bindObjPos[0] - allBones[iFF].bindObjPos[0],
            allBones[iFT].bindObjPos[1] - allBones[iFF].bindObjPos[1],
            allBones[iFT].bindObjPos[2] - allBones[iFF].bindObjPos[2],
        };
        if (!math::vnorm(vFwdGta)) return false;
        float vFwdCan[3];
        math::qrot(basis.qBasisInv, vFwdGta, vFwdCan);

        float qAlignChar[4];
        bool usedTwoVec = false;
        const int iSF = findBone(sideFrom);
        const int iST = findBone(sideTo);
        if (iSF >= 0 && iST >= 0) {
            float vSideGta[3] = {
                allBones[iST].bindObjPos[0] - allBones[iSF].bindObjPos[0],
                allBones[iST].bindObjPos[1] - allBones[iSF].bindObjPos[1],
                allBones[iST].bindObjPos[2] - allBones[iSF].bindObjPos[2],
            };
            if (math::vnorm(vSideGta)) {
                float vSideCan[3];
                math::qrot(basis.qBasisInv, vSideGta, vSideCan);
                math::twoVecAlignQuat(vFwdCan, vSideCan, skyFwd, skySide, qAlignChar);
                usedTwoVec = true;
            }
        }
        if (!usedTwoVec) {
            math::shortestArcQuat(vFwdCan, skyFwd, qAlignChar);
        }
        float tmp[4];
        math::qmul(basis.qBasis, qAlignChar, tmp);
        math::qmul(tmp, basis.qBasisInv, outQ);
        qmath::normalize(outQ);
        return true;
    };

    // Canonical Skyrim bind directions (OStim1PStandingM_0.hkx frame 0)
    const float skyLUArm[3]  = {-0.205190f, -0.117731f, -0.971615f};
    const float skyRUArm[3]  = {+0.205190f, -0.117731f, -0.971615f};
    const float skyLFArm[3]  = {-0.226125f, +0.455965f, -0.860792f};
    const float skyRFArm[3]  = {+0.226125f, +0.455965f, -0.860792f};
    const float skyLHand[3]  = {-0.131281f, +0.258857f, -0.956953f};
    const float skyRHand[3]  = {+0.131281f, +0.258857f, -0.956953f};
    const float skyLPalmS[3] = {+0.233422f, +0.972265f, +0.014668f};  // L_F40 -> L_F10
    const float skyRPalmS[3] = {-0.233422f, +0.972265f, +0.014668f};  // R_F40 -> R_F10

    float qAlignLUArm[4], qAlignRUArm[4], qAlignLFArm[4], qAlignRFArm[4];
    computeTwoVecAlignGta("skel_l_upperarm", "skel_l_forearm", "skel_l_forearm",  "skel_l_hand",     skyLUArm, skyLFArm,  qAlignLUArm);
    computeTwoVecAlignGta("skel_r_upperarm", "skel_r_forearm", "skel_r_forearm",  "skel_r_hand",     skyRUArm, skyRFArm,  qAlignRUArm);
    computeTwoVecAlignGta("skel_l_forearm",  "skel_l_hand",    "skel_l_finger41", "skel_l_finger11", skyLFArm, skyLPalmS, qAlignLFArm);
    computeTwoVecAlignGta("skel_r_forearm",  "skel_r_hand",    "skel_r_finger41", "skel_r_finger11", skyRFArm, skyRPalmS, qAlignRFArm);

    float qAlignLHand[4], qAlignRHand[4];
    if (!computeTwoVecAlignGta("skel_l_hand", "skel_l_finger21", "skel_l_finger41", "skel_l_finger11", skyLHand, skyLPalmS, qAlignLHand)) {
        std::memcpy(qAlignLHand, qAlignLFArm, 16);
    }
    if (!computeTwoVecAlignGta("skel_r_hand", "skel_r_finger21", "skel_r_finger41", "skel_r_finger11", skyRHand, skyRPalmS, qAlignRHand)) {
        std::memcpy(qAlignRHand, qAlignRFArm, 16);
    }

    // Exact Skyrim->GTA VI bind-pose thumb alignment (fixes systemic 14-32 deg thumb offset across all 8,280 .oanim clips!).
    // Aligns ONLY SLOT_L/R_THUMB0..2 (INDEX..PINKY stay on qAlignL/RHand). Distal phalanx follows middle phalanx.
    float qThumbFixChar[2][3][4];
    float qAlignThumbObj[2][3][4];
    for (int side = 0; side < 2; ++side) {
        const float* qHand = (side == 0) ? qAlignLHand : qAlignRHand;
        for (int j = 0; j < 3; ++j) {
            qThumbFixChar[side][j][0] = 0.0f; qThumbFixChar[side][j][1] = 0.0f;
            qThumbFixChar[side][j][2] = 0.0f; qThumbFixChar[side][j][3] = 1.0f;
            std::memcpy(qAlignThumbObj[side][j], qHand, 16);
        }
        const char c  = (side == 0) ? 'l' : 'r';
        const float mx = (side == 0) ? +1.0f : -1.0f;
        char n0[32], n1[32], n2[32];
        std::snprintf(n0, sizeof(n0), "skel_%c_finger00", c);
        std::snprintf(n1, sizeof(n1), "skel_%c_finger01", c);
        std::snprintf(n2, sizeof(n2), "skel_%c_finger02", c);
        const int iT0 = findBone(n0), iT1 = findBone(n1), iT2 = findBone(n2);
        if (iT0 >= 0 && iT1 >= 0 && iT2 >= 0) {
            float skyT[2][3] = {
                {mx * selftouch::kSkySeg[0][0][0], selftouch::kSkySeg[0][0][1], selftouch::kSkySeg[0][0][2]},
                {mx * selftouch::kSkySeg[0][1][0], selftouch::kSkySeg[0][1][1], selftouch::kSkySeg[0][1][2]},
            };
            if (math::vnorm(skyT[0]) && math::vnorm(skyT[1])) {
                constexpr float kMaxThumbAlignRad = 35.0f * (3.14159265358979323846f / 180.0f);
                for (int k = 0; k < 2; ++k) {
                    const int iA = (k == 0) ? iT0 : iT1;
                    const int iB = (k == 0) ? iT1 : iT2;
                    const float vObj[3] = {
                        allBones[iB].bindObjPos[0] - allBones[iA].bindObjPos[0],
                        allBones[iB].bindObjPos[1] - allBones[iA].bindObjPos[1],
                        allBones[iB].bindObjPos[2] - allBones[iA].bindObjPos[2],
                    };
                    float vAlObj[3], vAlCan[3];
                    math::qrot(qHand, vObj, vAlObj);
                    math::qrot(basis.qBasisInv, vAlObj, vAlCan);
                    if (math::vnorm(vAlCan)) {
                        math::shortestArcQuat(vAlCan, skyT[k], qThumbFixChar[side][k]);
                        handik::clampQuatAngle(qThumbFixChar[side][k], kMaxThumbAlignRad);
                    }
                }
                std::memcpy(qThumbFixChar[side][2], qThumbFixChar[side][1], 16);
                for (int j = 0; j < 3; ++j) {
                    float tmp[4], qFixObj[4];
                    math::qmul(basis.qBasis, qThumbFixChar[side][j], tmp);
                    math::qmul(tmp, basis.qBasisInv, qFixObj);
                    qmath::normalize(qFixObj);
                    math::qmul(qFixObj, qHand, qAlignThumbObj[side][j]);
                    qmath::normalize(qAlignThumbObj[side][j]);
                }
            }
        }
    }

    // 0.50x spine bind-posture alignment (applied ONLY to SKEL_Spine0..6 so Pelvis stays 0.00cm exact
    // while upper torso/head match Skyrim's natural backward thoracic curvature)
    float qAlignSpineGta[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    int iSpNeck = findBone("skel_neck2");
    if (iSpNeck < 0) iSpNeck = findBone("skel_neck1");
    if (iSpNeck < 0) iSpNeck = findBone("skel_neck0");
    if (iSpNeck < 0) iSpNeck = findBone("skel_head");
    const int iSpLThigh = findBone("skel_l_thigh");
    const int iSpRThigh = findBone("skel_r_thigh");
    float hipMidObj[3]  = {0.0f, 0.0f, 0.0f};
    float hipMidChar[3] = {0.0f, 0.0f, 0.0f};
    float neckCharZ     = 0.0f;
    bool  hasHipMid     = false;
    bool  hasHipNeck    = false;
    if (iSpLThigh >= 0 && iSpRThigh >= 0) {
        hipMidObj[0] = 0.5f * (allBones[iSpLThigh].bindObjPos[0] + allBones[iSpRThigh].bindObjPos[0]);
        hipMidObj[1] = 0.5f * (allBones[iSpLThigh].bindObjPos[1] + allBones[iSpRThigh].bindObjPos[1]);
        hipMidObj[2] = 0.5f * (allBones[iSpLThigh].bindObjPos[2] + allBones[iSpRThigh].bindObjPos[2]);
        math::qrot(basis.qBasisInv, hipMidObj, hipMidChar);
        hasHipMid = true;
    } else if (const int iSpPelv = findBone("skel_pelvis"); iSpPelv >= 0) {
        std::memcpy(hipMidObj, allBones[iSpPelv].bindObjPos, 12);
        math::qrot(basis.qBasisInv, hipMidObj, hipMidChar);
        hasHipMid = true;
    }
    if (iSpNeck >= 0 && hasHipMid) {
        float neckChar[3];
        math::qrot(basis.qBasisInv, allBones[iSpNeck].bindObjPos, neckChar);
        neckCharZ  = neckChar[2];
        hasHipNeck = true;

        float gtaHipToNeckObj[3] = {
            allBones[iSpNeck].bindObjPos[0] - hipMidObj[0],
            allBones[iSpNeck].bindObjPos[1] - hipMidObj[1],
            allBones[iSpNeck].bindObjPos[2] - hipMidObj[2],
        };
        if (math::vnorm(gtaHipToNeckObj)) {
            float gtaHipToNeckChar[3];
            math::qrot(basis.qBasisInv, gtaHipToNeckObj, gtaHipToNeckChar);
            const float skyHipToNeckChar[3] = {-0.001029f, -0.131032f, +0.991378f};
            float qSpineRaw[4], qSpineHalf[4], tmp[4];
            math::shortestArcQuat(gtaHipToNeckChar, skyHipToNeckChar, qSpineRaw);
            qmath::slerp(idQ, qSpineRaw, 0.50f, qSpineHalf);
            math::qmul(basis.qBasis, qSpineHalf, tmp);
            math::qmul(tmp, basis.qBasisInv, qAlignSpineGta);
            qmath::normalize(qAlignSpineGta);
            // Store extra +0.50x (char space) applied ONLY for OANIM_RIG_SKYRIM (full 1.00x thoracic alignment!)
            std::memcpy(outSlot.qSpineExtraSkyChar, qSpineHalf, 16);
        }
    }

    // Collect GTA VI spine bones early so Fix #3 can pivot around SKEL_Spine0 bind pos
    static const char* const kSpineNames[7] = {
        "skel_spine0", "skel_spine1", "skel_spine2", "skel_spine3",
        "skel_spine4", "skel_spine5", "skel_spine6",
    };
    std::vector<int> spineBones;
    for (const char* nm : kSpineNames) {
        const int bi = findBone(nm);
        if (bi >= 0) spineBones.push_back(bi);
    }

    // Fix #3: Target-shoulder clavicle alignment (post-spine, scale-invariant for both M & F peds!)
    float qAlignLClav[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float qAlignRClav[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    {
        constexpr float kSkyHipH   = 0.981864f;
        constexpr float kSkyMouthH = 1.6641f;
        const float normH = std::clamp(
            0.5f * (basis.hipToSole / kSkyHipH + basis.bindMouthHeight / kSkyMouthH),
            0.75f, 1.25f);
        const float* spinePivotObj = (!spineBones.empty()) ? allBones[spineBones[0]].bindObjPos : hipMidObj;
        const int iLClav = findBone("skel_l_clavicle");
        const int iLUArm = findBone("skel_l_upperarm");
        const int iRClav = findBone("skel_r_clavicle");
        const int iRUArm = findBone("skel_r_upperarm");

        bool okL = false, okR = false;
        if (hasHipMid && iLClav >= 0 && iLUArm >= 0) {
            okL = computeTargetClavicleAlignGta(basis.qBasis, basis.qBasisInv, qAlignSpineGta,
                                                spinePivotObj, hipMidObj,
                                                allBones[iLClav].bindObjPos, allBones[iLUArm].bindObjPos,
                                                kSkyLShldrRelHip, normH, kClavTargetBlendW, qAlignLClav);
        }
        if (hasHipMid && iRClav >= 0 && iRUArm >= 0) {
            okR = computeTargetClavicleAlignGta(basis.qBasis, basis.qBasisInv, qAlignSpineGta,
                                                spinePivotObj, hipMidObj,
                                                allBones[iRClav].bindObjPos, allBones[iRUArm].bindObjPos,
                                                kSkyRShldrRelHip, normH, kClavTargetBlendW, qAlignRClav);
        }
        if (!okL) computeLimbAlignGta("skel_l_clavicle", "skel_l_upperarm", -0.803f, -0.540f, -0.252f, qAlignLClav);
        if (!okR) computeLimbAlignGta("skel_r_clavicle", "skel_r_upperarm",  0.803f, -0.540f, -0.252f, qAlignRClav);
    }

    auto depthOf = [&](int boneIdx) -> int16_t {
        int d = 0;
        int cur = boneIdx;
        while (cur >= 0 && cur < static_cast<int>(allBones.size()) && d < 64) {
            const int p = allBones[cur].parentIndex;
            if (p < 0 || p == cur) break;
            cur = p;
            ++d;
        }
        return static_cast<int16_t>(d);
    };

    std::vector<MappedBoneEntry> mapped;
    mapped.reserve(kMaxMappedBones);

    auto addMapped = [&](int boneIdx, uint8_t slotA, uint8_t slotB, float blendT, bool isSpineBone = false) {
        if (boneIdx < 0 || boneIdx >= static_cast<int>(allBones.size())) return;
        const BoneInfo& b = allBones[boneIdx];
        if (b.slotIndex < 0 || b.slotIndex >= sv.n) return;
        for (const auto& existing : mapped) {
            if (existing.boneIdx == boneIdx) return;
        }
        MappedBoneEntry e{};
        e.boneIdx       = static_cast<int16_t>(boneIdx);
        e.slotIdx       = static_cast<int16_t>(b.slotIndex);
        e.parentBoneIdx = static_cast<int16_t>(b.parentIndex);
        e.parentSlotIdx = (b.parentIndex >= 0 && b.parentIndex < static_cast<int>(allBones.size()))
                              ? static_cast<int16_t>(allBones[b.parentIndex].slotIndex)
                              : static_cast<int16_t>(-1);
        e.depth         = depthOf(boneIdx);
        e.oanimSlotA    = slotA;
        e.oanimSlotB    = slotB;
        e.blendT        = blendT;
        e.isSpineBone   = isSpineBone ? 1u : 0u;

        // Apply rest-pose clavicle/arm/hand/spine alignment into effective qBindObj
        const float* qRestAlign = nullptr;
        if (isSpineBone) {
            qRestAlign = qAlignSpineGta;
        } else if (slotA == slotB) {
            if (slotA == SLOT_L_CLAVICLE) {
                qRestAlign = qAlignLClav;
            } else if (slotA == SLOT_R_CLAVICLE) {
                qRestAlign = qAlignRClav;
            } else if (slotA == SLOT_L_UPPERARM) {
                qRestAlign = qAlignLUArm;
            } else if (slotA == SLOT_R_UPPERARM) {
                qRestAlign = qAlignRUArm;
            } else if (slotA == SLOT_L_FOREARM) {
                qRestAlign = qAlignLFArm;
            } else if (slotA == SLOT_R_FOREARM) {
                qRestAlign = qAlignRFArm;
            } else if (slotA >= SLOT_L_THUMB0 && slotA <= SLOT_L_THUMB2) {
                qRestAlign = qAlignThumbObj[0][slotA - SLOT_L_THUMB0];
            } else if (slotA >= SLOT_R_THUMB0 && slotA <= SLOT_R_THUMB2) {
                qRestAlign = qAlignThumbObj[1][slotA - SLOT_R_THUMB0];
            } else if (slotA == SLOT_L_HAND || (slotA >= SLOT_L_INDEX0 && slotA <= SLOT_L_PINKY2)) {
                qRestAlign = qAlignLHand;
            } else if (slotA == SLOT_R_HAND || (slotA >= SLOT_R_INDEX0 && slotA <= SLOT_R_PINKY2)) {
                qRestAlign = qAlignRHand;
            }
        }
        if (qRestAlign) {
            math::qmul(qRestAlign, b.bindObjRot, e.qBindObj);
            qmath::normalize(e.qBindObj);
        } else {
            std::memcpy(e.qBindObj, b.bindObjRot, 16);
        }

        if (b.parentIndex >= 0 && b.parentIndex < static_cast<int>(allBones.size())) {
            std::memcpy(e.qParentBindObj, allBones[b.parentIndex].bindObjRot, 16);
        }
        mapped.push_back(e);
    };

    // 1. Direct 1:1 bone mappings
    for (const DirectSlotMap& m : kDirectBoneMap) {
        const int bi = findBone(m.primary, m.fallback);
        if (bi >= 0) {
            addMapped(bi, static_cast<uint8_t>(m.slot), static_cast<uint8_t>(m.slot), 0.0f);
            if (m.slot == SLOT_PELVIS) {
                outSlot.pelvisBoneIdx = static_cast<int16_t>(bi);
                outSlot.pelvisSlot    = static_cast<int16_t>(allBones[bi].slotIndex);
                std::memcpy(outSlot.pelvisBindT, allBones[bi].defTrans, 12);
            }
        }
    }

    // 2. Fix #2: Height-proportional spine distribution across GTA VI skel_spine0..skel_spine6
    const size_t nSpine = spineBones.size();
    for (size_t i = 0; i < nSpine; ++i) {
        const int bi = spineBones[i];
        float boneChar[3] = {0.0f, 0.0f, 0.0f};
        math::qrot(basis.qBasisInv, allBones[bi].bindObjPos, boneChar);
        uint8_t sA = static_cast<uint8_t>(SLOT_SPINE0);
        uint8_t sB = static_cast<uint8_t>(SLOT_SPINE0);
        float   bt = 0.0f;
        const float useNeckZ = hasHipNeck ? neckCharZ : hipMidChar[2];  // triggers index-blend fallback if !hasHipNeck
        computeSpineHeightBlend(boneChar[2], hipMidChar[2], useNeckZ, i, nSpine, sA, sB, bt);
        addMapped(bi, sA, sB, bt, true);
    }

    // 3. Smooth neck distribution across GTA VI skel_neck0..skel_neck2
    static const char* const kNeckNames[3] = {"skel_neck0", "skel_neck1", "skel_neck2"};
    std::vector<int> neckBones;
    for (const char* nm : kNeckNames) {
        const int bi = findBone(nm);
        if (bi >= 0) neckBones.push_back(bi);
    }
    const size_t nNeck = neckBones.size();
    for (size_t i = 0; i < nNeck; ++i) {
        const float v = static_cast<float>(i + 1) / static_cast<float>(nNeck);
        addMapped(neckBones[i], SLOT_SPINE2, SLOT_NECK, v);
    }

    // Sort topologically (parent before child) by hierarchy depth, then bone index
    std::sort(mapped.begin(), mapped.end(), [](const MappedBoneEntry& a, const MappedBoneEntry& b) {
        if (a.depth != b.depth) return a.depth < b.depth;
        return a.boneIdx < b.boneIdx;
    });

    const int capped = std::min<int>(static_cast<int>(mapped.size()), kMaxMappedBones);
    outSlot.boneCount = capped;
    for (int i = 0; i < capped; ++i) {
        outSlot.bones[i] = mapped[i];
        outSlot.bones[i].mappedAncestorEntry = -1;
        outSlot.bones[i].qRelFromAncestorBind[0] = 0.0f;
        outSlot.bones[i].qRelFromAncestorBind[1] = 0.0f;
        outSlot.bones[i].qRelFromAncestorBind[2] = 0.0f;
        outSlot.bones[i].qRelFromAncestorBind[3] = 1.0f;

        // Walk up hierarchy to find NEAREST mapped ancestor (handles unmapped intermediates
        // like BM_pelvis -> BM_L/R_Butt and BM_Spine4 -> MH_RibMid -> BM_L_Breast -> SEC_L_Full_Breast).
        int cur = outSlot.bones[i].parentBoneIdx;
        int steps = 0;
        while (cur >= 0 && cur < static_cast<int>(allBones.size()) && steps < 32) {
            int foundEntry = -1;
            for (int j = 0; j < i; ++j) {
                if (outSlot.bones[j].boneIdx == cur) {
                    foundEntry = j;
                    break;
                }
            }
            if (foundEntry >= 0) {
                outSlot.bones[i].mappedAncestorEntry = static_cast<int16_t>(foundEntry);
                const int parIdx = outSlot.bones[i].parentBoneIdx;
                if (parIdx != cur && parIdx >= 0 && parIdx < static_cast<int>(allBones.size())) {
                    // qRelFromAncestorBind = inv(ancestor.bindObjRot) * parent.bindObjRot
                    float qAncInv[4];
                    math::qconj(allBones[cur].bindObjRot, qAncInv);
                    math::qmul(qAncInv, allBones[parIdx].bindObjRot, outSlot.bones[i].qRelFromAncestorBind);
                    qmath::normalize(outSlot.bones[i].qRelFromAncestorBind);
                }
                break;
            }
            const int next = allBones[cur].parentIndex;
            if (next < 0 || next == cur) break;
            cur = next;
            ++steps;
        }
    }

    // 3b. Populate fixed 30-node topological ContactRigCache for zero-heap 2-Actor Contact IK
    {
        struct ContactNodeSpec {
            const char* primary;
            const char* fallback;
            bool        isSpineRoot;
            bool        isPelvis;
        };
        static constexpr ContactNodeSpec kContactSpecs[kContactNodeCount] = {
            {"skel_root",       nullptr,      false, false}, // 0
            {"skel_spine_root", nullptr,      true,  false}, // 1
            {"skel_pelvis",     nullptr,      false, true }, // 2
            {"skel_spine0",     nullptr,      false, false}, // 3
            {"skel_spine1",     nullptr,      false, false}, // 4
            {"skel_spine2",     nullptr,      false, false}, // 5
            {"skel_spine3",     nullptr,      false, false}, // 6
            {"skel_spine4",     nullptr,      false, false}, // 7
            {"skel_spine5",     nullptr,      false, false}, // 8
            {"skel_spine6",     nullptr,      false, false}, // 9
            {"skel_neck0",      nullptr,      false, false}, // 10
            {"skel_neck1",      nullptr,      false, false}, // 11
            {"skel_neck2",      nullptr,      false, false}, // 12
            {"skel_head",       nullptr,      false, false}, // 13
            {"skel_l_clavicle", nullptr,      false, false}, // 14
            {"skel_l_upperarm", nullptr,      false, false}, // 15
            {"skel_l_forearm",  nullptr,      false, false}, // 16
            {"skel_l_hand",     nullptr,      false, false}, // 17
            {"skel_r_clavicle", nullptr,      false, false}, // 18
            {"skel_r_upperarm", nullptr,      false, false}, // 19
            {"skel_r_forearm",  nullptr,      false, false}, // 20
            {"skel_r_hand",     nullptr,      false, false}, // 21
            {"skel_l_thigh",    nullptr,      false, false}, // 22
            {"skel_l_calf",     nullptr,      false, false}, // 23
            {"skel_l_foot",     nullptr,      false, false}, // 24
            {"skel_l_toe0",     "skel_l_toe", false, false}, // 25
            {"skel_r_thigh",    nullptr,      false, false}, // 26
            {"skel_r_calf",     nullptr,      false, false}, // 27
            {"skel_r_foot",     nullptr,      false, false}, // 28
            {"skel_r_toe0",     "skel_r_toe", false, false}, // 29
        };
        static constexpr int8_t kDefaultPar[kContactNodeCount] = {
            -1,  0,  0,  1,  3,  4,  5,  6,  7,  8,
             9, 10, 11, 12,  9, 14, 15, 16,  9, 18,
            19, 20,  2, 22, 23, 24,  2, 26, 27, 28,
        };

        ContactRigCache& rig = outSlot.contactRig;
        rig = ContactRigCache{};
        int nodeBoneIdx[kContactNodeCount];
        for (int k = 0; k < kContactNodeCount; ++k) nodeBoneIdx[k] = -1;

        for (int k = 0; k < kContactNodeCount; ++k) {
            ContactNode& cn = rig.nodes[k];
            cn.parNode     = kDefaultPar[k];
            cn.isSpineRoot = kContactSpecs[k].isSpineRoot;
            cn.isPelvis    = kContactSpecs[k].isPelvis;

            const int bi = findBone(kContactSpecs[k].primary, kContactSpecs[k].fallback);
            nodeBoneIdx[k] = bi;
            if (bi < 0 || bi >= static_cast<int>(allBones.size())) continue;

            cn.validBone = true;
            const BoneInfo& b = allBones[bi];

            if (k > 0) {
                int resolvedPar = -1;
                int cur = b.parentIndex;
                int steps = 0;
                while (cur >= 0 && cur < static_cast<int>(allBones.size()) && steps < 32) {
                    for (int j = k - 1; j >= 0; --j) {
                        if (nodeBoneIdx[j] == cur) {
                            resolvedPar = j;
                            break;
                        }
                    }
                    if (resolvedPar >= 0) break;
                    const int nxt = allBones[cur].parentIndex;
                    if (nxt < 0 || nxt == cur) break;
                    cur = nxt;
                    ++steps;
                }
                if (resolvedPar >= 0) {
                    cn.parNode = static_cast<int8_t>(resolvedPar);
                    const int pbi = nodeBoneIdx[resolvedPar];
                    if (pbi == b.parentIndex) {
                        std::memcpy(cn.defT, b.defTrans, 12);
                    } else {
                        const float dObj[3] = {
                            b.bindObjPos[0] - allBones[pbi].bindObjPos[0],
                            b.bindObjPos[1] - allBones[pbi].bindObjPos[1],
                            b.bindObjPos[2] - allBones[pbi].bindObjPos[2],
                        };
                        float qParInv[4];
                        math::qconj(allBones[pbi].bindObjRot, qParInv);
                        math::qrot(qParInv, dObj, cn.defT);
                    }
                } else {
                    std::memcpy(cn.defT, b.defTrans, 12);
                }
            } else {
                std::memcpy(cn.defT, b.defTrans, 12);
            }

            bool foundMapped = false;
            for (int m = 0; m < outSlot.boneCount; ++m) {
                if (outSlot.bones[m].boneIdx == bi) {
                    cn.slotA  = outSlot.bones[m].oanimSlotA;
                    cn.slotB  = outSlot.bones[m].oanimSlotB;
                    cn.blendT = outSlot.bones[m].blendT;
                    std::memcpy(cn.qEffBindObj, outSlot.bones[m].qBindObj, 16);
                    foundMapped = true;
                    break;
                }
            }
            if (!foundMapped) {
                std::memcpy(cn.qEffBindObj, b.bindObjRot, 16);
                cn.slotA  = cn.isSpineRoot ? static_cast<uint8_t>(SLOT_PELVIS) : static_cast<uint8_t>(0);
                cn.slotB  = cn.slotA;
                cn.blendT = 0.0f;
            }
        }

        // Palm center offset in SKEL_L/R_Hand bind local space (average of finger11..41 across rigid metacarpals)
        auto computePalmDefT = [&](int handBi, const char* const fNames[4], float outDefT[3]) {
            outDefT[0] = 0.0f; outDefT[1] = 0.0f; outDefT[2] = 0.0f;
            if (handBi < 0 || handBi >= static_cast<int>(allBones.size())) return;
            float sumObj[3] = {0.0f, 0.0f, 0.0f};
            int cnt = 0;
            for (int fi = 0; fi < 4; ++fi) {
                const int fbi = findBone(fNames[fi]);
                if (fbi >= 0 && fbi < static_cast<int>(allBones.size())) {
                    sumObj[0] += allBones[fbi].bindObjPos[0] - allBones[handBi].bindObjPos[0];
                    sumObj[1] += allBones[fbi].bindObjPos[1] - allBones[handBi].bindObjPos[1];
                    sumObj[2] += allBones[fbi].bindObjPos[2] - allBones[handBi].bindObjPos[2];
                    ++cnt;
                }
            }
            if (cnt > 0) {
                const float inv = 1.0f / static_cast<float>(cnt);
                const float avgObj[3] = {sumObj[0] * inv, sumObj[1] * inv, sumObj[2] * inv};
                float qHandInv[4];
                math::qconj(allBones[handBi].bindObjRot, qHandInv);
                math::qrot(qHandInv, avgObj, outDefT);
            }
        };
        static const char* const kLFingers[4] = {
            "skel_l_finger11", "skel_l_finger21", "skel_l_finger31", "skel_l_finger41",
        };
        static const char* const kRFingers[4] = {
            "skel_r_finger11", "skel_r_finger21", "skel_r_finger31", "skel_r_finger41",
        };
        computePalmDefT(nodeBoneIdx[17], kLFingers, rig.lPalmDefT);
        computePalmDefT(nodeBoneIdx[21], kRFingers, rig.rPalmDefT);

        auto getBindCharPos = [&](const char* name, float out[3]) {
            const int bi = findBone(name);
            if (bi < 0 || bi >= static_cast<int>(allBones.size())) return false;
            math::qrot(basis.qBasisInv, allBones[bi].bindObjPos, out);
            return true;
        };
        auto alignHandChar = [&](int side, const float v[3], float out[3]) {
            float o[3], al[3];
            math::qrot(basis.qBasis, v, o);
            math::qrot(side == 0 ? qAlignLHand : qAlignRHand, o, al);
            math::qrot(basis.qBasisInv, al, out);
        };
        selftouch::buildRig(getBindCharPos, alignHandChar, rig.touch);
        handik::buildRig(getBindCharPos, alignHandChar, rig.handRig);
        handik::applyThumbRestAlign(rig.handRig, qThumbFixChar);
        for (int s = 0; s < 2; ++s) {
            for (int k = 0; k < 2; ++k) {
                float rot[3];
                math::qrot(qThumbFixChar[s][k], rig.touch.seg[s][0][k], rot);
                std::memcpy(rig.touch.seg[s][0][k], rot, 12);
            }
        }

        auto boneDist = [&](int biA, int biB) -> float {
            if (biA < 0 || biB < 0 ||
                biA >= static_cast<int>(allBones.size()) || biB >= static_cast<int>(allBones.size())) {
                return 0.0f;
            }
            const float d[3] = {
                allBones[biB].bindObjPos[0] - allBones[biA].bindObjPos[0],
                allBones[biB].bindObjPos[1] - allBones[biA].bindObjPos[1],
                allBones[biB].bindObjPos[2] - allBones[biA].bindObjPos[2],
            };
            return math::vlen(d);
        };
        rig.armLenL[0]      = boneDist(nodeBoneIdx[15], nodeBoneIdx[16]);
        rig.armLenL[1]      = boneDist(nodeBoneIdx[16], nodeBoneIdx[17]);
        rig.armLenR[0]      = boneDist(nodeBoneIdx[19], nodeBoneIdx[20]);
        rig.armLenR[1]      = boneDist(nodeBoneIdx[20], nodeBoneIdx[21]);
        rig.headCrownOffset = 0.14f * (basis.gtaPelvisHeight / 1.056f);

        // Fix #1: Precompute 0-bias height-matched spine lerp table along [HipMid(-1), Spine0(3)..Neck2(12)]
        {
            const float torsoH = hasHipNeck ? (neckCharZ - hipMidChar[2]) : 0.0f;
            if (hasHipNeck && std::isfinite(torsoH) && torsoH > 0.05f) {
                int8_t chainNodes[12];
                float  chainFracs[12];
                int    chainCount = 0;
                chainNodes[chainCount] = -1;
                chainFracs[chainCount] = 0.0f;
                ++chainCount;
                for (int cnIdx = 3; cnIdx <= 12; ++cnIdx) {
                    const int bi = nodeBoneIdx[cnIdx];
                    if (!rig.nodes[cnIdx].validBone || bi < 0 || bi >= static_cast<int>(allBones.size())) continue;
                    float pC[3];
                    math::qrot(basis.qBasisInv, allBones[bi].bindObjPos, pC);
                    chainNodes[chainCount] = static_cast<int8_t>(cnIdx);
                    chainFracs[chainCount] = (pC[2] - hipMidChar[2]) / torsoH;
                    ++chainCount;
                }
                buildContactSpineMap(chainNodes, chainFracs, chainCount, rig.spineMap);
            } else {
                const int8_t neckFallback = rig.nodes[12].validBone ? 12
                                          : (rig.nodes[11].validBone ? 11 : (rig.nodes[10].validBone ? 10 : 13));
                rig.spineMap[0] = {3, 3, 0.0f};
                rig.spineMap[1] = rig.nodes[6].validBone ? ContactSpineLerp{6, 6, 0.0f} : ContactSpineLerp{3, 9, 0.5f};
                rig.spineMap[2] = {9, 9, 0.0f};
                rig.spineMap[3] = {neckFallback, neckFallback, 0.0f};
            }
        }

        {
            auto nodeCharPos = [&](int8_t ni, float outC[3]) {
                if (ni < 0) { std::memcpy(outC, hipMidChar, 12); return; }
                const int bi = (ni < kContactNodeCount) ? nodeBoneIdx[ni] : -1;
                if (bi >= 0 && bi < static_cast<int>(allBones.size())) {
                    math::qrot(basis.qBasisInv, allBones[bi].bindObjPos, outC);
                } else {
                    std::memcpy(outC, hipMidChar, 12);
                }
            };
            auto spineLerpChar = [&](int si, float outC[3]) {
                float pA[3], pB[3];
                nodeCharPos(rig.spineMap[si].nodeA, pA);
                nodeCharPos(rig.spineMap[si].nodeB, pB);
                const float a = rig.spineMap[si].alpha;
                for (int d = 0; d < 3; ++d) outC[d] = (1.0f - a) * pA[d] + a * pB[d];
            };
            float bSp0[3], bSp1[3], bSp2[3], bNeck[3], bHead[3];
            spineLerpChar(0, bSp0);
            spineLerpChar(1, bSp1);
            spineLerpChar(2, bSp2);
            spineLerpChar(3, bNeck);
            nodeCharPos(13, bHead);
            float qSpTmp[4], qSpAlignChar[4];
            math::qmul(basis.qBasisInv, qAlignSpineGta, qSpTmp);
            math::qmul(qSpTmp, basis.qBasis, qSpAlignChar);
            qmath::normalize(qSpAlignChar);
            sdf::buildRig(getBindCharPos, isMale, bSp0, bSp1, bSp2, bNeck, bHead, qSpAlignChar, rig.bodySdf);
            std::memcpy(rig.bodySdf.qSpineExtraSkyChar, outSlot.qSpineExtraSkyChar, 16);
            // Nude fallback: if GM_* garment pelvis marks are missing, synthesize from calibrated BodySdfRig!
            if (!rig.touch.pelvisOk && rig.bodySdf.valid) {
                selftouch::populatePelvisMarksFromSdf(rig.bodySdf, rig.touch);
            }
            // Bind live BM_*/SEC_* morph bone slots & squared R2 projection matrices for zero-hardcode morph tracking
            static const char* const kMorphBoneNames[ActorPoseSlot::MB_COUNT] = {
                "bm_pelvis", "bm_l_pelvis", "bm_r_pelvis", "bm_l_butt", "bm_r_butt",
                "bm_stomach_low", "bm_stomach", "bm_stomachupper", "bm_spine2", "bm_l_spine2", "bm_r_spine2",
                "bm_spine4", "bm_l_pectoralis", "bm_r_pectoralis", "bm_l_breast", "bm_r_breast",
                "bm_l_thigh", "bm_r_thigh", "bm_l_calf", "bm_r_calf",
                "bm_l_upperarm", "bm_r_upperarm", "bm_l_forearm", "bm_r_forearm", "bm_head",
            };
            for (int mb = 0; mb < ActorPoseSlot::MB_COUNT; ++mb) {
                ActorPoseSlot::MorphBoneSlot& ms = outSlot.morphBones[mb];
                ms = ActorPoseSlot::MorphBoneSlot{};
                const int bi = findBone(kMorphBoneNames[mb]);
                if (bi < 0 || bi >= static_cast<int>(allBones.size())) continue;
                const BoneInfo& b = allBones[bi];
                if (b.slotIndex < 0 || b.slotIndex >= sv.n) continue;
                ms.slotIdx = static_cast<int16_t>(b.slotIndex);
                std::memcpy(ms.defT, b.defTrans, 12);
                // Bind-time bone-local -> actor char-space rotation R = R(qBasisInv * b.bindObjRot)
                float qB2C[4];
                math::qmul(basis.qBasisInv, b.bindObjRot, qB2C);
                qmath::normalize(qB2C);
                const float x = qB2C[0], y = qB2C[1], z = qB2C[2], w = qB2C[3];
                const float rMat[3][3] = {
                    {1 - 2*(y*y + z*z), 2*(x*y - z*w),     2*(x*z + y*w)},
                    {2*(x*y + z*w),     1 - 2*(x*x + z*z), 2*(y*z - x*w)},
                    {2*(x*z - y*w),     2*(y*z + x*w),     1 - 2*(x*x + y*y)},
                };
                for (int c = 0; c < 3; ++c) {
                    for (int a = 0; a < 3; ++a) ms.r2[c][a] = rMat[c][a] * rMat[c][a];
                }
                if (b.parentIndex >= 0 && b.parentIndex < static_cast<int>(allBones.size())) {
                    math::qmul(basis.qBasisInv, allBones[b.parentIndex].bindObjRot, ms.qParBindToChar);
                    qmath::normalize(ms.qParBindToChar);
                }
            }
        }

        rig.valid = rig.nodes[0].validBone && rig.nodes[1].validBone && rig.nodes[2].validBone &&
                    rig.nodes[13].validBone &&
                    rig.nodes[14].validBone && rig.nodes[15].validBone && rig.nodes[16].validBone && rig.nodes[17].validBone &&
                    rig.nodes[18].validBone && rig.nodes[19].validBone && rig.nodes[20].validBone && rig.nodes[21].validBone &&
                    rig.armLenL[0] > 0.05f && rig.armLenL[1] > 0.05f &&
                    rig.armLenR[0] > 0.05f && rig.armLenR[1] > 0.05f;
    }

    // 4. Facial bone slots for additive expressions (mouth open, gaze, blink, brows)
    auto bindFacial = [&](const char* primary, const char* fallback, int16_t& outBone, int16_t& outSlotIdx,
                          float* outBindT = nullptr, bool* outUsedFallback = nullptr) {
        if (outUsedFallback) *outUsedFallback = false;
        int bi = findBone(primary);
        if (bi < 0 && fallback) {
            bi = findBone(fallback);
            if (bi >= 0 && outUsedFallback) *outUsedFallback = true;
        }
        if (bi >= 0) {
            outBone    = static_cast<int16_t>(bi);
            outSlotIdx = static_cast<int16_t>(allBones[bi].slotIndex);
            if (outBindT) std::memcpy(outBindT, allBones[bi].defTrans, 12);
        }
    };
    // Bind FB_Retargeting_Jaw (legacy fallback) + FB_Jaw (additive oral opening boost on top of FaceEngine)
    bindFacial("fb_retargeting_jaw", nullptr, outSlot.retargetJawBoneIdx, outSlot.retargetJawSlot);
    bindFacial("fb_jaw", nullptr, outSlot.jawBoneIdx, outSlot.jawSlot);
    if (outSlot.jawBoneIdx >= 0 && outSlot.jawBoneIdx < static_cast<int>(allBones.size())) {
        // Character-space Left (-1, 0, 0): right-hand positive rotation moves Forward (+Y) -> Down (-Z)
        const float charLeft[3] = {-1.0f, 0.0f, 0.0f};
        float objLeft[3], qJawInv[4], localAx[3];
        math::qrot(basis.qBasis, charLeft, objLeft);
        math::qconj(allBones[outSlot.jawBoneIdx].bindObjRot, qJawInv);
        math::qrot(qJawInv, objLeft, localAx);
        if (math::vnorm(localAx)) {
            std::memcpy(outSlot.jawOpenAxisLocal, localAx, 12);
        }
    }
    int16_t dummySlot = -1;
    bindFacial("fb_c_lipupper", "fb_retargeting_c_lipupper", outSlot.lipUpperBoneIdx, dummySlot);
    bindFacial("fb_c_liplower", "fb_retargeting_c_liplower", outSlot.lipLowerBoneIdx, dummySlot);
    bindFacial("fb_teeth_main_top", nullptr, outSlot.teethTopBoneIdx, dummySlot);
    bindFacial("fb_teeth_main_bot", nullptr, outSlot.teethBotBoneIdx, dummySlot);
    bindFacial("skel_head", nullptr, outSlot.headBoneIdx, outSlot.headSlotIdx);
    // Flatten SKEL_Neck1 flush at collarbone base (keeping cross-section width to avoid deep skin pinch)
    // and collapse SKEL_Neck2 (upper neck + head + face) flat inside that plane.
    {
        int16_t n1Bone = -1, n1Slot = -1, n2Bone = -1, n2Slot = -1;
        bindFacial("skel_neck1", nullptr, n1Bone, n1Slot);
        bindFacial("skel_neck2", nullptr, n2Bone, n2Slot);
        if (n1Slot >= 0) {
            outSlot.neck1BoneIdx = n1Bone;
            outSlot.headSlotIdx  = n1Slot;
            outSlot.neck2SlotIdx = n2Slot;
        } else if (n2Slot >= 0) {
            outSlot.neck1BoneIdx = n2Bone;
            outSlot.headSlotIdx = n2Slot;
        }
    }
    if (outSlot.headBoneIdx >= 0 && outSlot.lipUpperBoneIdx >= 0 && outSlot.lipLowerBoneIdx >= 0) {
        float mObj[3], mChar[3];
        for (int k = 0; k < 3; ++k) {
            mObj[k] = 0.5f * (allBones[outSlot.lipUpperBoneIdx].bindObjPos[k] + allBones[outSlot.lipLowerBoneIdx].bindObjPos[k]) -
                      allBones[outSlot.headBoneIdx].bindObjPos[k];
        }
        math::qrot(basis.qBasisInv, mObj, mChar);
        const float len = math::vlen(mChar);
        if (len > 0.04f && len < 0.25f) std::memcpy(outSlot.contactRig.mouthRelHead, mChar, 12);
    }
    bindFacial("skel_l_hand", nullptr, outSlot.lHandBoneIdx, dummySlot);
    bindFacial("skel_r_hand", nullptr, outSlot.rHandBoneIdx, dummySlot);
    bindFacial("skel_l_finger02", "skel_l_finger01", outSlot.lThumbBoneIdx, dummySlot);
    bindFacial("skel_r_finger02", "skel_r_finger01", outSlot.rThumbBoneIdx, dummySlot);
    bindFacial("skel_l_finger12", "skel_l_finger11", outSlot.lIndexBoneIdx, dummySlot);
    bindFacial("skel_r_finger12", "skel_r_finger11", outSlot.rIndexBoneIdx, dummySlot);
    bindFacial("skel_l_finger22", "skel_l_finger21", outSlot.lMidFingerBoneIdx, dummySlot);
    bindFacial("skel_r_finger22", "skel_r_finger21", outSlot.rMidFingerBoneIdx, dummySlot);
    bindFacial("sec_l_mid_breast", "sec_l_full_breast", outSlot.lBreastMidBoneIdx, dummySlot);
    bindFacial("sec_r_mid_breast", "sec_r_full_breast", outSlot.rBreastMidBoneIdx, dummySlot);

    // Bind key body bones + flesh radii for Auto Ground-Floor Lift
    outSlot.floorBoneCount = 0;
    auto addFloorBone = [&](const char* primary, const char* fallback, float radius) {
        if (outSlot.floorBoneCount >= ActorPoseSlot::kMaxFloorBones) return;
        int bi = findBone(primary);
        if (bi < 0 && fallback) bi = findBone(fallback);
        if (bi < 0) return;
        const int fi = outSlot.floorBoneCount++;
        outSlot.floorBoneIdx[fi] = static_cast<int16_t>(bi);
        outSlot.floorBoneRad[fi] = radius;
    };
    addFloorBone("skel_l_foot",    nullptr,       0.032f);
    addFloorBone("skel_r_foot",    nullptr,       0.032f);
    addFloorBone("skel_l_toe0",    "skel_l_toe",  0.032f);
    addFloorBone("skel_r_toe0",    "skel_r_toe",  0.032f);
    addFloorBone("skel_l_calf",    nullptr,       0.055f);
    addFloorBone("skel_r_calf",    nullptr,       0.055f);
    addFloorBone("skel_l_thigh",   nullptr,       0.085f);
    addFloorBone("skel_r_thigh",   nullptr,       0.085f);
    addFloorBone("skel_pelvis",    nullptr,       0.085f);
    addFloorBone("skel_spine0",    nullptr,       0.090f);
    addFloorBone("skel_spine2",    nullptr,       0.090f);
    addFloorBone("skel_head",      nullptr,       0.090f);
    addFloorBone("skel_l_hand",    nullptr,       0.035f);
    addFloorBone("skel_r_hand",    nullptr,       0.035f);
    addFloorBone("skel_l_forearm", nullptr,       0.035f);
    addFloorBone("skel_r_forearm", nullptr,       0.035f);

    // Collect non-FB_Jaw lip bones (upper, lower, L/R corners) so the actual lip aperture opens wide
    // synchronously with FB_Jaw instead of only dropping the chin underneath tight lips!
    outSlot.oralLipCount = 0;
    for (const BoneInfo& b : allBones) {
        if (outSlot.oralLipCount >= ActorPoseSlot::kMaxOralLipBones) break;
        if (b.slotIndex < 0 || b.slotIndex >= sv.n) continue;
        std::string lo = b.name;
        for (char& ch : lo) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
        }
        if (lo.empty()) continue;
        if (lo.find("eyelid") != std::string::npos || lo.find("brow") != std::string::npos ||
            lo.find("ear") != std::string::npos || lo.find("hair") != std::string::npos ||
            lo.find("retargeting") != std::string::npos) {
            continue;
        }
        // Skip bones that already descend from FB_Jaw (they inherit FB_Jaw rotation automatically)
        bool underJaw = false;
        if (outSlot.jawBoneIdx >= 0) {
            int cur = b.globalIndex;
            for (int step = 0; step < 24 && cur >= 0 && cur < static_cast<int>(allBones.size()); ++step) {
                const int par = allBones[cur].parentIndex;
                if (par < 0 || par == cur) break;
                if (par == outSlot.jawBoneIdx) {
                    underJaw = true;
                    break;
                }
                cur = par;
            }
        }
        if (underJaw) continue;

        float charDelta[3] = {0.0f, 0.0f, 0.0f};
        bool matched = false;
        const bool isCorner = (lo.find("corner") != std::string::npos || lo.find("modiolus") != std::string::npos) &&
                              (lo.find("lip") != std::string::npos || lo.find("mouth") != std::string::npos ||
                               lo.find("facial") != std::string::npos);
        if (isCorner) {
            const bool isRight = (lo.find("_r_") != std::string::npos || lo.find("right") != std::string::npos ||
                                  (lo.size() >= 2 && lo[lo.size() - 2] == '_' && lo[lo.size() - 1] == 'r'));
            charDelta[0] = isRight ? +0.006f : -0.006f;  // widen mouth corners outward
            charDelta[2] = -0.003f;                      // slight downward drop
            matched = true;
        } else if (lo.find("liplower") != std::string::npos || lo.find("lowerlip") != std::string::npos ||
                   lo.find("lip_low") != std::string::npos || lo.find("lip_bot") != std::string::npos ||
                   lo.find("lowlip") != std::string::npos || lo.find("botlip") != std::string::npos) {
            charDelta[1] = -0.002f;                      // slight inward/back
            charDelta[2] = -0.011f;                      // pull lower lip clearly downward
            matched = true;
        } else if (lo.find("lipupper") != std::string::npos || lo.find("upperlip") != std::string::npos ||
                   lo.find("lip_up") != std::string::npos || lo.find("lip_top") != std::string::npos ||
                   lo.find("uplip") != std::string::npos || lo.find("toplip") != std::string::npos) {
            charDelta[1] = +0.002f;                      // slight forward flare
            charDelta[2] = +0.006f;                      // lift upper lip clearly upward
            matched = true;
        }
        if (!matched) continue;

        // Convert character-space delta -> GTA object-space -> parent bone local space!
        float objDelta[3], parLocalDelta[3];
        math::qrot(basis.qBasis, charDelta, objDelta);
        const int parIdx = b.parentIndex;
        if (parIdx >= 0 && parIdx < static_cast<int>(allBones.size())) {
            float qParInv[4];
            math::qconj(allBones[parIdx].bindObjRot, qParInv);
            math::qrot(qParInv, objDelta, parLocalDelta);
        } else {
            std::memcpy(parLocalDelta, objDelta, 12);
        }
        const int li = outSlot.oralLipCount++;
        outSlot.oralLipBoneIdx[li] = static_cast<int16_t>(b.globalIndex);
        outSlot.oralLipSlot[li]    = static_cast<int16_t>(b.slotIndex);
        std::memcpy(outSlot.oralLipDeltaT[li], parLocalDelta, 12);
    }
    bindFacial("fb_l_eyeball", nullptr, outSlot.lEyeBoneIdx, outSlot.lEyeSlot);
    bindFacial("fb_r_eyeball", nullptr, outSlot.rEyeBoneIdx, outSlot.rEyeSlot);
    if (outSlot.lEyeBoneIdx >= 0 && outSlot.lEyeBoneIdx < static_cast<int>(allBones.size())) {
        std::memcpy(outSlot.lEyeDefQ, allBones[outSlot.lEyeBoneIdx].defRot, 16);
    }
    if (outSlot.rEyeBoneIdx >= 0 && outSlot.rEyeBoneIdx < static_cast<int>(allBones.size())) {
        std::memcpy(outSlot.rEyeDefQ, allBones[outSlot.rEyeBoneIdx].defRot, 16);
    }
    bool lRetarget = false, rRetarget = false;
    bindFacial("fb_l_lid_upper", "fb_retargeting_l_eyelid",
               outSlot.lLidBoneIdx, outSlot.lLidUpperSlot, outSlot.lLidBindT, &lRetarget);
    bindFacial("fb_r_lid_upper", "fb_retargeting_r_eyelid",
               outSlot.rLidBoneIdx, outSlot.rLidUpperSlot, outSlot.rLidBindT, &rRetarget);
    outSlot.lidIsRetarget = (lRetarget || rRetarget);
    bindFacial("fb_retargeting_l_eyebrowinner", nullptr,
               outSlot.lBrowBoneIdx, outSlot.lBrowSlot, outSlot.lBrowBindT);
    bindFacial("fb_retargeting_r_eyebrowinner", nullptr,
               outSlot.rBrowBoneIdx, outSlot.rBrowSlot, outSlot.rBrowBindT);

    static const char* const kTongueBoneNames[3] = {"fb_tongue00", "fb_tongue01", "fb_tongue02"};
    for (int k = 0; k < 3; ++k) {
        const int bi = findBone(kTongueBoneNames[k]);
        if (bi >= 0) {
            outSlot.tongueBoneIdx[k] = static_cast<int16_t>(bi);
            outSlot.tongueSlot[k]    = static_cast<int16_t>(allBones[bi].slotIndex);
            std::memcpy(outSlot.tongueDefT[k], allBones[bi].defTrans, 12);
            std::memcpy(outSlot.tongueDefQ[k], allBones[bi].defRot, 16);
        }
    }

    // 5. Watch_Root -> left wrist attachment (Watch_Root is a child of SKEL_ROOT in GTA VI)
    if (const int iWatch = findBone("watch_root"); iWatch >= 0) {
        outSlot.watchRootBoneIdx = static_cast<int16_t>(iWatch);
        outSlot.watchRootSlot    = static_cast<int16_t>(allBones[iWatch].slotIndex);
    }
    if (const int iWrist = findBone("mh_l_wrist", "skel_l_hand"); iWrist >= 0) {
        outSlot.lWristSlot = static_cast<int16_t>(allBones[iWrist].slotIndex);
    }

    // 5b. Forearm twist rig (see ActorPoseSlot::TwistRig)
    for (int side = 0; side < 2; ++side) {
        ActorPoseSlot::TwistRig& tr = outSlot.twist[side];
        tr = ActorPoseSlot::TwistRig{};
        const char* s = side == 0 ? "l" : "r";
        const int iF = findBone((std::string("skel_") + s + "_forearm").c_str());
        const int iH = findBone((std::string("skel_") + s + "_hand").c_str());
        if (iF < 0 || iH < 0 || allBones[iH].parentIndex != iF) continue;
        const BoneInfo& bF = allBones[iF];
        const BoneInfo& bH = allBones[iH];
        if (bF.slotIndex < 0 || bF.slotIndex >= sv.n || bH.slotIndex < 0 || bH.slotIndex >= sv.n) continue;
        const float len = std::sqrt(bH.defTrans[0] * bH.defTrans[0] + bH.defTrans[1] * bH.defTrans[1] +
                                    bH.defTrans[2] * bH.defTrans[2]);
        if (!(len > 0.05f)) continue;
        tr.fArmSlot = static_cast<int16_t>(bF.slotIndex);
        tr.handSlot = static_cast<int16_t>(bH.slotIndex);
        std::memcpy(tr.fArmDefQ, bF.defRot, 16);
        std::memcpy(tr.handDefQ, bH.defRot, 16);
        for (int k = 0; k < 3; ++k) tr.axis[k] = bH.defTrans[k] / len;
        // V7.9: Elbow hinge-plane frame in upperarm space:
        //   uAxis = unit(bF.defTrans), bendZ = qrot(bF.defRot, +Z) (GTA's true helper-rule Z hinge normal!),
        //   bendY = unit(perp(qrot(bF.defRot, tr.axis), uAxis)) (flexion hemisphere reference).
        const int iU = allBones[iF].parentIndex;
        if (iU >= 0 && iU < static_cast<int>(allBones.size())) {
            const BoneInfo& bU = allBones[iU];
            const float uLen = std::sqrt(bF.defTrans[0] * bF.defTrans[0] + bF.defTrans[1] * bF.defTrans[1] +
                                         bF.defTrans[2] * bF.defTrans[2]);
            if (bU.slotIndex >= 0 && bU.slotIndex < sv.n && uLen > 0.05f) {
                float uAx[3] = {bF.defTrans[0] / uLen, bF.defTrans[1] / uLen, bF.defTrans[2] / uLen};
                float fRestInU[3], bZ[3];
                const float localZ[3] = {0.0f, 0.0f, 1.0f};
                math::qrot(bF.defRot, tr.axis, fRestInU);
                math::qrot(bF.defRot, localZ,  bZ);
                const float fDot = math::vdot(fRestInU, uAx);
                float bY[3] = {fRestInU[0] - fDot * uAx[0], fRestInU[1] - fDot * uAx[1], fRestInU[2] - fDot * uAx[2]};
                if (math::vnorm(bY) && math::vnorm(bZ)) {
                    tr.uArmSlot = static_cast<int16_t>(bU.slotIndex);
                    std::memcpy(tr.uAxis, uAx, 12);
                    std::memcpy(tr.bendY, bY,  12);
                    std::memcpy(tr.bendZ, bZ,  12);
                }
            }
        }
        const std::string names[ActorPoseSlot::kMaxTwistRolls] = {
            std::string("rb_") + s + "_wrist03", std::string("rb_") + s + "_wrist02",
            std::string("rb_") + s + "_wrist01", std::string("mh_") + s + "_wrist"};
        for (const std::string& nm : names) {
            const int iR = findBone(nm.c_str());
            if (iR < 0 || allBones[iR].parentIndex != iF) continue;
            const BoneInfo& bR = allBones[iR];
            if (bR.slotIndex < 0 || bR.slotIndex >= sv.n) continue;
            const float along = (bR.defTrans[0] * tr.axis[0] + bR.defTrans[1] * tr.axis[1] +
                                 bR.defTrans[2] * tr.axis[2]) / len;
            const int k = tr.rollCount++;
            tr.rollSlot[k] = static_cast<int16_t>(bR.slotIndex);
            tr.rollHasFemaleRule[k] = 0;
            for (int r = 0; r < helper_rules::kHelperRuleCount; ++r) {
                if (nm == helper_rules::kHelperRules[r].bone) {
                    tr.rollHasFemaleRule[k] = 1;
                    break;
                }
            }
            tr.rollFrac[k] = std::clamp(along, 0.0f, 1.0f);
            std::memcpy(tr.rollDefQ[k], bR.defRot, 16);
            std::memcpy(tr.rollDefT[k], bR.defTrans, 12);
        }
    }

    // 6. Male genital bone chain (MH_C_PenisBase .. MH_C_PenisTip + MH_C_Scrotum)
    static const char* const kPenisBoneNames[PenisRig::kBoneCount] = {
        "mh_c_penisbase", "mh_c_penis01", "mh_c_penis02",
        "mh_c_penis03", "mh_c_penishead", "mh_c_penistip",
    };
    for (int k = 0; k < PenisRig::kBoneCount; ++k) {
        const int bi = findBone(kPenisBoneNames[k]);
        if (bi >= 0) {
            if (k == 0) {
                outSlot.penis.parentBoneIdx = static_cast<int16_t>(allBones[bi].parentIndex);
            }
            outSlot.penis.boneIdx[k]   = static_cast<int16_t>(bi);
            outSlot.penis.slotIdx[k]   = static_cast<int16_t>(allBones[bi].slotIndex);
            std::memcpy(outSlot.penis.defRot[k], allBones[bi].defRot, 16);
            std::memcpy(outSlot.penis.defTrans[k], allBones[bi].defTrans, 12);
            outSlot.penis.defAngleZ[k] = 2.0f * std::atan2(allBones[bi].defRot[2], allBones[bi].defRot[3]);
        }
    }
    if (const int iScrotum = findBone("mh_c_scrotum"); iScrotum >= 0) {
        outSlot.penis.scrotumBoneIdx = static_cast<int16_t>(iScrotum);
        outSlot.penis.scrotumSlot    = static_cast<int16_t>(allBones[iScrotum].slotIndex);
        std::memcpy(outSlot.penis.scrotumDefQ, allBones[iScrotum].defRot, 16);
        std::memcpy(outSlot.penis.scrotumDefT, allBones[iScrotum].defTrans, 12);
    }
    outSlot.penis.hasPenis = (outSlot.penis.slotIdx[0] >= 0 && outSlot.penis.slotIdx[1] >= 0);
    outSlot.penis.isMale   = isMale;
    if (outSlot.penis.hasPenis && outSlot.penis.boneIdx[0] >= 0 && hasHipMid) {
        const int b0  = outSlot.penis.boneIdx[0];
        const int par = (outSlot.penis.parentBoneIdx >= 0) ? outSlot.penis.parentBoneIdx : findBone("skel_pelvis");
        if (par >= 0 && par < static_cast<int>(allBones.size())) {
            const float dObj[3] = {
                allBones[b0].bindObjPos[0] - hipMidObj[0],
                allBones[b0].bindObjPos[1] - hipMidObj[1],
                allBones[b0].bindObjPos[2] - hipMidObj[2],
            };
            math::qrot(basis.qBasisInv, dObj, outSlot.penis.baseFromHipChar);
            math::qmul(basis.qBasisInv, allBones[par].bindObjRot, outSlot.penis.qParLocalToChar);
            qmath::normalize(outSlot.penis.qParLocalToChar);
            outSlot.penis.hasAnalyticFrame = true;
        }
    }
    measureErectShaft(outSlot.penis);

    // 6b. Hip, thigh & head frames (rig-agnostic bind-to-character rotation deltas)
    if (const int iPelv = findBone("skel_pelvis"); iPelv >= 0) {
        outSlot.aimHipBoneIdx[0]    = static_cast<int16_t>(findBone("skel_l_thigh"));
        outSlot.aimHipBoneIdx[1]    = static_cast<int16_t>(findBone("skel_r_thigh"));
        outSlot.thighKneeBoneIdx[0] = static_cast<int16_t>(findBone("skel_l_calf"));
        outSlot.thighKneeBoneIdx[1] = static_cast<int16_t>(findBone("skel_r_calf"));
        float qBindInv[4];
        math::qconj(allBones[iPelv].bindObjRot, qBindInv);
        math::qmul(qBindInv, basis.qBasis, outSlot.aimPelvBindToChar);
        qmath::normalize(outSlot.aimPelvBindToChar);
        if (outSlot.aimHipBoneIdx[0] >= 0 && outSlot.aimHipBoneIdx[1] >= 0) {
            float qInvL[4], qInvR[4];
            math::qconj(allBones[outSlot.aimHipBoneIdx[0]].bindObjRot, qInvL);
            math::qmul(qInvL, basis.qBasis, outSlot.lThighBindToChar);
            qmath::normalize(outSlot.lThighBindToChar);
            math::qconj(allBones[outSlot.aimHipBoneIdx[1]].bindObjRot, qInvR);
            math::qmul(qInvR, basis.qBasis, outSlot.rThighBindToChar);
            qmath::normalize(outSlot.rThighBindToChar);
            outSlot.hasThighBindRot = true;
        }
    }
    if (outSlot.headBoneIdx >= 0) {
        float qBindInv[4];
        math::qconj(allBones[outSlot.headBoneIdx].bindObjRot, qBindInv);
        math::qmul(qBindInv, basis.qBasis, outSlot.headBindToChar);
        qmath::normalize(outSlot.headBindToChar);
    }
    {
        auto bindZoneRot = [&](int bIdx, int16_t& outIdx, float outQ[4]) {
            if (bIdx < 0 || bIdx >= static_cast<int>(allBones.size())) return;
            outIdx = static_cast<int16_t>(bIdx);
            float qBindInv[4];
            math::qconj(allBones[bIdx].bindObjRot, qBindInv);
            math::qmul(qBindInv, basis.qBasis, outQ);
            qmath::normalize(outQ);
        };

        int iTorso = findBone("skel_neck0");
        if (iTorso < 0) iTorso = findBone("skel_spine3");
        if (iTorso < 0) iTorso = findBone("skel_spine2");
        bindZoneRot(iTorso, outSlot.torsoBoneIdx, outSlot.torsoBindToChar);

        // Explicit anatomical bone bindings for all OCum / OSweat zones (fixes blended spine/neck lookup returning -1!)
        int iChest = findBone("skel_spine4", "skel_spine5");
        if (iChest < 0) iChest = findBone("skel_spine3", "skel_spine2");
        if (iChest < 0) iChest = outSlot.pelvisBoneIdx;
        bindZoneRot(iChest, outSlot.chestBoneIdx, outSlot.chestBindToChar);

        // SKEL_Spine1 sits directly at the navel (U=+0.067m) and parents BM_Stomach (U=+0.057m);
        // SKEL_Pelvis parents BM_Stomach_low (U=-0.021m, lower belly below navel) -> 0mm cross-joint drift!
        int iBelly = findBone("skel_spine1", "skel_spine2");
        if (iBelly < 0) iBelly = findBone("skel_spine0", "skel_spine3");
        if (iBelly < 0) iBelly = outSlot.pelvisBoneIdx;
        bindZoneRot(iBelly, outSlot.bellyBoneIdx, outSlot.bellyBindToChar);

        const int iBellyMidSoft = findBone("bm_stomach");
        const int iBellyLowSoft = findBone("bm_stomach_low");
        outSlot.bellyMidSoftBoneIdx = static_cast<int16_t>(iBellyMidSoft);
        outSlot.bellyLowSoftBoneIdx = static_cast<int16_t>(iBellyLowSoft);
        auto captureCharBindOff = [&](int softIdx, int refIdx, float outOff[3]) {
            if (softIdx < 0 || refIdx < 0 ||
                softIdx >= static_cast<int>(allBones.size()) ||
                refIdx  >= static_cast<int>(allBones.size())) return;
            const float dObj[3] = {
                allBones[softIdx].bindObjPos[0] - allBones[refIdx].bindObjPos[0],
                allBones[softIdx].bindObjPos[1] - allBones[refIdx].bindObjPos[1],
                allBones[softIdx].bindObjPos[2] - allBones[refIdx].bindObjPos[2]
            };
            math::qrot(basis.qBasisInv, dObj, outOff);
        };
        captureCharBindOff(iBellyMidSoft, iBelly, outSlot.bellyMidBindCharOff);
        captureCharBindOff(iBellyLowSoft, outSlot.pelvisBoneIdx, outSlot.pelvisLowBindCharOff);

        int iBack = findBone("skel_spine4", "skel_spine3");
        if (iBack < 0) iBack = findBone("skel_spine5", "skel_spine2");
        if (iBack < 0) iBack = outSlot.pelvisBoneIdx;
        bindZoneRot(iBack, outSlot.backBoneIdx, outSlot.backBindToChar);

        int iNeckZ = findBone("skel_neck1", "skel_neck0");
        if (iNeckZ < 0) iNeckZ = findBone("skel_neck2", "skel_head");
        bindZoneRot(iNeckZ, outSlot.neckZoneBoneIdx, outSlot.neckBindToChar);

        const int iLClavZ = findBone("skel_l_clavicle");
        const int iRClavZ = findBone("skel_r_clavicle");
        bindZoneRot(iLClavZ, outSlot.lClavicleBoneIdx, outSlot.lClavBindToChar);
        bindZoneRot(iRClavZ, outSlot.rClavicleBoneIdx, outSlot.rClavBindToChar);
        outSlot.lUpperArmBoneIdx = static_cast<int16_t>(findBone("skel_l_upperarm"));
        outSlot.rUpperArmBoneIdx = static_cast<int16_t>(findBone("skel_r_upperarm"));

        // Precompute bone-local anterior unit vector strictly orthogonal to (proxBindPos - distBindPos)
        // for LeftCalf(0), RightCalf(1), LeftForearm(2), RightForearm(3) -> 1:1 axial roll tracking, zero snap!
        const char* const kLimbProxNames[4] = {"skel_l_calf", "skel_r_calf", "skel_l_forearm", "skel_r_forearm"};
        const char* const kLimbDistNames[4] = {"skel_l_foot", "skel_r_foot", "skel_l_hand",    "skel_r_hand"};
        for (int li = 0; li < 4; ++li) {
            const int iP = findBone(kLimbProxNames[li]);
            const int iD = findBone(kLimbDistNames[li]);
            outSlot.limbProxBoneIdx[li] = static_cast<int16_t>(iP);
            outSlot.limbDistBoneIdx[li] = static_cast<int16_t>(iD);
            if (iP >= 0 && iD >= 0) {
                float uObj[3] = {
                    allBones[iP].bindObjPos[0] - allBones[iD].bindObjPos[0],
                    allBones[iP].bindObjPos[1] - allBones[iD].bindObjPos[1],
                    allBones[iP].bindObjPos[2] - allBones[iD].bindObjPos[2],
                };
                if (math::vnorm(uObj)) {
                    const float axF[3] = {0.0f, 1.0f, 0.0f};
                    const float axU[3] = {0.0f, 0.0f, 1.0f};
                    float fObj[3] = {};
                    math::qrot(basis.qBasis, axF, fObj);
                    if (std::fabs(math::vdot(fObj, uObj)) > 0.85f) {
                        math::qrot(basis.qBasis, axU, fObj);
                    }
                    const float dp = math::vdot(fObj, uObj);
                    for (int k = 0; k < 3; ++k) fObj[k] -= uObj[k] * dp;
                    if (math::vnorm(fObj)) {
                        float qPInv[4], fLoc[3] = {};
                        math::qconj(allBones[iP].bindObjRot, qPInv);
                        math::qrot(qPInv, fObj, fLoc);
                        if (math::vnorm(fLoc)) {
                            std::memcpy(outSlot.limbLocalRefFwd[li], fLoc, 12);
                        }
                    }
                }
            }
        }
    }

    // 6b. Driver bones of the learned helper rules (+ live bind-time driver rotations to strip
    //     any idle/sitting pose delta when capturing this ped's morphed rest shape from sv.buf).
    float bindDrvLog[helper_rules::kHelperDriverCount][3] = {};
    bool  bindDrvOk[helper_rules::kHelperDriverCount]     = {};
    for (int d = 0; d < helper_rules::kHelperDriverCount; ++d) {
        outSlot.helperDrvSlot[d] = -1;
        const int bi = findBone(helper_rules::kHelperDrivers[d]);
        if (bi < 0 || allBones[bi].slotIndex < 0 || allBones[bi].slotIndex >= sv.n) continue;
        outSlot.helperDrvSlot[d] = static_cast<int16_t>(allBones[bi].slotIndex);
        std::memcpy(outSlot.helperDrvDefQ[d], allBones[bi].defRot, 16);
        float rawQ[4] = {};
        if (sv.buf >= 0x10000 &&
            hooks::guardedPeek(sv.buf + static_cast<size_t>(allBones[bi].slotIndex) * 48, rawQ, sizeof(rawQ)) &&
            std::isfinite(rawQ[0] + rawQ[1] + rawQ[2] + rawQ[3])) {
            const float l2 = rawQ[0] * rawQ[0] + rawQ[1] * rawQ[1] + rawQ[2] * rawQ[2] + rawQ[3] * rawQ[3];
            if (l2 > 0.25f && l2 < 4.0f) {
                qmath::normalize(rawQ);
                bindDrvOk[d] = relLog(allBones[bi].defRot, rawQ, bindDrvLog[d]);
            }
        }
    }

    // 7. Soft-tissue & garment-morph bones: ONLY SEC_*, BM_*, MH_*, RB_*, GM_* (excluding penis/scrotum).
    //    NEVER touch PH_*, OH_*, XH_*, CAPSULE, IK_*, TGT_*, SKEL_*, FB_*, FACIAL_*!
    outSlot.softBoneCount = 0;
    auto toLowerCopy = [](const std::string& s) -> std::string {
        std::string r = s;
        for (char& c : r) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        }
        return r;
    };
    auto startsWith = [](const std::string& s, const char* pfx) -> bool {
        const size_t n = std::strlen(pfx);
        return s.size() >= n && std::memcmp(s.data(), pfx, n) == 0;
    };
    for (const BoneInfo& b : allBones) {
        if (b.slotIndex < 0 || b.slotIndex >= sv.n) continue;
        if (outSlot.softBoneCount >= ActorPoseSlot::kMaxSoftBones) break;
        const std::string lo = toLowerCopy(b.name);
        if (lo.empty()) continue;
        const bool isGm   = startsWith(lo, "gm_");
        const bool isSoft = isGm || startsWith(lo, "sec_") || startsWith(lo, "bm_") ||
                            startsWith(lo, "mh_") || startsWith(lo, "rb_");
        if (!isSoft) continue;
        if (startsWith(lo, "mh_c_penis") || startsWith(lo, "mh_c_scrotum") ||
            lo == "mh_l_testicle" || lo == "mh_r_testicle") continue;
        // Preserve FaceEngine-driven facial morph bones (BM_Chin, BM_Jaw, BM_Lip*, BM_Cheek*, etc.)
        if (startsWith(lo, "bm_") &&
            (lo.find("chin") != std::string::npos || lo.find("jaw") != std::string::npos ||
             lo.find("lip") != std::string::npos || lo.find("mouth") != std::string::npos ||
             lo.find("cheek") != std::string::npos || lo.find("face") != std::string::npos ||
             lo.find("nose") != std::string::npos || lo.find("brow") != std::string::npos ||
             lo.find("eye") != std::string::npos || lo.find("tongue") != std::string::npos)) {
            continue;
        }

        const int k = outSlot.softBoneCount++;
        outSlot.softBoneSlot[k]      = static_cast<int16_t>(b.slotIndex);
        outSlot.softBoneIdx[k]       = static_cast<int16_t>(b.globalIndex);
        outSlot.softBoneHash[k]      = b.nameJoaat;
        outSlot.softBoneRule[k]      = -1;
        for (int r = 0; r < helper_rules::kHelperRuleCount; ++r) {
            if (lo == helper_rules::kHelperRules[r].bone) { outSlot.softBoneRule[k] = static_cast<int16_t>(r); break; }
        }
        outSlot.softBoneIsGarment[k] = isGm ? 1 : 0;
        outSlot.softBoneIsBelly[k]   = (!isGm &&
            (startsWith(lo, "bm_stomach") || startsWith(lo, "bm_waist") ||
             lo == "bm_l_spine2" || lo == "bm_r_spine2")) ? 1 : 0;

        // Default fallback: unmorphed crSkeletonData bind pose.
        float restQ[4] = {b.defRot[0], b.defRot[1], b.defRot[2], b.defRot[3]};
        float restT[3] = {b.defTrans[0], b.defTrans[1], b.defTrans[2]};

        if (!isGm) {
            // Preserve the clean pre-scene body shape across mid-scene rebinds (stage switches / MetaPed rebuilds).
            bool reusedPrev = false;
            if (prevSamePed != nullptr && b.nameJoaat != 0) {
                const int prevCnt = std::min<int>(prevSamePed->softBoneCount, ActorPoseSlot::kMaxSoftBones);
                for (int pk = 0; pk < prevCnt; ++pk) {
                    if (!prevSamePed->softBoneIsGarment[pk] && prevSamePed->softBoneHash[pk] == b.nameJoaat) {
                        std::memcpy(restQ, prevSamePed->softBoneDefQ[pk], 16);
                        std::memcpy(restT, prevSamePed->softBoneDefT[pk], 12);
                        reusedPrev = true;
                        break;
                    }
                }
            }
            if (!reusedPrev) {
                // Capture this ped's live morphed local rot+trans (MetaPed archetype + Kerosene morphs)
                // directly from sv.buf before OStim poses the skeleton.
                float liveSlot[12] = {};
                if (sv.buf >= 0x10000 &&
                    hooks::guardedPeek(sv.buf + static_cast<size_t>(b.slotIndex) * 48, liveSlot, sizeof(liveSlot)) &&
                    std::isfinite(liveSlot[0] + liveSlot[1] + liveSlot[2] + liveSlot[3] +
                                  liveSlot[4] + liveSlot[5] + liveSlot[6])) {
                    const float qLenSq = liveSlot[0] * liveSlot[0] + liveSlot[1] * liveSlot[1] +
                                         liveSlot[2] * liveSlot[2] + liveSlot[3] * liveSlot[3];
                    const float dtx = liveSlot[4] - b.defTrans[0];
                    const float dty = liveSlot[5] - b.defTrans[1];
                    const float dtz = liveSlot[6] - b.defTrans[2];
                    const float dtSq = dtx * dtx + dty * dty + dtz * dtz;
                    constexpr float kMaxMorphTrans = 0.25f;
                    if (qLenSq > 0.25f && qLenSq < 4.0f && dtSq <= kMaxMorphTrans * kMaxMorphTrans) {
                        float liveQ[4] = {liveSlot[0], liveSlot[1], liveSlot[2], liveSlot[3]};
                        qmath::normalize(liveQ);
                        float liveT[3] = {liveSlot[4], liveSlot[5], liveSlot[6]};

                        const int r = outSlot.penis.isMale ? -1 : outSlot.softBoneRule[k];
                        float dQBind[4], dTBind[3];
                        if (r >= 0 && r < helper_rules::kHelperRuleCount &&
                            evalHelperRuleDelta(r, bindDrvLog, bindDrvOk, dQBind, dTBind, /*countClamp=*/false)) {
                            float dQInv[4], candQ[4];
                            math::qconj(dQBind, dQInv);
                            math::qmul(liveQ, dQInv, candQ);
                            qmath::normalize(candQ);
                            const float candT[3] = {
                                liveT[0] - dTBind[0],
                                liveT[1] - dTBind[1],
                                liveT[2] - dTBind[2]
                            };
                            const float cx = candT[0] - b.defTrans[0];
                            const float cy = candT[1] - b.defTrans[1];
                            const float cz = candT[2] - b.defTrans[2];
                            if (cx * cx + cy * cy + cz * cz <= kMaxMorphTrans * kMaxMorphTrans) {
                                std::memcpy(restQ, candQ, 16);
                                std::memcpy(restT, candT, 12);
                            } else {
                                std::memcpy(restQ, liveQ, 16);
                                std::memcpy(restT, liveT, 12);
                            }
                        } else {
                            std::memcpy(restQ, liveQ, 16);
                            std::memcpy(restT, liveT, 12);
                        }
                    }
                }
            }
        }

        std::memcpy(outSlot.softBoneDefQ[k], restQ, 16);
        std::memcpy(outSlot.softBoneDefT[k], restT, 12);
    }

    // 8. Soft-tissue body physics rig (breasts, glutes, belly, scrotum)
    outSlot.bodyPhys = BodyPhysicsRig{};
    auto bindPhysNode = [&](int nodeIdx, const char* primary, const char* fallback, const char* scaleBone,
                            float comX, float comY, float comZ, bool additive) {
        const int bi = findBone(primary, fallback);
        if (bi < 0) return;
        const BoneInfo& b = allBones[bi];
        if (b.slotIndex < 0 || b.slotIndex >= sv.n) return;
        int pi = b.parentIndex;
        while (pi >= 0 && pi < static_cast<int>(allBones.size()) &&
               (allBones[pi].slotIndex < 0 || allBones[pi].slotIndex >= sv.n)) {
            pi = allBones[pi].parentIndex;
        }
        if (pi < 0 || pi >= static_cast<int>(allBones.size())) return;
        const BoneInfo& pb = allBones[pi];
        BodyPhysNodeRig& nr = outSlot.bodyPhys.nodes[nodeIdx];
        nr.slot       = static_cast<int16_t>(b.slotIndex);
        nr.parentSlot = static_cast<int16_t>(pb.slotIndex);
        nr.scaleSlot  = -1;
        if (scaleBone) {
            const int si = findBone(scaleBone);
            if (si >= 0 && allBones[si].slotIndex >= 0 && allBones[si].slotIndex < sv.n) {
                nr.scaleSlot = static_cast<int16_t>(allBones[si].slotIndex);
            }
        }
        nr.isAdditive = additive ? 1 : 0;
        std::memcpy(nr.bindParentObjQ, pb.bindObjRot, 16);
        // Use this ped's captured morphed rest pose (if tracked in softBoneSlot) rather than raw bind pose.
        const float* baseQ = b.defRot;
        const float* baseT = b.defTrans;
        for (int sk = 0; sk < outSlot.softBoneCount; ++sk) {
            if (outSlot.softBoneSlot[sk] == nr.slot) {
                baseQ = outSlot.softBoneDefQ[sk];
                baseT = outSlot.softBoneDefT[sk];
                break;
            }
        }
        std::memcpy(nr.bindLocalQ, baseQ, 16);
        std::memcpy(nr.bindLocalT, baseT, 12);
        const float locCom[3] = {comX, comY, comZ};
        float rotCom[3];
        math::qrot(baseQ, locCom, rotCom);
        nr.comParentLocal[0] = baseT[0] + rotCom[0];
        nr.comParentLocal[1] = baseT[1] + rotCom[1];
        nr.comParentLocal[2] = baseT[2] + rotCom[2];
        nr.active = 1;
        outSlot.bodyPhys.anyActive = true;
    };
    bindPhysNode(kPhysBreastL,  "sec_l_full_breast", "bm_l_breast", "bm_l_breast", 0.0f,  0.074f, 0.0f, false);
    bindPhysNode(kPhysBreastR,  "sec_r_full_breast", "bm_r_breast", "bm_r_breast", 0.0f,  0.074f, 0.0f, false);
    bindPhysNode(kPhysButtL,    "mh_l_butt",         nullptr,       "bm_l_butt",   0.0f, -0.060f, 0.0f, false);
    bindPhysNode(kPhysButtR,    "mh_r_butt",         nullptr,       "bm_r_butt",   0.0f, -0.060f, 0.0f, false);
    bindPhysNode(kPhysBellyMid, "bm_stomach",        nullptr,       "bm_stomach",  0.0f,  0.045f, 0.0f, true);
    bindPhysNode(kPhysBellyLow, "bm_stomach_low",    nullptr,       "bm_stomach",  0.0f,  0.045f, 0.0f, true);
    bindPhysNode(kPhysScrotum,  "mh_c_scrotum",      nullptr,       nullptr,       0.0f,  0.0f,   0.0f, false);

    // 9. Biomechanical Soft-Tissue Contact Physics Rig (STCP — scrotum/testicles + multi-zone leaf/safe-subtree bones)
    outSlot.softContact = stcp::SoftTissueContactRig{};
    {
        auto findValidParent = [&](int bi) -> int {
            int pi = allBones[bi].parentIndex;
            while (pi >= 0 && pi < static_cast<int>(allBones.size()) &&
                   (allBones[pi].slotIndex < 0 || allBones[pi].slotIndex >= sv.n)) {
                pi = allBones[pi].parentIndex;
            }
            return (pi >= 0 && pi < static_cast<int>(allBones.size())) ? pi : -1;
        };

        auto charDirToBoneLocal = [&](int bi, const float charDir[3], float outLoc[3]) {
            float objDir[3], qInv[4];
            math::qrot(basis.qBasis, charDir, objDir);
            math::qconj(allBones[bi].bindObjRot, qInv);
            math::qrot(qInv, objDir, outLoc);
            if (!math::vnorm(outLoc)) { outLoc[0] = 0.0f; outLoc[1] = 1.0f; outLoc[2] = 0.0f; }
        };

        auto charVecToBoneLocal = [&](int bi, const float charVec[3], float outLoc[3]) {
            float objVec[3], qInv[4];
            math::qrot(basis.qBasis, charVec, objVec);
            math::qconj(allBones[bi].bindObjRot, qInv);
            math::qrot(qInv, objVec, outLoc);
        };

        auto bindSoftZone = [&](stcp::SoftZoneBoneId zid, const char* bName, uint8_t side,
                                stcp::TissueKind tKind, bool isSpill,
                                float offCharX, float offCharY, float offCharZ,
                                float normCharX, float normCharY, float normCharZ,
                                float probeRadM, float patchRadM, float maxTransM, float transShare) {
            const int bi = findBone(bName);
            if (bi < 0) return;
            const BoneInfo& b = allBones[bi];
            if (b.slotIndex < 0 || b.slotIndex >= sv.n) return;
            const int pi = findValidParent(bi);
            if (pi < 0) return;
            auto& e = outSlot.softContact.zones[zid];
            e.slotIdx          = static_cast<int16_t>(b.slotIndex);
            e.boneIdx          = static_cast<int16_t>(bi);
            e.parentSlot       = static_cast<int16_t>(allBones[pi].slotIndex);
            e.parentBoneIdx    = static_cast<int16_t>(pi);
            e.side             = side;
            e.tissueKind       = static_cast<uint8_t>(tKind);
            e.isSpillover      = isSpill ? 1 : 0;
            const float offC[3] = {offCharX, offCharY, offCharZ};
            charVecToBoneLocal(bi, offC, e.probeOffLoc);
            float nC[3] = {normCharX, normCharY, normCharZ};
            math::vnorm(nC);
            charDirToBoneLocal(bi, nC, e.outNormLoc);
            e.probeRadM        = probeRadM;
            e.contactPatchRadM = patchRadM;
            e.maxTransM        = maxTransM;
            e.transShare       = transShare;
            e.active           = 1;
            outSlot.softContact.anyZoneActive = true;
        };

        // Pectorals (100% leaf bones under MH_Sternum)
        bindSoftZone(stcp::SZ_PEC_L,    "bm_l_pectoralis",   1, stcp::TISSUE_PECTORAL, false, -0.055f, 0.032f, -0.005f, -0.22f, 0.96f,  0.00f, 0.042f, 0.072f, 0.015f, 0.65f);
        bindSoftZone(stcp::SZ_PEC_L_LO, "bm_l_pectoralislo", 1, stcp::TISSUE_PECTORAL, false, -0.015f, 0.032f, -0.005f, -0.30f, 0.94f, -0.10f, 0.042f, 0.068f, 0.015f, 0.65f);
        bindSoftZone(stcp::SZ_PEC_R,    "bm_r_pectoralis",   2, stcp::TISSUE_PECTORAL, false, +0.055f, 0.032f, -0.005f, +0.22f, 0.96f,  0.00f, 0.042f, 0.072f, 0.015f, 0.65f);
        bindSoftZone(stcp::SZ_PEC_R_LO, "bm_r_pectoralislo", 2, stcp::TISSUE_PECTORAL, false, +0.015f, 0.032f, -0.005f, +0.30f, 0.94f, -0.10f, 0.042f, 0.068f, 0.015f, 0.65f);

        // Female Breasts (SEC_L/R_Full_Breast — safe subtree, only driven on female)
        if (!isMale) {
            bindSoftZone(stcp::SZ_BREAST_L, "sec_l_full_breast", 1, stcp::TISSUE_BREAST, false, -0.012f, 0.058f, -0.010f, -0.25f, 0.95f, -0.10f, 0.054f, 0.068f, 0.036f, 0.68f);
            bindSoftZone(stcp::SZ_BREAST_R, "sec_r_full_breast", 2, stcp::TISSUE_BREAST, false, +0.012f, 0.058f, -0.010f, +0.25f, 0.95f, -0.10f, 0.054f, 0.068f, 0.036f, 0.68f);
            static const char* const kPoleNames[2][3] = {
                {"bm_l_top_breast", "sec_l_mid_breast", "bm_l_bot_breast"},
                {"bm_r_top_breast", "sec_r_mid_breast", "bm_r_bot_breast"},
            };
            for (int bs = 0; bs < 2; ++bs) {
                for (int bp = 0; bp < 3; ++bp) {
                    const int bi = findBone(kPoleNames[bs][bp]);
                    if (bi >= 0 && allBones[bi].slotIndex >= 0 && allBones[bi].slotIndex < sv.n) {
                        const int pbi = findValidParent(bi);
                        if (pbi >= 0) {
                            outSlot.softContact.breastPoleSlot[bs][bp]       = static_cast<int16_t>(allBones[bi].slotIndex);
                            outSlot.softContact.breastPoleBoneIdx[bs][bp]    = static_cast<int16_t>(bi);
                            outSlot.softContact.breastPoleParentBone[bs][bp] = static_cast<int16_t>(pbi);
                        }
                    }
                }
            }
        }

        // Bind hand/thumb/finger indenters on ALL actors (M & F) for STCP density-based hand-to-breast push & nipple lift
        {
            static const char* const kHandIndentNames[stcp::SoftTissueContactRig::kHandIndentCount] = {
                "hand", "finger00", "finger01", "finger02",
                "finger11", "finger12", "finger21", "finger22",
                "finger31", "finger32", "finger41", "finger42"
            };
            for (int side = 0; side < 2; ++side) {
                const char c = (side == 0) ? 'l' : 'r';
                for (int k = 0; k < stcp::SoftTissueContactRig::kHandIndentCount; ++k) {
                    char bn[32];
                    std::snprintf(bn, sizeof(bn), "skel_%c_%s", c, kHandIndentNames[k]);
                    const int bi = findBone(bn);
                    outSlot.softContact.handIndentBones[side][k] = static_cast<int16_t>(bi);
                    if (bi >= 0) outSlot.softContact.hasHandIndenters = true;
                }
            }
        }

        // Abdomen (anterior belly wall) + bilateral visceral/fat spillover flanks (BM_Stomach_L/R_low, BM_L/R_Spine2, MH_L/R_Latissimus)
        bindSoftZone(stcp::SZ_STOM_LOW,   "bm_stomach_low",   0, stcp::TISSUE_ABDOMEN, false,  0.000f, 0.022f,  0.000f,  0.00f, 1.00f,  0.00f, 0.055f, 0.080f, 0.045f, 0.74f);
        bindSoftZone(stcp::SZ_STOM_MID,   "bm_stomach",       0, stcp::TISSUE_ABDOMEN, false,  0.000f, 0.052f,  0.000f,  0.00f, 1.00f,  0.00f, 0.058f, 0.084f, 0.048f, 0.76f);
        bindSoftZone(stcp::SZ_STOM_UP,    "bm_stomachupper",  0, stcp::TISSUE_ABDOMEN, false,  0.000f, 0.048f,  0.000f,  0.00f, 0.98f,  0.15f, 0.052f, 0.078f, 0.034f, 0.72f);
        bindSoftZone(stcp::SZ_STOM_L_LOW, "bm_stomach_l_low", 1, stcp::TISSUE_ABDOMEN, true,  -0.015f, 0.015f,  0.000f, -0.92f, 0.39f,  0.00f, 0.045f, 0.070f, 0.022f, 0.80f);
        bindSoftZone(stcp::SZ_STOM_R_LOW, "bm_stomach_r_low", 2, stcp::TISSUE_ABDOMEN, true,  +0.015f, 0.015f,  0.000f, +0.92f, 0.39f,  0.00f, 0.045f, 0.070f, 0.022f, 0.80f);
        bindSoftZone(stcp::SZ_FLANK_L,    "bm_l_spine2",      1, stcp::TISSUE_ABDOMEN, true,  -0.025f, 0.020f,  0.000f, -0.96f, 0.25f,  0.00f, 0.045f, 0.070f, 0.020f, 0.75f);
        bindSoftZone(stcp::SZ_FLANK_R,    "bm_r_spine2",      2, stcp::TISSUE_ABDOMEN, true,  +0.025f, 0.020f,  0.000f, +0.96f, 0.25f,  0.00f, 0.045f, 0.070f, 0.020f, 0.75f);
        bindSoftZone(stcp::SZ_LAT_L,      "mh_l_latissimus",  1, stcp::TISSUE_ABDOMEN, true,  -0.015f, 0.000f,  0.000f, -0.98f, 0.10f,  0.00f, 0.040f, 0.065f, 0.012f, 0.80f);
        bindSoftZone(stcp::SZ_LAT_R,      "mh_r_latissimus",  2, stcp::TISSUE_ABDOMEN, true,  +0.015f, 0.000f,  0.000f, +0.98f, 0.10f,  0.00f, 0.040f, 0.065f, 0.012f, 0.80f);

        // Glutes (100% leaf bones)
        bindSoftZone(stcp::SZ_BUTT_L,   "mh_l_butt",        1, stcp::TISSUE_GLUTE,   false, -0.025f,-0.080f, -0.015f, -0.22f,-0.96f, -0.12f, 0.062f, 0.080f, 0.034f, 0.68f);
        bindSoftZone(stcp::SZ_BUTT_R,   "mh_r_butt",        2, stcp::TISSUE_GLUTE,   false, +0.025f,-0.080f, -0.015f, +0.22f,-0.96f, -0.12f, 0.062f, 0.080f, 0.034f, 0.68f);

        // Thigh soft-tissue cushioning (safe siblings of SKEL_*_Calf — NEVER affect leg length or feet!)
        bindSoftZone(stcp::SZ_THIGH_L,    "bm_l_thigh",      1, stcp::TISSUE_THIGH_MED, false, +0.020f, 0.040f, -0.120f, +0.35f, 0.90f,  0.00f, 0.072f, 0.076f, 0.018f, 0.42f);
        bindSoftZone(stcp::SZ_THIGH_L_IN, "bm_l_thighinner", 1, stcp::TISSUE_THIGH_MED, false, +0.055f, 0.020f, -0.035f, +0.92f, 0.35f,  0.00f, 0.058f, 0.072f, 0.024f, 0.60f);
        bindSoftZone(stcp::SZ_QUAD_L,     "bm_l_quadriceps", 1, stcp::TISSUE_THIGH_MED, false, +0.015f, 0.055f,  0.040f, +0.20f, 0.96f,  0.00f, 0.058f, 0.070f, 0.020f, 0.55f);
        bindSoftZone(stcp::SZ_HAM_L,      "bm_l_hamstrings", 1, stcp::TISSUE_THIGH_MED, false, +0.005f,-0.055f,  0.020f, +0.10f,-0.98f,  0.00f, 0.058f, 0.070f, 0.020f, 0.55f);
        bindSoftZone(stcp::SZ_THIGH_R,    "bm_r_thigh",      2, stcp::TISSUE_THIGH_MED, false, -0.020f, 0.040f, -0.120f, -0.35f, 0.90f,  0.00f, 0.072f, 0.076f, 0.018f, 0.42f);
        bindSoftZone(stcp::SZ_THIGH_R_IN, "bm_r_thighinner", 2, stcp::TISSUE_THIGH_MED, false, -0.055f, 0.020f, -0.035f, -0.92f, 0.35f,  0.00f, 0.058f, 0.072f, 0.024f, 0.60f);
        bindSoftZone(stcp::SZ_QUAD_R,     "bm_r_quadriceps", 2, stcp::TISSUE_THIGH_MED, false, -0.015f, 0.055f,  0.040f, -0.20f, 0.96f,  0.00f, 0.058f, 0.070f, 0.020f, 0.55f);
        bindSoftZone(stcp::SZ_HAM_R,      "bm_r_hamstrings", 2, stcp::TISSUE_THIGH_MED, false, -0.005f,-0.055f,  0.020f, -0.10f,-0.98f,  0.00f, 0.058f, 0.070f, 0.020f, 0.55f);

        // Cheeks (100% leaf bones under BM_Head / SKEL_Head)
        bindSoftZone(stcp::SZ_CHEEK_L, "bm_l_cheek", 1, stcp::TISSUE_CHEEK, false, -0.018f, 0.022f, -0.005f, -0.78f, 0.60f, 0.00f, 0.028f, 0.038f, 0.010f, 0.72f);
        bindSoftZone(stcp::SZ_CHEEK_R, "bm_r_cheek", 2, stcp::TISSUE_CHEEK, false, +0.018f, 0.022f, -0.005f, +0.78f, 0.60f, 0.00f, 0.028f, 0.038f, 0.010f, 0.72f);

        // Bilateral Male Scrotum + Testicles (Stage 0 verified: MH_C_Scrotum -> MH_C_ScrotumTug, MH_L_Testicle, MH_R_Testicle)
        const int iScr = findBone("mh_c_scrotum");
        if (isMale && iScr >= 0 && allBones[iScr].slotIndex >= 0 && allBones[iScr].slotIndex < sv.n) {
            const int piScr = findValidParent(iScr);
            if (piScr >= 0) {
                auto& sc = outSlot.softContact;
                sc.scrotumSlot       = static_cast<int16_t>(allBones[iScr].slotIndex);
                sc.scrotumBoneIdx    = static_cast<int16_t>(iScr);
                sc.scrotumParentSlot = static_cast<int16_t>(allBones[piScr].slotIndex);
                sc.scrotumParentBone = static_cast<int16_t>(piScr);
                sc.hasScrotum        = true;
                const float axR[3] = {1.0f, 0.0f, 0.0f};
                const float axF[3] = {0.0f, 1.0f, 0.0f};
                const float axU[3] = {0.0f, 0.0f, 1.0f};
                charDirToBoneLocal(iScr, axR, sc.scrotumRightLoc);
                charDirToBoneLocal(iScr, axF, sc.scrotumFwdLoc);
                charDirToBoneLocal(iScr, axU, sc.scrotumUpLoc);

                const int iTug = findBone("mh_c_scrotumtug");
                if (iTug >= 0 && allBones[iTug].slotIndex >= 0 && allBones[iTug].slotIndex < sv.n) {
                    sc.scrotumTugSlot    = static_cast<int16_t>(allBones[iTug].slotIndex);
                    sc.scrotumTugBoneIdx = static_cast<int16_t>(iTug);
                    std::memcpy(sc.scrotumTugDefT, allBones[iTug].defTrans, 12);
                    std::memcpy(sc.scrotumTugDefQ, allBones[iTug].defRot,   16);
                }
                const int iTL = findBone("mh_l_testicle");
                const int iTR = findBone("mh_r_testicle");
                if (iTL >= 0 && iTR >= 0 &&
                    allBones[iTL].slotIndex >= 0 && allBones[iTL].slotIndex < sv.n &&
                    allBones[iTR].slotIndex >= 0 && allBones[iTR].slotIndex < sv.n) {
                    sc.testicleSlot[0]    = static_cast<int16_t>(allBones[iTL].slotIndex);
                    sc.testicleBoneIdx[0] = static_cast<int16_t>(iTL);
                    std::memcpy(sc.testicleDefT[0], allBones[iTL].defTrans, 12);
                    std::memcpy(sc.testicleDefQ[0], allBones[iTL].defRot,   16);
                    sc.testicleSlot[1]    = static_cast<int16_t>(allBones[iTR].slotIndex);
                    sc.testicleBoneIdx[1] = static_cast<int16_t>(iTR);
                    std::memcpy(sc.testicleDefT[1], allBones[iTR].defTrans, 12);
                    std::memcpy(sc.testicleDefQ[1], allBones[iTR].defRot,   16);
                    sc.hasTesticles = true;
                }
            }
        }
    }

    outSlot.active = (outSlot.boneCount > 0);
    return outSlot.active;
}

inline bool bindActorSkeleton(Ped ped, ActorPoseSlot& outSlot, CalibratedBasis* outBasis = nullptr,
                              const ActorPoseSlot* prevSamePed = nullptr) {
    new (&outSlot) ActorPoseSlot();
    SkelView sv{};
    if (!openSkeleton(ped, sv)) return false;

    std::vector<BoneInfo> allBones;
    if (!readFullBindPose(sv, allBones)) return false;

    return bindActorSkeletonFromBones(sv, allBones, nat::isPedMale(ped), outSlot, outBasis, prevSamePed);
}

// ============================================================================
//  PoseJob / CopyJob Hair, Eyelash & Cloth Frame Sync (seqlock, lock-free)
// ============================================================================
struct ActorFrameSync {
    static constexpr int kMaxWorkFrames = 256;

    std::atomic<uintptr_t> skelObj{0};
    std::atomic<uintptr_t> owner{0};
    std::atomic<uintptr_t> map{0};
    std::atomic<uintptr_t> storedState{0};
    std::atomic<uint32_t>  workFrameNext{0};
    uintptr_t              workFrames[kMaxWorkFrames] = {};
    std::atomic<uint32_t>  seq{0};        // odd = writing, even = stable

    int     totalBones        = 0;
    int16_t rootBoneIdx       = -1;
    float   rootQ[4]          = {0.0f, 0.0f, 0.0f, 1.0f};
    float   rootT[3]          = {0.0f, 0.0f, 0.0f};
    int16_t spineRootBoneIdx  = -1;
    float   spineRootQ[4]     = {0.0f, 0.0f, 0.0f, 1.0f};
    float   spineRootT[3]     = {0.0f, 0.0f, 0.0f};
    int16_t pelvisBoneIdx     = -1;
    float   pelvisT[3]        = {0.0f, 0.0f, 0.0f};
    int     boneCount         = 0;
    int16_t boneIdx[kMaxMappedBones];
    float   boneQ[kMaxMappedBones][4];

    // Authored bones plus the soft-tissue helpers (rotation + translation each), so strand hair, lashes
    // and cloth read the same helper pose as the skin.
    static constexpr int kMaxOverrides = kMaxMappedBones + 8 + 1280;
    static constexpr int kLookupWords  = 16384;  // frame word index < 0x10000 bytes / 4
    int                ovCount = 0;
    FrameOverrideEntry ov[kMaxOverrides];
    uint16_t           ovLookup[kLookupWords] = {};  // srcWordIdx -> ov index + 1

    void clearOverrides() {
        for (int k = 0; k < ovCount; ++k) {
            if (ov[k].srcWordIdx < kLookupWords) ovLookup[ov[k].srcWordIdx] = 0;
        }
        ovCount = 0;
    }

    void pushOverride(uint16_t srcWordIdx, bool isQuat, const float* val) {
        if (!val || srcWordIdx >= kLookupWords) return;
        const uint16_t have = ovLookup[srcWordIdx];
        if (have != 0) {  // same word written again this frame: keep the latest value
            FrameOverrideEntry& e = ov[have - 1];
            e.isQuat = isQuat ? 1 : 0;
            e.val[0] = val[0]; e.val[1] = val[1]; e.val[2] = val[2]; e.val[3] = isQuat ? val[3] : 0.0f;
            return;
        }
        if (ovCount >= kMaxOverrides) return;
        ovLookup[srcWordIdx] = static_cast<uint16_t>(ovCount + 1);
        FrameOverrideEntry& e = ov[ovCount++];
        e.srcWordIdx = srcWordIdx;
        e.isQuat     = isQuat ? 1 : 0;
        e.pad        = 0;
        e.val[0]     = val[0];
        e.val[1]     = val[1];
        e.val[2]     = val[2];
        e.val[3]     = isQuat ? val[3] : 0.0f;
    }

    bool isWorkFrame(uintptr_t f) const {
        if (f < 0x10000) return false;
        const uint32_t n = std::min<uint32_t>(workFrameNext.load(std::memory_order_acquire), kMaxWorkFrames);
        for (uint32_t i = 0; i < n; ++i) {
            if (workFrames[i] == f) return true;
        }
        return false;
    }

    void noteWorkFrame(uintptr_t f) {
        if (f < 0x10000 || isWorkFrame(f)) return;
        const uint32_t idx = workFrameNext.fetch_add(1, std::memory_order_acq_rel);
        workFrames[idx % kMaxWorkFrames] = f;
    }
};

inline ActorFrameSync        g_frameSync[kMaxActors];

struct SoftScaleDamper {
    std::atomic<uintptr_t> skelObj{0};
    std::atomic<uint64_t>  morphRecaptureUntilMs{0};
    std::atomic<uint64_t>  bellyRecaptureUntilMs{0};
    double                 lastSec = 0.0;
    bool                   init    = false;
    uint8_t                hasMorphBase[ActorPoseSlot::kMaxSoftBones] = {};
    float                  qFilt[ActorPoseSlot::kMaxSoftBones][4] = {};
    float                  tFilt[ActorPoseSlot::kMaxSoftBones][3] = {};
    float                  sFilt[ActorPoseSlot::kMaxSoftBones][3] = {};
};
inline SoftScaleDamper       g_softScaleDamper[kMaxActors];
inline std::atomic<float>    g_actorBreastLift[kMaxActors] = {};

inline void setActorBreastLift(int actorIdx, float lift) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    g_actorBreastLift[actorIdx].store(std::clamp(lift, -2.0f, 2.0f), std::memory_order_release);
}

inline void requestSoftMorphRecapture(int actorIdx, uint64_t durationMs = 500ULL) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    g_softScaleDamper[actorIdx].morphRecaptureUntilMs.store(
        GetTickCount64() + durationMs, std::memory_order_release);
}

inline void requestSoftBellyMorphRecapture(int actorIdx, uint64_t durationMs = 500ULL) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    g_softScaleDamper[actorIdx].bellyRecaptureUntilMs.store(
        GetTickCount64() + durationMs, std::memory_order_release);
}

inline void resetSoftDamperAll() {
    for (int i = 0; i < kMaxActors; ++i) {
        g_softScaleDamper[i].skelObj.store(0, std::memory_order_release);
        g_softScaleDamper[i].morphRecaptureUntilMs.store(0, std::memory_order_release);
        g_softScaleDamper[i].bellyRecaptureUntilMs.store(0, std::memory_order_release);
        g_softScaleDamper[i].init    = false;
        g_softScaleDamper[i].lastSec = 0.0;
        std::memset(g_softScaleDamper[i].hasMorphBase, 0, sizeof(g_softScaleDamper[i].hasMorphBase));
        g_actorBreastLift[i].store(0.0f, std::memory_order_release);
    }
}

inline std::atomic<float> g_actorBoobjobSqueeze[kMaxActors] = {};

// Pre-STCP live breast centers in chest-char frame (carries applyBreastLift + applyBodyPhysics gravity sag
// into HandIK with zero coordinate-frame drift and zero STCP feedback oscillation!).
struct alignas(64) LiveBreastOffChestCache {
    std::atomic<uint32_t> seq{0};
    uintptr_t skelObj = 0;
    double    updatedSec = 0.0;
    float     offChest[2][3] = {};
    uint8_t   valid = 0;
};
inline LiveBreastOffChestCache g_liveBreastOffChest[kMaxActors];

inline bool readLiveBreastOffChest(int ai, uintptr_t skelObj, double nowSec, float outOffCh[2][3]) {
    if (ai < 0 || ai >= kMaxActors) return false;
    const LiveBreastOffChestCache& c = g_liveBreastOffChest[ai];
    for (int att = 0; att < 2; ++att) {
        const uint32_t s0 = c.seq.load(std::memory_order_acquire);
        if (s0 == 0u || (s0 & 1u) != 0u) continue;
        if (c.valid && c.skelObj == skelObj && (nowSec - c.updatedSec) < 0.25) {
            std::memcpy(outOffCh, c.offChest, sizeof(c.offChest));
            std::atomic_thread_fence(std::memory_order_acquire);
            if (c.seq.load(std::memory_order_relaxed) == s0) return true;
        } else {
            return false;
        }
    }
    return false;
}

// ============================================================================
//  Live Morph Telemetry Seqlock (36 CrExpressions + BM_* R^2 bone scales + VSU clothing + physics droop)
// ============================================================================
struct alignas(64) ActorMorphInputs {
    std::atomic<uint32_t> seq{0};
    float    expr[36]     = {};
    uint32_t wornSlotMask = 0;
    bool     hasInputs    = false;
};
inline ActorMorphInputs g_actorMorphInputs[kMaxActors];

struct alignas(64) LiveMorphSnapshot {
    std::atomic<uint32_t> seq{0};
    uintptr_t        skelObj        = 0;
    sdf::MorphParams p{};
    float            extPenisLenMult = 1.0f;
    float            extPenisGirth[3] = {1.0f, 1.0f, 1.0f};
};
inline LiveMorphSnapshot g_liveMorphCache[kMaxActors];

struct ExtPenisScaleCache {
    uintptr_t skelObj       = 0;
    float     lenMult       = 1.0f;
    float     girth[3]      = {1.0f, 1.0f, 1.0f};
    bool      captured      = false;
};
inline ExtPenisScaleCache g_extPenisScale[kMaxActors];
inline std::atomic<float> g_userPenisLengthScale{1.0f};
inline std::atomic<float> g_userPenisGirthScale{1.0f};
// Per-actor penis length/girth overrides (<= 0.0f means inherit global g_userPenis*Scale)
inline std::atomic<float> g_actorPenisLengthOverride[kMaxActors] = {};
inline std::atomic<float> g_actorPenisGirthOverride[kMaxActors]  = {};

inline void setPenisScale(float lengthScale, float girthScale) {
    g_userPenisLengthScale.store(std::clamp(lengthScale, 0.50f, 2.00f), std::memory_order_relaxed);
    g_userPenisGirthScale.store(std::clamp(girthScale, 0.50f, 2.00f), std::memory_order_relaxed);
}

inline void setActorPenisLength(int actorIdx, float lengthScale) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    const float v = (lengthScale <= 0.0f) ? 0.0f : std::clamp(lengthScale, 0.50f, 2.00f);
    g_actorPenisLengthOverride[actorIdx].store(v, std::memory_order_relaxed);
}

inline void setActorPenisGirth(int actorIdx, float girthScale) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    const float v = (girthScale <= 0.0f) ? 0.0f : std::clamp(girthScale, 0.50f, 2.00f);
    g_actorPenisGirthOverride[actorIdx].store(v, std::memory_order_relaxed);
}

inline void setActorPenisScale(int actorIdx, float lengthScale, float girthScale) {
    setActorPenisLength(actorIdx, lengthScale);
    setActorPenisGirth(actorIdx, girthScale);
}

inline void resetActorPenisScale(int actorIdx) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    g_actorPenisLengthOverride[actorIdx].store(0.0f, std::memory_order_relaxed);
    g_actorPenisGirthOverride[actorIdx].store(0.0f, std::memory_order_relaxed);
}

inline void resetAllActorPenisScales() {
    for (int i = 0; i < kMaxActors; ++i) {
        g_actorPenisLengthOverride[i].store(0.0f, std::memory_order_relaxed);
        g_actorPenisGirthOverride[i].store(0.0f, std::memory_order_relaxed);
    }
}

inline float effectivePenisLengthScale(int actorIdx) {
    if (actorIdx >= 0 && actorIdx < kMaxActors) {
        const float ov = g_actorPenisLengthOverride[actorIdx].load(std::memory_order_relaxed);
        if (ov > 0.0f) return std::clamp(ov, 0.50f, 2.00f);
    }
    return g_userPenisLengthScale.load(std::memory_order_relaxed);
}

inline float effectivePenisGirthScale(int actorIdx) {
    if (actorIdx >= 0 && actorIdx < kMaxActors) {
        const float ov = g_actorPenisGirthOverride[actorIdx].load(std::memory_order_relaxed);
        if (ov > 0.0f) return std::clamp(ov, 0.50f, 2.00f);
    }
    return g_userPenisGirthScale.load(std::memory_order_relaxed);
}

// Called from script thread (10 Hz or on morph/undress/OInflation change)
inline void setActorMorphInputs(int actorIdx, const float expr36[36], uint32_t wornSlotMask) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    ActorMorphInputs& dst = g_actorMorphInputs[actorIdx];
    const uint32_t s = dst.seq.load(std::memory_order_relaxed);
    dst.seq.store((s + 1u) | 1u, std::memory_order_release);
    if (expr36) std::memcpy(dst.expr, expr36, sizeof(dst.expr));
    dst.wornSlotMask = wornSlotMask;
    dst.hasInputs    = true;
    dst.seq.store((s + 2u) & ~1u, std::memory_order_release);
}

inline bool readLiveMorphParams(int actorIdx, uintptr_t skelObj, sdf::MorphParams& out) {
    out = sdf::MorphParams{};
    if (actorIdx < 0 || actorIdx >= kMaxActors) return false;
    const LiveMorphSnapshot& ms = g_liveMorphCache[actorIdx];
    for (int att = 0; att < 2; ++att) {
        const uint32_t s0 = ms.seq.load(std::memory_order_acquire);
        if ((s0 & 1u) != 0u || s0 == 0u) continue;
        if (skelObj != 0 && ms.skelObj != skelObj) return false;
        const sdf::MorphParams snap = ms.p;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (ms.seq.load(std::memory_order_relaxed) == s0) {
            out = snap;
            return true;
        }
    }
    return false;
}

// Refresh LiveMorphSnapshot after lockSoftTissueBones() + applyBodyPhysics():
//   Layer 1: Live BM_* bone scales projected via R2[c][a] + deltaT (primary, exact for all mods & OInflation!)
//   Layer 2: 36-ch CrExpressions fallback when bone slot == -1 (LOD1) or shape-only channel
//   Layer 3: VSU clothing thickness/firmness + supine breast spread + active male shaft radius
inline void refreshLiveMorphSnapshot(const ActorPoseSlot& actor, int actorIdx, uintptr_t skelObj, uintptr_t buf, int n) {
    if (actorIdx < 0 || actorIdx >= kMaxActors || buf < 0x10000 || n <= 0) return;

    float expr[36] = {};
    uint32_t wornMask = 0;
    bool hasIn = false;
    {
        const ActorMorphInputs& in = g_actorMorphInputs[actorIdx];
        for (int att = 0; att < 2; ++att) {
            const uint32_t s0 = in.seq.load(std::memory_order_acquire);
            if ((s0 & 1u) != 0u || s0 == 0u) continue;
            std::memcpy(expr, in.expr, sizeof(expr));
            wornMask = in.wornSlotMask;
            hasIn    = in.hasInputs;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (in.seq.load(std::memory_order_relaxed) == s0) break;
            hasIn = false;
        }
    }

    sdf::MorphParams p{};

    auto sampleBone = [&](ActorPoseSlot::MorphBoneId id, float outScChar[3], float outDeltaChar[3]) -> bool {
        const ActorPoseSlot::MorphBoneSlot& ms = actor.morphBones[id];
        if (ms.slotIdx < 0 || ms.slotIdx >= n) return false;
        const float* dst = reinterpret_cast<const float*>(buf + static_cast<size_t>(ms.slotIdx) * 48);
        if (!std::isfinite(dst[4] + dst[5] + dst[6] + dst[8] + dst[9] + dst[10])) return false;
        const float sx = std::clamp(dst[8],  0.45f, 2.50f);
        const float sy = std::clamp(dst[9],  0.45f, 2.50f);
        const float sz = std::clamp(dst[10], 0.45f, 2.50f);
        const float s2[3] = {sx * sx, sy * sy, sz * sz};
        for (int c = 0; c < 3; ++c) {
            outScChar[c] = std::sqrt(std::max(0.16f, ms.r2[c][0]*s2[0] + ms.r2[c][1]*s2[1] + ms.r2[c][2]*s2[2]));
        }
        if (outDeltaChar) {
            const float dLoc[3] = {dst[4] - ms.defT[0], dst[5] - ms.defT[1], dst[6] - ms.defT[2]};
            math::qrot(ms.qParBindToChar, dLoc, outDeltaChar);
            for (int c = 0; c < 3; ++c) outDeltaChar[c] = std::clamp(outDeltaChar[c], -0.15f, +0.15f);
        }
        return true;
    };

    auto sampleLimbGirth = [&](ActorPoseSlot::MorphBoneId id, float& outGirth) -> bool {
        const ActorPoseSlot::MorphBoneSlot& ms = actor.morphBones[id];
        if (ms.slotIdx < 0 || ms.slotIdx >= n) return false;
        const float* dst = reinterpret_cast<const float*>(buf + static_cast<size_t>(ms.slotIdx) * 48);
        if (!std::isfinite(dst[9] + dst[10])) return false;
        const float sy = std::clamp(dst[9],  0.45f, 2.50f);
        const float sz = std::clamp(dst[10], 0.45f, 2.50f);
        outGirth = std::sqrt(sy * sz);
        return true;
    };

    float sc[3], dt[3];
    // Pelvis
    if (sampleBone(ActorPoseSlot::MB_PELVIS, sc, dt)) {
        for (int c = 0; c < 3; ++c) { p.pelvRadSc[c] = sc[c]; p.pelvDeltaC[c] = dt[c]; }
    } else if (hasIn) {
        p.pelvRadSc[0] = std::clamp(1.0f + 0.16f * expr[13] + 0.14f * expr[15], 0.62f, 1.85f);
        p.pelvRadSc[1] = std::clamp(1.0f + 0.14f * expr[15] + 0.08f * expr[10], 0.62f, 1.85f);
    }
    if (sampleBone(ActorPoseSlot::MB_L_PELVIS, sc, nullptr)) {
        p.pelvRadSc[0] = std::max(p.pelvRadSc[0], sc[0]);
    }
    // Glutes
    for (int s = 0; s < 2; ++s) {
        const auto id = (s == 0) ? ActorPoseSlot::MB_L_BUTT : ActorPoseSlot::MB_R_BUTT;
        if (sampleBone(id, sc, dt)) {
            for (int c = 0; c < 3; ++c) {
                if (s == 0) p.gluteRadSc[c] = sc[c];
                else        p.gluteRadSc[c] = 0.5f * (p.gluteRadSc[c] + sc[c]);
                p.gluteDeltaC[s][c] = dt[c];
            }
        } else if (hasIn) {
            if (s == 0) {
                p.gluteRadSc[1] = std::clamp(1.0f + 0.26f * expr[17] + 0.20f * expr[18] + 0.10f * expr[19], 0.62f, 1.95f);
                p.gluteRadSc[0] = std::clamp(1.0f + 0.18f * expr[17] + 0.16f * expr[18], 0.62f, 1.85f);
            }
            p.gluteDeltaC[s][1] = -0.022f * expr[17] - 0.016f * expr[18];
        }
    }
    // Waist / Belly (combines BM_Stomach + BM_Stomach_low + OInflation ch 8/10 fallback!)
    bool gotStom = false;
    if (sampleBone(ActorPoseSlot::MB_STOM_MID, sc, dt)) {
        for (int c = 0; c < 3; ++c) { p.waistRadSc[c] = sc[c]; p.waistDeltaC[c] = dt[c]; }
        gotStom = true;
    }
    if (sampleBone(ActorPoseSlot::MB_STOM_LOW, sc, dt)) {
        p.waistRadSc[1] = std::max(p.waistRadSc[1], sc[1]);
        p.waistDeltaC[1] = std::max(p.waistDeltaC[1], dt[1]);
        p.pelvRadSc[1]  = std::max(p.pelvRadSc[1], 0.5f * (1.0f + sc[1]));
        gotStom = true;
    }
    if (hasIn) {
        const float chBellyW = std::clamp(1.0f + 0.18f * expr[8] + 0.14f * expr[10] + 0.16f * expr[11], 0.62f, 2.00f);
        const float chBellyY = std::clamp(1.0f + 0.28f * expr[8] + 0.42f * expr[10], 0.62f, 2.30f);
        const float chDeltaY = 0.032f * std::max(0.0f, expr[8]) + 0.052f * std::max(0.0f, expr[10]);
        if (!gotStom || (std::fabs(p.waistRadSc[1] - 1.0f) < 0.015f && (std::fabs(expr[8]) > 0.05f || std::fabs(expr[10]) > 0.05f))) {
            p.waistRadSc[0] = chBellyW;
            p.waistRadSc[1] = chBellyY;
            p.waistDeltaC[1] = chDeltaY;
        }
    }
    // Chest
    if (sampleBone(ActorPoseSlot::MB_L_PEC, sc, dt)) {
        for (int c = 0; c < 3; ++c) { p.chestRadSc[c] = sc[c]; p.chestDeltaC[c] = dt[c]; }
    } else if (hasIn) {
        p.chestRadSc[0] = std::clamp(1.0f + 0.12f * expr[6] + 0.14f * expr[7], 0.72f, 1.75f);
        p.chestRadSc[1] = std::clamp(1.0f + 0.16f * expr[6] + 0.14f * expr[7], 0.72f, 1.75f);
    }
    // Female Breasts
    if (!actor.penis.isMale) {
        for (int s = 0; s < 2; ++s) {
            const auto id = (s == 0) ? ActorPoseSlot::MB_L_BREAST : ActorPoseSlot::MB_R_BREAST;
            const bool gotB = sampleBone(id, sc, dt);
            if (gotB) {
                for (int c = 0; c < 3; ++c) { p.breastRadSc[s][c] = sc[c]; p.breastDeltaC[s][c] = dt[c]; }
            }
            if (hasIn) {
                const float bSz = expr[0];
                const float szSc = (bSz >= 0.0f) ? (1.0f + 0.32f * bSz) : (1.0f + 0.24f * bSz);
                if (!gotB || (std::fabs(p.breastRadSc[s][1] - 1.0f) < 0.015f && std::fabs(bSz) > 0.05f)) {
                    for (int c = 0; c < 3; ++c) p.breastRadSc[s][c] = std::clamp(szSc, 0.50f, 2.20f);
                }
                // Shape-only sub-channels (always safe to apply as small deltas)
                p.breastRadSc[s][1] = std::clamp(p.breastRadSc[s][1] * (1.0f + 0.10f * expr[3]), 0.50f, 2.20f);
                p.breastRadSc[s][2] = std::clamp(p.breastRadSc[s][2] * (1.0f + 0.06f * expr[3]), 0.50f, 2.20f);
                const float outSgn = (s == 0) ? -1.0f : +1.0f;
                p.breastDeltaC[s][0] += outSgn * (0.016f * expr[2] - 0.012f * expr[4]);
                p.breastDeltaC[s][2] += 0.020f * expr[1];
            }
        }
    }
    // Limbs (cross-section girth = sqrt(sy * sz), never sx!)
    if (!sampleLimbGirth(ActorPoseSlot::MB_L_THIGH, p.thighRadSc[0]) && hasIn)
        p.thighRadSc[0] = std::clamp(1.0f + 0.20f * expr[20] + 0.13f * expr[21], 0.65f, 1.85f);
    if (!sampleLimbGirth(ActorPoseSlot::MB_R_THIGH, p.thighRadSc[1]))
        p.thighRadSc[1] = p.thighRadSc[0];
    if (!sampleLimbGirth(ActorPoseSlot::MB_L_CALF, p.calfRadSc[0]) && hasIn)
        p.calfRadSc[0] = std::clamp(1.0f + 0.18f * expr[22] + 0.12f * expr[23], 0.65f, 1.75f);
    if (!sampleLimbGirth(ActorPoseSlot::MB_R_CALF, p.calfRadSc[1]))
        p.calfRadSc[1] = p.calfRadSc[0];
    if (!sampleLimbGirth(ActorPoseSlot::MB_L_UARM, p.uArmRadSc[0]) && hasIn)
        p.uArmRadSc[0] = std::clamp(1.0f + 0.18f * expr[26] + 0.12f * expr[27] + 0.10f * expr[28] + 0.08f * expr[29], 0.65f, 1.85f);
    if (!sampleLimbGirth(ActorPoseSlot::MB_R_UARM, p.uArmRadSc[1]))
        p.uArmRadSc[1] = p.uArmRadSc[0];
    if (!sampleLimbGirth(ActorPoseSlot::MB_L_FARM, p.fArmRadSc[0]) && hasIn)
        p.fArmRadSc[0] = std::clamp(1.0f + 0.16f * expr[30] + 0.11f * expr[31], 0.65f, 1.75f);
    if (!sampleLimbGirth(ActorPoseSlot::MB_R_FARM, p.fArmRadSc[1]))
        p.fArmRadSc[1] = p.fArmRadSc[0];

    // VSU clothing surface thickness & stiffness (ClothSlot bits: 1=OuterUpper, 4=MidUpper, 5=MidLower, 8=UnderUpper, 9=UnderLower)
    if (wornMask != 0u) {
        if (wornMask & (1u << 1))      { p.clothThick[0] = 0.011f; p.clothFirm01[0] = 0.85f; p.clothThick[2] = 0.009f; p.clothFirm01[2] = 0.75f; }
        else if (wornMask & (1u << 4)) { p.clothThick[0] = 0.0045f; p.clothFirm01[0] = 0.45f; p.clothThick[2] = 0.004f; p.clothFirm01[2] = 0.40f; }
        else if (wornMask & (1u << 8)) { p.clothThick[0] = 0.002f; p.clothFirm01[0] = 0.25f; p.clothThick[2] = 0.0025f; p.clothFirm01[2] = 0.35f; }
        if (wornMask & (1u << 5))      { p.clothThick[1] = 0.006f; p.clothFirm01[1] = 0.75f; }
        else if (wornMask & (1u << 9)) { p.clothThick[1] = 0.002f; p.clothFirm01[1] = 0.20f; }
    }

    // Soft-tissue fatness softness factor
    if (hasIn) {
        const float fat = std::max({0.0f, expr[0], expr[8], expr[15], expr[18], expr[20]});
        p.fatSoftness = std::clamp(1.0f + 0.28f * fat, 0.75f, 1.55f);
    }

    LiveMorphSnapshot& ms = g_liveMorphCache[actorIdx];
    const uint32_t s = ms.seq.load(std::memory_order_relaxed);
    ms.seq.store((s + 1u) | 1u, std::memory_order_release);
    ms.skelObj = skelObj;
    ms.p       = p;
    const float uPenisLen   = effectivePenisLengthScale(actorIdx);
    const float uPenisGirth = effectivePenisGirthScale(actorIdx);
    ms.extPenisLenMult = (g_extPenisScale[actorIdx].captured && g_extPenisScale[actorIdx].skelObj == skelObj
                              ? g_extPenisScale[actorIdx].lenMult : 1.0f) * uPenisLen;
    if (g_extPenisScale[actorIdx].captured && g_extPenisScale[actorIdx].skelObj == skelObj) {
        std::memcpy(ms.extPenisGirth, g_extPenisScale[actorIdx].girth, sizeof(ms.extPenisGirth));
    } else {
        ms.extPenisGirth[0] = ms.extPenisGirth[1] = ms.extPenisGirth[2] = 1.0f;
    }
    ms.extPenisGirth[1] *= uPenisGirth;
    ms.extPenisGirth[2] *= uPenisGirth;
    ms.seq.store((s + 2u) & ~1u, std::memory_order_release);
}

// Direct bone-level Breast Lift / Perkiness + Gap- & Shaft-Radius-Aware Boobjob Inward Cleavage Squeeze
// applied to SEC_L/R_Full_Breast. Runs after lockSoftTissueBones and before guardedSkelUpdate/bodyPhysics.
inline void applyBreastLift(const ActorPoseSlot& actor, int actorIdx, uintptr_t buf, int n) {
    if (actor.penis.isMale || actorIdx < 0 || actorIdx >= kMaxActors) return;
    const float lift    = g_actorBreastLift[actorIdx].load(std::memory_order_acquire);
    const float squeeze = std::clamp(g_actorBoobjobSqueeze[actorIdx].load(std::memory_order_acquire), 0.0f, 1.0f);
    const bool  hasLift = std::isfinite(lift) && std::fabs(lift) >= 0.001f;
    if (!hasLift && squeeze < 0.01f) return;

    sdf::MorphParams mp{};
    readLiveMorphParams(actorIdx, actor.skelObj, mp);
    const auto& br = actor.contactRig.bodySdf;
    const float rxL = br.breastRad[0] * mp.breastRadSc[0][0];
    const float rxR = br.breastRad[0] * mp.breastRadSc[1][0];
    const float gapSpan = std::fabs(br.breastRelSp2[0][0] + mp.breastDeltaC[0][0]) +
                          std::fabs(br.breastRelSp2[1][0] + mp.breastDeltaC[1][0]);
    const float gapClear = std::max(0.0f, gapSpan - (rxL + rxR) - 1.6f * mp.rShaftEff);
    const float sqDx = std::clamp(0.45f * gapClear + 0.006f * (0.5f * (rxL + rxR) / 0.058f),
                                  0.003f, 0.026f) * squeeze;

    const float effLift = (hasLift ? lift : 0.0f) + 0.35f * squeeze;
    const float dxUp  = 0.025f * effLift;                   // up to +5.0 cm at +200%
    const float dyOut = 0.005f * std::max(0.0f, effLift) + 0.008f * squeeze;
    const float rz    = -0.22f * effLift;                   // up to ~25 deg upward pitch at +200%
    const float half  = 0.5f * rz;
    const float qLift[4] = {0.0f, 0.0f, std::sin(half), std::cos(half)};

    const int breastNodes[2] = {kPhysBreastL, kPhysBreastR};
    for (int bi = 0; bi < 2; ++bi) {
        const BodyPhysNodeRig& rig = actor.bodyPhys.nodes[breastNodes[bi]];
        if (!rig.active || rig.slot < 0 || rig.slot >= n) continue;
        float* dst = reinterpret_cast<float*>(buf + static_cast<size_t>(rig.slot) * 48);
        if (!std::isfinite(dst[0] + dst[1] + dst[2] + dst[3] + dst[4] + dst[5] + dst[6])) continue;
        float qBase[4] = {dst[0], dst[1], dst[2], dst[3]};
        qmath::normalize(qBase);
        float qOut[4];
        math::qmul(qBase, qLift, qOut);
        if (squeeze > 0.01f) {
            const float inSgn = (bi == 0) ? +1.0f : -1.0f;
            const float ry = inSgn * 0.14f * squeeze;
            const float qSq[4] = {std::sin(0.5f * ry), 0.0f, 0.0f, std::cos(0.5f * ry)};
            float qComb[4];
            math::qmul(qOut, qSq, qComb);
            std::memcpy(qOut, qComb, 16);
            dst[6] += -inSgn * sqDx;
        }
        qmath::normalize(qOut);
        dst[0] = qOut[0]; dst[1] = qOut[1]; dst[2] = qOut[2]; dst[3] = qOut[3];
        dst[4] += dxUp;
        dst[5] += dyOut;
    }
}

inline std::atomic<int> g_forearmTwistMaxDeg{0};   // largest twist moved off a forearm since the last log line
inline std::atomic<uint32_t> g_forearmTwistApplied{0};

// Twist part of a bone's rotation away from its bind, about `axis` (parent-of-bone frame if parentFrame, else the
// bone's own frame). Shortest arc (w >= 0). false = undefined (pure 180 deg swing) or negligible.
inline bool twistAbout(const float defQ[4], const float q[4], const float axis[3], bool parentFrame, float out[4]) {
    float inv[4], rel[4];
    math::qconj(defQ, inv);
    if (parentFrame) math::qmul(q, inv, rel); else math::qmul(inv, q, rel);
    const float p = rel[0] * axis[0] + rel[1] * axis[1] + rel[2] * axis[2];
    out[0] = p * axis[0]; out[1] = p * axis[1]; out[2] = p * axis[2]; out[3] = rel[3];
    const float l = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    if (!(l > 1e-4f)) return false;
    for (int k = 0; k < 4; ++k) out[k] /= (out[3] < 0.0f ? -l : l);
    return out[3] < 0.99999f;
}

// V7.9: Aligns SKEL_*_UpperArm roll around uAxis so bent SKEL_*_Forearm aligns toward GTA's true
// helper-rule Z hinge normal (bendZ = qrot(bF.defRot, +Z)) while preserving elbow & hand world positions.
// Uses a 2D-Lipschitz C1 bound (max |dphi/dbend| <= 0.77, max |dphi/dtheta| <= 1.00) with zero correction
// below 25 deg elbow bend so straight/slightly-bent arms never oscillate or amplify IK motion.
inline void enforceElbowHingePlane(const ActorPoseSlot& actor, uintptr_t buf, int n) {
    for (int side = 0; side < 2; ++side) {
        const ActorPoseSlot::TwistRig& tr = actor.twist[side];
        if (tr.uArmSlot < 0 || tr.fArmSlot < 0 || tr.uArmSlot >= n || tr.fArmSlot >= n) continue;
        float* u = reinterpret_cast<float*>(buf + static_cast<size_t>(tr.uArmSlot) * 48);
        float* f = reinterpret_cast<float*>(buf + static_cast<size_t>(tr.fArmSlot) * 48);
        if (!std::isfinite(u[0] + u[1] + u[2] + u[3] + f[0] + f[1] + f[2] + f[3])) continue;

        const float hPar = math::vdot(tr.bendZ, tr.uAxis);
        float eZ[3] = {
            tr.bendZ[0] - hPar * tr.uAxis[0],
            tr.bendZ[1] - hPar * tr.uAxis[1],
            tr.bendZ[2] - hPar * tr.uAxis[2],
        };
        const float hPerp = math::vlen(eZ);
        if (hPerp < 0.25f) continue;
        const float invHp = 1.0f / hPerp;
        eZ[0] *= invHp; eZ[1] *= invHp; eZ[2] *= invHp;
        float eY[3];
        math::vcross(eZ, tr.uAxis, eY);
        if (!math::vnorm(eY)) continue;

        float v[3];
        math::qrot(f, tr.axis, v);
        const float vPar  = math::vdot(v, tr.uAxis);
        const float py    = math::vdot(v, eY);
        const float pz    = math::vdot(v, eZ);
        const float rPerp = std::hypot(py, pz);
        const float bendAng = std::atan2(rPerp, vPar);
        if (bendAng <= 0.436332f) continue;  // completely off below 25 deg elbow bend

        const float bEx    = bendAng - 0.436332f;
        const float bSoft  = (bEx * bEx) / std::sqrt(bEx * bEx + 0.08f * 0.08f);
        const float phiMax = 0.56f * std::tanh((0.72f * bSoft) / 0.56f);  // caps at 32.1 deg, slope <= 0.72
        if (phiMax < 1e-4f) continue;

        const float thetaCur = std::atan2(pz, py);
        const float pzTgt    = (tr.axis[2] - vPar * hPar) * invHp;
        const float thetaTgt = std::asin(std::clamp(pzTgt / std::max(rPerp, 0.20f), -0.5f, +0.5f));
        const float dTh      = thetaCur - thetaTgt;
        const float phiRaw   = std::atan2(std::sin(dTh), std::cos(dTh));
        constexpr float kPi  = 3.14159265358979323846f;
        const float wFlex    = math::smoothstep(kPi, 1.74532925f, std::fabs(phiRaw));
        const float phi      = (phiMax * std::tanh(phiRaw / phiMax)) * wFlex;
        if (std::fabs(phi) > 1e-4f) {
            float qRoll[4], qRollInv[4], uNew[4], fNew[4];
            qmath::fromAxisAngle(tr.uAxis, phi, qRoll);
            qmath::normalize(qRoll);
            math::qconj(qRoll, qRollInv);
            math::qmul(u, qRoll, uNew);
            math::qmul(qRollInv, f, fNew);
            qmath::normalize(uNew);
            qmath::normalize(fNew);
            std::memcpy(u, uNew, 16);
            std::memcpy(f, fNew, 16);
        }
    }
}

// Step 1 of forearm twist: moves pronation twist out of SKEL_*_Forearm into SKEL_*_Hand (leaving hand world
// rotation unchanged). Runs BEFORE lockSoftTissueBones so female learned helper rules read the post-split hand/forearm.
inline void splitForearmHandTwist(const ActorPoseSlot& actor, uintptr_t buf, int n) {
    for (int side = 0; side < 2; ++side) {
        const ActorPoseSlot::TwistRig& tr = actor.twist[side];
        if (tr.fArmSlot < 0 || tr.handSlot < 0 || tr.fArmSlot >= n || tr.handSlot >= n) continue;
        float* f = reinterpret_cast<float*>(buf + static_cast<size_t>(tr.fArmSlot) * 48);
        float* h = reinterpret_cast<float*>(buf + static_cast<size_t>(tr.handSlot) * 48);
        if (!std::isfinite(f[0] + f[1] + f[2] + f[3] + h[0] + h[1] + h[2] + h[3])) continue;

        float tw[4];
        if (twistAbout(tr.fArmDefQ, f, tr.axis, false, tw)) {
            float twInv[4], fNew[4], hNew[4];
            math::qconj(tw, twInv);
            math::qmul(f, twInv, fNew);
            math::qmul(tw, h, hNew);
            qmath::normalize(fNew);
            qmath::normalize(hNew);
            std::memcpy(f, fNew, 16);
            std::memcpy(h, hNew, 16);
        }
    }
}

// Step 2 of forearm twist: spreads hand-vs-forearm pronation across RB_*_Wrist01..03 / MH_*_Wrist.
// Runs AFTER lockSoftTissueBones so locked male helper bones (and non-rule female MH_*_Wrist bones) are
// never overwritten back to bind pose, while preserving female learned wrist helper rules!
inline void applyForearmRollBones(const ActorPoseSlot& actor, uintptr_t buf, int n) {
    for (int side = 0; side < 2; ++side) {
        const ActorPoseSlot::TwistRig& tr = actor.twist[side];
        if (tr.fArmSlot < 0 || tr.handSlot < 0 || tr.fArmSlot >= n || tr.handSlot >= n) continue;
        const float* hNew = reinterpret_cast<const float*>(buf + static_cast<size_t>(tr.handSlot) * 48);
        if (!std::isfinite(hNew[0] + hNew[1] + hNew[2] + hNew[3])) continue;

        float hTw[4];
        if (!twistAbout(tr.handDefQ, hNew, tr.axis, true, hTw)) continue;
        const float deg = 2.0f * std::acos(std::clamp(hTw[3], -1.0f, 1.0f)) * 57.29578f;
        const float id[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        for (int k = 0; k < tr.rollCount; ++k) {
            if (!actor.penis.isMale && tr.rollHasFemaleRule[k] != 0) continue;
            const int16_t slot = tr.rollSlot[k];
            if (slot < 0 || slot >= n) continue;
            float part[4], q[4], t[3];
            qmath::slerp(id, hTw, tr.rollFrac[k], part);
            math::qmul(part, tr.rollDefQ[k], q);
            qmath::normalize(q);
            math::qrot(part, tr.rollDefT[k], t);
            float* r = reinterpret_cast<float*>(buf + static_cast<size_t>(slot) * 48);
            std::memcpy(r, q, 16);
            std::memcpy(r + 4, t, 12);
        }

        g_forearmTwistApplied.fetch_add(1u, std::memory_order_relaxed);
        const int di = static_cast<int>(deg);
        int cur = g_forearmTwistMaxDeg.load(std::memory_order_relaxed);
        while (di > cur && !g_forearmTwistMaxDeg.compare_exchange_weak(cur, di)) {}
    }
}

// Applies the zero-intercept pose delta of learned rule `ri` on top of this ped's morphed rest pose (restQ, restT).
inline bool applyHelperRule(int ri, const float drvLog[][3], const bool drvOk[], const float restQ[4],
                            const float restT[3], float* dst) {
    float dQ[4], dT[3];
    if (!evalHelperRuleDelta(ri, drvLog, drvOk, dQ, dT)) return false;
    float q[4];
    math::qmul(restQ, dQ, q);
    qmath::normalize(q);
    dst[0] = q[0]; dst[1] = q[1]; dst[2] = q[2]; dst[3] = q[3];
    dst[4] = restT[0] + dT[0]; dst[5] = restT[1] + dT[1]; dst[6] = restT[2] + dT[2];
    return true;
}

// Stabilize soft-tissue & garment-morph bones without breaking Kerosene morphs or clothing fit:
//   - SEC_*/BM_*/MH_*/RB_*: lock rot+trans to bind pose + EMA damp scale (tau=0.40s)
//   - GM_* (garment fit): EMA damp runtime rot+trans+scale (tau=0.40s) preserving mean sleeve/fit offsets!
// Bone probe (debug): moves a chosen set of the player's bones 6 cm along their local Z after our pose,
// so the user can see which bones a mesh (pubic hair, head hair) is skinned to.
struct BoneProbe {
    std::atomic<uintptr_t> skelObj{0};
    std::atomic<int>       count{0};
    int16_t                slot[96] = {};
};
inline BoneProbe g_boneProbe;

inline void applyBoneProbe(uintptr_t skelObj, uintptr_t buf, int n) {
    if (g_boneProbe.skelObj.load(std::memory_order_acquire) != skelObj || skelObj == 0) return;
    const int c = std::min(g_boneProbe.count.load(std::memory_order_acquire), 96);
    for (int i = 0; i < c; ++i) {
        const int sl = g_boneProbe.slot[i];
        if (sl < 0 || sl >= n) continue;
        float* t = reinterpret_cast<float*>(buf + static_cast<size_t>(sl) * 48);
        t[6] += 0.06f;
    }
}

inline void lockSoftTissueBones(const ActorPoseSlot& actor,
                                int actorIdx,
                                uintptr_t skelObj,
                                uintptr_t buf,
                                int n,
                                double nowSec,
                                uintptr_t frame = 0,
                                uintptr_t map = 0,
                                bool syncFrame = false,
                                ActorFrameSync* fs = nullptr) {
    const int count = std::min<int>(actor.softBoneCount, ActorPoseSlot::kMaxSoftBones);
    if (count <= 0) return;

    SoftScaleDamper* dm = (actorIdx >= 0 && actorIdx < kMaxActors) ? &g_softScaleDamper[actorIdx] : nullptr;
    bool  fresh          = true;
    bool  sameFrame      = false;
    float dt             = 0.0f;
    float alpha          = 0.0f;
    bool  recaptureMorph = false;
    bool  recaptureBelly = false;
    if (dm) {
        const uintptr_t prevSkel = dm->skelObj.load(std::memory_order_acquire);
        const double dtRaw = (dm->init && dm->lastSec > 0.0) ? (nowSec - dm->lastSec) : 0.0;
        fresh     = (!dm->init || prevSkel != skelObj || dtRaw < 0.0 || dtRaw > 0.25);
        sameFrame = (!fresh && dtRaw < 0.002);
        dt        = sameFrame ? 0.0f : static_cast<float>(std::min(dtRaw, 0.05));
        alpha     = sameFrame ? 0.0f : (1.0f - std::exp(-dt / 0.40f));
        if (fresh) {
            std::memset(dm->hasMorphBase, 0, sizeof(dm->hasMorphBase));
        }
        const uint64_t nowTick = GetTickCount64();
        recaptureMorph = (nowTick < dm->morphRecaptureUntilMs.load(std::memory_order_acquire));
        recaptureBelly = (nowTick < dm->bellyRecaptureUntilMs.load(std::memory_order_acquire));
    }

    // Driver log vectors for the learned helper rules, from the final scene pose in the buffer.
    float drvLog[helper_rules::kHelperDriverCount][3];
    bool  drvOk[helper_rules::kHelperDriverCount];
    for (int d = 0; d < helper_rules::kHelperDriverCount; ++d) {
        const int16_t ds = actor.helperDrvSlot[d];
        drvOk[d] = ds >= 0 && ds < n &&
                   relLog(actor.helperDrvDefQ[d], reinterpret_cast<const float*>(buf + static_cast<size_t>(ds) * 48), drvLog[d]);
    }

    // Strand hair (pubic, head), lashes and cloth read a copied pose frame, not this buffer: write the
    // helper pose there too, or the hair keeps the game's helper pose while the skin takes ours.
    const bool toFrame = syncFrame && fs;
    uint32_t fsSeq = 0;
    if (toFrame) {
        fsSeq = fs->seq.load(std::memory_order_relaxed);
        fs->seq.store((fsSeq + 1u) | 1u, std::memory_order_release);
    }

    for (int k = 0; k < count; ++k) {
        const int16_t slot = actor.softBoneSlot[k];
        if (slot < 0 || slot >= n) continue;
        float* dst = reinterpret_cast<float*>(buf + static_cast<size_t>(slot) * 48);
        struct FrameOut {
            bool on; uintptr_t frame, map; int idx, total; ActorFrameSync* fs; const float* d;
            ~FrameOut() {
                if (!on || idx < 0 || !std::isfinite(d[0] + d[1] + d[2] + d[3] + d[4] + d[5] + d[6])) return;
                int wq = 0, wt = 0;
                uint16_t sq = 0, st = 0;
                guardedWriteFrameBone(frame, map, idx, total, 0, d, d + 4, &wq, &wt, &sq, &st);
                if (wq) fs->pushOverride(sq, true, d);
                if (wt) fs->pushOverride(st, false, d + 4);
                if (wq || wt) g_helperFrameWrites.fetch_add(1u, std::memory_order_relaxed);
            }
        } frameOut{toFrame, frame, map, actor.softBoneIdx[k], actor.totalBones, fs, dst};

        // Rules were learned on a female body (Lucia): keep male helper bones at their own captured morphed rest pose.
        const int rule = actor.penis.isMale ? -1 : actor.softBoneRule[k];
        const bool doRecap = recaptureMorph || (recaptureBelly && actor.softBoneIsBelly[k] != 0);
        if (actor.softBoneIsGarment[k]) {
            // Garment-fit bones (GM_*): EMA-damp live runtime rot+trans so clothing fit tracks undress/redress,
            // then layer ONLY the zero-intercept pose delta on top (never stamping Lucia's static garment offsets).
            if (dm && std::isfinite(dst[0] + dst[1] + dst[2] + dst[3] + dst[4] + dst[5] + dst[6])) {
                if (fresh) {
                    dm->qFilt[k][0] = dst[0]; dm->qFilt[k][1] = dst[1];
                    dm->qFilt[k][2] = dst[2]; dm->qFilt[k][3] = dst[3];
                    qmath::normalize(dm->qFilt[k]);
                    dm->tFilt[k][0] = dst[4]; dm->tFilt[k][1] = dst[5]; dm->tFilt[k][2] = dst[6];
                } else if (!sameFrame) {
                    float rq[4] = {dst[0], dst[1], dst[2], dst[3]};
                    const float dot = dm->qFilt[k][0] * rq[0] + dm->qFilt[k][1] * rq[1] +
                                      dm->qFilt[k][2] * rq[2] + dm->qFilt[k][3] * rq[3];
                    if (dot < 0.0f) {
                        rq[0] = -rq[0]; rq[1] = -rq[1]; rq[2] = -rq[2]; rq[3] = -rq[3];
                    }
                    dm->qFilt[k][0] += alpha * (rq[0] - dm->qFilt[k][0]);
                    dm->qFilt[k][1] += alpha * (rq[1] - dm->qFilt[k][1]);
                    dm->qFilt[k][2] += alpha * (rq[2] - dm->qFilt[k][2]);
                    dm->qFilt[k][3] += alpha * (rq[3] - dm->qFilt[k][3]);
                    qmath::normalize(dm->qFilt[k]);
                    dm->tFilt[k][0] += alpha * (dst[4] - dm->tFilt[k][0]);
                    dm->tFilt[k][1] += alpha * (dst[5] - dm->tFilt[k][1]);
                    dm->tFilt[k][2] += alpha * (dst[6] - dm->tFilt[k][2]);
                }
                if (rule >= 0 && rule < helper_rules::kHelperRuleCount &&
                    applyHelperRule(rule, drvLog, drvOk, dm->qFilt[k], dm->tFilt[k], dst)) {
                    g_helperRuleApplied.fetch_add(1u, std::memory_order_relaxed);
                } else {
                    dst[0] = dm->qFilt[k][0]; dst[1] = dm->qFilt[k][1];
                    dst[2] = dm->qFilt[k][2]; dst[3] = dm->qFilt[k][3];
                    dst[4] = dm->tFilt[k][0]; dst[5] = dm->tFilt[k][1]; dst[6] = dm->tFilt[k][2];
                }
            }
        } else {
            // When user edits CrExpressions body morphs mid-scene (e.g. breast_height, breast_spacing,
            // breast_round, cleavage, hip_height), recapture the game's live morphed local rot+trans
            // from dst[0..6] so those morphs take effect immediately instead of being overwritten by
            // the pre-edit snapshot in actor.softBoneDefQ/T.
            if (doRecap && dm &&
                std::isfinite(dst[0] + dst[1] + dst[2] + dst[3] + dst[4] + dst[5] + dst[6])) {
                const float qLenSq = dst[0] * dst[0] + dst[1] * dst[1] + dst[2] * dst[2] + dst[3] * dst[3];
                if (qLenSq > 0.25f && qLenSq < 4.0f) {
                    float liveQ[4] = {dst[0], dst[1], dst[2], dst[3]};
                    qmath::normalize(liveQ);
                    float liveT[3] = {dst[4], dst[5], dst[6]};
                    float dQ[4], dT[3];
                    float candQ[4], candT[3];
                    if (rule >= 0 && rule < helper_rules::kHelperRuleCount &&
                        evalHelperRuleDelta(rule, drvLog, drvOk, dQ, dT, /*countClamp=*/false)) {
                        float dQInv[4];
                        math::qconj(dQ, dQInv);
                        math::qmul(liveQ, dQInv, candQ);
                        qmath::normalize(candQ);
                        candT[0] = liveT[0] - dT[0];
                        candT[1] = liveT[1] - dT[1];
                        candT[2] = liveT[2] - dT[2];
                    } else {
                        std::memcpy(candQ, liveQ, 16);
                        std::memcpy(candT, liveT, 12);
                    }
                    // V10.2: Smooth anti-pop blend on subsequent recaptures so transient breathing/morph deltas
                    // never snap breasts or helper bones in a single frame.
                    if (!dm->hasMorphBase[k] || fresh) {
                        std::memcpy(dm->qFilt[k], candQ, 16);
                        std::memcpy(dm->tFilt[k], candT, 12);
                        dm->hasMorphBase[k] = 1;
                    } else if (!sameFrame) {
                        const float recA = 1.0f - std::exp(-dt / 0.075f);
                        const float qDot = dm->qFilt[k][0] * candQ[0] + dm->qFilt[k][1] * candQ[1] +
                                           dm->qFilt[k][2] * candQ[2] + dm->qFilt[k][3] * candQ[3];
                        if (qDot < 0.0f) {
                            candQ[0] = -candQ[0]; candQ[1] = -candQ[1]; candQ[2] = -candQ[2]; candQ[3] = -candQ[3];
                        }
                        for (int c = 0; c < 4; ++c) dm->qFilt[k][c] += recA * (candQ[c] - dm->qFilt[k][c]);
                        qmath::normalize(dm->qFilt[k]);
                        for (int c = 0; c < 3; ++c) dm->tFilt[k][c] += recA * (candT[c] - dm->tFilt[k][c]);
                    }
                }
            }
            const float* baseQ = (dm && dm->hasMorphBase[k]) ? dm->qFilt[k] : actor.softBoneDefQ[k];
            const float* baseT = (dm && dm->hasMorphBase[k]) ? dm->tFilt[k] : actor.softBoneDefT[k];
            if (rule >= 0 && rule < helper_rules::kHelperRuleCount &&
                applyHelperRule(rule, drvLog, drvOk, baseQ, baseT, dst)) {
                g_helperRuleApplied.fetch_add(1u, std::memory_order_relaxed);
            } else {
                dst[0] = baseQ[0];
                dst[1] = baseQ[1];
                dst[2] = baseQ[2];
                dst[3] = baseQ[3];
                dst[4] = baseT[0];
                dst[5] = baseT[1];
                dst[6] = baseT[2];
            }
        }

        if (dm && std::isfinite(dst[8] + dst[9] + dst[10])) {
            const float sx = std::clamp(dst[8],  0.15f, 4.0f);
            const float sy = std::clamp(dst[9],  0.15f, 4.0f);
            const float sz = std::clamp(dst[10], 0.15f, 4.0f);
            if (fresh) {
                dm->sFilt[k][0] = sx;
                dm->sFilt[k][1] = sy;
                dm->sFilt[k][2] = sz;
            } else if (!sameFrame) {
                const float scA = doRecap ? (1.0f - std::exp(-dt / 0.075f)) : alpha;
                dm->sFilt[k][0] += scA * (sx - dm->sFilt[k][0]);
                dm->sFilt[k][1] += scA * (sy - dm->sFilt[k][1]);
                dm->sFilt[k][2] += scA * (sz - dm->sFilt[k][2]);
            }
            dst[8]  = dm->sFilt[k][0];
            dst[9]  = dm->sFilt[k][1];
            dst[10] = dm->sFilt[k][2];
        }
    }

    if (toFrame) fs->seq.store((fsSeq + 2u) & ~1u, std::memory_order_release);

    if (dm) {
        if (fresh) {
            dm->skelObj.store(skelObj, std::memory_order_release);
            dm->init = true;
        }
        if (!sameFrame) {
            dm->lastSec = nowSec;
        }
    }
}
inline std::atomic<uint32_t> g_copyJobTotal{0};
inline std::atomic<uint32_t> g_copyJobSynced{0};
inline std::atomic<uint32_t> g_copyJobSkippedIn{0};
inline std::atomic<uint32_t> g_copyJobMapped{0};
inline std::atomic<uint32_t> g_copyJobMappedHits{0};
inline std::atomic<uint32_t> g_otherSkelSameFrame{0};
inline std::atomic<uint32_t> g_frameAuthoredLast{0};
inline std::atomic<uint32_t> g_frameMappedLast{0};
inline std::atomic<uint32_t> g_jobFaults{0};

// One-shot bone authorship snapshot for Actor 1 (captured lock-free on pose thread, logged on script thread)
struct FrameAuthDiag {
    std::atomic<int> ready{0};   // 0=empty, 1=writing, 2=ready, 3=logged
    int rootTAuth = -1, rootQAuth = -1;
    int spRootTAuth = -1, spRootQAuth = -1;
    int pelvTAuth = -1, pelvQAuth = -1;
    int sp0QAuth = -1, sp1QAuth = -1, sp6QAuth = -1, headQAuth = -1;
    int unauthCount = 0;
    int16_t unauthBoneIdx[16] = {};
    uint8_t unauthSlot[16]    = {};
    // First 16 CopyJob events for Actor 1: tag ('I'=in, 'O'=out, 'S'=stored, 'M'=mapped, 'X'=other), lim
    std::atomic<int> evCount{0};
    char     evKind[16] = {};
    uint32_t evLim[16]  = {};
    // One-shot M:1584 pair table snapshot for Actor 1
    std::atomic<int> m1584Captured{0};
    int      m1584FromWf = 0;
    int      m1584ToWf   = 0;
    MappedCopyDiag m1584{};
};
inline FrameAuthDiag g_authDiag;

inline void clearSoftTissueContactAll();

inline void clearFrameSyncAll() {
    for (int i = 0; i < kMaxActors; ++i) {
        const uint32_t s      = g_frameSync[i].seq.load(std::memory_order_relaxed);
        const uint32_t oddSeq = (s & 1u) ? s : (s + 1u);
        g_frameSync[i].seq.store(oddSeq, std::memory_order_release);
        g_frameSync[i].skelObj.store(0, std::memory_order_release);
        g_frameSync[i].owner.store(0, std::memory_order_release);
        g_frameSync[i].map.store(0, std::memory_order_release);
        g_frameSync[i].storedState.store(0, std::memory_order_release);
        g_frameSync[i].workFrameNext.store(0, std::memory_order_release);
        g_frameSync[i].boneCount = 0;
        g_frameSync[i].clearOverrides();
        g_frameSync[i].seq.store(oddSeq + 1u, std::memory_order_release);
    }
    g_authDiag.ready.store(0, std::memory_order_release);
    g_authDiag.evCount.store(0, std::memory_order_release);
    g_authDiag.m1584Captured.store(0, std::memory_order_release);
    resetSoftDamperAll();
    clearSoftTissueContactAll();
}

// ============================================================================
//  Deterministic 2-Pass Softmax 2-Actor Contact IK (Zero-Heap, S_ent-Aware)
// ============================================================================
// Rotation-only Spine0-minus-Pelvis estimate in character space (Skyrim meters, unscaled): all a v1 clip has.
template <typename PoseT>
inline void guessSpine0Off(const PoseT& pose, float out[3]);

// Authored pelvis<->spine slide: stored (v2) Spine0 offset minus the rotation-only estimate (zero for v1 clips).
template <typename PoseT>
inline void calcSpine0Slide(const PoseT& pose, float out[3]) {
    out[0] = 0.0f; out[1] = 0.0f; out[2] = 0.0f;
    if (!pose.hasSpine0Off) return;
    float guess[3];
    guessSpine0Off(pose, guess);
    for (int k = 0; k < 3; ++k) out[k] = pose.spine0Off[k] - guess[k];
}

// Visible-body slide limit (Skyrim meters). 8 cm is ~p99 of all source clips (mean 2 cm): real motion passes
// untouched while the ~1% of clips with 8..17 cm outliers cannot overstretch the GTA waist skin.
static constexpr float kMaxSpine0Slide = 0.08f;

// Translation of SKEL_Spine_Root for the GTA body: character space, world-scale meters (same scale as rootPos).
template <typename PoseT>
inline bool calcGtaSpineShift(const ActorPoseSlot& a, const PoseT& pose, float out[3]) {
    calcSpine0Slide(pose, out);
    const float len = math::vlen(out);
    if (!std::isfinite(len) || len < 1e-6f) return false;
    const float k = a.sceneScale * a.actorScale * a.alignScale * std::min(1.0f, kMaxSpine0Slide / len);
    out[0] *= k; out[1] *= k; out[2] *= k;
    return true;
}

template <typename PoseT>
__declspec(noinline) inline void blendPrevClipPose(const ActorPoseSlot& actor, float elapsed, float alpha, PoseT& pose) {
    PoseT prevPose{};
    const float prevT = actor.prevClipTime + elapsed * std::max(0.05f, actor.prevSpeed);
    actor.prevClip->sampleInto(prevT, prevPose, actor.prevLooping);

    // Blend the slide, not the raw offset: a lerp of offsets collapses the waist when the pelvis turns ~180 deg
    const bool blendSpine0 = pose.hasSpine0Off || prevPose.hasSpine0Off;
    float slideCur[3], slidePrev[3];
    if (blendSpine0) {
        calcSpine0Slide(pose, slideCur);
        calcSpine0Slide(prevPose, slidePrev);
    }

    for (int k = 0; k < 3; ++k) {
        pose.rootPos[k] = prevPose.rootPos[k] + alpha * (pose.rootPos[k] - prevPose.rootPos[k]);
    }
    qmath::slerp(prevPose.rootRotDelta, pose.rootRotDelta, alpha, pose.rootRotDelta);
    for (uint32_t s = 0; s < PoseT::kSlotCount; ++s) {
        if (pose.hasSlot[s] && prevPose.hasSlot[s]) {
            qmath::slerp(prevPose.qDelta[s], pose.qDelta[s], alpha, pose.qDelta[s]);
        } else if (prevPose.hasSlot[s] && !pose.hasSlot[s]) {
            const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            qmath::slerp(prevPose.qDelta[s], idQ, alpha, pose.qDelta[s]);
            pose.hasSlot[s] = 1;
        }
    }
    if (blendSpine0) {
        guessSpine0Off(pose, pose.spine0Off);
        for (int k = 0; k < 3; ++k) pose.spine0Off[k] += slidePrev[k] + alpha * (slideCur[k] - slidePrev[k]);
        pose.hasSpine0Off = true;
    }
}

// Leans the whole sampled pose about the hip centre (rootPos). Every slot delta is a character-space rotation, so one
// left multiplication turns the complete body rigidly; contact and foot IK read the same tilted pose.
template <typename PoseT>
inline void applyActorTilt(const ActorPoseSlot& actor, PoseT& pose) {
    if (!actor.hasTilt) return;
    auto turn = [&](float q[4]) {
        float r[4];
        math::qmul(actor.tiltQ, q, r);
        qmath::normalize(r);
        std::memcpy(q, r, 16);
    };
    turn(pose.rootRotDelta);
    for (uint32_t s = 0; s < PoseT::kSlotCount; ++s) {
        if (pose.hasSlot[s]) turn(pose.qDelta[s]);
    }
    if (pose.hasSpine0Off) {
        float r[3];
        math::qrot(actor.tiltQ, pose.spine0Off, r);
        std::memcpy(pose.spine0Off, r, 12);
    }
}

template <typename PoseT>
inline void sampleActorPoseInto(const ActorPoseSlot& actor, double nowSec, PoseT& pose) {
    if (!actor.clip) return;
    const float curTime = evalActorClipTime(actor, nowSec);
    actor.clip->sampleInto(curTime, pose, actor.looping);

    // Optional smoothstep SLERP crossfade from previous clip during scene transitions (noinline keeps hot stack tiny)
    if (actor.prevClip && actor.fadeDurationSec > 1e-4f) {
        const float elapsed = static_cast<float>(nowSec - actor.fadeStartQpcSec);
        if (elapsed >= 0.0f && elapsed < actor.fadeDurationSec) {
            const float u = std::clamp(elapsed / actor.fadeDurationSec, 0.0f, 1.0f);
            const float alpha = u * u * (3.0f - 2.0f * u);
            blendPrevClipPose(actor, elapsed, alpha, pose);
        }
    }
    applyActorTilt(actor, pose);
}

inline void sampleActorPoseAt(const ActorPoseSlot& actor, double nowSec, SampledPose& pose) {
    sampleActorPoseInto(actor, nowSec, pose);
}

inline void sampleActorContactPoseAt(const ActorPoseSlot& actor, double nowSec, ContactPose& pose) {
    sampleActorPoseInto(actor, nowSec, pose);
}

// Canonical Skyrim rest bone offsets (meters) from OStim1PStandingM_0.hkx frame 0
static constexpr float kSkyRestOff[kContactJointCount][3] = {
    { 0.000000f,  0.000000f,  0.000000f}, // 0:  PELVIS (root)
    {-0.000045f, -0.074837f, +0.054192f}, // 1:  SPINE0 <- PELVIS (via qCom)
    {-0.000099f, -0.026777f, +0.122080f}, // 2:  SPINE1 <- SPINE0
    {-0.000146f, -0.012198f, +0.140387f}, // 3:  SPINE2 <- SPINE1
    {-0.000359f, +0.030540f, +0.313366f}, // 4:  NECK   <- SPINE2
    {-0.000199f, +0.026671f, +0.102187f}, // 5:  HEAD   <- NECK
    {-0.024400f, +0.110375f, +0.268554f}, // 6:  L_CLAVICLE <- SPINE2
    {-0.161111f, -0.108310f, -0.050631f}, // 7:  L_UPPERARM <- L_CLAVICLE
    {-0.066933f, -0.038404f, -0.316941f}, // 8:  L_FOREARM  <- L_UPPERARM
    {-0.051836f, +0.104524f, -0.197326f}, // 9:  L_HAND     <- L_FOREARM
    {+0.024979f, +0.110375f, +0.268554f}, // 10: R_CLAVICLE <- SPINE2
    {+0.161111f, -0.108310f, -0.050631f}, // 11: R_UPPERARM <- R_CLAVICLE
    {+0.066933f, -0.038404f, -0.316941f}, // 12: R_FOREARM  <- R_UPPERARM
    {+0.051836f, +0.104524f, -0.197326f}, // 13: R_HAND     <- R_FOREARM
    {-0.094500f, +0.000056f, +0.000392f}, // 14: L_THIGH    <- PELVIS
    {-0.024726f, +0.045234f, -0.505884f}, // 15: L_CALF     <- L_THIGH
    {-0.039613f, -0.076753f, -0.389828f}, // 16: L_FOOT     <- L_CALF
    {-0.009709f, +0.125146f, -0.086256f}, // 17: L_TOE0     <- L_FOOT
    {+0.094500f, +0.000056f, +0.000392f}, // 18: R_THIGH    <- PELVIS
    {+0.024726f, +0.045234f, -0.505884f}, // 19: R_CALF     <- R_THIGH
    {+0.039613f, -0.076753f, -0.389828f}, // 20: R_FOOT     <- R_CALF
    {+0.009709f, +0.125146f, -0.086256f}, // 21: R_TOE0     <- R_FOOT
    {-0.013988f, +0.017136f, -0.112784f}, // 22: L_PALM     <- L_HAND
    {+0.013988f, +0.017136f, -0.112784f}, // 23: R_PALM     <- R_HAND
    { 0.000000f,  0.000000f, +0.140000f}, // 24: HEAD_TOP   <- HEAD
};

// Exact Sims 4 rest bone offsets transformed into M_SKY_BIND frames so Pure-M_SKY_BIND qDeltas
// reconstruct Sims 4 world joint positions to <1mm (eliminates 21cm Skyrim bone-length hallucination in Contact IK).
static constexpr float kSims4RestOff[kContactJointCount][3] = {
    {+0.000000f, +0.000000f, +0.000000f}, //  0: PELVIS
    {+0.000000f, +0.000000f, +0.117020f}, //  1: SPINE0 <- PELVIS
    {+0.000000f, -0.038404f, +0.175088f}, //  2: SPINE1 <- SPINE0
    {+0.000000f, -0.012146f, +0.139793f}, //  3: SPINE2 <- SPINE1
    {+0.000000f, +0.015525f, +0.159295f}, //  4: NECK   <- SPINE2
    {+0.000000f, +0.018941f, +0.072569f}, //  5: HEAD   <- NECK
    {-0.020030f, +0.003584f, +0.075026f}, //  6: L_CLAVICLE <- SPINE2
    {-0.112425f, -0.075580f, -0.035331f}, //  7: L_UPPERARM <- L_CLAVICLE
    {-0.065866f, -0.037792f, -0.311889f}, //  8: L_FOREARM  <- L_UPPERARM
    {-0.064932f, +0.130930f, -0.247176f}, //  9: L_HAND     <- L_FOREARM
    {+0.020030f, +0.003584f, +0.075026f}, // 10: R_CLAVICLE <- SPINE2
    {+0.112425f, -0.075580f, -0.035331f}, // 11: R_UPPERARM <- R_CLAVICLE
    {+0.065866f, -0.037792f, -0.311889f}, // 12: R_FOREARM  <- R_UPPERARM
    {+0.064932f, +0.130930f, -0.247176f}, // 13: R_HAND     <- R_FOREARM
    {-0.066000f, +0.000000f, +0.000000f}, // 14: L_THIGH    <- PELVIS
    {-0.023534f, +0.043055f, -0.481506f}, // 15: L_CALF     <- L_THIGH
    {-0.041569f, -0.080544f, -0.409079f}, // 16: L_FOOT     <- L_CALF
    {-0.010172f, +0.131118f, -0.090372f}, // 17: L_TOE0     <- L_FOOT
    {+0.066000f, +0.000000f, +0.000000f}, // 18: R_THIGH    <- PELVIS
    {+0.023534f, +0.043055f, -0.481506f}, // 19: R_CALF     <- R_THIGH
    {+0.041569f, -0.080544f, -0.409079f}, // 20: R_FOOT     <- R_CALF
    {+0.010172f, +0.131118f, -0.090372f}, // 21: R_TOE0     <- R_FOOT
    {-0.013797f, +0.044289f, -0.113458f}, // 22: L_PALM     <- L_HAND
    {+0.013797f, +0.044289f, -0.113458f}, // 23: R_PALM     <- R_HAND
    {+0.000000f, +0.000000f, +0.140000f}, // 24: HEAD_TOP   <- HEAD
};

static constexpr int8_t kSkyParent[kContactJointCount] = {
    -1,  0,  1,  2,  3,  4,
     3,  6,  7,  8,
     3, 10, 11, 12,
     0, 14, 15, 16,
     0, 18, 19, 20,
     9, 13,  5,
};

template <typename PoseT>
inline void guessSpine0Off(const PoseT& pose, float out[3]) {
    const float* qPelv = (pose.hasSlot[SLOT_PELVIS] != 0) ? pose.qDelta[SLOT_PELVIS] : pose.rootRotDelta;
    if (pose.sourceRig == OANIM_RIG_SIMS4_WW) {
        math::qrot(qPelv, kSims4RestOff[1], out);
        return;
    }
    const float* qSp0  = (pose.hasSlot[SLOT_SPINE0] != 0) ? pose.qDelta[SLOT_SPINE0] : qPelv;
    float qCom[4];
    qmath::slerp(qPelv, qSp0, 0.5f, qCom);
    math::qrot(qCom, kSkyRestOff[1], out);
}

template <typename PoseT>
inline void reconstructSkyrimPose(const PoseT& pose,
                                  float actorScale,
                                  const float sceneOff[3],
                                  float sceneYawRad,
                                  float outSky[kContactJointCount][3],
                                  bool isMale = true,
                                  const float* yawPivotXY = nullptr) {
    const float sc = (actorScale > 0.25f) ? actorScale : 1.0f;
    const auto& restOff = (pose.sourceRig == OANIM_RIG_SIMS4_WW) ? kSims4RestOff : kSkyRestOff;
    // Skyrim female skeleton scales hand/palm bones by 0.852x relative to the male bind pose;
    // omitting this caused a systematic +3.33 cm forward wrist drift on female hands.
    const float palmSc = (pose.sourceRig == OANIM_RIG_SKYRIM && !isMale) ? (sc * 0.852f) : sc;

    outSky[0][0] = pose.rootPos[0] * sc;
    outSky[0][1] = pose.rootPos[1] * sc;
    outSky[0][2] = pose.rootPos[2] * sc;

    const float* qPelv = (pose.hasSlot[SLOT_PELVIS] != 0) ? pose.qDelta[SLOT_PELVIS] : pose.rootRotDelta;
    const float* qSp0  = (pose.hasSlot[SLOT_SPINE0] != 0) ? pose.qDelta[SLOT_SPINE0] : qPelv;
    float qCom[4];
    qmath::slerp(qPelv, qSp0, 0.5f, qCom);

    if (pose.hasSpine0Off) {
        for (int k = 0; k < 3; ++k) outSky[1][k] = outSky[0][k] + pose.spine0Off[k] * sc;
    } else {
        const float off[3] = {restOff[1][0] * sc, restOff[1][1] * sc, restOff[1][2] * sc};
        float rotOff[3];
        math::qrot(pose.sourceRig == OANIM_RIG_SIMS4_WW ? qPelv : qCom, off, rotOff);
        outSky[1][0] = outSky[0][0] + rotOff[0];
        outSky[1][1] = outSky[0][1] + rotOff[1];
        outSky[1][2] = outSky[0][2] + rotOff[2];
    }

    for (int s = 2; s < 22; ++s) {
        const int p = kSkyParent[s];
        const float* qP = (pose.hasSlot[p] != 0) ? pose.qDelta[p] : qPelv;
        const float off[3] = {restOff[s][0] * sc, restOff[s][1] * sc, restOff[s][2] * sc};
        float rotOff[3];
        math::qrot(qP, off, rotOff);
        outSky[s][0] = outSky[p][0] + rotOff[0];
        outSky[s][1] = outSky[p][1] + rotOff[1];
        outSky[s][2] = outSky[p][2] + rotOff[2];
    }

    // L_PALM (22), R_PALM (23), HEAD_TOP (24)
    {
        const float* qLH = (pose.hasSlot[SLOT_L_HAND] != 0) ? pose.qDelta[SLOT_L_HAND] : qPelv;
        const float offL[3] = {
            restOff[CJOINT_L_PALM][0] * palmSc,
            restOff[CJOINT_L_PALM][1] * palmSc,
            restOff[CJOINT_L_PALM][2] * palmSc,
        };
        float rotL[3];
        math::qrot(qLH, offL, rotL);
        outSky[CJOINT_L_PALM][0] = outSky[SLOT_L_HAND][0] + rotL[0];
        outSky[CJOINT_L_PALM][1] = outSky[SLOT_L_HAND][1] + rotL[1];
        outSky[CJOINT_L_PALM][2] = outSky[SLOT_L_HAND][2] + rotL[2];

        const float* qRH = (pose.hasSlot[SLOT_R_HAND] != 0) ? pose.qDelta[SLOT_R_HAND] : qPelv;
        const float offR[3] = {
            restOff[CJOINT_R_PALM][0] * palmSc,
            restOff[CJOINT_R_PALM][1] * palmSc,
            restOff[CJOINT_R_PALM][2] * palmSc,
        };
        float rotR[3];
        math::qrot(qRH, offR, rotR);
        outSky[CJOINT_R_PALM][0] = outSky[SLOT_R_HAND][0] + rotR[0];
        outSky[CJOINT_R_PALM][1] = outSky[SLOT_R_HAND][1] + rotR[1];
        outSky[CJOINT_R_PALM][2] = outSky[SLOT_R_HAND][2] + rotR[2];

        const float* qHd = (pose.hasSlot[SLOT_HEAD] != 0) ? pose.qDelta[SLOT_HEAD] : pose.rootRotDelta;
        const float offH[3] = {
            restOff[CJOINT_HEAD_TOP][0] * sc,
            restOff[CJOINT_HEAD_TOP][1] * sc,
            restOff[CJOINT_HEAD_TOP][2] * sc,
        };
        float rotH[3];
        math::qrot(qHd, offH, rotH);
        outSky[CJOINT_HEAD_TOP][0] = outSky[SLOT_HEAD][0] + rotH[0];
        outSky[CJOINT_HEAD_TOP][1] = outSky[SLOT_HEAD][1] + rotH[1];
        outSky[CJOINT_HEAD_TOP][2] = outSky[SLOT_HEAD][2] + rotH[2];
    }

    // Apply scene-local rotation (around clip-mean entityRoot XY when provided, matching applyActorTransform) & offset
    const float ox = sceneOff ? sceneOff[0] : 0.0f;
    const float oy = sceneOff ? sceneOff[1] : 0.0f;
    const float oz = sceneOff ? sceneOff[2] : 0.0f;
    if (std::fabs(sceneYawRad) > 1e-5f) {
        const float pivX = yawPivotXY ? yawPivotXY[0] : outSky[0][0];
        const float pivY = yawPivotXY ? yawPivotXY[1] : outSky[0][1];
        const float c = std::cos(sceneYawRad);
        const float s = std::sin(sceneYawRad);
        for (int j = 0; j < kContactJointCount; ++j) {
            const float rx = outSky[j][0] - pivX;
            const float ry = outSky[j][1] - pivY;
            outSky[j][0] = pivX + (c * rx - s * ry) + ox;
            outSky[j][1] = pivY + (s * rx + c * ry) + oy;
            outSky[j][2] += oz;
        }
    } else if (std::fabs(ox) > 1e-6f || std::fabs(oy) > 1e-6f || std::fabs(oz) > 1e-6f) {
        for (int j = 0; j < kContactJointCount; ++j) {
            outSky[j][0] += ox;
            outSky[j][1] += oy;
            outSky[j][2] += oz;
        }
    }
}

// Shared lumbar smoother & clavicle cone clamp used identically by evalGtaContactFK AND applyRetargetedBonesPass
// so Contact IK and Body IK see the exact same shoulder/spine positions as the live posed skeleton (0 cm FK drift!).
template <typename PoseT>
inline bool computeLumbarSpine1Eff(const PoseT& pose, float qSpine1Eff[4]) {
    if (!pose.hasSlot[SLOT_SPINE0] || !pose.hasSlot[SLOT_SPINE1] || !pose.hasSlot[SLOT_SPINE2]) return false;
    auto quatAngRad = [](const float a[4], const float b[4]) -> float {
        const float d = std::min(1.0f, std::fabs(a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3]));
        return 2.0f * std::acos(d);
    };
    const float ang01 = quatAngRad(pose.qDelta[SLOT_SPINE0], pose.qDelta[SLOT_SPINE1]);
    const float ang12 = quatAngRad(pose.qDelta[SLOT_SPINE1], pose.qDelta[SLOT_SPINE2]);
    if (ang01 > 0.38f && ang12 < 0.12f) {
        float qMid[4];
        qmath::slerp(pose.qDelta[SLOT_SPINE0], pose.qDelta[SLOT_SPINE2], 0.50f, qMid);
        const float excess = std::clamp((ang01 - 0.38f) / 0.25f, 0.0f, 1.0f);
        qmath::slerp(pose.qDelta[SLOT_SPINE1], qMid, 0.30f * excess, qSpine1Eff);
        return true;
    }
    return false;
}

template <typename PoseT>
inline void clampClavicleDelta(uint8_t slotA, uint8_t slotB, const PoseT& pose, float qDeltaChar[4]) {
    if (slotA != slotB || (slotA != SLOT_L_CLAVICLE && slotA != SLOT_R_CLAVICLE) || !pose.hasSlot[SLOT_SPINE2]) return;
    const float* qSp2 = pose.qDelta[SLOT_SPINE2];
    // For Sims 4 WW clips in pure M_SKY_BIND coordinates, neutral standing clavicles sit ~37 deg forward/up
    // from Skyrim's swept-back M_SKY_BIND clavicle; center the cone around the rig's neutral clavicle so
    // standing Sims 4 shoulders stay horizontal instead of getting clamped back by ~12 deg!
    float qRef[4];
    if (pose.sourceRig == OANIM_RIG_SIMS4_WW) {
        static constexpr float kS4NeutralL[4] = {-0.015f, +0.145f, -0.278f, +0.949f};
        static constexpr float kS4NeutralR[4] = {-0.015f, -0.145f, +0.278f, +0.949f};
        math::qmul(qSp2, (slotA == SLOT_L_CLAVICLE) ? kS4NeutralL : kS4NeutralR, qRef);
        qmath::normalize(qRef);
    } else {
        std::memcpy(qRef, qSp2, 16);
    }
    float qRefInv[4], qRel[4];
    math::qconj(qRef, qRefInv);
    math::qmul(qRefInv, qDeltaChar, qRel);
    if (qRel[3] < 0.0f) { qRel[0] = -qRel[0]; qRel[1] = -qRel[1]; qRel[2] = -qRel[2]; qRel[3] = -qRel[3]; }
    const float sn  = std::sqrt(qRel[0]*qRel[0] + qRel[1]*qRel[1] + qRel[2]*qRel[2]);
    const float ang = (sn > 1e-6f) ? (2.0f * std::atan2(sn, qRel[3])) : 0.0f;
    constexpr float kClavSoftRad = 0.35f;  // ~20 deg beyond rig neutral: completely untouched below this
    if (ang > kClavSoftRad) {
        const float clampedAng = kClavSoftRad + 0.14f * std::tanh((ang - kClavSoftRad) / 0.25f);
        const float ha   = 0.5f * clampedAng;
        const float sNew = std::sin(ha) / sn;
        float qRelC[4] = {qRel[0] * sNew, qRel[1] * sNew, qRel[2] * sNew, std::cos(ha)};
        math::qmul(qRef, qRelC, qDeltaChar);
        qmath::normalize(qDeltaChar);
    }
}

template <typename PoseT>
inline void evalGtaContactFK(const ActorPoseSlot& a,
                             const PoseT& pose,
                             float outGta[kContactJointCount][3],
                             float outShldr[2][3]   = nullptr,
                             float outElbow[2][3]   = nullptr,
                             float outWrist[2][3]   = nullptr,
                             float outUArmDir[2][3] = nullptr,
                             float outFArmDir[2][3] = nullptr) {
    const float S = (a.entityScale > 0.25f) ? a.entityScale : 1.0f;
    const ContactRigCache& rig = a.contactRig;

    float targetPelvChar[3];
    computeTargetPelvChar(a, pose.rootPos, pose.rootRotDelta, targetPelvChar);

    float nodeP[kContactNodeCount][3];
    float nodeQ[kContactNodeCount][4];

    // Node 0: SKEL_ROOT (placed at qBasis * targetPelvChar in GTA object-aligned world frame)
    math::qrot(a.qBasis, targetPelvChar, nodeP[0]);
    std::memcpy(nodeQ[0], rig.nodes[0].qEffBindObj, 16);

    const float* qPelvChar = (pose.hasSlot[SLOT_PELVIS] != 0) ? pose.qDelta[SLOT_PELVIS] : pose.rootRotDelta;

    // Same SKEL_Spine_Root translation as applyPoseToActor (pelvis & legs are siblings, so they stay put)
    float spShiftChar[3], spShiftObj[3] = {0.0f, 0.0f, 0.0f};
    if (a.spineRootSlot >= 0 && calcGtaSpineShift(a, pose, spShiftChar)) {
        math::qrot(a.qBasis, spShiftChar, spShiftObj);
    }

    float qSpine1Eff[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const bool useSpine1Eff = computeLumbarSpine1Eff(pose, qSpine1Eff);
    auto getSlotQ = [&](uint8_t slot) -> const float* {
        if (useSpine1Eff && slot == SLOT_SPINE1) return qSpine1Eff;
        return pose.qDelta[slot];
    };

    for (int k = 1; k < kContactNodeCount; ++k) {
        const ContactNode& cn = rig.nodes[k];
        const int par = (cn.parNode >= 0 && cn.parNode < k) ? cn.parNode : 0;

        if (!cn.validBone) {
            std::memcpy(nodeP[k], nodeP[par], 12);
            std::memcpy(nodeQ[k], nodeQ[par], 16);
            continue;
        }

        const float scaledDefT[3] = {cn.defT[0] * S, cn.defT[1] * S, cn.defT[2] * S};
        float rotT[3];
        math::qrot(nodeQ[par], scaledDefT, rotT);
        nodeP[k][0] = nodeP[par][0] + rotT[0];
        nodeP[k][1] = nodeP[par][1] + rotT[1];
        nodeP[k][2] = nodeP[par][2] + rotT[2];
        if (cn.isSpineRoot) {
            for (int c = 0; c < 3; ++c) nodeP[k][c] += spShiftObj[c];
        }

        float qDeltaChar[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        bool  applyRot      = false;

        if (cn.isSpineRoot || cn.isPelvis) {
            std::memcpy(qDeltaChar, qPelvChar, 16);
            applyRot = true;
        } else {
            const bool hasA = (cn.slotA < PoseT::kSlotCount) && (pose.hasSlot[cn.slotA] != 0);
            const bool hasB = (cn.slotB < PoseT::kSlotCount) && (pose.hasSlot[cn.slotB] != 0);
            if (cn.slotA == cn.slotB) {
                if (hasA) {
                    std::memcpy(qDeltaChar, getSlotQ(cn.slotA), 16);
                    applyRot = true;
                }
            } else {
                if (hasA && hasB) {
                    qmath::slerp(getSlotQ(cn.slotA), getSlotQ(cn.slotB), cn.blendT, qDeltaChar);
                    applyRot = true;
                } else if (hasA) {
                    std::memcpy(qDeltaChar, getSlotQ(cn.slotA), 16);
                    applyRot = true;
                } else if (hasB) {
                    std::memcpy(qDeltaChar, getSlotQ(cn.slotB), 16);
                    applyRot = true;
                }
            }
        }

        if (applyRot) {
            clampClavicleDelta(cn.slotA, cn.slotB, pose, qDeltaChar);
            // Full 1.00x Skyrim/Sims4 WW thoracic spine alignment (matches applyRetargetedBonesPass & buildGtaFrameSdf 0mm!)
            if ((pose.sourceRig == OANIM_RIG_SKYRIM || pose.sourceRig == OANIM_RIG_SIMS4_WW) && k >= 3 && k <= 9) {
                float qExt[4];
                math::qmul(qDeltaChar, a.qSpineExtraSkyChar, qExt);
                qmath::normalize(qExt);
                std::memcpy(qDeltaChar, qExt, 16);
            }
            float tmp[4], qDeltaGta[4];
            math::qmul(a.qBasis, qDeltaChar, tmp);
            math::qmul(tmp, a.qBasisInv, qDeltaGta);
            math::qmul(qDeltaGta, cn.qEffBindObj, nodeQ[k]);
            qmath::normalize(nodeQ[k]);
        } else {
            std::memcpy(nodeQ[k], cn.qEffBindObj, 16);
        }
    }

    auto toChar = [&](const float objP[3], float outC[3]) {
        math::qrot(a.qBasisInv, objP, outC);
    };

    // Map 30 GTA nodes onto the 25 canonical contact joints (in actor's local char space)
    float hipObj[3];
    if (rig.nodes[22].validBone && rig.nodes[26].validBone) {
        hipObj[0] = 0.5f * (nodeP[22][0] + nodeP[26][0]);
        hipObj[1] = 0.5f * (nodeP[22][1] + nodeP[26][1]);
        hipObj[2] = 0.5f * (nodeP[22][2] + nodeP[26][2]);
    } else {
        std::memcpy(hipObj, nodeP[2], 12);
    }
    toChar(hipObj, outGta[SLOT_PELVIS]);

    // Fix #1: 0-bias anatomical height-matched spine interpolation for Spine0/1/2/Neck
    auto getSpineNodeObj = [&](int8_t idx) -> const float* {
        if (idx < 0) return hipObj;
        if (idx < kContactNodeCount && rig.nodes[idx].validBone) return nodeP[idx];
        return hipObj;
    };
    static constexpr uint8_t kSpineOutSlots[4] = {
        static_cast<uint8_t>(SLOT_SPINE0),
        static_cast<uint8_t>(SLOT_SPINE1),
        static_cast<uint8_t>(SLOT_SPINE2),
        static_cast<uint8_t>(SLOT_NECK),
    };
    for (int si = 0; si < 4; ++si) {
        const ContactSpineLerp& sl = rig.spineMap[si];
        const float* pA = getSpineNodeObj(sl.nodeA);
        const float* pB = getSpineNodeObj(sl.nodeB);
        const float a1 = 1.0f - sl.alpha;
        const float pObj[3] = {
            a1 * pA[0] + sl.alpha * pB[0],
            a1 * pA[1] + sl.alpha * pB[1],
            a1 * pA[2] + sl.alpha * pB[2],
        };
        toChar(pObj, outGta[kSpineOutSlots[si]]);
    }
    toChar(nodeP[13], outGta[SLOT_HEAD]);

    toChar(nodeP[14], outGta[SLOT_L_CLAVICLE]);
    toChar(nodeP[15], outGta[SLOT_L_UPPERARM]);
    toChar(nodeP[16], outGta[SLOT_L_FOREARM]);
    toChar(nodeP[17], outGta[SLOT_L_HAND]);

    toChar(nodeP[18], outGta[SLOT_R_CLAVICLE]);
    toChar(nodeP[19], outGta[SLOT_R_UPPERARM]);
    toChar(nodeP[20], outGta[SLOT_R_FOREARM]);
    toChar(nodeP[21], outGta[SLOT_R_HAND]);

    toChar(nodeP[22], outGta[SLOT_L_THIGH]);
    toChar(nodeP[23], outGta[SLOT_L_CALF]);
    toChar(nodeP[24], outGta[SLOT_L_FOOT]);
    toChar(nodeP[25], outGta[SLOT_L_TOE0]);

    toChar(nodeP[26], outGta[SLOT_R_THIGH]);
    toChar(nodeP[27], outGta[SLOT_R_CALF]);
    toChar(nodeP[28], outGta[SLOT_R_FOOT]);
    toChar(nodeP[29], outGta[SLOT_R_TOE0]);

    // L_PALM (22), R_PALM (23) from rigid hand-local palm offset scaled by S
    {
        const float lDef[3] = {rig.lPalmDefT[0] * S, rig.lPalmDefT[1] * S, rig.lPalmDefT[2] * S};
        float lRot[3];
        math::qrot(nodeQ[17], lDef, lRot);
        const float lObj[3] = {nodeP[17][0] + lRot[0], nodeP[17][1] + lRot[1], nodeP[17][2] + lRot[2]};
        toChar(lObj, outGta[CJOINT_L_PALM]);

        const float rDef[3] = {rig.rPalmDefT[0] * S, rig.rPalmDefT[1] * S, rig.rPalmDefT[2] * S};
        float rRot[3];
        math::qrot(nodeQ[21], rDef, rRot);
        const float rObj[3] = {nodeP[21][0] + rRot[0], nodeP[21][1] + rRot[1], nodeP[21][2] + rRot[2]};
        toChar(rObj, outGta[CJOINT_R_PALM]);
    }

    // HEAD_TOP (24): +headCrownOffset * S along head up axis
    {
        const float* qHd = (pose.hasSlot[SLOT_HEAD] != 0) ? pose.qDelta[SLOT_HEAD] : pose.rootRotDelta;
        const float crownLocal[3] = {0.0f, 0.0f, rig.headCrownOffset * S};
        float crownRot[3];
        math::qrot(qHd, crownLocal, crownRot);
        outGta[CJOINT_HEAD_TOP][0] = outGta[SLOT_HEAD][0] + crownRot[0];
        outGta[CJOINT_HEAD_TOP][1] = outGta[SLOT_HEAD][1] + crownRot[1];
        outGta[CJOINT_HEAD_TOP][2] = outGta[SLOT_HEAD][2] + crownRot[2];
    }

    // Transform into shared scene character frame (exact match to applyActorTransform:
    // entity rotates in-place by R_z(sceneLocalYawRad) around entityRootChar XY, then shifted by sceneLocalOff)
    const float ox = a.sceneLocalOff[0];
    const float oy = a.sceneLocalOff[1];
    const float oz = a.sceneLocalOff[2];
    if (std::fabs(a.sceneLocalYawRad) > 1e-5f) {
        const float pivX = a.useEntityRootPos ? a.entityRootChar[0] : 0.0f;
        const float pivY = a.useEntityRootPos ? a.entityRootChar[1] : 0.0f;
        const float c = std::cos(a.sceneLocalYawRad);
        const float s = std::sin(a.sceneLocalYawRad);
        for (int j = 0; j < kContactJointCount; ++j) {
            const float rx = outGta[j][0] - pivX;
            const float ry = outGta[j][1] - pivY;
            outGta[j][0] = pivX + (c * rx - s * ry) + ox;
            outGta[j][1] = pivY + (s * rx + c * ry) + oy;
            outGta[j][2] += oz;
        }
    } else if (std::fabs(ox) > 1e-6f || std::fabs(oy) > 1e-6f || std::fabs(oz) > 1e-6f) {
        for (int j = 0; j < kContactJointCount; ++j) {
            outGta[j][0] += ox;
            outGta[j][1] += oy;
            outGta[j][2] += oz;
        }
    }

    for (int side = 0; side < 2; ++side) {
        const int jSh = (side == 0) ? SLOT_L_UPPERARM : SLOT_R_UPPERARM;
        const int jEl = (side == 0) ? SLOT_L_FOREARM  : SLOT_R_FOREARM;
        const int jWr = (side == 0) ? SLOT_L_HAND     : SLOT_R_HAND;
        if (outShldr) std::memcpy(outShldr[side], outGta[jSh], 12);
        if (outElbow) std::memcpy(outElbow[side], outGta[jEl], 12);
        if (outWrist) std::memcpy(outWrist[side], outGta[jWr], 12);
        if (outUArmDir) {
            outUArmDir[side][0] = outGta[jEl][0] - outGta[jSh][0];
            outUArmDir[side][1] = outGta[jEl][1] - outGta[jSh][1];
            outUArmDir[side][2] = outGta[jEl][2] - outGta[jSh][2];
            math::vnorm(outUArmDir[side]);
        }
        if (outFArmDir) {
            outFArmDir[side][0] = outGta[jWr][0] - outGta[jEl][0];
            outFArmDir[side][1] = outGta[jWr][1] - outGta[jEl][1];
            outFArmDir[side][2] = outGta[jWr][2] - outGta[jEl][2];
            math::vnorm(outFArmDir[side]);
        }
    }
}

struct ContactSegDef {
    uint8_t jA;
    uint8_t jB;
    float   rFlesh;
    bool    isArm;    // true for L/R_FArm and L/R_Hand
    int8_t  armSide;  // 0 = left, 1 = right, -1 = non-arm
};

static constexpr int kPartnerSegCount = 16;
static constexpr ContactSegDef kPartnerSegs[kPartnerSegCount] = {
    { static_cast<uint8_t>(SLOT_HEAD),       static_cast<uint8_t>(CJOINT_HEAD_TOP), 0.11f,  false, -1 }, // 0: Head
    { static_cast<uint8_t>(SLOT_NECK),       static_cast<uint8_t>(SLOT_HEAD),       0.07f,  false, -1 }, // 1: Neck
    { static_cast<uint8_t>(SLOT_SPINE2),     static_cast<uint8_t>(SLOT_NECK),       0.135f, false, -1 }, // 2: UpperChest
    { static_cast<uint8_t>(SLOT_SPINE1),     static_cast<uint8_t>(SLOT_SPINE2),     0.14f,  false, -1 }, // 3: UpperTorso
    { static_cast<uint8_t>(SLOT_SPINE0),     static_cast<uint8_t>(SLOT_SPINE1),     0.13f,  false, -1 }, // 4: LowerTorso
    { static_cast<uint8_t>(SLOT_PELVIS),     static_cast<uint8_t>(SLOT_SPINE0),     0.15f,  false, -1 }, // 5: Pelvis
    { static_cast<uint8_t>(SLOT_L_UPPERARM), static_cast<uint8_t>(SLOT_L_FOREARM),  0.07f,  false, -1 }, // 6: L_UArm
    { static_cast<uint8_t>(SLOT_R_UPPERARM), static_cast<uint8_t>(SLOT_R_FOREARM),  0.07f,  false, -1 }, // 7: R_UArm
    { static_cast<uint8_t>(SLOT_L_FOREARM),  static_cast<uint8_t>(SLOT_L_HAND),     0.06f,  true,   0 }, // 8: L_FArm
    { static_cast<uint8_t>(SLOT_R_FOREARM),  static_cast<uint8_t>(SLOT_R_HAND),     0.06f,  true,   1 }, // 9: R_FArm
    { static_cast<uint8_t>(SLOT_L_HAND),     static_cast<uint8_t>(CJOINT_L_PALM),   0.06f,  true,   0 }, // 10: L_Hand
    { static_cast<uint8_t>(SLOT_R_HAND),     static_cast<uint8_t>(CJOINT_R_PALM),   0.06f,  true,   1 }, // 11: R_Hand
    { static_cast<uint8_t>(SLOT_L_THIGH),    static_cast<uint8_t>(SLOT_L_CALF),     0.11f,  false, -1 }, // 12: L_Thigh
    { static_cast<uint8_t>(SLOT_R_THIGH),    static_cast<uint8_t>(SLOT_R_CALF),     0.11f,  false, -1 }, // 13: R_Thigh
    { static_cast<uint8_t>(SLOT_L_CALF),     static_cast<uint8_t>(SLOT_L_FOOT),     0.07f,  false, -1 }, // 14: L_Calf
    { static_cast<uint8_t>(SLOT_R_CALF),     static_cast<uint8_t>(SLOT_R_FOOT),     0.07f,  false, -1 }, // 15: R_Calf
};

struct AvoidCapsule {
    float a[3];
    float b[3];
    float r;
};
static constexpr int kAvoidCapsPerPartner = 7;

inline void buildPartnerAvoidCapsules(const float joints[kContactJointCount][3],
                                      float posScale,
                                      float bodyScale,
                                      AvoidCapsule outCaps[kAvoidCapsPerPartner]) {
    float hip[3], neck[3], p33[3], p67[3];
    for (int d = 0; d < 3; ++d) {
        hip[d]  = 0.5f * (joints[SLOT_L_THIGH][d] + joints[SLOT_R_THIGH][d]) * posScale;
        neck[d] = joints[SLOT_NECK][d] * posScale;
        const float span = neck[d] - hip[d];
        p33[d] = hip[d] + (1.0f / 3.0f) * span;
        p67[d] = hip[d] + (2.0f / 3.0f) * span;
    }
    auto setCap = [&](int idx, const float pA[3], const float pB[3], float rBase, bool preScaled) {
        for (int d = 0; d < 3; ++d) {
            outCaps[idx].a[d] = preScaled ? pA[d] : (pA[d] * posScale);
            outCaps[idx].b[d] = preScaled ? pB[d] : (pB[d] * posScale);
        }
        outCaps[idx].r = rBase * bodyScale;
    };
    setCap(0, hip,                    p33,                     0.140f, true);   // Pelvis
    setCap(1, p33,                    p67,                     0.130f, true);   // MidTorso
    setCap(2, p67,                    neck,                    0.125f, true);   // UpperChest
    setCap(3, joints[SLOT_L_UPPERARM], joints[SLOT_R_UPPERARM], 0.090f, false); // Shoulders
    setCap(4, joints[SLOT_HEAD],      joints[CJOINT_HEAD_TOP], 0.100f, false);  // Head
    setCap(5, joints[SLOT_L_THIGH],   joints[SLOT_L_CALF],     0.090f, false);  // L_Thigh
    setCap(6, joints[SLOT_R_THIGH],   joints[SLOT_R_CALF],     0.090f, false);  // R_Thigh
}

// C1-smooth excess-penetration push normal & magnitude (zero discontinuity at centerline crossing or onset)
inline bool computeCapsuleAvoidPush(const float c1G[3], const float c2G[3], float dG,
                                    const float c1S[3], const float c2S[3],
                                    float excess,
                                    float outDir[3],
                                    float& outMag) {
    const float wOn = math::smoothstep(0.002f, 0.012f, excess);
    if (wOn < 1e-4f) {
        outMag = 0.0f;
        return false;
    }
    const float vG[3] = {c1G[0] - c2G[0], c1G[1] - c2G[1], c1G[2] - c2G[2]};
    const float vS[3] = {c1S[0] - c2S[0], c1S[1] - c2S[1], c1S[2] - c2S[2]};
    const float nG = math::vlen(vG);
    const float nS = math::vlen(vS);
    const float wSky = math::smoothstep(0.008f, 0.020f, nS);

    if (wSky > 1e-4f) {
        const float invS = 1.0f / nS;
        const float dirS[3] = {vS[0] * invS, vS[1] * invS, vS[2] * invS};
        if (nG > 1e-4f) {
            const float invG = 1.0f / nG;
            const float dirG[3] = {vG[0] * invG, vG[1] * invG, vG[2] * invG};
            const float dotGS   = math::vdot(dirG, dirS);
            const float tCross  = math::smoothstep(0.35f, -0.05f, dotGS);
            const float tNear   = math::smoothstep(0.025f, 0.005f, nG);
            const float tDir    = std::max(tCross, tNear) * wSky;
            outDir[0] = (1.0f - tDir) * dirG[0] + tDir * dirS[0];
            outDir[1] = (1.0f - tDir) * dirG[1] + tDir * dirS[1];
            outDir[2] = (1.0f - tDir) * dirG[2] + tDir * dirS[2];
            if (!math::vnorm(outDir)) {
                outDir[0] = dirS[0]; outDir[1] = dirS[1]; outDir[2] = dirS[2];
            }
            const float magSame  = std::min(0.10f, excess);
            const float magCross = std::min(0.12f, excess + dG);
            const float tMag     = tCross * wSky;
            outMag = (magSame + tMag * (magCross - magSame)) * wOn;
        } else {
            outDir[0] = dirS[0]; outDir[1] = dirS[1]; outDir[2] = dirS[2];
            outMag = std::min(0.12f, excess + dG) * wOn;
        }
    } else {
        if (nG > 1e-4f) {
            const float invG = 1.0f / nG;
            outDir[0] = vG[0] * invG; outDir[1] = vG[1] * invG; outDir[2] = vG[2] * invG;
        } else {
            outDir[0] = 0.0f; outDir[1] = 0.0f; outDir[2] = 1.0f;
        }
        outMag = std::min(0.10f, excess) * wOn;
    }
    return outMag > 1e-5f;
}

inline void solveTwoBoneArmIK(const float pSh[3],
                              const float pEl[3],
                              const float pHa[3],
                              const float pTgt[3],
                              float L1,
                              float L2,
                              float weight,
                              float outEl[3],
                              float outHa[3],
                              float outQDu[4],
                              float outQDf[4],
                              const float* poleOverride = nullptr,
                              float* ioLastPole = nullptr) {
    std::memcpy(outEl, pEl, 12);
    std::memcpy(outHa, pHa, 12);
    outQDu[0] = 0.0f; outQDu[1] = 0.0f; outQDu[2] = 0.0f; outQDu[3] = 1.0f;
    outQDf[0] = 0.0f; outQDf[1] = 0.0f; outQDf[2] = 0.0f; outQDf[3] = 1.0f;

    if (weight <= 1e-4f || L1 < 1e-4f || L2 < 1e-4f) return;

    const float tBlend[3] = {
        pHa[0] + weight * (pTgt[0] - pHa[0]),
        pHa[1] + weight * (pTgt[1] - pHa[1]),
        pHa[2] + weight * (pTgt[2] - pHa[2]),
    };
    float toT[3] = {tBlend[0] - pSh[0], tBlend[1] - pSh[1], tBlend[2] - pSh[2]};
    float dist   = math::vlen(toT);
    if (dist < 1e-5f || !std::isfinite(dist)) return;

    const float maxR = (L1 + L2) * 0.985f;
    const float minR = std::min(maxR * 0.5f, std::fabs(L1 - L2) + 0.04f);
    if (dist > maxR) {
        const float s = maxR / dist;
        toT[0] *= s; toT[1] *= s; toT[2] *= s;
        dist = maxR;
    } else if (dist < minR) {
        const float s = minR / dist;
        toT[0] *= s; toT[1] *= s; toT[2] *= s;
        dist = minR;
    }

    const float invDist = 1.0f / dist;
    const float dirT[3] = {toT[0] * invDist, toT[1] * invDist, toT[2] * invDist};

    const float cosA = std::clamp((L1 * L1 + dist * dist - L2 * L2) / (2.0f * L1 * dist), -1.0f, 1.0f);
    const float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));

    // Pole vector preserving current FK elbow bend plane (or overridden by capsule-avoidance pole deflection)
    const float fkU[3] = {pEl[0] - pSh[0], pEl[1] - pSh[1], pEl[2] - pSh[2]};
    const float fkF[3] = {pHa[0] - pEl[0], pHa[1] - pEl[1], pHa[2] - pEl[2]};
    const float fkH[3] = {pHa[0] - pSh[0], pHa[1] - pSh[1], pHa[2] - pSh[2]};
    const float fkHLen = math::vlen(fkH);

    float pole[3];
    if (poleOverride) {
        pole[0] = poleOverride[0];
        pole[1] = poleOverride[1];
        pole[2] = poleOverride[2];
    } else {
        float poleFk[3] = {0.0f, -1.0f, 0.0f};
        float fkHDir[3] = {0.0f,  0.0f, 0.0f};
        if (fkHLen > 1e-5f) {
            const float invH = 1.0f / fkHLen;
            fkHDir[0] = fkH[0] * invH; fkHDir[1] = fkH[1] * invH; fkHDir[2] = fkH[2] * invH;
            const float proj = math::vdot(fkU, fkHDir);
            poleFk[0] = fkU[0] - proj * fkHDir[0];
            poleFk[1] = fkU[1] - proj * fkHDir[1];
            poleFk[2] = fkU[2] - proj * fkHDir[2];
        }
        if (math::vlen(poleFk) > 1e-4f && fkHLen > 1e-5f) {
            float qSwing[4];
            math::shortestArcQuat(fkHDir, dirT, qSwing);
            math::qrot(qSwing, poleFk, pole);
        } else {
            pole[0] = 0.0f; pole[1] = -1.0f; pole[2] = -0.3f;
        }
    }

    const float pDot = math::vdot(pole, dirT);
    pole[0] -= pDot * dirT[0];
    pole[1] -= pDot * dirT[1];
    pole[2] -= pDot * dirT[2];
    const bool poleDeg = !math::vnorm(pole);
    // Reach-singularity pole freeze: blend smoothly toward lastPoleDir when arm nears full extension (sinA < 0.12f)
    if (ioLastPole) {
        float lp[3] = {ioLastPole[0], ioLastPole[1], ioLastPole[2]};
        const float lpDot = math::vdot(lp, dirT);
        lp[0] -= lpDot * dirT[0]; lp[1] -= lpDot * dirT[1]; lp[2] -= lpDot * dirT[2];
        if (math::vnorm(lp)) {
            if (poleDeg) {
                std::memcpy(pole, lp, 12);
            } else {
                const float wFreeze = 1.0f - math::smoothstep(0.05f, 0.14f, sinA);
                if (wFreeze > 0.01f) {
                    if (math::vdot(pole, lp) < 0.0f) { lp[0] = -lp[0]; lp[1] = -lp[1]; lp[2] = -lp[2]; }
                    pole[0] += wFreeze * (lp[0] - pole[0]);
                    pole[1] += wFreeze * (lp[1] - pole[1]);
                    pole[2] += wFreeze * (lp[2] - pole[2]);
                    math::vnorm(pole);
                }
            }
        }
    }
    if (poleDeg && math::vlen(pole) < 0.5f) {
        const float fb[3] = {
            0.0f,
            (std::fabs(dirT[1]) < 0.9f) ? -1.0f : 0.0f,
            (std::fabs(dirT[1]) < 0.9f) ?  0.0f : -1.0f,
        };
        const float fDot = math::vdot(fb, dirT);
        pole[0] = fb[0] - fDot * dirT[0];
        pole[1] = fb[1] - fDot * dirT[1];
        pole[2] = fb[2] - fDot * dirT[2];
        if (!math::vnorm(pole)) return;
    }
    if (ioLastPole && sinA >= 0.08f) {
        std::memcpy(ioLastPole, pole, 12);
    }

    const float newUDir[3] = {
        cosA * dirT[0] + sinA * pole[0],
        cosA * dirT[1] + sinA * pole[1],
        cosA * dirT[2] + sinA * pole[2],
    };
    outEl[0] = pSh[0] + L1 * newUDir[0];
    outEl[1] = pSh[1] + L1 * newUDir[1];
    outEl[2] = pSh[2] + L1 * newUDir[2];
    outHa[0] = pSh[0] + toT[0];
    outHa[1] = pSh[1] + toT[1];
    outHa[2] = pSh[2] + toT[2];

    float newFDir[3] = {outHa[0] - outEl[0], outHa[1] - outEl[1], outHa[2] - outEl[2]};
    if (!math::vnorm(newFDir)) return;

    math::shortestArcQuat(fkU, newUDir, outQDu);
    float fkFAfterU[3];
    math::qrot(outQDu, fkF, fkFAfterU);
    float qDfRel[4];
    math::shortestArcQuat(fkFAfterU, newFDir, qDfRel);
    math::qmul(qDfRel, outQDu, outQDf);
    qmath::normalize(outQDf);
}

// A lone actor gets contact IK (own body only) when a baked track of a solo scene is attached to it,
// or when SDF hand IK is active (for self-body anti-clipping and crisp self-touch).
inline bool soloContactIk(const ActorPoseSlot& a) {
    return handik::g_enableSdfHandIK.load(std::memory_order_relaxed) ||
           (a.contactTrack && a.contactTrack->actorCount == 1 && g_useContactTracks.load(std::memory_order_relaxed));
}
static_assert(contacts::kHandSegs == kPartnerSegCount && contacts::kMaxSlots == kMaxActors);

}  // namespace ostim::skel

#include "body_ik.h"  // head/neck + leg IK (runs BEFORE hand contact IK so arms/SDF see post-BodyIK bodies!)

namespace ostim::skel {

struct alignas(64) OralAimState {
    uintptr_t skelObj         = 0;
    float     pitchDeltaDeg   = 0.0f;  // EMA-smoothed oral pitch delta (deg)
    float     yawRad          = 0.0f;  // EMA-smoothed oral yaw delta (rad) around MH_C_PenisBase local +Y
    float     lenBoost        = 1.0f;  // EMA-smoothed gentle oral length boost (1.0 .. 1.12)
    double    lastSec         = 0.0;
    int8_t    oralPartner     = -1;    // Oral: actor whose mouth is on the shaft (release hysteresis)
    uint16_t  gripMask        = 0;     // Handjob/BJ: palms gripping the shaft, bit = actor*2 + (0 left, 1 right)
    float     partnerDist     = 1.0f;  // PPA: live base-to-opening distance (m)
    int8_t    partnerIdx      = -1;    // PPA: receiver actor index for thrust-impact coupling
    bool      isPenetrating   = false; // PPA: true when Vaginal/Anal/Oral opening is within penetration envelope
    bool      hardWallClamped = false; // PPA: true when chin floor or belly wall clamp active (suppress outward arch/twitch)
    // Seqlock-protected last applied 6-bone PPA shaft state for 0mm deterministic cross-thread ShaftSpline!
    std::atomic<uint32_t> splineSeq{0};
    float     appliedBaseShiftPar[3] = {0.0f, 0.0f, 0.0f};
    float     appliedSegPitch[6] = {};
    float     appliedSegYaw[6]   = {};
    float     appliedLenMult[6]  = {1, 1, 1, 1, 1, 1};
    float     appliedGirth[3]    = {1, 1, 1};
    float     appliedErect       = 0.0f;
    // V7.3 Direct 13-DOF Cosserat Elastic Penis state (written in Step 4b, consumed in Step 3b)
    bool      useDirectElastic       = false;
    float     directBaseShiftPar[3]  = {0.0f, 0.0f, 0.0f};
    float     directSegPitchRad[6]   = {};
    float     directSegYawRad[6]     = {};
    float     gripLock01             = 0.0f;
    uint32_t  elasticPublishGen      = 0;
    penisgrip::ElasticPenisState elasticState{};
};
static_assert(kMaxActors * 2 <= 16, "OralAimState::gripMask holds two palms per actor");
inline OralAimState g_oralAim[kMaxActors];

inline void clearFingerTurns(float q[2][5][3][4]) {
    for (int s = 0; s < 2; ++s) {
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                q[s][f][j][0] = q[s][f][j][1] = q[s][f][j][2] = 0.0f;
                q[s][f][j][3] = 1.0f;
            }
        }
    }
}

// Compact worker-thread Contact IK + Anisotropic Body SDF + Partial-Contact Hand & 15-Phalanx Finger solver:
//   - Runs AFTER Head/Leg BodyIK (receives myBodyIk + reads cached partner BodyIkDeltas) so arms, SDF,
//     and fingers always see exact post-BodyIK shoulders, head/lips, thighs, and calves (zero HandShift drift!)
//   - Reuses a single posBuf[3][25][3] and frameSdfs[3] for source space first, then post-BodyIK GTA space
__declspec(noinline) inline void solveActorContactIK(const ActivePoseState* st,
                                                     int actorIdx,
                                                     double nowSec,
                                                     const SampledPose& myPose,
                                                     const BodyIkDeltas& myBodyIk,
                                                     uint32_t bodyIkModeVal,
                                                     float qIkClav[2][4],
                                                     float qIkUArm[2][4],
                                                     float qIkFArm[2][4],
                                                     float qIkHand[2][4],
                                                     float qIkFinger[2][5][3][4],
                                                     handik::ActorHandTemporalState* ioTemporal = nullptr,
                                                     float stepDt = 0.0f,
                                                     bool resetTemporal = false,
                                                     penisgrip::HipLocalGripDescriptor* outOpenLoopGrip = nullptr) {
    if (outOpenLoopGrip) {
        outOpenLoopGrip[0] = penisgrip::HipLocalGripDescriptor{};
        outOpenLoopGrip[1] = penisgrip::HipLocalGripDescriptor{};
    }
    clearFingerTurns(qIkFinger);
    for (int s = 0; s < 2; ++s) {
        qIkClav[s][0] = 0.0f; qIkClav[s][1] = 0.0f; qIkClav[s][2] = 0.0f; qIkClav[s][3] = 1.0f;
        qIkUArm[s][0] = 0.0f; qIkUArm[s][1] = 0.0f; qIkUArm[s][2] = 0.0f; qIkUArm[s][3] = 1.0f;
        qIkFArm[s][0] = 0.0f; qIkFArm[s][1] = 0.0f; qIkFArm[s][2] = 0.0f; qIkFArm[s][3] = 1.0f;
        qIkHand[s][0] = 0.0f; qIkHand[s][1] = 0.0f; qIkHand[s][2] = 0.0f; qIkHand[s][3] = 1.0f;
    }

    if (!g_enableContactIK.load(std::memory_order_relaxed)) return;
    if (!st || actorIdx < 0 || actorIdx >= st->actorCount || actorIdx >= kMaxActors) return;

    const int nActors = std::min(st->actorCount, kMaxActors);
    const ActorPoseSlot& me = st->actors[actorIdx];
    const bool useTracks = g_useContactTracks.load(std::memory_order_relaxed);
    const bool soloOk    = soloContactIk(me);
    if (nActors < 2 && !soloOk) return;
    if (!me.active || !me.clip || !me.contactRig.valid) return;

    static constexpr int kMaxIkActors  = kMaxActors;
    static constexpr int kMaxHandCands = 4;

    // Select actorIdx at local slot 0, plus ALL active valid partners (up to kMaxActors) so 4P/5P
    // scenes never clip hands/fingers through the 3rd or 4th partner!
    int   actorMap[kMaxIkActors];
    float partnerDist2[kMaxIkActors];
    for (int k = 0; k < kMaxIkActors; ++k) { actorMap[k] = -1; partnerDist2[k] = 1e30f; }
    actorMap[0]     = actorIdx;
    partnerDist2[0] = 0.0f;
    int   localCount = 1;

    for (int i = 0; i < nActors; ++i) {
        if (i == actorIdx) continue;
        const ActorPoseSlot& a = st->actors[i];
        if (!a.active || !a.clip || !a.contactRig.valid) continue;
        const float dx = (a.entityRootChar[0] + a.sceneLocalOff[0]) - (me.entityRootChar[0] + me.sceneLocalOff[0]);
        const float dy = (a.entityRootChar[1] + a.sceneLocalOff[1]) - (me.entityRootChar[1] + me.sceneLocalOff[1]);
        const float dz = (a.entityRootChar[2] + a.sceneLocalOff[2]) - (me.entityRootChar[2] + me.sceneLocalOff[2]);
        float d2 = dx * dx + dy * dy + dz * dz;
        if (useTracks) d2 -= contacts::partnerPriority(me, a);  // a partner our hands hold beats a closer bystander
        if (localCount < kMaxIkActors) {
            actorMap[localCount]     = i;
            partnerDist2[localCount] = d2;
            ++localCount;
        } else {
            int farSlot = 1;
            for (int k = 2; k < kMaxIkActors; ++k) {
                if (partnerDist2[k] > partnerDist2[farSlot]) farSlot = k;
            }
            if (d2 < partnerDist2[farSlot]) {
                actorMap[farSlot]     = i;
                partnerDist2[farSlot] = d2;
            }
        }
    }
    if (localCount < 2 && !soloOk) return;

    // 1. Reconstruct source canonical poses into shared posBuf + source SDFs into shared frameSdfs
    //    (BOTH buffers are reused for post-BodyIK GTA poses & GTA SDFs in step 3!)
    float              posBuf[kMaxIkActors][kContactJointCount][3];
    float              skyPalm[kMaxIkActors][2][3];
    sdf::FrameBodySdf  frameSdfs[kMaxIkActors];
    bool               isMaleLocal[kMaxIkActors] = {};
    ContactPose        cachedPartnerPose{};
    int                cachedPartnerLocal = -1;
    float              qPelvisAnim[kMaxIkActors][4] = {};  // clip pelvis rotation per local actor (fingertip surface fit)

    for (int li = 0; li < localCount; ++li) {
        const ActorPoseSlot& a = st->actors[actorMap[li]];
        isMaleLocal[li]   = a.penis.isMale;
        const float sc    = (a.sceneScale > 0.25f) ? a.sceneScale : 1.0f;
        const float invSc = 1.0f / sc;
        const float actSc = (a.actorScale > 0.25f) ? a.actorScale : 1.0f;
        const float alSc  = (a.alignScale > 0.25f) ? a.alignScale : 1.0f;
        const float skyOff[3] = {
            a.sceneLocalOff[0] * invSc,
            a.sceneLocalOff[1] * invSc,
            a.sceneLocalOff[2] * invSc,
        };
        const float pivXY[2] = {a.entityRootChar[0] * invSc, a.entityRootChar[1] * invSc};
        const float* pivPtr  = a.useEntityRootPos ? pivXY : nullptr;
        if (li == 0) {
            reconstructSkyrimPose(myPose, actSc * alSc, skyOff, a.sceneLocalYawRad,
                                  posBuf[0], a.penis.isMale, pivPtr);
            sdf::buildSourceFrameSdf(myPose, posBuf[0], sc, sc * actSc * alSc, a.sceneLocalYawRad,
                                     a.penis.isMale, frameSdfs[0]);
            std::memcpy(qPelvisAnim[0], myPose.hasSlot[SLOT_PELVIS] ? myPose.qDelta[SLOT_PELVIS] : myPose.rootRotDelta, 16);
        } else {
            cachedPartnerPose = ContactPose{};
            sampleActorContactPoseAt(a, nowSec, cachedPartnerPose);
            cachedPartnerLocal = li;
            reconstructSkyrimPose(cachedPartnerPose, actSc * alSc, skyOff, a.sceneLocalYawRad,
                                  posBuf[li], a.penis.isMale, pivPtr);
            sdf::buildSourceFrameSdf(cachedPartnerPose, posBuf[li], sc, sc * actSc * alSc, a.sceneLocalYawRad,
                                     a.penis.isMale, frameSdfs[li]);
            std::memcpy(qPelvisAnim[li], cachedPartnerPose.hasSlot[SLOT_PELVIS] ? cachedPartnerPose.qDelta[SLOT_PELVIS]
                                                                                 : cachedPartnerPose.rootRotDelta, 16);
        }
        std::memcpy(skyPalm[li][0], posBuf[li][CJOINT_L_PALM], 12);
        std::memcpy(skyPalm[li][1], posBuf[li][CJOINT_R_PALM], 12);
    }

    // 2. Detect partner contact candidates per hand (check local slot 0 FIRST for fast no-contact early-out!)
    struct HandCand {
        int8_t  partnerLocal;
        uint8_t segIdx;
        uint8_t isArm;
        uint8_t pad;
        float   t;
        float   score;
        float   w;
        float   pOff[3];
        float   wOff[3];  // source heel/wrist offset from cpUse (for MODE_HEEL_SPLAY anchoring!)
    };

    HandCand cands[kMaxIkActors][2][kMaxHandCands];
    int      candCount[kMaxIkActors][2] = {};
    bool     domIsArm[kMaxIkActors][2]  = {};

    // Baked contacts per hand. Target, segment and strength come from the track; where along the segment and how far
    // off it is read from the live Skyrim pose, so strokes keep the animator's motion exactly.
    struct BakedCand {
        int8_t  local;
        uint8_t segIdx;
        uint8_t flags;   // contacts::ContactFlags
        int8_t  breastSide;  // 0 = L breast, 1 = R breast when CF_BREAST on female target, else -1
        float   w;
        float   t;
        float   pOff[3];
        float   wOff[3];
    };
    BakedCand baked[kMaxIkActors][2][contacts::kMaxHandTargets];
    uint8_t   bakedCount[kMaxIkActors][2] = {};
    auto addBaked = [&](int ai, int side, float clipSec) {
        contacts::HandTarget ht[contacts::kMaxHandTargets];
        const int n = contacts::gatherHandTargets(*st, actorMap[ai], nActors, side, nowSec, clipSec, ht);
        for (int k = 0; k < n; ++k) {
            int bl = -1;
            for (int li = 0; li < localCount; ++li) if (actorMap[li] == ht[k].actorIdx) bl = li;
            const ContactSegDef& seg = kPartnerSegs[ht[k].segment];
            if (bl < 0 || (bl == ai && seg.isArm)) continue;
            BakedCand& b = baked[ai][side][bakedCount[ai][side]++];
            b.local      = static_cast<int8_t>(bl);
            b.segIdx     = ht[k].segment;
            b.flags      = ht[k].flags;
            b.breastSide = -1;
            b.w          = ht[k].w;
            const float* pWrist = posBuf[ai][side == 0 ? SLOT_L_HAND   : SLOT_R_HAND];
            const float* pPalm  = posBuf[ai][side == 0 ? CJOINT_L_PALM : CJOINT_R_PALM];
            // For breast-cupping/groping actions on a female actor, anchor directly to the closest live
            // SOURCE breast mound (and replay onto the matching live GTA breast mound!) so Skyrim-to-GTA
            // spine height/pitch differences NEVER float cupping palms 6-10cm above/caudal to the breasts!
            const ActorPoseSlot& tgtActor = st->actors[actorMap[bl]];
            if ((ht[k].flags & contacts::CF_BREAST) != 0 && !tgtActor.penis.isMale &&
                tgtActor.contactRig.bodySdf.hasBreasts && frameSdfs[bl].hasBreasts()) {
                const float tgtSc = (tgtActor.sceneScale > 0.25f) ? tgtActor.sceneScale : 1.0f;
                const float invTgtSc = 1.0f / tgtSc;
                const float pPalmSc[3] = {pPalm[0] * tgtSc, pPalm[1] * tgtSc, pPalm[2] * tgtSc};
                int bestBs = 0;
                float bestD2 = 1e9f;
                for (int bs = 0; bs < 2; ++bs) {
                    const float* bc = frameSdfs[bl].prims[frameSdfs[bl].breastStartIdx + bs].p0;
                    const float dx = pPalmSc[0] - bc[0], dy = pPalmSc[1] - bc[1], dz = pPalmSc[2] - bc[2];
                    const float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 < bestD2) { bestD2 = d2; bestBs = bs; }
                }
                const float* bc = frameSdfs[bl].prims[frameSdfs[bl].breastStartIdx + bestBs].p0;
                // Store offset in source-unscaled scene coords (matching pOff convention: multiplied by sceneSc at replay)
                // Clamp radial offset to realistic breast cupping envelope (<= 9.5cm from breast center)
                float relP[3] = {
                    (pPalm[0] - bc[0] * invTgtSc),
                    (pPalm[1] - bc[1] * invTgtSc),
                    (pPalm[2] - bc[2] * invTgtSc),
                };
                const float rLen = math::vlen(relP);
                constexpr float kMaxCupOff = 0.068f;
                if (rLen > kMaxCupOff) {
                    const float s = kMaxCupOff / rLen;
                    relP[0] *= s; relP[1] *= s; relP[2] *= s;
                }
                b.breastSide = static_cast<int8_t>(bestBs);
                b.t          = 0.5f;
                for (int d = 0; d < 3; ++d) {
                    b.pOff[d] = relP[d];
                    b.wOff[d] = relP[d] + (pWrist[d] - pPalm[d]);
                }
            } else {
                float cp[3];
                math::closestPointOnSegment(pPalm, posBuf[bl][seg.jA], posBuf[bl][seg.jB], cp, b.t);
                for (int d = 0; d < 3; ++d) {
                    b.pOff[d] = pPalm[d]  - cp[d];
                    b.wOff[d] = pWrist[d] - cp[d];
                }
            }
        }
    };

    // Fix #6 (self-touch target): kPartnerSegs indices for the actor's OWN body parts a hand may
    // legitimately rest on (Pelvis, LowerTorso, L/R Thigh) — never its own arms.
    static constexpr int kSelfTargetSegs[4] = {5, 4, 12, 13};

    auto detectForActor = [&](int ai) {
        const ActorPoseSlot& self = st->actors[actorMap[ai]];
        const float clipSec = (self.contactTrack || self.prevContactTrack) ? evalActorClipTime(self, nowSec) : -1.0f;
        for (int side = 0; side < 2; ++side) {
            const float* pWrist = posBuf[ai][side == 0 ? SLOT_L_HAND : SLOT_R_HAND];
            const float* pPalm  = posBuf[ai][side == 0 ? CJOINT_L_PALM : CJOINT_R_PALM];
            int   cnt     = 0;
            float bestSc  = 1e9f;
            bool  bestArm = false;

            for (int bi = 0; bi < localCount; ++bi) {
                if (bi == ai) continue;
                for (int si = 0; si < kPartnerSegCount; ++si) {
                    const ContactSegDef& seg = kPartnerSegs[si];
                    const float* sA = posBuf[bi][seg.jA];
                    const float* sB = posBuf[bi][seg.jB];

                    float cpP[3], cpW[3], tP = 0.0f, tW = 0.0f;
                    math::closestPointOnSegment(pPalm,  sA, sB, cpP, tP);
                    math::closestPointOnSegment(pWrist, sA, sB, cpW, tW);

                    const float dPv[3] = {pPalm[0] - cpP[0], pPalm[1] - cpP[1], pPalm[2] - cpP[2]};
                    const float dWv[3] = {pWrist[0] - cpW[0], pWrist[1] - cpW[1], pWrist[2] - cpW[2]};
                    const float dp = math::vlen(dPv);
                    const float dw = math::vlen(dWv);

                    float dUse = dp;
                    float tUse = tP;
                    const float* cpUse = cpP;
                    if (dw < dp) {
                        dUse  = dw;
                        tUse  = tW;
                        cpUse = cpW;
                    }

                    const float clr = dUse - seg.rFlesh;
                    const float w   = 1.0f - math::smoothstep(0.045f, 0.140f, clr);
                    const float sc  = std::max(0.0f, clr) + 0.50f * dUse;

                    if (sc < bestSc) {
                        bestSc  = sc;
                        bestArm = seg.isArm;
                    }
                    if (w > 1e-4f) {
                        HandCand hc{};
                        hc.partnerLocal = static_cast<int8_t>(bi);
                        hc.segIdx       = static_cast<uint8_t>(si);
                        hc.isArm        = seg.isArm ? 1u : 0u;
                        hc.pad          = 0u;
                        hc.t            = tUse;
                        hc.score        = sc;
                        hc.w            = w;
                        hc.pOff[0]      = pPalm[0] - cpUse[0];
                        hc.pOff[1]      = pPalm[1] - cpUse[1];
                        hc.pOff[2]      = pPalm[2] - cpUse[2];
                        hc.wOff[0]      = pWrist[0] - cpUse[0];
                        hc.wOff[1]      = pWrist[1] - cpUse[1];
                        hc.wOff[2]      = pWrist[2] - cpUse[2];

                        if (cnt < kMaxHandCands) {
                            cands[ai][side][cnt++] = hc;
                        } else {
                            int worstIdx = 0;
                            for (int k = 1; k < kMaxHandCands; ++k) {
                                if (cands[ai][side][k].score > cands[ai][side][worstIdx].score) {
                                    worstIdx = k;
                                }
                            }
                            if (hc.score < cands[ai][side][worstIdx].score) {
                                cands[ai][side][worstIdx] = hc;
                            }
                        }
                    }
                }
            }

            // Fix #6 (self-touch target): Actor 0 may also target its OWN pelvis/lower-torso/thighs,
            // so the hand lands where the Skyrim animator put it relative to its own body. Detection
            // runs on Skyrim poses, so it only engages when Skyrim had the hand near its own body;
            // the weight curve gives the ~15 cm falloff. Never updates domIsArm (these are non-arm,
            // and must not suppress genuine partner-arm handling in Pass 2).
            if (ai == 0) {
                for (int sidx = 0; sidx < 4; ++sidx) {
                    const ContactSegDef& seg = kPartnerSegs[kSelfTargetSegs[sidx]];
                    const float* sA = posBuf[ai][seg.jA];
                    const float* sB = posBuf[ai][seg.jB];

                    float cpP[3], cpW[3], tP = 0.0f, tW = 0.0f;
                    math::closestPointOnSegment(pPalm,  sA, sB, cpP, tP);
                    math::closestPointOnSegment(pWrist, sA, sB, cpW, tW);

                    const float dPv[3] = {pPalm[0] - cpP[0], pPalm[1] - cpP[1], pPalm[2] - cpP[2]};
                    const float dWv[3] = {pWrist[0] - cpW[0], pWrist[1] - cpW[1], pWrist[2] - cpW[2]};
                    const float dp = math::vlen(dPv);
                    const float dw = math::vlen(dWv);

                    float dUse = dp;
                    float tUse = tP;
                    const float* cpUse = cpP;
                    if (dw < dp) {
                        dUse  = dw;
                        tUse  = tW;
                        cpUse = cpW;
                    }

                    const float clr = dUse - seg.rFlesh;
                    float w = 1.0f - math::smoothstep(0.045f, 0.140f, clr);
                    // V7.9: Attenuate self-touch when the source clip itself buried the hand inside its own thigh/pelvis,
                    // and clamp radial offsets out to at least seg.rFlesh so Fix #6 never pulls deeper into GTA flesh!
                    if (clr < -0.008f) {
                        w *= math::smoothstep(-0.045f, -0.008f, clr);
                    }
                    if (w > 1e-4f) {
                        HandCand hc{};
                        hc.partnerLocal = static_cast<int8_t>(ai);
                        hc.segIdx       = static_cast<uint8_t>(kSelfTargetSegs[sidx]);
                        hc.isArm        = 0u;
                        hc.pad          = 0u;
                        hc.t            = tUse;
                        hc.score        = std::max(0.0f, clr) + 0.50f * dUse;
                        hc.w            = w;
                        float pOffSc = (dp > 1e-4f && dp < seg.rFlesh) ? (seg.rFlesh / dp) : 1.0f;
                        float wOffSc = (dw > 1e-4f && dw < seg.rFlesh) ? (seg.rFlesh / dw) : 1.0f;
                        hc.pOff[0]      = (pPalm[0] - cpUse[0]) * pOffSc;
                        hc.pOff[1]      = (pPalm[1] - cpUse[1]) * pOffSc;
                        hc.pOff[2]      = (pPalm[2] - cpUse[2]) * pOffSc;
                        hc.wOff[0]      = (pWrist[0] - cpUse[0]) * wOffSc;
                        hc.wOff[1]      = (pWrist[1] - cpUse[1]) * wOffSc;
                        hc.wOff[2]      = (pWrist[2] - cpUse[2]) * wOffSc;

                        if (cnt < kMaxHandCands) {
                            cands[ai][side][cnt++] = hc;
                        } else {
                            int worstIdx = 0;
                            for (int k = 1; k < kMaxHandCands; ++k) {
                                if (cands[ai][side][k].score > cands[ai][side][worstIdx].score) {
                                    worstIdx = k;
                                }
                            }
                            if (hc.score < cands[ai][side][worstIdx].score) {
                                cands[ai][side][worstIdx] = hc;
                            }
                        }
                    }
                }
            }

            candCount[ai][side] = cnt;
            domIsArm[ai][side]  = (cnt > 0) ? bestArm : false;
            if (useTracks && clipSec >= 0.0f) addBaked(ai, side, clipSec);
        }
    };

    detectForActor(0);

    // Fix #4: Allow capsule avoidance even when candCount[0] == 0; only early-out when no partner is within 1.5m
    bool anyPartnerNear = (localCount < 2);  // solo: own body is always near
    const float mySceneSc = (me.sceneScale > 0.25f) ? me.sceneScale : 1.0f;
    for (int li = 1; li < localCount; ++li) {
        const float ptSc = (st->actors[actorMap[li]].sceneScale > 0.25f) ? st->actors[actorMap[li]].sceneScale : mySceneSc;
        const float dx = posBuf[li][SLOT_PELVIS][0] * ptSc - posBuf[0][SLOT_PELVIS][0] * mySceneSc;
        const float dy = posBuf[li][SLOT_PELVIS][1] * ptSc - posBuf[0][SLOT_PELVIS][1] * mySceneSc;
        const float dz = posBuf[li][SLOT_PELVIS][2] * ptSc - posBuf[0][SLOT_PELVIS][2] * mySceneSc;
        if (dx * dx + dy * dy + dz * dz <= 1.5f * 1.5f) {
            anyPartnerNear = true;
            break;
        }
    }
    auto hasContact = [&](int ai, int side) { return candCount[ai][side] > 0 || bakedCount[ai][side] > 0; };
    const bool hasMyContact = hasContact(0, 0) || hasContact(0, 1);
    if (!anyPartnerNear && !hasMyContact) {
        return;  // Fast early-out: no partner within 1.5m and neither hand near any partner segment
    }
    if (hasMyContact) {
        for (int li = 1; li < localCount; ++li) {
            detectForActor(li);
        }
    }

    // 2b. Classify Actor 0's per-hand contact intent against SOURCE SDFs before reusing posBuf & frameSdfs!
    handik::HandIntent handIntents[2];
    {
        const float actSc0 = (me.actorScale > 0.25f) ? me.actorScale : 1.0f;
        const float alSc0  = (me.alignScale > 0.25f) ? me.alignScale : 1.0f;
        for (int side = 0; side < 2; ++side) {
            float bestBkW = 0.0f;
            int   bestBkL = -1;
            bool  bestBkBreast = false;
            for (int k = 0; k < bakedCount[0][side]; ++k) {
                if (baked[0][side][k].w > bestBkW) {
                    bestBkW      = baked[0][side][k].w;
                    bestBkL      = baked[0][side][k].local;
                    bestBkBreast = (baked[0][side][k].breastSide >= 0);
                }
            }
            const float* srcW = posBuf[0][(side == 0) ? SLOT_L_HAND : SLOT_R_HAND];
            handik::HandTemporalState* hTempS = ioTemporal ? &ioTemporal->hand[side] : nullptr;
            handIntents[side] = handik::classifyIntent(
                myPose, srcW, mySceneSc, actSc0 * alSc0, me.sceneLocalYawRad, me.penis.isMale,
                side, frameSdfs, localCount, bestBkW, bestBkL, bestBkBreast, hTempS, stepDt);
        }
    }

    // Preserve Actor 0's Skyrim*sceneScale arm joints before reusing posBuf!
    float skyMyHa[2][3];
    for (int side = 0; side < 2; ++side) {
        const int jHa = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
        for (int d = 0; d < 3; ++d) {
            skyMyHa[side][d] = posBuf[0][jHa][d] * mySceneSc;
        }
    }
    // Hand on a woman's groin / belly: fit the fingertips instead of the knuckles (the marks are from a female body).
    // The touched body is her own (a woman's own hand) or a female partner's when the baked contact is genital
    // (fingering / rubbing, user item 7: the knuckle offset from the pelvis bone sank the fingertips ~4-5 cm into
    // the GTA body, whose pubis stands further in front of the hip joints than Skyrim's).
    const selftouch::Rig& handRig = me.contactRig.touch;
    auto yawOf = [&](int li) { return st->actors[actorMap[li]].sceneLocalYawRad; };
    auto toChar  = [](float yaw, const float v[3], float o[3]) {
        const float c = std::cos(yaw), s = std::sin(yaw);
        o[0] = c * v[0] + s * v[1]; o[1] = c * v[1] - s * v[0]; o[2] = v[2];
    };
    auto toScene = [](float yaw, const float v[3], float o[3]) {
        const float c = std::cos(yaw), s = std::sin(yaw);
        o[0] = c * v[0] - s * v[1]; o[1] = c * v[1] + s * v[0]; o[2] = v[2];
    };
    auto reYaw = [&](float fromYaw, float toYaw, float v[3]) {  // character axes of one actor -> of another
        if (std::fabs(fromYaw - toYaw) < 1e-5f) return;
        float s[3];
        toScene(fromYaw, v, s);
        toChar(toYaw, s, v);
    };
    int  touchLocal[2] = {-1, -1};  // local actor whose groin the hand touches
    auto isTouch = [&](const BakedCand& c, int side) {
        return c.local == touchLocal[side] && (c.segIdx == 4 || c.segIdx == 5);  // LowerTorso, Pelvis
    };
    selftouch::Hand touchHand[2];
    float           touchWrist[2][3] = {};            // Skyrim wrist from the hips, later the GTA wrist in the scene
    float           touchFit[2]      = {0.0f, 0.0f};  // how much the fingertip target replaces the knuckle one
    float           touchW[2]        = {0.0f, 0.0f};  // contact weight
    if (selftouch::g_enabled.load(std::memory_order_relaxed)) {
        for (int side = 0; side < 2; ++side) {
            float best = 0.0f;
            for (int k = 0; k < bakedCount[0][side]; ++k) {
                const BakedCand& c = baked[0][side][k];
                if (c.segIdx != 4 && c.segIdx != 5) continue;
                const ActorPoseSlot& b = st->actors[actorMap[c.local]];
                const bool okBody = !b.penis.isMale && b.contactRig.touch.pelvisOk &&
                                    (c.local == 0 ? !me.penis.isMale : (c.flags & contacts::CF_GENITAL) != 0);
                if (okBody && c.w > best) {
                    best             = c.w;
                    touchLocal[side] = c.local;
                }
            }
            if (touchLocal[side] < 0) continue;
            for (int k = 0; k < bakedCount[0][side]; ++k) {
                if (isTouch(baked[0][side][k], side)) touchW[side] += baked[0][side][k].w;
            }
            if (touchW[side] < 1e-4f) continue;
            const int   tl   = touchLocal[side];
            const float tlSc = (st->actors[actorMap[tl]].sceneScale > 0.25f) ? st->actors[actorMap[tl]].sceneScale : mySceneSc;
            selftouch::prepareHand(myPose, handRig, side, (me.actorScale > 0.25f) ? me.actorScale : 1.0f,
                                   (me.entityScale > 0.25f) ? me.entityScale : 1.0f, touchHand[side],
                                   me.penis.isMale ? 1.0f : selftouch::kFemaleHandScale);
            float v[3];
            for (int d = 0; d < 3; ++d) v[d] = skyMyHa[side][d] - posBuf[tl][SLOT_PELVIS][d] * tlSc;
            toChar(yawOf(tl), v, touchWrist[side]);
        }
    }

    // 3. Evaluate post-BodyIK S_ent-scaled GTA FK & GTA anisotropic SDFs (with live MorphParams!) in shared scene frame
    float qPelvisPost[kMaxIkActors][4];
    float qHeadPost[kMaxIkActors][4];
    sdf::MorphParams actorMorphs[kMaxIkActors];
    for (int li = 0; li < localCount; ++li) {
        const int ai = actorMap[li];
        const ActorPoseSlot& a = st->actors[ai];
        readLiveMorphParams(ai, a.skelObj, actorMorphs[li]);
        const float bLift    = (ai >= 0 && ai < kMaxActors) ? g_actorBreastLift[ai].load(std::memory_order_relaxed) : 0.0f;
        const float bSqueeze = (ai >= 0 && ai < kMaxActors) ? std::clamp(g_actorBoobjobSqueeze[ai].load(std::memory_order_relaxed), 0.0f, 1.0f) : 0.0f;
        auto syncLiveBreasts = [&](sdf::FrameBodySdf& fSdf) {
            if (a.penis.isMale || !fSdf.hasBreasts()) return;
            float offCh[2][3] = {};
            if (!readLiveBreastOffChest(ai, a.skelObj, nowSec, offCh)) return;
            for (int pi = 0; pi < fSdf.count; ++pi) {
                if (fSdf.prims[pi].zone == sdf::ZONE_CHEST) {
                    const auto& ch = fSdf.prims[pi];
                    for (int s = 0; s < 2; ++s) {
                        float rw[3];
                        math::qrot(ch.qFwd, offCh[s], rw);
                        auto& br = fSdf.prims[fSdf.breastStartIdx + s];
                        for (int c = 0; c < 3; ++c) br.p0[c] = ch.p0[c] + rw[c];
                    }
                    break;
                }
            }
        };
        if (li == 0) {
            ContactPose myMoved{};
            std::memcpy(myMoved.rootPos,      myPose.rootPos,      12);
            std::memcpy(myMoved.rootRotDelta, myPose.rootRotDelta, 16);
            std::memcpy(myMoved.spine0Off,    myPose.spine0Off,    12);
            myMoved.hasSpine0Off = myPose.hasSpine0Off;
            myMoved.sourceRig    = myPose.sourceRig;
            for (uint32_t s = 0; s < ContactPose::kSlotCount; ++s) {
                std::memcpy(myMoved.qDelta[s], myPose.qDelta[s], 16);
                myMoved.hasSlot[s] = myPose.hasSlot[s];
            }
            myBodyIk.applyTo(myMoved);
            std::memcpy(qPelvisPost[0], myMoved.hasSlot[SLOT_PELVIS] ? myMoved.qDelta[SLOT_PELVIS] : myMoved.rootRotDelta, 16);
            std::memcpy(qHeadPost[0],   myMoved.hasSlot[SLOT_HEAD]   ? myMoved.qDelta[SLOT_HEAD]   : myMoved.rootRotDelta, 16);
            evalGtaContactFK(a, myMoved, posBuf[0]);
            sdf::buildGtaFrameSdf(a.contactRig.bodySdf, myMoved, posBuf[0], a.sceneLocalYawRad,
                                  a.entityScale, bLift, frameSdfs[0], bSqueeze, &actorMorphs[0]);
            syncLiveBreasts(frameSdfs[0]);
        } else {
            if (li != cachedPartnerLocal) {
                cachedPartnerPose = ContactPose{};
                sampleActorContactPoseAt(a, nowSec, cachedPartnerPose);
                cachedPartnerLocal = li;
            }
            if (bodyIkModeVal != 0u) {
                BodyIkDeltas dPt{};
                solveActorBodyIKCached(st, ai, nowSec, bodyIkModeVal, cachedPartnerPose, dPt);
                dPt.applyTo(cachedPartnerPose);
            }
            std::memcpy(qPelvisPost[li], cachedPartnerPose.hasSlot[SLOT_PELVIS] ? cachedPartnerPose.qDelta[SLOT_PELVIS] : cachedPartnerPose.rootRotDelta, 16);
            std::memcpy(qHeadPost[li],   cachedPartnerPose.hasSlot[SLOT_HEAD]   ? cachedPartnerPose.qDelta[SLOT_HEAD]   : cachedPartnerPose.rootRotDelta, 16);
            evalGtaContactFK(a, cachedPartnerPose, posBuf[li]);
            sdf::buildGtaFrameSdf(a.contactRig.bodySdf, cachedPartnerPose, posBuf[li], a.sceneLocalYawRad,
                                  a.entityScale, bLift, frameSdfs[li], bSqueeze, &actorMorphs[li]);
            syncLiveBreasts(frameSdfs[li]);
        }
    }

    for (int side = 0; side < 2; ++side) {
        if (!touchHand[side].ok) continue;
        const int            tl   = touchLocal[side];
        const ActorPoseSlot& body = st->actors[actorMap[tl]];
        const float bodySc  = (body.sceneScale > 0.25f) ? body.sceneScale : mySceneSc;
        const float bodyAct = (body.actorScale > 0.25f) ? body.actorScale : 1.0f;
        const float bodyEnt = (body.entityScale > 0.25f) ? body.entityScale : 1.0f;
        selftouch::Hand& h = touchHand[side];
        for (int f = 0; f < 5; ++f) {  // the marks live in the touched body's character axes
            reYaw(me.sceneLocalYawRad, yawOf(tl), h.skyTip[f]);
            reYaw(me.sceneLocalYawRad, yawOf(tl), h.gtaBase[f]);
            reYaw(me.sceneLocalYawRad, yawOf(tl), h.gtaTip[f]);
        }
        touchFit[side] = selftouch::aim(h, body.contactRig.touch, qPelvisAnim[tl], touchWrist[side], mySceneSc,
                                        bodySc * bodyAct, bodyEnt, &actorMorphs[tl]);
        if (touchFit[side] < 1e-4f) {
            h.ok = false;
            continue;
        }
        float wrist[3], w[3];
        selftouch::wristFromTips(h, wrist);
        toScene(yawOf(tl), wrist, w);
        for (int d = 0; d < 3; ++d) touchWrist[side][d] = w[d] + posBuf[tl][SLOT_PELVIS][d];
        for (int f = 0; f < 5; ++f) {  // back to our own axes for turnFingers (targets stay from the body's hips)
            reYaw(yawOf(tl), me.sceneLocalYawRad, h.gtaBase[f]);
            reYaw(yawOf(tl), me.sceneLocalYawRad, h.gtaTip[f]);
            reYaw(yawOf(tl), me.sceneLocalYawRad, h.target[f]);
        }
    }

    float ikHand[kMaxIkActors][2][3];
    float ikElbow[kMaxIkActors][2][3];
    float ikPalm[kMaxIkActors][2][3];
    for (int li = 0; li < localCount; ++li) {
        std::memcpy(ikHand[li][0],  posBuf[li][SLOT_L_HAND],   12);
        std::memcpy(ikHand[li][1],  posBuf[li][SLOT_R_HAND],   12);
        std::memcpy(ikElbow[li][0], posBuf[li][SLOT_L_FOREARM], 12);
        std::memcpy(ikElbow[li][1], posBuf[li][SLOT_R_FOREARM], 12);
        std::memcpy(ikPalm[li][0],  posBuf[li][CJOINT_L_PALM], 12);
        std::memcpy(ikPalm[li][1],  posBuf[li][CJOINT_R_PALM], 12);
    }

    auto curPos = [&](int ai, uint8_t jointIdx) -> const float* {
        if (jointIdx == SLOT_L_HAND)    return ikHand[ai][0];
        if (jointIdx == SLOT_R_HAND)    return ikHand[ai][1];
        if (jointIdx == SLOT_L_FOREARM) return ikElbow[ai][0];
        if (jointIdx == SLOT_R_FOREARM) return ikElbow[ai][1];
        if (jointIdx == CJOINT_L_PALM)  return ikPalm[ai][0];
        if (jointIdx == CJOINT_R_PALM)  return ikPalm[ai][1];
        return posBuf[ai][jointIdx];
    };

    float qClavScene[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    float qUArmScene[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    float qFArmScene[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};

    // Post-clavicle-assist reference FK arm for Actor 0 (consumed by Fix #4 pole-deflected re-solve!)
    float shUsed[2][3], elFkShifted[2][3], haFkShifted[2][3];
    for (int side = 0; side < 2; ++side) {
        std::memcpy(shUsed[side],      posBuf[0][side == 0 ? SLOT_L_UPPERARM : SLOT_R_UPPERARM], 12);
        std::memcpy(elFkShifted[side], posBuf[0][side == 0 ? SLOT_L_FOREARM  : SLOT_R_FOREARM],  12);
        std::memcpy(haFkShifted[side], posBuf[0][side == 0 ? SLOT_L_HAND     : SLOT_R_HAND],     12);
    }

    if (hasMyContact) {
        // 4. Identify symmetric mutual arm-to-arm pairs (w_me > 0.3 && w_pt > 0.3)
        int8_t mutualActor[kMaxIkActors][2];
        int8_t mutualSide[kMaxIkActors][2];
        for (int li = 0; li < kMaxIkActors; ++li) {
            mutualActor[li][0] = -1; mutualActor[li][1] = -1;
            mutualSide[li][0]  = -1; mutualSide[li][1]  = -1;
        }
        for (int ai = 0; ai < localCount; ++ai) {
            for (int side = 0; side < 2; ++side) {
                const int cntA = candCount[ai][side];
                if (cntA == 0) continue;
                bool found = false;
                for (int bi = 0; bi < localCount && !found; ++bi) {
                    if (bi == ai) continue;
                    for (int ps = 0; ps < 2; ++ps) {
                        float wMe = 0.0f;
                        for (int k = 0; k < cntA; ++k) {
                            const HandCand& c = cands[ai][side][k];
                            if (c.partnerLocal == bi && kPartnerSegs[c.segIdx].isArm &&
                                kPartnerSegs[c.segIdx].armSide == ps) {
                                wMe = std::max(wMe, c.w);
                            }
                        }
                        if (wMe <= 0.3f) continue;
                        float wPt = 0.0f;
                        const int cntB = candCount[bi][ps];
                        for (int k = 0; k < cntB; ++k) {
                            const HandCand& c = cands[bi][ps][k];
                            if (c.partnerLocal == ai && kPartnerSegs[c.segIdx].isArm &&
                                kPartnerSegs[c.segIdx].armSide == side) {
                                wPt = std::max(wPt, c.w);
                            }
                        }
                        if (wPt > 0.3f) {
                            mutualActor[ai][side] = static_cast<int8_t>(bi);
                            mutualSide[ai][side]  = static_cast<int8_t>(ps);
                            found = true;
                            break;
                        }
                    }
                }
            }
        }

        // Two palms holding each other meet halfway
        auto mutualPalmTarget = [&](int ai, int side, int bi, int ps, float sceneSc, float outPalm[3]) {
            const float* pA = posBuf[ai][side == 0 ? CJOINT_L_PALM : CJOINT_R_PALM];
            const float* pB = posBuf[bi][ps   == 0 ? CJOINT_L_PALM : CJOINT_R_PALM];
            for (int d = 0; d < 3; ++d) {
                outPalm[d] = 0.5f * (pA[d] + pB[d]) + 0.5f * (skyPalm[ai][side][d] - skyPalm[bi][ps][d]) * sceneSc;
            }
        };

        // 5. Softmax blended wrist target (tau = 0.008m, scaled by sceneScale ONLY since skyPos has actorScale)
        auto computeBlendedTarget = [&](int ai, int side, int mutBi, int mutPs,
                                        float outTgt[3], float& outW) -> bool {
            const int cnt = candCount[ai][side];
            if (!hasContact(ai, side)) return false;

            const float* pMyPalmFk  = posBuf[ai][side == 0 ? CJOINT_L_PALM : CJOINT_R_PALM];
            const float* pMyWristFk = posBuf[ai][side == 0 ? SLOT_L_HAND   : SLOT_R_HAND];
            const float  gtaPalmOff[3] = {
                pMyPalmFk[0] - pMyWristFk[0],
                pMyPalmFk[1] - pMyWristFk[1],
                pMyPalmFk[2] - pMyWristFk[2],
            };

            float minSc = 1e9f;
            for (int k = 0; k < cnt; ++k) {
                minSc = std::min(minSc, cands[ai][side][k].score);
            }

            constexpr float kInvTau = 1.0f / 0.008f;
            const float sceneSc = st->actors[actorMap[ai]].sceneScale;
            float num[3] = {0.0f, 0.0f, 0.0f};
            float den    = 0.0f;
            float wMax   = 0.0f;

            const bool anchorHeel = (ai == 0 && handIntents[side].mode == handik::MODE_HEEL_SPLAY);
            for (int k = 0; k < cnt; ++k) {
                const HandCand& c = cands[ai][side][k];
                const ContactSegDef& seg = kPartnerSegs[c.segIdx];
                const float alpha = c.w * std::exp(-(c.score - minSc) * kInvTau);
                float desWrist[3];

                if (mutBi >= 0 && c.partnerLocal == mutBi && seg.isArm && seg.armSide == mutPs) {
                    float desPalm[3];
                    mutualPalmTarget(ai, side, mutBi, mutPs, sceneSc, desPalm);
                    for (int d = 0; d < 3; ++d) desWrist[d] = desPalm[d] - gtaPalmOff[d];
                } else {
                    // A paired hand always works from FK (in pass 1 that is what curPos returns anyway)
                    const float* gA = (mutBi >= 0) ? posBuf[c.partnerLocal][seg.jA] : curPos(c.partnerLocal, seg.jA);
                    const float* gB = (mutBi >= 0) ? posBuf[c.partnerLocal][seg.jB] : curPos(c.partnerLocal, seg.jB);
                    const float oneMinusT = 1.0f - c.t;
                    for (int d = 0; d < 3; ++d) {
                        const float gCp = oneMinusT * gA[d] + c.t * gB[d];
                        // Heel-press + splayed fingers: anchor directly on HEEL (eliminates palm-length drift!)
                        desWrist[d] = anchorHeel ? (gCp + c.wOff[d] * sceneSc)
                                                 : (gCp + c.pOff[d] * sceneSc - gtaPalmOff[d]);
                    }
                }

                num[0] += alpha * desWrist[0];
                num[1] += alpha * desWrist[1];
                num[2] += alpha * desWrist[2];
                den    += alpha;
                wMax    = std::max(wMax, c.w);
            }

            if (den < 1e-8f || wMax < 1e-4f) {
                den = 1.0f;
                wMax = num[0] = num[1] = num[2] = 0.0f;
            }
            const float invDen = 1.0f / den;
            outTgt[0] = num[0] * invDen;
            outTgt[1] = num[1] * invDen;
            outTgt[2] = num[2] * invDen;
            outW      = wMax;

            // Baked contacts take over in proportion to their strength. The hand moves by w * (target - FK), so
            // mixing the weighted targets is continuous through every fade.
            float bSum = 0.0f, bNum[3] = {0.0f, 0.0f, 0.0f};
            for (int k = 0; k < bakedCount[ai][side]; ++k) {
                const BakedCand& c = baked[ai][side][k];
                const ContactSegDef& seg = kPartnerSegs[c.segIdx];
                float desWrist[3];
                if (c.breastSide >= 0 && frameSdfs[c.local].hasBreasts()) {
                    const float* bCtr = frameSdfs[c.local].prims[frameSdfs[c.local].breastStartIdx + c.breastSide].p0;
                    float desPalm[3];
                    for (int d = 0; d < 3; ++d) desPalm[d] = bCtr[d] + c.pOff[d] * sceneSc;
                    for (int d = 0; d < 3; ++d) desWrist[d] = desPalm[d] - gtaPalmOff[d];
                } else {
                    const float* gA = curPos(c.local, seg.jA);
                    const float* gB = curPos(c.local, seg.jB);
                    if (anchorHeel) {
                        for (int d = 0; d < 3; ++d) desWrist[d] = gA[d] + c.t * (gB[d] - gA[d]) + c.wOff[d] * sceneSc;
                    } else {
                        float desPalm[3];
                        for (int d = 0; d < 3; ++d) desPalm[d] = gA[d] + c.t * (gB[d] - gA[d]) + c.pOff[d] * sceneSc;
                        if (ai == 0 && touchHand[side].ok && isTouch(c, side)) {
                            for (int d = 0; d < 3; ++d) desPalm[d] += touchFit[side] * (touchWrist[side][d] + gtaPalmOff[d] - desPalm[d]);
                        }
                        if (seg.isArm) {  // the held hand holds back: meet halfway, as far as both tracks say so
                            float m = 0.0f;
                            for (int j = 0; j < bakedCount[c.local][seg.armSide]; ++j) {
                                const BakedCand& o = baked[c.local][seg.armSide][j];
                                if (o.local == ai && kPartnerSegs[o.segIdx].isArm && kPartnerSegs[o.segIdx].armSide == side) {
                                    m = std::max(m, std::min(c.w, o.w));
                                }
                            }
                            if (m > 0.0f) {
                                float mid[3];
                                mutualPalmTarget(ai, side, c.local, seg.armSide, sceneSc, mid);
                                for (int d = 0; d < 3; ++d) desPalm[d] += m * (mid[d] - desPalm[d]);
                            }
                        }
                        for (int d = 0; d < 3; ++d) desWrist[d] = desPalm[d] - gtaPalmOff[d];
                    }
                }
                for (int d = 0; d < 3; ++d) bNum[d] += c.w * desWrist[d];
                bSum += c.w;
            }
            if (bSum > 1e-4f) {
                const float b  = std::min(1.0f, bSum);
                const float wL = (1.0f - b) * wMax;
                outW = wL + b;
                for (int d = 0; d < 3; ++d) outTgt[d] = (wL * outTgt[d] + b * bNum[d] / bSum) / outW;
            }
            return outW >= 1e-4f;
        };

        auto solveOneArm = [&](int ai, int side, const float tgt[3], float w) {
            const ActorPoseSlot& a = st->actors[actorMap[ai]];
            const float S = (a.entityScale > 0.25f) ? a.entityScale : 1.0f;
            const float* pCl = posBuf[ai][side == 0 ? SLOT_L_CLAVICLE : SLOT_R_CLAVICLE];
            float pSh[3], pEl[3], pHa[3];
            std::memcpy(pSh, posBuf[ai][side == 0 ? SLOT_L_UPPERARM : SLOT_R_UPPERARM], 12);
            std::memcpy(pEl, posBuf[ai][side == 0 ? SLOT_L_FOREARM  : SLOT_R_FOREARM],  12);
            std::memcpy(pHa, posBuf[ai][side == 0 ? SLOT_L_HAND     : SLOT_R_HAND],     12);

            const float L1 = ((side == 0) ? a.contactRig.armLenL[0] : a.contactRig.armLenR[0]) * S;
            const float L2 = ((side == 0) ? a.contactRig.armLenL[1] : a.contactRig.armLenR[1]) * S;

            // Smooth clavicle reach assist (up to 8 deg when dist > 0.88 * (L1 + L2))
            float qDc[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            const float tBlend[3] = {
                pHa[0] + w * (tgt[0] - pHa[0]),
                pHa[1] + w * (tgt[1] - pHa[1]),
                pHa[2] + w * (tgt[2] - pHa[2]),
            };
            const float dRawVec[3] = {tBlend[0] - pSh[0], tBlend[1] - pSh[1], tBlend[2] - pSh[2]};
            const float dRaw = math::vlen(dRawVec);
            constexpr float kClavAssistRad = 8.0f * (3.14159265358979323846f / 180.0f);

            if (dRaw > 0.88f * (L1 + L2)) {
                const float needFrac = math::smoothstep(0.88f * (L1 + L2), 1.05f * (L1 + L2), dRaw);
                const float vClSh[3] = {pSh[0] - pCl[0], pSh[1] - pCl[1], pSh[2] - pCl[2]};
                const float vClT[3]  = {tBlend[0] - pCl[0], tBlend[1] - pCl[1], tBlend[2] - pCl[2]};
                float qFull[4];
                math::shortestArcQuat(vClSh, vClT, qFull);
                const float angRad = 2.0f * std::acos(std::clamp(std::fabs(qFull[3]), 0.0f, 1.0f));
                if (angRad > 1e-4f) {
                    const float tCl = std::min(1.0f, (kClavAssistRad * needFrac) / angRad);
                    const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                    qmath::slerp(idQ, qFull, tCl, qDc);
                    float rotClSh[3];
                    math::qrot(qDc, vClSh, rotClSh);
                    const float newSh[3] = {pCl[0] + rotClSh[0], pCl[1] + rotClSh[1], pCl[2] + rotClSh[2]};
                    const float shift[3] = {newSh[0] - pSh[0], newSh[1] - pSh[1], newSh[2] - pSh[2]};
                    for (int d = 0; d < 3; ++d) {
                        pSh[d]  = newSh[d];
                        pEl[d] += shift[d];
                        pHa[d] += shift[d];
                    }
                }
            }

            float nEl[3], nHa[3], qDu[4], qDf[4];
            solveTwoBoneArmIK(pSh, pEl, pHa, tgt, L1, L2, w, nEl, nHa, qDu, qDf);

            const float* fkPalm  = posBuf[ai][side == 0 ? CJOINT_L_PALM : CJOINT_R_PALM];
            const float* fkWrist = posBuf[ai][side == 0 ? SLOT_L_HAND   : SLOT_R_HAND];
            std::memcpy(ikElbow[ai][side], nEl, 12);
            std::memcpy(ikHand[ai][side],  nHa, 12);
            ikPalm[ai][side][0] = nHa[0] + (fkPalm[0] - fkWrist[0]);
            ikPalm[ai][side][1] = nHa[1] + (fkPalm[1] - fkWrist[1]);
            ikPalm[ai][side][2] = nHa[2] + (fkPalm[2] - fkWrist[2]);

            if (ai == 0) {
                std::memcpy(qClavScene[side], qDc, 16);
                std::memcpy(qUArmScene[side], qDu, 16);
                std::memcpy(qFArmScene[side], qDf, 16);
                std::memcpy(shUsed[side],      pSh, 12);
                std::memcpy(elFkShifted[side], pEl, 12);
                std::memcpy(haFkShifted[side], pHa, 12);
            }
        };

        // 6. Pass 1: non-arm dominant targets + symmetric mutual arm-arm pairs
        float p1Tgt[kMaxIkActors][2][3];
        float p1W[kMaxIkActors][2]   = {};
        bool  hasP1[kMaxIkActors][2] = {};

        for (int ai = 0; ai < localCount; ++ai) {
            for (int side = 0; side < 2; ++side) {
                if (!hasContact(ai, side)) continue;
                if (mutualActor[ai][side] >= 0) {
                    if (computeBlendedTarget(ai, side, mutualActor[ai][side], mutualSide[ai][side],
                                             p1Tgt[ai][side], p1W[ai][side])) {
                        hasP1[ai][side] = true;
                    }
                } else if (!domIsArm[ai][side] || bakedCount[ai][side] > 0) {  // baked: solving order never flips
                    if (computeBlendedTarget(ai, side, -1, -1, p1Tgt[ai][side], p1W[ai][side])) {
                        hasP1[ai][side] = true;
                    }
                }
            }
        }
        for (int ai = 0; ai < localCount; ++ai) {
            for (int side = 0; side < 2; ++side) {
                if (hasP1[ai][side]) {
                    solveOneArm(ai, side, p1Tgt[ai][side], p1W[ai][side]);
                }
            }
        }

        // 7. Pass 2: non-mutual hands that target/blend any partner forearm/hand (reads Pass-1 updated positions!)
        for (int ai = 0; ai < localCount; ++ai) {
            for (int side = 0; side < 2; ++side) {
                const int cnt = candCount[ai][side];
                // A baked contact on an arm follows where pass 1 left that arm (also for hands paired above)
                bool bakedOnArm = false;
                for (int k = 0; k < bakedCount[ai][side]; ++k) {
                    const ContactSegDef& seg = kPartnerSegs[baked[ai][side][k].segIdx];
                    bakedOnArm |= seg.isArm || seg.jB == SLOT_L_FOREARM || seg.jB == SLOT_R_FOREARM;
                }
                const int mutBi = mutualActor[ai][side];
                if (!hasContact(ai, side) || (mutBi >= 0 && !bakedOnArm)) continue;
                bool anyArm = bakedOnArm || !hasP1[ai][side];
                if (!anyArm) {
                    for (int k = 0; k < cnt; ++k) {
                        if (cands[ai][side][k].isArm != 0u) {
                            anyArm = true;
                            break;
                        }
                    }
                }
                if (anyArm) {
                    float tgt[3], w = 0.0f;
                    if (computeBlendedTarget(ai, side, mutBi, mutualSide[ai][side], tgt, w)) {
                        solveOneArm(ai, side, tgt, w);
                    }
                }
            }
        }
    }

    // Refresh partner arm SDF capsules with post-Pass-1/2 IK arm positions (0 stale arm collision lag!)
    for (int li = 1; li < localCount; ++li) {
        frameSdfs[li].updateArms(posBuf[li][SLOT_L_UPPERARM], ikElbow[li][0], ikHand[li][0],
                                 posBuf[li][SLOT_R_UPPERARM], ikElbow[li][1], ikHand[li][1]);
    }

    // 7b. Prepare clothed selftouch finger deltas (in scene space) + invoke noinline Anisotropic Body SDF
    //     & Partial-Contact Hand/Finger solver (Step 4).
    const bool hasYaw = std::fabs(me.sceneLocalYawRad) > 1e-5f;
    float qYaw[4]    = {0.0f, 0.0f, 0.0f, 1.0f};
    float qYawInv[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    if (hasYaw) {
        const float half = 0.5f * me.sceneLocalYawRad;
        qYaw[2]    = std::sin(half);
        qYaw[3]    = std::cos(half);
        qYawInv[2] = -qYaw[2];
        qYawInv[3] =  qYaw[3];
    }

    float openLoopWrist[2][3] = {
        {ikHand[0][0][0], ikHand[0][0][1], ikHand[0][0][2]},
        {ikHand[0][1][0], ikHand[0][1][1], ikHand[0][1][2]},
    };
    bool hasOpenLoopWrist[2] = {false, false};
    // ═══ ONE-WAY INFORMATION BARRIER (V7.3 Zero-Feedback-Loop DAG!) ═══
    // Compute Actor 0's Open-Loop Pre-Shaft-IK Authored Hand Grip Descriptor in hip-local frame
    // STRICTLY BEFORE Step 7c (solveShaftHandsPass) & Step 7d! Neither shaft hand IK nor penis aim
    // ever writes back to this descriptor -> mathematically zero closed-loop drift!
    if (outOpenLoopGrip) {
        const float S0Grip = (me.entityScale > 0.25f) ? me.entityScale : 1.0f;
        const float hipMid0[3] = {
            0.5f * (posBuf[0][SLOT_L_THIGH][0] + posBuf[0][SLOT_R_THIGH][0]),
            0.5f * (posBuf[0][SLOT_L_THIGH][1] + posBuf[0][SLOT_R_THIGH][1]),
            0.5f * (posBuf[0][SLOT_L_THIGH][2] + posBuf[0][SLOT_R_THIGH][2]),
        };
        float qPelvScene0[4], qPelvScene0Inv[4];
        if (hasYaw) {
            math::qmul(qYaw, qPelvisPost[0], qPelvScene0);
            qmath::normalize(qPelvScene0);
        } else {
            std::memcpy(qPelvScene0, qPelvisPost[0], 16);
        }
        math::qconj(qPelvScene0, qPelvScene0Inv);

        bool anyMaleHjOrOral = false;
        for (int li = 0; li < localCount; ++li) {
            const ActorPoseSlot& cand = st->actors[actorMap[li]];
            const PenisTargetMode pm = cand.facial.penisTargetMode;
            if (cand.penis.hasPenis && cand.penis.sosBend > -10 &&
                (pm == PenisTargetMode::Oral || pm == PenisTargetMode::Handjob)) {
                anyMaleHjOrOral = true;
                break;
            }
        }

        for (int side = 0; side < 2; ++side) {
            float bestBkW = 0.0f;
            int8_t bestBkMale = -1;
            for (int k = 0; k < bakedCount[0][side]; ++k) {
                if ((baked[0][side][k].flags & contacts::CF_SHAFT_GRIP) != 0 && baked[0][side][k].w > bestBkW) {
                    bestBkW = baked[0][side][k].w;
                    const int liTgt = baked[0][side][k].local;
                    if (liTgt >= 0 && liTgt < localCount) bestBkMale = static_cast<int8_t>(actorMap[liTgt]);
                }
            }

            // Strictly acyclic body-SDF-only wrist clearance (matches runHandAntiClip against ZONE_THIGH/TORSO
            // without ever reading penis spline or Step 7c outputs!). Eliminates 40mm ghost-cavity divergence
            // when a stroking wrist skims the actor's own thigh (e.g. AnubsMmfYoke-5/-6 bottom stroke).
            float openWrist[3] = {ikHand[0][side][0], ikHand[0][side][1], ikHand[0][side][2]};
            if ((bestBkW > 0.25f || anyMaleHjOrOral) && me.contactRig.handRig.valid[side]) {
                const int hSlot = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
                float qHAuth[4], vP[3], vR[3], vU[3];
                sdf::sceneSlotQuat(myPose, me.sceneLocalYawRad, hSlot, qHAuth);
                math::qrot(qHAuth, me.contactRig.handRig.palmCenter[side], vP);
                math::qrot(qHAuth, me.contactRig.handRig.mcpOff[side][1],  vR);
                math::qrot(qHAuth, me.contactRig.handRig.mcpOff[side][4],  vU);
                const float rHeel = handik::kHeelRadius * S0Grip;
                const float rPalm = handik::kPalmRadius * S0Grip;
                const float rMcp  = handik::kMcpRadius  * S0Grip;
                const float hRad[4] = {rHeel, rPalm, rMcp, rMcp};
                const float* shPos = (side == 0) ? shUsed[0] : shUsed[1];
                const float* aLen  = (side == 0) ? me.contactRig.armLenL : me.contactRig.armLenR;
                const float  maxR  = (aLen[0] + aLen[1]) * S0Grip * 0.985f;
                for (int it = 0; it < 5; ++it) {
                    const float pts[4][3] = {
                        {openWrist[0], openWrist[1], openWrist[2]},
                        {openWrist[0] + vP[0] * S0Grip, openWrist[1] + vP[1] * S0Grip, openWrist[2] + vP[2] * S0Grip},
                        {openWrist[0] + vR[0] * S0Grip, openWrist[1] + vR[1] * S0Grip, openWrist[2] + vR[2] * S0Grip},
                        {openWrist[0] + vU[0] * S0Grip, openWrist[1] + vU[1] * S0Grip, openWrist[2] + vU[2] * S0Grip},
                    };
                    float push[3] = {0.0f, 0.0f, 0.0f};
                    for (int bi = 0; bi < localCount; ++bi) {
                        const bool isSelf    = (bi == 0);
                        const bool skipPubis = isMaleLocal[bi];
                        float gW[3] = {0.0f, 1.0f, 0.0f}, indW = 0.002f;
                        const float dW = frameSdfs[bi].eval(pts[0], isSelf, skipPubis, gW, nullptr, &indW);
                        float bestPen = std::max(0.0f, (hRad[0] - 0.45f * indW + 0.0015f) - dW);
                        float bestDir[3] = {gW[0], gW[1], gW[2]};
                        for (int li = 1; li < 4; ++li) {
                            float g[3], ind = 0.002f;
                            uint8_t z = 0;
                            const float d = frameSdfs[bi].eval(pts[li], isSelf, skipPubis, g, &z, &ind);
                            const float pen = (hRad[li] - 0.45f * ind + 0.0015f) - d;
                            const bool isThinLimb = (z == sdf::ZONE_ARM || z == sdf::ZONE_CALF);
                            if (pen > bestPen) {
                                bestPen = pen;
                                if (isThinLimb && dW > d + 0.010f && math::vdot(g, gW) < 0.0f) {
                                    std::memcpy(bestDir, gW, 12);
                                } else {
                                    std::memcpy(bestDir, g, 12);
                                }
                            }
                        }
                        if (bestPen > 0.0005f) {
                            const float damp = (it >= 3) ? 0.65f : 1.0f;
                            const float mag  = std::min(0.110f, bestPen * damp) * 0.85f;
                            for (int c = 0; c < 3; ++c) push[c] += bestDir[c] * mag;
                        }
                    }
                    if (math::vlen(push) < 0.0005f) break;
                    handik::softSaturateVec3(push, 0.045f * S0Grip, push);
                    float nextW[3] = {openWrist[0] + push[0], openWrist[1] + push[1], openWrist[2] + push[2]};
                    if (maxR > 0.1f) {
                        const float rV[3] = {nextW[0] - shPos[0], nextW[1] - shPos[1], nextW[2] - shPos[2]};
                        const float rLen  = math::vlen(rV);
                        if (rLen > maxR && rLen > 1e-4f) {
                            const float s = maxR / rLen;
                            for (int c = 0; c < 3; ++c) nextW[c] = shPos[c] + rV[c] * s;
                        }
                    }
                    std::memcpy(openWrist, nextW, 12);
                }
                const float owDisp[3] = {
                    openWrist[0] - ikHand[0][side][0],
                    openWrist[1] - ikHand[0][side][1],
                    openWrist[2] - ikHand[0][side][2],
                };
                if (math::vlen(owDisp) > 0.0005f) {
                    std::memcpy(openLoopWrist[side], openWrist, 12);
                    hasOpenLoopWrist[side] = true;
                }
            }

            penisgrip::HandGripDescriptor tmpScene{};
            penisgrip::HipLocalGripDescriptor hipDesc{};
            if (penisgrip::evalAuthoredHandGrip(me.contactRig.handRig, myPose, side,
                                                openWrist, me.sceneLocalYawRad, S0Grip,
                                                tmpScene, hipMid0, qPelvScene0Inv, &hipDesc)) {
                hipDesc.wBreastCup   = handIntents[side].wBreastCup;
                hipDesc.bodyRestFlag = (handIntents[side].mode == handik::MODE_HEEL_SPLAY &&
                                        handIntents[side].wMode[handik::MODE_HEEL_SPLAY] > 0.55f) ? 1u : 0u;
                hipDesc.bakedShaftW       = bestBkW;
                hipDesc.bakedShaftMaleIdx = bestBkMale;
                outOpenLoopGrip[side]     = hipDesc;
            }
        }
    }

    float touchHold[2] = {0.0f, 0.0f};
    bool  hasTouchFingers[2] = {false, false};
    float touchFingerScene[2][5][4];
    for (int side = 0; side < 2; ++side) {
        for (int f = 0; f < 5; ++f) {
            touchFingerScene[side][f][0] = touchFingerScene[side][f][1] = touchFingerScene[side][f][2] = 0.0f;
            touchFingerScene[side][f][3] = 1.0f;
        }
        if (!touchHand[side].ok) continue;
        touchHold[side] = std::clamp(touchW[side] * touchFit[side], 0.0f, 1.0f);
        float v[3], wrist[3];
        for (int d = 0; d < 3; ++d) v[d] = ikHand[0][side][d] - posBuf[touchLocal[side]][SLOT_PELVIS][d];
        toChar(me.sceneLocalYawRad, v, wrist);
        float qLocal[5][4];
        for (int f = 0; f < 5; ++f) { qLocal[f][0] = qLocal[f][1] = qLocal[f][2] = 0.0f; qLocal[f][3] = 1.0f; }
        selftouch::turnFingers(touchHand[side], wrist, touchHold[side], qLocal);
        for (int f = 0; f < 5; ++f) {
            if (hasYaw) {
                float tmp[4];
                math::qmul(qYaw, qLocal[f], tmp);
                math::qmul(tmp, qYawInv, touchFingerScene[side][f]);
                qmath::normalize(touchFingerScene[side][f]);
            } else {
                std::memcpy(touchFingerScene[side][f], qLocal[f], 16);
            }
        }
        hasTouchFingers[side] = true;
    }

    float qHandScene[2][4];
    float qFingerScene[2][5][3][4];
    for (int side = 0; side < 2; ++side) {
        qHandScene[side][0] = qHandScene[side][1] = qHandScene[side][2] = 0.0f; qHandScene[side][3] = 1.0f;
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                qFingerScene[side][f][j][0] = qFingerScene[side][f][j][1] = qFingerScene[side][f][j][2] = 0.0f;
                qFingerScene[side][f][j][3] = 1.0f;
            }
        }
    }
    const float S0 = (me.entityScale > 0.25f) ? me.entityScale : 1.0f;
    const float armLen0[2][2] = {
        {me.contactRig.armLenL[0] * S0, me.contactRig.armLenL[1] * S0},
        {me.contactRig.armLenR[0] * S0, me.contactRig.armLenR[1] * S0},
    };
    bool isShaftHand[2] = {false, false};
    auto solveArmWrap = [&](const float sh[3], const float el[3], const float ha[3], const float tgt[3],
                            float l1, float l2, float w, float oEl[3], float oHa[3], float oQU[4], float oQF[4],
                            const float* pole) {
        float* lpPtr = nullptr;
        if (ioTemporal) {
            // Identify which hand matches this shoulder (exact pointer or tiny dist check)
            const float dL = (sh[0] - shUsed[0][0])*(sh[0] - shUsed[0][0]) +
                             (sh[1] - shUsed[0][1])*(sh[1] - shUsed[0][1]) +
                             (sh[2] - shUsed[0][2])*(sh[2] - shUsed[0][2]);
            const float dR = (sh[0] - shUsed[1][0])*(sh[0] - shUsed[1][0]) +
                             (sh[1] - shUsed[1][1])*(sh[1] - shUsed[1][1]) +
                             (sh[2] - shUsed[1][2])*(sh[2] - shUsed[1][2]);
            lpPtr = ioTemporal->hand[(dR < dL) ? 1 : 0].lastPoleDir;
        }
        solveTwoBoneArmIK(sh, el, ha, tgt, l1, l2, w, oEl, oHa, oQU, oQF, pole, lpPtr);
    };

    float shaftAxisScene[2][3] = {{0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
    float qFingerRelScene[2][5][3][4];
    bool  hasShaftRel[2] = {false, false};
    for (int s = 0; s < 2; ++s) {
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                qFingerRelScene[s][f][j][0] = 0.0f; qFingerRelScene[s][f][j][1] = 0.0f;
                qFingerRelScene[s][f][j][2] = 0.0f; qFingerRelScene[s][f][j][3] = 1.0f;
            }
        }
    }
    // 7c. Step 5 Deformable Aggregate Solver: Two-Handed BJ / HJ Non-Overlapping Shaft Coordinator
    //     + Circumscribed Tangent-Chain Finger Wrap (evaluated deterministically from analytic 6-bone shaft spline!)
    //     Supports per-hand male assignment (MMF 2-male double BJ/HJ) AND universal multi-mouth lip clearance!
    // Collect live erect penis shaft colliders for ALL active male actors so even non-shaft hands never clip!
    handik::ShaftCollider sceneShafts[2]{};
    int sceneShaftCount = 0;
    shaftik::ShaftSpline activeShaftSpl[2]{};
    if (shaftik::g_enableShaftHandIK.load(std::memory_order_relaxed)) {
        auto buildMaleShaftSpline = [&](int maleLocal, shaftik::ShaftSpline& outSpl) -> bool {
            if (maleLocal < 0 || maleLocal >= localCount) return false;
            const int mAi = actorMap[maleLocal];
            const ActorPoseSlot& mSlot = st->actors[mAi];
            if (!mSlot.penis.hasPenis || !mSlot.penis.hasAnalyticFrame || mSlot.penis.sosBend <= -10) return false;
            const float mHip[3] = {
                0.5f * (posBuf[maleLocal][SLOT_L_THIGH][0] + posBuf[maleLocal][SLOT_R_THIGH][0]),
                0.5f * (posBuf[maleLocal][SLOT_L_THIGH][1] + posBuf[maleLocal][SLOT_R_THIGH][1]),
                0.5f * (posBuf[maleLocal][SLOT_L_THIGH][2] + posBuf[maleLocal][SLOT_R_THIGH][2]),
            };

            float baseShift[3] = {0.0f, 0.0f, 0.0f};
            float segP[6], segY[6], segL[6], girth[3] = {kErectGirthScale[0], kErectGirthScale[1], kErectGirthScale[2]};
            float erect = 1.0f;
            bool gotApplied = false;
            if (mAi >= 0 && mAi < kMaxActors && g_oralAim[mAi].skelObj == mSlot.skelObj) {
                const OralAimState& oa = g_oralAim[mAi];
                for (int att = 0; att < 2 && !gotApplied; ++att) {
                    const uint32_t s0 = oa.splineSeq.load(std::memory_order_acquire);
                    if ((s0 & 1u) != 0u || s0 == 0u) continue;
                    std::memcpy(baseShift, oa.appliedBaseShiftPar, sizeof(baseShift));
                    std::memcpy(segP,      oa.appliedSegPitch,     sizeof(segP));
                    std::memcpy(segY,      oa.appliedSegYaw,       sizeof(segY));
                    std::memcpy(segL,      oa.appliedLenMult,      sizeof(segL));
                    std::memcpy(girth,     oa.appliedGirth,        sizeof(girth));
                    erect = oa.appliedErect;
                    std::atomic_thread_fence(std::memory_order_acquire);
                    if (oa.splineSeq.load(std::memory_order_acquire) == s0 && erect > 0.05f) gotApplied = true;
                }
            }
            if (!gotApplied) {
                constexpr float kD2R = 3.14159265358979323846f / 180.0f;
                const float basePitch = std::clamp(static_cast<float>(mSlot.penis.sosBend), -9.0f, 9.0f) * 8.0f + 5.0f;
                const float aimP = (mAi >= 0 && mAi < kMaxActors && g_oralAim[mAi].skelObj == mSlot.skelObj)
                                       ? g_oralAim[mAi].pitchDeltaDeg : 0.0f;
                const float aimY = (mAi >= 0 && mAi < kMaxActors && g_oralAim[mAi].skelObj == mSlot.skelObj)
                                       ? g_oralAim[mAi].yawRad : 0.0f;
                const float totP = std::clamp(basePitch + aimP, -86.0f, 96.0f);
                segP[0] = (90.0f + kErectBendFrac[0] * totP) * kD2R;
                segP[1] = (kErectBendFrac[1] * totP) * kD2R;
                segP[2] = (kErectBendFrac[2] * totP) * kD2R;
                segP[3] = (kErectBendFrac[3] * totP) * kD2R;
                segP[4] = 0.0f; segP[5] = 0.0f;
                segY[0] = aimY * 0.76f; segY[1] = aimY * 0.14f; segY[2] = aimY * 0.07f; segY[3] = aimY * 0.03f;
                segY[4] = 0.0f; segY[5] = 0.0f;
                segL[0] = 1.0f;
                for (int k = 1; k < 6; ++k) segL[k] = kErectShaftLenMult;
                erect = 1.0f;
            }
            return shaftik::buildAnalyticShaftSpline(mSlot.penis, mHip, qPelvisPost[maleLocal],
                                                     mSlot.sceneLocalYawRad, mSlot.entityScale,
                                                     segP, segY, segL, erect, girth, outSpl, baseShift);
        };

        for (int li = 0; li < localCount && sceneShaftCount < 2; ++li) {
            shaftik::ShaftSpline tmpSpl{};
            if (buildMaleShaftSpline(li, tmpSpl)) {
                shaftik::toShaftCollider(tmpSpl, sceneShafts[sceneShaftCount++]);
            }
        }

        bool anyOralOrHjInScene = false;
        for (int li = 0; li < localCount; ++li) {
            const ActorPoseSlot& cand = st->actors[actorMap[li]];
            const PenisTargetMode pm = cand.facial.penisTargetMode;
            if (pm == PenisTargetMode::Oral || pm == PenisTargetMode::Handjob || cand.facial.isGivingOral) {
                anyOralOrHjInScene = true;
                break;
            }
        }

        // Pick best active male shaft partner PER HAND (side 0 = L, side 1 = R) so MMF double-BJ/HJ works cleanly!
        const int myAi = actorMap[0];
        int   bestMaleForHand[2] = {-1, -1};
        float bestScoreForHand[2]= {1e9f, 1e9f};
        float bakedForMale[kMaxIkActors][2] = {};
        bool  explForMale[kMaxIkActors]     = {};

        for (int li = 0; li < localCount; ++li) {
            const int ai = actorMap[li];
            const ActorPoseSlot& cand = st->actors[ai];
            if (!cand.penis.hasPenis || !cand.penis.hasAnalyticFrame || cand.penis.sosBend <= -10) continue;
            const PenisTargetMode pm = cand.facial.penisTargetMode;
            const bool expl = (pm == PenisTargetMode::Oral || pm == PenisTargetMode::Handjob);
            explForMale[li] = expl || (anyOralOrHjInScene && li >= 1);
            bool mgHand[2] = {false, false};
            if (ai >= 0 && ai < kMaxActors && g_oralAim[ai].skelObj == cand.skelObj && myAi >= 0 && myAi < 8) {
                const uint16_t gm = g_oralAim[ai].gripMask;
                mgHand[0] = (gm & (1u << (myAi * 2 + 0))) != 0u;
                mgHand[1] = (gm & (1u << (myAi * 2 + 1))) != 0u;
            }
            for (int side = 0; side < 2; ++side) {
                for (int k = 0; k < bakedCount[0][side]; ++k) {
                    if (baked[0][side][k].local == li && (baked[0][side][k].flags & contacts::CF_SHAFT_GRIP) != 0) {
                        bakedForMale[li][side] = std::max(bakedForMale[li][side], baked[0][side][k].w);
                    }
                }
            }
            if (!explForMale[li] && bakedForMale[li][0] < 0.25f && bakedForMale[li][1] < 0.25f && !mgHand[0] && !mgHand[1]) continue;
            if (li == 0 && pm != PenisTargetMode::Handjob && bakedForMale[li][0] < 0.25f && bakedForMale[li][1] < 0.25f && !mgHand[0] && !mgHand[1]) continue;

            const float* mp = posBuf[li][SLOT_PELVIS];
            for (int side = 0; side < 2; ++side) {
                const float dv[3] = {ikHand[0][side][0] - mp[0], ikHand[0][side][1] - mp[1], ikHand[0][side][2] - mp[2]};
                const float d = math::vlen(dv);
                const float maxD = (expl || bakedForMale[li][side] > 0.25f || mgHand[side]) ? 0.55f : 0.42f;
                if (d >= maxD) continue;
                const float score = d - ((bakedForMale[li][side] > 0.25f) ? 0.25f : 0.0f)
                                      - (mgHand[side] ? 0.25f : 0.0f)
                                      - ((me.facial.isGivingOral && me.facial.oralTargetIdx == ai) ? 0.18f : 0.0f)
                                      - ((li >= 1) ? 0.12f : 0.0f);
                if (score < bestScoreForHand[side]) {
                    bestScoreForHand[side] = score;
                    bestMaleForHand[side]  = li;
                }
            }
        }

        // Precompute live scene-space mouth positions for ALL local actors (including oi == 0, own mouth!)
        float allMouthPos[kMaxIkActors][3] = {};
        bool  hasActorMouth[kMaxIkActors]  = {};
        for (int oi = 0; oi < localCount; ++oi) {
            const ActorPoseSlot& oSlot = st->actors[actorMap[oi]];
            float qHdScene[4];
            if (std::fabs(oSlot.sceneLocalYawRad) > 1e-5f) {
                const float h = 0.5f * oSlot.sceneLocalYawRad;
                const float qY[4] = {0.0f, 0.0f, std::sin(h), std::cos(h)};
                math::qmul(qY, qHeadPost[oi], qHdScene);
                qmath::normalize(qHdScene);
            } else {
                std::memcpy(qHdScene, qHeadPost[oi], 16);
            }
            const float oS = (oSlot.entityScale > 0.25f) ? oSlot.entityScale : 1.0f;
            const float mRel[3] = {
                oSlot.contactRig.mouthRelHead[0] * oS,
                oSlot.contactRig.mouthRelHead[1] * oS,
                oSlot.contactRig.mouthRelHead[2] * oS,
            };
            float mRot[3];
            math::qrot(qHdScene, mRel, mRot);
            for (int d = 0; d < 3; ++d) allMouthPos[oi][d] = posBuf[oi][SLOT_HEAD][d] + mRot[d];
            hasActorMouth[oi] = true;
        }

        auto runForMale = [&](int maleLocal, uint8_t handMask) {
            if (maleLocal < 0 || handMask == 0u) return;
            shaftik::ShaftSpline spl{};
            if (!buildMaleShaftSpline(maleLocal, spl)) return;

            // Collect ALL non-male-self mouths (including own mouth oi==0, regardless of isGivingOral!)
            float mouthPts[kMaxIkActors][3];
            int   mouthCount = 0;
            for (int oi = 0; oi < localCount; ++oi) {
                if (oi == maleLocal || !hasActorMouth[oi]) continue;
                std::memcpy(mouthPts[mouthCount++], allMouthPos[oi], 12);
            }

            bool maleGrippingHand[2] = {false, false};
            const int mAi = actorMap[maleLocal];
            if (mAi >= 0 && mAi < kMaxActors && g_oralAim[mAi].skelObj == st->actors[mAi].skelObj && myAi >= 0 && myAi < 8) {
                const uint16_t gm = g_oralAim[mAi].gripMask;
                maleGrippingHand[0] = (gm & (1u << (myAi * 2 + 0))) != 0u;
                maleGrippingHand[1] = (gm & (1u << (myAi * 2 + 1))) != 0u;
            }

            // Seed shaft-hand pass from the EXACT same acyclic body-SDF-cleared wrist used by openLoopGrip
            // so resCenter doesn't drag the wrist back into ZONE_THIGH before runHandAntiClip runs!
            float savedEl[2][3], savedHa[2][3], savedQU[2][4], savedQF[2][4];
            bool  seeded[2] = {false, false};
            for (int s = 0; s < 2; ++s) {
                if ((handMask & (1u << s)) == 0u || !hasOpenLoopWrist[s]) continue;
                std::memcpy(savedEl[s], ikElbow[0][s],  12);
                std::memcpy(savedHa[s], ikHand[0][s],   12);
                std::memcpy(savedQU[s], qUArmScene[s],  16);
                std::memcpy(savedQF[s], qFArmScene[s],  16);
                const float pole[3] = {
                    ikElbow[0][s][0] - shUsed[s][0],
                    ikElbow[0][s][1] - shUsed[s][1],
                    ikElbow[0][s][2] - shUsed[s][2],
                };
                float nEl[3], nHa[3], qU[4], qF[4];
                solveArmWrap(shUsed[s], elFkShifted[s], haFkShifted[s],
                             openLoopWrist[s], armLen0[s][0], armLen0[s][1], 1.0f, nEl, nHa, qU, qF, pole);
                std::memcpy(ikElbow[0][s], nEl, 12);
                std::memcpy(ikHand[0][s],  nHa, 12);
                std::memcpy(qUArmScene[s], qU,  16);
                std::memcpy(qFArmScene[s], qF,  16);
                seeded[s] = true;
            }

            shaftik::solveShaftHandsPass(
                myPose, me.contactRig.handRig, me.sceneLocalYawRad, me.entityScale,
                spl, mouthPts, mouthCount, bakedForMale[maleLocal], explForMale[maleLocal], handMask,
                shUsed, elFkShifted, haFkShifted, armLen0,
                frameSdfs, localCount, isMaleLocal,
                isShaftHand, ikElbow[0], ikHand[0], qUArmScene, qFArmScene, qHandScene, qFingerScene,
                solveArmWrap, shaftAxisScene, ioTemporal, stepDt, qFingerRelScene, maleGrippingHand);
            for (int s = 0; s < 2; ++s) {
                if (seeded[s] && !isShaftHand[s]) {
                    std::memcpy(ikElbow[0][s], savedEl[s], 12);
                    std::memcpy(ikHand[0][s],  savedHa[s], 12);
                    std::memcpy(qUArmScene[s], savedQU[s], 16);
                    std::memcpy(qFArmScene[s], savedQF[s], 16);
                }
                if (isShaftHand[s] && (handMask & (1u << s)) != 0u) {
                    hasShaftRel[s] = true;
                    activeShaftSpl[s] = spl;
                }
            }
        };

        // Pick best active male shaft partner PER HAND with Schmitt hysteresis (30 mm margin, 0.12 s dwell!)
        if (ioTemporal) {
            for (int side = 0; side < 2; ++side) {
                handik::HandTemporalState& ht = ioTemporal->hand[side];
                const int curL = ht.lockedMaleActor;
                const int cand = bestMaleForHand[side];
                if (curL >= 0 && curL < localCount && cand >= 0 && cand != curL) {
                    const float* mpL = posBuf[curL][SLOT_PELVIS];
                    const float dvL[3] = {ikHand[0][side][0]-mpL[0], ikHand[0][side][1]-mpL[1], ikHand[0][side][2]-mpL[2]};
                    const float scL = math::vlen(dvL);
                    if (bestScoreForHand[side] >= scL - 0.030f) {
                        ht.candMaleActor = -1; ht.candMaleDwell = 0.0f;
                        bestMaleForHand[side] = curL;
                    } else if (stepDt > 1e-4f) {
                        if (ht.candMaleActor == cand) ht.candMaleDwell += stepDt;
                        else { ht.candMaleActor = static_cast<int8_t>(cand); ht.candMaleDwell = stepDt; }
                        if (ht.candMaleDwell >= 0.12f) { ht.lockedMaleActor = static_cast<int8_t>(cand); ht.candMaleDwell = 0.0f; }
                        else bestMaleForHand[side] = curL;
                    }
                } else {
                    ht.lockedMaleActor = static_cast<int8_t>(cand);
                    ht.candMaleActor = -1; ht.candMaleDwell = 0.0f;
                }
            }
        }
        if (bestMaleForHand[0] >= 0 && bestMaleForHand[0] == bestMaleForHand[1]) {
            runForMale(bestMaleForHand[0], 0x3u);
        } else {
            if (bestMaleForHand[0] >= 0) runForMale(bestMaleForHand[0], 0x1u);
            if (bestMaleForHand[1] >= 0) runForMale(bestMaleForHand[1], 0x2u);
        }
    }

    const float (*relPassPtr)[5][3][4] = (hasShaftRel[0] || hasShaftRel[1]) ? qFingerRelScene : nullptr;
    handik::LiveHandDiagHand* diagHandPtr = nullptr;
    if (g_liveDiagState.load(std::memory_order_acquire) == 1 &&
        actorIdx >= 0 && actorIdx < kMaxActors && !me.penis.isMale) {
        g_liveDiagSnap.actors[actorIdx].sceneLocalYawRad = me.sceneLocalYawRad;
        g_liveDiagSnap.actors[actorIdx].entityScale      = me.entityScale;
        g_liveDiagSnap.actors[actorIdx].isMale           = me.penis.isMale;
        diagHandPtr = g_liveDiagSnap.actors[actorIdx].hand;
    }
    handik::solveHandSdfAndFingersPass(
        myPose, me.contactRig.handRig, me.sceneLocalYawRad, me.entityScale,
        shUsed, elFkShifted, haFkShifted, armLen0,
        handIntents, frameSdfs, localCount, isMaleLocal,
        touchHold, hasTouchFingers, touchFingerScene, isShaftHand,
        ikElbow[0], ikHand[0], qUArmScene, qFArmScene, qHandScene, qFingerScene,
        solveArmWrap, shaftAxisScene, ioTemporal, stepDt, relPassPtr,
        sceneShafts, sceneShaftCount, diagHandPtr);

    // 7c-post. Finalize gripping shaft hands AFTER body-SDF anti-clipping & wrist ROM clamp!
    //          Ensures runHandAntiClip can NEVER push a gripping palm back into the shaft, and guarantees
    //          solveSymmetricApertureWrap evaluates at the EXACT final wrist/hand pose (PIP >= 22 deg, 0mm clip!).
    for (int side = 0; side < 2; ++side) {
        if (!isShaftHand[side] || !activeShaftSpl[side].valid) continue;
        const float S = (me.entityScale > 0.25f) ? me.entityScale : 1.0f;
        float adjHa[3] = {ikHand[0][side][0], ikHand[0][side][1], ikHand[0][side][2]};
        if (shaftik::applyRadialPalmShaftRelief(me.contactRig.handRig, myPose, side, me.sceneLocalYawRad, S,
                                                activeShaftSpl[side], qHandScene[side], 0.016f * S, adjHa)) {
            const float pole[3] = {
                ikElbow[0][side][0] - shUsed[side][0],
                ikElbow[0][side][1] - shUsed[side][1],
                ikElbow[0][side][2] - shUsed[side][2],
            };
            float nEl[3], nHa[3], qU[4], qF[4];
            solveArmWrap(shUsed[side], elFkShifted[side], haFkShifted[side],
                         adjHa, armLen0[side][0], armLen0[side][1], 1.0f, nEl, nHa, qU, qF, pole);
            std::memcpy(ikElbow[0][side], nEl, 12);
            std::memcpy(ikHand[0][side],  nHa, 12);
            std::memcpy(qUArmScene[side], qU, 16);
            std::memcpy(qFArmScene[side], qF, 16);
        }
        const float gw = ioTemporal ? std::clamp(ioTemporal->hand[side].wShaftGrip, 0.25f, 1.0f) : 1.0f;
        shaftik::solveSymmetricApertureWrap(me.contactRig.handRig, myPose, side, ikHand[0][side], qHandScene[side],
                                            me.sceneLocalYawRad, S, activeShaftSpl[side], gw,
                                            frameSdfs, localCount, isMaleLocal,
                                            qFingerScene[side], qFingerRelScene[side]);
    }

    // 7d. Layer 5 — Lie-Algebra SO(3) One-Euro + Hard Slew-Rate Filter (on IK deltas ONLY, 0 ms lag on raw .oanim!)
    //     For gripping shaft hands (isShaftHand), use crisp responsive parameters so symmetric aperture widening
    //     tracks corona <-> shaft diameter transitions smoothly with <0.5mm lag (no V7.2 Step 7e claw-hack needed!).
    if (ioTemporal) {
        const float dtF = resetTemporal ? 0.0f : stepDt;
        const bool  doReset = resetTemporal || !ioTemporal->valid;
        for (int side = 0; side < 2; ++side) {
            handik::HandTemporalState& ht = ioTemporal->hand[side];
            const bool sh = isShaftHand[side];
            float qOut[4];
            handik::filterQuatDeltaOneEuro(ht.qClavDelta, qClavScene[side], dtF, 1.8f, 0.35f, 2.20f, doReset, qOut);
            std::memcpy(qClavScene[side], qOut, 16);
            handik::filterQuatDeltaOneEuro(ht.qUArmDelta, qUArmScene[side], dtF, sh ? 2.2f : 1.8f, sh ? 0.45f : 0.35f, sh ? 2.80f : 2.62f, doReset, qOut);
            std::memcpy(qUArmScene[side], qOut, 16);
            handik::filterQuatDeltaOneEuro(ht.qFArmDelta, qFArmScene[side], dtF, sh ? 2.2f : 1.8f, sh ? 0.45f : 0.35f, sh ? 2.80f : 2.62f, doReset, qOut);
            std::memcpy(qFArmScene[side], qOut, 16);
            handik::filterQuatDeltaOneEuro(ht.qHandDelta, qHandScene[side], dtF, sh ? 1.6f : 1.4f, sh ? 0.25f : 0.20f, sh ? 1.75f : 1.75f, doReset, qOut);
            std::memcpy(qHandScene[side], qOut, 16);
            for (int f = 0; f < 5; ++f) {
                for (int j = 0; j < 3; ++j) {
                    handik::filterQuatDeltaOneEuro(ht.qFingerDelta[f][j], qFingerScene[side][f][j],
                                                   dtF, sh ? 1.5f : 1.3f, sh ? 0.20f : 0.15f, sh ? 1.60f : 1.50f, doReset, qOut);
                    std::memcpy(qFingerScene[side][f][j], qOut, 16);
                }
            }
        }
        ioTemporal->valid = true;
    }

    // 8. Convert scene-space IK deltas into actorIdx's local character space via inv(qYaw) * qScene * qYaw
    auto toLocalCharQ = [&](const float qScene[4], float outLocal[4]) {
        if (hasYaw) {
            float tmp[4];
            math::qmul(qYawInv, qScene, tmp);
            math::qmul(tmp, qYaw, outLocal);
            qmath::normalize(outLocal);
        } else {
            std::memcpy(outLocal, qScene, 16);
        }
        if (!std::isfinite(outLocal[0] + outLocal[1] + outLocal[2] + outLocal[3])) {
            outLocal[0] = 0.0f; outLocal[1] = 0.0f; outLocal[2] = 0.0f; outLocal[3] = 1.0f;
        }
    };

    for (int side = 0; side < 2; ++side) {
        toLocalCharQ(qClavScene[side], qIkClav[side]);
        toLocalCharQ(qUArmScene[side], qIkUArm[side]);
        toLocalCharQ(qFArmScene[side], qIkFArm[side]);
        toLocalCharQ(qHandScene[side], qIkHand[side]);
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                toLocalCharQ(qFingerScene[side][f][j], qIkFinger[side][f][j]);
            }
        }
    }
}

// Lock-free 250 Hz (4 ms) per-actor Contact IK cache to avoid recomputing 2-actor FK + IK
// across multiple GTA VI SkeletonPose passes per frame (main, shadow, reflection, cloth).
struct alignas(64) ContactIkCache {
    std::atomic<uint32_t> seq{0};  // even = stable, odd = writer holds slot
    uint32_t              publishGen  = 0;
    uint64_t              timeBucket  = 0;
    const OAnimClip*      myClip      = nullptr;
    const OAnimClip*      partnerClip = nullptr;
    int                   actorCount  = 0;
    uint32_t              bodyMode    = 0;
    float                           qClav[2][4] = {};
    float                           qUArm[2][4] = {};
    float                           qFArm[2][4] = {};
    float                           qHand[2][4] = {};
    float                           qFinger[2][5][3][4] = {};
    penisgrip::HipLocalGripDescriptor openLoopGrip[2]{};
    handik::ActorHandTemporalState  temporal{};
};
inline ContactIkCache g_ikCache[kMaxActors];

inline void solveActorContactIKCached(const ActivePoseState* st,
                                      int actorIdx,
                                      double nowSec,
                                      const SampledPose& myPose,
                                      const BodyIkDeltas& myBodyIk,
                                      uint32_t bodyIkModeVal,
                                      float qIkClav[2][4],
                                      float qIkUArm[2][4],
                                      float qIkFArm[2][4],
                                      float qIkHand[2][4],
                                      float qIkFinger[2][5][3][4],
                                      penisgrip::HipLocalGripDescriptor* outOpenLoopGrip = nullptr) {
    if (outOpenLoopGrip) {
        outOpenLoopGrip[0] = penisgrip::HipLocalGripDescriptor{};
        outOpenLoopGrip[1] = penisgrip::HipLocalGripDescriptor{};
    }
    if (!g_enableContactIK.load(std::memory_order_relaxed) ||
        !st || actorIdx < 0 || actorIdx >= st->actorCount || actorIdx >= kMaxActors ||
        (st->actorCount < 2 && !soloContactIk(st->actors[actorIdx]))) {
        clearFingerTurns(qIkFinger);
        for (int s = 0; s < 2; ++s) {
            qIkClav[s][0] = 0.0f; qIkClav[s][1] = 0.0f; qIkClav[s][2] = 0.0f; qIkClav[s][3] = 1.0f;
            qIkUArm[s][0] = 0.0f; qIkUArm[s][1] = 0.0f; qIkUArm[s][2] = 0.0f; qIkUArm[s][3] = 1.0f;
            qIkFArm[s][0] = 0.0f; qIkFArm[s][1] = 0.0f; qIkFArm[s][2] = 0.0f; qIkFArm[s][3] = 1.0f;
            qIkHand[s][0] = 0.0f; qIkHand[s][1] = 0.0f; qIkHand[s][2] = 0.0f; qIkHand[s][3] = 1.0f;
        }
        return;
    }

    const uint32_t         pubGen     = effectiveSceneGen(st);
    const uint64_t         timeBucket = (nowSec >= 0.0) ? static_cast<uint64_t>(nowSec * 250.0) : 0ULL;
    const OAnimClip*       myClip     = st->actors[actorIdx].clip;
    const OAnimClip*       ptClip     = nullptr;
    const int              nActors    = std::min(st->actorCount, kMaxActors);
    for (int i = 0; i < nActors; ++i) {
        if (i != actorIdx && st->actors[i].active && st->actors[i].clip) {
            ptClip = st->actors[i].clip;
            break;
        }
    }

    handik::ActorHandTemporalState snapTemp{};
    bool gotTemp = false;
    ContactIkCache& cache = g_ikCache[actorIdx];
    const uint32_t s1 = cache.seq.load(std::memory_order_acquire);
    if ((s1 & 1u) == 0u && s1 != 0u) {
        snapTemp = cache.temporal;
        const bool hit = (cache.publishGen == pubGen &&
                          cache.timeBucket == timeBucket &&
                          cache.myClip == myClip &&
                          cache.partnerClip == ptClip &&
                          cache.actorCount == nActors &&
                          cache.bodyMode == bodyIkModeVal);
        float c[2][4], u[2][4], f[2][4], h[2][4], g[2][5][3][4];
        penisgrip::HipLocalGripDescriptor og[2]{};
        if (hit) {
            std::memcpy(c, cache.qClav, sizeof(c));
            std::memcpy(u, cache.qUArm, sizeof(u));
            std::memcpy(f, cache.qFArm, sizeof(f));
            std::memcpy(h, cache.qHand, sizeof(h));
            std::memcpy(g, cache.qFinger, sizeof(g));
            og[0] = cache.openLoopGrip[0];
            og[1] = cache.openLoopGrip[1];
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (cache.seq.load(std::memory_order_relaxed) == s1) {
            gotTemp = true;
            if (hit) {
                std::memcpy(qIkClav, c, sizeof(c));
                std::memcpy(qIkUArm, u, sizeof(u));
                std::memcpy(qIkFArm, f, sizeof(f));
                std::memcpy(qIkHand, h, sizeof(h));
                std::memcpy(qIkFinger, g, sizeof(g));
                if (outOpenLoopGrip) {
                    outOpenLoopGrip[0] = og[0];
                    outOpenLoopGrip[1] = og[1];
                }
                return;
            }
        }
    }

    const double rawDt = (gotTemp && snapTemp.lastSec >= 0.0) ? (nowSec - snapTemp.lastSec) : -1.0;
    const bool resetTemp = !gotTemp || !snapTemp.valid ||
                           snapTemp.publishGen != pubGen || snapTemp.myClip != myClip ||
                           snapTemp.partnerClip != ptClip || snapTemp.actorCount != nActors ||
                           snapTemp.bodyMode != bodyIkModeVal || rawDt < -0.05 || rawDt > 0.25;
    const bool canAdvance = resetTemp || rawDt > 0.002;
    const float stepDt = resetTemp ? 0.0f : (canAdvance ? std::clamp(static_cast<float>(rawDt), 0.001f, 0.050f) : 0.0f);

    penisgrip::HipLocalGripDescriptor solvedGrip[2]{};
    solveActorContactIK(st, actorIdx, nowSec, myPose, myBodyIk, bodyIkModeVal,
                        qIkClav, qIkUArm, qIkFArm, qIkHand, qIkFinger,
                        &snapTemp, stepDt, resetTemp, solvedGrip);
    if (outOpenLoopGrip) {
        outOpenLoopGrip[0] = solvedGrip[0];
        outOpenLoopGrip[1] = solvedGrip[1];
    }

    if (canAdvance) {
        snapTemp.publishGen  = pubGen;
        snapTemp.myClip      = myClip;
        snapTemp.partnerClip = ptClip;
        snapTemp.actorCount  = nActors;
        snapTemp.bodyMode    = bodyIkModeVal;
        snapTemp.lastSec     = nowSec;
    }

    uint32_t exp = cache.seq.load(std::memory_order_relaxed);
    if ((exp & 1u) == 0u &&
        cache.seq.compare_exchange_strong(exp, exp + 1u, std::memory_order_acquire, std::memory_order_relaxed)) {
        cache.publishGen  = pubGen;
        cache.timeBucket  = timeBucket;
        cache.myClip      = myClip;
        cache.partnerClip = ptClip;
        cache.actorCount  = nActors;
        cache.bodyMode    = bodyIkModeVal;
        std::memcpy(cache.qClav, qIkClav, sizeof(cache.qClav));
        std::memcpy(cache.qUArm, qIkUArm, sizeof(cache.qUArm));
        std::memcpy(cache.qFArm, qIkFArm, sizeof(cache.qFArm));
        std::memcpy(cache.qHand, qIkHand, sizeof(cache.qHand));
        std::memcpy(cache.qFinger, qIkFinger, sizeof(cache.qFinger));
        cache.openLoopGrip[0] = solvedGrip[0];
        cache.openLoopGrip[1] = solvedGrip[1];
        if (canAdvance) cache.temporal = snapTemp;
        cache.seq.store(exp + 2u, std::memory_order_release);
    }
}

// ============================================================================
//  One-Shot Clip-Mean Excess-Penetration Core Clearance Offset (Fix #3B)
//  Runs ONCE per scene/stage transition (0.00 ms/frame runtime, zero jitter, zero loop seam!).
//  Eliminates retargeting-induced Boobjob PenisBase-in-Torso & Pelvis-in-Torso overlaps
//  while leaving source-authored overlaps & locked vaginal/anal pairs strictly intact!
// ============================================================================
inline void computeClipCoreClearanceOffsets(const ActivePoseState& st, float outOff[kMaxActors][3]) {
    for (int i = 0; i < kMaxActors; ++i) { outOff[i][0] = outOff[i][1] = outOff[i][2] = 0.0f; }
    const int nAct = std::min(st.actorCount, kMaxActors);
    if (nAct < 2) return;

    float maxDur = 0.0f;
    for (int i = 0; i < nAct; ++i) {
        if (st.actors[i].active && st.actors[i].clip) {
            maxDur = std::max(maxDur, st.actors[i].clip->duration());
        }
    }
    const int nSamp = (maxDur > 0.1f) ? 4 : 1;
    const float kFracs[4] = {0.0f, 0.25f, 0.50f, 0.75f};

    float pairSum[kMaxActors][kMaxActors][3] = {};
    float pairMaxEx[kMaxActors][kMaxActors]  = {};
    bool  pairIsBj[kMaxActors][kMaxActors]   = {};

    for (int i = 0; i < nAct; ++i) {
        for (int j = 0; j < nAct; ++j) {
            if (i == j) continue;
            if (st.actors[i].facial.penisTargetMode == PenisTargetMode::Boobjob &&
                st.actors[i].penis.hasPenis && !st.actors[j].penis.isMale) {
                pairIsBj[i][j] = true;
            }
        }
    }

    for (int si = 0; si < nSamp; ++si) {
        ContactPose poses[kMaxActors]{};
        float srcPos[kMaxActors][kContactJointCount][3] = {};
        float gtaPos[kMaxActors][kContactJointCount][3] = {};
        sdf::FrameBodySdf srcSdf[kMaxActors];
        sdf::FrameBodySdf gtaSdf[kMaxActors];
        sdf::MorphParams  morphs[kMaxActors];
        bool ok[kMaxActors] = {};

        for (int i = 0; i < nAct; ++i) {
            const ActorPoseSlot& a = st.actors[i];
            if (!a.active || !a.clip || !a.contactRig.valid) continue;
            const float dur = a.clip->duration();
            const float t = (dur > 0.01f) ? (kFracs[si] * dur) : 0.0f;
            a.clip->sampleInto(t, poses[i], a.clip->isLooping());
            const float sc = (a.sceneScale > 0.25f) ? a.sceneScale : 0.96f;
            const float aSc = (a.actorScale > 0.25f) ? a.actorScale : 1.0f;
            reconstructSkyrimPose(poses[i], aSc, a.sceneLocalOff, a.sceneLocalYawRad, srcPos[i], a.penis.isMale);
            sdf::buildSourceFrameSdf(poses[i], srcPos[i], sc, sc * aSc, a.sceneLocalYawRad, a.penis.isMale, srcSdf[i]);
            evalGtaContactFK(a, poses[i], gtaPos[i]);
            readLiveMorphParams(i, a.skelObj, morphs[i]);
            const float bLift = g_actorBreastLift[i].load(std::memory_order_relaxed);
            sdf::buildGtaFrameSdf(a.contactRig.bodySdf, poses[i], gtaPos[i], a.sceneLocalYawRad,
                                  a.entityScale, bLift, gtaSdf[i], 0.0f, &morphs[i]);
            ok[i] = true;
        }

        auto evalRigidTorso = [](const sdf::FrameBodySdf& s, const float p[3], float outG[3]) -> float {
            float best = 1e9f;
            if (outG) { outG[0] = 0.0f; outG[1] = 1.0f; outG[2] = 0.0f; }
            for (int pi = 0; pi < s.count; ++pi) {
                const auto& ep = s.prims[pi];
                if (ep.zone != sdf::ZONE_CHEST && ep.zone != sdf::ZONE_WAIST) continue;
                if (ep.type != 0) continue;
                const float rel[3] = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
                float loc[3];
                math::qrot(ep.qInv, rel, loc);
                const float x0 = loc[0]/ep.r[0], y0 = loc[1]/ep.r[1], z0 = loc[2]/ep.r[2];
                const float k0 = std::sqrt(x0*x0 + y0*y0 + z0*z0);
                const float gx = x0/ep.r[0], gy = y0/ep.r[1], gz = z0/ep.r[2];
                const float k1 = std::sqrt(gx*gx + gy*gy + gz*gz);
                if (k1 > 1e-6f) {
                    const float d = k0 * (k0 - 1.0f) / k1;
                    if (d < best) {
                        best = d;
                        if (outG) {
                            const float gl[3] = {gx/k1, gy/k1, gz/k1};
                            math::qrot(ep.qFwd, gl, outG);
                        }
                    }
                }
            }
            return best;
        };

        for (int i = 0; i < nAct; ++i) {
            if (!ok[i]) continue;
            const ActorPoseSlot& ai = st.actors[i];
            for (int j = 0; j < nAct; ++j) {
                if (i == j || !ok[j]) continue;
                const ActorPoseSlot& aj = st.actors[j];
                const float scI = (ai.sceneScale > 0.25f) ? ai.sceneScale : 0.96f;
                const float scJ = (aj.sceneScale > 0.25f) ? aj.sceneScale : 0.96f;

                float qPelvI[4], qSp2J[4];
                sdf::sceneSlotQuat(poses[i], ai.sceneLocalYawRad, SLOT_PELVIS, qPelvI);
                sdf::sceneSlotQuat(poses[j], aj.sceneLocalYawRad, SLOT_SPINE2, qSp2J);
                const float fwdLoc[3] = {0.0f, 1.0f, 0.0f};
                float chFwdJ[3];
                math::qrot(qSp2J, fwdLoc, chFwdJ);
                if (poses[j].sourceRig == OANIM_RIG_SKYRIM) {
                    float qJ2[4];
                    math::qmul(qSp2J, aj.contactRig.bodySdf.qSpineAlignChar, qJ2);
                    float qJ3[4];
                    math::qmul(qJ2, aj.qSpineExtraSkyChar, qJ3);
                    math::qrot(qJ3, fwdLoc, chFwdJ);
                }
                math::vnorm(chFwdJ);

                if (pairIsBj[i][j]) {
                    const float mS = (ai.entityScale > 0.25f) ? ai.entityScale : 1.0f;
                    const float bOff[3] = {ai.penis.baseFromHipChar[0]*mS, ai.penis.baseFromHipChar[1]*mS, ai.penis.baseFromHipChar[2]*mS};
                    float bRot[3], pBaseG[3], pBaseS[3];
                    math::qrot(qPelvI, bOff, bRot);
                    for (int d = 0; d < 3; ++d) {
                        pBaseG[d] = gtaPos[i][SLOT_PELVIS][d] + bRot[d];
                        pBaseS[d] = srcPos[i][SLOT_PELVIS][d] * scI + bRot[d];
                    }
                    const float rClr = 0.0185f * mS;
                    const float penG = std::max(0.0f, rClr - evalRigidTorso(gtaSdf[j], pBaseG, nullptr));
                    const float penS = std::max(0.0f, rClr - evalRigidTorso(srcSdf[j], pBaseS, nullptr));
                    const float ex = std::max(0.0f, penG - penS);
                    if (ex > pairMaxEx[i][j]) pairMaxEx[i][j] = ex;
                    for (int d = 0; d < 3; ++d) pairSum[i][j][d] += chFwdJ[d] * ex;
                } else {
                    const float pG[3] = {gtaPos[i][SLOT_PELVIS][0], gtaPos[i][SLOT_PELVIS][1], gtaPos[i][SLOT_PELVIS][2]};
                    const float pS[3] = {srcPos[i][SLOT_PELVIS][0]*scI, srcPos[i][SLOT_PELVIS][1]*scI, srcPos[i][SLOT_PELVIS][2]*scI};
                    const float penG = std::max(0.0f, 0.075f * scI - evalRigidTorso(gtaSdf[j], pG, nullptr));
                    const float penS = std::max(0.0f, 0.075f * scJ - evalRigidTorso(srcSdf[j], pS, nullptr));
                    const float ex = std::max(0.0f, penG - penS);
                    if (ex > pairMaxEx[i][j]) pairMaxEx[i][j] = ex;
                    for (int d = 0; d < 3; ++d) pairSum[i][j][d] += chFwdJ[d] * ex;
                }
            }
        }
    }

    for (int i = 0; i < nAct; ++i) {
        for (int j = 0; j < nAct; ++j) {
            if (i == j) continue;
            const bool isLockedPen = (st.actors[i].facial.penisTargetIdx == j &&
                                      (st.actors[i].facial.penisTargetMode == PenisTargetMode::Vaginal ||
                                       st.actors[i].facial.penisTargetMode == PenisTargetMode::Anal)) ||
                                     (st.actors[j].facial.penisTargetIdx == i &&
                                      (st.actors[j].facial.penisTargetMode == PenisTargetMode::Vaginal ||
                                       st.actors[j].facial.penisTargetMode == PenisTargetMode::Anal));
            const float meanV[3] = {
                pairSum[i][j][0] / static_cast<float>(nSamp),
                pairSum[i][j][1] / static_cast<float>(nSamp),
                pairSum[i][j][2] / static_cast<float>(nSamp),
            };
            const float meanEx = math::vlen(meanV);
            const float thr = pairIsBj[i][j] ? 0.006f : (isLockedPen ? 0.030f : 0.015f);
            if (meanEx <= thr) continue;
            const float push = std::min(0.072f, meanEx + (pairIsBj[i][j] ? 0.012f : 0.004f));
            const float inv = push / meanEx;
            // Shift actor i (the mounted/male/penetrator) along j's outward anterior chest normal!
            outOff[i][0] += meanV[0] * inv;
            outOff[i][1] += meanV[1] * inv;
            outOff[i][2] += meanV[2] * inv;
        }
        // Final hard clamp per actor (<= 72 mm)
        const float len = math::vlen(outOff[i]);
        if (len > 0.072f) {
            const float s = 0.072f / len;
            outOff[i][0] *= s; outOff[i][1] *= s; outOff[i][2] *= s;
        }
    }
}

// Lock-free seqlock cache of each actor's COMPLETED post-guardedSkelUpdate world mouth & palm centers.
// Eliminates cross-thread skeleton tearing when Actor 0 queries Actor 1's mouth/hands while Actor 1 is mid-pose!
struct alignas(64) ActorContactCache {
    std::atomic<uint32_t> seq{0};
    uintptr_t skelObj     = 0;
    float     mouthPos[3] = {0.0f, 0.0f, 0.0f};
    float     headFwdW[3] = {0.0f, 1.0f, 0.0f};
    float     lipUpW[3]   = {0.0f, 0.0f, 1.0f};
    float     eyePos[3]   = {0.0f, 0.0f, 0.0f};         // exact SKEL_Head-derived eyeball midpoint (no lip/jaw tilt)
    float     eyeFwdW[3]  = {0.0f, 1.0f, 0.0f};         // exact neutral gaze forward (+Y of SKEL_Head)
    float     eyeUpW[3]   = {0.0f, 0.0f, 1.0f};         // exact neutral gaze up (+X of SKEL_Head)
    float     neckPos[3]  = {0.0f, 0.0f, 0.0f};         // SKEL_Neck1 world pos (pre-collapse) for POV neck-avoidance cone
    float     torsoFwdW[3]= {0.0f, 1.0f, 0.0f};         // Upper-chest forward (+Y char) for torso-relative POV yaw clamp
    float     torsoUpW[3] = {0.0f, 0.0f, 1.0f};         // Upper-chest up (+Z char)
    float     lPalmPos[3] = {0.0f, 0.0f, 0.0f};
    float     rPalmPos[3] = {0.0f, 0.0f, 0.0f};
    float     minBodyZ    = 1e9f;
    float     hipMidPos[3]   = {0.0f, 0.0f, 0.0f};      // midpoint of the hip joints
    float     hipQ[4]        = {0.0f, 0.0f, 0.0f, 1.0f};// character axes (right, forward, up) of the pelvis in world
    float     hipSpan        = 0.0f;                    // distance between the hip joints (body scale included)
    float     breastMidPos[3]= {0.0f, 0.0f, 0.0f};      // Boobjob: midpoint of live SEC_L/R_Mid_Breast cleavage
    float     breastRadX     = 0.058f;                  // live scaled horizontal breast radius
    float     breastGap      = 0.080f;                  // live cleavage gap between L/R breast midpoints
    float     liveBellyWallY = 0.055f;                  // live anterior belly wall Y in hip frame (morph-adaptive)
    float     gluteRadScY    = 1.0f;                    // live posterior glute Y scale factor
    double    updatedSec     = 0.0;
    uint8_t   hasMouth       = 0;
    uint8_t   hasFaceFwd     = 0;
    uint8_t   hasLipUp       = 0;
    uint8_t   hasEyePose     = 0;
    uint8_t   hasNeck        = 0;
    uint8_t   hasTorso       = 0;
    uint8_t   hasLPalm       = 0;
    uint8_t   hasRPalm       = 0;
    uint8_t   hasMinBodyZ    = 0;
    uint8_t   hasHips        = 0;
    uint8_t   hasBreasts     = 0;
    // V7.3 Open-Loop Pre-Shaft-IK World Grip Descriptors (strictly acyclic DAG: NEVER modified by shaft IK!)
    uint32_t  gripPublishGen = 0;
    penisgrip::HandGripDescriptor openLoopGrip[2]{};
};
inline ActorContactCache      g_actorContactCache[kMaxActors];
inline std::atomic<double>    g_geoOralGiverSec[kMaxActors];
inline std::atomic<uintptr_t> g_povHideHeadSkelObj{0};  // Active First-Person POV actor's crSkeleton (collapses SKEL_Head scale post-pose)

// ============================================================================
//  Lock-Free World-Space Body SDF Cache + Soft-Tissue Contact Conformance (STCP)
// ============================================================================
// Published once per actor per frame AFTER applyBodyPhysics() + guardedSkelUpdate() using exact
// live world bone positions/orientations, then consumed by every partner's STCP solver!
struct alignas(64) ActorWorldSdfCache {
    std::atomic<uint32_t> seq{0};
    uintptr_t        skelObj      = 0;
    double           updatedSec   = 0.0;
    float            entityScale  = 1.0f;
    float            fatSoftness  = 1.0f;
    bool             isMale       = false;
    sdf::FrameBodySdf worldSdf{};
    sdf::MorphParams  morph{};
    // World-space pelvis / torso / thigh reference for own-thigh scrotum bounds
    float            ownThighA[2][3] = {};
    float            ownThighB[2][3] = {};
    float            ownThighR[2][2] = {};
    uint8_t          hasOwnThighs = 0;
    // Pre-STCP live breast centers live in g_liveBreastOffChest[actorIdx]
    uint8_t          valid        = 0;
};
inline ActorWorldSdfCache g_actorWorldSdf[kMaxActors];

// V10: Seqlocked per-actor hand/finger indenter world positions published strictly AFTER final guardedSkelUpdate.
// Eliminates cross-thread partner skeleton reads in applySoftTissueContact() that dropped sampleCount to 0!
struct alignas(64) ActorHandIndentCache {
    static constexpr int kPtsPerHand = 17; // [0]=hand/palm, [1..11]=finger joints, [12..16]=extrapolated tips (T,I,M,R,P)
    std::atomic<uint32_t> seq{0};
    uintptr_t skelObj     = 0;
    double    updatedSec  = 0.0;
    float     entityScale = 1.0f;
    uint32_t  mask[2]     = {0u, 0u};
    float     pts[2][kPtsPerHand][3] = {};
    uint8_t   valid       = 0;
};
inline ActorHandIndentCache g_actorHandIndents[kMaxActors];

inline bool readPartnerHandIndents(int ai, uintptr_t expectSkel, double nowSec, ActorHandIndentCache& out) {
    if (ai < 0 || ai >= kMaxActors || expectSkel < 0x10000) return false;
    const ActorHandIndentCache& src = g_actorHandIndents[ai];
    for (int att = 0; att < 3; ++att) {
        const uint32_t s0 = src.seq.load(std::memory_order_acquire);
        if (s0 == 0u || (s0 & 1u) != 0u) continue;
        if (!src.valid || src.skelObj != expectSkel) return false;
        const double ts = src.updatedSec;
        if (nowSec > 0.0 && ts > 0.0 && (nowSec - ts) > 0.35) return false;
        out.skelObj     = src.skelObj;
        out.updatedSec  = ts;
        out.entityScale = src.entityScale;
        out.mask[0]     = src.mask[0];
        out.mask[1]     = src.mask[1];
        std::memcpy(out.pts, src.pts, sizeof(src.pts));
        out.valid = src.valid;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (src.seq.load(std::memory_order_relaxed) == s0) return true;
    }
    return false;
}

static_assert(stcp::kMaxStcpActors >= kMaxActors, "stcp actor slots must cover kMaxActors");

inline void clearSoftTissueContactAll() {
    for (int i = 0; i < kMaxActors; ++i) {
        ActorWorldSdfCache& c = g_actorWorldSdf[i];
        const uint32_t s = c.seq.load(std::memory_order_relaxed);
        c.seq.store((s + 1u) | 1u, std::memory_order_release);
        c.skelObj      = 0;
        c.updatedSec   = 0.0;
        c.hasOwnThighs = 0;
        c.valid        = 0;
        LiveBreastOffChestCache& bc = g_liveBreastOffChest[i];
        const uint32_t bs = bc.seq.load(std::memory_order_relaxed);
        bc.seq.store((bs + 1u) | 1u, std::memory_order_release);
        bc.skelObj = 0; bc.updatedSec = 0.0; bc.valid = 0;
        bc.seq.store((bs + 2u) & ~1u, std::memory_order_release);
        c.seq.store((s + 2u) & ~1u, std::memory_order_release);

        ActorHandIndentCache& hc = g_actorHandIndents[i];
        const uint32_t hs = hc.seq.load(std::memory_order_relaxed);
        hc.seq.store((hs + 1u) | 1u, std::memory_order_release);
        hc.skelObj = 0; hc.updatedSec = 0.0; hc.mask[0] = hc.mask[1] = 0u; hc.valid = 0;
        hc.seq.store((hs + 2u) & ~1u, std::memory_order_release);

        stcp::g_stcpState[i].reset();
        setBreastHoldDamp01(i, 0, 0.0f);
        setBreastHoldDamp01(i, 1, 0.0f);
    }
    stcp::clearAllContactSeams();
}

// Build an actor's live WORLD-SPACE FrameBodySdf directly from post-guardedSkelUpdate world bone poses!
// Zero scene-origin transform assumptions — works identically for multi-actor scenes, furniture, tilts,
// alignment editor offsets, and every CrExpressions / BM_* / OInflation morph!
inline bool buildLiveWorldBodySdf(const ActorPoseSlot& actor,
                                  int actorIdx,
                                  uintptr_t skelObj,
                                  const sdf::MorphParams& m,
                                  sdf::FrameBodySdf& outSdf,
                                  float outThighA[2][3] = nullptr,
                                  float outThighB[2][3] = nullptr,
                                  float outThighR[2][2] = nullptr,
                                  uint8_t* outHasThighs = nullptr) {
    outSdf.clear(actor.penis.isMale);
    if (outHasThighs) *outHasThighs = 0;
    const auto& rig = actor.contactRig.bodySdf;
    if (!rig.valid) return false;

    const float S = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
    const float cUp  = m.clothThick[0] * S;
    const float cLow = m.clothThick[1] * S;
    const float cBr  = m.clothThick[2] * S;

    float lHip[3] = {}, rHip[3] = {}, qPelvRaw[4] = {};
    const bool hasHip = (actor.aimHipBoneIdx[0] >= 0 && actor.aimHipBoneIdx[1] >= 0 && actor.pelvisBoneIdx >= 0 &&
                         guardedWorldPos(skelObj, actor.aimHipBoneIdx[0], lHip) &&
                         guardedWorldPos(skelObj, actor.aimHipBoneIdx[1], rHip) &&
                         guardedWorldRot(skelObj, actor.pelvisBoneIdx, qPelvRaw));
    if (!hasHip) return false;

    float hipMid[3] = {0.5f * (lHip[0] + rHip[0]), 0.5f * (lHip[1] + rHip[1]), 0.5f * (lHip[2] + rHip[2])};
    float qPelvC[4];
    math::qmul(qPelvRaw, actor.aimPelvBindToChar, qPelvC);
    qmath::normalize(qPelvC);

    // 1. Pelvis ellipsoid
    {
        const float off[3] = {
            (rig.pelvCenter[0] + m.pelvDeltaC[0]) * S,
            (rig.pelvCenter[1] + m.pelvDeltaC[1]) * S,
            (rig.pelvCenter[2] + m.pelvDeltaC[2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qPelvC, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = hipMid[d] + rw[d];
        outSdf.addEllipsoid(ctr, qPelvC,
                            rig.pelvRad[0] * m.pelvRadSc[0] * S + cLow,
                            rig.pelvRad[1] * m.pelvRadSc[1] * S + cLow,
                            rig.pelvRad[2] * m.pelvRadSc[2] * S + cLow, sdf::ZONE_PELVIS);
    }

    // 2. L/R Glute ellipsoids
    for (int s = 0; s < 2; ++s) {
        const float off[3] = {
            (rig.gluteCenter[s][0] + m.gluteDeltaC[s][0]) * S,
            (rig.gluteCenter[s][1] + m.gluteDeltaC[s][1]) * S,
            (rig.gluteCenter[s][2] + m.gluteDeltaC[s][2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qPelvC, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = hipMid[d] + rw[d];
        outSdf.addEllipsoid(ctr, qPelvC,
                            rig.gluteRad[0] * m.gluteRadSc[0] * S + cLow,
                            rig.gluteRad[1] * m.gluteRadSc[1] * S + cLow,
                            rig.gluteRad[2] * m.gluteRadSc[2] * S + cLow, sdf::ZONE_GLUTE);
    }

    // 3. Waist / Belly ellipsoid anchored directly to live SKEL_Spine1 (bellyBoneIdx)
    if (actor.bellyBoneIdx >= 0) {
        float pBelly[3] = {}, qBellyRaw[4] = {};
        if (guardedWorldPos(skelObj, actor.bellyBoneIdx, pBelly) &&
            guardedWorldRot(skelObj, actor.bellyBoneIdx, qBellyRaw)) {
            float qBellyC[4];
            math::qmul(qBellyRaw, actor.bellyBindToChar, qBellyC);
            qmath::normalize(qBellyC);
            const float off[3] = {
                (rig.waistOff[0] + m.waistDeltaC[0]) * S,
                (rig.waistOff[1] + m.waistDeltaC[1]) * S,
                (rig.waistOff[2] + m.waistDeltaC[2]) * S,
            };
            float rw[3], ctr[3];
            math::qrot(qBellyC, off, rw);
            for (int d = 0; d < 3; ++d) ctr[d] = pBelly[d] + rw[d];
            outSdf.addEllipsoid(ctr, qBellyC,
                                rig.waistRad[0] * m.waistRadSc[0] * S + cLow,
                                rig.waistRad[1] * m.waistRadSc[1] * S + cLow,
                                rig.waistRad[2] * m.waistRadSc[2] * S + cLow, sdf::ZONE_WAIST);
        }
    }

    // 4. Upper Chest / Ribcage ellipsoid anchored to live SKEL_Spine4 (chestBoneIdx)
    float qChestC[4] = {qPelvC[0], qPelvC[1], qPelvC[2], qPelvC[3]};
    float pChest[3]  = {};
    bool  hasChest   = false;
    if (actor.chestBoneIdx >= 0 &&
        guardedWorldPos(skelObj, actor.chestBoneIdx, pChest) &&
        guardedWorldRot(skelObj, actor.chestBoneIdx, qChestC)) {
        float tmpQ[4];
        math::qmul(qChestC, actor.chestBindToChar, tmpQ);
        qmath::normalize(tmpQ);
        std::memcpy(qChestC, tmpQ, 16);
        hasChest = true;
        // Match body_sdf.h buildRig() exact upper-chest anchor: 0.55 * SKEL_Spine4 + 0.45 * SKEL_Neck0
        // (adding rig.chestOff directly to SKEL_Spine4 placed ZONE_CHEST ~112mm too low toward the belly!).
        float pNeck[3] = {};
        const bool hasNeck = (actor.torsoBoneIdx >= 0) && guardedWorldPos(skelObj, actor.torsoBoneIdx, pNeck);
        const float baseChest[3] = {
            hasNeck ? (0.55f * pChest[0] + 0.45f * pNeck[0]) : pChest[0],
            hasNeck ? (0.55f * pChest[1] + 0.45f * pNeck[1]) : pChest[1],
            hasNeck ? (0.55f * pChest[2] + 0.45f * pNeck[2]) : pChest[2],
        };
        const float off[3] = {
            m.chestDeltaC[0] * S,
            ((actor.penis.isMale ? 0.072f : 0.056f) + m.chestDeltaC[1]) * S,
            (-0.015f + m.chestDeltaC[2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qChestC, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = baseChest[d] + rw[d];
        outSdf.addEllipsoid(ctr, qChestC,
                            rig.chestRad[0] * m.chestRadSc[0] * S + cUp,
                            rig.chestRad[1] * m.chestRadSc[1] * S + cUp,
                            rig.chestRad[2] * m.chestRadSc[2] * S + cUp, sdf::ZONE_CHEST);
    }

    // 5. Female Breasts anchored directly to live SEC_L/R_Mid_Breast world positions!
    if (!actor.penis.isMale && rig.hasBreasts && hasChest) {
        outSdf.breastStartIdx = outSdf.count;
        const int16_t bIdx[2] = {actor.lBreastMidBoneIdx, actor.rBreastMidBoneIdx};
        for (int s = 0; s < 2; ++s) {
            float bp[3] = {};
            if (bIdx[s] >= 0 && guardedWorldPos(skelObj, bIdx[s], bp)) {
                const float yawH = 0.5f * (s == 0 ? +rig.breastYawRad : -rig.breastYawRad);
                const float qBY[4] = {0.0f, 0.0f, std::sin(yawH), std::cos(yawH)};
                float qB[4];
                math::qmul(qChestC, qBY, qB);
                qmath::normalize(qB);
                // Shift center slightly back (-0.018m along local fwd) from nipple/mid-breast to mound center
                const float bBack[3] = {0.0f, -0.018f * S, 0.0f};
                float bBackW[3], ctr[3];
                math::qrot(qB, bBack, bBackW);
                for (int d = 0; d < 3; ++d) ctr[d] = bp[d] + bBackW[d];
                outSdf.addEllipsoid(ctr, qB,
                                    rig.breastRad[0] * m.breastRadSc[s][0] * S + cBr,
                                    rig.breastRad[1] * m.breastRadSc[s][1] * S + cBr,
                                    rig.breastRad[2] * m.breastRadSc[s][2] * S + cBr, sdf::ZONE_BREAST);
            }
        }
    }

    // 6. Head ellipsoid
    if (actor.headBoneIdx >= 0) {
        float pHd[3] = {}, qHdRaw[4] = {};
        if (guardedWorldPos(skelObj, actor.headBoneIdx, pHd) &&
            guardedWorldRot(skelObj, actor.headBoneIdx, qHdRaw)) {
            float qHdC[4];
            math::qmul(qHdRaw, actor.headBindToChar, qHdC);
            qmath::normalize(qHdC);
            const float hOff[3] = {rig.headOff[0] * S, rig.headOff[1] * S, rig.headOff[2] * S};
            float rw[3], ctr[3];
            math::qrot(qHdC, hOff, rw);
            for (int d = 0; d < 3; ++d) ctr[d] = pHd[d] + rw[d];
            outSdf.addEllipsoid(ctr, qHdC,
                                rig.headRad[0] * m.headRadSc[0] * S,
                                rig.headRad[1] * m.headRadSc[1] * S,
                                rig.headRad[2] * m.headRadSc[2] * S, sdf::ZONE_HEAD);
        }
    }

    // 7. Tapered Thigh, Calf, UpperArm & Forearm capsules from exact live world joints
    float lKnee[3] = {}, rKnee[3] = {};
    const bool hasLK = (actor.thighKneeBoneIdx[0] >= 0) && guardedWorldPos(skelObj, actor.thighKneeBoneIdx[0], lKnee);
    const bool hasRK = (actor.thighKneeBoneIdx[1] >= 0) && guardedWorldPos(skelObj, actor.thighKneeBoneIdx[1], rKnee);
    if (hasLK) {
        const float rA = rig.thighRad[0] * m.thighRadSc[0] * S + cLow;
        const float rB = rig.thighRad[1] * m.thighRadSc[0] * S + cLow;
        outSdf.addTaperedCapsule(lHip, lKnee, rA, rB, sdf::ZONE_THIGH);
        if (outThighA && outThighB && outThighR) {
            std::memcpy(outThighA[0], lHip, 12); std::memcpy(outThighB[0], lKnee, 12);
            outThighR[0][0] = rA; outThighR[0][1] = rB;
        }
    }
    if (hasRK) {
        const float rA = rig.thighRad[0] * m.thighRadSc[1] * S + cLow;
        const float rB = rig.thighRad[1] * m.thighRadSc[1] * S + cLow;
        outSdf.addTaperedCapsule(rHip, rKnee, rA, rB, sdf::ZONE_THIGH);
        if (outThighA && outThighB && outThighR) {
            std::memcpy(outThighA[1], rHip, 12); std::memcpy(outThighB[1], rKnee, 12);
            outThighR[1][0] = rA; outThighR[1][1] = rB;
        }
    }
    if (outHasThighs && hasLK && hasRK) *outHasThighs = 1;

    float lFoot[3] = {}, rFoot[3] = {};
    if (hasLK && actor.limbDistBoneIdx[0] >= 0 && guardedWorldPos(skelObj, actor.limbDistBoneIdx[0], lFoot)) {
        outSdf.addTaperedCapsule(lKnee, lFoot, rig.calfRad[0] * m.calfRadSc[0] * S + cLow,
                                 rig.calfRad[1] * m.calfRadSc[0] * S + cLow, sdf::ZONE_CALF);
    }
    if (hasRK && actor.limbDistBoneIdx[1] >= 0 && guardedWorldPos(skelObj, actor.limbDistBoneIdx[1], rFoot)) {
        outSdf.addTaperedCapsule(rKnee, rFoot, rig.calfRad[0] * m.calfRadSc[1] * S + cLow,
                                 rig.calfRad[1] * m.calfRadSc[1] * S + cLow, sdf::ZONE_CALF);
    }

    outSdf.armStartIdx = outSdf.count;
    float lUa[3] = {}, lFa[3] = {}, lHa[3] = {};
    if (actor.lUpperArmBoneIdx >= 0 && actor.limbProxBoneIdx[2] >= 0 && actor.limbDistBoneIdx[2] >= 0 &&
        guardedWorldPos(skelObj, actor.lUpperArmBoneIdx, lUa) &&
        guardedWorldPos(skelObj, actor.limbProxBoneIdx[2], lFa) &&
        guardedWorldPos(skelObj, actor.limbDistBoneIdx[2], lHa)) {
        outSdf.addTaperedCapsule(lUa, lFa, rig.uArmRad[0] * m.uArmRadSc[0] * S + cUp,
                                 rig.uArmRad[1] * m.uArmRadSc[0] * S + cUp, sdf::ZONE_ARM);
        outSdf.addTaperedCapsule(lFa, lHa, rig.fArmRad[0] * m.fArmRadSc[0] * S + cUp,
                                 rig.fArmRad[1] * m.fArmRadSc[0] * S + cUp, sdf::ZONE_ARM);
    }
    float rUa[3] = {}, rFa[3] = {}, rHa[3] = {};
    if (actor.rUpperArmBoneIdx >= 0 && actor.limbProxBoneIdx[3] >= 0 && actor.limbDistBoneIdx[3] >= 0 &&
        guardedWorldPos(skelObj, actor.rUpperArmBoneIdx, rUa) &&
        guardedWorldPos(skelObj, actor.limbProxBoneIdx[3], rFa) &&
        guardedWorldPos(skelObj, actor.limbDistBoneIdx[3], rHa)) {
        outSdf.addTaperedCapsule(rUa, rFa, rig.uArmRad[0] * m.uArmRadSc[1] * S + cUp,
                                 rig.uArmRad[1] * m.uArmRadSc[1] * S + cUp, sdf::ZONE_ARM);
        outSdf.addTaperedCapsule(rFa, rHa, rig.fArmRad[0] * m.fArmRadSc[1] * S + cUp,
                                 rig.fArmRad[1] * m.fArmRadSc[1] * S + cUp, sdf::ZONE_ARM);
    }

    (void)actorIdx;
    return outSdf.count > 0;
}

inline void publishActorWorldSdf(const ActorPoseSlot& actor,
                                 int actorIdx,
                                 uintptr_t skelObj,
                                 double nowSec,
                                 const sdf::MorphParams& m) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return;
    sdf::FrameBodySdf sdfTmp{};
    float thA[2][3] = {}, thB[2][3] = {}, thR[2][2] = {};
    uint8_t hasTh = 0;
    if (!buildLiveWorldBodySdf(actor, actorIdx, skelObj, m, sdfTmp, thA, thB, thR, &hasTh)) return;

    ActorWorldSdfCache& dst = g_actorWorldSdf[actorIdx];
    const uint32_t s = dst.seq.load(std::memory_order_relaxed);
    dst.seq.store((s + 1u) | 1u, std::memory_order_release);
    dst.skelObj      = skelObj;
    dst.updatedSec   = nowSec;
    dst.entityScale  = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
    dst.fatSoftness  = m.fatSoftness;
    dst.isMale       = actor.penis.isMale;
    dst.worldSdf     = sdfTmp;
    dst.morph        = m;
    std::memcpy(dst.ownThighA, thA, sizeof(thA));
    std::memcpy(dst.ownThighB, thB, sizeof(thB));
    std::memcpy(dst.ownThighR, thR, sizeof(thR));
    dst.hasOwnThighs = hasTh;
    dst.valid        = 1;
    if (!actor.penis.isMale && sdfTmp.hasBreasts()) {
        for (int pi = 0; pi < sdfTmp.count; ++pi) {
            if (sdfTmp.prims[pi].zone == sdf::ZONE_CHEST) {
                const auto& ch = sdfTmp.prims[pi];
                LiveBreastOffChestCache& bc = g_liveBreastOffChest[actorIdx];
                const double prevTs = bc.updatedSec;
                const bool canSmooth = (bc.valid != 0 && bc.skelObj == skelObj &&
                                        nowSec > prevTs && (nowSec - prevTs) < 0.25);
                const float alpha = canSmooth
                                        ? (1.0f - std::exp(-static_cast<float>(nowSec - prevTs) / 0.30f))
                                        : 1.0f;
                const uint32_t bs = bc.seq.load(std::memory_order_relaxed);
                bc.seq.store((bs + 1u) | 1u, std::memory_order_release);
                bc.skelObj = skelObj; bc.updatedSec = nowSec;
                for (int sideB = 0; sideB < 2; ++sideB) {
                    const auto& br = sdfTmp.prims[sdfTmp.breastStartIdx + sideB];
                    const float rel[3] = {br.p0[0] - ch.p0[0], br.p0[1] - ch.p0[1], br.p0[2] - ch.p0[2]};
                    float offNow[3];
                    math::qrot(ch.qInv, rel, offNow);
                    for (int c = 0; c < 3; ++c) {
                        bc.offChest[sideB][c] = canSmooth
                                                    ? (bc.offChest[sideB][c] + alpha * (offNow[c] - bc.offChest[sideB][c]))
                                                    : offNow[c];
                    }
                }
                bc.valid = 1;
                bc.seq.store((bs + 2u) & ~1u, std::memory_order_release);
                break;
            }
        }
    }
    dst.seq.store((s + 2u) & ~1u, std::memory_order_release);
}

inline bool readPartnerWorldSdf(int partnerIdx, double nowSec,
                                sdf::FrameBodySdf& outSdf,
                                sdf::MorphParams& outMorph,
                                bool& outIsMale,
                                float& outFatSoft) {
    if (partnerIdx < 0 || partnerIdx >= kMaxActors) return false;
    const ActorWorldSdfCache& src = g_actorWorldSdf[partnerIdx];
    for (int att = 0; att < 2; ++att) {
        const uint32_t s0 = src.seq.load(std::memory_order_acquire);
        if (s0 == 0u || (s0 & 1u) != 0u) continue;
        if (!src.valid) return false;
        const double ts = src.updatedSec;
        if (nowSec > 0.0 && ts > 0.0 && (nowSec - ts) > 0.40) return false;
        const sdf::FrameBodySdf sTmp = src.worldSdf;
        const sdf::MorphParams  mTmp = src.morph;
        const bool maleTmp = src.isMale;
        const float fatTmp = src.fatSoftness;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (src.seq.load(std::memory_order_relaxed) == s0) {
            outSdf     = sTmp;
            outMorph   = mTmp;
            outIsMale  = maleTmp;
            outFatSoft = fatTmp;
            return true;
        }
    }
    return false;
}

// Helper: evaluate tapered capsule signed distance in world space (for own-thigh scrotum boundary).
inline float evalSingleTaperedCapsule(const float p[3], const float a[3], const float b[3],
                                      float rA, float rB, float outGrad[3]) {
    const float ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const float L = math::vlen(ab);
    if (L < 1e-4f) return 1e9f;
    const float invL = 1.0f / L;
    const float u[3] = {ab[0] * invL, ab[1] * invL, ab[2] * invL};
    const float q[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
    const float t = std::clamp(math::vdot(q, u) * invL, 0.0f, 1.0f);
    const float cp[3] = {a[0] + ab[0] * t, a[1] + ab[1] * t, a[2] + ab[2] * t};
    const float dv[3] = {p[0] - cp[0], p[1] - cp[1], p[2] - cp[2]};
    const float dist = math::vlen(dv);
    const float r = rA + t * (rB - rA);
    if (outGrad) {
        if (dist > 1e-5f) {
            outGrad[0] = dv[0] / dist; outGrad[1] = dv[1] / dist; outGrad[2] = dv[2] / dist;
        } else {
            outGrad[0] = 0.0f; outGrad[1] = 1.0f; outGrad[2] = 0.0f;
        }
    }
    return dist - r;
}

// ============================================================================
//  Runtime Soft-Tissue Contact Conformance Engine (STCP) — Runs Post-BodyPhysics!
// ============================================================================
// Reads all partners' live World-Space FrameBodySdfs and applies:
//   1. Bilateral Scrotum + Testicles tangent-plane splay (MH_C_Scrotum, MH_C_ScrotumTug, MH_L/R_Testicle)
//   2. Biomechanical J-curve two-body compliance across pectorals, breasts, abdomen + flank spillover,
//      glutes, thigh cushioning (BM_Thigh / ThighInner / Quads / Hamstrings), and cheeks
//   3. Publishes up to 8 active inter-body ContactCreaseSeam OBBs per actor for Pre-DoF GPU Crease AO!
// Returns true if any bone slot in `buf` was modified (caller runs guardedSkelUpdate(skelObj)).
inline bool applySoftTissueContact(const ActivePoseState* state,
                                   const ActorPoseSlot& actor,
                                   int actorIdx,
                                   uintptr_t skelObj,
                                   uintptr_t buf,
                                   int n,
                                   double nowSec,
                                   const sdf::MorphParams& myMorph,
                                   uintptr_t frame = 0,
                                   uintptr_t map = 0,
                                   bool syncFrame = false) {
    if (!stcp::g_enableSoftTissueContact.load(std::memory_order_relaxed)) return false;
    const float strength = std::clamp(stcp::g_softTissueContactStrength.load(std::memory_order_relaxed), 0.0f, 2.0f);
    if (strength <= 0.01f) return false;
    if (!state || actorIdx < 0 || actorIdx >= kMaxActors || actorIdx >= stcp::kMaxStcpActors || buf < 0x10000 || n <= 0) return false;
    const auto& rig = actor.softContact;
    if (!rig.anyZoneActive && !rig.hasScrotum) return false;

    const int nAct = std::min(state->actorCount, kMaxActors);
    if (nAct < 2 && !rig.hasHandIndenters) {
        stcp::publishActorContactSeams(actorIdx, nowSec, nullptr, 0);
        return false;
    }

    stcp::SoftTissueContactState& st = stcp::g_stcpState[actorIdx];
    const uintptr_t prevSkel = st.skelObj.load(std::memory_order_acquire);
    const double dtRaw = (st.init && st.lastSec > 0.0) ? (nowSec - st.lastSec) : 0.0;
    const bool frozen    = g_sceneFrozen.load(std::memory_order_relaxed);
    const bool fresh     = (!st.init || prevSkel != skelObj || dtRaw < 0.0 || dtRaw > 0.25);
    const bool sameFrame = frozen || (!fresh && dtRaw < 0.002);
    const float dt       = sameFrame ? 0.0f : static_cast<float>(std::min(dtRaw, 0.05));

    // Read all active partners' world SDFs once (zero-alloc stack arrays)
    sdf::FrameBodySdf pSdfs[kMaxActors]{};
    sdf::MorphParams  pMorphs[kMaxActors]{};
    bool              pMale[kMaxActors]{};
    float             pFat[kMaxActors]{};
    int               pIdxList[kMaxActors]{};
    int               pCount = 0;
    for (int pi = 0; pi < nAct; ++pi) {
        if (pi == actorIdx) continue;
        if (readPartnerWorldSdf(pi, nowSec, pSdfs[pCount], pMorphs[pCount], pMale[pCount], pFat[pCount])) {
            pIdxList[pCount] = pi;
            ++pCount;
        }
    }

    auto localSlot = [&](int slotIdx) -> float* {
        return reinterpret_cast<float*>(buf + static_cast<size_t>(slotIdx) * 48);
    };

    // Helper: apply cached/solved deformation cleanly on top of current local slot
    auto applyZoneSlot = [&](int zid) -> bool {
        const auto& ze = rig.zones[zid];
        const auto& zs = st.zones[zid];
        if (!ze.active || !zs.valid || ze.slotIdx < 0 || ze.slotIdx >= n) return false;
        const bool hasT = (std::fabs(zs.dispLocal[0]) + std::fabs(zs.dispLocal[1]) + std::fabs(zs.dispLocal[2])) > 1e-5f;
        const bool hasS = (std::fabs(zs.scaleLocal[0] - 1.0f) + std::fabs(zs.scaleLocal[1] - 1.0f) + std::fabs(zs.scaleLocal[2] - 1.0f)) > 5e-4f;
        const bool hasR = (std::fabs(zs.rotLocal[3]) < 0.99999f) &&
                          std::isfinite(zs.rotLocal[0] + zs.rotLocal[1] + zs.rotLocal[2] + zs.rotLocal[3]);
        if (!hasT && !hasS && !hasR) return false;
        float* dst = localSlot(ze.slotIdx);
        if (!std::isfinite(dst[4] + dst[5] + dst[6] + dst[8] + dst[9] + dst[10])) return false;
        if (hasR && std::isfinite(dst[0] + dst[1] + dst[2] + dst[3])) {
            float qBase[4] = {dst[0], dst[1], dst[2], dst[3]};
            qmath::normalize(qBase);
            float qOut[4];
            math::qmul(qBase, zs.rotLocal, qOut);
            qmath::normalize(qOut);
            dst[0] = qOut[0]; dst[1] = qOut[1]; dst[2] = qOut[2]; dst[3] = qOut[3];
        }
        dst[4] += zs.dispLocal[0];
        dst[5] += zs.dispLocal[1];
        dst[6] += zs.dispLocal[2];
        dst[8]  = std::clamp(dst[8]  * zs.scaleLocal[0], 0.40f, 3.00f);
        dst[9]  = std::clamp(dst[9]  * zs.scaleLocal[1], 0.40f, 3.00f);
        dst[10] = std::clamp(dst[10] * zs.scaleLocal[2], 0.40f, 3.00f);
        return true;
    };

    auto applyScrotumSlots = [&]() -> bool {
        if (!rig.hasScrotum || !st.hasScrotumCached) return false;
        bool mod = false;
        if (rig.scrotumSlot >= 0 && rig.scrotumSlot < n) {
            float* sc = localSlot(rig.scrotumSlot);
            if (std::isfinite(sc[4] + sc[5] + sc[6] + sc[8] + sc[9] + sc[10])) {
                sc[4] += st.scrotumShiftLoc[0];
                sc[5] += st.scrotumShiftLoc[1];
                sc[6] += st.scrotumShiftLoc[2];
                if (!rig.hasTesticles) {
                    sc[8]  = std::clamp(sc[8]  * st.scrotumScaleLoc[0], 0.65f, 1.55f);
                    sc[9]  = std::clamp(sc[9]  * st.scrotumScaleLoc[1], 0.65f, 1.55f);
                    sc[10] = std::clamp(sc[10] * st.scrotumScaleLoc[2], 0.65f, 1.55f);
                } else {
                    // Never pancake child testicle ovoids via parent non-uniform scale!
                    sc[8] = 1.0f; sc[9] = 1.0f; sc[10] = 1.0f;
                }
                if (syncFrame && rig.scrotumBoneIdx >= 0) {
                    guardedWriteFrameBone(frame, map, rig.scrotumBoneIdx, actor.totalBones, 0, sc, sc + 4);
                }
                mod = true;
            }
        }
        if (rig.scrotumTugSlot >= 0 && rig.scrotumTugSlot < n) {
            float* tg = localSlot(rig.scrotumTugSlot);
            tg[0] = rig.scrotumTugDefQ[0]; tg[1] = rig.scrotumTugDefQ[1];
            tg[2] = rig.scrotumTugDefQ[2]; tg[3] = rig.scrotumTugDefQ[3];
            tg[4] = rig.scrotumTugDefT[0] + st.scrotumTugLoc[0];
            tg[5] = rig.scrotumTugDefT[1] + st.scrotumTugLoc[1];
            tg[6] = rig.scrotumTugDefT[2] + st.scrotumTugLoc[2];
            tg[8] = 1.0f; tg[9] = 1.0f; tg[10] = 1.0f;
            if (syncFrame && rig.scrotumTugBoneIdx >= 0) {
                guardedWriteFrameBone(frame, map, rig.scrotumTugBoneIdx, actor.totalBones, 0, tg, tg + 4);
            }
            mod = true;
        }
        if (rig.hasTesticles) {
            for (int s = 0; s < 2; ++s) {
                const int16_t ts = rig.testicleSlot[s];
                if (ts < 0 || ts >= n) continue;
                float* td = localSlot(ts);
                td[0] = rig.testicleDefQ[s][0]; td[1] = rig.testicleDefQ[s][1];
                td[2] = rig.testicleDefQ[s][2]; td[3] = rig.testicleDefQ[s][3];
                td[4] = rig.testicleDefT[s][0] + st.testisDispLoc[s][0];
                td[5] = rig.testicleDefT[s][1] + st.testisDispLoc[s][1];
                td[6] = rig.testicleDefT[s][2] + st.testisDispLoc[s][2];
                td[8]  = std::clamp(st.testisScaleLoc[s][0], 0.85f, 1.12f);
                td[9]  = std::clamp(st.testisScaleLoc[s][1], 0.85f, 1.12f);
                td[10] = std::clamp(st.testisScaleLoc[s][2], 0.85f, 1.12f);
                if (syncFrame && rig.testicleBoneIdx[s] >= 0) {
                    guardedWriteFrameBone(frame, map, rig.testicleBoneIdx[s], actor.totalBones, 0, td, td + 4);
                }
                mod = true;
            }
        }
        return mod;
    };

    auto applyBreastPoleSlots = [&]() -> bool {
        bool mod = false;
        for (int bs = 0; bs < 2; ++bs) {
            for (int bp = 0; bp < 3; ++bp) {
                const int16_t ps = rig.breastPoleSlot[bs][bp];
                if (!st.breastPoleValid[bs][bp] || ps < 0 || ps >= n) continue;
                const float* d = st.breastPoleDispLoc[bs][bp];
                if ((std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2])) <= 1e-5f) continue;
                float* dst = localSlot(ps);
                if (!std::isfinite(dst[4] + dst[5] + dst[6])) continue;
                dst[4] += d[0];
                dst[5] += d[1];
                dst[6] += d[2];
                mod = true;
            }
        }
        return mod;
    };

    if (sameFrame) {
        bool anyMod = false;
        for (int z = 0; z < stcp::SZ_COUNT; ++z) anyMod |= applyZoneSlot(z);
        anyMod |= applyBreastPoleSlots();
        anyMod |= applyScrotumSlots();
        return anyMod;
    }

    if (fresh) {
        for (int z = 0; z < stcp::SZ_COUNT; ++z) st.zones[z] = stcp::ZoneDeformState{};
        std::memset(st.scrotumShiftLoc, 0, sizeof(st.scrotumShiftLoc));
        std::memset(st.scrotumTugLoc, 0, sizeof(st.scrotumTugLoc));
        std::memset(st.testisDispLoc, 0, sizeof(st.testisDispLoc));
        for (int s = 0; s < 2; ++s) { st.testisScaleLoc[s][0] = st.testisScaleLoc[s][1] = st.testisScaleLoc[s][2] = 1.0f; }
        st.scrotumScaleLoc[0] = st.scrotumScaleLoc[1] = st.scrotumScaleLoc[2] = 1.0f;
        st.breastHoldFilt[0] = st.breastHoldFilt[1] = 0.0f;
        std::memset(st.breastDispVel,     0, sizeof(st.breastDispVel));
        std::memset(st.breastRotVec,      0, sizeof(st.breastRotVec));
        std::memset(st.breastRotVel,      0, sizeof(st.breastRotVel));
        std::memset(st.breastScaleVel,    0, sizeof(st.breastScaleVel));
        std::memset(st.breastPoleDispLoc, 0, sizeof(st.breastPoleDispLoc));
        std::memset(st.breastPoleVel,     0, sizeof(st.breastPoleVel));
        std::memset(st.breastPoleValid,   0, sizeof(st.breastPoleValid));
        st.diagBreastSamples[0] = st.diagBreastSamples[1] = 0;
        st.diagBreastEffPenMm[0] = st.diagBreastEffPenMm[1] = 0.0f;
        st.diagBreastTiltDeg[0] = st.diagBreastTiltDeg[1] = 0.0f;
        setBreastHoldDamp01(actorIdx, 0, 0.0f);
        setBreastHoldDamp01(actorIdx, 1, 0.0f);
        st.hasScrotumCached = false;
    }

    stcp::g_stcpSolves.fetch_add(1u, std::memory_order_relaxed);
    const float S = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
    const float myFat = std::clamp(myMorph.fatSoftness, 0.75f, 1.65f);

    // Helper: evaluate closest partner SDF across all partners at world point pW
    auto evalAllPartners = [&](const float pW[3], bool skipArms, float outGradW[3],
                               uint8_t& outZone, int& outPartnerLocalIdx) -> float {
        float bestD = 1e9f;
        outZone = 0;
        outPartnerLocalIdx = -1;
        if (outGradW) { outGradW[0] = 0.0f; outGradW[1] = 1.0f; outGradW[2] = 0.0f; }
        for (int pi = 0; pi < pCount; ++pi) {
            float g[3] = {};
            uint8_t z = 0;
            const float d = pSdfs[pi].eval(pW, skipArms, false, g, &z, nullptr);
            if (d < bestD) {
                bestD = d;
                outZone = z;
                outPartnerLocalIdx = pi;
                if (outGradW) std::memcpy(outGradW, g, 12);
            }
        }
        return bestD;
    };

    stcp::ContactSeamObb seams[8]{};
    int seamCount = 0;
    auto pushSeam = [&](const float cW[3], const float nW[3], float radiusM, float str01, uint8_t kind) {
        if (seamCount >= 8 || str01 <= 0.04f) return;
        // Merge with existing close seam from this actor
        for (int i = 0; i < seamCount; ++i) {
            const float dx = cW[0] - seams[i].centerW[0];
            const float dy = cW[1] - seams[i].centerW[1];
            const float dz = cW[2] - seams[i].centerW[2];
            if (dx * dx + dy * dy + dz * dz < 0.055f * 0.055f) {
                if (str01 > seams[i].strength01) {
                    seams[i].strength01 = str01;
                    seams[i].radiusM    = std::max(seams[i].radiusM, radiusM);
                }
                return;
            }
        }
        auto& o = seams[seamCount++];
        std::memcpy(o.centerW, cW, 12);
        std::memcpy(o.axisN,   nW, 12);
        stcp::makeOrthonormalTangentBasis(nW, o.axisT, o.axisB);
        const float r = std::clamp(radiusM, 0.032f, 0.145f);
        o.halfExt[0] = r * 1.35f;
        o.halfExt[1] = r * 1.35f;
        o.halfExt[2] = std::clamp(r * 0.65f, 0.030f, 0.075f);
        o.strength01 = std::clamp(str01, 0.0f, 1.0f);
        o.radiusM    = r;
        o.pairKind   = kind;
    };

    bool anyModified = false;

    // ------------------------------------------------------------------------
    //  A. Multi-Zone Biomechanical Soft-Tissue Conformance + Abdominal Spillover
    // ------------------------------------------------------------------------
    float bellyIndentSum = 0.0f;
    float bellyIndentW   = 0.0f;
    float bellyMorphThick = std::clamp(myMorph.waistRadSc[1], 0.70f, 2.20f);

    for (int z = 0; z < stcp::SZ_COUNT; ++z) {
        const auto& ze = rig.zones[z];
        if (!ze.active || ze.isSpillover) continue;
        if (ze.slotIdx < 0 || ze.slotIdx >= n || ze.boneIdx < 0 || ze.parentBoneIdx < 0) continue;

        float bPosW[3] = {}, bRotW[4] = {}, pRotW[4] = {};
        if (!guardedWorldPos(skelObj, ze.boneIdx, bPosW) ||
            !guardedWorldRot(skelObj, ze.boneIdx, bRotW) ||
            !guardedWorldRot(skelObj, ze.parentBoneIdx, pRotW)) {
            continue;
        }
        qmath::normalize(bRotW);
        qmath::normalize(pRotW);

        // Compute morph-scaled thickness multiplier for this zone
        float myThickMul = 1.0f;
        switch (z) {
            case stcp::SZ_STOM_LOW: case stcp::SZ_STOM_MID: case stcp::SZ_STOM_UP:
                myThickMul = std::clamp(myMorph.waistRadSc[1], 0.72f, 2.20f); break;
            case stcp::SZ_BREAST_L: myThickMul = std::clamp(myMorph.breastRadSc[0][1], 0.65f, 2.10f); break;
            case stcp::SZ_BREAST_R: myThickMul = std::clamp(myMorph.breastRadSc[1][1], 0.65f, 2.10f); break;
            case stcp::SZ_BUTT_L: case stcp::SZ_BUTT_R:
                myThickMul = std::clamp(myMorph.gluteRadSc[1], 0.70f, 2.00f); break;
            case stcp::SZ_THIGH_L: case stcp::SZ_THIGH_L_IN: case stcp::SZ_QUAD_L: case stcp::SZ_HAM_L:
                myThickMul = std::clamp(myMorph.thighRadSc[0], 0.70f, 1.90f); break;
            case stcp::SZ_THIGH_R: case stcp::SZ_THIGH_R_IN: case stcp::SZ_QUAD_R: case stcp::SZ_HAM_R:
                myThickMul = std::clamp(myMorph.thighRadSc[1], 0.70f, 1.90f); break;
            case stcp::SZ_PEC_L: case stcp::SZ_PEC_L_LO: case stcp::SZ_PEC_R: case stcp::SZ_PEC_R_LO:
                myThickMul = std::clamp(myMorph.chestRadSc[1], 0.75f, 1.80f); break;
            default: break;
        }

        // Probe point in world space (bone origin + morph-damped probeOffLoc so heavy belly morphs never overshoot
        // past partner torso centerline and flip the SDF gradient, while effProbeR carries the full morph skin radius!)
        const float offMul = 1.0f + 0.45f * (myThickMul - 1.0f);
        const float offS[3] = {
            ze.probeOffLoc[0] * S * offMul,
            ze.probeOffLoc[1] * S * offMul,
            ze.probeOffLoc[2] * S * offMul,
        };
        float offW[3], probeW[3], outNormW[3];
        math::qrot(bRotW, offS, offW);
        math::qrot(bRotW, ze.outNormLoc, outNormW);
        math::vnorm(outNormW);
        for (int c = 0; c < 3; ++c) probeW[c] = bPosW[c] + offW[c];

        float tgtDispLoc[3]  = {0.0f, 0.0f, 0.0f};
        float tgtScaleLoc[3] = {1.0f, 1.0f, 1.0f};
        float tgtRotLoc[4]   = {0.0f, 0.0f, 0.0f, 1.0f};
        float tgtIndentM     = 0.0f;

        if (pCount > 0) {
            float gW[3] = {};
            uint8_t pZone = 0;
            int pLocIdx = -1;
            const bool skipArms = (z == stcp::SZ_CHEEK_L || z == stcp::SZ_CHEEK_R ||
                                   z == stcp::SZ_BREAST_L || z == stcp::SZ_BREAST_R);
            const float dPart = evalAllPartners(probeW, skipArms, gW, pZone, pLocIdx);
            const float effProbeR = ze.probeRadM * S * std::pow(myThickMul, 0.78f);
            const float rawPen = effProbeR - dPart;

            if (rawPen > 0.002f && pLocIdx >= 0) {
                // Only compress when partner outward normal opposes our outward surface normal (or is oblique)
                const float faceDot = -math::vdot(outNormW, gW);
                const float dirGate = math::smoothstep(-0.25f, 0.25f, faceDot);
                if (dirGate > 0.01f) {
                    const stcp::TissueKind myKind   = static_cast<stcp::TissueKind>(ze.tissueKind);
                    const stcp::TissueKind partKind = stcp::tissueKindFromSdfZone(pZone, pMale[pLocIdx]);
                    const float aPatch = ze.contactPatchRadM * S;

                    float kA = 1.0f, mA = 0.02f, kB = 1.0f, mB = 0.02f;
                    stcp::computeEffectivePatchProps(myKind,   aPatch, myThickMul, myFat, kA, mA);
                    stcp::computeEffectivePatchProps(partKind, aPatch, 1.0f,       pFat[pLocIdx], kB, mB);

                    float dA = 0.0f, dB = 0.0f;
                    stcp::solveTwoBodyCompliance(rawPen * dirGate * strength, kA, mA, kB, mB, dA, dB);
                    dA = stcp::barrierIndent(dA, ze.maxTransM * S * myThickMul * 1.15f);

                    if (dA > 0.0008f) {
                        const auto& tp = stcp::kTissueTable[myKind];
                        stcp::g_stcpZoneHits.fetch_add(1u, std::memory_order_relaxed);
                        tgtIndentM = dA;

                        // Blend indentation direction smoothly between partner SDF outward normal (+gW pushes our surface inward!)
                        // and -outNormW so oblique shear never drags bone sideways unnaturally.
                        float pushW[3] = {
                            0.65f * gW[0] - 0.35f * outNormW[0],
                            0.65f * gW[1] - 0.35f * outNormW[1],
                            0.65f * gW[2] - 0.35f * outNormW[2],
                        };
                        if (!math::vnorm(pushW)) {
                            pushW[0] = -outNormW[0]; pushW[1] = -outNormW[1]; pushW[2] = -outNormW[2];
                        }

                        // Parent-local translation delta (divided by entityScale since SKEL_ROOT carries S)
                        float qParInv[4], pushParLoc[3];
                        math::qconj(pRotW, qParInv);
                        math::qrot(qParInv, pushW, pushParLoc);
                        const float transMag = std::min(dA * ze.transShare, ze.maxTransM * S * myThickMul) / S;
                        for (int c = 0; c < 3; ++c) tgtDispLoc[c] = pushParLoc[c] * transMag;

                        // Volume-preserving non-uniform bone-local scale (compress along contact normal, expand transversely!)
                        float qBoneInv[4], pushBoneLoc[3];
                        math::qconj(bRotW, qBoneInv);
                        math::qrot(qBoneInv, pushW, pushBoneLoc);
                        const float effDepth = std::max(effProbeR * 1.35f, 0.045f * S);
                        const float sN = 1.0f - std::clamp((dA * (1.25f - 0.55f * ze.transShare)) / effDepth,
                                                           0.0f, 1.0f - tp.minScaleN);
                        stcp::computeAnisoBoneScale(pushBoneLoc, sN, tp.bulgeFrac, tp.minScaleN, tp.maxScaleT, tgtScaleLoc);

                        // Accumulate abdominal indentation for visceral/fat lateral flank spillover!
                        if (z == stcp::SZ_STOM_LOW || z == stcp::SZ_STOM_MID || z == stcp::SZ_STOM_UP) {
                            const float wZ = (z == stcp::SZ_STOM_MID) ? 1.0f : 0.70f;
                            bellyIndentSum += dA * wZ;
                            bellyIndentW   += wZ;
                            stcp::stcpAtomicMax(stcp::g_stcpMaxBellyIndentMm, static_cast<int>(dA * 1000.0f));
                        } else if (z >= stcp::SZ_THIGH_L && z <= stcp::SZ_HAM_R) {
                            stcp::stcpAtomicMax(stcp::g_stcpMaxThighIndentMm, static_cast<int>(dA * 1000.0f));
                        }

                        // Emit Pre-DoF Contact Crease Seam OBB at the true midplane skin seam!
                        float seamCenterW[3];
                        for (int c = 0; c < 3; ++c) seamCenterW[c] = probeW[c] - gW[c] * std::min(dB, 0.030f * S);
                        const float seamStr = math::smoothstep(0.003f, 0.028f, rawPen * dirGate);
                        const uint8_t pKind = (z >= stcp::SZ_THIGH_L && z <= stcp::SZ_HAM_R) ? 1u
                                            : (z == stcp::SZ_BREAST_L || z == stcp::SZ_BREAST_R) ? 2u
                                            : (z == stcp::SZ_BUTT_L || z == stcp::SZ_BUTT_R) ? 4u : 0u;
                        pushSeam(seamCenterW, gW, aPatch, seamStr, pKind);
                    }
                }
            }
        }

        // V10: Density-based Self + Seqlocked Partner Hand/Finger-to-Breast 2nd-Order Elastic Physics:
        //   - Reads partner hand indenters strictly from seqlocked g_actorHandIndents[ai] (ZERO cross-thread race!)
        //   - Includes all 5 extrapolated distal fingertips + palm center with C1-smooth weights & entry blend
        //   - NO PSContactAoMain hand-on-breast decal (eliminates DLSS-RR smeared dark marks/trails!)
        //   - 2nd-order viscoelastic spring-damper for disp, rotVec, scale & Boussinesq pole basin (no nipple crater!)
        int   breastSideCur = -1;
        bool  breastInContactNow = false;
        float tgtRotVec[3] = {0.0f, 0.0f, 0.0f};
        if ((z == stcp::SZ_BREAST_L || z == stcp::SZ_BREAST_R) &&
            g_actorWorldSdf[actorIdx].valid && g_actorWorldSdf[actorIdx].worldSdf.hasBreasts()) {
            const int bSide = (z == stcp::SZ_BREAST_L) ? 0 : 1;
            breastSideCur = bSide;
            const auto& mySdf = g_actorWorldSdf[actorIdx].worldSdf;
            const auto& ep = mySdf.prims[mySdf.breastStartIdx + bSide];

            auto evalSingleBreast = [&](const float p[3], float outGrad[3]) -> float {
                const float rel[3] = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
                float loc[3];
                math::qrot(ep.qInv, rel, loc);
                const float x0 = loc[0] / ep.r[0], y0 = loc[1] / ep.r[1], z0 = loc[2] / ep.r[2];
                const float k0 = std::sqrt(x0 * x0 + y0 * y0 + z0 * z0);
                const float gx = x0 / ep.r[0], gy = y0 / ep.r[1], gz = z0 / ep.r[2];
                const float k1 = std::sqrt(gx * gx + gy * gy + gz * gz);
                if (k1 > 1e-6f) {
                    const float inv = 1.0f / k1;
                    const float gLoc[3] = {gx * inv, gy * inv, gz * inv};
                    math::qrot(ep.qFwd, gLoc, outGrad);
                    return k0 * (k0 - 1.0f) / k1;
                }
                const float fwd[3] = {0.0f, 1.0f, 0.0f};
                math::qrot(ep.qFwd, fwd, outGrad);
                return -std::min(ep.r[0], std::min(ep.r[1], ep.r[2]));
            };

            // [0]=hand, [1..3]=t0/t1/t2, [4..5]=i1/i2, [6..7]=m1/m2, [8..9]=r1/r2, [10..11]=p1/p2, [12..16]=extrap tips
            static constexpr int kPtsH = ActorHandIndentCache::kPtsPerHand;
            static constexpr float kIndentRad[kPtsH] = {
                0.018f, 0.013f, 0.011f, 0.0095f,
                0.010f, 0.0085f, 0.010f, 0.0085f,
                0.0095f, 0.0080f, 0.0085f, 0.0075f,
                0.0085f, 0.0080f, 0.0080f, 0.0075f, 0.0070f
            };
            static constexpr float kPatchRad[kPtsH] = {
                0.034f, 0.024f, 0.022f, 0.020f,
                0.020f, 0.018f, 0.020f, 0.018f,
                0.019f, 0.017f, 0.017f, 0.016f,
                0.018f, 0.018f, 0.018f, 0.017f, 0.016f
            };
            static constexpr float kAreaWt[kPtsH] = {
                2.20f, 1.00f, 1.00f, 1.00f,
                1.00f, 1.00f, 1.00f, 1.00f,
                1.00f, 1.00f, 0.90f, 0.90f,
                1.25f, 1.25f, 1.25f, 1.15f, 1.10f
            };
            static constexpr uint8_t kIsThumbPt[kPtsH] = {
                0, 1, 1, 1,  0, 0, 0, 0,  0, 0, 0, 0,  1, 0, 0, 0, 0
            };

            constexpr int kMaxHandSamples = 128;
            stcp::HandBreastSample samples[kMaxHandSamples];
            int sampleCount = 0;

            for (int ai = 0; ai < nAct && sampleCount < kMaxHandSamples; ++ai) {
                const auto& aSlot = state->actors[ai];
                if (!aSlot.active || !aSlot.softContact.hasHandIndenters) continue;
                const bool isSelfActor = (ai == actorIdx);
                float aS = (aSlot.entityScale > 0.25f) ? aSlot.entityScale : 1.0f;

                ActorHandIndentCache hSnap{};
                if (isSelfActor) {
                    // Self skeleton is already updated on THIS thread — gather directly into hSnap.
                    hSnap.entityScale = aS;
                    for (int hSide = 0; hSide < 2; ++hSide) {
                        uint32_t m = 0u;
                        for (int k = 0; k < stcp::SoftTissueContactRig::kHandIndentCount; ++k) {
                            const int16_t bi = aSlot.softContact.handIndentBones[hSide][k];
                            if (bi >= 0 && guardedWorldPos(skelObj, bi, hSnap.pts[hSide][k])) {
                                m |= (1u << k);
                            }
                        }
                        static constexpr int kTipA[5] = {2, 4, 6, 8, 10};
                        static constexpr int kTipB[5] = {3, 5, 7, 9, 11};
                        static constexpr float kTipExt[5] = {0.028f, 0.024f, 0.024f, 0.022f, 0.020f};
                        for (int fi = 0; fi < 5; ++fi) {
                            if ((m & (1u << kTipA[fi])) && (m & (1u << kTipB[fi]))) {
                                const float* pA = hSnap.pts[hSide][kTipA[fi]];
                                const float* pB = hSnap.pts[hSide][kTipB[fi]];
                                float dir[3] = {pB[0] - pA[0], pB[1] - pA[1], pB[2] - pA[2]};
                                if (math::vnorm(dir)) {
                                    for (int c = 0; c < 3; ++c) hSnap.pts[hSide][12 + fi][c] = pB[c] + kTipExt[fi] * aS * dir[c];
                                    m |= (1u << (12 + fi));
                                }
                            }
                        }
                        hSnap.mask[hSide] = m;
                    }
                    hSnap.valid = 1;
                } else {
                    // Partner skeleton: read STRICTLY from seqlocked cache (zero torn/mid-update reads!)
                    if (!readPartnerHandIndents(ai, aSlot.skelObj, nowSec, hSnap)) continue;
                    aS = (hSnap.entityScale > 0.25f) ? hSnap.entityScale : aS;
                }

                for (int hSide = 0; hSide < 2 && sampleCount < kMaxHandSamples; ++hSide) {
                    const uint32_t m = hSnap.mask[hSide];
                    if ((m & 1u) == 0u) continue;
                    const float* pHand = hSnap.pts[hSide][0];
                    // Broadphase early-out (hand > 28cm from breast ellipsoid center)
                    const float dxH = pHand[0] - ep.p0[0];
                    const float dyH = pHand[1] - ep.p0[1];
                    const float dzH = pHand[2] - ep.p0[2];
                    if (dxH * dxH + dyH * dyH + dzH * dzH > 0.28f * 0.28f) continue;

                    float gHand[3] = {0.0f, 1.0f, 0.0f};
                    const float dHand = evalSingleBreast(pHand, gHand);
                    const float handEntryConf = math::smoothstep(-0.010f * S, +0.012f * S, dHand);

                    float gThumbEntry[3] = {gHand[0], gHand[1], gHand[2]};
                    float thumbEntryConf = handEntryConf;
                    if (m & (1u << 1)) {
                        float gT0[3] = {};
                        const float dT0 = evalSingleBreast(hSnap.pts[hSide][1], gT0);
                        const float t0Conf = math::smoothstep(-0.010f * S, +0.012f * S, dT0);
                        if (t0Conf > thumbEntryConf) {
                            std::memcpy(gThumbEntry, gT0, 12);
                            thumbEntryConf = t0Conf;
                        }
                    }

                    // Use palm center midpoint (hand -> middle knuckle) when available so palm presses match surface nicely
                    float pPalmC[3] = {pHand[0], pHand[1], pHand[2]};
                    if (m & (1u << 6)) {
                        for (int c = 0; c < 3; ++c) pPalmC[c] = 0.55f * pHand[c] + 0.45f * hSnap.pts[hSide][6][c];
                    }

                    for (int k = 0; k < kPtsH && sampleCount < kMaxHandSamples; ++k) {
                        if ((m & (1u << k)) == 0u) continue;
                        auto& sp = samples[sampleCount++];
                        std::memcpy(sp.posW, (k == 0) ? pPalmC : hSnap.pts[hSide][k], 12);
                        sp.radiusM    = kIndentRad[k] * aS;
                        sp.patchRadM  = kPatchRad[k] * aS;
                        sp.areaWeight = kAreaWt[k];
                        sp.isThumb    = kIsThumbPt[k];
                        if (sp.isThumb) {
                            std::memcpy(sp.entryGradW, gThumbEntry, 12);
                            sp.entryConf = thumbEntryConf;
                        } else {
                            std::memcpy(sp.entryGradW, gHand, 12);
                            sp.entryConf = handEntryConf;
                        }
                    }
                }
            }

            st.diagBreastSamples[bSide] = sampleCount;
            st.diagBreastEffPenMm[bSide] = 0.0f;
            st.diagBreastTiltDeg[bSide] = 0.0f;

            if (sampleCount > 0) {
                const float brFwdLoc[3] = {0.0f, 1.0f, 0.0f};
                float brOutW[3] = {0.0f, 1.0f, 0.0f};
                math::qrot(ep.qFwd, brFwdLoc, brOutW);
                math::vnorm(brOutW);
                stcp::HandBreastSolveOutput hbo{};
                stcp::solveHandBreastContact(bPosW, ep.p0, brOutW, samples, sampleCount, S, myThickMul, myFat,
                                             ze.maxTransM, strength, evalSingleBreast, hbo);
                const float rawHold = hbo.inContact
                    ? math::smoothstep(0.002f, 0.018f, hbo.effPenM)
                    : 0.0f;
                st.breastHoldFilt[bSide] = fresh
                    ? rawHold
                    : stcp::stepAsymmetricExp(st.breastHoldFilt[bSide], rawHold, dt, 0.045f, 0.14f);
                setBreastHoldDamp01(actorIdx, bSide, st.breastHoldFilt[bSide]);

                bool poleHasContact = false;
                float poleContactW[3] = {};
                float polePushW[3]    = {0.0f, 1.0f, 0.0f};
                float poleDepthM      = 0.0f;
                if (hbo.inContact) {
                    breastInContactNow = true;
                    st.diagBreastEffPenMm[bSide] = hbo.effPenM * 1000.0f;
                    st.diagBreastTiltDeg[bSide]  = hbo.tiltAngleRad * (180.0f / 3.14159265358979323846f);
                    stcp::g_stcpZoneHits.fetch_add(1u, std::memory_order_relaxed);
                    float qParInv[4], dispParLoc[3];
                    math::qconj(pRotW, qParInv);
                    math::qrot(qParInv, hbo.dispW, dispParLoc);
                    const float maxLoc = (ze.maxTransM * S * std::clamp(myThickMul, 0.70f, 1.85f) * 1.25f) / S;
                    for (int c = 0; c < 3; ++c) tgtDispLoc[c] += dispParLoc[c] / S;
                    const float dMag = math::vlen(tgtDispLoc);
                    if (dMag > maxLoc && dMag > 1e-6f) {
                        const float k = maxLoc / dMag;
                        for (int c = 0; c < 3; ++c) tgtDispLoc[c] *= k;
                    }

                    // Volume-preserving anisotropic squash/bulge driven by hand/finger indentation
                    const auto& tpB = stcp::kTissueTable[stcp::TISSUE_BREAST];
                    const float dEff = std::max(tgtIndentM, hbo.indentBreastM);
                    tgtIndentM = dEff;
                    float qBoneInv[4], pushBoneLoc[3];
                    math::qconj(bRotW, qBoneInv);
                    math::qrot(qBoneInv, hbo.pushDirW, pushBoneLoc);
                    const float effDepth = std::max(ze.probeRadM * S * std::pow(myThickMul, 0.78f) * 1.45f, 0.052f * S);
                    const float sN = 1.0f - std::clamp((dEff * (1.05f - 0.45f * ze.transShare)) / effDepth,
                                                       0.0f, 1.0f - tpB.minScaleN);
                    stcp::computeAnisoBoneScale(pushBoneLoc, sN, tpB.bulgeFrac, tpB.minScaleN, tpB.maxScaleT, tgtScaleLoc);

                    // Bone-local nipple-lift tilt delta as axis-angle vector (smooth 2nd-order spring target!)
                    if (hbo.tiltAngleRad > 0.001f) {
                        float axLoc[3];
                        math::qrot(qBoneInv, hbo.tiltAxisW, axLoc);
                        if (math::vnorm(axLoc)) {
                            for (int c = 0; c < 3; ++c) tgtRotVec[c] = axLoc[c] * hbo.tiltAngleRad;
                            qmath::fromAxisAngle(axLoc, hbo.tiltAngleRad, tgtRotLoc);
                            qmath::normalize(tgtRotLoc);
                        }
                    }

                    // V10: NO pushSeam(..., 5u) here! GTA VI's native RTGI/RTAO already shadows hand-breast contact,
                    // while PSContactAoMain lacked motion vectors and smeared dark fingertip trails under DLSS-RR!
                    poleHasContact = true;
                    std::memcpy(poleContactW, hbo.contactPosW, 12);
                    std::memcpy(polePushW, hbo.pushDirW, 12);
                    poleDepthM = dEff;
                } else if (tgtIndentM > 0.0008f) {
                    breastInContactNow = true;
                    poleHasContact = true;
                    std::memcpy(poleContactW, probeW, 12);
                    polePushW[0] = -outNormW[0]; polePushW[1] = -outNormW[1]; polePushW[2] = -outNormW[2];
                    poleDepthM = tgtIndentM;
                }

                // V10: Gentle Boussinesq breast-pole basin driven by 2nd-order elastic springs (NO tanAway nipple crater!)
                {
                    const float fullDispS[3] = {tgtDispLoc[0] * S, tgtDispLoc[1] * S, tgtDispLoc[2] * S};
                    float fullDispW[3] = {};
                    math::qrot(pRotW, fullDispS, fullDispW);
                    const float pFreq = poleHasContact ? 3.2f : 2.8f;
                    const float pZeta = poleHasContact ? 0.95f : 0.82f;
                    for (int bp = 0; bp < 3; ++bp) {
                        const int16_t pBi  = rig.breastPoleBoneIdx[bSide][bp];
                        const int16_t pPar = rig.breastPoleParentBone[bSide][bp];
                        if (pBi < 0 || pPar < 0) continue;
                        float tgtPoleLoc[3] = {0.0f, 0.0f, 0.0f};
                        if (poleHasContact) {
                            float polePosW[3] = {}, poleParRotW[4] = {};
                            if (guardedWorldPos(skelObj, pBi, polePosW) && guardedWorldRot(skelObj, pPar, poleParRotW)) {
                                qmath::normalize(poleParRotW);
                                const float away[3] = {
                                    polePosW[0] - poleContactW[0],
                                    polePosW[1] - poleContactW[1],
                                    polePosW[2] - poleContactW[2],
                                };
                                const float d2 = away[0]*away[0] + away[1]*away[1] + away[2]*away[2];
                                const float sigma = (bp == 0 ? 0.065f : (bp == 1 ? 0.055f : 0.058f)) * S;
                                const float wBasin = std::exp(-d2 / (2.0f * sigma * sigma));
                                float poleDispW[3] = {};
                                if (bp == 0) {
                                    // Top breast (sibling of SEC_Full): follows torso mount partially + smooth local depression
                                    const float inMag = 0.42f * wBasin * poleDepthM;
                                    for (int c = 0; c < 3; ++c) poleDispW[c] = 0.45f * fullDispW[c] + inMag * polePushW[c];
                                    const float pLen = math::vlen(poleDispW);
                                    const float pCap = 0.014f * S;
                                    if (pLen > pCap && pLen > 1e-6f) {
                                        const float sc = pCap / pLen;
                                        for (int c = 0; c < 3; ++c) poleDispW[c] *= sc;
                                    }
                                } else if (bp == 1) {
                                    // Mid/nipple (child of SEC_Full): gentle local dimple ONLY (no tanAway shear crater!)
                                    const float inMag = 0.14f * wBasin * poleDepthM;
                                    for (int c = 0; c < 3; ++c) poleDispW[c] = inMag * polePushW[c];
                                    const float pLen = math::vlen(poleDispW);
                                    const float pCap = 0.0040f * S;
                                    if (pLen > pCap && pLen > 1e-6f) {
                                        const float sc = pCap / pLen;
                                        for (int c = 0; c < 3; ++c) poleDispW[c] *= sc;
                                    }
                                } else {
                                    // Bot breast (child of SEC_Full): smooth local lower-slope depression (no tanAway shear!)
                                    const float inMag = 0.26f * wBasin * poleDepthM;
                                    for (int c = 0; c < 3; ++c) poleDispW[c] = inMag * polePushW[c];
                                    const float pLen = math::vlen(poleDispW);
                                    const float pCap = 0.0070f * S;
                                    if (pLen > pCap && pLen > 1e-6f) {
                                        const float sc = pCap / pLen;
                                        for (int c = 0; c < 3; ++c) poleDispW[c] *= sc;
                                    }
                                }
                                float qPPInv[4], dispPL[3];
                                math::qconj(poleParRotW, qPPInv);
                                math::qrot(qPPInv, poleDispW, dispPL);
                                for (int c = 0; c < 3; ++c) tgtPoleLoc[c] = dispPL[c] / S;
                            }
                        }
                        if (fresh || !st.breastPoleValid[bSide][bp]) {
                            std::memcpy(st.breastPoleDispLoc[bSide][bp], tgtPoleLoc, 12);
                            std::memset(st.breastPoleVel[bSide][bp], 0, 12);
                            st.breastPoleValid[bSide][bp] = true;
                        } else {
                            stcp::stepSecondOrderSpringVec3(st.breastPoleDispLoc[bSide][bp],
                                                            st.breastPoleVel[bSide][bp],
                                                            tgtPoleLoc, dt, pFreq, pZeta, 0.075f, 2.8f);
                        }
                    }
                }
            } else {
                st.breastHoldFilt[bSide] = fresh
                    ? 0.0f
                    : stcp::stepAsymmetricExp(st.breastHoldFilt[bSide], 0.0f, dt, 0.045f, 0.14f);
                setBreastHoldDamp01(actorIdx, bSide, st.breastHoldFilt[bSide]);
                for (int bp = 0; bp < 3; ++bp) {
                    const float zT[3] = {0.0f, 0.0f, 0.0f};
                    if (fresh || !st.breastPoleValid[bSide][bp]) {
                        std::memcpy(st.breastPoleDispLoc[bSide][bp], zT, 12);
                        std::memset(st.breastPoleVel[bSide][bp], 0, 12);
                        st.breastPoleValid[bSide][bp] = true;
                    } else {
                        stcp::stepSecondOrderSpringVec3(st.breastPoleDispLoc[bSide][bp],
                                                        st.breastPoleVel[bSide][bp],
                                                        zT, dt, 2.8f, 0.82f, 0.075f, 2.8f);
                    }
                }
            }
        }

        // Dynamic filter: 2nd-order elastic spring-damper for breasts, asymmetric 1st-order for other zones
        const auto& tp = stcp::kTissueTable[ze.tissueKind < stcp::TISSUE_COUNT ? ze.tissueKind : stcp::TISSUE_ABDOMEN];
        auto& zs = st.zones[z];
        if (fresh || !zs.valid) {
            std::memcpy(zs.dispLocal, tgtDispLoc, 12);
            std::memcpy(zs.scaleLocal, tgtScaleLoc, 12);
            std::memcpy(zs.rotLocal, tgtRotLoc, 16);
            if (breastSideCur >= 0) {
                std::memset(st.breastDispVel[breastSideCur], 0, 12);
                std::memcpy(st.breastRotVec[breastSideCur], tgtRotVec, 12);
                std::memset(st.breastRotVel[breastSideCur], 0, 12);
                std::memset(st.breastScaleVel[breastSideCur], 0, 12);
            }
            zs.indentM = tgtIndentM;
            zs.valid   = true;
        } else if (breastSideCur >= 0 && dt > 1e-5f) {
            const float fHz  = breastInContactNow ? 3.2f : 2.8f;
            const float zeta = breastInContactNow ? 0.95f : 0.82f;
            stcp::stepSecondOrderSpringVec3(zs.dispLocal, st.breastDispVel[breastSideCur],
                                            tgtDispLoc, dt, fHz, zeta, 0.100f, 3.2f);
            stcp::stepSecondOrderSpringVec3(st.breastRotVec[breastSideCur], st.breastRotVel[breastSideCur],
                                            tgtRotVec, dt, fHz, zeta, 0.95f, 18.0f);
            const float rAng = math::vlen(st.breastRotVec[breastSideCur]);
            if (rAng > 1e-4f) {
                const float rAx[3] = {
                    st.breastRotVec[breastSideCur][0] / rAng,
                    st.breastRotVec[breastSideCur][1] / rAng,
                    st.breastRotVec[breastSideCur][2] / rAng,
                };
                qmath::fromAxisAngle(rAx, std::min(rAng, 0.24f), zs.rotLocal);
                qmath::normalize(zs.rotLocal);
            } else {
                zs.rotLocal[0] = zs.rotLocal[1] = zs.rotLocal[2] = 0.0f; zs.rotLocal[3] = 1.0f;
            }
            float scD[3]    = {zs.scaleLocal[0] - 1.0f, zs.scaleLocal[1] - 1.0f, zs.scaleLocal[2] - 1.0f};
            float tgtScD[3] = {tgtScaleLoc[0] - 1.0f, tgtScaleLoc[1] - 1.0f, tgtScaleLoc[2] - 1.0f};
            stcp::stepSecondOrderSpringVec3(scD, st.breastScaleVel[breastSideCur],
                                            tgtScD, dt, fHz, zeta, 0.55f, 10.0f);
            for (int c = 0; c < 3; ++c) {
                zs.scaleLocal[c] = std::clamp(1.0f + scD[c], tp.minScaleN, tp.maxScaleT);
            }
            zs.indentM = stcp::stepAsymmetricExp(zs.indentM, tgtIndentM, dt, tp.tauAttackS, tp.tauReleaseS);
        } else {
            stcp::stepAsymmetricVec3(zs.dispLocal, tgtDispLoc, dt, tp.tauAttackS, tp.tauReleaseS);
            for (int c = 0; c < 3; ++c) {
                const float curD = zs.scaleLocal[c] - 1.0f;
                const float tgtD = tgtScaleLoc[c] - 1.0f;
                zs.scaleLocal[c] = 1.0f + stcp::stepAsymmetricExp(curD, tgtD, dt, tp.tauAttackS, tp.tauReleaseS);
            }
            const bool rotAtk = (std::fabs(tgtRotLoc[3]) < std::fabs(zs.rotLocal[3]));
            const float tauR = std::max(0.002f, rotAtk ? tp.tauAttackS : tp.tauReleaseS);
            const float aR   = (dt > 1e-6f) ? (1.0f - std::exp(-dt / tauR)) : 0.0f;
            if (aR > 0.0f) {
                float qNext[4];
                qmath::slerp(zs.rotLocal, tgtRotLoc, aR, qNext);
                qmath::normalize(qNext);
                std::memcpy(zs.rotLocal, qNext, 16);
            }
            zs.indentM = stcp::stepAsymmetricExp(zs.indentM, tgtIndentM, dt, tp.tauAttackS, tp.tauReleaseS);
        }
        anyModified |= applyZoneSlot(z);
    }
    anyModified |= applyBreastPoleSlots();

    // ------------------------------------------------------------------------
    //  B. Abdominal Visceral & Fat Lateral Flank Spillover
    //     (BM_Stomach_L/R_low + BM_L/R_Spine2 + MH_L/R_Latissimus)
    // ------------------------------------------------------------------------
    // When the anterior belly is compressed by d_belly, incompressible intra-abdominal volume + SAT
    // redistributes laterally around the pressing body (+8..22 mm/side scaled by belly morph fullness)!
    const float avgBellyIndent = (bellyIndentW > 1e-4f) ? (bellyIndentSum / bellyIndentW) : 0.0f;
    const float flankSpillM = std::min(avgBellyIndent * (0.30f + 0.16f * std::clamp(bellyMorphThick - 0.8f, 0.0f, 1.4f)),
                                       0.020f * S * std::clamp(bellyMorphThick, 0.85f, 1.55f));
    const int flankIds[6] = {
        stcp::SZ_STOM_L_LOW, stcp::SZ_STOM_R_LOW,
        stcp::SZ_FLANK_L,    stcp::SZ_FLANK_R,
        stcp::SZ_LAT_L,      stcp::SZ_LAT_R
    };
    for (int fi = 0; fi < 6; ++fi) {
        const int zid = flankIds[fi];
        const auto& ze = rig.zones[zid];
        if (!ze.active || ze.slotIdx < 0 || ze.slotIdx >= n || ze.boneIdx < 0 || ze.parentBoneIdx < 0) continue;

        float bRotW[4] = {}, pRotW[4] = {};
        if (!guardedWorldRot(skelObj, ze.boneIdx, bRotW) || !guardedWorldRot(skelObj, ze.parentBoneIdx, pRotW)) continue;
        qmath::normalize(bRotW);
        qmath::normalize(pRotW);

        float tgtDispLoc[3]  = {0.0f, 0.0f, 0.0f};
        float tgtScaleLoc[3] = {1.0f, 1.0f, 1.0f};
        const float share = (zid == stcp::SZ_STOM_L_LOW || zid == stcp::SZ_STOM_R_LOW) ? 1.10f
                          : (zid == stcp::SZ_FLANK_L    || zid == stcp::SZ_FLANK_R)    ? 0.90f
                                                                                       : 0.42f;
        const float spillNow = flankSpillM * share;
        if (spillNow > 0.0005f) {
            float outW[3], qParInv[4], outParLoc[3];
            math::qrot(bRotW, ze.outNormLoc, outW);
            math::qconj(pRotW, qParInv);
            math::qrot(qParInv, outW, outParLoc);
            for (int c = 0; c < 3; ++c) tgtDispLoc[c] = outParLoc[c] * (spillNow / S);
            // Gentle lateral fullness swell on flank bone scale
            const float swell = 1.0f + std::clamp(spillNow / (0.14f * S), 0.0f, 0.12f);
            for (int c = 0; c < 3; ++c) {
                const float wAx = ze.outNormLoc[c] * ze.outNormLoc[c];
                tgtScaleLoc[c] = 1.0f + wAx * (swell - 1.0f);
            }
        }
        const auto& tp = stcp::kTissueTable[stcp::TISSUE_ABDOMEN];
        auto& zs = st.zones[zid];
        if (fresh || !zs.valid) {
            std::memcpy(zs.dispLocal, tgtDispLoc, 12);
            std::memcpy(zs.scaleLocal, tgtScaleLoc, 12);
            zs.indentM = spillNow;
            zs.valid   = true;
        } else {
            stcp::stepAsymmetricVec3(zs.dispLocal, tgtDispLoc, dt, tp.tauAttackS, tp.tauReleaseS);
            for (int c = 0; c < 3; ++c) {
                zs.scaleLocal[c] = 1.0f + stcp::stepAsymmetricExp(zs.scaleLocal[c] - 1.0f, tgtScaleLoc[c] - 1.0f,
                                                                  dt, tp.tauAttackS, tp.tauReleaseS);
            }
            zs.indentM = stcp::stepAsymmetricExp(zs.indentM, spillNow, dt, tp.tauAttackS, tp.tauReleaseS);
        }
        anyModified |= applyZoneSlot(zid);
    }

    // ------------------------------------------------------------------------
    //  C. Bilateral Male Scrotum + Testicles Tangent-Plane Splay Physics
    // ------------------------------------------------------------------------
    if (rig.hasScrotum && actor.penis.isMale && actor.facial.lowerUndressed &&
        rig.scrotumBoneIdx >= 0 && rig.scrotumParentBone >= 0) {
        float scPosW[3] = {}, scRotW[4] = {}, scParRotW[4] = {};
        if (guardedWorldPos(skelObj, rig.scrotumBoneIdx, scPosW) &&
            guardedWorldRot(skelObj, rig.scrotumBoneIdx, scRotW) &&
            guardedWorldRot(skelObj, rig.scrotumParentBone, scParRotW)) {
            qmath::normalize(scRotW);
            qmath::normalize(scParRotW);

            stcp::ScrotumSolveInput sIn{};
            std::memcpy(sIn.scrotumPos, scPosW, 12);
            math::qrot(scRotW, rig.scrotumRightLoc, sIn.scrotumRight); math::vnorm(sIn.scrotumRight);
            math::qrot(scRotW, rig.scrotumFwdLoc,   sIn.scrotumFwd);   math::vnorm(sIn.scrotumFwd);
            math::qrot(scRotW, rig.scrotumUpLoc,    sIn.scrotumUp);    math::vnorm(sIn.scrotumUp);
            sIn.entityScale      = S;
            sIn.arousal01        = std::clamp(actor.facial.excitement01, 0.0f, 1.0f);
            sIn.hasTesticleBones = rig.hasTesticles;

            if (rig.hasTesticles) {
                for (int s = 0; s < 2; ++s) {
                    // Convert rest defTrans (in MH_C_Scrotum local axes) into scrotum-char (R, F, U) meters!
                    const float* dtT = rig.testicleDefT[s];
                    sIn.restTestisChar[s][0] = math::vdot(dtT, rig.scrotumRightLoc) * S;
                    sIn.restTestisChar[s][1] = math::vdot(dtT, rig.scrotumFwdLoc)   * S;
                    sIn.restTestisChar[s][2] = math::vdot(dtT, rig.scrotumUpLoc)    * S;
                }
            } else {
                sIn.restTestisChar[0][0] = -0.016f * S; sIn.restTestisChar[0][1] = 0.0f; sIn.restTestisChar[0][2] = -0.027f * S;
                sIn.restTestisChar[1][0] = +0.016f * S; sIn.restTestisChar[1][1] = 0.0f; sIn.restTestisChar[1][2] = -0.027f * S;
            }

            // Snapshot own thighs for medial pocket clamping
            float ownThA[2][3] = {}, ownThB[2][3] = {}, ownThR[2][2] = {};
            bool hasOwnTh = false;
            {
                const auto& meSdf = g_actorWorldSdf[actorIdx];
                if (meSdf.valid && meSdf.hasOwnThighs) {
                    std::memcpy(ownThA, meSdf.ownThighA, sizeof(ownThA));
                    std::memcpy(ownThB, meSdf.ownThighB, sizeof(ownThB));
                    std::memcpy(ownThR, meSdf.ownThighR, sizeof(ownThR));
                    hasOwnTh = true;
                }
            }

            stcp::ScrotumSolveOutput sOut{};
            if (pCount > 0) {
                stcp::solveScrotumContact(
                    sIn,
                    [&](const float pW[3], float outGW[3]) -> float {
                        uint8_t dummyZ = 0; int dummyPi = -1;
                        return evalAllPartners(pW, false, outGW, dummyZ, dummyPi);
                    },
                    [&](const float pW[3], float outGW[3]) -> float {
                        if (!hasOwnTh) return 1e9f;
                        float g0[3], g1[3];
                        const float d0 = evalSingleTaperedCapsule(pW, ownThA[0], ownThB[0], ownThR[0][0], ownThR[0][1], g0);
                        const float d1 = evalSingleTaperedCapsule(pW, ownThA[1], ownThB[1], ownThR[1][0], ownThR[1][1], g1);
                        if (d0 <= d1) { std::memcpy(outGW, g0, 12); return d0; }
                        std::memcpy(outGW, g1, 12); return d1;
                    },
                    sOut);
            }

            // Convert scrotum-char outputs into exact bone-local coordinates (scaled by 1/S and strength)
            const float strS = std::min(strength, 1.35f);
            auto charVecToScrotumLoc = [&](const float c[3], float outL[3]) {
                for (int k = 0; k < 3; ++k) {
                    outL[k] = (rig.scrotumRightLoc[k] * c[0] + rig.scrotumFwdLoc[k] * c[1] + rig.scrotumUpLoc[k] * c[2]) * (strS / S);
                }
            };
            // Scrotum shift in parent (BM_pelvisFront) local space
            float scShiftW[3] = {}, qScParInv[4], tgtScShiftLoc[3] = {};
            for (int k = 0; k < 3; ++k) {
                scShiftW[k] = (sIn.scrotumRight[k] * sOut.scrotumShiftChar[0] +
                               sIn.scrotumFwd[k]   * sOut.scrotumShiftChar[1] +
                               sIn.scrotumUp[k]    * sOut.scrotumShiftChar[2]) * (strS / S);
            }
            math::qconj(scParRotW, qScParInv);
            math::qrot(qScParInv, scShiftW, tgtScShiftLoc);

            float tgtTugLoc[3] = {};
            charVecToScrotumLoc(sOut.scrotumTugChar, tgtTugLoc);

            float tgtTestisLoc[2][3] = {};
            float tgtTestisSc[2][3]  = {{1,1,1},{1,1,1}};
            for (int s = 0; s < 2; ++s) {
                charVecToScrotumLoc(sOut.testisDispChar[s], tgtTestisLoc[s]);
                if (sOut.testisSquashN[s] < 0.999f) {
                    float dirL[3];
                    for (int k = 0; k < 3; ++k) {
                        dirL[k] = rig.scrotumRightLoc[k] * sOut.testisSquashDir[s][0] +
                                  rig.scrotumFwdLoc[k]   * sOut.testisSquashDir[s][1] +
                                  rig.scrotumUpLoc[k]    * sOut.testisSquashDir[s][2];
                    }
                    stcp::computeAnisoBoneScale(dirL, sOut.testisSquashN[s], 0.35f, 0.88f, 1.06f, tgtTestisSc[s]);
                }
            }

            float tgtScSc[3] = {1.0f, 1.0f, 1.0f};
            if (!rig.hasTesticles) {
                for (int k = 0; k < 3; ++k) {
                    const float wR = rig.scrotumRightLoc[k] * rig.scrotumRightLoc[k];
                    const float wF = rig.scrotumFwdLoc[k]   * rig.scrotumFwdLoc[k];
                    const float wU = rig.scrotumUpLoc[k]    * rig.scrotumUpLoc[k];
                    tgtScSc[k] = wR * sOut.scrotumFallbackSc[0] + wF * sOut.scrotumFallbackSc[1] + wU * sOut.scrotumFallbackSc[2];
                }
            }

            const auto& tpS = stcp::kTissueTable[stcp::TISSUE_SCROTUM];
            if (fresh || !st.hasScrotumCached) {
                std::memcpy(st.scrotumShiftLoc, tgtScShiftLoc, 12);
                std::memcpy(st.scrotumTugLoc,   tgtTugLoc,     12);
                std::memcpy(st.testisDispLoc,   tgtTestisLoc,  sizeof(tgtTestisLoc));
                std::memcpy(st.testisScaleLoc,  tgtTestisSc,   sizeof(tgtTestisSc));
                std::memcpy(st.scrotumScaleLoc, tgtScSc,       12);
                st.hasScrotumCached = true;
            } else {
                stcp::stepAsymmetricVec3(st.scrotumShiftLoc, tgtScShiftLoc, dt, tpS.tauAttackS, tpS.tauReleaseS);
                stcp::stepAsymmetricVec3(st.scrotumTugLoc,   tgtTugLoc,     dt, tpS.tauAttackS, tpS.tauReleaseS);
                for (int s = 0; s < 2; ++s) {
                    stcp::stepAsymmetricVec3(st.testisDispLoc[s], tgtTestisLoc[s], dt, tpS.tauAttackS, tpS.tauReleaseS);
                    for (int c = 0; c < 3; ++c) {
                        st.testisScaleLoc[s][c] = 1.0f + stcp::stepAsymmetricExp(
                            st.testisScaleLoc[s][c] - 1.0f, tgtTestisSc[s][c] - 1.0f, dt, tpS.tauAttackS, tpS.tauReleaseS);
                    }
                }
                for (int c = 0; c < 3; ++c) {
                    st.scrotumScaleLoc[c] = 1.0f + stcp::stepAsymmetricExp(
                        st.scrotumScaleLoc[c] - 1.0f, tgtScSc[c] - 1.0f, dt, tpS.tauAttackS, tpS.tauReleaseS);
                }
            }

            if (sOut.inContact) {
                stcp::g_stcpScrotumHits.fetch_add(1u, std::memory_order_relaxed);
                stcp::stcpAtomicMax(stcp::g_stcpMaxScrotumSplayMm, static_cast<int>(sOut.maxSplayM * 1000.0f));
                const float strC = math::smoothstep(0.002f, 0.022f, sOut.maxContactDepthM);
                pushSeam(sOut.seamCenterW, sOut.seamNormalW, 0.045f * S, strC, 3u);
            }
            anyModified |= applyScrotumSlots();
        }
    }

    stcp::publishActorContactSeams(actorIdx, nowSec, seams, seamCount);

    if (fresh) {
        st.skelObj.store(skelObj, std::memory_order_release);
        st.init = true;
    }
    st.lastSec = nowSec;
    return anyModified;
}

// Lock-free 80+ FPS seqlock cache of 3D bone-locked OCum zone transforms (20 anatomical zones) + live lip-bone mouth aperture.
// Zone indices: 0=Face, 1=Chest, 2=Belly, 3=Back, 4=LeftThigh(medial), 5=Pelvis(pubis), 6=Neck, 7=LeftShoulder,
//               8=RightShoulder, 9=Hair, 10=RightThigh(medial), 11=Vulva(introitus), 12=Perineum(gluteal bridge),
//               13=Buttocks(rear glutes), 14=LeftThighOuter(360°), 15=RightThighOuter(360°),
//               16=LeftCalf(360°), 17=RightCalf(360°), 18=LeftArm(360°), 19=RightArm(360°).
// Published directly inside the post-update skeleton hook and consumed in D3D12 hookPresent() for 0-frame lag!
static constexpr int kOcumZoneCount    = 20;
static constexpr int kOcumZoneRingSize = 4;
struct alignas(64) OcumZonePoseSnapshot {
    std::atomic<uint32_t> seq{0};
    double   updatedSec      = 0.0;
    int32_t  bufSlot         = -1;      // RAGE9 g_updateBufferIndex & 1 at capture time
    uint32_t validMask       = 0;       // bit z set if zone z (0..19) is valid
    float    pos[kOcumZoneCount][3]   = {};
    float    fwd[kOcumZoneCount][3]   = {};
    float    right[kOcumZoneCount][3] = {};
    float    up[kOcumZoneCount][3]    = {};
    float    faceFwdDist     = 0.072f;  // exact measured SKEL_Head -> lip-surface forward distance (meters)
    float    mouthOpen01     = 0.0f;
    float    mouthLocalU     = 0.0f;
    float    mouthLocalV     = -0.34f;
    float    mouthHalfW      = 0.0f;
    float    mouthHalfH      = 0.0f;
    float    mouthWorldPos[3]= {};      // exact live 3D midpoint of upper/lower lip bones
    float    mouthOpenRadM   = 0.0f;    // open-mouth rejection radius in meters (0 when closed)
};
// 4-slot monotonic ring buffer per actor tagged with RAGE9's g_updateBufferIndex & 1 so Update-thread
// writes NEVER collide with Render-thread reads during ren==upd flip overlaps (eliminates 1-frame flicker!).
inline OcumZonePoseSnapshot  g_ocumZoneCache[kMaxActors][kOcumZoneRingSize];
inline std::atomic<uint32_t> g_ocumZoneWriteIdx[kMaxActors]{};
inline std::atomic<bool>     g_ocumZoneCacheActive{false};
inline std::atomic<uintptr_t> g_ocumUpdateBufIdxAddr{0};

inline bool readLiveOcumZonePose(int actorIdx, int zoneIdx,
                                 float outPos[3], float outFwd[3], float outRight[3], float outUp[3],
                                 float& outFaceFwdDist,
                                 float& outMouthOpen01, float& outMouthLocalU, float& outMouthLocalV,
                                 float& outMouthHalfW, float& outMouthHalfH,
                                 float outMouthWorldPos[3] = nullptr, float* outMouthOpenRadM = nullptr,
                                 int preferBufSlot = -1) {
    if (actorIdx < 0 || actorIdx >= kMaxActors || zoneIdx < 0 || zoneIdx >= kOcumZoneCount) return false;
    const uint32_t wIdx = g_ocumZoneWriteIdx[actorIdx].load(std::memory_order_acquire);
    const double nowS = math::qpcSeconds();
    const int32_t wantBuf = (preferBufSlot >= 0) ? (preferBufSlot & 1) : -1;

    auto tryReadSlot = [&](uint32_t slot, bool requireBufMatch) -> bool {
        const OcumZonePoseSnapshot& snap = g_ocumZoneCache[actorIdx][slot];
        for (int att = 0; att < 4; ++att) {
            uint32_t s0 = snap.seq.load(std::memory_order_acquire);
            for (int sp = 0; sp < 32 && (s0 & 1u) != 0u; ++sp) {
                _mm_pause();
                s0 = snap.seq.load(std::memory_order_acquire);
            }
            if (s0 == 0u || (s0 & 1u) != 0u) return false;
            const double ts = snap.updatedSec;
            if ((nowS - ts) > 0.50) return false;
            if (requireBufMatch && wantBuf >= 0 && snap.bufSlot >= 0 && snap.bufSlot != wantBuf) return false;
            const uint32_t mask = snap.validMask;
            if ((mask & (1u << zoneIdx)) == 0u) return false;
            std::memcpy(outPos,   snap.pos[zoneIdx],   12);
            std::memcpy(outFwd,   snap.fwd[zoneIdx],   12);
            std::memcpy(outRight, snap.right[zoneIdx], 12);
            std::memcpy(outUp,    snap.up[zoneIdx],    12);
            outFaceFwdDist = snap.faceFwdDist;
            outMouthOpen01 = snap.mouthOpen01;
            outMouthLocalU = snap.mouthLocalU;
            outMouthLocalV = snap.mouthLocalV;
            outMouthHalfW  = snap.mouthHalfW;
            outMouthHalfH  = snap.mouthHalfH;
            if (outMouthWorldPos) std::memcpy(outMouthWorldPos, snap.mouthWorldPos, 12);
            if (outMouthOpenRadM) *outMouthOpenRadM = snap.mouthOpenRadM;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (snap.seq.load(std::memory_order_acquire) == s0) {
                return true;
            }
        }
        return false;
    };

    if (wantBuf >= 0) {
        for (uint32_t back = 0u; back < static_cast<uint32_t>(kOcumZoneRingSize); ++back) {
            const uint32_t slot = (wIdx - back) & static_cast<uint32_t>(kOcumZoneRingSize - 1);
            if (tryReadSlot(slot, true)) return true;
        }
    }
    for (uint32_t back = 0u; back < static_cast<uint32_t>(kOcumZoneRingSize); ++back) {
        const uint32_t slot = (wIdx - back) & static_cast<uint32_t>(kOcumZoneRingSize - 1);
        if (tryReadSlot(slot, false)) return true;
    }
    return false;
}

inline bool isGeoOralGiver(int actorIdx) {
    if (actorIdx < 0 || actorIdx >= kMaxActors) return false;
    const double t = g_geoOralGiverSec[actorIdx].load(std::memory_order_acquire);
    return (t > 0.0) && ((math::qpcSeconds() - t) < 0.35);
}

// Lock-free query of minimum world-space body skin Z across all active scene actors (fresh within 0.25s).
inline bool querySceneMinBodyZ(float& outMinZ) {
    const ActivePoseState* st = g_liveState.load(std::memory_order_acquire);
    if (!st || st->actorCount <= 0) return false;
    const int nAct = std::min(st->actorCount, kMaxActors);
    const double nowSec = math::qpcSeconds();

    float sceneMin = 1e9f;
    int   validCnt = 0;
    for (int i = 0; i < nAct; ++i) {
        const ActorPoseSlot& a = st->actors[i];
        if (!a.active || a.skelObj < 0x10000) continue;
        const ActorContactCache& cc = g_actorContactCache[i];
        float  mz = 1e9f;
        double ts = 0.0;
        uint8_t hasMz = 0;
        bool ok = false;
        for (int att = 0; att < 3; ++att) {
            const uint32_t s0 = cc.seq.load(std::memory_order_acquire);
            if ((s0 & 1u) != 0u) continue;
            if (cc.skelObj != a.skelObj) break;
            mz    = cc.minBodyZ;
            ts    = cc.updatedSec;
            hasMz = cc.hasMinBodyZ;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (cc.seq.load(std::memory_order_acquire) == s0) {
                ok = true;
                break;
            }
        }
        if (ok && hasMz && std::isfinite(mz) && (nowSec - ts) <= 0.25) {
            sceneMin = std::min(sceneMin, mz);
            ++validCnt;
        }
    }
    if (validCnt <= 0 || !std::isfinite(sceneMin)) return false;
    outMinZ = sceneMin;
    return true;
}

// Separate noinline pass so curObjQ[96][4] (1.5 KB) never overlaps solveActorContactIK's stack frame!
__declspec(noinline) inline int applyRetargetedBonesPass(const ActorPoseSlot& actor,
                                                         int actorIdx,
                                                         const SampledPose& pose,
                                                         const float qIkClav[2][4],
                                                         const float qIkUArm[2][4],
                                                         const float qIkFArm[2][4],
                                                         const float qIkHand[2][4],
                                                         const float qIkFinger[2][5][3][4],
                                                         const float qSpRootObj[4],
                                                         bool wroteSpRoot,
                                                         uintptr_t buf,
                                                         int n,
                                                         bool syncFrame,
                                                         uintptr_t frame,
                                                         uintptr_t map,
                                                         ActorFrameSync* fs) {
    float curObjQ[kMaxMappedBones][4];
    bool  wroteBone[kMaxMappedBones] = {};
    int   authoredQCount = 0;

    float qSpine1Eff[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const bool useSpine1Eff = computeLumbarSpine1Eff(pose, qSpine1Eff);
    auto getSlotQ = [&](uint8_t slot) -> const float* {
        if (useSpine1Eff && slot == SLOT_SPINE1) return qSpine1Eff;
        return pose.qDelta[slot];
    };

    for (int i = 0; i < actor.boneCount; ++i) {
        const MappedBoneEntry& e = actor.bones[i];
        if (e.slotIdx < 0 || e.slotIdx >= n) continue;

        const bool hasA = (e.oanimSlotA < SLOT_COUNT) && (pose.hasSlot[e.oanimSlotA] != 0);
        const bool hasB = (e.oanimSlotB < SLOT_COUNT) && (pose.hasSlot[e.oanimSlotB] != 0);

        float qDeltaChar[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        bool  applyRot      = false;

        if (e.oanimSlotA == e.oanimSlotB) {
            if (hasA) {
                std::memcpy(qDeltaChar, getSlotQ(e.oanimSlotA), 16);
                applyRot = true;
            } else if (e.oanimSlotA == SLOT_PELVIS) {
                std::memcpy(qDeltaChar, pose.rootRotDelta, 16);
                applyRot = true;
            }
        } else {
            if (hasA && hasB) {
                qmath::slerp(getSlotQ(e.oanimSlotA), getSlotQ(e.oanimSlotB), e.blendT, qDeltaChar);
                applyRot = true;
            } else if (hasA) {
                std::memcpy(qDeltaChar, getSlotQ(e.oanimSlotA), 16);
                applyRot = true;
            } else if (hasB) {
                std::memcpy(qDeltaChar, getSlotQ(e.oanimSlotB), 16);
                applyRot = true;
            }
        }

        if (!applyRot) {
            std::memcpy(curObjQ[i], e.qBindObj, 16);
            continue;
        }

        clampClavicleDelta(e.oanimSlotA, e.oanimSlotB, pose, qDeltaChar);

        // Full 1.00x Skyrim/Sims4 WW thoracic spine alignment (matches evalGtaContactFK, computeClipCoreClearanceOffsets & buildGtaFrameSdf 0mm!)
        if (e.isSpineBone != 0 && (pose.sourceRig == OANIM_RIG_SKYRIM || pose.sourceRig == OANIM_RIG_SIMS4_WW)) {
            float qExt[4];
            math::qmul(qDeltaChar, actor.qSpineExtraSkyChar, qExt);
            qmath::normalize(qExt);
            std::memcpy(qDeltaChar, qExt, 16);
        }

        // Apply Contact IK + SDF Hand/Finger deltas in actor's local character space
        if (e.oanimSlotA == e.oanimSlotB) {
            const float* qIk = nullptr;
            if      (e.oanimSlotA == SLOT_L_CLAVICLE) qIk = qIkClav[0];
            else if (e.oanimSlotA == SLOT_R_CLAVICLE) qIk = qIkClav[1];
            else if (e.oanimSlotA == SLOT_L_UPPERARM) qIk = qIkUArm[0];
            else if (e.oanimSlotA == SLOT_R_UPPERARM) qIk = qIkUArm[1];
            else if (e.oanimSlotA == SLOT_L_FOREARM)  qIk = qIkFArm[0];
            else if (e.oanimSlotA == SLOT_R_FOREARM)  qIk = qIkFArm[1];
            else if (e.oanimSlotA == SLOT_L_HAND)     qIk = qIkHand[0];
            else if (e.oanimSlotA == SLOT_R_HAND)     qIk = qIkHand[1];
            else if (e.oanimSlotA >= SLOT_L_THUMB0 && e.oanimSlotA <= SLOT_R_PINKY2) {
                const int fi = e.oanimSlotA - SLOT_L_THUMB0;  // 2 hands x 5 fingers x 3 phalanges
                qIk = qIkFinger[fi / 15][(fi % 15) / 3][fi % 3];
            }
            if (qIk && std::fabs(qIk[3]) < 0.9999995f) {
                float qCombined[4];
                math::qmul(qIk, qDeltaChar, qCombined);
                qmath::normalize(qCombined);
                std::memcpy(qDeltaChar, qCombined, 16);
            }
        }

        // Retarget character-space delta into GTA VI object space:
        //   Q_delta_gta_obj = C * Q_delta_char * inv(C)
        //   Q_gta_obj       = Q_delta_gta_obj * Q_gta_bind_obj
        float tmp[4], qDeltaGtaObj[4], qGtaObj[4];
        math::qmul(actor.qBasis, qDeltaChar, tmp);
        math::qmul(tmp, actor.qBasisInv, qDeltaGtaObj);
        math::qmul(qDeltaGtaObj, e.qBindObj, qGtaObj);
        qmath::normalize(qGtaObj);
        std::memcpy(curObjQ[i], qGtaObj, 16);
        wroteBone[i] = true;

        // Compute parent object-space orientation from nearest mapped ancestor (NEVER read stale objSlot()!)
        float qParObj[4];
        if (e.mappedAncestorEntry >= 0 && e.mappedAncestorEntry < i && wroteBone[e.mappedAncestorEntry]) {
            math::qmul(curObjQ[e.mappedAncestorEntry], e.qRelFromAncestorBind, qParObj);
            qmath::normalize(qParObj);
        } else if (wroteSpRoot && actor.spineRootBoneIdx >= 0 && e.parentBoneIdx == actor.spineRootBoneIdx) {
            // SKEL_Spine0's parent SKEL_Spine_Root is now driven by SLOT_PELVIS orientation above
            std::memcpy(qParObj, qSpRootObj, 16);
        } else {
            // Roots (SKEL_Pelvis under SKEL_ROOT) were reset to bind above!
            std::memcpy(qParObj, e.qParentBindObj, 16);
        }

        // Q_gta_local = inv(Q_gta_parent_obj) * Q_gta_obj
        float qParInv[4], qLocal[4];
        math::qconj(qParObj, qParInv);
        math::qmul(qParInv, qGtaObj, qLocal);
        qmath::normalize(qLocal);

        float* dst = reinterpret_cast<float*>(buf + static_cast<size_t>(e.slotIdx) * 48);
        dst[0] = qLocal[0];
        dst[1] = qLocal[1];
        dst[2] = qLocal[2];
        dst[3] = qLocal[3];
        if (fs && fs->boneCount < kMaxMappedBones) {
            const int fi = fs->boneCount++;
            fs->boneIdx[fi] = e.boneIdx;
            std::memcpy(fs->boneQ[fi], qLocal, 16);
        }
        if (syncFrame) {
            int wroteQ = 0;
            uint16_t sq = 0;
            guardedWriteFrameBone(frame, map, e.boneIdx, actor.totalBones, 0, qLocal, nullptr, &wroteQ, nullptr, &sq, nullptr);
            if (wroteQ) {
                ++authoredQCount;
                if (fs) fs->pushOverride(sq, true, qLocal);
            } else if (actorIdx == 1 && g_authDiag.ready.load(std::memory_order_relaxed) == 0 &&
                       g_authDiag.unauthCount < 16) {
                g_authDiag.unauthBoneIdx[g_authDiag.unauthCount] = e.boneIdx;
                g_authDiag.unauthSlot[g_authDiag.unauthCount]    = e.oanimSlotA;
                ++g_authDiag.unauthCount;
            }
            if (actorIdx == 1 && g_authDiag.ready.load(std::memory_order_relaxed) == 0) {
                if (e.oanimSlotA == SLOT_PELVIS && e.oanimSlotB == SLOT_PELVIS) g_authDiag.pelvQAuth = wroteQ;
                else if (e.oanimSlotA == SLOT_SPINE0 && e.blendT < 0.01f)       g_authDiag.sp0QAuth  = wroteQ;
                else if (e.oanimSlotA == SLOT_SPINE0 && e.blendT > 0.20f && e.blendT < 0.50f) g_authDiag.sp1QAuth = wroteQ;
                else if (e.oanimSlotB == SLOT_SPINE2 && (e.oanimSlotA == SLOT_SPINE2 || e.blendT > 0.95f)) g_authDiag.sp6QAuth = wroteQ;
                else if (e.oanimSlotA == SLOT_HEAD && e.oanimSlotB == SLOT_HEAD) g_authDiag.headQAuth = wroteQ;
            }
        }
    }
    return authoredQCount;
}

// ============================================================================
//  SkeletonPose (0x04DA5740) Real-Time Retargeting Callback
// ============================================================================
// Pitch/yaw correction (relative to sosBend) that points the shaft at the mapped receiver's opening.
// Leaves the outputs at 0 (= plain sosBend) when the receiver is missing, stale, out of reach or facing away.
__declspec(noinline) inline void calcPenetrationAim(const ActivePoseState* state,
                                                    int actorIdx,
                                                    const ActorPoseSlot& actor,
                                                    uintptr_t skelObj,
                                                    int parIdx,
                                                    double nowSec,
                                                    float& outPitchDeltaDeg,
                                                    float& outYawRad,
                                                    float* outDist = nullptr,
                                                    bool*  outEngaged = nullptr,
                                                    bool*  outHardBelly = nullptr,
                                                    float* outLenBoost = nullptr,
                                                    float  curAimPitchDeg = 0.0f,
                                                    float  curAimYawRad   = 0.0f) {
    const int ti = actor.facial.penisTargetIdx;
    if (!g_enablePenetrationAim.load(std::memory_order_relaxed) || !state || ti < 0 || ti == actorIdx ||
        ti >= std::min(state->actorCount, kMaxActors) || parIdx < 0 ||
        actor.penis.sosBend <= -10 || actor.penis.shaftLen <= 0.0f) return;
    const ActorPoseSlot& rcv = state->actors[ti];
    if (!rcv.active || rcv.skelObj < 0x10000) return;

    // Seqlock read of the receiver's completed hip frame + live morph wall radii
    const ActorContactCache& cc = g_actorContactCache[ti];
    float hip[3] = {}, hipQ[4] = {}, hipSpan = 0.0f;
    float liveBellyWallY = kPenBellyMaxY, gluteRadScY = 1.0f;
    bool  ok = false;
    for (int att = 0; att < 2 && !ok; ++att) {
        const uint32_t s0 = cc.seq.load(std::memory_order_acquire);
        if ((s0 & 1u) != 0u) continue;
        if (cc.skelObj != rcv.skelObj || !cc.hasHips) return;
        std::memcpy(hip, cc.hipMidPos, 12);
        std::memcpy(hipQ, cc.hipQ, 16);
        hipSpan        = cc.hipSpan;
        liveBellyWallY = cc.liveBellyWallY;
        gluteRadScY    = cc.gluteRadScY;
        const double ts = cc.updatedSec;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (cc.seq.load(std::memory_order_acquire) != s0) continue;
        if ((nowSec - ts) > 0.25) return;
        ok = true;
    }
    float base[3] = {}, qPar[4] = {};
    if (!ok || !guardedWorldPos(skelObj, actor.penis.boneIdx[0], base) || !guardedWorldRot(skelObj, parIdx, qPar)) return;

    const bool isAnal = (actor.facial.penisTargetMode == PenisTargetMode::Anal);
    const PenetrationSite& site = isAnal ? kAnalSite : kVaginalSite;
    const float sc = std::clamp(hipSpan / kRefHipSpan, 0.70f, 1.40f);
    const float pt[3] = {
        site.point[0] * sc,
        site.point[1] * sc - (isAnal ? 0.014f * (gluteRadScY - 1.0f) * sc : 0.0f),
        site.point[2] * sc
    };
    float ptW[3], dirW[3], hipQInv[4];
    math::qrot(hipQ, pt, ptW);
    math::qrot(hipQ, site.dir, dirW);
    math::qconj(hipQ, hipQInv);

    const float baseRelW[3] = {base[0] - hip[0], base[1] - hip[1], base[2] - hip[2]};
    float baseLoc[3];
    math::qrot(hipQInv, baseRelW, baseLoc);  // receiver pelvis char frame: +X right, +Y forward (belly), +Z up
    const float baseHipD = math::vlen(baseLoc);

    // Aim at the opening while the tip is outside; once inside or above opening Z (e.g. cowgirl/high missionary),
    // aim deeper along the canal (+dirW) so v never inverts downward and drops facing weight!
    const float len = actor.penis.shaftLen * ((actor.entityScale > 0.25f) ? actor.entityScale : 1.0f);
    float v[3] = {hip[0] + ptW[0] - base[0], hip[1] + ptW[1] - base[1], hip[2] + ptW[2] - base[2]};
    const float dist = math::vlen(v);
    float inner = kPenInnerFrac * std::max(0.0f, len - dist);
    if (baseHipD < 0.28f && baseLoc[2] > pt[2]) {
        inner = std::max(inner, (baseLoc[2] - pt[2]) + 0.10f * sc);
    }
    for (int k = 0; k < 3; ++k) v[k] += dirW[k] * inner;
    if (!math::vnorm(v)) return;

    // Priority 1 (exact closed-form plane projection, morph- & girth-adaptive):
    // Keep the inserted shaft's tip strictly behind the receiver's live anterior belly wall (Y <= bellyMaxY in hipQ)
    // subtracting the male's live shaft radius + skin margin so thick shafts / flat bellies never poke through!
    float mGirthRadScale = 1.0f;
    if (actorIdx >= 0 && actorIdx < kMaxActors) {
        const LiveMorphSnapshot& ms = g_liveMorphCache[actorIdx];
        if (ms.skelObj == skelObj) {
            mGirthRadScale = std::sqrt(std::max(0.25f, ms.extPenisGirth[1] * ms.extPenisGirth[2]));
        }
    }
    const float mS = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
    const float rawBellyWall = (liveBellyWallY > 0.015f) ? liveBellyWallY : (kPenBellyMaxY * sc);
    const float bellyMaxY = rawBellyWall - std::min(0.045f, 0.021f * mS * mGirthRadScale + 0.014f);
    bool hitBelly = false;
    if (baseHipD < 0.29f) {
        float vLoc[3];
        math::qrot(hipQInv, v, vLoc);
        const float tipLoc[3] = {baseLoc[0] + vLoc[0] * len, baseLoc[1] + vLoc[1] * len, baseLoc[2] + vLoc[2] * len};
        if (std::fabs(tipLoc[0]) < 0.145f * sc && tipLoc[2] > -0.06f * sc && tipLoc[2] < 0.26f * sc &&
            tipLoc[1] > bellyMaxY) {
            const float reqY = std::clamp((bellyMaxY - baseLoc[1]) / std::max(len, 0.05f), -0.96f, 0.96f);
            const float remSq = std::max(0.0f, 1.0f - reqY * reqY);
            const float xzLen = std::sqrt(vLoc[0] * vLoc[0] + vLoc[2] * vLoc[2]);
            float vLocNew[3] = {0.0f, reqY, std::sqrt(remSq)};
            if (xzLen > 1e-4f) {
                const float kXZ = std::sqrt(remSq) / xzLen;
                vLocNew[0] = vLoc[0] * kXZ;
                vLocNew[2] = vLoc[2] * kXZ;
            }
            math::qrot(hipQ, vLocNew, v);
            math::vnorm(v);
            hitBelly = true;
        }
    }

    const float wBase = 1.0f - math::smoothstep(0.24f, 0.30f, baseHipD);
    float w = 1.0f - math::smoothstep(len + kPenRangeFull, len + kPenRangeZero, dist);
    w *= math::smoothstep(kPenFacingZero, kPenFacingFull, math::vdot(v, dirW));
    if (hitBelly) w = std::max(w, wBase);
    if (outDist) *outDist = dist;
    if (outEngaged) *outEngaged = (w > 0.05f || wBase > 0.20f);

    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float qParInv[4], vp[3];
    math::qconj(qPar, qParInv);
    math::qrot(qParInv, v, vp);  // parent axes: +X down, +Y forward, +Z right
    const float basePitchDeg = std::clamp(static_cast<float>(actor.penis.sosBend), -9.0f, 9.0f) * 8.0f + 5.0f;
    const float chordSlope   = (actor.penis.chordSlope > 0.1f) ? actor.penis.chordSlope : 1.0f;

    auto evalTipInHip = [&](float pitchDelta, float yawRad, float effLen, float outTipLoc[3], float outULoc[3]) {
        const float totP = std::clamp(basePitchDeg + pitchDelta, -86.0f, 96.0f);
        const float chRad = (90.0f + actor.penis.chordOffsetDeg + chordSlope * totP) * kDegToRad;
        const float cy = std::cos(yawRad), sy = std::sin(yawRad);
        const float uPar[3] = {std::cos(chRad) * cy, std::sin(chRad) * cy, -sy};
        float uW[3];
        math::qrot(qPar, uPar, uW);
        math::qrot(hipQInv, uW, outULoc);
        for (int c = 0; c < 3; ++c) outTipLoc[c] = baseLoc[c] + outULoc[c] * effLen;
    };

    float dPitch = (std::atan2(vp[1], vp[0]) * kRadToDeg - 90.0f - actor.penis.chordOffsetDeg) / chordSlope - basePitchDeg;
    if (dPitch < -180.0f) dPitch += 360.0f;
    const float dYaw = -std::asin(std::clamp(vp[2], -1.0f, 1.0f)) * kRadToDeg;
    constexpr float kMaxPenPitch = 84.0f;
    constexpr float kMaxPenYaw   = 30.0f;

    float wEff = w;
    if (!hitBelly) {
        wEff *= 1.0f - math::smoothstep(kMaxPenPitch + 12.0f, kMaxPenPitch + kPenFadeDeg + 15.0f, std::fabs(dPitch));
        wEff *= 1.0f - math::smoothstep(kMaxPenYaw   + 22.0f, kMaxPenYaw   + kPenFadeDeg + 30.0f, std::fabs(dYaw));
    }
    float candP = std::clamp(dPitch, -kMaxPenPitch, kMaxPenPitch) * wEff;
    float candY = std::clamp(dYaw,   -kMaxPenYaw,   kMaxPenYaw)   * wEff * kDegToRad;

    // Priority 1b (post-fade / post-clamp guard): verify where the ACTUAL shaft tip lands in receiver hipQ!
    // If fading w -> 0 (e.g. cowgirl large dPitch or medical_checkup facing) let sosBend poke out through the belly,
    // immediately project the rest/actual shaft behind bellyMaxY and engage hard belly lock (never snap back out!).
    if (baseHipD < 0.29f && wBase > 0.05f) {
        float actTip[3], actU[3];
        evalTipInHip(candP, candY, len, actTip, actU);
        if (std::fabs(actTip[0]) < 0.145f * sc && actTip[2] > -0.06f * sc && actTip[2] < 0.26f * sc &&
            actTip[1] > bellyMaxY + 0.008f * sc) {
            hitBelly = true;
            // Re-solve directly from the belly-safe v without dPitch/facing fade-off!
            const float reqY = std::clamp((bellyMaxY - baseLoc[1]) / std::max(len, 0.05f), -0.96f, 0.96f);
            const float remSq = std::max(0.0f, 1.0f - reqY * reqY);
            float vLoc[3];
            math::qrot(hipQInv, v, vLoc);
            if (baseLoc[1] + vLoc[1] * len > bellyMaxY) {
                const float xzLen = std::sqrt(vLoc[0] * vLoc[0] + vLoc[2] * vLoc[2]);
                float vLocNew[3] = {0.0f, reqY, std::sqrt(remSq)};
                if (xzLen > 1e-4f) {
                    const float kXZ = std::sqrt(remSq) / xzLen;
                    vLocNew[0] = vLoc[0] * kXZ;
                    vLocNew[2] = vLoc[2] * kXZ;
                }
                math::qrot(hipQ, vLocNew, v);
                math::vnorm(v);
                math::qrot(qParInv, v, vp);
                dPitch = (std::atan2(vp[1], vp[0]) * kRadToDeg - 90.0f - actor.penis.chordOffsetDeg) / chordSlope - basePitchDeg;
                if (dPitch < -180.0f) dPitch += 360.0f;
            }
            const float dYaw2 = -std::asin(std::clamp(vp[2], -1.0f, 1.0f)) * kRadToDeg;
            candP = std::clamp(dPitch, -kMaxPenPitch, kMaxPenPitch) * wBase;
            candY = std::clamp(dYaw2,  -kMaxPenYaw,   kMaxPenYaw)   * wBase * kDegToRad;

            // If even at full anatomical pitch/yaw clamp the tip STILL pokes out (e.g. male base sits >10cm in front),
            // apply gentle soft-tissue shaft compression so glans stays cleanly behind the belly skin!
            if (outLenBoost) {
                evalTipInHip(candP, candY, len, actTip, actU);
                if (actTip[1] > bellyMaxY + 0.012f * sc && actU[1] > 0.08f) {
                    const float safeL = (bellyMaxY + 0.010f * sc - baseLoc[1]) / actU[1];
                    *outLenBoost = std::clamp(safeL / std::max(len, 0.05f), 0.56f, 1.0f);
                }
            }
        }
    }

    if (wEff <= 0.0f && !hitBelly) return;
    outPitchDeltaDeg = candP;
    outYawRad        = candY;
    // Also set hardBelly if the CURRENT EMA-lagged aim angle would poke out through the belly wall
    // (prevents EMA lag during rapid thrusts or frame hitches from letting the glans exit the abdomen!)
    bool curLaggedBelly = false;
    if (!hitBelly && baseHipD < 0.29f && wBase > 0.15f) {
        float curTip[3], curU[3];
        evalTipInHip(curAimPitchDeg, curAimYawRad, len, curTip, curU);
        if (std::fabs(curTip[0]) < 0.145f * sc && curTip[2] > -0.06f * sc && curTip[2] < 0.26f * sc &&
            curTip[1] > bellyMaxY + 0.008f * sc) {
            curLaggedBelly = true;
        }
    }
    if (outHardBelly) *outHardBelly = (hitBelly || curLaggedBelly) && (wBase > 0.15f);
}

// Shared exact 3D bone-locked anatomical zone pose evaluator for all 20 OCum / OSweat zones.
// Used identically by both applyPoseToActor (80+ FPS Frame-K render cache) and getActorZoneWorldTransform (scriptMain)
// so collision-time and render-time frames match bit-for-bit with zero stationary entPos drift!
struct LiveHipFrame {
    float mid[3]    = {};
    float R[3]      = {1.0f, 0.0f, 0.0f};
    float F[3]      = {0.0f, 1.0f, 0.0f};
    float U[3]      = {0.0f, 0.0f, 1.0f};
    float lThigh[3] = {};
    float rThigh[3] = {};
    float sc        = 1.0f;
    bool  hasHip    = false;
    bool  hasPair   = false;
};

inline LiveHipFrame computeLiveHipFrame(const ActorPoseSlot& actor, uintptr_t skelObj) {
    LiveHipFrame h{};
    if (actor.pelvisBoneIdx < 0) return h;
    float qp[4] = {}, qChar[4] = {};
    if (!guardedWorldRot(skelObj, actor.pelvisBoneIdx, qp)) return h;
    math::qmul(qp, actor.aimPelvBindToChar, qChar);
    qmath::normalize(qChar);
    const float axR[3] = {1.0f, 0.0f, 0.0f};
    const float axF[3] = {0.0f, 1.0f, 0.0f};
    const float axU[3] = {0.0f, 0.0f, 1.0f};
    math::qrot(qChar, axR, h.R);
    math::qrot(qChar, axF, h.F);
    math::qrot(qChar, axU, h.U);
    if (!math::vnorm(h.R) || !math::vnorm(h.F) || !math::vnorm(h.U)) return h;
    if (actor.aimHipBoneIdx[0] >= 0 && actor.aimHipBoneIdx[1] >= 0 &&
        guardedWorldPos(skelObj, actor.aimHipBoneIdx[0], h.lThigh) &&
        guardedWorldPos(skelObj, actor.aimHipBoneIdx[1], h.rThigh)) {
        float d[3];
        for (int k = 0; k < 3; ++k) {
            h.mid[k] = 0.5f * (h.lThigh[k] + h.rThigh[k]);
            d[k]     = h.rThigh[k] - h.lThigh[k];
        }
        h.sc      = std::clamp(math::vlen(d) / kRefHipSpan, 0.70f, 1.40f);
        h.hasHip  = std::isfinite(h.mid[0] + h.mid[1] + h.mid[2]);
        h.hasPair = h.hasHip && math::vlen(d) > 0.04f;
    } else if (guardedWorldPos(skelObj, actor.pelvisBoneIdx, h.mid)) {
        h.sc     = 1.0f;
        h.hasHip = std::isfinite(h.mid[0] + h.mid[1] + h.mid[2]);
    }
    return h;
}

inline bool computeOcumZonePose(const ActorPoseSlot& actor, uintptr_t skelObj, int z, const LiveHipFrame& hip,
                                float outPos[3], float outFwd[3], float outRight[3], float outUp[3]) {
    if (z < 0 || z >= kOcumZoneCount) return false;

    // Zones 4 & 10: Inner/medial thigh (pose-invariant medial basis for creampie outflow & inner-thigh sweat)
    if (z == 4 || z == 10) {
        const int side = (z == 4) ? 0 : 1;
        const int hipIdx   = actor.aimHipBoneIdx[side];
        const int otherIdx = actor.aimHipBoneIdx[1 - side];
        const int kneeIdx  = actor.thighKneeBoneIdx[side];
        float thisHip[3] = {}, otherHip[3] = {}, thisKnee[3] = {};
        bool gotPair = false;
        if (hip.hasPair) {
            std::memcpy(thisHip,  side == 0 ? hip.lThigh : hip.rThigh, 12);
            std::memcpy(otherHip, side == 0 ? hip.rThigh : hip.lThigh, 12);
            gotPair = true;
        } else if (hipIdx >= 0 && otherIdx >= 0 &&
                   guardedWorldPos(skelObj, hipIdx, thisHip) &&
                   guardedWorldPos(skelObj, otherIdx, otherHip)) {
            gotPair = true;
        }
        if (!gotPair) return false;
        float thighUp[3] = {hip.U[0], hip.U[1], hip.U[2]};
        if (kneeIdx >= 0 && guardedWorldPos(skelObj, kneeIdx, thisKnee)) {
            float tmpUp[3] = {thisHip[0] - thisKnee[0], thisHip[1] - thisKnee[1], thisHip[2] - thisKnee[2]};
            if (math::vnorm(tmpUp)) std::memcpy(thighUp, tmpUp, 12);
        }
        if (!math::vnorm(thighUp)) return false;
        float rawMed[3]   = {otherHip[0] - thisHip[0], otherHip[1] - thisHip[1], otherHip[2] - thisHip[2]};
        float toMedial[3] = {rawMed[0], rawMed[1], rawMed[2]};
        const float proj  = math::vdot(toMedial, thighUp);
        for (int k = 0; k < 3; ++k) toMedial[k] -= thighUp[k] * proj;
        if (!math::vnorm(toMedial) && hip.hasHip) {
            const float sgn = (side == 0) ? 1.0f : -1.0f;
            for (int k = 0; k < 3; ++k) toMedial[k] = hip.R[k] * sgn;
            const float p2 = math::vdot(toMedial, thighUp);
            for (int k = 0; k < 3; ++k) toMedial[k] -= thighUp[k] * p2;
            if (!math::vnorm(toMedial)) return false;
        }
        if (math::vdot(toMedial, rawMed) < 0.0f) {
            for (int k = 0; k < 3; ++k) toMedial[k] = -toMedial[k];
        }
        float tanT[3] = {};
        math::vcross(toMedial, thighUp, tanT);
        if (!math::vnorm(tanT)) return false;
        std::memcpy(outPos,   thisHip,  12);
        std::memcpy(outFwd,   toMedial, 12);
        std::memcpy(outRight, tanT,     12);
        std::memcpy(outUp,    thighUp,  12);
        return true;
    }

    // Zones 11, 12, 13: Vulva, Perineum, Buttocks (pelvis hip-mid frame)
    if (z == 11 || z == 12 || z == 13) {
        if (!hip.hasHip) return false;
        if (z == 13) {
            for (int k = 0; k < 3; ++k) {
                outPos[k]   = hip.mid[k];
                outFwd[k]   = -hip.F[k];
                outRight[k] = -hip.R[k]; // cross(-R, +U) = +F = -outFwd (det = -1)
                outUp[k]    =  hip.U[k];
            }
            return true;
        }
        if (z == 11) {
            for (int k = 0; k < 3; ++k) {
                outPos[k]   = hip.mid[k] + hip.F[k] * (kVaginalSite.point[1] * hip.sc)
                                         + hip.U[k] * (kVaginalSite.point[2] * hip.sc);
                outRight[k] = hip.R[k];
                outFwd[k]   = -hip.F[k] * 0.100f - hip.U[k] * 0.99499f;
                outUp[k]    =  hip.F[k] * 0.99499f - hip.U[k] * 0.100f;
            }
        } else {
            for (int k = 0; k < 3; ++k) {
                outPos[k]   = hip.mid[k] + hip.F[k] * (-0.058f * hip.sc)
                                         + hip.U[k] * (-0.046f * hip.sc);
                outRight[k] = hip.R[k];
                outFwd[k]   = -hip.F[k] * 0.720f - hip.U[k] * 0.69397f;
                outUp[k]    =  hip.F[k] * 0.69397f - hip.U[k] * 0.720f;
            }
        }
        return math::vnorm(outRight) && math::vnorm(outFwd) && math::vnorm(outUp);
    }

    // Zones 14 & 15: 360-degree femur cylinder centered at hip-knee midpoint WITH 1:1 axial femur roll tracking!
    if (z == 14 || z == 15) {
        const int side = (z == 14) ? 0 : 1;
        const int hipIdx   = actor.aimHipBoneIdx[side];
        const int otherIdx = actor.aimHipBoneIdx[1 - side];
        const int kneeIdx  = actor.thighKneeBoneIdx[side];
        float thisHip[3] = {}, thisKnee[3] = {};
        if (hip.hasPair) {
            std::memcpy(thisHip, side == 0 ? hip.lThigh : hip.rThigh, 12);
        } else if (hipIdx < 0 || !guardedWorldPos(skelObj, hipIdx, thisHip)) {
            return false;
        }
        if (kneeIdx < 0 || !guardedWorldPos(skelObj, kneeIdx, thisKnee)) return false;

        float limbUp[3] = {thisHip[0] - thisKnee[0], thisHip[1] - thisKnee[1], thisHip[2] - thisKnee[2]};
        if (!math::vnorm(limbUp)) return false;

        float antFwd[3] = {};
        bool gotFwd = false;
        // Primary: true femur bone quaternion * bindToChar -> tracks axial thigh twist/roll 1:1 with zero glass sliding!
        if (actor.hasThighBindRot && hipIdx >= 0) {
            float qThigh[4] = {}, qChar[4] = {};
            if (guardedWorldRot(skelObj, hipIdx, qThigh)) {
                math::qmul(qThigh, (side == 0) ? actor.lThighBindToChar : actor.rThighBindToChar, qChar);
                qmath::normalize(qChar);
                const float axF[3] = {0.0f, 1.0f, 0.0f};
                math::qrot(qChar, axF, antFwd);
                const float dp = math::vdot(antFwd, limbUp);
                for (int k = 0; k < 3; ++k) antFwd[k] -= limbUp[k] * dp;
                gotFwd = math::vnorm(antFwd);
            }
        }
        // Fallback only if femur bind rotation was unavailable
        if (!gotFwd) {
            float otherHip[3] = {};
            const bool gotOther = hip.hasPair
                                      ? (std::memcpy(otherHip, side == 0 ? hip.rThigh : hip.lThigh, 12), true)
                                      : (otherIdx >= 0 && guardedWorldPos(skelObj, otherIdx, otherHip));
            if (gotOther) {
                float rawMed[3]   = {otherHip[0] - thisHip[0], otherHip[1] - thisHip[1], otherHip[2] - thisHip[2]};
                float toMedial[3] = {rawMed[0], rawMed[1], rawMed[2]};
                const float proj  = math::vdot(toMedial, limbUp);
                for (int k = 0; k < 3; ++k) toMedial[k] -= limbUp[k] * proj;
                if (math::vnorm(toMedial)) {
                    if (math::vdot(toMedial, rawMed) < 0.0f) {
                        for (int k = 0; k < 3; ++k) toMedial[k] = -toMedial[k];
                    }
                    if (side == 0) math::vcross(limbUp, toMedial, antFwd);
                    else           math::vcross(toMedial, limbUp, antFwd);
                    gotFwd = math::vnorm(antFwd);
                }
            }
        }
        if (!gotFwd) return false;
        float tanR[3] = {};
        math::vcross(antFwd, limbUp, tanR);
        if (!math::vnorm(tanR)) return false;
        for (int k = 0; k < 3; ++k) outPos[k] = 0.5f * (thisHip[k] + thisKnee[k]);
        std::memcpy(outFwd,   antFwd, 12);
        std::memcpy(outRight, tanR,   12);
        std::memcpy(outUp,    limbUp, 12);
        return true;
    }

    // Zones 16..19: 360-degree bone-locked cylinder for LeftCalf(16), RightCalf(17), LeftArm(18), RightArm(19)
    // Uses precomputed bind-orthogonal bone-local reference vector -> 1:1 axial roll tracking, zero 0.85-dot snap!
    if (z >= 16 && z <= 19) {
        const int li = z - 16;
        const int proxBone = actor.limbProxBoneIdx[li];
        const int distBone = actor.limbDistBoneIdx[li];
        float pProx[3] = {}, pDist[3] = {}, qProx[4] = {};
        if (proxBone < 0 || distBone < 0 ||
            !guardedWorldPos(skelObj, proxBone, pProx) ||
            !guardedWorldPos(skelObj, distBone, pDist) ||
            !guardedWorldRot(skelObj, proxBone, qProx)) {
            return false;
        }
        float limbUp[3] = {pProx[0] - pDist[0], pProx[1] - pDist[1], pProx[2] - pDist[2]};
        if (!math::vnorm(limbUp)) return false;
        float refV[3] = {};
        math::qrot(qProx, actor.limbLocalRefFwd[li], refV);
        const float dp = math::vdot(refV, limbUp);
        for (int k = 0; k < 3; ++k) refV[k] -= limbUp[k] * dp;
        if (!math::vnorm(refV)) return false;
        float tanR[3] = {};
        math::vcross(refV, limbUp, tanR);
        if (!math::vnorm(tanR)) return false;
        for (int k = 0; k < 3; ++k) outPos[k] = 0.5f * (pProx[k] + pDist[k]);
        std::memcpy(outFwd,   refV,   12);
        std::memcpy(outRight, tanR,   12);
        std::memcpy(outUp,    limbUp, 12);
        return true;
    }

    // Remaining anatomical zones (0=Face, 1=Chest, 2=Belly, 3=Back, 5=Pelvis, 6=Neck, 7=LShoulder, 8=RShoulder, 9=Hair):
    // Each zone binds directly to its own anatomical bone + own BindToChar quaternion!
    int posBone = -1;
    int rotBone = -1;
    const float* bindToChar = nullptr;
    switch (z) {
        case 0:
        case 9:
            posBone    = actor.headBoneIdx;
            rotBone    = actor.headBoneIdx;
            bindToChar = actor.headBindToChar;
            break;
        case 1:
            posBone    = actor.chestBoneIdx;
            rotBone    = actor.chestBoneIdx;
            bindToChar = actor.chestBindToChar;
            break;
        case 2:
            posBone    = actor.bellyBoneIdx;
            rotBone    = actor.bellyBoneIdx;
            bindToChar = actor.bellyBindToChar;
            break;
        case 3:
            posBone    = actor.backBoneIdx;
            rotBone    = actor.backBoneIdx;
            bindToChar = actor.backBindToChar;
            break;
        case 5:
            posBone    = actor.pelvisBoneIdx;
            rotBone    = actor.pelvisBoneIdx;
            bindToChar = actor.aimPelvBindToChar;
            break;
        case 6:
            posBone    = actor.neckZoneBoneIdx;
            rotBone    = actor.neckZoneBoneIdx;
            bindToChar = actor.neckBindToChar;
            break;
        case 7:
            posBone    = (actor.lUpperArmBoneIdx >= 0) ? static_cast<int>(actor.lUpperArmBoneIdx)
                                                       : static_cast<int>(actor.lClavicleBoneIdx);
            rotBone    = (actor.lClavicleBoneIdx >= 0) ? static_cast<int>(actor.lClavicleBoneIdx)
                                                       : static_cast<int>(actor.chestBoneIdx);
            bindToChar = (actor.lClavicleBoneIdx >= 0) ? actor.lClavBindToChar : actor.chestBindToChar;
            break;
        case 8:
            posBone    = (actor.rUpperArmBoneIdx >= 0) ? static_cast<int>(actor.rUpperArmBoneIdx)
                                                       : static_cast<int>(actor.rClavicleBoneIdx);
            rotBone    = (actor.rClavicleBoneIdx >= 0) ? static_cast<int>(actor.rClavicleBoneIdx)
                                                       : static_cast<int>(actor.chestBoneIdx);
            bindToChar = (actor.rClavicleBoneIdx >= 0) ? actor.rClavBindToChar : actor.chestBindToChar;
            break;
        default:
            return false;
    }

    if (posBone < 0 || !guardedWorldPos(skelObj, posBone, outPos)) return false;
    if (z == 7 || z == 8) {
        const int clavBone = (z == 7) ? actor.lClavicleBoneIdx : actor.rClavicleBoneIdx;
        if (clavBone >= 0 && clavBone != posBone) {
            float cPos[3] = {};
            if (guardedWorldPos(skelObj, clavBone, cPos) &&
                std::isfinite(cPos[0] + cPos[1] + cPos[2])) {
                outPos[0] = outPos[0] * 0.65f + cPos[0] * 0.35f;
                outPos[1] = outPos[1] * 0.65f + cPos[1] * 0.35f;
                outPos[2] = outPos[2] * 0.65f + cPos[2] * 0.35f;
            }
        }
    }
    if (!std::isfinite(outPos[0] + outPos[1] + outPos[2])) return false;
    if (rotBone < 0 || !bindToChar) return false;

    float qBone[4] = {}, qChar[4] = {};
    if (!guardedWorldRot(skelObj, rotBone, qBone)) return false;
    math::qmul(qBone, bindToChar, qChar);
    qmath::normalize(qChar);
    const float axR[3] = {1.0f, 0.0f, 0.0f};
    const float axF[3] = {0.0f, 1.0f, 0.0f};
    const float axU[3] = {0.0f, 0.0f, 1.0f};
    math::qrot(qChar, axR, outRight);
    math::qrot(qChar, axF, outFwd);
    math::qrot(qChar, axU, outUp);

    // Track live soft-tissue abdominal breathing displacement strictly within each bone's own parent segment:
    //   Belly  (z=2, SKEL_Spine1) -> BM_Stomach     (child of BM_Spine1, ~0mm drift at navel & mid-belly!)
    //   Pelvis (z=5, SKEL_Pelvis) -> BM_Stomach_low (child of BM_pelvis, ~0mm drift below navel & lower belly!)
    if (z == 2 || z == 5) {
        const int16_t softIdx = (z == 2) ? actor.bellyMidSoftBoneIdx : actor.bellyLowSoftBoneIdx;
        const float*  bindOff = (z == 2) ? actor.bellyMidBindCharOff : actor.pelvisLowBindCharOff;
        if (softIdx >= 0) {
            float liveP[3] = {};
            if (guardedWorldPos(skelObj, softIdx, liveP) && std::isfinite(liveP[0] + liveP[1] + liveP[2])) {
                float rigidOffW[3] = {};
                math::qrot(qChar, bindOff, rigidOffW);
                float dSoft[3] = {
                    liveP[0] - (outPos[0] + rigidOffW[0]),
                    liveP[1] - (outPos[1] + rigidOffW[1]),
                    liveP[2] - (outPos[2] + rigidOffW[2])
                };
                if (std::isfinite(dSoft[0] + dSoft[1] + dSoft[2])) {
                    const float dLen = math::vlen(dSoft);
                    constexpr float kMaxSoftD = 0.100f;
                    if (dLen > kMaxSoftD && dLen > 1e-6f) {
                        const float sc = kMaxSoftD / dLen;
                        dSoft[0] *= sc; dSoft[1] *= sc; dSoft[2] *= sc;
                    }
                    outPos[0] += dSoft[0];
                    outPos[1] += dSoft[1];
                    outPos[2] += dSoft[2];
                }
            }
        }
    }

    return math::vnorm(outRight) && math::vnorm(outFwd) && math::vnorm(outUp) &&
           std::isfinite(outRight[0] + outRight[1] + outRight[2] +
                         outFwd[0]   + outFwd[1]   + outFwd[2]   +
                         outUp[0]    + outUp[1]    + outUp[2]);
}

inline void applyPoseToActor(const ActivePoseState* state,
                             int actorIdx,
                             const ActorPoseSlot& actor,
                             uintptr_t skelObj,
                             uintptr_t buf,
                             int n,
                             uintptr_t frame,
                             uintptr_t map) {
    if (!actor.active || !actor.clip || actor.boneCount <= 0 || n != actor.posedSlots) return;

    const double nowSec = math::qpcSeconds();

    SampledPose pose{};
    sampleActorPoseAt(actor, nowSec, pose);

    // Solve Head/Leg BodyIK FIRST so Contact IK + Body SDF see exact post-BodyIK shoulders,
    // head/lips, thighs, and calves (eliminates stale pre-BodyIK targets & HandShift collision drift!).
    BodyIkDeltas bodyIk{};
    const uint32_t bMode = diag::off(diag::kIk) ? 0u : bodyIkMode();
    if (bMode != 0u) solveActorBodyIKCached(state, actorIdx, nowSec, bMode, pose, bodyIk);

    float qIkClav[2][4], qIkUArm[2][4], qIkFArm[2][4], qIkHand[2][4], qIkFinger[2][5][3][4];
    penisgrip::HipLocalGripDescriptor openLoopGrip[2]{};
    solveActorContactIKCached(state, actorIdx, nowSec, pose, bodyIk, bMode,
                              qIkClav, qIkUArm, qIkFArm, qIkHand, qIkFinger, openLoopGrip);
    if (g_enableContactIK.load(std::memory_order_relaxed)) {
        bodyIk.applyTo(pose);
    } else if (bMode != 0u) {
        applyBodyIK(state, actorIdx, nowSec, pose, qIkUArm, qIkFArm);
    }

    auto localSlot = [&](int slotIdx) -> float* {
        return reinterpret_cast<float*>(buf + static_cast<size_t>(slotIdx) * 48);
    };

    // Restore neck/head local scale before pose/contact queries so eyePos/mouthPos/oral-aim always see unscaled head.
    if (actor.headSlotIdx >= 0 && actor.headSlotIdx < n) {
        float* ht = localSlot(actor.headSlotIdx);
        if (ht[8] < 0.99f || ht[9] < 0.99f || ht[10] < 0.99f) {
            ht[8]  = 1.0f;
            ht[9]  = 1.0f;
            ht[10] = 1.0f;
        }
    }
    if (actor.neck2SlotIdx >= 0 && actor.neck2SlotIdx < n) {
        float* nt = localSlot(actor.neck2SlotIdx);
        if (nt[8] < 0.99f || nt[9] < 0.99f || nt[10] < 0.99f) {
            nt[8]  = 1.0f;
            nt[9]  = 1.0f;
            nt[10] = 1.0f;
        }
    }

    const bool syncFrame = !diag::off(diag::kFrame) &&
                           (frame > 0x10000 && map > 0x10000 && (frame & 15u) == 0 && actor.totalBones > 0);
    ActorFrameSync* fs = (actorIdx >= 0 && actorIdx < kMaxActors) ? &g_frameSync[actorIdx] : nullptr;
    if (fs) {
        fs->skelObj.store(skelObj, std::memory_order_relaxed);
        if (syncFrame) {
            fs->map.store(map, std::memory_order_relaxed);
            fs->noteWorkFrame(frame);
        }
        const uint32_t s = fs->seq.load(std::memory_order_relaxed);
        fs->seq.store((s + 1u) | 1u, std::memory_order_release);
        fs->totalBones       = actor.totalBones;
        fs->rootBoneIdx      = -1;
        fs->spineRootBoneIdx = -1;
        fs->pelvisBoneIdx    = -1;
        fs->boneCount        = 0;
        fs->clearOverrides();
    }

    // 1. Move SKEL_ROOT [0] to posed rootPos and reset SKEL_ROOT / SKEL_Spine_Root / SKEL_Pelvis locals.
    //    CRITICAL: In GTA VI, SKEL_Pelvis [1] and SKEL_Spine_Root [108] are SIBLINGS under SKEL_ROOT [0]!
    //    When useEntityRootPos is active, CPed itself is already placed at entityRootChar*sceneScale so
    //    strand hair, cloth, and shadows stay glued to the head/body, and SKEL_ROOT only carries the tiny
    //    sub-frame residual (typically < 1cm) for silky 60+ FPS interpolation!
    if (actor.rootSlot >= 0 && actor.rootSlot < n) {
        const float S    = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
        const float invS = 1.0f / S;
        float targetPelvChar[3];
        computeTargetPelvChar(actor, pose.rootPos, pose.rootRotDelta, targetPelvChar);
        float rootChar[3];
        if (actor.useEntityRootPos) {
            rootChar[0] = ((targetPelvChar[0] - actor.entityRootChar[0]) + actor.offsetX) * invS;
            rootChar[1] = ((targetPelvChar[1] - actor.entityRootChar[1]) + actor.offsetY) * invS;
            rootChar[2] = ((targetPelvChar[2] - actor.entityRootChar[2]) + actor.heightOffset) * invS;
        } else {
            rootChar[0] = (targetPelvChar[0] + actor.offsetX) * invS;
            rootChar[1] = (targetPelvChar[1] + actor.offsetY) * invS;
            rootChar[2] = ((targetPelvChar[2] - S * actor.gtaPelvisHeight) + actor.heightOffset) * invS;
        }
        float rootObj[3];
        math::qrot(actor.qBasis, rootChar, rootObj);

        float* rt = localSlot(actor.rootSlot);
        rt[0] = actor.rootBindRot[0];
        rt[1] = actor.rootBindRot[1];
        rt[2] = actor.rootBindRot[2];
        rt[3] = actor.rootBindRot[3];
        rt[4] = actor.rootBindT[0] + rootObj[0];
        rt[5] = actor.rootBindT[1] + rootObj[1];
        rt[6] = actor.rootBindT[2] + rootObj[2];
        if (fs) {
            fs->rootBoneIdx = actor.rootBoneIdx;
            std::memcpy(fs->rootQ, rt, 16);
            std::memcpy(fs->rootT, rt + 4, 12);
        }
        if (syncFrame) {
            int wq = 0, wt = 0;
            uint16_t sq = 0, st = 0;
            guardedWriteFrameBone(frame, map, actor.rootBoneIdx, actor.totalBones, 0, rt, rt + 4, &wq, &wt, &sq, &st);
            if (fs && wq) fs->pushOverride(sq, true, rt);
            if (fs && wt) fs->pushOverride(st, false, rt + 4);
            if (actorIdx == 1 && g_authDiag.ready.load(std::memory_order_relaxed) == 0) {
                g_authDiag.rootQAuth = wq;
                g_authDiag.rootTAuth = wt;
            }
        }
    }
    // Drive SKEL_Spine_Root [108] with SLOT_PELVIS orientation so SKEL_Spine0 local twist stays small (~4-10 deg)
    // instead of 180 deg when facing away/reclining — prevents RAGE crExpressions from exploding BM_*/SEC_* torso bones!
    float qSpRootObj[4] = {
        actor.spineRootBindObjQ[0], actor.spineRootBindObjQ[1],
        actor.spineRootBindObjQ[2], actor.spineRootBindObjQ[3],
    };
    bool wroteSpRoot = false;
    if (actor.spineRootSlot >= 0 && actor.spineRootSlot < n) {
        const float* qDeltaPelvChar = (pose.hasSlot[SLOT_PELVIS] != 0)
                                          ? pose.qDelta[SLOT_PELVIS]
                                          : pose.rootRotDelta;
        float tmpPelv[4], qDeltaPelvGtaObj[4];
        math::qmul(actor.qBasis, qDeltaPelvChar, tmpPelv);
        math::qmul(tmpPelv, actor.qBasisInv, qDeltaPelvGtaObj);
        math::qmul(qDeltaPelvGtaObj, actor.spineRootBindObjQ, qSpRootObj);
        qmath::normalize(qSpRootObj);

        float qSpParInv[4], qSpRootLocal[4];
        math::qconj(actor.spineRootParBindObjQ, qSpParInv);
        math::qmul(qSpParInv, qSpRootObj, qSpRootLocal);
        qmath::normalize(qSpRootLocal);

        float* sr = localSlot(actor.spineRootSlot);
        sr[0] = qSpRootLocal[0];
        sr[1] = qSpRootLocal[1];
        sr[2] = qSpRootLocal[2];
        sr[3] = qSpRootLocal[3];
        sr[4] = actor.spineRootBindT[0];
        sr[5] = actor.spineRootBindT[1];
        sr[6] = actor.spineRootBindT[2];
        // Authored pelvis<->spine slide (v2 clips): char -> object -> parent (SKEL_ROOT) local, entity scale removed
        float spShiftChar[3];
        if (calcGtaSpineShift(actor, pose, spShiftChar)) {
            const float invS = 1.0f / ((actor.entityScale > 0.25f) ? actor.entityScale : 1.0f);
            float shObj[3], shLocal[3];
            math::qrot(actor.qBasis, spShiftChar, shObj);
            math::qrot(qSpParInv, shObj, shLocal);
            for (int k = 0; k < 3; ++k) sr[4 + k] += shLocal[k] * invS;
        }
        wroteSpRoot = true;
        if (fs) {
            fs->spineRootBoneIdx = actor.spineRootBoneIdx;
            std::memcpy(fs->spineRootQ, sr, 16);
            std::memcpy(fs->spineRootT, sr + 4, 12);
        }
        if (syncFrame) {
            int wq = 0, wt = 0;
            uint16_t sq = 0, st = 0;
            guardedWriteFrameBone(frame, map, actor.spineRootBoneIdx, actor.totalBones, 0, sr, sr + 4, &wq, &wt, &sq, &st);
            if (fs && wq) fs->pushOverride(sq, true, sr);
            if (fs && wt) fs->pushOverride(st, false, sr + 4);
            if (actorIdx == 1 && g_authDiag.ready.load(std::memory_order_relaxed) == 0) {
                g_authDiag.spRootQAuth = wq;
                g_authDiag.spRootTAuth = wt;
            }
        }
    }
    if (actor.pelvisSlot >= 0 && actor.pelvisSlot < n) {
        float* pelv = localSlot(actor.pelvisSlot);
        pelv[4] = actor.pelvisBindT[0];
        pelv[5] = actor.pelvisBindT[1];
        pelv[6] = actor.pelvisBindT[2];
        if (fs) {
            fs->pelvisBoneIdx = actor.pelvisBoneIdx;
            std::memcpy(fs->pelvisT, pelv + 4, 12);
        }
        if (syncFrame) {
            int wt = 0;
            uint16_t st = 0;
            guardedWriteFrameBone(frame, map, actor.pelvisBoneIdx, actor.totalBones, 0, nullptr, pelv + 4, nullptr, &wt, nullptr, &st);
            if (fs && wt) fs->pushOverride(st, false, pelv + 4);
            if (actorIdx == 1 && g_authDiag.ready.load(std::memory_order_relaxed) == 0) {
                g_authDiag.pelvTAuth = wt;
            }
        }
    }

    // 2. Retarget all mapped bones in topological order (noinline keeps curObjQ off stack during Contact IK!)
    const int authoredQCount = applyRetargetedBonesPass(
        actor, actorIdx, pose, qIkClav, qIkUArm, qIkFArm, qIkHand, qIkFinger,
        qSpRootObj, wroteSpRoot, buf, n, syncFrame, frame, map, fs);

    if (syncFrame && actorIdx == 1) {
        g_frameAuthoredLast.store(static_cast<uint32_t>(authoredQCount), std::memory_order_relaxed);
        g_frameMappedLast.store(static_cast<uint32_t>(actor.boneCount), std::memory_order_relaxed);
        int exp = 0;
        g_authDiag.ready.compare_exchange_strong(exp, 2, std::memory_order_release);
    }

    if (fs) {
        const uint32_t s = fs->seq.load(std::memory_order_relaxed);
        fs->seq.store((s + 1u) & ~1u, std::memory_order_release);
    }

    // 3. Additive facial bone offsets (jaw, eyeball gaze pitch/yaw, eyelids, brows, tongue)
    const FacialControlState& fc = actor.facial;
    // Only rotate FB_Retargeting_Jaw on legacy skeletons that lack LOD0 FB_Jaw — on GTA VI LOD0 peds,
    // FaceEngine + FB_Jaw already open the visual mouth; rotating FB_Retargeting_Jaw by +0.46 rad on top
    // over-drops FB_Retargeting_C_LipLower by ~28mm below the real lower lip (dragging oral aim into the chin!).
    const float retargetJawAmt = (actor.jawSlot >= 0) ? 0.0f : std::max(fc.jawOpen, fc.oralJawExtra);
    if (actor.retargetJawSlot >= 0 && actor.retargetJawSlot < n && retargetJawAmt > 0.001f) {
        const float axRight[3] = {1.0f, 0.0f, 0.0f};
        float qAdd[4], qOut[4];
        qmath::fromAxisAngle(axRight, std::clamp(retargetJawAmt, 0.0f, 1.0f) * 0.46f, qAdd);
        float* jaw = localSlot(actor.retargetJawSlot);
        math::qmul(jaw, qAdd, qOut);
        qmath::normalize(qOut);
        std::memcpy(jaw, qOut, 16);
        if (syncFrame && actor.retargetJawBoneIdx >= 0) {
            guardedWriteFrameBone(frame, map, actor.retargetJawBoneIdx, actor.totalBones, 0, qOut, nullptr);
        }
    }
    // Additive LOD0 FB_Jaw boost (~10.3 deg on top of FaceEngine's full jaw_y=-1.0 -> anatomic ~30-33 deg total)
    // + synchronous parting of non-FB_Jaw lip bones so the lip aperture itself opens wide with the jaw!
    if (fc.oralJawExtra > 0.001f) {
        const float wOral = std::clamp(fc.oralJawExtra, 0.0f, 1.0f);
        if (actor.jawSlot >= 0 && actor.jawSlot < n) {
            float qAdd[4], qOut[4];
            qmath::fromAxisAngle(actor.jawOpenAxisLocal, wOral * 0.18f, qAdd);
            float* jaw = localSlot(actor.jawSlot);
            math::qmul(jaw, qAdd, qOut);
            qmath::normalize(qOut);
            std::memcpy(jaw, qOut, 16);
            if (syncFrame && actor.jawBoneIdx >= 0) {
                guardedWriteFrameBone(frame, map, actor.jawBoneIdx, actor.totalBones, 0, qOut, nullptr);
            }
        }
        for (int li = 0; li < actor.oralLipCount && li < ActorPoseSlot::kMaxOralLipBones; ++li) {
            const int16_t sIdx = actor.oralLipSlot[li];
            if (sIdx < 0 || sIdx >= n) continue;
            float* lp = localSlot(sIdx);
            lp[4] += actor.oralLipDeltaT[li][0] * wOral;
            lp[5] += actor.oralLipDeltaT[li][1] * wOral;
            lp[6] += actor.oralLipDeltaT[li][2] * wOral;
            if (syncFrame && actor.oralLipBoneIdx[li] >= 0) {
                guardedWriteFrameBone(frame, map, actor.oralLipBoneIdx[li], actor.totalBones, 0, nullptr, lp + 4);
            }
        }
    }

    if (fc.eyeGazeLocked || std::fabs(fc.eyeYaw) > 0.001f || std::fabs(fc.eyePitch) > 0.001f) {
        // Verified GTA VI FB_L/R_Eyeball local axes: +Y = Up (yaw), +X = Left (pitch), +Z = Forward
        const float axUp[3]   = {0.0f, 1.0f, 0.0f};
        const float axLeft[3] = {1.0f, 0.0f, 0.0f};
        float qY[4], qP[4], qEye[4];
        qmath::fromAxisAngle(axUp,   +std::clamp(fc.eyeYaw,   -1.0f, 1.0f) * 0.42f, qY);
        qmath::fromAxisAngle(axLeft, -std::clamp(fc.eyePitch, -1.0f, 1.0f) * 0.34f, qP);
        math::qmul(qY, qP, qEye);

        auto applyEye = [&](int16_t slot, int16_t boneIdx, const float defQ[4]) {
            if (slot < 0 || slot >= n) return;
            float* e = localSlot(slot);
            float qOut[4];
            // When eye gaze is locked (Auto-Eye Contact / explicit scene gaze), author from bind pose defQ
            // instead of multiplying on top of GTA VI's ambient NPC eye-darting!
            math::qmul(fc.eyeGazeLocked ? defQ : e, qEye, qOut);
            qmath::normalize(qOut);
            std::memcpy(e, qOut, 16);
            if (syncFrame) {
                guardedWriteFrameBone(frame, map, boneIdx, actor.totalBones, 0, qOut, nullptr);
            }
        };
        applyEye(actor.lEyeSlot, actor.lEyeBoneIdx, actor.lEyeDefQ);
        applyEye(actor.rEyeSlot, actor.rEyeBoneIdx, actor.rEyeDefQ);
    }

    if (fc.blink > 0.001f) {
        const float drop = std::clamp(fc.blink, 0.0f, 1.0f) * 0.008f;
        const int   axis = actor.lidIsRetarget ? 1 : 2;  // FB_Retargeting_* has local +Y up
        if (actor.lLidUpperSlot >= 0 && actor.lLidUpperSlot < n) {
            float* lid = localSlot(actor.lLidUpperSlot);
            lid[4 + axis] = actor.lLidBindT[axis] - drop;
            if (syncFrame) {
                guardedWriteFrameBone(frame, map, actor.lLidBoneIdx, actor.totalBones, 0, nullptr, lid + 4);
            }
        }
        if (actor.rLidUpperSlot >= 0 && actor.rLidUpperSlot < n) {
            float* lid = localSlot(actor.rLidUpperSlot);
            lid[4 + axis] = actor.rLidBindT[axis] - drop;
            if (syncFrame) {
                guardedWriteFrameBone(frame, map, actor.rLidBoneIdx, actor.totalBones, 0, nullptr, lid + 4);
            }
        }
    }

    if (std::fabs(fc.brow) > 0.001f) {
        const float shift = std::clamp(fc.brow, -1.0f, 1.0f) * 0.005f;
        if (actor.lBrowSlot >= 0 && actor.lBrowSlot < n) {
            float* br = localSlot(actor.lBrowSlot);
            br[5] = actor.lBrowBindT[1] + shift;
            if (syncFrame) {
                guardedWriteFrameBone(frame, map, actor.lBrowBoneIdx, actor.totalBones, 0, nullptr, br + 4);
            }
        }
        if (actor.rBrowSlot >= 0 && actor.rBrowSlot < n) {
            float* br = localSlot(actor.rBrowSlot);
            br[5] = actor.rBrowBindT[1] + shift;
            if (syncFrame) {
                guardedWriteFrameBone(frame, map, actor.rBrowBoneIdx, actor.totalBones, 0, nullptr, br + 4);
            }
        }
    }

    // Tongue protrusion (FB_Tongue00..02) ONLY when mouth is opened by native mood (never clip closed lips!)
    if (fc.tongueOut > 0.05f && fc.moodDrivesJaw) {
        const float tOut = std::clamp(fc.tongueOut, 0.0f, 1.0f);
        const float axZ[3] = {0.0f, 0.0f, 1.0f};
        float qCurl[4];
        qmath::fromAxisAngle(axZ, -0.10f * tOut, qCurl);
        for (int k = 0; k < 3; ++k) {
            const int16_t sIdx = actor.tongueSlot[k];
            if (sIdx < 0 || sIdx >= n) continue;
            float* tg = localSlot(sIdx);
            float qOut[4];
            math::qmul(actor.tongueDefQ[k], qCurl, qOut);
            qmath::normalize(qOut);
            std::memcpy(tg, qOut, 16);
            tg[4] = actor.tongueDefT[k][0];
            tg[5] = actor.tongueDefT[k][1] + 0.005f * tOut;
            tg[6] = actor.tongueDefT[k][2];
            if (syncFrame && actor.tongueBoneIdx[k] >= 0) {
                guardedWriteFrameBone(frame, map, actor.tongueBoneIdx[k], actor.totalBones, 0, qOut, tg + 4);
            }
        }
    }

    // 3b. Male genital erection + PPA (Procedural Penis Animations) + Oral/Penetration Aim + scrotum dynamics
    //     NOTE: SkeletonUpdateBone multiplies scale cumulatively down the hierarchy, so apply
    //     erect scale ONLY on k==1 (MH_C_Penis01) and 1.0 on all others!
    //     Applying oralAim + PPA here (BEFORE guardedSkelUpdate) ensures zero tearing/jitter across all passes.
    ostim::ppa::PpaOutput ppaOut{};
    ostim::ppa::PpaInput  ppaInSaved{};
    bool                  hasPpaOut = false;
    float                 prevAppliedPitch = 0.0f;
    float                 prevAppliedYaw   = 0.0f;
    float                 prevAppliedLen   = 1.0f;
    float                 prevAppliedBaseShift[3] = {0.0f, 0.0f, 0.0f};
    float                 prevAppliedSegP[6] = {};
    float                 prevAppliedSegY[6] = {};
    bool                  prevAppliedDirect  = false;
    if (actor.penis.hasPenis) {
        hasPpaOut = true;
        if (!fc.lowerUndressed) {
            // Keep penis flaccid inside clothing until lower garments are stripped
            ostim::ppa::resetActor(actorIdx);
            ppaOut.erectFactor = 0.0f;
        } else {
        ostim::ppa::PpaInput ppaIn{};
        ppaIn.skelObj       = skelObj;
        ppaIn.nowSec        = nowSec;
        ppaIn.sosBend       = actor.penis.sosBend;
        ppaIn.basePitchDeg  = std::clamp(static_cast<float>(actor.penis.sosBend), -9.0f, 9.0f) * 8.0f + 5.0f;
        ppaIn.shaftLen      = std::max(0.08f, actor.penis.shaftLen * ((actor.entityScale > 0.25f) ? actor.entityScale : 1.0f));
        ppaIn.excitement01  = fc.excitement01;
        ppaIn.isClimaxing   = fc.isClimaxing;
        ppaIn.isAfterglow   = fc.isAfterglow;
        ppaIn.erectionOverride = fc.erectionOverride;
        ppaIn.isEngaged     = (fc.penisTargetMode == PenisTargetMode::Oral ||
                               fc.penisTargetMode == PenisTargetMode::Handjob ||
                               fc.penisTargetMode == PenisTargetMode::Vaginal ||
                               fc.penisTargetMode == PenisTargetMode::Anal ||
                               fc.penisTargetMode == PenisTargetMode::Boobjob);

        if (actorIdx >= 0 && actorIdx < kMaxActors && g_oralAim[actorIdx].skelObj == skelObj) {
            const OralAimState& oa = g_oralAim[actorIdx];
            ppaIn.aimPitchDeltaDeg = oa.pitchDeltaDeg;
            ppaIn.aimYawRad        = oa.yawRad;
            ppaIn.aimLenBoost      = oa.lenBoost;
            ppaIn.partnerDist      = oa.partnerDist;
            ppaIn.partnerActorIdx  = oa.partnerIdx;
            ppaIn.isPenetrating    = oa.isPenetrating;
            ppaIn.hardWallClamped  = oa.hardWallClamped;
            ppaIn.useDirectElastic = oa.useDirectElastic;
            ppaIn.gripLock01       = oa.gripLock01;
            std::memcpy(ppaIn.directBaseShiftPar, oa.directBaseShiftPar, sizeof(ppaIn.directBaseShiftPar));
            std::memcpy(ppaIn.directSegPitchRad,  oa.directSegPitchRad,  sizeof(ppaIn.directSegPitchRad));
            std::memcpy(ppaIn.directSegYawRad,    oa.directSegYawRad,    sizeof(ppaIn.directSegYawRad));
            prevAppliedPitch       = ppaIn.aimPitchDeltaDeg;
            prevAppliedYaw         = ppaIn.aimYawRad;
            prevAppliedLen         = ppaIn.aimLenBoost;
            prevAppliedDirect      = ppaIn.useDirectElastic;
            if (oa.oralPartner >= 0 || oa.gripMask != 0u) {
                ppaIn.isEngaged = true;
            }
        }

        const int16_t parIdx = (actor.penis.parentBoneIdx >= 0) ? actor.penis.parentBoneIdx : actor.pelvisBoneIdx;
        if (actor.penis.boneIdx[0] >= 0) {
            ppaIn.hasBaseWorldPos = guardedWorldPos(skelObj, actor.penis.boneIdx[0], ppaIn.baseWorldPos);
        }
        if (parIdx >= 0) {
            ppaIn.hasParentWorldQ = guardedWorldRot(skelObj, parIdx, ppaIn.parentWorldQ);
        }
        ppaInSaved = ppaIn;

        // Capture incoming external penis bone-scale mod multipliers (bbc_mods.dll / Kerosene) ONCE per skelObj
        // BEFORE Step 3b writes dst[8..10] so external length & girth mods are preserved cleanly!
        float extLenMult = 1.0f;
        float extGirth[3] = {1.0f, 1.0f, 1.0f};
        if (actorIdx >= 0 && actorIdx < kMaxActors) {
            ExtPenisScaleCache& ec = g_extPenisScale[actorIdx];
            if (ec.skelObj != skelObj || !ec.captured) {
                ec.skelObj  = skelObj;
                ec.lenMult  = 1.0f;
                ec.girth[0] = ec.girth[1] = ec.girth[2] = 1.0f;
                const int16_t s1 = actor.penis.slotIdx[1];
                if (s1 >= 0 && s1 < n) {
                    const float* sDst = localSlot(s1);
                    if (std::isfinite(sDst[8] + sDst[9] + sDst[10]) &&
                        sDst[8] > 0.35f && sDst[8] < 3.5f &&
                        sDst[9] > 0.35f && sDst[9] < 3.5f &&
                        sDst[10] > 0.35f && sDst[10] < 3.5f) {
                        ec.girth[0] = sDst[8];
                        ec.girth[1] = sDst[9];
                        ec.girth[2] = sDst[10];
                    }
                }
                const int16_t s2 = actor.penis.slotIdx[2];
                if (s2 >= 0 && s2 < n && std::fabs(actor.penis.defTrans[2][0]) > 1e-4f) {
                    const float* d2 = localSlot(s2);
                    const float rLen = d2[4] / actor.penis.defTrans[2][0];
                    if (std::isfinite(rLen) && rLen > 0.35f && rLen < 3.5f) {
                        ec.lenMult = rLen;
                    }
                }
                ec.captured = true;
            }
            extLenMult = ec.lenMult;
            std::memcpy(extGirth, ec.girth, sizeof(extGirth));
        }

        const float uPenisLen   = effectivePenisLengthScale(actorIdx);
        const float uPenisGirth = effectivePenisGirthScale(actorIdx);
        ppaOut = ostim::ppa::updateActor(actorIdx, ppaIn);
        for (int k = 1; k < PenisRig::kBoneCount; ++k) ppaOut.segLenMult[k] *= extLenMult * uPenisLen;
        ppaOut.girthScale[0] *= extGirth[0];
        ppaOut.girthScale[1] *= extGirth[1] * uPenisGirth;
        ppaOut.girthScale[2] *= extGirth[2] * uPenisGirth;
        std::memcpy(prevAppliedBaseShift, ppaOut.baseShiftPar, sizeof(prevAppliedBaseShift));
        std::memcpy(prevAppliedSegP,      ppaOut.segPitchRad,  sizeof(prevAppliedSegP));
        std::memcpy(prevAppliedSegY,      ppaOut.segYawRad,    sizeof(prevAppliedSegY));
        // Publish live 6-bone PPA shaft angles + pubic root play for deterministic cross-thread ShaftSpline evaluation!
        if (actorIdx >= 0 && actorIdx < kMaxActors) {
            OralAimState& oa = g_oralAim[actorIdx];
            if (oa.skelObj == skelObj) {
                const uint32_t ss = oa.splineSeq.load(std::memory_order_relaxed);
                oa.splineSeq.store((ss + 1u) | 1u, std::memory_order_release);
                std::memcpy(oa.appliedBaseShiftPar, ppaOut.baseShiftPar, sizeof(oa.appliedBaseShiftPar));
                std::memcpy(oa.appliedSegPitch,     ppaOut.segPitchRad,  sizeof(oa.appliedSegPitch));
                std::memcpy(oa.appliedSegYaw,       ppaOut.segYawRad,    sizeof(oa.appliedSegYaw));
                std::memcpy(oa.appliedLenMult,      ppaOut.segLenMult,   sizeof(oa.appliedLenMult));
                std::memcpy(oa.appliedGirth,        ppaOut.girthScale,   sizeof(oa.appliedGirth));
                oa.appliedErect = ppaOut.erectFactor;
                oa.splineSeq.store((ss + 2u) & ~1u, std::memory_order_release);
            }
        }
        }

        if (ppaOut.erectFactor > 0.002f) {
            // Corona S-kink fix: scale ONLY primary shaft axis [0] by tMul, smoothly damp flaccid perpendicular [1..2] offsets!
            const float perpMul = 1.0f - 0.65f * std::clamp(ppaOut.erectFactor, 0.0f, 1.0f);
            for (int k = 0; k < PenisRig::kBoneCount; ++k) {
                const int16_t sIdx = actor.penis.slotIdx[k];
                if (sIdx < 0 || sIdx >= n) continue;
                const float half = ppaOut.segPitchRad[k] * 0.5f;
                float q[4] = {0.0f, 0.0f, std::sin(half), std::cos(half)};
                if (std::fabs(ppaOut.segYawRad[k]) > 0.0015f) {
                    const float yHalf = ppaOut.segYawRad[k] * 0.5f;
                    const float qYaw[4] = {0.0f, std::sin(yHalf), 0.0f, std::cos(yHalf)};
                    float qComb[4];
                    math::qmul(q, qYaw, qComb);
                    qmath::normalize(qComb);
                    std::memcpy(q, qComb, 16);
                }
                // Blend smoothly from flaccid bind rotation when erectFactor < 1.0 (e.g. arousal ramp / afterglow)
                if (ppaOut.erectFactor < 0.998f) {
                    float qBlend[4];
                    qmath::slerp(actor.penis.defRot[k], q, ppaOut.erectFactor, qBlend);
                    std::memcpy(q, qBlend, 16);
                }
                float* dst = localSlot(sIdx);
                dst[0] = q[0];
                dst[1] = q[1];
                dst[2] = q[2];
                dst[3] = q[3];
                const float tMul = (k >= 1) ? ppaOut.segLenMult[k] : 1.0f;
                const float pMul = (k >= 1) ? perpMul : 1.0f;
                dst[4] = actor.penis.defTrans[k][0] * tMul + ((k == 0) ? ppaOut.baseShiftPar[0] : 0.0f);
                dst[5] = actor.penis.defTrans[k][1] * pMul + ((k == 0) ? ppaOut.baseShiftPar[1] : 0.0f);
                dst[6] = actor.penis.defTrans[k][2] * pMul + ((k == 0) ? ppaOut.baseShiftPar[2] : 0.0f);
                if (k == 1) {
                    dst[8]  = ppaOut.girthScale[0];
                    dst[9]  = ppaOut.girthScale[1];
                    dst[10] = ppaOut.girthScale[2];
                } else {
                    dst[8] = 1.0f; dst[9] = 1.0f; dst[10] = 1.0f;
                }
                if (syncFrame && actor.penis.boneIdx[k] >= 0) {
                    guardedWriteFrameBone(frame, map, actor.penis.boneIdx[k], actor.totalBones, 0, q, dst + 4);
                }
            }
            if (actor.penis.scrotumSlot >= 0 && actor.penis.scrotumSlot < n) {
                float* sc = localSlot(actor.penis.scrotumSlot);
                sc[0] = actor.penis.scrotumDefQ[0];
                sc[1] = actor.penis.scrotumDefQ[1];
                sc[2] = actor.penis.scrotumDefQ[2];
                sc[3] = actor.penis.scrotumDefQ[3];
                sc[4] = actor.penis.scrotumDefT[0] + ppaOut.scrotumLiftX;
                sc[5] = actor.penis.scrotumDefT[1] + ppaOut.scrotumFwdY;
                sc[6] = actor.penis.scrotumDefT[2];
                sc[8] = 1.0f; sc[9] = 1.0f; sc[10] = 1.0f;
                if (syncFrame && actor.penis.scrotumBoneIdx >= 0) {
                    guardedWriteFrameBone(frame, map, actor.penis.scrotumBoneIdx, actor.totalBones, 0, sc, sc + 4);
                }
            }
        } else {
            for (int k = 0; k < PenisRig::kBoneCount; ++k) {
                const int16_t sIdx = actor.penis.slotIdx[k];
                if (sIdx < 0 || sIdx >= n) continue;
                float* dst = localSlot(sIdx);
                dst[0] = actor.penis.defRot[k][0];
                dst[1] = actor.penis.defRot[k][1];
                dst[2] = actor.penis.defRot[k][2];
                dst[3] = actor.penis.defRot[k][3];
                dst[4] = actor.penis.defTrans[k][0];
                dst[5] = actor.penis.defTrans[k][1];
                dst[6] = actor.penis.defTrans[k][2];
                dst[8] = 1.0f; dst[9] = 1.0f; dst[10] = 1.0f;
                if (syncFrame && actor.penis.boneIdx[k] >= 0) {
                    guardedWriteFrameBone(frame, map, actor.penis.boneIdx[k], actor.totalBones, 0,
                                          actor.penis.defRot[k], actor.penis.defTrans[k]);
                }
            }
            if (actor.penis.scrotumSlot >= 0 && actor.penis.scrotumSlot < n) {
                float* sc = localSlot(actor.penis.scrotumSlot);
                sc[0] = actor.penis.scrotumDefQ[0];
                sc[1] = actor.penis.scrotumDefQ[1];
                sc[2] = actor.penis.scrotumDefQ[2];
                sc[3] = actor.penis.scrotumDefQ[3];
                sc[4] = actor.penis.scrotumDefT[0];
                sc[5] = actor.penis.scrotumDefT[1];
                sc[6] = actor.penis.scrotumDefT[2];
                sc[8] = 1.0f; sc[9] = 1.0f; sc[10] = 1.0f;
                if (syncFrame && actor.penis.scrotumBoneIdx >= 0) {
                    guardedWriteFrameBone(frame, map, actor.penis.scrotumBoneIdx, actor.totalBones, 0, sc, sc + 4);
                }
            }
        }
    }

    // 3c. Split forearm pronation into SKEL_*_Hand BEFORE lockSoftTissueBones so female learned helper
    //     rules read the post-split hand/forearm; then write non-rule wrist roll bones AFTER lockSoftTissueBones
    //     so male RB_*_Wrist01..03 / MH_*_Wrist roll bones are never overwritten back to bind pose!
    enforceElbowHingePlane(actor, buf, n);
    splitForearmHandTwist(actor, buf, n);
    // Helpers are not written to the frame: strand hair reads the skeleton itself (palette), not the frame.
    lockSoftTissueBones(actor, actorIdx, skelObj, buf, n, nowSec);
    applyForearmRollBones(actor, buf, n);
    applyBreastLift(actor, actorIdx, buf, n);
    applyBoneProbe(skelObj, buf, n);

    // 4. Recompute all object-space transforms from the modified local pose buffer
    guardedSkelUpdate(skelObj);

    // 4a-phys. Apply real-time 3D spring-damper + relative-gravity body physics (breasts, glutes, belly, scrotum)
    //          using the freshly computed parent object-space transforms, then propagate to child bones/palette.
    if (applyBodyPhysics(actor, actorIdx, skelObj, buf, n, nowSec)) {
        guardedSkelUpdate(skelObj);
    }

    // 4a-morph. Refresh live universal body morph snapshot (BM_* R^2 bone scales + 36-ch CrExpressions + VSU clothing)
    refreshLiveMorphSnapshot(actor, actorIdx, skelObj, buf, n);
    sdf::MorphParams liveMorph{};
    const bool hasLiveMorph = readLiveMorphParams(actorIdx, skelObj, liveMorph);

    // 4a-stcp. Publish this actor's live World-Space Body SDF and apply Biomechanical Soft-Tissue Contact Physics
    //          (bilateral scrotum/testicle tangent splay, chest/belly/flank spillover, breast/glute/thigh cushioning).
    publishActorWorldSdf(actor, actorIdx, skelObj, nowSec, liveMorph);
    if (applySoftTissueContact(state, actor, actorIdx, skelObj, buf, n, nowSec, liveMorph, frame, map, syncFrame)) {
        guardedSkelUpdate(skelObj);
    }

    // 4a-diag. On-demand live hand/breast diagnostic dump (single-shot OR multi-frame physics trace)
    if (!actor.penis.isMale && actorIdx >= 0 && actorIdx < kMaxActors) {
        const int dStNow = g_liveDiagState.load(std::memory_order_acquire);
        if (dStNow == 1 && g_liveTraceMode.load(std::memory_order_relaxed) == 1) {
            int exp = 1;
            if (g_liveDiagState.compare_exchange_strong(exp, 2, std::memory_order_acq_rel)) {
                if (!g_liveTraceFrames) g_liveTraceFrames = new LiveTraceFrame[kMaxLiveTraceFrames]();
                g_liveTraceCount   = 0;
                g_liveTraceLastSec = 0.0;
            }
        }
        if (g_liveDiagState.load(std::memory_order_acquire) == 2 &&
            g_liveTraceMode.load(std::memory_order_relaxed) == 1 && g_liveTraceFrames) {
            const double dtRaw = (g_liveTraceLastSec > 0.0) ? (nowSec - g_liveTraceLastSec) : 1.0;
            if (dtRaw >= 0.002 && g_liveTraceCount < g_liveTraceTarget) {
                LiveTraceFrame& fr = g_liveTraceFrames[g_liveTraceCount++];
                fr = LiveTraceFrame{};
                fr.tSec = nowSec;
                fr.dt   = (g_liveTraceLastSec > 0.0) ? static_cast<float>(std::min(dtRaw, 0.25)) : 0.0167f;
                g_liveTraceLastSec = nowSec;

                float chPosW[3] = {}, chRotW[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                bool gotCh = false;
                if (actor.chestBoneIdx >= 0 &&
                    guardedWorldPos(skelObj, actor.chestBoneIdx, chPosW) &&
                    guardedWorldRot(skelObj, actor.chestBoneIdx, chRotW)) {
                    qmath::normalize(chRotW);
                    gotCh = true;
                }
                std::memcpy(fr.chestPosW, chPosW, 12);
                std::memcpy(fr.chestQuatW, chRotW, 16);
                float chQInv[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                if (gotCh) math::qconj(chRotW, chQInv);

                auto toChMm = [&](const float pW[3], float outMm[3]) {
                    const float rel[3] = {pW[0] - chPosW[0], pW[1] - chPosW[1], pW[2] - chPosW[2]};
                    float loc[3];
                    if (gotCh) math::qrot(chQInv, rel, loc);
                    else std::memcpy(loc, rel, 12);
                    for (int c = 0; c < 3; ++c) outMm[c] = loc[c] * 1000.0f;
                };

                const int16_t brIdx[2][4] = {
                    {actor.softContact.zones[stcp::SZ_BREAST_L].boneIdx,
                     actor.softContact.breastPoleBoneIdx[0][1],
                     actor.softContact.breastPoleBoneIdx[0][0],
                     actor.softContact.breastPoleBoneIdx[0][2]},
                    {actor.softContact.zones[stcp::SZ_BREAST_R].boneIdx,
                     actor.softContact.breastPoleBoneIdx[1][1],
                     actor.softContact.breastPoleBoneIdx[1][0],
                     actor.softContact.breastPoleBoneIdx[1][2]},
                };
                for (int bs = 0; bs < 2; ++bs) {
                    for (int k = 0; k < 4; ++k) {
                        float bp[3] = {};
                        if (brIdx[bs][k] >= 0 && guardedWorldPos(skelObj, brIdx[bs][k], bp)) {
                            fr.brValid[bs][k] = 1;
                            toChMm(bp, fr.brChMm[bs][k]);
                        }
                    }
                    const int pn = (bs == 0) ? kPhysBreastL : kPhysBreastR;
                    for (int c = 0; c < 3; ++c) fr.bodyPhysT[bs][c] = g_bodyPhysState[actorIdx].nodes[pn].lastLocalT[c] * 1000.0f;
                    if (actorIdx < stcp::kMaxStcpActors) {
                        const auto& sst = stcp::g_stcpState[actorIdx];
                        const auto zid  = (bs == 0) ? stcp::SZ_BREAST_L : stcp::SZ_BREAST_R;
                        for (int c = 0; c < 3; ++c) {
                            fr.stcpDisp[bs][c] = sst.zones[zid].dispLocal[c] * 1000.0f;
                            fr.stcpScale[bs][c] = sst.zones[zid].scaleLocal[c];
                        }
                        fr.stcpTiltDeg[bs] = sst.diagBreastTiltDeg[bs];
                        for (int bp = 0; bp < 3; ++bp) {
                            for (int c = 0; c < 3; ++c) fr.poleLoc[bs][bp][c] = sst.breastPoleDispLoc[bs][bp][c] * 1000.0f;
                        }
                        fr.hold[bs]     = sst.breastHoldFilt[bs];
                        fr.samples[bs]  = sst.diagBreastSamples[bs];
                        fr.effPenMm[bs] = sst.diagBreastEffPenMm[bs];
                    }
                }
                // Closest partner hand wrist & index-tip from seqlocked cache (zero race!)
                if (state) {
                    const int nActT = std::min(state->actorCount, kMaxActors);
                    for (int ai = 0; ai < nActT; ++ai) {
                        if (ai == actorIdx) continue;
                        const auto& pSlot = state->actors[ai];
                        if (!pSlot.active) continue;
                        ActorHandIndentCache hs{};
                        if (!readPartnerHandIndents(ai, pSlot.skelObj, nowSec, hs)) continue;
                        for (int hSide = 0; hSide < 2; ++hSide) {
                            if (hs.mask[hSide] & 1u) {
                                fr.handValid[hSide] = 1;
                                toChMm(hs.pts[hSide][0], fr.handChMm[hSide]);
                                if (hs.mask[hSide] & (1u << 13)) toChMm(hs.pts[hSide][13], fr.idxTipChMm[hSide]);
                                else if (hs.mask[hSide] & (1u << 5)) toChMm(hs.pts[hSide][5], fr.idxTipChMm[hSide]);
                            }
                        }
                        break;
                    }
                }
                if (g_liveTraceCount >= g_liveTraceTarget) {
                    g_liveDiagState.store(3, std::memory_order_release);
                }
            }
        } else if (dStNow == 1 && g_liveTraceMode.load(std::memory_order_relaxed) == 0) {
            int exp = 1;
            if (g_liveDiagState.compare_exchange_strong(exp, 2, std::memory_order_acq_rel)) {
                g_liveDiagSnap.capturedSec = nowSec;
                g_liveDiagSnap.actorCount  = state ? std::min(state->actorCount, kMaxActors) : 0;
                auto& da = g_liveDiagSnap.actors[actorIdx];
                da.valid            = true;
                da.isMale           = actor.penis.isMale;
                da.entityScale      = actor.entityScale;
                da.sceneLocalYawRad = actor.sceneLocalYawRad;
                std::memset(da.hasBone, 0, sizeof(da.hasBone));
                const int16_t bIdx[18] = {
                    actor.softContact.handIndentBones[0][0],
                    actor.softContact.handIndentBones[1][0],
                    actor.softContact.handIndentBones[0][1],
                    actor.softContact.handIndentBones[0][2],
                    actor.softContact.handIndentBones[0][3],
                    actor.softContact.handIndentBones[1][1],
                    actor.softContact.handIndentBones[1][2],
                    actor.softContact.handIndentBones[1][3],
                    actor.softContact.zones[stcp::SZ_BREAST_L].boneIdx,
                    actor.softContact.breastPoleBoneIdx[0][1],
                    actor.softContact.breastPoleBoneIdx[0][0],
                    actor.softContact.breastPoleBoneIdx[0][2],
                    actor.softContact.zones[stcp::SZ_BREAST_R].boneIdx,
                    actor.softContact.breastPoleBoneIdx[1][1],
                    actor.softContact.breastPoleBoneIdx[1][0],
                    actor.softContact.breastPoleBoneIdx[1][2],
                    actor.lBreastMidBoneIdx,
                    actor.rBreastMidBoneIdx,
                };
                for (int k = 0; k < 18; ++k) {
                    if (bIdx[k] >= 0) {
                        da.hasBone[k] = guardedWorldPos(skelObj, bIdx[k], da.bonePos[k]);
                    }
                }
                da.hasSdfBreast = false;
                if (g_actorWorldSdf[actorIdx].valid && g_actorWorldSdf[actorIdx].worldSdf.hasBreasts()) {
                    const auto& ws = g_actorWorldSdf[actorIdx].worldSdf;
                    da.hasSdfBreast = true;
                    for (int bs = 0; bs < 2; ++bs) {
                        const auto& ep = ws.prims[ws.breastStartIdx + bs];
                        std::memcpy(da.sdfBrCtr[bs], ep.p0, 12);
                        std::memcpy(da.sdfBrRad[bs], ep.r,  12);
                    }
                    for (int hs = 0; hs < 2; ++hs) {
                        const int i1 = (hs == 0) ? 3 : 6;
                        const int i2 = (hs == 0) ? 4 : 7;
                        if (da.hasBone[i1] && da.hasBone[i2]) {
                            float dir[3] = {
                                da.bonePos[i2][0] - da.bonePos[i1][0],
                                da.bonePos[i2][1] - da.bonePos[i1][1],
                                da.bonePos[i2][2] - da.bonePos[i1][2],
                            };
                            if (math::vnorm(dir)) {
                                const float tipW[3] = {
                                    da.bonePos[i2][0] + 0.028f * actor.entityScale * dir[0],
                                    da.bonePos[i2][1] + 0.028f * actor.entityScale * dir[1],
                                    da.bonePos[i2][2] + 0.028f * actor.entityScale * dir[2],
                                };
                                int hitS = -1;
                                da.liveTipClrBr[hs] = ws.evalBreasts(tipW, nullptr, &hitS) * 1000.0f;
                                da.liveTipSide[hs]  = hitS;
                            }
                        }
                    }
                }
                if (actorIdx < stcp::kMaxStcpActors) {
                    const auto& sst = stcp::g_stcpState[actorIdx];
                    std::memcpy(da.stcpDispLoc[0],  sst.zones[stcp::SZ_BREAST_L].dispLocal,  12);
                    std::memcpy(da.stcpDispLoc[1],  sst.zones[stcp::SZ_BREAST_R].dispLocal,  12);
                    std::memcpy(da.stcpScaleLoc[0], sst.zones[stcp::SZ_BREAST_L].scaleLocal, 12);
                    std::memcpy(da.stcpScaleLoc[1], sst.zones[stcp::SZ_BREAST_R].scaleLocal, 12);
                    std::memcpy(da.stcpPoleLoc,     sst.breastPoleDispLoc, sizeof(da.stcpPoleLoc));
                }
                g_liveDiagState.store(3, std::memory_order_release);
            }
        }
    }

    // 4a-hand-pub. V10: Publish this actor's COMPLETED post-guardedSkelUpdate hand/finger indenter world coords
    //              via seqlock into g_actorHandIndents[actorIdx] so partners NEVER read a mid-update skeleton!
    if (actorIdx >= 0 && actorIdx < kMaxActors && actor.softContact.hasHandIndenters) {
        const float aS = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
        uint32_t mOut[2] = {0u, 0u};
        float ptsOut[2][ActorHandIndentCache::kPtsPerHand][3] = {};
        for (int hSide = 0; hSide < 2; ++hSide) {
            uint32_t m = 0u;
            for (int k = 0; k < stcp::SoftTissueContactRig::kHandIndentCount; ++k) {
                const int16_t bi = actor.softContact.handIndentBones[hSide][k];
                if (bi >= 0 && guardedWorldPos(skelObj, bi, ptsOut[hSide][k])) {
                    m |= (1u << k);
                }
            }
            static constexpr int kTipA[5] = {2, 4, 6, 8, 10};
            static constexpr int kTipB[5] = {3, 5, 7, 9, 11};
            static constexpr float kTipExt[5] = {0.028f, 0.024f, 0.024f, 0.022f, 0.020f};
            for (int fi = 0; fi < 5; ++fi) {
                if ((m & (1u << kTipA[fi])) && (m & (1u << kTipB[fi]))) {
                    const float* pA = ptsOut[hSide][kTipA[fi]];
                    const float* pB = ptsOut[hSide][kTipB[fi]];
                    float dir[3] = {pB[0] - pA[0], pB[1] - pA[1], pB[2] - pA[2]};
                    if (math::vnorm(dir)) {
                        for (int c = 0; c < 3; ++c) ptsOut[hSide][12 + fi][c] = pB[c] + kTipExt[fi] * aS * dir[c];
                        m |= (1u << (12 + fi));
                    }
                }
            }
            mOut[hSide] = m;
        }
        ActorHandIndentCache& hc = g_actorHandIndents[actorIdx];
        const uint32_t hs = hc.seq.load(std::memory_order_relaxed);
        hc.seq.store((hs + 1u) | 1u, std::memory_order_release);
        hc.skelObj     = skelObj;
        hc.updatedSec  = nowSec;
        hc.entityScale = aS;
        hc.mask[0]     = mOut[0];
        hc.mask[1]     = mOut[1];
        std::memcpy(hc.pts, ptsOut, sizeof(ptsOut));
        hc.valid       = (mOut[0] != 0u || mOut[1] != 0u) ? 1u : 0u;
        hc.seq.store((hs + 2u) & ~1u, std::memory_order_release);
    }

    // 4a. Publish this actor's COMPLETED post-guardedSkelUpdate world mouth & palm centers
    //     into g_actorContactCache (seqlock) so partners never read a mid-pose skeleton!
    if (actorIdx >= 0 && actorIdx < kMaxActors) {
        // V7.9: Compute true skull-orthogonal head/eye frame FIRST so cc.headFwdW and cc.lipUpW stay strictly
        // orthogonal even when the mouth opens wide (prevents 70-deg lipUpW tilt in downward blowjobs like mp3!).
        float ePos[3] = {}, eFwd[3] = {0.0f, 1.0f, 0.0f}, eUp[3] = {0.0f, 0.0f, 1.0f};
        bool  gotEyePose = false;
        if (actor.headBoneIdx >= 0) {
            float pHd[3] = {}, qHd[4] = {}, headCharQ[4] = {};
            if (guardedWorldPos(skelObj, actor.headBoneIdx, pHd) &&
                guardedWorldRot(skelObj, actor.headBoneIdx, qHd)) {
                math::qmul(qHd, actor.headBindToChar, headCharQ);
                qmath::normalize(headCharQ);
                const float axFwd[3] = {0.0f, 1.0f, 0.0f};
                const float axUp[3]  = {0.0f, 0.0f, 1.0f};
                math::qrot(headCharQ, axFwd, eFwd);
                math::qrot(headCharQ, axUp,  eUp);
                if (math::vnorm(eFwd) && math::vnorm(eUp)) {
                    for (int k = 0; k < 3; ++k) {
                        ePos[k] = pHd[k] + eUp[k] * 0.0476f + eFwd[k] * 0.0702f;
                    }
                    gotEyePose = true;
                }
            }
        }

        float mPos[3] = {}, hFwd[3] = {0.0f, 1.0f, 0.0f}, lUp[3] = {0.0f, 0.0f, 1.0f};
        float lpPos[3] = {}, rpPos[3] = {};
        bool gotM = false, gotFwd = false, gotLipUp = false, gotLP = false, gotRP = false;
        // Prefer LOD0 FB_Teeth_Main_Top + FB_Teeth_Main_Bot (which directly follow FaceEngine + FB_Jaw on the
        // actual visual mouth opening, shifted +8mm forward to the vermilion lip portal) so oral penis aim lands
        // dead-center between the REAL upper and lower lips rather than a synthetic retargeting bone!
        if (actor.teethTopBoneIdx >= 0 && actor.teethBotBoneIdx >= 0) {
            float pTop[3] = {}, pBot[3] = {};
            if (guardedWorldPos(skelObj, actor.teethTopBoneIdx, pTop) &&
                guardedWorldPos(skelObj, actor.teethBotBoneIdx, pBot)) {
                for (int k = 0; k < 3; ++k) mPos[k] = 0.56f * pTop[k] + 0.44f * pBot[k];
                if (gotEyePose) {
                    const float entS = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
                    // +9mm forward to vermilion lip portal + 6mm upward (since FB_Teeth_Main_Top sits at lower gum/incisor
                    // tip ~6mm below the closed lip line in GTA VI's rig, keeping the shaft centered between upper & lower lips!)
                    for (int k = 0; k < 3; ++k) mPos[k] += eFwd[k] * (0.009f * entS) + eUp[k] * (0.006f * entS);
                    std::memcpy(hFwd, eFwd, 12);
                    std::memcpy(lUp,  eUp,  12);
                    gotFwd   = true;
                    gotLipUp = true;
                }
                gotM = true;
            }
        }
        if (!gotM && actor.lipUpperBoneIdx >= 0 && actor.lipLowerBoneIdx >= 0) {
            float pUp[3] = {}, pLo[3] = {};
            if (guardedWorldPos(skelObj, actor.lipUpperBoneIdx, pUp) &&
                guardedWorldPos(skelObj, actor.lipLowerBoneIdx, pLo)) {
                // Aim at the true center of the open lip aperture (52% LipUpper + 48% LipLower)
                for (int k = 0; k < 3; ++k) mPos[k] = 0.52f * pUp[k] + 0.48f * pLo[k];
                if (gotEyePose) {
                    std::memcpy(hFwd, eFwd, 12);
                    std::memcpy(lUp,  eUp,  12);
                    gotFwd   = true;
                    gotLipUp = true;
                } else {
                    float lipUp[3] = {pUp[0] - pLo[0], pUp[1] - pLo[1], pUp[2] - pLo[2]};
                    if (math::vlen(lipUp) > 0.005f && math::vnorm(lipUp)) {
                        std::memcpy(lUp, lipUp, 12);
                        gotLipUp = true;
                    }
                    float pHd[3] = {};
                    if (actor.headBoneIdx >= 0 && guardedWorldPos(skelObj, actor.headBoneIdx, pHd)) {
                        float fwd[3] = {mPos[0] - pHd[0], mPos[1] - pHd[1], mPos[2] - pHd[2]};
                        if (gotLipUp) {
                            const float proj = math::vdot(fwd, lUp);
                            fwd[0] -= lUp[0] * proj;
                            fwd[1] -= lUp[1] * proj;
                            fwd[2] -= lUp[2] * proj;
                        }
                        if (math::vnorm(fwd)) {
                            std::memcpy(hFwd, fwd, 12);
                            gotFwd = true;
                        }
                    }
                }
                gotM = true;
            }
        } else if (!gotM && actor.headBoneIdx >= 0) {
            gotM = guardedWorldPos(skelObj, actor.headBoneIdx, mPos);
            if (gotM && gotEyePose) {
                std::memcpy(hFwd, eFwd, 12);
                std::memcpy(lUp,  eUp,  12);
                gotFwd   = true;
                gotLipUp = true;
            }
        }

        auto computeFingerRing = [&](int16_t thumbIdx, int16_t indexIdx, int16_t midIdx, int16_t handIdx, float outP[3]) -> bool {
            float pTh[3] = {}, pIn[3] = {}, pMd[3] = {};
            const bool gTh = (thumbIdx >= 0) && guardedWorldPos(skelObj, thumbIdx, pTh);
            const bool gIn = (indexIdx >= 0) && guardedWorldPos(skelObj, indexIdx, pIn);
            const bool gMd = (midIdx   >= 0) && guardedWorldPos(skelObj, midIdx,   pMd);
            if (gTh && gIn && gMd) {
                // Exact geometric center of the curled gripping finger ring (never the wrist!)
                for (int k = 0; k < 3; ++k) outP[k] = 0.40f * pTh[k] + 0.30f * pIn[k] + 0.30f * pMd[k];
                return true;
            }
            if (gTh && gIn) {
                for (int k = 0; k < 3; ++k) outP[k] = 0.50f * pTh[k] + 0.50f * pIn[k];
                return true;
            }
            if (gMd) {
                std::memcpy(outP, pMd, 12);
                return true;
            }
            return (handIdx >= 0) && guardedWorldPos(skelObj, handIdx, outP);
        };
        gotLP = computeFingerRing(actor.lThumbBoneIdx, actor.lIndexBoneIdx, actor.lMidFingerBoneIdx, actor.lHandBoneIdx, lpPos);
        gotRP = computeFingerRing(actor.rThumbBoneIdx, actor.rIndexBoneIdx, actor.rMidFingerBoneIdx, actor.rHandBoneIdx, rpPos);

        // Measure lowest world-space skin Z across key body bones for Auto Ground-Floor Lift (morph-scaled radii!)
        float minZ = 1e9f;
        bool  gotMinZ = false;
        for (int fi = 0; fi < actor.floorBoneCount && fi < ActorPoseSlot::kMaxFloorBones; ++fi) {
            float bp[3] = {};
            if (guardedWorldPos(skelObj, actor.floorBoneIdx[fi], bp)) {
                float rScale = 1.0f;
                if (hasLiveMorph) {
                    // Matches addFloorBone order at bind time: 0..3 foot/toe, 4..5 calf, 6..7 thigh, 8 pelvis, 9..10 spine, 11 head, 12..13 hand, 14..15 forearm
                    if (fi == 4)      rScale = liveMorph.calfRadSc[0];
                    else if (fi == 5) rScale = liveMorph.calfRadSc[1];
                    else if (fi == 6) rScale = liveMorph.thighRadSc[0];
                    else if (fi == 7) rScale = liveMorph.thighRadSc[1];
                    else if (fi == 8) rScale = std::max(liveMorph.gluteRadSc[1], liveMorph.waistRadSc[1]);
                    else if (fi == 9) rScale = liveMorph.waistRadSc[1];
                    else if (fi == 10) rScale = std::max(liveMorph.chestRadSc[1], std::max(liveMorph.breastRadSc[0][1], liveMorph.breastRadSc[1][1]));
                    else if (fi == 14) rScale = liveMorph.fArmRadSc[0];
                    else if (fi == 15) rScale = liveMorph.fArmRadSc[1];
                }
                const float skinZ = bp[2] - actor.floorBoneRad[fi] * std::clamp(rScale, 0.65f, 2.20f);
                if (skinZ < minZ) {
                    minZ    = skinZ;
                    gotMinZ = true;
                }
            }
        }

        // Hip frame for a partner's penetration aim
        float hipP[3] = {}, hipQ[4] = {}, hipSpan = 0.0f;
        bool  gotHips = false;
        {
            float lh[3] = {}, rh[3] = {}, qp[4] = {};
            if (actor.aimHipBoneIdx[0] >= 0 && actor.aimHipBoneIdx[1] >= 0 && actor.pelvisBoneIdx >= 0 &&
                guardedWorldPos(skelObj, actor.aimHipBoneIdx[0], lh) &&
                guardedWorldPos(skelObj, actor.aimHipBoneIdx[1], rh) &&
                guardedWorldRot(skelObj, actor.pelvisBoneIdx, qp)) {
                float d[3];
                for (int k = 0; k < 3; ++k) {
                    hipP[k] = 0.5f * (lh[k] + rh[k]);
                    d[k]    = rh[k] - lh[k];
                }
                math::qmul(qp, actor.aimPelvBindToChar, hipQ);
                qmath::normalize(hipQ);
                hipSpan = math::vlen(d);
                gotHips = true;
            }
        }

        // Eye-gaze frame already computed above before lip aperture block.
        float nPos[3] = {};
        const bool gotNeck = (actor.neck1BoneIdx >= 0) && guardedWorldPos(skelObj, actor.neck1BoneIdx, nPos);
        float tFwd[3] = {0.0f, 1.0f, 0.0f}, tUp[3] = {0.0f, 0.0f, 1.0f};
        bool  gotTorso = false;
        if (actor.torsoBoneIdx >= 0) {
            float qT[4] = {}, torsoCharQ[4] = {};
            if (guardedWorldRot(skelObj, actor.torsoBoneIdx, qT)) {
                math::qmul(qT, actor.torsoBindToChar, torsoCharQ);
                qmath::normalize(torsoCharQ);
                const float axFwd[3] = {0.0f, 1.0f, 0.0f};
                const float axUp[3]  = {0.0f, 0.0f, 1.0f};
                math::qrot(torsoCharQ, axFwd, tFwd);
                math::qrot(torsoCharQ, axUp,  tUp);
                if (math::vnorm(tFwd) && math::vnorm(tUp)) gotTorso = true;
            }
        }

        float bMid[3] = {};
        float bRadXOut = 0.058f, bGapOut = 0.080f;
        bool  gotBreasts = false;
        if (!actor.penis.isMale && actor.lBreastMidBoneIdx >= 0 && actor.rBreastMidBoneIdx >= 0) {
            float lb[3] = {}, rb[3] = {};
            if (guardedWorldPos(skelObj, actor.lBreastMidBoneIdx, lb) &&
                guardedWorldPos(skelObj, actor.rBreastMidBoneIdx, rb)) {
                for (int k = 0; k < 3; ++k) bMid[k] = 0.5f * (lb[k] + rb[k]);
                const float dg[3] = {lb[0] - rb[0], lb[1] - rb[1], lb[2] - rb[2]};
                bGapOut  = std::clamp(math::vlen(dg), 0.02f, 0.30f);
                bRadXOut = 0.058f * ((actor.entityScale > 0.25f) ? actor.entityScale : 1.0f) *
                           (hasLiveMorph ? 0.5f * (liveMorph.breastRadSc[0][0] + liveMorph.breastRadSc[1][0]) : 1.0f);
                gotBreasts = true;
            }
        }
        const float entS = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
        const float liveBellyYOut = kPenBellyMaxY * entS * (hasLiveMorph ? liveMorph.waistRadSc[1] : 1.0f) +
                                    (hasLiveMorph ? liveMorph.waistDeltaC[1] : 0.0f);
        const float gluteScYOut   = hasLiveMorph ? liveMorph.gluteRadSc[1] : 1.0f;

        // V7.3 Zero-Feedback-Loop Open-Loop World Grip Descriptors:
        // Transform hip-local pre-shaft-IK Chebyshev fist cavities via live (hipP, hipQ) -> exact GTA world space!
        penisgrip::HandGripDescriptor worldGrip[2]{};
        if (gotHips) {
            for (int side = 0; side < 2; ++side) {
                if (openLoopGrip[side].valid) {
                    penisgrip::hipLocalToWorldGrip(openLoopGrip[side], hipP, hipQ, worldGrip[side]);
                }
            }
            if (worldGrip[0].valid) { std::memcpy(lpPos, worldGrip[0].cavPos, 12); gotLP = true; }
            if (worldGrip[1].valid) { std::memcpy(rpPos, worldGrip[1].cavPos, 12); gotRP = true; }
        }

        if (gotM || gotEyePose || gotNeck || gotTorso || gotLP || gotRP || gotMinZ || gotHips || gotBreasts ||
            worldGrip[0].valid || worldGrip[1].valid) {
            ActorContactCache& cc = g_actorContactCache[actorIdx];
            const uint32_t s = cc.seq.load(std::memory_order_relaxed);
            cc.seq.store((s + 1u) | 1u, std::memory_order_release);
            cc.skelObj     = skelObj;
            cc.updatedSec  = nowSec;
            cc.hasMouth    = gotM       ? 1 : 0;
            cc.hasFaceFwd  = gotFwd     ? 1 : 0;
            cc.hasLipUp    = gotLipUp   ? 1 : 0;
            cc.hasEyePose  = gotEyePose ? 1 : 0;
            cc.hasNeck     = gotNeck    ? 1 : 0;
            cc.hasTorso    = gotTorso   ? 1 : 0;
            cc.hasLPalm    = gotLP      ? 1 : 0;
            cc.hasRPalm    = gotRP      ? 1 : 0;
            cc.hasMinBodyZ = gotMinZ    ? 1 : 0;
            cc.hasHips     = gotHips    ? 1 : 0;
            cc.hasBreasts  = gotBreasts ? 1 : 0;
            if (gotM)       std::memcpy(cc.mouthPos, mPos, 12);
            if (gotM)       std::memcpy(cc.headFwdW, hFwd, 12);
            if (gotLipUp)   std::memcpy(cc.lipUpW,   lUp,  12);
            if (gotEyePose) {
                std::memcpy(cc.eyePos,  ePos, 12);
                std::memcpy(cc.eyeFwdW, eFwd, 12);
                std::memcpy(cc.eyeUpW,  eUp,  12);
            }
            if (gotNeck)    std::memcpy(cc.neckPos,  nPos, 12);
            if (gotTorso) {
                std::memcpy(cc.torsoFwdW, tFwd, 12);
                std::memcpy(cc.torsoUpW,  tUp,  12);
            }
            if (gotLP)      std::memcpy(cc.lPalmPos, lpPos, 12);
            if (gotRP)      std::memcpy(cc.rPalmPos, rpPos, 12);
            if (gotMinZ)    cc.minBodyZ = minZ;
            if (gotHips) {
                std::memcpy(cc.hipMidPos, hipP, 12);
                std::memcpy(cc.hipQ, hipQ, 16);
                cc.hipSpan = hipSpan;
            }
            if (gotBreasts) {
                std::memcpy(cc.breastMidPos, bMid, 12);
                cc.breastRadX = bRadXOut;
                cc.breastGap  = bGapOut;
            }
            cc.liveBellyWallY  = liveBellyYOut;
            cc.gluteRadScY     = gluteScYOut;
            cc.gripPublishGen  = effectiveSceneGen(state);
            cc.openLoopGrip[0] = worldGrip[0];
            cc.openLoopGrip[1] = worldGrip[1];
            cc.seq.store((s + 2u) & ~1u, std::memory_order_release);
        }
    }

    // 4a-ter. Publish 80+ FPS 3D bone-locked zone transforms (all 20 anatomical zones) & live lip-bone mouth aperture for OCum/OSweat D3D12 (0-frame lag!)
    if (actorIdx >= 0 && actorIdx < kMaxActors && g_ocumZoneCacheActive.load(std::memory_order_acquire)) {
        const LiveHipFrame liveHip = computeLiveHipFrame(actor, skelObj);
        uint32_t vMask = 0;
        float zPos[kOcumZoneCount][3] = {}, zFwd[kOcumZoneCount][3] = {}, zRight[kOcumZoneCount][3] = {}, zUp[kOcumZoneCount][3] = {};
        float faceFwdDist = 0.074f;
        float mOpen = 0.0f, mU = 0.0f, mV = -0.34f, mHW = 0.0f, mHH = 0.0f;
        float mWorldPos[3] = {}, mOpenRadM = 0.0f;

        for (int z = 0; z < kOcumZoneCount; ++z) {
            if (!computeOcumZonePose(actor, skelObj, z, liveHip, zPos[z], zFwd[z], zRight[z], zUp[z])) continue;
            vMask |= (1u << z);

            if (z == 0) {
                mOpen = std::clamp(std::max(actor.facial.jawOpen, actor.facial.oralJawExtra), 0.0f, 1.0f);
                constexpr float kFaceHalfSize = 0.088f;
                float lipGap = 0.0f;
                if (actor.teethTopBoneIdx >= 0 && actor.teethBotBoneIdx >= 0) {
                    float pUp[3] = {}, pLo[3] = {};
                    if (guardedWorldPos(skelObj, actor.teethTopBoneIdx, pUp) &&
                        guardedWorldPos(skelObj, actor.teethBotBoneIdx, pLo)) {
                        mWorldPos[0] = 0.5f * (pUp[0] + pLo[0]) + zFwd[0][0] * 0.008f;
                        mWorldPos[1] = 0.5f * (pUp[1] + pLo[1]) + zFwd[0][1] * 0.008f;
                        mWorldPos[2] = 0.5f * (pUp[2] + pLo[2]) + zFwd[0][2] * 0.008f;
                        const float lmx = mWorldPos[0] - zPos[0][0];
                        const float lmy = mWorldPos[1] - zPos[0][1];
                        const float lmz = mWorldPos[2] - zPos[0][2];
                        const float rawFwd = lmx * zFwd[0][0] + lmy * zFwd[0][1] + lmz * zFwd[0][2];
                        if (rawFwd > 0.045f && rawFwd < 0.115f) {
                            faceFwdDist = rawFwd - 0.004f;
                        }
                        const float faceCx = zPos[0][0] + zFwd[0][0] * faceFwdDist + zUp[0][0] * 0.014f;
                        const float faceCy = zPos[0][1] + zFwd[0][1] * faceFwdDist + zUp[0][1] * 0.014f;
                        const float faceCz = zPos[0][2] + zFwd[0][2] * faceFwdDist + zUp[0][2] * 0.014f;
                        const float dx = pUp[0] - pLo[0], dy = pUp[1] - pLo[1], dz = pUp[2] - pLo[2];
                        lipGap = std::sqrt(dx * dx + dy * dy + dz * dz) + 0.016f;
                        mOpen = std::max(mOpen, std::clamp((lipGap - 0.018f) / 0.036f, 0.0f, 1.0f));
                        const float mx = mWorldPos[0] - faceCx;
                        const float my = mWorldPos[1] - faceCy;
                        const float mz = mWorldPos[2] - faceCz;
                        mU = std::clamp((mx * zRight[0][0] + my * zRight[0][1] + mz * zRight[0][2]) / kFaceHalfSize, -0.45f, 0.45f);
                        mV = std::clamp((mx * zUp[0][0]    + my * zUp[0][1]    + mz * zUp[0][2])    / kFaceHalfSize, -0.75f, 0.20f);
                    }
                } else if (actor.lipUpperBoneIdx >= 0 && actor.lipLowerBoneIdx >= 0) {
                    float pUp[3] = {}, pLo[3] = {};
                    if (guardedWorldPos(skelObj, actor.lipUpperBoneIdx, pUp) &&
                        guardedWorldPos(skelObj, actor.lipLowerBoneIdx, pLo)) {
                        // Measure EXACT real skin forward plane from SKEL_Head to live lip bones (zero floating!)
                        mWorldPos[0] = 0.5f * (pUp[0] + pLo[0]);
                        mWorldPos[1] = 0.5f * (pUp[1] + pLo[1]);
                        mWorldPos[2] = 0.5f * (pUp[2] + pLo[2]);
                        const float lmx = mWorldPos[0] - zPos[0][0];
                        const float lmy = mWorldPos[1] - zPos[0][1];
                        const float lmz = mWorldPos[2] - zPos[0][2];
                        const float rawFwd = lmx * zFwd[0][0] + lmy * zFwd[0][1] + lmz * zFwd[0][2];
                        if (rawFwd > 0.045f && rawFwd < 0.115f) {
                            faceFwdDist = rawFwd - 0.004f; // flush to cheek/lip skin plane
                        }
                        const float faceCx = zPos[0][0] + zFwd[0][0] * faceFwdDist + zUp[0][0] * 0.014f;
                        const float faceCy = zPos[0][1] + zFwd[0][1] * faceFwdDist + zUp[0][1] * 0.014f;
                        const float faceCz = zPos[0][2] + zFwd[0][2] * faceFwdDist + zUp[0][2] * 0.014f;
                        const float dx = pUp[0] - pLo[0], dy = pUp[1] - pLo[1], dz = pUp[2] - pLo[2];
                        lipGap = std::sqrt(dx * dx + dy * dy + dz * dz);
                        mOpen = std::max(mOpen, std::clamp((lipGap - 0.018f) / 0.036f, 0.0f, 1.0f));
                        const float mx = mWorldPos[0] - faceCx;
                        const float my = mWorldPos[1] - faceCy;
                        const float mz = mWorldPos[2] - faceCz;
                        mU = std::clamp((mx * zRight[0][0] + my * zRight[0][1] + mz * zRight[0][2]) / kFaceHalfSize, -0.45f, 0.45f);
                        mV = std::clamp((mx * zUp[0][0]    + my * zUp[0][1]    + mz * zUp[0][2])    / kFaceHalfSize, -0.75f, 0.20f);
                    }
                }
                if (mOpen > 0.10f) {
                    mHW = std::clamp((0.025f + 0.010f * mOpen) / kFaceHalfSize, 0.18f, 0.42f);
                    mHH = std::clamp(std::max(lipGap * 0.56f, 0.010f + 0.026f * mOpen) / kFaceHalfSize, 0.12f, 0.42f);
                    mOpenRadM = std::clamp(std::max(lipGap * 0.44f, 0.012f + 0.016f * mOpen), 0.012f, 0.030f);
                    if (mWorldPos[0] == 0.0f && mWorldPos[1] == 0.0f && mWorldPos[2] == 0.0f) {
                        mWorldPos[0] = zPos[0][0] + zFwd[0][0] * faceFwdDist + zUp[0][0] * (-0.018f);
                        mWorldPos[1] = zPos[0][1] + zFwd[0][1] * faceFwdDist + zUp[0][1] * (-0.018f);
                        mWorldPos[2] = zPos[0][2] + zFwd[0][2] * faceFwdDist + zUp[0][2] * (-0.018f);
                    }
                }
            }
        }

        if (vMask != 0) {
            const uint32_t nextW     = g_ocumZoneWriteIdx[actorIdx].load(std::memory_order_relaxed) + 1u;
            const uint32_t writeSlot = nextW & static_cast<uint32_t>(kOcumZoneRingSize - 1);
            int32_t tagBufSlot = -1;
            const uintptr_t idxAddr = g_ocumUpdateBufIdxAddr.load(std::memory_order_relaxed);
            if (idxAddr != 0u) {
                const int32_t updIdx = *reinterpret_cast<const volatile int32_t*>(idxAddr);
                if (updIdx >= 0 && updIdx < 4) {
                    tagBufSlot = updIdx & 1;
                }
            }
            OcumZonePoseSnapshot& zs = g_ocumZoneCache[actorIdx][writeSlot];
            const uint32_t s = zs.seq.load(std::memory_order_relaxed);
            zs.seq.store((s + 1u) | 1u, std::memory_order_release);
            zs.updatedSec  = nowSec;
            zs.bufSlot     = tagBufSlot;
            zs.validMask   = vMask;
            std::memcpy(zs.pos,   zPos,   sizeof(zPos));
            std::memcpy(zs.fwd,   zFwd,   sizeof(zFwd));
            std::memcpy(zs.right, zRight, sizeof(zRight));
            std::memcpy(zs.up,    zUp,    sizeof(zUp));
            zs.faceFwdDist    = faceFwdDist;
            zs.mouthOpen01    = mOpen;
            zs.mouthLocalU    = mU;
            zs.mouthLocalV    = mV;
            zs.mouthHalfW     = mHW;
            zs.mouthHalfH     = mHH;
            std::memcpy(zs.mouthWorldPos, mWorldPos, 12);
            zs.mouthOpenRadM  = mOpenRadM;
            zs.seq.store((s + 2u) & ~1u, std::memory_order_release);
            g_ocumZoneWriteIdx[actorIdx].store(nextW, std::memory_order_release);
        }
    }

    // 4b. Mode-Aware 3D Penis Physics & Aim (V7.3 ZERO FEEDBACK LOOP):
    //     - Oral / Handjob / None: Unified 13-DOF Cosserat Elastic 6-Bone Solver (penis_grip_physics.h)
    //       driven by open-loop pre-shaft-IK Chebyshev hand cavities + mouth + hard chin-floor barrier!
    //     - Boobjob:      Surface-Tangent Cleavage-Trough solver (unchanged!)
    //     - Vaginal/Anal: Penetration opening aim (calcPenetrationAim, unchanged!)
    //     - Other:        Pure sosBend (disabled)
    if (actorIdx >= 0 && actorIdx < kMaxActors && actor.penis.hasPenis && fc.lowerUndressed) {
        OralAimState& aim = g_oralAim[actorIdx];
        const uint32_t curPubGen = effectiveSceneGen(state);
        if (aim.skelObj != skelObj) {
            aim.skelObj           = skelObj;
            aim.pitchDeltaDeg     = 0.0f;
            aim.yawRad            = 0.0f;
            aim.lenBoost          = 1.0f;
            aim.lastSec           = nowSec;
            aim.oralPartner       = -1;
            aim.gripMask          = 0;
            aim.partnerDist       = 1.0f;
            aim.partnerIdx        = -1;
            aim.isPenetrating     = false;
            aim.hardWallClamped   = false;
            aim.useDirectElastic  = false;
            aim.gripLock01        = 0.0f;
            aim.elasticPublishGen = curPubGen;
            aim.elasticState.reset();
        } else if (aim.elasticPublishGen != curPubGen) {
            aim.elasticPublishGen = curPubGen;
            aim.oralPartner       = -1;
            aim.gripMask          = 0;
            aim.elasticState.reset();
        }
        const float dt = static_cast<float>(std::clamp(nowSec - aim.lastSec, 0.0, 0.05));
        if (dt >= 0.002f) {
            aim.lastSec = nowSec;
            constexpr float kAimTauFollow  = 0.028f;
            float aimTau = kAimTauFollow;

            bool  oralHardChin  = false;
            bool  penHardBelly  = false;
            bool  usedElastic   = false;

            float tgtPitchDelta = 0.0f;
            float tgtYawRad     = 0.0f;
            float tgtLenBoost   = 1.0f;
            float penDistOut    = 1.0f;
            int8_t penPartOut   = -1;
            bool  penEngOut     = false;

            const PenisTargetMode mode = fc.penisTargetMode;
            const int16_t parIdx = (actor.penis.parentBoneIdx >= 0) ? actor.penis.parentBoneIdx : actor.pelvisBoneIdx;
            const int16_t tipIdx = (actor.penis.boneIdx[5] >= 0) ? actor.penis.boneIdx[5]
                                 : (actor.penis.boneIdx[4] >= 0) ? actor.penis.boneIdx[4]
                                 : actor.penis.boneIdx[3];

            const bool penetration = (mode == PenisTargetMode::Vaginal || mode == PenisTargetMode::Anal);
            if (penetration) {
                aim.useDirectElastic = false;
                aim.gripLock01       = 0.0f;
                aim.gripMask         = 0;
                aim.oralPartner      = -1;
                aim.elasticState.reset();
                calcPenetrationAim(state, actorIdx, actor, skelObj, parIdx, nowSec,
                                   tgtPitchDelta, tgtYawRad, &penDistOut, &penEngOut, &penHardBelly, &tgtLenBoost,
                                   aim.pitchDeltaDeg, aim.yawRad);
                if (penEngOut) penPartOut = fc.penisTargetIdx;
            } else if (mode == PenisTargetMode::Boobjob && actor.penis.sosBend > -10 &&
                       state && actor.penis.boneIdx[0] >= 0 && parIdx >= 0) {
                aim.useDirectElastic = false;
                aim.gripLock01       = 0.0f;
                aim.oralPartner      = -1;
                aim.gripMask         = 0;
                aim.elasticState.reset();
                float pBase[3] = {}, qParW[4] = {};
                if (guardedWorldPos(skelObj, actor.penis.boneIdx[0], pBase) &&
                    guardedWorldRot(skelObj, parIdx, qParW)) {
                    float qParInv[4];
                    math::qconj(qParW, qParInv);
                    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
                    const float basePitchDeg = std::clamp(static_cast<float>(actor.penis.sosBend), -9.0f, 9.0f) * 8.0f + 5.0f;
                    const float chordSlope = (actor.penis.chordSlope > 0.1f) ? actor.penis.chordSlope : 1.0f;
                    const int nAct = std::min(state->actorCount, kMaxActors);

                    auto dirToAim = [&](const float v[3], float& outDP, float& outYaw) -> bool {
                        float vd[3] = {v[0], v[1], v[2]};
                        if (!math::vnorm(vd)) return false;
                        float vp[3];
                        math::qrot(qParInv, vd, vp);
                        float dP = (std::atan2(vp[1], vp[0]) * kRadToDeg - 90.0f - actor.penis.chordOffsetDeg) / chordSlope
                                   - basePitchDeg;
                        if (dP < -180.0f) dP += 360.0f;
                        outDP  = dP;
                        outYaw = -std::asin(std::clamp(vp[2], -0.58f, 0.58f));
                        return std::isfinite(dP + outYaw);
                    };

                    float shaftL0 = 0.0f;
                    {
                        float pTipS[3] = {};
                        if (tipIdx >= 0 && guardedWorldPos(skelObj, tipIdx, pTipS)) {
                            const float dv[3] = {pTipS[0] - pBase[0], pTipS[1] - pBase[1], pTipS[2] - pBase[2]};
                            const float curLen = math::vlen(dv);
                            if (std::isfinite(curLen) && curLen > 0.05f) shaftL0 = curLen / std::max(aim.lenBoost, 0.50f);
                        }
                    }

                    // Surface-Tangent Cleavage-Trough Boobjob Solver (preserved bit-exact!)
                    aimTau = kAimTauFollow;
                    const float mS = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
                    const float uPenisGirthB = effectivePenisGirthScale(actorIdx);
                    const float mGirthR = ((actorIdx >= 0 && actorIdx < kMaxActors && g_extPenisScale[actorIdx].captured && g_extPenisScale[actorIdx].skelObj == skelObj)
                                              ? std::sqrt(std::max(0.25f, g_extPenisScale[actorIdx].girth[1] * g_extPenisScale[actorIdx].girth[2]))
                                              : 1.0f) * uPenisGirthB;
                    const float rShaftMax = 0.022f * mS * mGirthR;
                    const float effLen    = std::max(0.10f, shaftL0 > 0.05f ? shaftL0 : (actor.penis.shaftLen * mS));

                    int   bestB = -1;
                    float bestD = 0.44f;
                    float bestV[3] = {};
                    float bestSqueeze = 0.0f;
                    for (int pi = 0; pi < nAct; ++pi) {
                        if (pi == actorIdx) continue;
                        const ActorPoseSlot& p = state->actors[pi];
                        if (!p.active || p.skelObj < 0x10000 || p.penis.isMale) continue;
                        const ActorContactCache& cc = g_actorContactCache[pi];
                        float bPos[3] = {}, tFwd[3] = {0.0f, 1.0f, 0.0f}, tUp[3] = {0.0f, 0.0f, 1.0f};
                        float pBRadX = 0.058f, pBGap = 0.080f;
                        bool  gotB = false, gotT = false;
                        for (int att = 0; att < 2 && !gotB; ++att) {
                            const uint32_t s0 = cc.seq.load(std::memory_order_acquire);
                            if ((s0 & 1u) != 0u) continue;
                            if (cc.skelObj != p.skelObj || !cc.hasBreasts) break;
                            std::memcpy(bPos, cc.breastMidPos, 12);
                            pBRadX = cc.breastRadX;
                            pBGap  = cc.breastGap;
                            gotT   = (cc.hasTorso != 0);
                            if (gotT) {
                                std::memcpy(tFwd, cc.torsoFwdW, 12);
                                std::memcpy(tUp,  cc.torsoUpW,  12);
                            }
                            const double ts = cc.updatedSec;
                            std::atomic_thread_fence(std::memory_order_acquire);
                            if (cc.seq.load(std::memory_order_acquire) == s0 && (nowSec - ts) <= 0.25) gotB = true;
                        }
                        if (!gotB) continue;
                        const float pS = (p.entityScale > 0.25f) ? p.entityScale : 1.0f;
                        float pTrough0[3] = {bPos[0], bPos[1], bPos[2]};
                        float dirAim[3]   = {bPos[0] - pBase[0], bPos[1] - pBase[1], bPos[2] - pBase[2]};
                        const float rawD  = math::vlen(dirAim);
                        if (gotT && math::vnorm(tFwd) && math::vnorm(tUp)) {
                            const float fwdOff = 0.015f * pS + rShaftMax;
                            for (int c = 0; c < 3; ++c) pTrough0[c] = bPos[c] + fwdOff * tFwd[c];
                            const float rel[3] = {pBase[0] - pTrough0[0], pBase[1] - pTrough0[1], pBase[2] - pTrough0[2]};
                            const float zN     = math::vdot(rel, tFwd);
                            const float sgnUp  = (math::vdot(rel, tUp) <= 0.0f) ? 1.0f : -1.0f;
                            const float tAlong = std::max(0.06f * pS, effLen * 0.55f);
                            const float pTgt[3] = {
                                pTrough0[0] + sgnUp * tAlong * tUp[0],
                                pTrough0[1] + sgnUp * tAlong * tUp[1],
                                pTrough0[2] + sgnUp * tAlong * tUp[2],
                            };
                            float u[3] = {pTgt[0] - pBase[0], pTgt[1] - pBase[1], pTgt[2] - pBase[2]};
                            if (math::vnorm(u)) {
                                const float minDot = -std::max(0.0f, zN) / std::max(effLen, 0.08f);
                                const float uDot   = math::vdot(u, tFwd);
                                if (uDot < minDot) {
                                    float uTang[3] = {u[0] - uDot * tFwd[0], u[1] - uDot * tFwd[1], u[2] - uDot * tFwd[2]};
                                    if (!math::vnorm(uTang)) {
                                        for (int c = 0; c < 3; ++c) uTang[c] = sgnUp * tUp[c];
                                        math::vnorm(uTang);
                                    }
                                    const float clampedDot = std::clamp(minDot, -0.50f, 0.96f);
                                    const float kT = std::sqrt(std::max(0.0f, 1.0f - clampedDot * clampedDot));
                                    for (int c = 0; c < 3; ++c) u[c] = clampedDot * tFwd[c] + kT * uTang[c];
                                    math::vnorm(u);
                                }
                                for (int c = 0; c < 3; ++c) dirAim[c] = u[c] * std::max(rawD, 0.12f);
                            }
                        }
                        if (std::isfinite(rawD) && rawD >= 0.025f && rawD < bestD) {
                            bestD = rawD; bestB = pi;
                            std::memcpy(bestV, dirAim, 12);
                            const float needClose = std::max(0.0f, (pBGap - 2.0f * (pBRadX * 0.72f + rShaftMax)));
                            const float sqProx    = 1.0f - math::smoothstep(0.16f, 0.28f, rawD);
                            bestSqueeze = std::clamp(sqProx * std::clamp(0.45f + needClose * 8.0f, 0.35f, 1.0f), 0.0f, 1.0f);
                        }
                    }
                    if (bestB >= 0) {
                        float dP = 0.0f, yaw = 0.0f;
                        if (dirToAim(bestV, dP, yaw)) {
                            const float w = 1.0f - math::smoothstep(0.28f, 0.44f, bestD);
                            tgtPitchDelta = std::clamp(dP, -78.0f, 88.0f) * w;
                            tgtYawRad     = std::clamp(yaw, -0.42f, 0.42f) * w;
                            penDistOut    = bestD;
                            penPartOut    = static_cast<int8_t>(bestB);
                            penEngOut     = (bestD < 0.28f);
                            penHardBelly  = (bestD < 0.26f);
                            const float prevSq = g_actorBoobjobSqueeze[bestB].load(std::memory_order_relaxed);
                            const float alphaSq = (dt > 1e-4f && dt < 0.25f) ? (1.0f - std::exp(-dt / 0.16f)) : 1.0f;
                            const float smSq = (dt > 1e-4f && dt < 0.25f) ? (prevSq + alphaSq * (bestSqueeze - prevSq)) : bestSqueeze;
                            g_actorBoobjobSqueeze[bestB].store(smSq, std::memory_order_release);
                        }
                    }
                }
            } else if (mode != PenisTargetMode::Other && actor.penis.sosBend > -10 &&
                       state && actor.penis.boneIdx[0] >= 0 && parIdx >= 0) {
                // V7.3 Unified 13-DOF Cosserat Elastic 6-Bone Penis Solver (Handjob / Oral / None)
                float pBaseLive[3] = {}, qParW[4] = {};
                if (guardedWorldPos(skelObj, actor.penis.boneIdx[0], pBaseLive) &&
                    guardedWorldRot(skelObj, parIdx, qParW)) {
                    const float mS = (actor.entityScale > 0.25f) ? actor.entityScale : 1.0f;
                    // Recover EXACT unshifted rest base position (cancels Step 3b baseShiftPar -> ZERO self-feedback!)
                    const float prevShiftSc[3] = {
                        prevAppliedBaseShift[0] * mS,
                        prevAppliedBaseShift[1] * mS,
                        prevAppliedBaseShift[2] * mS,
                    };
                    float prevShiftW[3];
                    math::qrot(qParW, prevShiftSc, prevShiftW);

                    penisgrip::ElasticPenisInput elIn{};
                    elIn.maleActorIdx   = actorIdx;
                    elIn.mode           = (mode == PenisTargetMode::Oral) ? 1 : ((mode == PenisTargetMode::Handjob) ? 2 : 0);
                    elIn.dt             = dt;
                    elIn.entScale       = mS;
                    elIn.basePitchDeg   = std::clamp(static_cast<float>(actor.penis.sosBend), -9.0f, 9.0f) * 8.0f + 5.0f;
                    const float uPenisLenEl   = effectivePenisLengthScale(actorIdx);
                    const float uPenisGirthEl = effectivePenisGirthScale(actorIdx);
                    float eLenM = 1.0f, eGirth[3] = {1.0f, 1.0f, 1.0f};
                    if (g_extPenisScale[actorIdx].captured && g_extPenisScale[actorIdx].skelObj == skelObj) {
                        eLenM = g_extPenisScale[actorIdx].lenMult;
                        std::memcpy(eGirth, g_extPenisScale[actorIdx].girth, 12);
                    }
                    elIn.erectLenMult  = kErectShaftLenMult * eLenM * uPenisLenEl;
                    elIn.girthScale[0] = kErectGirthScale[0] * eGirth[0];
                    elIn.girthScale[1] = kErectGirthScale[1] * eGirth[1] * uPenisGirthEl;
                    elIn.girthScale[2] = kErectGirthScale[2] * eGirth[2] * uPenisGirthEl;
                    std::memcpy(elIn.defTrans, actor.penis.defTrans, sizeof(elIn.defTrans));
                    elIn.hasScrotumDefT = (actor.penis.scrotumBoneIdx >= 0);
                    std::memcpy(elIn.scrotumDefT, actor.penis.scrotumDefT, 12);
                    for (int c = 0; c < 3; ++c) elIn.pBaseRestW[c] = pBaseLive[c] - prevShiftW[c];
                    std::memcpy(elIn.qParW, qParW, 16);

                    const int nAct = std::min(state->actorCount, kMaxActors);
                    for (int pi = 0; pi < nAct; ++pi) {
                        const ActorPoseSlot& p = state->actors[pi];
                        if (!p.active || p.skelObj < 0x10000) continue;
                        const ActorContactCache& cc = g_actorContactCache[pi];
                        float mPos[3] = {}, hFwd[3] = {}, lUp[3] = {};
                        uint8_t hM = 0, hF = 0, hU = 0;
                        penisgrip::HandGripDescriptor gSnap[2]{};
                        uint32_t gGen = 0;
                        bool gotSnap = false;
                        for (int att = 0; att < 2 && !gotSnap; ++att) {
                            const uint32_t s0 = cc.seq.load(std::memory_order_acquire);
                            if ((s0 & 1u) != 0u) continue;
                            if (cc.skelObj != p.skelObj) break;
                            std::memcpy(mPos, cc.mouthPos, 12);
                            std::memcpy(hFwd, cc.headFwdW, 12);
                            std::memcpy(lUp,  cc.lipUpW,   12);
                            hM = cc.hasMouth; hF = cc.hasFaceFwd; hU = cc.hasLipUp;
                            gSnap[0] = cc.openLoopGrip[0];
                            gSnap[1] = cc.openLoopGrip[1];
                            gGen     = cc.gripPublishGen;
                            const double mSec = cc.updatedSec;
                            std::atomic_thread_fence(std::memory_order_acquire);
                            if (cc.seq.load(std::memory_order_acquire) == s0 && (nowSec - mSec) <= 0.25) gotSnap = true;
                        }
                        if (!gotSnap) continue;

                        // Open-loop hand grip candidates (ignore stale pre-transition descriptors on cold start!)
                        if (gGen == curPubGen) {
                            for (int side = 0; side < 2; ++side) {
                                if (!gSnap[side].valid || elIn.gripCount >= 16) continue;
                                penisgrip::GripCandidateInput& gc = elIn.grips[elIn.gripCount++];
                                gc.actorIdx = static_cast<int16_t>(pi);
                                gc.side     = static_cast<int8_t>(side);
                                gc.isSelf   = (pi == actorIdx);
                                gc.desc     = gSnap[side];
                            }
                        }
                        // Mouth candidates (respect explicit oralTargetIdx in MMF/group scenes!)
                        if (pi != actorIdx && hM && elIn.mouthCount < 8) {
                            const int8_t oTgt = p.facial.oralTargetIdx;
                            if (oTgt < 0 || oTgt == actorIdx) {
                                penisgrip::MouthCandidateInput& mc = elIn.mouths[elIn.mouthCount++];
                                mc.actorIdx   = static_cast<int16_t>(pi);
                                mc.taggedOral = p.facial.isGivingOral;
                                mc.hasFaceFwd = (hF != 0);
                                mc.hasLipUp   = (hU != 0);
                                std::memcpy(mc.mouthPosW, mPos, 12);
                                std::memcpy(mc.headFwdW,  hFwd, 12);
                                std::memcpy(mc.lipUpW,    lUp,  12);
                            }
                        }
                    }

                    const penisgrip::ElasticPenisOutput elOut =
                        penisgrip::solveElasticPenis(aim.elasticState, aim.gripMask, aim.oralPartner, elIn);

                    usedElastic          = true;
                    aim.useDirectElastic = elOut.useDirectElastic;
                    std::memcpy(aim.directBaseShiftPar, elOut.baseShiftPar, sizeof(aim.directBaseShiftPar));
                    std::memcpy(aim.directSegPitchRad,  elOut.segPitchRad,  sizeof(aim.directSegPitchRad));
                    std::memcpy(aim.directSegYawRad,    elOut.segYawRad,    sizeof(aim.directSegYawRad));
                    aim.gripLock01       = elOut.gripLock01;
                    aim.pitchDeltaDeg    = elOut.equivPitchDeltaDeg;
                    aim.yawRad           = elOut.equivYawRad;
                    aim.lenBoost         = elOut.lenBoost;
                    aim.gripMask         = elOut.gripMask;
                    aim.oralPartner      = elOut.oralPartner;
                    penDistOut           = elOut.partnerDist;
                    penPartOut           = elOut.partnerIdx;
                    penEngOut            = elOut.isPenetrating;
                    oralHardChin         = elOut.hardWallClamped;
                    if (elOut.geoOralActor >= 0 && elOut.geoOralActor < kMaxActors) {
                        g_geoOralGiverSec[elOut.geoOralActor].store(nowSec, std::memory_order_release);
                    }
                }
            } else {
                aim.useDirectElastic = false;
                aim.gripLock01       = 0.0f;
                aim.gripMask         = 0;
                aim.oralPartner      = -1;
                aim.elasticState.reset();
            }

            aim.partnerDist     = penDistOut;
            aim.partnerIdx      = penPartOut;
            aim.isPenetrating   = penEngOut;
            aim.hardWallClamped = oralHardChin || penHardBelly;

            if (!usedElastic) {
                const float prevP = aim.pitchDeltaDeg;
                const float prevY = aim.yawRad;
                const float emaAlpha = 1.0f - std::exp(-dt / aimTau);
                aim.pitchDeltaDeg += (tgtPitchDelta - aim.pitchDeltaDeg) * emaAlpha;
                aim.yawRad        += (tgtYawRad     - aim.yawRad)        * emaAlpha;
                aim.lenBoost      += (tgtLenBoost   - aim.lenBoost)      * emaAlpha;
                if (penHardBelly) {
                    aim.pitchDeltaDeg = tgtPitchDelta;
                    aim.yawRad        = tgtYawRad;
                    aim.lenBoost      = tgtLenBoost;
                } else {
                    const float maxStepDeg = 120.0f * dt;
                    const float maxStepRad = 2.0943951f * dt;
                    aim.pitchDeltaDeg = prevP + std::clamp(aim.pitchDeltaDeg - prevP, -maxStepDeg, maxStepDeg);
                    aim.yawRad        = prevY + std::clamp(aim.yawRad - prevY, -maxStepRad, maxStepRad);
                }
            }

            // 4b-sync. Zero-Lag Same-Frame Penis Bone Re-Apply:
            //          Eliminates 1-frame Step 3b <-> Step 4b lag whenever elastic solver moves any segment
            //          > 0.4 deg (0.007 rad) or baseShift > 0.5mm, or hard chin/belly wall fires!
            bool elasticMoved = (aim.useDirectElastic != prevAppliedDirect);
            if (aim.useDirectElastic && !elasticMoved) {
                for (int k = 0; k < 5; ++k) {
                    if (std::fabs(aim.directSegPitchRad[k] - prevAppliedSegP[k]) > 0.007f ||
                        std::fabs(aim.directSegYawRad[k]   - prevAppliedSegY[k]) > 0.007f) {
                        elasticMoved = true;
                        break;
                    }
                }
                if (!elasticMoved) {
                    for (int c = 0; c < 3; ++c) {
                        if (std::fabs(aim.directBaseShiftPar[c] - prevAppliedBaseShift[c]) > 0.0005f) {
                            elasticMoved = true;
                            break;
                        }
                    }
                }
            }
            const bool needReapply = hasPpaOut && ppaOut.erectFactor > 0.002f &&
                (oralHardChin || penHardBelly || elasticMoved ||
                 std::fabs(aim.pitchDeltaDeg - prevAppliedPitch) > 2.5f ||
                 std::fabs(aim.yawRad        - prevAppliedYaw)   > 0.045f ||
                 std::fabs(aim.lenBoost      - prevAppliedLen)   > 0.015f);
            if (needReapply) {
                ppaInSaved.aimPitchDeltaDeg = aim.pitchDeltaDeg;
                ppaInSaved.aimYawRad        = aim.yawRad;
                ppaInSaved.aimLenBoost      = aim.lenBoost;
                ppaInSaved.partnerDist      = aim.partnerDist;
                ppaInSaved.partnerActorIdx  = aim.partnerIdx;
                ppaInSaved.isPenetrating    = aim.isPenetrating;
                ppaInSaved.hardWallClamped  = aim.hardWallClamped;
                ppaInSaved.useDirectElastic = aim.useDirectElastic;
                ppaInSaved.gripLock01       = aim.gripLock01;
                std::memcpy(ppaInSaved.directBaseShiftPar, aim.directBaseShiftPar, sizeof(ppaInSaved.directBaseShiftPar));
                std::memcpy(ppaInSaved.directSegPitchRad,  aim.directSegPitchRad,  sizeof(ppaInSaved.directSegPitchRad));
                std::memcpy(ppaInSaved.directSegYawRad,    aim.directSegYawRad,    sizeof(ppaInSaved.directSegYawRad));
                if (aim.oralPartner >= 0 || aim.gripMask != 0u) ppaInSaved.isEngaged = true;

                ostim::ppa::PpaOutput po2 = ostim::ppa::updateActor(actorIdx, ppaInSaved);
                const float uPenisLen2   = effectivePenisLengthScale(actorIdx);
                const float uPenisGirth2 = effectivePenisGirthScale(actorIdx);
                float eLenM2 = 1.0f, eGirth2[3] = {1.0f, 1.0f, 1.0f};
                if (actorIdx >= 0 && actorIdx < kMaxActors && g_extPenisScale[actorIdx].captured && g_extPenisScale[actorIdx].skelObj == skelObj) {
                    eLenM2 = g_extPenisScale[actorIdx].lenMult;
                    std::memcpy(eGirth2, g_extPenisScale[actorIdx].girth, sizeof(eGirth2));
                }
                for (int k = 1; k < PenisRig::kBoneCount; ++k) po2.segLenMult[k] *= eLenM2 * uPenisLen2;
                po2.girthScale[0] *= eGirth2[0];
                po2.girthScale[1] *= eGirth2[1] * uPenisGirth2;
                po2.girthScale[2] *= eGirth2[2] * uPenisGirth2;
                ppaOut = po2;
                {
                    const uint32_t ss = aim.splineSeq.load(std::memory_order_relaxed);
                    aim.splineSeq.store((ss + 1u) | 1u, std::memory_order_release);
                    std::memcpy(aim.appliedBaseShiftPar, po2.baseShiftPar, sizeof(aim.appliedBaseShiftPar));
                    std::memcpy(aim.appliedSegPitch,     po2.segPitchRad,  sizeof(aim.appliedSegPitch));
                    std::memcpy(aim.appliedSegYaw,       po2.segYawRad,    sizeof(aim.appliedSegYaw));
                    std::memcpy(aim.appliedLenMult,      po2.segLenMult,   sizeof(aim.appliedLenMult));
                    std::memcpy(aim.appliedGirth,        po2.girthScale,   sizeof(aim.appliedGirth));
                    aim.appliedErect = po2.erectFactor;
                    aim.splineSeq.store((ss + 2u) & ~1u, std::memory_order_release);
                }
                const float perpMul = 1.0f - 0.65f * std::clamp(po2.erectFactor, 0.0f, 1.0f);
                for (int k = 0; k < PenisRig::kBoneCount; ++k) {
                    const int16_t sIdx = actor.penis.slotIdx[k];
                    if (sIdx < 0 || sIdx >= n) continue;
                    const float half = po2.segPitchRad[k] * 0.5f;
                    float q[4] = {0.0f, 0.0f, std::sin(half), std::cos(half)};
                    if (std::fabs(po2.segYawRad[k]) > 0.0015f) {
                        const float yHalf = po2.segYawRad[k] * 0.5f;
                        const float qYaw[4] = {0.0f, std::sin(yHalf), 0.0f, std::cos(yHalf)};
                        float qComb[4];
                        math::qmul(q, qYaw, qComb);
                        qmath::normalize(qComb);
                        std::memcpy(q, qComb, 16);
                    }
                    if (po2.erectFactor < 0.998f) {
                        float qBlend[4];
                        qmath::slerp(actor.penis.defRot[k], q, po2.erectFactor, qBlend);
                        std::memcpy(q, qBlend, 16);
                    }
                    float* dst = localSlot(sIdx);
                    dst[0] = q[0]; dst[1] = q[1]; dst[2] = q[2]; dst[3] = q[3];
                    const float tMul = (k >= 1) ? po2.segLenMult[k] : 1.0f;
                    const float pMul = (k >= 1) ? perpMul : 1.0f;
                    dst[4] = actor.penis.defTrans[k][0] * tMul + ((k == 0) ? po2.baseShiftPar[0] : 0.0f);
                    dst[5] = actor.penis.defTrans[k][1] * pMul + ((k == 0) ? po2.baseShiftPar[1] : 0.0f);
                    dst[6] = actor.penis.defTrans[k][2] * pMul + ((k == 0) ? po2.baseShiftPar[2] : 0.0f);
                    if (k == 1) {
                        dst[8] = po2.girthScale[0]; dst[9] = po2.girthScale[1]; dst[10] = po2.girthScale[2];
                    } else {
                        dst[8] = 1.0f; dst[9] = 1.0f; dst[10] = 1.0f;
                    }
                    if (syncFrame && actor.penis.boneIdx[k] >= 0) {
                        guardedWriteFrameBone(frame, map, actor.penis.boneIdx[k], actor.totalBones, 0, q, dst + 4);
                    }
                }
                guardedSkelUpdate(skelObj);
            }
        }
    }

    // 4c. Publish live MH_C_PenisTip world pose & PPA arterial throb telemetry for OCum PTFX alignment
    //     (Runs AFTER Step 4b so jets match the freshly solved 0-lag elastic glans tip!)
    if (actorIdx >= 0 && actorIdx < kMaxActors && actor.penis.hasPenis && hasPpaOut && fc.lowerUndressed) {
        const int16_t tipIdx  = (actor.penis.boneIdx[5] >= 0) ? actor.penis.boneIdx[5]
                              : (actor.penis.boneIdx[4] >= 0) ? actor.penis.boneIdx[4]
                              : actor.penis.boneIdx[3];
        const int16_t prevIdx = (actor.penis.boneIdx[4] >= 0 && actor.penis.boneIdx[4] != tipIdx) ? actor.penis.boneIdx[4]
                              : (actor.penis.boneIdx[3] >= 0 && actor.penis.boneIdx[3] != tipIdx) ? actor.penis.boneIdx[3]
                              : actor.penis.boneIdx[0];
        float tipW[3] = {}, prevW[3] = {};
        if (tipIdx >= 0 && guardedWorldPos(skelObj, tipIdx, tipW)) {
            ostim::ppa::PenisTipTelemetry tel{};
            tel.tipPos[0]     = tipW[0];
            tel.tipPos[1]     = tipW[1];
            tel.tipPos[2]     = tipW[2];
            tel.climaxThrob   = ppaOut.climaxThrob;
            tel.erectFactor   = ppaOut.erectFactor;
            tel.depth01       = ppaOut.depth01;
            tel.partnerIdx    = g_oralAim[actorIdx].partnerIdx;
            tel.isPenetrating = g_oralAim[actorIdx].isPenetrating;
            tel.timestampSec  = nowSec;
            const int16_t baseIdx = (actor.penis.boneIdx[0] >= 0) ? actor.penis.boneIdx[0] : prevIdx;
            float baseW[3] = {};
            if (baseIdx >= 0 && guardedWorldPos(skelObj, baseIdx, baseW) &&
                std::isfinite(baseW[0] + baseW[1] + baseW[2])) {
                tel.basePos[0] = baseW[0];
                tel.basePos[1] = baseW[1];
                tel.basePos[2] = baseW[2];
                tel.hasBasePos = true;
            }
            if (prevIdx >= 0 && guardedWorldPos(skelObj, prevIdx, prevW)) {
                float d[3] = {tipW[0] - prevW[0], tipW[1] - prevW[1], tipW[2] - prevW[2]};
                if (math::vnorm(d)) {
                    tel.tipDir[0] = d[0];
                    tel.tipDir[1] = d[1];
                    tel.tipDir[2] = d[2];
                    tel.tipPos[0] = tipW[0] + d[0] * 0.014f;
                    tel.tipPos[1] = tipW[1] + d[1] * 0.014f;
                    tel.tipPos[2] = tipW[2] + d[2] * 0.014f;
                }
            }
            tel.valid = std::isfinite(tel.tipPos[0] + tel.tipPos[1] + tel.tipPos[2]);
            ostim::ppa::publishPenisTip(actorIdx, tel);
        }
    } else if (actorIdx >= 0 && actorIdx < kMaxActors && actor.penis.hasPenis) {
        ostim::ppa::clearPenisTip(actorIdx);
    }

    // 5. Re-attach Watch_Root (direct child of SKEL_ROOT) to the posed left wrist so watches never float at hip!
    if (actor.watchRootSlot >= 0 && actor.watchRootSlot < n &&
        actor.lWristSlot >= 0 && actor.lWristSlot < n &&
        actor.rootSlot >= 0 && actor.rootSlot < n) {
        const float* wObj = reinterpret_cast<const float*>(buf + static_cast<size_t>(n + 1 + actor.lWristSlot) * 48);
        const float* rObj = reinterpret_cast<const float*>(buf + static_cast<size_t>(n + 1 + actor.rootSlot) * 48);
        if (std::isfinite(wObj[0] + wObj[1] + wObj[2] + wObj[3] + wObj[4] + wObj[5] + wObj[6] +
                          rObj[0] + rObj[1] + rObj[2] + rObj[3] + rObj[4] + rObj[5] + rObj[6])) {
            float qRootInv[4], wLocQ[4], wLocT[3];
            math::qconj(rObj, qRootInv);
            math::qmul(qRootInv, wObj, wLocQ);
            qmath::normalize(wLocQ);
            const float dT[3] = {wObj[4] - rObj[4], wObj[5] - rObj[5], wObj[6] - rObj[6]};
            math::qrot(qRootInv, dT, wLocT);
            if (std::isfinite(wLocQ[0] + wLocQ[1] + wLocQ[2] + wLocQ[3] + wLocT[0] + wLocT[1] + wLocT[2])) {
                float* wt = localSlot(actor.watchRootSlot);
                std::memcpy(wt, wLocQ, 16);
                wt[4] = wLocT[0];
                wt[5] = wLocT[1];
                wt[6] = wLocT[2];
                if (syncFrame && actor.watchRootBoneIdx >= 0) {
                    guardedWriteFrameBone(frame, map, actor.watchRootBoneIdx, actor.totalBones, 0, wLocQ, wLocT);
                }
                guardedSkelUpdate(skelObj);
            }
        }
    }

    // 6. First-Person POV Head Hide: collapse SKEL_Neck1 (and all child neck/head/facial bones)
    //    in-place AFTER eyePos/mouthPos have been published (no translation shift into chest),
    //    paired with strand-hair BBox culling in hair_bald_fix.h.
    if (actor.headSlotIdx >= 0 && actor.headSlotIdx < n &&
        skelObj == g_povHideHeadSkelObj.load(std::memory_order_acquire)) {
        float* ht = localSlot(actor.headSlotIdx);
        ht[8]  = 0.0001f;
        ht[9]  = 0.0001f;
        ht[10] = 0.0001f;
        guardedSkelUpdate(skelObj);
    }
}

inline void poseHookDispatch(uintptr_t skelObj, uintptr_t frame, uintptr_t map) {
    const ActivePoseState* st = g_liveState.load(std::memory_order_acquire);
    if (!st || st->actorCount <= 0 || skelObj < 0x10000) return;

    const uintptr_t buf = *reinterpret_cast<const uintptr_t*>(skelObj);
    const int32_t   n   = *reinterpret_cast<const int32_t*>(skelObj + 0x1D8);
    if (buf < 0x10000 || n <= 0 || n > 2048) return;

    const int count = (st->actorCount <= kMaxActors) ? st->actorCount : kMaxActors;
    for (int i = 0; i < count; ++i) {
        if (st->actors[i].active && st->actors[i].skelObj == skelObj) {
            diag::scan(0, i, buf, n);
            if (!diag::off(diag::kBones)) applyPoseToActor(st, i, st->actors[i], skelObj, buf, n, frame, map);
            diag::scan(1, i, buf, n);
            return;
        }
    }
    // Check if another skeleton (e.g., separate hair/cloth/face skeleton) uses one of our actors' workFrames!
    if (frame > 0x10000) {
        for (int i = 0; i < count; ++i) {
            if (st->actors[i].active && g_frameSync[i].isWorkFrame(frame)) {
                g_otherSkelSameFrame.fetch_add(1, std::memory_order_relaxed);
                return;
            }
        }
    }
}

// Pure-C SEH entry point registered with hooks::pose_hook::setCallback().
// Zero C++ objects with destructors in this function!
inline void poseHookCallback(uintptr_t skelObj, uintptr_t frame, uintptr_t map) {
    if (g_poseFaults.load(std::memory_order_relaxed) >= 4) return;
    __try {
        poseHookDispatch(skelObj, frame, map);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_poseFaults.fetch_add(1, std::memory_order_relaxed);
    }
}

inline void poseJobDispatch(uintptr_t job) {
    if (job < 0x10000) return;
    const ActivePoseState* st = g_liveState.load(std::memory_order_acquire);
    if (!st || st->actorCount <= 0) return;
    const uintptr_t skel  = *reinterpret_cast<const uintptr_t*>(job + 0x30);
    if (skel < 0x10000) return;
    const int count = (st->actorCount <= kMaxActors) ? st->actorCount : kMaxActors;
    for (int i = 0; i < count; ++i) {
        if (st->actors[i].active && st->actors[i].skelObj == skel) {
            g_frameSync[i].skelObj.store(skel, std::memory_order_relaxed);
            g_frameSync[i].noteWorkFrame(*reinterpret_cast<const uintptr_t*>(job + 0x28));
            g_frameSync[i].map.store(*reinterpret_cast<const uintptr_t*>(job + 0x38), std::memory_order_relaxed);
            g_frameSync[i].owner.store(*reinterpret_cast<const uintptr_t*>(job + 0x40), std::memory_order_release);
            return;
        }
    }
}

inline void copyJobDispatch(uintptr_t job) {
    if (job < 0x10000 || diag::off(diag::kBones | diag::kFrame)) return;
    const ActivePoseState* st = g_liveState.load(std::memory_order_acquire);
    if (!st || st->actorCount <= 0) return;
    const uintptr_t owner = *reinterpret_cast<const uintptr_t*>(job + 0x58);
    if (owner < 0x10000) return;

    const uint8_t   plain = *reinterpret_cast<const uint8_t*>(job + 0x40);
    const uintptr_t to    = *reinterpret_cast<const uintptr_t*>(job + 0x28);
    const uintptr_t from  = *reinterpret_cast<const uintptr_t*>(job + 0x30);
    const size_t    lim   = static_cast<size_t>(*reinterpret_cast<const uint32_t*>(job + 0x50));
    if (to < 0x10000 || (to & 15u) != 0 || lim < 16) return;

    const int count = (st->actorCount <= kMaxActors) ? st->actorCount : kMaxActors;
    for (int i = 0; i < count; ++i) {
        if (!st->actors[i].active) continue;
        ActorFrameSync& fs = g_frameSync[i];
        if (fs.owner.load(std::memory_order_acquire) != owner) continue;
        g_copyJobTotal.fetch_add(1, std::memory_order_relaxed);

        auto recordEv = [&](char k) {
            if (i == 1) {
                const int idx = g_authDiag.evCount.fetch_add(1, std::memory_order_relaxed);
                if (idx >= 0 && idx < 16) {
                    g_authDiag.evKind[idx] = k;
                    g_authDiag.evLim[idx]  = static_cast<uint32_t>(lim);
                }
            }
        };

        if (plain == 0) {
            g_copyJobMapped.fetch_add(1, std::memory_order_relaxed);
            recordEv('M');
            // Patch the mapped subset output frame (e.g. M:1584 hair/lashes/cloth frame) using
            // the CopyJob pair table at [job + 0x38]!
            const uintptr_t pairMap = *reinterpret_cast<const uintptr_t*>(job + 0x38);
            const uint32_t s0 = fs.seq.load(std::memory_order_acquire);
            if ((s0 & 1u) == 0 && fs.ovCount > 0 && pairMap > 0x10000) {
                MappedCopyDiag md{};
                const bool wantDiag = (i == 1 && g_authDiag.m1584Captured.load(std::memory_order_relaxed) == 0);
                const int hits = guardedPatchMappedCopyFrame(to, lim, pairMap, fs.ov, fs.ovCount, fs.ovLookup, ActorFrameSync::kLookupWords, wantDiag ? &md : nullptr);
                if (wantDiag) {
                    int expM = 0;
                    if (g_authDiag.m1584Captured.compare_exchange_strong(expM, 1, std::memory_order_acq_rel)) {
                        g_authDiag.m1584FromWf = fs.isWorkFrame(from) ? 1 : 0;
                        g_authDiag.m1584ToWf   = fs.isWorkFrame(to) ? 1 : 0;
                        g_authDiag.m1584       = md;
                        g_authDiag.m1584Captured.store(2, std::memory_order_release);
                    }
                }
                if (hits > 0) {
                    g_copyJobMappedHits.fetch_add(static_cast<uint32_t>(hits), std::memory_order_relaxed);
                }
            }
            return;
        }

        const uintptr_t map = fs.map.load(std::memory_order_relaxed);
        if (map < 0x10000) return;

        // Classify copy role identically to Kerosene bodyshape.cpp (lines 1224-1248):
        //   role 3: to in workFrames (OR from == known storedState -> immediately register new scratch workFrame!)
        //           -> input copy from storedState (record storedState, skip!)
        //   role 2: to == storedState -> saving pose state (also register new `from` workFrame; MUST PATCH!)
        //   role 1: output copy (from in workFrames) -> hair, lashes & cloth (MUST PATCH!)
        const uintptr_t knownStored = fs.storedState.load(std::memory_order_acquire);
        if (fs.isWorkFrame(to) || (knownStored > 0x10000 && from == knownStored)) {
            fs.noteWorkFrame(to);
            fs.storedState.store(from, std::memory_order_release);
            g_copyJobSkippedIn.fetch_add(1, std::memory_order_relaxed);
            recordEv('I');
            return;
        }
        const bool isStored = (knownStored > 0x10000 && to == knownStored);
        if (isStored && from > 0x10000) {
            fs.noteWorkFrame(from);
        }
        if (!fs.isWorkFrame(from)) {
            recordEv('X');
            return;
        }

        // Wait briefly for any concurrent applyPoseToActor() seqlock write (~2 us) instead of
        // silently dropping a hair/cloth frame (which causes intermittent 1-frame twitches!).
        for (int attempt = 0; attempt < 2; ++attempt) {
            uint32_t s0 = fs.seq.load(std::memory_order_acquire);
            for (int spin = 0; (s0 & 1u) != 0u && spin < 64; ++spin) {
                YieldProcessor();
                s0 = fs.seq.load(std::memory_order_acquire);
            }
            if ((s0 & 1u) != 0u || fs.boneCount <= 0) return;

            const int total = fs.totalBones;
            const int bc    = fs.boneCount;
            if (fs.rootBoneIdx >= 0) {
                guardedWriteFrameBone(to, map, fs.rootBoneIdx, total, lim, fs.rootQ, fs.rootT);
            }
            if (fs.spineRootBoneIdx >= 0) {
                guardedWriteFrameBone(to, map, fs.spineRootBoneIdx, total, lim, fs.spineRootQ, fs.spineRootT);
            }
            if (fs.pelvisBoneIdx >= 0) {
                guardedWriteFrameBone(to, map, fs.pelvisBoneIdx, total, lim, nullptr, fs.pelvisT);
            }
            bool torn = false;
            for (int b = 0; b < bc && b < kMaxMappedBones; ++b) {
                if (fs.seq.load(std::memory_order_acquire) != s0) {
                    torn = true;
                    break;
                }
                guardedWriteFrameBone(to, map, fs.boneIdx[b], total, lim, fs.boneQ[b], nullptr);
            }
            if (!torn && fs.seq.load(std::memory_order_acquire) == s0) {
                g_copyJobSynced.fetch_add(1, std::memory_order_relaxed);
                recordEv(isStored ? 'S' : 'O');
                return;
            }
        }
        return;
    }
}

inline void poseJobCallback(uintptr_t job) {
    if (g_jobFaults.load(std::memory_order_relaxed) >= 4) return;
    __try {
        poseJobDispatch(job);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_jobFaults.fetch_add(1, std::memory_order_relaxed);
    }
}

inline void copyJobCallback(uintptr_t job) {
    if (g_jobFaults.load(std::memory_order_relaxed) >= 4) return;
    __try {
        copyJobDispatch(job);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_jobFaults.fetch_add(1, std::memory_order_relaxed);
    }
}

inline bool g_hairColHookOk  = false;
inline bool g_exprHookOk     = false;

inline bool ensurePoseHookInstalled(bool* outChained = nullptr,
                                    bool* outHairColOk = nullptr,
                                    hooks::expr_hook::ExprCallback exprCb = nullptr,
                                    bool* outExprOk = nullptr,
                                    bool* outExprChained = nullptr) {
    if (!isReady()) return false;
    bool hairOk = false;
    bool exprOk = false;
    if (!hooks::installAllHooksBatch(
            g_base,
            &poseHookCallback,
            &poseJobCallback,
            &copyJobCallback,
            &hair::onAfterHairCollect,
            outChained,
            &hairOk,
            exprCb,
            &exprOk,
            outExprChained)) {
        return false;
    }
    g_hairColHookOk = hairOk;
    g_exprHookOk    = exprOk;
    if (outHairColOk) *outHairColOk = g_hairColHookOk;
    if (outExprOk)    *outExprOk    = g_exprHookOk;
    return true;
}

inline void shutdown(bool processTerminating) {
    // STEP 1: Detach ALL 5 game worker hooks FIRST & drain inFlight == 0 so zero worker
    // threads can enter DLL code while we tear down state.
    hooks::expr_hook::detach(g_base, !processTerminating);
    hooks::job_hook::detachSlot(hooks::job_hook::g_hairCollectJob, g_base, !processTerminating);
    hooks::job_hook::detachSlot(hooks::job_hook::g_copyJob, g_base, !processTerminating);
    hooks::job_hook::detachSlot(hooks::job_hook::g_poseJob, g_base, !processTerminating);
    hooks::pose_hook::detach(g_base, !processTerminating);
#ifndef OSTIM_PENGVIN
    {
        const uintptr_t tramp = g_skelUpdateDirect.exchange(0, std::memory_order_acq_rel);
        if (tramp && !processTerminating) {
            VirtualFree(reinterpret_cast<void*>(tramp), 0, MEM_RELEASE);
        }
    }
#endif

    // STEP 2: Clear hair targets, frame-sync, and triple-buffer ring with ZERO allocations
    // (never call clearAllActors() / new ActivePoseState() inside DllMain!).
    hair::clearTargets();
    clearFrameSyncAll();
    g_liveState.store(nullptr, std::memory_order_release);
    if (!processTerminating) {
        for (int i = 0; i < 3; ++i) {
            delete g_ring[i];
            g_ring[i] = nullptr;
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            g_ring[i] = nullptr;
        }
    }
    g_nextRing = 0;

    // STEP 3: Restore original body sizes ONLY if each CPed still matches our appliedScale.
    if (!processTerminating) {
        restoreAllOrigBodySizesOnUnload();
    } else {
        clearAllOrigBodySizeForReload();
    }
}

// ============================================================================
//  SkeletonManager — Script-Thread Multi-Actor Controller Over Triple Buffer
// ============================================================================
class SkeletonManager {
public:
    void setTransitionBlendSec(float sec) {
        transitionBlendSec_ = std::clamp(sec, 0.0f, 1.5f);
    }

    bool setActorAnim(int actorSlot,
                      Ped ped,
                      const std::shared_ptr<const OAnimClip>& clip,
                      float phaseSec,
                      float speed,
                      bool looping,
                      bool crossfade,
                      const contacts::Track* contactTrack = nullptr) {
        if (!isReady() || !ped.valid() || !clip || !clip->valid()) return false;
        if (actorSlot < 0 || actorSlot >= kMaxActors) return false;

        // Find existing entry for this ped (if roles swapped, move cleanly)
        int idx = findByPed(ped);
        if (idx < 0) {
            idx = actorSlot;
            if (slots_[idx].occupied && !(slots_[idx].ped == ped)) {
                idx = findFreeSlot();
                if (idx < 0) return false;
            }
        }

        ManagedActor& ma = slots_[idx];
        SkelView curSv{};
        if (!openSkeleton(ped, curSv)) return false;

        const bool needBind = !ma.occupied || !(ma.ped == ped) ||
                              ma.pose.skelObj != curSv.obj || ma.pose.posedSlots != curSv.n ||
                              ma.pose.totalBones != static_cast<int>(curSv.totalBones) ||
                              !ma.pose.active;

        const double nowSec = math::qpcSeconds();
        std::shared_ptr<const OAnimClip> prevClip;
        float prevTime    = 0.0f;
        float prevSpeed   = 1.0f;
        bool  prevLooping = true;
        const bool samePed             = ma.occupied && (ma.ped == ped);
        FacialControlState savedFacial = ma.pose.facial;
        const float savedEntityScale   = samePed ? ma.pose.entityScale : 1.0f;
        const float savedActorScale    = samePed ? ma.pose.actorScale  : 1.0f;
        const float savedSceneScale    = samePed ? ma.pose.sceneScale  : 0.96f;
        const float savedAlignScale    = samePed ? ma.pose.alignScale  : 1.0f;
        const float savedSceneOffX     = samePed ? ma.pose.sceneLocalOff[0] : 0.0f;
        const float savedSceneOffY     = samePed ? ma.pose.sceneLocalOff[1] : 0.0f;
        const float savedSceneOffZ     = samePed ? ma.pose.sceneLocalOff[2] : 0.0f;
        const float savedSceneYawRad   = samePed ? ma.pose.sceneLocalYawRad : 0.0f;
        float       savedTiltQ[4]      = {0.0f, 0.0f, 0.0f, 1.0f};
        const bool  savedHasTilt       = samePed && ma.pose.hasTilt;
        if (savedHasTilt) std::memcpy(savedTiltQ, ma.pose.tiltQ, 16);
        const int   savedSosBend       = samePed ? ma.pose.penis.sosBend : 0;
        const bool  savedIsMale        = samePed ? ma.pose.penis.isMale : false;
        const contacts::Track* const oldTrack     = samePed ? ma.pose.contactTrack : nullptr;
        const int8_t                 oldSceneSlot = samePed ? ma.pose.sceneSlot : int8_t{-1};

        if (!needBind && crossfade && transitionBlendSec_ > 1e-4f && ma.clip) {
            prevClip    = ma.clip;
            prevTime    = evalActorClipTime(ma.pose, nowSec);
            prevSpeed   = ma.pose.speed;
            prevLooping = ma.pose.looping;
        }

        if (needBind) {
            CalibratedBasis basis{};
            const ActorPoseSlot* prevSlot = samePed ? &ma.pose : nullptr;
            if (!bindActorSkeleton(ped, scratchPose_, &basis, prevSlot)) {
                return false;
            }
            ma.pose = scratchPose_;
            if (samePed) {
                ma.pose.facial           = savedFacial;
                ma.pose.entityScale      = savedEntityScale;
                ma.pose.actorScale       = savedActorScale;
                ma.pose.sceneScale       = savedSceneScale;
                ma.pose.alignScale       = savedAlignScale;
                ma.pose.sceneLocalOff[0] = savedSceneOffX;
                ma.pose.sceneLocalOff[1] = savedSceneOffY;
                ma.pose.sceneLocalOff[2] = savedSceneOffZ;
                ma.pose.sceneLocalYawRad = savedSceneYawRad;
                ma.pose.hasTilt          = savedHasTilt;
                std::memcpy(ma.pose.tiltQ, savedTiltQ, 16);
                ma.pose.penis.sosBend    = savedSosBend;
                ma.pose.penis.isMale     = savedIsMale;
            }
        }

        ma.occupied            = true;
        ma.ped                 = ped;
        ma.clip                = clip;
        ma.prevClip            = (crossfade && prevClip) ? prevClip : nullptr;
        ma.pose.active         = true;
        ma.pose.clip           = ma.clip.get();
        ma.pose.prevClip       = ma.prevClip ? ma.prevClip.get() : nullptr;
        ma.pose.anchorQpcSec   = nowSec;
        ma.pose.anchorClipTime  = std::max(0.0f, phaseSec);
        ma.pose.prevClipTime    = prevTime;
        ma.pose.prevSpeed       = prevSpeed;
        ma.pose.prevLooping     = prevLooping;
        ma.pose.fadeStartQpcSec = nowSec;
        ma.pose.fadeDurationSec = ma.prevClip ? transitionBlendSec_ : 0.0f;
        ma.pose.speed          = std::max(0.05f, speed);
        ma.pose.looping        = looping;
        ma.pose.playing        = true;
        // A track baked from another version of this clip would fire at the wrong times: drop it
        const bool trackOk = contactTrack && actorSlot < contactTrack->actorCount &&
                             std::fabs(contactTrack->actors[actorSlot].durationSec - clip->duration()) < 0.02f;
        ma.pose.contactTrack     = trackOk ? contactTrack : nullptr;
        ma.pose.sceneSlot        = trackOk ? static_cast<int8_t>(actorSlot) : int8_t{-1};
        ma.pose.prevContactTrack = ma.prevClip ? oldTrack : nullptr;
        ma.pose.prevSceneSlot    = ma.prevClip ? oldSceneSlot : int8_t{-1};
        // Keep per-actor alignment offsets at 0 because OStimThread positions entities directly
        ma.pose.offsetX          = 0.0f;
        ma.pose.offsetY          = 0.0f;
        ma.pose.heightOffset     = 0.0f;
        ma.pose.useEntityRootPos = true;

        // Anchor CPed at the clip's STATIC mean target pelvis (scaled & hip-pivot compensated) so
        // SET_ENTITY_COORDS is called ONCE per scene while SKEL_ROOT smoothly animates sub-frame deltas!
        recomputeEntityRootMean(ma);

        publishAll();
        return true;
    }

    // Returns the actor's static clip-mean target pelvis in char space (already scaled & hip-pivot
    // compensated) and world-scaled SKEL_ROOT bind translation (rootBindT * entityScale).
    bool queryAndSyncActorRoot(Ped ped, float outTargetChar[3], float outRootBindT[3]) {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active || !slots_[idx].pose.clip) {
            return false;
        }
        const ManagedActor& ma = slots_[idx];
        const float S = (ma.pose.entityScale > 0.25f) ? ma.pose.entityScale : 1.0f;
        outTargetChar[0] = ma.pose.entityRootChar[0];
        outTargetChar[1] = ma.pose.entityRootChar[1];
        outTargetChar[2] = ma.pose.entityRootChar[2];
        outRootBindT[0]  = ma.pose.rootBindT[0] * S;
        outRootBindT[1]  = ma.pose.rootBindT[1] * S;
        outRootBindT[2]  = ma.pose.rootBindT[2] * S;
        return true;
    }

    void setActorScaleParams(Ped ped, float entityScale, float actorScale, float sceneScale, float alignScale) {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied) return;
        ManagedActor& ma = slots_[idx];
        const float eS  = std::clamp(entityScale, 0.80f, 1.25f);
        const float aS  = std::clamp(actorScale,  0.80f, 1.25f);
        const float sS  = std::clamp(sceneScale,  0.75f, 1.15f);
        const float alS = std::clamp(alignScale,  0.70f, 1.30f);
        if (std::fabs(ma.pose.entityScale - eS)  < 1e-4f &&
            std::fabs(ma.pose.actorScale  - aS)  < 1e-4f &&
            std::fabs(ma.pose.sceneScale  - sS)  < 1e-4f &&
            std::fabs(ma.pose.alignScale  - alS) < 1e-4f) {
            return;
        }
        ma.pose.entityScale = eS;
        ma.pose.actorScale  = aS;
        ma.pose.sceneScale  = sS;
        ma.pose.alignScale  = alS;
        recomputeEntityRootMean(ma);
        publishAll();
    }

    bool getActorBindMetrics(Ped ped, float& outBindHeadH, float& outBindMouthH, float& outBindHipToSole) const {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active) return false;
        const ActorPoseSlot& p = slots_[idx].pose;
        outBindHeadH     = p.bindHeadHeight;
        outBindMouthH    = p.bindMouthHeight;
        outBindHipToSole = p.hipToSole;
        return true;
    }

    bool getActorSlotWorldPos(Ped ped, int slot, Vector3& outPos) const {
        if (!isReady() || slot < 0) return false;
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active) return false;
        const ActorPoseSlot& p = slots_[idx].pose;
        if (p.skelObj < 0x10000) return false;
        int boneIdx = -1;
        for (int b = 0; b < p.boneCount; ++b) {
            const MappedBoneEntry& e = p.bones[b];
            if (static_cast<int>(e.oanimSlotA) == slot && static_cast<int>(e.oanimSlotB) == slot) {
                boneIdx = e.boneIdx;
                break;
            }
        }
        if (boneIdx < 0) return false;
        float pos[3] = {};
        if (!guardedWorldPos(p.skelObj, boneIdx, pos)) return false;
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return false;
        outPos = {pos[0], pos[1], pos[2]};
        return true;
    }

    bool getActorBoneWorldPos(Ped ped, int oanimSlot, Vector3& outPos) const {
        if (!isReady()) return false;
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active) return false;
        const ActorPoseSlot& p = slots_[idx].pose;
        if (p.skelObj < 0x10000) return false;
        int targetBoneIdx = -1;
        for (int b = 0; b < p.boneCount; ++b) {
            const MappedBoneEntry& e = p.bones[b];
            if (e.oanimSlotA == oanimSlot && e.oanimSlotB == oanimSlot) {
                targetBoneIdx = e.boneIdx;
                break;
            }
        }
        if (targetBoneIdx < 0) return false;
        float pos[3] = {};
        if (!guardedWorldPos(p.skelObj, targetBoneIdx, pos)) return false;
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return false;
        outPos = {pos[0], pos[1], pos[2]};
        return true;
    }

    bool getActorHeadWorldPos(Ped ped, Vector3& outPos) const {
        return getActorBoneWorldPos(ped, SLOT_HEAD, outPos);
    }

    int findActorSlotByPed(Ped ped) const {
        return findByPed(ped);
    }

    // Full 3D bone-locked world transform (position + true 3D right/fwd/up basis via shared computeOcumZonePose)
    // for all 20 anatomical OCum / OSweat zones plus live lip-bone mouth aperture measurement for Face zone (zoneIdx == 0).
    bool getActorZoneWorldTransform(Ped ped, int zoneIdx,
                                    Vector3& outPos, Vector3& outFwd, Vector3& outRight, Vector3& outUp,
                                    float& outFaceFwdDist,
                                    float& outMouthOpen01, float& outMouthLocalU, float& outMouthLocalV,
                                    float& outMouthHalfW, float& outMouthHalfH,
                                    Vector3* outMouthWorldPos = nullptr, float* outMouthOpenRadM = nullptr) const {
        outFaceFwdDist = 0.074f;
        outMouthOpen01 = 0.0f;
        outMouthLocalU = 0.0f;
        outMouthLocalV = -0.34f;
        outMouthHalfW  = 0.0f;
        outMouthHalfH  = 0.0f;
        if (outMouthWorldPos) *outMouthWorldPos = Vector3{};
        if (outMouthOpenRadM) *outMouthOpenRadM = 0.0f;

        if (!isReady() || zoneIdx < 0 || zoneIdx >= kOcumZoneCount) return false;
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active) return false;
        const ActorPoseSlot& p = slots_[idx].pose;
        if (p.skelObj < 0x10000) return false;

        const bool needHip = (zoneIdx == 4 || zoneIdx == 10 || zoneIdx == 11 ||
                              zoneIdx == 12 || zoneIdx == 13 || zoneIdx == 14 || zoneIdx == 15);
        const LiveHipFrame hip = needHip ? computeLiveHipFrame(p, p.skelObj) : LiveHipFrame{};
        float zp[3] = {}, zf[3] = {}, zr[3] = {}, zu[3] = {};
        if (!computeOcumZonePose(p, p.skelObj, zoneIdx, hip, zp, zf, zr, zu)) return false;

        outPos   = {zp[0], zp[1], zp[2]};
        outFwd   = {zf[0], zf[1], zf[2]};
        outRight = {zr[0], zr[1], zr[2]};
        outUp    = {zu[0], zu[1], zu[2]};

        // For Face zone, measure exact lip-surface forward plane + live lip aperture
        if (zoneIdx == 0) {
            float open01 = std::clamp(std::max(p.facial.jawOpen, p.facial.oralJawExtra), 0.0f, 1.0f);
            constexpr float kFaceHalfSize = 0.088f;

            float mU = 0.0f;
            float mV = -0.34f;
            float lipGap = 0.0f;
            Vector3 mWp{};
            bool hasLipWp = false;
            if (p.lipUpperBoneIdx >= 0 && p.lipLowerBoneIdx >= 0) {
                float pUp[3] = {}, pLo[3] = {};
                if (guardedWorldPos(p.skelObj, p.lipUpperBoneIdx, pUp) &&
                    guardedWorldPos(p.skelObj, p.lipLowerBoneIdx, pLo)) {
                    mWp = {0.5f * (pUp[0] + pLo[0]), 0.5f * (pUp[1] + pLo[1]), 0.5f * (pUp[2] + pLo[2])};
                    hasLipWp = true;
                    const float lmx = mWp.x - outPos.x;
                    const float lmy = mWp.y - outPos.y;
                    const float lmz = mWp.z - outPos.z;
                    const float rawFwd = lmx * outFwd.x + lmy * outFwd.y + lmz * outFwd.z;
                    if (rawFwd > 0.045f && rawFwd < 0.115f) {
                        outFaceFwdDist = rawFwd - 0.004f;
                    }
                    const float faceCx = outPos.x + outFwd.x * outFaceFwdDist + outUp.x * 0.014f;
                    const float faceCy = outPos.y + outFwd.y * outFaceFwdDist + outUp.y * 0.014f;
                    const float faceCz = outPos.z + outFwd.z * outFaceFwdDist + outUp.z * 0.014f;
                    const float dx = pUp[0] - pLo[0];
                    const float dy = pUp[1] - pLo[1];
                    const float dz = pUp[2] - pLo[2];
                    lipGap = std::sqrt(dx * dx + dy * dy + dz * dz);
                    const float geomOpen = std::clamp((lipGap - 0.018f) / 0.036f, 0.0f, 1.0f);
                    open01 = std::max(open01, geomOpen);

                    const float mx = mWp.x - faceCx;
                    const float my = mWp.y - faceCy;
                    const float mz = mWp.z - faceCz;
                    const float offR = mx * outRight.x + my * outRight.y + mz * outRight.z;
                    const float offU = mx * outUp.x    + my * outUp.y    + mz * outUp.z;
                    mU = std::clamp(offR / kFaceHalfSize, -0.45f, 0.45f);
                    mV = std::clamp(offU / kFaceHalfSize, -0.75f, 0.20f);
                }
            }
            outMouthOpen01 = open01;
            outMouthLocalU = mU;
            outMouthLocalV = mV;
            if (open01 > 0.10f) {
                const float hw = (0.025f + 0.010f * open01) / kFaceHalfSize;
                const float hh = std::max(lipGap * 0.56f, 0.010f + 0.026f * open01) / kFaceHalfSize;
                outMouthHalfW  = std::clamp(hw, 0.18f, 0.42f);
                outMouthHalfH  = std::clamp(hh, 0.12f, 0.42f);
                if (outMouthOpenRadM) {
                    *outMouthOpenRadM = std::clamp(std::max(lipGap * 0.44f, 0.012f + 0.016f * open01), 0.012f, 0.030f);
                }
                if (outMouthWorldPos) {
                    if (hasLipWp) {
                        *outMouthWorldPos = mWp;
                    } else {
                        *outMouthWorldPos = {
                            outPos.x + outFwd.x * outFaceFwdDist + outUp.x * (-0.018f),
                            outPos.y + outFwd.y * outFaceFwdDist + outUp.y * (-0.018f),
                            outPos.z + outFwd.z * outFaceFwdDist + outUp.z * (-0.018f)
                        };
                    }
                }
            }
        }
        return true;
    }

    void setActorScale(Ped ped, float scale) {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied) return;
        const float clamped = std::clamp(scale, 0.5f, 1.5f);
        if (std::fabs(slots_[idx].pose.alignScale - clamped) < 1e-4f) return;
        slots_[idx].pose.alignScale = clamped;
        recomputeEntityRootMean(slots_[idx]);
        publishAll();
    }

    void setActorSceneTransform(Ped ped, float offX, float offY, float offZ, float yawRad) {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied) return;
        ActorPoseSlot& p = slots_[idx].pose;
        if (!std::isfinite(offX) || !std::isfinite(offY) || !std::isfinite(offZ) || !std::isfinite(yawRad)) {
            return;
        }
        if (std::fabs(p.sceneLocalOff[0] - offX)   < 1e-4f &&
            std::fabs(p.sceneLocalOff[1] - offY)   < 1e-4f &&
            std::fabs(p.sceneLocalOff[2] - offZ)   < 1e-4f &&
            std::fabs(p.sceneLocalYawRad - yawRad) < 1e-4f) {
            return;
        }
        p.sceneLocalOff[0] = offX;
        p.sceneLocalOff[1] = offY;
        p.sceneLocalOff[2] = offZ;
        p.sceneLocalYawRad = yawRad;
        publishAll();
    }

    // One-shot per-scene/stage core clearance offset (Fix #3B): computes clip-mean excess penetration
    // along partner anterior chest normal and returns per-ped offsets in actor character space.
    void computeCoreClearanceOffsets(const Ped* peds, int count, float outOff[kMaxActors][3]) {
        for (int i = 0; i < kMaxActors; ++i) { outOff[i][0] = outOff[i][1] = outOff[i][2] = 0.0f; }
        if (!peds || count < 2) return;
        const int nReq = std::min(count, kMaxActors);

        auto tmp = std::make_unique<ActivePoseState>();
        int outIdx = 0;
        int mapReq[kMaxActors];
        Ped outPed[kMaxActors]{}, outTarget[kMaxActors]{}, outOralTarget[kMaxActors]{};
        for (int i = 0; i < kMaxActors && outIdx < kMaxActors; ++i) {
            const ManagedActor& ma = slots_[i];
            if (!ma.occupied || !ma.pose.active || !ma.clip) continue;
            tmp->actors[outIdx] = ma.pose;
            tmp->keepAlive[outIdx * 2] = ma.clip;
            outPed[outIdx]        = ma.ped;
            outTarget[outIdx]     = ma.penisTargetPed;
            outOralTarget[outIdx] = ma.oralTargetPed;
            mapReq[outIdx] = -1;
            for (int r = 0; r < nReq; ++r) {
                if (peds[r] == ma.ped) { mapReq[outIdx] = r; break; }
            }
            ++outIdx;
        }
        for (int i = 0; i < outIdx; ++i) {
            int8_t& ti = tmp->actors[i].facial.penisTargetIdx;
            ti = -1;
            for (int j = 0; j < outIdx && outTarget[i].valid(); ++j) {
                if (j != i && outPed[j] == outTarget[i]) ti = static_cast<int8_t>(j);
            }
            int8_t& oi = tmp->actors[i].facial.oralTargetIdx;
            oi = -1;
            for (int j = 0; j < outIdx && outOralTarget[i].valid(); ++j) {
                if (j != i && outPed[j] == outOralTarget[i]) oi = static_cast<int8_t>(j);
            }
        }
        tmp->actorCount = outIdx;
        float rawOff[kMaxActors][3] = {};
        computeClipCoreClearanceOffsets(*tmp, rawOff);
        for (int i = 0; i < outIdx; ++i) {
            if (mapReq[i] >= 0 && mapReq[i] < nReq) {
                std::memcpy(outOff[mapReq[i]], rawOff[i], 12);
            }
        }
    }

    // User tilt: fwd leans the upper body towards +Y, side towards +X (character space), both about the hips.
    void setActorTilt(Ped ped, float fwdRad, float sideRad) {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied) return;
        if (!std::isfinite(fwdRad) || !std::isfinite(sideRad)) return;
        ActorPoseSlot& p = slots_[idx].pose;
        // One rotation about a horizontal axis: up x lean direction, so both sliders combine without twisting.
        const float ang  = std::min(std::sqrt(fwdRad * fwdRad + sideRad * sideRad), 2.3561945f);
        const bool  tilt = ang > 1e-5f;
        float q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        if (tilt) {
            const float len = std::sqrt(fwdRad * fwdRad + sideRad * sideRad);
            const float s   = std::sin(0.5f * ang);
            q[0] = -fwdRad / len * s;
            q[1] =  sideRad / len * s;
            q[3] = std::cos(0.5f * ang);
        }
        if (p.hasTilt == tilt && std::memcmp(p.tiltQ, q, 16) == 0) return;
        std::memcpy(p.tiltQ, q, 16);
        p.hasTilt = tilt;
        recomputeEntityRootMean(slots_[idx]);
        publishAll();
    }

    void setActorSosBend(Ped ped, int sosBend) {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied) return;
        const int clamped = std::clamp(sosBend, -10, 9);
        if (slots_[idx].pose.penis.sosBend == clamped) return;
        slots_[idx].pose.penis.sosBend = clamped;
        publishAll();
    }

    // Rebinds any active actor whose crSkeleton pointer or bone/slot count changed (e.g. after undress/anatomy equip).
    // Uses member scratchPose_ so fiber stack stays < 1 KB (eliminating 17.1 KB ActorPoseSlot stack copies).
    void syncActorSkeletons() {
        if (!isReady()) return;
        bool changed = false;
        for (int i = 0; i < kMaxActors; ++i) {
            ManagedActor& ma = slots_[i];
            if (!ma.occupied || !ma.ped.valid() || !ma.clip) continue;
            SkelView curSv{};
            if (!openSkeleton(ma.ped, curSv)) continue;
            if (curSv.obj != ma.pose.skelObj ||
                curSv.n != ma.pose.posedSlots ||
                static_cast<int>(curSv.totalBones) != ma.pose.totalBones) {
                // Save only scalar playback/transform/facial state (~100 B) before rebinding into scratchPose_
                const double             anchorQpcSec     = ma.pose.anchorQpcSec;
                const float              anchorClipTime   = ma.pose.anchorClipTime;
                const float              prevClipTime     = ma.pose.prevClipTime;
                const double             fadeStartQpcSec  = ma.pose.fadeStartQpcSec;
                const float              fadeDurationSec  = ma.pose.fadeDurationSec;
                const float              speed            = ma.pose.speed;
                const bool               looping          = ma.pose.looping;
                const bool               playing          = ma.pose.playing;
                const FacialControlState facial           = ma.pose.facial;
                const float              offsetX          = ma.pose.offsetX;
                const float              offsetY          = ma.pose.offsetY;
                const float              heightOffset     = ma.pose.heightOffset;
                const float              entityScale      = ma.pose.entityScale;
                const float              actorScale       = ma.pose.actorScale;
                const float              sceneScale       = ma.pose.sceneScale;
                const float              alignScale       = ma.pose.alignScale;
                const float              sceneOff0        = ma.pose.sceneLocalOff[0];
                const float              sceneOff1        = ma.pose.sceneLocalOff[1];
                const float              sceneOff2        = ma.pose.sceneLocalOff[2];
                const float              sceneYaw         = ma.pose.sceneLocalYawRad;
                const bool               hasTilt          = ma.pose.hasTilt;
                float                    tiltQ[4];
                std::memcpy(tiltQ, ma.pose.tiltQ, 16);
                const bool               useEntityRootPos = ma.pose.useEntityRootPos;
                const int                sosBend          = ma.pose.penis.sosBend;
                const bool               isMale           = ma.pose.penis.isMale;
                const contacts::Track*   track            = ma.pose.contactTrack;
                const contacts::Track*   prevTrack        = ma.pose.prevContactTrack;
                const int8_t             sceneSlot        = ma.pose.sceneSlot;
                const int8_t             prevSceneSlot    = ma.pose.prevSceneSlot;

                if (!bindActorSkeleton(ma.ped, scratchPose_, nullptr, &ma.pose)) continue;
                scratchPose_.clip             = ma.clip.get();
                scratchPose_.prevClip         = ma.prevClip ? ma.prevClip.get() : nullptr;
                scratchPose_.anchorQpcSec     = anchorQpcSec;
                scratchPose_.anchorClipTime   = anchorClipTime;
                scratchPose_.prevClipTime     = prevClipTime;
                scratchPose_.fadeStartQpcSec  = fadeStartQpcSec;
                scratchPose_.fadeDurationSec  = fadeDurationSec;
                scratchPose_.speed            = speed;
                scratchPose_.looping          = looping;
                scratchPose_.playing          = playing;
                scratchPose_.facial           = facial;
                scratchPose_.offsetX          = offsetX;
                scratchPose_.offsetY          = offsetY;
                scratchPose_.heightOffset     = heightOffset;
                scratchPose_.entityScale      = entityScale;
                scratchPose_.actorScale       = actorScale;
                scratchPose_.sceneScale       = sceneScale;
                scratchPose_.alignScale       = alignScale;
                scratchPose_.sceneLocalOff[0] = sceneOff0;
                scratchPose_.sceneLocalOff[1] = sceneOff1;
                scratchPose_.sceneLocalOff[2] = sceneOff2;
                scratchPose_.sceneLocalYawRad = sceneYaw;
                scratchPose_.hasTilt          = hasTilt;
                std::memcpy(scratchPose_.tiltQ, tiltQ, 16);
                scratchPose_.useEntityRootPos = useEntityRootPos;
                scratchPose_.penis.sosBend    = sosBend;
                scratchPose_.penis.isMale     = isMale;
                scratchPose_.contactTrack     = track;
                scratchPose_.prevContactTrack = prevTrack;
                scratchPose_.sceneSlot        = sceneSlot;
                scratchPose_.prevSceneSlot    = prevSceneSlot;
                ma.pose = scratchPose_;
                recomputeEntityRootMean(ma);
                changed = true;
            }
        }
        if (changed) {
            publishAll();
        }
    }

    // Receiver for PenisTargetMode::Vaginal/Anal; published by the setActorFacial call that follows
    void setActorPenisTarget(Ped ped, Ped target) {
        const int idx = findByPed(ped);
        if (idx >= 0 && slots_[idx].penisTargetPed != target) {
            slots_[idx].penisTargetPed = target;
            slots_[idx].targetsDirty   = true;
        }
    }

    // Receiver for oral giver (MMF/multi-actor accuracy); published by the setActorFacial call that follows
    void setActorOralTarget(Ped ped, Ped target) {
        const int idx = findByPed(ped);
        if (idx >= 0 && slots_[idx].oralTargetPed != target) {
            slots_[idx].oralTargetPed = target;
            slots_[idx].targetsDirty  = true;
        }
    }

    void setActorFacial(Ped ped,
                        float jawOpen,
                        float eyePitch,
                        float eyeYaw,
                        float blink,
                        float brow = 0.0f,
                        float tongueOut = 0.0f,
                        bool moodDrivesJaw = false,
                        float oralJawExtra = 0.0f,
                        bool isGivingOral = false,
                        bool isReceivingOral = false,
                        PenisTargetMode penisTargetMode = PenisTargetMode::None,
                        bool isKissing = false,
                        float excitement01 = 0.0f,
                        float stamina01 = 1.0f,
                        bool isClimaxing = false,
                        bool isAfterglow = false,
                        bool eyeGazeLocked = false,
                        bool lowerUndressed = false,
                        int8_t erectionOverride = 0) {
        const int idx = findByPed(ped);
        if (idx < 0) return;
        FacialControlState& fc = slots_[idx].pose.facial;
        const bool structuralChanged =
            (fc.penisTargetMode != penisTargetMode) ||
            (fc.lowerUndressed  != lowerUndressed)  ||
            slots_[idx].targetsDirty;
        slots_[idx].targetsDirty = false;
        fc.jawOpen         = std::clamp(jawOpen, 0.0f, 1.0f);
        fc.oralJawExtra    = std::clamp(oralJawExtra, 0.0f, 1.0f);
        fc.eyePitch        = std::clamp(eyePitch, -1.0f, 1.0f);
        fc.eyeYaw          = std::clamp(eyeYaw, -1.0f, 1.0f);
        fc.blink           = std::clamp(blink, 0.0f, 1.0f);
        fc.brow            = std::clamp(brow, -1.0f, 1.0f);
        fc.tongueOut       = std::clamp(tongueOut, 0.0f, 1.0f);
        fc.moodDrivesJaw   = moodDrivesJaw;
        fc.isGivingOral    = isGivingOral;
        fc.isReceivingOral = isReceivingOral;
        fc.penisTargetMode = penisTargetMode;
        fc.excitement01    = std::clamp(excitement01, 0.0f, 1.0f);
        fc.stamina01       = std::clamp(stamina01, 0.0f, 1.0f);
        fc.isClimaxing     = isClimaxing;
        fc.isAfterglow     = isAfterglow;
        fc.eyeGazeLocked   = eyeGazeLocked;
        fc.lowerUndressed  = lowerUndressed;
        fc.erectionOverride = erectionOverride;
        const float mouthAction = (isGivingOral || isKissing) ? 1.0f : 0.0f;
        if (mouthAction != fc.mouthActionTo) {
            const double nowSec = math::qpcSeconds();
            fc.mouthActionFrom  = bodyik::mouthActionGain(fc, nowSec);
            fc.mouthActionTo    = mouthAction;
            fc.mouthActionSec   = nowSec;
        }
        publishAll(structuralChanged);
    }

    // Returns the compacted live index in g_liveState->actors[] / g_actorContactCache[] for `ped`.
    // Note: publishAll() compacts occupied slots into [0..outIdx), so after removing an actor
    // (e.g. switching from 3P to 2P), findByPed(ped) can differ from the live cache index!
    int8_t getActorSlotIdx(Ped ped) const {
        if (!ped.valid()) return static_cast<int8_t>(-1);
        int outIdx = 0;
        for (int i = 0; i < kMaxActors && outIdx < kMaxActors; ++i) {
            const ManagedActor& ma = slots_[i];
            if (!ma.occupied || !ma.pose.active || !ma.clip) continue;
            if (ma.ped == ped) return static_cast<int8_t>(outIdx);
            ++outIdx;
        }
        return static_cast<int8_t>(-1);
    }

    // Hide only the active First-Person POV actor's head (collapses SKEL_Head scale post-pose; body stays visible).
    // Call clearPovHideHead() when exiting POV or stopping the scene.
    void clearPovHideHead() {
        g_povHideHeadSkelObj.store(0, std::memory_order_release);
    }
    void setPovHideHeadPed(Ped ped) {
        const int idx = findByPed(ped);
        const uintptr_t skel = (idx >= 0 && slots_[idx].occupied && slots_[idx].pose.active)
                                   ? slots_[idx].pose.skelObj
                                   : 0;
        g_povHideHeadSkelObj.store(skel, std::memory_order_release);
    }

    // Lock-free world-space query of an actor's face bridge (eye center), face forward/up axes, and hip center.
    // Used by Auto-Eye Contact and the Cinematic / First-Person POV camera on Fiber 1.
    bool getActorFacePoseWorld(Ped ped,
                               Vector3& outEyePos,
                               Vector3& outFaceFwd,
                               Vector3& outFaceUp,
                               Vector3* outHipPos = nullptr) const {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active) return false;
        const uintptr_t skelObj = slots_[idx].pose.skelObj;
        if (skelObj < 0x10000) return false;

        const int liveIdx = getActorSlotIdx(ped);
        if (liveIdx < 0 || liveIdx >= kMaxActors) return false;

        const double nowSec = math::qpcSeconds();
        const ActorContactCache& cc = g_actorContactCache[liveIdx];
        for (int att = 0; att < 3; ++att) {
            const uint32_t s0 = cc.seq.load(std::memory_order_acquire);
            if ((s0 & 1u) != 0u) continue;
            if (cc.skelObj != skelObj || (!cc.hasEyePose && !cc.hasMouth)) return false;
            float m[3], f[3], u[3], h[3];
            const uint8_t hasEye = cc.hasEyePose;
            if (hasEye) {
                std::memcpy(m, cc.eyePos,  12);
                std::memcpy(f, cc.eyeFwdW, 12);
                std::memcpy(u, cc.eyeUpW,  12);
            } else {
                std::memcpy(m, cc.mouthPos, 12);
                std::memcpy(f, cc.headFwdW, 12);
                std::memcpy(u, cc.lipUpW,   12);
            }
            std::memcpy(h, cc.hipMidPos, 12);
            const uint8_t hasF = hasEye ? 1 : cc.hasFaceFwd;
            const uint8_t hasU = hasEye ? 1 : cc.hasLipUp;
            const uint8_t hasH = cc.hasHips;
            const double ts    = cc.updatedSec;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (cc.seq.load(std::memory_order_acquire) != s0) continue;
            if ((nowSec - ts) > 0.35) return false;

            if (!hasF || !math::vnorm(f)) {
                f[0] = 0.0f; f[1] = 1.0f; f[2] = 0.0f;
            }
            if (!hasU || !math::vnorm(u)) {
                u[0] = 0.0f; u[1] = 0.0f; u[2] = 1.0f;
            }
            if (hasEye) {
                outEyePos = Vector3{m[0], m[1], m[2]};
            } else {
                // Fallback: eye bridge sits ~6.2 cm above mouth center along face-up axis
                outEyePos = Vector3{m[0] + u[0] * 0.062f, m[1] + u[1] * 0.062f, m[2] + u[2] * 0.062f};
            }
            outFaceFwd = Vector3{f[0], f[1], f[2]};
            outFaceUp  = Vector3{u[0], u[1], u[2]};
            if (outHipPos) {
                *outHipPos = hasH ? Vector3{h[0], h[1], h[2]}
                                  : Vector3{outEyePos.x, outEyePos.y, outEyePos.z - 0.65f};
            }
            return std::isfinite(outEyePos.x + outEyePos.y + outEyePos.z);
        }
        return false;
    }

    // Phase-preserving playback speed modulation (used by Climax Slow-Motion time-dilation)
    void setAllActorsSpeed(float newSpeed) {
        const float sp = std::clamp(newSpeed, 0.1f, 4.0f);
        const double nowSec = math::qpcSeconds();
        bool changed = false;
        for (int i = 0; i < kMaxActors; ++i) {
            if (!slots_[i].occupied || !slots_[i].pose.active || !slots_[i].pose.clip) continue;
            if (std::fabs(slots_[i].pose.speed - sp) < 0.008f) continue;
            slots_[i].pose.anchorClipTime = evalActorClipTime(slots_[i].pose, nowSec);
            slots_[i].pose.anchorQpcSec   = nowSec;
            slots_[i].pose.speed          = sp;
            changed = true;
        }
        if (changed) publishAll(false);
    }

    // PhotoMode Freeze-Frame: freezes or resumes skeleton clip evaluation on exact sub-frame
    // without pausing the game engine or camera fiber.
    void setAllActorsPaused(bool paused) {
        g_sceneFrozen.store(paused, std::memory_order_relaxed);
        ostim::ppa::g_frozen.store(paused, std::memory_order_relaxed);
        const double nowSec = math::qpcSeconds();
        bool changed = false;
        for (int i = 0; i < kMaxActors; ++i) {
            if (!slots_[i].occupied || !slots_[i].pose.active || !slots_[i].pose.clip) continue;
            if (slots_[i].pose.playing == !paused) continue;
            slots_[i].pose.anchorClipTime = evalActorClipTime(slots_[i].pose, nowSec);
            slots_[i].pose.anchorQpcSec   = nowSec;
            slots_[i].pose.playing        = !paused;
            changed = true;
        }
        if (changed) publishAll(false);
    }

    // PhotoMode Frame-Step: nudges frozen clip playback time by deltaSec (e.g. ±0.05s)
    void stepAllActorsClipTime(float deltaSec) {
        if (!std::isfinite(deltaSec) || std::fabs(deltaSec) < 1e-5f) return;
        const double nowSec = math::qpcSeconds();
        bool changed = false;
        for (int i = 0; i < kMaxActors; ++i) {
            if (!slots_[i].occupied || !slots_[i].pose.active || !slots_[i].pose.clip) continue;
            const float dur = slots_[i].pose.clip->duration();
            float t = evalActorClipTime(slots_[i].pose, nowSec) + deltaSec;
            if (slots_[i].pose.looping && dur > 1e-4f) {
                t = std::fmod(t, dur);
                if (t < 0.0f) t += dur;
            } else {
                t = std::clamp(t, 0.0f, dur);
            }
            slots_[i].pose.anchorClipTime = t;
            slots_[i].pose.anchorQpcSec   = nowSec;
            changed = true;
        }
        if (changed) publishAll();
    }
    void updateHairFloors(const Ped* peds, const hair::Floor* floors, int count) {
        if (!peds || !floors || count <= 0) {
            hair::clearTargets();
            return;
        }
        hair::ActorFloor targets[hair::kMaxActors];
        int outCount = 0;
        const int limit = (count < hair::kMaxActors) ? count : hair::kMaxActors;
        for (int i = 0; i < limit; ++i) {
            const uintptr_t cped = resolvePed(peds[i]);
            if (cped <= 0x10000) continue;
            targets[outCount].cped  = cped;
            targets[outCount].floor = floors[i];
            ++outCount;
        }
        hair::publishTargets(targets, outCount);
    }

    void clearHairFloors() {
        hair::clearTargets();
    }

    void clearActor(Ped ped) {
        const int idx = findByPed(ped);
        if (idx < 0) return;
        slots_[idx].reset();
        ostim::ppa::resetActor(idx);
        publishAll();
        clearFrameSyncAll();
        resetSoftDamperAll();
    }

    void clearAll() {
        g_sceneFrozen.store(false, std::memory_order_relaxed);
        ostim::ppa::g_frozen.store(false, std::memory_order_relaxed);
        for (int i = 0; i < kMaxActors; ++i) {
            slots_[i].reset();
        }
        ostim::ppa::resetAll();
        clearAllActors();
        resetSoftDamperAll();
        clearSoftTissueContactAll();
        clearHairFloors();
        clearAllOrigBodySizeForReload();
    }

    uintptr_t getActorSkelObj(Ped ped) const {
        const int idx = findByPed(ped);
        if (idx < 0 || !slots_[idx].occupied || !slots_[idx].pose.active) return 0;
        return slots_[idx].pose.skelObj;
    }

    int activeActorCount() const {
        int c = 0;
        for (int i = 0; i < kMaxActors; ++i) {
            if (slots_[i].occupied && slots_[i].pose.active && slots_[i].clip) ++c;
        }
        return c;
    }

private:
    struct ManagedActor {
        bool                             occupied = false;
        Ped                              ped{};
        ActorPoseSlot                    pose{};
        std::shared_ptr<const OAnimClip> clip;
        std::shared_ptr<const OAnimClip> prevClip;
        Ped                              penisTargetPed{};  // Vaginal/Anal receiver
        Ped                              oralTargetPed{};   // Oral receiver (MMF/multi-actor)
        bool                             targetsDirty = false;

        void reset() {
            occupied = false;
            ped      = Ped{};
            penisTargetPed = Ped{};
            oralTargetPed  = Ped{};
            targetsDirty   = false;
            new (&pose) ActorPoseSlot();
            clip.reset();
            prevClip.reset();
        }
    };

    static void recomputeEntityRootMean(ManagedActor& ma) {
        if (!ma.clip || !ma.clip->valid()) {
            const float S = (ma.pose.entityScale > 0.25f) ? ma.pose.entityScale : 1.0f;
            ma.pose.entityRootChar[0] = 0.0f;
            ma.pose.entityRootChar[1] = 0.0f;
            ma.pose.entityRootChar[2] = ma.pose.gtaPelvisHeight * S;
            return;
        }
        const uint32_t nf = ma.clip->header.numFrames;
        double sx = 0.0, sy = 0.0, sz = 0.0;
        for (uint32_t f = 0; f < nf; ++f) {
            const float* rp = &ma.clip->rootPos[static_cast<size_t>(f) * 3];
            const float* rr = &ma.clip->rootRotDelta[static_cast<size_t>(f) * 4];
            float tp[3];
            float rrTilt[4];
            if (ma.pose.hasTilt) {
                math::qmul(ma.pose.tiltQ, rr, rrTilt);
                rr = rrTilt;
            }
            computeTargetPelvChar(ma.pose, rp, rr, tp);
            sx += tp[0];
            sy += tp[1];
            sz += tp[2];
        }
        const double inv = 1.0 / static_cast<double>(nf);
        ma.pose.entityRootChar[0] = static_cast<float>(sx * inv);
        ma.pose.entityRootChar[1] = static_cast<float>(sy * inv);
        ma.pose.entityRootChar[2] = static_cast<float>(sz * inv);
    }

    int findByPed(Ped ped) const {
        if (!ped.valid()) return -1;
        for (int i = 0; i < kMaxActors; ++i) {
            if (slots_[i].occupied && slots_[i].ped == ped) return i;
        }
        return -1;
    }

    int findFreeSlot() const {
        for (int i = 0; i < kMaxActors; ++i) {
            if (!slots_[i].occupied) return i;
        }
        return -1;
    }

    void publishAll(bool bumpSceneGen = true) {
        ActivePoseState* state = acquireWriteBuffer();
        state->actorCount = 0;
        for (auto& sp : state->keepAlive) sp.reset();

        int outIdx = 0;
        Ped outPed[kMaxActors]{}, outTarget[kMaxActors]{}, outOralTarget[kMaxActors]{};
        for (int i = 0; i < kMaxActors && outIdx < kMaxActors; ++i) {
            const ManagedActor& ma = slots_[i];
            if (!ma.occupied || !ma.pose.active || !ma.clip) continue;
            state->actors[outIdx]            = ma.pose;
            state->keepAlive[outIdx * 2]     = ma.clip;
            state->keepAlive[outIdx * 2 + 1] = ma.prevClip;
            outPed[outIdx]                   = ma.ped;
            outTarget[outIdx]                = ma.penisTargetPed;
            outOralTarget[outIdx]            = ma.oralTargetPed;
            ++outIdx;
        }
        // Thread slots and engine indices differ after a role swap, so the receiver is resolved by ped here
        for (int i = 0; i < outIdx; ++i) {
            int8_t& ti = state->actors[i].facial.penisTargetIdx;
            ti = -1;
            for (int j = 0; j < outIdx && outTarget[i].valid(); ++j) {
                if (j != i && outPed[j] == outTarget[i]) ti = static_cast<int8_t>(j);
            }
            int8_t& oi = state->actors[i].facial.oralTargetIdx;
            oi = -1;
            for (int j = 0; j < outIdx && outOralTarget[i].valid(); ++j) {
                if (j != i && outPed[j] == outOralTarget[i]) oi = static_cast<int8_t>(j);
            }
        }
        state->actorCount = outIdx;
        publishState(state, bumpSceneGen);
    }

    ManagedActor  slots_[kMaxActors];
    ActorPoseSlot scratchPose_{};
    float         transitionBlendSec_ = 0.4f;
};

}  // namespace ostim::skel
