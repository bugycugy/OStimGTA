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
