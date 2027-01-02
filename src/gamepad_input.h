// src/gamepad_input.h — Dynamic XInput + ViceHook Pad + Synthetic Injection Controller Module.
//
// Design goals:
//   - ZERO hard import dependency on xinput*.lib (loads xinput1_4.dll -> xinput1_3.dll ->
//     xinput9_1_0.dll dynamically via LoadLibraryA + GetProcAddress("XInputGetState") for
//     Wine / Proton / PengVIn safety).
//   - Optional dynamic fallback to ViceHook 0.3.3+ getPadState() for SDL3 / PlayStation pads.
//   - Clean, zero-overhead synthetic XINPUT_STATE injection (both in-process API for unit tests
//     and file-drop JSON override for automated live VODKA testing without a physical gamepad),
//     always auto-expiring after duration_ms so inputs can never stick.
//   - Proper stick deadzones, trigger thresholds, hysteresis, button edge detection, chord
//     detection (with single-button suppression), and accelerated UI auto-repeat.
#pragma once

#if !defined(OSTIM_GAMEPAD_TEST_ONLY)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#if !defined(OSTIM_PENGVIN)
#include <mmsystem.h>
#endif
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace ostim::gamepad {

// ============================================================================
//  XInput-Compatible Binary Layout & Constants (no <xinput.h> link dependency)
// ============================================================================
struct PadGamepad {
    uint16_t buttons      = 0;
    uint8_t  leftTrigger  = 0;
    uint8_t  rightTrigger = 0;
    int16_t  thumbLX      = 0;
    int16_t  thumbLY      = 0;
    int16_t  thumbRX      = 0;
    int16_t  thumbRY      = 0;
};
static_assert(sizeof(PadGamepad) == 12, "PadGamepad must match XINPUT_GAMEPAD layout");

struct PadState {
    uint32_t   packetNumber = 0;
    PadGamepad gamepad{};
};
static_assert(sizeof(PadState) == 16, "PadState must match XINPUT_STATE layout");

// XINPUT_GAMEPAD_* bitmasks
constexpr uint16_t kBtnDpadUp        = 0x0001u;
constexpr uint16_t kBtnDpadDown      = 0x0002u;
constexpr uint16_t kBtnDpadLeft      = 0x0004u;
constexpr uint16_t kBtnDpadRight     = 0x0008u;
constexpr uint16_t kBtnStart         = 0x0010u;
constexpr uint16_t kBtnBack          = 0x0020u;
constexpr uint16_t kBtnLeftThumb     = 0x0040u;
constexpr uint16_t kBtnRightThumb    = 0x0080u;
constexpr uint16_t kBtnLeftShoulder  = 0x0100u;
constexpr uint16_t kBtnRightShoulder = 0x0200u;
constexpr uint16_t kBtnA             = 0x1000u;
constexpr uint16_t kBtnB             = 0x2000u;
constexpr uint16_t kBtnX             = 0x4000u;
constexpr uint16_t kBtnY             = 0x8000u;

// Standard XInput thresholds
constexpr int   kLeftThumbDeadzone  = 7849;
constexpr int   kRightThumbDeadzone = 8689;
constexpr int   kTriggerThreshold   = 30;
constexpr int   kTriggerDigitalOn   = 110;
constexpr int   kTriggerDigitalOff  = 60;
constexpr float kStickDigitalOn     = 0.55f;
constexpr float kStickDigitalOff    = 0.35f;

// ============================================================================
//  Menu Open Chord Options (configurable via [Gamepad] gamepadMenuChord)
// ============================================================================
enum MenuChord : int {
    kChordLbRb       = 0,  // LB + RB (default: zero accidental triggers in GTA)
    kChordLbDpadDown = 1,  // LB + D-Pad Down
    kChordLbBack     = 2,  // LB + View/Back
    kChordL3R3       = 3,  // L3 + R3 (both stick clicks)
    kChordOff        = 4,  // Off / Disabled (open via keyboard only)
    kChordCount      = 5,
};

inline uint16_t menuChordMask(int chord) {
    switch (chord) {
        case kChordLbDpadDown: return static_cast<uint16_t>(kBtnLeftShoulder | kBtnDpadDown);
        case kChordLbBack:     return static_cast<uint16_t>(kBtnLeftShoulder | kBtnBack);
        case kChordL3R3:       return static_cast<uint16_t>(kBtnLeftThumb | kBtnRightThumb);
        case kChordOff:        return 0u;
        case kChordLbRb:
        default:               return static_cast<uint16_t>(kBtnLeftShoulder | kBtnRightShoulder);
    }
}

inline const char* menuChordLabel(int chord) {
    switch (chord) {
        case kChordLbDpadDown: return "LB+D-Down";
        case kChordLbBack:     return "LB+View";
        case kChordL3R3:       return "L3+R3";
        case kChordOff:        return "Off";
        case kChordLbRb:
        default:               return "LB+RB";
    }
}

inline const char* menuChordIniToken(int chord) {
    switch (chord) {
        case kChordLbDpadDown: return "LB+DPAD_DOWN";
        case kChordLbBack:     return "LB+BACK";
        case kChordL3R3:       return "L3+R3";
        case kChordOff:        return "OFF";
        case kChordLbRb:
        default:               return "LB+RB";
    }
}

inline int parseMenuChord(const std::string& raw, int fallback = kChordLbRb) {
    std::string u;
    u.reserve(raw.size());
    for (char c : raw) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (u == "0" || u == "LB+RB" || u == "LBRB") return kChordLbRb;
    if (u == "1" || u == "LB+DPAD_DOWN" || u == "LB+DOWN" || u == "LB+D-DOWN") return kChordLbDpadDown;
    if (u == "2" || u == "LB+BACK" || u == "LB+VIEW" || u == "LB+SELECT") return kChordLbBack;
    if (u == "3" || u == "L3+R3" || u == "LS+RS") return kChordL3R3;
    if (u == "4" || u == "OFF" || u == "NONE" || u == "DISABLED") return kChordOff;
    return fallback;
}

// ============================================================================
//  End-Scene Binding Presets (configurable via [Gamepad] gamepadEndSceneBind)
// ============================================================================
enum EndSceneBind : int {
    kEndLbBOrBackHold = 0,  // LB+B chord OR hold View/Back 0.8s (default)
    kEndLbB           = 1,  // LB+B chord only
    kEndRbB           = 2,  // RB+B chord only
    kEndBackHold      = 3,  // Hold View/Back 0.8s only
    kEndL3B           = 4,  // L3+B chord only
    kEndDisabled      = 5,  // Disabled (end via menu only)
    kEndBindCount     = 6,
};

inline uint16_t endSceneChordMask(int bind) {
    switch (bind) {
        case kEndLbBOrBackHold:
        case kEndLbB:      return static_cast<uint16_t>(kBtnLeftShoulder | kBtnB);
        case kEndRbB:      return static_cast<uint16_t>(kBtnRightShoulder | kBtnB);
        case kEndL3B:      return static_cast<uint16_t>(kBtnLeftThumb | kBtnB);
        default:           return 0u;
    }
}

inline bool endSceneUsesBackHold(int bind) {
    return bind == kEndLbBOrBackHold || bind == kEndBackHold;
}

inline const char* endSceneBindLabel(int bind) {
    switch (bind) {
        case kEndLbB:      return "LB+B";
        case kEndRbB:      return "RB+B";
        case kEndBackHold: return "Hold View";
        case kEndL3B:      return "L3+B";
        case kEndDisabled: return "Off";
        case kEndLbBOrBackHold:
        default:           return "LB+B / View";
    }
}

inline const char* endSceneBindIniToken(int bind) {
    switch (bind) {
        case kEndLbB:      return "LB+B";
        case kEndRbB:      return "RB+B";
        case kEndBackHold: return "HOLD_BACK";
        case kEndL3B:      return "L3+B";
        case kEndDisabled: return "NONE";
        case kEndLbBOrBackHold:
        default:           return "LB+B_OR_BACK";
    }
}

inline int parseEndSceneBind(const std::string& raw, int fallback = kEndLbBOrBackHold) {
    std::string u;
    u.reserve(raw.size());
    for (char c : raw) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (u == "0" || u == "LB+B_OR_BACK" || u == "DEFAULT") return kEndLbBOrBackHold;
    if (u == "1" || u == "LB+B" || u == "L1+CIRCLE")      return kEndLbB;
    if (u == "2" || u == "RB+B" || u == "R1+CIRCLE")      return kEndRbB;
    if (u == "3" || u == "HOLD_BACK" || u == "HOLD_VIEW" || u == "BACK") return kEndBackHold;
    if (u == "4" || u == "L3+B" || u == "LS+B")           return kEndL3B;
    if (u == "5" || u == "NONE" || u == "OFF" || u == "DISABLED") return kEndDisabled;
    return fallback;
}

// ============================================================================
//  Speed Down / Up Preset (configurable via [Gamepad] gamepadBindSpeed)
// ============================================================================
enum SpeedBindPreset : int {
    kSpeedDpadAndTriggers = 0,  // D-Left/Right + LT/RT (default)
    kSpeedTriggersOnly    = 1,  // LT / RT
    kSpeedDpadOnly        = 2,  // D-Left / D-Right
    kSpeedBumpersOnly     = 3,  // LB / RB
    kSpeedOff             = 4,  // Disabled
    kSpeedPresetCount     = 5,
};

inline const char* speedBindLabel(int preset) {
    switch (preset) {
        case kSpeedTriggersOnly: return "LT / RT";
        case kSpeedDpadOnly:     return "D-Left / Right";
        case kSpeedBumpersOnly:  return "LB / RB";
        case kSpeedOff:          return "Off";
        case kSpeedDpadAndTriggers:
        default:                 return "D-L/R + LT/RT";
    }
}

inline const char* speedBindIniToken(int preset) {
    switch (preset) {
        case kSpeedTriggersOnly: return "TRIGGERS";
        case kSpeedDpadOnly:     return "DPAD";
        case kSpeedBumpersOnly:  return "BUMPERS";
        case kSpeedOff:          return "NONE";
        case kSpeedDpadAndTriggers:
        default:                 return "DPAD+TRIGGERS";
    }
}

inline int parseSpeedBind(const std::string& raw, int fallback = kSpeedDpadAndTriggers) {
    std::string u;
    u.reserve(raw.size());
    for (char c : raw) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (u == "0" || u == "DPAD+TRIGGERS" || u == "BOTH" || u == "DEFAULT") return kSpeedDpadAndTriggers;
    if (u == "1" || u == "TRIGGERS" || u == "LT/RT" || u == "LT+RT")       return kSpeedTriggersOnly;
    if (u == "2" || u == "DPAD" || u == "D-LEFT/RIGHT")                    return kSpeedDpadOnly;
    if (u == "3" || u == "BUMPERS" || u == "LB/RB" || u == "LB+RB")        return kSpeedBumpersOnly;
    if (u == "4" || u == "NONE" || u == "OFF" || u == "DISABLED")          return kSpeedOff;
    return fallback;
}

// ============================================================================
//  Remappable Single-Button Scene Action Bindings ([Gamepad] gamepadBind*)
// ============================================================================
enum ActionBind : int {
    kBindNone      = 0,   // Off / Unbound
    kBindDpadUp    = 1,   // D-Up
    kBindDpadDown  = 2,   // D-Down
    kBindDpadLeft  = 3,   // D-Left
    kBindDpadRight = 4,   // D-Right
    kBindA         = 5,   // A / Cross
    kBindB         = 6,   // B / Circle
    kBindX         = 7,   // X / Square
    kBindY         = 8,   // Y / Triangle
    kBindLB        = 9,   // LB / L1
    kBindRB        = 10,  // RB / R1
    kBindLT        = 11,  // LT / L2
    kBindRT        = 12,  // RT / R2
    kBindL3        = 13,  // L3 / LS
    kBindR3        = 14,  // R3 / RS
    kBindBack      = 15,  // View / Back
    kBindCount     = 16,
};

inline const char* actionBindLabel(int bind) {
    switch (bind) {
        case kBindDpadUp:    return "D-Up";
        case kBindDpadDown:  return "D-Down";
        case kBindDpadLeft:  return "D-Left";
        case kBindDpadRight: return "D-Right";
        case kBindA:         return "A / Cross";
        case kBindB:         return "B / Circle";
        case kBindX:         return "X / Square";
        case kBindY:         return "Y / Triangle";
        case kBindLB:        return "LB / L1";
        case kBindRB:        return "RB / R1";
        case kBindLT:        return "LT / L2";
        case kBindRT:        return "RT / R2";
        case kBindL3:        return "L3";
        case kBindR3:        return "R3";
        case kBindBack:      return "View";
        case kBindNone:
        default:             return "Off";
    }
}

inline const char* actionBindIniToken(int bind) {
    switch (bind) {
        case kBindDpadUp:    return "DPAD_UP";
        case kBindDpadDown:  return "DPAD_DOWN";
        case kBindDpadLeft:  return "DPAD_LEFT";
        case kBindDpadRight: return "DPAD_RIGHT";
        case kBindA:         return "A";
        case kBindB:         return "B";
        case kBindX:         return "X";
        case kBindY:         return "Y";
        case kBindLB:        return "LB";
        case kBindRB:        return "RB";
        case kBindLT:        return "LT";
        case kBindRT:        return "RT";
        case kBindL3:        return "L3";
        case kBindR3:        return "R3";
        case kBindBack:      return "BACK";
        case kBindNone:
        default:             return "NONE";
    }
}

inline int parseActionBind(const std::string& raw, int fallback = kBindNone) {
    std::string u;
    u.reserve(raw.size());
    for (char c : raw) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (u == "0" || u == "NONE" || u == "OFF" || u == "DISABLED")  return kBindNone;
    if (u == "1" || u == "DPAD_UP" || u == "UP" || u == "D-UP")    return kBindDpadUp;
    if (u == "2" || u == "DPAD_DOWN" || u == "DOWN" || u == "D-DOWN") return kBindDpadDown;
    if (u == "3" || u == "DPAD_LEFT" || u == "LEFT" || u == "D-LEFT") return kBindDpadLeft;
    if (u == "4" || u == "DPAD_RIGHT" || u == "RIGHT" || u == "D-RIGHT") return kBindDpadRight;
    if (u == "5" || u == "A" || u == "CROSS")                      return kBindA;
    if (u == "6" || u == "B" || u == "CIRCLE")                     return kBindB;
    if (u == "7" || u == "X" || u == "SQUARE")                     return kBindX;
    if (u == "8" || u == "Y" || u == "TRIANGLE")                   return kBindY;
    if (u == "9" || u == "LB" || u == "L1")                        return kBindLB;
    if (u == "10" || u == "RB" || u == "R1")                       return kBindRB;
    if (u == "11" || u == "LT" || u == "L2")                       return kBindLT;
    if (u == "12" || u == "RT" || u == "R2")                       return kBindRT;
    if (u == "13" || u == "L3" || u == "LS" || u == "LEFT_THUMB")  return kBindL3;
    if (u == "14" || u == "R3" || u == "RS" || u == "RIGHT_THUMB") return kBindR3;
    if (u == "15" || u == "BACK" || u == "VIEW" || u == "SELECT")  return kBindBack;
    return fallback;
}

// ============================================================================
//  Quick-Alignment Mode While OSD Menu Is Closed ([Gamepad] gamepadQuickAlignMode)
// ============================================================================
enum QuickAlignMode : int {
    kQuickAlignOff    = 0,  // Disabled (use Alignment submenu only)
    kQuickAlignToggle = 1,  // Toggle with LB+R3 chord (default, VISF-style)
    kQuickAlignHold   = 2,  // Hold LB + sticks while menu is closed
    kQuickAlignCount  = 3,
};

inline const char* quickAlignModeLabel(int mode) {
    switch (mode) {
        case kQuickAlignOff:  return "Off";
        case kQuickAlignHold: return "Hold LB";
        case kQuickAlignToggle:
        default:              return "Toggle (LB+R3)";
    }
}

inline const char* quickAlignModeIniToken(int mode) {
    switch (mode) {
        case kQuickAlignOff:  return "OFF";
        case kQuickAlignHold: return "HOLD_LB";
        case kQuickAlignToggle:
        default:              return "TOGGLE";
    }
}

inline int parseQuickAlignMode(const std::string& raw, int fallback = kQuickAlignToggle) {
    std::string u;
    u.reserve(raw.size());
    for (char c : raw) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (u == "0" || u == "OFF" || u == "NONE" || u == "DISABLED") return kQuickAlignOff;
    if (u == "1" || u == "TOGGLE" || u == "LB+R3" || u == "DEFAULT") return kQuickAlignToggle;
    if (u == "2" || u == "HOLD" || u == "HOLD_LB" || u == "LB") return kQuickAlignHold;
    return fallback;
}

// ============================================================================
//  Align Speed Boost Modifier (Part 1: non-conflicting 3x speed while held)
//  X / Square and L3 are unused in both ALIGN_MENU and Quick-Align modes,
//  avoiding conflicts with LB (fine / Hold-QA), RB (Rot/target), A (Save),
//  B (Exit), Y (Reset), and R3 (LB+R3 Quick-Align toggle).
// ============================================================================
inline constexpr uint16_t kAlignBoostButtonMask = static_cast<uint16_t>(kBtnX | kBtnLeftThumb);
inline constexpr float    kAlignBoostMultiplier = 3.0f;
inline constexpr float    kAlignFineMultiplier  = 0.30f;

inline float computeAlignSpeedMultiplier(uint16_t heldButtons, bool allowFineLb = true) {
    if ((heldButtons & kAlignBoostButtonMask) != 0) {
        return kAlignBoostMultiplier;
    }
    if (allowFineLb && (heldButtons & kBtnLeftShoulder) != 0) {
        return kAlignFineMultiplier;
    }
    return 1.0f;
}

// ============================================================================
//  Pure Math Helpers (Deadzones & Normalization)
// ============================================================================
inline float applyStickDeadzone1D(int16_t rawVal, int deadzone) {
    const int dz = std::clamp(deadzone, 0, 30000);
    const int v  = (rawVal == -32768) ? -32767 : static_cast<int>(rawVal);
    const int av = std::abs(v);
    if (av <= dz) return 0.0f;
    const float norm = static_cast<float>(av - dz) / static_cast<float>(32767 - dz);
    return (v < 0 ? -1.0f : 1.0f) * std::clamp(norm, 0.0f, 1.0f);
}

// Radial deadzone with smooth rescaling from [dz, 32767] -> [0.0, 1.0]
inline void applyRadialDeadzone(int16_t rawX, int16_t rawY, int deadzone,
                                float& outX, float& outY) {
    const float fx = static_cast<float>(rawX == -32768 ? -32767 : static_cast<int>(rawX));
    const float fy = static_cast<float>(rawY == -32768 ? -32767 : static_cast<int>(rawY));
    const float dz = static_cast<float>(std::clamp(deadzone, 0, 30000));
    const float mag = std::sqrt(fx * fx + fy * fy);
    if (mag <= dz || mag < 1e-4f) {
        outX = 0.0f;
        outY = 0.0f;
        return;
    }
    const float clampedMag = std::min(mag, 32767.0f);
    const float scaled     = std::clamp((clampedMag - dz) / (32767.0f - dz), 0.0f, 1.0f);
    outX = (fx / mag) * scaled;
    outY = (fy / mag) * scaled;
}

inline float applyTriggerDeadzone(uint8_t rawTrigger, int threshold = kTriggerThreshold) {
    const int th = std::clamp(threshold, 0, 240);
    if (static_cast<int>(rawTrigger) <= th) return 0.0f;
    return std::clamp(static_cast<float>(static_cast<int>(rawTrigger) - th) /
                      static_cast<float>(255 - th), 0.0f, 1.0f);
}

// ============================================================================
//  Physical Sony DualSense / DualShock 4 (winmm HID) Translation & Pad Merging
// ============================================================================
// Uses standard Windows Multimedia Joystick API (winmm.dll: joyGetDevCapsW /
// joyGetPosEx) filtered strictly to physical Sony PlayStation VID 0x054C pads.
// Never reads virtual in-process GameInput keyboard-to-pad devices and avoids
// RawInput/WM_INPUT/hook APIs completely.
inline bool isSonyPlayStationPad(uint16_t vid, uint16_t pid) {
    if (vid != 0x054Cu) return false;
    switch (pid) {
        case 0x05C4u:  // DualShock 4 v1 (CUH-ZCT1)
        case 0x09CCu:  // DualShock 4 v2 (CUH-ZCT2)
        case 0x0BA0u:  // DualShock 4 USB Wireless Adaptor
        case 0x0CE6u:  // DualSense (PS5)
        case 0x0DF2u:  // DualSense Edge (PS5)
            return true;
        default:
            return false;
    }
}

struct RawWinmmJoyCaps {
    uint32_t xMin   = 0;
    uint32_t xMax   = 65535;
    uint32_t yMin   = 0;
    uint32_t yMax   = 65535;
    uint32_t zMin   = 0;
    uint32_t zMax   = 65535;
    uint32_t rMin   = 0;
    uint32_t rMax   = 65535;
    uint32_t uMin   = 0;
    uint32_t uMax   = 65535;
    uint32_t vMin   = 0;
    uint32_t vMax   = 65535;
    bool     hasZ   = true;
    bool     hasR   = true;
    bool     hasU   = true;
    bool     hasV   = true;
    bool     hasPov = true;
};

struct RawWinmmJoyState {
    uint32_t xPos    = 32768;
    uint32_t yPos    = 32768;
    uint32_t zPos    = 32768;
    uint32_t rPos    = 32768;
    uint32_t uPos    = 0;
    uint32_t vPos    = 0;
    uint32_t buttons = 0;
    uint32_t pov     = 65535;  // JOY_POVCENTERED
};

inline PadGamepad translateSonyWinmmState(const RawWinmmJoyState& st,
                                          const RawWinmmJoyCaps& caps = RawWinmmJoyCaps{}) {
    PadGamepad out{};
    uint16_t btns = 0;
    const uint32_t b = st.buttons;
    if (b & 0x0001u) btns |= kBtnX;              // Square
    if (b & 0x0002u) btns |= kBtnA;              // Cross
    if (b & 0x0004u) btns |= kBtnB;              // Circle
    if (b & 0x0008u) btns |= kBtnY;              // Triangle
    if (b & 0x0010u) btns |= kBtnLeftShoulder;   // L1
    if (b & 0x0020u) btns |= kBtnRightShoulder;  // R1
    if (b & 0x0100u) btns |= kBtnBack;           // Share / Create
    if (b & 0x0200u) btns |= kBtnStart;          // Options
    if (b & 0x0400u) btns |= kBtnLeftThumb;      // L3
    if (b & 0x0800u) btns |= kBtnRightThumb;     // R3

    // 8-way POV Hat Switch (hundredths of a degree: 0=Up, 9000=Right, 18000=Down, 27000=Left)
    if (caps.hasPov && st.pov < 36000u) {
        if (st.pov <= 6750u || st.pov >= 29250u) btns |= kBtnDpadUp;
        if (st.pov >= 2250u && st.pov <= 15750u) btns |= kBtnDpadRight;
        if (st.pov >= 11250u && st.pov <= 24750u) btns |= kBtnDpadDown;
        if (st.pov >= 20250u && st.pov <= 33750u) btns |= kBtnDpadLeft;
    }
    out.buttons = btns;

    auto normStick = [](uint32_t val, uint32_t lo, uint32_t hi, bool invert) -> int16_t {
        if (hi <= lo) return 0;
        const uint32_t c = std::clamp(val, lo, hi);
        const double   t = static_cast<double>(c - lo) / static_cast<double>(hi - lo);
        double         s = t * 2.0 - 1.0;
        if (invert) s = -s;
        return static_cast<int16_t>(std::lround(std::clamp(s, -1.0, 1.0) * 32767.0));
    };
    auto normTrig = [](uint32_t val, uint32_t lo, uint32_t hi) -> uint8_t {
        if (hi <= lo) return 0;
        const uint32_t c = std::clamp(val, lo, hi);
        const double   t = static_cast<double>(c - lo) / static_cast<double>(hi - lo);
        return static_cast<uint8_t>(std::lround(std::clamp(t, 0.0, 1.0) * 255.0));
    };

    // Windows HID->winmm Sony layout: X=LX, Y=LY(inv), Z=RX, R(Rz)=RY(inv), U(Rx)=L2, V(Ry)=R2
    out.thumbLX      = normStick(st.xPos, caps.xMin, caps.xMax, false);
    out.thumbLY      = normStick(st.yPos, caps.yMin, caps.yMax, true);
    out.thumbRX      = caps.hasZ ? normStick(st.zPos, caps.zMin, caps.zMax, false) : 0;
    out.thumbRY      = caps.hasR ? normStick(st.rPos, caps.rMin, caps.rMax, true) : 0;
    out.leftTrigger  = caps.hasU ? normTrig(st.uPos, caps.uMin, caps.uMax) : 0;
    out.rightTrigger = caps.hasV ? normTrig(st.vPos, caps.vMin, caps.vMax) : 0;

    // Digital L2/R2 fallback (bits 6 & 7) when basic Bluetooth HID omits analog U/V axes
    if ((b & 0x0040u) && out.leftTrigger <= kTriggerThreshold)  out.leftTrigger  = 255u;
    if ((b & 0x0080u) && out.rightTrigger <= kTriggerThreshold) out.rightTrigger = 255u;
    return out;
}

inline bool hasNonZeroPadInput(const PadGamepad& g) {
    return g.buttons != 0u ||
           g.leftTrigger > kTriggerThreshold ||
           g.rightTrigger > kTriggerThreshold ||
           std::abs(static_cast<int>(g.thumbLX)) > kLeftThumbDeadzone / 2 ||
           std::abs(static_cast<int>(g.thumbLY)) > kLeftThumbDeadzone / 2 ||
           std::abs(static_cast<int>(g.thumbRX)) > kRightThumbDeadzone / 2 ||
           std::abs(static_cast<int>(g.thumbRY)) > kRightThumbDeadzone / 2;
}

inline void mergePadGamepad(PadGamepad& dst, const PadGamepad& src) {
    dst.buttons      = static_cast<uint16_t>(dst.buttons | src.buttons);
    dst.leftTrigger  = std::max(dst.leftTrigger, src.leftTrigger);
    dst.rightTrigger = std::max(dst.rightTrigger, src.rightTrigger);
    if (std::abs(static_cast<int>(src.thumbLX)) > std::abs(static_cast<int>(dst.thumbLX))) dst.thumbLX = src.thumbLX;
    if (std::abs(static_cast<int>(src.thumbLY)) > std::abs(static_cast<int>(dst.thumbLY))) dst.thumbLY = src.thumbLY;
    if (std::abs(static_cast<int>(src.thumbRX)) > std::abs(static_cast<int>(dst.thumbRX))) dst.thumbRX = src.thumbRX;
    if (std::abs(static_cast<int>(src.thumbRY)) > std::abs(static_cast<int>(dst.thumbRY))) dst.thumbRY = src.thumbRY;
}

// ============================================================================
//  Analog Axes Passed to FreeCam & CamPerFrameHook
// ============================================================================
struct GamepadCamAxes {
    float moveFwd  = 0.0f;  // -1..+1 (Left Stick Y)
    float moveSide = 0.0f;  // -1..+1 (Left Stick X)
    float moveUp   = 0.0f;  // -1..+1 (RT - LT)
    float lookX    = 0.0f;  // -1..+1 (Right Stick X, positive = right)
    float lookY    = 0.0f;  // -1..+1 (Right Stick Y, positive = up)
    float fovRate  = 0.0f;  // -1..+1 (LB+LT narrow / LB+RT widen)
    float sens     = 1.0f;  // Stick sensitivity multiplier
    bool  active   = false;
};

// ============================================================================
//  Per-Tick Processed Gamepad Output
// ============================================================================
struct GamepadFrame {
    bool     connected    = false;
    bool     synthetic    = false;
    uint16_t held         = 0;
    uint16_t justPressed  = 0;  // Single-button presses (suppressed on chord tick)
    uint16_t justReleased = 0;

    // Menu chord (tap & 1.0s hold)
    bool     menuChordHeld        = false;
    bool     menuChordJustPressed = false;
    bool     menuChordTap         = false;  // Released < 1.0s without firing hold
    bool     menuChordHoldFired   = false;  // Fired once at >= 1.0s hold

    // End-scene deliberate triggers (LB+B or View/Back hold >= 0.8s)
    bool     endSceneChordPressed = false;
    bool     backHoldFired        = false;

    // Quick-Align toggle chord (LB+R3) while OSD menu is closed
    bool     quickAlignChordPressed = false;

    // UI Navigation edges (includes D-Pad + Left Stick + accelerated auto-repeat)
    bool     navUp       = false;
    bool     navDown     = false;
    bool     navLeft     = false;
    bool     navRight    = false;
    bool     ltRepeat    = false;  // Digital LT press / repeat
    bool     rtRepeat    = false;  // Digital RT press / repeat
    bool     ltJustPress = false;
    bool     rtJustPress = false;

    // Normalized analog values
    float    lx = 0.0f;
    float    ly = 0.0f;
    float    rx = 0.0f;
    float    ry = 0.0f;
    float    lt = 0.0f;
    float    rt = 0.0f;
};

inline bool isActionBindPressed(const GamepadFrame& gf, int bind) {
    switch (bind) {
        case kBindDpadUp:    return (gf.justPressed & kBtnDpadUp) != 0;
        case kBindDpadDown:  return (gf.justPressed & kBtnDpadDown) != 0;
        case kBindDpadLeft:  return (gf.justPressed & kBtnDpadLeft) != 0;
        case kBindDpadRight: return (gf.justPressed & kBtnDpadRight) != 0;
        case kBindA:         return (gf.justPressed & kBtnA) != 0;
        case kBindB:         return (gf.justPressed & kBtnB) != 0;
        case kBindX:         return (gf.justPressed & kBtnX) != 0;
        case kBindY:         return (gf.justPressed & kBtnY) != 0;
        case kBindLB:        return (gf.justPressed & kBtnLeftShoulder) != 0;
        case kBindRB:        return (gf.justPressed & kBtnRightShoulder) != 0;
        case kBindLT:        return gf.ltJustPress;
        case kBindRT:        return gf.rtJustPress;
        case kBindL3:        return (gf.justPressed & kBtnLeftThumb) != 0;
        case kBindR3:        return (gf.justPressed & kBtnRightThumb) != 0;
        case kBindBack:      return (gf.justPressed & kBtnBack) != 0;
        case kBindNone:
        default:             return false;
    }
}

inline uint16_t actionBindButtonBit(int bind) {
    switch (bind) {
        case kBindDpadUp:    return kBtnDpadUp;
        case kBindDpadDown:  return kBtnDpadDown;
        case kBindDpadLeft:  return kBtnDpadLeft;
        case kBindDpadRight: return kBtnDpadRight;
        case kBindA:         return kBtnA;
        case kBindB:         return kBtnB;
        case kBindX:         return kBtnX;
        case kBindY:         return kBtnY;
        case kBindLB:        return kBtnLeftShoulder;
        case kBindRB:        return kBtnRightShoulder;
        case kBindL3:        return kBtnLeftThumb;
        case kBindR3:        return kBtnRightThumb;
        case kBindBack:      return kBtnBack;
        default:             return 0u;
    }
}

// Bitmask of buttons that participate in any active in-scene chord or Hold-LB Quick-Align.
// Single-button actions sharing one of these buttons defer to clean tap-on-release so
// pressing LB before R3 (Toggle Quick Align) or LB+RB+LT/RT (Hold-LB Rotate) never misfires!
inline uint16_t activeSceneChordPrefixMask(int menuChord, int endSceneBind, int quickAlignMode) {
    uint16_t mask = static_cast<uint16_t>(menuChordMask(menuChord) | endSceneChordMask(endSceneBind));
    if (quickAlignMode == kQuickAlignToggle) {
        mask = static_cast<uint16_t>(mask | kBtnLeftShoulder | kBtnRightThumb);
    } else if (quickAlignMode == kQuickAlignHold) {
        mask = static_cast<uint16_t>(mask | kBtnLeftShoulder | kBtnRightShoulder);
    }
    return mask;
}

// Tracks Hold-LB Quick-Align engagement and prevents LB+RB+LT/RT rotation from opening the menu.
struct QuickAlignHoldState {
    uint64_t lbDownMs       = 0;
    uint64_t chordDownMs    = 0;
    bool     holdLocked     = false;
    bool     chordConsumed  = false;

    void reset() {
        lbDownMs      = 0;
        chordDownMs   = 0;
        holdLocked    = false;
        chordConsumed = false;
    }

    // Call each tick while inScene && !menuOpen && !inFreeCam && quickAlignMode == kQuickAlignHold.
    // Returns true if menu-open chord should be suppressed for Quick-Align this tick.
    bool update(const GamepadFrame& gf, uint64_t nowMs, int menuChord, bool& outAllowDeferredMenuTap) {
        outAllowDeferredMenuTap = false;
        const bool lbHeld = (gf.held & kBtnLeftShoulder) != 0;
        const bool rbHeld = (gf.held & kBtnRightShoulder) != 0;
        const bool stickOrTrig = (std::fabs(gf.lx) > 0.12f || std::fabs(gf.ly) > 0.12f ||
                                  std::fabs(gf.rx) > 0.12f || std::fabs(gf.ry) > 0.12f ||
                                  gf.lt > 0.08f || gf.rt > 0.08f);
        const bool dpadLR = ((gf.held & (kBtnDpadLeft | kBtnDpadRight)) != 0);

        if (menuChord == kChordLbRb) {
            if (gf.menuChordJustPressed) {
                chordDownMs = nowMs;
            }
            if (lbHeld && (stickOrTrig || dpadLR)) {
                holdLocked = true;
                if (rbHeld || gf.menuChordHeld) chordConsumed = true;
            }
            if (lbHeld) {
                if (lbDownMs == 0) lbDownMs = nowMs;
                if (!rbHeld && (nowMs - lbDownMs) >= 160ULL) {
                    holdLocked = true;
                } else if (rbHeld && chordDownMs != 0 && (nowMs - chordDownMs) >= 260ULL) {
                    // Holding LB+RB past a brief tap commits to Hold-LB rotation (LB+RB+LT/RT)
                    holdLocked    = true;
                    chordConsumed = true;
                }
            } else {
                lbDownMs   = 0;
                holdLocked = false;
            }

            if (gf.menuChordTap) {
                const bool wasQuickTap = (chordDownMs != 0) && ((nowMs - chordDownMs) < 260ULL);
                if (!holdLocked && !chordConsumed && wasQuickTap && !stickOrTrig && !dpadLR) {
                    outAllowDeferredMenuTap = true;
                }
                chordDownMs = 0;
            }
            if (!lbHeld && !rbHeld) {
                chordDownMs   = 0;
                chordConsumed = false;
            }
            return holdLocked || chordConsumed;
        }

        // Non-LB+RB menu chord: Hold-LB never conflicts with LB+RB rotation!
        chordDownMs   = 0;
        chordConsumed = false;
        if (!lbHeld) {
            lbDownMs   = 0;
            holdLocked = false;
            return false;
        }
        if (lbDownMs == 0) lbDownMs = nowMs;
        if ((nowMs - lbDownMs) >= 160ULL || stickOrTrig || dpadLR) {
            holdLocked = true;
        }
        return holdLocked;
    }
};

// Pure deterministic tap-on-release filter for single-button scene bindings (e.g. LB=CineCam, RB=FreeCam)
// that share a physical button with an active chord (LB+R3, LB+RB, LB+B, Hold-LB).
struct SceneChordTapFilter {
    static constexpr uint64_t kMaxTapMs = 260ULL;
    uint16_t trackingMask = 0u;
    uint16_t dirtyMask    = 0u;
    uint64_t downMs[16]{};

    void reset() {
        trackingMask = 0u;
        dirtyMask    = 0u;
        for (int i = 0; i < 16; ++i) downMs[i] = 0ULL;
    }

    // Marks currently held/tracked buttons dirty (e.g., when a chord fires or Quick Align engages).
    void markAllDirty(uint16_t mask = 0xFFFFu) {
        dirtyMask = static_cast<uint16_t>(dirtyMask | (trackingMask & mask));
    }

    // Advances tap state and returns the bitmask of buttons that completed a clean short tap this frame.
    uint16_t update(const GamepadFrame& gf, uint64_t nowMs, uint16_t prefixMask,
                    bool chordOrQaActive, bool analogMoved) {
        uint16_t cleanTaps = 0u;
        const uint16_t cur  = gf.held;
        const uint16_t prev = trackingMask;

        // Newly pressed buttons inside prefixMask begin tap tracking
        const uint16_t newlyPressed = static_cast<uint16_t>((cur & prefixMask) & ~prev);
        for (int b = 0; b < 16; ++b) {
            const uint16_t bit = static_cast<uint16_t>(1u << b);
            if (newlyPressed & bit) {
                downMs[b] = nowMs;
                dirtyMask = static_cast<uint16_t>(dirtyMask & ~bit);
            }
        }
        trackingMask = static_cast<uint16_t>((trackingMask | newlyPressed));

        // If any chord fired, QA engaged, multiple buttons held simultaneously, or analog moved while held,
        // mark all tracked buttons dirty so release never triggers a stale single-button bind!
        const bool multiBtn = (cur & static_cast<uint16_t>(cur - 1u)) != 0u;
        if (chordOrQaActive || gf.menuChordHeld || gf.menuChordJustPressed || gf.menuChordTap ||
            gf.endSceneChordPressed || gf.quickAlignChordPressed || multiBtn || analogMoved) {
            dirtyMask = static_cast<uint16_t>(dirtyMask | (trackingMask & cur));
        }

        // Released tracked buttons fire a clean tap iff short & never dirtied
        const uint16_t released = static_cast<uint16_t>(trackingMask & ~cur);
        for (int b = 0; b < 16; ++b) {
            const uint16_t bit = static_cast<uint16_t>(1u << b);
            if (!(released & bit)) continue;
            const bool wasDirty = (dirtyMask & bit) != 0u;
            const bool shortTap = (downMs[b] != 0ULL) && ((nowMs - downMs[b]) <= kMaxTapMs);
            if (!wasDirty && shortTap && !chordOrQaActive && !gf.menuChordTap) {
                cleanTaps = static_cast<uint16_t>(cleanTaps | bit);
            }
            trackingMask = static_cast<uint16_t>(trackingMask & ~bit);
            dirtyMask    = static_cast<uint16_t>(dirtyMask & ~bit);
            downMs[b]    = 0ULL;
        }
        return cleanTaps;
    }

    // Evaluates a single-button ActionBind: uses clean tap-on-release if its button is in prefixMask,
    // otherwise falls back to immediate justPressed edge with zero latency.
    static bool isActionTriggered(const GamepadFrame& gf, int bind, uint16_t prefixMask, uint16_t cleanTaps) {
        const uint16_t bit = actionBindButtonBit(bind);
        if (bit != 0u && (prefixMask & bit) != 0u) {
            return (cleanTaps & bit) != 0u;
        }
        return isActionBindPressed(gf, bind);
    }
};

inline bool isSpeedDownPressed(const GamepadFrame& gf, int preset, bool inFreeCam) {
    switch (preset) {
        case kSpeedDpadAndTriggers:
            return ((gf.justPressed & kBtnDpadLeft) != 0) || (!inFreeCam && gf.ltJustPress);
        case kSpeedTriggersOnly:
            return !inFreeCam && gf.ltJustPress;
        case kSpeedDpadOnly:
            return (gf.justPressed & kBtnDpadLeft) != 0;
        case kSpeedBumpersOnly:
            return !inFreeCam && ((gf.justPressed & kBtnLeftShoulder) != 0);
        case kSpeedOff:
        default:
            return false;
    }
}

inline bool isSpeedUpPressed(const GamepadFrame& gf, int preset, bool inFreeCam) {
    switch (preset) {
        case kSpeedDpadAndTriggers:
            return ((gf.justPressed & kBtnDpadRight) != 0) || (!inFreeCam && gf.rtJustPress);
        case kSpeedTriggersOnly:
            return !inFreeCam && gf.rtJustPress;
        case kSpeedDpadOnly:
            return (gf.justPressed & kBtnDpadRight) != 0;
        case kSpeedBumpersOnly:
            return !inFreeCam && ((gf.justPressed & kBtnRightShoulder) != 0);
        case kSpeedOff:
        default:
            return false;
    }
}

// ============================================================================
//  Synthetic Injection JSON Parser (flat, zero-dependency, fail-safe)
// ============================================================================
struct SyntheticCommand {
    uint64_t   seq        = 0;
    PadGamepad gamepad{};
    uint64_t   durationMs = 250;
    bool       clear      = false;
    bool       valid      = false;
};

inline uint16_t parseButtonToken(const std::string& tok) {
    std::string u;
    u.reserve(tok.size());
    for (char c : tok) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (u == "A" || u == "CROSS")                    return kBtnA;
    if (u == "B" || u == "CIRCLE")                   return kBtnB;
    if (u == "X" || u == "SQUARE")                   return kBtnX;
    if (u == "Y" || u == "TRIANGLE")                 return kBtnY;
    if (u == "LB" || u == "L1" || u == "LEFT_SHOULDER")  return kBtnLeftShoulder;
    if (u == "RB" || u == "R1" || u == "RIGHT_SHOULDER") return kBtnRightShoulder;
    if (u == "BACK" || u == "VIEW" || u == "SELECT") return kBtnBack;
    if (u == "START" || u == "MENU")                 return kBtnStart;
    if (u == "LS" || u == "L3" || u == "LEFT_THUMB") return kBtnLeftThumb;
    if (u == "RS" || u == "R3" || u == "RIGHT_THUMB")return kBtnRightThumb;
    if (u == "DPAD_UP" || u == "UP")                 return kBtnDpadUp;
    if (u == "DPAD_DOWN" || u == "DOWN")             return kBtnDpadDown;
    if (u == "DPAD_LEFT" || u == "LEFT")             return kBtnDpadLeft;
    if (u == "DPAD_RIGHT" || u == "RIGHT")           return kBtnDpadRight;
    return 0;
}

inline SyntheticCommand parseSyntheticJson(const std::string& text) {
    SyntheticCommand out{};
    if (text.empty() || text.find('{') == std::string::npos) return out;

    auto findKey = [&](const char* key) -> size_t {
        const std::string needle = std::string("\"") + key + "\"";
        const size_t pos = text.find(needle);
        if (pos == std::string::npos) return std::string::npos;
        const size_t colon = text.find(':', pos + needle.size());
        if (colon == std::string::npos) return std::string::npos;
        size_t v = colon + 1;
        while (v < text.size() && std::isspace(static_cast<unsigned char>(text[v]))) ++v;
        return (v < text.size()) ? v : std::string::npos;
    };

    auto readDouble = [&](const char* key, double fallback, bool& found) -> double {
        found = false;
        const size_t v = findKey(key);
        if (v == std::string::npos) return fallback;
        char* end = nullptr;
        const double val = std::strtod(text.c_str() + v, &end);
        if (end == text.c_str() + v || !std::isfinite(val)) return fallback;
        found = true;
        return val;
    };

    bool f = false;
    const double seqD = readDouble("seq", 0.0, f);
    if (f && seqD >= 0.0) out.seq = static_cast<uint64_t>(seqD);

    const double durD = readDouble("duration_ms", 250.0, f);
    if (f) out.durationMs = static_cast<uint64_t>(std::clamp(durD, 16.0, 5000.0));

    // Check "clear": true
    {
        const size_t cv = findKey("clear");
        if (cv != std::string::npos && text.compare(cv, 4, "true") == 0) {
            out.clear = true;
            out.valid = true;
            return out;
        }
    }

    // Parse "buttons_mask" (integer)
    const double maskD = readDouble("buttons_mask", 0.0, f);
    if (f && maskD >= 0.0) {
        out.gamepad.buttons |= static_cast<uint16_t>(static_cast<uint32_t>(maskD) & 0xFFFFu);
    }

    // Parse "buttons": ["LB", "RB", ...]
    {
        const size_t bv = findKey("buttons");
        if (bv != std::string::npos && text[bv] == '[') {
            const size_t bend = text.find(']', bv);
            if (bend != std::string::npos) {
                size_t p = bv + 1;
                while (p < bend) {
                    const size_t q1 = text.find('"', p);
                    if (q1 == std::string::npos || q1 >= bend) break;
                    const size_t q2 = text.find('"', q1 + 1);
                    if (q2 == std::string::npos || q2 >= bend) break;
                    out.gamepad.buttons |= parseButtonToken(text.substr(q1 + 1, q2 - q1 - 1));
                    p = q2 + 1;
                }
            }
        }
    }

    auto readStick = [&](const char* key) -> int16_t {
        bool ok = false;
        const double v = readDouble(key, 0.0, ok);
        if (!ok) return 0;
        // Accept normalized [-1.0, 1.0] or raw [-32767, 32767]
        if (std::fabs(v) <= 1.0001) {
            return static_cast<int16_t>(std::lround(std::clamp(v, -1.0, 1.0) * 32767.0));
        }
        return static_cast<int16_t>(std::clamp(std::lround(v), -32767L, 32767L));
    };

    auto readTrigger = [&](const char* key) -> uint8_t {
        bool ok = false;
        const double v = readDouble(key, 0.0, ok);
        if (!ok || v <= 0.0) return 0;
        if (v <= 1.0001) {
            return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0));
        }
        return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    };

    out.gamepad.thumbLX      = readStick("lx");
    out.gamepad.thumbLY      = readStick("ly");
    out.gamepad.thumbRX      = readStick("rx");
    out.gamepad.thumbRY      = readStick("ry");
    out.gamepad.leftTrigger  = readTrigger("lt");
    out.gamepad.rightTrigger = readTrigger("rt");
    out.valid                = true;
    return out;
}

