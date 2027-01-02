// src/phone_icon_hook.h — Runtime-only, reload-safe custom smartphone Home tile icon via
// Rds5EnqueueRead (0x04FFD520) redirection. Zero .rpf / .ttpf disk patching, zero external files.
//
// ttdb_ui.ttpf is an RDS5 archive, which bypasses DStorageEnqueueReq (0x028C9960) and streams
// directly through 0x028C9730 -> Rds5EnqueueRead (0x04FFD520) -> IDStorageQueue::EnqueueRequest.
//
// Keeps a dedicated process-persistent VirtualAlloc arena (__OSTIMGTA_PHONE_ICON_ARENA_V2)
// separate from PhoneUiArena so hot-reloading OStimGTA.asi via Insert stays 100% binary-compatible.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <istream>
#include <string>
#include <vector>

#include "phone_icon_data.h"

#if !defined(OSTIM_PENGVIN) && !defined(OSTIM_PHONE_ICON_TEST_ONLY)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "addr_resolver.h"
#include "hook_stub.h"
#endif

namespace ostim::phone_icon {

using IconLogFn = void (*)(const char*);

// Stock GTA VI green phone icon used automatically if custom icon hook is unavailable.
static constexpr uint64_t kTexHomeAppIconFallback = 0x904F71E17BE02FFCULL;
static constexpr size_t   kMaxPortraitSlots       = 32;

struct TtdbSlotLocation {
    bool     valid          = false;
    uint64_t virtualOff     = 0;
    uint64_t physOff        = 0;
    uint32_t uncompSize     = 0;
    uint64_t ttdbUncompSize = 0;
    uint32_t ttdbNumChunks  = 0;
    uint64_t fileSize       = 0;
};

// Exact DirectStorage Xbox request layout used by Rds5EnqueueRead (0x04FFD520) -> IDStorageQueue::vtable[3].
struct alignas(8) DStorageRequestXbox {
    uint64_t options;       // +0x00: 0x400000 (SOURCE_MEMORY) | (gpuRes ? 0x200000 : 0)
    void*    destination;   // +0x08: gpuRes ? gpuRes : dstBuf
    uint64_t destOffset;    // +0x10: gpuRes ? (uintptr_t(dstBuf) & 0xFFFFULL) : 0ULL
    uint32_t destSize;      // +0x18: byteSize (16384)
    uint32_t pad1C;         // +0x1C: 0
    void*    source;        // +0x20: iconBc7Buf
    uint64_t sourceOffset;  // +0x28: 0
    uint32_t sourceSize;    // +0x30: byteSize (16384)
    uint32_t pad34;         // +0x34: 0
    uint64_t tag;           // +0x38: 0
    uint64_t pad40;         // +0x40: 0
};
static_assert(sizeof(DStorageRequestXbox) == 0x48, "DStorageRequestXbox must be 72 bytes");

// Pure helper constructing an uncompressed memory-source DirectStorage request for the 128x128 BC7 icon.
inline DStorageRequestXbox buildMemoryIconDStorageRequest(
    void* iconSrc, void* dstBuf, void* gpuRes, uint32_t byteSize) {
    DStorageRequestXbox req{};
    req.options      = 0x400000ULL | (gpuRes ? 0x200000ULL : 0ULL);
    req.destination  = gpuRes ? gpuRes : dstBuf;
    req.destOffset   = gpuRes ? (reinterpret_cast<uintptr_t>(dstBuf) & 0xFFFFULL) : 0ULL;
    req.destSize     = byteSize;
    req.source       = iconSrc;
    req.sourceOffset = 0ULL;
    req.sourceSize   = byteSize;
    return req;
}

// Pure read-only parser locating a 128x128 BC7 1-mip texture slot inside data\ttdb\ui\ttdb_ui.ttpf (RDS5 + ETPF).
// Matches 0x00F436EE (RDS5 header layout) and 0x04FFD520 (chunk 4 KiB page shift) instruction-for-instruction.
inline bool parseTtdbSlotFromStream(std::istream& in, uint64_t fileSize,
                                    uint64_t texKey, TtdbSlotLocation& out) {
    out = TtdbSlotLocation{};
    if (fileSize < 0x100ULL) return false;

    uint8_t rdsHdr[16] = {};
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(rdsHdr), sizeof(rdsHdr))) return false;
    if (std::memcmp(rdsHdr, "RDS5", 4) != 0) return false;

    uint32_t nChunks = 0;
    uint64_t hdr8 = 0;
    std::memcpy(&nChunks, rdsHdr + 4, 4);
    std::memcpy(&hdr8, rdsHdr + 8, 8);
    const uint64_t uncompFileSize = hdr8 & 0xFFFFFFFFFFULL;  // bzhi qword[hdr+8], 0x28
    if (nChunks < 2u || nChunks > 100000u || uncompFileSize == 0ULL) return false;

    const uint64_t chunkTableBytes = static_cast<uint64_t>(nChunks) * 8ULL;
    if (0x10ULL + chunkTableBytes > fileSize) return false;

    std::vector<uint64_t> chunks(nChunks);
    in.seekg(0x10, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(chunks.data()),
                 static_cast<std::streamsize>(chunkTableBytes))) {
        return false;
    }

    const uint64_t etpfOff = (chunks[0] & 0xFFFFFFULL) << 8;
    if (etpfOff + 16ULL > fileSize) return false;

    uint8_t etpfHdr[16] = {};
    in.seekg(static_cast<std::streamoff>(etpfOff), std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(etpfHdr), sizeof(etpfHdr))) return false;
    if (std::memcmp(etpfHdr, "ETPF", 4) != 0) return false;

    uint32_t entryCount = 0;
    std::memcpy(&entryCount, etpfHdr + 8, 4);
    if (entryCount == 0u || entryCount > 200000u) return false;

    const uint64_t descTableOff = etpfOff + 16ULL;
    const uint64_t keyTableOff  = descTableOff + static_cast<uint64_t>(entryCount) * 16ULL;
    if (keyTableOff + static_cast<uint64_t>(entryCount) * 8ULL > fileSize) return false;

    // Binary search sorted 64-bit texture key table
    std::vector<uint64_t> keys(entryCount);
    in.seekg(static_cast<std::streamoff>(keyTableOff), std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(keys.data()),
                 static_cast<std::streamsize>(entryCount) * 8)) {
        return false;
    }
    auto it = std::lower_bound(keys.begin(), keys.end(), texKey);
    if (it == keys.end() || *it != texKey) return false;
    const uint32_t entryIdx = static_cast<uint32_t>(it - keys.begin());

    uint32_t desc[4] = {};
    in.seekg(static_cast<std::streamoff>(descTableOff + static_cast<uint64_t>(entryIdx) * 16ULL), std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(desc), sizeof(desc))) return false;

    // Require exact 128x128 1-mip BC7 tiled descriptor aligned to a 16 KiB boundary
    if (desc[0] != kIconDesc0 || desc[1] != kIconDesc1 || (desc[2] & 3u) != 0u) return false;

    const uint64_t targetVirtualOff = static_cast<uint64_t>(desc[2]) << 12;

    // Trailing entries may be zero padding
    uint32_t validChunks = nChunks;
    while (validChunks > 0u && chunks[validChunks - 1u] == 0ULL) --validChunks;
    if (validChunks < 2u) return false;

    // Binary search using exact 4 KiB page extraction from Rds5EnqueueRead (0x04FFD520):
    //   voff = (q >> 18) & 0x3FFFFF000ULL
    uint32_t lo = 0u, hi = validChunks - 2u;
    uint32_t ci = 0u;
    bool foundChunk = false;
    while (lo <= hi) {
        const uint32_t mid = lo + (hi - lo) / 2u;
        const uint64_t v0 = (chunks[mid] >> 18) & 0x3FFFFF000ULL;
        const uint64_t v1 = (chunks[mid + 1u] >> 18) & 0x3FFFFF000ULL;
        if (targetVirtualOff < v0) {
            if (mid == 0u) break;
            hi = mid - 1u;
        } else if (targetVirtualOff >= v1) {
            lo = mid + 1u;
        } else {
            if (v0 == targetVirtualOff && (v1 - v0) == kIconUncompSize) {
                ci = mid;
                foundChunk = true;
            }
            break;
        }
    }
    if (!foundChunk) return false;

    const uint64_t v0      = (chunks[ci] >> 18) & 0x3FFFFF000ULL;
    const uint64_t physOff = (chunks[ci] & 0xFFFFFFULL) << 8;

    out.valid          = true;
    out.virtualOff     = v0;
    out.physOff        = physOff;
    out.uncompSize     = kIconUncompSize;
    out.ttdbUncompSize = uncompFileSize;
    out.ttdbNumChunks  = nChunks;
    out.fileSize       = fileSize;
    return true;
}

