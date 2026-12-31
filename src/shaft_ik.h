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
#include "penis_grip_physics.h"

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

    // Anatomical shaft radius profile r(s) calibrated to live GTA VI erect male geometry (incl. corona & wide glans dome!)
    float radiusAt(float sQuery) const {
        if (totalLen < 1e-4f) return 0.0232f * scale * girthRadScale;
        const float u = std::clamp(sQuery / totalLen, 0.0f, 1.0f);
        float rBase = 0.0232f;
        if (u < 0.20f) {
            const float t = u / 0.20f;
            rBase = 0.0242f * (1.0f - t) + 0.0232f * t;
        } else if (u < 0.68f) {
            rBase = 0.0232f;
        } else if (u < 0.88f) {
            const float t = (u - 0.68f) / 0.20f;
            const float sm = t * t * (3.0f - 2.0f * t);
            rBase = 0.0232f + 0.0030f * sm;  // corona & wide glans shoulder (~26.2 mm)
        } else {
            const float t = (u - 0.88f) / 0.12f;
            const float sm = t * t * (3.0f - 2.0f * t);
            rBase = 0.0262f * (1.0f - sm) + 0.0195f * sm;  // rounded glans tip dome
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
                                     ShaftSpline& out,
                                     const float baseShiftPar[3] = nullptr) {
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

    // Apply exact live MH_C_PenisBase pubic-root soft-tissue translation play in BM_pelvisFront local space!
    // (ppaOut.baseShiftPar already carries erectFactor scaling from ppa_engine.h — never double-scale!)
    if (baseShiftPar &&
        (std::fabs(baseShiftPar[0]) > 1e-6f || std::fabs(baseShiftPar[1]) > 1e-6f || std::fabs(baseShiftPar[2]) > 1e-6f)) {
        const float shiftSc[3] = {
            baseShiftPar[0] * S,
            baseShiftPar[1] * S,
            baseShiftPar[2] * S,
        };
        float shiftScene[3];
        math::qrot(qCur, shiftSc, shiftScene);
        for (int d = 0; d < 3; ++d) out.pts[0][d] += shiftScene[d];
    }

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

// Convert ShaftSpline into lightweight handik::ShaftCollider for universal hand/finger anti-clipping.
inline void toShaftCollider(const ShaftSpline& spl, handik::ShaftCollider& out) {
    out = handik::ShaftCollider{};
    if (!spl.valid) return;
    out.valid = true;
    for (int k = 0; k < ShaftSpline::kPts; ++k) {
        std::memcpy(out.pts[k], spl.pts[k], 12);
        out.rad[k] = spl.radiusAt(spl.s[k]);
    }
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

// Symmetric 1-DOF Cylindrical-Grasp Synergy Finger Aperture Widening (V7.3 — ZERO Claw Straightening!).
// When the elastic penis is already centered inside the giver's authored fist cavity, fingers ONLY open
// symmetrically along human power-grip PC1 (MCP: 42%, PIP: 36%, DIP: 22%) just enough to accommodate
// GTA VI's live shaft/glans radius, with hard curl-preservation floors and 4-finger group coherence!
inline void solveSymmetricApertureWrap(const handik::HandLandmarkRig& rig,
                                       const SampledPose& pose,
                                       int side,
                                       const float wrist[3],
                                       const float qHandDelta[4],
                                       float yawRad,
                                       float S,
                                       const ShaftSpline& spl,
                                       float gripW,
                                       const sdf::FrameBodySdf gtaSdfs[],
                                       int localCount,
                                       const bool isMaleActor[],
                                       float outFingerScene[5][3][4],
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

    constexpr float kD2R = 3.14159265358979323846f / 180.0f;
    const int handSlot  = (side == 0) ? SLOT_L_HAND   : SLOT_R_HAND;
    const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;
    float qHandAuth[4], qHandTot[4];
    sdf::sceneSlotQuat(pose, yawRad, handSlot, qHandAuth);
    math::qmul(qHandDelta, qHandAuth, qHandTot);
    qmath::normalize(qHandTot);

    // Precompute authored slot quats & relative flexion angles for all 5 fingers
    bool  hasF[5] = {};
    float qSlotScene[5][3][4];
    float authFlex[5][3] = {};
    for (int f = 0; f < 5; ++f) {
        const int s0 = firstSlot + 3 * f;
        if (!pose.hasSlot[s0] || !pose.hasSlot[s0 + 1] || !pose.hasSlot[s0 + 2]) continue;
        hasF[f] = true;
        for (int j = 0; j < 3; ++j) {
            float qAuth[4], qParAuth[4];
            sdf::sceneSlotQuat(pose, yawRad, s0 + j, qAuth);
            if (j == 0) std::memcpy(qParAuth, qHandAuth, 16);
            else        sdf::sceneSlotQuat(pose, yawRad, s0 + j - 1, qParAuth);
            float qParInv[4], qRelAuth[4];
            math::qconj(qParAuth, qParInv);
            math::qmul(qParInv, qAuth, qRelAuth);
            authFlex[f][j] = handik::extractSignedAngleAboutAxis(qRelAuth, rig.flexAxis[side][f][j]);
            math::qmul(qHandDelta, qAuth, qSlotScene[f][j]);
            qmath::normalize(qSlotScene[f][j]);
        }
    }

    // Determine thumb CMC abduction outward sign geometrically (side & rig invariant!)
    float thumbAbdSign = 1.0f;
    if (hasF[0]) {
        const float zD[3] = {0.0f, 0.0f, 0.0f};
        float pM[3], pJpos[3][3], pJneg[3][3], fA[3][3], aA[3], qC[3][4];
        handik::evalFingerChain(rig, side, 0, wrist, qHandTot, qSlotScene[0], zD, +0.12f, S, pM, pJpos, fA, aA, qC);
        handik::evalFingerChain(rig, side, 0, wrist, qHandTot, qSlotScene[0], zD, -0.12f, S, pM, pJneg, fA, aA, qC);
        float sP = 0.0f, sN = 0.0f;
        const float dPos = spl.projectPoint(pJpos[2], sP);
        const float dNeg = spl.projectPoint(pJneg[2], sN);
        thumbAbdSign = (dPos >= dNeg) ? 1.0f : -1.0f;
    }

    // Evaluate minimum clearance of all 3 phalanges against live ShaftSpline with conservative synergy aperture
    auto applySynergy = [&](int f, float delta, float outDA[3], float& outAbd) {
        if (f == 0) {
            const float raw[3] = {-0.34f * delta, -0.34f * delta, -0.24f * delta};
            const float minT[3] = {
                std::min(authFlex[0][0], -22.0f * kD2R),
                std::min(authFlex[0][1], 12.0f * kD2R),
                std::min(authFlex[0][2],  8.0f * kD2R),
            };
            for (int j = 0; j < 3; ++j) outDA[j] = std::clamp(raw[j], minT[j] - authFlex[0][j], 0.0f);
            outAbd = thumbAbdSign * std::clamp(0.24f * delta, 0.0f, 0.24f);
        } else {
            const float raw[3] = {-0.34f * delta, -0.30f * delta, -0.20f * delta};
            // Conservative curl-preservation floor: keeps MCP >= 24 deg, PIP >= 34 deg & DIP >= 18 deg
            const float minT[3] = {
                std::min(authFlex[f][0], 24.0f * kD2R),
                std::min(authFlex[f][1], 34.0f * kD2R),
                std::min(authFlex[f][2], 18.0f * kD2R),
            };
            for (int j = 0; j < 3; ++j) outDA[j] = std::clamp(raw[j], minT[j] - authFlex[f][j], 0.0f);
            outAbd = 0.0f;
        }
    };

    auto evalFingerSegClr = [&](int f, const float dAng[3], float abdAng, int jStart, int jEnd,
                                float* outTip = nullptr, float* outDip = nullptr) -> float {
        float pMcp[3], pJ[3][3], fAx[3][3], aAx[3], qCum[3][4];
        handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene[f], dAng, abdAng, S,
                                pMcp, pJ, fAx, aAx, qCum);
        if (outDip) std::memcpy(outDip, pJ[1], 12);
        if (outTip) std::memcpy(outTip, pJ[2], 12);
        float minClr = 1e9f;
        static constexpr float kTsProx[3]      = {0.55f, 0.78f, 1.00f};  // skip fixed MCP hinge proximity
        static constexpr float kTsThumbProx[3] = {0.35f, 0.65f, 1.00f};  // full thumb CMC clearance check
        static constexpr float kTsDist[3]      = {0.35f, 0.68f, 1.00f};
        for (int j = jStart; j <= jEnd; ++j) {
            const float* a = (j == 0) ? pMcp : pJ[j - 1];
            const float* b = pJ[j];
            const float* kTs = (j == 0) ? ((f == 0) ? kTsThumbProx : kTsProx) : kTsDist;
            // V8: Zero pad-compliance subtraction on thumb so distal thumb pad/nail never sinks through shaft!
            const float rPhal = (f == 0)
                ? (handik::kPhalRad[j] * S)
                : std::max(0.004f * S, handik::kPhalRad[j] * S - 0.0015f * S);  // 1.5mm pad compliance on II-V
            for (int ti = 0; ti < 3; ++ti) {
                const float t = kTs[ti];
                const float pt[3] = {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])};
                float sP = 0.0f;
                const float dS = spl.projectPoint(pt, sP);
                const float clr = dS - (spl.radiusAt(sP) + rPhal);
                if (clr < minClr) minClr = clr;
            }
        }
        return minClr;
    };
    auto evalFingerShaftClr = [&](int f, const float dAng[3], float abdAng, float* outTip = nullptr, float* outDip = nullptr) -> float {
        return evalFingerSegClr(f, dAng, abdAng, 0, 2, outTip, outDip);
    };

    // Step 1: Smooth C1 penetration-ramped conservative bisection per finger (zero binary pop!)
    float deltaStar[5] = {};
    float clr0Arr[5]   = {1e9f, 1e9f, 1e9f, 1e9f, 1e9f};
    bool  anyClip      = false;
    const float zeroDA[3] = {0.0f, 0.0f, 0.0f};
    for (int f = 0; f < 5; ++f) {
        if (!hasF[f]) continue;
        const float clr0 = evalFingerShaftClr(f, zeroDA, 0.0f);
        clr0Arr[f] = clr0;
        const float pen0 = std::max(0.0f, -clr0);
        const float wPen = (f == 0)
            ? math::smoothstep(0.0005f * S, 0.0055f * S, pen0)
            : math::smoothstep(0.0015f * S, 0.0085f * S, pen0);
        if (wPen <= 1e-3f) continue;
        anyClip = true;

        const float kMaxD = (f == 0) ? 0.90f : 0.72f;
        float lo = 0.0f, hi = kMaxD;
        float dHi[3], abdHi = 0.0f;
        applySynergy(f, hi, dHi, abdHi);
        if (evalFingerShaftClr(f, dHi, abdHi) >= 0.0f) {
            for (int bi = 0; bi < 7; ++bi) {
                const float mid = 0.5f * (lo + hi);
                float dM[3], abdM = 0.0f;
                applySynergy(f, mid, dM, abdM);
                if (evalFingerShaftClr(f, dM, abdM) >= 0.0f) hi = mid;
                else lo = mid;
            }
            deltaStar[f] = hi * wPen;
        } else {
            // V8: Never blindly apply kMaxD if opening further swings a distal tip deeper into the shaft!
            float bestD = 0.0f;
            float bestC = clr0;
            for (int si = 1; si <= 8; ++si) {
                const float candD = kMaxD * (static_cast<float>(si) / 8.0f);
                float dC[3], abdC = 0.0f;
                applySynergy(f, candD, dC, abdC);
                const float cC = evalFingerShaftClr(f, dC, abdC);
                if (cC > bestC) {
                    bestC = cC;
                    bestD = candD;
                }
            }
            deltaStar[f] = bestD * wPen;
        }
    }

    // Step 2: Strict cohesive 4-finger power-grip coupling across digits II-V (skip wide-open hovering fingers!)
    if (anyClip) {
        static constexpr float kFingW[5] = {0.0f, 0.20f, 0.35f, 0.30f, 0.15f};
        float coreSum = 0.0f, coreW = 0.0f;
        for (int f = 1; f <= 4; ++f) {
            if (!hasF[f]) continue;
            coreSum += kFingW[f] * deltaStar[f];
            coreW   += kFingW[f];
        }
        if (coreW > 1e-4f) {
            const float deltaCore = coreSum / coreW;
            for (int f = 1; f <= 4; ++f) {
                if (!hasF[f] || clr0Arr[f] >= 0.008f * S) continue;
                deltaStar[f] = deltaCore + std::clamp(deltaStar[f] - deltaCore, -0.08f, +0.08f);
            }
        }
    }

    // Step 3: Apply synergy + unified C1 Jacobian unilateral wrap-assist + conservative body-SDF guard
    static constexpr int kOrder[5] = {1, 2, 3, 4, 0};

    // Continuous multi-digit grip score across all 5 fingers (zero integer-count cliffs!)
    float closeFingerScore = 0.0f;
    for (int fi = 0; fi < 5; ++fi) {
        if (!hasF[fi]) continue;
        const float cFi = evalFingerShaftClr(fi, zeroDA, 0.0f);
        closeFingerScore += (deltaStar[fi] > 0.01f) ? 1.0f : (1.0f - math::smoothstep(0.010f * S, 0.028f * S, cFi));
    }
    const float wMultiDigit = math::smoothstep(1.2f, 2.2f, closeFingerScore);

    for (int oi = 0; oi < 5; ++oi) {
        const int f = kOrder[oi];
        if (!hasF[f]) continue;

        float dAng[3] = {0.0f, 0.0f, 0.0f};
        float abdAng  = 0.0f;
        applySynergy(f, deltaStar[f] * gripW, dAng, abdAng);

        // V7.8 Unified C1 Jacobian-guided unilateral distal wrap-assist (thumb & digits II-V):
        // When actively gripping with >= 2 digits engaged and a finger's distal tip hovers in (4.5mm, 72mm)
        // off the shaft, curl along +flexAxis (strictly unilateral, AAOS ROM bounded, segment-aware so
        // proximal phalanges already near the shaft stay put while distal joints wrap cleanly!).
        if (gripW > 0.40f && wMultiDigit > 0.02f) {
            auto evalTipShaft = [&](const float dTest[3], float abdTest,
                                    float& outTipClr, float outG[3], float& outSExt,
                                    float outMcp[3], float outPJ[3][3],
                                    float outFAx[3][3], float outAAx[3]) {
                float qC[3][4];
                handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene[f], dTest, abdTest, S,
                                        outMcp, outPJ, outFAx, outAAx, qC);
                float sP = 0.0f, cPt[3] = {};
                const float dS = spl.projectPoint(outPJ[2], sP, cPt, &outSExt);
                outG[0] = outPJ[2][0] - cPt[0];
                outG[1] = outPJ[2][1] - cPt[1];
                outG[2] = outPJ[2][2] - cPt[2];
                if (!math::vnorm(outG)) { outG[0] = 0.0f; outG[1] = 1.0f; outG[2] = 0.0f; }
                const float rPhalTip = std::max(0.004f * S, handik::kPhalRad[2] * S - 0.0015f * S);
                outTipClr = dS - (spl.radiusAt(sP) + rPhalTip);
            };

            float tipClr0 = 0.0f, g0[3] = {}, sExt0 = 0.0f;
            float pMcp0[3], pJ0[3][3], fAx0[3][3], aAx0[3];
            evalTipShaft(dAng, abdAng, tipClr0, g0, sExt0, pMcp0, pJ0, fAx0, aAx0);
            const float proxClr0 = evalFingerSegClr(f, dAng, abdAng, 0, 0);
            const float midClr0  = evalFingerSegClr(f, dAng, abdAng, 1, 1);
            const float distClr0 = evalFingerSegClr(f, dAng, abdAng, 1, 2);

            if (tipClr0 > 0.0045f * S && tipClr0 < 0.072f * S &&
                sExt0 >= 0.008f * S && sExt0 <= spl.totalLen + 0.045f * S) {
                // V8: Smooth state-independent soft-pad floors (+1.2mm positive floor for thumb so pad/nail
                // never dips into the shaft like a "droplet" in HJ+BJ scenes!).
                const float kSoftFloor = (f == 0) ? (+0.0012f * S) : (-0.0012f * S);
                const float proxFloor = std::min(kSoftFloor, proxClr0 - 0.0005f * S);
                const float distFloor = std::min(kSoftFloor, distClr0 - 0.0005f * S);
                const float wHug = math::smoothstep(0.0045f * S, 0.015f * S, tipClr0) *
                                   (1.0f - math::smoothstep(0.052f * S, 0.072f * S, tipClr0)) *
                                   math::smoothstep(0.006f * S, 0.024f * S, sExt0) *
                                   math::smoothstep(0.40f, 0.72f, gripW) * wMultiDigit;
                if (wHug > 1e-3f) {
                    const float romMax[3] = {
                        (f == 0 ? 55.0f : 85.0f) * kD2R,
                        (f == 0 ? 68.0f : 105.0f) * kD2R,
                        (f == 0 ? 82.0f : 75.0f) * kD2R,
                    };
                    const float capFlex[3] = {
                        (f == 0 ? 18.0f : 32.0f) * kD2R,
                        (f == 0 ? 38.0f : 48.0f) * kD2R,
                        (f == 0 ? 42.0f : 34.0f) * kD2R,
                    };
                    const float wProx = math::smoothstep(0.002f * S, 0.010f * S, proxClr0);
                    const float wMid  = math::smoothstep(0.001f * S, 0.007f * S, midClr0);
                    // Real thumb wrap is CMC-led opposition (j0), then MCP (j1) & IP (j2);
                    // proxFloor/distFloor already prevent clipping, so keep a floor weight on CMC
                    // instead of freezing j0 at 0 deg when mid-metacarpal merely grazes the shaft.
                    const float kJW[3] = {
                        (f == 0) ? (0.42f * (0.35f + 0.65f * wProx)) : (0.30f * wProx),
                        (f == 0) ? (0.42f * (0.35f + 0.65f * wMid))  : (0.48f * (0.25f + 0.75f * wMid)),
                        (f == 0) ? 0.40f : 0.42f,
                    };
                    const float kAbdMax = (f == 0) ? (14.0f * kD2R) : 0.0f;
                    // Gate thumb CMC adduction strictly on mid-phalanx clearance (wProx * wMid):
                    // when MCP knuckle already grazes the shaft, adduction drives p1 straight inside,
                    // whereas pure CMC+MCP+IP opposition wraps tip cleanly onto the shaft & lifts p1!
                    const float kAbdW   = (f == 0) ? (0.28f * wProx * wMid) : 0.0f;

                    float maxFlex[3];
                    for (int k = 0; k < 3; ++k) {
                        maxFlex[k] = std::max(0.0f, std::min(capFlex[k], romMax[k] - (authFlex[f][k] + dAng[k])));
                    }

                    float dWork[3]  = {dAng[0], dAng[1], dAng[2]};
                    float abdWork   = abdAng;
                    for (int it = 0; it < 7; ++it) {
                        float tipClr = 0.0f, g[3] = {}, sExt = 0.0f;
                        float pMcpW[3], pJW[3][3], fAxW[3][3], aAxW[3];
                        evalTipShaft(dWork, abdWork, tipClr, g, sExt, pMcpW, pJW, fAxW, aAxW);
                        if (tipClr <= 0.0022f * S) break;

                        float proj[3] = {0.0f, 0.0f, 0.0f};
                        float denom = 1e-5f;
                        float pSum = 0.0f;
                        for (int k = 0; k < 3; ++k) {
                            const float* piv = (k == 0) ? pMcpW : pJW[k - 1];
                            const float rV[3] = {pJW[2][0] - piv[0], pJW[2][1] - piv[1], pJW[2][2] - piv[2]};
                            float jac[3];
                            math::vcross(fAxW[k], rV, jac);
                            proj[k] = std::max(0.0f, -math::vdot(jac, g));
                            denom += kJW[k] * proj[k] * proj[k];
                            pSum += proj[k];
                        }
                        float aProj = 0.0f;
                        if (f == 0) {
                            const float rM[3] = {pJW[2][0] - pMcpW[0], pJW[2][1] - pMcpW[1], pJW[2][2] - pMcpW[2]};
                            float aJac[3];
                            math::vcross(aAxW, rM, aJac);
                            aProj = -math::vdot(aJac, g);
                            denom += kAbdW * aProj * aProj;
                        }
                        if (pSum + std::fabs(aProj) < 0.004f) break;

                        const float need = std::min(0.020f * S, tipClr - 0.0018f * S);
                        const float sc   = need / denom;
                        float stepJ[3];
                        for (int k = 0; k < 3; ++k) {
                            const float curAdd = dWork[k] - dAng[k];
                            const float nextAdd = std::clamp(curAdd + kJW[k] * proj[k] * sc, 0.0f, maxFlex[k]);
                            stepJ[k] = nextAdd - curAdd;
                        }
                        float stepAbd = 0.0f;
                        if (f == 0) {
                            const float curAbd = abdWork - abdAng;
                            const float nextAbd = std::clamp(curAbd + kAbdW * aProj * sc, -kAbdMax, +kAbdMax);
                            stepAbd = nextAbd - curAbd;
                        }

                        bool accepted = false;
                        static constexpr float kLsU[3] = {1.0f, 0.5f, 0.25f};
                        for (int li = 0; li < 3; ++li) {
                            const float u = kLsU[li];
                            const float candD[3] = {
                                dWork[0] + u * stepJ[0],
                                dWork[1] + u * stepJ[1],
                                dWork[2] + u * stepJ[2],
                            };
                            const float candAbd = abdWork + u * stepAbd;
                            if (evalFingerSegClr(f, candD, candAbd, 0, 0) < proxFloor) continue;
                            if (evalFingerSegClr(f, candD, candAbd, 1, 2) < distFloor) continue;
                            float nt = 0.0f, ng[3] = {}, ns = 0.0f, nM[3], nJ[3][3], nF[3][3], nA[3];
                            evalTipShaft(candD, candAbd, nt, ng, ns, nM, nJ, nF, nA);
                            if (nt < tipClr - 0.00005f * S) {
                                dWork[0] = candD[0]; dWork[1] = candD[1]; dWork[2] = candD[2];
                                abdWork  = candAbd;
                                accepted = true;
                                break;
                            }
                        }
                        if (!accepted) break;
                    }

                    const float dFinal[3] = {
                        dAng[0] + wHug * (dWork[0] - dAng[0]),
                        dAng[1] + wHug * (dWork[1] - dAng[1]),
                        dAng[2] + wHug * (dWork[2] - dAng[2]),
                    };
                    const float abdFinal = abdAng + wHug * (abdWork - abdAng);
                    if (evalFingerSegClr(f, dFinal, abdFinal, 0, 0) >= proxFloor &&
                        evalFingerSegClr(f, dFinal, abdFinal, 1, 2) >= distFloor) {
                        float fTip = 0.0f, fg[3] = {}, fs = 0.0f, fM[3], fJ[3][3], fF[3][3], fA[3];
                        evalTipShaft(dFinal, abdFinal, fTip, fg, fs, fM, fJ, fF, fA);
                        if (fTip < tipClr0) {
                            dAng[0] = dFinal[0]; dAng[1] = dFinal[1]; dAng[2] = dFinal[2];
                            abdAng  = abdFinal;
                        }
                    }
                }
            }
#ifdef OSTIM_HEADLESS_SIM
            if (handik::g_traceHandIk) {
                std::printf("  [WRAP s=%d f=%d] tip0=%.1fmm sExt=%.1f/%.1fmm wMD=%.2f prox=%.1f dist=%.1f dAng=(%.1f,%.1f,%.1f)deg dStar=%.2f\n",
                            side, f, tipClr0 * 1000.f, sExt0 * 1000.f, spl.totalLen * 1000.f,
                            wMultiDigit, proxClr0 * 1000.f, distClr0 * 1000.f,
                            dAng[0] * 57.2958f, dAng[1] * 57.2958f, dAng[2] * 57.2958f, deltaStar[f]);
            }
#endif
        }

        // Conservative unilateral body-SDF tip clearance (2 sweeps, total <= 9 deg per joint, curl-floor protected!)
        float dSdfAcc[3] = {0.0f, 0.0f, 0.0f};
        float pMcp[3], pJ[3][3], fAx[3][3], aAx[3], qCumul[3][4];
        for (int sw = 0; sw < 2; ++sw) {
            handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene[f], dAng, abdAng, S,
                                    pMcp, pJ, fAx, aAx, qCumul);
            bool moved = false;
            static constexpr float kJW[3] = {0.50f, 0.34f, 0.16f};
            for (int j = 0; j < 3; ++j) {
                float worstNeed = 0.0f;
                float pushG[3]  = {0.0f, 1.0f, 0.0f};
                for (int bi = 0; bi < localCount; ++bi) {
                    float gB[3], indB = 0.002f;
                    const float clrB = gtaSdfs[bi].eval(pJ[j], bi == 0, isMaleActor[bi], gB, nullptr, &indB)
                                       - (handik::kPhalRad[j] * S - 0.35f * indB);
                    if (clrB < 0.0010f && (0.0010f - clrB) > worstNeed) {
                        worstNeed = 0.0010f - clrB;
                        std::memcpy(pushG, gB, 12);
                    }
                }
                if (worstNeed <= 0.0010f) continue;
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
                    const float wSdf = math::smoothstep(0.0020f * S, 0.0100f * S, worstNeed);
                    const float sc = (std::min(0.030f, worstNeed) / denom) * wSdf;
                    for (int k = 0; k <= j; ++k) {
                        const float step = std::clamp(kJW[k] * proj[k] * sc, -0.08f, 0.0f);
                        if (step < 0.0f) {
                            const float nextAcc = std::clamp(dSdfAcc[k] + step, -0.08f, 0.0f);
                            dAng[k] += (nextAcc - dSdfAcc[k]);
                            dSdfAcc[k] = nextAcc;
                        }
                    }
                    // Preserve exact same conservative curl floor on all joints
                    if (f == 0) {
                        const float minT0[3] = {
                            std::min(authFlex[0][0], -4.0f * kD2R),
                            std::min(authFlex[0][1], 12.0f * kD2R),
                            std::min(authFlex[0][2],  8.0f * kD2R),
                        };
                        for (int k = 0; k < 3; ++k) dAng[k] = std::max(dAng[k], minT0[k] - authFlex[0][k]);
                    } else {
                        const float minTf[3] = {
                            std::min(authFlex[f][0], 24.0f * kD2R),
                            std::min(authFlex[f][1], 34.0f * kD2R),
                            std::min(authFlex[f][2], 18.0f * kD2R),
                        };
                        for (int k = 0; k < 3; ++k) dAng[k] = std::max(dAng[k], minTf[k] - authFlex[f][k]);
                    }
                    moved = true;
                }
            }
            if (!moved) break;
        }

        handik::evalFingerChain(rig, side, f, wrist, qHandTot, qSlotScene[f], dAng, abdAng, S,
                                pMcp, pJ, fAx, aAx, qCumul);
        for (int j = 0; j < 3; ++j) {
            if (outFingerRelScene) std::memcpy(outFingerRelScene[f][j], qCumul[j], 16);
            float baseQ[4];
            std::memcpy(baseQ, outFingerScene[f][j], 16);
            math::qmul(qCumul[j], baseQ, outFingerScene[f][j]);
            qmath::normalize(outFingerScene[f][j]);
        }
    }
}

