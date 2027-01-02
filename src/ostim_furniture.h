// src/ostim_furniture.h — Synchronous LOS raycast furniture scanner & bounding-box classifier.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#if !defined(OSTIM_FURNITURE_TEST_ONLY)
#include "natives.h"
#endif

namespace ostim {

// Pure bounding-box furniture classifier (unit-testable without game natives).
// Returns "bed", "bench", "table", "chair", "wall", or "" (ignored clutter/buildings).
// Refined bed vs bench/couch thresholds so deep sofas (minHoriz ~0.85..1.25m with backrest
// height ~0.70..1.15m) classify reliably as "bench" instead of being misidentified as "bed".
inline const char* classifyFurnitureDimensions(float maxHoriz, float minHoriz, float height) {
    // Ignore tiny clutter or giant building meshes
    if (maxHoriz < 0.35f || maxHoriz > 5.0f || height < 0.22f || height > 3.6f) {
        return "";
    }

    // 1. Beds:
    //    - Double / Queen / King beds (including headboards): wide footprint (minHoriz >= 1.35m)
    //      and bed length (maxHoriz >= 1.75m), height 0.28..1.55m.
    //    - Single / Twin mattresses & low cots without a tall couch backrest:
    //      maxHoriz >= 1.75m, minHoriz in [0.85m, 1.35m), low height 0.25..0.68m.
    const bool isDoubleBed =
        (maxHoriz >= 1.75f && minHoriz >= 1.35f && height >= 0.28f && height <= 1.55f);
    const bool isLowSingleBed =
        (maxHoriz >= 1.75f && minHoriz >= 0.85f && minHoriz < 1.35f &&
         height >= 0.25f && height <= 0.68f);
    if (isDoubleBed || isLowSingleBed) {
        return "bed";
    }

    // 2. Benches & Sofas/Couches (including deep plush/lounge sofas up to 1.34m depth with backrest)
    const bool isSofaOrCouch =
        (maxHoriz >= 1.40f && minHoriz >= 0.45f && minHoriz < 1.35f &&
         height >= 0.35f && height <= 1.25f);
    const bool isNarrowBench =
        (maxHoriz >= 1.15f && minHoriz >= 0.35f && minHoriz <= 0.65f &&
         height >= 0.35f && height <= 1.05f);
    if (isSofaOrCouch || isNarrowBench) {
        return "bench";
    }

    // 3. Chairs / Armchairs / Stools (checked before tables so square armchairs don't match small tables)
    if (maxHoriz >= 0.38f && maxHoriz <= 0.92f && minHoriz >= 0.35f && minHoriz <= 0.90f &&
        height >= 0.40f && height <= 1.35f) {
        return "chair";
    }

    // 4. Tables / Desks / Counters
    if (maxHoriz >= 0.72f && minHoriz >= 0.45f &&
        height >= 0.62f && height <= 1.25f) {
        return "table";
    }

    // 5. Partition / Free-standing Wall Props
    if (height >= 1.65f && minHoriz <= 0.60f && maxHoriz >= 0.75f) {
        return "wall";
    }

    return "";
}

// Pure helper: rotate a model-local XY center offset into world XY using GTA heading
// (GTA forward = (-sin(rad), cos(rad)), right = (cos(rad), sin(rad))).
inline void computeRotatedBboxCenterOffset(float localCx, float localCy, float headingRad,
                                           float& outWorldDx, float& outWorldDy) {
    const float c = std::cos(headingRad);
    const float s = std::sin(headingRad);
    outWorldDx = localCx * c - localCy * s;
    outWorldDy = localCx * s + localCy * c;
}

// Pure helper: compute clean wall anchor position & outward heading (facing away from wall).
// Standoff 0.42m avoids back/shoulder clipping into walls while staying flush for wall scenes.
inline void computeWallAnchorFromHit(float hitX, float hitY, float normX, float normY,
                                     float standoffMeters,
                                     float& outAnchorX, float& outAnchorY, float& outHeadingRad) {
    const float len = std::sqrt(normX * normX + normY * normY);
    const float nx  = (len > 1e-4f) ? (normX / len) : 0.0f;
    const float ny  = (len > 1e-4f) ? (normY / len) : 1.0f;
    outAnchorX    = hitX + nx * standoffMeters;
    outAnchorY    = hitY + ny * standoffMeters;
    outHeadingRad = std::atan2(-nx, ny);
}

#if !defined(OSTIM_FURNITURE_TEST_ONLY)

struct FurnitureSpot {
    std::string type;              // "none", "bed", "bench", "chair", "couch", "table", "wall", "car_*"
    std::string label;             // e.g. "Current Ground", "Bed (1.8m)", "External Anchor (wall)"
    Entity      entity{};
    uint64_t    modelHash = 0;     // 64-bit model key for AnchorOffsetDB cascade (0 for static walls/ground)
    Vector3     pos{};
    float       headingRad = 0.0f;
    float       surfaceZ   = 0.0f;
    float       dist       = 0.0f;
    bool        valid               = false;
    bool        externalAnchor      = false;  // set by External API StartScene "anchor"
    bool        overrideAutoDetect  = false;  // caller disabled automatic FurnitureScanner
    bool        hasExplicitSurfaceZ = false;  // caller specified surfaceHeight or surfaceZ explicitly
};

class FurnitureScanner {
public:
    static constexpr float kPi       = 3.14159265358979323846f;
    static constexpr float kDegToRad = kPi / 180.0f;

