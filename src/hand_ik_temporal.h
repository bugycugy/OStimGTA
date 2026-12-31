// src/hand_ik_temporal.h — Per-Actor Temporal State, Schmitt-Trigger Hysteresis,
// Lie-Algebra SO(3) One-Euro Delta Filters, Anatomical Total-Angle ROM Guards,
// and Energy-Budgeted Soft Compliance ("Graceful Penetration Fallback").
//
// Design guarantees:
//   - Zero heap allocations, pure POD, stack-tiny, lock-free (safe for worker pose threads).
//   - Filters ONLY IK correction deltas, NEVER raw authored .oanim motion (0 ms lag on author intent).
//   - Total-angle clinical AAOS ROM bounds (0 deg PIP backward hyperextension!).
//   - Soft compliance gain g(E) = 1 / (1 + (E / E0)^4) gracefully allows minor clipping
//     rather than flailing or twisting limbs into unnatural angles on unresolvable clashes.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "oanim.h"

namespace ostim::skel::handik {

// SO(3) tangent-space One-Euro filter state for a single scene-space IK delta quaternion
struct QuatDeltaFilterState {
    float qPrev[4]    = {0.0f, 0.0f, 0.0f, 1.0f};
    float velMagHat   = 0.0f;  // low-passed angular speed estimate (rad/s)
    bool  initialized = false;
};

// 3D task-space One-Euro filter state (for wrist IK displacement delta)
struct Vec3DeltaFilterState {
    float vPrev[3]    = {0.0f, 0.0f, 0.0f};
    float velMagHat   = 0.0f;  // low-passed linear speed estimate (m/s)
    bool  initialized = false;
};

struct HandTemporalState {
    // Layer 1: Continuous mode weights [FREE, HEEL_SPLAY, PALM_CONTACT, FINGERTIP_ONLY], sum = 1
    float  wMode[4]          = {1.0f, 0.0f, 0.0f, 0.0f};
    float  wBreastCup        = 0.0f;  // smooth [0..1] breast-cupping intent weight
    int8_t lockedTargetBody  = -1;
    int8_t candTargetBody    = -1;
    float  candBodyDwellSec  = 0.0f;
    int8_t lockedBreastSide  = -1;
    int8_t candBreastSide    = -1;
    float  candBreastDwell   = 0.0f;
    int8_t lockedMaleActor   = -1;
    int8_t candMaleActor     = -1;
    float  candMaleDwell     = 0.0f;

    // Layer 1: Sticky chirality signs & smooth shaft capture weight
    float  wShaftGrip        = 0.0f;  // smooth [0..1] grip weight
    int8_t stickyWSgn        = 0;     // -1 / +1 locked while shaft active (prevents 180 deg wrist snap)
    int8_t stickyWrapSgn[5]  = {0, 0, 0, 0, 0}; // per-finger wrap polarity (prevents thumb flicker)
    int8_t stickyLatSign     = 0;     // anti-sandwich lateral escape polarity
    float  shaftSFiltered    = 0.0f;  // smoothed longitudinal slot along shaft
    bool   hasShaftS         = false;

    // Layer 2: Continuous warm-started pole-swivel & reach-singularity pole memory
    float  swivelRad         = 0.0f;  // continuous swivel [-0.85..+0.85] rad (±49 deg)
    float  lastPoleDir[3]    = {0.0f, -1.0f, 0.0f};
    bool   hasLastPole       = false;