// Pure multi-key batch resolver for verified 128x128 1-mip BC7 portrait slots in ttdb_ui.ttpf.
inline size_t parseTtdbSlotsFromStream(std::istream& in, uint64_t fileSize,
                                       const std::vector<uint64_t>& candidateKeys,
                                       std::vector<std::pair<uint64_t, TtdbSlotLocation>>& out) {
    out.clear();
    for (uint64_t key : candidateKeys) {
        if (key == 0ULL || key == kCustomIconTexKey || key == kTexHomeAppIconFallback) continue;
        TtdbSlotLocation loc{};
        if (parseTtdbSlotFromStream(in, fileSize, key, loc) && loc.valid) {
            out.emplace_back(key, loc);
            if (out.size() >= kMaxPortraitSlots) break;
        }
    }
    return out.size();
}

// Pure CPU encoder: converts a 128x128 RGBA8 image into a valid 16 KiB DXGI_FORMAT_BC7_UNORM (Mode 6)
// block buffer (32x32 4x4 blocks = 1024 blocks * 16 bytes) suitable for RDS5 memory redirection.
inline void encodeRgba128ToBc7Mode6(const uint8_t* rgba128, uint8_t outBc7[kIconUncompSize]) {
    if (!rgba128 || !outBc7) return;
    auto writeBits = [](uint8_t dst[16], int& bitPos, uint64_t val, int count) {
        for (int i = 0; i < count; ++i) {
            if ((val >> i) & 1ULL) {
                dst[bitPos >> 3] |= static_cast<uint8_t>(1u << (bitPos & 7));
            }
            ++bitPos;
        }
    };
    for (int by = 0; by < 32; ++by) {
        for (int bx = 0; bx < 32; ++bx) {
            uint8_t minC[4] = {255, 255, 255, 255};
            uint8_t maxC[4] = {0, 0, 0, 0};
            uint8_t px[16][4]{};
            for (int py = 0; py < 4; ++py) {
                for (int pxIdx = 0; pxIdx < 4; ++pxIdx) {
                    const size_t srcOff = (static_cast<size_t>(by * 4 + py) * 128u +
                                           static_cast<size_t>(bx * 4 + pxIdx)) * 4u;
                    const int i = py * 4 + pxIdx;
                    for (int c = 0; c < 4; ++c) {
                        const uint8_t v = rgba128[srcOff + static_cast<size_t>(c)];
                        px[i][c] = v;
                        if (v < minC[c]) minC[c] = v;
                        if (v > maxC[c]) maxC[c] = v;
                    }
                }
            }
            // BC7 Mode 6: 7-bit mode prefix (0b1000000), 2x 7-bit RGBA endpoints + 2 P-bits + 16x 4-bit indices (anchor idx 0 is 3-bit).
            uint8_t blk[16] = {};
            int bitPos = 0;
            writeBits(blk, bitPos, 0x40ULL, 7);  // Mode 6
            const uint8_t r0 = static_cast<uint8_t>(minC[0] >> 1);
            const uint8_t r1 = static_cast<uint8_t>(maxC[0] >> 1);
            const uint8_t g0 = static_cast<uint8_t>(minC[1] >> 1);
            const uint8_t g1 = static_cast<uint8_t>(maxC[1] >> 1);
            const uint8_t b0 = static_cast<uint8_t>(minC[2] >> 1);
            const uint8_t b1 = static_cast<uint8_t>(maxC[2] >> 1);
            const uint8_t a0 = static_cast<uint8_t>(minC[3] >> 1);
            const uint8_t a1 = static_cast<uint8_t>(maxC[3] >> 1);
            writeBits(blk, bitPos, r0, 7);
            writeBits(blk, bitPos, r1, 7);
            writeBits(blk, bitPos, g0, 7);
            writeBits(blk, bitPos, g1, 7);
            writeBits(blk, bitPos, b0, 7);
            writeBits(blk, bitPos, b1, 7);
            writeBits(blk, bitPos, a0, 7);
            writeBits(blk, bitPos, a1, 7);
            writeBits(blk, bitPos, static_cast<uint64_t>(minC[0] & 1u), 1);  // P0
            writeBits(blk, bitPos, static_cast<uint64_t>(maxC[0] & 1u), 1);  // P1

            const int dr = static_cast<int>(maxC[0]) - static_cast<int>(minC[0]);
            const int dg = static_cast<int>(maxC[1]) - static_cast<int>(minC[1]);
            const int db = static_cast<int>(maxC[2]) - static_cast<int>(minC[2]);
            const int da = static_cast<int>(maxC[3]) - static_cast<int>(minC[3]);
            const int denom = dr * dr + dg * dg + db * db + da * da;

            uint8_t idx[16] = {};
            for (int i = 0; i < 16; ++i) {
                if (denom <= 0) {
                    idx[i] = 0u;
                } else {
                    const int num = (static_cast<int>(px[i][0]) - static_cast<int>(minC[0])) * dr +
                                    (static_cast<int>(px[i][1]) - static_cast<int>(minC[1])) * dg +
                                    (static_cast<int>(px[i][2]) - static_cast<int>(minC[2])) * db +
                                    (static_cast<int>(px[i][3]) - static_cast<int>(minC[3])) * da;
                    int q = (num * 15 + denom / 2) / denom;
                    if (q < 0) q = 0;
                    if (q > 15) q = 15;
                    idx[i] = static_cast<uint8_t>(q);
                }
            }
            // Anchor index 0 MSB must be 0 -> flip endpoints & indices if idx[0] >= 8
            if (idx[0] >= 8u) {
                bitPos = 7;
                std::memset(blk, 0, sizeof(blk));
                blk[0] = 0x40u;
                writeBits(blk, bitPos, r1, 7);
                writeBits(blk, bitPos, r0, 7);
                writeBits(blk, bitPos, g1, 7);
                writeBits(blk, bitPos, g0, 7);
                writeBits(blk, bitPos, b1, 7);
                writeBits(blk, bitPos, b0, 7);
                writeBits(blk, bitPos, a1, 7);
                writeBits(blk, bitPos, a0, 7);
                writeBits(blk, bitPos, static_cast<uint64_t>(maxC[0] & 1u), 1);
                writeBits(blk, bitPos, static_cast<uint64_t>(minC[0] & 1u), 1);
                for (int i = 0; i < 16; ++i) idx[i] = static_cast<uint8_t>(15u - idx[i]);
            }
            writeBits(blk, bitPos, idx[0] & 7u, 3);
            for (int i = 1; i < 16; ++i) {
                writeBits(blk, bitPos, idx[i] & 15u, 4);
            }
            std::memcpy(outBc7 + (static_cast<size_t>(by) * 32u + static_cast<size_t>(bx)) * 16u, blk, 16u);
        }
    }
}

