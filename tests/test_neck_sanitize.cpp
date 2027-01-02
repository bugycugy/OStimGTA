// tests/test_neck_sanitize.cpp — Unit tests & real-clip verification for qmath::sanitizeNeckDelta
#include "oanim.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

using namespace ostim;

static float qdotAbs(const float a[4], const float b[4]) {
    return std::fabs(a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3]);
}

static float qAngDeg(const float a[4], const float b[4]) {
    const float d = std::min(1.0f, qdotAbs(a, b));
    return 2.0f * std::acos(d) * 57.2957795f;
}

static void qAxisZ(const float q[4], float out[3]) {
    out[0] = 2.0f * (q[0]*q[2] + q[3]*q[1]);
    out[1] = 2.0f * (q[1]*q[2] - q[3]*q[0]);
    out[2] = 1.0f - 2.0f * (q[0]*q[0] + q[1]*q[1]);
}

static float vecAngDeg(const float a[3], const float b[3]) {
    const float d = std::clamp(a[0]*b[0] + a[1]*b[1] + a[2]*b[2], -1.0f, 1.0f);
    return std::acos(d) * 57.2957795f;
}

static void fromDeg(float x, float y, float z, float deg, float out[4]) {
    const float ax[3] = {x, y, z};
    qmath::fromAxisAngle(ax, deg * 0.0174532925f, out);
}

