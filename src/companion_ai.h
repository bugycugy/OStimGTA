// src/companion_ai.h — Lightweight companion controller for Instant Invite & Phone Summon.
// Adopts an adult living human NPC as the player's active companion: prevents despawn,
// adds to the player's ped group (with follow-offset task reinforcement and automatic
// vehicle boarding/exiting), pauses cleanly during OStim scenes, and cleans up on death,
// dismissal, or plugin unload.
// Header-only, zero TLS / thread_local.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#ifndef OSTIM_COMPANION_NO_NATIVES
#include "natives.h"
#endif

namespace ostim {

// Pure state snapshot usable by both UI/Phone logic and standalone unit tests.
struct CompanionInfo {
    bool        active      = false;
    uint32_t    contactId   = 0;
    std::string displayName;
    bool        isFemale    = true;
    bool        spawnedByUs = false;
    float       distMeters  = 0.0f;
};

#ifndef OSTIM_COMPANION_NO_NATIVES

class CompanionController {
public:
    CompanionController() = default;

    bool        isActive() const { return active_ && ped_.valid(); }
    Ped         ped() const { return active_ ? ped_ : Ped{}; }
    uint32_t    contactId() const { return active_ ? contactId_ : 0u; }
    const std::string& displayName() const { return displayName_; }
    bool        isFemale() const { return isFemale_; }
    bool        spawnedByUs() const { return spawnedByUs_; }

    bool isCompanionPed(Ped p) const {
        return active_ && ped_.valid() && p.valid() && (ped_ == p);
    }

    CompanionInfo info() const {
        CompanionInfo ci{};
        ci.active      = active_ && ped_.valid();
        ci.contactId   = ci.active ? contactId_ : 0u;
        ci.displayName = ci.active ? displayName_ : std::string{};
        ci.isFemale    = isFemale_;
        ci.spawnedByUs = spawnedByUs_;
        ci.distMeters  = lastDist_;
        return ci;
    }

    // Adopts a live or freshly-summoned adult living human NPC as the active companion.
    // If another companion is currently active, dismisses them cleanly first.
    bool adopt(Ped targetPed, uint32_t contactId, const std::string& displayName,
               bool isFemale, bool spawnedByUs, uint64_t nowMs) {
        if (!targetPed.valid()) return false;
        const Ped player = nat::playerPedId();
        if (!player.valid() || targetPed == player) return false;
        if (!safety::isAdultLivingHumanPed(targetPed)) return false;

        if (active_ && ped_.valid() && ped_ != targetPed) {
            dismiss(true);
        }

        ped_             = targetPed;
        contactId_       = contactId;
        displayName_     = displayName;
        isFemale_        = isFemale;
        spawnedByUs_     = spawnedByUs;
        active_          = true;
        wasInScene_      = false;
        adoptedAtMs_     = nowMs;
        lastFollowCmdMs_ = 0;
        lastVehCmdMs_    = 0;
        lastTickMs_      = 0;

        // Protect from ambient despawn and keep calm around player.
        nat::setEntityAsMissionEntity(ped_, true, true);
        nat::setPedFleeAttributes(ped_, 0, false);
        nat::setPedCombatAttributes(ped_, 46, false);
        nat::setBlockingOfNonTemporaryEvents(ped_, false);
        nat::setPedKeepTask(ped_, true);

        // Warm immediate reaction: turn briefly to face player, then bind to group & follow.
        nat::clearPedTasks(ped_, true, true);
        nat::taskTurnPedToFaceEntity(ped_, player, 900);
        ensurePlayerGroupMembership(player);
        return true;
    }

    void updateContactIdentity(uint32_t contactId, const std::string& displayName) {
        if (!active_) return;
        if (contactId != 0) contactId_ = contactId;
        if (!displayName.empty()) displayName_ = displayName;
    }

    // Releases the active companion cleanly back to the world.
    bool dismiss(bool releaseToWorld = true) {
        const bool hadActive = active_ || ped_.valid();
        if (ped_.valid() && nat::doesEntityExist(ped_)) {
            nat::removePedFromGroup(ped_);
            nat::clearPedTasks(ped_, true, true);
            nat::setBlockingOfNonTemporaryEvents(ped_, false);
            nat::setPedKeepTask(ped_, false);
            if (releaseToWorld) {
                nat::setEntityAsMissionEntity(ped_, false, true);
                nat::setPedAsNoLongerNeeded(&ped_);
            }
        }
        ped_             = Ped{};
        contactId_       = 0;
        displayName_.clear();
        isFemale_        = true;
        spawnedByUs_     = false;
        active_          = false;
        wasInScene_      = false;
        lastDist_        = 0.0f;
        lastFollowCmdMs_ = 0;
        lastVehCmdMs_    = 0;
        return hadActive;
    }