inline bool loadPortraitBc7File(const std::string& path, uint8_t outBc7[kIconUncompSize]) {
    if (path.empty() || !outBc7) return false;
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    f.read(reinterpret_cast<char*>(outBc7), static_cast<std::streamsize>(kIconUncompSize));
    return f.gcount() == static_cast<std::streamsize>(kIconUncompSize);
}

inline std::vector<uint64_t> parsePortraitSlotKeysIni(const std::string& path) {
    std::vector<uint64_t> keys;
    if (path.empty()) return keys;
    std::ifstream f(path);
    if (!f.is_open()) return keys;
    std::string line;
    while (std::getline(f, line)) {
        const size_t c1 = line.find(';');
        if (c1 != std::string::npos) line.erase(c1);
        const size_t c2 = line.find('#');
        if (c2 != std::string::npos) line.erase(c2);
        size_t a = 0;
        while (a < line.size() && (line[a] == ' ' || line[a] == '\t' || line[a] == '\r' || line[a] == '\n')) ++a;
        size_t b = line.size();
        while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t' || line[b - 1] == '\r' || line[b - 1] == '\n')) --b;
        if (b <= a) continue;
        std::string tok = line.substr(a, b - a);
        const size_t eq = tok.find('=');
        if (eq != std::string::npos) {
            tok = tok.substr(eq + 1);
            size_t t0 = 0;
            while (t0 < tok.size() && (tok[t0] == ' ' || tok[t0] == '\t')) ++t0;
            if (t0 > 0) tok.erase(0, t0);
        }
        if (tok.size() >= 2 && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) tok = tok.substr(2);
        if (tok.empty() || tok.size() > 16) continue;
        char* endPtr = nullptr;
        const uint64_t v = std::strtoull(tok.c_str(), &endPtr, 16);
        if (endPtr && *endPtr == '\0' && v != 0ULL) {
            if (std::find(keys.begin(), keys.end(), v) == keys.end()) {
                keys.push_back(v);
                if (keys.size() >= kMaxPortraitSlots) break;
            }
        }
    }
    return keys;
}

// Pure contact avatar resolution with guaranteed clean stock fallback:
//  1) Explicit verified ttdb_ui.ttpf texture key stored on the contact (`customTexKey != 0`)
//  2) Bound RDS5 redirected portrait texture key (`boundPortraitTexKey != 0`)
//  3) Guaranteed resident stock portrait (`fallbackFemale` / `fallbackMale`)
inline uint64_t resolveContactAvatarTex(uint64_t customTexKey, uint64_t boundPortraitTexKey,
                                        bool isFemale, uint64_t fallbackFemale, uint64_t fallbackMale) {
    if (customTexKey != 0ULL) return customTexKey;
    if (boundPortraitTexKey != 0ULL) return boundPortraitTexKey;
    return isFemale ? fallbackFemale : fallbackMale;
}

#if defined(OSTIM_PENGVIN) || defined(OSTIM_PHONE_ICON_TEST_ONLY)

