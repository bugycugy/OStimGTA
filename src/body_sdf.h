// src/body_sdf.h — Zero-allocation calibrated anisotropic GTA VI & Source Body SDF.
//
// Calibrated ONCE per bound ped in bindActorSkeletonFromBones() strictly from guaranteed part == 0
// base skeleton bones (SKEL_*, BM_*, SEC_*, MH_* — ZERO GM_* garment dependency, works identically
// clothed AND nude!).
//
// Evaluates signed distance Phi(p) and exact analytical outward unit normal grad(Phi) in < 0.5 us
// over 16-18 oriented ellipsoids & tapered capsules (sdRoundCone):
//   Pelvis, L/R Glutes, Waist, Chest, L/R Female Breasts (tracking live breastLift), Head, Chin,
//   L/R Thighs, L/R Calves, L/R UpperArms, L/R Forearms.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ostim::skel::sdf {

enum Zone : uint8_t {
    ZONE_PELVIS = 0,
    ZONE_GLUTE  = 1,
    ZONE_WAIST  = 2,
    ZONE_CHEST  = 3,
    ZONE_BREAST = 4,
    ZONE_HEAD   = 5,
    ZONE_THIGH  = 6,
    ZONE_CALF   = 7,
    ZONE_ARM    = 8,
    ZONE_COUNT  = 9,
};

// Soft-tissue surface indentation allowance (meters): lets palms/fingers seat warmly on fleshy zones
// without visible clipping, while keeping bony/cranial contacts crisp.
static constexpr float kZoneIndent[ZONE_COUNT] = {
    0.0020f,  // ZONE_PELVIS
    0.0040f,  // ZONE_GLUTE
    0.0030f,  // ZONE_WAIST
    0.0020f,  // ZONE_CHEST
    0.0040f,  // ZONE_BREAST
    0.0010f,  // ZONE_HEAD
    0.0030f,  // ZONE_THIGH
    0.0020f,  // ZONE_CALF
    0.0020f,  // ZONE_ARM
};

// Runtime morph, physics-droop, clothing & soft-tissue parameters (plain POD, standalone for sim/runtime).
struct MorphParams {
    float pelvRadSc[3]      = {1.0f, 1.0f, 1.0f};  // [right, fwd, up]
    float gluteRadSc[3]     = {1.0f, 1.0f, 1.0f};
    float waistRadSc[3]     = {1.0f, 1.0f, 1.0f};  // includes OInflation + belly_fat/round + love_handles
    float chestRadSc[3]     = {1.0f, 1.0f, 1.0f};  // includes chest_fat/muscle + back_fat/muscle
    float breastRadSc[2][3] = {{1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}}; // L/R [width, depth, height]
    float headRadSc[3]      = {1.0f, 1.0f, 1.0f};
    float thighRadSc[2]     = {1.0f, 1.0f};
    float calfRadSc[2]      = {1.0f, 1.0f};
    float uArmRadSc[2]      = {1.0f, 1.0f};
    float fArmRadSc[2]      = {1.0f, 1.0f};

    // Unscaled character-space center deltas (morph translation + lift + body_physics droop/spread)
    float pelvDeltaC[3]      = {0.0f, 0.0f, 0.0f};
    float gluteDeltaC[2][3]  = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    float waistDeltaC[3]     = {0.0f, 0.0f, 0.0f};
    float chestDeltaC[3]     = {0.0f, 0.0f, 0.0f};
    float breastDeltaC[2][3] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};

    // Clothing surface thickness (m) & stiffness [0=nude soft, 1=stiff denim/jacket]
    //   0 = upper torso/arms, 1 = lower torso/pelvis/legs, 2 = breasts
    float clothThick[3]   = {0.0f, 0.0f, 0.0f};
    float clothFirm01[3]  = {0.0f, 0.0f, 0.0f};

    float fatSoftness     = 1.0f;    // scales kZoneIndent [0.75..1.60]
    float supine01        = 0.0f;    // supine breast lateral spread/flatten factor
    float rShaftEff       = 0.0185f; // active male shaft radius for gap-aware boobjob squeeze
};

// Bind-time calibrated body surface parameters (unscaled character space, trivially copyable POD).
struct BodySdfRig {
    bool  valid      = false;
    bool  isMale     = false;
    bool  hasBreasts = false;

    float qSpineAlignChar[4]     = {0.0f, 0.0f, 0.0f, 1.0f};  // 0.50x baseline (always baked in bones)
    float qSpineExtraSkyChar[4]  = {0.0f, 0.0f, 0.0f, 1.0f};  // extra +0.50x (applied ONLY for OANIM_RIG_SKYRIM!)

    float pelvCenter[3]    = {0.0f, -0.002f, 0.012f};
    float pelvRad[3]       = {0.156f, 0.088f, 0.098f};
    float gluteCenter[2][3] = {{-0.085f, -0.056f, -0.008f}, {+0.085f, -0.056f, -0.008f}};
    float gluteRad[3]      = {0.086f, 0.082f, 0.090f};

    float waistOff[3]      = {0.0f, 0.026f, 0.0f};
    float waistRad[3]      = {0.124f, 0.086f, 0.112f};

    float chestOff[3]      = {0.0f, 0.056f, -0.015f};
    float chestRad[3]      = {0.142f, 0.098f, 0.125f};

    float breastRelSp2[2][3] = {{-0.095f, 0.103f, 0.080f}, {+0.095f, 0.103f, 0.080f}};
    float breastRelChest[2][3] = {{-0.095f, 0.103f, -0.048f}, {+0.095f, 0.103f, -0.048f}};
    bool  hasBreastRelChest  = false;
    float breastRad[3]       = {0.058f, 0.048f, 0.060f};
    float breastYawRad       = 0.35f;  // outward ribcage wrap yaw (~20 deg)

    float headOff[3]       = {0.0f, 0.015f, 0.065f};
    float headRad[3]       = {0.080f, 0.098f, 0.105f};
    float chinOff[3]       = {0.0f, -0.010f, -0.056f};
    float chinRad[3]       = {0.042f, 0.042f, 0.036f};

    float thighRad[2]      = {0.110f, 0.056f};
    float calfRad[2]       = {0.062f, 0.036f};
    float uArmRad[2]       = {0.054f, 0.044f};
    float fArmRad[2]       = {0.043f, 0.030f};
};