    // Scans around playerPed using a multi-angle horizontal + downward fan of synchronous LOS probes.
    // Must be called from a ViceHook script fiber.
    static std::vector<FurnitureSpot> scanNearby(Ped playerPed, float radius = 6.0f) {
        std::vector<FurnitureSpot> results;
        if (!nat::doesEntityExist(playerPed)) return results;

        radius = std::clamp(radius, 1.5f, 15.0f);
        const Vector3 pPos       = nat::getEntityCoords(playerPed);
        const float   pHeading   = nat::getEntityHeading(playerPed);
        float         groundZ    = pPos.z - 0.95f;
        nat::getGroundZAndNormal({pPos.x, pPos.y, pPos.z + 0.5f}, groundZ);

        // Always include Current Ground ("none") as entry 0
        // Note: GET_ENTITY_HEADING returns RADIANS in GTA VI 1.0.2.1.
        FurnitureSpot groundSpot{};
        groundSpot.type       = "none";
        groundSpot.label      = "Current Ground";
        groundSpot.pos        = {pPos.x, pPos.y, groundZ};
        groundSpot.headingRad = pHeading;
        groundSpot.surfaceZ   = groundZ;
        groundSpot.dist       = 0.0f;
        groundSpot.valid      = true;
        results.push_back(groundSpot);

        struct HitRecord {
            Entity  entity{};
            Vector3 hitPos{};
            Vector3 normal{};
            float   dist = 0.0f;
        };

        std::vector<HitRecord> uniqueEntityHits;
        bool        hasStaticWall  = false;
        Vector3     bestWallPos{};
        Vector3     bestWallNorm{};
        float       bestWallDist   = radius + 1.0f;

        auto dist2D = [](const Vector3& a, const Vector3& b) -> float {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            return std::sqrt(dx * dx + dy * dy);
        };

        auto recordProbe = [&](const Vector3& from, const Vector3& to, int flags) {
            const int handle = nat::startSyncLosProbe(from, to, flags, playerPed, 7);
            if (handle == 0) return;
            bool    hit = false;
            Vector3 endPos{};
            Vector3 normal{};
            Entity  hitEnt{};
            nat::getShapeTestResult(handle, hit, endPos, normal, hitEnt, false);
            if (!hit || !std::isfinite(endPos.x + endPos.y + endPos.z)) return;

            const float d = dist2D(pPos, endPos);
            if (d > radius + 0.5f) return;

            if (hitEnt.valid()) {
                if (hitEnt == playerPed || nat::isEntityAPed(hitEnt)) return;
                for (const auto& rec : uniqueEntityHits) {
                    if (rec.entity == hitEnt) return;
                }
                uniqueEntityHits.push_back(HitRecord{hitEnt, endPos, normal, d});
            } else {
                // Static world geometry: check for vertical wall surface
                const float nLen = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
                if (nLen > 0.5f && std::fabs(normal.z / nLen) < 0.25f &&
                    endPos.z >= groundZ + 0.45f && endPos.z <= groundZ + 2.1f) {
                    if (d < bestWallDist && d >= 0.35f) {
                        bestWallDist = d;
                        bestWallPos  = endPos;
                        bestWallNorm = {normal.x / nLen, normal.y / nLen, normal.z / nLen};
                        hasStaticWall = true;
                    }
                }
            }
        };

        // Flags: 1 = world geometry, 16 = objects/props
        constexpr int kFlagsWorldAndProps = 1 | 16;

        // 1. Horizontal fan: 16 azimuth directions x 2 heights (low + torso)
        constexpr int   kHorizRays = 16;
        const     float heights[2] = {groundZ + 0.42f, groundZ + 1.05f};
        for (int h = 0; h < 2; ++h) {
            const Vector3 from{pPos.x, pPos.y, heights[h]};
            for (int i = 0; i < kHorizRays; ++i) {
                const float ang = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kHorizRays);
                const Vector3 to{
                    pPos.x + std::cos(ang) * radius,
                    pPos.y + std::sin(ang) * radius,
                    heights[h]
                };
                recordProbe(from, to, kFlagsWorldAndProps);
            }
        }

