// src/hand_contact_ik.h — Intent-Preserving Partial-Contact Hand IK, Hard Anisotropic SDF Anti-Clipping,
// Relative-Normal Palm Transport, and Unified 1-Pass Hierarchical Per-Finger Solver.
//
// Design guarantees:
//   - Zero heap allocations, pure POD, stack-tiny, lock-free (safe for GTA VI worker pose threads).
//   - Clothed AND nude parity (uses only BodySdfRig built from guaranteed part == 0 base bones).
//   - Eliminates hand/wrist/forearm/finger clipping into partner AND own body (including breasts & thighs).
//   - Eliminates sloppy-pack floating air gaps when source pose intended skin contact.
//   - Preserves intentional partial-contact poses:
//       * Heel-on-hip / side press with splayed/raised fingers (anchors on heel, wAttractFinger = 0)
//       * Individual lifted fingers (per-finger wAttractFinger[f] gated by source tip clearance)
//       * Arched fingertips-only touch (never collapses wrist onto body)
//       * Free-air hover gestures (zero magnetic suction; unilateral anti-clipping only)
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "body_sdf.h"
#include "hand_ik_temporal.h"
#include "oanim.h"
#include "self_touch.h"

namespace ostim::skel::handik {

inline std::atomic<bool> g_enableSdfHandIK{true};
#ifdef OSTIM_HEADLESS_SIM
inline bool g_traceHandIk = false;
#endif

static constexpr float kHeelRadius = 0.014f;
static constexpr float kPalmRadius = 0.012f;
static constexpr float kMcpRadius  = 0.011f;
static constexpr float kPhalRad[3] = {0.009f, 0.008f, 0.007f};  // PIP, DIP, Tip

// Lightweight 6-point tapered-capsule polyline collider for an erect penis shaft & glans.
// Enables universal hand/palm/finger anti-clipping against any erect male shaft with zero circular includes.
struct ShaftCollider {
    bool  valid     = false;
    float pts[6][3] = {};
    float rad[6]    = {};

    // Evaluate signed clearance (dist - rad) from point p to the 5-segment tapered shaft.
    // Returns large positive value if p is behind the base plane (k==0, t<0) so base/pelvis isn't double-pushed.
    float evalPoint(const float p[3],
                    float outGrad[3],
                    float* outRad = nullptr,
                    float* outClosest = nullptr,
                    float* outU = nullptr) const {
        if (!valid) {
            if (outGrad) { outGrad[0] = 0.0f; outGrad[1] = 1.0f; outGrad[2] = 0.0f; }
            return 1e9f;
        }
        float bestClr  = 1e9f;
        float bestDist = 1e9f;
        float bestR    = rad[0];
        float bestU    = 0.0f;
        float bestCp[3] = {pts[0][0], pts[0][1], pts[0][2]};
        float bestG[3]  = {0.0f, 1.0f, 0.0f};
        bool  anyValid  = false;

        for (int k = 0; k < 5; ++k) {
            const float* a = pts[k];
            const float* b = pts[k + 1];
            const float ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const float ab2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
            if (ab2 < 1e-10f) continue;
            const float ap[3] = {p[0] - a[0], p[1] - a[1], p[2] - a[2]};
            const float tRaw = (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / ab2;
            // Base exclusion: ignore points strictly behind the shaft base origin
            if (k == 0 && tRaw < -0.15f) continue;
            const float t = std::clamp(tRaw, 0.0f, 1.0f);
            const float cp[3] = {a[0] + t * ab[0], a[1] + t * ab[1], a[2] + t * ab[2]};
            const float dv[3] = {p[0] - cp[0], p[1] - cp[1], p[2] - cp[2]};
            const float dist = std::sqrt(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]);
            const float r = rad[k] + t * (rad[k + 1] - rad[k]);
            const float clr = dist - r;
            if (!anyValid || clr < bestClr || (std::fabs(clr - bestClr) < 1e-5f && dist < bestDist)) {
                anyValid = true;
                bestClr  = clr;
                bestDist = dist;
                bestR    = r;
                bestU    = (static_cast<float>(k) + t) * 0.2f;
                std::memcpy(bestCp, cp, 12);
                if (dist > 1e-5f) {
                    const float inv = 1.0f / dist;
                    bestG[0] = dv[0] * inv; bestG[1] = dv[1] * inv; bestG[2] = dv[2] * inv;
                } else {
                    // Degenerate centerline hit: pick deterministic unit normal perpendicular to segment
                    const float abL = std::sqrt(ab2);
                    const float tDir[3] = {ab[0] / abL, ab[1] / abL, ab[2] / abL};
                    const float ref[3]  = {(std::fabs(tDir[2]) < 0.8f) ? 0.0f : 1.0f, 0.0f,
                                           (std::fabs(tDir[2]) < 0.8f) ? 1.0f : 0.0f};
                    math::vcross(tDir, ref, bestG);
                    if (!math::vnorm(bestG)) { bestG[0] = 1.0f; bestG[1] = 0.0f; bestG[2] = 0.0f; }
                }
            }
        }
        if (!anyValid) {
            if (outGrad) { outGrad[0] = 0.0f; outGrad[1] = 1.0f; outGrad[2] = 0.0f; }
            return 1e9f;
        }
        if (outGrad)    std::memcpy(outGrad, bestG, 12);
        if (outRad)     *outRad = bestR;
        if (outClosest) std::memcpy(outClosest, bestCp, 12);
        if (outU)       *outU = bestU;
        return bestClr;
    }

    // Sample phalanx segment a->b at t={0.25, 0.50, 0.75, 1.00} to catch chord-sagitta piercing cleanly.
    float evalSegment(const float a[3], const float b[3], float rSeg, float outGrad[3], float outPt[3]) const {
        if (!valid) {
            if (outGrad) { outGrad[0] = 0.0f; outGrad[1] = 1.0f; outGrad[2] = 0.0f; }
            if (outPt)   std::memcpy(outPt, b, 12);
            return 1e9f;
        }
        static constexpr float kTs[4] = {0.25f, 0.50f, 0.75f, 1.00f};
        float bestClr = 1e9f;
        float bestG[3] = {0.0f, 1.0f, 0.0f};
        float bestP[3] = {b[0], b[1], b[2]};
        for (int i = 0; i < 4; ++i) {
            const float t = kTs[i];
            const float p[3] = {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])};
            float g[3];
            const float clr = evalPoint(p, g) - rSeg;
            if (clr < bestClr) {
                bestClr = clr;
                std::memcpy(bestG, g, 12);
                std::memcpy(bestP, p, 12);
            }
        }
        if (outGrad) std::memcpy(outGrad, bestG, 12);
        if (outPt)   std::memcpy(outPt, bestP, 12);
        return bestClr;
    }
};

// Per-ped calibrated hand & 15-phalanx geometry (hand-aligned character space, unscaled).
struct HandLandmarkRig {
    bool  valid[2]           = {false, false};
    float palmCenter[2][3]   = {};  // 0.5 * mcpMid (matches eval palm center)
    float mcpMid[2][3]       = {};  // avg(finger11..41)
    float palmIn[2][3]       = {};  // unit outward palm-face normal (pointing medially inward at rest)
    float handFwd[2][3]      = {};  // wrist -> middle MCP unit vector
    float palmWidthDir[2][3] = {};  // pinky MCP -> index MCP unit vector
    float handLen[2]         = {0.08f, 0.08f};
    float mcpOff[2][5][3]    = {};  // wrist -> finger first joint (finger00, finger11..41)
    float seg[2][5][3][3]    = {};  // 3 phalanx vectors per finger (prox, mid, dist = 0.8 * mid)
    float flexAxis[2][5][3][3] = {}; // anatomical flexion hinge axis (positive angle curls inward toward palm)
};

// Calibrate HandLandmarkRig ONCE in bindActorSkeletonFromBones() using the exact same align()
// transform (qBasisInv * qAlignHand * qBasis) that applyRetargetedBonesPass uses!
template <typename GetPos, typename Align>
inline void buildRig(GetPos&& getPos, Align&& align, HandLandmarkRig& r) {
    r = HandLandmarkRig{};
    for (int s = 0; s < 2; ++s) {
        const char c = (s == 0) ? 'l' : 'r';
        char nm[32];
        float wrist[3];
        std::snprintf(nm, sizeof(nm), "skel_%c_hand", c);
        bool ok = getPos(nm, wrist);
        for (int f = 0; f < 5 && ok; ++f) {
            float p[3][3], v[3];
            for (int j = 0; j < 3 && ok; ++j) {
                std::snprintf(nm, sizeof(nm), "skel_%c_finger%d%d", c, f, j + (f == 0 ? 0 : 1));
                ok = getPos(nm, p[j]);
            }
            if (!ok) break;
            for (int d = 0; d < 3; ++d) v[d] = p[0][d] - wrist[d];
            align(s, v, r.mcpOff[s][f]);
            for (int d = 0; d < 3; ++d) v[d] = p[1][d] - p[0][d];
            align(s, v, r.seg[s][f][0]);
            for (int d = 0; d < 3; ++d) v[d] = p[2][d] - p[1][d];
            align(s, v, r.seg[s][f][1]);
            // V7.9: GTA VI thumb mesh tip/nail extends ~28 mm past SKEL_*_Finger02 (~1.05x middle phalanx),
            // whereas 0.80x left the distal thumbnail unchecked and able to poke through curved breasts!
            const float distMult = (f == 0) ? 1.05f : 0.80f;
            for (int d = 0; d < 3; ++d) r.seg[s][f][2][d] = distMult * r.seg[s][f][1][d];
        }
        if (!ok) continue;

        for (int d = 0; d < 3; ++d) {
            r.mcpMid[s][d] = 0.25f * (r.mcpOff[s][1][d] + r.mcpOff[s][2][d] + r.mcpOff[s][3][d] + r.mcpOff[s][4][d]);
            r.palmCenter[s][d] = 0.5f * r.mcpMid[s][d];
        }
        r.handLen[s] = std::max(0.04f, math::vlen(r.mcpMid[s]));

        float fwd[3] = {r.mcpOff[s][2][0], r.mcpOff[s][2][1], r.mcpOff[s][2][2]};
        float wid[3] = {
            r.mcpOff[s][1][0] - r.mcpOff[s][4][0],
            r.mcpOff[s][1][1] - r.mcpOff[s][4][1],
            r.mcpOff[s][1][2] - r.mcpOff[s][4][2],
        };
        if (!math::vnorm(fwd) || !math::vnorm(wid)) continue;
        std::memcpy(r.handFwd[s], fwd, 12);
        std::memcpy(r.palmWidthDir[s], wid, 12);

        // Inward palm normal: Left hand (+X inward) = cross(fwd, wid); Right hand (-X inward) = cross(wid, fwd)
        float pin[3];
        if (s == 0) math::vcross(fwd, wid, pin);
        else        math::vcross(wid, fwd, pin);
        if (!math::vnorm(pin)) continue;
        std::memcpy(r.palmIn[s], pin, 12);

        // Anatomical hinge flexion axis for every phalanx (positive right-hand angle curls toward palm!)
        for (int f = 0; f < 5; ++f) {
            float inwardRef[3] = {pin[0], pin[1], pin[2]};
            if (f == 0) {
                // Thumb curls toward palm center + inward palm normal
                for (int d = 0; d < 3; ++d) {
                    inwardRef[d] = (r.palmCenter[s][d] - r.mcpOff[s][0][d]) + 0.55f * r.handLen[s] * pin[d];
                }
                if (!math::vnorm(inwardRef)) std::memcpy(inwardRef, pin, 12);
            }
            for (int j = 0; j < 3; ++j) {
                float sdir[3] = {r.seg[s][f][j][0], r.seg[s][f][j][1], r.seg[s][f][j][2]};
                float ax[3]   = {};
                if (math::vnorm(sdir)) {
                    math::vcross(sdir, inwardRef, ax);
                }
                if (!math::vnorm(ax)) {
                    // Fallback: palm width axis (signed so cross(ax, fwd) aligns with pin)
                    const float sgn = (s == 0) ? -1.0f : 1.0f;
                    ax[0] = sgn * wid[0]; ax[1] = sgn * wid[1]; ax[2] = sgn * wid[2];
                }
                // Guarantee positive angle curls toward inwardRef
                float check[3];
                math::vcross(ax, sdir, check);
                if (math::vdot(check, inwardRef) < 0.0f) {
                    ax[0] = -ax[0]; ax[1] = -ax[1]; ax[2] = -ax[2];
                }
                std::memcpy(r.flexAxis[s][f][j], ax, 12);
            }
        }
        r.valid[s] = true;
    }
}

// Apply per-phalanx Skyrim->GTA VI bind-pose thumb alignment (qThumbFixChar[side][0..2]) to HandLandmarkRig
// and recompute thumb flexion axes identically to buildRig() so hand-grip & finger IK match the live mesh bit-for-bit.
inline void applyThumbRestAlign(HandLandmarkRig& r, const float qThumbFixChar[2][3][4]) {
    for (int s = 0; s < 2; ++s) {
        if (!r.valid[s]) continue;
        for (int j = 0; j < 3; ++j) {
            float rot[3];
            math::qrot(qThumbFixChar[s][j], r.seg[s][0][j], rot);
            std::memcpy(r.seg[s][0][j], rot, 12);
        }
        float inwardRef[3];
        for (int d = 0; d < 3; ++d) {
            inwardRef[d] = (r.palmCenter[s][d] - r.mcpOff[s][0][d]) + 0.55f * r.handLen[s] * r.palmIn[s][d];
        }
        if (!math::vnorm(inwardRef)) std::memcpy(inwardRef, r.palmIn[s], 12);
        for (int j = 0; j < 3; ++j) {
            float sdir[3] = {r.seg[s][0][j][0], r.seg[s][0][j][1], r.seg[s][0][j][2]};
            float ax[3]   = {};
            if (math::vnorm(sdir)) {
                math::vcross(sdir, inwardRef, ax);
            }
            if (!math::vnorm(ax)) {
                const float sgn = (s == 0) ? -1.0f : 1.0f;
                ax[0] = sgn * r.palmWidthDir[s][0];
                ax[1] = sgn * r.palmWidthDir[s][1];
                ax[2] = sgn * r.palmWidthDir[s][2];
            }
            float check[3];
            math::vcross(ax, sdir, check);
            if (math::vdot(check, inwardRef) < 0.0f) {
                ax[0] = -ax[0]; ax[1] = -ax[1]; ax[2] = -ax[2];
            }
            std::memcpy(r.flexAxis[s][0][j], ax, 12);
        }
    }
}

