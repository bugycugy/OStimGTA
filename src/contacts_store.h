// src/contacts_store.h — Persistent 1:1 Saved Contacts store for Instant Invite & Native Smartphone App.
// Builds directly on SavedCharacter (src/saved_characters.h) for lossless MetaPed Look, outfit pieces,
// CrExpressions morphs, and anatomy persistence, with deduplication, atomic disk writes, and an
// independently authored readable contact name pool.
// Header-only, zero TLS / thread_local, compiles cleanly on Windows, PengVIn, and standalone unit tests.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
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

#include "saved_characters.h"

namespace ostim {

struct ContactEntry {
    uint32_t       id              = 0;
    uint64_t       fingerprint     = 0;
    uint64_t       addedEpochSec   = 0;
    uint64_t       lastSummonedSec = 0;
    uint64_t       portraitTexKey  = 0;  // Optional verified ttdb_ui.ttpf 64-bit portrait texture key
    std::string    portraitFile;         // Optional relative filename in OStimGTA/portraits/ (e.g. contact_1.bc7)
    SavedCharacter character{};
};

// Verified GTA VI 1.0.2.1 64-bit MurmurHash3_x64_128 story protagonist / story NPC model keys.
namespace story_models {
inline constexpr uint64_t kLuciaCaminos = 0x6B13B6B43F959856ULL;  // player_story000_00
inline constexpr uint64_t kJasonDuval   = 0xFBF1DAE41545B75DULL;  // player_story000_01
}  // namespace story_models

struct ContactUpsertResult {
    int      index   = -1;
    uint32_t id      = 0;
    bool     updated = false;
};

class ContactsStore {
public:
    ContactsStore() = default;

    size_t count() const { return entries_.size(); }
    bool   empty() const { return entries_.empty(); }
    const std::vector<ContactEntry>& entries() const { return entries_; }
    const std::string& filePath() const { return filePath_; }

    const ContactEntry* getAt(size_t idx) const {
        return (idx < entries_.size()) ? &entries_[idx] : nullptr;
    }

    const ContactEntry* findById(uint32_t id) const {
        const int idx = findIndexById(id);
        return (idx >= 0) ? &entries_[static_cast<size_t>(idx)] : nullptr;
    }