    // Layer 4/5: Task-space wrist displacement delta + SO(3) joint delta filters
    Vec3DeltaFilterState wristPosDelta;
    QuatDeltaFilterState qClavDelta;
    QuatDeltaFilterState qUArmDelta;
    QuatDeltaFilterState qFArmDelta;
    QuatDeltaFilterState qHandDelta;
    QuatDeltaFilterState qFingerDelta[5][3];
};

struct ActorHandTemporalState {
    uint32_t         publishGen  = 0;
    const OAnimClip* myClip      = nullptr;
    const OAnimClip* partnerClip = nullptr;
    int              actorCount  = 0;
    uint32_t         bodyMode    = 0;
    double           lastSec     = -1.0;
    int8_t           stickyLoIdx = -1;  // 2-hand shaft vertical ordering hysteresis
    int8_t           stickySgnLo = 0;   // 2-hand separation lateral polarity hysteresis
    bool             valid       = false;
    HandTemporalState hand[2];          // 0=Left, 1=Right
};

// Anatomical total-angle comfort bounds (AAOS clinical ranges, radians)
struct AnatomicalRomLimits {
    static constexpr float kD2R = 3.14159265358979323846f / 180.0f;

    // Wrist relative to forearm (swing-twist decomposed around forearm longitudinal axis)
    static constexpr float kWristFlexMax    = 65.0f * kD2R;  // palmar flexion
    static constexpr float kWristExtMax     = 55.0f * kD2R;  // dorsiflexion
    static constexpr float kWristRadMax     = 18.0f * kD2R;  // radial deviation
    static constexpr float kWristUlnMax     = 32.0f * kD2R;  // ulnar deviation
    static constexpr float kWristTwistMax   = 18.0f * kD2R;  // axial twist (forearm carries pron/sup!)
    static constexpr float kWristDeltaCap   = 38.0f * kD2R;  // max total IK wrist orientation delta
    static constexpr float kAuthMarginRad   =  8.0f * kD2R;  // allow auth+8 deg if author exceeded comfort

    // Elbow relative to upper arm
    static constexpr float kElbowFlexMin    =  0.0f;
    static constexpr float kElbowFlexMax    = 142.0f * kD2R;

    // Digits II-V (f=1..4) TOTAL joint angles relative to parent bone
    static constexpr float kMcpMin          = -18.0f * kD2R;
    static constexpr float kMcpMax          =  85.0f * kD2R;
    static constexpr float kMcpAbdMax       =  15.0f * kD2R;
    static constexpr float kPipMin          =   0.0f;         // ZERO PIP backward hyperextension!
    static constexpr float kPipMax          = 100.0f * kD2R;
    static constexpr float kDipMin          =  -5.0f * kD2R;
    static constexpr float kDipMax          =  75.0f * kD2R;

    // Thumb (f=0) TOTAL joint angles (V9: widened extension/abduction for curved breast clearance)
    static constexpr float kThumbCmcMin     = -48.0f * kD2R;
    static constexpr float kThumbCmcMax     =  45.0f * kD2R;
    static constexpr float kThumbCmcAbdMax  =  54.0f * kD2R;
    static constexpr float kThumbMcpMin     = -16.0f * kD2R;
    static constexpr float kThumbMcpMax     =  55.0f * kD2R;
    static constexpr float kThumbIpMin      = -22.0f * kD2R;
    static constexpr float kThumbIpMax      =  70.0f * kD2R;

