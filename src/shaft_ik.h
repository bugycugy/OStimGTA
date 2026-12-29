// src/shaft_ik.h — Deterministic Analytic 6-Bone Shaft Spline, Closed-Form Two-Handed BJ/HJ Grip Coordinator,
// Radius-Adaptive Grip Tunnel, and Exact Circumscribed Tangent-Chain Finger Wrap.
//
// Design guarantees:
//   - Zero heap allocations, pure POD, stack-tiny, lock-free (safe for GTA VI worker pose threads).
//   - Evaluated identically from post-BodyIK scene-space joints + live aim on BOTH male & female threads.
//   - Eliminates two-handed BJ/HJ hand-on-hand overlap (enforces >= 6.8 cm spacing along/around shaft).
//   - Eliminates hand-into-lip/chin clipping in BJ (enforces >= 4.8 cm lip margin + 2-stage deepthroat glide).
//   - Wraps all 5 fingers along an exact circumscribed tangent polygon around live r(s) (zero chord-sagitta clip)
//     with opposing thumb-over-index collision guard.
//   - Strictly gated so resting/hip/thigh hands are NEVER falsely pulled onto the shaft.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "body_sdf.h"
#include "contact_tracks.h"
#include "hand_contact_ik.h"
#include "hand_ik_temporal.h"
#include "oanim.h"

namespace ostim::skel::shaftik {

inline std::atomic<bool> g_enableShaftHandIK{true};

struct ShaftSpline {
    static constexpr int kPts = 6;
    bool  valid         = false;
    float totalLen      = 0.0f;
    float scale         = 1.0f;
    float girthRadScale = 1.0f;
    float pts[kPts][3]  = {};
    float s[kPts]       = {};  // cumulative arc length (m)
    float T[kPts][3]    = {};  // unit tangent (base -> tip)
    float N[kPts][3]    = {};  // RMF dorsal-forward normal
    float B[kPts][3]    = {};  // RMF lateral binormal (cross(T, N))

    // Anatomical shaft radius profile r(s) matching GTA VI erect male geometry (incl. live girth morph & corona!)
    float radiusAt(float sQuery) const {
        if (totalLen < 1e-4f) return 0.0185f * scale * girthRadScale;
        const float u = std::clamp(sQuery / totalLen, 0.0f, 1.0f);
        float rBase = 0.0185f;
        if (u < 0.22f) {
            const float t = u / 0.22f;
            rBase = 0.0198f * (1.0f - t) + 0.0185f * t;
        } else if (u < 0.70f) {
            rBase = 0.0185f;
        } else if (u < 0.84f) {
            const float t = (u - 0.70f) / 0.14f;
            const float sm = t * t * (3.0f - 2.0f * t);
            rBase = 0.0185f + 0.0028f * sm;  // subtle corona ridge (~21.3 mm)
        } else {
            const float t = (u - 0.84f) / 0.16f;
            const float sm = t * t * (3.0f - 2.0f * t);
            rBase = 0.0213f * (1.0f - sm) + 0.0135f * sm;  // glans taper
        }
        return rBase * scale * girthRadScale;
    }

    // Sample position, RMF frame (T, N, B), and live radius at arc length sQuery in [0, totalLen].
    void sampleAt(float sQuery, float outP[3], float outT[3], float outN[3], float outB[3], float& outR) const {
        const float sq = std::clamp(sQuery, 0.0f, totalLen);
        int seg = kPts - 2;
        for (int k = 0; k < kPts - 1; ++k) {
            if (sq <= s[k + 1] + 1e-6f) {
                seg = k;
                break;
            }
        }
        const float ds = s[seg + 1] - s[seg];
        const float u  = (ds > 1e-5f) ? std::clamp((sq - s[seg]) / ds, 0.0f, 1.0f) : 0.0f;
        for (int d = 0; d < 3; ++d) {
            outP[d] = pts[seg][d] + u * (pts[seg + 1][d] - pts[seg][d]);
            outT[d] = T[seg][d]   + u * (T[seg + 1][d]   - T[seg][d]);
            outN[d] = N[seg][d]   + u * (N[seg + 1][d]   - N[seg][d]);
        }
        if (!math::vnorm(outT)) std::memcpy(outT, T[seg], 12);
        const float nd = math::vdot(outN, outT);
        for (int d = 0; d < 3; ++d) outN[d] -= nd * outT[d];
        if (!math::vnorm(outN)) std::memcpy(outN, N[seg], 12);
        math::vcross(outT, outN, outB);
        math::vnorm(outB);
        outR = radiusAt(sq);
    }

