// src/penis_grip_physics.h — Bidirectional Hand-Driven Elastic 6-Bone Penis Physics Solver.
//
// Core Design Principle ("Hand Owns the Penis"):
//   When one or two hands firmly grip the erect penis, the authored (pre-shaft-IK) hand cavity
//   trajectory and grip barrel drive the 6-bone elastic penis (MH_C_PenisBase..MH_C_PenisTip):
//     - Pubic root soft-tissue play (MH_C_PenisBase local translation ellipsoid: +15/-5mm axial, +/-12mm lat/vert)
//     - Suspensory base pivot ([-75,+88] deg pitch, +/-38 deg yaw)
//     - Smooth pressurized-beam elastic curvature across MH_C_Penis01..Head (zero rubber-hose kink!)
//     - Viscoelastic manual traction elongation (1.00 -> 1.10) on upper-shaft/glans strokes
//     - Simultaneous Hand(s) + Mouth + Hard Chin-Floor satisfaction via 13-DOF Cosserat Projected LM
//     - Scrotum-vs-Oral discriminator so scrotum-sucking scenes never hijack a gripped shaft
//     - Strictly acyclic open-loop hand descriptor (ZERO feedback loop with shaft hand IK!)
//
// Strict Pose-Thread Contract:
//   - Zero heap allocations, zero mutexes, zero thread_local, zero game natives.
//   - Stack-tiny (< 2 KB), pure scalar C++20 math, < 15 us per call.
//   - Header-only and standalone unit-testable (no Windows-only headers).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "hand_contact_ik.h"
#include "oanim.h"