    // Per-joint IK delta caps (on top of total ROM)
    static constexpr float kFingerDeltaMax[3] = {
        38.0f * kD2R,  // MCP / CMC
        36.0f * kD2R,  // PIP / thumb MCP
        26.0f * kD2R,  // DIP / thumb IP
    };
};

struct ComplianceBudget {
    static constexpr float kFreeDispSatM    = 0.045f;
    static constexpr float kContactDispSatM = 0.060f;
    static constexpr float kDispBudgetM     = 0.055f;
    static constexpr float kArmDevBudgetRad = 28.0f * (3.14159265358979323846f / 180.0f);
    static constexpr float kEnergyKnee      = 1.15f;
};

// Smooth C^inf saturation: dMax * tanh(|raw| / dMax)
inline void softSaturateVec3(const float raw[3], float dMax, float out[3]) {
    const float len = math::vlen(raw);
    if (len < 1e-6f || dMax < 1e-5f) {
        out[0] = out[1] = out[2] = 0.0f;
        return;
    }
    const float sat = dMax * std::tanh(len / dMax);
    const float s   = sat / len;
    out[0] = raw[0] * s;
    out[1] = raw[1] * s;
    out[2] = raw[2] * s;
}

// Smooth C^inf softplus: eps * ln(1 + exp(x / eps))
inline float softplus(float x, float eps = 0.004f) {
    const float z = x / std::max(eps, 1e-5f);
    if (z > 20.0f) return x;
    if (z < -20.0f) return 0.0f;
    return eps * std::log1p(std::exp(z));
}

// Energy-budgeted soft compliance gain g(E) = 1 / (1 + (E / E0)^4)
// Normal clashes (E <= 0.65) -> g >= 0.90; unresolvable/pinched clashes (E >= 1.8) -> g <= 0.14.
inline float computeComplianceGain(float rawPushLen,
                                   float armDevRad,
                                   float wristRomSat,
                                   float antiSandwichDot) {
    const float eDisp  = rawPushLen / ComplianceBudget::kDispBudgetM;
    const float eArm   = armDevRad / ComplianceBudget::kArmDevBudgetRad;
    const float eWrist = std::clamp(wristRomSat, 0.0f, 2.5f);
    const float ePinch = math::smoothstep(-0.20f, -0.70f, antiSandwichDot);
    const float e2     = eDisp * eDisp + eArm * eArm + eWrist * eWrist + 1.5f * ePinch * ePinch;
    const float r      = std::sqrt(std::max(0.0f, e2)) / ComplianceBudget::kEnergyKnee;
    const float r2     = r * r;
    return 1.0f / (1.0f + r2 * r2);
}

// Exponential smoothing factor alpha = 1 - exp(-dt / tau)
inline float expAlpha(float dt, float tau) {
    if (dt <= 0.0f || tau <= 1e-5f) return 1.0f;
    return 1.0f - std::exp(-dt / tau);
}

// Clamp a quaternion's rotation angle magnitude to maxRad (shortest-arc).
inline void clampQuatAngle(float q[4], float maxRad) {
    qmath::normalize(q);
    if (q[3] < 0.0f) { q[0] = -q[0]; q[1] = -q[1]; q[2] = -q[2]; q[3] = -q[3]; }
    const float vLen = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2]);
    const float ang  = 2.0f * std::atan2(vLen, std::max(0.0f, q[3]));
    if (ang > maxRad && vLen > 1e-6f) {
        const float half = 0.5f * maxRad;
        const float s = std::sin(half) / vLen;
        q[0] *= s; q[1] *= s; q[2] *= s; q[3] = std::cos(half);
    }
}

// 3D One-Euro filter with hard linear speed cap (applied ONLY to IK displacement delta!).
inline void filterVec3DeltaOneEuro(Vec3DeltaFilterState& st,
                                   const float vRaw[3],
                                   float dt,
                                   float fMinHz,
                                   float beta,
                                   float maxMetersPerSec,
                                   bool reset,
                                   float vOut[3]) {
    if (reset || !st.initialized || dt <= 1e-5f) {
        std::memcpy(st.vPrev, vRaw, 12);
        st.velMagHat   = 0.0f;
        st.initialized = true;
        std::memcpy(vOut, vRaw, 12);
        return;
    }
    const float dv[3] = {vRaw[0] - st.vPrev[0], vRaw[1] - st.vPrev[1], vRaw[2] - st.vPrev[2]};
    const float dLen  = math::vlen(dv);
    if (dLen < 1e-6f || !std::isfinite(dLen)) {
        st.velMagHat *= std::exp(-dt * 6.2831853f);
        std::memcpy(vOut, st.vPrev, 12);
        return;
    }
    const float rawSpeed = dLen / dt;
    const float tauD = 1.0f / (6.2831853f * 1.0f);
    const float aD   = dt / (dt + tauD);
    st.velMagHat     = aD * rawSpeed + (1.0f - aD) * st.velMagHat;

    const float fc   = fMinHz + beta * st.velMagHat;
    const float tau  = 1.0f / (6.2831853f * std::max(0.25f, fc));
    const float a    = dt / (dt + tau);

    const float step = std::min(a * dLen, maxMetersPerSec * dt);
    const float s    = step / dLen;
    vOut[0] = st.vPrev[0] + dv[0] * s;
    vOut[1] = st.vPrev[1] + dv[1] * s;
    vOut[2] = st.vPrev[2] + dv[2] * s;
    std::memcpy(st.vPrev, vOut, 12);
}