    // Clean teardown on DLL unload / Insert hot-reload.
    void shutdown() {
        dismiss(true);
    }

    // Periodic script-thread update. Returns true if the companion was automatically cleared
    // (e.g., died or despawned) so callers can refresh UI/toasts.
    bool tick(uint64_t nowMs, bool sceneActive) {
        if (!active_) return false;
        if (sceneActive) {
            wasInScene_ = true;
            return false;
        }
        if (nowMs - lastTickMs_ < 250ULL) return false;
        lastTickMs_ = nowMs;

        const Ped player = nat::playerPedId();
        if (!player.valid() || !nat::doesEntityExist(player)) return false;

        if (!ped_.valid() || !safety::isAdultLivingHumanPed(ped_)) {
            dismiss(false);
            return true;
        }

        const Vector3 pPos = nat::getEntityCoords(player);
        const Vector3 cPos = nat::getEntityCoords(ped_);
        const float dx = cPos.x - pPos.x;
        const float dy = cPos.y - pPos.y;
        const float dz = cPos.z - pPos.z;
        lastDist_ = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (wasInScene_) {
            wasInScene_ = false;
            nat::setEntityAsMissionEntity(ped_, true, true);
            nat::setPedFleeAttributes(ped_, 0, false);
            nat::setBlockingOfNonTemporaryEvents(ped_, false);
            nat::setPedKeepTask(ped_, true);
            ensurePlayerGroupMembership(player);
            lastFollowCmdMs_ = 0;
        }

        ensurePlayerGroupMembership(player);

        // Give the initial friendly face-player gesture ~900ms before issuing follow tasks.
        if (nowMs < adoptedAtMs_ + 950ULL && lastDist_ < 6.0f) {
            return false;
        }

        // ---- Vehicle boarding / exiting synchronization ----
        const bool playerInVeh = nat::isPedInAnyVehicle(player, false);
        if (playerInVeh) {
            const Entity pVeh = nat::getVehiclePedIsUsing(player, false);
            if (pVeh.valid() && nat::doesEntityExist(pVeh)) {
                const bool compInVeh = nat::isPedInAnyVehicle(ped_, true);
                const Entity cVeh = compInVeh ? nat::getVehiclePedIsUsing(ped_, false) : Entity{};
                if (!compInVeh || cVeh != pVeh) {
                    const int seat = findFreePassengerSeat(pVeh);
                    if (seat >= 0) {
                        if (lastDist_ > 42.0f) {
                            nat::setPedIntoVehicle(ped_, pVeh, seat);
                            lastVehCmdMs_ = nowMs;
                        } else if (!nat::isPedGettingIntoAVehicle(ped_) && (nowMs - lastVehCmdMs_ >= 2400ULL)) {
                            nat::taskEnterVehicle(ped_, pVeh, 10000, seat, 2.2f, 1);
                            lastVehCmdMs_ = nowMs;
                        }
                    }
                }
            }
            return false;
        }

        // Player is on foot: if companion is still sitting inside a vehicle, have them exit.
        if (nat::isPedSittingInAnyVehicle(ped_)) {
            if (nowMs - lastVehCmdMs_ >= 1800ULL) {
                const Entity cVeh = nat::getVehiclePedIsUsing(ped_, false);
                if (cVeh.valid()) {
                    nat::taskLeaveVehicle(ped_, cVeh, 0);
                } else {
                    nat::clearPedTasks(ped_, true, true);
                }
                lastVehCmdMs_ = nowMs;
            }
            return false;
        }

        // ---- On-foot follow & gentle anti-stuck catch-up ----
        if (lastDist_ > 70.0f) {
            const float hRad = nat::getEntityHeading(player) * 0.0174532925f;
            const float sx = pPos.x + std::sin(hRad) * 2.2f;
            const float sy = pPos.y - std::cos(hRad) * 2.2f;
            float sz = pPos.z;
            nat::getGroundZAndNormal(Vector3{sx, sy, pPos.z + 2.5f}, sz);
            nat::setEntityCoords(ped_, Vector3{sx, sy, sz + 0.05f});
            nat::clearPedTasks(ped_, true, true);
            lastFollowCmdMs_ = 0;
            lastDist_ = 2.2f;
        }

        if (lastDist_ > 3.2f && (nowMs - lastFollowCmdMs_ >= 2200ULL)) {
            const float speed = (lastDist_ > 10.0f) ? 2.5f : ((lastDist_ > 5.5f) ? 1.8f : 1.35f);
            if (nativeExists(nid::TASK_FOLLOW_TO_OFFSET_OF_ENTITY)) {
                nat::taskFollowToOffsetOfEntity(
                    ped_, player, Vector3{-1.15f, -1.55f, 0.0f},
                    speed, -1, 2.0f, true);
            } else {
                nat::taskGoToEntity(ped_, player, -1, 2.0f, speed);
            }
            lastFollowCmdMs_ = nowMs;
        }
        return false;
    }