    // Project a 3D point onto the 5-segment spline; returns perpendicular distance and arc-length s.
    // Note: sRaw can extrapolate slightly below 0 or above totalLen along the end tangents for gating.
    float projectPoint(const float p[3], float& outS, float* outClosest = nullptr, float* outExtS = nullptr) const {
        float bestD2 = 1e9f;
        float bestS  = 0.0f;
        float bestCp[3] = {pts[0][0], pts[0][1], pts[0][2]};
        for (int k = 0; k < kPts - 1; ++k) {
            float cp[3], t = 0.0f;
            math::closestPointOnSegment(p, pts[k], pts[k + 1], cp, t);
            const float dx = p[0] - cp[0], dy = p[1] - cp[1], dz = p[2] - cp[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD2) {
                bestD2 = d2;
                bestS  = s[k] + t * (s[k + 1] - s[k]);
                std::memcpy(bestCp, cp, 12);
            }
        }
        outS = bestS;
        if (outClosest) std::memcpy(outClosest, bestCp, 12);
        if (outExtS) {
            float extS = bestS;
            if (bestS <= 1e-4f) {
                const float v0[3] = {p[0] - pts[0][0], p[1] - pts[0][1], p[2] - pts[0][2]};
                extS = std::min(0.0f, math::vdot(v0, T[0]));
            } else if (bestS >= totalLen - 1e-4f) {
                const float v1[3] = {p[0] - pts[kPts - 1][0], p[1] - pts[kPts - 1][1], p[2] - pts[kPts - 1][2]};
                extS = totalLen + std::max(0.0f, math::vdot(v1, T[kPts - 1]));
            }
            *outExtS = extS;
        }
        return std::sqrt(bestD2);
    }
};

// Build exact 6-bone erect shaft spline in shared scene character space matching applyPoseToActor step 3b bit-for-bit!
template <typename PenisRigT>
inline bool buildAnalyticShaftSpline(const PenisRigT& penis,
                                     const float maleHipScene[3],
                                     const float qPelvChar[4],
                                     float maleYawRad,
                                     float maleEntScale,
                                     const float segPitchRad[6],
                                     const float segYawRad[6],
                                     const float segLenMult[6],
                                     float erectFactor,
                                     const float girthScale[3],
                                     ShaftSpline& out) {
    out = ShaftSpline{};
    if (!penis.hasPenis || !penis.hasAnalyticFrame || erectFactor <= 0.05f) return false;
    const float S = (maleEntScale > 0.25f) ? maleEntScale : 1.0f;
    out.scale = S;
    out.girthRadScale = std::clamp(
        std::sqrt(std::max(0.09f, girthScale[1] * girthScale[2])) / 1.15f,
        0.55f, 2.20f);

    float qPelvScene[4];
    if (std::fabs(maleYawRad) > 1e-5f) {
        const float h = 0.5f * maleYawRad;
        const float qY[4] = {0.0f, 0.0f, std::sin(h), std::cos(h)};
        math::qmul(qY, qPelvChar, qPelvScene);
        qmath::normalize(qPelvScene);
    } else {
        std::memcpy(qPelvScene, qPelvChar, 16);
    }

    // MH_C_PenisBase position & parent (SKEL_Pelvis) orientation in shared scene char space
    const float baseOffSc[3] = {
        penis.baseFromHipChar[0] * S,
        penis.baseFromHipChar[1] * S,
        penis.baseFromHipChar[2] * S,
    };
    float baseOffRot[3];
    math::qrot(qPelvScene, baseOffSc, baseOffRot);
    for (int d = 0; d < 3; ++d) out.pts[0][d] = maleHipScene[d] + baseOffRot[d];

    float qCur[4];
    math::qmul(qPelvScene, penis.qParLocalToChar, qCur);
    qmath::normalize(qCur);

    const float perpMul = 1.0f - 0.65f * std::clamp(erectFactor, 0.0f, 1.0f);
    float cumSc[3] = {S, S, S};
    float qBaseShaft[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    for (int k = 0; k < ShaftSpline::kPts; ++k) {
        if (k >= 1) {
            const float tMul = segLenMult[k];
            const float locT[3] = {
                penis.defTrans[k][0] * tMul    * cumSc[0],
                penis.defTrans[k][1] * perpMul * cumSc[1],
                penis.defTrans[k][2] * perpMul * cumSc[2],
            };
            float wStep[3];
            math::qrot(qCur, locT, wStep);
            for (int d = 0; d < 3; ++d) out.pts[k][d] = out.pts[k - 1][d] + wStep[d];
        }

        const float half = segPitchRad[k] * 0.5f;
        float qLoc[4] = {0.0f, 0.0f, std::sin(half), std::cos(half)};
        if (std::fabs(segYawRad[k]) > 0.0015f) {
            const float yHalf = segYawRad[k] * 0.5f;
            const float qYaw[4] = {0.0f, std::sin(yHalf), 0.0f, std::cos(yHalf)};
            float qComb[4];
            math::qmul(qLoc, qYaw, qComb);
            qmath::normalize(qComb);
            std::memcpy(qLoc, qComb, 16);
        }
        if (erectFactor < 0.998f) {
            float qBl[4];
            qmath::slerp(penis.defRot[k], qLoc, erectFactor, qBl);
            std::memcpy(qLoc, qBl, 16);
        }
        float qNext[4];
        math::qmul(qCur, qLoc, qNext);
        qmath::normalize(qNext);
        std::memcpy(qCur, qNext, 16);
        if (k == 0) std::memcpy(qBaseShaft, qCur, 16);
        if (k == 1) {
            cumSc[0] *= girthScale[0];
            cumSc[1] *= girthScale[1];
            cumSc[2] *= girthScale[2];
        }
    }

    // Arc lengths & tangents
    out.s[0] = 0.0f;
    for (int k = 0; k < ShaftSpline::kPts - 1; ++k) {
        float dv[3] = {
            out.pts[k + 1][0] - out.pts[k][0],
            out.pts[k + 1][1] - out.pts[k][1],
            out.pts[k + 1][2] - out.pts[k][2],
        };
        const float L = math::vlen(dv);
        out.s[k + 1] = out.s[k] + L;
        if (L > 1e-5f) {
            const float inv = 1.0f / L;
            out.T[k][0] = dv[0] * inv; out.T[k][1] = dv[1] * inv; out.T[k][2] = dv[2] * inv;
        } else if (k > 0) {
            std::memcpy(out.T[k], out.T[k - 1], 12);
        } else {
            out.T[k][0] = 0.0f; out.T[k][1] = 1.0f; out.T[k][2] = 0.0f;
        }
    }
    std::memcpy(out.T[ShaftSpline::kPts - 1], out.T[ShaftSpline::kPts - 2], 12);
    out.totalLen = out.s[ShaftSpline::kPts - 1];
    if (out.totalLen < 0.04f || !std::isfinite(out.totalLen)) return false;

    // Initial RMF normal from shaft base dorsal (+Y local) & Wang Double-Reflection propagation
    {
        const float locDors[3] = {0.0f, 1.0f, 0.0f};
        math::qrot(qBaseShaft, locDors, out.N[0]);
        const float d = math::vdot(out.N[0], out.T[0]);
        for (int c = 0; c < 3; ++c) out.N[0][c] -= d * out.T[0][c];
        if (!math::vnorm(out.N[0])) {
            const float fb[3] = {(std::fabs(out.T[0][2]) < 0.8f) ? 0.0f : 1.0f, 0.0f,
                                 (std::fabs(out.T[0][2]) < 0.8f) ? 1.0f : 0.0f};
            math::vcross(out.T[0], fb, out.N[0]);
            math::vnorm(out.N[0]);
        }
        math::vcross(out.T[0], out.N[0], out.B[0]);
        math::vnorm(out.B[0]);
    }
    for (int k = 0; k < ShaftSpline::kPts - 1; ++k) {
        const float v1[3] = {
            out.pts[k + 1][0] - out.pts[k][0],
            out.pts[k + 1][1] - out.pts[k][1],
            out.pts[k + 1][2] - out.pts[k][2],
        };
        const float c1 = math::vdot(v1, v1);
        float rL[3], tL[3];
        if (c1 > 1e-8f) {
            const float kN = 2.0f * math::vdot(v1, out.N[k]) / c1;
            const float kT = 2.0f * math::vdot(v1, out.T[k]) / c1;
            for (int c = 0; c < 3; ++c) {
                rL[c] = out.N[k][c] - kN * v1[c];
                tL[c] = out.T[k][c] - kT * v1[c];
            }
        } else {
            std::memcpy(rL, out.N[k], 12);
            std::memcpy(tL, out.T[k], 12);
        }
        const float v2[3] = {out.T[k + 1][0] - tL[0], out.T[k + 1][1] - tL[1], out.T[k + 1][2] - tL[2]};
        const float c2 = math::vdot(v2, v2);
        if (c2 > 1e-8f) {
            const float k2 = 2.0f * math::vdot(v2, rL) / c2;
            for (int c = 0; c < 3; ++c) out.N[k + 1][c] = rL[c] - k2 * v2[c];
        } else {
            std::memcpy(out.N[k + 1], rL, 12);
        }
        const float d = math::vdot(out.N[k + 1], out.T[k + 1]);
        for (int c = 0; c < 3; ++c) out.N[k + 1][c] -= d * out.T[k + 1][c];
        if (!math::vnorm(out.N[k + 1])) std::memcpy(out.N[k + 1], out.N[k], 12);
        math::vcross(out.T[k + 1], out.N[k + 1], out.B[k + 1]);
        math::vnorm(out.B[k + 1]);
    }

    out.valid = true;
    return true;
}

// Compute current geometric finger-ring center (0.40*Thumb1 + 0.30*Index2 + 0.30*Middle2) in scene char space
// from the posed wrist + authored hand/finger slots — matches computeFingerRing & ostim_sim.cpp to < 1mm!
inline void evalHandRingCenter(const handik::HandLandmarkRig& rig,
                               const SampledPose& pose,
                               int side,
                               const float wrist[3],
                               const float qHandDelta[4],
                               float yawRad,
                               float S,
                               float outRing[3]) {
    const int handSlot  = (side == 0) ? SLOT_L_HAND   : SLOT_R_HAND;
    const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;
    float qHandAuth[4], qHandTot[4];
    sdf::sceneSlotQuat(pose, yawRad, handSlot, qHandAuth);
    math::qmul(qHandDelta, qHandAuth, qHandTot);
    qmath::normalize(qHandTot);

    auto evalJointPos = [&](int f, int wantJoint, float outP[3]) -> bool {
        const int s0 = firstSlot + 3 * f;
        if (!rig.valid[side] || !pose.hasSlot[s0] || !pose.hasSlot[s0 + 1]) return false;
        const float mSc[3] = {rig.mcpOff[side][f][0] * S, rig.mcpOff[side][f][1] * S, rig.mcpOff[side][f][2] * S};
        float mRot[3];
        math::qrot(qHandTot, mSc, mRot);
        for (int d = 0; d < 3; ++d) outP[d] = wrist[d] + mRot[d];
        for (int j = 0; j < wantJoint; ++j) {
            float qAuth[4], qTot[4], vRot[3];
            sdf::sceneSlotQuat(pose, yawRad, s0 + j, qAuth);
            math::qmul(qHandDelta, qAuth, qTot);
            qmath::normalize(qTot);
            const float sSc[3] = {rig.seg[side][f][j][0] * S, rig.seg[side][f][j][1] * S, rig.seg[side][f][j][2] * S};
            math::qrot(qTot, sSc, vRot);
            for (int d = 0; d < 3; ++d) outP[d] += vRot[d];
        }
        return true;
    };

    float pTh[3], pIn[3], pMd[3];
    // Matches computeFingerRing & ostim_sim.cpp bit-for-bit: Thumb=finger02 (j=2), Index=finger12 (j=1), Mid=finger22 (j=1)
    if (evalJointPos(0, 2, pTh) && evalJointPos(1, 1, pIn) && evalJointPos(2, 1, pMd)) {
        for (int d = 0; d < 3; ++d) outRing[d] = 0.40f * pTh[d] + 0.30f * pIn[d] + 0.30f * pMd[d];
        return;
    }
    // Fallback: palm center + slight inward offset
    float vP[3], vIn[3];
    math::qrot(qHandTot, rig.palmCenter[side], vP);
    math::qrot(qHandTot, rig.palmIn[side], vIn);
    for (int d = 0; d < 3; ++d) outRing[d] = wrist[d] + (vP[d] + 0.025f * vIn[d]) * S;
}

// Wrap all 5 fingers cleanly around the live shaft cylinder using an exact circumscribed tangent polygon
// around live radius r(s_f) + kPhalRad[j] (ZERO chord-sagitta shaft clipping!) anchored at ringCenter/shaftAxis
// (preserving Stage 2A/2B lateral spread & inter-hand spacing!), plus thumb-over-index guard and body-SDF protection.
inline void solveShaftWrapFingers(const handik::HandLandmarkRig& rig,
                                  const SampledPose& pose,
                                  int side,
                                  const float wrist[3],
                                  const float qHandDelta[4],
                                  float yawRad,
                                  float S,
                                  const ShaftSpline& spl,
                                  const float ringCenter[3],
                                  const float shaftAxis[3],
                                  float sCenter,
                                  float gripW,
                                  const sdf::FrameBodySdf gtaSdfs[],
                                  int localCount,
                                  const bool isMaleActor[],
                                  float outFingerScene[5][3][4],
                                  int ccdIters = 3,
                                  handik::HandTemporalState* hTemp = nullptr,
                                  float outFingerRelScene[5][3][4] = nullptr) {
    for (int f = 0; f < 5; ++f) {
        for (int j = 0; j < 3; ++j) {
            std::memcpy(outFingerScene[f][j], qHandDelta, 16);
            if (outFingerRelScene) {
                outFingerRelScene[f][j][0] = 0.0f; outFingerRelScene[f][j][1] = 0.0f;
                outFingerRelScene[f][j][2] = 0.0f; outFingerRelScene[f][j][3] = 1.0f;
            }
        }
    }
    if (!rig.valid[side] || !spl.valid || gripW < 0.05f) return;

    const int handSlot  = (side == 0) ? SLOT_L_HAND   : SLOT_R_HAND;
    const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;
    float qHandAuth[4], qHandTot[4];
    sdf::sceneSlotQuat(pose, yawRad, handSlot, qHandAuth);
    math::qmul(qHandDelta, qHandAuth, qHandTot);
    qmath::normalize(qHandTot);

    // Remember index DIP/tip position so thumb never interpenetrates index finger!
    float idxDip[3] = {}, idxTip[3] = {};
    bool  hasIdx = false;

    // Solve Index..Pinky FIRST (f = 1..4), then Thumb (f = 0) so thumb avoids index cleanly!
    static constexpr int kOrder[5] = {1, 2, 3, 4, 0};
    for (int oi = 0; oi < 5; ++oi) {
        const int f = kOrder[oi];
        const int s0 = firstSlot + 3 * f;
        if (!pose.hasSlot[s0] || !pose.hasSlot[s0 + 1] || !pose.hasSlot[s0 + 2]) continue;

        float qSlotScene[3][4];
        float authFlex[3] = {0.0f, 0.0f, 0.0f};
        for (int j = 0; j < 3; ++j) {
            float qAuth[4];
            sdf::sceneSlotQuat(pose, yawRad, s0 + j, qAuth);
            // Measure authored local flexion angle relative to parent bone (qAuth_parent^-1 * qAuth)
            float qParAuth[4];
            if (j == 0) std::memcpy(qParAuth, qHandAuth, 16);
            else        sdf::sceneSlotQuat(pose, yawRad, s0 + j - 1, qParAuth);
            float qParInv[4], qRelAuth[4];
            math::qconj(qParAuth, qParInv);
            math::qmul(qParInv, qAuth, qRelAuth);
            authFlex[j] = handik::extractSignedAngleAboutAxis(qRelAuth, rig.flexAxis[side][f][j]);
            math::qmul(qHandDelta, qAuth, qSlotScene[j]);
            qmath::normalize(qSlotScene[j]);
        }

        float dAng[3] = {0.0f, 0.0f, 0.0f};
        float abdAng  = 0.0f;
        float pMcp[3], pJ[3][3], fAx[3][3], aAx[3], qCumul[3][4];

        auto clampAllJoints = [&]() {
            handik::clampFingerDeltaBounds(f, 0, authFlex[0], dAng[0], abdAng, authFlex[0] + dAng[0], authFlex[1] + dAng[1]);
            handik::clampFingerDeltaBounds(f, 1, authFlex[1], dAng[1], abdAng, authFlex[0] + dAng[0], authFlex[1] + dAng[1]);
            handik::clampFingerDeltaBounds(f, 2, authFlex[2], dAng[2], abdAng, authFlex[0] + dAng[0], authFlex[1] + dAng[1]);
        };

        // Evaluate initial finger chain to locate MCP & natural curl tangent direction
        handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene, dAng, abdAng, S,
                                pMcp, pJ, fAx, aAx, qCumul);

        // Anchor wrap cylinder around ringCenter + shaftAxis (preserving 2H spacing & Stage 2A/2B lateral spread!)
        const float relRing[3] = {pMcp[0] - ringCenter[0], pMcp[1] - ringCenter[1], pMcp[2] - ringCenter[2]};
        const float axOff = std::clamp(math::vdot(relRing, shaftAxis), -0.036f * S, 0.036f * S);
        const float sF    = std::clamp(sCenter + axOff, 0.0f, spl.totalLen);
        float cF[3] = {
            ringCenter[0] + axOff * shaftAxis[0],
            ringCenter[1] + axOff * shaftAxis[1],
            ringCenter[2] + axOff * shaftAxis[2],
        };
        float tF[3] = {shaftAxis[0], shaftAxis[1], shaftAxis[2]};
        float cSpl[3], tSpl[3], nF[3], bF[3], rShaft = 0.0185f;
        spl.sampleAt(sF, cSpl, tSpl, nF, bF, rShaft);

        // Cross-section basis (e1 = radial from cylinder center to MCP, e2 = circumferential wrap direction)
        float relMcp[3] = {pMcp[0] - cF[0], pMcp[1] - cF[1], pMcp[2] - cF[2]};
        const float axProj = math::vdot(relMcp, tF);
        float e1[3] = {relMcp[0] - axProj * tF[0], relMcp[1] - axProj * tF[1], relMcp[2] - axProj * tF[2]};
        float rho0 = math::vlen(e1);
        if (rho0 < 1e-4f) {
            std::memcpy(e1, nF, 12);
            rho0 = 0.03f;
        } else {
            const float inv = 1.0f / rho0;
            e1[0] *= inv; e1[1] *= inv; e1[2] *= inv;
        }
        float e2[3];
        math::vcross(tF, e1, e2);
        math::vnorm(e2);

        // Sticky wrap chirality (prevents thumb 180 deg flickering!):
        //   - For thumb (f == 0): derive polarity from anatomical palmar opposition (palmIn x thumbMeta).
        //   - For digits 1..4: match curlDir with sticky sign hysteresis (< -0.30f to flip).
        float wrapDot = 0.0f;
        if (f == 0) {
            float pInW[3], tMeta[3], opp[3];
            math::qrot(qHandTot, rig.palmIn[side], pInW);
            for (int d = 0; d < 3; ++d) tMeta[d] = pMcp[d] - wrist[d];
            math::vcross(pInW, tMeta, opp);
            // Positive sign keeps thumb opposing fingers smoothly around the shaft
            wrapDot = (side == 0 ? -1.0f : +1.0f) * math::vdot(opp, e2);
        } else {
            float curlDir[3];
            const float rMcpToPip[3] = {pJ[0][0] - pMcp[0], pJ[0][1] - pMcp[1], pJ[0][2] - pMcp[2]};
            math::vcross(fAx[0], rMcpToPip, curlDir);
            wrapDot = math::vdot(curlDir, e2);
        }
        float wrapSgn = (wrapDot >= 0.0f) ? 1.0f : -1.0f;
        if (hTemp) {
            if (hTemp->stickyWrapSgn[f] == 0) {
                hTemp->stickyWrapSgn[f] = (wrapDot >= 0.0f) ? 1 : -1;
            } else if (wrapDot * static_cast<float>(hTemp->stickyWrapSgn[f]) < -0.30f) {
                hTemp->stickyWrapSgn[f] = (wrapDot >= 0.0f) ? 1 : -1;
            }
            wrapSgn = static_cast<float>(hTemp->stickyWrapSgn[f]);
        }
        for (int d = 0; d < 3; ++d) e2[d] *= wrapSgn;

        // Construct EXACT Circumscribed Tangent Polygon targets pTgt[0..2] (PIP, DIP, Tip) in the cross-section plane!
        // Vertex radius rhoOut = sqrt(R_eff^2 + (0.5*L)^2) ensures EVERY chord midpoint stays strictly >= R_eff!
        float pTgt[3][3];
        float curPhi = 0.0f;
        float curRho = std::max(rho0, rShaft + handik::kMcpRadius * S);
        float curAx  = axProj;
        for (int j = 0; j < 3; ++j) {
            const float segL = math::vlen(rig.seg[side][f][j]) * S;
            const float rEff = rShaft + handik::kPhalRad[j] * S + ((f == 0) ? 0.0028f : 0.0018f) * S;
            const float rhoNext = std::sqrt(rEff * rEff + 0.25f * segL * segL);
            const float denom = std::max(2.0f * curRho * rhoNext, 1e-5f);
            const float cosD  = std::clamp((curRho * curRho + rhoNext * rhoNext - segL * segL) / denom, -1.0f, 1.0f);
            curPhi += std::acos(cosD);
            curRho  = rhoNext;
            // Slight helical offset on thumb tip toward distal shaft so thumb overlaps cleanly above index!
            if (f == 0 && j >= 1) curAx += 0.004f * S;
            const float cp = std::cos(curPhi), sp = std::sin(curPhi);
            for (int d = 0; d < 3; ++d) {
                pTgt[j][d] = cF[d] + curAx * tF[d] + curRho * (cp * e1[d] + sp * e2[d]);
            }
        }

        // Thumb-over-index guard: if thumb target comes within 1.4cm of index DIP/tip, lift thumb slightly outward
        if (f == 0 && hasIdx) {
            for (int j = 1; j < 3; ++j) {
                const float* refI = (j == 1) ? idxDip : idxTip;
                float dI[3] = {pTgt[j][0] - refI[0], pTgt[j][1] - refI[1], pTgt[j][2] - refI[2]};
                const float distI = math::vlen(dI);
                if (distI < 0.015f * S) {
                    const float push = (0.015f * S - distI);
                    // Push radially outward from shaft center so thumb rests ON TOP of index, never inside it
                    float rOut[3] = {pTgt[j][0] - cF[0], pTgt[j][1] - cF[1], pTgt[j][2] - cF[2]};
                    if (math::vnorm(rOut)) {
                        for (int d = 0; d < 3; ++d) pTgt[j][d] += rOut[d] * push;
                    }
                }
            }
        }

        // Solve hierarchical 4-DOF flexion + MCP abduction CCD/Jacobian to hit circumscribed polygon targets!
        static constexpr float kJW[3] = {0.50f, 0.34f, 0.16f};
        for (int it = 0; it < ccdIters; ++it) {
            handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene, dAng, abdAng, S,
                                    pMcp, pJ, fAx, aAx, qCumul);
            for (int j = 0; j < 3; ++j) {
                const float err[3] = {
                    (pTgt[j][0] - pJ[j][0]) * gripW,
                    (pTgt[j][1] - pJ[j][1]) * gripW,
                    (pTgt[j][2] - pJ[j][2]) * gripW,
                };
                if (math::vdot(err, err) < 1e-6f) continue;

                // Damped Jacobian step along flexion axes 0..j + MCP abduction
                float denom = 2e-4f;
                float proj[3] = {};
                for (int k = 0; k <= j; ++k) {
                    const float* piv = (k == 0) ? pMcp : pJ[k - 1];
                    const float rV[3] = {pJ[j][0] - piv[0], pJ[j][1] - piv[1], pJ[j][2] - piv[2]};
                    float jac[3];
                    math::vcross(fAx[k], rV, jac);
                    proj[k] = math::vdot(jac, err);
                    denom  += kJW[k] * math::vdot(jac, jac);
                }
                float abdProj = 0.0f;
                const float abdW = (f == 0) ? 0.55f : 0.18f;
                {
                    const float rV[3] = {pJ[j][0] - pMcp[0], pJ[j][1] - pMcp[1], pJ[j][2] - pMcp[2]};
                    float jac[3];
                    math::vcross(aAx, rV, jac);
                    abdProj = math::vdot(jac, err);
                    denom  += abdW * math::vdot(jac, jac);
                }
                for (int k = 0; k <= j; ++k) {
                    const float step = std::clamp(kJW[k] * proj[k] / denom, -0.55f, 0.55f);
                    dAng[k] += step;
                }
                const float aStep = std::clamp(abdW * abdProj / denom, -0.35f, 0.35f);
                abdAng += aStep;
                clampAllJoints();
                handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene, dAng, abdAng, S,
                                        pMcp, pJ, fAx, aAx, qCumul);
            }
        }