class PhoneIconRedirector {
public:
    static PhoneIconRedirector& instance() {
        static PhoneIconRedirector s;
        return s;
    }
    bool install(uintptr_t, IconLogFn) { return false; }
    void shutdown(bool) {}
    bool isReady() const { return false; }
    uint64_t homeAppIconTexKey() const { return kTexHomeAppIconFallback; }
    size_t configurePortraitSlotsFromIni(const std::string&) { return 0; }
    uint64_t bindContactPortrait(uint32_t, const uint8_t*) { return 0ULL; }
    void unbindContactPortrait(uint32_t) {}
    uint64_t portraitTexKeyForContact(uint32_t) const { return 0ULL; }
    size_t availablePortraitSlotCount() const { return 0; }
};

#else

// ============================================================================
//  Process-Persistent 5-Arg Around-Hook Stub for Rds5EnqueueRead (0x04FFD520)
// ============================================================================
struct alignas(16) IconAroundStubPage {
    uint64_t         magic;
    uint64_t         target;
    void* volatile   activeHook;
    volatile LONG    inFlight;
    uint32_t         installed;
    uint8_t          saved[24];
    uint64_t         tramp;
    RUNTIME_FUNCTION rf;
    uint8_t          unwind[8];
    uint8_t          stub[0x80];
    uint8_t          trampCode[0x48];
};
static_assert(offsetof(IconAroundStubPage, unwind) % 4 == 0, "UNWIND_INFO must be 4-byte aligned");
static_assert(sizeof(IconAroundStubPage) <= 0x1000, "IconAroundStubPage must fit in one 4KB page");

struct alignas(64) PortraitRedirectSlot {
    uint64_t              texKey;
    std::atomic<uint64_t> virtualOff;
    std::atomic<uint32_t> contactId;
    std::atomic<uint32_t> active;
    alignas(64) uint8_t   bc7Buf[kIconUncompSize];
};

// Separate process-persistent arena (never alters PhoneUiArena layout across Insert reloads).
struct alignas(64) PhoneIconArena {
    uint32_t              magic;
    uint32_t              version;
    IconAroundStubPage*   stub;
    uintptr_t             fnLookupGpuDst;
    std::atomic<uint64_t> targetVirtualOff;
    std::atomic<uint64_t> targetUncompSize;
    std::atomic<uint32_t> targetNumChunks;
    std::atomic<uint32_t> hitCount;
    std::atomic<uint32_t> ready;
    std::atomic<uint32_t> portraitSlotCount;
    alignas(64) uint8_t   iconBc7Buf[kIconUncompSize];
    PortraitRedirectSlot  portraitSlots[kMaxPortraitSlots];
};

class PhoneIconRedirector {
public:
    static PhoneIconRedirector& instance() {
        static PhoneIconRedirector s;
        return s;
    }

