// src/native_prompt.h — Native GTA VI HUD::_UI_PROMPT_* Instant Invite interaction prompt.
// Pure preset table & state machine compile cleanly in standalone unit tests and on PengVIn;
// define OSTIM_NATIVE_PROMPT_RUNTIME (after natives.h & phone_ui_hooks.h) to enable the live controller.

#ifndef OSTIM_NATIVE_PROMPT_CORE_INCLUDED
#define OSTIM_NATIVE_PROMPT_CORE_INCLUDED

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace ostim::native_prompt {

// ============================================================================
//  Verified GTA VI 1.0.2.1 Native Control Action Presets (lowercase joaat)
//  Every preset is verified ACTIVE in GTA VI's CControl while RMB/LT interactive
//  NPC focus is held (unlike INPUT_CONTEXT / INPUT_SPECIAL_ABILITY_ACTION /
//  INPUT_LOOK_BEHIND, which GTA VI masks out when LT focus is held!), renders
//  crisp native KB+M keycaps + Xbox controller glyphs, fires _UI_PROMPT_IS_JUST_PRESSED
//  reliably on real keypresses/gamepad buttons, and is conflict-free with Greet
//  (A / Shift+Enter, INPUT_INTERACT_LOCKON_POS) and Antagonize (X / Space,
//  INPUT_INTERACT_LOCKON_NEG).
// ============================================================================
struct NativePromptActionPreset {
    uint32_t    controlHash;   // lowercase joaat("INPUT_...") resolved by 0x00B1B050
    const char* iniToken;      // stable INI identifier
    const char* displayLabel;  // concise human label shown in Keybinds / Settings
    const char* inputName;     // canonical rage::InputType name
};

static constexpr int kPresetCount = 5;

inline constexpr NativePromptActionPreset kPresets[kPresetCount] = {
    {0x6D1319BEu, "DPAD_RIGHT", "D-Right / E", "INPUT_SHOP_SELL"},
    {0xD51B784Fu, "Y",          "Y / F",       "INPUT_CONTEXT_Y"},
    {0x0EA7F792u, "RB",         "RB / Q",      "INPUT_INTERACT_RB"},
    {0xF19BE385u, "DPAD_LEFT",  "D-Left",      "INPUT_CONTEXT_SECONDARY"},
    {0x84543902u, "DPAD_DOWN",  "D-Down",      "INPUT_INTERACT_OPTION2"},
};

inline constexpr int presetCount() { return kPresetCount; }

inline int clampPresetIndex(int idx) {
    if (idx < 0) return 0;
    if (idx >= kPresetCount) return kPresetCount - 1;
    return idx;
}

inline const NativePromptActionPreset& presetByIndex(int idx) {
    return kPresets[clampPresetIndex(idx)];
}

inline uint32_t controlHashForPreset(int idx) {
    return presetByIndex(idx).controlHash;
}

inline const char* presetLabel(int idx) {
    return presetByIndex(idx).displayLabel;
}

inline const char* presetIniToken(int idx) {
    return presetByIndex(idx).iniToken;
}

inline int parsePresetIniToken(const std::string& raw, int fallback = 0) {
    size_t a = 0;
    while (a < raw.size() && std::isspace(static_cast<unsigned char>(raw[a]))) ++a;
    size_t b = raw.size();
    while (b > a && std::isspace(static_cast<unsigned char>(raw[b - 1]))) --b;
    std::string t = raw.substr(a, b - a);
    const size_t hashPos = t.find('#');
    if (hashPos != std::string::npos) t = t.substr(0, hashPos);
    const size_t semiPos = t.find(';');
    if (semiPos != std::string::npos) t = t.substr(0, semiPos);
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
    if (t.empty()) return clampPresetIndex(fallback);

    std::string u;
    u.reserve(t.size());
    for (char c : t) u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));

    for (int i = 0; i < kPresetCount; ++i) {
        if (u == kPresets[i].iniToken || u == kPresets[i].inputName) return i;
    }
    if (u == "E" || u == "RIGHT" || u == "DPADRIGHT" || u == "D-RIGHT" || u == "INPUT_CONTEXT") return 0;
    if (u == "F" || u == "TRIANGLE" || u == "RUP")                                              return 1;
    if (u == "Q" || u == "R1" || u == "INPUT_SPECIAL_ABILITY_ACTION")                           return 2;
    if (u == "LEFT" || u == "DPADLEFT" || u == "D-LEFT")                                        return 3;
    if (u == "DOWN" || u == "DPADDOWN" || u == "D-DOWN")                                        return 4;

    // Optional integer index ("0".."4")
    char* end = nullptr;
    const long v = std::strtol(u.c_str(), &end, 10);
    if (end != u.c_str() && *end == '\0' && v >= 0 && v < kPresetCount) {
        return static_cast<int>(v);
    }
    return clampPresetIndex(fallback);
}