// ============================================================================
//  GamepadController — Dynamic XInput + ViceHook + Synthetic Engine
// ============================================================================
class GamepadController {
public:
    using LogFn = void (*)(const char*);

    // Auto-repeat timings (ms)
    static constexpr uint64_t kRepeatInitialMs = 320ULL;
    static constexpr uint64_t kRepeatSlowMs    = 110ULL;
    static constexpr uint64_t kRepeatMedMs     = 65ULL;
    static constexpr uint64_t kRepeatFastMs    = 35ULL;
    static constexpr uint64_t kChordHoldMs     = 1000ULL;
    static constexpr uint64_t kBackHoldMs      = 800ULL;

    GamepadController() = default;
    ~GamepadController() { shutdown(); }

    GamepadController(const GamepadController&)            = delete;
    GamepadController& operator=(const GamepadController&) = delete;

    // Initializes dynamic XInput + optional ViceHook pad bindings + inject file path.
    bool init(const std::string& injectFilePath = {}, LogFn logCb = nullptr) {
        injectPath_ = injectFilePath;
        logCb_      = logCb;
        resetState();

#if !defined(OSTIM_GAMEPAD_TEST_ONLY) && !defined(OSTIM_PENGVIN)
        // Load XInput dynamically: xinput1_4 -> xinput1_3 -> xinput9_1_0
        static const char* const kDlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
        for (const char* name : kDlls) {
            HMODULE m = LoadLibraryA(name);
            if (!m) continue;
            auto fn = reinterpret_cast<XInputGetStateFn>(GetProcAddress(m, "XInputGetState"));
            if (fn) {
                xinputMod_      = m;
                xinputGetState_ = fn;
                xinputDllName_  = name;
                break;
            }
            FreeLibrary(m);
        }

        // Optional ViceHook 0.3.3+ dynamic exports (SDL3/PlayStation pad + pad nav blocker)
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        if (vh) {
            vhGetPadState_    = reinterpret_cast<VhGetPadStateFn>(GetProcAddress(vh, "getPadState"));
            vhBlockGameInput_ = reinterpret_cast<VhBlockGameInputFn>(GetProcAddress(vh, "blockGameInput"));
        }

        if (logCb_) {
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                          "Gamepad init: xinput=%s vhPad=%d vhBlock=%d inject='%s'",
                          xinputDllName_.empty() ? "none" : xinputDllName_.c_str(),
                          vhGetPadState_ ? 1 : 0,
                          vhBlockGameInput_ ? 1 : 0,
                          injectPath_.empty() ? "" : injectPath_.c_str());
            logCb_(buf);
        }
#elif defined(OSTIM_PENGVIN) && !defined(OSTIM_GAMEPAD_TEST_ONLY)
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        if (vh) {
            vhGetPadState_    = reinterpret_cast<VhGetPadStateFn>(GetProcAddress(vh, "getPadState"));
            vhBlockGameInput_ = reinterpret_cast<VhBlockGameInputFn>(GetProcAddress(vh, "blockGameInput"));
        }
        if (logCb_) {
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                          "Gamepad init: pengvin vhPad=%d vhBlock=%d inject='%s'",
                          vhGetPadState_ ? 1 : 0,
                          vhBlockGameInput_ ? 1 : 0,
                          injectPath_.empty() ? "" : injectPath_.c_str());
            logCb_(buf);
        }