namespace ostim::skel::penisgrip {

static constexpr float kPi      = 3.14159265358979323846f;
static constexpr float kDegToRad = kPi / 180.0f;
static constexpr float kRadToDeg = 180.0f / kPi;

static constexpr int kDof      = 13;  // [dp0_x, dp0_y, dp0_z, theta_0..4, psi_0..4]
static constexpr int kMaxGrips = 4;

// Open-loop pre-shaft-IK hand grip descriptor computed on Giver's thread BEFORE Step 7c!
// Stored in ActorContactCache (world space via live pelvis) and ContactIkCache (hip-local).
struct HandGripDescriptor {
    bool   valid              = false;
    float  cavPos[3]          = {0.0f, 0.0f, 0.0f};  // Chebyshev inscribed fist cavity center
    float  gripAxis[3]        = {0.0f, 0.0f, 1.0f};  // unit pinky->index grip barrel axis
    float  palmIn[3]          = {0.0f, 1.0f, 0.0f};  // unit inward palm normal into cavity
    float  cavRad             = 0.018f;              // inscribed hollow radius (m)
    float  postureGrip01      = 0.0f;                // [0..1] 3D bind-pose-invariant fist grip score
    float  wBreastCup         = 0.0f;                // [0..1] breast-cupping intent weight (blocks false grab)
    float  bakedShaftW        = 0.0f;                // [0..1] baked CF_SHAFT_GRIP weight
    int8_t bakedShaftMaleIdx  = -1;                  // actorIdx of baked shaft target male (-1 if any/none)
    uint8_t bodyRestFlag      = 0;                   // 1 when flat heel-splay / body rest away from shaft
};

// Hip-local open-loop grip descriptor (stored in ContactIkCache so 4ms cache hits still publish to Step 4a!).
struct HipLocalGripDescriptor {
    bool    valid             = false;
    float   cavPosRelHip[3]   = {0.0f, 0.0f, 0.0f};
    float   gripAxisRelHip[3] = {0.0f, 0.0f, 1.0f};
    float   palmInRelHip[3]   = {0.0f, 1.0f, 0.0f};
    float   cavRad            = 0.018f;
    float   postureGrip01     = 0.0f;
    float   wBreastCup        = 0.0f;
    float   bakedShaftW       = 0.0f;
    int8_t  bakedShaftMaleIdx = -1;
    uint8_t bodyRestFlag      = 0;
};

// Transform a hip-local descriptor into world space using live (hipMidW, hipQW) from Step 4a.
inline void hipLocalToWorldGrip(const HipLocalGripDescriptor& src,
                                const float hipMidW[3],
                                const float hipQW[4],
                                HandGripDescriptor& outW) {
    outW = HandGripDescriptor{};
    if (!src.valid) return;
    float offW[3];
    math::qrot(hipQW, src.cavPosRelHip,   offW);
    math::qrot(hipQW, src.gripAxisRelHip, outW.gripAxis);
    math::qrot(hipQW, src.palmInRelHip,   outW.palmIn);
    if (!math::vnorm(outW.gripAxis)) { outW.gripAxis[0] = 0.0f; outW.gripAxis[1] = 0.0f; outW.gripAxis[2] = 1.0f; }
    if (!math::vnorm(outW.palmIn))   { outW.palmIn[0]   = 0.0f; outW.palmIn[1]   = 1.0f; outW.palmIn[2]   = 0.0f; }
    outW.cavPos[0] = hipMidW[0] + offW[0];
    outW.cavPos[1] = hipMidW[1] + offW[1];
    outW.cavPos[2] = hipMidW[2] + offW[2];
    if (!std::isfinite(outW.cavPos[0] + outW.cavPos[1] + outW.cavPos[2])) return;
    outW.cavRad            = src.cavRad;
    outW.postureGrip01     = src.postureGrip01;
    outW.wBreastCup        = src.wBreastCup;
    outW.bakedShaftW       = src.bakedShaftW;
    outW.bakedShaftMaleIdx = src.bakedShaftMaleIdx;
    outW.bodyRestFlag      = src.bodyRestFlag;
    outW.valid             = true;
}

// Compute exact Chebyshev Maximum-Inscribed-Circle cavity center, inner radius, grip barrel axis,
// and 3D bind-pose-invariant postureGrip01 directly from PRE-shaft-IK authored hand pose!
inline bool evalAuthoredHandGrip(const handik::HandLandmarkRig& rig,
                                 const SampledPose& pose,
                                 int side,
                                 const float wristScene[3],
                                 float yawRad,
                                 float S,
                                 HandGripDescriptor& outScene,
                                 const float* hipMidScene = nullptr,
                                 const float* qPelvSceneInv = nullptr,
                                 HipLocalGripDescriptor* outHipLocal = nullptr) {
    outScene = HandGripDescriptor{};
    if (outHipLocal) *outHipLocal = HipLocalGripDescriptor{};
    if (side < 0 || side > 1 || !rig.valid[side]) return false;

    const float sc = (S > 0.25f) ? S : 1.0f;
    const int handSlot  = (side == 0) ? SLOT_L_HAND   : SLOT_R_HAND;
    const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;

    float qHandAuth[4];
    sdf::sceneSlotQuat(pose, yawRad, handSlot, qHandAuth);

    float uAxis[3], uIn[3], uHandFwd[3], vPalm[3];
    math::qrot(qHandAuth, rig.palmWidthDir[side], uAxis);
    math::qrot(qHandAuth, rig.palmIn[side],       uIn);
    math::qrot(qHandAuth, rig.handFwd[side],      uHandFwd);
    math::qrot(qHandAuth, rig.palmCenter[side],   vPalm);
    if (!math::vnorm(uAxis) || !math::vnorm(uIn)) return false;
    math::vnorm(uHandFwd);

    // Orthonormal cross-section basis (uFwd, uIn) perpendicular to uAxis
    {
        const float d = math::vdot(uIn, uAxis);
        for (int c = 0; c < 3; ++c) uIn[c] -= d * uAxis[c];
        if (!math::vnorm(uIn)) return false;
    }
    float uFwd[3];
    math::vcross(uAxis, uIn, uFwd);
    if (!math::vnorm(uFwd)) return false;
    if (math::vdot(uFwd, uHandFwd) < 0.0f) {
        uFwd[0] = -uFwd[0]; uFwd[1] = -uFwd[1]; uFwd[2] = -uFwd[2];
    }

    const float pPalm[3] = {
        wristScene[0] + vPalm[0] * sc,
        wristScene[1] + vPalm[1] * sc,
        wristScene[2] + vPalm[2] * sc,
    };

    // Evaluate all 5 authored fingers (zero IK delta)
    float pMcp[5][3], pPip[5][3], pDip[5][3], pTip[5][3];
    bool  hasF[5] = {};
    const float zeroDA[3] = {0.0f, 0.0f, 0.0f};
    for (int f = 0; f < 5; ++f) {
        const int s0 = firstSlot + 3 * f;
        if (!pose.hasSlot[s0] || !pose.hasSlot[s0 + 1] || !pose.hasSlot[s0 + 2]) continue;
        float qSlot[3][4];
        for (int j = 0; j < 3; ++j) sdf::sceneSlotQuat(pose, yawRad, s0 + j, qSlot[j]);
        float pJ[3][3], fAx[3][3], aAx[3], qCum[3][4];
        handik::evalFingerChain(rig, side, f, wristScene, qHandAuth, qSlot, zeroDA, 0.0f, sc,
                                pMcp[f], pJ, fAx, aAx, qCum);
        std::memcpy(pPip[f], pJ[0], 12);
        std::memcpy(pDip[f], pJ[1], 12);
        std::memcpy(pTip[f], pJ[2], 12);
        hasF[f] = true;
    }

    // Fallback when finger channels are absent
    if (!hasF[1] || !hasF[2] || !hasF[3]) {
        for (int c = 0; c < 3; ++c) outScene.cavPos[c] = pPalm[c] + 0.025f * sc * uIn[c];
        std::memcpy(outScene.gripAxis, uAxis, 12);
        std::memcpy(outScene.palmIn,   uIn,   12);
        outScene.cavRad        = 0.020f * sc;
        outScene.postureGrip01 = 0.0f;
        outScene.valid         = true;
    } else {
        // 1. Construct 7 anatomical cross-section wall landmarks (includes both thumb proximal & distal!)
        static constexpr int kWallN = 7;
        float w[kWallN][3];
        const float rad[kWallN] = {
            0.012f * sc, 0.011f * sc, 0.009f * sc, 0.008f * sc, 0.007f * sc, 0.010f * sc, 0.0085f * sc
        };
        for (int c = 0; c < 3; ++c) {
            w[0][c] = pPalm[c];
            w[1][c] = 0.50f * (pMcp[1][c] + pMcp[2][c]);
            w[2][c] = 0.35f * pPip[1][c] + 0.40f * pPip[2][c] + 0.25f * pPip[3][c];
            w[3][c] = 0.35f * pDip[1][c] + 0.40f * pDip[2][c] + 0.25f * pDip[3][c];
            w[4][c] = 0.35f * pTip[1][c] + 0.40f * pTip[2][c] + 0.25f * pTip[3][c];
            w[5][c] = hasF[0] ? (0.50f * (pMcp[0][c] + pPip[0][c]))
                              : (pPalm[c] + 0.022f * sc * uIn[c]);
            w[6][c] = hasF[0] ? (0.50f * (pDip[0][c] + pTip[0][c]))
                              : (pPalm[c] + 0.044f * sc * uIn[c]);
        }

        // 2. Project into 2D cross-section coordinates (uFwd, uIn) relative to pPalm
        float x[kWallN], y[kWallN];
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        float centX = 0.0f, centY = 0.0f;
        for (int k = 0; k < kWallN; ++k) {
            const float rel[3] = {w[k][0] - pPalm[0], w[k][1] - pPalm[1], w[k][2] - pPalm[2]};
            x[k] = math::vdot(rel, uFwd);
            y[k] = math::vdot(rel, uIn);
            centX += x[k];
            centY += y[k];
            minX = std::min(minX, x[k]); maxX = std::max(maxX, x[k]);
            minY = std::min(minY, y[k]); maxY = std::max(maxY, y[k]);
        }
        centX *= (1.0f / static_cast<float>(kWallN));
        centY *= (1.0f / static_cast<float>(kWallN));
        float meanR = 0.0f;
        for (int k = 0; k < kWallN; ++k) {
            meanR += std::hypot(x[k] - centX, y[k] - centY);
        }
        meanR *= (1.0f / static_cast<float>(kWallN));
        const float maxCentOff = std::max(0.012f * sc, 0.70f * meanR);

        // 3. 12-iteration Interior-Bounded Chebyshev Max-Min Clearance Center (never escapes open C-ring!)
        const float xLo    = minX + 0.006f * sc;
        const float xHi    = std::max(xLo, maxX - 0.006f * sc);
        const float yFloor = std::max(minY + rad[0], 0.008f * sc);
        const float yCeil  = std::max(yFloor + 0.010f * sc, maxY - 0.006f * sc);
        float cx = std::clamp(centX, xLo, xHi);
        float cy = std::clamp(centY, yFloor, yCeil);

        for (int iter = 0; iter < 12; ++iter) {
            float curMin = 1e9f;
            int   kMin   = 0;
            for (int k = 0; k < kWallN; ++k) {
                const float clr = std::hypot(cx - x[k], cy - y[k]) - rad[k];
                if (clr < curMin) { curMin = clr; kMin = k; }
            }
            const float vx = cx - x[kMin], vy = cy - y[kMin];
            const float vn = std::hypot(vx, vy) + 1e-5f;
            const float step = (0.012f * sc) / (1.0f + 0.45f * static_cast<float>(iter));
            float nx = std::clamp(cx + (vx / vn) * step, xLo, xHi);
            float ny = std::clamp(cy + (vy / vn) * step, yFloor, yCeil);
            const float dcx = nx - centX, dcy = ny - centY;
            const float dcLen = std::hypot(dcx, dcy);
            if (dcLen > maxCentOff && dcLen > 1e-5f) {
                const float s = maxCentOff / dcLen;
                nx = std::clamp(centX + dcx * s, xLo, xHi);
                ny = std::clamp(centY + dcy * s, yFloor, yCeil);
            }
            float newMin = 1e9f;
            for (int k = 0; k < kWallN; ++k) {
                const float clr = std::hypot(nx - x[k], ny - y[k]) - rad[k];
                if (clr < newMin) newMin = clr;
            }
            if (newMin > curMin) {
                cx = nx;
                cy = ny;
            }
        }

        // Axial barrel center (between index MCP and ring MCP)
        const float midMcpRel[3] = {
            0.5f * (pMcp[1][0] + pMcp[3][0]) - pPalm[0],
            0.5f * (pMcp[1][1] + pMcp[3][1]) - pPalm[1],
            0.5f * (pMcp[1][2] + pMcp[3][2]) - pPalm[2],
        };
        const float aMid = math::vdot(midMcpRel, uAxis);
        for (int c = 0; c < 3; ++c) {
            outScene.cavPos[c] = pPalm[c] + cx * uFwd[c] + cy * uIn[c] + aMid * uAxis[c];
        }
        std::memcpy(outScene.gripAxis, uAxis, 12);
        std::memcpy(outScene.palmIn,   uIn,   12);

        // Inner radius = median clearance across 7 wall landmarks
        float clrs[kWallN];
        for (int k = 0; k < kWallN; ++k) {
            clrs[k] = std::hypot(cx - x[k], cy - y[k]) - rad[k];
        }
        std::sort(clrs, clrs + kWallN);
        outScene.cavRad = std::clamp(clrs[kWallN / 2], 0.009f * sc, 0.042f * sc);

        // 4. Bind-pose-invariant 3D intrinsic postureGrip01
        //    (a) Tip-to-Palm compactness ratio rho_curl across digits 1..4
        float rhoSum = 0.0f;
        int   rhoCnt = 0;
        for (int f = 1; f <= 4; ++f) {
            if (!hasF[f]) continue;
            const float tp[3] = {pTip[f][0] - pPalm[0], pTip[f][1] - pPalm[1], pTip[f][2] - pPalm[2]};
            const float mp[3] = {pMcp[f][0] - pPalm[0], pMcp[f][1] - pPalm[1], pMcp[f][2] - pPalm[2]};
            const float lFull = math::vlen(mp)
                              + (math::vlen(rig.seg[side][f][0]) + math::vlen(rig.seg[side][f][1]) + math::vlen(rig.seg[side][f][2])) * sc;
            if (lFull > 1e-4f) {
                rhoSum += math::vlen(tp) / lFull;
                ++rhoCnt;
            }
        }
        const float rhoCurl = (rhoCnt > 0) ? (rhoSum / static_cast<float>(rhoCnt)) : 1.0f;
        const float wCurl   = 1.0f - math::smoothstep(0.74f, 0.90f, rhoCurl);

        //    (b) Cross-section angular enclosure enclDeg (gated by wCurl so open hands with raised thumb never read as fists)
        float phis[kWallN];
        for (int k = 0; k < kWallN; ++k) phis[k] = std::atan2(y[k] - cy, x[k] - cx);
        std::sort(phis, phis + kWallN);
        float maxGap = (phis[0] + 2.0f * kPi) - phis[kWallN - 1];
        for (int k = 0; k < kWallN - 1; ++k) maxGap = std::max(maxGap, phis[k + 1] - phis[k]);
        const float enclDeg = (2.0f * kPi - maxGap) * kRadToDeg;
        const float wEncl   = math::smoothstep(145.0f, 205.0f, enclDeg) * math::smoothstep(0.10f, 0.45f, wCurl);

        //    (c) Distal phalanx inward wrap turn across index/mid/ring
        float turnSum = 0.0f;
        int   turnCnt = 0;
        for (int f = 1; f <= 3; ++f) {
            float dtVec[3] = {pTip[f][0] - pDip[f][0], pTip[f][1] - pDip[f][1], pTip[f][2] - pDip[f][2]};
            if (math::vnorm(dtVec)) {
                turnSum += -math::vdot(dtVec, uFwd);
                ++turnCnt;
            }
        }
        const float wrapTurn = (turnCnt > 0) ? (turnSum / static_cast<float>(turnCnt)) : -1.0f;
        const float wTurn    = math::smoothstep(-0.55f, +0.10f, wrapTurn);

        outScene.postureGrip01 = std::clamp(0.45f * wCurl + 0.30f * wEncl + 0.25f * wTurn, 0.0f, 1.0f);
        outScene.valid = std::isfinite(outScene.cavPos[0] + outScene.cavPos[1] + outScene.cavPos[2]);
    }

    if (outScene.valid && outHipLocal && hipMidScene && qPelvSceneInv) {
        const float rel[3] = {
            outScene.cavPos[0] - hipMidScene[0],
            outScene.cavPos[1] - hipMidScene[1],
            outScene.cavPos[2] - hipMidScene[2],
        };
        math::qrot(qPelvSceneInv, rel,               outHipLocal->cavPosRelHip);
        math::qrot(qPelvSceneInv, outScene.gripAxis, outHipLocal->gripAxisRelHip);
        math::qrot(qPelvSceneInv, outScene.palmIn,   outHipLocal->palmInRelHip);
        math::vnorm(outHipLocal->gripAxisRelHip);
        math::vnorm(outHipLocal->palmInRelHip);
        outHipLocal->cavRad        = outScene.cavRad;
        outHipLocal->postureGrip01 = outScene.postureGrip01;
        outHipLocal->valid         = true;
    }
    return outScene.valid;
}

// Per-candidate hand input collected by Male Step 4b from ActorContactCache (world space).
struct GripCandidateInput {
    int16_t actorIdx     = -1;
    int8_t  side         = 0;      // 0 = L, 1 = R
    bool    isSelf       = false;
    HandGripDescriptor desc{};
};

// Per-candidate mouth input collected by Male Step 4b from ActorContactCache (world space).
struct MouthCandidateInput {
    int16_t actorIdx       = -1;
    bool    taggedOral     = false;
    bool    hasFaceFwd     = false;
    bool    hasLipUp       = false;
    float   mouthPosW[3]   = {};
    float   headFwdW[3]    = {0.0f, 1.0f, 0.0f};
    float   lipUpW[3]      = {0.0f, 0.0f, 1.0f};
};

// Persistent per-male elastic solver state (embedded inside OralAimState).
struct ElasticPenisState {
    bool     initialized         = false;
    float    qCur[kDof]          = {};       // temporally filtered state in metric BM_pelvisFront local space
    float    qWarm[kDof]         = {};       // warm-start for next LM solve
    float    lenMultCur          = 1.0f;     // filtered combined traction / chin-compression length multiplier
    float    gripWeight[16]      = {};       // asymmetric filtered per-(actor*2+side) grip weight
    int8_t   stickyAxisSgn[16]   = {};       // sticky tangent alignment polarity per hand bit
    float    gripLockCur         = 0.0f;     // smoothed [0..1] total hand-grip lock (attenuates PPA free-sway)
    float    oralLockCur         = 0.0f;     // smoothed [0..1] oral lock