static void testSynthetic() {
    const float qId[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    // 1. Normal pose: 8 deg twist, 15 deg swing -> untouched (returns false)
    {
        float qSw[4], qTw[4], qNk[4], qOut[4];
        fromDeg(1.0f, 0.0f, 0.0f, 15.0f, qSw);
        fromDeg(0.0f, 0.0f, 1.0f,  8.0f, qTw);
        qmath::mul(qSw, qTw, qNk);
        const bool mod = qmath::sanitizeNeckDelta(qId, qNk, qId, qOut);
        assert(!mod);
        assert(qdotAbs(qNk, qOut) > 0.999999f);
        std::printf("[PASS] normal pose (8 deg twist, 15 deg swing) untouched\n");
    }

    // 2. 90 deg axial neck twist -> reduced to 0 deg twist, +Z axis error < 0.001 deg
    {
        float qSw[4], qTw[4], qNk[4], qOut[4];
        fromDeg(1.0f, 0.0f, 0.0f, 18.0f, qSw);
        fromDeg(0.0f, 0.0f, 1.0f, 90.0f, qTw);
        qmath::mul(qSw, qTw, qNk);
        const bool mod = qmath::sanitizeNeckDelta(qId, qNk, qId, qOut);
        assert(mod);
        float z0[3], z1[3];
        qAxisZ(qNk, z0);
        qAxisZ(qOut, z1);
        const float zErr = vecAngDeg(z0, z1);
        const float swDiff = qAngDeg(qSw, qOut);
        std::printf("[INFO] 90 deg twist: zErr=%.5f deg, diffFromPureSwing=%.5f deg\n", zErr, swDiff);
        assert(zErr < 0.001f);
        assert(swDiff < 0.01f);
        std::printf("[PASS] 90 deg twist -> 0 deg twist, +Z preserved\n");
    }

    // 3. +179.9 deg vs -179.9 deg neck flip -> identical result, zero sign-flip pop
    {
        float qSw[4], qTwP[4], qTwN[4], qNkP[4], qNkN[4], qOutP[4], qOutN[4];
        fromDeg(0.6f, 0.8f, 0.0f, 20.0f, qSw);
        fromDeg(0.0f, 0.0f, 1.0f,  179.9f, qTwP);
        fromDeg(0.0f, 0.0f, 1.0f, -179.9f, qTwN);
        qmath::mul(qSw, qTwP, qNkP);
        qmath::mul(qSw, qTwN, qNkN);
        assert(qmath::sanitizeNeckDelta(qId, qNkP, qId, qOutP));
        assert(qmath::sanitizeNeckDelta(qId, qNkN, qId, qOutN));
        const float dotMatch = qdotAbs(qOutP, qOutN);
        float z0[3], z1[3];
        qAxisZ(qNkP, z0);
        qAxisZ(qOutP, z1);
        const float zErr = vecAngDeg(z0, z1);
        std::printf("[INFO] +-179.9 deg flip: dot=%.7f, zErr=%.5f deg\n", dotMatch, zErr);
        assert(dotMatch > 0.99999f);
        assert(zErr < 0.001f);
        std::printf("[PASS] +-179.9 deg flip continuous (zero pop), +Z preserved\n");
    }

    // 4. Extreme 75 deg swing with 0 deg twist -> capped to < 45 deg
    {
        float qNk[4], qOut[4];
        fromDeg(1.0f, 0.0f, 0.0f, 75.0f, qNk);
        assert(qmath::sanitizeNeckDelta(qId, qNk, qId, qOut));
        const float ang = qAngDeg(qId, qOut);
        std::printf("[INFO] 75 deg swing -> %.2f deg\n", ang);
        assert(ang < 45.0f && ang > 34.0f);
        std::printf("[PASS] 75 deg swing capped to %.2f deg\n", ang);
    }
}

static void testRealClip(const std::string& path, float maxSp2Nk, float maxNkHd, float maxStep) {
    if (!std::filesystem::exists(path)) {
        std::printf("[SKIP] missing %s\n", path.c_str());
        return;
    }
    auto clip = OAnimClip::loadFromFile(path);
    assert(clip && clip->valid());
    auto findCol = [&](uint32_t slot) -> int {
        for (uint32_t bi = 0; bi < clip->header.numBones; ++bi) {
            if (clip->boneSlots[bi] == slot) return static_cast<int>(bi);
        }
        return -1;
    };
    const int c3 = findCol(SLOT_SPINE2);
    const int c4 = findCol(SLOT_NECK);
    const int c5 = findCol(SLOT_HEAD);
    assert(c3 >= 0 && c4 >= 0 && c5 >= 0);

    float mS2N = 0.0f, mNH = 0.0f, mStep = 0.0f;
    float prevNk[4] = {};
    for (uint32_t fi = 0; fi < clip->header.numFrames; ++fi) {
        const size_t base = static_cast<size_t>(fi) * clip->header.numBones;
        float q3[4], q4[4], q5[4];
        qmath::dequantizeI16Quat(&clip->qDelta[(base + c3) * 4], q3);
        qmath::dequantizeI16Quat(&clip->qDelta[(base + c4) * 4], q4);
        qmath::dequantizeI16Quat(&clip->qDelta[(base + c5) * 4], q5);
        mS2N = std::max(mS2N, qAngDeg(q3, q4));
        mNH  = std::max(mNH,  qAngDeg(q4, q5));
        if (fi > 0) mStep = std::max(mStep, qAngDeg(prevNk, q4));
        std::memcpy(prevNk, q4, sizeof(prevNk));
    }
    std::printf("[CLIP] %s: max SPINE2->NECK=%.2f deg, max NECK->HEAD=%.2f deg, max step=%.3f deg\n",
                std::filesystem::path(path).filename().string().c_str(), mS2N, mNH, mStep);
    assert(mS2N < maxSp2Nk);
    assert(mNH  < maxNkHd);
    assert(mStep < maxStep);
    std::printf("[PASS] %s within thresholds\n", std::filesystem::path(path).filename().string().c_str());
}

int main() {
    testSynthetic();
    const char* envMods = std::getenv("GTA6_MODS_DIR");
    const std::string base = (envMods && *envMods)
        ? (std::string(envMods) + "\\OStimGTA\\animations\\")
        : "dist\\OStimGTA\\animations\\";
    testRealClip(base + "ostim2pcowgirlmf_s1_1.oanim",               38.0f, 28.0f, 1.0f);
    testRealClip(base + "ostim2pcowgirlholdingbreastmf_s1_1.oanim",  38.0f, 28.0f, 1.0f);
    std::printf("test_neck_sanitize: ALL PASSED\n");
    return 0;
}