enum ContactMode : uint8_t {
    MODE_FREE           = 0,  // mid-air hover: unilateral anti-clipping only
    MODE_HEEL_SPLAY     = 1,  // heel-press with splayed/raised fingers: anchor on heel, zero finger pull!
    MODE_PALM_CONTACT   = 2,  // flat/cupping palm contact: snap flush + normal transport + selective finger curl
    MODE_FINGERTIP_ONLY = 3,  // arched fingertips touch: keep wrist clearance, curl touching tips only
};

struct HandIntent {
    ContactMode mode            = MODE_FREE;
    int8_t      targetBody      = -1;  // local actor index 0..localCount-1
    bool        isBreastCup     = false;  // explicit gropingbreast/boobjob cupping onto female breasts
    float       wBreastCup      = 0.0f;   // continuous [0..1] breast cupping weight
    float       anchorHeelBlend = 0.0f;   // continuous [0..1] blend toward heel anchor (heel-splay)
    float       wMode[4]        = {1.0f, 0.0f, 0.0f, 0.0f}; // [FREE, HEEL_SPLAY, PALM_CONTACT, FINGERTIP_ONLY]
    float       cSrcHeel        = 1e9f;
    float       cSrcPalm        = 1e9f;
    float       cSrcMcp         = 1e9f;
    float       cSrcTip[5]      = {1e9f, 1e9f, 1e9f, 1e9f, 1e9f};
    float       nSrc[3]         = {0.0f, 1.0f, 0.0f};
    float       wSnap           = 0.0f;
    float       wNormalAlign    = 0.0f;
    float       wAttractFinger[5] = {};
};

// Reconstruct source hand landmarks (heel, palm center, MCP mid, 5 tips) in sceneScale-scaled scene char space.
inline void evalSourceHandLandmarks(const SampledPose& pose,
                                    const float srcWrist[3],
                                    float posScale,
                                    float actorScale,
                                    float yawRad,
                                    bool isMale,
                                    int side,
                                    float outHeel[3],
                                    float outPalm[3],
                                    float outMcp[3],
                                    float outTips[5][3],
                                    bool& outHasTips) {
    outHeel[0] = srcWrist[0] * posScale;
    outHeel[1] = srcWrist[1] * posScale;
    outHeel[2] = srcWrist[2] * posScale;

    const float handSc = isMale ? 1.0f : ((pose.sourceRig == OANIM_RIG_SIMS4_WW || pose.sourceRig == OANIM_RIG_VAM)
                                              ? 0.90f
                                              : selftouch::kFemaleHandScale);
    const float ks = posScale * actorScale * handSc;
    const float mx = (side == 0) ? 1.0f : -1.0f;

    const int handSlot  = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
    const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;

    float qHand[4];
    sdf::sceneSlotQuat(pose, yawRad, handSlot, qHand);

    float mcpSum[3] = {0.0f, 0.0f, 0.0f};
    outHasTips = true;
    for (int f = 0; f < 5; ++f) {
        const float b[3] = {mx * selftouch::kSkyBase[f][0] * ks,
                            selftouch::kSkyBase[f][1] * ks,
                            selftouch::kSkyBase[f][2] * ks};
        float bRot[3];
        math::qrot(qHand, b, bRot);
        const float pBase[3] = {outHeel[0] + bRot[0], outHeel[1] + bRot[1], outHeel[2] + bRot[2]};
        if (f >= 1) {
            mcpSum[0] += pBase[0]; mcpSum[1] += pBase[1]; mcpSum[2] += pBase[2];
        }
        const int s0 = firstSlot + 3 * f;
        if (pose.hasSlot[s0] && pose.hasSlot[s0 + 1] && pose.hasSlot[s0 + 2]) {
            float q0[4], q1[4], q2[4], r0[3], r1[3], r2[3];
            sdf::sceneSlotQuat(pose, yawRad, s0,     q0);
            sdf::sceneSlotQuat(pose, yawRad, s0 + 1, q1);
            sdf::sceneSlotQuat(pose, yawRad, s0 + 2, q2);
            const float v0[3] = {mx * selftouch::kSkySeg[f][0][0] * ks,
                                 selftouch::kSkySeg[f][0][1] * ks,
                                 selftouch::kSkySeg[f][0][2] * ks};
            const float v1[3] = {mx * selftouch::kSkySeg[f][1][0] * ks,
                                 selftouch::kSkySeg[f][1][1] * ks,
                                 selftouch::kSkySeg[f][1][2] * ks};
            const float v2[3] = {v1[0] * 0.80f, v1[1] * 0.80f, v1[2] * 0.80f};
            math::qrot(q0, v0, r0);
            math::qrot(q1, v1, r1);
            math::qrot(q2, v2, r2);
            for (int d = 0; d < 3; ++d) outTips[f][d] = pBase[d] + r0[d] + r1[d] + r2[d];
        } else {
            outHasTips = false;
            std::memcpy(outTips[f], pBase, 12);
        }
    }
    for (int d = 0; d < 3; ++d) {
        outMcp[d]  = 0.25f * mcpSum[d];
        outPalm[d] = 0.5f * (outHeel[d] + outMcp[d]);
    }
}

// Classify hand contact intent with continuous blending & Schmitt-trigger hysteresis (eliminates mode/target flap!).
inline HandIntent classifyIntent(const SampledPose& pose,
                                 const float srcWrist[3],
                                 float posScale,
                                 float actorScale,
                                 float yawRad,
                                 bool isMale,
                                 int side,
                                 const sdf::FrameBodySdf srcSdfs[],
                                 int localCount,
                                 float bakedStrongW,
                                 int bakedBodyLocal,
                                 bool bakedIsBreast = false,
                                 HandTemporalState* ioTemp = nullptr,
                                 float stepDt = 0.0f) {
    HandIntent in{};
    float sHeel[3], sPalm[3], sMcp[3], sTips[5][3];
    bool hasTips = false;
    evalSourceHandLandmarks(pose, srcWrist, posScale, actorScale, yawRad, isMale, side,
                            sHeel, sPalm, sMcp, sTips, hasTips);

    const float sc = posScale * actorScale;
    const float rH = kHeelRadius * sc;
    const float rP = kPalmRadius * sc;
    const float rT = kPhalRad[2] * sc;

    // Pick closest body across partners & self with Schmitt-trigger hysteresis (25 mm margin, 0.10 s dwell!)
    int bestBody = -1;
    float bestMin = 1e9f;
    float bodyScores[8] = {};
    const int nCheck = std::min(localCount, 8);
    for (int bi = 0; bi < nCheck; ++bi) {
        const bool skipArms = (bi == 0);
        const float cH = srcSdfs[bi].eval(sHeel, skipArms, false) - rH;
        const float cP = srcSdfs[bi].eval(sPalm, skipArms, false) - rP;
        const float cM = srcSdfs[bi].eval(sMcp,  skipArms, false) - rP;
        float m = std::min(cH, std::min(cP, cM));
        if (hasTips) {
            for (int f = 0; f < 5; ++f) {
                m = std::min(m, srcSdfs[bi].eval(sTips[f], skipArms, false) - rT);
            }
        }
        const float score = (bi == bakedBodyLocal && bakedStrongW > 0.35f) ? (m - 0.015f) : m;
        bodyScores[bi] = score;
        if (score < bestMin) {
            bestMin  = score;
            bestBody = bi;
        }
    }

    // Explicit breast-cupping/groping override (from baked CF_BREAST action on a female body)
    const bool forceBreast = bakedIsBreast && bakedStrongW > 0.35f &&
                             bakedBodyLocal >= 0 && bakedBodyLocal < localCount &&
                             srcSdfs[bakedBodyLocal].hasBreasts();
    if (forceBreast) {
        bestBody = bakedBodyLocal;
    } else if (ioTemp && ioTemp->lockedTargetBody >= 0 && ioTemp->lockedTargetBody < nCheck && bestBody >= 0) {
        const int curL = ioTemp->lockedTargetBody;
        if (bestBody != curL) {
            const bool betterByMargin = (bodyScores[bestBody] < bodyScores[curL] - 0.025f);
            if (betterByMargin && stepDt > 1e-4f) {
                if (ioTemp->candTargetBody == bestBody) {
                    ioTemp->candBodyDwellSec += stepDt;
                } else {
                    ioTemp->candTargetBody = static_cast<int8_t>(bestBody);
                    ioTemp->candBodyDwellSec = stepDt;
                }
                if (ioTemp->candBodyDwellSec >= 0.10f) {
                    ioTemp->lockedTargetBody = static_cast<int8_t>(bestBody);
                    ioTemp->candBodyDwellSec = 0.0f;
                } else {
                    bestBody = curL;
                }
            } else if (!betterByMargin) {
                ioTemp->candTargetBody = -1;
                ioTemp->candBodyDwellSec = 0.0f;
                bestBody = curL;
            }
        } else {
            ioTemp->candTargetBody = -1;
            ioTemp->candBodyDwellSec = 0.0f;
        }
    }
    if (bestBody < 0) return in;
    if (ioTemp) ioTemp->lockedTargetBody = static_cast<int8_t>(bestBody);

    const bool skipArms = (bestBody == 0);
    in.targetBody = static_cast<int8_t>(bestBody);
    uint8_t zH = 0, zP = 0, zM = 0;
    if (forceBreast) {
        in.cSrcHeel = srcSdfs[bestBody].evalBreasts(sHeel, in.nSrc) - rH;
        float gP[3];
        in.cSrcPalm = srcSdfs[bestBody].evalBreasts(sPalm, gP) - rP;
        in.cSrcMcp  = srcSdfs[bestBody].evalBreasts(sMcp) - rP;
        if (in.cSrcPalm < in.cSrcHeel) std::memcpy(in.nSrc, gP, 12);
        zH = zP = zM = sdf::ZONE_BREAST;
    } else {
        in.cSrcHeel = srcSdfs[bestBody].eval(sHeel, skipArms, false, in.nSrc, &zH) - rH;
        float gP[3];
        in.cSrcPalm = srcSdfs[bestBody].eval(sPalm, skipArms, false, gP, &zP) - rP;
        in.cSrcMcp  = srcSdfs[bestBody].eval(sMcp,  skipArms, false, nullptr, &zM) - rP;
        if (in.cSrcPalm < in.cSrcHeel) std::memcpy(in.nSrc, gP, 12);
    }

    float minTip = 1e9f;
    float meanFourTips = 0.0f;
    uint8_t zBestTip = 0;
    for (int f = 0; f < 5; ++f) {
        uint8_t zT = 0;
        if (forceBreast) {
            in.cSrcTip[f] = hasTips ? (srcSdfs[bestBody].evalBreasts(sTips[f]) - rT) : in.cSrcMcp;
            zT = sdf::ZONE_BREAST;
        } else {
            in.cSrcTip[f] = hasTips ? (srcSdfs[bestBody].eval(sTips[f], skipArms, false, nullptr, &zT) - rT) : in.cSrcMcp;
        }
        if (in.cSrcTip[f] < minTip) { minTip = in.cSrcTip[f]; zBestTip = zT; }
        if (f >= 1) meanFourTips += 0.25f * in.cSrcTip[f];
    }

    const float minHand = std::min(in.cSrcHeel, std::min(in.cSrcPalm, in.cSrcMcp));
    const float minAll  = std::min(minHand, minTip);
    const bool onBreast = forceBreast ||
                          (zH == sdf::ZONE_BREAST || zP == sdf::ZONE_BREAST || zM == sdf::ZONE_BREAST ||
                           (minTip < 0.035f && zBestTip == sdf::ZONE_BREAST));

    // Smooth continuous mode scores (zero hard mode-flip cliffs!)
    const float scBreast = forceBreast
                               ? std::clamp(bakedStrongW, 0.0f, 1.0f)
                               : (onBreast ? (0.95f * (1.0f - math::smoothstep(0.018f, 0.058f, minAll))) : 0.0f);
    const float scHeel   = (1.0f - scBreast) *
                           (1.0f - math::smoothstep(0.016f, 0.036f, in.cSrcHeel)) *
                           std::max(math::smoothstep(0.004f, 0.018f, in.cSrcMcp - in.cSrcHeel),
                                    hasTips ? math::smoothstep(0.008f, 0.022f, meanFourTips - in.cSrcHeel) : 0.0f);
    const float scTip    = (1.0f - scBreast) *
                           math::smoothstep(0.016f, 0.036f, in.cSrcHeel) *
                           math::smoothstep(0.012f, 0.028f, in.cSrcPalm) *
                           (1.0f - math::smoothstep(0.008f, 0.024f, minTip));
    const float scPalmG  = 1.0f - math::smoothstep(0.010f, 0.034f, minHand);
    const float scPalmB  = (bakedStrongW > 0.35f) ? (0.85f * (1.0f - math::smoothstep(0.018f, 0.048f, minAll))) : 0.0f;
    const float scPalm   = std::max(scBreast, std::max(scPalmG, scPalmB) * (1.0f - scHeel) * (1.0f - scTip));
    const float scFree   = std::clamp(1.0f - std::max(scHeel, std::max(scPalm, scTip)), 0.0f, 1.0f);

    float wRaw[4] = {scFree, scHeel, scPalm, scTip};
    const float wSum = wRaw[0] + wRaw[1] + wRaw[2] + wRaw[3];
    if (wSum > 1e-5f) {
        const float inv = 1.0f / wSum;
        for (int k = 0; k < 4; ++k) wRaw[k] *= inv;
    } else {
        wRaw[0] = 1.0f; wRaw[1] = wRaw[2] = wRaw[3] = 0.0f;
    }

    float wBreastRaw = scBreast;
    if (ioTemp && stepDt > 1e-4f) {
        const float a = expAlpha(stepDt, 0.08f);
        float sm = 0.0f;
        for (int k = 0; k < 4; ++k) {
            ioTemp->wMode[k] += a * (wRaw[k] - ioTemp->wMode[k]);
            sm += ioTemp->wMode[k];
        }
        if (sm > 1e-5f) { for (int k = 0; k < 4; ++k) ioTemp->wMode[k] /= sm; }
        ioTemp->wBreastCup += a * (wBreastRaw - ioTemp->wBreastCup);
        std::memcpy(in.wMode, ioTemp->wMode, sizeof(in.wMode));
        in.wBreastCup = ioTemp->wBreastCup;
    } else {
        std::memcpy(in.wMode, wRaw, sizeof(in.wMode));
        in.wBreastCup = wBreastRaw;
        if (ioTemp) {
            std::memcpy(ioTemp->wMode, wRaw, sizeof(in.wMode));
            ioTemp->wBreastCup = wBreastRaw;
        }
    }

    // Dominant mode label for fast-skip heuristics only; all IK strengths blend continuously from wMode[]!
    int dom = 0;
    for (int k = 1; k < 4; ++k) { if (in.wMode[k] > in.wMode[dom]) dom = k; }
    in.mode            = static_cast<ContactMode>(dom);
    in.isBreastCup     = forceBreast || (in.wBreastCup > 0.35f);
    in.anchorHeelBlend = in.wMode[MODE_HEEL_SPLAY];

    const float wHeelSnap = 1.0f - math::smoothstep(0.008f, 0.026f, in.cSrcHeel);
    const float wTipSnap  = 1.0f - math::smoothstep(0.006f, 0.020f, minTip);
    const float wPalmSnap = std::max(scPalmG, std::max(scBreast, scPalmB));
    in.wSnap = in.wMode[MODE_HEEL_SPLAY] * wHeelSnap +
               in.wMode[MODE_PALM_CONTACT] * wPalmSnap +
               in.wMode[MODE_FINGERTIP_ONLY] * wTipSnap;

    const float flatBoth = 1.0f - math::smoothstep(0.012f, 0.032f, std::max(in.cSrcHeel, in.cSrcMcp));
    in.wNormalAlign = in.wMode[MODE_PALM_CONTACT] * wPalmSnap * (0.40f + 0.60f * flatBoth);

    for (int f = 0; f < 5; ++f) {
        const float fHeel = (in.cSrcTip[f] < 0.008f) ? (1.0f - math::smoothstep(0.002f, 0.008f, in.cSrcTip[f])) : 0.0f;
        const float fMax  = (in.wBreastCup > 0.2f) ? 0.048f : 0.030f;
        const float fPalm = wPalmSnap * (1.0f - math::smoothstep(0.010f, fMax, in.cSrcTip[f]));
        const float fTip  = 1.0f - math::smoothstep(0.010f, 0.028f, in.cSrcTip[f]);
        in.wAttractFinger[f] = std::clamp(
            in.wMode[MODE_HEEL_SPLAY] * fHeel +
            in.wMode[MODE_PALM_CONTACT] * fPalm +
            in.wMode[MODE_FINGERTIP_ONLY] * fTip,
            0.0f, 1.0f);
    }
    return in;
}