// ============================================================================
//  Pure Deterministic Lifecycle / Rebind / Debounce State Machine (Unit-Testable)
// ============================================================================
struct NativePromptDecision {
    bool needRebuild     = false;  // delete old prompt & re-register with new control action
    bool needRefreshText = false;  // re-apply UI_PROMPT_SET_TEXT (e.g. after language change)
    bool wantVisible     = false;
    bool wantEnabled     = false;
    bool triggerInvite   = false;
};

class NativeInvitePromptLogic {
public:
    static constexpr uint64_t kTriggerCooldownMs = 750ULL;

    void reset() {
        registeredActionIdx_ = -1;
        visible_             = false;
        enabled_             = false;
        textDirty_           = false;
        releaseArmed_        = false;
        cooldownUntilMs_     = 0;
    }

    void markTextDirty() { textDirty_ = true; }
    void setRegisteredAction(int actionIdx) {
        registeredActionIdx_ = clampPresetIndex(actionIdx);
        visible_             = false;
        enabled_             = false;
        textDirty_           = false;
        releaseArmed_        = false;
    }
    void markUnregistered() {
        registeredActionIdx_ = -1;
        visible_             = false;
        enabled_             = false;
        releaseArmed_        = false;
    }

    int  registeredAction() const { return registeredActionIdx_; }
    bool isVisible() const        { return visible_; }
    bool isEnabled() const        { return enabled_; }
    bool isReleaseArmed() const   { return releaseArmed_; }

    NativePromptDecision evaluate(bool featureEnabled,
                                  int desiredActionIdx,
                                  bool eligibleTarget,
                                  bool isPressed,
                                  bool isJustPressed,
                                  uint64_t nowMs) {
        NativePromptDecision d{};
        const int clamped = clampPresetIndex(desiredActionIdx);
        const bool show = featureEnabled && eligibleTarget;

        // If the configured control action changed while a prompt is registered, rebuild immediately.
        if (registeredActionIdx_ >= 0 && registeredActionIdx_ != clamped) {
            d.needRebuild = true;
            d.wantVisible = show;
            d.wantEnabled = show;
            releaseArmed_ = false;
            return d;
        }

        // Lazy-create when first shown (or when already hidden -> no rebuild needed until shown).
        if (registeredActionIdx_ < 0) {
            if (!show) {
                visible_      = false;
                enabled_      = false;
                releaseArmed_ = false;
                return d;
            }
            d.needRebuild = true;
            d.wantVisible = true;
            d.wantEnabled = true;
            releaseArmed_ = false;
            return d;
        }

        if (textDirty_) {
            d.needRefreshText = true;
            textDirty_        = false;
        }

        d.wantVisible = show;
        d.wantEnabled = show;

        if (!show) {
            visible_      = false;
            enabled_      = false;
            releaseArmed_ = false;
            return d;
        }

        const bool wasShown = visible_ && enabled_;
        visible_ = true;
        enabled_ = true;

        // Release-arm: if the button was already held when the prompt first appeared,
        // require a release before arming so stray holds cannot accidentally trigger.
        if (!wasShown) {
            releaseArmed_ = !isPressed;
            return d;
        }

        if (!releaseArmed_) {
            if (!isPressed) releaseArmed_ = true;
            return d;
        }

        if (isJustPressed && nowMs >= cooldownUntilMs_) {
            d.triggerInvite  = true;
            cooldownUntilMs_ = nowMs + kTriggerCooldownMs;
            releaseArmed_    = false;  // require release before any subsequent trigger
        }
        return d;
    }

private:
    int      registeredActionIdx_ = -1;
    bool     visible_             = false;
    bool     enabled_             = false;
    bool     textDirty_           = false;
    bool     releaseArmed_        = false;
    uint64_t cooldownUntilMs_     = 0;
};

}  // namespace ostim::native_prompt
#endif  // OSTIM_NATIVE_PROMPT_CORE_INCLUDED

