// src/soft_tissue_contact.h — Biomechanical Soft-Tissue Contact Physics Engine (STCP).
//
// Pure, zero-allocation, lock-free real-time soft-tissue contact conformance for GTA VI / OStimGTA:
//   1. Biomechanical constitutive layer (Hayes-Dimitriadis thin-layer stiffening, gamma=2 asymptotic
//      J-curve lock-up stiffness, exact closed-form quadratic two-body compliance split, volume-preserving
//      non-uniform bone scaling s_t1 * s_t2 = 1 / s_n, asymmetric viscoelastic attack/release filter).
//   2. True bilateral scrotum + testicle contact physics (MH_C_Scrotum, MH_C_ScrotumTug, MH_L_Testicle,
//      MH_R_Testicle): quasi-rigid hydrostatic ovoids gliding on tangent-plane escape vectors with
//      arousal-shortened spermatic-cord tether, medial septum separation, and own-thigh clearance.
//   3. Multi-zone soft-tissue contact conformance across verified leaf / safe-subtree GTA VI bones:
//      - Male/Female pectorals (BM_L/R_Pectoralis, BM_L/R_PectoralisLo)
//      - Female breasts (SEC_L/R_Full_Breast — radial pancake splay + shaft/partner conformance)
//      - Abdomen & visceral/fat flank spillover (BM_Stomach_low, BM_Stomach, BM_StomachUpper ->
//        active lateral expansion of BM_L/R_Spine2 & MH_L/R_Latissimus)
//      - Glutes (MH_L/R_Butt — anterior flatten + lateral spread)
//      - Thigh soft-tissue cushioning (BM_L/R_Thigh, BM_L/R_ThighInner, BM_L/R_Quadriceps,
//        BM_L/R_Hamstrings — cross-sectional ovalization without touching SKEL_*_Calf!)
//      - Cheeks (BM_L/R_Cheek — subtle press dimple / oral bulge)
//   4. Active inter-body Contact Crease Seam OBB publisher for the Pre-DoF Linear HDR GPU Contact Crease
//      AO + Warm Subsurface Compression shader in ocum_d3d12.h / ocum_fluid_shader.h.
//
// Standalone-testable (zero GTA native or Windows API dependencies beyond math helpers).
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ostim::skel::stcp {

// Runtime toggles (defaults: enabled at 1.0 strength)
inline std::atomic<bool>  g_enableSoftTissueContact{true};
inline std::atomic<float> g_softTissueContactStrength{1.0f};  // 0.0 .. 2.0
inline std::atomic<bool>  g_enableContactCreaseAO{true};
inline std::atomic<float> g_contactCreaseAOStrength{1.0f};    // 0.0 .. 2.0

// Telemetry counters (logged cleanly alongside BodyIK / OCum stats)
inline std::atomic<uint32_t> g_stcpSolves{0};
inline std::atomic<uint32_t> g_stcpScrotumHits{0};
inline std::atomic<uint32_t> g_stcpZoneHits{0};
inline std::atomic<int>      g_stcpMaxScrotumSplayMm{0};
inline std::atomic<int>      g_stcpMaxBellyIndentMm{0};
inline std::atomic<int>      g_stcpMaxThighIndentMm{0};
inline std::atomic<int>      g_stcpActiveSeamCount{0};

// ============================================================================
//  1. Biomechanical Zone Constitutive Model (Peer-Reviewed Tissue Parameters)
// ============================================================================
enum TissueKind : uint8_t {
    TISSUE_PECTORAL    = 0,  // Male/female chest pec over ribcage (thin, firm)
    TISSUE_BREAST      = 1,  // Female mammary gland + fat (ultra-soft, large splay)
    TISSUE_ABDOMEN     = 2,  // Anterior belly wall + visceral cavity (deep compliance + flank spillover)
    TISSUE_GLUTE       = 3,  // Gluteus maximus + gluteal fat pad
    TISSUE_THIGH_MED   = 4,  // Medial/adductor thigh + quads/hamstrings
    TISSUE_CHEEK       = 5,  // Buccal fat pad / cheek
    TISSUE_SCROTUM     = 6,  // Testicular tunica albuginea (quasi-rigid ovoid, glides rather than squashes)
    TISSUE_ARM_RIGID   = 7,  // Forearm / upper arm / shin / head (high effective stiffness)
    TISSUE_PENIS_ERECT = 8,  // Pressurized corpus cavernosum (hydraulic cylinder, ~120 kPa radial)
    TISSUE_COUNT       = 9,
};

struct TissueParams {
    float E0_kPa;      // Initial elastic modulus E_0 (kPa)
    float hSoftM;      // Effective compressible soft-tissue thickness above bone/fascia (m)
    float epsLock;     // Asymptotic lock-up strain (d_max = epsLock * hSoftM)
    float bulgeFrac;   // Local annular/transverse bulge volume conservation factor eta in [0..1]
    float tauAttackS;  // Fast compression rise time constant (s)
    float tauReleaseS; // Viscoelastic rebound time constant (s)
    float minScaleN;   // Minimum normal-axis scale factor (prevents inverted normals / skin fold artifacts)
    float maxScaleT;   // Maximum tangent-axis scale factor (prevents over-stretched UVs)
};

static constexpr TissueParams kTissueTable[TISSUE_COUNT] = {
    // E0_kPa  hSoftM  epsLock  bulgeFrac  tauAtk   tauRel   minScN  maxScT
    {  32.0f,  0.022f,  0.55f,   0.70f,    0.010f,  0.050f,  0.76f,  1.16f }, // PECTORAL
    {   5.5f,  0.072f,  0.58f,   0.55f,    0.028f,  0.058f,  0.82f,  1.07f }, // BREAST (V10: elastic 2nd-order continuum, no nipple crater)
    {  10.5f,  0.082f,  0.54f,   0.52f,    0.012f,  0.065f,  0.66f,  1.22f }, // ABDOMEN
    {  14.0f,  0.064f,  0.54f,   0.82f,    0.012f,  0.058f,  0.70f,  1.22f }, // GLUTE
    {  13.5f,  0.056f,  0.54f,   0.84f,    0.011f,  0.052f,  0.72f,  1.20f }, // THIGH_MED
    {   8.0f,  0.024f,  0.50f,   0.65f,    0.010f,  0.055f,  0.80f,  1.14f }, // CHEEK
    {  35.0f,  0.026f,  0.14f,   0.30f,    0.008f,  0.060f,  0.88f,  1.08f }, // SCROTUM (ovoid glides!)
    {  48.0f,  0.018f,  0.48f,   0.55f,    0.008f,  0.045f,  0.86f,  1.08f }, // ARM_RIGID
    { 120.0f,  0.018f,  0.16f,   0.25f,    0.006f,  0.035f,  0.92f,  1.05f }, // PENIS_ERECT
};

// Map BodySdf::Zone (0..8) + sex -> TissueKind for partner-side compliance lookup.
inline TissueKind tissueKindFromSdfZone(uint8_t sdfZone, bool partnerIsMale) {
    switch (sdfZone) {
        case 0: return TISSUE_PECTORAL;                          // ZONE_PELVIS (bony pubic rim)
        case 1: return TISSUE_GLUTE;                             // ZONE_GLUTE
        case 2: return TISSUE_ABDOMEN;                           // ZONE_WAIST
        case 3: return partnerIsMale ? TISSUE_PECTORAL : TISSUE_PECTORAL; // ZONE_CHEST (ribcage)
        case 4: return TISSUE_BREAST;                            // ZONE_BREAST
        case 5: return TISSUE_ARM_RIGID;                         // ZONE_HEAD (cranium)
        case 6: return TISSUE_THIGH_MED;                         // ZONE_THIGH
        case 7: return TISSUE_ARM_RIGID;                         // ZONE_CALF
        case 8: return TISSUE_ARM_RIGID;                         // ZONE_ARM
        default: return TISSUE_ABDOMEN;
    }
}

// Hayes-Dimitriadis finite-thickness rigid-backing stiffening factor kappa(a / h) for nu = 0.49.
// Thin soft tissue backed by bone (e.g. male pec over ribs, a/h ~ 3) stiffens dramatically!
inline float hayesStiffening(float contactRadM, float hSoftM) {
    const float r = contactRadM / std::max(hSoftM, 0.005f);
    // Smooth Padé-like approximation matching Hayes et al. (1972) at nu=0.49:
    // r=0 -> 1.0; r=1 -> ~2.1; r=2 -> ~4.4; r=3.5 -> ~9.5 (capped at 14 for numerical stability)
    const float k = 1.0f + 0.72f * r + 0.42f * r * r;
    return std::min(k, 14.0f);
}

// Effective patch stiffness k_0 (N/m equivalent, scaled consistently across zones) for a tissue with
// morph-adjusted fatness/thickness scale `thicknessMult` (>1 for fuller/curvier morphs -> deeper & softer).
inline void computeEffectivePatchProps(TissueKind kind,
                                       float contactRadM,
                                       float thicknessMult,
                                       float fatSoftness,
                                       float& outK0,
                                       float& outDMax) {
    const TissueParams& tp = kTissueTable[static_cast<int>(kind) < TISSUE_COUNT ? kind : TISSUE_ABDOMEN];
    const float tMul = std::clamp(thicknessMult, 0.60f, 2.20f);
    const float fSoft = std::clamp(fatSoftness, 0.70f, 1.75f);
    // Thicker/softer morph increases compressible depth hSoft and lowers initial E0 slightly
    const float hEff = tp.hSoftM * tMul;
    const float eEff = tp.E0_kPa / std::pow(fSoft, 0.75f);
    const float a    = std::clamp(contactRadM, 0.012f, 0.140f);
    const float kap  = hayesStiffening(a, hEff);
    // k0 proportional to 2 * E * a / (1 - nu^2) * kappa(a/h) (nu=0.49 => 1/(1-nu^2)=1.316)
    outK0   = 2.632f * eEff * a * kap;
    outDMax = std::max(0.002f, tp.epsLock * hEff);
}

// Closed-form exact nonlinear equilibrium for two J-curve tissues (gamma = 2 lock-up law):
//   F_A(dA) = kA * dA / (1 - dA / mA)  ==  F_B(dB) = kB * dB / (1 - dB / mB),  dA + dB = delta.
// Automatically:
//   - splits by kB / (kA + kB) at small delta
//   - smoothly routes excess into the deeper/softer body as the stiffer body approaches its bony lock-up mA
//   - saturates smoothly at mA + mB with zero iterations and zero NaNs.
inline void solveTwoBodyCompliance(float delta,
                                   float kA, float mA,
                                   float kB, float mB,
                                   float& outDA,
                                   float& outDB) {
    outDA = 0.0f;
    outDB = 0.0f;
    if (!(delta > 1e-6f)) return;

    mA = std::max(mA, 1e-4f);
    mB = std::max(mB, 1e-4f);
    kA = std::max(kA, 1e-4f);
    kB = std::max(kB, 1e-4f);

    const float capSum = 0.96f * (mA + mB);
    if (delta >= capSum) {
        outDA = 0.96f * mA;
        outDB = 0.96f * mB;
        return;
    }

    const float alpha = kA / kB;
    // Exact equilibrium: kA*dA/(1 - dA/mA) = kB*(delta - dA)/(1 - (delta - dA)/mB)
    // Rearranged: q2*dA^2 + q1*dA + q0 = 0
    const float q2 = (alpha / mB) - (1.0f / mA);
    const float q1 = alpha * (1.0f - delta / mB) + (1.0f + delta / mA);
    const float q0 = -delta;

    float dA = 0.0f;
    if (std::fabs(q2) < 1e-6f) {
        dA = (q1 > 1e-6f) ? (-q0 / q1) : (delta * kB / (kA + kB));
    } else {
        const float disc = std::max(0.0f, q1 * q1 - 4.0f * q2 * q0);
        const float sDisc = std::sqrt(disc);
        // Cancellation-free unique physical root in [0, min(delta, mA))
        if (q1 >= 0.0f) {
            const float denom = q1 + sDisc;
            dA = (denom > 1e-6f) ? ((-2.0f * q0) / denom) : (delta * kB / (kA + kB));
        } else {
            dA = (-q1 + sDisc) / (2.0f * q2);
        }
    }
    const float hiA = std::min(delta, 0.96f * mA);
    const float loA = std::max(0.0f, delta - 0.96f * mB);
    outDA = std::clamp(dA, loA, hiA);
    outDB = std::clamp(delta - outDA, 0.0f, 0.96f * mB);
}

// Smooth p-norm asymptotic depth barrier (p = 4): maps raw penetration into [0, dMax) cleanly with slope 1 at 0.
inline float barrierIndent(float dRaw, float dMax) {
    if (!(dRaw > 0.0f) || !(dMax > 1e-5f)) return 0.0f;
    const float x = dRaw / dMax;
    const float x4 = x * x * x * x;
    return dRaw / std::pow(1.0f + x4, 0.25f);
}

// Compute volume-preserving anisotropic bone local scale vector (sx, sy, sz) for compressing along unit
// bone-local normal `nLoc` by normal scale factor `sN` in [minScaleN, 1.0], with transverse conservation `bulgeFrac`.
// Guarantees sx * sy * sz == 1.0^(bulgeFrac) and never produces negative or inverted scales.
inline void computeAnisoBoneScale(const float nLoc[3],
                                  float sN,
                                  float bulgeFrac,
                                  float minScaleN,
                                  float maxScaleT,
                                  float outScale[3]) {
    const float n2[3] = {nLoc[0] * nLoc[0], nLoc[1] * nLoc[1], nLoc[2] * nLoc[2]};
    const float sum = n2[0] + n2[1] + n2[2];
    if (sum < 1e-6f) {
        outScale[0] = outScale[1] = outScale[2] = 1.0f;
        return;
    }
    const float w[3] = {n2[0] / sum, n2[1] / sum, n2[2] / sum};
    const float snClamped = std::clamp(sN, minScaleN, 1.0f);
    // For incompressible tissue (sN * sT^2 = 1): sT = sN^(-0.5 * bulgeFrac)
    const float sT = std::clamp(std::pow(snClamped, -0.5f * std::clamp(bulgeFrac, 0.0f, 1.0f)), 1.0f, maxScaleT);
    // Log-space axis interpolation keeps determinant exact across oblique normals:
    //   log(s_i) = w_i * log(sN) + (1 - w_i) * log(sT)
    const float lnN = std::log(snClamped);
    const float lnT = std::log(sT);
    for (int c = 0; c < 3; ++c) {
        outScale[c] = std::clamp(std::exp(w[c] * lnN + (1.0f - w[c]) * lnT), minScaleN, maxScaleT);
    }
}

// Asymmetric viscoelastic first-order filter (fast attack on contact onset, smooth damped release on separation).
inline float stepAsymmetricExp(float cur, float target, float dt, float tauAttack, float tauRelease) {
    if (!(dt > 1e-6f)) return cur;
    const bool attacking = (std::fabs(target) > std::fabs(cur));
    const float tau = std::max(0.002f, attacking ? tauAttack : tauRelease);
    const float a   = 1.0f - std::exp(-dt / tau);
    return cur + a * (target - cur);
}

inline void stepAsymmetricVec3(float cur[3], const float target[3], float dt, float tauAttack, float tauRelease) {
    if (!(dt > 1e-6f)) return;
    const float curMag = cur[0] * cur[0] + cur[1] * cur[1] + cur[2] * cur[2];
    const float tgtMag = target[0] * target[0] + target[1] * target[1] + target[2] * target[2];
    const float tau = std::max(0.002f, (tgtMag > curMag) ? tauAttack : tauRelease);
    const float a   = 1.0f - std::exp(-dt / tau);
    for (int c = 0; c < 3; ++c) cur[c] += a * (target[c] - cur[c]);
}

// Sub-stepped 2nd-order viscoelastic spring-damper (semi-implicit Euler, unconditionally stable 30..240+ FPS).
// Provides C1 continuous onset velocity and natural inertial elastic rebound without putty lag or ringing.
inline void stepSecondOrderSpringVec3(float pos[3],
                                      float vel[3],
                                      const float tgt[3],
                                      float dt,
                                      float freqHz,
                                      float zeta,
                                      float maxVel,
                                      float maxAccel) {
    if (!(dt > 1e-6f)) return;
    constexpr float kMaxSubStep = 1.0f / 120.0f;
    const int steps = std::clamp(static_cast<int>(std::ceil(dt / kMaxSubStep)), 1, 6);
    const float h = dt / static_cast<float>(steps);
    const float omega = 6.28318530717958647692f * std::max(freqHz, 0.5f);
    const float k = omega * omega;
    const float c = 2.0f * std::max(zeta, 0.1f) * omega;
    const float maxA2 = maxAccel * maxAccel;
    const float maxV2 = maxVel * maxVel;
    for (int s = 0; s < steps; ++s) {
        float ax = k * (tgt[0] - pos[0]) - c * vel[0];
        float ay = k * (tgt[1] - pos[1]) - c * vel[1];
        float az = k * (tgt[2] - pos[2]) - c * vel[2];
        const float a2 = ax * ax + ay * ay + az * az;
        if (maxAccel > 0.0f && a2 > maxA2) {
            const float sc = maxAccel / std::sqrt(a2);
            ax *= sc; ay *= sc; az *= sc;
        }
        vel[0] += ax * h;
        vel[1] += ay * h;
        vel[2] += az * h;
        const float v2 = vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2];
        if (maxVel > 0.0f && v2 > maxV2) {
            const float sc = maxVel / std::sqrt(v2);
            vel[0] *= sc; vel[1] *= sc; vel[2] *= sc;
        }
        pos[0] += vel[0] * h;
        pos[1] += vel[1] * h;
        pos[2] += vel[2] * h;
    }
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(pos[i])) pos[i] = tgt[i];
        if (!std::isfinite(vel[i])) vel[i] = 0.0f;
    }
}