    int findIndexById(uint32_t id) const {
        if (id == 0) return -1;
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i].id == id) return static_cast<int>(i);
        }
        return -1;
    }

    int findIndexByFingerprint(uint64_t fp) const {
        if (fp == 0) return -1;
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i].fingerprint == fp) return static_cast<int>(i);
        }
        return -1;
    }

    // Computes a deterministic 64-bit identity fingerprint for deduplication across re-invites.
    // Ignores transient name changes and uses modelKey + gender + MetaPed Look identity + sorted piece items.
    static uint64_t computeFingerprint(const SavedCharacter& sc) {
        uint64_t h = 14695981039346656037ULL;
        auto mix64 = [&](uint64_t v) {
            for (int b = 0; b < 8; ++b) {
                h ^= static_cast<uint8_t>((v >> (b * 8)) & 0xFFu);
                h *= 1099511628211ULL;
            }
        };
        mix64(sc.modelKey);
        mix64(sc.isFemale ? 1ULL : 0ULL);
        mix64(static_cast<uint64_t>(static_cast<int64_t>(sc.lookIdx)));
        mix64(static_cast<uint64_t>(sc.lookId));
        mix64(static_cast<uint64_t>(sc.filedHash));
        mix64(static_cast<uint64_t>(sc.keyGender));

        // Canonical sorted subset of outfit piece item hashes so identical street NPCs deduplicate reliably.
        std::vector<uint64_t> pkeys;
        pkeys.reserve(sc.pieces.size());
        for (const auto& p : sc.pieces) {
            if (p.item == 0) continue;
            const uint64_t pk = (static_cast<uint64_t>(p.cat) << 32) | static_cast<uint64_t>(p.item);
            pkeys.push_back(pk);
        }
        std::sort(pkeys.begin(), pkeys.end());
        pkeys.erase(std::unique(pkeys.begin(), pkeys.end()), pkeys.end());
        mix64(static_cast<uint64_t>(pkeys.size()));
        for (uint64_t pk : pkeys) {
            mix64(pk);
        }
        return (h == 0) ? 1ULL : h;
    }

    // Independently authored readable contact name pools (female & male).
    static std::string pickUniqueName(bool isFemale, uint64_t seed, const std::vector<ContactEntry>& existing) {
        static constexpr const char* kFemaleNames[] = {
            "Sofia Morales",   "Camila Vega",     "Valeria Cruz",    "Elena Navarro",
            "Nadia Flores",    "Maya Castillo",   "Chloe Bennett",   "Aria Delgado",
            "Isabella Reyes",  "Sienna Brooks",   "Lila Ramirez",    "Tessa Hayes",
            "Marina Silva",    "Clara Ortega",    "Bianca Torres",   "Naomi Rivera",
            "Jade Foster",     "Eva Mendez",      "Ruby Dawson",     "Alina Romero",
            "Kira Solis",      "Lana Herrera",    "Zoe Morales",     "Carmen Ortiz",
            "Hannah Reid",     "Stella Vance",    "Nora Medina",     "Giselle Ramos",
            "Audrey Lin",      "Paige Morales",   "Talia Guzman",    "Vivian Cole",
            "Daniella Soto",   "Mila Alvarez",    "Selena Vargas",   "Renee Morales",
        };
        static constexpr const char* kMaleNames[] = {
            "Mateo Cruz",      "Lucas Navarro",   "Diego Reyes",     "Marco Silva",
            "Julian Vega",     "Rafael Ortiz",    "Devon Brooks",    "Adrian Torres",
            "Leo Castillo",    "Roman Foster",    "Gabriel Ramos",   "Cole Bennett",
            "Dante Morales",   "Hector Alvarez",  "Eli Dawson",      "Victor Medina",
            "Tomas Herrera",   "Owen Hayes",      "Carlos Soto",     "Nathan Reid",
            "Xavier Solis",    "Liam Vargas",     "Andres Delgado",  "Samir Patel",
            "Nico Romero",     "Caleb Cole",      "Isaac Flores",    "Hugo Mendez",
        };

        const char* const* pool = isFemale ? kFemaleNames : kMaleNames;
        const size_t       n    = isFemale ? (sizeof(kFemaleNames) / sizeof(kFemaleNames[0]))
                                           : (sizeof(kMaleNames) / sizeof(kMaleNames[0]));

        auto isTaken = [&](const std::string& cand) -> bool {
            for (const auto& e : existing) {
                if (e.character.name == cand) return true;
            }
            return false;
        };

        const size_t start = static_cast<size_t>(seed % n);
        for (size_t off = 0; off < n; ++off) {
            const std::string cand = pool[(start + off) % n];
            if (!isTaken(cand)) return cand;
        }
        // Fallback with numeric suffix if entire pool is exhausted
        const std::string base = pool[start];
        for (int k = 2; k < 10000; ++k) {
            const std::string cand = base + " #" + std::to_string(k);
            if (!isTaken(cand)) return cand;
        }
        return isFemale ? "Contact (F)" : "Contact (M)";
    }

    // Returns canonical display name for known GTA VI story character models, or nullptr for generic street NPCs.
    static const char* knownStoryNpcName(uint64_t modelKey) {
        switch (modelKey) {
            case story_models::kLuciaCaminos: return "Lucia Caminos";
            case story_models::kJasonDuval:   return "Jason Duval";
            default:                          return nullptr;
        }
    }

    // Resolves the initial display name for a newly captured contact:
    //  1) Known story NPC model (e.g., Lucia Caminos, Jason Duval) — with numeric suffix only if already taken.
    //  2) Otherwise picks a unique readable name from the gender pool.
    static std::string resolveInitialName(const SavedCharacter& sc, uint64_t seed,
                                          const std::vector<ContactEntry>& existing) {
        if (const char* storyName = knownStoryNpcName(sc.modelKey)) {
            auto isTaken = [&](const std::string& cand) -> bool {
                for (const auto& e : existing) {
                    if (e.character.name == cand) return true;
                }
                return false;
            };
            const std::string base(storyName);
            if (!isTaken(base)) return base;
            for (int k = 2; k < 10000; ++k) {
                const std::string cand = base + " #" + std::to_string(k);
                if (!isTaken(cand)) return cand;
            }
            return base;
        }
        return pickUniqueName(sc.isFemale, seed, existing);
    }

    // Loads contacts from INI file (e.g., <dataDir>\contacts.ini).
    bool load(const std::string& path) {
        filePath_ = path;
        entries_.clear();
        nextId_ = 1u;
        if (path.empty()) return false;

        std::ifstream f(path);
        if (!f.is_open()) return false;

        bool hasSection = false;
        ContactEntry cur{};

        auto flushCur = [&]() {
            if (!hasSection) return;
            if (cur.character.modelKey != 0) {
                cur.character.femaleApp.clamp();
                cur.character.maleApp.clamp();
                cur.character.name = sanitizeName(cur.character.name);
                if (cur.fingerprint == 0) {
                    cur.fingerprint = computeFingerprint(cur.character);
                }
                if (cur.id == 0) {
                    cur.id = nextId_++;
                } else if (cur.id >= nextId_) {
                    nextId_ = cur.id + 1u;
                }
                if (cur.character.name.empty()) {
                    cur.character.name = resolveInitialName(cur.character, cur.fingerprint, entries_);
                }
                entries_.push_back(std::move(cur));
            }
            cur        = ContactEntry{};
            hasSection = false;
        };

        std::string line;
        bool firstLine = true;
        while (std::getline(f, line)) {
            if (firstLine) {
                firstLine = false;
                if (line.size() >= 3 &&
                    static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB &&
                    static_cast<unsigned char>(line[2]) == 0xBF) {
                    line.erase(0, 3);
                }
            }
            const std::string s = trim(line);
            if (s.empty() || s[0] == ';' || s[0] == '#') continue;

            if (s.front() == '[' && s.back() == ']') {
                flushCur();
                cur        = ContactEntry{};
                const std::string hdr = toUpperAscii(trim(s.substr(1, s.size() - 2)));
                hasSection = (hdr.rfind("CONTACT.", 0) == 0);
                continue;
            }
            if (!hasSection) continue;

            const size_t eq = s.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = toUpperAscii(trim(s.substr(0, eq)));
            const std::string val = trim(s.substr(eq + 1));

            if      (key == "ID")                  cur.id                              = parseDec32(val, cur.id);
            else if (key == "FINGERPRINT")         cur.fingerprint                     = parseHex64(val, cur.fingerprint);
            else if (key == "ADDEDEPOCHSEC")       cur.addedEpochSec                   = parseDec64(val, cur.addedEpochSec);
            else if (key == "LASTSUMMONEDSEC")     cur.lastSummonedSec                 = parseDec64(val, cur.lastSummonedSec);
            else if (key == "NAME")                cur.character.name                  = sanitizeName(val);
            else if (key == "ISFEMALE")            cur.character.isFemale              = parseBool(val, cur.character.isFemale);
            else if (key == "MODELKEY")            cur.character.modelKey              = parseHex64(val, cur.character.modelKey);
            else if (key == "LOOKIDX")             cur.character.lookIdx               = parseInt(val, cur.character.lookIdx, -1, 1024);
            else if (key == "LOOKID")              cur.character.lookId                = parseHex32(val, cur.character.lookId);
            else if (key == "FILEDHASH")           cur.character.filedHash             = parseHex32(val, cur.character.filedHash);
            else if (key == "KEYGENDER")           cur.character.keyGender             = static_cast<uint32_t>(parseInt(val, static_cast<int>(cur.character.keyGender), 0, 1));
            else if (key == "PIECES")              parsePieces(val, cur.character.pieces);
            else if (key == "EXPRS")               parseExprs(val, cur.character.exprs);
            else if (key == "FEMALENIPPLES")       cur.character.femaleApp.nipples     = parseBool(val, cur.character.femaleApp.nipples);
            else if (key == "FEMALEAREOLASTYLE")   cur.character.femaleApp.areolaStyle = parseInt(val, cur.character.femaleApp.areolaStyle, -1, 5);
            else if (key == "FEMALEGENITALS")      cur.character.femaleApp.genitals    = parseBool(val, cur.character.femaleApp.genitals);
            else if (key == "FEMALEGENITALPACK")   cur.character.femaleApp.genitalPack = parseInt(val, cur.character.femaleApp.genitalPack, -1, 2);
            else if (key == "FEMALEPUBICSTYLE")    cur.character.femaleApp.pubicStyle  = parseInt(val, cur.character.femaleApp.pubicStyle, -1, 3);
            else if (key == "MALEGENITALS")        cur.character.maleApp.genitals      = parseBool(val, cur.character.maleApp.genitals);
            else if (key == "MALEPUBICSTYLE")      cur.character.maleApp.pubicStyle    = parseInt(val, cur.character.maleApp.pubicStyle, -1, 2);
            else if (key == "VOICEVOLUMEOVERRIDE") cur.character.voiceVolumeOverride   = parseVoiceVol(val, cur.character.voiceVolumeOverride);
            else if (key == "PORTRAITTEXKEY")      cur.portraitTexKey                  = parseHex64(val, cur.portraitTexKey);
            else if (key == "PORTRAITFILE")        cur.portraitFile                    = sanitizeName(val);
        }
        flushCur();
        return true;
    }

    // Atomically persists contacts to disk via sibling .tmp file + replace so crashes never truncate contacts.ini.
    bool save(const std::string& pathOverride = {}) const {
        const std::string outPath = pathOverride.empty() ? filePath_ : pathOverride;
        if (outPath.empty()) return false;

        const std::string tmpPath = outPath + ".tmp";
        {
            std::ofstream f(tmpPath, std::ios::binary | std::ios::trunc);
            if (!f.is_open()) return false;

            auto bstr = [](bool v) { return v ? "true" : "false"; };
            f << "; OStimGTA persistent 1:1 contacts (UTF-8)\n\n";

            char hexBuf[64];
            for (size_t i = 0; i < entries_.size(); ++i) {
                const ContactEntry& ce = entries_[i];
                const SavedCharacter& sc = ce.character;
                FemaleAppearance fem = sc.femaleApp;
                MaleAppearance   mal = sc.maleApp;
                fem.clamp();
                mal.clamp();

                f << "[Contact." << i << "]\n";
                f << "id=" << ce.id << "\n";
                std::snprintf(hexBuf, sizeof(hexBuf), "0x%016llX", static_cast<unsigned long long>(ce.fingerprint));
                f << "fingerprint=" << hexBuf << "\n";
                f << "addedEpochSec=" << static_cast<unsigned long long>(ce.addedEpochSec) << "\n";
                f << "lastSummonedSec=" << static_cast<unsigned long long>(ce.lastSummonedSec) << "\n";
                f << "name=" << sanitizeName(sc.name) << "\n";
                f << "isFemale=" << bstr(sc.isFemale) << "\n";

                std::snprintf(hexBuf, sizeof(hexBuf), "0x%016llX", static_cast<unsigned long long>(sc.modelKey));
                f << "modelKey=" << hexBuf << "\n";
                f << "lookIdx=" << sc.lookIdx << "\n";
                std::snprintf(hexBuf, sizeof(hexBuf), "0x%08X", sc.lookId);
                f << "lookId=" << hexBuf << "\n";
                std::snprintf(hexBuf, sizeof(hexBuf), "0x%08X", sc.filedHash);
                f << "filedHash=" << hexBuf << "\n";
                f << "keyGender=" << sc.keyGender << "\n";

                f << "pieces=";
                for (size_t pi = 0; pi < sc.pieces.size(); ++pi) {
                    const auto& p = sc.pieces[pi];
                    if (pi > 0) f << ",";
                    std::snprintf(hexBuf, sizeof(hexBuf), "%08X:%08X:%016llX:%08X:%d",
                                  p.item, p.cat, static_cast<unsigned long long>(p.keyLo), p.keyHi, p.hasKey ? 1 : 0);
                    f << hexBuf;
                }
                f << "\n";

                f << "exprs=";
                bool firstExpr = true;
                for (const auto& e : sc.exprs) {
                    if (!e.hash || !std::isfinite(e.val)) continue;
                    if (!firstExpr) f << ",";
                    firstExpr = false;
                    std::snprintf(hexBuf, sizeof(hexBuf), "%08X=%.5g", e.hash, e.val);
                    f << hexBuf;
                }
                f << "\n";

                f << "femaleNipples="     << bstr(fem.nipples)  << "\n";
                f << "femaleAreolaStyle=" << fem.areolaStyle    << "\n";
                f << "femaleGenitals="    << bstr(fem.genitals) << "\n";
                f << "femaleGenitalPack=" << fem.genitalPack    << "\n";
                f << "femalePubicStyle="  << fem.pubicStyle     << "\n";
                f << "maleGenitals="      << bstr(mal.genitals) << "\n";
                f << "malePubicStyle="    << mal.pubicStyle     << "\n";
                if (sc.voiceVolumeOverride >= 0.0f) {
                    std::snprintf(hexBuf, sizeof(hexBuf), "%.2f", std::clamp(sc.voiceVolumeOverride, 0.0f, 1.0f));
                    f << "voiceVolumeOverride=" << hexBuf << "\n";
                }
                if (ce.portraitTexKey != 0) {
                    std::snprintf(hexBuf, sizeof(hexBuf), "0x%016llX", static_cast<unsigned long long>(ce.portraitTexKey));
                    f << "portraitTexKey=" << hexBuf << "\n";
                }
                if (!ce.portraitFile.empty()) {
                    f << "portraitFile=" << sanitizeName(ce.portraitFile) << "\n";
                }
                f << "\n";
            }
            f.flush();
            if (!f.good()) return false;
        }

        return atomicReplaceFile(tmpPath, outPath);
    }

    // Adds or updates a saved contact from a 1:1 captured SavedCharacter.
    // Deduplicates by known existingId first, then by exact fingerprint, then by strong Look+outfit match.
    ContactUpsertResult upsertFromCapture(SavedCharacter sc,
                                          uint32_t       existingId  = 0,
                                          uint64_t       nowEpochSec = 0) {
        ContactUpsertResult res{};
        if (sc.modelKey == 0) return res;

        sc.femaleApp.clamp();
        sc.maleApp.clamp();
        sc.name = sanitizeName(sc.name);
        const uint64_t fp = computeFingerprint(sc);
        if (nowEpochSec == 0) {
            const std::time_t t = std::time(nullptr);
            nowEpochSec = (t > 0) ? static_cast<uint64_t>(t) : 1ULL;
        }

        int matchIdx = (existingId != 0) ? findIndexById(existingId) : -1;
        if (matchIdx < 0) matchIdx = findIndexByFingerprint(fp);
        if (matchIdx < 0) matchIdx = findSimilarMatch(sc);

        if (matchIdx >= 0) {
            ContactEntry& dst = entries_[static_cast<size_t>(matchIdx)];
            const std::string keepName = dst.character.name;
            dst.character = std::move(sc);
            if (!keepName.empty()) {
                dst.character.name = keepName;
            } else if (dst.character.name.empty()) {
                dst.character.name = resolveInitialName(dst.character, fp, entries_);
            }
            dst.fingerprint = fp;
            if (dst.addedEpochSec == 0) dst.addedEpochSec = nowEpochSec;
            if (!filePath_.empty()) save();
            res.index   = matchIdx;
            res.id      = dst.id;
            res.updated = true;
            return res;
        }

        ContactEntry ce{};
        ce.id            = nextId_++;
        ce.fingerprint   = fp;
        ce.addedEpochSec = nowEpochSec;
        if (sc.name.empty()) {
            sc.name = resolveInitialName(sc, fp, entries_);
        }
        ce.character = std::move(sc);
        entries_.push_back(std::move(ce));
        if (!filePath_.empty()) save();

        res.index   = static_cast<int>(entries_.size()) - 1;
        res.id      = entries_.back().id;
        res.updated = false;
        return res;
    }

    bool markSummoned(uint32_t id, uint64_t nowEpochSec = 0) {
        const int idx = findIndexById(id);
        if (idx < 0) return false;
        if (nowEpochSec == 0) {
            const std::time_t t = std::time(nullptr);
            nowEpochSec = (t > 0) ? static_cast<uint64_t>(t) : 1ULL;
        }
        entries_[static_cast<size_t>(idx)].lastSummonedSec = nowEpochSec;
        if (!filePath_.empty()) save();
        return true;
    }

    bool renameById(uint32_t id, const std::string& newName) {
        const int idx = findIndexById(id);
        if (idx < 0) return false;
        const std::string clean = sanitizeName(newName);
        if (clean.empty()) return false;
        entries_[static_cast<size_t>(idx)].character.name = clean;
        if (!filePath_.empty()) save();
        return true;
    }

    bool setPortraitById(uint32_t id, uint64_t portraitTexKey, const std::string& portraitFile = {}) {
        const int idx = findIndexById(id);
        if (idx < 0) return false;
        entries_[static_cast<size_t>(idx)].portraitTexKey = portraitTexKey;
        entries_[static_cast<size_t>(idx)].portraitFile   = sanitizeName(portraitFile);
        if (!filePath_.empty()) save();
        return true;
    }

    bool removeById(uint32_t id) {
        const int idx = findIndexById(id);
        if (idx < 0) return false;
        return removeAt(static_cast<size_t>(idx));
    }

    bool removeAt(size_t idx) {
        if (idx >= entries_.size()) return false;
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(idx));
        if (!filePath_.empty()) save();
        return true;
    }

