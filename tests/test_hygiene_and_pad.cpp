// Standalone unit test for hygiene wash classification/zone clearing (4.5)
// and GameInput pad filter button masks (4.3 / 4.4).
#include <cassert>
#include <cstdio>
#include <cstdint>

#define OSTIM_GAMEPAD_TEST_ONLY
#include "gamepad_input.h"
#include "physiology_engine.h"

int main() {
    using namespace ostim::phys;
    using ostim::gamepad::GamepadController;

    // 1. Freshen-Up zone mask clears ONLY Face, Neck, Hair
    {
        PedCumState cum{};
        cum.zones[static_cast<size_t>(CumZone::Face)].intensity   = 0.8f;
        cum.zones[static_cast<size_t>(CumZone::Neck)].intensity   = 0.6f;
        cum.zones[static_cast<size_t>(CumZone::Hair)].intensity   = 0.7f;
        cum.zones[static_cast<size_t>(CumZone::Chest)].intensity  = 0.9f;
        cum.zones[static_cast<size_t>(CumZone::Belly)].intensity  = 0.5f;
        cum.zones[static_cast<size_t>(CumZone::Thighs)].intensity = 0.4f;
        cum.zones[static_cast<size_t>(CumZone::Vulva)].intensity  = 1.0f;
        cum.zones[static_cast<size_t>(CumZone::Perineum)].intensity = 0.7f;

        const int cleared = clearCumZones(cum, kFreshenUpZoneMask);
        assert(cleared == 3);
        assert(cum.zones[static_cast<size_t>(CumZone::Face)].intensity == 0.0f);
        assert(cum.zones[static_cast<size_t>(CumZone::Neck)].intensity == 0.0f);
        assert(cum.zones[static_cast<size_t>(CumZone::Hair)].intensity == 0.0f);
        assert(cum.zones[static_cast<size_t>(CumZone::Chest)].intensity > 0.8f);
        assert(cum.zones[static_cast<size_t>(CumZone::Belly)].intensity > 0.4f);
        assert(cum.zones[static_cast<size_t>(CumZone::Thighs)].intensity > 0.3f);
        assert(cum.zones[static_cast<size_t>(CumZone::Vulva)].intensity > 0.9f);
        assert(cum.zones[static_cast<size_t>(CumZone::Perineum)].intensity > 0.6f);

        const int clearedRest = clearCumZones(cum, kAllCumZonesMask);
        assert(clearedRest == 5);
        assert(!cum.hasAny());
    }

    // 2. Prompt text classifier (EN/RU/ES/FR/DE)
    {
        assert(classifyHygienePrompt("Take a Shower") == HygieneAction::Shower);
        assert(classifyHygienePrompt("Принять душ") == HygieneAction::Shower);
        assert(classifyHygienePrompt("Freshen Up") == HygieneAction::FreshenUp);
        assert(classifyHygienePrompt("Умыться") == HygieneAction::FreshenUp);
        assert(classifyHygienePrompt("Wash Face at Sink") == HygieneAction::FreshenUp);
        assert(classifyHygienePrompt("Sit Down") == HygieneAction::None);
        assert(classifyHygienePrompt(nullptr) == HygieneAction::None);
    }

    // 3. classifyHygieneWash distinguishes Shower vs FreshenUp vs outdoor rain
    {
        // Water immersion -> Shower
        assert(classifyHygieneWash(true, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 0u, HygieneAction::None)
               == HygieneAction::Shower);
        // Indoor heavy wetness -> Shower
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.65f, 0.0f, 0.0f, true, 0u, HygieneAction::None)
               == HygieneAction::Shower);
        // Outdoor dry-weather heavy wetness (beach shower) -> Shower
        assert(classifyHygieneWash(false, false, 0.0f, 0.0f, 0.55f, 0.0f, 0.0f, true, 0u, HygieneAction::None)
               == HygieneAction::Shower);
        // Outdoor RAIN storm -> None (never false-trigger wash)
        assert(classifyHygieneWash(false, false, 0.60f, 0.0f, 0.55f, 0.0f, 0.0f, true, 0u, HygieneAction::None)
               == HygieneAction::None);
        // Mirror Oversink scenario hash -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 0x1F808E07u, HygieneAction::None)
               == HygieneAction::FreshenUp);
        // Indoor mild splash delta -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.12f, 0.0f, 0.0f, true, 0u, HygieneAction::None)
               == HygieneAction::FreshenUp);
        // Indoor dirt drop -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.0f, 0.18f, 0.0f, true, 0u, HygieneAction::None)
               == HygieneAction::FreshenUp);
        // Indoor extra sink scenario hash -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true,
                                   physJoaatLower("PROP_HUMAN_MIRROR_OVERSINK_MALE"), HygieneAction::None)
               == HygieneAction::FreshenUp);
        // Indoor cleanliness improvement -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 0u, HygieneAction::None,
                                   0, 2, false, false, false)
               == HygieneAction::FreshenUp);
        // Recent FreshenUp prompt + indoor anim scene rising edge -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 0u, HygieneAction::None,
                                   -1, -1, true, true, true)
               == HygieneAction::FreshenUp);
        // Mild wet delta during active indoor anim/scripted action -> FreshenUp
        assert(classifyHygieneWash(false, true, 0.0f, 0.0f, 0.02f, 0.0f, 0.0f, true, 0u, HygieneAction::None,
                                   -1, -1, false, true, false)
               == HygieneAction::FreshenUp);
    }

    // 3b. MenuChord::kChordOff + Hold-LB LB+RB+LT/RT + Toggle LB+R3 tap-on-release
    {
        using namespace ostim::gamepad;
        assert(menuChordMask(kChordOff) == 0u);
        assert(parseMenuChord("OFF") == kChordOff);
        assert(parseMenuChord("4") == kChordOff);
        assert(std::string(menuChordLabel(kChordOff)) == "Off");
        assert(std::string(menuChordIniToken(kChordOff)) == "OFF");

        // Verify kChordOff never fires menuChordJustPressed even when LB+RB are pressed
        GamepadController gpOff;
        PadGamepad padBoth{};
        padBoth.buttons = kBtnLeftShoulder | kBtnRightShoulder;
        const GamepadFrame fOff = gpOff.processSample(padBoth, true, true, 1000, kChordOff);
        assert(!fOff.menuChordHeld && !fOff.menuChordJustPressed);

        // Hold-LB: LB + RB + RT must lock Quick Align and suppress menu open (both press & release)
        GamepadController gpHold;
        QuickAlignHoldState qaHold;
        bool allowTap = false;
        PadGamepad p1{};
        p1.buttons = kBtnLeftShoulder | kBtnRightShoulder;
        GamepadFrame gf1 = gpHold.processSample(p1, true, true, 1000, kChordLbRb);
        bool sup1 = qaHold.update(gf1, 1000, kChordLbRb, allowTap);
        assert(!sup1 && !allowTap);  // waiting to distinguish brief tap vs rotation

        PadGamepad p2 = p1;
        p2.rightTrigger = 200;
        GamepadFrame gf2 = gpHold.processSample(p2, true, true, 1080, kChordLbRb);
        bool sup2 = qaHold.update(gf2, 1080, kChordLbRb, allowTap);
        assert(sup2 && qaHold.holdLocked && qaHold.chordConsumed && !allowTap);

        PadGamepad p3{};
        GamepadFrame gf3 = gpHold.processSample(p3, true, true, 1200, kChordLbRb);
        qaHold.update(gf3, 1200, kChordLbRb, allowTap);
        assert(!allowTap);  // consumed by rotation -> NEVER opens menu on release!

        // Hold-LB: quick LB+RB tap (100ms, no triggers/sticks) MUST open menu on release
        GamepadFrame gf4 = gpHold.processSample(p1, true, true, 2000, kChordLbRb);
        qaHold.update(gf4, 2000, kChordLbRb, allowTap);
        assert(!allowTap);
        GamepadFrame gf5 = gpHold.processSample(p3, true, true, 2100, kChordLbRb);
        qaHold.update(gf5, 2100, kChordLbRb, allowTap);
        assert(allowTap);

        // Toggle LB+R3: pressing LB first, then R3, then releasing both MUST NOT fire CineCam (LB)
        GamepadController gpTog;
        SceneChordTapFilter tapF;
        const uint16_t pref = activeSceneChordPrefixMask(kChordLbRb, kEndLbBOrBackHold, kQuickAlignToggle);
        PadGamepad lbOnly{}; lbOnly.buttons = kBtnLeftShoulder;
        PadGamepad lbR3{};   lbR3.buttons   = kBtnLeftShoulder | kBtnRightThumb;
        GamepadFrame t1 = gpTog.processSample(lbOnly, true, true, 3000, kChordLbRb);
        uint16_t ct1 = tapF.update(t1, 3000, pref, false, false);
        assert(!SceneChordTapFilter::isActionTriggered(t1, kBindLB, pref, ct1));
        GamepadFrame t2 = gpTog.processSample(lbR3, true, true, 3060, kChordLbRb);
        assert(t2.quickAlignChordPressed);
        uint16_t ct2 = tapF.update(t2, 3060, pref, true, false);
        assert(!SceneChordTapFilter::isActionTriggered(t2, kBindLB, pref, ct2));
        GamepadFrame t3 = gpTog.processSample(p3, true, true, 3140, kChordLbRb);
        uint16_t ct3 = tapF.update(t3, 3140, pref, false, false);
        assert(!SceneChordTapFilter::isActionTriggered(t3, kBindLB, pref, ct3));

        // Clean short solo tap of LB (<260ms) MUST fire CineCam on release
        GamepadFrame s1 = gpTog.processSample(lbOnly, true, true, 4000, kChordLbRb);
        uint16_t cs1 = tapF.update(s1, 4000, pref, false, false);
        assert(!SceneChordTapFilter::isActionTriggered(s1, kBindLB, pref, cs1));
        GamepadFrame s2 = gpTog.processSample(p3, true, true, 4120, kChordLbRb);
        uint16_t cs2 = tapF.update(s2, 4120, pref, false, false);
        assert(SceneChordTapFilter::isActionTriggered(s2, kBindLB, pref, cs2));
    }

    // 4. GameInput mask strips LB/RB/A/B/X/Y/DPad/L3/R3 while leaving Menu/View intact
    {
        const uint32_t m = GamepadController::kGiKeepMenuOpen;
        assert((m & 0x0400u) == 0u);  // LB stripped
        assert((m & 0x0800u) == 0u);  // RB stripped
        assert((m & 0x0004u) == 0u);  // A stripped
        assert((m & 0x0008u) == 0u);  // B stripped
        assert((m & 0x0010u) == 0u);  // X stripped
        assert((m & 0x0020u) == 0u);  // Y stripped
        assert((m & 0x03C0u) == 0u);  // D-Pad stripped
        assert((m & 0x3000u) == 0u);  // L3/R3 stripped
        assert((m & 0x0001u) != 0u);  // Menu kept
        assert((m & 0x0002u) != 0u);  // View kept
        assert(GamepadController::kGiKeepQuickAlign == GamepadController::kGiKeepMenuOpen);
    }

    // 5. Physical Sony DualSense/DualShock 4 winmm HID filter + translator
    {
        using namespace ostim::gamepad;
        assert(isSonyPlayStationPad(0x054Cu, 0x0CE6u));   // DualSense
        assert(isSonyPlayStationPad(0x054Cu, 0x0DF2u));   // DualSense Edge
        assert(isSonyPlayStationPad(0x054Cu, 0x05C4u));   // DualShock 4 v1
        assert(isSonyPlayStationPad(0x054Cu, 0x09CCu));   // DualShock 4 v2
        assert(isSonyPlayStationPad(0x054Cu, 0x0BA0u));   // DS4 Wireless Adaptor
        assert(!isSonyPlayStationPad(0x045Eu, 0x028Eu));  // Xbox 360 (handled by XInput)
        assert(!isSonyPlayStationPad(0x054Cu, 0x1234u));  // Unknown Sony PID

        RawWinmmJoyCaps caps{};
        RawWinmmJoyState st{};
        // All 10 face/shoulder/menu/thumb buttons (excluding digital L2/R2 bits 6..7)
        st.buttons = 0x0F3Fu;
        st.pov     = 4500u;  // Up + Right diagonal
        st.xPos    = 0u;     // LX = -1.0
        st.yPos    = 0u;     // LY = +1.0 (inverted HID Y)
        st.zPos    = 65535u; // RX = +1.0
        st.rPos    = 65535u; // RY = -1.0 (inverted HID Rz)
        st.uPos    = 32768u; // L2 ~ 0.5
        st.vPos    = 65535u; // R2 = 1.0
        const PadGamepad p = translateSonyWinmmState(st, caps);
        assert(p.buttons == (kBtnX | kBtnA | kBtnB | kBtnY |
                             kBtnLeftShoulder | kBtnRightShoulder |
                             kBtnBack | kBtnStart | kBtnLeftThumb | kBtnRightThumb |
                             kBtnDpadUp | kBtnDpadRight));
        assert(p.leftTrigger >= 127 && p.leftTrigger <= 128);
        assert(p.rightTrigger == 255);
        assert(p.thumbLX == -32767);
        assert(p.thumbLY == 32767);
        assert(p.thumbRX == 32767);
        assert(p.thumbRY == -32767);

        // Centered POV + digital L2/R2 fallback when analog U/V axes are unavailable (basic BT HID)
        RawWinmmJoyCaps btCaps{};
        btCaps.hasU = false;
        btCaps.hasV = false;
        RawWinmmJoyState bt{};
        bt.buttons = 0x00C0u;  // L2 + R2 digital bits 6 & 7
        bt.pov     = 65535u;   // JOY_POVCENTERED
        const PadGamepad pBt = translateSonyWinmmState(bt, btCaps);
        assert(pBt.buttons == 0u);
        assert(pBt.leftTrigger == 255u);
        assert(pBt.rightTrigger == 255u);
        assert(pBt.thumbLX >= -1 && pBt.thumbLX <= 1);
        assert(pBt.thumbLY >= -1 && pBt.thumbLY <= 1);

        // 6. hasNonZeroPadInput + mergePadGamepad (all-zero vhPad + live Sony winmm/XInput)
        PadGamepad vhZero{};
        assert(!hasNonZeroPadInput(vhZero));
        PadGamepad merged = vhZero;
        PadGamepad sonyBtn{};
        sonyBtn.buttons      = kBtnLeftShoulder | kBtnRightShoulder;
        sonyBtn.rightTrigger = 200;
        sonyBtn.thumbLX      = -20000;
        assert(hasNonZeroPadInput(sonyBtn));
        mergePadGamepad(merged, sonyBtn);
        assert(merged.buttons == (kBtnLeftShoulder | kBtnRightShoulder));
        assert(merged.rightTrigger == 200);
        assert(merged.thumbLX == -20000);
    }

    std::printf("test_hygiene_and_pad: ALL PASSED\n");
    return 0;
}
