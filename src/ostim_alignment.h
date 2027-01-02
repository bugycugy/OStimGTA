// src/ostim_alignment.h — Per-(combo, sceneId, actorSlot) actor alignment offset persistence.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32) && !defined(OSTIM_PENGVIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "json_mini.h"

namespace ostim {

struct ActorAlign {
    float x             = 0.0f;  // meters (character/anchor local right)
    float y             = 0.0f;  // meters (character/anchor local forward)
    float z             = 0.0f;  // meters (world up)
    float rotDeg        = 0.0f;  // degrees yaw offset
    float scale         = 1.0f;  // relative scale multiplier
    int   sosBendOffset = 0;     // male genital bend offset (-10..+9 effective)
    float tiltFwdDeg    = 0.0f;  // degrees, whole-body lean towards +Y, about the hips
    float tiltSideDeg   = 0.0f;  // degrees, whole-body lean towards +X, about the hips

    bool sameAs(const ActorAlign& o) const {
        return std::fabs(x - o.x) < 1e-4f && std::fabs(y - o.y) < 1e-4f && std::fabs(z - o.z) < 1e-4f &&
               std::fabs(rotDeg - o.rotDeg) < 1e-3f && std::fabs(scale - o.scale) < 1e-4f &&
               std::fabs(tiltFwdDeg - o.tiltFwdDeg) < 1e-3f && std::fabs(tiltSideDeg - o.tiltSideDeg) < 1e-3f &&
               sosBendOffset == o.sosBendOffset;
    }

    bool isDefault() const {
        return std::fabs(x) < 1e-4f &&
               std::fabs(y) < 1e-4f &&
               std::fabs(z) < 1e-4f &&
               std::fabs(rotDeg) < 1e-3f &&
               std::fabs(tiltFwdDeg) < 1e-3f &&
               std::fabs(tiltSideDeg) < 1e-3f &&
               std::fabs(scale - 1.0f) < 1e-4f &&
               sosBendOffset == 0;
    }
};

class AlignmentDB {
public:
    static std::string makeComboKey(const std::vector<bool>& actorIsFemale) {
        std::string s = std::to_string(actorIsFemale.size()) + "_";
        for (bool fem : actorIsFemale) {
            s.push_back(fem ? 'F' : 'M');
        }
        return s;
    }

    bool load(const std::string& path) {
        JsonValue root;
        if (!loadJsonFile(path, root) || !root.isObject()) {
            return false;
        }
        std::lock_guard<std::mutex> lock(mtx_);
        entries_.clear();
        const JsonValue* combos = root.find("alignments");
        if (!combos || !combos->isObject()) combos = &root;

        for (const auto& comboKv : combos->asObject()) {
            if (!comboKv.second.isObject()) continue;
            const std::string combo = comboKv.first;
            for (const auto& sceneKv : comboKv.second.asObject()) {
                if (!sceneKv.second.isObject()) continue;
                const std::string scene = lowerCopy(sceneKv.first);
                for (const auto& slotKv : sceneKv.second.asObject()) {
                    if (!slotKv.second.isObject()) continue;
                    int slot = -1;
                    try {
                        slot = std::stoi(slotKv.first);
                    } catch (...) {
                        continue;
                    }
                    if (slot < 0) continue;
                    ActorAlign a{};
                    a.x             = slotKv.second["x"].asFloat(0.0f);
                    a.y             = slotKv.second["y"].asFloat(0.0f);
                    a.z             = slotKv.second["z"].asFloat(0.0f);
                    a.rotDeg        = slotKv.second["rotDeg"].asFloat(0.0f);
                    a.scale         = std::clamp(slotKv.second["scale"].asFloat(1.0f), 0.5f, 1.5f);
                    a.sosBendOffset = std::clamp(slotKv.second["sosBend"].asInt(0), -19, 19);
                    a.tiltFwdDeg    = std::clamp(slotKv.second["tiltFwd"].asFloat(0.0f), -90.0f, 90.0f);
                    a.tiltSideDeg   = std::clamp(slotKv.second["tiltSide"].asFloat(0.0f), -90.0f, 90.0f);
                    if (!a.isDefault()) {
                        entries_[combo][scene][slot] = a;
                    }
                }
            }
        }
        dirty_ = false;
        return true;
    }

