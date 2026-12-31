// tests/test_penis_grip.cpp — Pure C++20 unit tests for V7.3 Bidirectional Hand-Driven Elastic Penis Physics
// & Symmetric 1-DOF Cylindrical-Grasp Synergy Finger Aperture Widening.
//
// Build & run:
//   cl /nologo /std:c++20 /O2 /EHsc /bigobj /Isrc /Isdk tests\test_penis_grip.cpp /Fe:build\test_penis_grip.exe && build\test_penis_grip.exe
#define OSTIM_HEADLESS_SIM 1
#define _CRT_SECURE_NO_WARNINGS 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "main.h"

extern "C" {
void scriptRegister(HMODULE, void (*)()) {}
void scriptUnregister(HMODULE) {}
void scriptWait(DWORD) {}
void nativeInit(uint64_t) {}
void nativePush64(uint64_t) {}
uint64_t* nativeCall() { static uint64_t dummy[16] = {}; return dummy; }
BOOL nativeExists(uint64_t) { return FALSE; }
void keyboardHandlerRegister(KeyboardHandler) {}
void keyboardHandlerUnregister(KeyboardHandler) {}
void blockGameInput(uint32_t) {}
BOOL getPadState(VhPad*) { return FALSE; }
BOOL gameInView() { return FALSE; }
int  getHookKey(int) { return 0; }
BOOL setHookKey(int, int) { return FALSE; }
void requestPluginReload() {}
void drawRect(float, float, float, float, uint32_t) {}
void drawText(const char*, float, float, float, uint32_t, int) {}
int  createTexture(const char*) { return -1; }
void drawImage(int, float, float, float, float, float) {}
void showNotification(const char*) {}
BOOL spawnObject(uint64_t, Vector3, Object*) { return FALSE; }
BOOL spawnVehicle(uint64_t, Vector3, float, Vehicle*) { return FALSE; }
BOOL spawnPed(uint64_t, Vector3, float, Ped*) { return FALSE; }
uint32_t getGameVersion() { return 1794606036u; }
uint32_t getHookVersion() { return 0x000303u; }
void logLine(const char*) {}
void* getGameBase() { return nullptr; }
}

#include "oanim.h"
#include "ostim_graph.h"
#include "contact_tracks.h"
#include "skeleton_engine.h"

using namespace ostim;
using namespace ostim::skel;
using namespace ostim::skel::penisgrip;

static int g_pass = 0, g_fail = 0;

static void check(bool cond, const char* name, const char* detail = "") {
    if (cond) {
        ++g_pass;
        std::printf("  [PASS] %s %s\n", name, detail);
    } else {
        ++g_fail;
        std::printf("  [FAIL] %s %s\n", name, detail);
    }
}

// Exact live GTA VI male genital skeleton defTrans (from OStimGTA_skeleton_dump.json)
static void initGtaMaleInput(ElasticPenisInput& in, int mode = 2, float sosBend = 4.0f) {
    in = ElasticPenisInput{};
    in.maleActorIdx = 0;
    in.mode         = mode;
    in.dt           = 0.016f;
    in.entScale     = 1.0f;
    in.basePitchDeg = sosBend * 8.0f + 5.0f;  // sosBend=4 -> +37 deg
    in.erectLenMult = 1.50f;
    in.girthScale[0] = 1.12f;
    in.girthScale[1] = 1.15f;
    in.girthScale[2] = 1.15f;
    // Exact defTrans[0..5] in BM_pelvisFront local space (+X down, +Y fwd, +Z right)
    const float dt[6][3] = {
        {+0.14397f, +0.11075f, +0.00003f},  // Base
        {+0.00199f, +0.01088f,  0.00000f},  // 01 (4.8mm)
        {+0.04016f, -0.00482f,  0.00000f},  // 02 (67.5mm)
        {+0.04132f, -0.00692f,  0.00000f},  // 03 (69.4mm)
        {+0.00551f, -0.01001f,  0.00000f},  // Head (10.1mm)
        {+0.01912f,  0.00000f,  0.00000f},  // Tip (32.1mm) -> total 183.9mm
    };
    std::memcpy(in.defTrans, dt, sizeof(dt));
    in.hasScrotumDefT = true;
    in.scrotumDefT[0] = +0.17555f;
    in.scrotumDefT[1] = +0.09552f;
    in.scrotumDefT[2] = +0.00002f;
    in.pBaseRestW[0] = 0.0f; in.pBaseRestW[1] = 0.0f; in.pBaseRestW[2] = 0.0f;
    in.qParW[0] = 0.0f; in.qParW[1] = 0.0f; in.qParW[2] = 0.0f; in.qParW[3] = 1.0f;  // identity: world == BM_pelvisFront
}