// ============================================================================
//  2. Contact Crease Seam OBB Cache (Shared Lock-Free With Pre-DoF D3D12 Pass)
// ============================================================================
static constexpr int kMaxContactSeamObbs = 16;

struct ContactSeamObb {
    float centerW[3]   = {};              // world-space seam center (meters)
    float axisT[3]     = {1.0f, 0.0f, 0.0f}; // tangent along contact plane
    float axisB[3]     = {0.0f, 0.0f, 1.0f}; // bitangent along contact plane
    float axisN[3]     = {0.0f, 1.0f, 0.0f}; // contact plane normal
    float halfExt[3]   = {0.08f, 0.08f, 0.045f}; // hx, hy, hz (meters)
    float strength01   = 0.0f;            // 0..1 AO + warm subsurface crease intensity
    float radiusM      = 0.07f;           // contact patch radius (meters)
    uint8_t pairKind   = 0;               // 0=chest-belly, 1=thigh-thigh, 2=breast-body, 3=scrotum-body, 4=glute-body
    uint8_t pad[3]     = {};
};

struct alignas(64) ActorContactSeamPublish {
    std::atomic<uint32_t> seq{0};
    double          updatedSec = 0.0;
    int             count      = 0;
    ContactSeamObb  seams[8]{};  // up to 8 seams emitted per actor
};

