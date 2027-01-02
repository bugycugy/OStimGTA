// Standalone unit test suite for OStimGTA Part 2 (Items #1-#10):
//   #1  Per-actor penis length & girth overrides (0.50..2.00 + global fallback)
//   #2  Scene Catalog FavoritesStore (favorites.ini atomic roundtrip)
//   #3  Hide World Interaction Prompts config persistence
//   #4  Keep Jewelry on Undress (16 verified JOAAT hashes vs non-jewelry body gear)
//   #6  Smooth Animation Playback Speed Multiplier (0.50..2.50 clamping & scaling)
//   #7  Unified Curated Groups classification, furniture compatibility & Pick Random
//   #8  OInflation duration Never (0s) .. 7200s (no 0.003f deflation floor)
//   #9  OCum post-orgasm drip duration Never (0s) .. 7200s
//   #10 OBlush D3D12 procedural cheek blush intensity helper
//   +   Full OStimConfig INI roundtrip & 13-language i18n completeness audit

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "config.h"
#include "i18n.h"
#include "ostim_graph.h"
#include "physiology_engine.h"
#include "skeleton_engine.h"
#include "undress_metaped.h"
#include "ostim_thread.h"

#ifdef OSTIM_PENGVIN
extern "C" {
const char* pv_get_so_dir() { return ""; }
const char* pv_get_data_dir() { return ""; }
}
#endif