// ============================================================================
//  Live GTA VI 1.0.2.1 HUD::_UI_PROMPT_* Runtime Controller (scriptMain fiber)
// ============================================================================
#if defined(OSTIM_NATIVE_PROMPT_RUNTIME) && !defined(OSTIM_NATIVE_PROMPT_RUNTIME_INCLUDED) && !defined(OSTIM_PENGVIN)
#define OSTIM_NATIVE_PROMPT_RUNTIME_INCLUDED

namespace ostim::native_prompt {

class NativeInvitePromptController {
public:
    using LogFn = void (*)(const char*);
    static constexpr const char* kHandleEnvVar = "__OSTIMGTA_NATIVE_PROMPT_HANDLE";

    // Must run once on scriptMain startup: cleans up any lingering prompt handle
    // left over from a prior ViceHook Insert hot-reload (when DllMain cannot invoke natives).
    void init(LogFn log) {
        log_ = log;
        logic_.reset();
        handle_      = 0;
        lastVisible_ = false;
        lastEnabled_ = false;
        lastGroupId_ = 0u;
        supported_   = nat::uiPromptSupported();
        groupApiOk_  = addr::g_resolution.isKnownLayout() && addr::g_resolution.featureOk(addr::kPromptGroup);

        char envBuf[32] = {};
        if (GetEnvironmentVariableA(kHandleEnvVar, envBuf, sizeof(envBuf)) > 0 && envBuf[0] != '\0') {
            const int stale = std::atoi(envBuf);
            if (stale != 0 && supported_ && nat::uiPromptIsValid(stale)) {
                nat::uiPromptSetVisible(stale, false);
                nat::uiPromptSetEnabled(stale, false);
                nat::uiPromptDelete(stale);
                logf("[OStimGTA] native_prompt: cleaned up stale pre-reload prompt handle=%d", stale);
            }
            SetEnvironmentVariableA(kHandleEnvVar, "0");
        }
        logf("[OStimGTA] native_prompt: initialized (supported=%d locTextHook=%d groupApi=%d)",
             supported_ ? 1 : 0,
             phone_ui::PhoneUiBridge::instance().isLocTextHookInstalled() ? 1 : 0,
             groupApiOk_ ? 1 : 0);
    }

    void markTextDirty() {
        logic_.markTextDirty();
    }