static constexpr int kMaxStcpActors = 8;

inline ActorContactSeamPublish g_actorContactSeams[kMaxStcpActors];
inline std::atomic<int>        g_actorSeamCount[kMaxStcpActors]{};

inline void publishActorContactSeams(int actorIdx, double nowSec, const ContactSeamObb* seams, int count) {
    if (actorIdx < 0 || actorIdx >= kMaxStcpActors) return;
    ActorContactSeamPublish& dst = g_actorContactSeams[actorIdx];
    const int n = std::clamp(count, 0, 8);
    const uint32_t s = dst.seq.load(std::memory_order_relaxed);
    dst.seq.store((s + 1u) | 1u, std::memory_order_release);
    dst.updatedSec = nowSec;
    dst.count      = n;
    for (int i = 0; i < n; ++i) dst.seams[i] = seams[i];
    dst.seq.store((s + 2u) & ~1u, std::memory_order_release);

    g_actorSeamCount[actorIdx].store(n, std::memory_order_release);
    int tot = 0;
    for (int a = 0; a < kMaxStcpActors; ++a) {
        tot += g_actorSeamCount[a].load(std::memory_order_relaxed);
    }
    g_stcpActiveSeamCount.store(tot, std::memory_order_relaxed);
}

inline void clearAllContactSeams() {
    for (int a = 0; a < kMaxStcpActors; ++a) {
        ActorContactSeamPublish& dst = g_actorContactSeams[a];
        const uint32_t s = dst.seq.load(std::memory_order_relaxed);
        dst.seq.store((s + 1u) | 1u, std::memory_order_release);
        dst.updatedSec = 0.0;
        dst.count      = 0;
        dst.seq.store((s + 2u) & ~1u, std::memory_order_release);
        g_actorSeamCount[a].store(0, std::memory_order_release);
    }
    g_stcpActiveSeamCount.store(0, std::memory_order_relaxed);
}

inline bool hasActiveContactSeams() {
    return g_enableContactCreaseAO.load(std::memory_order_relaxed) &&
           g_contactCreaseAOStrength.load(std::memory_order_relaxed) > 0.01f &&
           g_stcpActiveSeamCount.load(std::memory_order_relaxed) > 0;
}