    bool install(uintptr_t gameBase, IconLogFn log) {
        log_ = log;
        if (installed_.load(std::memory_order_acquire)) return isReady();
        if (!gameBase || !addr::g_resolution.featureOk(addr::kPhoneIcon)) return false;

        const uint32_t rva = addr::g_resolution.forFeature(addr::kPhoneIcon, addr::Rds5EnqueueRead);
        if (!rva) return false;
        const uintptr_t target = gameBase + rva;

        // 1. Resolve target slot in data\ttdb\ui\ttdb_ui.ttpf (read-only)
        TtdbSlotLocation slot{};
        const bool parsed = locateTtdbIconSlot(slot);
        if (!parsed) {
            if (addr::g_resolution.isKnownLayout()) {
                slot.valid          = true;
                slot.virtualOff     = kKnown1021IconVirtualOff;
                slot.uncompSize     = kIconUncompSize;
                slot.ttdbUncompSize = kKnown1021TtdbUncompSize;
                slot.ttdbNumChunks  = kKnown1021TtdbNumChunks;
            } else {
                if (log_) log_("[OStimGTA] phone-icon: ttdb_ui.ttpf slot not resolved; keeping stock icon");
                return false;
            }
        }

        // 2. Obtain or allocate process-persistent V2 arena
        if (!ensurePersistentArena()) {
            if (log_) log_("[OStimGTA] phone-icon: failed to allocate persistent icon arena");
            return false;
        }
        std::memcpy(arena_->iconBc7Buf, kOStimPhoneIconBc7, kIconUncompSize);
        arena_->targetVirtualOff.store(slot.virtualOff, std::memory_order_release);
        arena_->targetUncompSize.store(slot.ttdbUncompSize, std::memory_order_release);
        arena_->targetNumChunks.store(slot.ttdbNumChunks, std::memory_order_release);

        // Resolve fnLookupGpuDst (0x04FFD8C0) dynamically from Rds5EnqueueRead+0x181 (E8 <rel32>)
        uintptr_t fnGpuDst = 0;
        {
            uint8_t callOp[5] = {};
            if (hooks::guardedPeek(target + 0x181u, callOp, sizeof(callOp)) && callOp[0] == 0xE8) {
                int32_t rel = 0;
                std::memcpy(&rel, callOp + 1, sizeof(rel));
                const uintptr_t cand = static_cast<uintptr_t>(
                    static_cast<intptr_t>(target + 0x186u) + static_cast<intptr_t>(rel));
                if (hooks::isReadable(cand, 1)) {
                    fnGpuDst = cand;
                }
            }
        }
        arena_->fnLookupGpuDst = fnGpuDst;

        // 3. Prepare reload-safe 5-arg around-hook on Rds5EnqueueRead (19-byte RIP-free prologue)
        static constexpr uint8_t kOrigPrologue[19] = {
            0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
            0x56, 0x57, 0x55, 0x53,
            0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00
        };
        static constexpr uint64_t kStubMagic = 0x4F535449434F4E32ULL;  // "OSTICON2"
        static constexpr const char* kStubEnv = "__OSTIMGTA_PHONE_ICON_STUB_V2";

        IconAroundStubPage* stub = findExistingStub(kStubEnv, kStubMagic, target);
        if (!stub || !stub->installed) {
            hooks::TargetDetourMode mode = hooks::TargetDetourMode::Invalid;
            uint64_t chainTarget = 0;
            uintptr_t ptrPatchAddr = 0;
            IconAroundStubPage* matchedOurs = nullptr;

            mode = hooks::inspectTargetDetour<IconAroundStubPage>(
                target, kOrigPrologue, sizeof(kOrigPrologue), kStubMagic,
                &chainTarget, &ptrPatchAddr, &matchedOurs);
            if (mode == hooks::TargetDetourMode::Invalid) {
                if (log_) log_("[OStimGTA] phone-icon: Rds5EnqueueRead prologue mismatch; keeping stock icon");
                return false;
            }
            if (mode == hooks::TargetDetourMode::AlreadyOurs && matchedOurs) {
                stub = matchedOurs;
                stub->installed = 1;
                publishEnvPtr(kStubEnv, stub);
            } else {
                uint8_t* nearRelay = nullptr;
                if (mode == hooks::TargetDetourMode::PatchNearE9) {
                    nearRelay = static_cast<uint8_t*>(hooks::allocNearExecutablePage(target));
                    if (!nearRelay) return false;
                    const int64_t delta = reinterpret_cast<intptr_t>(nearRelay) - static_cast<intptr_t>(target + 5);
                    if (delta < INT32_MIN || delta > INT32_MAX) {
                        VirtualFree(nearRelay, 0, MEM_RELEASE);
                        return false;
                    }
                }
                if (!stub) {
                    stub = static_cast<IconAroundStubPage*>(
                        VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                    if (!stub) {
                        if (nearRelay) VirtualFree(nearRelay, 0, MEM_RELEASE);
                        return false;
                    }
                    buildIconAroundStub(stub, kStubMagic, target, kOrigPrologue, sizeof(kOrigPrologue), chainTarget);
                    FlushInstructionCache(GetCurrentProcess(), stub, 0x1000);
                    RtlAddFunctionTable(&stub->rf, 1, reinterpret_cast<DWORD64>(stub));
                    publishEnvPtr(kStubEnv, stub);
                }

                hooks::PreparedPatch plan{};
                hooks::finalizePatchPlan(mode, target, sizeof(kOrigPrologue), ptrPatchAddr, nearRelay,
                                         reinterpret_cast<uint64_t>(stub->stub), plan);
                if (plan.kind == hooks::PatchKind::AtomicPtr64) {
                    if (!hooks::applyAtomicPtr64(plan.patchAddr, plan.ptrVal)) return false;
                    stub->installed = 1;
                } else if (plan.kind == hooks::PatchKind::WriteCode) {
                    hooks::pose_hook::CodePatch cp{plan.patchAddr, plan.bytes, plan.len, plan.guardLen};
                    bool applied[1]{};
                    int res = -2;
                    for (int att = 0; att < 24 && res == -2; ++att) {
                        res = hooks::pose_hook::patchCodeBatchSuspended(&cp, 1, applied);
                        if (res == -2) SwitchToThread();
                    }
                    if (res < 0 || !applied[0]) {
                        if (log_) log_("[OStimGTA] phone-icon: suspended patch failed; keeping stock icon");
                        return false;
                    }
                    stub->installed = 1;
                } else {
                    return false;
                }
            }
        }

        arena_->stub = stub;
        arena_->ready.store(1u, std::memory_order_release);
        InterlockedExchangePointer(&stub->activeHook, reinterpret_cast<void*>(&hookRds5EnqueueRead));
        installed_.store(true, std::memory_order_release);

        if (log_) {
            char msg[224];
            std::snprintf(msg, sizeof(msg),
                          "[OStimGTA] phone-icon: Tribute logo active via RDS5 (key=0x%016llX voff=0x%llX gpuFn=0x%llX parsed=%d hits=%u)",
                          static_cast<unsigned long long>(kCustomIconTexKey),
                          static_cast<unsigned long long>(slot.virtualOff),
                          static_cast<unsigned long long>(fnGpuDst),
                          parsed ? 1 : 0,
                          arena_->hitCount.load(std::memory_order_relaxed));
            log_(msg);
        }
        return true;
    }

    void shutdown(bool processTerminating) {
        if (!installed_.exchange(false, std::memory_order_acq_rel)) return;
        if (!arena_ || !arena_->stub) return;
        // Keep arena_ and iconBc7Buf mapped forever so async DirectStorage reads never fault.
        InterlockedExchangePointer(&arena_->stub->activeHook, nullptr);
        if (processTerminating) return;
        const ULONGLONG t0 = GetTickCount64();
        uint32_t spins = 0;
        while (InterlockedCompareExchange(&arena_->stub->inFlight, 0, 0) > 0 &&
               (GetTickCount64() - t0) < 1000ULL) {
            if (spins < 256u) { ++spins; SwitchToThread(); }
            else { Sleep(1); }
        }
    }

    bool isReady() const {
        return installed_.load(std::memory_order_acquire) &&
               arena_ != nullptr &&
               arena_->ready.load(std::memory_order_acquire) != 0u;
    }

    uint64_t homeAppIconTexKey() const {
        return isReady() ? kCustomIconTexKey : kTexHomeAppIconFallback;
    }

    // Configures optional verified unused 128x128 BC7 portrait texture keys from OStimGTA/portraits/slots.ini.
    // Every key is validated read-only against data\ttdb\ui\ttdb_ui.ttpf before entering the redirect table.
    size_t configurePortraitSlotsFromIni(const std::string& iniPath) {
        if (!isReady() || !arena_) return 0;
        const std::vector<uint64_t> candKeys = parsePortraitSlotKeysIni(iniPath);
        if (candKeys.empty()) return 0;

        std::vector<std::pair<uint64_t, TtdbSlotLocation>> resolved;
        if (!locateTtdbPortraitSlots(candKeys, resolved) || resolved.empty()) return 0;

        const size_t n = std::min(resolved.size(), kMaxPortraitSlots);
        for (size_t i = 0; i < n; ++i) {
            auto& slot = arena_->portraitSlots[i];
            slot.texKey = resolved[i].first;
            slot.virtualOff.store(resolved[i].second.virtualOff, std::memory_order_release);
            slot.contactId.store(0u, std::memory_order_release);
            slot.active.store(0u, std::memory_order_release);
        }
        arena_->portraitSlotCount.store(static_cast<uint32_t>(n), std::memory_order_release);
        if (log_) {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "[OStimGTA] phone-icon: registered %zu verified ttdb_ui portrait redirect slots", n);
            log_(msg);
        }
        return n;
    }

