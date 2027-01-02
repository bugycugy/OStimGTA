// tests/test_part1_phone_align_gamepad.cpp — Standalone unit tests for Part 1 deliverables:
//   1. Furniture classification (sofas -> bench, beds, tables, chairs, clutter) & wall/bbox anchor math
//   2. Gamepad WinMM Sony flag & non-conflicting 3x Align speed boost multiplier
//   3. OStim Contacts (128 contacts, pagination, story NPC names Lucia/Jason, rename, portrait persistence,
//      BC7 Mode-6 encoder, portrait slots INI parser, avatar fallback resolution)
//   4. AnchorOffsetDB cascade lookup ((modelHash, sceneId) -> (type, sceneId) -> (type, "*")), reset & INI round-trip
//   5. OStimConfig Part 1 INI keys (gamepadWinmmSony, keyMarkTarget, lockGameControlsInScene)
//   6. i18n 13-language coverage for all Part 1 Str entries
//
// Compile on Linux:
//   g++ -std=c++20 -DOSTIM_PENGVIN -DOSTIM_GAMEPAD_TEST_ONLY -DOSTIM_FURNITURE_TEST_ONLY
//       -DOSTIM_PHONE_ICON_TEST_ONLY -DOSTIM_COMPANION_NO_NATIVES
//       -Ipengvin/compat -Ipengvin/include -Isdk -Isrc
//       tests/test_part1_phone_align_gamepad.cpp -o /tmp/test_part1 && /tmp/test_part1

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef OSTIM_GAMEPAD_TEST_ONLY
#define OSTIM_GAMEPAD_TEST_ONLY
#endif
#ifndef OSTIM_FURNITURE_TEST_ONLY
#define OSTIM_FURNITURE_TEST_ONLY
#endif
#ifndef OSTIM_PHONE_ICON_TEST_ONLY
#define OSTIM_PHONE_ICON_TEST_ONLY
#endif
#ifndef OSTIM_COMPANION_NO_NATIVES
#define OSTIM_COMPANION_NO_NATIVES
#endif

#ifdef OSTIM_PENGVIN
#include <windows.h>
#include "main.h"
extern "C" const char* pv_get_so_dir()   { return "/tmp"; }
extern "C" const char* pv_get_data_dir() { return "/tmp"; }
#endif

#include "../src/config.h"
#include "../src/contacts_store.h"
#include "../src/gamepad_input.h"
#include "../src/i18n.h"
#include "../src/ostim_alignment.h"
#include "../src/ostim_furniture.h"
#include "../src/phone_app.h"
#include "../src/phone_icon_hook.h"

namespace {

using namespace ostim;

int g_pass = 0;
int g_fail = 0;

#define CHECK(expr)                                                                  \
    do {                                                                             \
        if (expr) {                                                                  \
            ++g_pass;                                                                \
        } else {                                                                     \
            ++g_fail;                                                                \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);   \
        }                                                                            \
    } while (0)

std::string tempPath(const char* name) {
    namespace fs = std::filesystem;
    return (fs::temp_directory_path() / (std::string("ostim_part1_") + name)).string();
}