private:
    std::vector<ContactEntry> entries_;
    std::string               filePath_;
    uint32_t                  nextId_ = 1u;

    // Fallback deduplication when a ped was re-invited after slight outfit/dirt piece drift:
    // requires exact modelKey + gender + non-zero lookId/filedHash match and >=75% piece overlap.
    int findSimilarMatch(const SavedCharacter& sc) const {
        if (sc.lookId == 0 && sc.filedHash == 0) return -1;
        for (size_t i = 0; i < entries_.size(); ++i) {
            const SavedCharacter& e = entries_[i].character;
            if (e.modelKey != sc.modelKey || e.isFemale != sc.isFemale) continue;
            if (e.lookIdx != sc.lookIdx || e.lookId != sc.lookId || e.filedHash != sc.filedHash) continue;
            if (sc.pieces.empty() && e.pieces.empty()) return static_cast<int>(i);
            const size_t maxSz = std::max(sc.pieces.size(), e.pieces.size());
            if (maxSz == 0) return static_cast<int>(i);
            size_t shared = 0;
            for (const auto& a : sc.pieces) {
                for (const auto& b : e.pieces) {
                    if (a.item == b.item && a.cat == b.cat) {
                        ++shared;
                        break;
                    }
                }
            }
            if (shared * 4 >= maxSz * 3) return static_cast<int>(i);
        }
        return -1;
    }

    static bool atomicReplaceFile(const std::string& tmpPath, const std::string& dstPath) {
#if defined(_WIN32) && !defined(OSTIM_PENGVIN)
        auto toWide = [](const std::string& s) -> std::wstring {
            if (s.empty()) return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
            if (n <= 0) return {};
            std::wstring w(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
            return w;
        };
        const std::wstring wTmp = toWide(tmpPath);
        const std::wstring wDst = toWide(dstPath);
        if (!wTmp.empty() && !wDst.empty()) {
            if (MoveFileExW(wTmp.c_str(), wDst.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE) {
                return true;
            }
            // Fallback without WRITE_THROUGH on virtualized/network filesystems
            if (MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE) {
                return true;
            }
        }
        DeleteFileA(tmpPath.c_str());
        return false;
#else
        if (std::rename(tmpPath.c_str(), dstPath.c_str()) == 0) return true;
        std::remove(tmpPath.c_str());
        return false;
#endif
    }

    static std::string trim(const std::string& s) {
        size_t a = 0;
        while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        size_t b = s.size();
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }

    static std::string sanitizeName(std::string s) {
        for (char& c : s) {
            if (c == '\r' || c == '\n') c = ' ';
        }
        return trim(s);
    }

    static std::string toUpperAscii(std::string s) {
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }

    static bool parseBool(const std::string& val, bool fallback) {
        const std::string u = toUpperAscii(trim(val));
        if (u == "1" || u == "TRUE" || u == "YES" || u == "ON") return true;
        if (u == "0" || u == "FALSE" || u == "NO" || u == "OFF") return false;
        return fallback;
    }

    static int parseInt(const std::string& val, int fallback, int lo, int hi) {
        const std::string t = trim(val);
        if (t.empty()) return fallback;
        char* end = nullptr;
        const long v = std::strtol(t.c_str(), &end, 10);
        if (end == t.c_str()) return fallback;
        return std::clamp(static_cast<int>(v), lo, hi);
    }

    static uint32_t parseDec32(const std::string& val, uint32_t fallback) {
        const std::string t = trim(val);
        if (t.empty()) return fallback;
        char* end = nullptr;
        const unsigned long v = std::strtoul(t.c_str(), &end, 10);
        if (end == t.c_str()) return fallback;
        return static_cast<uint32_t>(v);
    }

    static uint64_t parseDec64(const std::string& val, uint64_t fallback) {
        const std::string t = trim(val);
        if (t.empty()) return fallback;
        char* end = nullptr;
        const unsigned long long v = std::strtoull(t.c_str(), &end, 10);
        if (end == t.c_str()) return fallback;
        return static_cast<uint64_t>(v);
    }

    static float parseVoiceVol(const std::string& val, float fallback) {
        const std::string t = trim(val);
        if (t.empty()) return fallback;
        char* end = nullptr;
        const float v = std::strtof(t.c_str(), &end);
        if (end == t.c_str() || !std::isfinite(v)) return fallback;
        if (v < 0.0f) return -1.0f;
        return std::clamp(v, 0.0f, 1.0f);
    }

    static uint32_t parseHex32(const std::string& val, uint32_t fallback) {
        const std::string t = trim(val);
        if (t.empty()) return fallback;
        char* end = nullptr;
        const unsigned long v = std::strtoul(t.c_str(), &end, 16);
        if (end == t.c_str()) return fallback;
        return static_cast<uint32_t>(v);
    }

    static uint64_t parseHex64(const std::string& val, uint64_t fallback) {
        const std::string t = trim(val);
        if (t.empty()) return fallback;
        char* end = nullptr;
        const unsigned long long v = std::strtoull(t.c_str(), &end, 16);
        if (end == t.c_str()) return fallback;
        return static_cast<uint64_t>(v);
    }

    static void parsePieces(const std::string& val, std::vector<SavedCharacterPiece>& out) {
        out.clear();
        if (val.empty()) return;
        std::istringstream ss(val);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            const std::string t = trim(tok);
            if (t.empty()) continue;
            std::string parts[5];
            int nParts = 0;
            size_t start = 0;
            while (nParts < 5) {
                const size_t colon = t.find(':', start);
                if (colon == std::string::npos) {
                    parts[nParts++] = trim(t.substr(start));
                    break;
                }
                parts[nParts++] = trim(t.substr(start, colon - start));
                start = colon + 1;
            }
            if (nParts < 2) continue;
            SavedCharacterPiece p{};
            p.item = parseHex32(parts[0], 0u);
            p.cat  = parseHex32(parts[1], 0u);
            if (!p.item) continue;
            if (nParts >= 3) p.keyLo  = parseHex64(parts[2], 0ull);
            if (nParts >= 4) p.keyHi  = parseHex32(parts[3], 0u);
            if (nParts >= 5) p.hasKey = parseBool(parts[4], (p.keyLo != 0 && p.keyHi != 0));
            else             p.hasKey = (p.keyLo != 0 && p.keyHi != 0);
            out.push_back(p);
        }
    }

    static void parseExprs(const std::string& val, std::vector<SavedCharacterExpr>& out) {
        out.clear();
        if (val.empty()) return;
        std::istringstream ss(val);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            const std::string t = trim(tok);
            if (t.empty()) continue;
            const size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            const uint32_t h = parseHex32(t.substr(0, eq), 0u);
            if (!h) continue;
            const std::string vStr = trim(t.substr(eq + 1));
            if (vStr.empty()) continue;
            char* end = nullptr;
            const float v = std::strtof(vStr.c_str(), &end);
            if (end == vStr.c_str() || !std::isfinite(v)) continue;
            out.push_back(SavedCharacterExpr{h, v});
        }
    }
};

}  // namespace ostim