#endif
        return (xinputGetState_ != nullptr) || (vhGetPadState_ != nullptr) || !injectPath_.empty();
    }

    void shutdown() {
#if !defined(OSTIM_GAMEPAD_TEST_ONLY) && !defined(OSTIM_PENGVIN)
        if (xinputMod_) {
            FreeLibrary(xinputMod_);
            xinputMod_ = nullptr;
        }
        winmmJoyId_      = -1;
        winmmPid_        = 0;
        winmmNextScanMs_ = 0;
        winmmLogged_     = false;
#endif
        winmmBroken_      = false;
        xinputGetState_   = nullptr;
        vhGetPadState_    = nullptr;
        vhBlockGameInput_ = nullptr;
        xinputDllName_.clear();
        resetState();
    }

    void resetState() {
        prevButtons_       = 0;
        activeUser_        = -1;
        connected_         = false;
        syntheticActive_   = false;
        syntheticExpireMs_ = 0;
        syntheticGp_       = {};
        chordWasHeld_      = false;
        chordDownMs_       = 0;
        chordHoldFired_    = false;
        backWasHeld_       = false;
        backDownMs_        = 0;
        backHoldFired_     = false;
        ltDigital_         = false;
        rtDigital_         = false;
        stickDirMask_      = 0;
        for (int i = 0; i < kRepCount; ++i) {
            rep_[i] = RepeatSlot{};
        }
    }

    // Calls ViceHook's blockGameInput(mask) if available (1 = VH_BLOCK_KEYBOARD, 2 = VH_BLOCK_PAD_NAV, 4 = PengVIn ALL_PAD).
    void blockViceHookInput(uint32_t mask) const {
#if !defined(OSTIM_GAMEPAD_TEST_ONLY)
        if (vhBlockGameInput_ && mask != 0u) {
            vhBlockGameInput_(mask);
            if (mask & 2u) vhPadBlockThisTick_ = true;
        }
#else
        (void)mask;
#endif
    }

    // Calls ViceHook's blockGameInput(VH_BLOCK_PAD_NAV) if available.
    void blockViceHookPadNav() const {
        blockViceHookInput(2u);  // VH_BLOCK_PAD_NAV
    }

    // ---- Low-level Xbox GameInput Reading Filter (reloads safely, chains cleanly over Kerosene) ----
    // Strips face, D-pad, shoulder (LB/RB), and thumbstick-click buttons + zeros triggers/sticks in
    // IGameInputReading::GetGamepadState (vtable slot 22) so LB/RB never draw/holster weapons or rotate
    // the camera while OStim menu or Quick Align is active.
    static constexpr uint32_t kGiBtnMenuMask    = 0x00003FFCu;  // A/B/X/Y + D-pad + LB/RB + L3/R3
    static constexpr uint32_t kGiKeepMenuOpen   = ~kGiBtnMenuMask;
    static constexpr uint32_t kGiKeepQuickAlign = ~kGiBtnMenuMask;

    void suppressGameInputMenu(uint64_t durationMs) {
#if defined(OSTIM_PENGVIN) && !defined(OSTIM_GAMEPAD_TEST_ONLY)
        (void)durationMs;
        blockViceHookInput(2u | 4u);  // PENGVIN_BLOCK_PAD_NAV | PENGVIN_BLOCK_ALL_PAD
#else
        giSuppress(kGiKeepMenuOpen, durationMs, /*zeroTrigLStick=*/true, /*zeroRStick=*/true);
#endif
    }

    void suppressGameInputQuickAlign(uint64_t durationMs) {
#if defined(OSTIM_PENGVIN) && !defined(OSTIM_GAMEPAD_TEST_ONLY)
        (void)durationMs;
        blockViceHookInput(2u | 4u);  // PENGVIN_BLOCK_PAD_NAV | PENGVIN_BLOCK_ALL_PAD
#else
        giSuppress(kGiKeepQuickAlign, durationMs, /*zeroTrigLStick=*/true, /*zeroRStick=*/true);
#endif
    }

    // ---- In-Process Synthetic Injection API (unit tests & programmatic control) ----
    void injectSynthetic(const PadGamepad& gp, uint64_t durationMs, uint64_t nowMs) {
        const uint64_t clamped = std::clamp<uint64_t>(durationMs, 16ULL, 5000ULL);
        syntheticGp_       = gp;
        syntheticExpireMs_ = nowMs + clamped;
        syntheticActive_   = true;
    }

    void clearSynthetic() {
        syntheticActive_   = false;
        syntheticExpireMs_ = 0;
        syntheticGp_       = {};
    }

    bool isSyntheticActive() const { return syntheticActive_; }
    bool isConnected() const { return connected_; }
    int  activeUserIndex() const { return activeUser_; }
    const std::string& loadedXInputDll() const { return xinputDllName_; }

    // Controls optional physical Sony DS4/DualSense winmm HID polling (can be disabled via INI if DINPUT.DLL faults).
    void setWinmmSonyEnabled(bool enabled) { winmmSonyEnabled_ = enabled; }
    bool isWinmmSonyEnabled() const { return winmmSonyEnabled_; }
    bool isWinmmBroken() const { return winmmBroken_; }

    // ---- Per-Tick Poll (reads synthetic -> XInput 0..3 -> ViceHook getPadState) ----
    GamepadFrame poll(uint64_t nowMs, bool enabled, int menuChord,
                      float deadzoneScale = 1.0f, bool invertY = false,
                      int endSceneBind = kEndLbBOrBackHold) {
        vhPadBlockActive_   = vhPadBlockThisTick_;
        vhPadBlockThisTick_ = false;
        if (!enabled) {
            if (connected_ || prevButtons_ != 0) resetState();
            return GamepadFrame{};
        }

        // 1. Check optional file-drop synthetic command (throttled for zero overhead when absent)
        pollInjectFile(nowMs);

        // 2. Expire synthetic state automatically so it can NEVER stick.
        // Emit one neutral release frame on expiry so release-edge gestures (like LB+RB tap)
        // fire cleanly even when no physical controller is attached.
        bool syntheticJustExpired = false;
        if (syntheticActive_ && nowMs >= syntheticExpireMs_) {
            syntheticActive_     = false;
            syntheticGp_         = {};
            syntheticJustExpired = true;
        }

        PadGamepad gp{};
        bool hasInput    = false;
        bool isSynthetic = false;

        if (syntheticActive_) {
            gp          = syntheticGp_;
            hasInput    = true;
            isSynthetic = true;
        } else if (syntheticJustExpired) {
            gp          = {};
            hasInput    = true;
            isSynthetic = true;
        } else {
            hasInput = pollHardware(gp);
        }

        return processSample(gp, hasInput, isSynthetic, nowMs, menuChord, deadzoneScale, invertY, endSceneBind);
    }

    // Pure deterministic processing step (also callable directly from offline unit tests).
    GamepadFrame processSample(const PadGamepad& gp, bool hasInput, bool isSynthetic,
                               uint64_t nowMs, int menuChord,
                               float deadzoneScale = 1.0f, bool invertY = false,
                               int endSceneBind = kEndLbBOrBackHold) {
        GamepadFrame out{};
        out.connected = hasInput;
        out.synthetic = isSynthetic;
        connected_    = hasInput;

        if (!hasInput) {
            prevButtons_   = 0;
            chordWasHeld_  = false;
            chordHoldFired_ = false;
            backWasHeld_   = false;
            backHoldFired_ = false;
            ltDigital_     = false;
            rtDigital_     = false;
            stickDirMask_  = 0;
            for (int i = 0; i < kRepCount; ++i) rep_[i] = RepeatSlot{};
            return out;
        }

        const float dzScale = std::clamp(deadzoneScale, 0.25f, 2.0f);
        const int   leftDz  = static_cast<int>(std::lround(kLeftThumbDeadzone * dzScale));
        const int   rightDz = static_cast<int>(std::lround(kRightThumbDeadzone * dzScale));

        applyRadialDeadzone(gp.thumbLX, gp.thumbLY, leftDz, out.lx, out.ly);
        applyRadialDeadzone(gp.thumbRX, gp.thumbRY, rightDz, out.rx, out.ry);
        if (invertY) out.ry = -out.ry;
        out.lt = applyTriggerDeadzone(gp.leftTrigger, kTriggerThreshold);
        out.rt = applyTriggerDeadzone(gp.rightTrigger, kTriggerThreshold);

        const uint16_t cur = gp.buttons;
        uint16_t pressed   = static_cast<uint16_t>(cur & ~prevButtons_);
        uint16_t released  = static_cast<uint16_t>(prevButtons_ & ~cur);

        // ---- Menu Chord Detection (with single-button suppression) ----
        const uint16_t cMask   = menuChordMask(menuChord);
        const bool     cHeld   = (cMask != 0) && ((cur & cMask) == cMask);
        out.menuChordHeld      = cHeld;
        if (cHeld && !chordWasHeld_) {
            out.menuChordJustPressed = true;
            chordDownMs_             = nowMs;
            chordHoldFired_          = false;
            // Suppress individual chord buttons on the rising tick so LB+RB never fires LB/RB alone
            pressed = static_cast<uint16_t>(pressed & ~cMask);
        } else if (cHeld && chordWasHeld_) {
            if (!chordHoldFired_ && (nowMs - chordDownMs_) >= kChordHoldMs) {
                chordHoldFired_        = true;
                out.menuChordHoldFired = true;
            }
            // While chord is held, also suppress chord buttons from firing individually
            pressed = static_cast<uint16_t>(pressed & ~cMask);
        } else if (!cHeld && chordWasHeld_) {
            if (!chordHoldFired_) {
                out.menuChordTap = true;
            }
            chordHoldFired_ = false;
        }
        chordWasHeld_ = cHeld;

        // ---- End-Scene Chord (configurable: LB+B, RB+B, L3+B, or disabled) ----
        const uint16_t endMask = endSceneChordMask(endSceneBind);
        if (endMask != 0u && (cur & endMask) == endMask && ((prevButtons_ & endMask) != endMask)) {
            out.endSceneChordPressed = true;
            pressed = static_cast<uint16_t>(pressed & ~endMask);
        }

        // ---- Quick-Align Chord (LB+R3) ----
        constexpr uint16_t kQaMask = static_cast<uint16_t>(kBtnLeftShoulder | kBtnRightThumb);
        if ((cur & kQaMask) == kQaMask && ((prevButtons_ & kQaMask) != kQaMask) && !cHeld) {
            out.quickAlignChordPressed = true;
            pressed = static_cast<uint16_t>(pressed & ~kQaMask);
        }

        // ---- View/Back Hold >= 0.8s (End Scene alternative when enabled) ----
        const bool backHeld = endSceneUsesBackHold(endSceneBind) && ((cur & kBtnBack) != 0) && !cHeld;
        if (backHeld && !backWasHeld_) {
            backDownMs_    = nowMs;
            backHoldFired_ = false;
        } else if (backHeld && backWasHeld_ && !backHoldFired_ && (nowMs - backDownMs_) >= kBackHoldMs) {
            backHoldFired_    = true;
            out.backHoldFired = true;
        } else if (!backHeld) {
            backHoldFired_ = false;
        }
        backWasHeld_ = backHeld;

        // ---- Digital Trigger Hysteresis ----
        const bool prevLtDig = ltDigital_;
        const bool prevRtDig = rtDigital_;
        if (!ltDigital_ && gp.leftTrigger >= kTriggerDigitalOn) ltDigital_ = true;
        else if (ltDigital_ && gp.leftTrigger <= kTriggerDigitalOff) ltDigital_ = false;
        if (!rtDigital_ && gp.rightTrigger >= kTriggerDigitalOn) rtDigital_ = true;
        else if (rtDigital_ && gp.rightTrigger <= kTriggerDigitalOff) rtDigital_ = false;
        out.ltJustPress = ltDigital_ && !prevLtDig;
        out.rtJustPress = rtDigital_ && !prevRtDig;

        // ---- Virtual Digital Left-Stick Directions (with hysteresis) ----
        auto updateStickDir = [&](bool isPos, float axisVal, uint8_t bit) {
            const bool was = (stickDirMask_ & bit) != 0;
            const float v  = isPos ? axisVal : -axisVal;
            if (!was && v >= kStickDigitalOn)       stickDirMask_ |= bit;
            else if (was && v <= kStickDigitalOff)  stickDirMask_ &= static_cast<uint8_t>(~bit);
        };
        updateStickDir(true,  out.ly, 0x01u);  // Up
        updateStickDir(false, out.ly, 0x02u);  // Down
        updateStickDir(false, out.lx, 0x04u);  // Left
        updateStickDir(true,  out.lx, 0x08u);  // Right

        // Combine D-Pad + Left Stick for UI navigation auto-repeat
        // (Suppress D-Pad Down when it is part of an active LB+D-Pad Down chord)
        const bool dpadUp    = (cur & kBtnDpadUp) != 0;
        const bool dpadDown  = ((cur & kBtnDpadDown) != 0) && !(cHeld && (cMask & kBtnDpadDown));
        const bool dpadLeft  = (cur & kBtnDpadLeft) != 0;
        const bool dpadRight = (cur & kBtnDpadRight) != 0;

        out.navUp    = tickRepeat(kRepUp,    dpadUp    || ((stickDirMask_ & 0x01u) != 0), nowMs);
        out.navDown  = tickRepeat(kRepDown,  dpadDown  || ((stickDirMask_ & 0x02u) != 0), nowMs);
        out.navLeft  = tickRepeat(kRepLeft,  dpadLeft  || ((stickDirMask_ & 0x04u) != 0), nowMs);
        out.navRight = tickRepeat(kRepRight, dpadRight || ((stickDirMask_ & 0x08u) != 0), nowMs);
        out.ltRepeat = tickRepeat(kRepLT,    ltDigital_, nowMs);
        out.rtRepeat = tickRepeat(kRepRT,    rtDigital_, nowMs);

        out.held         = cur;
        out.justPressed  = pressed;
        out.justReleased = released;
        prevButtons_     = cur;
        return out;
    }

