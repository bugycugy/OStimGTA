// src/oanim.h — Binary .oanim v1/v2 animation format loader, SLERP sampler, annotation collector & cache.
//
// Binary .oanim v1/v2 Layout (little-endian; v2 only adds spine0Off to every frame record):
//   [0..47]   OAnimHeader (48 bytes, Python struct: "<4sIIffIHHf4I")
//               magic[4]         = "OANM"
//               version          = 1 or 2 (uint32_t)
//               flags            = bit0: hasRootTranslation (OANIM_FLAG_ROOT_MOTION),
//                                  bit1: looping (OANIM_FLAG_LOOPING) (uint32_t)
//               duration         = clip duration in seconds (float)
//               fps              = sample rate, e.g. 30.0f (float)
//               numFrames        = frame count (>= 1) (uint32_t)
//               numBones         = bone track count (<= 56) (uint16_t)
//               numAnnotations   = timed annotation count (uint16_t)
//               skyPelvisHeight  = source skeleton pelvis height in meters (~0.981864f) (float)
//               reserved[4]      = 4x uint32_t (zero)
//   [48..]    uint32_t boneSlots[numBones]  (each value in 0..55 = OAnimSlot)
//   [...]     OAnimFrame[numFrames]:
//               float   rootPos[3]            (character-space pelvis offset in meters: +X right, +Y fwd, +Z up)
//               float   rootRotDelta[4]       (xyzw unit quat delta in character space)
//               float   spine0Off[3]          (v2 ONLY: Spine0 minus Pelvis world position, char space, meters;
//                                              v1 clips lack it and the runtime estimates it from rotations)
//               int16_t qDelta[numBones][4]   (xyzw unit quat delta quantized by * 32767.0f)
//   [...]     Annotations[numAnnotations]:
//               float    time                 (seconds)
//               uint16_t textLen              (UTF-8 byte length)
//               char     text[textLen]        (not null-terminated in file)
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ostim {

// ============================================================================
//  Canonical 56-Slot Retargeting Skeleton (0..55)
// ============================================================================
enum OAnimSlot : uint32_t {
    SLOT_PELVIS      = 0,
    SLOT_SPINE0      = 1,
    SLOT_SPINE1      = 2,
    SLOT_SPINE2      = 3,
    SLOT_NECK        = 4,
    SLOT_HEAD        = 5,

    SLOT_L_CLAVICLE  = 6,
    SLOT_L_UPPERARM  = 7,
    SLOT_L_FOREARM   = 8,
    SLOT_L_HAND      = 9,

    SLOT_R_CLAVICLE  = 10,
    SLOT_R_UPPERARM  = 11,
    SLOT_R_FOREARM   = 12,
    SLOT_R_HAND      = 13,

    SLOT_L_THIGH     = 14,
    SLOT_L_CALF      = 15,
    SLOT_L_FOOT      = 16,
    SLOT_L_TOE0      = 17,

    SLOT_R_THIGH     = 18,
    SLOT_R_CALF      = 19,
    SLOT_R_FOOT      = 20,
    SLOT_R_TOE0      = 21,

    // Left fingers (22..36)
    SLOT_L_THUMB0    = 22,
    SLOT_L_THUMB1    = 23,
    SLOT_L_THUMB2    = 24,
    SLOT_L_INDEX0    = 25,
    SLOT_L_INDEX1    = 26,
    SLOT_L_INDEX2    = 27,
    SLOT_L_MIDDLE0   = 28,
    SLOT_L_MIDDLE1   = 29,
    SLOT_L_MIDDLE2   = 30,
    SLOT_L_RING0     = 31,
    SLOT_L_RING1     = 32,
    SLOT_L_RING2     = 33,
    SLOT_L_PINKY0    = 34,
    SLOT_L_PINKY1    = 35,
    SLOT_L_PINKY2    = 36,

    // Right fingers (37..51)
    SLOT_R_THUMB0    = 37,
    SLOT_R_THUMB1    = 38,
    SLOT_R_THUMB2    = 39,
    SLOT_R_INDEX0    = 40,
    SLOT_R_INDEX1    = 41,
    SLOT_R_INDEX2    = 42,
    SLOT_R_MIDDLE0   = 43,
    SLOT_R_MIDDLE1   = 44,
    SLOT_R_MIDDLE2   = 45,
    SLOT_R_RING0     = 46,
    SLOT_R_RING1     = 47,
    SLOT_R_RING2     = 48,
    SLOT_R_PINKY0    = 49,
    SLOT_R_PINKY1    = 50,
    SLOT_R_PINKY2    = 51,

    // Secondary anatomy (52..55)
    SLOT_L_BREAST    = 52,
    SLOT_R_BREAST    = 53,
    SLOT_L_BUTT      = 54,
    SLOT_R_BUTT      = 55,

    SLOT_COUNT       = 56,
};

constexpr uint32_t OANIM_FLAG_ROOT_MOTION  = 1u << 0;  // bit 0: hasRootTranslation
constexpr uint32_t OANIM_FLAG_LOOPING      = 1u << 1;  // bit 1: looping
constexpr uint32_t kOAnimFlagHasRootMotion = OANIM_FLAG_ROOT_MOTION;
constexpr uint32_t kOAnimFlagLooping       = OANIM_FLAG_LOOPING;

constexpr uint32_t kOAnimVersionSpine0Off = 2u;  // frame records carry spine0Off[3]
constexpr bool isSupportedOAnimVersion(uint32_t v) { return v == 1u || v == kOAnimVersionSpine0Off; }

// Source rig tag stored in OAnimHeader::reserved[0] (0 = Skyrim or legacy untagged clip)
enum OAnimSourceRig : uint32_t {
    OANIM_RIG_SKYRIM   = 0u,
    OANIM_RIG_SIMS4_WW = 1u,
    OANIM_RIG_VAM      = 2u,
    OANIM_RIG_SLAL     = 3u,
};

#pragma pack(push, 1)
struct OAnimHeader {
    char     magic[4];         // "OANM"
    uint32_t version;          // 1 or 2 (kOAnimVersionSpine0Off)
    uint32_t flags;            // bit 0 = hasRootTranslation, bit 1 = looping
    float    duration;         // seconds
    float    fps;              // 30.0f
    uint32_t numFrames;        // >= 1
    uint16_t numBones;         // <= 56
    uint16_t numAnnotations;   // timed annotation count
    float    skyPelvisHeight;  // ~0.981864f
    uint32_t reserved[4];      // 0, 0, 0, 0
};
#pragma pack(pop)
static_assert(sizeof(OAnimHeader) == 48, "OAnimHeader must be 48 bytes");

struct OAnimAnnotation {
    float       time = 0.0f;
    std::string text;
};

struct SampledPose {
    static constexpr uint32_t kSlotCount = SLOT_COUNT;
    float   rootPos[3]      = {0.0f, 0.0f, 0.0f};
    float   rootRotDelta[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float   qDelta[SLOT_COUNT][4];
    uint8_t hasSlot[SLOT_COUNT];
    float    spine0Off[3]   = {0.0f, 0.0f, 0.0f};  // valid only when hasSpine0Off (v2 clips)
    bool     hasSpine0Off   = false;
    uint32_t sourceRig      = OANIM_RIG_SKYRIM;

    SampledPose() {
        for (uint32_t i = 0; i < SLOT_COUNT; ++i) {
            qDelta[i][0] = 0.0f;
            qDelta[i][1] = 0.0f;
            qDelta[i][2] = 0.0f;
            qDelta[i][3] = 1.0f;
            hasSlot[i]   = 0;
        }
    }
};

// Lightweight body-only pose (slots 0..21: pelvis..toes, ~404 B vs 984 B for SampledPose).
// Used by Contact IK partner sampling to shrink worker-thread stack and skip 34 finger/anatomy SLERPs.
struct ContactPose {
    static constexpr uint32_t kSlotCount = 22u;
    float   rootPos[3]      = {0.0f, 0.0f, 0.0f};
    float   rootRotDelta[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float   qDelta[kSlotCount][4];
    uint8_t hasSlot[kSlotCount];
    float    spine0Off[3]   = {0.0f, 0.0f, 0.0f};  // valid only when hasSpine0Off (v2 clips)
    bool     hasSpine0Off   = false;
    uint32_t sourceRig      = OANIM_RIG_SKYRIM;

    ContactPose() {
        for (uint32_t i = 0; i < kSlotCount; ++i) {
            qDelta[i][0] = 0.0f;
            qDelta[i][1] = 0.0f;
            qDelta[i][2] = 0.0f;
            qDelta[i][3] = 1.0f;
            hasSlot[i]   = 0;
        }
    }
};

// Lightweight quaternion math helpers shared across oanim & skeleton_engine
namespace qmath {

inline void normalize(float q[4]) {
    const float lenSq = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (lenSq < 1e-12f || !std::isfinite(lenSq)) {
        q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
        return;
    }
    const float inv = 1.0f / std::sqrt(lenSq);
    q[0] *= inv; q[1] *= inv; q[2] *= inv; q[3] *= inv;
}

inline void slerp(const float a[4], const float b[4], float t, float out[4]) {
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float b2[4] = {b[0], b[1], b[2], b[3]};
    if (dot < 0.0f) {
        dot = -dot;
        b2[0] = -b2[0]; b2[1] = -b2[1]; b2[2] = -b2[2]; b2[3] = -b2[3];
    }
    if (dot > 0.9995f) {
        out[0] = a[0] + t * (b2[0] - a[0]);
        out[1] = a[1] + t * (b2[1] - a[1]);
        out[2] = a[2] + t * (b2[2] - a[2]);
        out[3] = a[3] + t * (b2[3] - a[3]);
        normalize(out);
        return;
    }
    dot = std::clamp(dot, -1.0f, 1.0f);
    const float theta0    = std::acos(dot);
    const float theta     = theta0 * t;
    const float sinTheta  = std::sin(theta);
    const float sinTheta0 = std::sin(theta0);
    const float s0        = std::cos(theta) - dot * sinTheta / sinTheta0;
    const float s1        = sinTheta / sinTheta0;
    out[0] = s0 * a[0] + s1 * b2[0];
    out[1] = s0 * a[1] + s1 * b2[1];
    out[2] = s0 * a[2] + s1 * b2[2];
    out[3] = s0 * a[3] + s1 * b2[3];
    normalize(out);
}

inline void mul(const float a[4], const float b[4], float out[4]) {
    const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
    const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
    out[0] = aw * bx + ax * bw + ay * bz - az * by;
    out[1] = aw * by - ax * bz + ay * bw + az * bx;
    out[2] = aw * bz + ax * by - ay * bx + az * bw;
    out[3] = aw * bw - ax * bx - ay * by - az * bz;
}

// Sanitizes extreme axial neck twists (e.g. 90-180 deg twists relative to slerp(SPINE2, HEAD, 0.5)
// found in ~751 Skyrim/OStim clips such as OStim2PCowgirlMF_S1_1.oanim) while keeping the neck +Z axis
// mathematically invariant and preserving normal poses untouched.
inline bool sanitizeNeckDelta(const float qSp2[4], const float qNeck[4], const float qHead[4], float outNeck[4]) {
    float qMid[4];
    slerp(qSp2, qHead, 0.5f, qMid);
    const float qMidConj[4] = {-qMid[0], -qMid[1], -qMid[2], qMid[3]};
    float qRel[4];
    mul(qMidConj, qNeck, qRel);
    normalize(qRel);
    if (qRel[3] < 0.0f) {
        qRel[0] = -qRel[0]; qRel[1] = -qRel[1]; qRel[2] = -qRel[2]; qRel[3] = -qRel[3];
    }

    // Swing-twist decomposition around local +Z: qRel = qSwing * qTwistZ
    float tw[4];
    const float twNorm = std::hypot(qRel[2], qRel[3]);
    if (twNorm > 1e-6f) {
        tw[0] = 0.0f; tw[1] = 0.0f; tw[2] = qRel[2] / twNorm; tw[3] = qRel[3] / twNorm;
    } else {
        tw[0] = 0.0f; tw[1] = 0.0f; tw[2] = 0.0f; tw[3] = 1.0f;
    }
    const float twConj[4] = {0.0f, 0.0f, -tw[2], tw[3]};
    float sw[4];
    mul(qRel, twConj, sw);
    normalize(sw);
    if (sw[3] < 0.0f) {
        sw[0] = -sw[0]; sw[1] = -sw[1]; sw[2] = -sw[2]; sw[3] = -sw[3];
    }

    bool modified = false;

    // Zero-pop axial twist attenuation (fades cleanly to 0 between 29 deg and 63 deg so 90 deg and +-180 deg match)
    const float twAng = 2.0f * std::atan2(tw[2], tw[3]);
    const float absTw = std::fabs(twAng);
    if (absTw > 0.20f) {
        const float u      = std::clamp((absTw - 0.50f) / 0.60f, 0.0f, 1.0f);
        const float fade   = 1.0f - u * u * (3.0f - 2.0f * u);
        const float capped = (0.20f + 0.12f * std::tanh((absTw - 0.20f) / 0.25f)) * fade;
        const float newTw  = (twAng >= 0.0f) ? capped : -capped;
        tw[0] = 0.0f; tw[1] = 0.0f; tw[2] = std::sin(0.5f * newTw); tw[3] = std::cos(0.5f * newTw);
        modified = true;
    }

    // Swing safety ceiling (~34.4 deg onset, leaves normal clips completely untouched)
    const float swSn  = std::hypot(sw[0], sw[1]);
    const float swAng = (swSn > 1e-6f) ? (2.0f * std::atan2(swSn, sw[3])) : 0.0f;
    if (swAng > 0.60f) {
        const float newSw = 0.60f + 0.18f * std::tanh((swAng - 0.60f) / 0.30f);
        const float sc    = std::sin(0.5f * newSw) / swSn;
        sw[0] *= sc; sw[1] *= sc; sw[2] = 0.0f; sw[3] = std::cos(0.5f * newSw);
        modified = true;
    }

    if (!modified) {
        std::memcpy(outNeck, qNeck, 16);
        return false;
    }

    float swTw[4];
    mul(sw, tw, swTw);
    mul(qMid, swTw, outNeck);
    normalize(outNeck);
    return true;
}

inline void fromAxisAngle(const float axis[3], float radians, float out[4]) {
    const float half = radians * 0.5f;
    const float s    = std::sin(half);
    out[0] = axis[0] * s;
    out[1] = axis[1] * s;
    out[2] = axis[2] * s;
    out[3] = std::cos(half);
    normalize(out);
}

inline void dequantizeI16Quat(const int16_t src[4], float out[4]) {
    constexpr float kInv = 1.0f / 32767.0f;
    out[0] = static_cast<float>(src[0]) * kInv;
    out[1] = static_cast<float>(src[1]) * kInv;
    out[2] = static_cast<float>(src[2]) * kInv;
    out[3] = static_cast<float>(src[3]) * kInv;
    normalize(out);
}

inline void quantizeI16Quat(const float src[4], int16_t out[4]) {
    for (int i = 0; i < 4; ++i) {
        const float v = std::clamp(src[i], -1.0f, 1.0f) * 32767.0f;
        out[i] = static_cast<int16_t>(std::lround(v));
    }
}

}  // namespace qmath

// ============================================================================
//  OAnimClip — Immutable Loaded Animation Clip (safe to read lock-free on pose thread)
// ============================================================================
struct OAnimClip {
    std::string                  name;
    OAnimHeader                  header{};
    std::vector<uint32_t>        boneSlots;      // size = header.numBones
    std::vector<float>           rootPos;        // size = numFrames * 3
    std::vector<float>           rootRotDelta;   // size = numFrames * 4
    std::vector<float>           spine0Off;      // size = numFrames * 3 (v2), empty = not stored (v1)
    std::vector<int16_t>         qDelta;         // size = numFrames * numBones * 4
    std::vector<OAnimAnnotation> annotations;

    bool valid() const {
        return header.numFrames > 0 && header.numBones <= SLOT_COUNT &&
               boneSlots.size() == header.numBones &&
               rootPos.size() == static_cast<size_t>(header.numFrames) * 3 &&
               rootRotDelta.size() == static_cast<size_t>(header.numFrames) * 4 &&
               (spine0Off.empty() || spine0Off.size() == static_cast<size_t>(header.numFrames) * 3) &&
               qDelta.size() == static_cast<size_t>(header.numFrames) * header.numBones * 4;
    }

    float duration() const { return (header.duration > 1e-4f) ? header.duration : 1.0f; }
    bool  hasRootMotion() const { return (header.flags & OANIM_FLAG_ROOT_MOTION) != 0u; }
    bool  hasSpine0Off() const { return !spine0Off.empty(); }
    bool  isLooping() const { return (header.flags & OANIM_FLAG_LOOPING) != 0u; }
    float skyPelvisHeight() const {
        return (header.skyPelvisHeight > 0.2f && header.skyPelvisHeight < 2.5f)
                   ? header.skyPelvisHeight
                   : 0.981864f;
    }
    uint32_t sourceRig() const {
        if (header.reserved[0] != 0u && header.reserved[0] <= OANIM_RIG_SLAL) {
            return header.reserved[0];
        }
        if (std::fabs(header.skyPelvisHeight - 0.992f) < 0.002f) return OANIM_RIG_SIMS4_WW;
        if (std::fabs(header.skyPelvisHeight - 0.985f) < 0.002f) return OANIM_RIG_VAM;
        return OANIM_RIG_SKYRIM;
    }

    // Computes mean rootPos across all frames so CPed anchors rock-steady at the clip center
    // (eliminates 30Hz SET_ENTITY_COORDS teleport jitter into GTA VI strand-hair / cloth physics).
    void computeMeanRootPos(float out[3]) const {
        out[0] = 0.0f; out[1] = 0.0f; out[2] = skyPelvisHeight();
        if (!valid()) return;
        double sx = 0.0, sy = 0.0, sz = 0.0;
        const uint32_t nf = header.numFrames;
        for (uint32_t f = 0; f < nf; ++f) {
            sx += rootPos[static_cast<size_t>(f) * 3 + 0];
            sy += rootPos[static_cast<size_t>(f) * 3 + 1];
            sz += rootPos[static_cast<size_t>(f) * 3 + 2];
        }
        const double inv = 1.0 / static_cast<double>(nf);
        out[0] = static_cast<float>(sx * inv);
        out[1] = static_cast<float>(sy * inv);
        out[2] = static_cast<float>(sz * inv);
    }

    // Samples the clip at `timeSec` into `out` (SLERP for rotations, LERP for rootPos).
    // Safe to invoke from the SkeletonPose hook thread (zero allocations).
    void sample(float timeSec, SampledPose& out) const {
        sampleInto(timeSec, out, isLooping());
    }

    void sample(float timeSec, SampledPose& out, bool loop) const {
        sampleInto(timeSec, out, loop);
    }

    void sampleContact(float timeSec, ContactPose& out) const {
        sampleInto(timeSec, out, isLooping());
    }

    void sampleContact(float timeSec, ContactPose& out, bool loop) const {
        sampleInto(timeSec, out, loop);
    }

    template <typename PoseT>
    void sampleInto(float timeSec, PoseT& out, bool loop) const {
        if (!valid()) return;

        const uint32_t nFrames = header.numFrames;
        const uint32_t nBones  = header.numBones;
        const float    dur     = duration();

        float t = timeSec;
        if (loop && dur > 1e-5f) {
            t = std::fmod(t, dur);
            if (t < 0.0f) t += dur;
        } else {
            t = std::clamp(t, 0.0f, dur);
        }

        uint32_t f0 = 0;
        uint32_t f1 = 0;
        float    alpha = 0.0f;

        if (nFrames > 1) {
            // Converters sample `nFrames` uniformly across [0, dur] (nFrames - 1 equal intervals,
            // with frame nFrames - 1 sitting at t = dur). Using (t / dur) * (nFrames - 1) eliminates
            // both 1-frame loop-seam stalls and fractional FPS drift.
            const float span = static_cast<float>(nFrames - 1u);
            const float posF = (dur > 1e-5f)
                                   ? ((t / dur) * span)
                                   : (t * ((header.fps > 1e-3f) ? header.fps : 30.0f));
            if (loop) {
                float wrapped = std::fmod(posF, span);
                if (wrapped < 0.0f) wrapped += span;
                f0    = std::min<uint32_t>(static_cast<uint32_t>(wrapped), nFrames - 2u);
                f1    = f0 + 1u;
                alpha = std::clamp(wrapped - static_cast<float>(f0), 0.0f, 1.0f);
            } else {
                const float clamped = std::clamp(posF, 0.0f, span);
                f0    = static_cast<uint32_t>(clamped);
                f1    = std::min<uint32_t>(f0 + 1u, nFrames - 1u);
                alpha = clamped - static_cast<float>(f0);
            }
        }

        const float* p0 = &rootPos[static_cast<size_t>(f0) * 3];
        const float* p1 = &rootPos[static_cast<size_t>(f1) * 3];
        out.rootPos[0] = p0[0] + alpha * (p1[0] - p0[0]);
        out.rootPos[1] = p0[1] + alpha * (p1[1] - p0[1]);
        out.rootPos[2] = p0[2] + alpha * (p1[2] - p0[2]);

        const float* r0 = &rootRotDelta[static_cast<size_t>(f0) * 4];
        const float* r1 = &rootRotDelta[static_cast<size_t>(f1) * 4];
        qmath::slerp(r0, r1, alpha, out.rootRotDelta);

        out.hasSpine0Off = hasSpine0Off();
        out.sourceRig    = sourceRig();
        if (out.hasSpine0Off) {
            const float* s0 = &spine0Off[static_cast<size_t>(f0) * 3];
            const float* s1 = &spine0Off[static_cast<size_t>(f1) * 3];
            for (int k = 0; k < 3; ++k) out.spine0Off[k] = s0[k] + alpha * (s1[k] - s0[k]);
        }

        std::memset(out.hasSlot, 0, sizeof(out.hasSlot));
        const size_t base0 = static_cast<size_t>(f0) * nBones * 4;
        const size_t base1 = static_cast<size_t>(f1) * nBones * 4;

        for (uint32_t b = 0; b < nBones; ++b) {
            const uint32_t slot = boneSlots[b];
            if (slot >= PoseT::kSlotCount) continue;
            float q0[4], q1[4];
            qmath::dequantizeI16Quat(&qDelta[base0 + static_cast<size_t>(b) * 4], q0);
            qmath::dequantizeI16Quat(&qDelta[base1 + static_cast<size_t>(b) * 4], q1);
            qmath::slerp(q0, q1, alpha, out.qDelta[slot]);
            out.hasSlot[slot] = 1;
        }
    }

    // Collects annotations firing in (prevTime, curTime], handling loop wraparound.
    void collectAnnotations(float prevTime, float curTime, bool wrapped,
                            std::vector<std::string>& out) const {
        if (annotations.empty()) return;
        for (const OAnimAnnotation& a : annotations) {
            bool hit = false;
            if (!wrapped) {
                hit = (a.time > prevTime && a.time <= curTime);
            } else {
                hit = (a.time > prevTime || a.time <= curTime);
            }
            if (hit) out.push_back(a.text);
        }
    }

    // Loads a binary .oanim v1 or v2 file from disk with full bounds validation.
    static std::shared_ptr<OAnimClip> loadFromFile(const std::string& path, const std::string& clipName = {}) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) return nullptr;
        const std::streamoff totalSize = f.tellg();
        if (totalSize < static_cast<std::streamoff>(sizeof(OAnimHeader))) return nullptr;
        f.seekg(0, std::ios::beg);

        auto clip = std::make_shared<OAnimClip>();
        clip->name = clipName.empty() ? path : clipName;

        if (!f.read(reinterpret_cast<char*>(&clip->header), sizeof(OAnimHeader))) return nullptr;
        const OAnimHeader& h = clip->header;
        if (std::memcmp(h.magic, "OANM", 4) != 0) return nullptr;
        if (!isSupportedOAnimVersion(h.version)) return nullptr;
        if (h.numFrames == 0u || h.numFrames > 36000u) return nullptr;
        if (h.numBones > SLOT_COUNT) return nullptr;
        if (h.numAnnotations > 8192u) return nullptr;
        if (!std::isfinite(h.duration) || h.duration < 0.0f) return nullptr;
        if (!std::isfinite(h.fps) || h.fps <= 0.0f) return nullptr;

        // Read bone slot table
        clip->boneSlots.resize(h.numBones);
        if (h.numBones > 0) {
            if (!f.read(reinterpret_cast<char*>(clip->boneSlots.data()),
                        static_cast<std::streamsize>(h.numBones * sizeof(uint32_t)))) {
                return nullptr;
            }
            for (uint32_t s : clip->boneSlots) {
                if (s >= SLOT_COUNT) return nullptr;
            }
        }

        // Read frame records
        clip->rootPos.resize(static_cast<size_t>(h.numFrames) * 3);
        clip->rootRotDelta.resize(static_cast<size_t>(h.numFrames) * 4);
        clip->qDelta.resize(static_cast<size_t>(h.numFrames) * h.numBones * 4);
        const bool hasSpineOff = (h.version >= kOAnimVersionSpine0Off);
        if (hasSpineOff) clip->spine0Off.resize(static_cast<size_t>(h.numFrames) * 3);

        for (uint32_t fi = 0; fi < h.numFrames; ++fi) {
            if (!f.read(reinterpret_cast<char*>(&clip->rootPos[static_cast<size_t>(fi) * 3]), 12)) {
                return nullptr;
            }
            if (!f.read(reinterpret_cast<char*>(&clip->rootRotDelta[static_cast<size_t>(fi) * 4]), 16)) {
                return nullptr;
            }
            qmath::normalize(&clip->rootRotDelta[static_cast<size_t>(fi) * 4]);
            if (hasSpineOff) {
                float* so = &clip->spine0Off[static_cast<size_t>(fi) * 3];
                if (!f.read(reinterpret_cast<char*>(so), 12)) return nullptr;
                if (!std::isfinite(so[0]) || !std::isfinite(so[1]) || !std::isfinite(so[2])) return nullptr;
            }
            if (h.numBones > 0) {
                const std::streamsize qBytes = static_cast<std::streamsize>(h.numBones) * 4 * sizeof(int16_t);
                if (!f.read(reinterpret_cast<char*>(&clip->qDelta[static_cast<size_t>(fi) * h.numBones * 4]), qBytes)) {
                    return nullptr;
                }
            }
        }

        // Read timed annotations
        clip->annotations.reserve(h.numAnnotations);
        for (uint32_t ai = 0; ai < h.numAnnotations; ++ai) {
            float ts = 0.0f;
            uint16_t len = 0;
            if (!f.read(reinterpret_cast<char*>(&ts), sizeof(ts))) return nullptr;
            if (!f.read(reinterpret_cast<char*>(&len), sizeof(len))) return nullptr;
            if (len > 1024u) return nullptr;
            std::string txt(len, '\0');
            if (len > 0 && !f.read(txt.data(), len)) return nullptr;
            clip->annotations.push_back({ts, std::move(txt)});
        }

        // Legacy Sims 4 WW clips (reserved[0] == 0, skyPelvisHeight == 0.992):
        // Older packs (e.g. dist WW_Tibo131) used pure M_SKY_BIND (mean clavicle-vs-spine2 yaw ~+0.28),
        // while newer packs converted with _S4_BIND_OVERRIDES (e.g. VODKA WW_Anarcis) have mean ~0.00.
        // Detect _S4_BIND_OVERRIDES from the 4-bone signed rest signature so pure clips are never double-shifted,
        // and upgrade overridden clips losslessly in-memory on load to pure M_SKY_BIND + true Sims 4 spine0Off!
        if (h.reserved[0] == 0u && std::fabs(h.skyPelvisHeight - 0.992f) < 0.002f && clip->valid()) {
            auto findCol = [&](uint32_t slot) -> int {
                for (uint32_t bi = 0; bi < h.numBones; ++bi) {
                    if (clip->boneSlots[bi] == slot) return static_cast<int>(bi);
                }
                return -1;
            };
            const int cSp2 = findCol(SLOT_SPINE2);
            const int cLCl = findCol(SLOT_L_CLAVICLE);
            const int cRCl = findCol(SLOT_R_CLAVICLE);
            const int cNk  = findCol(SLOT_NECK);
            float pureScore = 0.0f;
            int   scoreCnt  = 0;
            if (cSp2 >= 0 && cLCl >= 0 && cRCl >= 0) {
                const uint32_t step = std::max<uint32_t>(1u, h.numFrames / 16u);
                for (uint32_t fi = 0; fi < h.numFrames; fi += step) {
                    float q3[4], qL[4], qR[4];
                    qmath::dequantizeI16Quat(&clip->qDelta[(static_cast<size_t>(fi) * h.numBones + cSp2) * 4], q3);
                    qmath::dequantizeI16Quat(&clip->qDelta[(static_cast<size_t>(fi) * h.numBones + cLCl) * 4], qL);
                    qmath::dequantizeI16Quat(&clip->qDelta[(static_cast<size_t>(fi) * h.numBones + cRCl) * 4], qR);
                    auto rel = [](const float a[4], const float b[4], float out[4]) {
                        // conj(a) * b
                        out[0] =  a[3]*b[0] - a[0]*b[3] - a[1]*b[2] + a[2]*b[1];
                        out[1] =  a[3]*b[1] + a[0]*b[2] - a[1]*b[3] - a[2]*b[0];
                        out[2] =  a[3]*b[2] - a[0]*b[1] + a[1]*b[0] - a[2]*b[3];
                        out[3] =  a[3]*b[3] + a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
                        if (out[3] < 0.0f) { out[0]=-out[0]; out[1]=-out[1]; out[2]=-out[2]; out[3]=-out[3]; }
                    };
                    float rL[4], rR[4];
                    rel(q3, qL, rL);
                    rel(q3, qR, rR);
                    // Pure M_SKY_BIND has rL.z ~ -0.28, rR.z ~ +0.28, rL.y ~ +0.15, rR.y ~ -0.15;
                    // _S4_BIND_OVERRIDES centers all four near 0.00.
                    float s = 0.5f * (-rL[2] + rR[2]) + 0.5f * (rL[1] - rR[1]);
                    if (cNk >= 0) {
                        float qN[4], rN[4];
                        qmath::dequantizeI16Quat(&clip->qDelta[(static_cast<size_t>(fi) * h.numBones + cNk) * 4], qN);
                        rel(q3, qN, rN);
                        s -= 0.5f * rN[0];  // Pure M_SKY_BIND neck has rN.x ~ -0.22 vs ~0.00 under overrides
                    }
                    pureScore += s;
                    ++scoreCnt;
                }
            }
            const float meanPureScore = (scoreCnt > 0) ? (pureScore / static_cast<float>(scoreCnt)) : 0.0f;
            if (meanPureScore < 0.22f) {
                struct LegacyFix { uint32_t slot; float q[4]; };
                static constexpr LegacyFix kFixes[6] = {
                    {SLOT_SPINE0,     {-0.1598925f,  0.0000000f,  0.0000000f, +0.9871344f}},
                    {SLOT_SPINE1,     {-0.1465027f,  0.0000000f,  0.0000000f, +0.9892103f}},
                    {SLOT_SPINE2,     {+0.0575426f,  0.0000000f,  0.0000000f, +0.9983431f}},
                    {SLOT_NECK,       {-0.1819759f,  0.0000000f,  0.0000000f, +0.9833030f}},
                    {SLOT_L_CLAVICLE, {+0.0426588f, +0.1455330f, -0.2780323f, +0.9485243f}},
                    {SLOT_R_CLAVICLE, {+0.0426588f, -0.1455330f, +0.2780323f, +0.9485243f}},
                };
                for (const LegacyFix& fx : kFixes) {
                    const int col = findCol(fx.slot);
                    if (col < 0) continue;
                    float prevQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                    for (uint32_t fi = 0; fi < h.numFrames; ++fi) {
                        int16_t* qp = &clip->qDelta[(static_cast<size_t>(fi) * h.numBones + static_cast<size_t>(col)) * 4];
                        float a[4];
                        qmath::dequantizeI16Quat(qp, a);
                        const float* b = fx.q;
                        float outQ[4] = {
                            a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                            a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                            a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
                        };
                        qmath::normalize(outQ);
                        if (fi > 0 && (outQ[0]*prevQ[0] + outQ[1]*prevQ[1] + outQ[2]*prevQ[2] + outQ[3]*prevQ[3]) < 0.0f) {
                            outQ[0] = -outQ[0]; outQ[1] = -outQ[1]; outQ[2] = -outQ[2]; outQ[3] = -outQ[3];
                        }
                        std::memcpy(prevQ, outQ, 16);
                        qmath::quantizeI16Quat(outQ, qp);
                    }
                }
            }
            // Replace synthetic Skyrim spine0Off (y ~ -0.075m) with true Sims 4 pelvis -> spine0 vector (0, 0, +0.11702m)
            if (hasSpineOff) {
                for (uint32_t fi = 0; fi < h.numFrames; ++fi) {
                    const float* q = &clip->rootRotDelta[static_cast<size_t>(fi) * 4];
                    constexpr float L = 0.117020f;
                    const float x = q[0], y = q[1], z = q[2], w = q[3];
                    float* so = &clip->spine0Off[static_cast<size_t>(fi) * 3];
                    so[0] = L * (2.0f * (x * z + w * y));
                    so[1] = L * (2.0f * (y * z - w * x));
                    so[2] = L * (1.0f - 2.0f * (x * x + y * y));
                }
            }
            clip->header.reserved[0] = OANIM_RIG_SIMS4_WW;
        }

        // Sanitize extreme axial neck twists relative to slerp(SPINE2, HEAD, 0.5) on load.
        // Only writes back column SLOT_NECK if at least one frame needed adjustment.
        if (clip->valid()) {
            auto findCol = [&](uint32_t slot) -> int {
                for (uint32_t bi = 0; bi < h.numBones; ++bi) {
                    if (clip->boneSlots[bi] == slot) return static_cast<int>(bi);
                }
                return -1;
            };
            const int cSp2 = findCol(SLOT_SPINE2);
            const int cNk  = findCol(SLOT_NECK);
            const int cHd  = findCol(SLOT_HEAD);
            if (cSp2 >= 0 && cNk >= 0 && cHd >= 0) {
                std::vector<float> sanitized(static_cast<size_t>(h.numFrames) * 4);
                bool anyModified = false;
                for (uint32_t fi = 0; fi < h.numFrames; ++fi) {
                    const size_t base = static_cast<size_t>(fi) * h.numBones;
                    float q3[4], q4[4], q5[4];
                    qmath::dequantizeI16Quat(&clip->qDelta[(base + static_cast<size_t>(cSp2)) * 4], q3);
                    qmath::dequantizeI16Quat(&clip->qDelta[(base + static_cast<size_t>(cNk))  * 4], q4);
                    qmath::dequantizeI16Quat(&clip->qDelta[(base + static_cast<size_t>(cHd))  * 4], q5);
                    if (qmath::sanitizeNeckDelta(q3, q4, q5, &sanitized[static_cast<size_t>(fi) * 4])) {
                        anyModified = true;
                    }
                }
                if (anyModified) {
                    float prevQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                    for (uint32_t fi = 0; fi < h.numFrames; ++fi) {
                        float* qOut = &sanitized[static_cast<size_t>(fi) * 4];
                        if (fi > 0 && (qOut[0]*prevQ[0] + qOut[1]*prevQ[1] + qOut[2]*prevQ[2] + qOut[3]*prevQ[3]) < 0.0f) {
                            qOut[0] = -qOut[0]; qOut[1] = -qOut[1]; qOut[2] = -qOut[2]; qOut[3] = -qOut[3];
                        }
                        std::memcpy(prevQ, qOut, 16);
                        int16_t* qp = &clip->qDelta[(static_cast<size_t>(fi) * h.numBones + static_cast<size_t>(cNk)) * 4];
                        qmath::quantizeI16Quat(qOut, qp);
                    }
                }
            }
        }

        return clip->valid() ? clip : nullptr;
    }

    // Generates a built-in procedural breathing / gentle sway test pose clip
    // so Phase-1 live skeleton retargeting can be verified even before .oanim assets are converted.
    static std::shared_ptr<OAnimClip> makeBuiltinTestPose() {
        auto clip = std::make_shared<OAnimClip>();
        clip->name = "builtin_test_breathing";
        constexpr uint32_t kFps      = 30;
        constexpr uint32_t kFrames   = 90;  // 3.0s loop
        constexpr float    kDur      = 3.0f;
        constexpr float    kTwoPi    = 6.283185307179586f;

        OAnimHeader& h = clip->header;
        std::memcpy(h.magic, "OANM", 4);
        h.version         = 1u;  // no spine0Off: Spine0 is estimated from rotations (exact for this clip)
        h.flags           = OANIM_FLAG_ROOT_MOTION | OANIM_FLAG_LOOPING;
        h.duration        = kDur;
        h.fps             = static_cast<float>(kFps);
        h.numFrames       = kFrames;
        h.numBones        = 14u;
        h.numAnnotations  = 2u;
        h.skyPelvisHeight = 0.981864f;

        clip->boneSlots = {
            SLOT_PELVIS, SLOT_SPINE0, SLOT_SPINE1, SLOT_SPINE2, SLOT_NECK, SLOT_HEAD,
            SLOT_L_CLAVICLE, SLOT_L_UPPERARM, SLOT_L_FOREARM, SLOT_L_HAND,
            SLOT_R_CLAVICLE, SLOT_R_UPPERARM, SLOT_R_FOREARM, SLOT_R_HAND,
        };

        clip->rootPos.assign(static_cast<size_t>(kFrames) * 3, 0.0f);
        clip->rootRotDelta.resize(static_cast<size_t>(kFrames) * 4);
        clip->qDelta.resize(static_cast<size_t>(kFrames) * h.numBones * 4);

        const float axRight[3] = {1.0f, 0.0f, 0.0f};
        const float axFwd[3]   = {0.0f, 1.0f, 0.0f};
        const float axUp[3]    = {0.0f, 0.0f, 1.0f};

        for (uint32_t fi = 0; fi < kFrames; ++fi) {
            const float phase = (static_cast<float>(fi) / static_cast<float>(kFrames)) * kTwoPi;
            const float s     = std::sin(phase);
            const float c     = std::cos(phase);

            // Subtle vertical breathing motion on pelvis (absolute Z relative to ground Z=0)
            clip->rootPos[fi * 3 + 0] = 0.015f * s;
            clip->rootPos[fi * 3 + 1] = 0.0f;
            clip->rootPos[fi * 3 + 2] = h.skyPelvisHeight + 0.012f * c;

            float qRoot[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            qmath::fromAxisAngle(axUp, 0.04f * s, qRoot);
            std::memcpy(&clip->rootRotDelta[fi * 4], qRoot, 16);

            auto setBone = [&](uint32_t bi, const float axis[3], float rad) {
                float q[4];
                qmath::fromAxisAngle(axis, rad, q);
                qmath::quantizeI16Quat(q, &clip->qDelta[(static_cast<size_t>(fi) * h.numBones + bi) * 4]);
            };

            setBone(0,  axUp,    0.04f * s);             // PELVIS
            setBone(1,  axRight, 0.03f * c);             // SPINE0
            setBone(2,  axRight, 0.06f * c);             // SPINE1
            setBone(3,  axRight, 0.09f * c);             // SPINE2
            setBone(4,  axRight, -0.04f * c);            // NECK
            setBone(5,  axUp,    0.16f * s);             // HEAD gentle look left/right
            setBone(6,  axFwd,   0.05f * c);             // L_CLAVICLE
            setBone(7,  axFwd,   0.45f + 0.08f * s);     // L_UPPERARM raised slightly out
            setBone(8,  axRight, 0.55f + 0.10f * c);     // L_FOREARM bent gently
            setBone(9,  axUp,    0.10f * s);             // L_HAND
            setBone(10, axFwd,  -0.05f * c);             // R_CLAVICLE
            setBone(11, axFwd,  -0.45f - 0.08f * s);     // R_UPPERARM raised slightly out
            setBone(12, axRight, 0.55f + 0.10f * c);     // R_FOREARM bent gently
            setBone(13, axUp,   -0.10f * s);             // R_HAND
        }

        clip->annotations.push_back({0.5f, "OStimTestBeatA"});
        clip->annotations.push_back({2.0f, "OStimTestBeatB"});
        return clip;
    }
};

// ============================================================================
//  OAnimCache — On-Demand LRU Cache (up to 64 clips)
// ============================================================================
class OAnimCache {
public:
    static constexpr size_t kMaxCachedClips = 64;

    void addSearchDir(const std::string& d) {
        if (d.empty()) return;
        std::lock_guard<std::mutex> lk(mtx_);
        std::string s = d;
#ifdef OSTIM_PENGVIN
        for (char& c : s) if (c == '\\') c = '/';
        if (s.back() != '/') s.push_back('/');
#else
        if (s.back() != '\\' && s.back() != '/') s.push_back('\\');
#endif
        if (std::find(searchDirs_.begin(), searchDirs_.end(), s) == searchDirs_.end()) {
            searchDirs_.insert(searchDirs_.begin(), std::move(s));
        }
    }

    void setBaseDirs(const std::string& gameDir, const std::string& dllDir) {
        std::lock_guard<std::mutex> lk(mtx_);
        searchDirs_.clear();
        auto addDir = [&](const std::string& d) {
            if (d.empty()) return;
            std::string s = d;
#ifdef OSTIM_PENGVIN
            for (char& c : s) if (c == '\\') c = '/';
            if (s.back() != '/') s.push_back('/');
#else
            if (s.back() != '\\' && s.back() != '/') s.push_back('\\');
#endif
            searchDirs_.push_back(s);
        };
        if (!gameDir.empty()) {
            addDir(gameDir + "\\mods\\OStimGTA\\animations");
            addDir(gameDir + "\\plugins\\OStimGTA\\animations");
            addDir(gameDir + "\\OStimGTA\\animations");
        }
        if (!dllDir.empty() && dllDir != gameDir) {
            addDir(dllDir + "\\OStimGTA\\animations");
            addDir(dllDir + "\\animations");
        }
        addDir("mods\\OStimGTA\\animations");
        addDir("plugins\\OStimGTA\\animations");
    }

    std::shared_ptr<const OAnimClip> get(const std::string& clipName) {
        if (clipName.empty()) return nullptr;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            auto it = map_.find(clipName);
            if (it != map_.end()) {
                lru_.splice(lru_.begin(), lru_, it->second.lruIt);
                return it->second.clip;
            }
        }

        // Resolve file path across search directories
        std::vector<std::string> candidates;
        const bool hasExt = (clipName.size() >= 6 &&
                             _stricmp(clipName.c_str() + clipName.size() - 6, ".oanim") == 0);
        const std::string fileName = hasExt ? clipName : (clipName + ".oanim");

        if (clipName.find(':') != std::string::npos || clipName.find('\\') != std::string::npos ||
            clipName.find('/') != std::string::npos) {
            candidates.push_back(fileName);
        }
        {
            std::lock_guard<std::mutex> lk(mtx_);
            for (const std::string& dir : searchDirs_) {
                candidates.push_back(dir + fileName);
            }
        }

        std::shared_ptr<OAnimClip> loaded;
        for (const std::string& path : candidates) {
            loaded = OAnimClip::loadFromFile(path, clipName);
            if (loaded) break;
        }
        if (!loaded) return nullptr;

        std::lock_guard<std::mutex> lk(mtx_);
        auto it = map_.find(clipName);
        if (it != map_.end()) {
            lru_.splice(lru_.begin(), lru_, it->second.lruIt);
            return it->second.clip;
        }
        if (lru_.size() >= kMaxCachedClips) {
            const std::string& oldest = lru_.back();
            map_.erase(oldest);
            lru_.pop_back();
        }
        lru_.push_front(clipName);
        map_.emplace(clipName, Entry{loaded, lru_.begin()});
        return loaded;
    }

    // Discovers available .oanim clip names across configured animation directories.
    std::vector<std::string> listAvailableClips() const {
        std::vector<std::string> dirs;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            dirs = searchDirs_;
        }
        std::vector<std::string> found;
        for (const std::string& dir : dirs) {
            const std::string pattern = dir + "*.oanim";
            WIN32_FIND_DATAA fd{};
            HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
                std::string fn(fd.cFileName);
                if (fn.size() > 6) fn.resize(fn.size() - 6);  // strip ".oanim"
                if (std::find(found.begin(), found.end(), fn) == found.end()) {
                    found.push_back(std::move(fn));
                }
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        std::sort(found.begin(), found.end());
        return found;
    }

    size_t cachedCount() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return map_.size();
    }

    void clear() {
        std::lock_guard<std::mutex> lk(mtx_);
        map_.clear();
        lru_.clear();
    }

private:
    struct Entry {
        std::shared_ptr<const OAnimClip> clip;
        std::list<std::string>::iterator lruIt;
    };

    mutable std::mutex                     mtx_;
    std::vector<std::string>               searchDirs_;
    std::list<std::string>                 lru_;
    std::unordered_map<std::string, Entry> map_;
};

}  // namespace ostim