// Lie-algebra SO(3) tangent-space One-Euro filter with hard angular slew-rate cap.
inline void filterQuatDeltaOneEuro(QuatDeltaFilterState& st,
                                   const float qRawIn[4],
                                   float dt,
                                   float fMinHz,
                                   float beta,
                                   float maxRadPerSec,
                                   bool reset,
                                   float qOut[4]) {
    float qRaw[4] = {qRawIn[0], qRawIn[1], qRawIn[2], qRawIn[3]};
    qmath::normalize(qRaw);
    if (!std::isfinite(qRaw[0] + qRaw[1] + qRaw[2] + qRaw[3])) {
        qRaw[0] = qRaw[1] = qRaw[2] = 0.0f; qRaw[3] = 1.0f;
    }
    if (reset || !st.initialized || dt <= 1e-5f) {
        std::memcpy(st.qPrev, qRaw, 16);
        st.velMagHat   = 0.0f;
        st.initialized = true;
        std::memcpy(qOut, qRaw, 16);
        return;
    }
    float dot = st.qPrev[0]*qRaw[0] + st.qPrev[1]*qRaw[1] +
                st.qPrev[2]*qRaw[2] + st.qPrev[3]*qRaw[3];
    if (dot < 0.0f) { for (int i = 0; i < 4; ++i) qRaw[i] = -qRaw[i]; }

    const float qInv[4] = {-st.qPrev[0], -st.qPrev[1], -st.qPrev[2], st.qPrev[3]};
    float qErr[4];
    math::qmul(qInv, qRaw, qErr);
    if (qErr[3] < 0.0f) { for (int i = 0; i < 4; ++i) qErr[i] = -qErr[i]; }
    const float vLen = std::sqrt(qErr[0]*qErr[0] + qErr[1]*qErr[1] + qErr[2]*qErr[2]);
    const float ang  = 2.0f * std::atan2(vLen, std::max(0.0f, qErr[3]));
    if (ang < 1e-5f || vLen < 1e-7f) {
        st.velMagHat *= std::exp(-dt * 6.2831853f);
        std::memcpy(qOut, st.qPrev, 16);
        return;
    }
    const float invV = 1.0f / vLen;
    const float axis[3] = {qErr[0]*invV, qErr[1]*invV, qErr[2]*invV};

    const float rawSpeed = ang / dt;
    const float tauD = 1.0f / (6.2831853f * 1.0f);
    const float aD   = dt / (dt + tauD);
    st.velMagHat     = aD * rawSpeed + (1.0f - aD) * st.velMagHat;

    const float fc   = fMinHz + beta * st.velMagHat;
    const float tau  = 1.0f / (6.2831853f * std::max(0.25f, fc));
    const float a    = dt / (dt + tau);

    const float stepAng = std::min(a * ang, maxRadPerSec * dt);
    const float half = 0.5f * stepAng;
    const float s = std::sin(half), c = std::cos(half);
    const float qStep[4] = {axis[0]*s, axis[1]*s, axis[2]*s, c};
    math::qmul(st.qPrev, qStep, qOut);
    qmath::normalize(qOut);
    std::memcpy(st.qPrev, qOut, 16);
}