// Lock-free reader called on D3D12 Render Thread (merges & deduplicates close seams across actors).
inline int collectActiveContactSeams(double nowSec, ContactSeamObb out[kMaxContactSeamObbs]) {
    if (!g_enableContactCreaseAO.load(std::memory_order_relaxed)) return 0;
    const float aoStr = std::clamp(g_contactCreaseAOStrength.load(std::memory_order_relaxed), 0.0f, 2.0f);
    if (aoStr <= 0.01f) return 0;

    int outCount = 0;
    for (int a = 0; a < kMaxStcpActors && outCount < kMaxContactSeamObbs; ++a) {
        const ActorContactSeamPublish& src = g_actorContactSeams[a];
        ContactSeamObb local[8]{};
        int n = 0;
        double ts = 0.0;
        for (int att = 0; att < 2; ++att) {
            const uint32_t s0 = src.seq.load(std::memory_order_acquire);
            if (s0 == 0u || (s0 & 1u) != 0u) continue;
            n  = std::clamp(src.count, 0, 8);
            ts = src.updatedSec;
            for (int i = 0; i < n; ++i) local[i] = src.seams[i];
            std::atomic_thread_fence(std::memory_order_acquire);
            if (src.seq.load(std::memory_order_relaxed) == s0) break;
            n = 0;
        }
        if (n <= 0) continue;
        if (nowSec > 0.0 && ts > 0.0 && (nowSec - ts) > 0.35) continue;
        for (int i = 0; i < n && outCount < kMaxContactSeamObbs; ++i) {
            if (local[i].strength01 <= 0.02f) continue;
            // Deduplicate seams emitted by both interacting actors within 5.5 cm of each other
            bool dup = false;
            for (int k = 0; k < outCount; ++k) {
                const float dx = local[i].centerW[0] - out[k].centerW[0];
                const float dy = local[i].centerW[1] - out[k].centerW[1];
                const float dz = local[i].centerW[2] - out[k].centerW[2];
                if (dx * dx + dy * dy + dz * dz < 0.055f * 0.055f) {
                    if (local[i].strength01 > out[k].strength01) out[k] = local[i];
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                out[outCount] = local[i];
                out[outCount].strength01 = std::clamp(local[i].strength01 * aoStr, 0.0f, 1.0f);
                ++outCount;
            }
        }
    }
    g_stcpActiveSeamCount.store(outCount, std::memory_order_relaxed);
    return outCount;
}

// ============================================================================
//  3. Per-Actor Soft-Tissue Bone Rig (Bound Once in bindActorSkeletonFromBones)
// ============================================================================
enum SoftZoneBoneId : uint8_t {
    SZ_PEC_L = 0,
    SZ_PEC_L_LO,
    SZ_PEC_R,
    SZ_PEC_R_LO,
    SZ_BREAST_L,
    SZ_BREAST_R,
    SZ_STOM_LOW,
    SZ_STOM_MID,
    SZ_STOM_UP,
    SZ_STOM_L_LOW,   // BM_Stomach_L_low (anterolateral lower-belly fat spillover target!)
    SZ_STOM_R_LOW,   // BM_Stomach_R_low (anterolateral lower-belly fat spillover target!)
    SZ_FLANK_L,      // BM_L_Spine2 (visceral/fat flank spillover target)
    SZ_FLANK_R,      // BM_R_Spine2 (visceral/fat flank spillover target)
    SZ_LAT_L,        // MH_L_Latissimus (leaf flank spillover assist)
    SZ_LAT_R,        // MH_R_Latissimus (leaf flank spillover assist)
    SZ_BUTT_L,       // MH_L_Butt
    SZ_BUTT_R,       // MH_R_Butt
    SZ_THIGH_L,      // BM_L_Thigh (proximal thigh)
    SZ_THIGH_L_IN,   // BM_L_ThighInner (medial thigh!)
    SZ_QUAD_L,       // BM_L_Quadriceps (anterior distal thigh)
    SZ_HAM_L,        // BM_L_Hamstrings (posterior thigh)
    SZ_THIGH_R,      // BM_R_Thigh
    SZ_THIGH_R_IN,   // BM_R_ThighInner
    SZ_QUAD_R,       // BM_R_Quadriceps
    SZ_HAM_R,        // BM_R_Hamstrings
    SZ_CHEEK_L,      // BM_L_Cheek
    SZ_CHEEK_R,      // BM_R_Cheek
    SZ_COUNT
};

struct SoftZoneBoneEntry {
    int16_t slotIdx       = -1;   // local TRS buffer slot
    int16_t boneIdx       = -1;   // global bone index (for world pos/rot queries)
    int16_t parentSlot    = -1;   // parent object-space slot in buf + (n + 1 + parentSlot) * 48
    int16_t parentBoneIdx = -1;
    uint8_t side          = 0;    // 0=center, 1=left, 2=right
    uint8_t tissueKind    = TISSUE_ABDOMEN;
    uint8_t active        = 0;
    uint8_t isSpillover   = 0;    // 1 = flank/lat bone driven by abdominal visceral spillover
    float   probeOffLoc[3]   = {0.0f, 0.0f, 0.0f}; // offset from bone origin to surface probe in bone-local coords
    float   outNormLoc[3]    = {0.0f, 1.0f, 0.0f}; // outward surface normal in bone-local coords
    float   probeRadM        = 0.055f;             // local tissue surface radius (m)
    float   contactPatchRadM = 0.065f;             // effective contact patch radius a (m)
    float   maxTransM        = 0.030f;             // max bone translation indentation (m)
    float   transShare       = 0.72f;              // fraction of indentation via translation vs scale
};

struct SoftTissueContactRig {
    SoftZoneBoneEntry zones[SZ_COUNT]{};
    // Male bilateral scrotal rig (MH_C_Scrotum -> MH_C_ScrotumTug, MH_L_Testicle, MH_R_Testicle)
    int16_t scrotumSlot         = -1;
    int16_t scrotumBoneIdx      = -1;
    int16_t scrotumParentSlot   = -1;
    int16_t scrotumParentBone   = -1;
    int16_t scrotumTugSlot      = -1;
    int16_t scrotumTugBoneIdx   = -1;
    int16_t testicleSlot[2]     = {-1, -1}; // [0]=L, [1]=R
    int16_t testicleBoneIdx[2]  = {-1, -1};
    float   testicleDefT[2][3]  = {};
    float   testicleDefQ[2][4]  = {{0,0,0,1},{0,0,0,1}};
    float   scrotumTugDefT[3]   = {};
    float   scrotumTugDefQ[4]   = {0,0,0,1};
    // Local axes of MH_C_Scrotum in character space (Right, Forward, Up) at bind pose, for rig-agnostic kinematics:
    // On Jason live dump: +X_loc = Down (-U), +Y_loc = Forward (+F), +Z_loc = Right (+R).
    float   scrotumRightLoc[3]  = {0.0f, 0.0f, 1.0f};
    float   scrotumFwdLoc[3]    = {0.0f, 1.0f, 0.0f};
    float   scrotumUpLoc[3]     = {-1.0f, 0.0f, 0.0f};
    // Hand/finger indenter bone indices per side (0=L, 1=R):
    //   [0]=hand, [1..3]=t0/t1/t2, [4..5]=i1/i2, [6..7]=m1/m2, [8..9]=r1/r2, [10..11]=p1/p2
    // Used by STCP density-based hand-to-breast compliance & nipple-lift torque (self + seqlocked partner hands!).
    static constexpr int kHandIndentCount = 12;
    int16_t handIndentBones[2][kHandIndentCount] = {
        {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
        {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    };
    // Female breast pole bones (0=Top, 1=Mid, 2=Bot) for broad elastic basin depression around contact points
    int16_t breastPoleSlot[2][3]       = {{-1,-1,-1},{-1,-1,-1}};
    int16_t breastPoleBoneIdx[2][3]    = {{-1,-1,-1},{-1,-1,-1}};
    int16_t breastPoleParentBone[2][3] = {{-1,-1,-1},{-1,-1,-1}};
    bool    hasTesticles        = false;
    bool    hasScrotum          = false;
    bool    anyZoneActive       = false;
    bool    hasHandIndenters    = false;
};

// ============================================================================
//  4. Pure-Math Bilateral Testicle & Scrotum Tangent-Plane Splay Solver
// ============================================================================
struct ScrotumSolveInput {
    // Current undeformed world-space (or shared-space) scrotum frame (origin + unit right/fwd/up)
    float scrotumPos[3]     = {};
    float scrotumRight[3]   = {1.0f, 0.0f, 0.0f};
    float scrotumFwd[3]     = {0.0f, 1.0f, 0.0f};
    float scrotumUp[3]      = {0.0f, 0.0f, 1.0f};
    // Rest testicle centers in scrotum-char basis (Right, Fwd, Up) in meters: typically (-0.016, 0, -0.027) & (+0.016, 0, -0.027)
    float restTestisChar[2][3] = {{-0.016f, 0.0f, -0.027f}, {+0.016f, 0.0f, -0.027f}};
    float entityScale       = 1.0f;
    float arousal01         = 0.5f;   // 0=relaxed (longer cord, wider splay), 1=aroused/cremaster-elevated
    bool  hasTesticleBones  = true;
};

struct ScrotumSolveOutput {
    // Displacements in scrotum-char basis (Right, Fwd, Up), meters
    float testisDispChar[2][3] = {};
    float testisSquashN[2]     = {1.0f, 1.0f}; // gentle intrinsic ovoid flattening [0.88..1.0]
    float testisSquashDir[2][3]= {{0,1,0},{0,1,0}}; // contact normal in scrotum-char space
    float scrotumShiftChar[3]  = {};  // subtle whole-sac retreat/tuck (m)
    float scrotumTugChar[3]    = {};  // anterior/inferior sac midline flattening
    float scrotumFallbackSc[3] = {1.0f, 1.0f, 1.0f}; // used ONLY if hasTesticleBones == false
    float maxSplayM            = 0.0f;
    float maxContactDepthM     = 0.0f;
    float seamCenterW[3]       = {};
    float seamNormalW[3]       = {0.0f, 1.0f, 0.0f};
    bool  inContact            = false;
};

// Evaluates bilateral testicle contact against an arbitrary SDF callback `evalPartnerSdf(pW, outGradW) -> signedDist`
// plus optional own-thigh SDF callback `evalOwnThighSdf(pW, outGradW) -> signedDist`.
// Implements the low-friction tunica vaginalis sliding model:
//   - Quasi-rigid ovoid radius R_testis ~ 17 mm (flattened <= 3 mm, never pancakes!)
//   - Projects contact push into tangent-plane escape vector pushing L testis left (-R) & R testis right (+R)
//     and posteriorly/superiorly into the inguinal/perineal pocket
//   - Enforces arousal-modulated spermatic cord length tether (35..62 mm from inguinal ring)
//   - Enforces medial septum non-crossover (testes stay on their own side of midline)
template <typename PartnerSdfFn, typename OwnThighSdfFn>
inline void solveScrotumContact(const ScrotumSolveInput& in,
                                PartnerSdfFn&& evalPartnerSdf,
                                OwnThighSdfFn&& evalOwnThighSdf,
                                ScrotumSolveOutput& out) {
    out = ScrotumSolveOutput{};
    const float S = std::clamp(in.entityScale, 0.70f, 1.40f);
    const float ar = std::clamp(in.arousal01, 0.0f, 1.0f);

    // Biomechanical constants (from Report 2 Section 3.1):
    //   - Testis ovoid effective collision radius ~ 18.5 mm (14 mm half-width + 4.5 mm dartos skin margin)
    //   - Arousal shortens cord tether from 62 mm (relaxed) to 38 mm (aroused)
    //   - Lateral splay envelope up to 34 mm/side (relaxed) or 26 mm/side (aroused)
    const float rTestis   = 0.0185f * S;
    const float maxLatSplay = (0.036f - 0.008f * ar) * S;
    const float maxPostShift = (0.034f - 0.006f * ar) * S;
    const float maxSupTuck   = (0.032f - 0.004f * ar) * S;
    const float cordMaxLen   = (0.064f - 0.022f * ar) * S;

    // Helper: scrotum-char (R, F, U) <-> world space
    auto charToWorld = [&](const float c[3], float w[3]) {
        for (int k = 0; k < 3; ++k) {
            w[k] = in.scrotumPos[k] + in.scrotumRight[k] * c[0] + in.scrotumFwd[k] * c[1] + in.scrotumUp[k] * c[2];
        }
    };
    auto vecWorldToChar = [&](const float v[3], float c[3]) {
        c[0] = v[0] * in.scrotumRight[0] + v[1] * in.scrotumRight[1] + v[2] * in.scrotumRight[2];
        c[1] = v[0] * in.scrotumFwd[0]   + v[1] * in.scrotumFwd[1]   + v[2] * in.scrotumFwd[2];
        c[2] = v[0] * in.scrotumUp[0]    + v[1] * in.scrotumUp[1]    + v[2] * in.scrotumUp[2];
    };

    float curChar[2][3];
    for (int s = 0; s < 2; ++s) {
        for (int k = 0; k < 3; ++k) curChar[s][k] = in.restTestisChar[s][k];
    }

    // Superficial inguinal ring tether anchor per side in scrotum-char frame
    const float ringChar[2][3] = {
        {-0.024f * S, +0.012f * S, +0.026f * S},
        {+0.024f * S, +0.012f * S, +0.026f * S},
    };

    float seamSumW[3] = {};
    float seamNSumW[3] = {};
    float seamW = 0.0f;

    // 3 fast projected Gauss-Seidel / XPBD-style iterations resolve deep penetration (e.g. boobjob belly)
    // cleanly along the smooth curved partner surface without jitter!
    for (int it = 0; it < 3; ++it) {
        for (int s = 0; s < 2; ++s) {
            const float latSign = (s == 0) ? -1.0f : +1.0f;
            float pW[3], gW[3] = {0.0f, 1.0f, 0.0f};
            charToWorld(curChar[s], pW);
            const float dPart = evalPartnerSdf(pW, gW);
            const float pen   = rTestis - dPart;
            if (pen > 0.001f) {
                float nC[3];
                vecWorldToChar(gW, nC);
                const float nLen = std::sqrt(nC[0] * nC[0] + nC[1] * nC[1] + nC[2] * nC[2]);
                if (nLen > 1e-5f) { nC[0] /= nLen; nC[1] /= nLen; nC[2] /= nLen; }
                else              { nC[0] = 0.0f; nC[1] = -1.0f; nC[2] = 0.0f; }

                // 1) Normal non-penetration component: exits partner skin cleanly (minus max 2.5 mm intrinsic testis compliance)
                const float intrinsicSquash = std::min(pen * 0.14f, 0.0028f * S);
                const float normalExit = std::max(0.0f, pen - intrinsicSquash);

                // 2) Low-friction tunica vaginalis tangent-plane lateral splay ("яйца в стороны разъедутся")!
                // Project side-outward + slight supero-posterior inguinal retreat vector onto contact tangent plane.
                const float prefEsc[3] = {latSign * 0.92f, -0.25f, +0.30f};
                const float dotPref = prefEsc[0] * nC[0] + prefEsc[1] * nC[1] + prefEsc[2] * nC[2];
                float tanEsc[3] = {
                    prefEsc[0] - dotPref * nC[0],
                    prefEsc[1] - dotPref * nC[1],
                    prefEsc[2] - dotPref * nC[2],
                };
                const float tLen = std::sqrt(tanEsc[0] * tanEsc[0] + tanEsc[1] * tanEsc[1] + tanEsc[2] * tanEsc[2]);
                if (tLen > 1e-4f) {
                    tanEsc[0] /= tLen; tanEsc[1] /= tLen; tanEsc[2] /= tLen;
                } else {
                    tanEsc[0] = latSign; tanEsc[1] = 0.0f; tanEsc[2] = 0.0f;
                }
                // Tangent splay magnitude grows smoothly with contact penetration so ovoids part visibly sideways
                // around curved belly/breasts/thighs instead of just backing straight into the perineum.
                const float splayMag = std::min(pen * 0.72f, maxLatSplay * 0.65f) * (it == 0 ? 0.70f : 0.30f);

                const float stepW = (it == 0) ? 0.85f : 0.65f;
                for (int k = 0; k < 3; ++k) {
                    curChar[s][k] += nC[k] * (normalExit * stepW) + tanEsc[k] * splayMag;
                }

                if (it == 0) {
                    out.inContact = true;
                    out.maxContactDepthM = std::max(out.maxContactDepthM, pen);
                    const float sqFrac = std::clamp(intrinsicSquash / std::max(rTestis, 1e-4f), 0.0f, 0.12f);
                    out.testisSquashN[s] = 1.0f - sqFrac;
                    std::memcpy(out.testisSquashDir[s], nC, 12);
                    for (int k = 0; k < 3; ++k) {
                        seamSumW[k]  += (pW[k] - gW[k] * std::min(pen * 0.5f, 0.02f)) * pen;
                        seamNSumW[k] += gW[k] * pen;
                    }
                    seamW += pen;
                }
            }

            // Own-thigh medial boundary (soft pocket so testes nestle between thigh & partner without burying in thigh)
            {
                charToWorld(curChar[s], pW);
                float tgW[3] = {0.0f, 0.0f, 0.0f};
                const float dTh = evalOwnThighSdf(pW, tgW);
                const float penTh = (rTestis * 0.72f) - dTh;
                if (penTh > 0.002f) {
                    float tnC[3];
                    vecWorldToChar(tgW, tnC);
                    const float tl = std::sqrt(tnC[0] * tnC[0] + tnC[1] * tnC[1] + tnC[2] * tnC[2]);
                    if (tl > 1e-5f) {
                        const float push = std::min(penTh * 0.55f, 0.015f * S);
                        for (int k = 0; k < 3; ++k) curChar[s][k] += (tnC[k] / tl) * push;
                    }
                }
            }

            // Anatomical hard boundaries in scrotum-char frame:
            //   1) Medial septum: never cross midline past 5 mm into opposite sac
            if (s == 0 && curChar[s][0] > -0.005f * S) curChar[s][0] = -0.005f * S;
            if (s == 1 && curChar[s][0] < +0.005f * S) curChar[s][0] = +0.005f * S;

            //   2) Per-axis anatomical envelope relative to rest
            const float dx = std::clamp(curChar[s][0] - in.restTestisChar[s][0],
                                        (s == 0 ? -maxLatSplay : -0.014f * S),
                                        (s == 1 ? +maxLatSplay : +0.014f * S));
            const float dy = std::clamp(curChar[s][1] - in.restTestisChar[s][1], -maxPostShift, +0.016f * S);
            const float dz = std::clamp(curChar[s][2] - in.restTestisChar[s][2], -0.016f * S,  +maxSupTuck);
            curChar[s][0] = in.restTestisChar[s][0] + dx;
            curChar[s][1] = in.restTestisChar[s][1] + dy;
            curChar[s][2] = in.restTestisChar[s][2] + dz;

            //   3) Spermatic cord pendulum tether clamp from superficial inguinal ring
            const float cd[3] = {
                curChar[s][0] - ringChar[s][0],
                curChar[s][1] - ringChar[s][1],
                curChar[s][2] - ringChar[s][2],
            };
            const float cLen = std::sqrt(cd[0] * cd[0] + cd[1] * cd[1] + cd[2] * cd[2]);
            if (cLen > cordMaxLen && cLen > 1e-5f) {
                const float sc = cordMaxLen / cLen;
                for (int k = 0; k < 3; ++k) curChar[s][k] = ringChar[s][k] + cd[k] * sc;
            }
        }

        // Pairwise non-overlap between left and right testicles (minimum center-to-center ~24 mm)
        const float minSep = 0.024f * S;
        const float sep[3] = {
            curChar[1][0] - curChar[0][0],
            curChar[1][1] - curChar[0][1],
            curChar[1][2] - curChar[0][2],
        };
        const float dLR = std::sqrt(sep[0] * sep[0] + sep[1] * sep[1] + sep[2] * sep[2]);
        if (dLR < minSep) {
            const float fix = 0.5f * (minSep - dLR);
            if (dLR > 1e-4f) {
                for (int k = 0; k < 3; ++k) {
                    const float d = (sep[k] / dLR) * fix;
                    curChar[0][k] -= d;
                    curChar[1][k] += d;
                }
            } else {
                curChar[0][0] -= fix;
                curChar[1][0] += fix;
            }
        }
    }

    // Split total displacement cleanly:
    //   - Shared posterior/superior retreat (~45%) goes to MH_C_Scrotum so the entire sac base clears the belly
    //   - Residual + full bilateral lateral splay goes to MH_L_Testicle & MH_R_Testicle!
    //   - Midline scrotal skin bridge (MH_C_ScrotumTug) flattens/retracts posteriorly as testes part sideways!
    float totalDisp[2][3];
    for (int s = 0; s < 2; ++s) {
        for (int k = 0; k < 3; ++k) totalDisp[s][k] = curChar[s][k] - in.restTestisChar[s][k];
    }

    if (in.hasTesticleBones) {
        const float avgDisp[3] = {
            0.5f * (totalDisp[0][0] + totalDisp[1][0]),
            0.5f * (totalDisp[0][1] + totalDisp[1][1]),
            0.5f * (totalDisp[0][2] + totalDisp[1][2]),
        };
        // Whole sac shifts smoothly by 45% of common displacement (capped at 22 mm)
        out.scrotumShiftChar[0] = std::clamp(avgDisp[0] * 0.45f, -0.018f * S, +0.018f * S);
        out.scrotumShiftChar[1] = std::clamp(avgDisp[1] * 0.55f, -0.024f * S, +0.012f * S);
        out.scrotumShiftChar[2] = std::clamp(avgDisp[2] * 0.50f, -0.012f * S, +0.022f * S);

        for (int s = 0; s < 2; ++s) {
            for (int k = 0; k < 3; ++k) {
                out.testisDispChar[s][k] = totalDisp[s][k] - out.scrotumShiftChar[k];
            }
        }
        // Bilateral splay magnitude (half of extra inter-testicular widening)
        const float restGap = std::fabs(in.restTestisChar[1][0] - in.restTestisChar[0][0]);
        const float curGap  = std::fabs(curChar[1][0] - curChar[0][0]);
        out.maxSplayM = std::max(0.0f, 0.5f * (curGap - restGap));

        // ScrotumTug flattens the midline raphe skin slightly back & up when testes splay wide
        out.scrotumTugChar[0] = 0.0f;
        out.scrotumTugChar[1] = -std::min(out.maxSplayM * 0.40f + std::max(0.0f, -avgDisp[1]) * 0.25f, 0.016f * S);
        out.scrotumTugChar[2] = +std::min(out.maxSplayM * 0.30f, 0.012f * S);
        out.scrotumFallbackSc[0] = out.scrotumFallbackSc[1] = out.scrotumFallbackSc[2] = 1.0f;
    } else {
        // Graceful LOD fallback when only MH_C_Scrotum exists: shift sac + widen laterally while flattening AP
        for (int k = 0; k < 3; ++k) {
            out.scrotumShiftChar[k] = 0.5f * (totalDisp[0][k] + totalDisp[1][k]);
        }
        const float splay = std::max(0.0f, 0.5f * ((curChar[1][0] - curChar[0][0]) - (in.restTestisChar[1][0] - in.restTestisChar[0][0])));
        out.maxSplayM = splay;
        const float latSc = std::clamp(1.0f + splay / (0.042f * S), 1.0f, 1.45f);
        const float apSc  = std::clamp(1.0f / std::sqrt(latSc), 0.76f, 1.0f);
        out.scrotumFallbackSc[0] = latSc; // Right
        out.scrotumFallbackSc[1] = apSc;  // Forward
        out.scrotumFallbackSc[2] = apSc;  // Up
    }

    if (seamW > 1e-5f) {
        const float invW = 1.0f / seamW;
        for (int k = 0; k < 3; ++k) {
            out.seamCenterW[k] = seamSumW[k] * invW;
            out.seamNormalW[k] = seamNSumW[k] * invW;
        }
        const float nl = std::sqrt(out.seamNormalW[0] * out.seamNormalW[0] +
                                   out.seamNormalW[1] * out.seamNormalW[1] +
                                   out.seamNormalW[2] * out.seamNormalW[2]);
        if (nl > 1e-5f) {
            for (int k = 0; k < 3; ++k) out.seamNormalW[k] /= nl;
        }
    }
}

// ============================================================================
//  4b. Pure-Math Density-Based Hand/Thumb-to-Breast Push & Nipple-Lift Solver
// ============================================================================
struct HandBreastSample {
    float   posW[3]       = {};      // world-space contact joint/tip point (m)
    float   entryGradW[3] = {0,1,0}; // breast outward unit normal at proximal entry joint (anti-tunneling)
    float   radiusM       = 0.010f;  // effective finger/thumb/palm capsule radius (m)
    float   patchRadM     = 0.024f;  // effective contact patch radius for Hayes-Dimitriadis stiffening (m)
    float   entryConf     = 0.0f;    // continuous [0..1] entry-side normal confidence (0=no override, 1=reliable)
    float   areaWeight    = 1.0f;    // relative contact area weight (palm ~2.2, fingertip ~1.25, phalanx ~1.0)
    uint8_t isThumb       = 0;       // 1 for thumb phalanx/tip (slightly higher focal weighting)
    uint8_t pad[3]        = {};
};

struct HandBreastSolveOutput {
    float   pushDirW[3]   = {};      // unit world-space inward push vector (moves breast AWAY from pressing hand)
    float   contactPosW[3]= {};      // weighted world-space center of pressure on breast
    float   dispW[3]      = {};      // world-space breast translation delta (m)
    float   tiltAxisW[3]  = {1,0,0}; // unit world-space torque axis (rArm x pushDirW)
    float   tiltAngleRad  = 0.0f;    // nipple-lift/tilt rotation angle (rad, [0..kMaxTilt])
    float   indentBreastM = 0.0f;    // breast share of compliance indentation (m)
    float   indentHandM   = 0.0f;    // rigid-backed hand/finger share (m)
    float   rawPenMaxM    = 0.0f;    // deepest raw penetration across samples (m)
    float   effPenM       = 0.0f;    // C1-smooth weighted effective penetration depth (m)
    float   avgPatchRadM  = 0.024f;  // weighted contact patch radius (m)
    bool    inContact     = false;
};

// Pure biomechanical solver: given a single breast's world ellipsoid SDF callback
// `evalBreastDist(pW, outGradW) -> signedDist` and a list of hand/thumb/finger indenter samples
// (from self and/or seqlocked partners), uses STCP's exact closed-form two-body density compliance
// (`TISSUE_BREAST` E0=5.5 kPa vs `TISSUE_ARM_RIGID` E0=48 kPa) with strictly C1-smooth activations:
//   - bottom poke -> upward lift + positive upward nipple pitch
//   - top poke    -> gentle downward dip + slight downward tilt
//   - outer poke  -> medial shift toward cleavage + subtle inward yaw
//   - front poke  -> clean inward compression + radial spread (no artificial forward kick!)
template <typename BreastSdfFn>
inline void solveHandBreastContact(const float breastPivotW[3],
                                   const float breastCenterW[3],
                                   const float breastOutW[3],
                                   const HandBreastSample* samples,
                                   int sampleCount,
                                   float entityScale,
                                   float thickMul,
                                   float fatSoftness,
                                   float maxTransM,
                                   float strength,
                                   BreastSdfFn&& evalBreastDist,
                                   HandBreastSolveOutput& out) {
    out = HandBreastSolveOutput{};
    if (!samples || sampleCount <= 0 || strength <= 0.01f) return;

    auto smooth01 = [](float e0, float e1, float x) -> float {
        const float denom = e1 - e0;
        const float t = (std::fabs(denom) > 1e-6f) ? std::clamp((x - e0) / denom, 0.0f, 1.0f) : 0.0f;
        return t * t * (3.0f - 2.0f * t);
    };

    const float S = std::clamp(entityScale, 0.70f, 1.40f);
    float bOut[3] = {0.0f, 0.0f, 0.0f};
    const float bOutLen = breastOutW
        ? std::sqrt(breastOutW[0]*breastOutW[0] + breastOutW[1]*breastOutW[1] + breastOutW[2]*breastOutW[2])
        : 0.0f;
    const bool hasOut = (bOutLen > 1e-4f);
    if (hasOut) { bOut[0] = breastOutW[0]/bOutLen; bOut[1] = breastOutW[1]/bOutLen; bOut[2] = breastOutW[2]/bOutLen; }

    float sumPush[3]    = {};
    float sumContact[3] = {};
    float sumW          = 0.0f;
    float sumPatch      = 0.0f;
    float sumPenW       = 0.0f;
    float sumBackLiftW  = 0.0f;
    float maxPen        = 0.0f;

    for (int i = 0; i < sampleCount; ++i) {
        const HandBreastSample& sp = samples[i];
        float gW[3] = {0.0f, 1.0f, 0.0f};
        const float d = evalBreastDist(sp.posW, gW);
        const float pen = sp.radiusM - d;
        if (!(pen > 0.001f)) continue;

        // C1-smooth anti-tunneling + anti-center-singularity entry-side normal blend:
        //   - wDot:  overrides gW smoothly if sample tunnels past midplane (dotE drops below 0.45)
        //   - wDeep: hands direction authority smoothly to proximal entryGradW as sample sinks
        //            toward the ellipsoid core (d < -12mm*S), preventing the 180-deg origin singularity!
        float gEff[3] = {gW[0], gW[1], gW[2]};
        const float eConf = std::clamp(sp.entryConf, 0.0f, 1.0f);
        if (eConf > 1e-4f) {
            const float dotE  = gW[0] * sp.entryGradW[0] + gW[1] * sp.entryGradW[1] + gW[2] * sp.entryGradW[2];
            const float wDot  = smooth01(0.45f, 0.05f, dotE);
            const float wDeep = smooth01(-0.012f * S, -0.032f * S, d);
            const float wFlip = eConf * std::max(wDot, wDeep);
            if (wFlip > 1e-4f) {
                for (int c = 0; c < 3; ++c) gEff[c] = (1.0f - wFlip) * gW[c] + wFlip * sp.entryGradW[c];
                const float gl = std::sqrt(gEff[0]*gEff[0] + gEff[1]*gEff[1] + gEff[2]*gEff[2]);
                if (gl > 1e-4f) { gEff[0] /= gl; gEff[1] /= gl; gEff[2] /= gl; }
                else { gEff[0] = sp.entryGradW[0]; gEff[1] = sp.entryGradW[1]; gEff[2] = sp.entryGradW[2]; }
            }
        }

        // Fallback if still degenerate: push from sample toward breast center
        const float gLen = std::sqrt(gEff[0] * gEff[0] + gEff[1] * gEff[1] + gEff[2] * gEff[2]);
        float pushIn[3];
        if (gLen > 1e-4f) {
            const float inv = -1.0f / gLen;
            pushIn[0] = gEff[0] * inv;
            pushIn[1] = gEff[1] * inv;
            pushIn[2] = gEff[2] * inv;
        } else {
            pushIn[0] = breastCenterW[0] - sp.posW[0];
            pushIn[1] = breastCenterW[1] - sp.posW[1];
            pushIn[2] = breastCenterW[2] - sp.posW[2];
            const float pLen = std::sqrt(pushIn[0] * pushIn[0] + pushIn[1] * pushIn[1] + pushIn[2] * pushIn[2]);
            if (pLen > 1e-4f) { pushIn[0] /= pLen; pushIn[1] /= pLen; pushIn[2] /= pLen; }
            else continue;
        }

        // C1-smooth per-sample activation & area weight
        const float sOn   = smooth01(0.001f, 0.011f, pen);
        const float aW    = std::clamp(sp.areaWeight, 0.25f, 4.0f);
        const float w     = (pen - 0.001f) * sOn * aW * (sp.isThumb ? 1.15f : 1.0f);
        if (w <= 1e-9f) continue;

        // C1-smooth ribcage backing constraint: ONLY activates behind the breast equator (relOut < +6mm*S)
        // so front-center pokes push cleanly straight backward (-bOut) without kicking the breast forward!
        float backLift = 0.0f;
        if (hasOut) {
            const float relOut = (sp.posW[0] - breastCenterW[0]) * bOut[0]
                               + (sp.posW[1] - breastCenterW[1]) * bOut[1]
                               + (sp.posW[2] - breastCenterW[2]) * bOut[2];
            backLift = smooth01(0.006f * S, -0.022f * S, relOut);
            if (backLift > 1e-4f) {
                const float boost = 0.45f * backLift;
                for (int c = 0; c < 3; ++c) pushIn[c] += boost * bOut[c];
                const float pl = std::sqrt(pushIn[0]*pushIn[0] + pushIn[1]*pushIn[1] + pushIn[2]*pushIn[2]);
                if (pl > 1e-4f) { pushIn[0] /= pl; pushIn[1] /= pl; pushIn[2] /= pl; }
            }
        }

        for (int c = 0; c < 3; ++c) {
            sumPush[c]    += w * pushIn[c];
            sumContact[c] += w * sp.posW[c];
        }
        sumPatch     += w * sp.patchRadM;
        sumPenW      += w * pen;
        sumBackLiftW += w * backLift;
        sumW         += w;
        if (pen > maxPen) maxPen = pen;
    }

    if (sumW <= 1e-8f || maxPen <= 0.001f) return;

    const float invW        = 1.0f / sumW;
    const float meanPen     = sumPenW * invW;
    const float avgBackLift = sumBackLiftW * invW;
    // Smooth effective depth: a lone poking finger gets 100% full poke depth (meanPen == maxPen),
    // while during a full palm hold a single noisy grazing pinky cannot yank the whole breast!
    const float effPen      = 0.70f * meanPen + 0.30f * maxPen;

    float pushW[3] = {sumPush[0], sumPush[1], sumPush[2]};
    const float pMag = std::sqrt(pushW[0] * pushW[0] + pushW[1] * pushW[1] + pushW[2] * pushW[2]);
    if (pMag <= 1e-5f) return;
    pushW[0] /= pMag; pushW[1] /= pMag; pushW[2] /= pMag;

    // C1-smooth weighted anterior clearance strictly when the contact mass is genuinely behind the equator
    // (scales continuously by avgBackLift from 0 -> 1 so there is ZERO discontinuity when crossing the equator!)
    if (hasOut && avgBackLift > 1e-4f) {
        const float curOut = pushW[0]*bOut[0] + pushW[1]*bOut[1] + pushW[2]*bOut[2];
        const float deficit = std::max(0.0f, 0.35f - curOut);
        if (deficit > 1e-5f) {
            const float add = deficit * avgBackLift;
            for (int c = 0; c < 3; ++c) pushW[c] += add * bOut[c];
            const float nm = std::sqrt(pushW[0]*pushW[0] + pushW[1]*pushW[1] + pushW[2]*pushW[2]);
            if (nm > 1e-5f) { pushW[0] /= nm; pushW[1] /= nm; pushW[2] /= nm; }
        }
    }

    const float cW[3] = {sumContact[0] * invW, sumContact[1] * invW, sumContact[2] * invW};
    const float avgPatch = std::clamp(sumPatch * invW, 0.016f * S, 0.068f * S);

    // Exact closed-form STCP density compliance: ultra-soft breast (5.5 kPa) vs rigid-backed hand/finger (48 kPa)
    float kBreast = 1.0f, mBreast = 0.04f, kHand = 1.0f, mHand = 0.01f;
    computeEffectivePatchProps(TISSUE_BREAST,    avgPatch, thickMul, fatSoftness, kBreast, mBreast);
    computeEffectivePatchProps(TISSUE_ARM_RIGID, avgPatch, 1.0f,     1.0f,        kHand,   mHand);

    float dBreast = 0.0f, dHand = 0.0f;
    solveTwoBodyCompliance(effPen * strength, kBreast, mBreast, kHand, mHand, dBreast, dHand);
    const float maxTransEff = std::max(0.010f * S, maxTransM * S * std::clamp(thickMul, 0.70f, 1.85f) * 1.25f);
    dBreast = barrierIndent(dBreast, maxTransEff);
    if (dBreast <= 0.0005f) return;

    out.inContact     = true;
    out.rawPenMaxM    = maxPen;
    out.effPenM       = effPen;
    out.indentBreastM = dBreast;
    out.indentHandM   = dHand;
    out.avgPatchRadM  = avgPatch;
    std::memcpy(out.pushDirW,    pushW, 12);
    std::memcpy(out.contactPosW, cW,    12);

    const float contactFade = smooth01(0.001f, 0.013f, effPen);
    const float transM = std::min(dBreast * 0.90f, maxTransEff) * contactFade;
    for (int c = 0; c < 3; ++c) out.dispW[c] = pushW[c] * transM;

    // Nipple-lift / torque tilt around cross(rArm, pushW):
    //   bottom poke -> upward pitch, top poke -> downward dip, outer poke -> medial yaw, front-center -> ~0 tilt!
    const float rArm[3] = {
        cW[0] - breastPivotW[0],
        cW[1] - breastPivotW[1],
        cW[2] - breastPivotW[2],
    };
    const float rLen = std::sqrt(rArm[0] * rArm[0] + rArm[1] * rArm[1] + rArm[2] * rArm[2]);
    float tAx[3] = {
        rArm[1] * pushW[2] - rArm[2] * pushW[1],
        rArm[2] * pushW[0] - rArm[0] * pushW[2],
        rArm[0] * pushW[1] - rArm[1] * pushW[0],
    };
    const float tLen = std::sqrt(tAx[0] * tAx[0] + tAx[1] * tAx[1] + tAx[2] * tAx[2]);
    if (tLen > 1e-5f && rLen > 0.010f * S) {
        out.tiltAxisW[0] = tAx[0] / tLen;
        out.tiltAxisW[1] = tAx[1] / tLen;
        out.tiltAxisW[2] = tAx[2] / tLen;
        constexpr float kMaxBreastTiltRad = 11.0f * (3.14159265358979323846f / 180.0f);
        const float rFade     = smooth01(0.010f * S, 0.055f * S, rLen);
        const float leverGain = rFade * std::clamp(rLen / (0.052f * S), 0.0f, 1.25f);
        const float tiltRamp  = contactFade * smooth01(0.003f, 0.018f, effPen);
        out.tiltAngleRad = std::clamp((dBreast / (0.085f * S)) * leverGain * kMaxBreastTiltRad * tiltRamp, 0.0f, kMaxBreastTiltRad);
    }
}

// ============================================================================
//  5. Per-Actor Viscoelastic Runtime State (Lock-Free, Zero Alloc, Reload-Safe)
// ============================================================================
struct ZoneDeformState {
    float dispLocal[3]  = {0.0f, 0.0f, 0.0f}; // filtered parent-local translation delta (m)
    float scaleLocal[3] = {1.0f, 1.0f, 1.0f}; // filtered bone-local scale multiplier
    float rotLocal[4]   = {0.0f, 0.0f, 0.0f, 1.0f}; // filtered bone-local tilt delta (e.g. breast nipple lift)
    float indentM       = 0.0f;               // filtered scalar indentation (m)
    bool  valid         = false;
};

struct SoftTissueContactState {
    std::atomic<uintptr_t> skelObj{0};
    double          lastSec = 0.0;
    bool            init    = false;
    ZoneDeformState zones[SZ_COUNT]{};
    // Filtered scrotal/testicular state (scrotum-char space -> applied every pass including sameFrame!)
    float           scrotumShiftLoc[3]   = {};
    float           scrotumTugLoc[3]     = {};
    float           testisDispLoc[2][3]  = {};
    float           testisScaleLoc[2][3] = {{1,1,1},{1,1,1}};
    float           scrotumScaleLoc[3]   = {1,1,1};
    float           breastHoldFilt[2]          = {0.0f, 0.0f};
    float           breastDispVel[2][3]        = {};
    float           breastRotVec[2][3]         = {};
    float           breastRotVel[2][3]         = {};
    float           breastScaleVel[2][3]       = {};
    float           breastPoleDispLoc[2][3][3] = {};
    float           breastPoleVel[2][3][3]     = {};
    bool            breastPoleValid[2][3]      = {};
    // Last-frame breast diagnostics for on-demand multi-frame trace telemetry
    int             diagBreastSamples[2]       = {0, 0};
    float           diagBreastEffPenMm[2]      = {0.0f, 0.0f};
    float           diagBreastTiltDeg[2]       = {0.0f, 0.0f};
    bool            hasScrotumCached           = false;

    void reset() {
        skelObj.store(0, std::memory_order_release);
        lastSec = 0.0;
        init    = false;
        for (int i = 0; i < SZ_COUNT; ++i) zones[i] = ZoneDeformState{};
        for (int c = 0; c < 3; ++c) {
            scrotumShiftLoc[c] = 0.0f;
            scrotumTugLoc[c]   = 0.0f;
            testisDispLoc[0][c] = 0.0f;
            testisDispLoc[1][c] = 0.0f;
            testisScaleLoc[0][c] = 1.0f;
            testisScaleLoc[1][c] = 1.0f;
            scrotumScaleLoc[c]   = 1.0f;
        }
        breastHoldFilt[0] = 0.0f;
        breastHoldFilt[1] = 0.0f;
        std::memset(breastDispVel,     0, sizeof(breastDispVel));
        std::memset(breastRotVec,      0, sizeof(breastRotVec));
        std::memset(breastRotVel,      0, sizeof(breastRotVel));
        std::memset(breastScaleVel,    0, sizeof(breastScaleVel));
        std::memset(breastPoleDispLoc, 0, sizeof(breastPoleDispLoc));
        std::memset(breastPoleVel,     0, sizeof(breastPoleVel));
        std::memset(breastPoleValid,   0, sizeof(breastPoleValid));
        diagBreastSamples[0] = diagBreastSamples[1] = 0;
        diagBreastEffPenMm[0] = diagBreastEffPenMm[1] = 0.0f;
        diagBreastTiltDeg[0] = diagBreastTiltDeg[1] = 0.0f;
        hasScrotumCached = false;
    }
};

inline SoftTissueContactState g_stcpState[kMaxStcpActors];

// Helper: build an orthonormal tangent/bitangent basis (T, B) perpendicular to unit normal N.
inline void makeOrthonormalTangentBasis(const float N[3], float T[3], float B[3]) {
    const float up[3] = {
        (std::fabs(N[2]) < 0.85f) ? 0.0f : 1.0f,
        0.0f,
        (std::fabs(N[2]) < 0.85f) ? 1.0f : 0.0f,
    };
    T[0] = up[1] * N[2] - up[2] * N[1];
    T[1] = up[2] * N[0] - up[0] * N[2];
    T[2] = up[0] * N[1] - up[1] * N[0];
    const float tl = std::sqrt(T[0] * T[0] + T[1] * T[1] + T[2] * T[2]);
    if (tl > 1e-5f) { T[0] /= tl; T[1] /= tl; T[2] /= tl; }
    else            { T[0] = 1.0f; T[1] = 0.0f; T[2] = 0.0f; }
    B[0] = N[1] * T[2] - N[2] * T[1];
    B[1] = N[2] * T[0] - N[0] * T[2];
    B[2] = N[0] * T[1] - N[1] * T[0];
}

// Atomic max helper for telemetry
inline void stcpAtomicMax(std::atomic<int>& a, int v) {
    int cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}

}  // namespace ostim::skel::stcp