// Calibrate BodySdfRig ONCE in bindActorSkeletonFromBones() from part == 0 base bones.
// getPos(boneName, outChar[3]): bind bone position in actor character space (qBasisInv * bindObjPos).
// bindSp0/bindSp2/bindNeck/bindHead: bind char-space positions matching evalGtaContactFK() at identity pose.
// qSpineAlignChar: character-space spine bind alignment applied to SKEL_Spine0..6.
template <typename GetPos>
inline void buildRig(GetPos&& getPos,
                     bool isMale,
                     const float bindSp0[3],
                     const float bindSp1[3],
                     const float bindSp2[3],
                     const float bindNeck[3],
                     const float bindHead[3],
                     const float qSpineAlignChar[4],
                     BodySdfRig& r) {
    r        = BodySdfRig{};
    r.isMale = isMale;
    std::memcpy(r.qSpineAlignChar, qSpineAlignChar, 16);

    float lTh[3], rTh[3];
    if (!getPos("skel_l_thigh", lTh) || !getPos("skel_r_thigh", rTh)) return;
    const float hip[3] = {
        0.5f * (lTh[0] + rTh[0]),
        0.5f * (lTh[1] + rTh[1]),
        0.5f * (lTh[2] + rTh[2]),
    };
    const float hipSpan = std::fabs(rTh[0] - lTh[0]);
    const float wSc     = std::clamp((hipSpan > 0.05f ? hipSpan : 0.184f) / 0.184f, 0.72f, 1.40f);
    float lSh[3], rSh[3];
    const float shldrSpan = (getPos("skel_l_upperarm", lSh) && getPos("skel_r_upperarm", rSh))
                                ? std::fabs(rSh[0] - lSh[0])
                                : (isMale ? 0.372f : 0.315f) * wSc;
    const float shSc = std::clamp(shldrSpan / (isMale ? 0.372f : 0.315f), 0.72f, 1.45f);

    // 1. Pelvis ellipsoid (calibrated to measured GTA VI GM/BM skin bounds)
    if (isMale) {
        r.pelvCenter[0] = 0.0f;  r.pelvCenter[1] = -0.015f; r.pelvCenter[2] = 0.015f;
        r.pelvRad[0]    = 0.162f * wSc; r.pelvRad[1] = 0.105f; r.pelvRad[2] = 0.105f;
    } else {
        r.pelvCenter[0] = 0.0f;  r.pelvCenter[1] = -0.002f; r.pelvCenter[2] = 0.012f;
        r.pelvRad[0]    = 0.156f * wSc; r.pelvRad[1] = 0.088f; r.pelvRad[2] = 0.098f;
    }
    float bmLPelv[3], bmRPelv[3], bmStomLow[3];
    if (getPos("bm_l_pelvis", bmLPelv) && getPos("bm_r_pelvis", bmRPelv)) {
        const float halfW = 0.5f * std::fabs(bmRPelv[0] - bmLPelv[0]);
        if (halfW > 0.09f && halfW < 0.28f) {
            r.pelvRad[0] = std::clamp(halfW + (isMale ? 0.018f : 0.014f), 0.115f, 0.280f);
        }
    }
    if (getPos("bm_stomach_low", bmStomLow)) {
        const float frontY = bmStomLow[1] - hip[1];
        if (frontY > 0.05f && frontY < 0.28f) {
            const float backY = isMale ? -0.118f : -0.088f;
            r.pelvRad[1]    = std::clamp(0.5f * (frontY - backY), 0.068f, 0.220f);
            r.pelvCenter[1] = frontY - r.pelvRad[1];
        }
    }

    // 2. L/R Glute ellipsoids (anchored behind hip joints; calibrated to BM_L/R_Butt when present)
    if (isMale) {
        r.gluteCenter[0][0] = -0.082f * wSc; r.gluteCenter[0][1] = -0.055f; r.gluteCenter[0][2] = -0.022f;
        r.gluteCenter[1][0] = +0.082f * wSc; r.gluteCenter[1][1] = -0.055f; r.gluteCenter[1][2] = -0.022f;
        r.gluteRad[0] = 0.085f * wSc; r.gluteRad[1] = 0.084f; r.gluteRad[2] = 0.090f;
    } else {
        r.gluteCenter[0][0] = -0.085f * wSc; r.gluteCenter[0][1] = -0.056f; r.gluteCenter[0][2] = -0.008f;
        r.gluteCenter[1][0] = +0.085f * wSc; r.gluteCenter[1][1] = -0.056f; r.gluteCenter[1][2] = -0.008f;
        r.gluteRad[0] = 0.086f * wSc; r.gluteRad[1] = 0.082f; r.gluteRad[2] = 0.090f;
    }
    float bmLButt[3], bmRButt[3];
    if (getPos("bm_l_butt", bmLButt) && getPos("bm_r_butt", bmRButt)) {
        const float halfBW = 0.5f * std::fabs(bmRButt[0] - bmLButt[0]);
        if (halfBW > 0.055f && halfBW < 0.22f) {
            const float relY = 0.5f * (bmLButt[1] + bmRButt[1]) - hip[1];
            const float relZ = 0.5f * (bmLButt[2] + bmRButt[2]) - hip[2];
            r.gluteCenter[0][0] = -halfBW; r.gluteCenter[1][0] = +halfBW;
            r.gluteCenter[0][1] = r.gluteCenter[1][1] = std::clamp(relY + 0.035f, -0.14f, -0.025f);
            r.gluteCenter[0][2] = r.gluteCenter[1][2] = std::clamp(relZ, -0.06f, 0.04f);
            r.gluteRad[0] = std::clamp(halfBW * 0.94f, 0.068f, 0.170f);
        }
    }

    // 3. Lower torso / Waist ellipsoid (calibrated directly from SKEL_Spine0 + SKEL_Spine2 + BM_L/R_Spine2 + BM_Stomach)
    {
        float rawSp0[3], rawSp2[3];
        const bool hasSp0 = getPos("skel_spine0", rawSp0);
        const bool hasSp2 = getPos("skel_spine2", rawSp2);
        const float refWaist[3] = {
            0.45f * bindSp0[0] + 0.55f * bindSp1[0],
            0.45f * bindSp0[1] + 0.55f * bindSp1[1],
            0.45f * bindSp0[2] + 0.55f * bindSp1[2],
        };
        float trueWaist[3] = {refWaist[0], refWaist[1] + (isMale ? 0.036f : 0.026f), refWaist[2]};
        if (hasSp0 && hasSp2) {
            trueWaist[0] = 0.5f * (rawSp0[0] + rawSp2[0]);
            trueWaist[1] = 0.5f * (rawSp0[1] + rawSp2[1]) + (isMale ? 0.036f : 0.026f);
            trueWaist[2] = 0.5f * (rawSp0[2] + rawSp2[2]);
        }
        if (isMale) {
            r.waistRad[0] = 0.158f * shSc; r.waistRad[1] = 0.110f; r.waistRad[2] = 0.118f;
        } else {
            r.waistRad[0] = 0.124f * wSc; r.waistRad[1] = 0.086f; r.waistRad[2] = 0.112f;
        }
        float bmLSp2[3], bmRSp2[3];
        if (getPos("bm_l_spine2", bmLSp2) && getPos("bm_r_spine2", bmRSp2)) {
            const float halfWW = 0.5f * std::fabs(bmRSp2[0] - bmLSp2[0]);
            if (halfWW > 0.06f && halfWW < 0.25f) {
                r.waistRad[0] = std::clamp(halfWW + 0.023f, 0.095f, 0.280f);
            }
        }
        float bmStom[3];
        if (getPos("bm_stomach", bmStom)) {
            const float frontY = bmStom[1] + (isMale ? 0.068f : 0.044f);
            const float backY  = (hasSp0 && hasSp2 ? 0.5f * (rawSp0[1] + rawSp2[1]) : refWaist[1])
                                 + (isMale ? -0.074f : -0.060f);
            if (frontY - backY > 0.12f && frontY - backY < 0.56f) {
                // Allow up to 0.28m radius for pregnant / OInflation / heavy NPC bellies!
                r.waistRad[1] = std::clamp(0.5f * (frontY - backY), 0.068f, 0.280f);
                trueWaist[1]  = frontY - r.waistRad[1];
            }
        }
        for (int d = 0; d < 3; ++d) r.waistOff[d] = trueWaist[d] - refWaist[d];
    }

    // 4. Upper chest / Ribcage ellipsoid (width calibrated from shldrSpan — NOT hipSpan!)
    {
        float rawSp4[3], rawNeck[3];
        const bool hasSp4  = getPos("skel_spine4", rawSp4) || getPos("skel_spine3", rawSp4);
        const bool hasNeck = getPos("skel_neck0", rawNeck);
        const float refChest[3] = {
            0.55f * bindSp2[0] + 0.45f * bindNeck[0],
            0.55f * bindSp2[1] + 0.45f * bindNeck[1],
            0.55f * bindSp2[2] + 0.45f * bindNeck[2],
        };
        float trueChest[3] = {refChest[0], refChest[1] + (isMale ? 0.072f : 0.056f), refChest[2] - 0.015f};
        if (hasSp4 && hasNeck) {
            trueChest[0] = 0.55f * rawSp4[0] + 0.45f * rawNeck[0];
            trueChest[1] = 0.55f * rawSp4[1] + 0.45f * rawNeck[1] + (isMale ? 0.072f : 0.056f);
            trueChest[2] = 0.55f * rawSp4[2] + 0.45f * rawNeck[2] - 0.015f;
        }
        for (int d = 0; d < 3; ++d) r.chestOff[d] = trueChest[d] - refChest[d];
        if (isMale) {
            r.chestRad[0] = 0.175f * shSc; r.chestRad[1] = 0.112f; r.chestRad[2] = 0.130f;
        } else {
            r.chestRad[0] = 0.142f * shSc; r.chestRad[1] = 0.096f; r.chestRad[2] = 0.125f;
        }
        float bmLPec[3], mhStn[3];
        if (hasSp4 && getPos("mh_sternum", mhStn)) {
            const float dY = mhStn[1] - rawSp4[1];
            if (dY > 0.08f && dY < 0.30f) {
                // V9.1: Never let the upper jugular-notch mh_sternum shrink female mid-chest depth below default!
                r.chestRad[1] = std::max(r.chestRad[1], std::clamp(0.55f * dY + 0.018f, 0.078f, 0.220f));
            }
        } else if (hasSp4 && getPos("bm_l_pectoralis", bmLPec)) {
            const float dY = bmLPec[1] - rawSp4[1];
            if (dY > 0.07f && dY < 0.28f) {
                r.chestRad[1] = std::max(r.chestRad[1], std::clamp(0.55f * dY + 0.020f, 0.078f, 0.220f));
            }
        }
    }

    // 5. Female Breasts (calibrated dynamically to actual SEC_Full/Mid_Breast + BM_Top/Bot_Breast span!)
    r.hasBreasts = false;
    if (!isMale) {
        float lMid[3], rMid[3], lFull[3], rFull[3];
        const bool hasL = getPos("sec_l_mid_breast", lMid);
        const bool hasR = getPos("sec_r_mid_breast", rMid);
        if (hasL && hasR) {
            const bool hasLF = getPos("sec_l_full_breast", lFull);
            const bool hasRF = getPos("sec_r_full_breast", rFull);
            float ctr[2][3];
            for (int d = 0; d < 3; ++d) {
                ctr[0][d] = lMid[d];
                ctr[1][d] = rMid[d];
            }
            // Match publishActorWorldSdf() mound center (-0.018m back along breast forward axis from mid-breast apex)
            // and store relative to refChest (0.55*sp2 + 0.45*neck) so supine/arched spines stay within ~2-4mm!
            constexpr float kBrYaw = 0.35f;
            for (int s = 0; s < 2; ++s) {
                const float yawH = 0.5f * (s == 0 ? +kBrYaw : -kBrYaw);
                const float bBack[3] = {std::sin(2.0f * yawH) * 0.018f, -std::cos(2.0f * yawH) * 0.018f, 0.0f};
                for (int d = 0; d < 3; ++d) ctr[s][d] = (s == 0 ? lMid[d] : rMid[d]) + bBack[d];
                for (int d = 0; d < 3; ++d) r.breastRelSp2[s][d] = ctr[s][d] - bindSp2[d];
            }
            const float refCh[3] = {
                0.55f * bindSp2[0] + 0.45f * bindNeck[0],
                0.55f * bindSp2[1] + 0.45f * bindNeck[1],
                0.55f * bindSp2[2] + 0.45f * bindNeck[2],
            };
            float rawSp4B[3], rawNeckB[3];
            const bool hasSp4B  = getPos("skel_spine4", rawSp4B) || getPos("skel_spine3", rawSp4B);
            const bool hasNeckB = getPos("skel_neck0", rawNeckB);
            const float trueRefCh[3] = {
                (hasSp4B && hasNeckB) ? (0.55f * rawSp4B[0] + 0.45f * rawNeckB[0]) : refCh[0],
                (hasSp4B && hasNeckB) ? (0.55f * rawSp4B[1] + 0.45f * rawNeckB[1]) : refCh[1],
                (hasSp4B && hasNeckB) ? (0.55f * rawSp4B[2] + 0.45f * rawNeckB[2]) : refCh[2],
            };
            for (int s = 0; s < 2; ++s) {
                for (int d = 0; d < 3; ++d) r.breastRelChest[s][d] = ctr[s][d] - trueRefCh[d];
            }
            r.hasBreastRelChest = true;
            float projLen = 0.074f;
            if (hasLF && hasRF) {
                const float dl[3] = {lMid[0] - lFull[0], lMid[1] - lFull[1], lMid[2] - lFull[2]};
                const float dr[3] = {rMid[0] - rFull[0], rMid[1] - rFull[1], rMid[2] - rFull[2]};
                const float pAvg  = 0.5f * (math::vlen(dl) + math::vlen(dr));
                if (pAvg > 0.015f && pAvg < 0.25f) projLen = pAvg;
            }
            float vertSpan = 0.112f;
            float bTop[3], bBot[3];
            if (getPos("bm_l_top_breast", bTop) && getPos("bm_l_bot_breast", bBot)) {
                const float vs = std::fabs(bTop[2] - bBot[2]);
                if (vs > 0.04f && vs < 0.30f) vertSpan = vs;
            }
            const float projSc = std::clamp(projLen / 0.074f, 0.50f, 2.00f);
            const float vertSc = std::clamp(vertSpan / 0.112f, 0.55f, 1.90f);
            r.breastRad[0] = 0.065f * projSc;
            r.breastRad[1] = 0.056f * projSc;
            r.breastRad[2] = 0.064f * vertSc;
            r.breastYawRad = 0.35f;  // ~20 deg natural outward wrap around ribcage
            r.hasBreasts   = true;
        }
    }

    // 6. Head & Chin ellipsoids (anchored directly to SKEL_Head & BM_Chin)
    r.headOff[0] = 0.0f; r.headOff[1] = 0.015f; r.headOff[2] = 0.065f;
    r.headRad[0] = 0.080f;
    r.headRad[1] = 0.098f;
    r.headRad[2] = 0.105f;
    r.chinOff[0] = 0.0f; r.chinOff[1] = -0.010f; r.chinOff[2] = -0.056f;
    r.chinRad[0] = 0.042f; r.chinRad[1] = 0.042f; r.chinRad[2] = 0.036f;
    float bmChin[3];
    if (getPos("bm_chin", bmChin)) {
        for (int d = 0; d < 3; ++d) r.chinOff[d] = bmChin[d] - bindHead[d];
    }

    // 7. Tapered limb capsules (matched to live GTA VI skeleton dumps, shoulder-scaled arms!)
    r.thighRad[0] = (isMale ? 0.112f : 0.110f) * wSc;
    r.thighRad[1] = isMale ? 0.062f : 0.056f;
    r.calfRad[0]  = 0.062f * wSc;
    r.calfRad[1]  = 0.036f;
    r.uArmRad[0]  = 0.054f * shSc;
    r.uArmRad[1]  = 0.044f * shSc;
    r.fArmRad[0]  = 0.043f * shSc;
    r.fArmRad[1]  = 0.030f * shSc;

    r.valid = true;
}