// Compute signed total flexion angle (about flexAx) and MCP abduction angle (about abdAx)
// of a finger joint relative to its parent bone orientation in the authored pose.
// Positive angle = anatomical curl inward toward palm.
inline float extractSignedAngleAboutAxis(const float qRelParent[4], const float axisLocal[3]) {
    float q[4] = {qRelParent[0], qRelParent[1], qRelParent[2], qRelParent[3]};
    qmath::normalize(q);
    if (q[3] < 0.0f) { q[0] = -q[0]; q[1] = -q[1]; q[2] = -q[2]; q[3] = -q[3]; }
    const float p = q[0]*axisLocal[0] + q[1]*axisLocal[1] + q[2]*axisLocal[2];
    const float mag = std::sqrt(p*p + q[3]*q[3]);
    if (mag < 1e-6f) return 0.0f;
    return 2.0f * std::atan2(p, q[3]);
}

// Enforce total-angle AAOS anatomical ROM limits on a finger joint delta dAng[j] (j=0..2)
// given its authored flexion angle authFlex[j]. Guarantees:
//   - Digits II-V PIP NEVER bends backward past 0 deg (unless authored pose already was!)
//   - MCP abduction tapers to 0 deg as MCP flexes toward 85 deg
//   - DIP obeys soft PIP synergy (prevents distal reverse-kink)
//   - Per-joint IK delta stays within kFingerDeltaMax[j]
inline void clampFingerDeltaBounds(int f,
                                   int j,
                                   float authFlex,
                                   float& ioDAng,
                                   float& ioAbdAng,
                                   float curTotalMcpFlex = 0.0f,
                                   float curTotalPipFlex = 0.0f) {
    using R = AnatomicalRomLimits;
    float tMin = 0.0f, tMax = 0.0f;
    if (f == 0) {
        if (j == 0) { tMin = R::kThumbCmcMin; tMax = R::kThumbCmcMax; }
        else if (j == 1) { tMin = R::kThumbMcpMin; tMax = R::kThumbMcpMax; }
        else { tMin = R::kThumbIpMin; tMax = R::kThumbIpMax; }
    } else {
        if (j == 0) { tMin = R::kMcpMin; tMax = R::kMcpMax; }
        else if (j == 1) { tMin = R::kPipMin; tMax = R::kPipMax; }
        else {
            // Soft DIP-PIP synergy: prevents sharp reverse DIP kink on curled PIP
            tMin = std::max(R::kDipMin, 0.35f * curTotalPipFlex - 18.0f * R::kD2R);
            tMax = R::kDipMax;
        }
    }
    // Author-preserving rule: never fight an extreme authored pose, but NEVER push past anatomy!
    const float loLim = std::min(tMin, authFlex);
    const float hiLim = std::max(tMax, authFlex);
    const float dCap  = R::kFingerDeltaMax[j];
    const float dLo   = std::max(loLim - authFlex, -dCap);
    const float dHi   = std::min(hiLim - authFlex, +dCap);
    ioDAng = std::clamp(ioDAng, dLo, dHi);

    if (j == 0) {
        const float maxAbd = (f == 0)
                                 ? R::kThumbCmcAbdMax
                                 : (R::kMcpAbdMax * (1.0f - std::clamp(curTotalMcpFlex / R::kMcpMax, 0.0f, 1.0f)));
        ioAbdAng = std::clamp(ioAbdAng, -maxAbd, +maxAbd);
    }
}