        // 2. Downward ring probes to catch low beds, benches, and tables
        constexpr int   kDownRays = 12;
        const     float rings[2]  = {std::min(2.0f, radius * 0.45f), std::min(4.2f, radius * 0.85f)};
        for (float r : rings) {
            for (int i = 0; i < kDownRays; ++i) {
                const float ang = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kDownRays);
                const float x   = pPos.x + std::cos(ang) * r;
                const float y   = pPos.y + std::sin(ang) * r;
                recordProbe({x, y, groundZ + 1.65f}, {x, y, groundZ - 0.5f}, 16);
            }
        }

        // 3. Classify each unique hit entity via GET_MODEL_DIMENSIONS
        std::vector<FurnitureSpot> candidates;
        for (const HitRecord& rec : uniqueEntityHits) {
            if (!nat::doesEntityExist(rec.entity)) continue;
            const uint64_t modelKey = nat::getEntityModel(rec.entity);
            if (!modelKey) continue;

            Vector3 lo{}, hi{};
            if (!nat::getModelDimensions(modelKey, lo, hi)) continue;

            const float width    = std::fabs(hi.x - lo.x);
            const float depth    = std::fabs(hi.y - lo.y);
            const float height   = std::fabs(hi.z - lo.z);
            const float maxHoriz = std::max(width, depth);
            const float minHoriz = std::min(width, depth);

            const char* cls = classifyFurnitureDimensions(maxHoriz, minHoriz, height);
            if (!cls || !cls[0]) continue;

            const Vector3 entPos  = nat::getEntityCoords(rec.entity);
            const float   entHdg  = nat::getEntityHeading(rec.entity);
            const float   entDist = dist2D(pPos, entPos);
            if (entDist > radius + 1.5f) continue;

            std::string fType = cls;
            std::string pretty;
            float       surfZ = entPos.z + hi.z;

            // Center anchor on the actual bounding-box midpoint (handles off-center prop pivots)
            const float localCx = 0.5f * (lo.x + hi.x);
            const float localCy = 0.5f * (lo.y + hi.y);
            float centerDx = 0.0f, centerDy = 0.0f;
            computeRotatedBboxCenterOffset(localCx, localCy, entHdg, centerDx, centerDy);
            float anchorX   = entPos.x + centerDx;
            float anchorY   = entPos.y + centerDy;
            float anchorHdg = entHdg;

            if (fType == "bed") {
                pretty = "Bed";
                surfZ  = entPos.z + lo.z + std::min(height * 0.62f, 0.66f);
            } else if (fType == "bench") {
                pretty = "Bench";
                // Seat cushion height (avoid inflating by tall sofa backrests)
                surfZ  = entPos.z + lo.z + std::min(height * 0.48f, 0.48f);
            } else if (fType == "table") {
                pretty = "Table";
                surfZ  = entPos.z + hi.z;
            } else if (fType == "chair") {
                pretty = "Chair";
                surfZ  = entPos.z + lo.z + std::min(height * 0.46f, 0.50f);
            } else if (fType == "wall") {
                pretty = "Wall";
                // Place actor cleanly in front of the hit wall face along horizontal normal
                const float nHoriz = std::sqrt(rec.normal.x * rec.normal.x + rec.normal.y * rec.normal.y);
                if (nHoriz > 0.5f) {
                    computeWallAnchorFromHit(rec.hitPos.x, rec.hitPos.y, rec.normal.x, rec.normal.y,
                                             0.42f, anchorX, anchorY, anchorHdg);
                }
                surfZ = groundZ;
                nat::getGroundZAndNormal({anchorX, anchorY, groundZ + 0.8f}, surfZ);
            } else {
                continue;
            }

            char labelBuf[64];
            std::snprintf(labelBuf, sizeof(labelBuf), "%s (%.1fm)", pretty.c_str(), entDist);

            FurnitureSpot spot{};
            spot.type       = std::move(fType);
            spot.label      = labelBuf;
            spot.entity     = rec.entity;
            spot.modelHash  = modelKey;
            spot.pos        = {anchorX, anchorY, surfZ};
            spot.headingRad = anchorHdg;
            spot.surfaceZ   = surfZ;
            spot.dist       = entDist;
            spot.valid      = true;
            candidates.push_back(std::move(spot));
        }