// Compute current scene-space posed joint positions of one finger given cumulative per-phalanx
// scene-space deltas qPhal[3] (already containing qHandScene) and authored pose slot quats.
inline void evalFingerChain(const HandLandmarkRig& rig,
                            int side,
                            int f,
                            const float wrist[3],
                            const float qHandTotalScene[4],
                            const float qSlotScene[3][4],
                            const float dAng[3],
                            float abdAng,
                            float S,
                            float outMcp[3],
                            float outJoints[3][3],  // [0]=PIP, [1]=DIP, [2]=Tip
                            float outFlexAx[3][3],
                            float outAbdAx[3],
                            float outCumulDelta[3][4]) {
    float offMcp[3];
    const float scMcp[3] = {rig.mcpOff[side][f][0] * S, rig.mcpOff[side][f][1] * S, rig.mcpOff[side][f][2] * S};
    math::qrot(qHandTotalScene, scMcp, offMcp);
    for (int d = 0; d < 3; ++d) outMcp[d] = wrist[d] + offMcp[d];

    // Cumulative delta on top of qHandScene (initially identity, accumulates MCP -> PIP -> DIP rotations)
    float qCumul[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float curPos[3] = {outMcp[0], outMcp[1], outMcp[2]};

    // Compute MCP abduction axis (orthogonal to proximal segment & flexion axis, roughly palm normal)
    float q0Base[4];
    math::qmul(qCumul, qSlotScene[0], q0Base);
    float s0Dir[3], f0Ax[3];
    math::qrot(q0Base, rig.seg[side][f][0], s0Dir);
    math::qrot(q0Base, rig.flexAxis[side][f][0], f0Ax);
    math::vcross(s0Dir, f0Ax, outAbdAx);
    if (!math::vnorm(outAbdAx)) {
        math::qrot(qHandTotalScene, rig.palmIn[side], outAbdAx);
    }

    for (int j = 0; j < 3; ++j) {
        // Orientation of phalanx j BEFORE its own local delta dAng[j]
        float qPre[4];
        math::qmul(qCumul, qSlotScene[j], qPre);
        qmath::normalize(qPre);

        // World-space flexion axis of joint j in its current posed frame
        math::qrot(qPre, rig.flexAxis[side][f][j], outFlexAx[j]);
        math::vnorm(outFlexAx[j]);

        // Apply MCP abduction (j == 0) + local hinge flexion dAng[j]
        if (j == 0 && std::fabs(abdAng) > 1e-5f) {
            float qAbd[4], tmp[4];
            qmath::fromAxisAngle(outAbdAx, abdAng, qAbd);
            math::qmul(qAbd, qCumul, tmp);
            qmath::normalize(tmp);
            std::memcpy(qCumul, tmp, 16);
            // Re-orient flexion axis with abduction
            math::qrot(qAbd, outFlexAx[0], outFlexAx[0]);
        }
        if (std::fabs(dAng[j]) > 1e-5f) {
            float qFlex[4], tmp[4];
            qmath::fromAxisAngle(outFlexAx[j], dAng[j], qFlex);
            math::qmul(qFlex, qCumul, tmp);
            qmath::normalize(tmp);
            std::memcpy(qCumul, tmp, 16);
        }

        std::memcpy(outCumulDelta[j], qCumul, 16);

        float qCur[4];
        math::qmul(qCumul, qSlotScene[j], qCur);
        qmath::normalize(qCur);
        const float scSeg[3] = {
            rig.seg[side][f][j][0] * S,
            rig.seg[side][f][j][1] * S,
            rig.seg[side][f][j][2] * S,
        };
        float vSeg[3];
        math::qrot(qCur, scSeg, vSeg);
        for (int d = 0; d < 3; ++d) {
            curPos[d] += vSeg[d];
            outJoints[j][d] = curPos[d];
        }
    }
}

// Residual penetration report from solveFingersAgainstSdf (used for wrist-tilt / retract relief)
struct FingerResidual {
    float worstPen       = 0.0f;
    float worstDir[3]    = {0.0f, 1.0f, 0.0f};
    float worstTip[3]    = {0.0f, 0.0f, 0.0f};
    float torqueSum[3]   = {0.0f, 0.0f, 0.0f};
    float minTipClrTgt   = 1e9f;
    float minTipNorm[3]  = {0.0f, 1.0f, 0.0f};
    int   clipCount      = 0;
    // Dedicated thumb-on-breast residual (uses proximal thumb lever pJ[0] - wrist for roll rescue)
    float thumbBreastPen       = 0.0f;
    float thumbBreastDir[3]    = {0.0f, 1.0f, 0.0f};
    float thumbBreastTorque[3] = {0.0f, 0.0f, 0.0f};
};

// Lightweight on-demand live in-game hand IK diagnostic snapshot (zero overhead when idle)
struct LiveHandDiagHand {
    bool    valid            = false;
    int     mode             = 0;
    int     targetBody       = -1;
    float   wSnap            = 0.0f;
    float   wBreastCup       = 0.0f;
    float   complianceGain   = 1.0f;
    float   antiSandDot      = 0.0f;
    bool    pinchBreast      = false;
    float   maxRawPushMm     = 0.0f;
    float   wristRomSat      = 0.0f;
    float   origArmHa[3]     = {};
    float   finalHa[3]       = {};
    float   thumbAuthFlex[3] = {};
    float   thumbDAngDeg[3]  = {};
    float   thumbAbdDeg      = 0.0f;
    float   thumbTipClrMm    = 0.0f;
    uint8_t thumbHitZone     = 99;
    int     thumbHitBody     = -1;
    float   thumbBreastPenMm = 0.0f;
    float   pMcp[3]          = {};
    float   pTip[3]          = {};
    float   gTip[3]          = {};
};

// Unified 1-Pass Hierarchical Analytical Per-Finger Solver against all GTA Body SDFs.
//   Rule 1 (Universal Unilateral Anti-Clipping): ALL 5 fingers, ALL scenes, partner + self, clothed + nude.
//          Uses joint 4-DOF flexion+abduction damped Jacobian + anti-tunneling entry-side gradient!
//   Rule 2 (Selective Bilateral Conform): ONLY when intent.wAttractFinger[f] > 0.05 (never ruins splayed fingers!).
// Outputs cumulative scene-space deltas qFingerScene[5][3][4] (already including qHandScene!).
inline void solveFingersAgainstSdf(const HandLandmarkRig& rig,
                                   const SampledPose& pose,
                                   int side,
                                   const float wrist[3],
                                   const float qHandScene[4],
                                   const float existingFingerScene[5][4],  // from selftouch if active, else identity
                                   bool hasExistingFinger,
                                   float yawRad,
                                   float S,
                                   const sdf::FrameBodySdf gtaSdfs[],
                                   int localCount,
                                   const bool isMaleActor[],
                                   const HandIntent& intent,
                                   bool skipPubisForMale,
                                   float outFingerScene[5][3][4],
                                   FingerResidual* outRes = nullptr,
                                   const float inBaseFingerRelScene[5][3][4] = nullptr,
                                   float unilateralScale = 1.0f,
                                   const ShaftCollider* shaftCols = nullptr,
                                   int shaftColCount = 0,
                                   LiveHandDiagHand* outDiag = nullptr) {
    if (outRes) *outRes = FingerResidual{};
    // Default: every phalanx inherits qHandScene (or existingFingerScene / inBaseFingerRelScene) cleanly
    for (int f = 0; f < 5; ++f) {
        for (int j = 0; j < 3; ++j) {
            if (inBaseFingerRelScene) {
                math::qmul(inBaseFingerRelScene[f][j], qHandScene, outFingerScene[f][j]);
                qmath::normalize(outFingerScene[f][j]);
            } else if (hasExistingFinger) {
                math::qmul(existingFingerScene[f], qHandScene, outFingerScene[f][j]);
                qmath::normalize(outFingerScene[f][j]);
            } else {
                std::memcpy(outFingerScene[f][j], qHandScene, 16);
            }
        }
    }
    if (!rig.valid[side]) return;

    // Fast-skip for free-air hands whose wrist is > 19.5cm from EVERY body surface AND erect shaft (no finger can reach!)
    if (!hasExistingFinger && !inBaseFingerRelScene && intent.mode == MODE_FREE) {
        float minW = 1e9f;
        for (int bi = 0; bi < localCount; ++bi) {
            const float d = gtaSdfs[bi].eval(wrist, bi == 0, skipPubisForMale && isMaleActor[bi]);
            if (d < minW) minW = d;
        }
        for (int si = 0; si < shaftColCount; ++si) {
            if (!shaftCols[si].valid) continue;
            const float d = shaftCols[si].evalPoint(wrist, nullptr);
            if (d < minW) minW = d;
        }
        if (minW > 0.195f * S) return;
    }

    const int handSlot  = (side == 0) ? SLOT_L_HAND   : SLOT_R_HAND;
    const int firstSlot = (side == 0) ? SLOT_L_THUMB0 : SLOT_R_THUMB0;

    float qHandAuthScene[4], qHandTotalScene[4];
    sdf::sceneSlotQuat(pose, yawRad, handSlot, qHandAuthScene);
    math::qmul(qHandScene, qHandAuthScene, qHandTotalScene);
    qmath::normalize(qHandTotalScene);

    static constexpr float kAbdW[2] = {0.45f, 0.18f};
    static constexpr float kJW[3]   = {0.48f, 0.34f, 0.18f};

    for (int f = 0; f < 5; ++f) {
        const int s0 = firstSlot + 3 * f;
        if (!pose.hasSlot[s0] || !pose.hasSlot[s0 + 1] || !pose.hasSlot[s0 + 2]) continue;

        float qSlotScene[3][4];
        float authFlex[3] = {0.0f, 0.0f, 0.0f};
        for (int j = 0; j < 3; ++j) {
            float qAuth[4], qParAuth[4];
            sdf::sceneSlotQuat(pose, yawRad, s0 + j, qAuth);
            if (j == 0) std::memcpy(qParAuth, qHandAuthScene, 16);
            else        sdf::sceneSlotQuat(pose, yawRad, s0 + j - 1, qParAuth);
            float qParInv[4], qRelAuth[4];
            math::qconj(qParAuth, qParInv);
            math::qmul(qParInv, qAuth, qRelAuth);
            authFlex[j] = extractSignedAngleAboutAxis(qRelAuth, rig.flexAxis[side][f][j]);
            // Pre-compose qHandScene (and pure shaft/selftouch delta if active) ONCE!
            math::qmul(outFingerScene[f][j], qAuth, qSlotScene[j]);
            qmath::normalize(qSlotScene[j]);
        }

        const int romRow = (f == 0) ? 0 : 1;
        float dAng[3] = {0.0f, 0.0f, 0.0f};
        float abdAng  = 0.0f;
        float dAngShaft[3] = {0.0f, 0.0f, 0.0f};
        float abdShaft     = 0.0f;

        auto clampAllJoints = [&]() {
            clampFingerDeltaBounds(f, 0, authFlex[0], dAng[0], abdAng, authFlex[0] + dAng[0], authFlex[1] + dAng[1]);
            clampFingerDeltaBounds(f, 1, authFlex[1], dAng[1], abdAng, authFlex[0] + dAng[0], authFlex[1] + dAng[1]);
            clampFingerDeltaBounds(f, 2, authFlex[2], dAng[2], abdAng, authFlex[0] + dAng[0], authFlex[1] + dAng[1]);
        };

        float pMcp[3], pJ[3][3], fAx[3][3], aAx[3], qCumul[3][4];

        // Evaluate SDF with anti-tunneling entry-side gradient protection:
        // if a distal phalanx penetrated past a thin primitive's centerline (e.g. breast/arm/rib),
        // fall back to the entry-side normal evaluated at pMcp/wrist so it never pushes out the far side!
        auto evalMinSdf = [&](const float pt[3], float rad, const float refPt[3],
                              float outG[3], float& outIndent, int* outBody = nullptr, uint8_t* outZone = nullptr) -> float {
            float best = 1e9f;
            int bestBi = -1;
            uint8_t bestZ = 0;
            outIndent = 0.001f;
            outG[0] = 0.0f; outG[1] = 1.0f; outG[2] = 0.0f;
            for (int bi = 0; bi < localCount; ++bi) {
                float g[3], ind = 0.002f;
                uint8_t zHit = 0;
                const bool skipArms  = (bi == 0);
                const bool skipPubis = skipPubisForMale && isMaleActor[bi];
                const float rawD = gtaSdfs[bi].eval(pt, skipArms, skipPubis, g, &zHit, &ind);
                // V7.9/V9.1: Zero sink allowance on ZONE_BREAST (and upper-outer ZONE_CHEST for thumb during breast cupping)
                // so thumbnail never sinks into the breast/pectoral transition where STCP bulge would swallow it!
                // V10: Non-thumb fingers (f >= 1) get soft breast tissue compliance (16mm nude, scaling down with clothing)
                // so they conform naturally instead of hyperextending -38 deg off a rigid sphere!
                const bool thumbCupChest = (f == 0 && zHit == sdf::ZONE_CHEST && intent.wBreastCup > 0.35f);
                const float effInd = (f == 0)
                    ? ((zHit == sdf::ZONE_BREAST || thumbCupChest) ? 0.0f : (0.35f * ind))
                    : ((zHit == sdf::ZONE_BREAST) ? std::min(0.018f * S, 4.0f * ind) : (0.35f * ind));
                const float d = rawD - (rad - effInd);
                if (d < best) {
                    best = d;
                    bestBi = bi;
                    bestZ = zHit;
                    outIndent = effInd;
                    outG[0] = g[0]; outG[1] = g[1]; outG[2] = g[2];
                }
            }
            if (best < -0.003f && bestBi >= 0 && refPt != nullptr) {
                float gRef[3];
                const bool skipArms  = (bestBi == 0);
                const bool skipPubis = skipPubisForMale && isMaleActor[bestBi];
                const float dRef = gtaSdfs[bestBi].eval(refPt, skipArms, skipPubis, gRef);
                // C1 smoothstep entry-side blend when reference knuckle/wrist is shallower and gradient flips
                const float dotG = math::vdot(outG, gRef);
                const float wFlip = math::smoothstep(-0.003f, -0.015f, best) *
                                    math::smoothstep(0.003f, 0.012f, dRef - best) *
                                    math::smoothstep(0.42f, 0.05f, dotG);
                if (wFlip > 1e-4f) {
                    for (int c = 0; c < 3; ++c) outG[c] = (1.0f - wFlip) * outG[c] + wFlip * gRef[c];
                    if (!math::vnorm(outG)) std::memcpy(outG, gRef, 12);
                }
            }
            if (outBody) *outBody = bestBi;
            if (outZone) *outZone = bestZ;
            return best;
        };

        auto runUnilateralPush = [&](int sweeps) {
            for (int sw = 0; sw < sweeps; ++sw) {
                evalFingerChain(rig, side, f, wrist, qHandTotalScene, qSlotScene, dAng, abdAng, S,
                                pMcp, pJ, fAx, aAx, qCumul);
                bool moved = false;
                for (int j = 0; j < 3; ++j) {
                    float g[3], ind = 0.001f;
                    uint8_t hitZone = 0;
                    float clr = evalMinSdf(pJ[j], kPhalRad[j] * S, pMcp, g, ind, nullptr, &hitZone);
                    // V8: Check mid-phalanx AND distal nail-bed (t=0.75) for thumb (f == 0) so curved breast never bulges through!
                    if (f == 0 && j >= 1) {
                        const float* prev = pJ[j - 1];
                        const int nSub = (j == 2) ? 2 : 1;
                        static constexpr float kSubTs[2] = {0.50f, 0.75f};
                        for (int si = 0; si < nSub; ++si) {
                            const float tSub = kSubTs[si];
                            const float sub[3] = {
                                prev[0] + tSub * (pJ[j][0] - prev[0]),
                                prev[1] + tSub * (pJ[j][1] - prev[1]),
                                prev[2] + tSub * (pJ[j][2] - prev[2]),
                            };
                            float gM[3], indM = 0.001f;
                            uint8_t zM = 0;
                            const float clrM = evalMinSdf(sub, kPhalRad[j] * S, pMcp, gM, indM, nullptr, &zM);
                            if (clrM < clr) {
                                clr = clrM;
                                hitZone = zM;
                                std::memcpy(g, gM, 12);
                            }
                        }
                    }
                    bool  fromShaft = false;
                    // Also check all live erect penis shaft colliders across joint AND phalanx midpoint!
                    if (shaftCols && shaftColCount > 0) {
                        const float* prev = (j == 0) ? pMcp : pJ[j - 1];
                        const float mid[3] = {0.5f * (prev[0] + pJ[j][0]), 0.5f * (prev[1] + pJ[j][1]), 0.5f * (prev[2] + pJ[j][2])};
                        const float rNeed = kPhalRad[j] * S + 0.0020f * S;
                        for (int si = 0; si < shaftColCount; ++si) {
                            if (!shaftCols[si].valid) continue;
                            float gS0[3], gS1[3];
                            const float clr0 = shaftCols[si].evalPoint(pJ[j], gS0) - rNeed;
                            const float clr1 = shaftCols[si].evalPoint(mid,   gS1) - rNeed;
                            const float clrS = (clr0 <= clr1) ? clr0 : clr1;
                            float gS[3];
                            std::memcpy(gS, (clr0 <= clr1) ? gS0 : gS1, 12);
                            if (clrS < clr) {
                                // Deterministic entry-side anti-tunneling: only override when MCP is clearly outside
                                // and the sample gradient flipped past the shaft centerline (prevents 103-deg sign flips!).
                                float gMcp[3];
                                const float dMcp = shaftCols[si].evalPoint(pMcp, gMcp);
                                const float wSf = math::smoothstep(0.001f, 0.008f, dMcp) *
                                                  math::smoothstep(0.35f, 0.05f, math::vdot(gS, gMcp));
                                if (wSf > 1e-4f) {
                                    const float b = 0.75f * wSf;
                                    for (int c = 0; c < 3; ++c) gS[c] = (1.0f - b) * gS[c] + b * gMcp[c];
                                    if (!math::vnorm(gS)) std::memcpy(gS, gMcp, 12);
                                }
                                clr = clrS;
                                std::memcpy(g, gS, 12);
                                fromShaft = true;
                            }
                        }
                    }
                    const bool isThumbBreastOrCupChest = (!fromShaft && f == 0 &&
                        (hitZone == sdf::ZONE_BREAST || (hitZone == sdf::ZONE_CHEST && intent.wBreastCup > 0.35f)));
                    const float kSafeMargin = isThumbBreastOrCupChest ? (0.0120f * S) : 0.0018f;
                    if (clr >= kSafeMargin) continue;

                    const float need = std::min(0.065f, kSafeMargin - clr);
                    float proj[3] = {0.0f, 0.0f, 0.0f};
                    float denom = 1e-5f;
                    for (int k = 0; k <= j; ++k) {
                        const float* piv = (k == 0) ? pMcp : pJ[k - 1];
                        const float rVec[3] = {pJ[j][0] - piv[0], pJ[j][1] - piv[1], pJ[j][2] - piv[2]};
                        float jac[3];
                        math::vcross(fAx[k], rVec, jac);
                        proj[k] = math::vdot(jac, g);
                        denom += kJW[k] * proj[k] * proj[k];
                    }
                    // Jointly include MCP/CMC abduction Jacobian in the SAME damped step (crucial for thumb & edge-on!)
                    float abdProj = 0.0f;
                    {
                        const float rVec[3] = {pJ[j][0] - pMcp[0], pJ[j][1] - pMcp[1], pJ[j][2] - pMcp[2]};
                        float jac[3];
                        math::vcross(aAx, rVec, jac);
                        abdProj = math::vdot(jac, g);
                        denom += kAbdW[romRow] * abdProj * abdProj;
                    }
                    if (denom > 2e-5f) {
                        const float wShaft = fromShaft ? math::smoothstep(0.0020f * S, 0.0120f * S, std::max(0.0f, -clr)) : 1.0f;
                        // V7.9: Full clearance gain for thumb on breast so self-cupping chest/breast pinch
                        // NEVER throttles thumb anti-clipping!
                        const float bodyGain = (f == 0 && (hitZone == sdf::ZONE_BREAST || (hitZone == sdf::ZONE_CHEST && intent.wBreastCup > 0.35f))) ? 1.0f : std::clamp(unilateralScale, 0.0f, 1.0f);
                        const float uGain  = fromShaft ? wShaft : bodyGain;
                        const float scale  = (need * uGain) / denom;
                        const float sCap   = fromShaft ? 0.20f : 0.45f;
                        const float aCap   = fromShaft ? 0.10f : 0.25f;
                        for (int k = 0; k <= j; ++k) {
                            float step = std::clamp(kJW[k] * proj[k] * scale, -sCap, sCap);
                            // V10: Prevent bimodal +38 <-> -37.8 deg curl flip on non-thumb fingers hitting curved breasts:
                            // unilateral anti-clipping only extends fingers smoothly away from the breast surface!
                            if (!fromShaft && f >= 1 && hitZone == sdf::ZONE_BREAST) {
                                step = std::min(0.0f, step);
                            }
                            if (fromShaft) {
                                const float nextShaft = std::clamp(dAngShaft[k] + step, -0.35f, +0.20f);
                                dAng[k] += (nextShaft - dAngShaft[k]);
                                dAngShaft[k] = nextShaft;
                            } else {
                                dAng[k] += step;
                            }
                        }
                        const float aStep = std::clamp(kAbdW[romRow] * abdProj * scale, -aCap, aCap);
                        if (fromShaft) {
                            const float nextAbd = std::clamp(abdShaft + aStep, -0.14f, +0.14f);
                            abdAng += (nextAbd - abdShaft);
                            abdShaft = nextAbd;
                        } else {
                            abdAng += aStep;
                        }
                        clampAllJoints();
                        moved = true;
                        evalFingerChain(rig, side, f, wrist, qHandTotalScene, qSlotScene, dAng, abdAng, S,
                                        pMcp, pJ, fAx, aAx, qCumul);
                    }
                }
                if (!moved) break;
            }
        };

        // RULE 1: Universal Unilateral Anti-Clipping (ALL fingers, ALL scenes; bimodal flip REMOVED — Bug B3!)
        runUnilateralPush(5);

        // RULE 2: Selective Bilateral Conform (ONLY for touching fingers, NEVER splayed or free-air!)
        const float wAtt = intent.wAttractFinger[f];
        if (!hasExistingFinger && !inBaseFingerRelScene && intent.targetBody >= 0 && intent.targetBody < localCount &&
            wAtt > 0.05f) {
            const int tb = intent.targetBody;
            for (int cIter = 0; cIter < 2; ++cIter) {
                evalFingerChain(rig, side, f, wrist, qHandTotalScene, qSlotScene, dAng, abdAng, S,
                                pMcp, pJ, fAx, aAx, qCumul);
                float g[3], ind = 0.002f;
                const float tipClr = gtaSdfs[tb].eval(pJ[2], tb == 0, false, g, nullptr, &ind) - (kPhalRad[2] * S - 0.35f * ind);
                if (tipClr <= 0.0018f || tipClr >= 0.075f) break;
                const float pull = std::min(0.055f, (tipClr - 0.001f) * wAtt);
                float proj[3] = {0.0f, 0.0f, 0.0f};
                float denom = 1e-5f;
                for (int k = 0; k < 3; ++k) {
                    const float* piv = (k == 0) ? pMcp : pJ[k - 1];
                    const float rVec[3] = {pJ[2][0] - piv[0], pJ[2][1] - piv[1], pJ[2][2] - piv[2]};
                    float jac[3];
                    math::vcross(fAx[k], rVec, jac);
                    // We want to move along -g (toward surface!)
                    proj[k] = -math::vdot(jac, g);
                    denom += kJW[k] * proj[k] * proj[k];
                }
                // Only curl INWARD (never hyperextend backward to chase a surface behind the knuckles!)
                float posSum = std::max(0.0f, proj[0]) + std::max(0.0f, proj[1]) + std::max(0.0f, proj[2]);
                if (posSum <= 0.006f) break;
                for (int k = 0; k < 3; ++k) {
                    if (proj[k] <= 0.0f) continue;
                    const float step = std::clamp(kJW[k] * proj[k] * pull / denom, 0.0f, 0.50f);
                    dAng[k] += step;
                }
                clampAllJoints();
                // Safety sweep so curling tip never pushes PIP/DIP into a curved breast/thigh!
                runUnilateralPush(2);
            }
        }

        // Compose final cumulative scene-space delta = qCumul[j] * existingBase
        evalFingerChain(rig, side, f, wrist, qHandTotalScene, qSlotScene, dAng, abdAng, S,
                        pMcp, pJ, fAx, aAx, qCumul);
        if (outRes) {
            float gT[3], indT = 0.001f;
            const float clrTip = evalMinSdf(pJ[2], kPhalRad[2] * S, wrist, gT, indT);
            if (clrTip < -0.002f) {
                const float pen = -clrTip;
                ++outRes->clipCount;
                // Use rigid knuckle lever (pMcp - wrist), NOT curled tip, so wrist-tilt torque never reverses!
                const float rW[3] = {pMcp[0] - wrist[0], pMcp[1] - wrist[1], pMcp[2] - wrist[2]};
                float torq[3];
                math::vcross(rW, gT, torq);
                const float r2 = rW[0]*rW[0] + rW[1]*rW[1] + rW[2]*rW[2] + 1e-4f;
                const float angNeed = pen / r2;
                for (int d = 0; d < 3; ++d) outRes->torqueSum[d] += torq[d] * angNeed;
                if (pen > outRes->worstPen) {
                    outRes->worstPen = pen;
                    std::memcpy(outRes->worstDir, gT, 12);
                    std::memcpy(outRes->worstTip, pJ[2], 12);
                }
            }
            if (intent.targetBody >= 0 && intent.targetBody < localCount && intent.wAttractFinger[f] > 0.25f) {
                float gTb[3], indTb = 0.002f;
                const int tb = intent.targetBody;
                const float cTb = gtaSdfs[tb].eval(pJ[2], tb == 0, false, gTb, nullptr, &indTb) - (kPhalRad[2] * S - 0.35f * indTb);
                if (cTb < outRes->minTipClrTgt) {
                    outRes->minTipClrTgt = cTb;
                    std::memcpy(outRes->minTipNorm, gTb, 12);
                }
            }
            if (f == 0) {
                const float kThumbBreastMargin = (intent.wBreastCup > 0.35f) ? (0.0120f * S) : (0.0075f * S);
                const float midDist[3] = {
                    pJ[1][0] + 0.75f * (pJ[2][0] - pJ[1][0]),
                    pJ[1][1] + 0.75f * (pJ[2][1] - pJ[1][1]),
                    pJ[1][2] + 0.75f * (pJ[2][2] - pJ[1][2]),
                };
                const float* ptsT[3] = {pJ[1], midDist, pJ[2]};
                const float  radT[3] = {kPhalRad[1] * S, kPhalRad[2] * S, kPhalRad[2] * S};
                float worstClrB = 1e9f;
                float worstGB[3] = {0.0f, 1.0f, 0.0f};
                for (int ti = 0; ti < 3; ++ti) {
                    float gB[3], indB = 0.0f;
                    uint8_t zB = 0;
                    const float cB = evalMinSdf(ptsT[ti], radT[ti], pMcp, gB, indB, nullptr, &zB);
                    const bool brHit = (zB == sdf::ZONE_BREAST) || (intent.wBreastCup > 0.35f && zB == sdf::ZONE_CHEST);
                    if (brHit && cB < worstClrB) {
                        worstClrB = cB;
                        std::memcpy(worstGB, gB, 12);
                    }
                }
                if (worstClrB < kThumbBreastMargin) {
                    const float penB = kThumbBreastMargin - worstClrB;
                    outRes->thumbBreastPen = penB;
                    std::memcpy(outRes->thumbBreastDir, worstGB, 12);
                    const float rThumb[3] = {pJ[0][0] - wrist[0], pJ[0][1] - wrist[1], pJ[0][2] - wrist[2]};
                    float torqB[3];
                    math::vcross(rThumb, worstGB, torqB);
                    const float r2B = rThumb[0]*rThumb[0] + rThumb[1]*rThumb[1] + rThumb[2]*rThumb[2] + 1e-4f;
                    const float angB = penB / r2B;
                    for (int d = 0; d < 3; ++d) outRes->thumbBreastTorque[d] = torqB[d] * angB;
                }
            }
        }
        if (outDiag && f == 0) {
            float gD[3], indD = 0.001f;
            uint8_t zD = 99;
            int bD = -1;
            const float cD = evalMinSdf(pJ[2], kPhalRad[2] * S, pMcp, gD, indD, &bD, &zD);
            for (int k = 0; k < 3; ++k) {
                outDiag->thumbAuthFlex[k] = authFlex[k] * 57.29578f;
                outDiag->thumbDAngDeg[k]  = dAng[k] * 57.29578f;
            }
            outDiag->thumbAbdDeg   = abdAng * 57.29578f;
            outDiag->thumbTipClrMm = cD * 1000.0f;
            outDiag->thumbHitZone  = zD;
            outDiag->thumbHitBody  = bD;
            if (outRes) outDiag->thumbBreastPenMm = outRes->thumbBreastPen * 1000.0f;
            std::memcpy(outDiag->pMcp, pMcp, 12);
            std::memcpy(outDiag->pTip, pJ[2], 12);
            std::memcpy(outDiag->gTip, gD, 12);
        }
#ifdef OSTIM_HEADLESS_SIM
        if (g_traceHandIk) {
            float gT[3], indT = 0.002f;
            float clrTip = evalMinSdf(pJ[2], kPhalRad[2] * S, pMcp, gT, indT);
            if (clrTip < 0.0f || std::fabs(dAng[0]) > 0.05f) {
                std::printf("    [FING s=%d f=%d] dAng=(%.1f,%.1f,%.1f)deg abd=%.1f tipClr=%.1fmm pTip=(%.3f,%.3f,%.3f) g=(%.2f,%.2f,%.2f)\n",
                            side, f, dAng[0]*57.3f, dAng[1]*57.3f, dAng[2]*57.3f, abdAng*57.3f,
                            clrTip*1000.0f, pJ[2][0], pJ[2][1], pJ[2][2], gT[0], gT[1], gT[2]);
            }
        }
#endif
        for (int j = 0; j < 3; ++j) {
            float baseQ[4];
            std::memcpy(baseQ, outFingerScene[f][j], 16);
            math::qmul(qCumul[j], baseQ, outFingerScene[f][j]);
            qmath::normalize(outFingerScene[f][j]);
        }
    }
}

// Standalone noinline SDF + Partial-Contact Hand & Finger refinement pass.
// Keeps work buffers in its own stack frame (never overlaps solveActorContactIK or applyRetargetedBonesPass!).
template <typename TwoBoneFn>
__declspec(noinline) inline void solveHandSdfAndFingersPass(
    const SampledPose& myPose,
    const HandLandmarkRig& handRig,
    float yawRad,
    float entityScale,
    const float shUsed[2][3],
    const float elFkShifted[2][3],
    const float haFkShifted[2][3],
    const float armLen[2][2],
    const HandIntent intents[2],
    const sdf::FrameBodySdf gtaSdfs[],
    int localCount,
    const bool isMaleActor[],
    const float touchHold[2],
    const bool hasTouchFingers[2],
    const float touchFingerScene[2][5][4],
    const bool isShaftHand[2],
    float ioElbow[2][3],
    float ioHand[2][3],
    float ioQUArmScene[2][4],
    float ioQFArmScene[2][4],
    float outQHandScene[2][4],
    float outQFingerScene[2][5][3][4],
    TwoBoneFn&& solveArmFn,
    const float shaftAxis[2][3] = nullptr,
    ActorHandTemporalState* ioTemp = nullptr,
    float stepDt = 0.0f,
    const float inQFingerRelScene[2][5][3][4] = nullptr,
    const ShaftCollider* shaftCols = nullptr,
    int shaftColCount = 0,
    LiveHandDiagHand* outDiag2 = nullptr) {
    (void)inQFingerRelScene;

    const float S = (entityScale > 0.25f) ? entityScale : 1.0f;

    for (int side = 0; side < 2; ++side) {
        if (isShaftHand[side]) continue;  // Preserve Step 5 coordinated shaft wrist & circumscribed finger wrap!
        outQHandScene[side][0] = 0.0f; outQHandScene[side][1] = 0.0f;
        outQHandScene[side][2] = 0.0f; outQHandScene[side][3] = 1.0f;
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                if (hasTouchFingers[side]) {
                    std::memcpy(outQFingerScene[side][f][j], touchFingerScene[side][f], 16);
                } else {
                    outQFingerScene[side][f][j][0] = 0.0f; outQFingerScene[side][f][j][1] = 0.0f;
                    outQFingerScene[side][f][j][2] = 0.0f; outQFingerScene[side][f][j][3] = 1.0f;
                }
            }
        }
    }

    if (!g_enableSdfHandIK.load(std::memory_order_relaxed) || localCount <= 0) return;

    const float rHeel = kHeelRadius * S;
    const float rPalm = kPalmRadius * S;
    const float rMcp  = kMcpRadius  * S;

    for (int side = 0; side < 2; ++side) {
        if (!handRig.valid[side]) continue;

        const int handSlot = (side == 0) ? SLOT_L_HAND : SLOT_R_HAND;
        float qHandAuthScene[4];
        sdf::sceneSlotQuat(myPose, yawRad, handSlot, qHandAuthScene);

        const HandIntent& intent = intents[side];
        HandTemporalState* hTemp = ioTemp ? &ioTemp->hand[side] : nullptr;

        float curEl[3] = {ioElbow[side][0], ioElbow[side][1], ioElbow[side][2]};
        float curHa[3] = {ioHand[side][0],  ioHand[side][1],  ioHand[side][2]};
        const float initShaftHa[3] = {curHa[0], curHa[1], curHa[2]};
        const float origArmHa[3]   = {curHa[0], curHa[1], curHa[2]};
        float qHandDelta[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        if (isShaftHand[side]) std::memcpy(qHandDelta, outQHandScene[side], 16);
        float lastComplianceGain = 1.0f;
        float lastAntiSandDot    = 0.0f;
        bool  pinchInvolvesBreast = false;
        float maxRawPushSeen     = 0.0f;

        auto evalHandPoints = [&](const float ha[3], const float qHd[4],
                                  float pPalm[3], float pMcp[3], float pRadMcp[3], float pUlnMcp[3], float palmInW[3]) {
            float qTot[4];
            math::qmul(qHd, qHandAuthScene, qTot);
            qmath::normalize(qTot);
            float vP[3], vM[3], vR[3], vU[3];
            math::qrot(qTot, handRig.palmCenter[side], vP);
            math::qrot(qTot, handRig.mcpMid[side],     vM);
            math::qrot(qTot, handRig.mcpOff[side][1],  vR);
            math::qrot(qTot, handRig.mcpOff[side][4],  vU);
            math::qrot(qTot, handRig.palmIn[side],     palmInW);
            math::vnorm(palmInW);
            for (int d = 0; d < 3; ++d) {
                pPalm[d]   = ha[d] + vP[d] * S;
                pMcp[d]    = ha[d] + vM[d] * S;
                pRadMcp[d] = ha[d] + vR[d] * S;
                pUlnMcp[d] = ha[d] + vU[d] * S;
            }
        };

        auto applyArmTarget = [&](const float newHa[3], const float* poleOpt) {
            float nEl[3], nHa[3], qU[4], qF[4];
            solveArmFn(shUsed[side], elFkShifted[side], haFkShifted[side],
                       newHa, armLen[side][0], armLen[side][1], 1.0f, nEl, nHa, qU, qF, poleOpt);
            std::memcpy(ioQUArmScene[side], qU, 16);
            std::memcpy(ioQFArmScene[side], qF, 16);
            std::memcpy(curEl, nEl, 12);
            std::memcpy(curHa, nHa, 12);
        };

        // 2. Micro-stage A: Smoothly Blended Intent-Guided Gap Closure & Relative-Normal Palm Transport
        //    (Uses continuous wMode[] weights — ZERO hard mode-flip snaps!)
        if (!isShaftHand[side] && !hasTouchFingers[side] &&
            intent.targetBody >= 0 && intent.targetBody < localCount && intent.wSnap > 0.04f) {
            const int tb = intent.targetBody;
            const bool skipArms = (tb == 0);
            float pPalm[3], pMcp[3], pRad[3], pUln[3], palmInW[3];
            evalHandPoints(curHa, qHandDelta, pPalm, pMcp, pRad, pUln, palmInW);

            float gH[3], gP[3], gM[3], indH = 0.002f, indP = 0.002f, indM = 0.002f;
            const float cH = gtaSdfs[tb].eval(curHa, skipArms, false, gH, nullptr, &indH) - (rHeel - indH);
            const float cP = gtaSdfs[tb].eval(pPalm, skipArms, false, gP, nullptr, &indP) - (rPalm - indP);
            const float cM = gtaSdfs[tb].eval(pMcp,  skipArms, false, gM, nullptr, &indM) - (rMcp  - indM);

            const float wHeel = intent.wMode[MODE_HEEL_SPLAY];
            const float wPalm = intent.wMode[MODE_PALM_CONTACT];
            const float wTip  = intent.wMode[MODE_FINGERTIP_ONLY];
            const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};

            // Weighted surface pull combining heel anchor, palm flush anchor & fingertip hover pull
            float pullVec[3] = {0.0f, 0.0f, 0.0f};
            if (wHeel > 0.02f && cH > 0.001f && cH < 0.105f) {
                const float p = std::min(0.060f, cH * intent.wSnap) * wHeel;
                for (int d = 0; d < 3; ++d) pullVec[d] -= gH[d] * p;
            }
            if (wPalm > 0.02f) {
                float minClr = cH;
                float nTgt[3] = {gH[0], gH[1], gH[2]};
                if (cP < minClr) { minClr = cP; std::memcpy(nTgt, gP, 12); }
                if (cM < minClr) { minClr = cM; std::memcpy(nTgt, gM, 12); }
                if (minClr > 0.001f && minClr < 0.110f) {
                    const float p = std::min(0.060f, minClr * intent.wSnap) * wPalm;
                    for (int d = 0; d < 3; ++d) pullVec[d] -= nTgt[d] * p;
                }
            }
            if (wTip > 0.02f) {
                const float minClr = std::min(cP, cM);
                if (minClr > 0.015f && minClr < 0.095f) {
                    const float p = std::min(0.050f, (minClr - 0.012f) * 0.75f * intent.wSnap) * wTip;
                    for (int d = 0; d < 3; ++d) pullVec[d] -= gM[d] * p;
                }
            }
            float satPull[3];
            softSaturateVec3(pullVec, ComplianceBudget::kContactDispSatM, satPull);
            if (math::vlen(satPull) > 0.0004f) {
                const float tgtHa[3] = {curHa[0] + satPull[0], curHa[1] + satPull[1], curHa[2] + satPull[2]};
                const float pole[3]  = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                applyArmTarget(tgtHa, pole);
            }

            // Smooth relative-normal orientation transport (blends heel-splay tilt & palm flush without jumps!)
            if (wHeel > 0.05f) {
                float qRel[4];
                math::shortestArcQuat(intent.nSrc, gH, qRel);
                const float ang = 2.0f * std::acos(std::clamp(std::fabs(qRel[3]), 0.0f, 1.0f));
                constexpr float kMaxSplayTransport = 24.0f * (3.14159265358979323846f / 180.0f);
                if (ang > 1e-4f && ang < 1.35f) {
                    const float t = std::min(1.0f, kMaxSplayTransport / ang) * (0.80f * intent.wSnap * wHeel);
                    float qStep[4], qComb[4];
                    qmath::slerp(idQ, qRel, t, qStep);
                    math::qmul(qStep, qHandDelta, qComb);
                    qmath::normalize(qComb);
                    std::memcpy(qHandDelta, qComb, 16);
                }
            }
            if (intent.wNormalAlign > 0.05f) {
                float nTgt[3] = {gH[0], gH[1], gH[2]};
                if (cP < cH && cP <= cM) std::memcpy(nTgt, gP, 12);
                else if (cM < cH)        std::memcpy(nTgt, gM, 12);
                const float negN[3] = {-nTgt[0], -nTgt[1], -nTgt[2]};
                const float faceFade = math::smoothstep(0.15f, 0.45f, math::vdot(palmInW, negN));
                if (faceFade > 0.02f) {
                    float qFlush[4];
                    math::shortestArcQuat(palmInW, negN, qFlush);
                    const float ang = 2.0f * std::acos(std::clamp(std::fabs(qFlush[3]), 0.0f, 1.0f));
                    constexpr float kMaxPalmTilt = 26.0f * (3.14159265358979323846f / 180.0f);
                    if (ang > 1e-4f) {
                        const float t = std::min(1.0f, kMaxPalmTilt / ang) * (0.65f * intent.wNormalAlign * faceFade);
                        float qStep[4], qComb[4];
                        qmath::slerp(idQ, qFlush, t, qStep);
                        math::qmul(qStep, qHandDelta, qComb);
                        qmath::normalize(qComb);
                        std::memcpy(qHandDelta, qComb, 16);
                    }
                }
            }

            // Morph-adaptive breast cupping pull (scales capture & tilt by live breast size!)
            if (intent.wBreastCup > 0.08f && gtaSdfs[tb].hasBreasts()) {
                const auto& brP = gtaSdfs[tb].prims[gtaSdfs[tb].breastStartIdx];
                const float rBrAvg = (brP.r[0] + brP.r[1] + brP.r[2]) * (1.0f / 3.0f);
                const float cupCaptureMax = std::max(0.11f, 2.2f * rBrAvg + 0.03f);
                const float cupMaxPull    = std::clamp(1.5f * rBrAvg, 0.065f, 0.140f);
                // Taper cup tilt smoothly from 22 deg (flat chest) -> 36 deg (full breasts)
                const float maxCupDeg = 22.0f + 14.0f * math::smoothstep(0.032f, 0.056f, brP.r[1]);
                const float maxCupRad = maxCupDeg * (3.14159265358979323846f / 180.0f);

                float pP2[3], pM2[3], pR2[3], pU2[3], pin2[3];
                evalHandPoints(curHa, qHandDelta, pP2, pM2, pR2, pU2, pin2);
                float gB[3];
                const float cB = gtaSdfs[tb].evalBreasts(pP2, gB) - (rPalm - 0.004f);
                if (cB > 0.002f && cB < cupCaptureMax) {
                    const float pull2 = std::min(cupMaxPull, (cB - 0.002f) * intent.wSnap * intent.wBreastCup);
                    const float tgt2[3] = {
                        curHa[0] - gB[0] * pull2,
                        curHa[1] - gB[1] * pull2,
                        curHa[2] - gB[2] * pull2,
                    };
                    const float pole[3] = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                    applyArmTarget(tgt2, pole);
                }
                evalHandPoints(curHa, qHandDelta, pP2, pM2, pR2, pU2, pin2);
                gtaSdfs[tb].evalBreasts(pP2, gB);
                const float negB[3] = {-gB[0], -gB[1], -gB[2]};
                const float fFade = math::smoothstep(-0.20f, 0.25f, math::vdot(pin2, negB));
                if (fFade > 0.02f) {
                    float qCup[4];
                    math::shortestArcQuat(pin2, negB, qCup);
                    const float ang = 2.0f * std::acos(std::clamp(std::fabs(qCup[3]), 0.0f, 1.0f));
                    if (ang > 1e-4f) {
                        const float t = std::min(1.0f, maxCupRad / ang) * (0.80f * intent.wBreastCup * fFade);
                        float qStep[4], qComb[4];
                        qmath::slerp(idQ, qCup, t, qStep);
                        math::qmul(qStep, qHandDelta, qComb);
                        qmath::normalize(qComb);
                        std::memcpy(qHandDelta, qComb, 16);
                    }
                }
            }
        }

        // Helper: Hard Unilateral Anisotropic SDF Anti-Clipping (Forearm, Heel, Palm, Radial/Ulnar MCP)
        // Uses up to 6 Gauss-Seidel passes with anti-sandwich lateral escape, thin-limb damping,
        // and reach-sphere tangential/retract escape!
        auto runHandAntiClip = [&](int maxIters) {
            const float maxR = (armLen[side][0] + armLen[side][1]) * 0.985f;
            for (int iter = 0; iter < maxIters; ++iter) {
                float pPalm[3], pMcp[3], pRad[3], pUln[3], palmInW[3];
                evalHandPoints(curHa, qHandDelta, pPalm, pMcp, pRad, pUln, palmInW);

                float pushHa[3] = {0.0f, 0.0f, 0.0f};
                float pushEl[3] = {0.0f, 0.0f, 0.0f};
                float maxHandPen = 0.0f;
                float topPen[2] = {0.0f, 0.0f};
                float topDir[2][3] = {{0,0,0}, {0,0,0}};
                uint8_t topZone[2] = {0, 0};

                const float* handPts[4] = {curHa, pPalm, pRad, pUln};
                const float  handRad[4] = {rHeel, rPalm, rMcp, rMcp};

                for (int bi = 0; bi < localCount; ++bi) {
                    const bool isSelf    = (bi == 0);
                    const bool skipPubis = isShaftHand[side] && isMaleActor[bi];

                    // 3a) Hand landmarks: take deepest single penetration against body `bi`
                    //     with anti-tunneling wrist-side gradient protection (prevents pPalm/pRad/pUln
                    //     that poked past a thin limb/torso centerline from pulling the wrist DEEPER in!)
                    float gWrist[3] = {0.0f, 1.0f, 0.0f}, indW = 0.002f;
                    uint8_t zWrist = 0;
                    const float dWrist = gtaSdfs[bi].eval(handPts[0], isSelf, skipPubis, gWrist, &zWrist, &indW);
                    float bestPen = (handRad[0] - 0.45f * indW + 0.0015f) - dWrist;
                    float bestDir[3] = {gWrist[0], gWrist[1], gWrist[2]};
                    uint8_t bestZone = zWrist;
                    if (bestPen < 0.0f) bestPen = 0.0f;

                    for (int li = 1; li < 4; ++li) {
                        float g[3], ind = 0.002f;
                        uint8_t z = 0;
                        const float d = gtaSdfs[bi].eval(handPts[li], isSelf, skipPubis, g, &z, &ind);
                        const float pen = (handRad[li] - 0.45f * ind + 0.0015f) - d;
                        // Anti-tunneling guard for thin limbs/breasts ONLY — NEVER trigger on massive convex
                        // torsos/thighs where the wrist simply sits further out and the fingertips/MCP sit on
                        // the curved side (triggering there would freeze the push into the wrong direction!).
                        // Also NEVER trigger on ZONE_BREAST when wrist is already > 15mm clear: a hand cupping
                        // the underside/side of a breast has palm/MCP touching the curved inner slope while the
                        // wrist sits outside — keeping `gWrist` would push along the wrong side of the sphere!
                        const bool isThinLimb = (z == sdf::ZONE_ARM || z == sdf::ZONE_CALF);
                        if (pen > bestPen) {
                            bestPen  = pen;
                            bestZone = z;
                            if (isThinLimb && dWrist > d + 0.010f && math::vdot(g, gWrist) < 0.0f) {
                                bestDir[0] = gWrist[0]; bestDir[1] = gWrist[1]; bestDir[2] = gWrist[2];
                            } else {
                                bestDir[0] = g[0]; bestDir[1] = g[1]; bestDir[2] = g[2];
                            }
                        }
                    }
                    if (bestPen > 0.0005f) {
                        maxHandPen = std::max(maxHandPen, bestPen);
                        if (bestPen > topPen[0]) {
                            topPen[1] = topPen[0]; topZone[1] = topZone[0]; std::memcpy(topDir[1], topDir[0], 12);
                            topPen[0] = bestPen;   topZone[0] = bestZone;   std::memcpy(topDir[0], bestDir, 12);
                        } else if (bestPen > topPen[1]) {
                            topPen[1] = bestPen;   topZone[1] = bestZone;   std::memcpy(topDir[1], bestDir, 12);
                        }
                        if (topPen[0] > 0.003f && topPen[1] > 0.003f &&
                            (topZone[0] == sdf::ZONE_BREAST || topZone[1] == sdf::ZONE_BREAST)) {
                            pinchInvolvesBreast = true;
                        }
                        // Progressive damping on later iterations kills any 2-cycle oscillation cleanly!
                        const float damp = (iter >= 3) ? 0.65f : ((bestZone == sdf::ZONE_ARM || bestZone == sdf::ZONE_CALF) && bestPen > 0.025f ? 0.80f : 1.0f);
                        const float mag = std::min(0.110f, bestPen * damp);
                        const float haMul = isShaftHand[side] ? 0.85f : 1.0f;
                        for (int d = 0; d < 3; ++d) pushHa[d] += bestDir[d] * mag * haMul;
                    }
                }

                // 3a-shaft) For NON-gripping passing hands, keep heel/palm/knuckles outside every live erect penis shaft!
                //           (Gripping hands are already adapted with author-preserving radial palm relief in shaft_ik.h!)
                if (!isShaftHand[side] && shaftCols && shaftColCount > 0) {
                    float qHandTotS[4], vM2[3], vM3[3];
                    math::qmul(qHandDelta, qHandAuthScene, qHandTotS);
                    qmath::normalize(qHandTotS);
                    math::qrot(qHandTotS, handRig.mcpOff[side][2], vM2);
                    math::qrot(qHandTotS, handRig.mcpOff[side][3], vM3);
                    const float pMidK[3]  = {curHa[0] + vM2[0] * S, curHa[1] + vM2[1] * S, curHa[2] + vM2[2] * S};
                    const float pRingK[3] = {curHa[0] + vM3[0] * S, curHa[1] + vM3[1] * S, curHa[2] + vM3[2] * S};
                    const float* sPts[6] = {curHa, pPalm, pRad, pMidK, pRingK, pUln};
                    const float  sRad[6] = {rHeel, rPalm, rMcp, rMcp, rMcp, rMcp};
                    for (int si = 0; si < shaftColCount; ++si) {
                        if (!shaftCols[si].valid) continue;
                        float worstSPen = 0.0f;
                        float worstSDir[3] = {0.0f, 1.0f, 0.0f};
                        for (int li = 0; li < 6; ++li) {
                            float gS[3];
                            const float dS = shaftCols[si].evalPoint(sPts[li], gS);
                            const float penS = (sRad[li] + 0.0015f * S) - dS;
                            if (penS > worstSPen) {
                                worstSPen = penS;
                                std::memcpy(worstSDir, gS, 12);
                            }
                        }
                        if (worstSPen > 0.0005f) {
                            maxHandPen = std::max(maxHandPen, worstSPen);
                            const float dampS = (iter >= 3) ? 0.70f : 0.90f;
                            const float magS = std::min(0.045f, worstSPen * dampS);
                            for (int d = 0; d < 3; ++d) pushHa[d] += worstSDir[d] * magS;
                        }
                    }
                }

                // Anti-sandwich escape with sticky lateral sign & smooth pinch ramp!
                const float minTopPen = std::min(topPen[0], topPen[1]);
                if (!isShaftHand[side] && minTopPen > 0.003f) {
                    const float sandDot = math::vdot(topDir[0], topDir[1]);
                    if (sandDot < lastAntiSandDot) lastAntiSandDot = sandDot;
                    const float wPinch = math::smoothstep(-0.20f, -0.50f, sandDot) *
                                         math::smoothstep(0.003f, 0.010f, minTopPen);
                    if (wPinch > 0.02f) {
                        const float faDir[3] = {curHa[0] - curEl[0], curHa[1] - curEl[1], curHa[2] - curEl[2]};
                        float esc[3];
                        math::vcross(topDir[0], faDir, esc);
                        if (!math::vnorm(esc)) {
                            const float up[3] = {0.0f, 0.0f, 1.0f};
                            math::vcross(topDir[0], up, esc);
                            math::vnorm(esc);
                        }
                        float probePos[3], probeNeg[3];
                        for (int d = 0; d < 3; ++d) {
                            probePos[d] = curHa[d] + 0.040f * esc[d];
                            probeNeg[d] = curHa[d] - 0.040f * esc[d];
                        }
                        float minPos = 1e9f, minNeg = 1e9f;
                        for (int bi = 0; bi < localCount; ++bi) {
                            minPos = std::min(minPos, gtaSdfs[bi].eval(probePos, bi == 0, false));
                            minNeg = std::min(minNeg, gtaSdfs[bi].eval(probeNeg, bi == 0, false));
                        }
                        float sgn = (minPos >= minNeg) ? 1.0f : -1.0f;
                        if (hTemp) {
                            if (hTemp->stickyLatSign == 0) {
                                hTemp->stickyLatSign = (minPos >= minNeg) ? 1 : -1;
                            } else if (hTemp->stickyLatSign > 0 && minNeg > minPos + 0.008f) {
                                hTemp->stickyLatSign = -1;
                            } else if (hTemp->stickyLatSign < 0 && minPos > minNeg + 0.008f) {
                                hTemp->stickyLatSign = +1;
                            }
                            sgn = static_cast<float>(hTemp->stickyLatSign);
                        }
                        const float escMag = std::min(0.050f, std::max(topPen[0], topPen[1])) * wPinch;
                        for (int d = 0; d < 3; ++d) pushHa[d] += sgn * escMag * esc[d];
                    }
                }

                for (int bi = 0; bi < localCount; ++bi) {
                    const bool isSelf    = (bi == 0);
                    const bool skipPubis = isShaftHand[side] && isMaleActor[bi];

                    // 3b) Forearm 3-point tapered anti-clipping (elbow swings cleanly around body!)
                    //     When a partner body (e.g. straddling thigh) slices across the forearm, test alternative
                    //     elbow swivel angles around the shoulder->wrist axis if linear pole push is trapped!
                    static constexpr float kU[3] = {0.35f, 0.65f, 0.85f};
                    float bestFaPen = 0.0f, bestFaU = 0.5f;
                    float bestFaDir[3] = {0.0f, 0.0f, 0.0f};
                    for (int fi = 0; fi < 3; ++fi) {
                        const float u = kU[fi];
                        const float pt[3] = {
                            curEl[0] + u * (curHa[0] - curEl[0]),
                            curEl[1] + u * (curHa[1] - curEl[1]),
                            curEl[2] + u * (curHa[2] - curEl[2]),
                        };
                        const float rFa = (0.038f * (1.0f - u) + 0.026f * u) * S;
                        float g[3], ind = 0.002f;
                        const float d = gtaSdfs[bi].eval(pt, isSelf, skipPubis, g, nullptr, &ind);
                        const float pen = (rFa - 0.5f * ind) - d;
                        if (pen > bestFaPen) {
                            bestFaPen = pen;
                            bestFaU   = u;
                            bestFaDir[0] = g[0]; bestFaDir[1] = g[1]; bestFaDir[2] = g[2];
                        }
                    }
                    if (bestFaPen > 0.0015f) {
                        const float wFa = math::smoothstep(0.0015f, 0.0060f, bestFaPen);
                        const float mag = std::min(0.115f, bestFaPen) * wFa;
                        const float wHold = std::max(touchHold[side], isShaftHand[side] ? 1.0f : 0.0f);
                        const float kEl = mag * (isSelf ? (1.0f + 0.4f * (1.0f - bestFaU)) : (1.15f - 0.35f * bestFaU));
                        const float wNoHandPen = 1.0f - math::smoothstep(0.0015f, 0.0065f, maxHandPen);
                        float kHa = mag * bestFaU * (isSelf ? 0.50f : 0.85f) * (1.0f - wHold) * wNoHandPen;
                        for (int d = 0; d < 3; ++d) pushEl[d] += bestFaDir[d] * kEl;
                        if (kHa > 0.0005f) {
                            float faHa[3] = {bestFaDir[0] * kHa, bestFaDir[1] * kHa, bestFaDir[2] * kHa};
                            const float pLen = math::vlen(pushHa);
                            if (pLen > 1e-4f) {
                                const float uP[3] = {pushHa[0] / pLen, pushHa[1] / pLen, pushHa[2] / pLen};
                                const float opp = math::vdot(faHa, uP);
                                if (opp < 0.0f) {
                                    for (int d = 0; d < 3; ++d) faHa[d] -= opp * uP[d];
                                }
                            }
                            for (int d = 0; d < 3; ++d) pushHa[d] += faHa[d];
                        }
                    }
                }

                // Warm-started continuous pole-swivel optimization (replaces stateless 10-angle grid & 0.014f cliff!)
                // Uses 5-point local stencil around prevSwivel + 1 parabolic step within [-0.85, +0.85] rad (±49 deg),
                // smooth softplus objective, reach-singularity freeze, and <= 1.8 rad/s (103 deg/s) slew cap!
                if (iter == 1) {
                    const float floorZ = std::min(0.035f, std::min(shUsed[side][2], curHa[2]) - 0.04f);
                    float ax[3] = {curHa[0] - shUsed[side][0], curHa[1] - shUsed[side][1], curHa[2] - shUsed[side][2]};
                    const float shDist = math::vlen(ax);
                    if (shDist > 1e-4f) {
                        const float invD = 1.0f / shDist;
                        ax[0] *= invD; ax[1] *= invD; ax[2] *= invD;
                        const float basePole[3] = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                        const float prevSw = hTemp ? hTemp->swivelRad : 0.0f;

                        auto evalArmSmoothCost = [&](const float elP[3], const float haP[3], float theta, float& outMaxPen) -> float {
                            float cost = 0.0f;
                            outMaxPen = 0.0f;
                            static constexpr float kUS[4] = {0.30f, 0.55f, 0.75f, 0.90f};
                            for (int bi = 0; bi < localCount; ++bi) {
                                const bool isSelf    = (bi == 0);
                                const bool skipPubis = isShaftHand[side] && isMaleActor[bi];
                                for (int fi = 0; fi < 4; ++fi) {
                                    const float u = kUS[fi];
                                    const float pt[3] = {
                                        elP[0] + u * (haP[0] - elP[0]),
                                        elP[1] + u * (haP[1] - elP[1]),
                                        elP[2] + u * (haP[2] - elP[2]),
                                    };
                                    const float rFa = (0.038f * (1.0f - u) + 0.026f * u) * S;
                                    float ind = 0.002f;
                                    const float d = gtaSdfs[bi].eval(pt, isSelf, skipPubis, nullptr, nullptr, &ind);
                                    const float pen = (rFa - 0.5f * ind) - d;
                                    if (pen > outMaxPen) outMaxPen = pen;
                                    const float sp = softplus(0.006f + pen, 0.004f);
                                    cost += sp * sp;
                                }
                                const float uMid[3] = {
                                    0.5f * (shUsed[side][0] + elP[0]),
                                    0.5f * (shUsed[side][1] + elP[1]),
                                    0.5f * (shUsed[side][2] + elP[2]),
                                };
                                const float penU  = (isSelf ? 0.036f : 0.046f) * S - gtaSdfs[bi].eval(uMid, isSelf, skipPubis);
                                const float penEl = (isSelf ? 0.038f : 0.044f) * S - gtaSdfs[bi].eval(elP, isSelf, skipPubis);
                                outMaxPen = std::max(outMaxPen, std::max(penU, penEl));
                                const float spU  = softplus(0.004f + penU, 0.004f);
                                const float spEl = softplus(0.004f + penEl, 0.004f);
                                cost += spU * spU + spEl * spEl;
                            }
                            if (elP[2] < floorZ) {
                                const float fp = (floorZ - elP[2]) * 1.5f;
                                cost += fp * fp;
                            }
                            // Regularize toward author (0) AND temporal smoothness (prevSw)
                            return cost + 0.0008f * theta * theta + 0.0012f * (theta - prevSw) * (theta - prevSw);
                        };

                        float basePen = 0.0f;
                        const float cBase = evalArmSmoothCost(curEl, curHa, 0.0f, basePen);
                        (void)cBase;
                        const float wAct  = math::smoothstep(0.004f, 0.020f, basePen);
                        const float wSing = math::smoothstep(0.97f, 0.88f, shDist / std::max(armLen[side][0] + armLen[side][1], 0.1f));

                        float thetaGoal = 0.0f;
                        if (wAct * wSing > 0.01f) {
                            static constexpr float kDelta[5] = {-0.14f, -0.07f, 0.0f, +0.07f, +0.14f};
                            float ths[5], cs[5];
                            int bestI = 2;
                            for (int i = 0; i < 5; ++i) {
                                ths[i] = std::clamp(prevSw + kDelta[i], -0.85f, +0.85f);
                                float qSw[4], tryPole[3], nEl[3], nHa[3], qU[4], qF[4], mp = 0.0f;
                                qmath::fromAxisAngle(ax, ths[i], qSw);
                                math::qrot(qSw, basePole, tryPole);
                                solveArmFn(shUsed[side], elFkShifted[side], haFkShifted[side],
                                           curHa, armLen[side][0], armLen[side][1], 1.0f, nEl, nHa, qU, qF, tryPole);
                                cs[i] = evalArmSmoothCost(nEl, nHa, ths[i], mp);
                                if (cs[i] < cs[bestI]) bestI = i;
                            }
                            float thBest = ths[bestI];
                            // 1 parabolic refinement step for C1 continuity
                            if (bestI > 0 && bestI < 4) {
                                const float denom = cs[bestI - 1] - 2.0f * cs[bestI] + cs[bestI + 1];
                                if (denom > 1e-8f) {
                                    const float step = 0.5f * (cs[bestI - 1] - cs[bestI + 1]) / denom;
                                    thBest = std::clamp(ths[bestI] + std::clamp(step, -1.0f, 1.0f) * 0.07f, -0.85f, +0.85f);
                                }
                            }
                            thetaGoal = thBest * wAct * wSing;
                        }

                        float newSw = thetaGoal;
                        if (hTemp && stepDt > 1e-4f) {
                            const float dMax = 1.8f * stepDt;  // <= 103 deg/s
                            const float dTh  = std::clamp(expAlpha(stepDt, 0.09f) * (thetaGoal - prevSw), -dMax, +dMax);
                            newSw = std::clamp(prevSw + dTh, -0.85f, +0.85f);
                            hTemp->swivelRad = newSw;
                        } else if (hTemp) {
                            newSw = std::clamp(thetaGoal, -0.85f, +0.85f);
                            hTemp->swivelRad = newSw;
                        }
                        if (std::fabs(newSw) > 0.005f) {
                            float qSw[4], bestPole[3];
                            qmath::fromAxisAngle(ax, newSw, qSw);
                            math::qrot(qSw, basePole, bestPole);
                            applyArmTarget(curHa, bestPole);
                            pushEl[0] *= (1.0f - 0.7f * wAct * wSing);
                            pushEl[1] *= (1.0f - 0.7f * wAct * wSing);
                            pushEl[2] *= (1.0f - 0.7f * wAct * wSing);
                        }
                    }
                }

                const float nh = math::vlen(pushHa);
                const float ne = math::vlen(pushEl);
                if (nh < 0.0005f && ne < 0.0005f) break;
                maxRawPushSeen = std::max(maxRawPushSeen, nh);
                // Soft tanh saturation (no hard cliff!) + progressive damping
                const float satMaxHa = isShaftHand[side] ? 0.045f : ComplianceBudget::kFreeDispSatM;
                softSaturateVec3(pushHa, satMaxHa, pushHa);
                softSaturateVec3(pushEl, 0.065f, pushEl);

                float newHa[3] = {curHa[0] + pushHa[0], curHa[1] + pushHa[1], curHa[2] + pushHa[2]};

                // Reach-sphere escape: if pushing straight out exceeds arm reach maxR, first try tangential slide;
                // if blocked nearly radially (e.g. hand poked into own thigh at full extension), retract toward shoulder!
                if (maxHandPen > 0.003f && maxR > 0.1f) {
                    const float rNew[3] = {newHa[0] - shUsed[side][0], newHa[1] - shUsed[side][1], newHa[2] - shUsed[side][2]};
                    const float lenNew = math::vlen(rNew);
                    if (lenNew > maxR) {
                        const float rCur[3] = {curHa[0] - shUsed[side][0], curHa[1] - shUsed[side][1], curHa[2] - shUsed[side][2]};
                        float uRad[3] = {rCur[0], rCur[1], rCur[2]};
                        if (math::vnorm(uRad)) {
                            const float radDot = math::vdot(pushHa, uRad);
                            float tang[3] = {
                                pushHa[0] - radDot * uRad[0],
                                pushHa[1] - radDot * uRad[1],
                                pushHa[2] - radDot * uRad[2],
                            };
                            const float tLen = math::vlen(tang);
                            const float excess = lenNew - maxR;
                            if (tLen > 0.006f) {
                                const float boost = std::min(0.085f, excess * 1.60f) / tLen;
                                for (int d = 0; d < 3; ++d) newHa[d] += tang[d] * boost;
                            } else if (radDot > 0.005f) {
                                // Blocked straight radially -> probe inward toward shoulder (entry side of limb!)
                                float pIn[3];
                                const float ret = std::min(0.085f, maxHandPen * 1.15f);
                                for (int d = 0; d < 3; ++d) pIn[d] = curHa[d] - uRad[d] * ret;
                                float minIn = 1e9f, minCur = 1e9f;
                                for (int bi = 0; bi < localCount; ++bi) {
                                    minIn  = std::min(minIn,  gtaSdfs[bi].eval(pIn,   bi == 0, false));
                                    minCur = std::min(minCur, gtaSdfs[bi].eval(curHa, bi == 0, false));
                                }
                                if (minIn > minCur + 0.004f) {
                                    std::memcpy(newHa, pIn, 12);
                                }
                            }
                        }
                    }
                }

                // For coordinated shaft-grip hands: strip axial slide along shaftAxis when the body normal is
                // perpendicular to the shaft (prevents pushing one hand into the other hand or lips).
                // When the body wall normal ALIGNS with the shaft axis (e.g. own thigh behind shaft base in
                // AnubsMmfYoke-5/-6), stripping axial relief destroys the escape normal and shoves the fist
                // sideways OFF the shaft (~38mm!). Smoothly release axial slide as |dot(uPush, ax)| rises 0.40->0.75
                // so the fist slides cleanly along the shaft out of the body wall while staying centered on the penis!
                if (isShaftHand[side] && shaftAxis) {
                    const float ax[3] = {shaftAxis[side][0], shaftAxis[side][1], shaftAxis[side][2]};
                    const float pLen = math::vlen(pushHa);
                    const float dAx  = math::vdot(pushHa, ax);
                    const float axAlign = (pLen > 1e-4f) ? (std::fabs(dAx) / pLen) : 0.0f;
                    const float wAxFree = math::smoothstep(0.40f, 0.75f, axAlign);
                    const float stripBase = (maxHandPen > 0.015f) ? 0.65f : 0.90f;
                    const float stripK = stripBase * (1.0f - wAxFree);
                    for (int d = 0; d < 3; ++d) pushHa[d] -= stripK * dAx * ax[d];
                    newHa[0] = curHa[0] + pushHa[0];
                    newHa[1] = curHa[1] + pushHa[1];
                    newHa[2] = curHa[2] + pushHa[2];
                    const float totOff[3] = {newHa[0] - initShaftHa[0], newHa[1] - initShaftHa[1], newHa[2] - initShaftHa[2]};
                    const float totAx = math::vdot(totOff, ax);
                    const float maxAx = (0.012f + 0.036f * wAxFree) * S;
                    if (std::fabs(totAx) > maxAx) {
                        const float excess = totAx - std::clamp(totAx, -maxAx, maxAx);
                        for (int d = 0; d < 3; ++d) newHa[d] -= excess * ax[d];
                    }
                }

                const float pole[3] = {
                    (curEl[0] + pushEl[0]) - shUsed[side][0],
                    (curEl[1] + pushEl[1]) - shUsed[side][1],
                    (curEl[2] + pushEl[2]) - shUsed[side][2],
                };
                applyArmTarget(newHa, pole);

#ifdef OSTIM_HEADLESS_SIM
                if (g_traceHandIk && iter == maxIters - 1 && maxHandPen > 0.015f) {
                    std::printf("    [ANTICLIP STUBBORN s=%d iter=%d] isSh=%d maxPen=%.1fmm top=(%.1f,%.1f) dot=%.2f nh=%.1fmm curHa=(%.3f,%.3f,%.3f)\n",
                                side, iter, (int)isShaftHand[side], maxHandPen*1000.f, topPen[0]*1000.f, topPen[1]*1000.f,
                                math::vdot(topDir[0], topDir[1]), nh*1000.f, curHa[0], curHa[1], curHa[2]);
                }
#endif
            }
        };

        // 3. Micro-stage B: Hard Unilateral Anti-Clipping (shaft hands allow full radial escape, axial locked!)
        runHandAntiClip(5);

        // Enforce forearm-relative anatomical wrist ROM & compute energy-budgeted soft compliance gain g(E)!
        float wristRomSat = 0.0f;
        {
            const int faSlot = (side == 0) ? SLOT_L_FOREARM : SLOT_R_FOREARM;
            float qFaAuth[4], qFaTot[4];
            sdf::sceneSlotQuat(myPose, yawRad, faSlot, qFaAuth);
            math::qmul(ioQFArmScene[side], qFaAuth, qFaTot);
            qmath::normalize(qFaTot);
            wristRomSat = clampWristRom(qFaTot, qHandAuthScene,
                                        handRig.handFwd[side], handRig.palmIn[side], handRig.palmWidthDir[side],
                                        qHandDelta);
        }
        // Re-verify palm/MCP shaft clearance ONLY for non-gripping passing hands (gripping hands use radial palm relief!)
        if (!isShaftHand[side] && shaftCols && shaftColCount > 0) {
            for (int sw = 0; sw < 2; ++sw) {
                float qHandTotS[4], vP[3], vM[4][3];
                math::qmul(qHandDelta, qHandAuthScene, qHandTotS);
                qmath::normalize(qHandTotS);
                math::qrot(qHandTotS, handRig.palmCenter[side], vP);
                for (int f = 1; f <= 4; ++f) math::qrot(qHandTotS, handRig.mcpOff[side][f], vM[f - 1]);
                float pushS[3] = {0.0f, 0.0f, 0.0f};
                float worstPen = 0.0f;
                for (int si = 0; si < shaftColCount; ++si) {
                    if (!shaftCols[si].valid) continue;
                    const float pP[3] = {curHa[0] + vP[0] * S, curHa[1] + vP[1] * S, curHa[2] + vP[2] * S};
                    const float* sPts[6] = {curHa, pP, nullptr, nullptr, nullptr, nullptr};
                    float mPts[4][3];
                    for (int f = 0; f < 4; ++f) {
                        for (int d = 0; d < 3; ++d) mPts[f][d] = curHa[d] + vM[f][d] * S;
                        sPts[f + 2] = mPts[f];
                    }
                    const float sRad[6] = {rHeel, rPalm, rMcp, rMcp, rMcp, rMcp};
                    for (int li = 0; li < 6; ++li) {
                        float gS[3];
                        const float penS = (sRad[li] + 0.0015f * S) - shaftCols[si].evalPoint(sPts[li], gS);
                        if (penS > worstPen) {
                            worstPen = penS;
                            pushS[0] = gS[0] * penS; pushS[1] = gS[1] * penS; pushS[2] = gS[2] * penS;
                        }
                    }
                }
                if (worstPen <= 0.0005f) break;
                const float newHa[3] = {curHa[0] + pushS[0], curHa[1] + pushS[1], curHa[2] + pushS[2]};
                const float pole[3]  = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                applyArmTarget(newHa, pole);
            }
        }
        {
            const float haDisp[3] = {curHa[0] - origArmHa[0], curHa[1] - origArmHa[1], curHa[2] - origArmHa[2]};
            const float uArmAng   = 2.0f * std::acos(std::clamp(std::fabs(ioQUArmScene[side][3]), 0.0f, 1.0f));
            // V7.9: C1-continuous self-clip relief: if authored source wrist was ALREADY buried inside own body
            // (e.g. mp4), smoothly discount that pre-existing depth so ComplianceBudget neither retracts the
            // escaping hand nor oscillates across a hard threshold!
            float effPushLen = std::max(maxRawPushSeen, math::vlen(haDisp));
            if (!isShaftHand[side] && localCount > 0) {
                const float dSelfOrig = gtaSdfs[0].eval(origArmHa, true, false) - rHeel;
                const float selfPen = std::max(0.0f, -dSelfOrig);
                const float relief = std::min(0.045f * S, selfPen * math::smoothstep(0.004f * S, 0.022f * S, selfPen));
                effPushLen = std::max(0.0f, effPushLen - relief);
            }
            const float effAntiSandDot = pinchInvolvesBreast ? (lastAntiSandDot * 0.42f) : lastAntiSandDot;
            lastComplianceGain = computeComplianceGain(effPushLen, uArmAng, wristRomSat, effAntiSandDot);
            // Graceful penetration fallback: if resolving a deep/pinched clash exceeds energy budget,
            // smoothly attenuate the wrist displacement AND wrist orientation twist back toward authored!
            if (lastComplianceGain < 0.98f && !isShaftHand[side]) {
                float gHa[3] = {
                    origArmHa[0] + lastComplianceGain * (curHa[0] - origArmHa[0]),
                    origArmHa[1] + lastComplianceGain * (curHa[1] - origArmHa[1]),
                    origArmHa[2] + lastComplianceGain * (curHa[2] - origArmHa[2]),
                };
                // V9: Never let ComplianceBudget rollback yank the wrist deeper inside a female breast!
                if (localCount > 0 && gtaSdfs[0].hasBreasts()) {
                    float gBr[3] = {0.0f, 1.0f, 0.0f};
                    const float dCur = gtaSdfs[0].evalBreasts(curHa, gBr);
                    const float dNew = gtaSdfs[0].evalBreasts(gHa);
                    if (dNew < dCur - 0.002f && dNew < 0.020f * S) {
                        const float mv[3] = {gHa[0] - curHa[0], gHa[1] - curHa[1], gHa[2] - curHa[2]};
                        const float inDot = math::vdot(mv, gBr);
                        if (inDot < 0.0f) {
                            for (int d = 0; d < 3; ++d) gHa[d] -= inDot * gBr[d];
                        }
                    }
                }
                const float pole[3] = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                applyArmTarget(gHa, pole);
                // V7.9: Also attenuate wrist orientation twist on deeply-clipped/pinched hands so ComplianceBudget
                // never leaves an exaggerated wrist torque twisting an already-clipped hand (fixes mp4 oscillation)!
                if (lastComplianceGain < 0.80f) {
                    const float attGain = pinchInvolvesBreast ? std::max(0.45f, lastComplianceGain) : lastComplianceGain;
                    const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                    float qAtt[4];
                    qmath::slerp(idQ, qHandDelta, attGain, qAtt);
                    qmath::normalize(qAtt);
                    std::memcpy(qHandDelta, qAtt, 16);
                }
            }
        }

        // 4. Micro-stage C: Unified 1-Pass Hierarchical Per-Finger Solver (FIXES Bug B1 double-qHandDelta & B10 cliffs!)
        if (isShaftHand[side]) {
            // V7.3: Gripping shaft hands are finalized cleanly by post-Stage-B radial palm relief +
            // solveSymmetricApertureWrap() in solveActorContactIK (which handles BOTH shaft & body-SDF clearance
            // while strictly preserving natural curved fist PIP >= 22 deg — NEVER overwrite with open-hand SDF!).
        } else {
            // V7.9: Local finger anti-clipping does NOT fight arm pinch budget — keep unilateralScale >= 0.85f
            // so thumb/fingers still clear breasts even when wrist hits chest-vs-breast self-cupping pinch!
            const float fingerUniScale = std::max(0.85f, lastComplianceGain);
            LiveHandDiagHand* diagPtr = outDiag2 ? &outDiag2[side] : nullptr;
            if (diagPtr) {
                *diagPtr = LiveHandDiagHand{};
                diagPtr->valid          = true;
                diagPtr->mode           = static_cast<int>(intent.mode);
                diagPtr->targetBody     = static_cast<int>(intent.targetBody);
                diagPtr->wSnap          = intent.wSnap;
                diagPtr->wBreastCup     = intent.wBreastCup;
                diagPtr->complianceGain = lastComplianceGain;
                diagPtr->antiSandDot    = lastAntiSandDot;
                diagPtr->pinchBreast    = pinchInvolvesBreast;
                diagPtr->maxRawPushMm   = maxRawPushSeen * 1000.0f;
                diagPtr->wristRomSat    = wristRomSat;
                std::memcpy(diagPtr->origArmHa, origArmHa, 12);
                std::memcpy(diagPtr->finalHa,   curHa,     12);
            }
            FingerResidual fRes{};
            solveFingersAgainstSdf(handRig, myPose, side, curHa, qHandDelta,
                                   touchFingerScene[side], hasTouchFingers[side],
                                   yawRad, S, gtaSdfs, localCount, isMaleActor,
                                   intent, false, outQFingerScene[side], &fRes, nullptr,
                                   fingerUniScale,
                                   shaftCols, shaftColCount, diagPtr);

            // V9: Dedicated thumb-on-breast wrist-roll + outward micro-relief when thumb ROM cannot clear a curved breast
            if (fRes.thumbBreastPen > 0.001f && !hasTouchFingers[side]) {
                bool needResolve = false;
                float tAxisB[3] = {fRes.thumbBreastTorque[0], fRes.thumbBreastTorque[1], fRes.thumbBreastTorque[2]};
                const float tMagB = math::vlen(tAxisB);
                if (tMagB > 1e-4f) {
                    const float invMB = 1.0f / tMagB;
                    tAxisB[0] *= invMB; tAxisB[1] *= invMB; tAxisB[2] *= invMB;
                    constexpr float kMaxThumbRoll = 16.0f * (3.14159265358979323846f / 180.0f);
                    const float wRoll = math::smoothstep(0.001f, 0.014f, fRes.thumbBreastPen) * std::max(0.80f, lastComplianceGain);
                    const float rollAng = std::clamp(tMagB * 0.85f, 0.0f, kMaxThumbRoll) * wRoll;
                    if (rollAng > 0.004f) {
                        float qRoll[4], qNewR[4];
                        qmath::fromAxisAngle(tAxisB, rollAng, qRoll);
                        math::qmul(qRoll, qHandDelta, qNewR);
                        qmath::normalize(qNewR);
                        const int faSlot = (side == 0) ? SLOT_L_FOREARM : SLOT_R_FOREARM;
                        float qFaAuth[4], qFaTot[4];
                        sdf::sceneSlotQuat(myPose, yawRad, faSlot, qFaAuth);
                        math::qmul(ioQFArmScene[side], qFaAuth, qFaTot);
                        qmath::normalize(qFaTot);
                        clampWristRom(qFaTot, qHandAuthScene,
                                      handRig.handFwd[side], handRig.palmIn[side], handRig.palmWidthDir[side],
                                      qNewR);
                        std::memcpy(qHandDelta, qNewR, 16);
                        needResolve = true;
                    }
                }
                if (fRes.thumbBreastPen > 0.003f) {
                    const float wOut = math::smoothstep(0.003f, 0.016f, fRes.thumbBreastPen);
                    const float outMag = std::min(0.018f * S, fRes.thumbBreastPen * 0.85f) * wOut;
                    const float newHa[3] = {
                        curHa[0] + fRes.thumbBreastDir[0] * outMag,
                        curHa[1] + fRes.thumbBreastDir[1] * outMag,
                        curHa[2] + fRes.thumbBreastDir[2] * outMag,
                    };
                    const float pole[3] = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                    applyArmTarget(newHa, pole);
                    needResolve = true;
                }
                if (needResolve) {
                    if (diagPtr) std::memcpy(diagPtr->finalHa, curHa, 12);
                    FingerResidual fRes2{};
                    solveFingersAgainstSdf(handRig, myPose, side, curHa, qHandDelta,
                                           touchFingerScene[side], hasTouchFingers[side],
                                           yawRad, S, gtaSdfs, localCount, isMaleActor,
                                           intent, false, outQFingerScene[side], &fRes2, nullptr,
                                           fingerUniScale,
                                           shaftCols, shaftColCount, diagPtr);
                    fRes = fRes2;
                }
            }

            // Replace Step C2/C3 binary accept/reject rollback cliffs with ONE smooth continuous wrist relief
            // (<= 14 deg, weighted by smoothstep(0.004, 0.018, worstPen) * complianceGain)!
            if (fRes.worstPen > 0.004f && !hasTouchFingers[side] && fRes.clipCount > 0) {
                float tAxis[3] = {fRes.torqueSum[0], fRes.torqueSum[1], fRes.torqueSum[2]};
                const float tMag = math::vlen(tAxis);
                if (tMag > 1e-4f) {
                    const float invM = 1.0f / tMag;
                    tAxis[0] *= invM; tAxis[1] *= invM; tAxis[2] *= invM;
                    constexpr float kMaxTiltRelief = 14.0f * (3.14159265358979323846f / 180.0f);
                    const float wRel = math::smoothstep(0.004f, 0.018f, fRes.worstPen) * lastComplianceGain;
                    const float tiltAng = std::clamp((tMag / static_cast<float>(fRes.clipCount)) * 0.65f, 0.0f, kMaxTiltRelief) * wRel;
                    if (tiltAng > 0.004f) {
                        float qRelief[4], qNew[4];
                        qmath::fromAxisAngle(tAxis, tiltAng, qRelief);
                        math::qmul(qRelief, qHandDelta, qNew);
                        qmath::normalize(qNew);
                        const int faSlot = (side == 0) ? SLOT_L_FOREARM : SLOT_R_FOREARM;
                        float qFaAuth[4], qFaTot[4];
                        sdf::sceneSlotQuat(myPose, yawRad, faSlot, qFaAuth);
                        math::qmul(ioQFArmScene[side], qFaAuth, qFaTot);
                        qmath::normalize(qFaTot);
                        clampWristRom(qFaTot, qHandAuthScene,
                                      handRig.handFwd[side], handRig.palmIn[side], handRig.palmWidthDir[side],
                                      qNew);
                        std::memcpy(qHandDelta, qNew, 16);
                        solveFingersAgainstSdf(handRig, myPose, side, curHa, qHandDelta,
                                               touchFingerScene[side], hasTouchFingers[side],
                                               yawRad, S, gtaSdfs, localCount, isMaleActor,
                                               intent, false, outQFingerScene[side], nullptr, nullptr,
                                               fingerUniScale,
                                               shaftCols, shaftColCount, diagPtr);
                    }
                }
            }

            // Step C4: Arched fingertips-only gap closure (smooth ramp)
            if (intent.wMode[MODE_FINGERTIP_ONLY] > 0.25f && !hasTouchFingers[side] &&
                fRes.minTipClrTgt > 0.004f && fRes.minTipClrTgt < 0.085f) {
                const float pull = std::min(0.055f, (fRes.minTipClrTgt - 0.001f) * 0.85f * intent.wSnap * intent.wMode[MODE_FINGERTIP_ONLY]);
                const float newHa[3] = {
                    curHa[0] - fRes.minTipNorm[0] * pull,
                    curHa[1] - fRes.minTipNorm[1] * pull,
                    curHa[2] - fRes.minTipNorm[2] * pull,
                };
                const float pole[3] = {curEl[0] - shUsed[side][0], curEl[1] - shUsed[side][1], curEl[2] - shUsed[side][2]};
                applyArmTarget(newHa, pole);
                if (diagPtr) std::memcpy(diagPtr->finalHa, curHa, 12);
                solveFingersAgainstSdf(handRig, myPose, side, curHa, qHandDelta,
                                       touchFingerScene[side], hasTouchFingers[side],
                                       yawRad, S, gtaSdfs, localCount, isMaleActor,
                                       intent, false, outQFingerScene[side], nullptr, nullptr,
                                       fingerUniScale,
                                       shaftCols, shaftColCount, diagPtr);
            }
        }

        std::memcpy(ioElbow[side], curEl, 12);
        std::memcpy(ioHand[side],  curHa, 12);
        std::memcpy(outQHandScene[side], qHandDelta, 16);

#ifdef OSTIM_HEADLESS_SIM
        if (g_traceHandIk) {
            float pPalm[3], pMcp[3], pRad[3], pUln[3], palmInW[3];
            evalHandPoints(curHa, qHandDelta, pPalm, pMcp, pRad, pUln, palmInW);
            float minH = 1e9f, minP = 1e9f; int minB = -1; uint8_t minZ = 99;
            for (int bi = 0; bi < localCount; ++bi) {
                uint8_t z = 99; float ind = 0.002f;
                float dh = gtaSdfs[bi].eval(curHa, bi == 0, false, nullptr, &z, &ind) - (rHeel - 0.45f * ind);
                float dp = gtaSdfs[bi].eval(pPalm, bi == 0, false, nullptr, nullptr, &ind) - (rPalm - 0.45f * ind);
                if (dh < minH) { minH = dh; minB = bi; minZ = z; }
                if (dp < minP) minP = dp;
            }
            std::printf("  [HAND s=%d] mode=%d tb=%d wSnap=%.2f cSrc(H=%.1f,P=%.1f,M=%.1f)mm gtaClr(H=%.1f,P=%.1f)mm(b=%d,z=%u) ha=(%.3f,%.3f,%.3f) shDist=%.0f/%.0fmm hasTouch=%d\n",
                        side, (int)intent.mode, (int)intent.targetBody, intent.wSnap,
                        intent.cSrcHeel*1000.f, intent.cSrcPalm*1000.f, intent.cSrcMcp*1000.f,
                        minH*1000.f, minP*1000.f, minB, (unsigned)minZ,
                        curHa[0], curHa[1], curHa[2],
                        std::sqrt((curHa[0]-shUsed[side][0])*(curHa[0]-shUsed[side][0]) +
                                  (curHa[1]-shUsed[side][1])*(curHa[1]-shUsed[side][1]) +
                                  (curHa[2]-shUsed[side][2])*(curHa[2]-shUsed[side][2]))*1000.f,
                        (armLen[side][0]+armLen[side][1])*1000.f, (int)hasTouchFingers[side]);
        }
#endif
    }
}

}  // namespace ostim::skel::handik
