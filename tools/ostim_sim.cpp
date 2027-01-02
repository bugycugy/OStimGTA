// tools/ostim_sim.cpp — Bit-Exact Headless C++20 OStimGTA Runtime Simulator & Full-Corpus Auditor.
//
// Compiles the ACTUAL production headers (src/oanim.h, src/ostim_graph.h, src/contact_tracks.h,
// src/self_touch.h, src/body_ik.h, src/ppa_engine.h, src/body_physics.h, src/skeleton_engine.h)
// against live Male & Female GTA VI skeleton dumps (+ MH_C_Penis* from skeleton_male.json).
//
// Build:
//   cl /nologo /std:c++20 /O2 /MT /EHa /utf-8 /bigobj /DOSTIM_HEADLESS_SIM /Isrc /Isdk tools\ostim_sim.cpp /Fe:tools\ostim_sim.exe
#define OSTIM_HEADLESS_SIM 1
#define _CRT_SECURE_NO_WARNINGS 1
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "main.h"

// Minimal VH_API stubs (never linked against ViceHook.dll)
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

#include "json_mini.h"
#include "oanim.h"
#include "ostim_graph.h"
#include "contact_tracks.h"
#include "skeleton_engine.h"

namespace fs = std::filesystem;
using namespace ostim;
using namespace ostim::skel;

// ============================================================================
//  Skeleton Dump Loader (Real GTA VI Male/Female + Genital Sub-Part Injection)
// ============================================================================
struct SkeletonTemplate {
    bool                  isMale = false;
    int                   posedSlots = 0;
    std::vector<BoneInfo> bones;
    std::unordered_map<std::string, int> byLowerName;
};