    bool save(const std::string& path) const {
        JsonValue root = JsonValue::object();
        root["version"] = 1;
        JsonValue aligns = JsonValue::object();

        {
            std::lock_guard<std::mutex> lock(mtx_);
            for (const auto& comboKv : entries_) {
                JsonValue sceneObj = JsonValue::object();
                for (const auto& sceneKv : comboKv.second) {
                    JsonValue slotObj = JsonValue::object();
                    for (const auto& slotKv : sceneKv.second) {
                        const ActorAlign& a = slotKv.second;
                        if (a.isDefault()) continue;
                        JsonValue av = JsonValue::object();
                        av["x"]       = a.x;
                        av["y"]       = a.y;
                        av["z"]       = a.z;
                        av["rotDeg"]  = a.rotDeg;
                        av["scale"]   = a.scale;
                        av["sosBend"] = a.sosBendOffset;
                        av["tiltFwd"]  = a.tiltFwdDeg;
                        av["tiltSide"] = a.tiltSideDeg;
                        slotObj[std::to_string(slotKv.first)] = std::move(av);
                    }
                    if (!slotObj.empty()) {
                        sceneObj[sceneKv.first] = std::move(slotObj);
                    }
                }
                if (!sceneObj.empty()) {
                    aligns[comboKv.first] = std::move(sceneObj);
                }
            }
        }

        root["alignments"] = std::move(aligns);
        const bool ok = saveJsonFile(path, root, 2);
        if (ok) {
            std::lock_guard<std::mutex> lock(mtx_);
            dirty_ = false;
        }
        return ok;
    }

    ActorAlign get(const std::string& combo, const std::string& sceneId, int slot) const {
        std::lock_guard<std::mutex> lock(mtx_);
        auto itC = entries_.find(combo);
        if (itC == entries_.end()) return {};
        auto itS = itC->second.find(lowerCopy(sceneId));
        if (itS == itC->second.end()) return {};
        auto itA = itS->second.find(slot);
        return (itA != itS->second.end()) ? itA->second : ActorAlign{};
    }

    void set(const std::string& combo, const std::string& sceneId, int slot, const ActorAlign& a) {
        if (slot < 0) return;
        std::lock_guard<std::mutex> lock(mtx_);
        const std::string sc = lowerCopy(sceneId);
        if (a.isDefault()) {
            resetUnlocked(combo, sc, slot);
        } else {
            ActorAlign clamped = a;
            clamped.scale         = std::clamp(clamped.scale, 0.5f, 1.5f);
            clamped.sosBendOffset = std::clamp(clamped.sosBendOffset, -19, 19);
            clamped.tiltFwdDeg    = std::clamp(clamped.tiltFwdDeg, -90.0f, 90.0f);
            clamped.tiltSideDeg   = std::clamp(clamped.tiltSideDeg, -90.0f, 90.0f);
            entries_[combo][sc][slot] = clamped;
        }
        dirty_ = true;
    }

    void reset(const std::string& combo, const std::string& sceneId, int slot) {
        std::lock_guard<std::mutex> lock(mtx_);
        resetUnlocked(combo, lowerCopy(sceneId), slot);
        dirty_ = true;
    }

    void resetScene(const std::string& combo, const std::string& sceneId) {
        std::lock_guard<std::mutex> lock(mtx_);
        auto itC = entries_.find(combo);
        if (itC == entries_.end()) return;
        itC->second.erase(lowerCopy(sceneId));
        if (itC->second.empty()) entries_.erase(itC);
        dirty_ = true;
    }

    bool dirty() const {
        std::lock_guard<std::mutex> lock(mtx_);
        return dirty_;
    }

    void clearDirty() {
        std::lock_guard<std::mutex> lock(mtx_);
        dirty_ = false;
    }

private:
    using SlotMap  = std::map<int, ActorAlign>;
    using SceneMap = std::map<std::string, SlotMap>;
    using ComboMap = std::map<std::string, SceneMap>;

    mutable std::mutex mtx_;
    ComboMap           entries_;
    mutable bool       dirty_ = false;

    static std::string lowerCopy(std::string s) {
        for (char& c : s) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    }

    void resetUnlocked(const std::string& combo, const std::string& sceneLower, int slot) {
        auto itC = entries_.find(combo);
        if (itC == entries_.end()) return;
        auto itS = itC->second.find(sceneLower);
        if (itS == itC->second.end()) return;
        itS->second.erase(slot);
        if (itS->second.empty()) itC->second.erase(itS);
        if (itC->second.empty()) entries_.erase(itC);
    }
};

// ============================================================================
//  AnchorOffsetDB — Furniture / Wall Whole-Scene Anchor Offset Persistence
//  Stored atomically in OStimGTA/align_offsets.ini.
//  Cascade lookup priority:
//    Tier 1: (furnitureModelHash, sceneId)   -> key "h:<16-hex>|<scene_lower>"
//    Tier 2: (furnitureType, sceneId)        -> key "t:<type_lower>|<scene_lower>"
//    Tier 3: (furnitureType, "*")            -> key "t:<type_lower>|*"
//  Offsets (dx, dy, dz, dRotDeg) are stored in anchor-local coordinates
//  relative to baseAnchorHeadingRad so the same furniture works at any orientation.
// ============================================================================
struct AnchorOffset {
    float dx      = 0.0f;  // anchor-local right (meters)
    float dy      = 0.0f;  // anchor-local forward (meters)
    float dz      = 0.0f;  // world up (meters)
    float dRotDeg = 0.0f;  // yaw rotation delta (degrees)

