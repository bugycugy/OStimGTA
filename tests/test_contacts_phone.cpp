// tests/test_contacts_phone.cpp — Standalone unit tests for:
//   1. ContactsStore (1:1 SavedCharacter round-trip, deduplication, delete, rename, atomic persistence, name pool)
//   2. OStimConfig INI persistence (showInstantInvitePrompt, instantInvitePromptAction,
//      legacy INI compatibility incl. retired showNpcFocusPrompt, resetGameplayDefaults)
//   3. NativeInvitePromptLogic & preset table (lifecycle, hide/show, live rebind rebuild, release-arm, debounce, language refresh)
//   4. PhoneAppStateMachine (navigation, Back-before-Select, focus-latch discipline, Summon/Dismiss/Delete,
//      two-step Delete bounce/confirm/timeout, empty list, pocket reset)
//   5. CompanionInfo pure state snapshot
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#define OSTIM_GAMEPAD_TEST_ONLY
#define OSTIM_COMPANION_NO_NATIVES
#define OSTIM_PHONE_ICON_TEST_ONLY
#include "../src/companion_ai.h"
#include "../src/config.h"
#include "../src/contacts_store.h"
#include "../src/phone_app.h"
#include "../src/phone_icon_hook.h"

namespace {

using namespace ostim;

int g_pass = 0;
int g_fail = 0;

#define CHECK(expr)                                                               \
    do {                                                                          \
        if (expr) {                                                               \
            ++g_pass;                                                             \
        } else {                                                                  \
            ++g_fail;                                                             \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);\
        }                                                                         \
    } while (0)

std::string tempTestFile(const char* suffix) {
    char tmpDir[MAX_PATH] = {};
    const DWORD n = GetTempPathA(MAX_PATH, tmpDir);
    std::string base = (n > 0 && n < MAX_PATH - 64) ? std::string(tmpDir) : std::string(".\\");
    return base + "ostim_unit_" + suffix;
}

SavedCharacter makeSampleChar(uint64_t modelKey, bool isFemale, uint32_t lookId,
                              uint32_t pieceItemA, uint32_t pieceItemB) {
    SavedCharacter sc{};
    sc.modelKey             = modelKey;
    sc.isFemale             = isFemale;
    sc.lookIdx              = 3;
    sc.lookId               = lookId;
    sc.filedHash            = lookId ^ 0x11223344u;
    sc.keyGender            = isFemale ? 1u : 0u;
    sc.femaleApp.nipples    = true;
    sc.femaleApp.areolaStyle = 2;
    sc.femaleApp.genitals   = true;
    sc.femaleApp.pubicStyle = 1;
    sc.maleApp.genitals     = true;
    sc.maleApp.pubicStyle   = 2;
    sc.voiceVolumeOverride  = 0.85f;
    sc.pieces.push_back({pieceItemA, 0x10101010u, 0xAABBCCDDEEFF0011ULL, 0x12345678u, true});
    sc.pieces.push_back({pieceItemB, 0x20202020u, 0x9988776655443322ULL, 0x87654321u, true});
    sc.exprs.push_back({0x13579BDFu, 0.42f});
    sc.exprs.push_back({0x2468ACE0u, -0.15f});
    return sc;
}