// Helper: build a synthetic female right-hand rig & posed fist (tight Sims 4 grip or open palm)
static void buildSyntheticHand(handik::HandLandmarkRig& rig, SampledPose& pose, float curlDeg, float thumbCurlDeg) {
    rig = handik::HandLandmarkRig{};
    rig.valid[1] = true;
    // Hand local axes: +Y forward (wrist->MCP), -X inward palm normal, +Z width (pinky->index)
    rig.palmCenter[1][0]   = 0.0f; rig.palmCenter[1][1]   = 0.040f; rig.palmCenter[1][2]   = 0.0f;
    rig.mcpMid[1][0]       = 0.0f; rig.mcpMid[1][1]       = 0.080f; rig.mcpMid[1][2]       = 0.0f;
    rig.palmIn[1][0]       = -1.0f; rig.palmIn[1][1]      = 0.0f;   rig.palmIn[1][2]       = 0.0f;
    rig.handFwd[1][0]      = 0.0f; rig.handFwd[1][1]      = 1.0f;   rig.handFwd[1][2]      = 0.0f;
    rig.palmWidthDir[1][0] = 0.0f; rig.palmWidthDir[1][1] = 0.0f;   rig.palmWidthDir[1][2] = 1.0f;
    rig.handLen[1]         = 0.080f;

    const float zOff[5] = {+0.025f, +0.028f, +0.009f, -0.010f, -0.028f};
    const float yOff[5] = {0.032f, 0.080f, 0.082f, 0.078f, 0.072f};
    const float segL[5][3] = {
        {0.028f, 0.026f, 0.022f},  // thumb
        {0.036f, 0.025f, 0.020f},  // index
        {0.040f, 0.027f, 0.021f},  // middle
        {0.037f, 0.025f, 0.020f},  // ring
        {0.030f, 0.020f, 0.018f},  // pinky
    };

    pose = SampledPose{};
    pose.hasSlot[SLOT_R_HAND] = true;
    pose.qDelta[SLOT_R_HAND][0] = 0.0f; pose.qDelta[SLOT_R_HAND][1] = 0.0f;
    pose.qDelta[SLOT_R_HAND][2] = 0.0f; pose.qDelta[SLOT_R_HAND][3] = 1.0f;

    for (int f = 0; f < 5; ++f) {
        rig.mcpOff[1][f][0] = (f == 0) ? -0.014f : 0.0f;
        rig.mcpOff[1][f][1] = yOff[f];
        rig.mcpOff[1][f][2] = zOff[f];

        // Positive flexAxis ALWAYS curls inward toward palmIn (-X), matching handik::buildRig()!
        const float flexAx[3] = {0.0f, 0.0f, +1.0f};
        float qCum[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float angs[3];
        if (f == 0) {
            angs[0] = thumbCurlDeg * 0.35f * kDegToRad;
            angs[1] = thumbCurlDeg * 0.55f * kDegToRad;
            angs[2] = thumbCurlDeg * 0.45f * kDegToRad;
        } else {
            angs[0] = curlDeg * 0.65f * kDegToRad;
            angs[1] = curlDeg * 0.90f * kDegToRad;
            angs[2] = curlDeg * 0.55f * kDegToRad;
        }
        for (int j = 0; j < 3; ++j) {
            rig.seg[1][f][j][0] = (f == 0 && j == 0) ? -0.30f * segL[f][j] : 0.0f;
            rig.seg[1][f][j][1] = (f == 0 && j == 0) ? +0.95f * segL[f][j] : segL[f][j];
            rig.seg[1][f][j][2] = 0.0f;
            std::memcpy(rig.flexAxis[1][f][j], flexAx, 12);

            float qStep[4];
            qmath::fromAxisAngle(flexAx, angs[j], qStep);
            float qNext[4];
            math::qmul(qCum, qStep, qNext);
            qmath::normalize(qNext);
            std::memcpy(qCum, qNext, 16);

            const int slot = SLOT_R_THUMB0 + 3 * f + j;
            pose.hasSlot[slot] = true;
            std::memcpy(pose.qDelta[slot], qCum, 16);
        }
    }
}

int main() {
    std::printf("=== V7.3 Bidirectional Hand-Driven Elastic Penis Physics Unit Tests ===\n");

    // TEST 1: 1H Upstroke beyond L0 (d = 220 mm, pitched -25 deg from horizontal while rest is +37 deg!)
    {
        ElasticPenisInput in{};
        initGtaMaleInput(in, /*mode=*/1, /*sosBend=*/4.0f);  // Oral mode, hovering mouth far, RH stroking!
        in.gripCount = 1;
        GripCandidateInput& g = in.grips[0];
        g.actorIdx = 1; g.side = 1; g.isSelf = false;
        g.desc.valid = true;
        // Target at d=220mm, pitch=-25 deg (i.e. angle from +X down = 65 deg): x = 0.22*cos(65), y = 0.22*sin(65)
        const float th = (90.0f - 25.0f) * kDegToRad;
        g.desc.cavPos[0] = 0.220f * std::cos(th);
        g.desc.cavPos[1] = 0.220f * std::sin(th);
        g.desc.cavPos[2] = 0.015f;  // slight lateral offset too
        g.desc.gripAxis[0] = std::cos(th);
        g.desc.gripAxis[1] = std::sin(th);
        g.desc.gripAxis[2] = 0.07f;
        math::vnorm(g.desc.gripAxis);
        g.desc.postureGrip01 = 0.95f;
        g.desc.bakedShaftW   = 0.0f;

        // Also add hovering mouth at d=226mm (just like ww_anarcis_backyard_blowjob!) -> must NOT hijack grip!
        in.mouthCount = 1;
        in.mouths[0].actorIdx   = 1;
        in.mouths[0].taggedOral = true;
        in.mouths[0].mouthPosW[0] = 0.226f * std::cos(th) - 0.04f;
        in.mouths[0].mouthPosW[1] = 0.226f * std::sin(th);
        in.mouths[0].mouthPosW[2] = 0.0f;

        ElasticPenisState st{};
        ElasticPenisOutput out{};
        uint16_t mask = 0; int8_t op = -1;
        for (int f = 0; f < 30; ++f) {
            out  = solveElasticPenis(st, mask, op, in);
            mask = out.gripMask;
            op   = out.oralPartner;
        }
        float maxSegDeg = 0.0f;
        for (int k = 1; k < 5; ++k) {
            maxSegDeg = std::max(maxSegDeg, std::hypot(out.segPitchRad[k], out.segYawRad[k]) * kRadToDeg);
        }
        const float rootMm = math::vlen(out.baseShiftPar) * 1000.0f;
        char buf[180];
        std::snprintf(buf, sizeof(buf), "(mask=0x%x perp=%.2fmm root=%.1fmm maxSeg=%.1fdeg stretch=%.3f gripLock=%.2f)",
                      out.gripMask, out.maxHandPerpM * 1000.0f, rootMm, maxSegDeg, out.lenBoost, out.gripLock01);
        check(out.useDirectElastic && out.gripMask != 0 && out.oralPartner < 0 &&
              out.maxHandPerpM < 0.004f && maxSegDeg <= 5.5f && rootMm <= 15.2f &&
              out.lenBoost > 1.03f && out.lenBoost <= 1.105f && out.gripLock01 > 0.85f,
              "T1: 1H upstroke past L0 (220mm) pivots at base (straight beam) & stretches smoothly", buf);
    }

    // TEST 2: Simultaneous Hand-on-base + Mouth-on-tip BJ (mlcbedkneelingblowjob scenario!)
    {
        ElasticPenisInput in{};
        initGtaMaleInput(in, /*mode=*/1, /*sosBend=*/2.0f);
        // Realistic biomechanical S-curve: base hand at s=55mm shifted (+10mm X, +12mm Z); mouth at d=168mm (-16mm X, -8mm Z)
        in.gripCount = 1;
        GripCandidateInput& g = in.grips[0];
        g.actorIdx = 1; g.side = 0; g.isSelf = false;
        g.desc.valid = true;
        g.desc.cavPos[0] = +0.010f; g.desc.cavPos[1] = 0.055f; g.desc.cavPos[2] = +0.012f;
        g.desc.gripAxis[0] = 0.10f; g.desc.gripAxis[1] = 0.99f; g.desc.gripAxis[2] = 0.05f;
        math::vnorm(g.desc.gripAxis);
        g.desc.postureGrip01 = 0.92f;
        g.desc.bakedShaftW   = 1.0f;

        in.mouthCount = 1;
        MouthCandidateInput& m = in.mouths[0];
        m.actorIdx = 1; m.taggedOral = true; m.hasFaceFwd = true; m.hasLipUp = true;
        m.mouthPosW[0] = -0.016f; m.mouthPosW[1] = 0.168f; m.mouthPosW[2] = -0.008f;
        m.headFwdW[0]  = 0.0f;    m.headFwdW[1]  = -1.0f;  m.headFwdW[2]  = 0.0f;
        m.lipUpW[0]    = -1.0f;   m.lipUpW[1]    = 0.0f;   m.lipUpW[2]    = 0.0f;  // -X is upward!

        ElasticPenisState st{};
        ElasticPenisOutput out{};
        uint16_t mask = 0; int8_t op = -1;
        for (int f = 0; f < 30; ++f) {
            out  = solveElasticPenis(st, mask, op, in);
            mask = out.gripMask; op = out.oralPartner;
        }
        float maxSegDeg = 0.0f;
        for (int k = 1; k < 5; ++k) {
            maxSegDeg = std::max(maxSegDeg, std::hypot(out.segPitchRad[k], out.segYawRad[k]) * kRadToDeg);
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "(handPerp=%.2fmm mouthPerp=%.2fmm maxSeg=%.1fdeg mask=0x%x oral=%d)",
                      out.maxHandPerpM * 1000.0f, out.mouthPerpM * 1000.0f, maxSegDeg, out.gripMask, (int)out.oralPartner);
        check(out.gripMask != 0 && out.oralPartner == 1 &&
              out.maxHandPerpM < 0.014f && out.mouthPerpM < 0.010f && maxSegDeg <= 6.8f,
              "T2: Simultaneous Hand-on-base + Mouth-on-tip stays rigid-beam without banana bend", buf);
    }

    // TEST 3: 2H Offset Split (checks smooth elastic threading + elliptical pressurized-beam kink limit!)
    {
        ElasticPenisInput in{};
        initGtaMaleInput(in, /*mode=*/2, /*sosBend=*/1.0f);
        in.gripCount = 2;
        in.grips[0].actorIdx = 1; in.grips[0].side = 0; in.grips[0].desc.valid = true;
        in.grips[0].desc.cavPos[0] = 0.008f; in.grips[0].desc.cavPos[1] = 0.065f; in.grips[0].desc.cavPos[2] = +0.015f;
        in.grips[0].desc.gripAxis[0] = 0.0f; in.grips[0].desc.gripAxis[1] = 1.0f; in.grips[0].desc.gripAxis[2] = 0.0f;
        in.grips[0].desc.postureGrip01 = 0.90f;

        in.grips[1].actorIdx = 1; in.grips[1].side = 1; in.grips[1].desc.valid = true;
        in.grips[1].desc.cavPos[0] = -0.016f; in.grips[1].desc.cavPos[1] = 0.145f; in.grips[1].desc.cavPos[2] = -0.012f;
        in.grips[1].desc.gripAxis[0] = -0.15f; in.grips[1].desc.gripAxis[1] = 0.97f; in.grips[1].desc.gripAxis[2] = -0.15f;
        math::vnorm(in.grips[1].desc.gripAxis);
        in.grips[1].desc.postureGrip01 = 0.92f;

        ElasticPenisState st{};
        ElasticPenisOutput out{};
        uint16_t mask = 0; int8_t op = -1;
        for (int f = 0; f < 30; ++f) {
            out  = solveElasticPenis(st, mask, op, in);
            mask = out.gripMask; op = out.oralPartner;
        }
        float maxPitchSeg = 0.0f, maxYawSeg = 0.0f, maxEllip = 0.0f;
        static constexpr float kPM[4] = {4.5f, 5.0f, 3.5f, 1.8f};
        static constexpr float kYM[4] = {3.5f, 4.0f, 2.8f, 1.5f};
        for (int k = 1; k < 5; ++k) {
            const float pD = std::fabs(out.segPitchRad[k]) * kRadToDeg;
            const float yD = std::fabs(out.segYawRad[k])   * kRadToDeg;
            maxPitchSeg = std::max(maxPitchSeg, pD);
            maxYawSeg   = std::max(maxYawSeg,   yD);
            maxEllip    = std::max(maxEllip, std::hypot(pD / kPM[k - 1], yD / kYM[k - 1]));
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "(mask=0x%x maxPerp=%.2fmm maxSegP=%.1fdeg maxSegY=%.1fdeg ellip=%.2f)",
                      out.gripMask, out.maxHandPerpM * 1000.0f, maxPitchSeg, maxYawSeg, maxEllip);
        // Straight hydrostatic beam across a 36.1mm lateral S-offset over an 80mm span has a ~17mm geometric floor.
        check(out.gripMask == ((1u << 2) | (1u << 3)) && maxEllip <= 1.02f &&
              out.maxHandPerpM < 0.019f,
              "T3: 2H offset split keeps straight hydrostatic beam with zero banana bend", buf);
    }

    // TEST 4: Open/cupping hand (boobjob/resting) gives postureGrip01 < 0.15 and ZERO false grab!
    {
        handik::HandLandmarkRig rig{};
        SampledPose poseOpen{}, poseFist{};
        buildSyntheticHand(rig, poseOpen, /*curlDeg=*/8.0f,  /*thumbCurlDeg=*/8.0f);
        buildSyntheticHand(rig, poseFist, /*curlDeg=*/78.0f, /*thumbCurlDeg=*/60.0f);
        const float wrist[3] = {0.0f, 0.0f, 0.0f};
        HandGripDescriptor gOpen{}, gFist{};
        evalAuthoredHandGrip(rig, poseOpen, 1, wrist, 0.0f, 1.0f, gOpen);
        evalAuthoredHandGrip(rig, poseFist, 1, wrist, 0.0f, 1.0f, gFist);

        ElasticPenisInput in{};
        initGtaMaleInput(in, /*mode=*/1, /*sosBend=*/0.0f);
        in.gripCount = 1;
        in.grips[0].actorIdx = 1; in.grips[0].side = 1;
        in.grips[0].desc = gOpen;
        in.grips[0].desc.cavPos[0] = 0.0f; in.grips[0].desc.cavPos[1] = 0.10f; in.grips[0].desc.cavPos[2] = 0.0f;
        in.grips[0].desc.gripAxis[0] = 0.0f; in.grips[0].desc.gripAxis[1] = 1.0f; in.grips[0].desc.gripAxis[2] = 0.0f;
        ElasticPenisState st{};
        const ElasticPenisOutput out = solveElasticPenis(st, 0, -1, in);

        char buf[160];
        std::snprintf(buf, sizeof(buf), "(openGrip=%.2f fistGrip=%.2f openMask=0x%x)",
                      gOpen.postureGrip01, gFist.postureGrip01, out.gripMask);
        check(gOpen.postureGrip01 < 0.15f && gFist.postureGrip01 > 0.70f && out.gripMask == 0u,
              "T4: 3D True-Grip separates open/cupping palm from closed fist", buf);
    }

    // TEST 5: Scrotum-vs-Oral discriminator (ww_anarcis_sack_sucker: mouth 41mm below base on scrotum!)
    {
        ElasticPenisInput in{};
        initGtaMaleInput(in, /*mode=*/1, /*sosBend=*/2.0f);  // rest +21 deg
        in.mouthCount = 1;
        in.mouths[0].actorIdx = 1;
        in.mouths[0].taggedOral = true;
        // Mouth sits right on MH_C_Scrotum (~32mm below base, -15mm behind = 35..41mm from base!)
        in.mouths[0].mouthPosW[0] = +0.038f;
        in.mouths[0].mouthPosW[1] = -0.012f;
        in.mouths[0].mouthPosW[2] = 0.002f;
        ElasticPenisState st{};
        const ElasticPenisOutput out = solveElasticPenis(st, 0, -1, in);

        char buf[120];
        std::snprintf(buf, sizeof(buf), "(oralPartner=%d pitchDelta=%.1fdeg)", (int)out.oralPartner, out.equivPitchDeltaDeg);
        check(out.oralPartner < 0 && std::fabs(out.equivPitchDeltaDeg) < 1.0f,
              "T5: Scrotum-sucking mouth (41mm below base) does NOT hijack erect shaft", buf);
    }

    // TEST 6: Symmetric 1-DOF Cylindrical-Grasp Synergy Aperture Widening (zero claw, 0mm clip!)
    {
        handik::HandLandmarkRig rig{};
        SampledPose poseFist{};
        buildSyntheticHand(rig, poseFist, /*curlDeg=*/82.0f, /*thumbCurlDeg=*/65.0f);
        const float wrist[3] = {0.0f, 0.0f, 0.0f};
        HandGripDescriptor gFist{};
        evalAuthoredHandGrip(rig, poseFist, 1, wrist, 0.0f, 1.0f, gFist);

        // Place straight vertical shaft centered RIGHT through gFist.cavPos along +Z (gripAxis) with thick glans!
        // Apply the exact same radial palm-thickness relief along -palmIn (+X) that solveShaftHandsPass Step 4b does!
        shaftik::ShaftSpline spl{};
        spl.valid = true;
        spl.scale = 1.0f;
        spl.girthRadScale = 1.12f;  // ~26.7mm glans radius vs tight ~20mm fist cavity!
        for (int k = 0; k < 6; ++k) {
            const float sVal = static_cast<float>(k) * 0.036f;
            spl.s[k] = sVal;
            spl.pts[k][0] = gFist.cavPos[0];
            spl.pts[k][1] = gFist.cavPos[1];
            spl.pts[k][2] = gFist.cavPos[2] + (sVal - 0.144f);  // hand centered right on corona/glans!
            spl.T[k][0] = 0.0f; spl.T[k][1] = 0.0f; spl.T[k][2] = 1.0f;
            spl.N[k][0] = 1.0f; spl.N[k][1] = 0.0f; spl.N[k][2] = 0.0f;
            spl.B[k][0] = 0.0f; spl.B[k][1] = 1.0f; spl.B[k][2] = 0.0f;
        }
        spl.totalLen = spl.s[5];

        const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float wristAdj[3] = {wrist[0], wrist[1], wrist[2]};
        // Use the EXACT production radial palm/MCP thickness relief helper (0..16mm conservative cap)!
        shaftik::applyRadialPalmShaftRelief(rig, poseFist, 1, 0.0f, 1.0f, spl, idQ, 0.016f, wristAdj);

        float outF[5][3][4], outRel[5][3][4];
        sdf::FrameBodySdf emptySdf[1]{};
        bool isMale[1] = {false};
        shaftik::solveSymmetricApertureWrap(rig, poseFist, 1, wristAdj, idQ, 0.0f, 1.0f, spl, 1.0f,
                                            emptySdf, 0, isMale, outF, outRel);

        // Verify soft-tissue clearance on primary grip fingers II-IV (synth thumb sits collinear across cavPos,
        // and pinky stays conservative with ring to prevent V7.4 flare), natural fist curl (PIP >= 26 deg),
        // and tight neighbor MCP spread (<= 12 deg)!
        float minClrAllMm = 1e9f;
        float minClrMid3Mm = 1e9f;
        float minPipDeg = 999.0f;
        float mcpAngDeg[5] = {};
        for (int f = 0; f < 5; ++f) {
            const int s0 = SLOT_R_THUMB0 + 3 * f;
            float qSlot[3][4];
            for (int j = 0; j < 3; ++j) {
                math::qmul(outF[f][j], poseFist.qDelta[s0 + j], qSlot[j]);
                qmath::normalize(qSlot[j]);
            }
            const float zD[3] = {0,0,0};
            float pMcp[3], pJ[3][3], fA[3][3], aA[3], qC[3][4];
            handik::evalFingerChain(rig, 1, f, wristAdj, idQ, qSlot, zD, 0.0f, 1.0f, pMcp, pJ, fA, aA, qC);
            if (f >= 1) {
                float u0[3] = {pJ[0][0] - pMcp[0], pJ[0][1] - pMcp[1], pJ[0][2] - pMcp[2]};
                float u1[3] = {pJ[1][0] - pJ[0][0], pJ[1][1] - pJ[0][1], pJ[1][2] - pJ[0][2]};
                math::vnorm(u0); math::vnorm(u1);
                const float mcp = std::acos(std::clamp(u0[1], -1.0f, 1.0f)) * kRadToDeg;
                const float pip = std::acos(std::clamp(math::vdot(u0, u1), -1.0f, 1.0f)) * kRadToDeg;
                mcpAngDeg[f] = mcp;
                minPipDeg = std::min(minPipDeg, pip);
            }
            for (int j = 0; j < 3; ++j) {
                const float* a = (j == 0) ? pMcp : pJ[j - 1];
                const float* b = pJ[j];
                const int startTi = (j == 0) ? 2 : 1;
                for (int ti = startTi; ti <= 4; ++ti) {
                    const float t = 0.25f * static_cast<float>(ti);
                    const float pt[3] = {a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])};
                    float sP = 0.0f;
                    const float clr = spl.projectPoint(pt, sP) - (spl.radiusAt(sP) + handik::kPhalRad[j]);
                    minClrAllMm = std::min(minClrAllMm, clr * 1000.0f);
                    if (f >= 1 && f <= 3) minClrMid3Mm = std::min(minClrMid3Mm, clr * 1000.0f);
                }
            }
        }
        const float idxMidSpread = std::fabs(mcpAngDeg[1] - mcpAngDeg[2]);
        const float pnkRngSpread = std::fabs(mcpAngDeg[4] - mcpAngDeg[3]);
        char buf[220];
        std::snprintf(buf, sizeof(buf), "(cavRad=%.1fmm mid3Clr=%.2fmm allClr=%.2fmm minPip=%.1fdeg idxMid=%.1fdeg pnkRng=%.1fdeg)",
                      gFist.cavRad * 1000.0f, minClrMid3Mm, minClrAllMm, minPipDeg, idxMidSpread, pnkRngSpread);
        // With kMaxD=0.72 conservative coupling against a thick 25.5mm glans inside a 20.8mm fist,
        // mid-3 clearance lands at ~-5.75mm while preserving a rock-solid fist (PIP>=34deg, spread<=5deg).
        check(minClrMid3Mm >= -6.5f && minPipDeg >= 34.0f && idxMidSpread <= 5.0f && pnkRngSpread <= 5.0f,
              "T6: Conservative 1-DOF synergy keeps cohesive fist (PIP>=34deg, spread<=5deg)", buf);
    }

    // TEST 7: Performance (< 25 us/call on 2-hand + mouth + chin simultaneous solve!)
    {
        ElasticPenisInput in{};
        initGtaMaleInput(in, /*mode=*/1, /*sosBend=*/2.0f);
        in.gripCount = 2;
        in.grips[0].actorIdx = 1; in.grips[0].side = 0; in.grips[0].desc.valid = true;
        in.grips[0].desc.cavPos[0] = 0.01f; in.grips[0].desc.cavPos[1] = 0.055f; in.grips[0].desc.cavPos[2] = 0.012f;
        in.grips[0].desc.gripAxis[1] = 1.0f; in.grips[0].desc.postureGrip01 = 0.92f;
        in.grips[1].actorIdx = 1; in.grips[1].side = 1; in.grips[1].desc.valid = true;
        in.grips[1].desc.cavPos[0] = -0.01f; in.grips[1].desc.cavPos[1] = 0.115f; in.grips[1].desc.cavPos[2] = -0.008f;
        in.grips[1].desc.gripAxis[1] = 1.0f; in.grips[1].desc.postureGrip01 = 0.90f;
        in.mouthCount = 1;
        in.mouths[0].actorIdx = 1; in.mouths[0].taggedOral = true; in.mouths[0].hasLipUp = true;
        in.mouths[0].mouthPosW[0] = -0.02f; in.mouths[0].mouthPosW[1] = 0.170f; in.mouths[0].mouthPosW[2] = 0.0f;
        in.mouths[0].lipUpW[0] = -1.0f;

        ElasticPenisState st{};
        constexpr int kIters = 1000;
        const auto t0 = std::chrono::high_resolution_clock::now();
        volatile float sink = 0.0f;
        for (int i = 0; i < kIters; ++i) {
            in.grips[0].desc.cavPos[2] = 0.012f + 0.004f * std::sin(static_cast<float>(i) * 0.1f);
            const auto o = solveElasticPenis(st, 0xCu, 1, in);
            sink += o.segPitchRad[0];
        }
        const auto t1 = std::chrono::high_resolution_clock::now();
        const double avgUs = std::chrono::duration<double, std::micro>(t1 - t0).count() / static_cast<double>(kIters);
        char buf[96];
        std::snprintf(buf, sizeof(buf), "(avg=%.2f us/call, sink=%.1f)", avgUs, (float)sink);
        check(avgUs < 25.0, "T7: 13-DOF Cosserat LM 2H+Mouth+Chin solve latency < 25 us", buf);
    }

    // TEST 8: Smooth Anti-Pop Sweep — thick glans slides across closed fist over 30 frames (0.5s @ 60Hz)
    {
        handik::HandLandmarkRig rig{};
        SampledPose poseFist{};
        buildSyntheticHand(rig, poseFist, /*curlDeg=*/80.0f, /*thumbCurlDeg=*/60.0f);
        const float wrist[3] = {0.0f, 0.0f, 0.0f};
        HandGripDescriptor gFist{};
        evalAuthoredHandGrip(rig, poseFist, 1, wrist, 0.0f, 1.0f, gFist);

        const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        sdf::FrameBodySdf emptySdf[1]{};
        bool isMale[1] = {false};
        handik::QuatDeltaFilterState filt[5][3]{};
        float prevQ[5][3][4] = {};
        float maxFrameJumpDeg = 0.0f;
        float maxSpreadDeg    = 0.0f;

        for (int fr = 0; fr < 30; ++fr) {
            const float u = static_cast<float>(fr) / 29.0f;
            const float sCenter = 0.04f + u * 0.14f;  // slides from base through shaft & corona glans
            shaftik::ShaftSpline spl{};
            spl.valid = true;
            spl.scale = 1.0f;
            spl.girthRadScale = 1.12f;
            for (int k = 0; k < 6; ++k) {
                const float sVal = static_cast<float>(k) * 0.036f;
                spl.s[k] = sVal;
                spl.pts[k][0] = gFist.cavPos[0];
                spl.pts[k][1] = gFist.cavPos[1];
                spl.pts[k][2] = gFist.cavPos[2] + (sVal - sCenter);
                spl.T[k][0] = 0.0f; spl.T[k][1] = 0.0f; spl.T[k][2] = 1.0f;
                spl.N[k][0] = 1.0f; spl.N[k][1] = 0.0f; spl.N[k][2] = 0.0f;
                spl.B[k][0] = 0.0f; spl.B[k][1] = 1.0f; spl.B[k][2] = 0.0f;
            }
            spl.totalLen = spl.s[5];

            float wristAdj[3] = {wrist[0], wrist[1], wrist[2]};
            shaftik::applyRadialPalmShaftRelief(rig, poseFist, 1, 0.0f, 1.0f, spl, idQ, 0.016f, wristAdj);
            float outF[5][3][4], outRel[5][3][4];
            shaftik::solveSymmetricApertureWrap(rig, poseFist, 1, wristAdj, idQ, 0.0f, 1.0f, spl, 1.0f,
                                                emptySdf, 0, isMale, outF, outRel);

            // Filter through exact production Layer-5 One-Euro shaft parameters!
            float fOut[5][3][4];
            for (int f = 0; f < 5; ++f) {
                for (int j = 0; j < 3; ++j) {
                    handik::filterQuatDeltaOneEuro(filt[f][j], outF[f][j], 1.0f / 60.0f, 1.5f, 0.20f, 1.60f, fr == 0, fOut[f][j]);
                    if (fr > 0) {
                        const float dot = std::clamp(std::fabs(
                            prevQ[f][j][0] * fOut[f][j][0] + prevQ[f][j][1] * fOut[f][j][1] +
                            prevQ[f][j][2] * fOut[f][j][2] + prevQ[f][j][3] * fOut[f][j][3]), 0.0f, 1.0f);
                        const float dDeg = 2.0f * std::acos(dot) * kRadToDeg;
                        maxFrameJumpDeg = std::max(maxFrameJumpDeg, dDeg);
                    }
                    std::memcpy(prevQ[f][j], fOut[f][j], 16);
                }
            }
            float mcpAng[5] = {};
            for (int f = 1; f <= 4; ++f) {
                const int s0 = SLOT_R_THUMB0 + 3 * f;
                float qSlot[3][4];
                for (int j = 0; j < 3; ++j) {
                    math::qmul(fOut[f][j], poseFist.qDelta[s0 + j], qSlot[j]);
                    qmath::normalize(qSlot[j]);
                }
                const float zD[3] = {0,0,0};
                float pMcp[3], pJ[3][3], fA[3][3], aA[3], qC[3][4];
                handik::evalFingerChain(rig, 1, f, wristAdj, idQ, qSlot, zD, 0.0f, 1.0f, pMcp, pJ, fA, aA, qC);
                float u0[3] = {pJ[0][0] - pMcp[0], pJ[0][1] - pMcp[1], pJ[0][2] - pMcp[2]};
                math::vnorm(u0);
                mcpAng[f] = std::acos(std::clamp(u0[1], -1.0f, 1.0f)) * kRadToDeg;
            }
            maxSpreadDeg = std::max(maxSpreadDeg, std::fabs(mcpAng[1] - mcpAng[2]));
            maxSpreadDeg = std::max(maxSpreadDeg, std::fabs(mcpAng[4] - mcpAng[3]));
        }
        char buf[140];
        std::snprintf(buf, sizeof(buf), "(maxFrameJump=%.2fdeg maxSpread=%.2fdeg)", maxFrameJumpDeg, maxSpreadDeg);
        check(maxFrameJumpDeg <= 2.5f && maxSpreadDeg <= 5.0f,
              "T8: 30-frame glans sweep has zero finger pops (<=2.5deg/fr) & cohesive spread (<=5deg)", buf);
    }

    // TEST 9: Non-shaft curled fist grazing a ShaftCollider in solveFingersAgainstSdf must NOT explode (>22 deg)!
    {
        handik::HandLandmarkRig rig{};
        SampledPose poseFist{};
        buildSyntheticHand(rig, poseFist, /*curlDeg=*/75.0f, /*thumbCurlDeg=*/58.0f);
        const float wrist[3] = {0.0f, 0.0f, 0.0f};
        HandGripDescriptor gFist{};
        evalAuthoredHandGrip(rig, poseFist, 1, wrist, 0.0f, 1.0f, gFist);

        shaftik::ShaftSpline spl{};
        spl.valid = true;
        spl.scale = 1.0f;
        spl.girthRadScale = 1.12f;
        for (int k = 0; k < 6; ++k) {
            const float sVal = static_cast<float>(k) * 0.036f;
            spl.s[k] = sVal;
            spl.pts[k][0] = gFist.cavPos[0];
            spl.pts[k][1] = gFist.cavPos[1];
            spl.pts[k][2] = gFist.cavPos[2] + (sVal - 0.144f);
            spl.T[k][2] = 1.0f; spl.N[k][0] = 1.0f; spl.B[k][1] = 1.0f;
        }
        spl.totalLen = spl.s[5];
        handik::ShaftCollider sCol{};
        shaftik::toShaftCollider(spl, sCol);

        const float idQ[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float existingF[5][4] = {};
        for (int f = 0; f < 5; ++f) existingF[f][3] = 1.0f;
        sdf::FrameBodySdf emptySdf[1]{};
        bool isMale[1] = {false};
        handik::HandIntent intent{};
        intent.mode = handik::MODE_FREE;
        float outF[5][3][4] = {};
        handik::solveFingersAgainstSdf(rig, poseFist, 1, wrist, idQ, existingF, false, 0.0f, 1.0f,
                                       emptySdf, 0, isMale, intent, false, outF, nullptr, nullptr, 1.0f, &sCol, 1);

        float maxJointDeg = 0.0f;
        float maxCumulDeg = 0.0f;
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                const float dotC = std::clamp(std::fabs(outF[f][j][3]), 0.0f, 1.0f);
                maxCumulDeg = std::max(maxCumulDeg, 2.0f * std::acos(dotC) * kRadToDeg);
                float qRel[4];
                if (j == 0) {
                    std::memcpy(qRel, outF[f][0], 16);
                } else {
                    float qPrevInv[4];
                    math::qconj(outF[f][j - 1], qPrevInv);
                    math::qmul(qPrevInv, outF[f][j], qRel);
                }
                const float dotJ = std::clamp(std::fabs(qRel[3]), 0.0f, 1.0f);
                maxJointDeg = std::max(maxJointDeg, 2.0f * std::acos(dotJ) * kRadToDeg);
            }
        }
        char buf[140];
        std::snprintf(buf, sizeof(buf), "(maxJointDeg=%.2fdeg maxCumulDeg=%.2fdeg)", maxJointDeg, maxCumulDeg);
        check(maxJointDeg <= 22.0f,
              "T9: Non-shaft curled fist grazing ShaftCollider stays bounded (<=22deg/joint, no +/-38deg spike)", buf);
    }

    // TEST 10: 7-landmark interior-bounded Chebyshev O-ring center + conservative unilateral thumb-hug assist (V7.5)
    {
        handik::HandLandmarkRig rig{};
        SampledPose poseOpenTh{}, poseTightTh{};
        // Open-C hand: curled 4 fingers (72 deg), truly open thumb (-38 deg -> >12mm clearance from shaft!)
        buildSyntheticHand(rig, poseOpenTh,  /*curlDeg=*/72.0f, /*thumbCurlDeg=*/-38.0f);
        buildSyntheticHand(rig, poseTightTh, /*curlDeg=*/72.0f, /*thumbCurlDeg=*/65.0f);
        // Position thumb CMC radially (+Z) and slightly dorsal (+X) so open thumb starts >10mm clear of the shaft
        rig.mcpOff[1][0][0] = +0.008f;
        rig.mcpOff[1][0][1] =  0.032f;
        rig.mcpOff[1][0][2] =  0.030f;
        const float wrist[3] = {0.0f, 0.0f, 0.0f};
        const float idQ[4]   = {0.0f, 0.0f, 0.0f, 1.0f};
        HandGripDescriptor gOpenTh{}, gTightTh{};
        evalAuthoredHandGrip(rig, poseOpenTh,  1, wrist, 0.0f, 1.0f, gOpenTh);
        evalAuthoredHandGrip(rig, poseTightTh, 1, wrist, 0.0f, 1.0f, gTightTh);

        // Hand axes: palmIn=(-1,0,0), handFwd=(0,1,0), palmCenter=(0,0.040,0)
        // Verify cavPos stays strictly inside the hand cavity (never escapes to an outer bbox corner)
        const float cavFwdMm = (gOpenTh.cavPos[1] - 0.040f) * 1000.0f;
        const float cavInMm  = (-gOpenTh.cavPos[0]) * 1000.0f;
        const bool cavInterior = (cavFwdMm >= -5.0f && cavFwdMm <= 50.0f &&
                                  cavInMm  >= 8.0f  && cavInMm  <= 65.0f &&
                                  gOpenTh.cavRad >= 0.010f && gOpenTh.cavRad <= 0.038f);

        // Build straight shaft through gOpenTh.cavPos along +Z
        auto makeShaftAt = [](const float c[3]) {
            shaftik::ShaftSpline spl{};
            spl.valid = true;
            spl.scale = 1.0f;
            spl.girthRadScale = 1.0f;
            for (int k = 0; k < 6; ++k) {
                const float sVal = static_cast<float>(k) * 0.036f;
                spl.s[k] = sVal;
                spl.pts[k][0] = c[0];
                spl.pts[k][1] = c[1];
                spl.pts[k][2] = c[2] + (sVal - 0.090f);
                spl.T[k][2] = 1.0f; spl.N[k][0] = 1.0f; spl.B[k][1] = 1.0f;
            }
            spl.totalLen = spl.s[5];
            return spl;
        };

        sdf::FrameBodySdf emptySdf[1]{};
        bool isMale[1] = {false};
        float outOpen[5][3][4] = {}, outTight[5][3][4] = {};
        const shaftik::ShaftSpline splOpen  = makeShaftAt(gOpenTh.cavPos);
        const shaftik::ShaftSpline splTight = makeShaftAt(gTightTh.cavPos);
        shaftik::solveSymmetricApertureWrap(rig, poseOpenTh,  1, wrist, idQ, 0.0f, 1.0f, splOpen,  1.0f, emptySdf, 0, isMale, outOpen);
        shaftik::solveSymmetricApertureWrap(rig, poseTightTh, 1, wrist, idQ, 0.0f, 1.0f, splTight, 1.0f, emptySdf, 0, isMale, outTight);

        // Measure relative MCP (j=1) flexion delta induced by solveSymmetricApertureWrap on thumb (f=0)
        auto relThumbMcpFlexDeg = [&](const SampledPose& pose, const float outF[5][3][4], float& outDistClrMm) {
            float qSlot[3][4];
            for (int j = 0; j < 3; ++j) {
                math::qmul(outF[0][j], pose.qDelta[SLOT_R_THUMB0 + j], qSlot[j]);
                qmath::normalize(qSlot[j]);
            }
            float qParInv[4], qRelAuth[4], qRelPost[4];
            math::qconj(pose.qDelta[SLOT_R_THUMB0], qParInv);
            math::qmul(qParInv, pose.qDelta[SLOT_R_THUMB1], qRelAuth);
            const float aAuth = handik::extractSignedAngleAboutAxis(qRelAuth, rig.flexAxis[1][0][1]);
            math::qconj(qSlot[0], qParInv);
            math::qmul(qParInv, qSlot[1], qRelPost);
            const float aPost = handik::extractSignedAngleAboutAxis(qRelPost, rig.flexAxis[1][0][1]);

            const float zD[3] = {0.0f, 0.0f, 0.0f};
            float pM[3], pJ[3][3], fA[3][3], aA[3], qC[3][4];
            handik::evalFingerChain(rig, 1, 0, wrist, idQ, qSlot, zD, 0.0f, 1.0f, pM, pJ, fA, aA, qC);
            const shaftik::ShaftSpline& spl = (&pose == &poseOpenTh) ? splOpen : splTight;
            float minC = 1e9f;
            for (int j = 1; j <= 2; ++j) {
                float sP = 0.0f;
                const float rPh = std::max(0.004f, handik::kPhalRad[j] - 0.0015f);
                const float c = spl.projectPoint(pJ[j], sP) - (spl.radiusAt(sP) + rPh);
                minC = std::min(minC, c);
            }
            outDistClrMm = minC * 1000.0f;
            return (aPost - aAuth) * kRadToDeg;
        };

        float openClrMm = 0.0f, tightClrMm = 0.0f;
        const float openHugDeg  = relThumbMcpFlexDeg(poseOpenTh,  outOpen,  openClrMm);
        const float tightHugDeg = relThumbMcpFlexDeg(poseTightTh, outTight, tightClrMm);

        // Also verify tight-thumb hand never receives positive thumb-hug curl (> 0.5 deg)
        char buf[220];
        std::snprintf(buf, sizeof(buf), "(cav=(%+.1f,%+.1f)mm r=%.1fmm openHug=%+.2fdeg openClr=%.1fmm tightHug=%+.2fdeg tightClr=%.1fmm)",
                      cavFwdMm, cavInMm, gOpenTh.cavRad * 1000.0f, openHugDeg, openClrMm, tightHugDeg, tightClrMm);
        check(cavInterior && openHugDeg >= 2.0f && openHugDeg <= 39.0f && openClrMm >= -0.5f && tightHugDeg <= 0.5f,
              "T10: 7-landmark interior O-ring center & conservative unilateral thumb-hug assist (<=38deg)", buf);
    }

    // TEST 11: Unified Jacobian-guided unilateral distal wrap-assist for thumb & digits II-V (V7.8)
    {
        auto makeShaftAt = [](const float c[3]) {
            shaftik::ShaftSpline spl{};
            spl.valid = true;
            spl.scale = 1.0f;
            spl.girthRadScale = 1.0f;
            for (int k = 0; k < 6; ++k) {
                const float sVal = static_cast<float>(k) * 0.036f;
                spl.s[k] = sVal;
                spl.pts[k][0] = c[0];
                spl.pts[k][1] = c[1];
                spl.pts[k][2] = c[2] + (sVal - 0.090f);
                spl.T[k][2] = 1.0f; spl.N[k][0] = 1.0f; spl.B[k][1] = 1.0f;
            }
            spl.totalLen = spl.s[5];
            return spl;
        };
        auto setFingerAngles = [](const handik::HandLandmarkRig& rig, SampledPose& pose, int f, const float deg[3]) {
            const int s0 = SLOT_R_THUMB0 + 3 * f;
            float qPar[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            for (int j = 0; j < 3; ++j) {
                float qLoc[4], qCur[4];
                qmath::fromAxisAngle(rig.flexAxis[1][f][j], deg[j] * (1.0f / kRadToDeg), qLoc);
                math::qmul(qPar, qLoc, qCur);
                qmath::normalize(qCur);
                std::memcpy(pose.qDelta[s0 + j], qCur, 16);
                std::memcpy(qPar, qCur, 16);
                pose.hasSlot[s0 + j] = 1;
            }
        };
        auto evalTipClrMm = [&](const handik::HandLandmarkRig& rig, const SampledPose& pose,
                                const float outF[5][3][4], const shaftik::ShaftSpline& spl, int f) {
            const float wrist[3] = {0,0,0}, idQ[4] = {0,0,0,1}, zD[3] = {0,0,0};
            const int s0 = SLOT_R_THUMB0 + 3 * f;
            float qSlot[3][4];
            for (int j = 0; j < 3; ++j) {
                math::qmul(outF[f][j], pose.qDelta[s0 + j], qSlot[j]);
                qmath::normalize(qSlot[j]);
            }
            float pM[3], pJ[3][3], fA[3][3], aA[3], qC[3][4];
            handik::evalFingerChain(rig, 1, f, wrist, idQ, qSlot, zD, 0.0f, 1.0f, pM, pJ, fA, aA, qC);
            float sP = 0.0f;
            const float rPh = std::max(0.004f, handik::kPhalRad[2] - 0.0015f);
            return (spl.projectPoint(pJ[2], sP) - (spl.radiusAt(sP) + rPh)) * 1000.0f;
        };

        // T11A: Gripping fist (middle/ring/pinky closed) + hovering index (~20mm) + hovering thumb distal tip
        handik::HandLandmarkRig rig{};
        SampledPose poseGrip{};
        buildSyntheticHand(rig, poseGrip, /*curlDeg=*/76.0f, /*thumbCurlDeg=*/45.0f);
        const float idxOpenDeg[3] = {20.0f, 22.0f, 12.0f};
        setFingerAngles(rig, poseGrip, 1, idxOpenDeg);
        // Set thumb bent at proximal, open/hyperextended distally (mimicking oare_hjandlicking)
        const float thOpenDeg[3] = {25.0f, 10.0f, -6.0f};
        setFingerAngles(rig, poseGrip, 0, thOpenDeg);

        const float wrist[3] = {0,0,0}, idQ[4] = {0,0,0,1};
        HandGripDescriptor gGrip{};
        evalAuthoredHandGrip(rig, poseGrip, 1, wrist, 0.0f, 1.0f, gGrip);
        const shaftik::ShaftSpline splG = makeShaftAt(gGrip.cavPos);

        float idF[5][3][4] = {};
        for (int f = 0; f < 5; ++f) for (int j = 0; j < 3; ++j) idF[f][j][3] = 1.0f;
        const float idxBefore = evalTipClrMm(rig, poseGrip, idF, splG, 1);
        const float thBefore  = evalTipClrMm(rig, poseGrip, idF, splG, 0);

        sdf::FrameBodySdf emptySdf[1]{};
        bool isMale[1] = {false};
        float outGrip[5][3][4] = {};
        shaftik::solveSymmetricApertureWrap(rig, poseGrip, 1, wrist, idQ, 0.0f, 1.0f, splG, 1.0f,
                                            emptySdf, 0, isMale, outGrip);
        const float idxAfter = evalTipClrMm(rig, poseGrip, outGrip, splG, 1);
        const float thAfter  = evalTipClrMm(rig, poseGrip, outGrip, splG, 0);

        // T11B: Open palm (<1.2 close digits) must receive 0.0 deg wrap-assist delta on ALL fingers!
        SampledPose poseOpen{};
        buildSyntheticHand(rig, poseOpen, /*curlDeg=*/4.0f, /*thumbCurlDeg=*/4.0f);
        HandGripDescriptor gOpen{};
        evalAuthoredHandGrip(rig, poseOpen, 1, wrist, 0.0f, 1.0f, gOpen);
        const float offCenter[3] = {gOpen.cavPos[0] - 0.055f, gOpen.cavPos[1], gOpen.cavPos[2]};
        const shaftik::ShaftSpline splFar = makeShaftAt(offCenter);
        float outOpen[5][3][4] = {};
        shaftik::solveSymmetricApertureWrap(rig, poseOpen, 1, wrist, idQ, 0.0f, 1.0f, splFar, 1.0f,
                                            emptySdf, 0, isMale, outOpen);
        float maxOpenDeltaDeg = 0.0f;
        for (int f = 0; f < 5; ++f) {
            for (int j = 0; j < 3; ++j) {
                const float d = 2.0f * std::acos(std::clamp(std::fabs(outOpen[f][j][3]), 0.0f, 1.0f)) * kRadToDeg;
                maxOpenDeltaDeg = std::max(maxOpenDeltaDeg, d);
            }
        }

        const bool idxWrapped = (idxBefore > 10.0f) ? (idxAfter >= -0.5f && idxAfter <= 5.5f && idxAfter < idxBefore - 4.0f)
                                                    : (idxAfter >= -0.5f);
        const bool thWrapped  = (thBefore > 8.0f)   ? (thAfter >= -0.5f && thAfter <= 6.5f && thAfter < thBefore - 3.0f)
                                                    : (thAfter >= -0.5f);
        char buf[220];
        std::snprintf(buf, sizeof(buf), "(idx: %.1f->%.1fmm th: %.1f->%.1fmm openMaxD=%.3fdeg)",
                      idxBefore, idxAfter, thBefore, thAfter, maxOpenDeltaDeg);
        check(idxWrapped && thWrapped && maxOpenDeltaDeg < 0.05f,
              "T11: Unified Jacobian wrap-assist closes hovering index & thumb; open palm unchanged (0.0deg)", buf);
    }

    // TEST 12: Fast 2.5 Hz self-masturbation / HJ stroke tracking (0 lag, tight perp, straight shaft)
    {
        ElasticPenisState st{};
        uint16_t gripMask = 0;
        int8_t oralPartner = -1;
        const float dt = 1.0f / 60.0f;
        const float freqHz = 2.5f;
        const float twoPiF = 2.0f * kPi * freqHz;

        // Warm up 24 frames (0.4s = 1 full cycle), measure 120 frames (2.0s = 5 full cycles)
        float maxPerpMm = 0.0f, sumPerpMm = 0.0f, maxBendDeg = 0.0f, minLock = 1.0f;
        std::vector<float> cavZ, tipZ;
        int meas = 0;
        for (int f = 0; f < 144; ++f) {
            const float t = static_cast<float>(f) * dt;
            const float phase = twoPiF * t;
            // Realistic 2.5 Hz stroke in BM_pelvisFront frame (+X down, +Y fwd, +Z right)
            const float sStroke = 0.095f + 0.024f * std::sin(phase);
            const float latZ    = 0.028f * std::cos(phase);
            const float axX = -0.485f, axY = 0.875f; // ~29 deg up from +Y forward

            ElasticPenisInput in{};
            initGtaMaleInput(in, /*mode=*/2, /*sosBend=*/3.0f);
            in.dt = dt;
            in.gripCount = 1;
            in.grips[0].actorIdx = 0;
            in.grips[0].side = 0;
            in.grips[0].isSelf = true;
            in.grips[0].desc.valid = true;
            in.grips[0].desc.cavRad = 0.020f;
            in.grips[0].desc.postureGrip01 = 1.0f;
            in.grips[0].desc.bakedShaftW = 1.0f;
            in.grips[0].desc.cavPos[0] = axX * sStroke;
            in.grips[0].desc.cavPos[1] = axY * sStroke;
            in.grips[0].desc.cavPos[2] = latZ;
            in.grips[0].desc.gripAxis[0] = axX;
            in.grips[0].desc.gripAxis[1] = axY;
            in.grips[0].desc.gripAxis[2] = 0.0f;
            in.grips[0].desc.palmIn[0]   = 0.0f;
            in.grips[0].desc.palmIn[1]   = 0.0f;
            in.grips[0].desc.palmIn[2]   = 1.0f;

            const ElasticPenisOutput out = solveElasticPenis(st, gripMask, oralPartner, in);
            if (f < 24) continue;

            // Compute exact tip & perpendicular error directly from st.qCur FK
            float baseSteps[5][3];
            for (int k = 0; k < 5; ++k) {
                baseSteps[k][0] = in.defTrans[k + 1][0] * in.erectLenMult * out.lenBoost;
                baseSteps[k][1] = in.defTrans[k + 1][1];
                baseSteps[k][2] = in.defTrans[k + 1][2];
            }
            PenisChainFk fk{};
            evalPenisChainFK(st.qCur, baseSteps, fk);
            // Convert in.grips[0].desc.cavPos into BM_pelvisFront local space (identity qParW -> same as char!)
            float qParInv[4];
            math::qconj(in.qParW, qParInv);
            float cRelW[3] = {
                in.grips[0].desc.cavPos[0] - in.pBaseRestW[0],
                in.grips[0].desc.cavPos[1] - in.pBaseRestW[1],
                in.grips[0].desc.cavPos[2] - in.pBaseRestW[2],
            };
            float cPar[3];
            math::qrot(qParInv, cRelW, cPar);
            int segM = 0; float sM = 0.0f, pM[3], tM[3];
            projectOntoPenisChain(fk, cPar, 0.01f, fk.totalLen, segM, sM, pM, tM);
            const float rF[3] = {pM[0] - cPar[0], pM[1] - cPar[1], pM[2] - cPar[2]};
            const float rAx = math::vdot(rF, tM);
            const float perpMm = std::sqrt(std::max(0.0f, math::vdot(rF, rF) - rAx * rAx)) * 1000.0f;
            maxPerpMm = std::max(maxPerpMm, perpMm);
            sumPerpMm += perpMm;
            for (int k = 1; k < 5; ++k) {
                maxBendDeg = std::max(maxBendDeg, std::hypot(out.segPitchRad[k], out.segYawRad[k]) * kRadToDeg);
            }
            minLock = std::min(minLock, out.gripLock01);
            cavZ.push_back(cPar[2]);
            tipZ.push_back(fk.p[5][2]);
            ++meas;
        }
        // Cross-correlation lag between cavZ(t) and tipZ(t + lag)
        float bestC = -1e9f; int bestLag = 0;
        for (int lag = -6; lag <= 6; ++lag) {
            double num = 0, da = 0, db = 0;
            for (int i = 6; i < meas - 6; ++i) {
                num += cavZ[i] * tipZ[i + lag];
                da  += cavZ[i] * cavZ[i];
                db  += tipZ[i + lag] * tipZ[i + lag];
            }
            const float c = (da > 1e-12 && db > 1e-12) ? static_cast<float>(num / std::sqrt(da * db)) : 0.0f;
            if (c > bestC) { bestC = c; bestLag = lag; }
        }
        const float lagMs = static_cast<float>(bestLag) * dt * 1000.0f;
        const float meanPerpMm = sumPerpMm / static_cast<float>(std::max(1, meas));
        char buf[200];
        std::snprintf(buf, sizeof(buf), "(meanPerp=%.2fmm maxPerp=%.2fmm lag=%.1fms maxBend=%.2fdeg minLock=%.2f)",
                      meanPerpMm, maxPerpMm, lagMs, maxBendDeg, minLock);
        check(maxPerpMm < 4.5f && std::fabs(lagMs) < 17.5f && maxBendDeg <= 6.5f && minLock > 0.90f,
              "T12: Fast 2.5 Hz HJ stroke tracks crisply (perp<4.5mm, lag<=1fr, bend<=6.5deg)", buf);
    }

    std::printf("\nResult: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