static std::string toLow(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

static void recomputeBindObj(std::vector<BoneInfo>& bones) {
    const int N = static_cast<int>(bones.size());
    std::vector<uint8_t> st(N, 0);
    auto dfs = [&](auto&& self, int i, int d) -> void {
        if (i < 0 || i >= N || st[i] != 0 || d > 64) return;
        st[i] = 1;
        BoneInfo& b = bones[i];
        const int p = b.parentIndex;
        if (p < 0 || p >= N || p == i) {
            std::memcpy(b.bindObjRot, b.defRot, 16);
            std::memcpy(b.bindObjPos, b.defTrans, 12);
        } else {
            self(self, p, d + 1);
            const BoneInfo& par = bones[p];
            math::qmul(par.bindObjRot, b.defRot, b.bindObjRot);
            qmath::normalize(b.bindObjRot);
            float rt[3];
            math::qrot(par.bindObjRot, b.defTrans, rt);
            b.bindObjPos[0] = par.bindObjPos[0] + rt[0];
            b.bindObjPos[1] = par.bindObjPos[1] + rt[1];
            b.bindObjPos[2] = par.bindObjPos[2] + rt[2];
        }
        st[i] = 2;
    };
    for (int i = 0; i < N; ++i) dfs(dfs, i, 0);
}

static bool loadSkeletonDump(const std::string& dumpPath,
                             const std::string& maleGenitalJsonPath,
                             bool stripGarments,
                             SkeletonTemplate& out) {
    JsonValue root;
    std::string err;
    if (!loadJsonFile(dumpPath, root, &err)) {
        std::cerr << "[ERR] Cannot load skeleton dump (" << dumpPath << "): " << err << "\n";
        return false;
    }
    out = SkeletonTemplate{};
    out.isMale = root["isMale"].asBool(false);

    const JsonValue* jBones = root.find("bones");
    if (!jBones || !jBones->isArray()) return false;

    const auto& arr = jBones->asArray();
    out.bones.reserve(arr.size() + 16);

    int maxSlot = -1;
    std::vector<int> oldToNew(arr.size(), -1);
    for (size_t i = 0; i < arr.size(); ++i) {
        const JsonValue& jb = arr[i];
        const int part = jb["part"].asInt(0);
        const std::string nm = jb["name"].asString();
        const std::string lo = toLow(nm);
        if (stripGarments && part > 0 && lo.rfind("gm_", 0) == 0) continue;

        BoneInfo b{};
        b.globalIndex = static_cast<int>(out.bones.size());
        oldToNew[i]   = b.globalIndex;
        b.partIndex   = part;
        b.slotIndex   = jb["slot"].asInt(-1);
        b.parentIndex = jb["parent"].asInt(-1);
        b.boneId      = jb["boneId"].asUInt32(0);
        b.name        = nm;
        b.nameJoaat   = joaat(nm.c_str());
        b.dofs        = jb["dofs"].asUInt32(0);
        auto readArr = [](const JsonValue* v, float* dst, int cnt, float defLast) {
            if (v && v->isArray() && static_cast<int>(v->asArray().size()) >= cnt) {
                for (int k = 0; k < cnt; ++k) dst[k] = v->asArray()[k].asFloat(k == cnt - 1 ? defLast : 0.0f);
            }
        };
        readArr(jb.find("defQ"), b.defRot, 4, 1.0f);
        readArr(jb.find("defT"), b.defTrans, 3, 0.0f);
        readArr(jb.find("defS"), b.defScale, 3, 1.0f);
        qmath::normalize(b.defRot);
        if (b.slotIndex < 0) b.slotIndex = b.globalIndex;
        maxSlot = std::max(maxSlot, b.slotIndex);
        out.bones.push_back(std::move(b));
    }
    // Remap parent indices & ensure every bone has a unique posed slot
    for (BoneInfo& b : out.bones) {
        if (b.parentIndex >= 0 && b.parentIndex < static_cast<int>(oldToNew.size())) {
            b.parentIndex = oldToNew[b.parentIndex];
        } else {
            b.parentIndex = -1;
        }
    }
    // Reassign clean contiguous slots so every bone (including part > 0 facial/penis) is posed in sim buf
    for (size_t i = 0; i < out.bones.size(); ++i) {
        out.bones[i].slotIndex = static_cast<int>(i);
    }

    for (const BoneInfo& b : out.bones) out.byLowerName[toLow(b.name)] = b.globalIndex;

    // For Male dump without MH_C_Penis*, inject the exact GTA VI VicePeds/MetaPed genital bones
    // from skeleton_male.json (glTF -> GTA VI game space: (x,y,z) -> (x,-z,y), quat -> (qx,-qz,qy,qw)).
    if (out.isMale && out.byLowerName.find("mh_c_penisbase") == out.byLowerName.end() && !maleGenitalJsonPath.empty()) {
        JsonValue groot;
        if (loadJsonFile(maleGenitalJsonPath, groot)) {
            const JsonValue* gbones = groot.find("bones");
            if (gbones && gbones->isArray()) {
                const auto& garr = gbones->asArray();
                static const char* const kGenNames[] = {
                    "MH_C_PenisBase", "MH_C_Penis01", "MH_C_Penis02", "MH_C_Penis03",
                    "MH_C_PenisHead", "MH_C_PenisTip", "MH_C_Scrotum", "MH_C_ScrotumTug",
                    "MH_L_Testicle", "MH_R_Testicle",
                };
                for (const char* want : kGenNames) {
                    const std::string wantLo = toLow(want);
                    for (size_t gi = 0; gi < garr.size(); ++gi) {
                        const std::string gnm = garr[gi]["n"].asString();
                        if (toLow(gnm) != wantLo) continue;
                        const int gp = garr[gi]["p"].asInt(-1);
                        std::string parName = (gp >= 0 && gp < static_cast<int>(garr.size()))
                                                  ? toLow(garr[gp]["n"].asString()) : "";
                        auto pit = out.byLowerName.find(parName);
                        if (pit == out.byLowerName.end()) break;

                        BoneInfo b{};
                        b.globalIndex = static_cast<int>(out.bones.size());
                        b.partIndex   = 2;
                        b.slotIndex   = b.globalIndex;
                        b.parentIndex = pit->second;
                        b.name        = gnm;
                        b.nameJoaat   = joaat(gnm.c_str());
                        const JsonValue* jt = garr[gi].find("t");
                        const JsonValue* jr = garr[gi].find("r");
                        if (jt && jt->isArray() && jt->asArray().size() >= 3) {
                            const float gx = jt->asArray()[0].asFloat(0.0f);
                            const float gy = jt->asArray()[1].asFloat(0.0f);
                            const float gz = jt->asArray()[2].asFloat(0.0f);
                            b.defTrans[0] = gx;
                            b.defTrans[1] = -gz;
                            b.defTrans[2] = gy;
                        }
                        if (jr && jr->isArray() && jr->asArray().size() >= 4) {
                            const float qx = jr->asArray()[0].asFloat(0.0f);
                            const float qy = jr->asArray()[1].asFloat(0.0f);
                            const float qz = jr->asArray()[2].asFloat(0.0f);
                            const float qw = jr->asArray()[3].asFloat(1.0f);
                            b.defRot[0] = qx;
                            b.defRot[1] = -qz;
                            b.defRot[2] = qy;
                            b.defRot[3] = qw;
                            qmath::normalize(b.defRot);
                        }
                        out.byLowerName[wantLo] = b.globalIndex;
                        out.bones.push_back(std::move(b));
                        break;
                    }
                }
            }
        }
    }

    recomputeBindObj(out.bones);
    out.posedSlots = static_cast<int>(out.bones.size());
    return !out.bones.empty();
}

// ============================================================================
//  RAGE-Exact In-Memory Simulated crSkeleton + World Transform
// ============================================================================
struct SimActorRig {
    const SkeletonTemplate* tmpl = nullptr;
    std::vector<float>      buf;       // (2*n + 1) * 12 floats (48 bytes per slot)
    std::vector<float>      objScale;  // cumulative scale per slot (3 floats)
    float                   entPos[3]  = {0.0f, 0.0f, 0.0f};
    float                   entQ[4]    = {0.0f, 0.0f, 0.0f, 1.0f};
    float                   entityScale = 1.0f;
    int                     n = 0;

    void init(const SkeletonTemplate& t) {
        tmpl = &t;
        n    = t.posedSlots;
        buf.assign(static_cast<size_t>(2 * n + 1) * 12, 0.0f);
        objScale.assign(static_cast<size_t>(n) * 3, 1.0f);
        resetToBind();
    }

    void resetToBind() {
        if (!tmpl) return;
        for (int i = 0; i < n; ++i) {
            const BoneInfo& b = tmpl->bones[i];
            float* loc = buf.data() + static_cast<size_t>(i) * 12;
            std::memcpy(loc,     b.defRot,   16);
            std::memcpy(loc + 4, b.defTrans, 12);
            loc[7] = 0.0f;
            std::memcpy(loc + 8, b.defScale, 12);
            loc[11] = 0.0f;
        }
        updateObjectSpace();
    }

    // Exact match to RAGE crSkeleton::Update (SkeletonUpdateBone):
    //   objQ[i] = objQ[p] * locQ[i]
    //   objP[i] = objP[p] + qrot(objQ[p], locT[i] * objS[p])
    //   objS[i] = objS[p] * locS[i]
    void updateObjectSpace() {
        if (!tmpl) return;
        std::vector<uint8_t> done(n, 0);
        auto eval = [&](auto&& self, int i, int depth) -> void {
            if (i < 0 || i >= n || done[i] != 0 || depth > 64) return;
            done[i] = 1;
            const BoneInfo& b = tmpl->bones[i];
            const float* loc = buf.data() + static_cast<size_t>(i) * 12;
            float* obj       = buf.data() + static_cast<size_t>(n + 1 + i) * 12;
            float* os        = objScale.data() + static_cast<size_t>(i) * 3;
            const int p      = b.parentIndex;
            if (p < 0 || p >= n || p == i) {
                std::memcpy(obj, loc, 16);
                qmath::normalize(obj);
                obj[4] = loc[4]; obj[5] = loc[5]; obj[6] = loc[6]; obj[7] = 0.0f;
                os[0] = loc[8]; os[1] = loc[9]; os[2] = loc[10];
                obj[8] = os[0]; obj[9] = os[1]; obj[10] = os[2]; obj[11] = 0.0f;
            } else {
                self(self, p, depth + 1);
                const float* pObj = buf.data() + static_cast<size_t>(n + 1 + p) * 12;
                const float* pS   = objScale.data() + static_cast<size_t>(p) * 3;
                math::qmul(pObj, loc, obj);
                qmath::normalize(obj);
                const float scaledT[3] = {loc[4] * pS[0], loc[5] * pS[1], loc[6] * pS[2]};
                float rt[3];
                math::qrot(pObj, scaledT, rt);
                obj[4] = pObj[4] + rt[0];
                obj[5] = pObj[5] + rt[1];
                obj[6] = pObj[6] + rt[2];
                obj[7] = 0.0f;
                os[0] = pS[0] * loc[8];
                os[1] = pS[1] * loc[9];
                os[2] = pS[2] * loc[10];
                obj[8] = os[0]; obj[9] = os[1]; obj[10] = os[2]; obj[11] = 0.0f;
            }
            done[i] = 2;
        };
        for (int i = 0; i < n; ++i) eval(eval, i, 0);
    }

    bool worldPos(int boneIdx, float out[3]) const {
        if (!tmpl || boneIdx < 0 || boneIdx >= n) return false;
        const float* obj = buf.data() + static_cast<size_t>(n + 1 + boneIdx) * 12;
        const float scaled[3] = {obj[4] * entityScale, obj[5] * entityScale, obj[6] * entityScale};
        float rw[3];
        math::qrot(entQ, scaled, rw);
        out[0] = entPos[0] + rw[0];
        out[1] = entPos[1] + rw[1];
        out[2] = entPos[2] + rw[2];
        return std::isfinite(out[0] + out[1] + out[2]);
    }

    bool worldRot(int boneIdx, float out[4]) const {
        if (!tmpl || boneIdx < 0 || boneIdx >= n) return false;
        const float* obj = buf.data() + static_cast<size_t>(n + 1 + boneIdx) * 12;
        math::qmul(entQ, obj, out);
        qmath::normalize(out);
        return std::isfinite(out[0] + out[1] + out[2] + out[3]);
    }

    // Scene canonical character coordinates (+X right, +Y fwd, +Z up) from GTA world coordinates
    // Since sceneRad=0 and qBasis = R_z(180 deg) maps char (+X,+Y,+Z) <-> GTA world (-X,-Y,+Z):
    bool charPos(int boneIdx, float out[3]) const {
        float wp[3];
        if (!worldPos(boneIdx, wp)) return false;
        out[0] = -wp[0];
        out[1] = -wp[1];
        out[2] =  wp[2];
        return true;
    }

    int findBone(const char* loName) const {
        if (!tmpl) return -1;
        auto it = tmpl->byLowerName.find(loName);
        return (it != tmpl->byLowerName.end()) ? it->second : -1;
    }
};

static SimActorRig g_simRigs[kMaxActors];

static SimActorRig* findSimRig(uintptr_t skelObj) {
    for (int i = 0; i < kMaxActors; ++i) {
        if (reinterpret_cast<uintptr_t>(&g_simRigs[i]) == skelObj) return &g_simRigs[i];
    }
    return nullptr;
}

static void simSkelUpdateCb(uintptr_t skelObj) {
    if (SimActorRig* r = findSimRig(skelObj)) r->updateObjectSpace();
}
static bool simWorldPosCb(uintptr_t skelObj, int boneIdx, float out[3]) {
    SimActorRig* r = findSimRig(skelObj);
    return r ? r->worldPos(boneIdx, out) : false;
}
static bool simWorldRotCb(uintptr_t skelObj, int boneIdx, float out[4]) {
    SimActorRig* r = findSimRig(skelObj);
    return r ? r->worldRot(boneIdx, out) : false;
}

// ============================================================================
//  Independent Ground-Truth GTA VI Anisotropic Body SDF (Built from Live Bones)
// ============================================================================
struct EvalPrim {
    enum Type { Ellipsoid = 0, TaperedCapsule = 1 } type = Ellipsoid;
    float p0[3] = {}, p1[3] = {};
    float qInv[4] = {0, 0, 0, 1};
    float r[3] = {};  // Ellipsoid: rx,ry,rz; TaperedCapsule: rA,rB,invLen
    int   zone = 0;   // 0=pelvis,1=glute,2=waist,3=chest,4=breast,5=head,6=thigh,7=calf,8=arm
};

struct EvalBodySdf {
    std::vector<EvalPrim> prims;

    void build(const SimActorRig& rig, const ActorPoseSlot& slot) {
        prims.clear();
        const float S = slot.entityScale;
        const bool isMale = slot.penis.isMale;

        auto boneP = [&](const char* nm, float out[3]) -> bool {
            int bi = rig.findBone(nm);
            return bi >= 0 && rig.charPos(bi, out);
        };
        auto boneFrame = [&](int boneIdx, const float bindToChar[4], float outQ[4]) -> bool {
            float wq[4];
            if (boneIdx < 0 || !rig.worldRot(boneIdx, wq)) return false;
            // Convert GTA world rot -> scene char frame (qBasisInv = R_z(180))
            const float qz180[4] = {0.0f, 0.0f, 1.0f, 0.0f};
            float qCharObj[4];
            math::qmul(qz180, wq, qCharObj);
            math::qmul(qCharObj, bindToChar, outQ);
            qmath::normalize(outQ);
            return true;
        };
        auto addEll = [&](const float ctr[3], const float qChar[4], float rx, float ry, float rz, int zone) {
            EvalPrim ep{};
            ep.type = EvalPrim::Ellipsoid;
            std::memcpy(ep.p0, ctr, 12);
            math::qconj(qChar, ep.qInv);
            ep.r[0] = rx; ep.r[1] = ry; ep.r[2] = rz;
            ep.zone = zone;
            prims.push_back(ep);
        };
        auto addCone = [&](const float a[3], const float b[3], float rA, float rB, int zone) {
            float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            float L = math::vlen(d);
            if (L < 1e-4f) return;
            EvalPrim ep{};
            ep.type = EvalPrim::TaperedCapsule;
            std::memcpy(ep.p0, a, 12);
            std::memcpy(ep.p1, b, 12);
            ep.r[0] = rA; ep.r[1] = rB; ep.r[2] = 1.0f / L;
            ep.zone = zone;
            prims.push_back(ep);
        };

        float lTh[3], rTh[3], hip[3], sp0[3], sp2[3], sp4[3], neck[3], head[3];
        if (!boneP("skel_l_thigh", lTh) || !boneP("skel_r_thigh", rTh)) return;
        for (int k = 0; k < 3; ++k) hip[k] = 0.5f * (lTh[k] + rTh[k]);
        if (!boneP("skel_spine0", sp0)) std::memcpy(sp0, hip, 12);
        if (!boneP("skel_spine2", sp2)) std::memcpy(sp2, sp0, 12);
        if (!boneP("skel_spine4", sp4)) std::memcpy(sp4, sp2, 12);
        if (!boneP("skel_neck0", neck)) std::memcpy(neck, sp4, 12);
        if (!boneP("skel_head", head))  std::memcpy(head, neck, 12);

        float qPelv[4] = {0,0,0,1}, qChest[4] = {0,0,0,1}, qBelly[4] = {0,0,0,1}, qHead[4] = {0,0,0,1};
        boneFrame(slot.pelvisBoneIdx, slot.aimPelvBindToChar, qPelv);
        boneFrame(slot.chestBoneIdx,  slot.chestBindToChar,   qChest);
        boneFrame(slot.bellyBoneIdx,  slot.bellyBindToChar,   qBelly);
        boneFrame(slot.headBoneIdx,   slot.headBindToChar,    qHead);

        // 1. Pelvis ellipsoid calibrated to live GTA VI surface landmarks (GM_L01_C_Pelvis_* / BM_Stomach_low)
        {
            float off[3] = {0.0f, (isMale ? -0.015f : -0.002f) * S, (isMale ? 0.015f : 0.012f) * S};
            float rOff[3], ctr[3];
            math::qrot(qPelv, off, rOff);
            for (int k = 0; k < 3; ++k) ctr[k] = hip[k] + rOff[k];
            addEll(ctr, qPelv,
                   (isMale ? 0.162f : 0.156f) * S,
                   (isMale ? 0.105f : 0.088f) * S,
                   (isMale ? 0.105f : 0.098f) * S, 0);
        }
        // 2. Glutes L/R (true rear glute volume matching GM_L01_C_Pelvis_LB/RB, behind hip pivot!)
        for (int side = 0; side < 2; ++side) {
            const float sx = (side == 0) ? -1.0f : 1.0f;
            float off[3] = {sx * (isMale ? 0.082f : 0.085f) * S,
                            (isMale ? -0.055f : -0.056f) * S,
                            (isMale ? -0.022f : -0.008f) * S};
            float rw[3], ctr[3];
            math::qrot(qPelv, off, rw);
            for (int k = 0; k < 3; ++k) ctr[k] = hip[k] + rw[k];
            addEll(ctr, qPelv,
                   (isMale ? 0.085f : 0.086f) * S,
                   (isMale ? 0.084f : 0.082f) * S,
                   0.090f * S, 1);
        }
        // 3. Lower torso / waist (anisotropic: back is thin ~6.0cm F, front ~11.2cm F / ~11.5cm M)
        {
            float mid[3];
            for (int k = 0; k < 3; ++k) mid[k] = 0.5f * (sp0[k] + sp2[k]);
            float shift[3] = {0.0f, (isMale ? 0.036f : 0.026f) * S, 0.0f}, rw[3];
            math::qrot(qBelly, shift, rw);
            for (int k = 0; k < 3; ++k) mid[k] += rw[k];
            addEll(mid, qBelly,
                   (isMale ? 0.158f : 0.124f) * S,
                   (isMale ? 0.110f : 0.086f) * S,
                   (isMale ? 0.118f : 0.112f) * S, 2);
        }
        // 4. Upper chest / ribcage (back ~7cm F, sternum ~12.6cm F)
        {
            float mid[3];
            for (int k = 0; k < 3; ++k) mid[k] = 0.55f * sp4[k] + 0.45f * neck[k];
            float shift[3] = {0.0f, (isMale ? 0.072f : 0.056f) * S, -0.015f * S}, rw[3];
            math::qrot(qChest, shift, rw);
            for (int k = 0; k < 3; ++k) mid[k] += rw[k];
            addEll(mid, qChest,
                   (isMale ? 0.175f : 0.142f) * S,
                   (isMale ? 0.112f : 0.096f) * S,
                   (isMale ? 0.130f : 0.125f) * S, 3);
        }
        // 5. Female Breasts (0.30*SEC_*_Full_Breast + 0.70*SEC_*_Mid_Breast mound volume!)
        if (!isMale) {
            for (int side = 0; side < 2; ++side) {
                float pMid[3], pFull[3];
                const char* nmM = (side == 0) ? "sec_l_mid_breast"  : "sec_r_mid_breast";
                const char* nmF = (side == 0) ? "sec_l_full_breast" : "sec_r_full_breast";
                if (boneP(nmM, pMid)) {
                    float ctr[3];
                    if (boneP(nmF, pFull)) {
                        for (int k = 0; k < 3; ++k) ctr[k] = 0.45f * pFull[k] + 0.55f * pMid[k];
                    } else {
                        std::memcpy(ctr, pMid, 12);
                    }
                    addEll(ctr, qChest, 0.058f * S, 0.048f * S, 0.060f * S, 4);
                }
            }
        }
        // 6. Head + Chin
        {
            float hOff[3] = {0.0f, 0.015f * S, 0.065f * S}, rw[3], hCtr[3];
            math::qrot(qHead, hOff, rw);
            for (int k = 0; k < 3; ++k) hCtr[k] = head[k] + rw[k];
            addEll(hCtr, qHead, 0.080f * S, 0.098f * S, 0.105f * S, 5);
            float chin[3];
            if (boneP("bm_chin", chin)) {
                addEll(chin, qHead, 0.042f * S, 0.042f * S, 0.036f * S, 5);
            }
        }
        // 7. Tapered thighs, calves, arms
        float lCa[3], rCa[3], lFt[3], rFt[3];
        if (boneP("skel_l_calf", lCa)) {
            addCone(lTh, lCa, (isMale ? 0.112f : 0.110f) * S, (isMale ? 0.062f : 0.056f) * S, 6);
            if (boneP("skel_l_foot", lFt)) addCone(lCa, lFt, 0.062f * S, 0.036f * S, 7);
        }
        if (boneP("skel_r_calf", rCa)) {
            addCone(rTh, rCa, (isMale ? 0.112f : 0.110f) * S, (isMale ? 0.062f : 0.056f) * S, 6);
            if (boneP("skel_r_foot", rFt)) addCone(rCa, rFt, 0.062f * S, 0.036f * S, 7);
        }
        float lUa[3], lFa[3], lHa[3], rUa[3], rFa[3], rHa[3];
        if (boneP("skel_l_upperarm", lUa) && boneP("skel_l_forearm", lFa)) {
            addCone(lUa, lFa, 0.054f * S, 0.044f * S, 8);
            if (boneP("skel_l_hand", lHa)) addCone(lFa, lHa, 0.043f * S, 0.030f * S, 8);
        }
        if (boneP("skel_r_upperarm", rUa) && boneP("skel_r_forearm", rFa)) {
            addCone(rUa, rFa, 0.054f * S, 0.044f * S, 8);
            if (boneP("skel_r_hand", rHa)) addCone(rFa, rHa, 0.043f * S, 0.030f * S, 8);
        }
    }

    float eval(const float p[3], int* outZone = nullptr, bool skipArms = false) const {
        float bestD = 1e9f;
        int   bestZ = -1;
        for (const EvalPrim& ep : prims) {
            if (skipArms && ep.zone == 8) continue;
            float d = 1e9f;
            if (ep.type == EvalPrim::Ellipsoid) {
                float rel[3] = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
                float loc[3];
                math::qrot(ep.qInv, rel, loc);
                const float x0 = loc[0] / ep.r[0], y0 = loc[1] / ep.r[1], z0 = loc[2] / ep.r[2];
                const float k0 = std::sqrt(x0 * x0 + y0 * y0 + z0 * z0);
                const float x1 = x0 / ep.r[0], y1 = y0 / ep.r[1], z1 = z0 / ep.r[2];
                const float k1 = std::sqrt(x1 * x1 + y1 * y1 + z1 * z1);
                d = (k1 > 1e-6f) ? (k0 * (k0 - 1.0f) / k1) : -std::min({ep.r[0], ep.r[1], ep.r[2]});
            } else {
                const float ba[3] = {ep.p1[0] - ep.p0[0], ep.p1[1] - ep.p0[1], ep.p1[2] - ep.p0[2]};
                const float invL  = ep.r[2];
                const float u[3]  = {ba[0] * invL, ba[1] * invL, ba[2] * invL};
                const float h     = 1.0f / invL;
                const float q[3]  = {p[0] - ep.p0[0], p[1] - ep.p0[1], p[2] - ep.p0[2]};
                const float y     = math::vdot(q, u);
                const float qp[3] = {q[0] - y * u[0], q[1] - y * u[1], q[2] - y * u[2]};
                const float x     = math::vlen(qp);
                const float rA    = ep.r[0], rB = ep.r[1];
                const float b     = (rA - rB) * invL;
                const float a     = std::sqrt(std::max(0.0f, 1.0f - b * b));
                const float k     = -b * x + a * y;
                if (k < 0.0f) {
                    d = std::sqrt(x * x + y * y) - rA;
                } else if (k > a * h) {
                    const float dy = y - h;
                    d = std::sqrt(x * x + dy * dy) - rB;
                } else {
                    d = a * x + b * y - rA;
                }
            }
            if (d < bestD) { bestD = d; bestZ = ep.zone; }
        }
        if (outZone) *outZone = bestZ;
        return bestD;
    }
};

// ============================================================================
//  Scene Setup & Exact Evaluation Mirror (matches ostim_thread.h)
// ============================================================================
static bool containsAny(const std::string& hay, std::initializer_list<const char*> needles) {
    for (const char* nd : needles) if (hay.find(nd) != std::string::npos) return true;
    return false;
}

static void setupPenisModes(const SceneNode& node, ActivePoseState& st) {
    const int nAct = std::min<int>(static_cast<int>(node.actors.size()), kMaxActors);
    bool anyFlag = false;
    for (const SceneActionRef& ref : node.actions) {
        const std::string aid = toLow(ref.type);
        const bool actOral = containsAny(aid, {
            "blowjob", "cunnilingus", "fellatio", "deepthroat", "facefuck", "rimjob",
            "anilingus", "facesit", "vulvallicking", "penilelicking", "suckingnipple", "oral", "69"
        });
        const bool actHandjob = !actOral && containsAny(aid, {
            "handjob", "jerking", "stroking", "masturbat", "rubbingpenis", "wank"
        });
        const bool actBoobjob = !actOral && !actHandjob && containsAny(aid, {
            "boobjob", "titfuck", "titjob"
        });
        const bool actOther = !actOral && !actHandjob && !actBoobjob && containsAny(aid, {
            "vaginal", "anal", "footjob", "thighjob", "grinding", "tribbing", "frot",
            "cowgirl", "missionary", "doggy", "penetration", "intercourse", "sex"
        });
        if (actOral) {
            if (ref.actor >= 0 && ref.actor < nAct) {
                st.actors[ref.actor].facial.isGivingOral = true;
                st.actors[ref.actor].facial.oralJawExtra = 0.85f;
                if (ref.target >= 0 && ref.target < nAct && ref.target != ref.actor &&
                    st.actors[ref.actor].facial.oralTargetIdx < 0) {
                    st.actors[ref.actor].facial.oralTargetIdx = static_cast<int8_t>(ref.target);
                }
                anyFlag = true;
            }
            if (ref.target >= 0 && ref.target < nAct && ref.target != ref.actor) {
                st.actors[ref.target].facial.penisTargetMode = PenisTargetMode::Oral;
                anyFlag = true;
            }
        } else if (actHandjob) {
            int t = (ref.target >= 0 && ref.target < nAct) ? ref.target : ref.actor;
            if (t >= 0 && t < nAct && st.actors[t].facial.penisTargetMode != PenisTargetMode::Oral) {
                st.actors[t].facial.penisTargetMode = PenisTargetMode::Handjob;
                anyFlag = true;
            }
        } else if (actBoobjob) {
            int t = (ref.target >= 0 && ref.target < nAct) ? ref.target : ref.actor;
            if (t >= 0 && t < nAct && st.actors[t].facial.penisTargetMode != PenisTargetMode::Oral) {
                st.actors[t].facial.penisTargetMode = PenisTargetMode::Boobjob;
                anyFlag = true;
            }
        } else if (actOther) {
            auto mark = [&](int s) {
                if (s >= 0 && s < nAct && st.actors[s].facial.penisTargetMode == PenisTargetMode::None) {
                    st.actors[s].facial.penisTargetMode = PenisTargetMode::Other;
                }
            };
            mark(ref.actor);
            mark(ref.target);
        }
    }
    for (const SceneActionRef& ref : node.actions) {
        const std::string aid = toLow(ref.type);
        PenisTargetMode m = PenisTargetMode::None;
        if (aid == "vaginalsex") m = PenisTargetMode::Vaginal;
        else if (aid == "analsex") m = PenisTargetMode::Anal;
        if (m == PenisTargetMode::None) continue;
        if (ref.actor >= 0 && ref.actor < nAct && ref.target >= 0 && ref.target < nAct && ref.target != ref.actor) {
            st.actors[ref.actor].facial.penisTargetMode = m;
            st.actors[ref.actor].facial.penisTargetIdx  = static_cast<int8_t>(ref.target);
        }
    }
    if (!anyFlag) {
        std::string meta = toLow(node.id + " " + node.displayName);
        for (const auto& t : node.tags) meta += " " + toLow(t);
        if (containsAny(meta, {"blowjob", "bj", "oral", "deepthroat", "facefuck"})) {
            for (int i = 0; i < nAct; ++i) {
                if (st.actors[i].penis.isMale) st.actors[i].facial.penisTargetMode = PenisTargetMode::Oral;
                else { st.actors[i].facial.isGivingOral = true; st.actors[i].facial.oralJawExtra = 0.85f; }
            }
        } else if (containsAny(meta, {"handjob", "hj", "jerking"})) {
            for (int i = 0; i < nAct; ++i) {
                if (st.actors[i].penis.isMale) st.actors[i].facial.penisTargetMode = PenisTargetMode::Handjob;
            }
        }
    }
}

struct SceneMetrics {
    std::string sceneId;
    std::string pack;
    int   speedIdx = 0;
    int   actorCount = 0;
    bool  isBj = false;
    bool  is2hBj = false;
    bool  isHj = false;
    bool  isPen = false;
    bool  isBoobjob = false;

    float maxHandClipMm   = 0.0f;
    float meanHandClipMm  = 0.0f;
    float maxFingerClipMm = 0.0f;
    float maxContactGapMm = 0.0f;
    float meanContactGapMm= 0.0f;
    int   splayTotal      = 0;
    int   splayPreserved  = 0;
    float maxDirErrDeg    = 0.0f;
    float meanDirErrDeg   = 0.0f;
    float maxWristTwistLoss = 0.0f;  // male wrist roll drop check
    float loopSeamMm      = 0.0f;
    float bjMouthShaftMm  = -1.0f;
    float bjChinExitMm    = 0.0f;
    float bjHandPerpMm    = -1.0f;
    float bjHandMaxPerpMm = -1.0f;
    float bjHandOverlapMm = 0.0f;
    float bjHandLipClipMm = 0.0f;
    float penBellyExitMm  = 0.0f;
    float cavPerpMm       = -1.0f;
    float minGripPipDeg   = 999.0f;  // claw-uncurling detector on active gripping hands (>= 20 deg!)
    float maxPenisSegBendDeg = 0.0f; // per-segment kink detector across Penis01..Head (<= 20 deg!)
    double avgFrameUs     = 0.0;
};

static float distPointToPolyline(const float p[3], const float pts[][3], int cnt, float* outS = nullptr) {
    float bestD = 1e9f;
    float accumS = 0.0f, bestS = 0.0f;
    for (int i = 0; i + 1 < cnt; ++i) {
        float cp[3], t = 0.0f;
        math::closestPointOnSegment(p, pts[i], pts[i + 1], cp, t);
        const float diff[3] = {p[0] - cp[0], p[1] - cp[1], p[2] - cp[2]};
        const float d = math::vlen(diff);
        const float seg[3] = {pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1], pts[i + 1][2] - pts[i][2]};
        const float segL = math::vlen(seg);
        if (d < bestD) { bestD = d; bestS = accumS + t * segL; }
        accumS += segL;
    }
    if (outS) *outS = bestS;
    return bestD;
}