    // Computes a safe nearby ground position ~2.4m in front-right of the player for Phone Summon.
    static Vector3 computeSafeSummonPos(Ped player, float& outHeadingDeg) {
        const Vector3 pPos = nat::getEntityCoords(player);
        const float pHeading = nat::getEntityHeading(player);
        const float hRad = pHeading * 0.0174532925f;
        // RAGE heading: 0 = +Y (North), 90 = -X (West); forward = (-sin, cos), right = (cos, sin)
        const float fwdX = -std::sin(hRad);
        const float fwdY =  std::cos(hRad);
        const float rgtX =  std::cos(hRad);
        const float rgtY =  std::sin(hRad);

        // Try front-right, front-left, front, back-right at 2.4m..3.2m
        static constexpr float kCandOffsets[][2] = {
            { 2.3f,  1.1f},
            { 2.3f, -1.1f},
            { 2.8f,  0.0f},
            {-2.2f,  1.2f},
        };
        for (const auto& off : kCandOffsets) {
            const float cx = pPos.x + fwdX * off[0] + rgtX * off[1];
            const float cy = pPos.y + fwdY * off[0] + rgtY * off[1];
            float gz = pPos.z;
            if (nat::getGroundZAndNormal(Vector3{cx, cy, pPos.z + 2.0f}, gz) && std::fabs(gz - pPos.z) <= 2.5f) {
                outHeadingDeg = std::fmod(pHeading + 180.0f, 360.0f);
                return Vector3{cx, cy, gz + 0.05f};
            }
        }
        outHeadingDeg = std::fmod(pHeading + 180.0f, 360.0f);
        return Vector3{pPos.x + fwdX * 2.2f, pPos.y + fwdY * 2.2f, pPos.z + 0.05f};
    }

private:
    void ensurePlayerGroupMembership(Ped player) {
        if (!ped_.valid() || !player.valid()) return;
        Entity grp = nat::getPedGroupIndex(player);
        if (!nat::doesGroupExist(grp)) {
            if (!nat::doesGroupExist(ownedGroup_)) {
                ownedGroup_ = nat::createGroup(0);
            }
            grp = ownedGroup_;
            if (nat::doesGroupExist(grp)) {
                nat::setPedAsGroupLeader(player, grp, true);
            }
        }
        if (nat::doesGroupExist(grp)) {
            if (!nat::isPedGroupMember(ped_, grp, false)) {
                nat::setPedAsGroupMember(ped_, grp);
            }
            nat::setGroupFormation(grp, 0);
            nat::setGroupFormationSpacing(grp, 1.8f, 1.2f, 2.0f);
            nat::setGroupSeparationRange(grp, 150.0f);
            nat::setPedCanTeleportToGroupLeader(ped_, grp, true);
        }
    }

    static int findFreePassengerSeat(Entity veh) {
        int maxPass = nat::getVehicleMaxNumberOfPassengers(veh);
        if (maxPass <= 0) maxPass = 3;
        if (maxPass > 7)  maxPass = 7;
        for (int s = 0; s < maxPass; ++s) {
            if (nat::isVehicleSeatFree(veh, s)) return s;
        }
        return -1;
    }

    Ped         ped_{};
    Entity      ownedGroup_{};
    uint32_t    contactId_       = 0;
    std::string displayName_;
    bool        isFemale_        = true;
    bool        spawnedByUs_     = false;
    bool        active_          = false;
    bool        wasInScene_      = false;
    float       lastDist_        = 0.0f;
    uint64_t    adoptedAtMs_     = 0;
    uint64_t    lastTickMs_      = 0;
    uint64_t    lastFollowCmdMs_ = 0;
    uint64_t    lastVehCmdMs_    = 0;
};

#endif  // !OSTIM_COMPANION_NO_NATIVES

}  // namespace ostim