        // 4. Add closest static world wall if discovered
        if (hasStaticWall) {
            // Stand 0.42m in front of the wall, facing away from wall along its outward normal,
            // and sample ground Z directly at the wall anchor XY (prevents floating on slopes).
            float wallX = bestWallPos.x;
            float wallY = bestWallPos.y;
            float wallHeadingRad = pHeading;
            computeWallAnchorFromHit(bestWallPos.x, bestWallPos.y, bestWallNorm.x, bestWallNorm.y,
                                     0.42f, wallX, wallY, wallHeadingRad);
            float wallGroundZ = groundZ;
            nat::getGroundZAndNormal({wallX, wallY, groundZ + 0.8f}, wallGroundZ);

            char labelBuf[64];
            std::snprintf(labelBuf, sizeof(labelBuf), "Wall (%.1fm)", bestWallDist);

            FurnitureSpot spot{};
            spot.type       = "wall";
            spot.label      = labelBuf;
            spot.modelHash  = 0;
            spot.pos        = {wallX, wallY, wallGroundZ};
            spot.headingRad = wallHeadingRad;
            spot.surfaceZ   = wallGroundZ;
            spot.dist       = bestWallDist;
            spot.valid      = true;
            candidates.push_back(std::move(spot));
        }

        std::sort(candidates.begin(), candidates.end(),
                  [](const FurnitureSpot& a, const FurnitureSpot& b) {
                      return a.dist < b.dist;
                  });

        constexpr size_t kMaxReturnedSpots = 16;
        for (size_t i = 0; i < candidates.size() && results.size() < kMaxReturnedSpots; ++i) {
            results.push_back(std::move(candidates[i]));
        }
        return results;
    }
};

#endif  // !defined(OSTIM_FURNITURE_TEST_ONLY)

}  // namespace ostim