    // Binds a 16 KiB 128x128 BC7 portrait buffer to a contact ID and returns its ttdb_ui texture key (or 0 if no free slot).
    uint64_t bindContactPortrait(uint32_t contactId, const uint8_t* bc7Bytes) {
        if (!isReady() || !arena_ || contactId == 0u || !bc7Bytes) return 0ULL;
        const uint32_t n = std::min<uint32_t>(arena_->portraitSlotCount.load(std::memory_order_acquire),
                                              static_cast<uint32_t>(kMaxPortraitSlots));
        if (n == 0u) return 0ULL;
        uint32_t freeIdx = n;
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t cid = arena_->portraitSlots[i].contactId.load(std::memory_order_acquire);
            if (cid == contactId) {
                freeIdx = i;
                break;
            }
            if (cid == 0u && freeIdx == n) freeIdx = i;
        }
        if (freeIdx >= n) return 0ULL;
        auto& slot = arena_->portraitSlots[freeIdx];
        slot.active.store(0u, std::memory_order_release);
        std::memcpy(slot.bc7Buf, bc7Bytes, kIconUncompSize);
        slot.contactId.store(contactId, std::memory_order_release);
        slot.active.store(1u, std::memory_order_release);
        return slot.texKey;
    }

    void unbindContactPortrait(uint32_t contactId) {
        if (!arena_ || contactId == 0u) return;
        const uint32_t n = std::min<uint32_t>(arena_->portraitSlotCount.load(std::memory_order_acquire),
                                              static_cast<uint32_t>(kMaxPortraitSlots));
        for (uint32_t i = 0; i < n; ++i) {
            if (arena_->portraitSlots[i].contactId.load(std::memory_order_acquire) == contactId) {
                arena_->portraitSlots[i].active.store(0u, std::memory_order_release);
                arena_->portraitSlots[i].contactId.store(0u, std::memory_order_release);
            }
        }
    }

    uint64_t portraitTexKeyForContact(uint32_t contactId) const {
        if (!isReady() || !arena_ || contactId == 0u) return 0ULL;
        const uint32_t n = std::min<uint32_t>(arena_->portraitSlotCount.load(std::memory_order_acquire),
                                              static_cast<uint32_t>(kMaxPortraitSlots));
        for (uint32_t i = 0; i < n; ++i) {
            if (arena_->portraitSlots[i].active.load(std::memory_order_acquire) != 0u &&
                arena_->portraitSlots[i].contactId.load(std::memory_order_acquire) == contactId) {
                return arena_->portraitSlots[i].texKey;
            }
        }
        return 0ULL;
    }

    size_t availablePortraitSlotCount() const {
        if (!isReady() || !arena_) return 0;
        return std::min<size_t>(arena_->portraitSlotCount.load(std::memory_order_acquire), kMaxPortraitSlots);
    }