// ============================================================================
//  1. Furniture Classification (Item 2) & Wall/BBox Anchor Math (Item 6)
// ============================================================================
void testFurnitureClassificationAndAnchorMath() {
    // Classic double bed (wide, long, low mattress) -> "bed"
    CHECK(std::strcmp(classifyFurnitureDimensions(2.15f, 1.80f, 0.58f), "bed") == 0);
    // Low single bed (wide enough >= 1.18m, low <= 0.72m) -> "bed"
    CHECK(std::strcmp(classifyFurnitureDimensions(2.05f, 1.25f, 0.55f), "bed") == 0);
    // Tall headboard bed with wider mattress footprint -> "bed"
    CHECK(std::strcmp(classifyFurnitureDimensions(2.20f, 1.75f, 1.12f), "bed") == 0);

    // Regular couch / sofa -> MUST be "bench", NOT "bed"!
    CHECK(std::strcmp(classifyFurnitureDimensions(2.10f, 0.92f, 0.85f), "bench") == 0);
    // Deep plush sofa (1.10m deep, 0.92m tall backrest) -> MUST be "bench", NOT "bed"!
    CHECK(std::strcmp(classifyFurnitureDimensions(2.25f, 1.10f, 0.92f), "bench") == 0);
    // Wide modern lounge sofa (1.30m deep, 0.88m tall backrest) -> MUST be "bench", NOT "bed"!
    CHECK(std::strcmp(classifyFurnitureDimensions(2.40f, 1.30f, 0.88f), "bench") == 0);
    // Loveseat / 2-seat bench -> "bench"
    CHECK(std::strcmp(classifyFurnitureDimensions(1.55f, 0.82f, 0.82f), "bench") == 0);

    // Dining table / counter (taller than 0.65m, narrow enough / not a tall sofa) -> "table"
    CHECK(std::strcmp(classifyFurnitureDimensions(1.30f, 0.78f, 0.76f), "table") == 0);
    // Armchair / single chair -> "chair"
    CHECK(std::strcmp(classifyFurnitureDimensions(0.75f, 0.70f, 0.88f), "chair") == 0);
    // Small clutter / huge building rejected (returns "")
    CHECK(classifyFurnitureDimensions(0.25f, 0.25f, 0.20f)[0] == '\0');
    CHECK(classifyFurnitureDimensions(6.50f, 4.00f, 3.00f)[0] == '\0');

    // Rotated bbox center offset math (heading = 0 -> identity; heading = +pi/2 -> 90 deg CCW)
    float dx = 0.0f, dy = 0.0f;
    computeRotatedBboxCenterOffset(1.0f, 0.0f, 0.0f, dx, dy);
    CHECK(std::fabs(dx - 1.0f) < 1e-4f && std::fabs(dy) < 1e-4f);

    constexpr float kHalfPi = 1.57079632679f;
    computeRotatedBboxCenterOffset(1.0f, 0.0f, kHalfPi, dx, dy);
    CHECK(std::fabs(dx) < 1e-4f && std::fabs(dy - 1.0f) < 1e-4f);

    // Wall anchor from hit: normal = (0, 1) -> outward standoff +0.42m along +Y, heading = atan2(-0, 1) = 0
    float ax = 0.0f, ay = 0.0f, aHdg = 0.0f;
    computeWallAnchorFromHit(10.0f, 20.0f, 0.0f, 1.0f, 0.42f, ax, ay, aHdg);
    CHECK(std::fabs(ax - 10.0f) < 1e-4f);
    CHECK(std::fabs(ay - 20.42f) < 1e-4f);
    CHECK(std::fabs(aHdg) < 1e-4f);

    // Wall normal = (1, 0) (facing +X) -> heading should face +X (-pi/2 in GTA convention where 0=+Y, -sin/+cos)
    computeWallAnchorFromHit(5.0f, 5.0f, 1.0f, 0.0f, 0.42f, ax, ay, aHdg);
    CHECK(std::fabs(ax - 5.42f) < 1e-4f);
    CHECK(std::fabs(ay - 5.0f) < 1e-4f);
    CHECK(std::fabs(-std::sin(aHdg) - 1.0f) < 1e-4f);
    CHECK(std::fabs(std::cos(aHdg)) < 1e-4f);
}