    // Call every frame on scriptMain fiber. Returns true when Instant Invite should fire.
    bool update(bool featureEnabled, int desiredActionIdx, bool eligibleTarget, uint64_t nowMs) {
        if (!supported_) return false;

        // If our prompt was unexpectedly invalidated by the engine (e.g. mission cleanup / save reload), drop it cleanly.
        if (handle_ != 0 && !nat::uiPromptIsValid(handle_)) {
            logf("[OStimGTA] native_prompt: handle=%d invalidated by engine; will re-register", handle_);
            handle_      = 0;
            lastVisible_ = false;
            lastEnabled_ = false;
            lastGroupId_ = 0u;
            logic_.markUnregistered();
            SetEnvironmentVariableA(kHandleEnvVar, "0");
        }

        // Poll current press state ONLY while currently registered & visible & enabled.
        // Combine HUD::_UI_PROMPT_IS_* with PAD::IS_CONTROL_* on the EXACT same native controlHash
        // so D-Pad presets (whose CUiPrompt edge bit can be missed on a frame boundary) still fire
        // reliably for both KB+M (EN/RU layouts) and controllers while strictly respecting release-arm & visibility.
        bool isPressed     = false;
        bool isJustPressed = false;
        bool uiJp          = false;
        bool padJp         = false;
        if (handle_ != 0 && lastVisible_ && lastEnabled_ && logic_.registeredAction() >= 0) {
            const uint32_t activeHash = controlHashForPreset(logic_.registeredAction());
            const bool uiPr  = nat::uiPromptIsPressed(handle_);
            uiJp             = nat::uiPromptIsJustPressed(handle_);
            const bool padPr = nat::isControlPressedHash(0, activeHash);
            padJp            = nat::isControlJustPressedHash(0, activeHash);
            isPressed        = uiPr || padPr;
            isJustPressed    = uiJp || padJp;
        }

        const NativePromptDecision d = logic_.evaluate(
            featureEnabled, desiredActionIdx, eligibleTarget, isPressed, isJustPressed, nowMs);

        if (d.needRebuild) {
            destroyPrompt();
            if (d.wantVisible) {
                if (!createPrompt(desiredActionIdx)) {
                    return false;
                }
            }
        }

        if (handle_ == 0) return false;

        if (d.needRefreshText) {
            // Clear then set hash so prompt_build_string_from_hash (0x022DB6C0) detects hash change & refreshes string.
            nat::uiPromptSetText(handle_, 0u);
            nat::uiPromptSetText(handle_, phone_ui::ui_proto::kTxtPromptInstantInvite);
            logf("[OStimGTA] native_prompt: refreshed localized text for handle=%d", handle_);
        }

        // Bind to GTA VI's active RMB/LT NPC focus group (PromptMgr+0x200 / Prompt+0xC48) so
        // PromptMgr_WriteHudDataModel (0x006FB2FB) emits our prompt right alongside Greet/Antagonize/Rob.
        // If the active group changes while already visible (e.g. 0 -> focusGroup on frame 1 or panning to
        // another NPC), briefly hide for 1 tick so PromptMgr reallocates the HUD slot with the fresh groupId.
        const uint32_t targetGroup = (d.wantVisible && groupApiOk_) ? queryActivePromptGroupSeh() : 0u;
        bool deferShowOneTick = false;
        if (targetGroup != lastGroupId_) {
            if (lastVisible_) {
                nat::uiPromptSetVisible(handle_, false);
                nat::uiPromptSetEnabled(handle_, false);
                lastVisible_ = false;
                lastEnabled_ = false;
                deferShowOneTick = d.wantVisible;
            }
            applyPromptGroupSeh(targetGroup);
        }

        const bool wantVisNow = d.wantVisible && !deferShowOneTick;
        const bool wantEnNow  = d.wantEnabled && !deferShowOneTick;
        if (wantVisNow != lastVisible_) {
            nat::uiPromptSetVisible(handle_, wantVisNow);
            lastVisible_ = wantVisNow;
        }
        if (wantEnNow != lastEnabled_) {
            nat::uiPromptSetEnabled(handle_, wantEnNow);
            lastEnabled_ = wantEnNow;
        }

        if (d.triggerInvite) {
            const auto& preset = presetByIndex(desiredActionIdx);
            logf("[OStimGTA] native_prompt: triggered Instant Invite (handle=%d action=%s hash=0x%08X grp=0x%08X uiJp=%d padJp=%d)",
                 handle_, preset.iniToken, preset.controlHash, lastGroupId_, uiJp ? 1 : 0, padJp ? 1 : 0);
            return true;
        }
        return false;
    }

    // Must run on scriptMain exit (safe fiber context).
    void shutdown() {
        destroyPrompt();
        logic_.reset();
    }

    int  activeHandle() const { return handle_; }
    bool isSupported() const  { return supported_; }

private:
    bool createPrompt(int actionIdx) {
        const int clamped = clampPresetIndex(actionIdx);
        const auto& preset = presetByIndex(clamped);

        const int h = nat::uiPromptRegisterBegin();
        if (h == 0) {
            logf("[OStimGTA] native_prompt: _UI_PROMPT_REGISTER_BEGIN returned 0");
            return false;
        }

        const int ctrlRc = nat::uiPromptSetControlAction(h, preset.controlHash);
        nat::uiPromptSetText(h, phone_ui::ui_proto::kTxtPromptInstantInvite);
        nat::uiPromptSetStandardMode(h, false);  // 0 = standard instant press
        nat::uiPromptSetPriority(h, 4);          // idx 4 = PP_MissionCritical (3000)
        // Type bits 5 & 17 (0x20020) match engine focus-group prompts so EvalDisableReason (0x006FA59B)
        // never disables with dis=13 while GTA VI's RMB/LT NPC focus group is active; keep bit 9 as well.
        nat::uiPromptSetType(h, 5);
        nat::uiPromptSetType(h, 9);
        nat::uiPromptSetType(h, 17);
        // Dock cleanly alongside native NPC target-lock prompts (Greet/Antagonize/Rob):
        //    3 = kPromptAttrib_InGame
        //   14 = kPromptAttrib_AllowActiveWithOtherPrompts
        //   15 = kPromptAttrib_NoRangeCheck
        //   17 = kPromptAttrib_NoGroupCheck
        //   18 = kPromptAttrib_NoGroupRequired (cleared when bound to activeGroupId != 0)
        nat::uiPromptSetAttribute(h, 3, true);
        nat::uiPromptSetAttribute(h, 14, true);
        nat::uiPromptSetAttribute(h, 15, true);
        nat::uiPromptSetAttribute(h, 17, true);
        nat::uiPromptSetAttribute(h, 18, true);
        nat::uiPromptEndRegistration(h);

        nat::uiPromptSetVisible(h, false);
        nat::uiPromptSetEnabled(h, false);

        handle_      = h;
        lastVisible_ = false;
        lastEnabled_ = false;
        lastGroupId_ = 0u;
        logic_.setRegisteredAction(clamped);

        char envBuf[32];
        std::snprintf(envBuf, sizeof(envBuf), "%d", handle_);
        SetEnvironmentVariableA(kHandleEnvVar, envBuf);

        logf("[OStimGTA] native_prompt: registered handle=%d action=%s (%s) hash=0x%08X ctrlRc=%d",
             handle_, preset.iniToken, preset.inputName, preset.controlHash, ctrlRc);
        return true;
    }