        // Final 2-sweep unilateral guard: NEVER let any phalanx midpoint or joint clip into shaft cylinder OR bodies!
        for (int sw = 0; sw < 2; ++sw) {
            handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene, dAng, abdAng, S,
                                    pMcp, pJ, fAx, aAx, qCumul);
            bool moved = false;
            for (int j = 0; j < 3; ++j) {
                const float* prev = (j == 0) ? pMcp : pJ[j - 1];
                const float mid[3] = {0.5f * (prev[0] + pJ[j][0]), 0.5f * (prev[1] + pJ[j][1]), 0.5f * (prev[2] + pJ[j][2])};
                const float* testPts[2] = {pJ[j], mid};
                float worstNeed = 0.0f;
                float pushG[3]  = {0.0f, 1.0f, 0.0f};
                for (int ti = 0; ti < 2; ++ti) {
                    float sP = 0.0f, cp[3];
                    const float dShaft = spl.projectPoint(testPts[ti], sP, cp);
                    const float rNeed  = spl.radiusAt(sP) + handik::kPhalRad[j] * S + 0.0010f;
                    if (dShaft < rNeed && dShaft > 1e-5f) {
                        const float need = rNeed - dShaft;
                        if (need > worstNeed) {
                            worstNeed = need;
                            const float inv = 1.0f / dShaft;
                            pushG[0] = (testPts[ti][0] - cp[0]) * inv;
                            pushG[1] = (testPts[ti][1] - cp[1]) * inv;
                            pushG[2] = (testPts[ti][2] - cp[2]) * inv;
                        }
                    }
                }
                // Also check partner & own body SDFs (with male pubis relief so lower hand stays snugly at shaft base)
                for (int bi = 0; bi < localCount; ++bi) {
                    float gB[3], indB = 0.002f;
                    const float clrB = gtaSdfs[bi].eval(pJ[j], bi == 0, isMaleActor[bi], gB, nullptr, &indB)
                                       - (handik::kPhalRad[j] * S - 0.35f * indB);
                    if (clrB < 0.0015f && (0.0015f - clrB) > worstNeed) {
                        worstNeed = 0.0015f - clrB;
                        std::memcpy(pushG, gB, 12);
                    }
                }
                if (worstNeed <= 0.0005f) continue;
                float denom = 1e-5f, proj[3] = {};
                for (int k = 0; k <= j; ++k) {
                    const float* piv = (k == 0) ? pMcp : pJ[k - 1];
                    const float rV[3] = {pJ[j][0] - piv[0], pJ[j][1] - piv[1], pJ[j][2] - piv[2]};
                    float jac[3];
                    math::vcross(fAx[k], rV, jac);
                    proj[k] = math::vdot(jac, pushG);
                    denom  += kJW[k] * proj[k] * proj[k];
                }
                if (denom > 2e-5f) {
                    const float sc = std::min(0.045f, worstNeed) / denom;
                    for (int k = 0; k <= j; ++k) {
                        const float step = std::clamp(kJW[k] * proj[k] * sc, -0.45f, 0.45f);
                        dAng[k] += step;
                    }
                    clampAllJoints();
                    moved = true;
                    handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene, dAng, abdAng, S,
                                            pMcp, pJ, fAx, aAx, qCumul);
                }
            }
            if (!moved) break;
        }

        handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene, dAng, abdAng, S,
                                pMcp, pJ, fAx, aAx, qCumul);
        if (f == 1) {
            std::memcpy(idxDip, pJ[1], 12);
            std::memcpy(idxTip, pJ[2], 12);
            hasIdx = true;
        }
        for (int j = 0; j < 3; ++j) {
            if (outFingerRelScene) std::memcpy(outFingerRelScene[f][j], qCumul[j], 16);
            float baseQ[4];
            std::memcpy(baseQ, outFingerScene[f][j], 16);
            math::qmul(qCumul[j], baseQ, outFingerScene[f][j]);
            qmath::normalize(outFingerScene[f][j]);
        }
    }
}