struct Prim {
    uint8_t type = 0;  // 0 = Ellipsoid, 1 = TaperedCapsule (sdRoundCone)
    uint8_t zone = 0;
    uint8_t pad[2] = {};
    float   p0[3]   = {};
    float   p1[3]   = {};  // Ellipsoid unused; TaperedCapsule endpoint B
    float   qFwd[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float   qInv[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float   r[3]    = {};  // Ellipsoid: rx, ry, rz; TaperedCapsule: rA, rB, invLen
};

struct FrameBodySdf {
    static constexpr int kMaxPrims = 18;
    int   count = 0;
    int   armStartIdx = -1;
    int   breastStartIdx = -1;  // Index of L/R ZONE_BREAST ellipsoids (count=2) when present, else -1
    bool  isMale = false;
    float pubisReliefMult = 1.0f;
    float zoneIndentEff[ZONE_COUNT] = {
        kZoneIndent[0], kZoneIndent[1], kZoneIndent[2], kZoneIndent[3], kZoneIndent[4],
        kZoneIndent[5], kZoneIndent[6], kZoneIndent[7], kZoneIndent[8]
    };
    Prim  prims[kMaxPrims];

    void clear(bool male) {
        count           = 0;
        armStartIdx     = -1;
        breastStartIdx  = -1;
        isMale          = male;
        pubisReliefMult = 1.0f;
        std::memcpy(zoneIndentEff, kZoneIndent, sizeof(kZoneIndent));
    }

    bool hasBreasts() const { return breastStartIdx >= 0 && breastStartIdx + 2 <= count; }

    // Evaluate signed distance & outward normal strictly against the 2 female ZONE_BREAST ellipsoids.
    float evalBreasts(const float p[3], float outGrad[3] = nullptr, int* outSide = nullptr) const {
        if (!hasBreasts()) return 1e9f;
        float bestD = 1e9f;
        int   bestS = -1;
        float bestG[3] = {0.0f, 1.0f, 0.0f};
        for (int s = 0; s < 2; ++s) {
            const Prim& ep = prims[breastStartIdx + s];
            const float rel[3] = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
            float loc[3];
            math::qrot(ep.qInv, rel, loc);
            const float x0 = loc[0] / ep.r[0], y0 = loc[1] / ep.r[1], z0 = loc[2] / ep.r[2];
            const float k0 = std::sqrt(x0 * x0 + y0 * y0 + z0 * z0);
            const float gx = x0 / ep.r[0], gy = y0 / ep.r[1], gz = z0 / ep.r[2];
            const float k1 = std::sqrt(gx * gx + gy * gy + gz * gz);
            float d = 1e9f, g[3] = {0.0f, 1.0f, 0.0f};
            if (k1 > 1e-6f) {
                d = k0 * (k0 - 1.0f) / k1;
                const float inv = 1.0f / k1;
                const float gLoc[3] = {gx * inv, gy * inv, gz * inv};
                math::qrot(ep.qFwd, gLoc, g);
            } else {
                d = -std::min(ep.r[0], std::min(ep.r[1], ep.r[2]));
                const float fwd[3] = {0.0f, 1.0f, 0.0f};
                math::qrot(ep.qFwd, fwd, g);
            }
            if (d < bestD) {
                bestD = d;
                bestS = s;
                bestG[0] = g[0]; bestG[1] = g[1]; bestG[2] = g[2];
            }
        }
        if (outGrad) { outGrad[0] = bestG[0]; outGrad[1] = bestG[1]; outGrad[2] = bestG[2]; }
        if (outSide) *outSide = bestS;
        return bestD;
    }

    // In-place update of the 4 ZONE_ARM tapered capsules after partner Pass-1/2 Contact IK moves their arms!
    void updateArms(const float lUa[3], const float lFa[3], const float lHa[3],
                    const float rUa[3], const float rFa[3], const float rHa[3]) {
        if (armStartIdx < 0 || armStartIdx + 4 > count) return;
        const float* segA[4] = {lUa, rUa, lFa, rFa};
        const float* segB[4] = {lFa, rFa, lHa, rHa};
        for (int k = 0; k < 4; ++k) {
            Prim& ep = prims[armStartIdx + k];
            const float d[3] = {segB[k][0] - segA[k][0], segB[k][1] - segA[k][1], segB[k][2] - segA[k][2]};
            const float L    = math::vlen(d);
            if (L < 1e-4f) continue;
            std::memcpy(ep.p0, segA[k], 12);
            std::memcpy(ep.p1, segB[k], 12);
            ep.r[2] = 1.0f / L;
        }
    }

    void addEllipsoid(const float ctr[3], const float qChar[4], float rx, float ry, float rz, uint8_t zone) {
        if (count >= kMaxPrims || rx < 1e-4f || ry < 1e-4f || rz < 1e-4f) return;
        Prim& ep = prims[count++];
        ep.type = 0;
        ep.zone = zone;
        std::memcpy(ep.p0, ctr, 12);
        std::memcpy(ep.qFwd, qChar, 16);
        math::qconj(qChar, ep.qInv);
        ep.r[0] = rx; ep.r[1] = ry; ep.r[2] = rz;
    }

    void addTaperedCapsule(const float a[3], const float b[3], float rA, float rB, uint8_t zone) {
        if (count >= kMaxPrims) return;
        const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const float L    = math::vlen(d);
        if (L < 1e-4f) return;
        Prim& ep = prims[count++];
        ep.type = 1;
        ep.zone = zone;
        std::memcpy(ep.p0, a, 12);
        std::memcpy(ep.p1, b, 12);
        ep.r[0] = rA;
        ep.r[1] = rB;
        ep.r[2] = 1.0f / L;
    }

    // Evaluates exact signed distance Phi(p), outward unit gradient outGrad[3], winning zone, and indentation allowance.
    float eval(const float p[3],
               bool skipArms = false,
               bool skipPubisBase = false,
               float outGrad[3] = nullptr,
               uint8_t* outZone = nullptr,
               float* outIndent = nullptr) const {
        float   bestD = 1e9f;
        uint8_t bestZ = 0;
        float   bestG[3] = {0.0f, 1.0f, 0.0f};
        float   primD[kMaxPrims];
        float   primG[kMaxPrims][3];
        int     evalCnt = 0;

        for (int i = 0; i < count; ++i) {
            const Prim& ep = prims[i];
            if (skipArms && ep.zone == ZONE_ARM) continue;

            float d = 1e9f;
            float g[3] = {0.0f, 1.0f, 0.0f};

            if (ep.type == 0) {
                const float rel[3] = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
                float loc[3];
                math::qrot(ep.qInv, rel, loc);
                const float x0 = loc[0] / ep.r[0];
                const float y0 = loc[1] / ep.r[1];
                const float z0 = loc[2] / ep.r[2];
                const float k0 = std::sqrt(x0 * x0 + y0 * y0 + z0 * z0);
                const float gx = x0 / ep.r[0];
                const float gy = y0 / ep.r[1];
                const float gz = z0 / ep.r[2];
                const float k1 = std::sqrt(gx * gx + gy * gy + gz * gz);
                if (k1 > 1e-6f) {
                    d = k0 * (k0 - 1.0f) / k1;
                    const float invK1 = 1.0f / k1;
                    const float gLoc[3] = {gx * invK1, gy * invK1, gz * invK1};
                    math::qrot(ep.qFwd, gLoc, g);
                } else {
                    d = -std::min(ep.r[0], std::min(ep.r[1], ep.r[2]));
                    const float fwd[3] = {0.0f, 1.0f, 0.0f};
                    math::qrot(ep.qFwd, fwd, g);
                }
                // Relief around male pubic base when a partner's hand is gripping the penis shaft (scaled by girth!)
                if (skipPubisBase && isMale && ep.zone == ZONE_PELVIS &&
                    loc[1] > 0.010f && std::fabs(loc[0]) < 0.085f * pubisReliefMult && loc[2] < 0.035f) {
                    d += 0.025f;
                }
            } else {
                const float invL = ep.r[2];
                const float u[3] = {
                    (ep.p1[0] - ep.p0[0]) * invL,
                    (ep.p1[1] - ep.p0[1]) * invL,
                    (ep.p1[2] - ep.p0[2]) * invL,
                };
                const float h = 1.0f / invL;
                const float q[3] = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
                const float y = math::vdot(q, u);
                const float qp[3] = {q[0] - y * u[0], q[1] - y * u[1], q[2] - y * u[2]};
                const float x = math::vlen(qp);
                const float rA = ep.r[0], rB = ep.r[1];
                const float b = std::clamp((rA - rB) * invL, -0.99f, 0.99f);
                const float a = std::sqrt(std::max(0.0f, 1.0f - b * b));
                const float k = -b * x + a * y;
                if (k < 0.0f) {
                    const float l = std::sqrt(x * x + y * y);
                    d = l - rA;
                    if (l > 1e-6f) {
                        const float inv = 1.0f / l;
                        g[0] = q[0] * inv; g[1] = q[1] * inv; g[2] = q[2] * inv;
                    } else {
                        g[0] = -u[0]; g[1] = -u[1]; g[2] = -u[2];
                    }
                } else if (k > a * h) {
                    const float qB[3] = {p[0] - ep.p1[0], p[1] - ep.p1[1], p[2] - ep.p1[2]};
                    const float l = math::vlen(qB);
                    d = l - rB;
                    if (l > 1e-6f) {
                        const float inv = 1.0f / l;
                        g[0] = qB[0] * inv; g[1] = qB[1] * inv; g[2] = qB[2] * inv;
                    } else {
                        g[0] = u[0]; g[1] = u[1]; g[2] = u[2];
                    }
                } else {
                    d = a * x + b * y - rA;
                    if (x > 1e-6f) {
                        const float invX = 1.0f / x;
                        g[0] = a * qp[0] * invX + b * u[0];
                        g[1] = a * qp[1] * invX + b * u[1];
                        g[2] = a * qp[2] * invX + b * u[2];
                    } else {
                        // On centerline: pick any unit vector perpendicular to u
                        const float ax[3] = {(std::fabs(u[1]) < 0.8f) ? 0.0f : 1.0f,
                                             (std::fabs(u[1]) < 0.8f) ? 1.0f : 0.0f, 0.0f};
                        math::vcross(u, ax, g);
                        if (!math::vnorm(g)) { g[0] = 0.0f; g[1] = 1.0f; g[2] = 0.0f; }
                    }
                }
            }

            if (outGrad && evalCnt < kMaxPrims) {
                primD[evalCnt]    = d;
                primG[evalCnt][0] = g[0];
                primG[evalCnt][1] = g[1];
                primG[evalCnt][2] = g[2];
                ++evalCnt;
            }
            if (d < bestD) {
                bestD = d;
                bestZ = ep.zone;
                bestG[0] = g[0]; bestG[1] = g[1]; bestG[2] = g[2];
            }
        }

        if (outGrad) {
            constexpr float kBand = 0.014f;
            float gAcc[3] = {0.0f, 0.0f, 0.0f};
            for (int k = 0; k < evalCnt; ++k) {
                const float gap = primD[k] - bestD;
                if (gap >= kBand) continue;
                if (math::vdot(primG[k], bestG) <= -0.35f) continue;
                const float t = 1.0f - gap / kBand;
                const float w = t * t;
                gAcc[0] += w * primG[k][0];
                gAcc[1] += w * primG[k][1];
                gAcc[2] += w * primG[k][2];
            }
            if (math::vlen(gAcc) >= 0.20f && math::vnorm(gAcc)) {
                outGrad[0] = gAcc[0]; outGrad[1] = gAcc[1]; outGrad[2] = gAcc[2];
            } else {
                outGrad[0] = bestG[0]; outGrad[1] = bestG[1]; outGrad[2] = bestG[2];
            }
        }
        if (outZone) *outZone = bestZ;
        if (outIndent) *outIndent = (bestZ < ZONE_COUNT) ? zoneIndentEff[bestZ] : 0.002f;
        return bestD;
    }
};

// Helper: scene-space slot quaternion = R_z(yawRad) * qSlotChar
template <typename PoseT>
inline void sceneSlotQuat(const PoseT& pose, float yawRad, int slot, float outQ[4]) {
    const float* q = (slot >= 0 && slot < static_cast<int>(PoseT::kSlotCount) && pose.hasSlot[slot] != 0)
                         ? pose.qDelta[slot]
                         : pose.rootRotDelta;
    if (std::fabs(yawRad) > 1e-5f) {
        const float h = 0.5f * yawRad;
        const float qY[4] = {0.0f, 0.0f, std::sin(h), std::cos(h)};
        math::qmul(qY, q, outQ);
        qmath::normalize(outQ);
    } else {
        std::memcpy(outQ, q, 16);
    }
}

// Build live GTA VI FrameBodySdf in shared scene character space from post-BodyIK gtaJoints[25].
template <typename PoseT>
inline void buildGtaFrameSdf(const BodySdfRig& rig,
                             const PoseT& pose,
                             const float gta[25][3],
                             float yawRad,
                             float entityScale,
                             float breastLift,
                             FrameBodySdf& out,
                             float breastSqueeze = 0.0f,
                             const MorphParams* morph = nullptr) {
    const float S = (entityScale > 0.25f) ? entityScale : 1.0f;
    out.clear(rig.isMale);
    if (!rig.valid) return;

    const MorphParams defaultMorph{};
    const MorphParams& m = morph ? *morph : defaultMorph;

    // Soft-tissue indentation allowance modulated by clothing firmness & body fat softness
    const float fatSoft = std::clamp(m.fatSoftness, 0.75f, 1.60f);
    for (int z = 0; z < ZONE_COUNT; ++z) {
        float firm = 0.0f;
        if (z == ZONE_CHEST || z == ZONE_ARM) firm = m.clothFirm01[0];
        else if (z == ZONE_PELVIS || z == ZONE_GLUTE || z == ZONE_WAIST || z == ZONE_THIGH || z == ZONE_CALF) firm = m.clothFirm01[1];
        else if (z == ZONE_BREAST) firm = m.clothFirm01[2];
        out.zoneIndentEff[z] = kZoneIndent[z] * (1.0f - 0.75f * std::clamp(firm, 0.0f, 1.0f)) * fatSoft;
    }
    out.pubisReliefMult = std::clamp(m.rShaftEff / 0.0185f, 0.75f, 1.85f);

    float qPelv[4], qSp1[4], qSp2[4], qHead[4], qSp1Eff[4], qSp2Eff[4];
    sceneSlotQuat(pose, yawRad, SLOT_PELVIS, qPelv);
    sceneSlotQuat(pose, yawRad, SLOT_SPINE1, qSp1);
    sceneSlotQuat(pose, yawRad, SLOT_SPINE2, qSp2);
    sceneSlotQuat(pose, yawRad, SLOT_HEAD,   qHead);
    // Live GTA VI SKEL_Spine0..6 carry qAlignSpineChar (+ qSpineExtraSkyChar for Skyrim/Sims4 WW clips) -> 0mm exact match!
    math::qmul(qSp1, rig.qSpineAlignChar, qSp1Eff);
    if (pose.sourceRig == OANIM_RIG_SKYRIM || pose.sourceRig == OANIM_RIG_SIMS4_WW) {
        float tmp[4];
        math::qmul(qSp1Eff, rig.qSpineExtraSkyChar, tmp);
        std::memcpy(qSp1Eff, tmp, 16);
    }
    qmath::normalize(qSp1Eff);
    math::qmul(qSp2, rig.qSpineAlignChar, qSp2Eff);
    if (pose.sourceRig == OANIM_RIG_SKYRIM || pose.sourceRig == OANIM_RIG_SIMS4_WW) {
        float tmp[4];
        math::qmul(qSp2Eff, rig.qSpineExtraSkyChar, tmp);
        std::memcpy(qSp2Eff, tmp, 16);
    }
    qmath::normalize(qSp2Eff);

    const float hip[3] = {
        0.5f * (gta[SLOT_L_THIGH][0] + gta[SLOT_R_THIGH][0]),
        0.5f * (gta[SLOT_L_THIGH][1] + gta[SLOT_R_THIGH][1]),
        0.5f * (gta[SLOT_L_THIGH][2] + gta[SLOT_R_THIGH][2]),
    };

    const float cUp  = m.clothThick[0] * S;
    const float cLow = m.clothThick[1] * S;
    const float cBr  = m.clothThick[2] * S;

    // 1. Pelvis
    {
        const float off[3] = {
            (rig.pelvCenter[0] + m.pelvDeltaC[0]) * S,
            (rig.pelvCenter[1] + m.pelvDeltaC[1]) * S,
            (rig.pelvCenter[2] + m.pelvDeltaC[2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qPelv, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = hip[d] + rw[d];
        out.addEllipsoid(ctr, qPelv,
                         rig.pelvRad[0] * m.pelvRadSc[0] * S + cLow,
                         rig.pelvRad[1] * m.pelvRadSc[1] * S + cLow,
                         rig.pelvRad[2] * m.pelvRadSc[2] * S + cLow, ZONE_PELVIS);
    }
    // 2. L/R Glutes
    for (int s = 0; s < 2; ++s) {
        const float off[3] = {
            (rig.gluteCenter[s][0] + m.gluteDeltaC[s][0]) * S,
            (rig.gluteCenter[s][1] + m.gluteDeltaC[s][1]) * S,
            (rig.gluteCenter[s][2] + m.gluteDeltaC[s][2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qPelv, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = hip[d] + rw[d];
        out.addEllipsoid(ctr, qPelv,
                         rig.gluteRad[0] * m.gluteRadSc[0] * S + cLow,
                         rig.gluteRad[1] * m.gluteRadSc[1] * S + cLow,
                         rig.gluteRad[2] * m.gluteRadSc[2] * S + cLow, ZONE_GLUTE);
    }
    // 3. Waist / Lower Torso (scales up cleanly for OInflation / pregnant / heavy bellies!)
    {
        const float mid[3] = {
            0.45f * gta[SLOT_SPINE0][0] + 0.55f * gta[SLOT_SPINE1][0],
            0.45f * gta[SLOT_SPINE0][1] + 0.55f * gta[SLOT_SPINE1][1],
            0.45f * gta[SLOT_SPINE0][2] + 0.55f * gta[SLOT_SPINE1][2],
        };
        const float off[3] = {
            (rig.waistOff[0] + m.waistDeltaC[0]) * S,
            (rig.waistOff[1] + m.waistDeltaC[1]) * S,
            (rig.waistOff[2] + m.waistDeltaC[2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qSp1Eff, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = mid[d] + rw[d];
        out.addEllipsoid(ctr, qSp1Eff,
                         rig.waistRad[0] * m.waistRadSc[0] * S + cLow,
                         rig.waistRad[1] * m.waistRadSc[1] * S + cLow,
                         rig.waistRad[2] * m.waistRadSc[2] * S + cLow, ZONE_WAIST);
    }
    // 4. Upper Chest / Ribcage
    {
        const float mid[3] = {
            0.55f * gta[SLOT_SPINE2][0] + 0.45f * gta[SLOT_NECK][0],
            0.55f * gta[SLOT_SPINE2][1] + 0.45f * gta[SLOT_NECK][1],
            0.55f * gta[SLOT_SPINE2][2] + 0.45f * gta[SLOT_NECK][2],
        };
        const float off[3] = {
            (rig.chestOff[0] + m.chestDeltaC[0]) * S,
            (rig.chestOff[1] + m.chestDeltaC[1]) * S,
            (rig.chestOff[2] + m.chestDeltaC[2]) * S,
        };
        float rw[3], ctr[3];
        math::qrot(qSp2Eff, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = mid[d] + rw[d];
        out.addEllipsoid(ctr, qSp2Eff,
                         rig.chestRad[0] * m.chestRadSc[0] * S + cUp,
                         rig.chestRad[1] * m.chestRadSc[1] * S + cUp,
                         rig.chestRad[2] * m.chestRadSc[2] * S + cUp, ZONE_CHEST);
    }
    // 5. Female Breasts (morph-scaled, physics-draped, gap- & shaft-radius-aware squeeze, outward ribcage wrap!)
    if (rig.hasBreasts) {
        out.breastStartIdx = out.count;
        const float sup = std::clamp(m.supine01, 0.0f, 1.0f);
        const float rxL = rig.breastRad[0] * m.breastRadSc[0][0] * (1.0f + 0.10f * sup);
        const float rxR = rig.breastRad[0] * m.breastRadSc[1][0] * (1.0f + 0.10f * sup);
        const float effLift = breastLift + 0.35f * breastSqueeze;
        const float liftDy  = 0.005f * std::max(0.0f, effLift) + 0.008f * breastSqueeze;
        const float liftDz  = 0.025f * effLift;
        const float gapSpan = std::fabs(rig.breastRelSp2[0][0] + m.breastDeltaC[0][0]) +
                              std::fabs(rig.breastRelSp2[1][0] + m.breastDeltaC[1][0]);
        const float gapClear = std::max(0.0f, gapSpan - (rxL + rxR) - 1.6f * m.rShaftEff);
        const float sqDxBase = std::clamp(0.45f * gapClear + 0.006f * (0.5f * (rxL + rxR) / 0.058f),
                                          0.003f, 0.026f) * breastSqueeze;
        const float chAnchor[3] = {
            0.55f * gta[SLOT_SPINE2][0] + 0.45f * gta[SLOT_NECK][0],
            0.55f * gta[SLOT_SPINE2][1] + 0.45f * gta[SLOT_NECK][1],
            0.55f * gta[SLOT_SPINE2][2] + 0.45f * gta[SLOT_NECK][2],
        };
        for (int s = 0; s < 2; ++s) {
            const float inSgn = (s == 0) ? +1.0f : -1.0f;
            const float spreadSup = -inSgn * 0.010f * sup;
            const float* baseRel = rig.hasBreastRelChest ? rig.breastRelChest[s] : rig.breastRelSp2[s];
            const float* anchor  = rig.hasBreastRelChest ? chAnchor : gta[SLOT_SPINE2];
            const float off[3] = {
                (baseRel[0] + m.breastDeltaC[s][0] + inSgn * sqDxBase + spreadSup) * S,
                (baseRel[1] + m.breastDeltaC[s][1] + liftDy) * S,
                (baseRel[2] + m.breastDeltaC[s][2] + liftDz) * S,
            };
            float rw[3], ctr[3];
            math::qrot(qSp2Eff, off, rw);
            for (int d = 0; d < 3; ++d) ctr[d] = anchor[d] + rw[d];
            // Natural outward yaw around chest ribcage (+Z char axis)
            const float yawH = 0.5f * (s == 0 ? +rig.breastYawRad : -rig.breastYawRad);
            const float qBY[4] = {0.0f, 0.0f, std::sin(yawH), std::cos(yawH)};
            float qB[4];
            math::qmul(qSp2Eff, qBY, qB);
            qmath::normalize(qB);
            const float rx = rig.breastRad[0] * m.breastRadSc[s][0] * (1.0f + 0.08f * sup) * S + cBr;
            const float ry = rig.breastRad[1] * m.breastRadSc[s][1] * (1.0f - 0.05f * sup) * (1.0f + 0.06f * breastSqueeze) * S + cBr;
            const float rz = rig.breastRad[2] * m.breastRadSc[s][2] * S + cBr;
            out.addEllipsoid(ctr, qB, rx, ry, rz, ZONE_BREAST);
        }
    }
    // 6. Head & Chin
    {
        const float hOff[3] = {rig.headOff[0] * S, rig.headOff[1] * S, rig.headOff[2] * S};
        const float cOff[3] = {rig.chinOff[0] * S, rig.chinOff[1] * S, rig.chinOff[2] * S};
        float hRw[3], cRw[3], hCtr[3], cCtr[3];
        math::qrot(qHead, hOff, hRw);
        math::qrot(qHead, cOff, cRw);
        for (int d = 0; d < 3; ++d) {
            hCtr[d] = gta[SLOT_HEAD][d] + hRw[d];
            cCtr[d] = gta[SLOT_HEAD][d] + cRw[d];
        }
        out.addEllipsoid(hCtr, qHead,
                         rig.headRad[0] * m.headRadSc[0] * S,
                         rig.headRad[1] * m.headRadSc[1] * S,
                         rig.headRad[2] * m.headRadSc[2] * S, ZONE_HEAD);
        out.addEllipsoid(cCtr, qHead,
                         rig.chinRad[0] * m.headRadSc[0] * S,
                         rig.chinRad[1] * m.headRadSc[1] * S,
                         rig.chinRad[2] * m.headRadSc[2] * S, ZONE_HEAD);
    }
    // 7. Tapered Limbs (arms stored last so updateArms() can refresh partner arms post-Pass-2!)
    out.addTaperedCapsule(gta[SLOT_L_THIGH],    gta[SLOT_L_CALF],
                          rig.thighRad[0] * m.thighRadSc[0] * S + cLow, rig.thighRad[1] * m.thighRadSc[0] * S + cLow, ZONE_THIGH);
    out.addTaperedCapsule(gta[SLOT_R_THIGH],    gta[SLOT_R_CALF],
                          rig.thighRad[0] * m.thighRadSc[1] * S + cLow, rig.thighRad[1] * m.thighRadSc[1] * S + cLow, ZONE_THIGH);
    out.addTaperedCapsule(gta[SLOT_L_CALF],     gta[SLOT_L_FOOT],
                          rig.calfRad[0] * m.calfRadSc[0] * S + cLow,   rig.calfRad[1] * m.calfRadSc[0] * S + cLow,   ZONE_CALF);
    out.addTaperedCapsule(gta[SLOT_R_CALF],     gta[SLOT_R_FOOT],
                          rig.calfRad[0] * m.calfRadSc[1] * S + cLow,   rig.calfRad[1] * m.calfRadSc[1] * S + cLow,   ZONE_CALF);
    out.armStartIdx = out.count;
    out.addTaperedCapsule(gta[SLOT_L_UPPERARM], gta[SLOT_L_FOREARM],
                          rig.uArmRad[0] * m.uArmRadSc[0] * S + cUp,    rig.uArmRad[1] * m.uArmRadSc[0] * S + cUp,    ZONE_ARM);
    out.addTaperedCapsule(gta[SLOT_R_UPPERARM], gta[SLOT_R_FOREARM],
                          rig.uArmRad[0] * m.uArmRadSc[1] * S + cUp,    rig.uArmRad[1] * m.uArmRadSc[1] * S + cUp,    ZONE_ARM);
    out.addTaperedCapsule(gta[SLOT_L_FOREARM],  gta[SLOT_L_HAND],
                          rig.fArmRad[0] * m.fArmRadSc[0] * S + cUp,    rig.fArmRad[1] * m.fArmRadSc[0] * S + cUp,    ZONE_ARM);
    out.addTaperedCapsule(gta[SLOT_R_FOREARM],  gta[SLOT_R_HAND],
                          rig.fArmRad[0] * m.fArmRadSc[1] * S + cUp,    rig.fArmRad[1] * m.fArmRadSc[1] * S + cUp,    ZONE_ARM);
}

// Build matching anisotropic SDF on the SOURCE (Skyrim / Sims 4 / VaM) body (in sceneScale-scaled scene space)
// so we can measure exact source heel/palm/tip clearances & surface normals for intent classification!
template <typename PoseT>
inline void buildSourceFrameSdf(const PoseT& pose,
                                const float srcPos[25][3],
                                float posScale,
                                float bodyScale,
                                float yawRad,
                                bool isMale,
                                FrameBodySdf& out) {
    out.clear(isMale);
    const float sc = (bodyScale > 0.25f) ? bodyScale : 1.0f;

    float qPelv[4], qSp1[4], qSp2[4], qHead[4];
    sceneSlotQuat(pose, yawRad, SLOT_PELVIS, qPelv);
    sceneSlotQuat(pose, yawRad, SLOT_SPINE1, qSp1);
    sceneSlotQuat(pose, yawRad, SLOT_SPINE2, qSp2);
    sceneSlotQuat(pose, yawRad, SLOT_HEAD,   qHead);

    auto P = [&](int j, float o[3]) {
        o[0] = srcPos[j][0] * posScale;
        o[1] = srcPos[j][1] * posScale;
        o[2] = srcPos[j][2] * posScale;
    };
    float lTh[3], rTh[3], sp0[3], sp2[3], neck[3], head[3];
    P(SLOT_L_THIGH, lTh); P(SLOT_R_THIGH, rTh);
    P(SLOT_SPINE0, sp0);  P(SLOT_SPINE2, sp2);
    P(SLOT_NECK, neck);   P(SLOT_HEAD, head);
    const float hip[3] = {0.5f * (lTh[0] + rTh[0]), 0.5f * (lTh[1] + rTh[1]), 0.5f * (lTh[2] + rTh[2])};

    // 1. Source Pelvis (Skyrim/CBBE/3BA & Sims 4 front pubis is ~3cm recessed vs GTA -> ry slightly smaller)
    {
        const float off[3] = {0.0f, (isMale ? -0.018f : -0.018f) * sc, 0.015f * sc};
        float rw[3], ctr[3];
        math::qrot(qPelv, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = hip[d] + rw[d];
        out.addEllipsoid(ctr, qPelv, (isMale ? 0.160f : 0.162f) * sc, (isMale ? 0.095f : 0.082f) * sc, 0.100f * sc, ZONE_PELVIS);
    }
    // 2. Source Glutes
    for (int s = 0; s < 2; ++s) {
        const float sx = (s == 0) ? -1.0f : 1.0f;
        const float off[3] = {sx * 0.086f * sc, -0.068f * sc, -0.010f * sc};
        float rw[3], ctr[3];
        math::qrot(qPelv, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = hip[d] + rw[d];
        out.addEllipsoid(ctr, qPelv, 0.086f * sc, 0.085f * sc, 0.090f * sc, ZONE_GLUTE);
    }
    // 3. Source Waist
    {
        const float mid[3] = {0.5f * (sp0[0] + sp2[0]), 0.5f * (sp0[1] + sp2[1]), 0.5f * (sp0[2] + sp2[2])};
        const float off[3] = {0.0f, (isMale ? 0.018f : 0.010f) * sc, 0.0f};
        float rw[3], ctr[3];
        math::qrot(qSp1, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = mid[d] + rw[d];
        out.addEllipsoid(ctr, qSp1, (isMale ? 0.155f : 0.125f) * sc, (isMale ? 0.105f : 0.085f) * sc, 0.115f * sc, ZONE_WAIST);
    }
    // 4. Source Chest
    {
        const float mid[3] = {
            0.55f * sp2[0] + 0.45f * neck[0],
            0.55f * sp2[1] + 0.45f * neck[1],
            0.55f * sp2[2] + 0.45f * neck[2],
        };
        const float off[3] = {0.0f, (isMale ? 0.032f : 0.025f) * sc, -0.010f * sc};
        float rw[3], ctr[3];
        math::qrot(qSp2, off, rw);
        for (int d = 0; d < 3; ++d) ctr[d] = mid[d] + rw[d];
        out.addEllipsoid(ctr, qSp2, (isMale ? 0.172f : 0.140f) * sc, (isMale ? 0.110f : 0.095f) * sc, 0.125f * sc, ZONE_CHEST);
    }
    // 5. Source Female Breasts (CBBE/3BA standard breast mound relative to Spine2)
    if (!isMale) {
        out.breastStartIdx = out.count;
        for (int s = 0; s < 2; ++s) {
            const float sx = (s == 0) ? -1.0f : 1.0f;
            const float off[3] = {sx * 0.092f * sc, 0.108f * sc, 0.110f * sc};
            float rw[3], ctr[3];
            math::qrot(qSp2, off, rw);
            for (int d = 0; d < 3; ++d) ctr[d] = sp2[d] + rw[d];
            out.addEllipsoid(ctr, qSp2, 0.072f * sc, 0.068f * sc, 0.068f * sc, ZONE_BREAST);
        }
    }
    // 6. Source Head & Chin
    {
        const float hOff[3] = {0.0f, 0.015f * sc, 0.058f * sc};
        const float cOff[3] = {0.0f, 0.058f * sc, -0.044f * sc};
        float hRw[3], cRw[3], hCtr[3], cCtr[3];
        math::qrot(qHead, hOff, hRw);
        math::qrot(qHead, cOff, cRw);
        for (int d = 0; d < 3; ++d) { hCtr[d] = head[d] + hRw[d]; cCtr[d] = head[d] + cRw[d]; }
        out.addEllipsoid(hCtr, qHead, 0.080f * sc, 0.098f * sc, 0.105f * sc, ZONE_HEAD);
        out.addEllipsoid(cCtr, qHead, 0.052f * sc, 0.046f * sc, 0.040f * sc, ZONE_HEAD);
    }
    // 7. Source Tapered Limbs
    float lCa[3], rCa[3], lFt[3], rFt[3], lUa[3], rUa[3], lFa[3], rFa[3], lHa[3], rHa[3];
    P(SLOT_L_CALF, lCa); P(SLOT_R_CALF, rCa); P(SLOT_L_FOOT, lFt); P(SLOT_R_FOOT, rFt);
    P(SLOT_L_UPPERARM, lUa); P(SLOT_R_UPPERARM, rUa);
    P(SLOT_L_FOREARM, lFa);  P(SLOT_R_FOREARM, rFa);
    P(SLOT_L_HAND, lHa);     P(SLOT_R_HAND, rHa);
    out.addTaperedCapsule(lTh, lCa, (isMale ? 0.105f : 0.108f) * sc, 0.058f * sc, ZONE_THIGH);
    out.addTaperedCapsule(rTh, rCa, (isMale ? 0.105f : 0.108f) * sc, 0.058f * sc, ZONE_THIGH);
    out.addTaperedCapsule(lCa, lFt, 0.058f * sc, 0.036f * sc, ZONE_CALF);
    out.addTaperedCapsule(rCa, rFt, 0.058f * sc, 0.036f * sc, ZONE_CALF);
    out.addTaperedCapsule(lUa, lFa, (isMale ? 0.054f : 0.047f) * sc, 0.040f * sc, ZONE_ARM);
    out.addTaperedCapsule(rUa, rFa, (isMale ? 0.054f : 0.047f) * sc, 0.040f * sc, ZONE_ARM);
    out.addTaperedCapsule(lFa, lHa, (isMale ? 0.042f : 0.037f) * sc, 0.028f * sc, ZONE_ARM);
    out.addTaperedCapsule(rFa, rHa, (isMale ? 0.042f : 0.037f) * sc, 0.028f * sc, ZONE_ARM);
}

}  // namespace ostim::skel::sdf