    void reset() {
        initialized = false;
        std::memset(qCur, 0, sizeof(qCur));
        std::memset(qWarm, 0, sizeof(qWarm));
        lenMultCur  = 1.0f;
        std::memset(gripWeight, 0, sizeof(gripWeight));
        std::memset(stickyAxisSgn, 0, sizeof(stickyAxisSgn));
        gripLockCur = 0.0f;
        oralLockCur = 0.0f;
    }
};

// Input packet for unified 13-DOF Cosserat Projected LM solver.
struct ElasticPenisInput {
    int      maleActorIdx       = 0;
    int      mode               = 0;         // 0=None, 1=Oral, 2=Handjob (ONLY called for these!)
    float    dt                 = 0.016f;
    float    entScale           = 1.0f;
    float    basePitchDeg       = 5.0f;      // sosBend * 8 + 5
    float    erectLenMult       = 1.50f;     // kErectShaftLenMult * extLenMult
    float    girthScale[3]      = {1.12f, 1.15f, 1.15f};
    float    defTrans[6][3]     = {};        // exact PenisRig::defTrans
    float    scrotumDefT[3]     = {};        // exact PenisRig::scrotumDefT (for scrotum discriminator!)
    bool     hasScrotumDefT     = false;
    float    pBaseRestW[3]      = {};        // UNSHIFTED world pos of MH_C_PenisBase from BM_pelvisFront
    float    qParW[4]           = {0.0f, 0.0f, 0.0f, 1.0f};  // world rot of BM_pelvisFront
    int      gripCount          = 0;
    GripCandidateInput grips[16];
    int      mouthCount         = 0;
    MouthCandidateInput mouths[8];
};

// Output of unified 13-DOF elastic penis solver.
struct ElasticPenisOutput {
    bool     useDirectElastic   = false;
    float    baseShiftPar[3]    = {0.0f, 0.0f, 0.0f};  // unscaled BM_pelvisFront local offset for MH_C_PenisBase
    float    segPitchRad[6]     = {};
    float    segYawRad[6]       = {};
    float    lenBoost           = 1.0f;                // [0.56 .. 1.10] traction stretch or chin compression
    float    gripLock01         = 0.0f;                // [0..1] attenuates PPA free sway
    float    equivPitchDeltaDeg = 0.0f;                // summary scalar for telemetry / fallback
    float    equivYawRad        = 0.0f;
    uint16_t gripMask           = 0;
    int8_t   oralPartner        = -1;
    int8_t   partnerIdx         = -1;
    float    partnerDist        = 1.0f;
    bool     isPenetrating      = false;
    bool     hardWallClamped    = false;
    int      geoOralActor       = -1;                  // partner actorIdx to stamp g_geoOralGiverSec
    float    maxHandPerpM       = 0.0f;                // diagnostic: worst active grip perpendicular error
    float    mouthPerpM         = 0.0f;                // diagnostic: active mouth perpendicular error
};

// Internal 6-bone FK result in metric BM_pelvisFront local space (origin = pBaseRest).
struct PenisChainFk {
    float p[6][3];      // joint positions 0..5 (m)
    float s[6];         // cumulative arc length (m)
    float t[5][3];      // unit segment tangents 0..4
    float zAx[5][3];    // pitch hinge axes in parent local space
    float yAx[5][3];    // yaw hinge axes in parent local space
    float totalLen;
};

inline void evalPenisChainFK(const float q[kDof],
                             const float stepBase[5][3],  // pre-scaled segment steps (k=1..5) at lenBoost
                             PenisChainFk& fk) {
    fk.p[0][0] = q[0];
    fk.p[0][1] = q[1];
    fk.p[0][2] = q[2];
    fk.s[0]    = 0.0f;

    float qCur[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float axZ[3] = {0.0f, 0.0f, 1.0f};
    const float axY[3] = {0.0f, 1.0f, 0.0f};

    for (int k = 0; k < 5; ++k) {
        const float theta = q[3 + k];
        const float psi   = q[8 + k];

        // Pitch hinge axis before R_z(theta)
        math::qrot(qCur, axZ, fk.zAx[k]);

        const float hz = 0.5f * theta;
        const float qz[4] = {0.0f, 0.0f, std::sin(hz), std::cos(hz)};
        float qAfterZ[4];
        math::qmul(qCur, qz, qAfterZ);
        qmath::normalize(qAfterZ);

        // Yaw hinge axis after R_z(theta), before R_y(psi)
        math::qrot(qAfterZ, axY, fk.yAx[k]);

        const float hy = 0.5f * psi;
        const float qy[4] = {0.0f, std::sin(hy), 0.0f, std::cos(hy)};
        math::qmul(qAfterZ, qy, qCur);
        qmath::normalize(qCur);

        float wStep[3];
        math::qrot(qCur, stepBase[k], wStep);
        fk.p[k + 1][0] = fk.p[k][0] + wStep[0];
        fk.p[k + 1][1] = fk.p[k][1] + wStep[1];
        fk.p[k + 1][2] = fk.p[k][2] + wStep[2];

        const float segL = math::vlen(wStep);
        fk.s[k + 1] = fk.s[k] + segL;
        if (segL > 1e-6f) {
            const float inv = 1.0f / segL;
            fk.t[k][0] = wStep[0] * inv;
            fk.t[k][1] = wStep[1] * inv;
            fk.t[k][2] = wStep[2] * inv;
        } else if (k > 0) {
            std::memcpy(fk.t[k], fk.t[k - 1], 12);
        } else {
            fk.t[k][0] = 0.0f; fk.t[k][1] = 1.0f; fk.t[k][2] = 0.0f;
        }
    }
    fk.totalLen = fk.s[5];
}

// Project a 3D point onto polyline p[0..5], clamped to [sMin, sMax], returning segment index m in 0..4,
// local interpolation u in [0..1], arc length outS, point outP, and tangent outT.
inline float projectOntoPenisChain(const PenisChainFk& fk,
                                   const float pt[3],
                                   float sMin,
                                   float sMax,
                                   int& outSeg,
                                   float& outS,
                                   float outP[3],
                                   float outT[3]) {
    float bestD2 = 1e9f;
    float bestS  = sMin;
    for (int k = 0; k < 5; ++k) {
        float cp[3], u = 0.0f;
        math::closestPointOnSegment(pt, fk.p[k], fk.p[k + 1], cp, u);
        const float dx = pt[0] - cp[0], dy = pt[1] - cp[1], dz = pt[2] - cp[2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD2) {
            bestD2 = d2;
            bestS  = fk.s[k] + u * (fk.s[k + 1] - fk.s[k]);
        }
    }
    const float sLo = std::min(sMin, sMax);
    const float sHi = std::max(sMin, sMax);
    outS = std::clamp(bestS, sLo, sHi);

    outSeg = 4;
    for (int k = 0; k < 5; ++k) {
        if (outS <= fk.s[k + 1] + 1e-6f) {
            outSeg = k;
            break;
        }
    }
    const float ds = fk.s[outSeg + 1] - fk.s[outSeg];
    const float u  = (ds > 1e-6f) ? std::clamp((outS - fk.s[outSeg]) / ds, 0.0f, 1.0f) : 0.0f;
    for (int c = 0; c < 3; ++c) {
        outP[c] = fk.p[outSeg][c] + u * (fk.p[outSeg + 1][c] - fk.p[outSeg][c]);
        outT[c] = fk.t[outSeg][c];
    }
    const float rx = pt[0] - outP[0], ry = pt[1] - outP[1], rz = pt[2] - outP[2];
    return std::sqrt(rx * rx + ry * ry + rz * rz);
}

// In-place 13x13 symmetric positive-definite Cholesky solve: H * x = -g
inline bool solveCholesky13(const float H[kDof][kDof], const float g[kDof], float outDx[kDof]) {
    float L[kDof][kDof] = {};
    for (int i = 0; i < kDof; ++i) {
        for (int j = 0; j <= i; ++j) {
            float sum = H[i][j];
            for (int k = 0; k < j; ++k) sum -= L[i][k] * L[j][k];
            if (i == j) {
                if (sum <= 1e-10f || !std::isfinite(sum)) return false;
                L[i][j] = std::sqrt(sum);
            } else {
                L[i][j] = sum / L[j][j];
            }
        }
    }
    // Forward substitution L * y = -g
    float y[kDof];
    for (int i = 0; i < kDof; ++i) {
        float sum = -g[i];
        for (int k = 0; k < i; ++k) sum -= L[i][k] * y[k];
        y[i] = sum / L[i][i];
    }
    // Back substitution L^T * dx = y
    for (int i = kDof - 1; i >= 0; --i) {
        float sum = y[i];
        for (int k = i + 1; k < kDof; ++k) sum -= L[k][i] * outDx[k];
        outDx[i] = sum / L[i][i];
        if (!std::isfinite(outDx[i])) return false;
    }
    return true;
}

// Build exact anatomical rest vector qRest[13] matching Step 3b / PPA sosBend erection pose!
inline void buildRestState(float basePitchDeg, float outQ[kDof]) {
    static constexpr float kBaseFrac[4] = {0.85f, 0.07f, 0.05f, 0.03f};
    const float pCl = std::clamp(basePitchDeg, -86.0f, 96.0f);
    outQ[0] = outQ[1] = outQ[2] = 0.0f;
    outQ[3] = (90.0f + kBaseFrac[0] * pCl) * kDegToRad;
    outQ[4] = (kBaseFrac[1] * pCl) * kDegToRad;
    outQ[5] = (kBaseFrac[2] * pCl) * kDegToRad;
    outQ[6] = (kBaseFrac[3] * pCl) * kDegToRad;
    outQ[7] = 0.0f;
    for (int k = 0; k < 5; ++k) outQ[8 + k] = 0.0f;
}

// Project state q onto anatomical ROM box + pubic root soft-tissue ellipsoid!
inline void projectStateRom(float q[kDof], float S, bool hardChinActive, const float restDir[3]) {
    // 1. Pubic root soft-tissue ellipsoid (+15mm / -5mm axial along restDir, +/-12mm lateral/vertical)
    const float axLimPos = 0.015f * S;
    const float axLimNeg = -0.005f * S;
    const float latLim   = 0.012f * S;
    float dpAx = q[0] * restDir[0] + q[1] * restDir[1] + q[2] * restDir[2];
    const float dpPerp[3] = {
        q[0] - dpAx * restDir[0],
        q[1] - dpAx * restDir[1],
        q[2] - dpAx * restDir[2],
    };
    const float dpPerpLen = math::vlen(dpPerp);
    dpAx = std::clamp(dpAx, axLimNeg, axLimPos);
    const float axRad = (dpAx >= 0.0f) ? axLimPos : (-axLimNeg);
    const float axFrac = (axRad > 1e-5f) ? (dpAx / axRad) : 0.0f;
    const float perpFrac = (latLim > 1e-5f) ? (dpPerpLen / latLim) : 0.0f;
    const float ell = axFrac * axFrac + perpFrac * perpFrac;
    float sc = 1.0f;
    if (ell > 1.0f) sc = 1.0f / std::sqrt(ell);
    const float finalAx = dpAx * sc;
    for (int c = 0; c < 3; ++c) q[c] = finalAx * restDir[c] + dpPerp[c] * sc;

    // 2. Base suspensory ligament pivot ROM (k=0)
    const float baseLo = (hardChinActive ? (90.0f - 86.0f) : (90.0f - 78.0f)) * kDegToRad;
    const float baseHi = (hardChinActive ? (90.0f + 96.0f) : (90.0f + 88.0f)) * kDegToRad;
    q[3] = std::clamp(q[3], baseLo, baseHi);
    q[8] = std::clamp(q[8], (hardChinActive ? -44.0f : -38.0f) * kDegToRad,
                            (hardChinActive ? +44.0f : +38.0f) * kDegToRad);

    // 3. Per-segment pressurized-beam elliptical cone curvature caps (hydrostatic base-pivot deflection!)
    //    Keep mid-shaft straight under hand grip; allow modestly more give only under hard chin-floor barrier.
    static constexpr float kSegPitchMaxNorm[4] = {4.5f * kDegToRad, 5.0f * kDegToRad, 3.5f * kDegToRad, 1.8f * kDegToRad};
    static constexpr float kSegYawMaxNorm[4]   = {3.5f * kDegToRad, 4.0f * kDegToRad, 2.8f * kDegToRad, 1.5f * kDegToRad};
    static constexpr float kSegPitchMaxChin[4] = {8.0f * kDegToRad, 9.0f * kDegToRad, 6.5f * kDegToRad, 3.5f * kDegToRad};
    static constexpr float kSegYawMaxChin[4]   = {6.5f * kDegToRad, 7.5f * kDegToRad, 5.0f * kDegToRad, 2.5f * kDegToRad};
    const float* segPitchMax = hardChinActive ? kSegPitchMaxChin : kSegPitchMaxNorm;
    const float* segYawMax   = hardChinActive ? kSegYawMaxChin   : kSegYawMaxNorm;
    for (int k = 1; k < 5; ++k) {
        const float pm = segPitchMax[k - 1];
        const float ym = segYawMax[k - 1];
        const float np = q[3 + k] / pm;
        const float ny = q[8 + k] / ym;
        const float r2 = np * np + ny * ny;
        if (r2 > 1.0f) {
            const float invR = 1.0f / std::sqrt(r2);
            q[3 + k] *= invR;
            q[8 + k] *= invR;
        }
    }
}

// ============================================================================
//  Unified 13-DOF Cosserat Projected Levenberg-Marquardt Elastic Penis Solver
// ============================================================================
inline ElasticPenisOutput solveElasticPenis(ElasticPenisState& st,
                                            uint16_t prevGripMask,
                                            int8_t prevOralPartner,
                                            const ElasticPenisInput& in) {
    ElasticPenisOutput out{};
    const float S = (in.entScale > 0.25f) ? in.entScale : 1.0f;

    float qParInv[4];
    math::qconj(in.qParW, qParInv);

    // 1. Pre-compute scaled unstretched erect segment step vectors (k=1..5) and uncompressed length L0
    float baseSteps[5][3];
    float cumSc[3] = {S, S, S};
    constexpr float kPerpMul = 0.35f;  // erect perp damping (1 - 0.65 * 1.0)
    float L0 = 0.0f;
    for (int k = 1; k < 6; ++k) {
        baseSteps[k - 1][0] = in.defTrans[k][0] * in.erectLenMult * cumSc[0];
        baseSteps[k - 1][1] = in.defTrans[k][1] * kPerpMul        * cumSc[1];
        baseSteps[k - 1][2] = in.defTrans[k][2] * kPerpMul        * cumSc[2];
        L0 += math::vlen(baseSteps[k - 1]);
        if (k == 1) {
            cumSc[0] *= in.girthScale[0];
            cumSc[1] *= in.girthScale[1];
            cumSc[2] *= in.girthScale[2];
        }
    }
    if (L0 < 0.05f || !std::isfinite(L0)) return out;

    float qRest[kDof];
    buildRestState(in.basePitchDeg, qRest);

    // Compute rest shaft direction in BM_pelvisFront local space for pubic root ellipsoid orientation
    PenisChainFk fkRest{};
    evalPenisChainFK(qRest, baseSteps, fkRest);
    float restDir[3] = {
        fkRest.p[5][0] - fkRest.p[0][0],
        fkRest.p[5][1] - fkRest.p[0][1],
        fkRest.p[5][2] - fkRest.p[0][2],
    };
    if (!math::vnorm(restDir)) { restDir[0] = 0.0f; restDir[1] = 1.0f; restDir[2] = 0.0f; }

    if (!st.initialized) {
        std::memcpy(st.qCur,  qRest, sizeof(qRest));
        std::memcpy(st.qWarm, qRest, sizeof(qRest));
        st.lenMultCur  = 1.0f;
        st.initialized = true;
    }

    // 2. Evaluate 4-Signal True-Grip Classifier & Hysteresis across all candidate hands
    //    (Mode: 0=None, 1=Oral, 2=Handjob)
    const float Lreach = 1.10f * L0 + 0.015f * S;  // ~217mm for default 184mm shaft
    const bool  isModeOral = (in.mode == 1);
    const bool  isModeHj   = (in.mode == 2);
    const bool  isModeNone = (in.mode == 0);

    struct ActiveGrip {
        int      bitIdx;
        int16_t  actorIdx;
        float    cPar[3];     // cavity center in metric BM_pelvisFront local space
        float    axPar[3];    // oriented unit grip barrel axis
        float    d;           // distance from pBaseRest
        float    w;           // continuous filtered grip weight [0..1]
        float    wAxis;       // barrel tangent alignment confidence [0..1]
        float    bakedW;      // baked shaft-grip weight targeted at this male
    };
    ActiveGrip activeGrips[kMaxGrips];
    int        nActiveGrips = 0;
    uint16_t   newGripMask  = 0;
    float      maxGripW     = 0.0f;
    float      maxGripDist  = 0.0f;
    bool       usedBit[16]  = {};

    const float aIn  = (in.dt > 1e-4f) ? (1.0f - std::exp(-in.dt / 0.025f)) : 1.0f;
    const float aOut = (in.dt > 1e-4f) ? (1.0f - std::exp(-in.dt / 0.140f)) : 1.0f;

    // Prefer partner hands first; allow self-hand only in Handjob or when explicitly baked to self
    for (int gi = 0; gi < in.gripCount; ++gi) {
        const GripCandidateInput& cand = in.grips[gi];
        if (!cand.desc.valid || cand.actorIdx < 0 || cand.actorIdx >= 8) continue;
        const int bitIdx = cand.actorIdx * 2 + (cand.side ? 1 : 0);
        if (bitIdx < 0 || bitIdx >= 16) continue;
        const uint16_t bit = static_cast<uint16_t>(1u << bitIdx);
        const bool wasGripping = (prevGripMask & bit) != 0u;

        // Baked shaft weight applies ONLY if targeted at this male (or untargeted -1)
        const float bakedW = (cand.desc.bakedShaftMaleIdx < 0 || cand.desc.bakedShaftMaleIdx == in.maleActorIdx)
                                 ? cand.desc.bakedShaftW
                                 : 0.0f;
        if (cand.isSelf && !isModeHj && bakedW < 0.50f) continue;

        // Mode gate
        if (isModeNone && !(bakedW >= 0.55f && cand.desc.postureGrip01 >= 0.65f)) continue;

        // Non-body-rest gate
        if (!wasGripping) {
            if (cand.desc.bodyRestFlag != 0u || cand.desc.wBreastCup >= 0.35f) continue;
        } else {
            if (cand.desc.wBreastCup >= 0.60f) continue;
        }

        // Posture + baked track gate
        const bool postureOk = wasGripping
            ? (cand.desc.postureGrip01 >= 0.15f || bakedW >= 0.35f)
            : (cand.desc.postureGrip01 >= 0.45f || (bakedW >= 0.55f && cand.desc.postureGrip01 >= 0.20f));
        if (!postureOk) continue;

        // Transform cavity center & grip axis into male's unshifted BM_pelvisFront metric frame
        const float dvW[3] = {
            cand.desc.cavPos[0] - in.pBaseRestW[0],
            cand.desc.cavPos[1] - in.pBaseRestW[1],
            cand.desc.cavPos[2] - in.pBaseRestW[2],
        };
        float cPar[3], axPar[3];
        math::qrot(qParInv, dvW, cPar);
        math::qrot(qParInv, cand.desc.gripAxis, axPar);
        if (!math::vnorm(axPar)) { axPar[0] = restDir[0]; axPar[1] = restDir[1]; axPar[2] = restDir[2]; }

        const float d = math::vlen(cPar);
        if (!std::isfinite(d) || d < (wasGripping ? 0.018f * S : 0.025f * S)) continue;
        const float maxD = wasGripping ? (Lreach + 0.085f * S) : (Lreach + 0.040f * S);
        if (d > maxD) continue;

        // Angular ROM envelope & barrel-axis alignment against target ray vHat = cPar / d (NOT stale un-aimed shaft!)
        const float invD = 1.0f / d;
        const float vHat[3] = {cPar[0] * invD, cPar[1] * invD, cPar[2] * invD};
        const float absPitch = std::atan2(vHat[1], vHat[0]) * kRadToDeg - 90.0f;
        const float absYawDeg = std::fabs(std::asin(std::clamp(vHat[2], -0.999f, 0.999f))) * kRadToDeg;
        const float pitchLo = wasGripping ? -85.0f : -78.0f;
        const float pitchHi = wasGripping ? +95.0f : +88.0f;
        const float yawLim  = wasGripping ?  60.0f :  52.0f;
        if (absPitch < pitchLo || absPitch > pitchHi || absYawDeg > yawLim) continue;

        const float axDotAbs = std::fabs(math::vdot(axPar, vHat));
        const float minAxDot = wasGripping ? 0.22f : 0.38f;
        // Relax axis dot slightly when baked CF_SHAFT_GRIP strongly confirms a shaft grip
        if (axDotAbs < minAxDot && !(bakedW >= 0.70f && axDotAbs >= 0.18f)) continue;

        // Continuous grip weight (full 1.0 through Lreach + 35mm, smooth fade only past 35..85mm!)
        const float wReach = 1.0f - math::smoothstep(Lreach + 0.035f * S, Lreach + 0.085f * S, d);
        const float wPos   = std::max(math::smoothstep(0.20f, 0.55f, cand.desc.postureGrip01), 0.85f * bakedW);
        const float wRaw   = std::clamp(wReach * wPos * (1.0f - cand.desc.wBreastCup), 0.0f, 1.0f);
        if (wRaw <= 0.02f && !wasGripping) continue;

        usedBit[bitIdx] = true;
        const float prevW = st.gripWeight[bitIdx];
        const float a = (wRaw >= prevW) ? aIn : aOut;
        const float wFilt = prevW + a * (wRaw - prevW);
        st.gripWeight[bitIdx] = wFilt;

        if (wFilt < 0.03f) continue;

        // Sticky axis polarity so tangent alignment never flips 180 deg across perpendicular
        const float rawDot = math::vdot(axPar, vHat);
        if (st.stickyAxisSgn[bitIdx] == 0) {
            st.stickyAxisSgn[bitIdx] = (rawDot >= 0.0f) ? 1 : -1;
        } else if (rawDot * static_cast<float>(st.stickyAxisSgn[bitIdx]) < -0.35f) {
            st.stickyAxisSgn[bitIdx] = (rawDot >= 0.0f) ? 1 : -1;
        }
        const float sgn = static_cast<float>(st.stickyAxisSgn[bitIdx]);
        for (int c = 0; c < 3; ++c) axPar[c] *= sgn;

        if (wRaw >= 0.08f) newGripMask |= bit;
        maxGripW = std::max(maxGripW, wFilt);
        if (wFilt > 0.20f) maxGripDist = std::max(maxGripDist, d);

        if (nActiveGrips < kMaxGrips) {
            ActiveGrip& ag = activeGrips[nActiveGrips++];
            ag.bitIdx   = bitIdx;
            ag.actorIdx = cand.actorIdx;
            std::memcpy(ag.cPar,  cPar,  12);
            std::memcpy(ag.axPar, axPar, 12);
            ag.d     = d;
            ag.w     = wFilt;
            ag.wAxis = math::smoothstep(0.25f, 0.58f, axDotAbs);
            ag.bakedW = bakedW;
        }
    }

    // Decay weights for any hands that were not matched this frame
    for (int b = 0; b < 16; ++b) {
        if (!usedBit[b]) {
            st.gripWeight[b] *= (1.0f - aOut);
            if (st.gripWeight[b] < 0.005f) {
                st.gripWeight[b]    = 0.0f;
                st.stickyAxisSgn[b] = 0;
            }
        }
    }

    // 3. Evaluate Oral Candidate with Scrotum-vs-Oral Discriminator (Fixes ww_anarcis_sack_sucker!)
    //    Use true uncompressed L0 (NOT Lreach!) for oral engagement so hovering mouth in 1H stroking BJ
    //    (e.g. ww_anarcis_backyard_blowjob at 215..228mm) does NOT hijack the shaft out of her fist!
    float pScrPar[3] = {0.0316f * S, -0.0152f * S, 0.0f};
    if (in.hasScrotumDefT) {
        pScrPar[0] = (in.scrotumDefT[0] - in.defTrans[0][0]) * S;
        pScrPar[1] = (in.scrotumDefT[1] - in.defTrans[0][1]) * S;
        pScrPar[2] = (in.scrotumDefT[2] - in.defTrans[0][2]) * S;
    }

    bool  haveMouth      = false;
    bool  mouthEngaged   = false;
    int   bestMouthActor = -1;
    float bestMouthD     = 1e9f;
    float mouthW         = 0.0f;
    float mPar[3]        = {};
    float mFwdPar[3]     = {0.0f, -1.0f, 0.0f};
    float mUpPar[3]      = {-1.0f, 0.0f, 0.0f};
    bool  mHasFwd        = false;
    bool  mHasUp         = false;

    if (isModeOral || isModeNone) {
        constexpr float kOralEngageGap   = 0.020f;
        constexpr float kOralReleaseGap  = 0.050f;
        constexpr float kOralApproachEnd = 0.120f;

        bool bestWas = false;
        for (int mi = 0; mi < in.mouthCount; ++mi) {
            const MouthCandidateInput& mc = in.mouths[mi];
            if (mc.actorIdx < 0 || mc.actorIdx == in.maleActorIdx) continue;
            const float dvW[3] = {
                mc.mouthPosW[0] - in.pBaseRestW[0],
                mc.mouthPosW[1] - in.pBaseRestW[1],
                mc.mouthPosW[2] - in.pBaseRestW[2],
            };
            float locM[3];
            math::qrot(qParInv, dvW, locM);
            const float d = math::vlen(locM);
            if (!std::isfinite(d) || d < 0.004f) continue;

            // Scrotum-vs-Oral Discriminator:
            // If mouth sits right on MH_C_Scrotum below PenisBase (+X is down in BM_pelvisFront),
            // reject oral hijack so scrotum licking doesn't pin the erect shaft downward into the testicles!
            const float dScrVec[3] = {locM[0] - pScrPar[0], locM[1] - pScrPar[1], locM[2] - pScrPar[2]};
            const float dScr = math::vlen(dScrVec);
            const float mPitchDeg = std::atan2(locM[1], locM[0]) * kRadToDeg - 90.0f;
            if (dScr < 0.052f * S && locM[0] > 0.018f * S && mPitchDeg < in.basePitchDeg - 40.0f) {
                continue;
            }

            const bool was = (prevOralPartner == mc.actorIdx);
            const float faceDot = mc.hasFaceFwd ? (-math::vdot(mc.headFwdW, dvW) / d) : 0.0f;

            bool onShaft = false;
            if (isModeOral) {
                onShaft = (d <= L0 + (was ? kOralReleaseGap : kOralEngageGap) * S);
                if (onShaft && !was && !mc.taggedOral && faceDot < -0.10f) onShaft = false;
                if (!onShaft) {
                    if (d >= L0 + kOralApproachEnd * S || d < 0.020f * S) continue;
                    const float invD = 1.0f / d;
                    const float vPar[3] = {locM[0] * invD, locM[1] * invD, locM[2] * invD};
                    if (mPitchDeg < -75.0f || mPitchDeg > 88.0f || std::fabs(vPar[2]) > 0.60f) continue;
                    const float minFace = (d < 0.28f * S) ? -0.10f : 0.15f;
                    if (!mc.taggedOral && faceDot < minFace) continue;
                }
            } else {
                // Mode::None strict close-range fallback (< 0.16m, faceDot >= 0.35)
                if (d >= 0.16f * S || d < 0.020f * S) continue;
                const float invD = 1.0f / d;
                const float vPar[3] = {locM[0] * invD, locM[1] * invD, locM[2] * invD};
                if (mPitchDeg < -75.0f || mPitchDeg > 88.0f || std::fabs(vPar[2]) > 0.60f) continue;
                if (faceDot < 0.35f) continue;
                onShaft = (d <= 0.13f * S);
            }

            const bool better = (!haveMouth) || (onShaft != mouthEngaged ? onShaft : (was != bestWas ? was : d < bestMouthD));
            if (!better) continue;

            haveMouth      = true;
            mouthEngaged   = onShaft;
            bestWas        = was;
            bestMouthActor = mc.actorIdx;
            bestMouthD     = d;
            std::memcpy(mPar, locM, 12);
            mHasFwd = mc.hasFaceFwd;
            mHasUp  = mc.hasLipUp;
            if (mc.hasFaceFwd) {
                math::qrot(qParInv, mc.headFwdW, mFwdPar);
                math::vnorm(mFwdPar);
            }
            if (mc.hasLipUp) {
                math::qrot(qParInv, mc.lipUpW, mUpPar);
                math::vnorm(mUpPar);
            }
        }

        if (haveMouth) {
            if (mouthEngaged) {
                mouthW = 1.0f;
            } else if (nActiveGrips > 0 && maxGripW > 0.25f) {
                // Mouth NOT engaged yet (hovering/foreplay while hand grips shaft): hand owns the penis!
                haveMouth = false;
                mouthW    = 0.0f;
            } else if (isModeOral) {
                mouthW = 1.0f - math::smoothstep(L0 + 0.020f * S, L0 + 0.120f * S, bestMouthD);
            } else {
                mouthW = 1.0f - math::smoothstep(0.11f * S, 0.16f * S, bestMouthD);
            }
        }
    }

    // 3b. Cross-filter false hip/thigh resting hands when mouth is actively engaged on the shaft!
    //     In deep oral scenes (e.g. ww_anarcis_bending_service), a baked CF_SHAFT_GRIP hand resting on the
    //     male's hip/thigh 80-100mm off the base->mouth axis must NOT yank the penis upward into the nose/cheek.
    //     Genuine shaft-gripping hands in HJ+BJ (e.g. OARE_HJAndLicking) sit proximal along the base->mouth ray
    //     (perpD < 50mm) and retain full 1.00 grip weight!
    if (haveMouth && mouthEngaged && bestMouthD > 0.015f * S && nActiveGrips > 0) {
        const float invMD = 1.0f / bestMouthD;
        const float uM[3] = {mPar[0] * invMD, mPar[1] * invMD, mPar[2] * invMD};
        int kept = 0;
        newGripMask = 0;
        maxGripW    = 0.0f;
        maxGripDist = 0.0f;
        for (int h = 0; h < nActiveGrips; ++h) {
            ActiveGrip& ag = activeGrips[h];
            const float sAlong = math::vdot(ag.cPar, uM);
            const float perpV[3] = {
                ag.cPar[0] - sAlong * uM[0],
                ag.cPar[1] - sAlong * uM[1],
                ag.cPar[2] - sAlong * uM[2],
            };
            const float perpD = math::vlen(perpV);
            const float keepFront = math::smoothstep(0.002f * S, 0.022f * S, sAlong);
            const float keepPerp  = 1.0f - math::smoothstep(0.040f * S, 0.065f * S, perpD);
            const float keepPast  = (bestMouthD < 0.115f * S)
                ? (1.0f - math::smoothstep(bestMouthD - 0.015f * S, bestMouthD + 0.015f * S, sAlong) *
                          math::smoothstep(0.028f * S, 0.050f * S, perpD))
                : 1.0f;
            const float keepDeepOral = (ag.bakedW < 0.35f && bestMouthD < 0.068f * S)
                ? math::smoothstep(0.052f * S, 0.075f * S, bestMouthD)
                : 1.0f;
            const float keep = std::min(keepFront, std::min(keepPerp, std::min(keepPast, keepDeepOral)));
            ag.w *= keep;
            if (ag.w >= 0.03f) {
                if (ag.w >= 0.08f) newGripMask |= static_cast<uint16_t>(1u << ag.bitIdx);
                maxGripW = std::max(maxGripW, ag.w);
                if (ag.w > 0.20f) maxGripDist = std::max(maxGripDist, ag.d);
                if (kept != h) activeGrips[kept] = ag;
                ++kept;
            }
        }
        nActiveGrips = kept;
    }

    // 4. Viscoelastic manual traction stretch (1.00 -> 1.10) when gripping hand strokes upper shaft/glans!
    float tgtLenBoost = 1.0f;
    if (nActiveGrips > 0 && maxGripDist > 0.0f) {
        const float stretchFrac = math::smoothstep(0.85f * L0, 1.15f * L0, maxGripDist);
        tgtLenBoost = 1.0f + 0.10f * stretchFrac * std::clamp(maxGripW, 0.0f, 1.0f);
    }

    // Build segment step vectors at tgtLenBoost for LM optimization
    float solveSteps[5][3];
    for (int k = 0; k < 5; ++k) {
        solveSteps[k][0] = baseSteps[k][0] * tgtLenBoost;
        solveSteps[k][1] = baseSteps[k][1];
        solveSteps[k][2] = baseSteps[k][2];
    }

    // 5. Solve 13-DOF Cosserat Projected Levenberg-Marquardt (only when gripped or mouth active!)
    const bool anyConstraint = (nActiveGrips > 0 && maxGripW > 0.03f) || (haveMouth && mouthW > 0.02f);
    float qTarget[kDof];
    std::memcpy(qTarget, qRest, sizeof(qRest));
    bool hardChinClamped = false;

    // Biomechanical elastic stiffnesses: free base-pivot deflection (k=0), stiff hydrostatic beam (k=1..4)
    static constexpr float kRootFwd = 3500.0f;
    static constexpr float kRootLat = 5000.0f;
    static constexpr float kPitchK[5] = {0.70f, 38.0f, 55.0f, 80.0f, 140.0f};
    static constexpr float kYawK[5]   = {1.00f, 44.0f, 65.0f, 95.0f, 160.0f};

    if (anyConstraint) {
        float q[kDof];
        std::memcpy(q, st.qWarm, sizeof(q));
        projectStateRom(q, S, mouthEngaged && mHasUp, restDir);

        auto evalEnergyAndSystem = [&](const float qIn[kDof],
                                       float& outE,
                                       float H[kDof][kDof],
                                       float g[kDof],
                                       bool buildSystem,
                                       bool& outChinHit,
                                       float& outMaxHandPerp,
                                       float& outMouthPerp) {
            outE = 0.0f;
            outChinHit = false;
            outMaxHandPerp = 0.0f;
            outMouthPerp   = 0.0f;
            if (buildSystem) {
                std::memset(H, 0, sizeof(float) * kDof * kDof);
                std::memset(g, 0, sizeof(float) * kDof);
            }

            PenisChainFk fk{};
            evalPenisChainFK(qIn, solveSteps, fk);

            // (A) Elastic restoring energy (root soft-tissue spring + Cosserat bending)
            {
                const float dpAx = qIn[0] * restDir[0] + qIn[1] * restDir[1] + qIn[2] * restDir[2];
                const float dpP[3] = {
                    qIn[0] - dpAx * restDir[0],
                    qIn[1] - dpAx * restDir[1],
                    qIn[2] - dpAx * restDir[2],
                };
                outE += 0.5f * kRootFwd * dpAx * dpAx + 0.5f * kRootLat * math::vdot(dpP, dpP);
                if (buildSystem) {
                    const float dK = kRootFwd - kRootLat;
                    for (int i = 0; i < 3; ++i) {
                        for (int j = 0; j < 3; ++j) {
                            H[i][j] += ((i == j) ? kRootLat : 0.0f) + dK * restDir[i] * restDir[j];
                        }
                        g[i] += kRootFwd * dpAx * restDir[i] + kRootLat * dpP[i];
                    }
                }
                for (int k = 0; k < 5; ++k) {
                    const float ep = qIn[3 + k] - qRest[3 + k];
                    const float ey = qIn[8 + k] - qRest[8 + k];
                    // Downward suspensory ligament tension 1.20x stiffer when bent below rest - 15 deg
                    const float kp = (k == 0 && ep < -15.0f * kDegToRad) ? (kPitchK[0] * 1.20f) : kPitchK[k];
                    const float ky = kYawK[k];
                    outE += 0.5f * kp * ep * ep + 0.5f * ky * ey * ey;
                    if (buildSystem) {
                        H[3 + k][3 + k] += kp;
                        g[3 + k]        += kp * ep;
                        H[8 + k][8 + k] += ky;
                        g[8 + k]        += ky * ey;
                    }
                }
            }

            // Helper to accumulate a scalar residual r with Jacobian row J[kDof] and weight W
            auto accumScalar = [&](float r, const float J[kDof], float W) {
                outE += 0.5f * W * r * r;
                if (!buildSystem) return;
                const float Wr = W * r;
                for (int i = 0; i < kDof; ++i) {
                    const float Ji = J[i];
                    if (Ji == 0.0f) continue;
                    g[i] += Wr * Ji;
                    const float WJi = W * Ji;
                    for (int j = i; j < kDof; ++j) {
                        H[i][j] += WJi * J[j];
                    }
                }
            };

            // Helper to accumulate a 3D residual vector r[3] with 3x13 Jacobian Jp[3][kDof]
            auto buildPointJac = [&](int segM, const float ptOnShaft[3], float Jp[3][kDof]) {
                std::memset(Jp, 0, sizeof(float) * 3 * kDof);
                Jp[0][0] = 1.0f;
                Jp[1][1] = 1.0f;
                Jp[2][2] = 1.0f;
                for (int k = 0; k <= segM; ++k) {
                    const float arm[3] = {
                        ptOnShaft[0] - fk.p[k][0],
                        ptOnShaft[1] - fk.p[k][1],
                        ptOnShaft[2] - fk.p[k][2],
                    };
                    float jp[3], jy[3];
                    math::vcross(fk.zAx[k], arm, jp);
                    math::vcross(fk.yAx[k], arm, jy);
                    for (int c = 0; c < 3; ++c) {
                        Jp[c][3 + k] = jp[c];
                        Jp[c][8 + k] = jy[c];
                    }
                }
            };

            auto buildTanJac = [&](int segM, const float tanVec[3], float Jt[3][kDof]) {
                std::memset(Jt, 0, sizeof(float) * 3 * kDof);
                for (int k = 0; k <= segM; ++k) {
                    float jp[3], jy[3];
                    math::vcross(fk.zAx[k], tanVec, jp);
                    math::vcross(fk.yAx[k], tanVec, jy);
                    for (int c = 0; c < 3; ++c) {
                        Jt[c][3 + k] = jp[c];
                        Jt[c][8 + k] = jy[c];
                    }
                }
            };

            // (B) Gripping Hand Sliding-Sleeve Position & Barrel Tangent Constraints
            float maxHandS = 0.0f;
            const float sHandMin = std::min(0.020f * S, fk.totalLen * 0.16f);
            const float sHandMax = std::max(sHandMin + 0.010f * S, fk.totalLen - 0.012f * S);

            for (int h = 0; h < nActiveGrips; ++h) {
                const ActiveGrip& ag = activeGrips[h];
                int   segM = 0;
                float sH = 0.0f, pS[3], tS[3];
                projectOntoPenisChain(fk, ag.cPar, sHandMin, sHandMax, segM, sH, pS, tS);
                maxHandS = std::max(maxHandS, sH);

                const float rFull[3] = {pS[0] - ag.cPar[0], pS[1] - ag.cPar[1], pS[2] - ag.cPar[2]};
                const float rAx = math::vdot(rFull, tS);
                const float rPerp[3] = {
                    rFull[0] - rAx * tS[0],
                    rFull[1] - rAx * tS[1],
                    rFull[2] - rAx * tS[2],
                };
                outMaxHandPerp = std::max(outMaxHandPerp, math::vlen(rPerp));

                const float wPerp = 1.2e5f * ag.w;
                // Frictionless sliding sleeve mid-shaft; gentle axial traction when pulling past upper shaft/glans!
                const bool tipPull = (sH >= fk.totalLen - 0.016f * S) && (rAx < 0.0f);
                const float wAx = tipPull ? (2.5e4f * ag.w) : 0.0f;

                float Jp[3][kDof];
                if (buildSystem) buildPointJac(segM, pS, Jp);

                // Decompose into perpendicular projection (I - t t^T) + optional axial traction along t
                outE += 0.5f * wPerp * math::vdot(rPerp, rPerp) + 0.5f * wAx * rAx * rAx;
                if (buildSystem) {
                    // Project Jacobian columns onto perpendicular subspace + axial direction
                    float Jperp[3][kDof];
                    float Jax[kDof];
                    for (int j = 0; j < kDof; ++j) {
                        const float dtj = Jp[0][j] * tS[0] + Jp[1][j] * tS[1] + Jp[2][j] * tS[2];
                        Jax[j] = dtj;
                        Jperp[0][j] = Jp[0][j] - dtj * tS[0];
                        Jperp[1][j] = Jp[1][j] - dtj * tS[1];
                        Jperp[2][j] = Jp[2][j] - dtj * tS[2];
                    }
                    for (int c = 0; c < 3; ++c) {
                        const float Wrc = wPerp * rPerp[c];
                        for (int i = 0; i < kDof; ++i) {
                            const float Ji = Jperp[c][i];
                            if (Ji == 0.0f) continue;
                            g[i] += Wrc * Ji;
                            const float WJi = wPerp * Ji;
                            for (int j = i; j < kDof; ++j) H[i][j] += WJi * Jperp[c][j];
                        }
                    }
                    if (wAx > 0.0f) {
                        const float Wra = wAx * rAx;
                        for (int i = 0; i < kDof; ++i) {
                            const float Ji = Jax[i];
                            if (Ji == 0.0f) continue;
                            g[i] += Wra * Ji;
                            const float WJi = wAx * Ji;
                            for (int j = i; j < kDof; ++j) H[i][j] += WJi * Jax[j];
                        }
                    }
                }

                // Gentle grip barrel tangent alignment (pivots straight shaft at base without bending mid-shaft!)
                const float wTan = 2.5f * ag.w * ag.wAxis;
                if (wTan > 0.5f) {
                    const float rTan[3] = {tS[0] - ag.axPar[0], tS[1] - ag.axPar[1], tS[2] - ag.axPar[2]};
                    outE += 0.5f * wTan * math::vdot(rTan, rTan);
                    if (buildSystem) {
                        float Jt[3][kDof];
                        buildTanJac(segM, tS, Jt);
                        for (int c = 0; c < 3; ++c) {
                            const float Wrc = wTan * rTan[c];
                            for (int i = 0; i < kDof; ++i) {
                                const float Ji = Jt[c][i];
                                if (Ji == 0.0f) continue;
                                g[i] += Wrc * Ji;
                                const float WJi = wTan * Ji;
                                for (int j = i; j < kDof; ++j) H[i][j] += WJi * Jt[c][j];
                            }
                        }
                    }
                }
            }

            // (C) Simultaneous Mouth Entry Constraint + Deepthroat Axis + Hard Chin-Floor Barrier
            if (haveMouth && mouthW > 0.02f) {
                const float sMouthMin = std::min(fk.totalLen - 0.010f * S,
                                                 std::max((nActiveGrips > 0 ? maxHandS + 0.038f * S : 0.0f), 0.036f * S));
                int   segM = 4;
                float sM = fk.totalLen, pM[3], tM[3];
                projectOntoPenisChain(fk, mPar, sMouthMin, fk.totalLen, segM, sM, pM, tM);

                const float rFull[3] = {pM[0] - mPar[0], pM[1] - mPar[1], pM[2] - mPar[2]};
                const float rAx = math::vdot(rFull, tM);
                const float rPerp[3] = {
                    rFull[0] - rAx * tM[0],
                    rFull[1] - rAx * tM[1],
                    rFull[2] - rAx * tM[2],
                };
                outMouthPerp = math::vlen(rPerp);

                // When mouth is at the very hilt (d < 4.0cm), don't chase noisy direction from base->mouth:
                // keep full mouth-portal weight down to 42mm so deep blowjobs stay dead-center in the open mouth!
                const float wHiltFade = math::smoothstep(0.020f * S, 0.042f * S, bestMouthD);
                const float wMouthPerp = 2.8e5f * mouthW * wHiltFade;
                if (wMouthPerp > 10.0f) {
                    outE += 0.5f * wMouthPerp * math::vdot(rPerp, rPerp);
                    if (buildSystem) {
                        float Jp[3][kDof];
                        buildPointJac(segM, pM, Jp);
                        float Jperp[3][kDof];
                        for (int j = 0; j < kDof; ++j) {
                            const float dtj = Jp[0][j] * tM[0] + Jp[1][j] * tM[1] + Jp[2][j] * tM[2];
                            Jperp[0][j] = Jp[0][j] - dtj * tM[0];
                            Jperp[1][j] = Jp[1][j] - dtj * tM[1];
                            Jperp[2][j] = Jp[2][j] - dtj * tM[2];
                        }
                        for (int c = 0; c < 3; ++c) {
                            const float Wrc = wMouthPerp * rPerp[c];
                            for (int i = 0; i < kDof; ++i) {
                                const float Ji = Jperp[c][i];
                                if (Ji == 0.0f) continue;
                                g[i] += Wrc * Ji;
                                const float WJi = wMouthPerp * Ji;
                                for (int j = i; j < kDof; ++j) H[i][j] += WJi * Jperp[c][j];
                            }
                        }
                    }
                }
                if (mouthEngaged && mHasFwd && bestMouthD < 0.045f * S) {
                    const float wOralTan = 12.0f * (1.0f - math::smoothstep(0.022f * S, 0.045f * S, bestMouthD));
                    const float rTan[3] = {tM[0] + mFwdPar[0], tM[1] + mFwdPar[1], tM[2] + mFwdPar[2]};
                    outE += 0.5f * wOralTan * math::vdot(rTan, rTan);
                    if (buildSystem) {
                        float Jt[3][kDof];
                        buildTanJac(segM, tM, Jt);
                        for (int c = 0; c < 3; ++c) {
                            const float Wrc = wOralTan * rTan[c];
                            for (int i = 0; i < kDof; ++i) {
                                const float Ji = Jt[c][i];
                                if (Ji == 0.0f) continue;
                                g[i] += Wrc * Ji;
                                const float WJi = wOralTan * Ji;
                                for (int j = i; j < kDof; ++j) H[i][j] += WJi * Jt[c][j];
                            }
                        }
                    }
                }

                // Hard Chin-Floor Barrier: gate on actual intra-oral depth so a downward-angled blowjob
                // does not get yanked upward into the nose/cheek before the tip even enters the mouth!
                if (mouthEngaged && mHasUp && bestMouthD < fk.totalLen - 0.008f * S) {
                    const float tipRel[3] = {fk.p[5][0] - mPar[0], fk.p[5][1] - mPar[1], fk.p[5][2] - mPar[2]};
                    const float tipDepth = mHasFwd ? -math::vdot(tipRel, mFwdPar) : (0.02f * S);
                    if (tipDepth > 0.012f * S) {
                        const float hChin = math::vdot(tipRel, mUpPar) + 0.012f * S;
                        if (hChin < 0.0f) {
                            outChinHit = true;
                            float JpTip[3][kDof];
                            float Jc[kDof] = {};
                            if (buildSystem) {
                                buildPointJac(4, fk.p[5], JpTip);
                                for (int j = 0; j < kDof; ++j) {
                                    Jc[j] = JpTip[0][j] * mUpPar[0] + JpTip[1][j] * mUpPar[1] + JpTip[2][j] * mUpPar[2];
                                }
                            }
                            // Gentle tip-deflection weight (1.2e4) so intra-oral chin barrier NEVER overpowers
                            // the lip-portal constraint wMouthPerp (2.8e5) via the 2.5x tip lever arm; any remaining
                            // hidden intra-oral depth behind the lips is absorbed cleanly by Post-Solve length compression!
                            accumScalar(hChin, Jc, 1.2e4f);
                        }
                    }
                }
            }

            // Mirror upper triangle of H to lower triangle
            if (buildSystem) {
                for (int i = 0; i < kDof; ++i) {
                    for (int j = i + 1; j < kDof; ++j) H[j][i] = H[i][j];
                }
            }
        };

        float lambda = 1e-2f;
        float curE = 0.0f, maxHp = 0.0f, mPerp = 0.0f;
        float H[kDof][kDof], g[kDof];
        bool  chinHit = false;
        evalEnergyAndSystem(q, curE, H, g, true, chinHit, maxHp, mPerp);

        for (int it = 0; it < 7; ++it) {
            float Hd[kDof][kDof];
            std::memcpy(Hd, H, sizeof(H));
            for (int i = 0; i < kDof; ++i) {
                Hd[i][i] += lambda * std::max(1.0f, Hd[i][i]) + 1e-4f;
            }
            float dq[kDof];
            if (!solveCholesky13(Hd, g, dq)) {
                lambda = std::min(1e5f, lambda * 10.0f);
                continue;
            }
            float maxStep = 0.0f;
            float qCand[kDof];
            for (int i = 0; i < kDof; ++i) {
                // Step cap for safe trust-region progress
                const float lim = (i < 3) ? (0.015f * S) : 0.45f;
                const float s   = std::clamp(dq[i], -lim, lim);
                qCand[i] = q[i] + s;
                maxStep  = std::max(maxStep, std::fabs(s));
            }
            projectStateRom(qCand, S, (mouthEngaged && mHasUp), restDir);

            float candE = 0.0f, cHp = 0.0f, cMp = 0.0f;
            bool  cChin = false;
            float Hdummy[kDof][kDof], gdummy[kDof];
            evalEnergyAndSystem(qCand, candE, Hdummy, gdummy, false, cChin, cHp, cMp);

            if (candE <= curE + 1e-5f) {
                std::memcpy(q, qCand, sizeof(q));
                curE = candE;
                chinHit = cChin;
                maxHp = cHp;
                mPerp = cMp;
                lambda = std::max(1e-3f, lambda * 0.5f);
                if (maxStep < 1e-4f) break;
                if (it < 6) evalEnergyAndSystem(q, curE, H, g, true, chinHit, maxHp, mPerp);
            } else {
                lambda = std::min(1e5f, lambda * 4.0f);
            }
        }

        std::memcpy(qTarget,  q, sizeof(q));
        std::memcpy(st.qWarm, q, sizeof(q));
        hardChinClamped    = chinHit;
        out.maxHandPerpM   = maxHp;
        out.mouthPerpM     = mPerp;

        // Exact Post-Solve Chin-Exit Verification (handles extreme inverted/69 angles where ROM saturates!)
        if (mouthEngaged && mHasUp && bestMouthD < L0 * tgtLenBoost) {
            PenisChainFk fkCheck{};
            evalPenisChainFK(qTarget, solveSteps, fkCheck);
            const float tipRel[3] = {fkCheck.p[5][0] - mPar[0], fkCheck.p[5][1] - mPar[1], fkCheck.p[5][2] - mPar[2]};
            const float tipDepth = mHasFwd ? -math::vdot(tipRel, mFwdPar) : (0.02f * S);
            const float tipUp = math::vdot(tipRel, mUpPar);
            if (tipDepth > 0.012f * S && tipUp < -0.012f * S) {
                // Compress shaft length smoothly down to 0.56 so glans tip stays strictly above chin plane!
                const float baseRel[3] = {fkCheck.p[0][0] - mPar[0], fkCheck.p[0][1] - mPar[1], fkCheck.p[0][2] - mPar[2]};
                const float baseUp = math::vdot(baseRel, mUpPar);
                const float chordUp = tipUp - baseUp;
                if (chordUp < -0.015f * S) {
                    const float minRatio = (bestMouthD < 0.115f * S) ? 0.42f : 0.56f;
                    const float safeRatio = std::clamp((-0.012f * S - baseUp) / chordUp, minRatio, 1.0f);
                    tgtLenBoost = std::min(tgtLenBoost, safeRatio);
                    hardChinClamped = true;
                }
            }
        }
    } else {
        // Decay warm-start back toward rest pose cleanly
        std::memcpy(st.qWarm, qRest, sizeof(qRest));
    }

    // 6. Crisp Asymmetric Temporal Tracking (tau=12ms, 540 deg/s when gripped/oral; tau=140ms, 240 deg/s on release)
    const float rawGripLock = std::clamp(maxGripW, 0.0f, 1.0f);
    const float rawOralLock = mouthEngaged ? 1.0f : (haveMouth ? mouthW : 0.0f);
    const float lockTarget  = std::max(rawGripLock, rawOralLock);

    if (in.dt > 1e-4f) {
        const float aLock = (lockTarget >= st.gripLockCur) ? aIn : aOut;
        st.gripLockCur += (rawGripLock - st.gripLockCur) * aLock;
        st.oralLockCur += (rawOralLock - st.oralLockCur) * aLock;

        const float lock = std::clamp(std::max(st.gripLockCur, st.oralLockCur), 0.0f, 1.0f);
        const float tau  = 0.180f + lock * (0.012f - 0.180f);
        const float alpha = 1.0f - std::exp(-in.dt / tau);
        const float maxAngStep = (160.0f + lock * (540.0f - 160.0f)) * kDegToRad * in.dt;
        const float maxPosStep = (0.12f  + lock * (0.50f  - 0.12f))  * S * in.dt;

        for (int i = 0; i < kDof; ++i) {
            float delta = (qTarget[i] - st.qCur[i]) * (hardChinClamped ? 1.0f : alpha);
            if (!hardChinClamped) {
                const float cap = (i < 3) ? maxPosStep : maxAngStep;
                delta = std::clamp(delta, -cap, cap);
            }
            st.qCur[i] += delta;
        }
        projectStateRom(st.qCur, S, hardChinClamped, restDir);
        st.lenMultCur = hardChinClamped ? tgtLenBoost : (st.lenMultCur + (tgtLenBoost - st.lenMultCur) * alpha);
    } else {
        std::memcpy(st.qCur, qTarget, sizeof(qTarget));
        st.lenMultCur  = tgtLenBoost;
        st.gripLockCur = rawGripLock;
        st.oralLockCur = rawOralLock;
    }

    // 6b. Post-Temporal Hard Chin-Exit Guard on LIVE st.qCur!
    //     Gated on actual intra-oral tipDepth > 12mm so forward-bent blowjob angles before mouth entry
    //     never bypass temporal filtering or over-compress the shaft!
    if (mouthEngaged && mHasUp) {
        auto evalCurTipUp = [&](const float qTest[kDof], float lenM,
                                float& outTipUp, float& outBaseUp, float& outTipDepth, float& outLen) {
            float curSteps[5][3];
            for (int k = 0; k < 5; ++k) {
                curSteps[k][0] = baseSteps[k][0] * lenM;
                curSteps[k][1] = baseSteps[k][1];
                curSteps[k][2] = baseSteps[k][2];
            }
            PenisChainFk fkCur{};
            evalPenisChainFK(qTest, curSteps, fkCur);
            outLen = fkCur.totalLen;
            const float tipRel[3]  = {fkCur.p[5][0] - mPar[0], fkCur.p[5][1] - mPar[1], fkCur.p[5][2] - mPar[2]};
            const float baseRel[3] = {fkCur.p[0][0] - mPar[0], fkCur.p[0][1] - mPar[1], fkCur.p[0][2] - mPar[2]};
            outTipUp    = math::vdot(tipRel,  mUpPar);
            outBaseUp   = math::vdot(baseRel, mUpPar);
            outTipDepth = mHasFwd ? -math::vdot(tipRel, mFwdPar) : (0.02f * S);
        };
        float tipUp = 0.0f, baseUp = 0.0f, tipDepth = 0.0f, curLen = 0.0f;
        evalCurTipUp(st.qCur, st.lenMultCur, tipUp, baseUp, tipDepth, curLen);
        if (bestMouthD < curLen - 0.008f * S && tipDepth > 0.012f * S && tipUp < -0.012f * S) {
            // Bypass temporal lag immediately so shaft snaps onto chin-safe solved pose qTarget!
            std::memcpy(st.qCur, qTarget, sizeof(qTarget));
            projectStateRom(st.qCur, S, true, restDir);
            st.lenMultCur = std::min(st.lenMultCur, tgtLenBoost);
            hardChinClamped = true;
            evalCurTipUp(st.qCur, st.lenMultCur, tipUp, baseUp, tipDepth, curLen);
            if (bestMouthD < curLen - 0.008f * S && tipDepth > 0.012f * S && tipUp < -0.012f * S) {
                const float chordUp = tipUp - baseUp;
                if (chordUp < -0.015f * S) {
                    const float minRatio = (bestMouthD < 0.115f * S) ? 0.42f : 0.56f;
                    const float safeRatio = std::clamp((-0.012f * S - baseUp) / chordUp, minRatio, 1.0f);
                    st.lenMultCur = std::min(st.lenMultCur, st.lenMultCur * safeRatio);
                    st.lenMultCur = std::max(minRatio, st.lenMultCur);
                }
            }
        }
    }

    // 7. Pack output (detect whether state has fully returned to rest pose)
    float maxDiffRest = 0.0f;
    for (int i = 0; i < 3; ++i) maxDiffRest = std::max(maxDiffRest, std::fabs(st.qCur[i]) * 20.0f);
    for (int i = 3; i < kDof; ++i) maxDiffRest = std::max(maxDiffRest, std::fabs(st.qCur[i] - qRest[i]));

    out.useDirectElastic = anyConstraint || (maxDiffRest > 0.004f) || (std::fabs(st.lenMultCur - 1.0f) > 0.004f);
    const float invS = 1.0f / S;
    out.baseShiftPar[0] = st.qCur[0] * invS;
    out.baseShiftPar[1] = st.qCur[1] * invS;
    out.baseShiftPar[2] = st.qCur[2] * invS;
    for (int k = 0; k < 5; ++k) {
        out.segPitchRad[k] = st.qCur[3 + k];
        out.segYawRad[k]   = st.qCur[8 + k];
    }
    out.segPitchRad[5] = 0.0f;
    out.segYawRad[5]   = 0.0f;
    out.lenBoost       = std::clamp(st.lenMultCur, 0.42f, 1.12f);
    out.gripLock01     = std::clamp(st.gripLockCur, 0.0f, 1.0f);
    out.gripMask       = newGripMask;
    out.oralPartner    = mouthEngaged ? static_cast<int8_t>(bestMouthActor) : static_cast<int8_t>(-1);
    out.hardWallClamped = hardChinClamped;

    // Summary scalar angles (for telemetry / legacy readers)
    float sumPitchDiff = 0.0f, sumYaw = 0.0f;
    for (int k = 0; k < 5; ++k) {
        sumPitchDiff += (st.qCur[3 + k] - qRest[3 + k]);
        sumYaw       += st.qCur[8 + k];
    }
    out.equivPitchDeltaDeg = sumPitchDiff * kRadToDeg;
    out.equivYawRad        = sumYaw;

    if (mouthEngaged) {
        out.partnerDist   = bestMouthD;
        out.partnerIdx    = static_cast<int8_t>(bestMouthActor);
        out.isPenetrating = true;
    }
    if (haveMouth && bestMouthActor >= 0) {
        out.geoOralActor = bestMouthActor;
    }

    return out;
}

}  // namespace ostim::skel::penisgrip