// ============================================================================
//  2. Gamepad WinMM Sony Flag (Item 1) & 3x Align Speed Boost (Item 5)
// ============================================================================
void testGamepadWinmmFlagAndAlignBoost() {
    using namespace ostim::gamepad;

    GamepadController ctrl;
    CHECK(ctrl.isWinmmSonyEnabled() == true);
    CHECK(ctrl.isWinmmBroken() == false);
    ctrl.setWinmmSonyEnabled(false);
    CHECK(ctrl.isWinmmSonyEnabled() == false);
    ctrl.setWinmmSonyEnabled(true);
    CHECK(ctrl.isWinmmSonyEnabled() == true);

    // Align speed multiplier: default 1.0x, Fine LB = 0.30x, Boost X or L3 = 3.0x
    CHECK(std::fabs(computeAlignSpeedMultiplier(0u, true) - 1.0f) < 1e-4f);
    CHECK(std::fabs(computeAlignSpeedMultiplier(kBtnLeftShoulder, true) - kAlignFineMultiplier) < 1e-4f);
    // In Hold Quick-Align mode (allowFineLb = false), holding LB alone must NOT slow down to 0.3x!
    CHECK(std::fabs(computeAlignSpeedMultiplier(kBtnLeftShoulder, false) - 1.0f) < 1e-4f);
    CHECK(std::fabs(computeAlignSpeedMultiplier(kBtnX, true) - kAlignBoostMultiplier) < 1e-4f);
    CHECK(std::fabs(computeAlignSpeedMultiplier(kBtnLeftThumb, true) - kAlignBoostMultiplier) < 1e-4f);
    // Boost overrides fine when both LB and X/L3 are held (e.g. Hold QA + boost)
    CHECK(std::fabs(computeAlignSpeedMultiplier(kBtnLeftShoulder | kBtnX, false) - kAlignBoostMultiplier) < 1e-4f);
    CHECK(std::fabs(computeAlignSpeedMultiplier(kBtnLeftShoulder | kBtnLeftThumb, true) - kAlignBoostMultiplier) < 1e-4f);
}