static bool simulateScene(const GraphTable& lib,
                          const SceneNode& node,
                          int speedIdx,
                          int numFrames,
                          const SkeletonTemplate& maleTmpl,
                          const SkeletonTemplate& femaleTmpl,
                          OAnimCache& animCache,
                          SceneMetrics& outM,
                          JsonValue* outDump = nullptr) {
    const int nAct = std::min<int>(static_cast<int>(node.actors.size()), kMaxActors);
    if (nAct <= 0 || speedIdx < 0 || speedIdx >= static_cast<int>(node.speeds.size())) return false;

    outM = SceneMetrics{};
    outM.sceneId    = node.id;
    outM.pack       = node.modpack;
    outM.speedIdx   = speedIdx;
    outM.actorCount = nAct;

    ActivePoseState st{};
    st.actorCount = nAct;
    static uint32_t s_gen = 1;
    st.publishGen = ++s_gen;

    const contacts::Track* trk = contacts::find(node.id, speedIdx);

    // Determine actor sexes (default M+F for 2P if unspecified)
    std::vector<bool> isMale(nAct, false);
    for (int i = 0; i < nAct; ++i) {
        const std::string sx = toLow(node.actors[i].intendedSex);
        if (sx == "male") isMale[i] = true;
        else if (sx == "female") isMale[i] = false;
        else isMale[i] = (i == 0 && nAct >= 2);
    }

    float maxDur = 0.0f;
    for (int i = 0; i < nAct; ++i) {
        const SkeletonTemplate& tmpl = isMale[i] ? maleTmpl : femaleTmpl;
        g_simRigs[i].init(tmpl);

        SkelView sv{};
        sv.obj        = reinterpret_cast<uintptr_t>(&g_simRigs[i]);
        sv.buf        = 0;
        sv.n          = tmpl.posedSlots;
        sv.totalBones = static_cast<uint32_t>(tmpl.bones.size());

        ActorPoseSlot& a = st.actors[i];
        if (!bindActorSkeletonFromBones(sv, tmpl.bones, isMale[i], a)) return false;

        // Resolve animation clip for this actor/speed via GraphTable::animFileFor
        const std::string animEv = lib.animFileFor(node, speedIdx, i);
        if (animEv.empty()) return false;
        auto clip = animCache.get(animEv);
        if (!clip) return false;

        st.keepAlive[i]    = clip;
        a.active           = true;
        a.playing          = true;
        a.clip             = clip.get();
        a.looping          = clip->isLooping() && !node.isTransition;
        a.speed            = 1.0f;
        a.anchorClipTime   = 0.0f;
        a.anchorQpcSec     = 0.0;
        a.contactTrack     = trk;
        a.sceneSlot        = static_cast<int8_t>(i);
        a.penis.sosBend    = node.actors[i].sosBend;
        a.facial.lowerUndressed = true;
        a.facial.excitement01   = 0.65f;
        maxDur = std::max(maxDur, clip->duration());
    }
    if (maxDur < 1e-4f) maxDur = 1.0f;

    // Exact scale calculation matching ostim_thread.h::recomputeActorScales
    constexpr float kSkyHipH = 0.981864f, kSkyMouthH = 1.6641f;
    std::vector<float> normH(nAct, 1.0f), sScene(nAct, 1.0f);
    for (int i = 0; i < nAct; ++i) {
        const ActorPoseSlot& a = st.actors[i];
        normH[i]  = std::clamp(0.5f * (a.hipToSole / kSkyHipH + a.bindMouthHeight / kSkyMouthH), 0.75f, 1.25f);
        sScene[i] = std::clamp(node.actors[i].scale > 0.1f ? node.actors[i].scale : 1.0f, 0.85f, 1.15f);
    }
    const float sceneScale = std::clamp(normH[0] / sScene[0], 0.88f, 1.04f);
    for (int i = 0; i < nAct; ++i) {
        ActorPoseSlot& a = st.actors[i];
        float entSc = 1.0f;
        if (nAct >= 2 && i > 0) {
            float fit = sceneScale * sScene[i] / normH[i];
            entSc = std::clamp(fit, 0.92f, 1.08f);
        }
        a.entityScale = entSc;
        a.actorScale  = sScene[i];
        a.sceneScale  = sceneScale;
        a.alignScale  = 1.0f;
        g_simRigs[i].entityScale = entSc;

        // Compute clip-mean entityRootChar (exact match to SkeletonManager::recomputeEntityRootMean)
        float sumRoot[3] = {};
        const int nf = std::max(1, static_cast<int>(a.clip->header.numFrames));
        SampledPose sp{};
        for (int f = 0; f < nf; ++f) {
            const float ft = (nf > 1) ? (a.clip->duration() * static_cast<float>(f) / static_cast<float>(nf - 1)) : 0.0f;
            a.clip->sampleInto(ft, sp, a.looping);
            float tp[3];
            computeTargetPelvChar(a, sp.rootPos, sp.rootRotDelta, tp);
            sumRoot[0] += tp[0]; sumRoot[1] += tp[1]; sumRoot[2] += tp[2];
        }
        a.entityRootChar[0] = sumRoot[0] / nf;
        a.entityRootChar[1] = sumRoot[1] / nf;
        a.entityRootChar[2] = sumRoot[2] / nf;
        a.useEntityRootPos  = true;

        const SceneOffset& ao = node.actors[i].offset;
        a.sceneLocalOff[0] = ao.x;
        a.sceneLocalOff[1] = ao.y;
        a.sceneLocalOff[2] = ao.z;
        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
        a.sceneLocalYawRad = -ao.rot * kDegToRad;

        // Entity world pos/rot matching applyActorTransform (sceneOrigin = 0, sceneRad = 0)
        g_simRigs[i].entPos[0] = -(a.entityRootChar[0] + ao.x) - a.rootBindT[0] * entSc;
        g_simRigs[i].entPos[1] = -(a.entityRootChar[1] + ao.y) - a.rootBindT[1] * entSc;
        g_simRigs[i].entPos[2] =  (a.entityRootChar[2] + ao.z) - a.rootBindT[2] * entSc;
        const float halfH = 0.5f * a.sceneLocalYawRad;
        g_simRigs[i].entQ[0] = 0.0f; g_simRigs[i].entQ[1] = 0.0f;
        g_simRigs[i].entQ[2] = std::sin(halfH); g_simRigs[i].entQ[3] = std::cos(halfH);
    }

    setupPenisModes(node, st);

    // Reset per-actor caches & PPA/aim state cleanly between scenes
    for (int i = 0; i < kMaxActors; ++i) {
        g_ikCache[i].seq.store(0, std::memory_order_relaxed);
        g_bodyIkCache[i].seq.store(0, std::memory_order_relaxed);
        g_handShiftCache[i].seq.store(0, std::memory_order_relaxed);
        g_oralAim[i].skelObj = 0;
        g_oralAim[i].pitchDeltaDeg = 0.0f;
        g_oralAim[i].yawRad = 0.0f;
        g_oralAim[i].lenBoost = 1.0f;
        g_oralAim[i].lastSec = 0.0;
        g_oralAim[i].oralPartner = -1;
        g_oralAim[i].gripMask = 0;
        g_oralAim[i].partnerDist = 1.0f;
        g_oralAim[i].partnerIdx = -1;
        g_oralAim[i].isPenetrating = false;
        g_oralAim[i].hardWallClamped = false;
        g_oralAim[i].useDirectElastic = false;
        g_oralAim[i].gripLock01 = 0.0f;
        g_oralAim[i].elasticPublishGen = 0;
        g_oralAim[i].elasticState.reset();
        std::memset(g_oralAim[i].appliedBaseShiftPar, 0, sizeof(g_oralAim[i].appliedBaseShiftPar));
        g_oralAim[i].splineSeq.store(0, std::memory_order_relaxed);
        g_oralAim[i].appliedErect = 0.0f;
        g_actorBoobjobSqueeze[i].store(0.0f, std::memory_order_relaxed);
        g_actorContactCache[i].seq.store(0, std::memory_order_relaxed);
        g_actorContactCache[i].skelObj = 0;
        g_actorContactCache[i].gripPublishGen = 0;
        g_actorContactCache[i].openLoopGrip[0] = penisgrip::HandGripDescriptor{};
        g_actorContactCache[i].openLoopGrip[1] = penisgrip::HandGripDescriptor{};
        g_softScaleDamper[i].init = false;
        g_bodyPhysState[i].init = false;
        ostim::ppa::resetActor(i);
    }

    // Classify scene type
    for (const auto& act : node.actions) {
        const std::string t = toLow(act.type);
        if (containsAny(t, {"blowjob", "deepthroat", "facefuck"})) outM.isBj = true;
        if (containsAny(t, {"handjob", "jerking", "stroking"}))    outM.isHj = true;
        if (t == "vaginalsex" || t == "analsex")                   outM.isPen = true;
        if (containsAny(t, {"boobjob", "titfuck"}))                outM.isBoobjob = true;
    }
    outM.is2hBj = outM.isBj && outM.isHj;

    // Sample frames (including warm-up passes so 1-frame aim / PPA settle just like in-game)
    double totalUs = 0.0;
    int    poseCalls = 0;
    double clipSum = 0.0; int clipCnt = 0;
    double gapSum  = 0.0; int gapCnt  = 0;
    double dirSum  = 0.0; int dirCnt  = 0;
    double bjMouthSum = 0.0; int bjMouthCnt = 0;
    double bjHandSum  = 0.0; int bjHandCnt  = 0;
    double cavPerpSum = 0.0; int cavPerpCnt = 0;

    JsonValue dumpFrames = JsonValue::array();

    double simClockSec = 10.0;
    for (int fi = 0; fi < numFrames; ++fi) {
        const double tSec = (numFrames > 1)
            ? (static_cast<double>(maxDur) * static_cast<double>(fi) / static_cast<double>(numFrames))
            : 0.0;

        // Monotonic 60-FPS wall-clock stepping (16ms/tick) while sampling clip at tSec:
        // avoids artificial >0.25s stale-cache timeouts between sparse audit frames (never happens at 60 FPS live!).
        const int warmup = (fi == 0) ? 5 : 2;
        for (int w = 0; w < warmup; ++w) {
            simClockSec += 0.016;
            sim::g_nowSec = simClockSec;
            // Shift anchorQpcSec so clip evaluates at exact tSec
            for (int i = 0; i < nAct; ++i) {
                st.actors[i].anchorQpcSec   = sim::g_nowSec;
                st.actors[i].anchorClipTime = static_cast<float>(tSec);
            }
            for (int i = 0; i < nAct; ++i) {
                g_simRigs[i].resetToBind();
                const auto t0 = std::chrono::high_resolution_clock::now();
                applyPoseToActor(&st, i, st.actors[i],
                                 st.actors[i].skelObj,
                                 reinterpret_cast<uintptr_t>(g_simRigs[i].buf.data()),
                                 g_simRigs[i].n, 0, 0);
                const auto t1 = std::chrono::high_resolution_clock::now();
                if (w == warmup - 1) {
                    totalUs += std::chrono::duration<double, std::micro>(t1 - t0).count();
                    ++poseCalls;
                }
            }
        }

        // Build ground-truth anisotropic GTA VI body SDFs for all actors at this frame
        std::vector<EvalBodySdf> sdfs(nAct);
        for (int i = 0; i < nAct; ++i) sdfs[i].build(g_simRigs[i], st.actors[i]);

        // Reconstruct source poses & anisotropic source SDFs (in scene char frame) for direction & contact fidelity comparison
        std::vector<SampledPose> srcPoses(nAct);
        std::vector<sdf::FrameBodySdf> srcSdfs(nAct);
        float srcJoints[kMaxActors][kContactJointCount][3];
        for (int i = 0; i < nAct; ++i) {
            sampleActorPoseAt(st.actors[i], sim::g_nowSec, srcPoses[i]);
            const float invSc = 1.0f / st.actors[i].sceneScale;
            const float sOff[3] = {
                st.actors[i].sceneLocalOff[0] * invSc,
                st.actors[i].sceneLocalOff[1] * invSc,
                st.actors[i].sceneLocalOff[2] * invSc,
            };
            reconstructSkyrimPose(srcPoses[i], st.actors[i].actorScale * st.actors[i].alignScale, sOff,
                                  st.actors[i].sceneLocalYawRad, srcJoints[i], st.actors[i].penis.isMale);
            const float pSc = (st.actors[i].sceneScale > 0.25f) ? st.actors[i].sceneScale : 1.0f;
            const float aSc = (st.actors[i].actorScale > 0.25f) ? st.actors[i].actorScale : 1.0f;
            sdf::buildSourceFrameSdf(srcPoses[i], srcJoints[i], pSc, pSc * aSc,
                                     st.actors[i].sceneLocalYawRad, st.actors[i].penis.isMale, srcSdfs[i]);
        }

        // --- Metric 1: Limb Direction Cosine Error (GTA posed vs Source) ---
        static const struct { const char* a; const char* b; int sA; int sB; } kLimbs[] = {
            {"skel_l_upperarm", "skel_l_forearm", SLOT_L_UPPERARM, SLOT_L_FOREARM},
            {"skel_r_upperarm", "skel_r_forearm", SLOT_R_UPPERARM, SLOT_R_FOREARM},
            {"skel_l_forearm",  "skel_l_hand",    SLOT_L_FOREARM,  SLOT_L_HAND},
            {"skel_r_forearm",  "skel_r_hand",    SLOT_R_FOREARM,  SLOT_R_HAND},
            {"skel_l_thigh",    "skel_l_calf",    SLOT_L_THIGH,    SLOT_L_CALF},
            {"skel_r_thigh",    "skel_r_calf",    SLOT_R_THIGH,    SLOT_R_CALF},
            {"skel_l_calf",     "skel_l_foot",    SLOT_L_CALF,     SLOT_L_FOOT},
            {"skel_r_calf",     "skel_r_foot",    SLOT_R_CALF,     SLOT_R_FOOT},
            {"skel_spine0",     "skel_neck0",     SLOT_SPINE0,     SLOT_NECK},
        };
        for (int i = 0; i < nAct; ++i) {
            for (const auto& lm : kLimbs) {
                float pA[3], pB[3];
                const int iA = g_simRigs[i].findBone(lm.a), iB = g_simRigs[i].findBone(lm.b);
                if (iA < 0 || iB < 0 || !g_simRigs[i].charPos(iA, pA) || !g_simRigs[i].charPos(iB, pB)) continue;
                float gV[3] = {pB[0] - pA[0], pB[1] - pA[1], pB[2] - pA[2]};
                float sV[3] = {
                    srcJoints[i][lm.sB][0] - srcJoints[i][lm.sA][0],
                    srcJoints[i][lm.sB][1] - srcJoints[i][lm.sA][1],
                    srcJoints[i][lm.sB][2] - srcJoints[i][lm.sA][2],
                };
                if (math::vnorm(gV) && math::vnorm(sV)) {
                    const float deg = std::acos(std::clamp(math::vdot(gV, sV), -1.0f, 1.0f)) * 57.29578f;
                    dirSum += deg; ++dirCnt;
                    outM.maxDirErrDeg = std::max(outM.maxDirErrDeg, deg);
                }
            }
        }

        // --- Metric 2: Male Wrist Twist Overwrite Check ---
        for (int i = 0; i < nAct; ++i) {
            if (!st.actors[i].penis.isMale) continue;
            for (int side = 0; side < 2; ++side) {
                const auto& tr = st.actors[i].twist[side];
                if (tr.handSlot < 0 || tr.rollCount <= 0) continue;
                const float* hq = g_simRigs[i].buf.data() + static_cast<size_t>(tr.handSlot) * 12;
                float hTw[4];
                if (twistAbout(tr.handDefQ, hq, tr.axis, true, hTw)) {
                    const float handTwistDeg = 2.0f * std::acos(std::clamp(hTw[3], -1.0f, 1.0f)) * 57.29578f;
                    const float* rq = g_simRigs[i].buf.data() + static_cast<size_t>(tr.rollSlot[0]) * 12;
                    float rTw[4];
                    float rollDeg = 0.0f;
                    if (twistAbout(tr.rollDefQ[0], rq, tr.axis, true, rTw)) {
                        rollDeg = 2.0f * std::acos(std::clamp(rTw[3], -1.0f, 1.0f)) * 57.29578f;
                    }
                    const float expected = handTwistDeg * tr.rollFrac[0];
                    if (expected > 5.0f) {
                        outM.maxWristTwistLoss = std::max(outM.maxWristTwistLoss, std::max(0.0f, expected - rollDeg));
                    }
                }
            }
        }

        // --- Metric 3: Hand-to-Body Surface Clipping, Gaps & Splayed-Finger Preservation ---
        for (int i = 0; i < nAct; ++i) {
            for (int side = 0; side < 2; ++side) {
                const char sc = (side == 0) ? 'l' : 'r';
                char bnm[40];
                std::snprintf(bnm, sizeof(bnm), "skel_%c_hand", sc);
                float pHeel[3];
                const int iHa = g_simRigs[i].findBone(bnm);
                if (iHa < 0 || !g_simRigs[i].charPos(iHa, pHeel)) continue;

                // Palm center (midpoint of Finger11..41) & 5 fingertips
                float pPalm[3] = {}, pTips[5][3] = {};
                int mcpCnt = 0;
                bool hasTips[5] = {};
                for (int f = 0; f < 5; ++f) {
                    int b2 = -1, b1 = -1;
                    if (f == 0) {
                        std::snprintf(bnm, sizeof(bnm), "skel_%c_finger01", sc); b1 = g_simRigs[i].findBone(bnm);
                        std::snprintf(bnm, sizeof(bnm), "skel_%c_finger02", sc); b2 = g_simRigs[i].findBone(bnm);
                    } else {
                        std::snprintf(bnm, sizeof(bnm), "skel_%c_finger%d1", sc, f);
                        int bm = g_simRigs[i].findBone(bnm);
                        float pm[3];
                        if (bm >= 0 && g_simRigs[i].charPos(bm, pm)) {
                            for (int d = 0; d < 3; ++d) pPalm[d] += pm[d];
                            ++mcpCnt;
                        }
                        std::snprintf(bnm, sizeof(bnm), "skel_%c_finger%d2", sc, f); b1 = g_simRigs[i].findBone(bnm);
                        std::snprintf(bnm, sizeof(bnm), "skel_%c_finger%d3", sc, f); b2 = g_simRigs[i].findBone(bnm);
                    }
                    float q1[3], q2[3];
                    if (b1 >= 0 && b2 >= 0 && g_simRigs[i].charPos(b1, q1) && g_simRigs[i].charPos(b2, q2)) {
                        for (int d = 0; d < 3; ++d) pTips[f][d] = q2[d] + 0.8f * (q2[d] - q1[d]);
                        hasTips[f] = true;
                    }
                }
                if (mcpCnt > 0) for (int d = 0; d < 3; ++d) pPalm[d] = 0.5f * pHeel[d] + 0.5f * (pPalm[d] / mcpCnt);
                else std::memcpy(pPalm, pHeel, 12);

                // Evaluate GTA hand against all bodies (partner & self non-arm)
                float minHeelD = 1e9f, minPalmD = 1e9f, minTipD = 1e9f;
                int   closestBody = -1, closestZone = -1;
                for (int bi = 0; bi < nAct; ++bi) {
                    const bool isSelf = (bi == i);
                    int zH = -1, zP = -1;
                    const float dH = sdfs[bi].eval(pHeel, &zH, isSelf) - 0.014f;
                    const float dP = sdfs[bi].eval(pPalm, &zP, isSelf) - 0.012f;
                    if (dH < minHeelD) { minHeelD = dH; closestBody = bi; closestZone = zH; }
                    if (dP < minPalmD) { minPalmD = dP; if (dP < minHeelD) { closestBody = bi; closestZone = zP; } }
                    for (int f = 0; f < 5; ++f) {
                        if (!hasTips[f]) continue;
                        const float dT = sdfs[bi].eval(pTips[f], nullptr, isSelf) - 0.007f;
                        minTipD = std::min(minTipD, dT);
                    }
                }
                const float handClipMm = std::max(0.0f, -std::min(minHeelD, minPalmD)) * 1000.0f;
                const float tipClipMm  = std::max(0.0f, -minTipD) * 1000.0f;
                if (handik::g_traceHandIk && (handClipMm > 5.0f || tipClipMm > 5.0f)) {
                    std::printf("  [EVAL A%d %cH] handClip=%.1fmm(H=%.1f,P=%.1f,b=%d,z=%d) tipClip=%.1fmm pHeel=(%.3f,%.3f,%.3f) pTip2=(%.3f,%.3f,%.3f)\n",
                                i, sc, handClipMm, minHeelD*1000.f, minPalmD*1000.f, closestBody, closestZone, tipClipMm,
                                pHeel[0], pHeel[1], pHeel[2], pTips[2][0], pTips[2][1], pTips[2][2]);
                }
                outM.maxHandClipMm   = std::max(outM.maxHandClipMm, handClipMm);
                outM.maxFingerClipMm = std::max(outM.maxFingerClipMm, tipClipMm);
                clipSum += handClipMm; ++clipCnt;

                // Source clearance check for gap & splayed-finger partial contact detection (true anisotropic source SDF!)
                if (closestBody >= 0) {
                    const float pSc = (st.actors[i].sceneScale > 0.25f) ? st.actors[i].sceneScale : 1.0f;
                    const float aSc = (st.actors[i].actorScale > 0.25f) ? st.actors[i].actorScale : 1.0f;
                    const float hSc = pSc * aSc;
                    float sHeel[3], sPalm[3], sMcp[3], sTips[5][3];
                    bool hasSrcTips = false;
                    handik::evalSourceHandLandmarks(srcPoses[i], srcJoints[i][side == 0 ? SLOT_L_HAND : SLOT_R_HAND],
                                                    pSc, aSc, st.actors[i].sceneLocalYawRad,
                                                    st.actors[i].penis.isMale, side,
                                                    sHeel, sPalm, sMcp, sTips, hasSrcTips);
                    const bool skipSrcArms = (closestBody == i);
                    const float srcWClr = srcSdfs[closestBody].eval(sHeel, skipSrcArms) - handik::kHeelRadius * hSc;
                    const float srcPClr = srcSdfs[closestBody].eval(sPalm, skipSrcArms) - handik::kPalmRadius * hSc;
                    const float srcMClr = srcSdfs[closestBody].eval(sMcp,  skipSrcArms) - handik::kPalmRadius * hSc;
                    float srcMeanTipClr = 0.0f;
                    float bestSrcClr = std::min({srcWClr, srcPClr, srcMClr});
                    if (hasSrcTips) {
                        for (int f = 0; f < 5; ++f) {
                            const float cT = srcSdfs[closestBody].eval(sTips[f], skipSrcArms) - handik::kPhalRad[2] * hSc;
                            bestSrcClr = std::min(bestSrcClr, cT);
                            if (f >= 1) srcMeanTipClr += 0.25f * cT;
                        }
                    } else {
                        srcMeanTipClr = srcMClr;
                    }
                    // If source hand genuinely touched (< 1.5 cm) and not a BJ/HJ shaft-gripping scene, measure gap
                    if (bestSrcClr < 0.015f && !outM.isBj && !outM.isHj) {
                        const float gtaMinClr = std::min({minHeelD, minPalmD, minTipD});
                        if (gtaMinClr > 0.0f) {
                            const float gapMm = gtaMinClr * 1000.0f;
                            outM.maxContactGapMm = std::max(outM.maxContactGapMm, gapMm);
                            gapSum += gapMm; ++gapCnt;
                        }
                        // Intentional partial-contact check: heel touched (< 1.5cm) while knuckles/tips splayed away (> 1.8cm further out)
                        if (srcWClr < 0.015f && (srcMClr - srcWClr > 0.015f || (hasSrcTips && srcMeanTipClr - srcWClr > 0.022f))) {
                            ++outM.splayTotal;
                            float meanTipClr = 0.0f; int tc = 0;
                            for (int f = 1; f < 5; ++f) {
                                if (!hasTips[f]) continue;
                                meanTipClr += sdfs[closestBody].eval(pTips[f], nullptr, closestBody == i) - 0.007f;
                                ++tc;
                            }
                            if (tc > 0) meanTipClr /= tc;
                            if (minHeelD < 0.020f && minHeelD > -0.015f && meanTipClr > 0.012f) {
                                ++outM.splayPreserved;
                            } else if (handik::g_traceHandIk) {
                                std::printf("  [EVAL SPLAY FAIL A%d %cH] srcW=%.1f srcM=%.1f srcTip=%.1f gtaHeel=%.1fmm meanTipClr=%.1fmm (b=%d,z=%d)\n",
                                            i, sc, srcWClr*1000.f, srcMClr*1000.f, srcMeanTipClr*1000.f,
                                            minHeelD*1000.f, meanTipClr*1000.f, closestBody, closestZone);
                            }
                        }
                    }
                }
            }
        }

        // --- Metric 4: Genital / Two-Handed BJ / Handjob / Penetration Metrics ---
        for (int mi = 0; mi < nAct; ++mi) {
            const ActorPoseSlot& ma = st.actors[mi];
            if (!ma.penis.hasPenis || ma.penis.sosBend <= -10) continue;
            float shaftPts[6][3];
            int shaftCnt = 0;
            for (int k = 0; k < 6; ++k) {
                if (ma.penis.boneIdx[k] >= 0 && g_simRigs[mi].charPos(ma.penis.boneIdx[k], shaftPts[shaftCnt])) {
                    ++shaftCnt;
                }
            }
            if (shaftCnt < 2) continue;
            // Measure max per-segment elastic bend across k=1..4 (kink detector!)
            for (int k = 1; k < 5; ++k) {
                const float bendDeg = std::sqrt(g_oralAim[mi].appliedSegPitch[k] * g_oralAim[mi].appliedSegPitch[k] +
                                                g_oralAim[mi].appliedSegYaw[k]   * g_oralAim[mi].appliedSegYaw[k]) * (180.0f / 3.14159265f);
                if (bendDeg > outM.maxPenisSegBendDeg) outM.maxPenisSegBendDeg = bendDeg;
            }

            // Check oral partner mouth & hands
            if (outM.isBj || outM.isHj) {
                for (int fi2 = 0; fi2 < nAct; ++fi2) {
                    if (fi2 == mi) continue;
                    // Mouth position (exact same formula as skeleton_engine.h: LOD0 teeth midpoint + 8mm fwd, fallback LipUpper/LipLower)
                    float pUp[3], pLo[3], pMouth[3];
                    bool hasM = false;
                    if (st.actors[fi2].teethTopBoneIdx >= 0 && st.actors[fi2].teethBotBoneIdx >= 0 &&
                        g_simRigs[fi2].charPos(st.actors[fi2].teethTopBoneIdx, pUp) &&
                        g_simRigs[fi2].charPos(st.actors[fi2].teethBotBoneIdx, pLo)) {
                        for (int d = 0; d < 3; ++d) pMouth[d] = 0.56f * pUp[d] + 0.44f * pLo[d];
                        float qH[4] = {};
                        if (st.actors[fi2].headBoneIdx >= 0 && g_simRigs[fi2].worldRot(st.actors[fi2].headBoneIdx, qH)) {
                            const float qz180[4] = {0.0f, 0.0f, 1.0f, 0.0f};
                            float qCharObj[4], qHeadChar[4], fwd[3], up[3];
                            const float axFwd[3] = {0.0f, 1.0f, 0.0f};
                            const float axUp[3]  = {0.0f, 0.0f, 1.0f};
                            math::qmul(qz180, qH, qCharObj);
                            math::qmul(qCharObj, st.actors[fi2].headBindToChar, qHeadChar);
                            qmath::normalize(qHeadChar);
                            math::qrot(qHeadChar, axFwd, fwd);
                            math::qrot(qHeadChar, axUp,  up);
                            const float entS = (st.actors[fi2].entityScale > 0.25f) ? st.actors[fi2].entityScale : 1.0f;
                            for (int d = 0; d < 3; ++d) pMouth[d] += fwd[d] * (0.009f * entS) + up[d] * (0.006f * entS);
                        }
                        hasM = true;
                    } else if (st.actors[fi2].lipUpperBoneIdx >= 0 && st.actors[fi2].lipLowerBoneIdx >= 0 &&
                        g_simRigs[fi2].charPos(st.actors[fi2].lipUpperBoneIdx, pUp) &&
                        g_simRigs[fi2].charPos(st.actors[fi2].lipLowerBoneIdx, pLo)) {
                        for (int d = 0; d < 3; ++d) pMouth[d] = 0.52f * pUp[d] + 0.48f * pLo[d];
                        hasM = true;
                    }
                    if (outM.isBj && hasM && st.actors[fi2].facial.isGivingOral &&
                        ma.facial.penisTargetMode == PenisTargetMode::Oral &&
                        (st.actors[fi2].facial.oralTargetIdx < 0 || st.actors[fi2].facial.oralTargetIdx == mi)) {
                        const float baseToM[3] = {pMouth[0] - shaftPts[0][0], pMouth[1] - shaftPts[0][1], pMouth[2] - shaftPts[0][2]};
                        const float baseMouthD = math::vlen(baseToM);
                        // In multi-actor scenes without oralTargetIdx, skip unrelated givers > 0.45m away (e.g. F-on-F cunnilingus)
                        if (baseMouthD < 0.45f) {
                            const float mDist = distPointToPolyline(pMouth, shaftPts, shaftCnt) * 1000.0f;
                            bjMouthSum += mDist; ++bjMouthCnt;
                            outM.bjMouthShaftMm = (outM.bjMouthShaftMm < 0.0f) ? mDist : std::max(outM.bjMouthShaftMm, mDist);
                            // Chin floor exit check (only when mouth is actually on the shaft!)
                            float lipUp[3] = {pUp[0] - pLo[0], pUp[1] - pLo[1], pUp[2] - pLo[2]};
                            if (math::vnorm(lipUp) && mDist < 65.0f) {
                                const float tipRel[3] = {
                                    shaftPts[shaftCnt - 1][0] - pMouth[0],
                                    shaftPts[shaftCnt - 1][1] - pMouth[1],
                                    shaftPts[shaftCnt - 1][2] - pMouth[2],
                                };
                                const float tipToB[3]  = {shaftPts[shaftCnt - 1][0] - shaftPts[0][0], shaftPts[shaftCnt - 1][1] - shaftPts[0][1], shaftPts[shaftCnt - 1][2] - shaftPts[0][2]};
                                if (baseMouthD < math::vlen(tipToB) - 0.01f) {
                                    const float tipUp = math::vdot(tipRel, lipUp);
                                    if (tipUp < -0.020f) {  // below chin surface (~2cm below lip center)
                                        const float exMm = (-0.020f - tipUp) * 1000.0f;
                                        outM.bjChinExitMm = std::max(outM.bjChinExitMm, exMm);
                                        if (handik::g_traceHandIk) {
                                            std::printf("  [CHIN M%d->F%d f=%d] exit=%.1fmm tipUp=%.1fmm mDist=%.1fmm bD=%.3f shL=%.3f sos=%d aimP=%.1f aimY=%.1fdeg hard=%d pBase=(%.3f,%.3f,%.3f) pM=(%.3f,%.3f,%.3f) pTip=(%.3f,%.3f,%.3f)\n",
                                                        mi, fi2, fi, exMm, tipUp*1000.f, mDist, baseMouthD, math::vlen(tipToB),
                                                        ma.penis.sosBend, g_oralAim[mi].pitchDeltaDeg, g_oralAim[mi].yawRad*57.2958f,
                                                        (int)g_oralAim[mi].hardWallClamped,
                                                        shaftPts[0][0], shaftPts[0][1], shaftPts[0][2],
                                                        pMouth[0], pMouth[1], pMouth[2],
                                                        shaftPts[shaftCnt-1][0], shaftPts[shaftCnt-1][1], shaftPts[shaftCnt-1][2]);
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Measure L & R gripping cavity & finger-ring centers + claw-PIP check against live bent shaft spline!
                    float ringP[2][3] = {};
                    float ringS[2]    = {};
                    float ringD[2]    = {1e9f, 1e9f};
                    bool  hasR[2]     = {false, false};
                    for (int s = 0; s < 2; ++s) {
                        const penisgrip::HandGripDescriptor& og = g_actorContactCache[fi2].openLoopGrip[s];
                        if (og.valid) {
                            // Convert world-space open-loop cavity into scene char space (same as charPos)
                            const float qz180[4] = {0.0f, 0.0f, 1.0f, 0.0f};
                            const float relW[3] = {
                                og.cavPos[0] - g_simRigs[fi2].entPos[0],
                                og.cavPos[1] - g_simRigs[fi2].entPos[1],
                                og.cavPos[2] - g_simRigs[fi2].entPos[2],
                            };
                            float cavC[3];
                            math::qrot(qz180, relW, cavC);
                            const float cavD = distPointToPolyline(cavC, shaftPts, shaftCnt, &ringS[s]);
                            const uint16_t bit = static_cast<uint16_t>(1u << (fi2 * 2 + s));
                            if ((g_oralAim[mi].gripMask & bit) != 0u) {
                                cavPerpSum += cavD * 1000.0f;
                                ++cavPerpCnt;
                                // Measure minimum live PIP flexion angle across digits II-V (claw-uncurling detector!)
                                const char scChar = (s == 0) ? 'l' : 'r';
                                for (int df = 1; df <= 4; ++df) {
                                    char bMcp[32], bPip[32], bDip[32];
                                    std::snprintf(bMcp, sizeof(bMcp), "skel_%c_finger%d1", scChar, df);
                                    std::snprintf(bPip, sizeof(bPip), "skel_%c_finger%d2", scChar, df);
                                    std::snprintf(bDip, sizeof(bDip), "skel_%c_finger%d3", scChar, df);
                                    const int iM = g_simRigs[fi2].findBone(bMcp);
                                    const int iP = g_simRigs[fi2].findBone(bPip);
                                    const int iD = g_simRigs[fi2].findBone(bDip);
                                    float pM[3], pP[3], pD[3];
                                    if (iM >= 0 && iP >= 0 && iD >= 0 &&
                                        g_simRigs[fi2].charPos(iM, pM) && g_simRigs[fi2].charPos(iP, pP) && g_simRigs[fi2].charPos(iD, pD)) {
                                        float u1[3] = {pP[0] - pM[0], pP[1] - pM[1], pP[2] - pM[2]};
                                        float u2[3] = {pD[0] - pP[0], pD[1] - pP[1], pD[2] - pP[2]};
                                        if (math::vnorm(u1) && math::vnorm(u2)) {
                                            const float pipDeg = std::acos(std::clamp(math::vdot(u1, u2), -1.0f, 1.0f)) * (180.0f / 3.14159265f);
                                            if (pipDeg < outM.minGripPipDeg) outM.minGripPipDeg = pipDeg;
                                        }
                                    }
                                }
                            }
                        }
                        const int iTh = (s == 0) ? st.actors[fi2].lThumbBoneIdx : st.actors[fi2].rThumbBoneIdx;
                        const int iIn = (s == 0) ? st.actors[fi2].lIndexBoneIdx : st.actors[fi2].rIndexBoneIdx;
                        const int iMd = (s == 0) ? st.actors[fi2].lMidFingerBoneIdx : st.actors[fi2].rMidFingerBoneIdx;
                        float pT[3], pI[3], pM[3];
                        if (iTh >= 0 && iIn >= 0 && iMd >= 0 &&
                            g_simRigs[fi2].charPos(iTh, pT) && g_simRigs[fi2].charPos(iIn, pI) && g_simRigs[fi2].charPos(iMd, pM)) {
                            for (int d = 0; d < 3; ++d) ringP[s][d] = 0.40f * pT[d] + 0.30f * pI[d] + 0.30f * pM[d];
                            ringD[s] = distPointToPolyline(ringP[s], shaftPts, shaftCnt, &ringS[s]);
                            hasR[s]  = true;
                        }
                    }
                    // Check gripping hands (within 15cm of shaft)
                    for (int s = 0; s < 2; ++s) {
                        if (hasR[s] && ringD[s] < 0.15f) {
                            const float dMm = ringD[s] * 1000.0f;
                            bjHandSum += dMm; ++bjHandCnt;
                            outM.bjHandMaxPerpMm = std::max(outM.bjHandMaxPerpMm, dMm);
                            if (hasM) {
                                float dm[3] = {ringP[s][0] - pMouth[0], ringP[s][1] - pMouth[1], ringP[s][2] - pMouth[2]};
                                const float lipDist = math::vlen(dm);
                                // Hand center must stay >= 4.2 cm from lip center so knuckles don't clip mouth
                                if (lipDist < 0.042f) {
                                    outM.bjHandLipClipMm = std::max(outM.bjHandLipClipMm, (0.042f - lipDist) * 1000.0f);
                                    if (handik::g_traceHandIk) {
                                        std::printf("  [LIPCLIP M%d F%d s=%d f=%d] lipD=%.1fmm ringD=%.1fmm ringS=%.3f isOral=%d pMode=%d\n",
                                                    mi, fi2, s, fi, lipDist*1000.f, dMm, ringS[s],
                                                    (int)st.actors[fi2].facial.isGivingOral, (int)ma.facial.penisTargetMode);
                                    }
                                }
                            }
                        }
                    }
                    // Two-handed inter-hand overlap check (female palm width ~6.6cm min center spacing)
                    if (hasR[0] && hasR[1] && ringD[0] < 0.12f && ringD[1] < 0.12f) {
                        float hh[3] = {ringP[0][0] - ringP[1][0], ringP[0][1] - ringP[1][1], ringP[0][2] - ringP[1][2]};
                        const float sep = math::vlen(hh);
                        if (sep < 0.062f) {
                            outM.bjHandOverlapMm = std::max(outM.bjHandOverlapMm, (0.062f - sep) * 1000.0f);
                            if (handik::g_traceHandIk) {
                                std::printf("  [OVLP M%d F%d f=%d] sep=%.1fmm rD=(%.1f,%.1f)mm rS=(%.3f,%.3f) pMode=%d\n",
                                            mi, fi2, fi, sep*1000.f, ringD[0]*1000.f, ringD[1]*1000.f, ringS[0], ringS[1],
                                            (int)ma.facial.penisTargetMode);
                            }
                        }
                    }
                }
            }

            // Penetration belly-wall exit check
            if (outM.isPen && ma.facial.penisTargetIdx >= 0 && ma.facial.penisTargetIdx < nAct) {
                const int ti = ma.facial.penisTargetIdx;
                float lTh[3], rTh[3], hip[3], pelvQ[4];
                const int iL = g_simRigs[ti].findBone("skel_l_thigh");
                const int iR = g_simRigs[ti].findBone("skel_r_thigh");
                if (iL >= 0 && iR >= 0 && g_simRigs[ti].charPos(iL, lTh) && g_simRigs[ti].charPos(iR, rTh) &&
                    g_simRigs[ti].worldRot(st.actors[ti].pelvisBoneIdx, pelvQ)) {
                    for (int d = 0; d < 3; ++d) hip[d] = 0.5f * (lTh[d] + rTh[d]);
                    const float qz180[4] = {0, 0, 1, 0};
                    float qC[4], qHip[4], qHipInv[4];
                    math::qmul(qz180, pelvQ, qC);
                    math::qmul(qC, st.actors[ti].aimPelvBindToChar, qHip);
                    qmath::normalize(qHip);
                    math::qconj(qHip, qHipInv);
                    float tipRel[3] = {
                        shaftPts[shaftCnt - 1][0] - hip[0],
                        shaftPts[shaftCnt - 1][1] - hip[1],
                        shaftPts[shaftCnt - 1][2] - hip[2],
                    };
                    float tipLoc[3];
                    math::qrot(qHipInv, tipRel, tipLoc);
                    // Only evaluate anterior belly poke-through when the male base is actually within penetration range!
                    const float baseRel[3] = {shaftPts[0][0] - hip[0], shaftPts[0][1] - hip[1], shaftPts[0][2] - hip[2]};
                    const float baseHipD = math::vlen(baseRel);
                    const float bellyMaxY = 0.075f * st.actors[ti].entityScale;
                    if (baseHipD < 0.28f && std::fabs(tipLoc[0]) < 0.14f &&
                        tipLoc[2] > -0.05f && tipLoc[2] < 0.25f && tipLoc[1] > bellyMaxY) {
                        const float bExMm = (tipLoc[1] - bellyMaxY) * 1000.0f;
                        outM.penBellyExitMm = std::max(outM.penBellyExitMm, bExMm);
                        if (handik::g_traceHandIk) {
                            float bLoc[3]; math::qrot(qHipInv, baseRel, bLoc);
                            std::printf("  [BELLY M%d->F%d f=%d] exit=%.1fmm tipLoc=(%.3f,%.3f,%.3f) baseLoc=(%.3f,%.3f,%.3f) sos=%d aimP=%.1f aimY=%.1fdeg hard=%d mode=%d\n",
                                        mi, ti, fi, bExMm, tipLoc[0], tipLoc[1], tipLoc[2], bLoc[0], bLoc[1], bLoc[2],
                                        ma.penis.sosBend, g_oralAim[mi].pitchDeltaDeg, g_oralAim[mi].yawRad*57.2958f,
                                        (int)g_oralAim[mi].hardWallClamped, (int)ma.facial.penisTargetMode);
                        }
                    }
                }
            }
        }

        // Optional pose dump for 3D visual diff renderer
        if (outDump) {
            JsonValue jf = JsonValue::object();
            jf["t"] = tSec;
            JsonValue jActors = JsonValue::array();
            static const char* const kDumpBones[] = {
                "skel_pelvis", "skel_spine0", "skel_spine2", "skel_spine4", "skel_neck0", "skel_head",
                "skel_l_clavicle", "skel_l_upperarm", "skel_l_forearm", "skel_l_hand",
                "skel_r_clavicle", "skel_r_upperarm", "skel_r_forearm", "skel_r_hand",
                "skel_l_thigh", "skel_l_calf", "skel_l_foot", "skel_l_toe0",
                "skel_r_thigh", "skel_r_calf", "skel_r_foot", "skel_r_toe0",
                "skel_l_finger00", "skel_l_finger01", "skel_l_finger02",
                "skel_l_finger11", "skel_l_finger12", "skel_l_finger13",
                "skel_l_finger21", "skel_l_finger22", "skel_l_finger23",
                "skel_l_finger31", "skel_l_finger32", "skel_l_finger33",
                "skel_l_finger41", "skel_l_finger42", "skel_l_finger43",
                "skel_r_finger00", "skel_r_finger01", "skel_r_finger02",
                "skel_r_finger11", "skel_r_finger12", "skel_r_finger13",
                "skel_r_finger21", "skel_r_finger22", "skel_r_finger23",
                "skel_r_finger31", "skel_r_finger32", "skel_r_finger33",
                "skel_r_finger41", "skel_r_finger42", "skel_r_finger43",
                "sec_l_mid_breast", "sec_r_mid_breast", "mh_l_butt", "mh_r_butt",
                "fb_retargeting_c_lipupper", "fb_retargeting_c_liplower", "fb_teeth_main_top", "fb_teeth_main_bot", "bm_chin",
                "mh_c_penisbase", "mh_c_penis01", "mh_c_penis02", "mh_c_penis03", "mh_c_penishead", "mh_c_penistip",
            };
            for (int i = 0; i < nAct; ++i) {
                JsonValue ja = JsonValue::object();
                ja["isMale"] = static_cast<bool>(isMale[i]);
                JsonValue jGta = JsonValue::object();
                for (const char* bn : kDumpBones) {
                    int bi = g_simRigs[i].findBone(bn);
                    float p[3];
                    if (bi >= 0 && g_simRigs[i].charPos(bi, p)) {
                        JsonValue arr = JsonValue::array();
                        arr.aVal.push_back(p[0]); arr.aVal.push_back(p[1]); arr.aVal.push_back(p[2]);
                        jGta[bn] = std::move(arr);
                    }
                }
                JsonValue jSrc = JsonValue::array();
                for (int j = 0; j < kContactJointCount; ++j) {
                    JsonValue arr = JsonValue::array();
                    arr.aVal.push_back(srcJoints[i][j][0] * st.actors[i].sceneScale);
                    arr.aVal.push_back(srcJoints[i][j][1] * st.actors[i].sceneScale);
                    arr.aVal.push_back(srcJoints[i][j][2] * st.actors[i].sceneScale);
                    jSrc.aVal.push_back(std::move(arr));
                }
                ja["gta"] = std::move(jGta);
                ja["src"] = std::move(jSrc);
                jActors.aVal.push_back(std::move(ja));
            }
            jf["actors"] = std::move(jActors);
            dumpFrames.aVal.push_back(std::move(jf));
        }
    }

    // --- Metric 5: Loop Seam Continuity Check ---
    for (int i = 0; i < nAct; ++i) {
        if (!st.actors[i].looping || !st.actors[i].clip) continue;
        const float dur = st.actors[i].clip->duration();
        if (dur < 0.1f) continue;
        SampledPose pEnd{}, pStart{};
        st.actors[i].clip->sampleInto(std::max(0.0f, dur - 0.001f), pEnd, true);
        st.actors[i].clip->sampleInto(0.0f, pStart, true);
        float s0[kContactJointCount][3], s1[kContactJointCount][3];
        const float zOff[3] = {};
        reconstructSkyrimPose(pStart, st.actors[i].actorScale, zOff, 0.0f, s0);
        reconstructSkyrimPose(pEnd,   st.actors[i].actorScale, zOff, 0.0f, s1);
        for (int j = 0; j < 22; ++j) {
            float d[3] = {s1[j][0] - s0[j][0], s1[j][1] - s0[j][1], s1[j][2] - s0[j][2]};
            outM.loopSeamMm = std::max(outM.loopSeamMm, math::vlen(d) * 1000.0f);
        }
    }

    outM.meanHandClipMm   = clipCnt > 0 ? static_cast<float>(clipSum / clipCnt) : 0.0f;
    outM.meanContactGapMm = gapCnt  > 0 ? static_cast<float>(gapSum  / gapCnt)  : 0.0f;
    outM.meanDirErrDeg    = dirCnt  > 0 ? static_cast<float>(dirSum  / dirCnt)  : 0.0f;
    if (bjHandCnt > 0) outM.bjHandPerpMm = static_cast<float>(bjHandSum / bjHandCnt);
    if (bjMouthCnt > 0) outM.bjMouthShaftMm = static_cast<float>(bjMouthSum / bjMouthCnt);
    if (cavPerpCnt > 0) outM.cavPerpMm = static_cast<float>(cavPerpSum / cavPerpCnt);
    outM.avgFrameUs = poseCalls > 0 ? (totalUs / poseCalls) : 0.0;

    if (outDump) {
        *outDump = JsonValue::object();
        (*outDump)["sceneId"] = node.id;
        (*outDump)["pack"]    = node.modpack;
        (*outDump)["frames"]  = std::move(dumpFrames);
    }
    return true;
}

int main(int argc, char** argv) {
    std::string rootDir     = "dist\\OStimGTA";
    const char* envMods     = std::getenv("GTA6_MODS_DIR");
    std::string maleDump    = envMods && *envMods
                              ? (std::string(envMods) + "\\OStimGTA_skeleton_dump.json")
                              : "_pose_rec\\OStimGTA_skeleton_dump_male.json";
    std::string femaleDump  = "_pose_rec\\OStimGTA_skeleton_dump.json";
    std::string maleGenJson = "_research\\zfid_research_pack\\vicepeds_zdd_tools\\skeleton_male.json";
    std::string packFilter;
    std::string sceneFilter;
    std::string dumpScene;
    std::string outPath;
    int  numFrames  = 4;
    int  maxScenes  = 0;
    bool allSpeeds  = false;
    bool nudeMode   = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : ""; };
        if      (a == "--root")        rootDir     = next();
        else if (a == "--male-dump")   maleDump    = next();
        else if (a == "--female-dump") femaleDump  = next();
        else if (a == "--male-gen")    maleGenJson = next();
        else if (a == "--pack")        packFilter  = toLow(next());
        else if (a == "--filter")      sceneFilter = toLow(next());
        else if (a == "--dump-scene")  dumpScene   = toLow(next());
        else if (a == "--out")         outPath     = next();
        else if (a == "--frames")      numFrames   = std::max(1, std::atoi(next().c_str()));
        else if (a == "--max-scenes")  maxScenes   = std::max(0, std::atoi(next().c_str()));
        else if (a == "--all-speeds")  allSpeeds   = true;
        else if (a == "--nude")        nudeMode    = true;
        else if (a == "--trace")       handik::g_traceHandIk = true;
    }

    sim::g_skelUpdateFn = &simSkelUpdateCb;
    sim::g_worldPosFn   = &simWorldPosCb;
    sim::g_worldRotFn   = &simWorldRotCb;

    SkeletonTemplate maleTmpl, femaleTmpl;
    if (!loadSkeletonDump(maleDump, maleGenJson, nudeMode, maleTmpl)) return 2;
    if (!loadSkeletonDump(femaleDump, "", nudeMode, femaleTmpl)) return 2;

    std::cout << "[SIM] Loaded Male(" << maleTmpl.bones.size() << " bones, penis="
              << (maleTmpl.byLowerName.count("mh_c_penisbase") ? "YES" : "NO")
              << ") & Female(" << femaleTmpl.bones.size() << " bones, nude=" << (nudeMode ? "YES" : "NO") << ")\n";

    GraphTable lib;
    if (!lib.load(rootDir)) {
        std::cerr << "[ERR] Failed to load GraphTable from " << rootDir << "\n";
        return 3;
    }
    OAnimCache animCache;
    animCache.addSearchDir(rootDir + "\\animations");
    const bool hasContacts = contacts::load(rootDir + "\\data\\contact_tracks.bin");
    std::cout << "[SIM] Loaded " << lib.playableSceneCount() << " playable scenes (" << lib.sceneCount()
              << " total) from " << rootDir << " | contact_tracks=" << (hasContacts ? "OK" : "NONE") << "\n";

    if (!dumpScene.empty()) {
        const SceneNode* sn = lib.findNode(dumpScene);
        if (!sn) {
            std::cerr << "[ERR] Scene not found: " << dumpScene << "\n";
            return 4;
        }
        SceneMetrics m{};
        JsonValue dump;
        if (!simulateScene(lib, *sn, 0, numFrames, maleTmpl, femaleTmpl, animCache, m, &dump)) {
            std::cerr << "[ERR] Failed to simulate scene: " << dumpScene << "\n";
            return 5;
        }
        std::cout << "[DUMP] " << m.sceneId << " (" << m.pack << ")"
                  << " handClip=" << std::fixed << std::setprecision(1) << m.maxHandClipMm << "mm"
                  << " tipClip=" << m.maxFingerClipMm << "mm"
                  << " gap=" << m.maxContactGapMm << "mm"
                  << " dir=" << m.meanDirErrDeg << "deg"
                  << " bjMouth=" << m.bjMouthShaftMm << "mm"
                  << " bjHand=" << m.bjHandPerpMm << "mm (max " << m.bjHandMaxPerpMm << "mm)"
                  << " cavPerp=" << m.cavPerpMm << "mm"
                  << " minPip=" << (m.minGripPipDeg < 500.0f ? m.minGripPipDeg : -1.0f) << "deg"
                  << " maxSegBend=" << m.maxPenisSegBendDeg << "deg"
                  << " handOvlp=" << m.bjHandOverlapMm << "mm"
                  << " lipClip=" << m.bjHandLipClipMm << "mm"
                  << " wristLoss=" << m.maxWristTwistLoss << "deg"
                  << " frameUs=" << m.avgFrameUs << "\n";
        if (!outPath.empty()) {
            std::ofstream ofs(outPath);
            ofs << dumpJson(dump, -1);
        }
        return 0;
    }

    // Full-corpus audit
    const auto tStart = std::chrono::high_resolution_clock::now();
    std::vector<SceneMetrics> allM;
    allM.reserve(4096);

    struct PackAgg {
        int    scenes = 0, bj = 0, bj2h = 0, hj = 0, pen = 0;
        double sumClip = 0, maxClip = 0, sumTipClip = 0, maxTipClip = 0;
        double sumGap = 0, maxGap = 0;
        double sumDir = 0, maxDir = 0;
        double maxWristLoss = 0, maxSeam = 0;
        double sumBjMouth = 0; int bjMouthN = 0;
        double sumBjHand  = 0; int bjHandN  = 0;
        double maxBjOvlp = 0, maxBjLipClip = 0, maxChinExit = 0, maxBellyExit = 0;
        int    splayTot = 0, splayOk = 0;
        double sumUs = 0;
    };
    std::map<std::string, PackAgg> byPack;

    int evaluated = 0;
    for (const SceneNode* snPtr : lib.getNodesFor(0)) {
        const SceneNode& sn = *snPtr;
        if (!sn.hasAnimation || sn.speeds.empty() || sn.actors.empty()) continue;
        if (!packFilter.empty() && toLow(sn.modpack).find(packFilter) == std::string::npos) continue;
        if (!sceneFilter.empty() && toLow(sn.id).find(sceneFilter) == std::string::npos) continue;
        if (maxScenes > 0 && evaluated >= maxScenes) break;

        const int spLim = allSpeeds ? static_cast<int>(sn.speeds.size()) : 1;
        for (int sp = 0; sp < spLim; ++sp) {
            SceneMetrics m{};
            if (!simulateScene(lib, sn, sp, numFrames, maleTmpl, femaleTmpl, animCache, m)) continue;
            PackAgg& p = byPack[m.pack.empty() ? "Unknown" : m.pack];
            ++p.scenes;
            if (m.isBj)   ++p.bj;
            if (m.is2hBj) ++p.bj2h;
            if (m.isHj)   ++p.hj;
            if (m.isPen)  ++p.pen;
            p.sumClip      += m.maxHandClipMm;
            p.maxClip       = std::max<double>(p.maxClip, m.maxHandClipMm);
            p.sumTipClip   += m.maxFingerClipMm;
            p.maxTipClip    = std::max<double>(p.maxTipClip, m.maxFingerClipMm);
            p.sumGap       += m.maxContactGapMm;
            p.maxGap        = std::max<double>(p.maxGap, m.maxContactGapMm);
            p.sumDir       += m.meanDirErrDeg;
            p.maxDir        = std::max<double>(p.maxDir, m.maxDirErrDeg);
            p.maxWristLoss  = std::max<double>(p.maxWristLoss, m.maxWristTwistLoss);
            p.maxSeam       = std::max<double>(p.maxSeam, m.loopSeamMm);
            if (m.bjMouthShaftMm >= 0.0f) { p.sumBjMouth += m.bjMouthShaftMm; ++p.bjMouthN; }
            if (m.bjHandPerpMm   >= 0.0f) { p.sumBjHand  += m.bjHandPerpMm;   ++p.bjHandN;  }
            p.maxBjOvlp     = std::max<double>(p.maxBjOvlp, m.bjHandOverlapMm);
            p.maxBjLipClip  = std::max<double>(p.maxBjLipClip, m.bjHandLipClipMm);
            p.maxChinExit   = std::max<double>(p.maxChinExit, m.bjChinExitMm);
            p.maxBellyExit  = std::max<double>(p.maxBellyExit, m.penBellyExitMm);
            p.splayTot     += m.splayTotal;
            p.splayOk      += m.splayPreserved;
            p.sumUs        += m.avgFrameUs;
            allM.push_back(std::move(m));
            ++evaluated;
            if (maxScenes > 0 && evaluated >= maxScenes) break;
        }
    }

    const double elapsedSec = std::chrono::duration<double>(std::chrono::high_resolution_clock::now() - tStart).count();
    std::cout << "\n=== BIT-EXACT HEADLESS C++20 AUDIT (" << evaluated << " scene-speeds, " << numFrames
              << " frames/each in " << std::fixed << std::setprecision(2) << elapsedSec << "s) ===\n";
    std::cout << std::left << std::setw(22) << "Pack"
              << std::right << std::setw(6) << "Scn"
              << std::setw(8) << "DirDeg"
              << std::setw(9) << "HClipMm"
              << std::setw(9) << "FClipMm"
              << std::setw(8) << "GapMm"
              << std::setw(9) << "BjMthMm"
              << std::setw(9) << "BjHndMm"
              << std::setw(8) << "OvlpMm"
              << std::setw(8) << "LipClp"
              << std::setw(8) << "WrsLos"
              << std::setw(8) << "Splay"
              << std::setw(7) << "us/fr"
              << "\n" << std::string(119, '-') << "\n";

    PackAgg tot{};
    for (const auto& kv : byPack) {
        const auto& p = kv.second;
        const double inv = 1.0 / std::max(1, p.scenes);
        std::cout << std::left << std::setw(22) << kv.first.substr(0, 21)
                  << std::right << std::setw(6) << p.scenes
                  << std::setw(8) << std::fixed << std::setprecision(1) << (p.sumDir * inv)
                  << std::setw(9) << (p.sumClip * inv)
                  << std::setw(9) << (p.sumTipClip * inv)
                  << std::setw(8) << (p.sumGap * inv)
                  << std::setw(9) << (p.bjMouthN ? p.sumBjMouth / p.bjMouthN : -1.0)
                  << std::setw(9) << (p.bjHandN  ? p.sumBjHand  / p.bjHandN  : -1.0)
                  << std::setw(8) << p.maxBjOvlp
                  << std::setw(8) << p.maxBjLipClip
                  << std::setw(8) << p.maxWristLoss
                  << std::setw(8) << (std::to_string(p.splayOk) + "/" + std::to_string(p.splayTot))
                  << std::setw(7) << (p.sumUs * inv)
                  << "\n";
        tot.scenes      += p.scenes;
        tot.sumDir      += p.sumDir;
        tot.sumClip     += p.sumClip;
        tot.sumTipClip  += p.sumTipClip;
        tot.sumGap      += p.sumGap;
        tot.sumBjMouth  += p.sumBjMouth; tot.bjMouthN += p.bjMouthN;
        tot.sumBjHand   += p.sumBjHand;  tot.bjHandN  += p.bjHandN;
        tot.maxBjOvlp    = std::max(tot.maxBjOvlp, p.maxBjOvlp);
        tot.maxBjLipClip = std::max(tot.maxBjLipClip, p.maxBjLipClip);
        tot.maxWristLoss = std::max(tot.maxWristLoss, p.maxWristLoss);
        tot.maxChinExit  = std::max(tot.maxChinExit, p.maxChinExit);
        tot.maxBellyExit = std::max(tot.maxBellyExit, p.maxBellyExit);
        tot.maxSeam      = std::max(tot.maxSeam, p.maxSeam);
        tot.splayTot    += p.splayTot; tot.splayOk += p.splayOk;
        tot.sumUs       += p.sumUs;
    }
    if (tot.scenes > 0) {
        const double inv = 1.0 / tot.scenes;
        std::cout << std::string(119, '-') << "\n"
                  << std::left << std::setw(22) << "TOTAL / MEAN"
                  << std::right << std::setw(6) << tot.scenes
                  << std::setw(8) << std::fixed << std::setprecision(1) << (tot.sumDir * inv)
                  << std::setw(9) << (tot.sumClip * inv)
                  << std::setw(9) << (tot.sumTipClip * inv)
                  << std::setw(8) << (tot.sumGap * inv)
                  << std::setw(9) << (tot.bjMouthN ? tot.sumBjMouth / tot.bjMouthN : -1.0)
                  << std::setw(9) << (tot.bjHandN  ? tot.sumBjHand  / tot.bjHandN  : -1.0)
                  << std::setw(8) << tot.maxBjOvlp
                  << std::setw(8) << tot.maxBjLipClip
                  << std::setw(8) << tot.maxWristLoss
                  << std::setw(8) << (std::to_string(tot.splayOk) + "/" + std::to_string(tot.splayTot))
                  << std::setw(7) << (tot.sumUs * inv)
                  << "\n"
                  << "  Worst globals: ChinExit=" << tot.maxChinExit << "mm"
                  << "  BellyExit=" << tot.maxBellyExit << "mm"
                  << "  LoopSeam=" << tot.maxSeam << "mm\n";
    }

    if (!outPath.empty()) {
        JsonValue rep = JsonValue::object();
        rep["evaluated"] = evaluated;
        JsonValue arr = JsonValue::array();
        for (const auto& m : allM) {
            JsonValue jm = JsonValue::object();
            jm["id"] = m.sceneId; jm["pack"] = m.pack; jm["speed"] = m.speedIdx;
            jm["isBj"] = m.isBj; jm["is2hBj"] = m.is2hBj; jm["isHj"] = m.isHj;
            jm["dirDeg"] = m.meanDirErrDeg; jm["maxDirDeg"] = m.maxDirErrDeg;
            jm["hClipMm"] = m.maxHandClipMm; jm["fClipMm"] = m.maxFingerClipMm;
            jm["gapMm"] = m.maxContactGapMm; jm["bjMouthMm"] = m.bjMouthShaftMm;
            jm["bjHandMm"] = m.bjHandPerpMm; jm["bjHandMaxMm"] = m.bjHandMaxPerpMm;
            jm["ovlpMm"] = m.bjHandOverlapMm; jm["lipClipMm"] = m.bjHandLipClipMm;
            jm["chinExitMm"] = m.bjChinExitMm; jm["bellyExitMm"] = m.penBellyExitMm;
            jm["wristLossDeg"] = m.maxWristTwistLoss; jm["seamMm"] = m.loopSeamMm;
            jm["splayOk"] = m.splayPreserved; jm["splayTot"] = m.splayTotal;
            jm["us"] = m.avgFrameUs;
            arr.aVal.push_back(std::move(jm));
        }
        rep["scenes"] = std::move(arr);
        std::ofstream ofs(outPath);
        ofs << dumpJson(rep, -1);
        std::cout << "[SIM] Wrote full JSON report to " << outPath << "\n";
    }
    return 0;
}