// ============================================================================
//  1. ContactsStore Tests (Round-Trip, Dedup, Rename, Delete, Atomic Save)
// ============================================================================
void testContactsStore() {
    const std::string path = tempTestFile("contacts.ini");
    DeleteFileA(path.c_str());
    DeleteFileA((path + ".tmp").c_str());

    ContactsStore store;
    store.load(path);  // non-existent path should leave store empty & remember filePath
    CHECK(store.empty());
    CHECK(store.filePath() == path);

    // Add first female contact (auto-assigned readable name from pool)
    SavedCharacter c1 = makeSampleChar(0x00000000A1B2C3D4ULL, true, 0x55AA1122u, 0x11111111u, 0x22222222u);
    auto r1 = store.upsertFromCapture(c1, 0, 1700000001ULL);
    CHECK(r1.index == 0);
    CHECK(r1.id == 1u);
    CHECK(!r1.updated);
    CHECK(store.count() == 1);
    const ContactEntry* e1 = store.findById(r1.id);
    CHECK(e1 != nullptr);
    CHECK(!e1->character.name.empty());
    const std::string autoName1 = e1->character.name;

    // Re-inviting identical NPC (even with swapped piece order!) must DEDUPLICATE, not duplicate!
    SavedCharacter c1Re = c1;
    std::swap(c1Re.pieces[0], c1Re.pieces[1]);
    c1Re.name.clear();
    auto r1Dup = store.upsertFromCapture(c1Re, 0, 1700000050ULL);
    CHECK(r1Dup.updated);
    CHECK(r1Dup.id == r1.id);
    CHECK(store.count() == 1);
    CHECK(store.findById(r1.id)->character.name == autoName1);  // preserves existing name!

    // Add second male contact
    SavedCharacter c2 = makeSampleChar(0x00000000DEADBEEFULL, false, 0x778899AAu, 0x33333333u, 0x44444444u);
    auto r2 = store.upsertFromCapture(c2, 0, 1700000100ULL);
    CHECK(r2.index == 1);
    CHECK(r2.id == 2u);
    CHECK(!r2.updated);
    CHECK(store.count() == 2);
    CHECK(store.findById(r2.id)->character.name != autoName1);

    // Rename & mark summoned
    CHECK(store.renameById(r2.id, "Marco Custom"));
    CHECK(store.markSummoned(r2.id, 1700000200ULL));

    // Verify atomic replacement left no stray .tmp file
    CHECK(GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesA((path + ".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);

    // Reload from disk into a fresh ContactsStore and verify full 1:1 round-trip
    ContactsStore reloaded;
    CHECK(reloaded.load(path));
    CHECK(reloaded.count() == 2);
    const ContactEntry* re1 = reloaded.findById(r1.id);
    const ContactEntry* re2 = reloaded.findById(r2.id);
    CHECK(re1 != nullptr && re2 != nullptr);
    CHECK(re1->character.name == autoName1);
    CHECK(re1->character.isFemale == true);
    CHECK(re1->character.modelKey == 0x00000000A1B2C3D4ULL);
    CHECK(re1->character.lookIdx == 3);
    CHECK(re1->character.lookId == 0x55AA1122u);
    CHECK(re1->character.pieces.size() == 2);
    CHECK(re1->character.exprs.size() == 2);
    CHECK(re1->character.femaleApp.areolaStyle == 2);
    CHECK(re1->character.femaleApp.pubicStyle == 1);
    CHECK(re2->character.name == "Marco Custom");
    CHECK(re2->character.isFemale == false);
    CHECK(re2->lastSummonedSec == 1700000200ULL);

    // Delete contact 1 and confirm persistence
    CHECK(reloaded.removeById(r1.id));
    CHECK(reloaded.count() == 1);
    CHECK(reloaded.findById(r1.id) == nullptr);

    ContactsStore reloadedAfterDel;
    CHECK(reloadedAfterDel.load(path));
    CHECK(reloadedAfterDel.count() == 1);
    CHECK(reloadedAfterDel.findById(r2.id) != nullptr);

    DeleteFileA(path.c_str());
    DeleteFileA((path + ".tmp").c_str());
}

// ============================================================================
//  2. OStimConfig INI Persistence Tests (Prompt Hide Toggle + Native Action)
// ============================================================================
void testConfigPersistence() {
    const std::string dir = tempTestFile("cfgdir");
    CreateDirectoryA(dir.c_str(), nullptr);
    const std::string ini = dir + "\\OStimGTA.ini";
    DeleteFileA(ini.c_str());

    // Defaults check
    OStimConfig cfg{};
    CHECK(cfg.showKeyHints == 1);
    CHECK(cfg.showInstantInvitePrompt == true);
    CHECK(cfg.instantInvitePromptAction == 0);
    CHECK(std::strcmp(native_prompt::presetIniToken(cfg.instantInvitePromptAction), "DPAD_RIGHT") == 0);

    // Mutate settings, save, reload (incl. 3-state showKeyHints = full)
    cfg.showKeyHints              = 2;  // Full
    cfg.showInstantInvitePrompt   = false;
    cfg.instantInvitePromptAction = 2;  // RB / Q
    CHECK(cfg.saveToIni(ini));

    OStimConfig loaded{};
    CHECK(loaded.loadFromIni(dir));
    CHECK(loaded.showKeyHints == 2);
    CHECK(loaded.showInstantInvitePrompt == false);
    CHECK(loaded.instantInvitePromptAction == 2);

    // Legacy INI compatibility for showKeyHints ("true" -> Compact 1, "false" -> Off 0)
    {
        std::ofstream lf(ini, std::ios::trunc);
        lf << "[HUD]\nshowKeyHints=false\n";
    }
    OStimConfig legacyOff{};
    CHECK(legacyOff.loadFromIni(dir));
    CHECK(legacyOff.showKeyHints == 0);
    {
        std::ofstream lf(ini, std::ios::trunc);
        lf << "[HUD]\nshowKeyHints=true\n";
    }
    OStimConfig legacyTrue{};
    CHECK(legacyTrue.loadFromIni(dir));
    CHECK(legacyTrue.showKeyHints == 1);

    // Token parser edge cases (case-insensitive, aliases, numeric index, invalid fallback)
    CHECK(native_prompt::presetCount() == 5);
    CHECK(native_prompt::parsePresetIniToken("dpad_right", 4) == 0);
    CHECK(native_prompt::parsePresetIniToken("INPUT_SHOP_SELL", 4) == 0);
    CHECK(native_prompt::parsePresetIniToken("INPUT_CONTEXT", 4) == 0);  // legacy alias
    CHECK(native_prompt::parsePresetIniToken("Y ; inline comment", 0) == 1);
    CHECK(native_prompt::parsePresetIniToken("INPUT_INTERACT_RB", 0) == 2);
    CHECK(native_prompt::parsePresetIniToken("INPUT_SPECIAL_ABILITY_ACTION", 0) == 2);  // legacy alias
    CHECK(native_prompt::parsePresetIniToken("dpad_left", 0) == 3);
    CHECK(native_prompt::parsePresetIniToken("4", 0) == 4);
    CHECK(native_prompt::parsePresetIniToken("RS", 0) == 0);  // removed RS preset falls back cleanly to DPAD_RIGHT
    CHECK(native_prompt::parsePresetIniToken("INVALID_GARBAGE", 3) == 3);

    // Legacy INI compatibility: retired showNpcFocusPrompt / keyInstantInvite / gamepadBindInstantInvite ignored cleanly
    {
        std::ofstream lf(ini, std::ios::trunc);
        lf << "[Keys]\nkeyInstantInvite=Y\n"
              "[HUD]\nshowNpcFocusPrompt=false\nshowInstantInvitePrompt=true\ninstantInvitePromptAction=Y\n"
              "[Gamepad]\ngamepadBindInstantInvite=Y\n";
    }
    OStimConfig legacyLoaded{};
    CHECK(legacyLoaded.loadFromIni(dir));
    CHECK(legacyLoaded.showInstantInvitePrompt == true);
    CHECK(legacyLoaded.instantInvitePromptAction == 1);

    // resetGameplayDefaults() restores HUD & native prompt button defaults
    legacyLoaded.showInstantInvitePrompt   = false;
    legacyLoaded.instantInvitePromptAction = 4;
    legacyLoaded.resetGameplayDefaults();
    CHECK(legacyLoaded.showInstantInvitePrompt == true);
    CHECK(legacyLoaded.instantInvitePromptAction == 0);

    DeleteFileA(ini.c_str());
    RemoveDirectoryA(dir.c_str());
}

// ============================================================================
//  3. NativeInvitePromptLogic & Preset Table Tests
// ============================================================================
void testNativePromptLogic() {
    using namespace ostim::native_prompt;

    // Preset table sanity: all hashes unique, non-zero, non-empty labels/tokens, zero Greet/Antagonize/Rob collision
    constexpr uint32_t kGreetHash      = 0xF63A17F9u;  // INPUT_INTERACT_LOCKON_POS
    constexpr uint32_t kAntagonizeHash = 0x26A18F47u;  // INPUT_INTERACT_LOCKON_NEG
    constexpr uint32_t kRobHash        = 0x9FA5AD07u;  // INPUT_INTERACT_LOCKON_ROB
    for (int i = 0; i < presetCount(); ++i) {
        const auto& p = presetByIndex(i);
        CHECK(p.controlHash != 0u);
        CHECK(p.controlHash != kGreetHash);
        CHECK(p.controlHash != kAntagonizeHash);
        CHECK(p.controlHash != kRobHash);
        CHECK(p.iniToken && p.iniToken[0] != '\0');
        CHECK(p.displayLabel && p.displayLabel[0] != '\0');
        CHECK(p.inputName && p.inputName[0] != '\0');
        for (int j = i + 1; j < presetCount(); ++j) {
            CHECK(p.controlHash != presetByIndex(j).controlHash);
        }
    }

    NativeInvitePromptLogic logic;
    CHECK(logic.registeredAction() == -1);

    // Hidden when no eligible target -> no rebuild needed
    auto d = logic.evaluate(true, 0, false, false, false, 1000);
    CHECK(!d.needRebuild && !d.wantVisible && !d.wantEnabled && !d.triggerInvite);

    // Hidden when showInstantInvitePrompt == false even with eligible target
    d = logic.evaluate(false, 0, true, false, true, 1050);
    CHECK(!d.needRebuild && !d.wantVisible && !d.wantEnabled && !d.triggerInvite);

    // First eligible focus with feature enabled -> requests registration with preset 0
    d = logic.evaluate(true, 0, true, false, false, 1100);
    CHECK(d.needRebuild && d.wantVisible && d.wantEnabled && !d.triggerInvite);
    logic.setRegisteredAction(0);
    CHECK(logic.registeredAction() == 0);

    // First visible frame while button ALREADY held -> release-arm blocks immediate stray trigger!
    d = logic.evaluate(true, 0, true, /*isPressed=*/true, /*isJustPressed=*/true, 1150);
    CHECK(!d.needRebuild && d.wantVisible && d.wantEnabled && !d.triggerInvite);
    CHECK(!logic.isReleaseArmed());

    // Button released -> arms cleanly
    d = logic.evaluate(true, 0, true, /*isPressed=*/false, /*isJustPressed=*/false, 1200);
    CHECK(d.wantVisible && d.wantEnabled && !d.triggerInvite);
    CHECK(logic.isReleaseArmed());

    // Fresh press while armed -> triggers Instant Invite & disarms until released!
    d = logic.evaluate(true, 0, true, /*isPressed=*/true, /*isJustPressed=*/true, 1250);
    CHECK(d.triggerInvite);
    CHECK(!logic.isReleaseArmed());

    // Still held -> must NOT double-fire
    d = logic.evaluate(true, 0, true, /*isPressed=*/true, /*isJustPressed=*/true, 1300);
    CHECK(!d.triggerInvite);

    // Released then pressed too soon (< 750ms cooldown) -> suppressed
    logic.evaluate(true, 0, true, false, false, 1400);
    d = logic.evaluate(true, 0, true, true, true, 1500);
    CHECK(!d.triggerInvite);

    // Released then pressed after cooldown -> fires cleanly
    logic.evaluate(true, 0, true, false, false, 2050);
    d = logic.evaluate(true, 0, true, true, true, 2100);
    CHECK(d.triggerInvite);

    // Live Settings change of instantInvitePromptAction (0 -> 2) -> immediately requests rebuild!
    d = logic.evaluate(true, 2, true, false, false, 2200);
    CHECK(d.needRebuild && d.wantVisible && d.wantEnabled);
    logic.setRegisteredAction(2);
    CHECK(logic.registeredAction() == 2);

    // Language change -> markTextDirty requests live UI_PROMPT_SET_TEXT refresh once
    logic.markTextDirty();
    d = logic.evaluate(true, 2, true, false, false, 2300);
    CHECK(d.needRefreshText && d.wantVisible && d.wantEnabled);
    d = logic.evaluate(true, 2, true, false, false, 2350);
    CHECK(!d.needRefreshText);

    // Disabling showInstantInvitePrompt hides & disables immediately and blocks triggers
    d = logic.evaluate(false, 2, true, true, true, 2400);
    CHECK(!d.wantVisible && !d.wantEnabled && !d.triggerInvite);
}

// ============================================================================
//  3. PhoneAppStateMachine Tests (Nav, Back-before-Select, Summon/Dismiss/Delete)
// ============================================================================
void testPhoneStateMachine() {
    using namespace ostim::phone_const;

    PhoneAppStateMachine sm;
    CHECK(sm.screen() == PhoneAppScreen::Closed);
    CHECK(!sm.isAppOpen());
    CHECK(!sm.bannerOverrideActive());

    // Empty contact list behavior
    sm.syncContacts({}, 0u);
    auto d = sm.onCellphoneEvent(kEvtItemFocused, 0, kOStimAppId, 1000);
    CHECK(d.consume);  // focusing our tile consumes so stock home script doesn't clear banner
    CHECK(sm.screen() == PhoneAppScreen::HomeFocused);
    CHECK(sm.bannerOverrideActive());
    CHECK(sm.consumeUiDirty());

    // Unfocusing our tile (moving focus onto stock WhatUp) cleanly drops banner override
    d = sm.onCellphoneEvent(kEvtItemFocused, 0, 0xDE4C1007u /* stock WhatUp */, 1100);
    CHECK(!d.consume);
    CHECK(sm.screen() == PhoneAppScreen::Closed);
    CHECK(!sm.bannerOverrideActive());

    // Focus our tile again and press Launch -> OpenHostList
    sm.onCellphoneEvent(kEvtItemFocused, 0, kOStimAppId, 1200);
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActLaunchFocused, 1500);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::OpenHostList);
    CHECK(sm.screen() == PhoneAppScreen::ContactsList);
    CHECK(sm.isAppOpen());
    CHECK(!sm.bannerOverrideActive());

    // Empty list: selecting empty info row must NOT crash or enter detail view
    sm.onCellphoneEvent(kEvtItemFocused, 0, kEmptyInfoRowId, 1800);
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 2100);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::None);
    CHECK(sm.screen() == PhoneAppScreen::ContactsList);

    // Populate 2 contacts (contact 10 active, contact 20 saved)
    std::vector<PhoneContactItem> contacts = {
        {10u, "Sofia Morales", true,  6, true},
        {20u, "Mateo Cruz",    false, 4, false},
    };
    sm.syncContacts(contacts, 10u);

    // Quick-dismiss from Suggested row while in ContactsList
    sm.onCellphoneEvent(kEvtItemFocused, 0, kActionDismissId, 2400);
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 2700);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::DismissCompanion);

    // Focus contact slot 1 (Mateo, id=20), verify ITEM_UNFOCUSED does NOT wipe focus latch, then open detail view
    sm.onCellphoneEvent(kEvtItemFocused, 0, makeContactRowId(1), 3000);
    sm.onCellphoneEvent(kEvtItemUnfocused, 0, makeContactRowId(1), 3050);
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 3300);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::OpenHostDetail);
    CHECK(sm.screen() == PhoneAppScreen::ContactDetail);
    CHECK(sm.selectedContactId() == 20u);

    // Focus Summon action bubble and press Accept -> SummonContact(20)
    sm.onCellphoneEvent(kEvtItemFocused, 0, kActionSummonId, 3600);
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 3900);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::SummonContact);
    CHECK(d.cmd.contactId == 20u);

    // Two-step Delete protection:
    //   1st press arms confirmation (no delete yet)
    sm.onCellphoneEvent(kEvtItemFocused, 0, kActionDeleteId, 4200);
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 4500);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::None);
    CHECK(sm.isDeleteArmedFor(20u, 4600));

    //   Fast double-bounce within <250ms MUST NOT confirm delete (anti-bounce!)
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 4600);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::None);
    CHECK(sm.isDeleteArmedFor(20u, 4650));

    //   Deliberate 2nd press after >=250ms and <=4000ms fires DeleteContact(20) & returns to ContactsList!
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 5000);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::DeleteContact);
    CHECK(d.cmd.contactId == 20u);
    CHECK(sm.screen() == PhoneAppScreen::ContactsList);

    // Re-enter detail view for contact 0, verify delete arm expires via tick(), then Back returns to ContactsList
    sm.onCellphoneEvent(kEvtItemFocused, 0, makeContactRowId(0), 5300);
    sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 5600);
    CHECK(sm.screen() == PhoneAppScreen::ContactDetail);
    sm.onCellphoneEvent(kEvtItemFocused, 0, kActionDeleteId, 5900);
    sm.onCellphoneEvent(kEvtItemSelected, 0, kActAccept, 6200);
    CHECK(sm.isDeleteArmedFor(10u, 6300));
    sm.tick(10500);
    CHECK(!sm.isDeleteArmedFor(10u, 10500));

    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActBack, 10800);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::ReturnToHostList);
    CHECK(sm.screen() == PhoneAppScreen::ContactsList);

    // Back from ContactsList exits to Home screen cleanly
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActBack, 11100);
    CHECK(d.consume);
    CHECK(d.cmd.type == PhoneAppCommandType::ExitToHome);
    CHECK(sm.screen() == PhoneAppScreen::Closed);
    CHECK(!sm.isAppOpen());

    // Closing phone while tile is focused on Home clears banner override and lets stock pocket the phone
    sm.onCellphoneEvent(kEvtItemFocused, 0, kOStimAppId, 11400);
    CHECK(sm.bannerOverrideActive());
    d = sm.onCellphoneEvent(kEvtItemSelected, 0, kActClosePhone, 11700);
    CHECK(!d.consume);
    CHECK(sm.screen() == PhoneAppScreen::Closed);
    CHECK(!sm.isAppOpen());
    CHECK(!sm.bannerOverrideActive());
}