namespace {

bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

ostim::SceneNode makeScene(const std::string& id,
                           const std::string& displayName,
                           const std::vector<std::string>& tags,
                           const std::vector<std::string>& actionTypes,
                           const std::string& furnitureType = "",
                           int actorCount = 2) {
    ostim::SceneNode n{};
    n.id = id;
    n.displayName = displayName;
    n.tags = tags;
    n.furnitureType = furnitureType;
    n.hasAnimation = true;
    for (int i = 0; i < actorCount; ++i) {
        ostim::SceneActorDef a{};
        a.intendedSex = (i == 0) ? "male" : "female";
        n.actors.push_back(a);
    }
    for (const auto& at : actionTypes) {
        ostim::SceneActionRef r{};
        r.type = at;
        r.actor = 0;
        r.performer = 0;
        r.target = (actorCount > 1) ? 1 : 0;
        n.actions.push_back(r);
    }
    return n;
}

void testPerActorPenisScale() {
    using namespace ostim::skel;
    resetAllActorPenisScales();
    setPenisScale(1.15f, 0.90f);

    // Unset per-actor overrides fall back to global values
    assert(approx(effectivePenisLengthScale(0), 1.15f));
    assert(approx(effectivePenisGirthScale(0), 0.90f));
    assert(approx(effectivePenisLengthScale(1), 1.15f));
    assert(approx(effectivePenisGirthScale(1), 0.90f));

    // Independent per-actor overrides + clamping to [0.50, 2.00]
    setActorPenisLength(0, 1.85f);
    assert(approx(effectivePenisLengthScale(0), 1.85f));
    assert(approx(effectivePenisGirthScale(0), 0.90f)); // girth still global
    assert(approx(effectivePenisLengthScale(1), 1.15f)); // actor 1 unaffected

    setActorPenisScale(1, 0.10f, 3.50f); // clamps to [0.50, 2.00]
    assert(approx(effectivePenisLengthScale(1), 0.50f));
    assert(approx(effectivePenisGirthScale(1), 2.00f));

    // Negative / zero clears override back to global
    setActorPenisLength(0, -1.0f);
    assert(approx(effectivePenisLengthScale(0), 1.15f));

    resetActorPenisScale(1);
    assert(approx(effectivePenisLengthScale(1), 1.15f));
    assert(approx(effectivePenisGirthScale(1), 0.90f));

    resetAllActorPenisScales();
    setPenisScale(1.0f, 1.0f);
    std::printf("[PASS] #1 Per-actor penis length & girth overrides\n");
}

void testFavoritesStore() {
    using ostim::FavoritesStore;
    namespace fs = std::filesystem;

    FavoritesStore fav;
    assert(fav.size() == 0);
    assert(!fav.contains("Anubs_Doggy-1"));

    assert(fav.add("Anubs_Doggy-1"));
    assert(!fav.add("anubs_doggy-1")); // case-insensitive dedupe
    assert(fav.contains("ANUBS_DOGGY-1"));
    assert(fav.size() == 1);

    // Toggle adds/removes
    assert(fav.toggle("OStim_Missionary_1"));
    assert(fav.contains("ostim_missionary_1"));
    assert(fav.size() == 2);
    assert(!fav.toggle("ANUBS_DOGGY-1"));
    assert(!fav.contains("anubs_doggy-1"));
    assert(fav.size() == 1);

    // Add second item and verify atomic save/load roundtrip
    fav.add("  OARE_Standing_2  ");
    const fs::path tmpPath = fs::temp_directory_path() / "ostimgta_test_part2_favorites.ini";
    std::error_code ec;
    fs::remove(tmpPath, ec);
    assert(fav.save(tmpPath));

    // Append comments and blank lines manually to verify robust parser
    {
        std::ofstream app(tmpPath, std::ios::app);
        app << "\n; comment line\n# hash comment\n   \nCustom_Scene_ID\r\n";
    }

    FavoritesStore loaded;
    assert(loaded.load(tmpPath));
    assert(loaded.size() == 3);
    assert(loaded.contains("ostim_missionary_1"));
    assert(loaded.contains("oare_standing_2"));
    assert(loaded.contains("custom_scene_id"));
    assert(!loaded.contains("anubs_doggy-1"));

    fs::remove(tmpPath, ec);
    std::printf("[PASS] #2 FavoritesStore (favorites.ini roundtrip)\n");
}

void testKeepJewelryOnUndress() {
    // All 16 verified GTA VI JOAAT jewelry hashes must be recognized
    assert(std::size(ostim::metaped_detail::kJewelryCats) == 16);
    for (uint32_t jcat : ostim::metaped_detail::kJewelryCats) {
        assert(ostim::isJewelryCat(jcat));
        // Preserved when keepJewelry == true
        assert(!ostim::isStrippableBodyGearCat(jcat, true));
        // Stripped when keepJewelry == false
        assert(ostim::isStrippableBodyGearCat(jcat, false));
    }

    // Every non-jewelry hash in kBodyGearCats (belts, holsters, armor, bags, etc.)
    // MUST still be stripped even when keepJewelry == true
    int nonJewelryCount = 0;
    for (uint32_t gcat : ostim::metaped_detail::kBodyGearCats) {
        if (ostim::isJewelryCat(gcat)) continue;
        ++nonJewelryCount;
        assert(ostim::isStrippableBodyGearCat(gcat, true));
        assert(ostim::isStrippableBodyGearCat(gcat, false));
    }
    assert(nonJewelryCount >= 50);

    // Unrelated category (e.g. arbitrary hash) is neither jewelry nor body gear
    assert(!ostim::isJewelryCat(0x12345678u));
    assert(!ostim::isStrippableBodyGearCat(0x12345678u, false));
    assert(!ostim::isStrippableBodyGearCat(0x12345678u, true));

    std::printf("[PASS] #4 Keep Jewelry on Undress (16 hashes + body gear split)\n");
}

void testPlaybackSpeedMultiplier() {
    using ostim::OStimThread;
    const float nanVal = std::numeric_limits<float>::quiet_NaN();

    assert(approx(OStimThread::clampPlaybackSpeedMult(0.10f), 0.50f));
    assert(approx(OStimThread::clampPlaybackSpeedMult(0.50f), 0.50f));
    assert(approx(OStimThread::clampPlaybackSpeedMult(1.00f), 1.00f));
    assert(approx(OStimThread::clampPlaybackSpeedMult(1.75f), 1.75f));
    assert(approx(OStimThread::clampPlaybackSpeedMult(2.50f), 2.50f));
    assert(approx(OStimThread::clampPlaybackSpeedMult(9.99f), 2.50f));
    assert(approx(OStimThread::clampPlaybackSpeedMult(nanVal), 1.00f));

    assert(approx(OStimThread::scalePlaybackSpeed(1.20f, 1.00f), 1.20f));
    assert(approx(OStimThread::scalePlaybackSpeed(1.20f, 0.50f), 0.60f));
    assert(approx(OStimThread::scalePlaybackSpeed(1.20f, 2.50f), 3.00f));
    assert(approx(OStimThread::scalePlaybackSpeed(0.0f, 2.00f), 2.00f));
    assert(approx(OStimThread::scalePlaybackSpeed(nanVal, 1.50f), 1.50f));
    std::printf("[PASS] #6 Smooth animation playback speed multiplier\n");
}

void testCuratedGroupsAndRandomPick() {
    using namespace ostim;

    const SceneNode sBlowjob = makeScene("pack_bj_1", "Slow Blowjob", {"oral"}, {"blowjob"}, "");
    const SceneNode sCunni   = makeScene("pack_cunni_1", "Cunnilingus", {"oral"}, {"cunnilingus"}, "");
    const SceneNode sKiss    = makeScene("pack_kiss_1", "Passionate Kiss", {"foreplay"}, {"kissing"}, "");
    const SceneNode s69      = makeScene("pack_69_bed", "Bed 69", {"oral"}, {"sixtynine"}, "bed");
    const SceneNode sRoughDg = makeScene("pack_rough_doggy", "Rough Doggy", {"rough", "doggy"}, {"vaginalsex"}, "");
    const SceneNode sAnalRcg = makeScene("pack_anal_rcg", "Anal Reverse Cowgirl", {"anal", "reversecowgirl"}, {"analsex"}, "bed");
    const SceneNode sMiss    = makeScene("pack_miss_1", "Missionary", {"missionary"}, {"vaginalsex"}, "bed");
    const SceneNode sStand   = makeScene("pack_stand_wall", "Standing Against Wall", {"standing"}, {"vaginalsex"}, "wall");
    const SceneNode sHandjob = makeScene("pack_hj_1", "Handjob", {"manual"}, {"handjob"}, "");
    const SceneNode sIdle    = makeScene("pack_idle_0", "Standing Idle", {"idle"}, {}, "");

    const uint32_t mBj = classifyCuratedGroups(sBlowjob);
    assert((mBj & curatedGroupBit(CuratedGroup::ForeplayMaleRecv)) != 0u);
    assert((mBj & curatedGroupBit(CuratedGroup::Oral)) != 0u);
    assert((mBj & curatedGroupBit(CuratedGroup::Consensual)) != 0u);
    assert((mBj & curatedGroupBit(CuratedGroup::Rough)) == 0u);

    const uint32_t mCunni = classifyCuratedGroups(sCunni);
    assert((mCunni & curatedGroupBit(CuratedGroup::ForeplayFemaleRecv)) != 0u);
    assert((mCunni & curatedGroupBit(CuratedGroup::Oral)) != 0u);

    const uint32_t mKiss = classifyCuratedGroups(sKiss);
    assert((mKiss & curatedGroupBit(CuratedGroup::ForeplayMutual)) != 0u);
    assert((mKiss & curatedGroupBit(CuratedGroup::Consensual)) != 0u);

    const uint32_t m69 = classifyCuratedGroups(s69);
    assert((m69 & curatedGroupBit(CuratedGroup::SixtyNine)) != 0u);
    assert((m69 & curatedGroupBit(CuratedGroup::Oral)) != 0u);
    assert((m69 & curatedGroupBit(CuratedGroup::ForeplayMutual)) != 0u);

    const uint32_t mRough = classifyCuratedGroups(sRoughDg);
    assert((mRough & curatedGroupBit(CuratedGroup::Rough)) != 0u);
    assert((mRough & curatedGroupBit(CuratedGroup::Consensual)) == 0u);
    assert((mRough & curatedGroupBit(CuratedGroup::Doggy)) != 0u);
    assert((mRough & curatedGroupBit(CuratedGroup::Vaginal)) != 0u);

    const uint32_t mAnal = classifyCuratedGroups(sAnalRcg);
    assert((mAnal & curatedGroupBit(CuratedGroup::Anal)) != 0u);
    assert((mAnal & curatedGroupBit(CuratedGroup::ReverseCowgirl)) != 0u);
    assert((mAnal & curatedGroupBit(CuratedGroup::Cowgirl)) == 0u);
    assert((mAnal & curatedGroupBit(CuratedGroup::Vaginal)) == 0u);

    const uint32_t mMiss = classifyCuratedGroups(sMiss);
    assert((mMiss & curatedGroupBit(CuratedGroup::Missionary)) != 0u);
    assert((mMiss & curatedGroupBit(CuratedGroup::Vaginal)) != 0u);

    const uint32_t mStand = classifyCuratedGroups(sStand);
    assert((mStand & curatedGroupBit(CuratedGroup::Standing)) != 0u);

    const uint32_t mHj = classifyCuratedGroups(sHandjob);
    assert((mHj & curatedGroupBit(CuratedGroup::Manual)) != 0u);
    assert((mHj & curatedGroupBit(CuratedGroup::ForeplayMaleRecv)) != 0u);

    const uint32_t mIdle = classifyCuratedGroups(sIdle);
    assert((mIdle & curatedGroupBit(CuratedGroup::Consensual)) == 0u);
    assert((mIdle & curatedGroupBit(CuratedGroup::ForeplayMutual)) == 0u);

    // Furniture compatibility checks: ground MUST NEVER pick bed/wall
    assert(isSceneCompatibleWithFurniture(sBlowjob, ""));
    assert(!isSceneCompatibleWithFurniture(sMiss, ""));
    assert(!isSceneCompatibleWithFurniture(sStand, ""));
    assert(isSceneCompatibleWithFurniture(sMiss, "bed"));
    assert(!isSceneCompatibleWithFurniture(sStand, "bed"));

    std::vector<const SceneNode*> pool = {
        &sBlowjob, &sCunni, &sKiss, &s69, &sRoughDg, &sAnalRcg, &sMiss, &sStand, &sHandjob, &sIdle
    };

    // Random Oral on ground picks only Blowjob or Cunni (never Bed 69)
    for (uint64_t seed = 1; seed <= 16; ++seed) {
        const SceneNode* picked = pickRandomFromGroup(pool, CuratedGroup::Oral, "", 2, seed);
        assert(picked != nullptr);
        assert(picked->id == "pack_bj_1" || picked->id == "pack_cunni_1");
    }

    // Excluding pack_bj_1 on ground Oral must deterministically select pack_cunni_1
    const SceneNode* exclPick = pickRandomFromGroup(pool, CuratedGroup::Oral, "", 2, 42ULL, "pack_bj_1");
    assert(exclPick != nullptr && exclPick->id == "pack_cunni_1");

    // Bed + Anal picks pack_anal_rcg; Ground + Anal returns nullptr
    const SceneNode* bedAnal = pickRandomFromGroup(pool, CuratedGroup::Anal, "bed", 2, 7ULL);
    assert(bedAnal != nullptr && bedAnal->id == "pack_anal_rcg");
    assert(pickRandomFromGroup(pool, CuratedGroup::Anal, "", 2, 7ULL) == nullptr);

    // Actor count mismatch returns nullptr
    assert(pickRandomFromGroup(pool, CuratedGroup::Oral, "", 3, 7ULL) == nullptr);

    std::printf("[PASS] #7 Unified Curated Groups + furniture-safe Random pick\n");
}

void testOInflationDuration() {
    using namespace ostim::phys;
    const float nanVal = std::numeric_limits<float>::quiet_NaN();

    assert(approx(clampInflationDurationSec(0.0f), 0.0f));
    assert(approx(clampInflationDurationSec(0.3f), 0.0f));
    assert(approx(clampInflationDurationSec(5.0f), 20.0f));
    assert(approx(clampInflationDurationSec(120.0f), 120.0f));
    assert(approx(clampInflationDurationSec(7200.0f), 7200.0f));
    assert(approx(clampInflationDurationSec(99999.0f), 7200.0f));
    assert(approx(clampInflationDurationSec(nanVal), 120.0f));

    assert(approx(computeInflationDeflateRate(0.0f), 0.0f));
    assert(approx(computeInflationDeflateRate(7200.0f), 1.0f / 7200.0f, 1e-6f));

    // Never mode (0.0f): eases in, holds peak forever without deflating
    {
        InflationState st{};
        triggerInflation(st, 1.0f, 0.0f);
        assert(approx(st.durationSec, 0.0f));
        // Step 20 seconds to complete ease-in + 10s hold
        for (int i = 0; i < 200; ++i) stepInflation(st, 0.1f);
        const float peak = st.currentAmount;
        assert(peak > 0.45f);
        // Step 10,000 more seconds -> MUST NOT deflate!
        for (int i = 0; i < 40000; ++i) stepInflation(st, 0.25f);
        assert(approx(st.currentAmount, peak, 1e-5f));
    }

    // Long finite duration (3600s): verifies old 0.003f floor is removed
    {
        InflationState st{};
        triggerInflation(st, 1.0f, 3600.0f);
        for (int i = 0; i < 200; ++i) stepInflation(st, 0.1f); // reach peak + finish 10s hold
        const float peak = st.currentAmount;
        assert(peak > 0.45f);
        // Deflate for 600s: expected drop = 600 / 3600 = 0.1667 (old 0.003 floor would have dropped 1.8 -> 0!)
        for (int i = 0; i < 2400; ++i) stepInflation(st, 0.25f);
        const float expected = peak - (600.0f / 3600.0f);
        assert(approx(st.currentAmount, expected, 0.01f));
        assert(st.currentAmount > 0.25f);
    }

    std::printf("[PASS] #8 OInflation duration Never (0s) .. 7200s\n");
}

void testOCumDripDuration() {
    using namespace ostim::phys;
    const float nanVal = std::numeric_limits<float>::quiet_NaN();

    assert(approx(clampCumDripDurationSec(0.0f), 0.0f));
    assert(approx(clampCumDripDurationSec(0.4f), 0.0f));
    assert(approx(clampCumDripDurationSec(2.0f), 5.0f));
    assert(approx(clampCumDripDurationSec(25.0f), 25.0f));
    assert(approx(clampCumDripDurationSec(7200.0f), 7200.0f));
    assert(approx(clampCumDripDurationSec(99999.0f), 7200.0f));
    assert(approx(clampCumDripDurationSec(nanVal), 25.0f));

    // Never stop dripping + Never dry -> continues indefinitely even at 5000s
    assert(shouldContinueCreampieDrip(5000.0f, 0.0f, false, 0.0f, 0.0f));
    // Never stop dripping + finite cumDurationSec (180s) -> stops once stains dry
    assert(shouldContinueCreampieDrip(179.0f, 0.0f, false, 0.0f, 180.0f));
    assert(!shouldContinueCreampieDrip(181.0f, 1.0f, true, 0.0f, 180.0f));

    // Finite drip duration (120s) + Never dry (0s)
    assert(shouldContinueCreampieDrip(90.0f, 0.0f, false, 120.0f, 0.0f));
    assert(shouldContinueCreampieDrip(125.0f, 0.0f, true, 120.0f, 0.0f));  // in-flight filament finishes
    assert(shouldContinueCreampieDrip(125.0f, 0.2f, false, 120.0f, 0.0f)); // remaining reservoir drains
    assert(!shouldContinueCreampieDrip(125.0f, 0.0f, false, 120.0f, 0.0f)); // drained & past timer -> stops

    // Reservoir sustain during Never & active drip window, then natural drain
    float volNever = 1.0f;
    for (int i = 0; i < 100; ++i) {
        volNever = effectiveCreampieReservoirAfterPinch(volNever, 0.15f, static_cast<float>(i * 10), 0.0f);
    }
    assert(volNever >= 0.349f);

    float volTimed = 1.0f;
    for (int i = 0; i < 50; ++i) {
        volTimed = effectiveCreampieReservoirAfterPinch(volTimed, 0.15f, 30.0f, 120.0f);
    }
    assert(volTimed >= 0.249f);
    // Past dripDurationSec -> drains cleanly to 0
    for (int i = 0; i < 20; ++i) {
        volTimed = effectiveCreampieReservoirAfterPinch(volTimed, 0.15f, 150.0f, 120.0f);
    }
    assert(approx(volTimed, 0.0f));

    std::printf("[PASS] #9 OCum post-orgasm drip duration Never (0s) .. 7200s\n");
}

void testOBlushGpuIntensity() {
    using namespace ostim::phys;

    assert(approx(computeGpuBlushIntensity(false, 1.0f, 1.0f), 0.0f));
    assert(approx(computeGpuBlushIntensity(true, 0.0f, 1.0f), 0.0f));
    assert(approx(computeGpuBlushIntensity(true, 1.0f, 0.01f), 0.0f));

    const float bLow  = computeGpuBlushIntensity(true, 1.0f, 0.30f);
    const float bHigh = computeGpuBlushIntensity(true, 1.0f, 0.90f);
    const float bMax  = computeGpuBlushIntensity(true, 2.0f, 1.00f);
    assert(bLow > 0.20f && bHigh > bLow && bMax > bHigh && bMax <= 1.401f);

    std::printf("[PASS] #10 OBlush D3D12 intensity mapping\n");
}

void testConfigIniRoundtripAndI18n() {
    namespace fs = std::filesystem;
    const fs::path tmpDir = fs::temp_directory_path() / "ostimgta_test_part2_cfg";
    const fs::path tmpIni = tmpDir / "OStimGTA.ini";
    std::error_code ec;
    fs::create_directories(tmpDir, ec);
    fs::remove(tmpIni, ec);

    // Defaults
    ostim::OStimConfig def{};
    assert(def.hideWorldPromptsInScene == true);
    assert(def.keepJewelryOnUndress == false);
    assert(approx(def.playbackSpeedMult, 1.0f));
    assert(approx(def.inflationDurationSec, 120.0f));
    assert(approx(def.cumDripDurationSec, 25.0f));

    // Roundtrip 1: Never modes (0.0f) + non-default toggles
    {
        ostim::OStimConfig cfg{};
        cfg.hideWorldPromptsInScene = false;
        cfg.keepJewelryOnUndress    = true;
        cfg.playbackSpeedMult       = 1.85f;
        cfg.inflationDurationSec    = 0.0f;
        cfg.cumDripDurationSec      = 0.0f;
        assert(cfg.saveToIni(tmpIni.string()));

        ostim::OStimConfig loaded{};
        assert(loaded.loadFromIni(tmpDir.string()));
        assert(loaded.hideWorldPromptsInScene == false);
        assert(loaded.keepJewelryOnUndress == true);
        assert(approx(loaded.playbackSpeedMult, 1.85f));
        assert(approx(loaded.inflationDurationSec, 0.0f));
        assert(approx(loaded.cumDripDurationSec, 0.0f));
    }

    // Roundtrip 2: Max durations (7200.0f)
    {
        ostim::OStimConfig cfg{};
        cfg.hideWorldPromptsInScene = true;
        cfg.keepJewelryOnUndress    = false;
        cfg.playbackSpeedMult       = 0.55f;
        cfg.inflationDurationSec    = 7200.0f;
        cfg.cumDripDurationSec      = 7200.0f;
        assert(cfg.saveToIni(tmpIni.string()));

        ostim::OStimConfig loaded{};
        assert(loaded.loadFromIni(tmpDir.string()));
        assert(loaded.hideWorldPromptsInScene == true);
        assert(loaded.keepJewelryOnUndress == false);
        assert(approx(loaded.playbackSpeedMult, 0.55f));
        assert(approx(loaded.inflationDurationSec, 7200.0f));
        assert(approx(loaded.cumDripDurationSec, 7200.0f));
    }
    fs::remove_all(tmpDir, ec);

    // i18n completeness across all 13 languages & all Str entries
    assert(ostim::i18n::kLangCount == 13);
    for (size_t s = 0; s < ostim::i18n::kStrCount; ++s) {
        for (size_t l = 0; l < ostim::i18n::kLangCount; ++l) {
            const char* txt = ostim::i18n::kTable[s][l];
            assert(txt != nullptr && txt[0] != '\0');
        }
    }

    std::printf("[PASS] Config INI roundtrip + 13-language i18n table (%zu strings x %zu langs)\n",
                ostim::i18n::kStrCount, ostim::i18n::kLangCount);
}

}  // namespace

int main() {
    testPerActorPenisScale();
    testFavoritesStore();
    testKeepJewelryOnUndress();
    testPlaybackSpeedMultiplier();
    testCuratedGroupsAndRandomPick();
    testOInflationDuration();
    testOCumDripDuration();
    testOBlushGpuIntensity();
    testConfigIniRoundtripAndI18n();
    std::printf("\nALL PART 2 UNIT TESTS PASSED!\n");
    return 0;
}