private:
    enum RepeatId : int {
        kRepUp = 0,
        kRepDown,
        kRepLeft,
        kRepRight,
        kRepLT,
        kRepRT,
        kRepCount
    };

    struct RepeatSlot {
        bool     held    = false;
        uint64_t downMs  = 0;
        uint64_t nextMs  = 0;
    };

    bool tickRepeat(int id, bool isHeld, uint64_t nowMs) {
        RepeatSlot& r = rep_[id];
        if (!isHeld) {
            r.held   = false;
            r.downMs = 0;
            r.nextMs = 0;
            return false;
        }
        if (!r.held) {
            r.held   = true;
            r.downMs = nowMs;
            r.nextMs = nowMs + kRepeatInitialMs;
            return true;  // rising edge fires immediately
        }
        if (nowMs >= r.nextMs) {
            const uint64_t heldFor = nowMs - r.downMs;
            const uint64_t iv = (heldFor < 700ULL) ? kRepeatSlowMs
                                                   : ((heldFor < 1500ULL) ? kRepeatMedMs : kRepeatFastMs);
            r.nextMs = nowMs + iv;
            return true;
        }
        return false;
    }

    bool pollHardware(PadGamepad& outGp) {
#if !defined(OSTIM_GAMEPAD_TEST_ONLY) && !defined(OSTIM_PENGVIN)
        PadGamepad merged{};
        bool connected = false;

        // 1. ViceHook 0.3.3+ merged pad (XInput + SDL3/PlayStation pads under larp).
        //    CRITICAL: getPadState() is NEVER blocked by blockGameInput(VH_BLOCK_PAD_NAV).
        if (vhGetPadState_) {
            PadGamepad vh{};
            if (vhGetPadState_(&vh) != 0) {
                connected = true;
                mergePadGamepad(merged, vh);
            }
        }

        // 2. Physical Sony DualSense / DualShock 4 via standard winmm joystick API (VID 0x054C).
        //    Fixes native PS5/PS4 pads on VISE 1.2.2 where compat getPadState() returns all-zeros,
        //    while NEVER reading VODKA/LARP's virtual keyboard-to-GameInput gamepad.
        //    Guarded with SEH (pollPhysicalSonyWinmmSafe) because some Larp + VISE setups fault inside DINPUT.DLL.
        PadGamepad sony{};
        if (pollPhysicalSonyWinmmSafe(sony)) {
            connected = true;
            mergePadGamepad(merged, sony);
        }

        // 3. Fallback: Dynamic XInput (VISE / older ViceHook <= 0.3.2, or when vhPad returned all-zero
        //    while ViceHook's XInput blocker is NOT active).
        if (xinputGetState_ && (!connected || (!hasNonZeroPadInput(merged) && !vhPadBlockActive_))) {
            PadState st{};
            bool gotXi = false;
            if (activeUser_ >= 0 && activeUser_ < 4) {
                if (xinputGetState_(static_cast<uint32_t>(activeUser_), &st) == 0u) {
                    gotXi = true;
                } else {
                    activeUser_ = -1;
                }
            }
            if (!gotXi) {
                for (uint32_t i = 0; i < 4; ++i) {
                    if (xinputGetState_(i, &st) == 0u) {
                        activeUser_ = static_cast<int>(i);
                        gotXi       = true;
                        break;
                    }
                }
            }
            if (gotXi) {
                connected = true;
                mergePadGamepad(merged, st.gamepad);
            }
        }

        if (connected) {
            outGp = merged;
            return true;
        }
#elif defined(OSTIM_PENGVIN) && !defined(OSTIM_GAMEPAD_TEST_ONLY)
        if (vhGetPadState_) {
            PadGamepad vh{};
            if (vhGetPadState_(&vh) != 0) {
                outGp = vh;
                return true;
            }
        }
#else
        (void)outGp;
#endif
        return false;
    }

    void pollInjectFile(uint64_t nowMs) {
        if (injectPath_.empty()) return;
        // Throttle filesystem stat to 50ms when idle, 16ms when active (near-zero overhead)
        const uint64_t interval = syntheticActive_ ? 16ULL : 50ULL;
        if (nowMs - lastFileCheckMs_ < interval) return;
        lastFileCheckMs_ = nowMs;

#if !defined(OSTIM_GAMEPAD_TEST_ONLY) && !defined(OSTIM_PENGVIN)
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExA(injectPath_.c_str(), GetFileExInfoStandard, &fad)) {
            return;
        }
        const uint64_t mtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
                               static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
        const uint32_t fsize = fad.nFileSizeLow;
        if (mtime == lastInjectMtime_ && fsize == lastInjectSize_) {
            return;
        }
        lastInjectMtime_ = mtime;
        lastInjectSize_  = fsize;