// Minimal radial palm/thumb/MCP shaft-thickness relief strictly outward along -palmIn (0..28mm cap).
// Prevents palm/knuckles from clipping into a thick GTA VI glans or after body-SDF anti-clipping,
// without sliding axially along the shaft or yanking the wrist laterally!
inline bool applyRadialPalmShaftRelief(const handik::HandLandmarkRig& handRig,
                                       const SampledPose& myPose,
                                       int side,
                                       float myYawRad,
                                       float S,
                                       const ShaftSpline& spl,
                                       const float qHandDelta[4],
                                       float maxBudgetM,
                                       float ioWrist[3]) {
    if (!handRig.valid[side] || !spl.valid || maxBudgetM < 1e-4f) return false;
    const int handSlot = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
    float qHandAuth[4], qHandTot[4];
    sdf::sceneSlotQuat(myPose, myYawRad, handSlot, qHandAuth);
    math::qmul(qHandDelta, qHandAuth, qHandTot);
    qmath::normalize(qHandTot);

    float pinAfter[3], vP[3], vM[5][3];
    math::qrot(qHandTot, handRig.palmIn[side],     pinAfter);
    math::qrot(qHandTot, handRig.palmCenter[side], vP);
    for (int f = 0; f < 5; ++f) math::qrot(qHandTot, handRig.mcpOff[side][f], vM[f]);
    if (!math::vnorm(pinAfter)) { pinAfter[0] = 0.0f; pinAfter[1] = 1.0f; pinAfter[2] = 0.0f; }

    float sW = 0.0f, cW[3], tS[3], nS[3], bS[3], rS = 0.0208f;
    spl.projectPoint(ioWrist, sW);
    spl.sampleAt(sW, cW, tS, nS, bS, rS);

    float uOut[3] = {-pinAfter[0], -pinAfter[1], -pinAfter[2]};
    const float rProj = math::vdot(uOut, tS);
    for (int d = 0; d < 3; ++d) uOut[d] -= rProj * tS[d];
    if (!math::vnorm(uOut)) std::memcpy(uOut, nS, 12);

    float totalRelief = 0.0f;
    for (int iter = 0; iter < 4; ++iter) {
        // Check palm center (k=0) and digits II-V knuckles (k=1..4) with realistic compressed palmar pad thickness
        // (thumb CMC has its own 3-DOF extension/abduction in solveSymmetricApertureWrap — never shove the whole fist off-shaft for it!)
        float testPts[5][3];
        for (int d = 0; d < 3; ++d) testPts[0][d] = ioWrist[d] + vP[d] * S;
        for (int f = 1; f <= 4; ++f) {
            for (int d = 0; d < 3; ++d) testPts[f][d] = ioWrist[d] + vM[f][d] * S;
        }
        float maxNeed = 0.0f;
        float bestDir[3] = {uOut[0], uOut[1], uOut[2]};
        for (int k = 0; k < 5; ++k) {
            float sP = 0.0f, cp[3];
            const float dP = spl.projectPoint(testPts[k], sP, cp);
            const float padR  = (k == 0) ? (handik::kPalmRadius * S) : (handik::kMcpRadius * S);
            const float needR = spl.radiusAt(sP) + padR + 0.0020f * S;
            if (dP < needR && (needR - dP) > maxNeed) {
                maxNeed = needR - dP;
                if (dP > 1e-4f) {
                    const float inv = 1.0f / dP;
                    float rawDir[3] = {(testPts[k][0] - cp[0]) * inv, (testPts[k][1] - cp[1]) * inv, (testPts[k][2] - cp[2]) * inv};
                    if (math::vdot(rawDir, uOut) > 0.25f) {
                        bestDir[0] = 0.65f * uOut[0] + 0.35f * rawDir[0];
                        bestDir[1] = 0.65f * uOut[1] + 0.35f * rawDir[1];
                        bestDir[2] = 0.65f * uOut[2] + 0.35f * rawDir[2];
                        if (!math::vnorm(bestDir)) std::memcpy(bestDir, uOut, 12);
                    } else {
                        std::memcpy(bestDir, rawDir, 12);
                    }
                } else {
                    std::memcpy(bestDir, uOut, 12);
                }
            }
        }
        const float remBudget = std::max(0.0f, maxBudgetM - totalRelief);
        if (maxNeed <= 0.0005f || remBudget <= 0.0005f) break;
        const float step = std::min(maxNeed, remBudget);
        for (int d = 0; d < 3; ++d) ioWrist[d] += bestDir[d] * step;
        totalRelief += step;
    }
    return totalRelief > 0.0005f;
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
    float outQFingerRelScene[2][5][3][4] = nullptr,
    const bool maleGrippingHand[2] = nullptr) {

    if (!g_enableShaftHandIK.load(std::memory_order_relaxed) || !spl.valid || handMask == 0u) return;

    const float S = (myEntScale > 0.25f) ? myEntScale : 1.0f;
    const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float rShaftTyp = spl.radiusAt(0.5f * spl.totalLen);
    const float thickExtra = std::max(0.0f, rShaftTyp - 0.020f * S);

    // 1. Usable shaft interval [sMin, sMaxOral] — computed first so deep oral scenes never falsely magnetize hands!
    //    Use UNCLAMPED sExtM (not clamped sM) and tight 62mm radial gate so a hovering foreplay mouth
    //    (e.g. ww_anarcis_backyard_blowjob at 95-120mm) NEVER falsely triggers mouthOnShaft and yanks the fist off the glans!
    const bool isShortShaft = (spl.totalLen < 0.135f * S);
    const float sMin = isShortShaft
                           ? std::min(0.018f * S, spl.totalLen * 0.14f)
                           : std::min(0.028f * spl.scale, spl.totalLen * 0.20f);
    float sMaxOral   = spl.totalLen - 0.008f * spl.scale;
    float sMouth     = spl.totalLen + 0.10f;
    bool  mouthOnShaft = false;
    const float kMinMouthDist = 0.048f * S + 0.60f * thickExtra;
    for (int m = 0; m < mouthCount; ++m) {
        float sM = 0.0f, sExtM = 0.0f;
        const float dM = spl.projectPoint(mouthPts[m], sM, nullptr, &sExtM);
        if (dM < 0.062f * S + thickExtra && sExtM >= -0.020f * S && sExtM <= spl.totalLen + 0.028f * S) {
            mouthOnShaft = true;
            if (sM < sMouth) sMouth = sM;
            sMaxOral = std::min(sMaxOral, sM - (kMinMouthDist + 0.004f * S));
        }
    }
    const float exposedShaftLen = sMaxOral - sMin;

    // 2. Tightened, smooth hysteresis shaft capture (eliminates false capture of resting belly/thigh/deep-BJ hands!)
    float ringInit[2][3] = {};
    float sRaw[2]        = {0.0f, 0.0f};
    float sExt[2]        = {0.0f, 0.0f};
    float perpDist[2]    = {1e9f, 1e9f};
    float gripW[2]       = {0.0f, 0.0f};
    bool  active[2]      = {false, false};

    for (int side = 0; side < 2; ++side) {
        if ((handMask & (1u << side)) == 0u || !handRig.valid[side]) continue;
        penisgrip::HandGripDescriptor gDesc{};
        const bool hasDesc = penisgrip::evalAuthoredHandGrip(handRig, myPose, side, ioHand[side], myYawRad, S, gDesc);
        if (hasDesc) {
            std::memcpy(ringInit[side], gDesc.cavPos, 12);
        } else {
            evalHandRingCenter(handRig, myPose, side, ioHand[side], idQ, myYawRad, S, ringInit[side]);
        }
        perpDist[side] = spl.projectPoint(ringInit[side], sRaw[side], nullptr, &sExt[side]);

        // Check whether wrist heel is resting flat on a partner/own torso or thigh away from shaft
        float minBodyHeel = 1e9f;
        for (int bi = 0; bi < localCount; ++bi) {
            const float dh = gtaSdfs[bi].eval(ioHand[side], bi == 0, false) - handik::kHeelRadius * S;
            if (dh < minBodyHeel) minBodyHeel = dh;
        }
        const bool hasBaked    = bakedShaftW[side] > 0.45f;
        const bool hasMaleGrip = (maleGrippingHand != nullptr && maleGrippingHand[side]);
        const bool hasGripSig  = hasBaked || hasMaleGrip;
        const bool flatRestAway = !hasMaleGrip && (minBodyHeel < 0.022f * S && perpDist[side] > 0.042f * S + thickExtra);

        const float prevW    = ioTemp ? ioTemp->hand[side].wShaftGrip : 0.0f;
        const float maxAlong = spl.totalLen + (hasMaleGrip ? std::max(0.085f * S, 0.35f * spl.totalLen) : std::max(0.055f * S, 0.25f * spl.totalLen));
        const bool  inAlong  = (sExt[side] >= -0.025f * S && sExt[side] <= maxAlong);

        const float enterPerp = (hasGripSig ? 0.082f : 0.052f) * S + thickExtra;
        const float exitPerp  = (prevW > 0.15f) ? (enterPerp + 0.022f * S) : enterPerp;

        float rawW = 0.0f;
        if ((hasGripSig || isExplicitShaftScene || prevW > 0.15f) && inAlong && !flatRestAway && perpDist[side] < exitPerp) {
            const float wGeo = 1.0f - math::smoothstep(0.032f * S + thickExtra, exitPerp, perpDist[side]);
            const float wBk  = hasBaked ? std::min(1.0f, bakedShaftW[side]) * (1.0f - math::smoothstep(0.045f * S + thickExtra, exitPerp + 0.015f, perpDist[side])) : 0.0f;
            rawW = std::max(wGeo, wBk);
        }
        if (hasMaleGrip && inAlong && perpDist[side] < exitPerp + 0.035f * S) {
            const float wMg = 1.0f - math::smoothstep(0.065f * S + thickExtra, exitPerp + 0.035f * S, perpDist[side]);
            rawW = std::max(rawW, std::max(0.35f, wMg));
        }
        // V8: Do NOT falsely magnetize unbaked resting/open hands in deep oral scenes with no exposed shaft!
        if (!hasBaked) {
            const float wSpace = math::smoothstep(0.014f * S, 0.036f * S, exposedShaftLen);
            const float wFront = math::smoothstep(-0.005f * S, 0.018f * S, sExt[side]);
            const float wPost  = hasDesc ? math::smoothstep(0.18f, 0.42f, gDesc.postureGrip01) : 1.0f;
            rawW *= wSpace * wFront * wPost;
            if (!hasMaleGrip && mouthOnShaft && exposedShaftLen < 0.016f * S) {
                rawW = 0.0f;
            }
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
                latOff[side][d] = sgn * std::min(0.042f * S + thickExtra, lipPush) * b0[d];
            }
        }
    }

    // Smooth longitudinal shaft slot slightly to avoid frame-to-frame jitter (crisp tau=12ms for single-hand strokes)
    if (ioTemp && stepDt > 1e-4f) {
        for (int side = 0; side < 2; ++side) {
            if (!active[side]) continue;
            const bool coordClamped = (active[0] && active[1]) || mouthOnShaft || (std::fabs(sTgt[side] - sRaw[side]) > 0.002f * S);
            const float aS = handik::expAlpha(stepDt, coordClamped ? 0.045f : 0.012f);
            if (!ioTemp->hand[side].hasShaftS) {
                ioTemp->hand[side].shaftSFiltered = sTgt[side];
                ioTemp->hand[side].hasShaftS = true;
            } else {
                sTgt[side] = ioTemp->hand[side].shaftSFiltered + aS * (sTgt[side] - ioTemp->hand[side].shaftSFiltered);
                // Hard mouth-exclusion ceiling: temporal smoothing must NEVER lag a hand inside the lip zone!
                if (mouthOnShaft && sMaxOral >= sMin) {
                    sTgt[side] = std::min(sTgt[side], sMaxOral);
                }
                ioTemp->hand[side].shaftSFiltered = sTgt[side];
            }
        }
    }

    // 4. Author-Preserving Compliant Hand Adaptation (V7.3: 85% Penis / 15% Hand split!)
    //    The elastic 6-bone penis has ALREADY moved & bent into the giver's fist cavity.
    //    Here we preserve her authored wrist pose, apply ONLY tiny radial palm-thickness relief (0..7mm),
    //    minimal residual centering (when ROM/2H-split exceeded), gentle orientation trim (<=14 deg),
    //    and symmetric 1-DOF cylindrical-grasp finger aperture widening!
    float actualRing[2][3] = {};
    float handTS[2][3]     = {};
    float handBS[2][3]     = {};
    float handRingTgt[2][3]= {};
    float handQDelta[2][4] = {{0,0,0,1}, {0,0,0,1}};
    float handGripW[2]     = {0.0f, 0.0f};
    float handS[2]         = {0.0f, 0.0f};
    float shiftDist[2]     = {0.0f, 0.0f};
    bool  hasActualRing[2] = {false, false};

    for (int side = 0; side < 2; ++side) {
        if (!active[side]) continue;
        outIsShaftHand[side] = true;

        float cS[3], tS[3], nS[3], bS[3], rShaft = 0.0208f;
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

        // 4a) Gentle Residual Wrist Orientation Trim (<=14 deg axis / <=12 deg roll, faded to 0 below 10 deg error!)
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
        const float alignFade = math::smoothstep(0.15f, 0.42f, std::fabs(wDot));
        const float tGoal[3] = {wSgn * tS[0], wSgn * tS[1], wSgn * tS[2]};
        float qAlignAx[4], qHandDelta[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        math::shortestArcQuat(wCur, tGoal, qAlignAx);
        {
            constexpr float kD2R = 3.14159265358979323846f / 180.0f;
            const float ang = 2.0f * std::acos(std::clamp(std::fabs(qAlignAx[3]), 0.0f, 1.0f));
            const float deadFade = math::smoothstep(3.0f * kD2R, 10.0f * kD2R, ang);
            constexpr float kMaxAxisAlign = 12.0f * kD2R;
            if (ang > 1e-4f && deadFade > 0.01f) {
                const float frac = std::min(1.0f, kMaxAxisAlign / ang) * gripW[side] * alignFade * deadFade;
                qmath::slerp(idQ, qAlignAx, frac, qHandDelta);
            }
        }

        // Subtle roll trim only if palm faces noticeably away from centered shaft (<=12 deg)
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
                constexpr float kD2R = 3.14159265358979323846f / 180.0f;
                float qRoll[4];
                math::shortestArcQuat(pinPerp, toShaft, qRoll);
                const float rAng = 2.0f * std::acos(std::clamp(std::fabs(qRoll[3]), 0.0f, 1.0f));
                const float rollDead = math::smoothstep(12.0f * kD2R, 24.0f * kD2R, rAng);
                const float rollFade = (1.0f - math::smoothstep(1.85f, 2.35f, rAng)) * rollDead;
                constexpr float kMaxRoll = 8.0f * kD2R;
                if (rAng > 1e-4f && rollFade > 0.01f) {
                    float qRollLim[4], qComb[4];
                    qmath::slerp(idQ, qRoll, std::min(1.0f, kMaxRoll / rAng) * (0.75f * gripW[side] * rollFade), qRollLim);
                    math::qmul(qRollLim, qHandDelta, qComb);
                    qmath::normalize(qComb);
                    std::memcpy(qHandDelta, qComb, 16);
                    math::qrot(qHandDelta, pinCur, pinAfter);
                    math::qrot(qHandDelta, fwdCur, fwdAfter);
                    math::vnorm(pinAfter); math::vnorm(fwdAfter);
                }
            }
        }
        handik::clampQuatAngle(qHandDelta, handik::AnatomicalRomLimits::kWristDeltaCap);

        // 4b) Author-Preserving Wrist Compliance with Exact Cavity-Pivot Compensation!
        //     Rotating the wrist by qHandDelta pivots the fist cavity ~80mm away by up to 25mm —
        //     compensate (vCav - qrot(qHandDelta, vCav)) so wrist orientation trim ALWAYS pivots
        //     around the fist cavity center rather than swinging the closed fist sideways off the shaft!
        const float vCav[3] = {
            ringInit[side][0] - ioHand[side][0],
            ringInit[side][1] - ioHand[side][1],
            ringInit[side][2] - ioHand[side][2],
        };
        float vCavRot[3];
        math::qrot(qHandDelta, vCav, vCavRot);
        const float pivotComp[3] = {
            vCav[0] - vCavRot[0],
            vCav[1] - vCavRot[1],
            vCav[2] - vCavRot[2],
        };

        float cRaw[3], tRaw[3], nRaw[3], bRaw[3], rRaw = rShaft;
        spl.sampleAt(sRaw[side], cRaw, tRaw, nRaw, bRaw, rRaw);

        const float coordDelta[3] = {
            ringTgt[0] - cRaw[0],
            ringTgt[1] - cRaw[1],
            ringTgt[2] - cRaw[2],
        };
        const float ePerp[3] = {
            cRaw[0] - ringInit[side][0],
            cRaw[1] - ringInit[side][1],
            cRaw[2] - ringInit[side][2],
        };
        const float ePerpLen = math::vlen(ePerp);
        float resCenter[3] = {0.0f, 0.0f, 0.0f};
        if (ePerpLen > 0.002f * S) {
            const float wRes = math::smoothstep(0.002f * S, 0.008f * S, ePerpLen);
            float scaled[3] = {ePerp[0] * wRes, ePerp[1] * wRes, ePerp[2] * wRes};
            handik::softSaturateVec3(scaled, 0.022f * S, resCenter);
        }

        // Apply full longitudinal/2H coordinator shift (mouth exclusion & hand separation must never be weakened!),
        // exact cavity-pivot compensation, and smooth-weighted residual radial centering
        const float coordW = mouthOnShaft ? 1.0f : gripW[side];
        float blendedWrist[3] = {
            ioHand[side][0] + pivotComp[0] + coordW * coordDelta[0] + gripW[side] * resCenter[0],
            ioHand[side][1] + pivotComp[1] + coordW * coordDelta[1] + gripW[side] * resCenter[1],
            ioHand[side][2] + pivotComp[2] + coordW * coordDelta[2] + gripW[side] * resCenter[2],
        };

        // Minimal radial palm/knuckle thickness relief (strictly outward along -palmIn, skipping thumb CMC)
        applyRadialPalmShaftRelief(handRig, myPose, side, myYawRad, S, spl, qHandDelta, 0.016f * S, blendedWrist);

        const float oldHa[3] = {ioHand[side][0], ioHand[side][1], ioHand[side][2]};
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
        std::memcpy(handRingTgt[side], ringTgt, 12);
        std::memcpy(handQDelta[side],  qHandDelta, 16);
        handGripW[side] = gripW[side];
        handS[side]     = sTgt[side];

        // Track current cavity position rigidly after wrist compliance for Step 5 mouth/2H guard
        for (int d = 0; d < 3; ++d) actualRing[side][d] = ringInit[side][d] + (nHa[d] - oldHa[d]);
        hasActualRing[side] = true;

        // 4c) Symmetric 1-DOF Cylindrical-Grasp Finger Aperture Widening (ZERO claw, 0mm clip!)
        float (*fRelPtr)[3][4] = outQFingerRelScene ? outQFingerRelScene[side] : nullptr;
        solveSymmetricApertureWrap(handRig, myPose, side, ioHand[side], qHandDelta,
                                   myYawRad, S, spl, gripW[side],
                                   gtaSdfs, localCount, isMaleActor,
                                   outQFingerScene[side], fRelPtr);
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
        const float mv[3] = {nHa[0] - oldHa[0], nHa[1] - oldHa[1], nHa[2] - oldHa[2]};
        shiftDist[side] += math::vlen(mv);
        std::memcpy(ioElbow[side], nEl, 12);
        std::memcpy(ioHand[side],  nHa, 12);
        std::memcpy(ioQUArmScene[side], qU, 16);
        std::memcpy(ioQFArmScene[side], qF, 16);
    };

    auto evalPalmPos = [&](int side, float outPalm[3]) {
        const int handSlot = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
        float qHAuth[4], qHTot[4], vP[3];
        sdf::sceneSlotQuat(myPose, myYawRad, handSlot, qHAuth);
        math::qmul(handQDelta[side], qHAuth, qHTot);
        qmath::normalize(qHTot);
        math::qrot(qHTot, handRig.palmCenter[side], vP);
        for (int c = 0; c < 3; ++c) outPalm[c] = ioHand[side][c] + vP[c] * S;
    };

    auto enforceMouthGuard = [&](int side) {
        if (!active[side] || !hasActualRing[side] || mouthCount <= 0) return;
        const float kMinMouth = kMinMouthDist;
        for (int pass = 0; pass < 2; ++pass) {
            bool moved = false;
            float pPalm[3];
            evalPalmPos(side, pPalm);
            for (int m = 0; m < mouthCount; ++m) {
                float dmR[3] = {
                    actualRing[side][0] - mouthPts[m][0],
                    actualRing[side][1] - mouthPts[m][1],
                    actualRing[side][2] - mouthPts[m][2],
                };
                float dmP[3] = {
                    pPalm[0] - mouthPts[m][0],
                    pPalm[1] - mouthPts[m][1],
                    pPalm[2] - mouthPts[m][2],
                };
                const float dR = math::vlen(dmR);
                const float dP = math::vlen(dmP);
                const float d  = std::min(dR, dP);
                const float* dm = (dP < dR) ? dmP : dmR;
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
                    evalPalmPos(side, pPalm);
                    moved = true;
                }
            }
            if (!moved) break;
        }
    };

    auto enforceHandSep = [&](bool lockHi) {
        if (!(active[0] && active[1] && hasActualRing[0] && hasActualRing[1])) return;
        const float kMinSep = std::max(0.068f * S, kDeltaSMin - 0.002f * S);
        float pPalmLo[3], pPalmHi[3];
        evalPalmPos(loIdx, pPalmLo);
        evalPalmPos(hiIdx, pPalmHi);
        float diffR[3] = {
            actualRing[hiIdx][0] - actualRing[loIdx][0],
            actualRing[hiIdx][1] - actualRing[loIdx][1],
            actualRing[hiIdx][2] - actualRing[loIdx][2],
        };
        float diffP[3] = {
            pPalmHi[0] - pPalmLo[0],
            pPalmHi[1] - pPalmLo[1],
            pPalmHi[2] - pPalmLo[2],
        };
        const float sepR = math::vlen(diffR);
        const float sepP = math::vlen(diffP);
        const float sep  = std::min(sepR, sepP);
        const float* diff = (sepP < sepR) ? diffP : diffR;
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

    // Re-verify radial palm relief & re-wrap fingers cleanly if Step 5 shifted a gripping wrist!
    for (int side = 0; side < 2; ++side) {
        if (!active[side] || shiftDist[side] <= 0.003f * S) continue;
        float adjHa[3] = {ioHand[side][0], ioHand[side][1], ioHand[side][2]};
        if (applyRadialPalmShaftRelief(handRig, myPose, side, myYawRad, S, spl, handQDelta[side], 0.016f * S, adjHa)) {
            const float pole[3] = {ioElbow[side][0] - shUsed[side][0], ioElbow[side][1] - shUsed[side][1], ioElbow[side][2] - shUsed[side][2]};
            float nEl[3], nHa[3], qU[4], qF[4];
            solveArmFn(shUsed[side], elFkShifted[side], haFkShifted[side],
                       adjHa, armLen[side][0], armLen[side][1], 1.0f, nEl, nHa, qU, qF, pole);
            std::memcpy(ioElbow[side], nEl, 12);
            std::memcpy(ioHand[side],  nHa, 12);
            std::memcpy(ioQUArmScene[side], qU, 16);
            std::memcpy(ioQFArmScene[side], qF, 16);
        }
        float (*fRelPtr)[3][4] = outQFingerRelScene ? outQFingerRelScene[side] : nullptr;
        solveSymmetricApertureWrap(handRig, myPose, side, ioHand[side], handQDelta[side],
                                   myYawRad, S, spl, handGripW[side],
                                   gtaSdfs, localCount, isMaleActor,
                                   outQFingerScene[side], fRelPtr);
    }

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