void testCompanionInfoSnapshot() {
    CompanionInfo ci{};
    CHECK(!ci.active);
    CHECK(ci.contactId == 0u);
    ci.active      = true;
    ci.contactId   = 7u;
    ci.displayName = "Sofia Morales";
    ci.distMeters  = 2.5f;
    CHECK(ci.active && ci.contactId == 7u && ci.displayName == "Sofia Morales");
}

// ============================================================================
//  6. Tribute Phone Icon BC7/PNG Payload, DStorage Request & RDS5/ETPF Parser
// ============================================================================
void testPhoneIconParserAndAssets() {
    using namespace ostim::phone_icon;

    // Embedded BC7 tiled payload & 128x128 UI PNG header sanity
    CHECK(sizeof(kOStimPhoneIconBc7) == 16384u);
    CHECK(kOStimLogoPngSize > 1000u);
    static constexpr uint8_t kPngSig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    CHECK(std::memcmp(kOStimLogoPng, kPngSig, 8) == 0);
    CHECK(kCustomIconTexKey == 0x02834FADA1522BD0ULL);

    // DirectStorage Xbox request builder: CPU destination vs GPU destination
    uint8_t dummySrc[16] = {};
    uint8_t dummyDst[16] = {};
    void* fakeDstAddr = reinterpret_cast<void*>(static_cast<uintptr_t>(0x123456780000ABCDULL));
    void* fakeGpuRes  = reinterpret_cast<void*>(static_cast<uintptr_t>(0x0000020000010000ULL));

    const DStorageRequestXbox cpuReq = buildMemoryIconDStorageRequest(dummySrc, dummyDst, nullptr, 16384u);
    CHECK(cpuReq.options == 0x400000ULL);
    CHECK(cpuReq.destination == dummyDst);
    CHECK(cpuReq.destOffset == 0ULL);
    CHECK(cpuReq.destSize == 16384u);
    CHECK(cpuReq.source == dummySrc);
    CHECK(cpuReq.sourceOffset == 0ULL);
    CHECK(cpuReq.sourceSize == 16384u);
    CHECK(cpuReq.tag == 0ULL);

    const DStorageRequestXbox gpuReq = buildMemoryIconDStorageRequest(dummySrc, fakeDstAddr, fakeGpuRes, 16384u);
    CHECK(gpuReq.options == 0x600000ULL);
    CHECK(gpuReq.destination == fakeGpuRes);
    CHECK(gpuReq.destOffset == 0xABCDULL);
    CHECK(gpuReq.destSize == 16384u);
    CHECK(gpuReq.source == dummySrc);
    CHECK(gpuReq.sourceOffset == 0ULL);
    CHECK(gpuReq.sourceSize == 16384u);

    // Synthetic RDS5 + ETPF stream matching 0x00F436EE (16B header, chunks at 0x10) and 0x04FFD520 (vPage4k << 30)
    constexpr uint64_t kEtpfPhysOff     = 0x00001000ULL;
    constexpr uint64_t kNextPhysOff     = 0x00002000ULL;
    constexpr uint64_t kTargetVOff      = 0x00ED8000ULL;  // d2 = 0x0ED8 (aligned to 16 KiB)
    constexpr uint32_t kD2              = static_cast<uint32_t>(kTargetVOff >> 12);
    constexpr uint64_t kTtdbUncompSize  = 0x52E74000ULL;

    std::string blob(0x4000u, '\0');
    auto put32 = [&](size_t off, uint32_t v) { std::memcpy(&blob[off], &v, 4); };
    auto put64 = [&](size_t off, uint64_t v) { std::memcpy(&blob[off], &v, 8); };

    // RDS5 header (16 bytes)
    std::memcpy(&blob[0], "RDS5", 4);
    put32(4, 2u);               // nChunks = 2
    put64(8, kTtdbUncompSize);  // uncompSize masked by 0xFFFFFFFFFF

    // Chunk table starts at file offset 0x10 (16):
    // Chunk 0: physOff=kEtpfPhysOff (points to ETPF), vPage4k=kD2
    const uint64_t q0 = ((kEtpfPhysOff >> 8) & 0xFFFFFFULL) |
                        (0x20ULL << 24) |
                        (static_cast<uint64_t>(kD2) << 30);
    // Chunk 1: physOff=kNextPhysOff, vPage4k=kD2+4 (+16 KiB)
    const uint64_t q1 = ((kNextPhysOff >> 8) & 0xFFFFFFULL) |
                        (0x20ULL << 24) |
                        (static_cast<uint64_t>(kD2 + 4u) << 30);
    put64(0x10, q0);
    put64(0x18, q1);

    // ETPF at kEtpfPhysOff (0x1000): header (16 bytes, count at +8) + 2 descriptors (32 bytes) + 2 sorted keys (16 bytes)
    const size_t etpf = static_cast<size_t>(kEtpfPhysOff);
    std::memcpy(&blob[etpf], "ETPF", 4);
    put32(etpf + 8, 2u);  // count = 2

    // Entry 0: dummy smaller key
    put32(etpf + 16 + 0,  0x101FC07Fu);
    put32(etpf + 16 + 4,  0x01200310u);
    put32(etpf + 16 + 8,  kD2 + 4u);
    // Entry 1: kCustomIconTexKey
    put32(etpf + 32 + 0,  0x101FC07Fu);
    put32(etpf + 32 + 4,  0x01200310u);
    put32(etpf + 32 + 8,  kD2);

    // Sorted keys table (starts at etpf + 16 + 2*16 = etpf + 48)
    put64(etpf + 48, 0x0111111111111111ULL);
    put64(etpf + 56, kCustomIconTexKey);

    std::istringstream ss(blob, std::ios::binary);
    TtdbSlotLocation loc{};
    CHECK(parseTtdbSlotFromStream(ss, blob.size(), kCustomIconTexKey, loc));
    CHECK(loc.valid);
    CHECK(loc.virtualOff == kTargetVOff);
    CHECK(loc.physOff == kEtpfPhysOff);
    CHECK(loc.uncompSize == 16384u);
    CHECK(loc.ttdbUncompSize == kTtdbUncompSize);
    CHECK(loc.ttdbNumChunks == 2u);
    CHECK(loc.fileSize == blob.size());

    // Missing key returns false cleanly
    TtdbSlotLocation missing{};
    CHECK(!parseTtdbSlotFromStream(ss, blob.size(), 0xDEADBEEFCAFEBABEULL, missing));
    CHECK(!missing.valid);

    // Corrupt magic returns false cleanly
    std::string bad = blob;
    bad[0] = 'X';
    std::istringstream badSs(bad, std::ios::binary);
    CHECK(!parseTtdbSlotFromStream(badSs, bad.size(), kCustomIconTexKey, missing));
}

}  // namespace

int main() {
    testContactsStore();
    testConfigPersistence();
    testNativePromptLogic();
    testPhoneStateMachine();
    testCompanionInfoSnapshot();
    testPhoneIconParserAndAssets();

    std::printf("test_contacts_phone: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