#endif

        std::ifstream f(injectPath_);
        if (!f.is_open()) return;
        std::ostringstream ss;
        ss << f.rdbuf();
        const SyntheticCommand cmd = parseSyntheticJson(ss.str());
        if (!cmd.valid) return;
        if (cmd.seq != 0 && cmd.seq == lastInjectSeq_) return;
        lastInjectSeq_ = cmd.seq;

        if (cmd.clear) {
            clearSynthetic();
            if (logCb_) logCb_("Gamepad synthetic inject: CLEAR");
        } else {
            injectSynthetic(cmd.gamepad, cmd.durationMs, nowMs);
            if (logCb_) {
                char buf[200];
                std::snprintf(buf, sizeof(buf),
                              "Gamepad synthetic inject: seq=%llu btn=0x%04X lt=%u rt=%u lx=%d ly=%d rx=%d ry=%d dur=%llums",
                              static_cast<unsigned long long>(cmd.seq),
                              static_cast<unsigned>(cmd.gamepad.buttons),
                              static_cast<unsigned>(cmd.gamepad.leftTrigger),
                              static_cast<unsigned>(cmd.gamepad.rightTrigger),
                              static_cast<int>(cmd.gamepad.thumbLX),
                              static_cast<int>(cmd.gamepad.thumbLY),
                              static_cast<int>(cmd.gamepad.thumbRX),
                              static_cast<int>(cmd.gamepad.thumbRY),
                              static_cast<unsigned long long>(cmd.durationMs));
                logCb_(buf);
            }
        }
    }