    bool isZero() const {
        return std::fabs(dx) < 1e-4f &&
               std::fabs(dy) < 1e-4f &&
               std::fabs(dz) < 1e-4f &&
               std::fabs(dRotDeg) < 1e-3f;
    }
};

class AnchorOffsetDB {
public:
    static std::string makeHashKey(uint64_t modelHash, const std::string& sceneId) {
        char hexBuf[24];
        std::snprintf(hexBuf, sizeof(hexBuf), "%016llx", static_cast<unsigned long long>(modelHash));
        return std::string("h:") + hexBuf + "|" + normalizeToken(sceneId);
    }

    static std::string makeTypeKey(const std::string& furnitureType, const std::string& sceneId) {
        return std::string("t:") + normalizeToken(furnitureType) + "|" + normalizeToken(sceneId);
    }

    bool find(uint64_t furnitureModelHash, const std::string& furnitureType,
              const std::string& sceneId, AnchorOffset& out, int* outTier = nullptr) const {
        std::lock_guard<std::mutex> lock(mtx_);
        const std::string scNorm = normalizeToken(sceneId);
        const std::string ftNorm = normalizeToken(furnitureType);

        // Tier 1: (furnitureModelHash, sceneId)
        if (furnitureModelHash != 0 && !scNorm.empty()) {
            const auto it = entries_.find(makeHashKey(furnitureModelHash, scNorm));
            if (it != entries_.end()) {
                out = it->second;
                if (outTier) *outTier = 1;
                return true;
            }
        }
        // Tier 2: (furnitureType, sceneId)
        if (!ftNorm.empty() && !scNorm.empty()) {
            const auto it = entries_.find(makeTypeKey(ftNorm, scNorm));
            if (it != entries_.end()) {
                out = it->second;
                if (outTier) *outTier = 2;
                return true;
            }
        }
        // Tier 3: (furnitureType, "*")
        if (!ftNorm.empty()) {
            const auto it = entries_.find(makeTypeKey(ftNorm, "*"));
            if (it != entries_.end()) {
                out = it->second;
                if (outTier) *outTier = 3;
                return true;
            }
        }
        if (outTier) *outTier = 0;
        return false;
    }

    void setByHash(uint64_t modelHash, const std::string& sceneId, const AnchorOffset& off) {
        if (modelHash == 0 || sceneId.empty()) return;
        std::lock_guard<std::mutex> lock(mtx_);
        const std::string key = makeHashKey(modelHash, sceneId);
        if (off.isZero()) {
            entries_.erase(key);
        } else {
            entries_[key] = clampOffset(off);
        }
        dirty_ = true;
    }

    void setByType(const std::string& furnitureType, const std::string& sceneId, const AnchorOffset& off) {
        if (furnitureType.empty() || sceneId.empty()) return;
        std::lock_guard<std::mutex> lock(mtx_);
        const std::string key = makeTypeKey(furnitureType, sceneId);
        if (off.isZero()) {
            entries_.erase(key);
        } else {
            entries_[key] = clampOffset(off);
        }
        dirty_ = true;
    }

    // Convenience: persists the most specific key available for the active anchor.
    // If modelHash != 0, stores (modelHash, sceneId); otherwise stores (furnitureType, sceneId).
    void setForAnchor(uint64_t modelHash, const std::string& furnitureType,
                      const std::string& sceneId, const AnchorOffset& off) {
        if (modelHash != 0) {
            setByHash(modelHash, sceneId, off);
        } else if (!furnitureType.empty()) {
            setByType(furnitureType, sceneId, off);
        }
    }

    bool resetForAnchor(uint64_t modelHash, const std::string& furnitureType, const std::string& sceneId) {
        std::lock_guard<std::mutex> lock(mtx_);
        bool removed = false;
        if (modelHash != 0 && !sceneId.empty()) {
            removed = (entries_.erase(makeHashKey(modelHash, sceneId)) > 0) || removed;
        }
        if (!furnitureType.empty() && !sceneId.empty()) {
            removed = (entries_.erase(makeTypeKey(furnitureType, sceneId)) > 0) || removed;
        }
        if (!furnitureType.empty() && normalizeToken(sceneId) == "*") {
            removed = (entries_.erase(makeTypeKey(furnitureType, "*")) > 0) || removed;
        }
        if (removed) dirty_ = true;
        return removed;
    }