    void destroyPrompt() {
        if (handle_ != 0) {
            if (supported_ && nat::uiPromptIsValid(handle_)) {
                nat::uiPromptSetVisible(handle_, false);
                nat::uiPromptSetEnabled(handle_, false);
                nat::uiPromptDelete(handle_);
                logf("[OStimGTA] native_prompt: deleted handle=%d", handle_);
            }
            handle_ = 0;
        }
        lastVisible_ = false;
        lastEnabled_ = false;
        lastGroupId_ = 0u;
        logic_.markUnregistered();
        SetEnvironmentVariableA(kHandleEnvVar, "0");
    }

    uint32_t queryActivePromptGroupSeh() const {
        if (!groupApiOk_) return 0u;
        const uint32_t mgrRva = addr::g_resolution.forFeature(addr::kPromptGroup, addr::PromptMgrGlobal);
        if (!mgrRva) return 0u;
        __try {
            const uintptr_t base = reinterpret_cast<uintptr_t>(::getGameBase());
            if (!base) return 0u;
            void* mgr = *reinterpret_cast<void* const*>(base + mgrRva);
            if (!mgr) return 0u;
            const auto m = reinterpret_cast<uintptr_t>(mgr);
            const uint8_t hasGrp = *reinterpret_cast<const uint8_t*>(m + 0xF20u);
            if (!hasGrp) return 0u;
            return *reinterpret_cast<const uint32_t*>(m + 0x200u);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0u;
        }
    }

    void applyPromptGroupSeh(uint32_t groupId) {
        if (handle_ == 0 || !groupApiOk_) {
            lastGroupId_ = 0u;
            return;
        }
        const uint32_t toPtrRva  = addr::g_resolution.forFeature(addr::kPromptGroup, addr::PromptHandleToPtr);
        const uint32_t setGrpRva = addr::g_resolution.forFeature(addr::kPromptGroup, addr::PromptSetGroup);
        if (!toPtrRva || !setGrpRva) {
            lastGroupId_ = 0u;
            return;
        }
        bool ok = false;
        __try {
            const uintptr_t base = reinterpret_cast<uintptr_t>(::getGameBase());
            if (base) {
                using FnToPtr  = void* (*)(int);
                using FnSetGrp = void (*)(void*, uint32_t);
                void* p = reinterpret_cast<FnToPtr>(base + toPtrRva)(handle_);
                if (p) {
                    reinterpret_cast<FnSetGrp>(base + setGrpRva)(p, groupId);
                    ok = true;
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            ok = false;
        }
        if (ok) {
            nat::uiPromptSetAttribute(handle_, 18, groupId == 0u);
            lastGroupId_ = groupId;
            logf("[OStimGTA] native_prompt: handle=%d bound group=0x%08X", handle_, groupId);
        }
    }

    void logf(const char* fmt, ...) const {
        if (!log_) return;
        char buf[256];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        log_(buf);
    }

    LogFn                   log_         = nullptr;
    NativeInvitePromptLogic logic_{};
    int                     handle_      = 0;
    bool                    supported_   = false;
    bool                    groupApiOk_  = false;
    bool                    lastVisible_ = false;
    bool                    lastEnabled_ = false;
    uint32_t                lastGroupId_ = 0u;
};

}  // namespace ostim::native_prompt
#endif  // OSTIM_NATIVE_PROMPT_RUNTIME