// Forearm-relative swing-twist anatomical wrist ROM guard.
// Takes post-IK scene-space forearm orientation qForearmTot, authored wrist orientation qHandAuth,
// and proposed wrist IK delta ioQHandDelta (such that qHandPost = ioQHandDelta * qHandAuth).
// Hand local axes in scene space are derived from handFwd/palmIn/palmWidthDir rotated by qHandAuth.
// Returns wristRomSat (>= 0; >1 indicates we hit the anatomical comfort wall).
inline float clampWristRom(const float qForearmTot[4],
                           const float qHandAuth[4],
                           const float handFwdLocal[3],
                           const float palmInLocal[3],
                           const float palmWidthLocal[3],
                           float ioQHandDelta[4]) {
    using R = AnatomicalRomLimits;
    qmath::normalize(ioQHandDelta);

    // 1. Always cap absolute IK delta magnitude first
    float qDeltaCapped[4];
    std::memcpy(qDeltaCapped, ioQHandDelta, 16);
    clampQuatAngle(qDeltaCapped, R::kWristDeltaCap);

    // 2. Express total wrist orientation relative to forearm: qRel = inv(qForearmTot) * (qDelta * qHandAuth)
    float qFaInv[4], qHandAuthRel[4], qHandPost[4], qHandPostRel[4];
    math::qconj(qForearmTot, qFaInv);
    math::qmul(qFaInv, qHandAuth, qHandAuthRel);
    qmath::normalize(qHandAuthRel);

    math::qmul(qDeltaCapped, qHandAuth, qHandPost);
    qmath::normalize(qHandPost);
    math::qmul(qFaInv, qHandPost, qHandPostRel);
    qmath::normalize(qHandPostRel);

    // Build orthonormal hand basis in forearm-local frame:
    //   eLong = longitudinal axis (wrist -> knuckles)
    //   eUln  = ulnar-radial axis (palmWidthDir: pinky -> index)
    //   eFlex = flexion/extension axis (cross(eLong, eUln))
    float eLong[3], eUln[3], eFlex[3];
    math::qrot(qHandAuthRel, handFwdLocal, eLong);
    math::qrot(qHandAuthRel, palmWidthLocal, eUln);
    if (!math::vnorm(eLong) || !math::vnorm(eUln)) {
        std::memcpy(ioQHandDelta, qDeltaCapped, 16);
        return 0.0f;
    }
    math::vcross(eLong, eUln, eFlex);
    if (!math::vnorm(eFlex)) {
        std::memcpy(ioQHandDelta, qDeltaCapped, 16);
        return 0.0f;
    }
    math::vcross(eFlex, eLong, eUln);
    math::vnorm(eUln);

    // Determine palm-inward sign along eFlex so palmar flexion is positive
    float pInRel[3];
    math::qrot(qHandAuthRel, palmInLocal, pInRel);
    float testFlex[3];
    math::vcross(eFlex, eLong, testFlex);
    if (math::vdot(testFlex, pInRel) < 0.0f) {
        eFlex[0] = -eFlex[0]; eFlex[1] = -eFlex[1]; eFlex[2] = -eFlex[2];
    }

    auto decompose = [&](const float q[4], float& outTwist, float& outFlex, float& outUln) {
        float qq[4] = {q[0], q[1], q[2], q[3]};
        if (qq[3] < 0.0f) { for (int i = 0; i < 4; ++i) qq[i] = -qq[i]; }
        const float p = qq[0]*eLong[0] + qq[1]*eLong[1] + qq[2]*eLong[2];
        float qTw[4] = {eLong[0]*p, eLong[1]*p, eLong[2]*p, qq[3]};
        const float twL = std::sqrt(qTw[0]*qTw[0] + qTw[1]*qTw[1] + qTw[2]*qTw[2] + qTw[3]*qTw[3]);
        if (twL > 1e-6f) {
            for (int i = 0; i < 4; ++i) qTw[i] /= twL;
        } else {
            qTw[0] = qTw[1] = qTw[2] = 0.0f; qTw[3] = 1.0f;
        }
        outTwist = 2.0f * std::atan2(qTw[0]*eLong[0] + qTw[1]*eLong[1] + qTw[2]*eLong[2], std::max(0.0f, qTw[3]));
        float qTwInv[4], qSw[4];
        math::qconj(qTw, qTwInv);
        math::qmul(qq, qTwInv, qSw);
        if (qSw[3] < 0.0f) { for (int i = 0; i < 4; ++i) qSw[i] = -qSw[i]; }
        const float sv = std::sqrt(qSw[0]*qSw[0] + qSw[1]*qSw[1] + qSw[2]*qSw[2]);
        const float sa = 2.0f * std::atan2(sv, std::max(0.0f, qSw[3]));
        if (sv > 1e-6f) {
            const float inv = sa / sv;
            const float rv[3] = {qSw[0]*inv, qSw[1]*inv, qSw[2]*inv};
            outFlex = math::vdot(rv, eFlex);
            outUln  = math::vdot(rv, eUln);
        } else {
            outFlex = 0.0f;
            outUln  = 0.0f;
        }
    };

    float authTw = 0.0f, authFl = 0.0f, authUl = 0.0f;
    float postTw = 0.0f, postFl = 0.0f, postUl = 0.0f;
    decompose(qHandAuthRel, authTw, authFl, authUl);
    decompose(qHandPostRel, postTw, postFl, postUl);

    // Author-preserving asymmetric limits
    const float twMax  = std::max(R::kWristTwistMax, std::fabs(authTw) + R::kAuthMarginRad);
    const float flHi   = std::max(R::kWristFlexMax,  authFl + R::kAuthMarginRad);
    const float flLo   = std::min(-R::kWristExtMax,  authFl - R::kAuthMarginRad);
    const float ulHi   = std::max(R::kWristUlnMax,   authUl + R::kAuthMarginRad);
    const float ulLo   = std::min(-R::kWristRadMax,  authUl - R::kAuthMarginRad);

    float sat = 0.0f;
    const float twClamped = std::clamp(postTw, -twMax, +twMax);
    if (std::fabs(postTw) > twMax) sat = std::max(sat, std::fabs(postTw) / std::max(twMax, 0.05f));

    // Asymmetric ellipse projection for (flex, ulnar/radial)
    const float fxMax = (postFl >= 0.0f) ? flHi : -flLo;
    const float uxMax = (postUl >= 0.0f) ? ulHi : -ulLo;
    const float nf = postFl / std::max(fxMax, 0.05f);
    const float nu = postUl / std::max(uxMax, 0.05f);
    const float ell = std::sqrt(nf*nf + nu*nu);
    sat = std::max(sat, ell);
    float flClamped = postFl, ulClamped = postUl;
    if (ell > 1.0f) {
        flClamped /= ell;
        ulClamped /= ell;
    }

    if (sat > 1.0f) {
        // Reconstruct clamped qHandPostRel = qSwClamped * qTwClamped
        const float rv[3] = {
            flClamped * eFlex[0] + ulClamped * eUln[0],
            flClamped * eFlex[1] + ulClamped * eUln[1],
            flClamped * eFlex[2] + ulClamped * eUln[2],
        };
        const float swAng = math::vlen(rv);
        float qSwC[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        if (swAng > 1e-5f) {
            const float half = 0.5f * swAng;
            const float s = std::sin(half) / swAng;
            qSwC[0] = rv[0]*s; qSwC[1] = rv[1]*s; qSwC[2] = rv[2]*s; qSwC[3] = std::cos(half);
        }
        const float twHalf = 0.5f * twClamped;
        const float qTwC[4] = {eLong[0]*std::sin(twHalf), eLong[1]*std::sin(twHalf), eLong[2]*std::sin(twHalf), std::cos(twHalf)};
        float qPostRelC[4], qPostSceneC[4], qAuthInv[4];
        math::qmul(qSwC, qTwC, qPostRelC);
        math::qmul(qForearmTot, qPostRelC, qPostSceneC);
        math::qconj(qHandAuth, qAuthInv);
        math::qmul(qPostSceneC, qAuthInv, ioQHandDelta);
        clampQuatAngle(ioQHandDelta, R::kWristDeltaCap);
    } else {
        std::memcpy(ioQHandDelta, qDeltaCapped, 16);
    }
    return sat;
}

}  // namespace ostim::skel::handik