private:
    static constexpr uint32_t kArenaMagic   = 0x4F49434Eu;  // "OICN"
    static constexpr uint32_t kArenaVersion = 3u;
    static constexpr const char* kArenaEnv  = "__OSTIMGTA_PHONE_ICON_ARENA_V3";

    static void publishEnvPtr(const char* name, const void* p) {
        char buf[48] = {};
        std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(p)));
        SetEnvironmentVariableA(name, buf);
    }

    static IconAroundStubPage* findExistingStub(const char* envName, uint64_t magic, uintptr_t target) {
        char buf[48] = {};
        const DWORD n = GetEnvironmentVariableA(envName, buf, static_cast<DWORD>(sizeof(buf)));
        if (n == 0 || n >= sizeof(buf)) return nullptr;
        const uintptr_t addr = static_cast<uintptr_t>(_strtoui64(buf, nullptr, 16));
        IconAroundStubPage probe{};
        if (addr < 0x10000 || !hooks::isReadable(addr, sizeof(probe)) ||
            !hooks::guardedPeek(addr, &probe, sizeof(probe))) {
            return nullptr;
        }
        return (probe.magic == magic && probe.target == target) ? reinterpret_cast<IconAroundStubPage*>(addr) : nullptr;
    }

    static void buildIconAroundStub(IconAroundStubPage* h, uint64_t magic,
                                    uintptr_t target, const uint8_t* prologue, size_t prologueLen,
                                    uint64_t chainTarget) {
        std::memset(h, 0, sizeof(*h));
        h->magic  = magic;
        h->target = target;
        std::memcpy(h->saved, prologue, prologueLen);

        uint8_t* t = h->trampCode;
        if (chainTarget != 0) {
            hooks::pose_hook::emitBytes(t, {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
            std::memcpy(t, &chainTarget, 8);
        } else {
            std::memcpy(t, h->saved, prologueLen);
            t += prologueLen;
            hooks::pose_hook::emitBytes(t, {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
            const uint64_t resumeAddr = target + prologueLen;
            std::memcpy(t, &resumeAddr, 8);
        }
        h->tramp = reinterpret_cast<uint64_t>(h->trampCode);

        // 5-arg x64 around-hook wrapper (uniform frame sub rsp, 0x38; 16-byte aligned at call site):
        //   Caller stack arg5 sits at [rsp+0x28+0x38] = [rsp+0x60]; forward to callee [rsp+0x20].
        uint8_t* p = h->stub;
        hooks::pose_hook::emitBytes(p, {0x48, 0x83, 0xEC, 0x38});
        hooks::pose_hook::emitBytes(p, {0xF0, 0xFF, 0x05}); hooks::pose_hook::emitRel32(p, &h->inFlight);
        hooks::pose_hook::emitBytes(p, {0x48, 0x8B, 0x05}); hooks::pose_hook::emitRel32(p, &h->activeHook);
        hooks::pose_hook::emitBytes(p, {0x48, 0x85, 0xC0, 0x74});
        uint8_t* jzDisp = p++;
        hooks::pose_hook::emitBytes(p, {
            0x4C, 0x8B, 0x54, 0x24, 0x60, 0x4C, 0x89, 0x54, 0x24, 0x20,  // arg5
            0xFF, 0xD0
        });
        hooks::pose_hook::emitBytes(p, {0xF0, 0xFF, 0x0D}); hooks::pose_hook::emitRel32(p, &h->inFlight);
        hooks::pose_hook::emitBytes(p, {0x48, 0x83, 0xC4, 0x38, 0xC3});
        *jzDisp = static_cast<uint8_t>(p - (jzDisp + 1));
        hooks::pose_hook::emitBytes(p, {0xF0, 0xFF, 0x0D}); hooks::pose_hook::emitRel32(p, &h->inFlight);
        hooks::pose_hook::emitBytes(p, {0x48, 0x83, 0xC4, 0x38});
        hooks::pose_hook::emitBytes(p, {0xFF, 0x25}); hooks::pose_hook::emitRel32(p, &h->tramp);

        // UNWIND_INFO: Version=1, Flags=0, PrologSize=4, CountOfCodes=1: UWOP_ALLOC_SMALL 0x38 @4 -> (0x38-8)/8=6 -> 0x62
        const uint8_t uw[8] = {0x01, 0x04, 0x01, 0x00, 0x04, 0x62, 0x00, 0x00};
        std::memcpy(h->unwind, uw, sizeof(uw));

        const uintptr_t base = reinterpret_cast<uintptr_t>(h);
        h->rf.BeginAddress = static_cast<DWORD>(reinterpret_cast<uintptr_t>(h->stub) - base);
        h->rf.EndAddress   = static_cast<DWORD>(reinterpret_cast<uintptr_t>(p) - base);
        h->rf.UnwindData   = static_cast<DWORD>(reinterpret_cast<uintptr_t>(h->unwind) - base);
    }

    bool ensurePersistentArena() {
        if (arena_) return true;
        char buf[48] = {};
        const DWORD n = GetEnvironmentVariableA(kArenaEnv, buf, static_cast<DWORD>(sizeof(buf)));
        if (n > 0 && n < sizeof(buf)) {
            const uintptr_t addr = static_cast<uintptr_t>(_strtoui64(buf, nullptr, 16));
            uint32_t hdr[2] = {};
            if (addr >= 0x10000 && hooks::isReadable(addr, sizeof(PhoneIconArena)) &&
                hooks::guardedPeek(addr, hdr, sizeof(hdr)) &&
                hdr[0] == kArenaMagic && hdr[1] == kArenaVersion) {
                arena_ = reinterpret_cast<PhoneIconArena*>(addr);
                return true;
            }
        }
        auto* p = static_cast<PhoneIconArena*>(
            VirtualAlloc(nullptr, sizeof(PhoneIconArena), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!p) return false;
        p->magic   = kArenaMagic;
        p->version = kArenaVersion;
        publishEnvPtr(kArenaEnv, p);
        arena_ = p;
        return true;
    }

    static bool tryReadRdsMetaSeh(const void* rdsFileObj, uint64_t& outUncompSize,
                                  const void*& outChunkTable, uint32_t& outNumChunks) {
        outUncompSize = 0;
        outChunkTable = nullptr;
        outNumChunks  = 0;
        if (!rdsFileObj) return false;
        __try {
            const auto* base = reinterpret_cast<const uint8_t*>(rdsFileObj);
            outUncompSize = *reinterpret_cast<const uint64_t*>(base + 0x08);
            outChunkTable = *reinterpret_cast<const void* const*>(base + 0x20);
            outNumChunks  = *reinterpret_cast<const uint32_t*>(base + 0x28);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool enqueueMemoryIconRequestSeh(void* queueObj, uintptr_t fnLookupGpuDst,
                                            void* iconBc7Buf, void* iconDst,
                                            uint32_t byteSize, bool& outUsedGpu) {
        outUsedGpu = false;
        if (!queueObj || !iconBc7Buf || !iconDst) return false;
        __try {
            void* gpuRes = nullptr;
            if (fnLookupGpuDst) {
                using FnLookupGpu = void*(__fastcall*)(void*);
                gpuRes = reinterpret_cast<FnLookupGpu>(fnLookupGpuDst)(iconDst);
            }
            outUsedGpu = (gpuRes != nullptr);
            DStorageRequestXbox req = buildMemoryIconDStorageRequest(iconBc7Buf, iconDst, gpuRes, byteSize);
            void* dsQueue = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(queueObj) + 0x18);
            if (!dsQueue) return false;
            void** vtbl = *reinterpret_cast<void***>(dsQueue);
            if (!vtbl || !vtbl[3]) return false;
            using FnEnqueue = void(__fastcall*)(void*, const DStorageRequestXbox*);
            reinterpret_cast<FnEnqueue>(vtbl[3])(dsQueue, &req);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static uint32_t __fastcall hookRds5EnqueueRead(
        void* rdsFileObj, void* queueObj, uint64_t virtualOff, void* dstBuf, uint64_t byteSize) {
        auto& self = instance();
        using FnOrig = uint32_t(__fastcall*)(void*, void*, uint64_t, void*, uint64_t);
        PhoneIconArena* ar = self.arena_;
        if (!ar || !ar->stub) return 0u;
        auto orig = reinterpret_cast<FnOrig>(ar->stub->tramp);

        if (rdsFileObj != nullptr && queueObj != nullptr && dstBuf != nullptr &&
            self.installed_.load(std::memory_order_acquire) &&
            ar->ready.load(std::memory_order_acquire) != 0u &&
            byteSize >= kIconUncompSize && byteSize <= 0x20000000ULL) {
            // Find matching 16 KiB redirected slot (Home App icon first, then active contact portrait slots)
            uint64_t matchedVOff = 0ULL;
            uint8_t* matchedBuf  = nullptr;
            bool     isHomeIcon  = false;
            const uint64_t homeVOff = ar->targetVirtualOff.load(std::memory_order_relaxed);
            if (virtualOff <= homeVOff && (homeVOff - virtualOff) <= (byteSize - kIconUncompSize)) {
                matchedVOff = homeVOff;
                matchedBuf  = ar->iconBc7Buf;
                isHomeIcon  = true;
            } else {
                const uint32_t pCnt = std::min<uint32_t>(
                    ar->portraitSlotCount.load(std::memory_order_acquire),
                    static_cast<uint32_t>(kMaxPortraitSlots));
                for (uint32_t pi = 0; pi < pCnt; ++pi) {
                    if (ar->portraitSlots[pi].active.load(std::memory_order_acquire) == 0u) continue;
                    const uint64_t pv = ar->portraitSlots[pi].virtualOff.load(std::memory_order_relaxed);
                    if (pv != 0ULL && virtualOff <= pv && (pv - virtualOff) <= (byteSize - kIconUncompSize)) {
                        matchedVOff = pv;
                        matchedBuf  = ar->portraitSlots[pi].bc7Buf;
                        break;
                    }
                }
            }

            if (matchedBuf != nullptr) {
                uint64_t rdsUncompSize = 0;
                const void* chunkTable = nullptr;
                uint32_t nChunks = 0;
                if (tryReadRdsMetaSeh(rdsFileObj, rdsUncompSize, chunkTable, nChunks) &&
                    chunkTable != nullptr &&
                    rdsUncompSize == ar->targetUncompSize.load(std::memory_order_relaxed) &&
                    nChunks == ar->targetNumChunks.load(std::memory_order_relaxed)) {
                    uint32_t total = 0u;
                    auto* dstBytes = reinterpret_cast<uint8_t*>(dstBuf);

                    // 1. Leading slice before redirected slot
                    if (virtualOff < matchedVOff) {
                        total += orig(rdsFileObj, queueObj, virtualOff, dstBytes, matchedVOff - virtualOff);
                    }

                    // 2. Target 16 KiB slice -> uncompressed memory-source DirectStorage request
                    const uint64_t relOff = matchedVOff - virtualOff;
                    uint8_t* iconDst = dstBytes + relOff;
                    bool usedGpu = false;
                    if (enqueueMemoryIconRequestSeh(queueObj, ar->fnLookupGpuDst, matchedBuf,
                                                    iconDst, kIconUncompSize, usedGpu)) {
                        total += 1u;
                        if (isHomeIcon) {
                            const uint32_t hit = ar->hitCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
                            if (hit == 1u && self.log_) {
                                char msg[192];
                                std::snprintf(msg, sizeof(msg),
                                              "[OStimGTA] phone-icon: redirected ttdb_ui.ttpf RDS5 read (voff=0x%llX gpu=%d) to Tribute BC7 logo",
                                              static_cast<unsigned long long>(matchedVOff),
                                              usedGpu ? 1 : 0);
                                self.log_(msg);
                            }
                        }
                    } else {
                        total += orig(rdsFileObj, queueObj, matchedVOff, iconDst, kIconUncompSize);
                    }

                    // 3. Trailing slice after redirected slot
                    const uint64_t reqEnd   = virtualOff + byteSize;
                    const uint64_t afterOff = matchedVOff + kIconUncompSize;
                    if (reqEnd > afterOff) {
                        total += orig(rdsFileObj, queueObj, afterOff,
                                      dstBytes + (afterOff - virtualOff), reqEnd - afterOff);
                    }
                    return total;
                }
            }
        }
        return orig(rdsFileObj, queueObj, virtualOff, dstBuf, byteSize);
    }

    static bool tryParseTtdbPath(const std::wstring& path, TtdbSlotLocation& out) {
        if (path.empty()) return false;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return false;
        const uint64_t fsz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        return parseTtdbSlotFromStream(f, fsz, kCustomIconTexKey, out);
    }

    static std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return {};
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (n <= 0) return {};
        std::wstring out(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
        return out;
    }

    static bool locateTtdbIconSlot(TtdbSlotLocation& out) {
        // 1. Relative to current working directory
        wchar_t cwd[MAX_PATH] = {};
        if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0) {
            std::wstring p = std::wstring(cwd) + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
            if (tryParseTtdbPath(p, out)) return true;
        }
        // 2. VODKA launcher-config.json "gameDir"
        wchar_t appData[MAX_PATH] = {};
        if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH) > 0) {
            std::wstring cfgPath = std::wstring(appData) + L"\\app.skuza.vodka\\launcher-config.json";
            std::ifstream f(cfgPath);
            if (f.is_open()) {
                std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                const size_t kPos = json.find("\"gameDir\"");
                if (kPos != std::string::npos) {
                    const size_t col = json.find(':', kPos + 9);
                    const size_t q1  = (col != std::string::npos) ? json.find('"', col + 1) : std::string::npos;
                    if (q1 != std::string::npos) {
                        std::string rawDir;
                        for (size_t i = q1 + 1; i < json.size(); ++i) {
                            char c = json[i];
                            if (c == '\\' && i + 1 < json.size()) { rawDir.push_back(json[++i]); continue; }
                            if (c == '"') break;
                            rawDir.push_back(c);
                        }
                        std::wstring p = utf8ToWide(rawDir) + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
                        if (tryParseTtdbPath(p, out)) return true;
                    }
                }
            }
        }
        return false;
    }

    static bool tryParseTtdbPortraitSlotsPath(
        const std::wstring& path, const std::vector<uint64_t>& keys,
        std::vector<std::pair<uint64_t, TtdbSlotLocation>>& out) {
        if (path.empty() || keys.empty()) return false;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return false;
        const uint64_t fsz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        return parseTtdbSlotsFromStream(f, fsz, keys, out) > 0;
    }

    static bool locateTtdbPortraitSlots(
        const std::vector<uint64_t>& keys,
        std::vector<std::pair<uint64_t, TtdbSlotLocation>>& out) {
        wchar_t cwd[MAX_PATH] = {};
        if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0) {
            std::wstring p = std::wstring(cwd) + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
            if (tryParseTtdbPortraitSlotsPath(p, keys, out)) return true;
        }
        wchar_t appData[MAX_PATH] = {};
        if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH) > 0) {
            std::wstring cfgPath = std::wstring(appData) + L"\\app.skuza.vodka\\launcher-config.json";
            std::ifstream f(cfgPath);
            if (f.is_open()) {
                std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                const size_t kPos = json.find("\"gameDir\"");
                if (kPos != std::string::npos) {
                    const size_t col = json.find(':', kPos + 9);
                    const size_t q1  = (col != std::string::npos) ? json.find('"', col + 1) : std::string::npos;
                    if (q1 != std::string::npos) {
                        std::string rawDir;
                        for (size_t i = q1 + 1; i < json.size(); ++i) {
                            char c = json[i];
                            if (c == '\\' && i + 1 < json.size()) { rawDir.push_back(json[++i]); continue; }
                            if (c == '"') break;
                            rawDir.push_back(c);
                        }
                        std::wstring p = utf8ToWide(rawDir) + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
                        if (tryParseTtdbPortraitSlotsPath(p, keys, out)) return true;
                    }
                }
            }
        }
        return false;
    }

    PhoneIconArena*    arena_ = nullptr;
    IconLogFn          log_   = nullptr;
    std::atomic<bool>  installed_{false};
};

#endif  // !OSTIM_PENGVIN && !OSTIM_PHONE_ICON_TEST_ONLY

}  // namespace ostim::phone_icon