#if !defined(OSTIM_GAMEPAD_TEST_ONLY) && !defined(OSTIM_PENGVIN)
    // Persistent, reload-safe IGameInputReading::GetGamepadState (slot 22) stub ("OSTM").
    // Reuses the exact verified x64 byte sequence from Kerosene (pads.cpp) minus trigger injection,
    // keeping a 100% reload-safe stub in executable memory (never unpatched or freed).
    struct GiStubData {
        void*              orig;       // +0
        volatile ULONGLONG untilBtn;   // +8
        void*              nowFn;      // +16 GetTickCount64
        volatile uint32_t  keepMask;   // +24
        uint32_t           magic;      // +28 0x4D54534F ("OSTM")
        volatile ULONGLONG untilZeroL; // +32 zero triggers + left stick (+4..+16)
        volatile ULONGLONG untilZeroR; // +40 zero right stick (+20..+24)
    };
    static_assert(offsetof(GiStubData, orig) == 0 && offsetof(GiStubData, untilBtn) == 8 &&
                  offsetof(GiStubData, nowFn) == 16 && offsetof(GiStubData, keepMask) == 24 &&
                  offsetof(GiStubData, magic) == 28 && offsetof(GiStubData, untilZeroL) == 32 &&
                  offsetof(GiStubData, untilZeroR) == 40,
                  "GiStubData offsets must match x64 stub");
    static constexpr uint32_t kGiStubMagic        = 0x4D54534Fu;  // "OSTM"
    static constexpr uint32_t kGiKindGamepad      = 0x40000u;
    static constexpr int      kGiSlotGamepadState = 22;

    static bool giReadable(const void* p, size_t n) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!p || !VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
        return static_cast<const uint8_t*>(p) + n <= static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
    }

    static GiStubData* giFindOwnStub(void* code) {
        // Check header bytes + imm64 data pointer magic
        static constexpr uint8_t kHead[11] = {
            0x56, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xD6, 0x49, 0xBA
        };
        if (!giReadable(code, 114)) return nullptr;
        const uint8_t* c = static_cast<const uint8_t*>(code);
        if (std::memcmp(c, kHead, sizeof(kHead)) != 0) return nullptr;
        void* d = nullptr;
        std::memcpy(&d, c + 11, sizeof(d));
        if (!giReadable(d, sizeof(GiStubData))) return nullptr;
        auto* sd = static_cast<GiStubData*>(d);
        return (sd->magic == kGiStubMagic) ? sd : nullptr;
    }

    using GiCreateFn  = HRESULT(WINAPI*)(void** out);
    using GiCurrentFn = HRESULT(WINAPI*)(void* self, uint32_t kind, void* device, void** out);
    using GiReleaseFn = ULONG(WINAPI*)(void* self);

    static GiCreateFn giFindCreateInImports(uint8_t* base) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
        const DWORD imgSz = nt->OptionalHeader.SizeOfImage;
        const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (dir.VirtualAddress && dir.VirtualAddress < imgSz) {
            for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
                if (d->Name >= imgSz) break;
                if (_stricmp(reinterpret_cast<const char*>(base + d->Name), "gameinput.dll") != 0) continue;
                auto* names = d->OriginalFirstThunk ? reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk) : nullptr;
                auto* iat   = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
                for (size_t i = 0; iat[i].u1.Function; ++i) {
                    bool match = !names;
                    if (names) {
                        if (IMAGE_SNAP_BY_ORDINAL64(names[i].u1.Ordinal)) {
                            match = IMAGE_ORDINAL64(names[i].u1.Ordinal) == 1;
                        } else {
                            const auto* ibn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names[i].u1.AddressOfData);
                            match = std::strcmp(reinterpret_cast<const char*>(ibn->Name), "GameInputCreate") == 0;
                        }
                    }
                    if (match) return reinterpret_cast<GiCreateFn>(iat[i].u1.Function);
                }
                return nullptr;
            }
        }
        // Fallback when loader repoints import dir at empty sentinel (matches Larp / VISE / Kerosene)
        const auto* sec = IMAGE_FIRST_SECTION(nt);
        static const char kName[] = "GameInput.dll";
        for (WORD si = 0; si < nt->FileHeader.NumberOfSections; ++si) {
            const DWORD ch = sec[si].Characteristics;
            if ((ch & IMAGE_SCN_MEM_EXECUTE) || !(ch & IMAGE_SCN_MEM_READ) || sec[si].VirtualAddress >= imgSz) continue;
            uint8_t* lo = base + sec[si].VirtualAddress;
            const size_t len = std::min<size_t>(sec[si].Misc.VirtualSize, imgSz - sec[si].VirtualAddress);
            if (!giReadable(lo, len)) continue;
            for (size_t i = 0; i + sizeof(kName) <= len; ++i) {
                if (lo[i] != 'G' || std::memcmp(lo + i, kName, sizeof(kName)) != 0) continue;
                const DWORD nameRva = static_cast<DWORD>(lo + i - base);
                for (size_t j = 12; j + 8 <= len; j += 4) {
                    DWORD v = 0;
                    std::memcpy(&v, lo + j, 4);
                    if (v != nameRva) continue;
                    IMAGE_IMPORT_DESCRIPTOR d{};
                    std::memcpy(&d, lo + j - 12, sizeof(d));
                    if (!d.FirstThunk || d.FirstThunk >= imgSz) continue;
                    const auto* iat = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + d.FirstThunk);
                    const uintptr_t fn = static_cast<uintptr_t>(iat[0].u1.Function);
                    const uintptr_t b  = reinterpret_cast<uintptr_t>(base);
                    if (fn && (fn < b || fn >= b + imgSz) && !(fn >> 63)) {
                        return reinterpret_cast<GiCreateFn>(fn);
                    }
                    return nullptr;
                }
            }
        }
        return nullptr;
    }

    static bool giInstallStubOnReading(void* reading, std::vector<GiStubData*>& outStubs) {
        void** vt = *static_cast<void***>(reading);
        if (!vt || !giReadable(vt, (kGiSlotGamepadState + 1) * sizeof(void*))) return false;
        void* cur = vt[kGiSlotGamepadState];
        if (GiStubData* existing = giFindOwnStub(cur)) {
            for (GiStubData* s : outStubs) {
                if (s == existing) return true;
            }
            outStubs.push_back(existing);
            return true;
        }
        auto* sd = static_cast<GiStubData*>(VirtualAlloc(nullptr, sizeof(GiStubData), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!sd) return false;
        sd->orig       = cur;
        sd->untilBtn   = 0;
        sd->nowFn      = reinterpret_cast<void*>(&GetTickCount64);
        sd->keepMask   = 0xFFFFFFFFu;
        sd->magic      = kGiStubMagic;
        sd->untilZeroL = 0;
        sd->untilZeroR = 0;

        // Verified 114-byte x64 stub:
        //  [0]     56                       push rsi
        //  [1]     53                       push rbx
        //  [2]     48 83 EC 28              sub rsp, 0x28
        //  [6]     48 89 D6                 mov rsi, rdx
        //  [9]     49 BA <sd>               mov r10, sd              (imm64 @ 11)
        //  [19]    41 FF 12                 call [r10]               (orig)
        //  [22]    89 C3                    mov ebx, eax
        //  [24]    84 DB                    test bl, bl
        //  [26]    74 4C                    je done (+104 -> 104-28=76=0x4C)
        //  [28]    48 85 F6                 test rsi, rsi
        //  [31]    74 47                    je done (+104 -> 104-33=71=0x47)
        //  [33]    49 BA <sd>               mov r10, sd              (imm64 @ 35)
        //  [43]    41 FF 52 10              call [r10+0x10]          (GetTickCount64)
        //  [47]    49 BA <sd>               mov r10, sd              (imm64 @ 49)
        //  [57]    49 3B 42 08              cmp rax, [r10+0x08]      (untilBtn)
        //  [61]    73 07                    jae zL (+70 -> 70-63=7)
        //  [63]    45 8B 5A 18              mov r11d, [r10+0x18]     (keepMask)
        //  [67]    44 21 1E                 and [rsi], r11d
        // zL:
        //  [70]    49 3B 42 20              cmp rax, [r10+0x20]      (untilZeroL)
        //  [74]    73 0B                    jae zR (+87 -> 87-76=11=0x0B)
        //  [76]    45 31 DB                 xor r11d, r11d
        //  [79]    4C 89 5E 04              mov [rsi+0x04], r11      (LT, RT)
        //  [83]    4C 89 5E 0C              mov [rsi+0x0C], r11      (LX, LY)
        // zR:
        //  [87]    49 3B 42 28              cmp rax, [r10+0x28]      (untilZeroR)
        //  [91]    73 0B                    jae done (+104 -> 104-93=11=0x0B)
        //  [93]    45 31 DB                 xor r11d, r11d
        //  [96]    4C 89 5E 14              mov [rsi+0x14], r11      (RX, RY)
        //  [100]   90 90 90 90              nop x4
        // done:
        //  [104]   89 D8                    mov eax, ebx
        //  [106]   48 83 C4 28              add rsp, 0x28
        //  [110]   5B                       pop rbx
        //  [111]   5E                       pop rsi
        //  [112]   C3                       ret
        //  [113]   90                       nop
        static const uint8_t kTmpl[114] = {
            0x56, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xD6,
            0x49, 0xBA, 0,0,0,0,0,0,0,0,
            0x41, 0xFF, 0x12,
            0x89, 0xC3, 0x84, 0xDB, 0x74, 0x4C,
            0x48, 0x85, 0xF6, 0x74, 0x47,
            0x49, 0xBA, 0,0,0,0,0,0,0,0,
            0x41, 0xFF, 0x52, 0x10,
            0x49, 0xBA, 0,0,0,0,0,0,0,0,
            0x49, 0x3B, 0x42, 0x08, 0x73, 0x07,
            0x45, 0x8B, 0x5A, 0x18, 0x44, 0x21, 0x1E,
            0x49, 0x3B, 0x42, 0x20, 0x73, 0x0B,
            0x45, 0x31, 0xDB, 0x4C, 0x89, 0x5E, 0x04, 0x4C, 0x89, 0x5E, 0x0C,
            0x49, 0x3B, 0x42, 0x28, 0x73, 0x0B,
            0x45, 0x31, 0xDB, 0x4C, 0x89, 0x5E, 0x14, 0x90, 0x90, 0x90, 0x90,
            0x89, 0xD8, 0x48, 0x83, 0xC4, 0x28, 0x5B, 0x5E, 0xC3, 0x90,
        };
        auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, sizeof(kTmpl), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!code) {
            VirtualFree(sd, 0, MEM_RELEASE);
            return false;
        }
        std::memcpy(code, kTmpl, sizeof(kTmpl));
        void* pSd = sd;
        std::memcpy(code + 11, &pSd, sizeof(pSd));
        std::memcpy(code + 35, &pSd, sizeof(pSd));
        std::memcpy(code + 49, &pSd, sizeof(pSd));
        DWORD oldProt = 0;
        if (!VirtualProtect(code, sizeof(kTmpl), PAGE_EXECUTE_READ, &oldProt)) {
            VirtualFree(code, 0, MEM_RELEASE);
            VirtualFree(sd, 0, MEM_RELEASE);
            return false;
        }
        FlushInstructionCache(GetCurrentProcess(), code, sizeof(kTmpl));
        DWORD oldVt = 0;
        if (!VirtualProtect(&vt[kGiSlotGamepadState], sizeof(void*), PAGE_READWRITE, &oldVt)) {
            return false;
        }
        vt[kGiSlotGamepadState] = code;
        DWORD tmp = 0;
        VirtualProtect(&vt[kGiSlotGamepadState], sizeof(void*), oldVt, &tmp);
        outStubs.push_back(sd);
        return true;
    }

    static bool giTryInitAndHook(void*& ioInput, bool& ioUnreachable, std::vector<GiStubData*>& outStubs, bool& outDone) {
        if (outDone || ioUnreachable) return outDone;
        __try {
            if (!ioInput) {
                auto* base = static_cast<uint8_t*>(::getGameBase());
                if (!base) return false;
                GiCreateFn createFn = giFindCreateInImports(base);
                if (!createFn) {
                    ioUnreachable = true;
                    return false;
                }
                void* inp = nullptr;
                if (FAILED(createFn(&inp)) || !inp) {
                    ioUnreachable = true;
                    return false;
                }
                ioInput = inp;
            }
            void** ivt = *static_cast<void***>(ioInput);
            if (!ivt || !giReadable(ivt, 5 * sizeof(void*))) return false;
            auto getCur = reinterpret_cast<GiCurrentFn>(ivt[4]);
            void* reading = nullptr;
            if (FAILED(getCur(ioInput, kGiKindGamepad, nullptr, &reading)) || !reading) return false;
            const bool ok = giInstallStubOnReading(reading, outStubs);
            void** rvt = *static_cast<void***>(reading);
            if (rvt && giReadable(rvt, 3 * sizeof(void*))) {
                auto rel = reinterpret_cast<GiReleaseFn>(rvt[2]);
                rel(reading);
            }
            if (ok) outDone = true;
            return ok;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            ioUnreachable = true;
            return false;
        }
    }

    static RawWinmmJoyCaps extractWinmmCaps(const JOYCAPSW& jc) {
        RawWinmmJoyCaps c{};
        c.xMin   = jc.wXmin;
        c.xMax   = jc.wXmax;
        c.yMin   = jc.wYmin;
        c.yMax   = jc.wYmax;
        c.zMin   = jc.wZmin;
        c.zMax   = jc.wZmax;
        c.rMin   = jc.wRmin;
        c.rMax   = jc.wRmax;
        c.uMin   = jc.wUmin;
        c.uMax   = jc.wUmax;
        c.vMin   = jc.wVmin;
        c.vMax   = jc.wVmax;
        c.hasZ   = (jc.wCaps & JOYCAPS_HASZ) != 0u;
        c.hasR   = (jc.wCaps & JOYCAPS_HASR) != 0u;
        c.hasU   = (jc.wCaps & JOYCAPS_HASU) != 0u;
        c.hasV   = (jc.wCaps & JOYCAPS_HASV) != 0u;
        c.hasPov = (jc.wCaps & JOYCAPS_HASPOV) != 0u;
        return c;
    }

    static RawWinmmJoyState extractWinmmState(const JOYINFOEX& ji) {
        RawWinmmJoyState st{};
        st.xPos    = ji.dwXpos;
        st.yPos    = ji.dwYpos;
        st.zPos    = ji.dwZpos;
        st.rPos    = ji.dwRpos;
        st.uPos    = ji.dwUpos;
        st.vPos    = ji.dwVpos;
        st.buttons = ji.dwButtons;
        st.pov     = ji.dwPOV;
        return st;
    }

    // SEH-isolated POD wrapper around pollPhysicalSonyWinmm (zero C++ destructors inside __try).
    // Prevents startup crashes on Larp + VISE 1.2.5 where joyGetDevCapsW faults inside DINPUT.DLL.
    bool pollPhysicalSonyWinmmSafe(PadGamepad& outGp) {
        if (!winmmSonyEnabled_ || winmmBroken_) return false;
        bool faulted = false;
        bool gotPad  = false;
        __try {
            gotPad = pollPhysicalSonyWinmm(outGp);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            faulted = true;
        }
        if (faulted) {
            winmmBroken_     = true;
            winmmJoyId_      = -1;
            winmmPid_        = 0;
            winmmLogged_     = false;
            outGp            = PadGamepad{};
            if (logCb_) {
                logCb_("Gamepad WARNING: winmm joyGetDevCapsW/joyGetPosEx raised an exception (DINPUT.DLL); "
                       "disabling Sony winmm polling for this session (set [Gamepad] gamepadWinmmSony=false).");
            }
            return false;
        }
        return gotPad;
    }

    bool pollPhysicalSonyWinmm(PadGamepad& outGp) {
        if (winmmJoyId_ >= 0) {
            JOYINFOEX ji{};
            ji.dwSize  = sizeof(ji);
            ji.dwFlags = JOY_RETURNALL;
            if (joyGetPosEx(static_cast<UINT>(winmmJoyId_), &ji) == JOYERR_NOERROR) {
                outGp = translateSonyWinmmState(extractWinmmState(ji), winmmCaps_);
                return true;
            }
            // Disconnected — clear cached slot and wait for next throttled scan
            winmmJoyId_      = -1;
            winmmPid_        = 0;
            winmmLogged_     = false;
            winmmNextScanMs_ = GetTickCount64() + 2000ULL;
            return false;
        }

        const ULONGLONG tNow = GetTickCount64();
        if (tNow < winmmNextScanMs_) return false;
        winmmNextScanMs_ = tNow + 2000ULL;

        const UINT nDevs = std::min<UINT>(joyGetNumDevs(), 16u);
        for (UINT id = 0; id < nDevs; ++id) {
            JOYCAPSW jc{};
            if (joyGetDevCapsW(id, &jc, sizeof(jc)) != JOYERR_NOERROR) continue;
            if (!isSonyPlayStationPad(static_cast<uint16_t>(jc.wMid), static_cast<uint16_t>(jc.wPid))) continue;
            JOYINFOEX ji{};
            ji.dwSize  = sizeof(ji);
            ji.dwFlags = JOY_RETURNALL;
            if (joyGetPosEx(id, &ji) != JOYERR_NOERROR) continue;

            winmmJoyId_ = static_cast<int>(id);
            winmmPid_   = static_cast<uint16_t>(jc.wPid);
            winmmCaps_  = extractWinmmCaps(jc);
            outGp       = translateSonyWinmmState(extractWinmmState(ji), winmmCaps_);
            if (!winmmLogged_) {
                winmmLogged_ = true;
                if (logCb_) {
                    char buf[160];
                    std::snprintf(buf, sizeof(buf),
                                  "Gamepad input: physical Sony HID pad active (winmm vid=0x054C pid=0x%04X id=%u)",
                                  static_cast<unsigned>(winmmPid_), static_cast<unsigned>(id));
                    logCb_(buf);
                }
            }
            return true;
        }
        return false;
    }

    void giSuppress(uint32_t keepMask, uint64_t durationMs, bool zeroTrigLStick, bool zeroRStick) {
        if (!giHookDone_ && !giUnreachable_) {
            const ULONGLONG tNow = GetTickCount64();
            if (tNow >= giNextAttemptMs_) {
                giNextAttemptMs_ = tNow + 1000ULL;
                if (giTryInitAndHook(giInput_, giUnreachable_, giStubs_, giHookDone_)) {
                    if (logCb_) logCb_("GameInput pad filter hooked (slot 22, reload-safe, chained)");
                }
            }
        }
        if (giStubs_.empty()) return;
        const ULONGLONG until = GetTickCount64() + durationMs;
        for (GiStubData* sd : giStubs_) {
            sd->keepMask = keepMask;
            sd->untilBtn = until;
            if (zeroTrigLStick) sd->untilZeroL = until;
            if (zeroRStick)     sd->untilZeroR = until;
        }
    }

    using XInputGetStateFn   = uint32_t(__stdcall*)(uint32_t, PadState*);
    using VhGetPadStateFn    = int(__cdecl*)(PadGamepad*);
    using VhBlockGameInputFn = void(__cdecl*)(uint32_t);

    HMODULE                 xinputMod_        = nullptr;
    XInputGetStateFn        xinputGetState_   = nullptr;
    VhGetPadStateFn         vhGetPadState_    = nullptr;
    VhBlockGameInputFn      vhBlockGameInput_ = nullptr;
    uint64_t                lastInjectMtime_  = 0;
    uint32_t                lastInjectSize_   = 0;
    void*                   giInput_          = nullptr;
    bool                    giUnreachable_    = false;
    bool                    giHookDone_       = false;
    ULONGLONG               giNextAttemptMs_  = 0;
    std::vector<GiStubData*> giStubs_;
    int                     winmmJoyId_       = -1;
    uint16_t                winmmPid_         = 0;
    RawWinmmJoyCaps         winmmCaps_{};
    ULONGLONG               winmmNextScanMs_  = 0;
    bool                    winmmLogged_      = false;