    size_t count() const {
        std::lock_guard<std::mutex> lock(mtx_);
        return entries_.size();
    }

    bool load(const std::string& path) {
        std::ifstream f(path);
        if (!f.is_open()) return false;

        std::map<std::string, AnchorOffset> parsed;
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string trimmed = trimCopy(line);
            if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#' || trimmed[0] == '[') continue;
            const size_t eq = trimmed.find('=');
            if (eq == std::string::npos || eq == 0) continue;
            const std::string key = trimCopy(trimmed.substr(0, eq));
            const std::string val = trimCopy(trimmed.substr(eq + 1));
            if (key.size() < 4 || (key[0] != 'h' && key[0] != 't') || key[1] != ':') continue;
            if (key.find('|') == std::string::npos) continue;

            AnchorOffset off{};
            float vals[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            const char* cur = val.c_str();
            bool parsedAll = true;
            for (int k = 0; k < 4; ++k) {
                char* endp = nullptr;
                vals[k] = std::strtof(cur, &endp);
                if (endp == cur || !std::isfinite(vals[k])) { parsedAll = false; break; }
                while (*endp == ' ' || *endp == '\t') ++endp;
                if (k < 3) {
                    if (*endp != ',') { parsedAll = false; break; }
                    cur = endp + 1;
                }
            }
            if (parsedAll) {
                off.dx      = vals[0];
                off.dy      = vals[1];
                off.dz      = vals[2];
                off.dRotDeg = vals[3];
                off = clampOffset(off);
                if (!off.isZero()) {
                    parsed[normalizeKey(key)] = off;
                }
            }
        }

        std::lock_guard<std::mutex> lock(mtx_);
        entries_ = std::move(parsed);
        dirty_   = false;
        return true;
    }

    bool save(const std::string& path) const {
        if (path.empty()) return false;
        std::map<std::string, AnchorOffset> copy;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            copy = entries_;
        }

        const std::string tmpPath = path + ".tmp";
        {
            std::ofstream f(tmpPath, std::ios::out | std::ios::trunc);
            if (!f.is_open()) return false;
            f << "; OStimGTA Furniture & Wall Anchor Offsets (auto-generated)\n";
            f << "; Keys: h:<modelHashHex>|<sceneId>, t:<furnitureType>|<sceneId>, t:<furnitureType>|*\n";
            f << "; Values: dx,dy,dz,dRotDeg (anchor-local meters, world Z, yaw degrees)\n";
            f << "[AnchorOffsets]\n";
            char row[128];
            for (const auto& kv : copy) {
                if (kv.second.isZero()) continue;
                std::snprintf(row, sizeof(row), "%.4f,%.4f,%.4f,%.2f",
                              kv.second.dx, kv.second.dy, kv.second.dz, kv.second.dRotDeg);
                f << kv.first << "=" << row << "\n";
            }
            f.flush();
            if (!f.good()) return false;
        }

        bool replaced = false;
#if defined(_WIN32) && !defined(OSTIM_PENGVIN)
        replaced = (MoveFileExA(tmpPath.c_str(), path.c_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0);
        if (!replaced) {
            DeleteFileA(tmpPath.c_str());
        }
#else
        replaced = (std::rename(tmpPath.c_str(), path.c_str()) == 0);
        if (!replaced) {
            std::remove(tmpPath.c_str());
        }
#endif
        if (replaced) {
            std::lock_guard<std::mutex> lock(mtx_);
            dirty_ = false;
        }
        return replaced;
    }

private:
    mutable std::mutex                  mtx_;
    std::map<std::string, AnchorOffset> entries_;
    mutable bool                        dirty_ = false;

    static AnchorOffset clampOffset(AnchorOffset off) {
        off.dx = std::clamp(off.dx, -10.0f, 10.0f);
        off.dy = std::clamp(off.dy, -10.0f, 10.0f);
        off.dz = std::clamp(off.dz, -5.0f, 5.0f);
        while (off.dRotDeg >  180.0f) off.dRotDeg -= 360.0f;
        while (off.dRotDeg < -180.0f) off.dRotDeg += 360.0f;
        return off;
    }

    static std::string trimCopy(const std::string& s) {
        size_t a = 0;
        while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        size_t b = s.size();
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }

    static std::string normalizeToken(const std::string& s) {
        std::string out = trimCopy(s);
        for (char& c : out) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return out;
    }

    static std::string normalizeKey(const std::string& k) {
        return normalizeToken(k);
    }
};

}  // namespace ostim