// ============================================================================
//  3. OStim Contacts 128 Limit, Pagination, Story Names, Rename & Portraits (Item 4)
// ============================================================================
void testContactsPhoneUpgrades() {
    using namespace ostim::phone_const;
    using namespace ostim::phone_icon;

    // Capacity & pagination constants
    CHECK(kMaxPhoneContacts == 128u);
    CHECK(kPhonePageSize == 32u);
    size_t slotIdx = 999u;
    CHECK(isContactRowId(makeContactRowId(0), slotIdx) && slotIdx == 0u);
    CHECK(isContactRowId(makeContactRowId(127), slotIdx) && slotIdx == 127u);
    CHECK(isContactRowId(makeContactRowId(99), slotIdx) && slotIdx == 99u);
    CHECK(!isContactRowId(makeContactRowId(128), slotIdx));

    // Story NPC real names (Lucia Caminos & Jason Duval)
    CHECK(std::strcmp(ContactsStore::knownStoryNpcName(story_models::kLuciaCaminos), "Lucia Caminos") == 0);
    CHECK(std::strcmp(ContactsStore::knownStoryNpcName(story_models::kJasonDuval), "Jason Duval") == 0);
    CHECK(ContactsStore::knownStoryNpcName(0x1234567890ABCDEFULL) == nullptr);

    const std::string cPath = tempPath("contacts_128.ini");
    std::filesystem::remove(cPath);
    std::filesystem::remove(cPath + ".tmp");

    ContactsStore store;
    store.load(cPath);

    // Upsert Lucia & Jason with empty names -> must auto-assign their real story names!
    SavedCharacter lucia{};
    lucia.modelKey = story_models::kLuciaCaminos;
    lucia.isFemale = true;
    lucia.lookId   = 0x1001u;
    auto rLucia = store.upsertFromCapture(lucia, 0, 100ULL);
    CHECK(store.findById(rLucia.id) != nullptr);
    CHECK(store.findById(rLucia.id)->character.name == "Lucia Caminos");

    SavedCharacter jason{};
    jason.modelKey = story_models::kJasonDuval;
    jason.isFemale = false;
    jason.lookId   = 0x2002u;
    auto rJason = store.upsertFromCapture(jason, 0, 101ULL);
    CHECK(store.findById(rJason.id) != nullptr);
    CHECK(store.findById(rJason.id)->character.name == "Jason Duval");

    // Custom VicePeds / user-supplied name preserved when non-empty
    SavedCharacter vpNpc{};
    vpNpc.name     = "Elena Vance";
    vpNpc.modelKey = 0x5566778899AABBCCULL;
    vpNpc.isFemale = true;
    vpNpc.lookId   = 0x3003u;
    auto rVp = store.upsertFromCapture(vpNpc, 0, 102ULL);
    CHECK(store.findById(rVp.id)->character.name == "Elena Vance");

    // Portrait key & file persistence round-trip
    CHECK(store.setPortraitById(rLucia.id, 0x0A0B0C0D11223344ULL, "contact_1.bc7"));
    CHECK(store.renameById(rJason.id, "Jason Custom"));

    ContactsStore reloaded;
    CHECK(reloaded.load(cPath));
    CHECK(reloaded.findById(rLucia.id)->portraitTexKey == 0x0A0B0C0D11223344ULL);
    CHECK(reloaded.findById(rLucia.id)->portraitFile == "contact_1.bc7");
    CHECK(reloaded.findById(rJason.id)->character.name == "Jason Custom");
    std::filesystem::remove(cPath);
    std::filesystem::remove(cPath + ".tmp");

    // State machine: 128 contacts + pagination + RenameContact command
    PhoneAppStateMachine sm;
    std::vector<PhoneContactItem> many;
    many.reserve(100);
    for (uint32_t i = 0; i < 100; ++i) {
        PhoneContactItem item{};
        item.id       = i + 1u;
        item.name     = "Contact " + std::to_string(i + 1u);
        item.isFemale = (i % 2u == 0u);
        many.push_back(item);
    }
    sm.syncContacts(many, 0u);
    CHECK(sm.contacts().size() == 100u);
    CHECK(sm.pageCount() == 4u);  // ceil(100 / 32) = 4
    CHECK(sm.currentPage() == 0u);
    sm.nextPage();
    CHECK(sm.currentPage() == 1u);
    sm.setCurrentPage(99u);
    CHECK(sm.currentPage() == 3u);  // clamped to last page
    sm.prevPage();
    CHECK(sm.currentPage() == 2u);

    // Open ContactsList -> select slot 95 -> trigger RenameContact action
    sm.onCellphoneEvent(kEvtItemFocused, 0, kOStimAppId, 1000);
    sm.onCellphoneEvent(kEvtItemSelected, 0, kActLaunchFocused, 1200);
    CHECK(sm.screen() == PhoneAppScreen::ContactsList);

    sm.onCellphoneEvent(kEvtItemFocused, 0, makeContactRowId(95), 1400);
    auto dOpen = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 1600);
    CHECK(dOpen.consume && dOpen.cmd.type == PhoneAppCommandType::OpenHostDetail);
    CHECK(sm.selectedContactId() == 96u);

    sm.onCellphoneEvent(kEvtItemFocused, 0, kActionRenameId, 1800);
    auto dRen = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 2000);
    CHECK(dRen.consume);
    CHECK(dRen.cmd.type == PhoneAppCommandType::RenameContact);
    CHECK(dRen.cmd.contactId == 96u);

    // Portrait BC7 Mode-6 encoder: 128x128 RGBA -> 16384B BC7 with Mode-6 header bit (0x40 in byte 0)
    std::vector<uint8_t> rgba(128u * 128u * 4u, 0u);
    for (size_t i = 0; i < 128u * 128u; ++i) {
        rgba[i * 4 + 0] = static_cast<uint8_t>((i * 3u) & 0xFFu);
        rgba[i * 4 + 1] = static_cast<uint8_t>((i * 7u) & 0xFFu);
        rgba[i * 4 + 2] = static_cast<uint8_t>((i * 11u) & 0xFFu);
        rgba[i * 4 + 3] = 255u;
    }
    uint8_t bc7[kIconUncompSize] = {};
    encodeRgba128ToBc7Mode6(rgba.data(), bc7);
    bool allMode6 = true;
    for (size_t blk = 0; blk < kIconUncompSize; blk += 16u) {
        if ((bc7[blk] & 0x7Fu) != 0x40u) {
            allMode6 = false;
            break;
        }
    }
    CHECK(allMode6);

    // Save/load BC7 portrait file helper
    const std::string bc7Path = tempPath("portrait_1.bc7");
    {
        std::ofstream f(bc7Path, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(bc7), kIconUncompSize);
    }
    uint8_t loadedBc7[kIconUncompSize] = {};
    CHECK(loadPortraitBc7File(bc7Path, loadedBc7));
    CHECK(std::memcmp(bc7, loadedBc7, kIconUncompSize) == 0);
    std::filesystem::remove(bc7Path);

    // Portrait slots INI parser (supports 0x hex, plain hex, comments, deduplication)
    const std::string slotsIni = tempPath("portrait_slots.ini");
    {
        std::ofstream f(slotsIni, std::ios::trunc);
        f << "# Portrait slots\n"
             "0x1111222233334444 ; slot 0\n"
             "slot1 = 5555666677778888\n"
             "0x1111222233334444\n"  // duplicate ignored
             "0x0\n";                 // zero ignored
    }
    const auto parsedSlots = parsePortraitSlotKeysIni(slotsIni);
    CHECK(parsedSlots.size() == 2u);
    CHECK(parsedSlots[0] == 0x1111222233334444ULL);
    CHECK(parsedSlots[1] == 0x5555666677778888ULL);
    std::filesystem::remove(slotsIni);

    // Avatar texture resolution priority: explicit custom key -> bound dynamic portrait -> gender stock fallback
    constexpr uint64_t kFemStock  = 0xF001ULL;
    constexpr uint64_t kMaleStock = 0xB002ULL;
    CHECK(resolveContactAvatarTex(0xAAAAULL, 0xBBBBULL, true, kFemStock, kMaleStock) == 0xAAAAULL);
    CHECK(resolveContactAvatarTex(0ULL, 0xBBBBULL, true, kFemStock, kMaleStock) == 0xBBBBULL);
    CHECK(resolveContactAvatarTex(0ULL, 0ULL, true, kFemStock, kMaleStock) == kFemStock);
    CHECK(resolveContactAvatarTex(0ULL, 0ULL, false, kFemStock, kMaleStock) == kMaleStock);
}