#elif defined(OSTIM_PENGVIN) && !defined(OSTIM_GAMEPAD_TEST_ONLY)
    using VhGetPadStateFn    = int(__cdecl*)(PadGamepad*);
    using VhBlockGameInputFn = void(__cdecl*)(uint32_t);
    void giSuppress(uint32_t, uint64_t, bool, bool) {}
    void*              xinputGetState_   = nullptr;
    VhGetPadStateFn    vhGetPadState_    = nullptr;
    VhBlockGameInputFn vhBlockGameInput_ = nullptr;
#else
    void giSuppress(uint32_t, uint64_t, bool, bool) {}
    void*              xinputGetState_   = nullptr;
    void*              vhGetPadState_    = nullptr;
    void*              vhBlockGameInput_ = nullptr;
#endif

    mutable bool vhPadBlockThisTick_ = false;
    bool         vhPadBlockActive_   = false;
    bool         winmmSonyEnabled_   = true;
    bool         winmmBroken_        = false;

    std::string xinputDllName_;
    std::string injectPath_;
    LogFn       logCb_             = nullptr;
    uint64_t    lastFileCheckMs_   = 0;
    uint64_t    lastInjectSeq_     = 0;

    int         activeUser_        = -1;
    bool        connected_         = false;
    uint16_t    prevButtons_       = 0;

    bool        syntheticActive_   = false;
    uint64_t    syntheticExpireMs_ = 0;
    PadGamepad  syntheticGp_{};

    bool        chordWasHeld_      = false;
    uint64_t    chordDownMs_       = 0;
    bool        chordHoldFired_    = false;

    bool        backWasHeld_       = false;
    uint64_t    backDownMs_        = 0;
    bool        backHoldFired_     = false;

    bool        ltDigital_         = false;
    bool        rtDigital_         = false;
    uint8_t     stickDirMask_      = 0;
    RepeatSlot  rep_[kRepCount]{};
};

}  // namespace ostim::gamepad