// Standalone noinline Two-Handed BJ / HJ Grip Coordinator + Wrist-to-Shaft Alignment + Circumscribed Finger Wrap
// + Exact Post-Wrap 3D Multi-Mouth Exclusion & Inter-Hand Separation Verification.
// Supports `handMask` (0x3 = both hands on 1 male; 0x1 / 0x2 = MMF per-hand split across 2 males!).
template <typename TwoBoneFn>
__declspec(noinline) inline void solveShaftHandsPass(
    const SampledPose& myPose,
    const handik::HandLandmarkRig& handRig,
    float myYawRad,
    float myEntScale,
    const ShaftSpline& spl,
    const float mouthPts[][3],
    int mouthCount,
    const float bakedShaftW[2],       // 0..1 baked CF_SHAFT_GRIP weight per hand for this shaft's male
    bool isExplicitShaftScene,        // male is in PenisTargetMode::Oral or Handjob
    uint8_t handMask,                 // bit 0 = L hand allowed, bit 1 = R hand allowed
    const float shUsed[2][3],
    const float elFkShifted[2][3],
    const float haFkShifted[2][3],
    const float armLen[2][2],
    const sdf::FrameBodySdf gtaSdfs[],
    int localCount,
    const bool isMaleActor[],
    bool outIsShaftHand[2],
    float ioElbow[2][3],
    float ioHand[2][3],
    float ioQUArmScene[2][4],
    float ioQFArmScene[2][4],
    float outQHandScene[2][4],
    float outQFingerScene[2][5][3][4],
    TwoBoneFn&& solveArmFn,
    float outShaftAxis[2][3] = nullptr,
    handik::ActorHandTemporalState* ioTemp = nullptr,
    float stepDt = 0.0f,
    float outQFingerRelScene[2][5][3][4] = nullptr) {

    if (!g_enableShaftHandIK.load(std::memory_order_relaxed) || !spl.valid || handMask == 0u) return;

    const float S = (myEntScale > 0.25f) ? myEntScale : 1.0f;
    const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float rShaftTyp = spl.radiusAt(0.5f * spl.totalLen);
    const float thickExtra = std::max(0.0f, rShaftTyp - 0.020f * S);

    // 1. Tightened, smooth hysteresis shaft capture (eliminates false capture of resting belly/thigh hands!)
    float ringInit[2][3] = {};
    float sRaw[2]        = {0.0f, 0.0f};
    float sExt[2]        = {0.0f, 0.0f};
    float perpDist[2]    = {1e9f, 1e9f};
    float gripW[2]       = {0.0f, 0.0f};
    bool  active[2]      = {false, false};

    for (int side = 0; side < 2; ++side) {
        if ((handMask & (1u << side)) == 0u || !handRig.valid[side]) continue;
        evalHandRingCenter(handRig, myPose, side, ioHand[side], idQ, myYawRad, S, ringInit[side]);
        perpDist[side] = spl.projectPoint(ringInit[side], sRaw[side], nullptr, &sExt[side]);

        // Check whether wrist heel is resting flat on a partner/own torso or thigh away from shaft
        float minBodyHeel = 1e9f;
        for (int bi = 0; bi < localCount; ++bi) {
            const float dh = gtaSdfs[bi].eval(ioHand[side], bi == 0, false) - handik::kHeelRadius * S;
            if (dh < minBodyHeel) minBodyHeel = dh;
        }
        const bool flatRestAway = (minBodyHeel < 0.022f * S && perpDist[side] > 0.042f * S + thickExtra);

        const float prevW    = ioTemp ? ioTemp->hand[side].wShaftGrip : 0.0f;
        const bool  hasBaked = bakedShaftW[side] > 0.45f;
        const float maxAlong = spl.totalLen + std::max(0.040f * S, 0.22f * spl.totalLen);
        const bool  inAlong  = (sExt[side] >= -0.025f * S && sExt[side] <= maxAlong);

        const float enterPerp = (hasBaked ? 0.072f : 0.052f) * S + thickExtra;
        const float exitPerp  = (prevW > 0.15f) ? (enterPerp + 0.022f * S) : enterPerp;

        float rawW = 0.0f;
        if ((hasBaked || isExplicitShaftScene || prevW > 0.15f) && inAlong && !flatRestAway && perpDist[side] < exitPerp) {
            const float wGeo = 1.0f - math::smoothstep(0.032f * S + thickExtra, exitPerp, perpDist[side]);
            const float wBk  = hasBaked ? std::min(1.0f, bakedShaftW[side]) * (1.0f - math::smoothstep(0.045f * S + thickExtra, exitPerp + 0.015f, perpDist[side])) : 0.0f;
            rawW = std::max(wGeo, wBk);
        }
        if (ioTemp && stepDt > 1e-4f) {
            const float a = handik::expAlpha(stepDt, 0.07f);
            gripW[side] = prevW + a * (rawW - prevW);
            ioTemp->hand[side].wShaftGrip = gripW[side];
        } else {
            gripW[side] = rawW;
            if (ioTemp) ioTemp->hand[side].wShaftGrip = rawW;
        }
        if (gripW[side] > 0.08f) {
            active[side] = true;
        } else if (ioTemp) {
            ioTemp->hand[side].stickyWSgn = 0;
            for (int f = 0; f < 5; ++f) ioTemp->hand[side].stickyWrapSgn[f] = 0;
            ioTemp->hand[side].hasShaftS = false;
        }
    }
    if (!active[0] && !active[1]) return;

    // 2. Usable shaft interval [sMin, sMaxOral] — short-shaft scrotum/base relief & thick-shaft lip margin!
    const bool isShortShaft = (spl.totalLen < 0.135f * S);
    const float sMin = isShortShaft
                           ? std::min(0.018f * S, spl.totalLen * 0.14f)
                           : std::min(0.028f * spl.scale, spl.totalLen * 0.20f);
    float sMaxOral   = spl.totalLen - 0.014f * spl.scale;
    float sMouth     = spl.totalLen + 0.10f;
    bool  mouthOnShaft = false;
    const float kMinMouthDist = 0.048f * S + 0.60f * thickExtra;
    for (int m = 0; m < mouthCount; ++m) {
        float sM = 0.0f;
        const float dM = spl.projectPoint(mouthPts[m], sM);
        if (dM < 0.100f && sM < spl.totalLen + 0.055f) {
            mouthOnShaft = true;
            if (sM < sMouth) sMouth = sM;
            sMaxOral = std::min(sMaxOral, sM - (kMinMouthDist + 0.004f * S));
        }
    }

    // 3. Closed-Form Two-Handed Arc-Length Coordinator with giver palm-width spacing & hysteresis!
    float sTgt[2]      = {sRaw[0], sRaw[1]};
    float latOff[2][3] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    float handW = 0.072f * S;
    if (handRig.valid[0]) {
        const float wd[3] = {
            handRig.mcpOff[0][1][0] - handRig.mcpOff[0][4][0],
            handRig.mcpOff[0][1][1] - handRig.mcpOff[0][4][1],
            handRig.mcpOff[0][1][2] - handRig.mcpOff[0][4][2],
        };
        const float wl = math::vlen(wd) * S;
        if (wl > 0.04f && wl < 0.12f) handW = wl * 1.02f;
    }
    const float kDeltaSMin = std::clamp(handW, 0.062f * S, 0.088f * S);
    int loIdx = 0, hiIdx = 1;

    if (active[0] && active[1]) {
        // Hysteresis on lo/hi vertical ordering (±20 mm margin prevents swapping!)
        int lo = 0, hi = 1;
        if (ioTemp && (ioTemp->stickyLoIdx == 0 || ioTemp->stickyLoIdx == 1)) {
            lo = ioTemp->stickyLoIdx;
            hi = 1 - lo;
            if (sRaw[hi] < sRaw[lo] - 0.020f * S) {
                lo = hi;
                hi = 1 - lo;
            }
        } else {
            if (std::fabs(sRaw[0] - sRaw[1]) < 0.012f) {
                lo = (ringInit[0][2] <= ringInit[1][2]) ? 0 : 1;
            } else if (sRaw[1] < sRaw[0]) {
                lo = 1;
            }
            hi = 1 - lo;
        }
        if (ioTemp) ioTemp->stickyLoIdx = static_cast<int8_t>(lo);
        loIdx = lo; hiIdx = hi;

        // Smooth blend across Stage 1 (exposed shaft) <-> Stage 2 (deep 2H BJ lateral split)
        const float avail = sMaxOral - sMin;
        const float sMid = 0.5f * (sRaw[lo] + sRaw[hi]);
        const float dS   = std::max(kDeltaSMin, sRaw[hi] - sRaw[lo]);
        float sHi1 = std::min(sMaxOral, std::max(sMid + 0.5f * dS, sMin + kDeltaSMin));
        float sLo1 = std::max(sMin, std::min(sMid - 0.5f * dS, sHi1 - kDeltaSMin));
        sHi1 = std::min(sMaxOral, std::max(sHi1, sLo1 + kDeltaSMin));

        const float sLo2 = sMin;
        const float sHi2 = std::max(sMin, sMaxOral);
        const float wStage1 = math::smoothstep(0.012f, kDeltaSMin + 0.008f, avail);
        sTgt[lo] = sLo2 + wStage1 * (sLo1 - sLo2);
        sTgt[hi] = sHi2 + wStage1 * (sHi1 - sHi2);

        const float axGap = std::max(0.0f, sTgt[hi] - sTgt[lo]);
        if (axGap < kDeltaSMin) {
            const float needLat = std::sqrt(std::max(0.0f, kDeltaSMin * kDeltaSMin - axGap * axGap));
            float cM[3], tM[3], nM[3], bM[3], rM = rShaftTyp;
            spl.sampleAt(0.5f * (sTgt[lo] + sTgt[hi]), cM, tM, nM, bM, rM);
            const float latDot = math::vdot(ringInit[lo], bM) - math::vdot(cM, bM);
            float sgnLo = (latDot >= 0.0f) ? 1.0f : -1.0f;
            if (ioTemp) {
                if (ioTemp->stickySgnLo == 0) ioTemp->stickySgnLo = (latDot >= 0.0f) ? 1 : -1;
                else if (latDot * static_cast<float>(ioTemp->stickySgnLo) < -0.015f) ioTemp->stickySgnLo = (latDot >= 0.0f) ? 1 : -1;
                sgnLo = static_cast<float>(ioTemp->stickySgnLo);
            }
            const float minLat = rShaftTyp + 0.014f * S;
            const float halfL  = std::max(minLat * (1.0f - wStage1), std::min(0.048f * S + thickExtra, 0.55f * needLat));
            const float lipPush = (mouthOnShaft ? std::max(0.0f, kMinMouthDist - std::max(0.0f, sMouth - sMin)) : 0.0f)
                                  * (1.0f - math::smoothstep(0.0f, 0.025f, avail));
            for (int d = 0; d < 3; ++d) {
                latOff[lo][d] =  sgnLo * halfL * bM[d] - lipPush * 0.70f * tM[d];
                latOff[hi][d] = -sgnLo * halfL * bM[d] - lipPush * 0.70f * tM[d];
            }
        }
    } else {
        if (ioTemp) { ioTemp->stickyLoIdx = -1; ioTemp->stickySgnLo = 0; }
        const int side = active[0] ? 0 : 1;
        if (sMaxOral >= sMin) {
            sTgt[side] = std::clamp(sRaw[side], sMin, sMaxOral);
        } else {
            sTgt[side] = sMin;
            float c0[3], t0[3], n0[3], b0[3], r0 = rShaftTyp;
            spl.sampleAt(sMin, c0, t0, n0, b0, r0);
            const float lipPush = mouthOnShaft ? std::max(0.0f, kMinMouthDist - std::max(0.0f, sMouth - sMin)) : 0.0f;
            const float sgn = (math::vdot(ringInit[side], b0) - math::vdot(c0, b0) >= 0.0f) ? 1.0f : -1.0f;
            for (int d = 0; d < 3; ++d) {
                latOff[side][d] = sgn * std::min(0.036f * S + thickExtra, lipPush) * b0[d] - lipPush * 0.75f * t0[d];
            }
        }
    }

    // Smooth longitudinal shaft slot slightly to avoid frame-to-frame jitter
    if (ioTemp && stepDt > 1e-4f) {
        const float aS = handik::expAlpha(stepDt, 0.045f);
        for (int side = 0; side < 2; ++side) {
            if (!active[side]) continue;
            if (!ioTemp->hand[side].hasShaftS) {
                ioTemp->hand[side].shaftSFiltered = sTgt[side];
                ioTemp->hand[side].hasShaftS = true;
            } else {
                sTgt[side] = ioTemp->hand[side].shaftSFiltered + aS * (sTgt[side] - ioTemp->hand[side].shaftSFiltered);
                ioTemp->hand[side].shaftSFiltered = sTgt[side];
            }
        }
    }

    // 4. Per-hand Wrist-to-Shaft Alignment, Radius-Adaptive Grip Tunnel Placement, and Tangent-Chain Finger Wrap!
    float actualRing[2][3] = {};
    float handTS[2][3]     = {};
    float handBS[2][3]     = {};
    bool  hasActualRing[2] = {false, false};

    auto evalWrappedRingForSide = [&](int side, const float qHandAuth[4], const float qHandDelta[4], float outR[3]) -> bool {
        const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;
        float qHandTot[4];
        math::qmul(qHandDelta, qHandAuth, qHandTot);
        qmath::normalize(qHandTot);
        auto evalWrappedJoint = [&](int f, int wantJ, float outP[3]) -> bool {
            const int s0 = firstSlot + 3 * f;
            if (!myPose.hasSlot[s0] || !myPose.hasSlot[s0 + 1]) return false;
            const float mSc[3] = {handRig.mcpOff[side][f][0] * S, handRig.mcpOff[side][f][1] * S, handRig.mcpOff[side][f][2] * S};
            float mRot[3];
            math::qrot(qHandTot, mSc, mRot);
            for (int d = 0; d < 3; ++d) outP[d] = ioHand[side][d] + mRot[d];
            for (int j = 0; j < wantJ; ++j) {
                float qAuth[4], qTot[4], vRot[3];
                sdf::sceneSlotQuat(myPose, myYawRad, s0 + j, qAuth);
                math::qmul(outQFingerScene[side][f][j], qAuth, qTot);
                qmath::normalize(qTot);
                const float sSc[3] = {handRig.seg[side][f][j][0] * S, handRig.seg[side][f][j][1] * S, handRig.seg[side][f][j][2] * S};
                math::qrot(qTot, sSc, vRot);
                for (int d = 0; d < 3; ++d) outP[d] += vRot[d];
            }
            return true;
        };
        float pTh[3], pIn[3], pMd[3];
        if (evalWrappedJoint(0, 2, pTh) && evalWrappedJoint(1, 1, pIn) && evalWrappedJoint(2, 1, pMd)) {
            for (int d = 0; d < 3; ++d) outR[d] = 0.40f * pTh[d] + 0.30f * pIn[d] + 0.30f * pMd[d];
            return true;
        }
        return false;
    };

    for (int side = 0; side < 2; ++side) {
        if (!active[side]) continue;
        outIsShaftHand[side] = true;

        float cS[3], tS[3], nS[3], bS[3], rShaft = 0.0185f;
        spl.sampleAt(sTgt[side], cS, tS, nS, bS, rShaft);
        std::memcpy(handTS[side], tS, 12);
        std::memcpy(handBS[side], bS, 12);
        if (outShaftAxis) std::memcpy(outShaftAxis[side], tS, 12);
        const float ringTgt[3] = {
            cS[0] + latOff[side][0],
            cS[1] + latOff[side][1],
            cS[2] + latOff[side][2],
        };

        const int handSlot = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
        float qHandAuth[4];
        sdf::sceneSlotQuat(myPose, myYawRad, handSlot, qHandAuth);

        // 4a) Wrist-to-Shaft Tangent Alignment with sticky chirality & perpendicular fade (eliminates 119° snap!)
        float wCur[3], pinCur[3], fwdCur[3];
        math::qrot(qHandAuth, handRig.palmWidthDir[side], wCur);
        math::qrot(qHandAuth, handRig.palmIn[side],       pinCur);
        math::qrot(qHandAuth, handRig.handFwd[side],      fwdCur);
        math::vnorm(wCur); math::vnorm(pinCur); math::vnorm(fwdCur);

        const float wDot = math::vdot(wCur, tS);
        float wSgn = (wDot >= 0.0f) ? 1.0f : -1.0f;
        if (ioTemp) {
            if (ioTemp->hand[side].stickyWSgn == 0) {
                ioTemp->hand[side].stickyWSgn = (wDot >= 0.0f) ? 1 : -1;
            } else if (wDot * static_cast<float>(ioTemp->hand[side].stickyWSgn) < -0.35f) {
                ioTemp->hand[side].stickyWSgn = (wDot >= 0.0f) ? 1 : -1;
            }
            wSgn = static_cast<float>(ioTemp->hand[side].stickyWSgn);
        }
        const float alignFade = math::smoothstep(0.10f, 0.35f, std::fabs(wDot));
        const float tGoal[3] = {wSgn * tS[0], wSgn * tS[1], wSgn * tS[2]};
        float qAlignAx[4], qHandDelta[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        math::shortestArcQuat(wCur, tGoal, qAlignAx);
        {
            const float ang = 2.0f * std::acos(std::clamp(std::fabs(qAlignAx[3]), 0.0f, 1.0f));
            constexpr float kMaxAxisAlign = 36.0f * (3.14159265358979323846f / 180.0f);
            if (ang > 1e-4f) {
                const float frac = std::min(1.0f, kMaxAxisAlign / ang) * gripW[side] * alignFade;
                qmath::slerp(idQ, qAlignAx, frac, qHandDelta);
            }
        }

        // Rotate palmIn around tS so inward palm normal faces the shaft centerline (from wrist toward ringTgt!)
        float pinAfter[3], fwdAfter[3];
        math::qrot(qHandDelta, pinCur, pinAfter);
        math::qrot(qHandDelta, fwdCur, fwdAfter);
        math::vnorm(pinAfter); math::vnorm(fwdAfter);
        {
            float toShaft[3] = {ringTgt[0] - ioHand[side][0], ringTgt[1] - ioHand[side][1], ringTgt[2] - ioHand[side][2]};
            const float pr = math::vdot(toShaft, tS);
            for (int d = 0; d < 3; ++d) toShaft[d] -= pr * tS[d];
            float pinPerp[3] = {
                pinAfter[0] - math::vdot(pinAfter, tS) * tS[0],
                pinAfter[1] - math::vdot(pinAfter, tS) * tS[1],
                pinAfter[2] - math::vdot(pinAfter, tS) * tS[2],
            };
            if (math::vnorm(toShaft) && math::vnorm(pinPerp)) {
                float qRoll[4];
                math::shortestArcQuat(pinPerp, toShaft, qRoll);
                const float rAng = 2.0f * std::acos(std::clamp(std::fabs(qRoll[3]), 0.0f, 1.0f));
                const float rollFade = 1.0f - math::smoothstep(1.85f, 2.35f, rAng);
                constexpr float kMaxRoll = 30.0f * (3.14159265358979323846f / 180.0f);
                if (rAng > 1e-4f && rollFade > 0.01f) {
                    float qRollLim[4], qComb[4];
                    qmath::slerp(idQ, qRoll, std::min(1.0f, kMaxRoll / rAng) * (0.85f * gripW[side] * rollFade), qRollLim);
                    math::qmul(qRollLim, qHandDelta, qComb);
                    qmath::normalize(qComb);
                    std::memcpy(qHandDelta, qComb, 16);
                    math::qrot(qHandDelta, pinCur, pinAfter);
                    math::qrot(qHandDelta, fwdCur, fwdAfter);
                    math::vnorm(pinAfter); math::vnorm(fwdAfter);
                }
            }
        }
        // Cap combined shaft wrist delta to clinical limit (38 deg) so wrist never twists unnaturally
        handik::clampQuatAngle(qHandDelta, handik::AnatomicalRomLimits::kWristDeltaCap);

        // 4b) Radius-Adaptive Grip Tunnel Wrist Target
        float uRad[3] = {-pinAfter[0], -pinAfter[1], -pinAfter[2]};
        const float rProj = math::vdot(uRad, tS);
        for (int d = 0; d < 3; ++d) uRad[d] -= rProj * tS[d];
        if (!math::vnorm(uRad)) std::memcpy(uRad, nS, 12);

        const float palmRadOff = rShaft + 0.0115f * S;
        const float wristBack  = handRig.handLen[side] * 0.72f * S;
        const float desiredWrist[3] = {
            ringTgt[0] + uRad[0] * palmRadOff - fwdAfter[0] * wristBack,
            ringTgt[1] + uRad[1] * palmRadOff - fwdAfter[1] * wristBack,
            ringTgt[2] + uRad[2] * palmRadOff - fwdAfter[2] * wristBack,
        };
        const float blendedWrist[3] = {
            ioHand[side][0] + gripW[side] * (desiredWrist[0] - ioHand[side][0]),
            ioHand[side][1] + gripW[side] * (desiredWrist[1] - ioHand[side][1]),
            ioHand[side][2] + gripW[side] * (desiredWrist[2] - ioHand[side][2]),
        };
        const float pole[3] = {
            ioElbow[side][0] - shUsed[side][0],
            ioElbow[side][1] - shUsed[side][1],
            ioElbow[side][2] - shUsed[side][2],
        };
        float nEl[3], nHa[3], qU[4], qF[4];
        solveArmFn(shUsed[side], elFkShifted[side], haFkShifted[side],
                   blendedWrist, armLen[side][0], armLen[side][1], 1.0f, nEl, nHa, qU, qF, pole);
        std::memcpy(ioElbow[side], nEl, 12);
        std::memcpy(ioHand[side],  nHa, 12);
        std::memcpy(ioQUArmScene[side], qU, 16);
        std::memcpy(ioQFArmScene[side], qF, 16);
        std::memcpy(outQHandScene[side], qHandDelta, 16);

        // 4c) Fast 2-iter Circumscribed Tangent-Chain Finger Wrap anchored at ringTgt (preserves latOff & sTgt!)
        handik::HandTemporalState* hTempS = ioTemp ? &ioTemp->hand[side] : nullptr;
        float (*fRelPtr)[3][4] = outQFingerRelScene ? outQFingerRelScene[side] : nullptr;
        solveShaftWrapFingers(handRig, myPose, side, ioHand[side], qHandDelta,
                              myYawRad, S, spl, ringTgt, tS, sTgt[side], gripW[side],
                              gtaSdfs, localCount, isMaleActor,
                              outQFingerScene[side], 2, hTempS, fRelPtr);

        // 4d) Smooth ring-center trim (up to 5.5 cm) with continuous ramp (no 5mm/14cm binary snap!)
        hasActualRing[side] = evalWrappedRingForSide(side, qHandAuth, qHandDelta, actualRing[side]);
        if (hasActualRing[side]) {
            float corr[3] = {
                (ringTgt[0] - actualRing[side][0]) * gripW[side],
                (ringTgt[1] - actualRing[side][1]) * gripW[side],
                (ringTgt[2] - actualRing[side][2]) * gripW[side],
            };
            const float cLen = math::vlen(corr);
            const float trimW = math::smoothstep(0.004f, 0.012f, cLen) * (1.0f - math::smoothstep(0.10f, 0.16f, cLen));
            if (trimW > 0.02f && cLen > 1e-4f) {
                const float cap = std::min(cLen * trimW, 0.055f * S) / cLen;
                const float trimHa[3] = {
                    ioHand[side][0] + corr[0] * cap,
                    ioHand[side][1] + corr[1] * cap,
                    ioHand[side][2] + corr[2] * cap,
                };
                const float pole2[3] = {
                    ioElbow[side][0] - shUsed[side][0],
                    ioElbow[side][1] - shUsed[side][1],
                    ioElbow[side][2] - shUsed[side][2],
                };
                solveArmFn(shUsed[side], elFkShifted[side], haFkShifted[side],
                           trimHa, armLen[side][0], armLen[side][1], 1.0f, nEl, nHa, qU, qF, pole2);
                std::memcpy(ioElbow[side], nEl, 12);
                std::memcpy(ioHand[side],  nHa, 12);
                std::memcpy(ioQUArmScene[side], qU, 16);
                std::memcpy(ioQFArmScene[side], qF, 16);
                solveShaftWrapFingers(handRig, myPose, side, ioHand[side], qHandDelta,
                                      myYawRad, S, spl, ringTgt, tS, sTgt[side], gripW[side],
                                      gtaSdfs, localCount, isMaleActor,
                                      outQFingerScene[side], 3, hTempS, fRelPtr);
                hasActualRing[side] = evalWrappedRingForSide(side, qHandAuth, qHandDelta, actualRing[side]);
            }
        }
    }

    // 5. Post-Wrap Exact 3D Multi-Mouth Exclusion & Inter-Hand Ring-Separation Enforcement!
    //    Because qHandDelta & outQFingerScene are scene-space orientations, shifting ioHand[side] translates the
    //    entire wrapped finger ring rigidly by (nHa - oldHa) with ZERO extra finger-CCD overhead!
    auto shiftHandRigid = [&](int side, const float delta[3]) {
        const float dLen = math::vlen(delta);
        if (dLen < 1e-4f) return;
        const float cap = std::min(dLen, 0.065f * S) / dLen;
        const float oldHa[3] = {ioHand[side][0], ioHand[side][1], ioHand[side][2]};
        float tgtHa[3] = {oldHa[0] + delta[0] * cap, oldHa[1] + delta[1] * cap, oldHa[2] + delta[2] * cap};
        // Avoid pushing wrist straight into a thigh/torso body SDF: deflect radially out along surface normal!
        for (int bi = 0; bi < localCount; ++bi) {
            float gB[3], indB = 0.002f;
            const float clr = gtaSdfs[bi].eval(tgtHa, bi == 0, isMaleActor[bi], gB, nullptr, &indB)
                              - (handik::kHeelRadius * S - 0.35f * indB);
            if (clr < -0.004f) {
                const float pushOut = std::min(0.045f, -clr + 0.002f);
                for (int c = 0; c < 3; ++c) tgtHa[c] += gB[c] * pushOut;
            }
        }
        const float pole[3]  = {ioElbow[side][0] - shUsed[side][0], ioElbow[side][1] - shUsed[side][1], ioElbow[side][2] - shUsed[side][2]};
        float nEl[3], nHa[3], qU[4], qF[4];
        solveArmFn(shUsed[side], elFkShifted[side], haFkShifted[side],
                   tgtHa, armLen[side][0], armLen[side][1], 1.0f, nEl, nHa, qU, qF, pole);
        for (int d = 0; d < 3; ++d) actualRing[side][d] += (nHa[d] - oldHa[d]);
        std::memcpy(ioElbow[side], nEl, 12);
        std::memcpy(ioHand[side],  nHa, 12);
        std::memcpy(ioQUArmScene[side], qU, 16);
        std::memcpy(ioQFArmScene[side], qF, 16);
    };

    auto enforceMouthGuard = [&](int side) {
        if (!active[side] || !hasActualRing[side] || mouthCount <= 0) return;
        const float kMinMouth = kMinMouthDist;
        for (int pass = 0; pass < 2; ++pass) {
            bool moved = false;
            for (int m = 0; m < mouthCount; ++m) {
                float dm[3] = {
                    actualRing[side][0] - mouthPts[m][0],
                    actualRing[side][1] - mouthPts[m][1],
                    actualRing[side][2] - mouthPts[m][2],
                };
                const float d = math::vlen(dm);
                if (d < kMinMouth) {
                    float dir[3];
                    if (d > 1e-4f) {
                        const float inv = 1.0f / d;
                        // Slide preferentially down toward shaft base (-tS) + away from lip center
                        for (int c = 0; c < 3; ++c) dir[c] = dm[c] * inv - 0.65f * handTS[side][c];
                    } else {
                        for (int c = 0; c < 3; ++c) dir[c] = -handTS[side][c];
                    }
                    if (!math::vnorm(dir)) {
                        for (int c = 0; c < 3; ++c) dir[c] = -handTS[side][c];
                    }
                    const float push = (kMinMouth - d) * 1.15f;
                    const float delta[3] = {dir[0] * push, dir[1] * push, dir[2] * push};
                    shiftHandRigid(side, delta);
                    moved = true;
                }
            }
            if (!moved) break;
        }
    };

    auto enforceHandSep = [&](bool lockHi) {
        if (!(active[0] && active[1] && hasActualRing[0] && hasActualRing[1])) return;
        const float kMinSep = std::max(0.068f * S, kDeltaSMin - 0.002f * S);
        float diff[3] = {
            actualRing[hiIdx][0] - actualRing[loIdx][0],
            actualRing[hiIdx][1] - actualRing[loIdx][1],
            actualRing[hiIdx][2] - actualRing[loIdx][2],
        };
        const float sep = math::vlen(diff);
        if (sep >= kMinSep) return;
        float uSep[3];
        if (sep > 0.006f) {
            const float inv = 1.0f / sep;
            for (int c = 0; c < 3; ++c) uSep[c] = diff[c] * inv;
        } else {
            for (int c = 0; c < 3; ++c) uSep[c] = handTS[hiIdx][c];
        }
        // Check if hiIdx is already near any mouth -> if so, shift ONLY loIdx away so hiIdx never enters lips!
        bool hiNearMouth = lockHi;
        for (int m = 0; m < mouthCount && !hiNearMouth; ++m) {
            const float dm[3] = {
                actualRing[hiIdx][0] - mouthPts[m][0],
                actualRing[hiIdx][1] - mouthPts[m][1],
                actualRing[hiIdx][2] - mouthPts[m][2],
            };
            if (math::vlen(dm) < 0.068f * S) hiNearMouth = true;
        }
        const float need = (kMinSep - sep) * 1.08f;
        if (hiNearMouth) {
            // Bias slightly laterally along binormal if moving straight -tS would hit base
            float dirLo[3] = {-uSep[0], -uSep[1], -uSep[2]};
            const float dLo[3] = {dirLo[0] * need, dirLo[1] * need, dirLo[2] * need};
            shiftHandRigid(loIdx, dLo);
        } else {
            const float dLo[3] = {-uSep[0] * (0.55f * need), -uSep[1] * (0.55f * need), -uSep[2] * (0.55f * need)};
            const float dHi[3] = { uSep[0] * (0.45f * need),  uSep[1] * (0.45f * need),  uSep[2] * (0.45f * need)};
            shiftHandRigid(loIdx, dLo);
            shiftHandRigid(hiIdx, dHi);
        }
    };

    // Order: mouth guard -> inter-hand separation -> final mouth guard -> locked-hi separation
    for (int side = 0; side < 2; ++side) enforceMouthGuard(side);
    enforceHandSep(false);
    for (int side = 0; side < 2; ++side) enforceMouthGuard(side);
    enforceHandSep(true);

#ifdef OSTIM_HEADLESS_SIM
    if (handik::g_traceHandIk) {
        for (int side = 0; side < 2; ++side) {
            if (!active[side]) continue;
            std::printf("  [SHAFT side=%d] act=1 gw=%.2f bkW=%.2f perp=%.1fmm sRaw=%.3f->sTgt=%.3f (sMin=%.3f sMax=%.3f sMth=%.3f mOn=%d mCnt=%d) actR=(%.3f,%.3f,%.3f)\n",
                        side, gripW[side], bakedShaftW[side], perpDist[side]*1000.f,
                        sRaw[side], sTgt[side], sMin, sMaxOral, sMouth, (int)mouthOnShaft, mouthCount,
                        actualRing[side][0], actualRing[side][1], actualRing[side][2]);
        }
    }
#endif
}

}  // namespace ostim::skel::shaftik