// ============================================================================
//  4. AnchorOffsetDB Cascade Lookup & Atomic INI Persistence (Item 6)
// ============================================================================
void testAnchorOffsetDB() {
    const std::string dbPath = tempPath("align_offsets.ini");
    std::filesystem::remove(dbPath);
    std::filesystem::remove(dbPath + ".tmp");

    AnchorOffsetDB db;
    // Populate all 3 cascade tiers
    db.setByType("bed", "*", {0.0f, 0.10f, 0.05f, 0.0f});
    db.setByType("bed", "scene_a", {0.05f, 0.20f, 0.12f, 15.0f});
    db.setByHash(0xAABBCCDD11223344ULL, "scene_a", {0.15f, -0.08f, 0.22f, -30.0f});

    AnchorOffset out{};
    int tier = 0;

    // Tier 1 hit: exact (modelHash, sceneId)
    CHECK(db.find(0xAABBCCDD11223344ULL, "bed", "scene_a", out, &tier));
    CHECK(tier == 1);
    CHECK(std::fabs(out.dx - 0.15f) < 1e-4f && std::fabs(out.dRotDeg + 30.0f) < 1e-3f);

    // Tier 2 hit: different model hash, same (furnitureType, sceneId)
    CHECK(db.find(0x9999999999999999ULL, "bed", "scene_a", out, &tier));
    CHECK(tier == 2);
    CHECK(std::fabs(out.dy - 0.20f) < 1e-4f && std::fabs(out.dRotDeg - 15.0f) < 1e-3f);

    // Tier 3 hit: fallback (furnitureType, "*")
    CHECK(db.find(0x9999999999999999ULL, "bed", "scene_unknown", out, &tier));
    CHECK(tier == 3);
    CHECK(std::fabs(out.dy - 0.10f) < 1e-4f && std::fabs(out.dz - 0.05f) < 1e-4f);

    // Miss on unknown furniture type
    CHECK(!db.find(0x9999999999999999ULL, "chair", "scene_unknown", out, &tier));
    CHECK(tier == 0);

    // Save & reload atomic INI round-trip
    CHECK(db.save(dbPath));
    CHECK(std::filesystem::exists(dbPath));
    CHECK(!std::filesystem::exists(dbPath + ".tmp"));

    AnchorOffsetDB reloaded;
    CHECK(reloaded.load(dbPath));
    CHECK(reloaded.count() == 3u);
    CHECK(reloaded.find(0xAABBCCDD11223344ULL, "bed", "scene_a", out, &tier) && tier == 1);
    CHECK(std::fabs(out.dz - 0.22f) < 1e-4f);

    // Reset removes both exact hash & type-specific scene entry while preserving wildcard "*"
    CHECK(reloaded.resetForAnchor(0xAABBCCDD11223344ULL, "bed", "scene_a"));
    CHECK(reloaded.find(0xAABBCCDD11223344ULL, "bed", "scene_a", out, &tier) && tier == 3);

    std::filesystem::remove(dbPath);
    std::filesystem::remove(dbPath + ".tmp");
}

// ============================================================================
//  5. OStimConfig Part 1 Keys (Items 1, 7, 8)
// ============================================================================
void testPart1ConfigKeys() {
    const std::string dir = tempPath("cfg_part1_dir");
    std::filesystem::create_directories(dir);
    const std::string ini = dir + "/OStimGTA.ini";
    std::filesystem::remove(ini);

    OStimConfig cfg{};
    CHECK(cfg.gamepadWinmmSony == true);
    CHECK(cfg.keyMarkTarget == VK_OEM_4);
    CHECK(cfg.lockGameControlsInScene == true);

    cfg.gamepadWinmmSony        = false;
    cfg.keyMarkTarget           = VK_F10;
    cfg.lockGameControlsInScene = false;
    CHECK(cfg.saveToIni(ini));

    OStimConfig loaded{};
    CHECK(loaded.loadFromIni(dir));
    CHECK(loaded.gamepadWinmmSony == false);
    CHECK(loaded.keyMarkTarget == VK_F10);
    CHECK(loaded.lockGameControlsInScene == false);

    // Reset gameplay defaults restores lockGameControlsInScene = true
    loaded.resetGameplayDefaults();
    CHECK(loaded.lockGameControlsInScene == true);

    std::filesystem::remove(ini);
    std::filesystem::remove(dir);
}

// ============================================================================
//  6. i18n 13-Language Coverage for Part 1 Strings
// ============================================================================
void testPart1Localization() {
    CHECK(i18n::kLangCount == 13u);
    static constexpr i18n::Str kPart1Strs[] = {
        i18n::Str::PhoneRename,
        i18n::Str::MsgContactRenamedFmt,
        i18n::Str::StartDismissCompanion,
        i18n::Str::ContactRenameTitle,
        i18n::Str::ContactRenameFooter,
        i18n::Str::AlignSaveOffset,
        i18n::Str::AlignResetOffset,
        i18n::Str::MsgAnchorOffsetSaved,
        i18n::Str::MsgAnchorOffsetReset,
        i18n::Str::KbMarkTarget,
        i18n::Str::MsgTargetMarkedFmt,
        i18n::Str::MsgTargetCleared,
        i18n::Str::MsgTargetNoneFound,
        i18n::Str::SetLockGameControls,
    };
    for (i18n::Str s : kPart1Strs) {
        for (size_t l = 0; l < i18n::kLangCount; ++l) {
            const char* text = i18n::kTable[static_cast<size_t>(s)][l];
            CHECK(text != nullptr && text[0] != '\0');
        }
    }
}

}  // namespace

int main() {
    testFurnitureClassificationAndAnchorMath();
    testGamepadWinmmFlagAndAlignBoost();
    testContactsPhoneUpgrades();
    testAnchorOffsetDB();
    testPart1ConfigKeys();
    testPart1Localization();

    std::printf("test_part1_phone_align_gamepad: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
