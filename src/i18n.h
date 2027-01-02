// src/i18n.h — Header-only 13-language UTF-8 localization for OStimGTA.
//
// Zero .tls, zero heap allocations on lookup, lock-free atomic active language.
// Covers all 13 GTA VI language IDs (ES and ES-MX share ES) + Windows UI fallback.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ostim::i18n {

// ============================================================================
//  Supported Languages (13)
// ============================================================================
enum class Lang : uint8_t {
    EN = 0,     // English            (GTA ID 0)
    FR,         // Français           (GTA ID 1)
    DE,         // Deutsch            (GTA ID 2)
    IT,         // Italiano           (GTA ID 3)
    ES,         // Español            (GTA ID 4 & 11 ES-MX)
    PT,         // Português (BR)     (GTA ID 5)
    PL,         // Polski             (GTA ID 6)
    RU,         // Русский            (GTA ID 7)
    KO,         // 한국어             (GTA ID 8)
    JA,         // 日本語             (GTA ID 10)
    ZH_CN,      // 简体中文           (GTA ID 12)
    ZH_TW,      // 繁體中文           (GTA ID 9)
    TR,         // Türkçe             (Windows UI / "tr" tag)
    COUNT
};

constexpr size_t kLangCount = static_cast<size_t>(Lang::COUNT);

// Settings option count: 0 = Auto, 1..13 = explicit languages
constexpr int kLangOptionCount = static_cast<int>(kLangCount) + 1;

// Native display names for Settings selector
inline constexpr const char* kLangNativeNames[kLangCount] = {
    "English",
    "Français",
    "Deutsch",
    "Italiano",
    "Español",
    "Português",
    "Polski",
    "Русский",
    "한국어",
    "日本語",
    "简体中文",
    "繁體中文",
    "Türkçe",
};

// INI config codes
inline constexpr const char* kLangCodes[kLangCount] = {
    "en",
    "fr",
    "de",
    "it",
    "es",
    "pt",
    "pl",
    "ru",
    "ko",
    "ja",
    "zh-cn",
    "zh-tw",
    "tr",
};

// Lock-free atomic language state (zero .tls)
inline std::atomic<uint8_t> g_activeLang{static_cast<uint8_t>(Lang::EN)};
inline std::atomic<uint8_t> g_detectedLang{static_cast<uint8_t>(Lang::EN)};

inline Lang getLang() {
    const uint8_t v = g_activeLang.load(std::memory_order_relaxed);
    return (v < kLangCount) ? static_cast<Lang>(v) : Lang::EN;
}

inline Lang getDetectedLang() {
    const uint8_t v = g_detectedLang.load(std::memory_order_relaxed);
    return (v < kLangCount) ? static_cast<Lang>(v) : Lang::EN;
}

inline void setLang(Lang l) {
    const uint8_t v = (static_cast<size_t>(l) < kLangCount) ? static_cast<uint8_t>(l) : 0u;
    g_activeLang.store(v, std::memory_order_relaxed);
}

inline const char* langNativeName(Lang l) {
    const size_t idx = static_cast<size_t>(l);
    return (idx < kLangCount) ? kLangNativeNames[idx] : kLangNativeNames[0];
}

inline const char* langCode(Lang l) {
    const size_t idx = static_cast<size_t>(l);
    return (idx < kLangCount) ? kLangCodes[idx] : kLangCodes[0];
}

// Fallback language detection from Windows UI language
inline Lang detectWindowsLang() {
    const LANGID lid = GetUserDefaultUILanguage();
    const WORD primary = PRIMARYLANGID(lid);
    const WORD sub     = SUBLANGID(lid);
    switch (primary) {
        case LANG_FRENCH:     return Lang::FR;
        case LANG_GERMAN:     return Lang::DE;
        case LANG_ITALIAN:    return Lang::IT;
        case LANG_SPANISH:    return Lang::ES;
        case LANG_PORTUGUESE: return Lang::PT;
        case LANG_POLISH:     return Lang::PL;
        case LANG_TURKISH:    return Lang::TR;
        case LANG_RUSSIAN:    return Lang::RU;
        case LANG_KOREAN:     return Lang::KO;
        case LANG_JAPANESE:   return Lang::JA;
        case LANG_CHINESE:
            if (sub == SUBLANG_CHINESE_TRADITIONAL ||
                sub == SUBLANG_CHINESE_HONGKONG ||
                sub == SUBLANG_CHINESE_MACAU) {
                return Lang::ZH_TW;
            }
            return Lang::ZH_CN;
        default:
            return Lang::EN;
    }
}

// Maps GTA VI LOCALIZATION::GET_CURRENT_LANGUAGE() return value to Lang, with Windows fallback.
// Supports both GTA VI JOAAT ISO-tag hashes (verified: joaat("en") == 0x08659ED8) and legacy 0..12 IDs.
inline Lang mapGtaLanguageValue(uint32_t val, bool valid) {
    if (!valid) return detectWindowsLang();
    switch (val) {
        // ---- Verified GTA VI JOAAT hashes of ISO 639-1 / BCP-47 language codes ----
        case 0x08659ED8u:  // joaat("en")
        case 0x742DDC13u:  // joaat("en-us")
        case 0xDDF224D2u:  // joaat("en-gb")
        case 0xCABA3527u:  // joaat("english")
        case 0u:           // legacy GTA ID 0
            return Lang::EN;

        case 0xAA176149u:  // joaat("fr")
        case 0xBFEAB481u:  // joaat("fr-fr")
        case 0xE112CDA9u:  // joaat("french")
        case 1u:           // legacy GTA ID 1
            return Lang::FR;

        case 0x64CB58DAu:  // joaat("de")
        case 0x2FCD635Au:  // joaat("de-de")
        case 0x81EAE46Eu:  // joaat("german")
        case 2u:           // legacy GTA ID 2
            return Lang::DE;

        case 0x16E0B732u:  // joaat("it")
        case 0x7C717A3Du:  // joaat("it-it")
        case 0x85F57482u:  // joaat("italian")
        case 3u:           // legacy GTA ID 3
            return Lang::IT;

        case 0xC15B10C4u:  // joaat("es")
        case 0x4500CA9Au:  // joaat("es-es")
        case 0xA39448F0u:  // joaat("es-mx")
        case 0xDD3ECFEFu:  // joaat("es-419")
        case 0x5B7CF369u:  // joaat("spanish")
        case 4u:           // legacy GTA ID 4 (ES)
        case 11u:          // legacy GTA ID 11 (ES-MX)
            return Lang::ES;

        case 0xBCC4F740u:  // joaat("pt")
        case 0x6FCDF60Bu:  // joaat("pt-br")
        case 0xDDFBAFABu:  // joaat("portuguese")
        case 5u:           // legacy GTA ID 5
            return Lang::PT;

        case 0x0FFE1DB5u:  // joaat("pl")
        case 0x659E0E4Eu:  // joaat("pl-pl")
        case 0x696D7DC1u:  // joaat("polish")
        case 6u:           // legacy GTA ID 6
            return Lang::PL;

        case 0x37666801u:  // joaat("tr")
        case 0x5DC572D6u:  // joaat("tr-tr")
        case 0x21098C8Bu:  // joaat("turkish")
            return Lang::TR;

        case 0xCF079985u:  // joaat("ru")
        case 0xCC6E55BCu:  // joaat("ru-ru")
        case 0x89E75E52u:  // joaat("russian")
        case 7u:           // legacy GTA ID 7
            return Lang::RU;

        case 0x05EB1317u:  // joaat("ko")
        case 0x25504CE8u:  // joaat("ko-kr")
        case 0x1958CCE3u:  // joaat("korean")
        case 8u:           // legacy GTA ID 8
            return Lang::KO;

        case 0xC74B7D3Du:  // joaat("zh-tw")
        case 0x1A5A82DAu:  // joaat("zh-hant")
        case 0xC6F42CE2u:  // joaat("zh-hk")
        case 0xC9F23D68u:  // joaat("cht")
        case 0x4B3E35E1u:  // joaat("zht")
        case 0x341D1DC5u:  // joaat("chinesetrad")
        case 9u:           // legacy GTA ID 9
            return Lang::ZH_TW;

        case 0x8CC421EBu:  // joaat("ja")
        case 0x463114E2u:  // joaat("jp")
        case 0x6B11CE27u:  // joaat("ja-jp")
        case 0xD35BB5BAu:  // joaat("japanese")
        case 10u:          // legacy GTA ID 10
            return Lang::JA;

        case 0x137FA7ACu:  // joaat("zh-cn")
        case 0xB45136C5u:  // joaat("zh-hans")
        case 0xFD3F6CF4u:  // joaat("zh")
        case 0x43543036u:  // joaat("chs")
        case 0x8766AE39u:  // joaat("zhs")
        case 0xA55EF860u:  // joaat("chinesesimp")
        case 0xC7958E4Au:  // joaat("chinese")
        case 12u:          // legacy GTA ID 12
            return Lang::ZH_CN;

        default:
            return detectWindowsLang();
    }
}

// Call on scriptMain during init and on menu open with the result of nat::getCurrentLanguageSafe().
inline Lang initDetectedLanguage(uint32_t gtaLangVal, bool valid) {
    const Lang det = mapGtaLanguageValue(gtaLangVal, valid);
    g_detectedLang.store(static_cast<uint8_t>(det), std::memory_order_relaxed);
    return det;
}

// Returns 0 for "auto"/unknown, or 1..13 for explicit language codes.
inline int configCodeToOptionIndex(const char* code) {
    if (!code || !*code) return 0;
    if (_stricmp(code, "auto") == 0) return 0;
    if (_stricmp(code, "zh_cn") == 0 || _stricmp(code, "zh-hans") == 0) return static_cast<int>(Lang::ZH_CN) + 1;
    if (_stricmp(code, "zh_tw") == 0 || _stricmp(code, "zh-hant") == 0) return static_cast<int>(Lang::ZH_TW) + 1;
    for (size_t i = 0; i < kLangCount; ++i) {
        if (_stricmp(code, kLangCodes[i]) == 0) {
            return static_cast<int>(i) + 1;
        }
    }
    return 0;
}

inline const char* optionIndexToConfigCode(int optIdx) {
    if (optIdx <= 0 || optIdx > static_cast<int>(kLangCount)) return "auto";
    return kLangCodes[static_cast<size_t>(optIdx - 1)];
}

// Applies INI config language ("auto" restores g_detectedLang, else explicit code).
inline Lang applyConfigLanguage(const char* code) {
    const int opt = configCodeToOptionIndex(code);
    const Lang resolved = (opt == 0) ? getDetectedLang() : static_cast<Lang>(opt - 1);
    setLang(resolved);
    return resolved;
}

// ============================================================================
//  String IDs
// ============================================================================
enum class Str : uint16_t {
    // Scene Categories (keep concise!)
    CatAll = 0,
    CatIdle,
    CatForeplay,
    CatOral,
    CatSex,
    CatFurniture,
    CatSolo,

    // Settings Tabs (7 tabs — keep very concise!)
    TabGeneral,
    TabUndressing,
    TabOrgasm,
    TabAutoMode,
    TabAudioFacial,
    TabCameraHud,
    TabGamepad,

    // Common Values, Units & Entities
    On,
    Off,
    UnitSec,
    UnitMeters,
    UnitMetersPerSec,
    UnitPerSec,
    LangAuto,
    GenderFemale,
    GenderMale,
    GenderShortF,
    GenderShortM,
    ActorLabel,
    Partner,
    OnGround,
    FurnBed,
    FurnBench,
    FurnChair,
    FurnTable,
    FurnWall,

    // HUD & Hotkey Strip
    BadgeAuto,
    BadgeCam,
    ClimaxPeak,
    HudMenu,
    HudSpeed,
    HudAlign,
    HudSearch,
    HudAuto,
    HudPullout,
    HudStop,
    HudWheelZoom,

    // START_MENU
    StartSubFmt,
    EngineReady,
    EngineWaiting,
    NoNpcNearby,
    Need2NpcFmt,
    CatalogCountFmt,
    FurnNearbyFmt,
    Start2P,
    Start3P,
    Start1P,
    StartCatalog,
    StartFurniture,
    StartSettings,
    StartKeybinds,
    StartDumpSkeleton,
    StartFooter,

    // SCENE_MENU
    SceneSubSpeed,
    SceneSpeedAdjust,
    SceneUndressToggle,
    StateUndressed,
    StateDressed,
    SceneSwapRoles,
    SceneFreeCam,
    SceneAlign,
    SceneSearch,
    SceneFurniture,
    SceneAutoMode,
    SceneEnd,
    SceneFooterFmt,

    // ALIGN_MENU
    AlignTitle,
    AlignSubtitle,
    AlignActor,
    AlignAllScene,
    AlignStep,
    AlignOffsetX,
    AlignOffsetY,
    AlignOffsetZ,
    AlignRotation,
    AlignTiltFwd,
    AlignTiltSide,
    AlignScale,
    AlignSosBend,
    AlignSosFlaccid,
    AlignReset,
    AlignResetScene,
    AlignCopyStages,
    AlignSave,
    AlignFooter,

    // SEARCH_MENU
    SearchTitle,
    SearchSubActiveFmt,
    SearchSubIdleFmt,
    SearchLabel,
    SearchPlaceholder,
    SearchMatchesTypingFmt,
    SearchMatchesClearFmt,
    SearchTotalFmt,
    SearchPackFmt,
    SearchPackFallbackFmt,
    SearchPackHint,
    SearchEmptyQueryFmt,
    SearchEmptyFilter,
    SearchFooterTyping,
    SearchFooterQueryFmt,
    SearchFooterDefaultFmt,
    SearchStageAll,
    SearchStageFirst,
    SearchStageMiddle,
    SearchStageLast,
    SearchEmptyStage,

    // FURNITURE_MENU
    FurnTitle,
    FurnSubFmt,
    FurnGroundPos,
    FurnRescan,
    FurnFooter,

    // SETTINGS_MENU Chrome & Actions
    SettingsTitle,
    SettingsSubFmt,
    SettingsSaveIni,
    SettingsResetDefaults,
    SettingsFooter,

    // Settings Tab 1: General
    SetLanguage,
    SetResetPosOnEnd,
    SetAutoScaleActors,
    SetContactIK,
    SetHeadIK,
    SetLegIK,
    SetBodyPhysics,
    SetBodyPhysStrength,
    SetHairBaldFix,
    SetNpcSearchRadius,
    SetFurnSearchRadius,
    SetAutoUseFurniture,
    SetSuppressWanted,
    SetPenetrationAim,
    SetMaxPartnerScale,

    // Settings Tab 2: Undressing
    SetAutoUndress,
    SetUndressAtStart,
    SetPartialUndress,
    SetApplyAnatomy,
    SetRedressOnEnd,
    SetNoDirt,

    // Settings Tab 3: Orgasm
    SetMaleExcMult,
    SetFemaleExcMult,
    SetExcDecayRate,
    SetPostOrgasmExc,
    SetClimaxDuration,
    SetAutoClimaxAnims,
    SetEndOnPlayerOrgasm,
    SetEndOnAllOrgasm,

    // Settings Tab 4: AutoMode
    SetAutoModeDefault,
    SetAutoSpeedControl,
    SetAutoNextStage,
    SetAutoNextLoops,
    SetTransitionBlend,
    SetAutoAnimDur,
    SetAutoForeplayThresh,
    SetAutoForeplayDur,
    SetAutoPullout,
    SetAutoPulloutThresh,

    // Settings Tab 5: Audio & Facial
    SetEnableAudio,
    SetAudioVolume,
    SetMoanVolume,
    SetSfxVolume,
    SetMoanInterval,
    SetStrokeFoley,
    SetEnableFacial,
    SetUseNativeMood,
    SetFacialIntensity,

    // Settings Tab 6: Camera & HUD
    SetFreeCamAutoStart,
    SetFreeCamOrbit,
    SetFreeCamSpeed,
    SetFreeCamFov,
    SetShowExcBars,
    SetMatchBarColor,
    SetShowKeyHints,
    SetGamepadEnabled,
    SetGamepadStickSens,
    SetGamepadDeadzone,
    SetGamepadInvertY,
    SetGamepadMenuChord,
    SetGamepadEndScene,
    SetGamepadBindSpeed,
    SetGamepadBindAutoMode,
    SetGamepadBindPullout,
    SetGamepadBindFreeCam,
    SetGamepadBindCineCam,
    SetGamepadBindSwapRoles,
    SetGamepadBindSearchMenu,
    SetGamepadBindToggleHud,
    SetGamepadQuickAlign,

    // KEYBINDS_MENU
    KeybindsTitle,
    KeybindsSubtitle,
    KbMenuStart,
    KbEndScene,
    KbFreeCam,
    KbSpeedDown,
    KbSpeedUp,
    KbAlignMenu,
    KbSearchMenu,
    KbAutoMode,
    KbPullout,
    KbToggleHud,
    KbPressKey,
    KbResetDefaults,
    KbFooterCapture,
    KbFooterDefault,

    // Notifications & Toasts
    MsgFurnFoundFmt,
    MsgEngineNotReadyDump,
    MsgPlayerNotFoundDump,
    MsgSkeletonSavedFmt,
    MsgSkeletonSaveErr,
    MsgEngineRequired,
    MsgNoScenesLoaded,
    MsgPoseHookErr,
    MsgAdultOnlyBlocked,
    MsgNoCompatScene,
    MsgPlayerNotReady,
    MsgUnsupportedActorsFmt,
    MsgNeedMoreNpcsFmt,
    MsgSceneRequiresActorsFmt,
    MsgFreeCamOff,
    MsgFreeCamOrbitHint,
    MsgFreeCamFreeFlyHint,
    MsgSurfaceGround,
    MsgFurnitureSelected,
    MsgAlignReset,
    MsgScenePosReset,
    MsgAlignSaved,
    MsgAlignSaveErr,
    MsgConfigSaved,
    MsgConfigSaveErr,
    MsgLoadedFmt,
    MsgAssetsNotFound,
    MsgThreadNoActors,
    MsgThreadSceneStarted,
    MsgThreadSceneEnded,
    MsgThreadAutoOn,
    MsgThreadAutoOff,
    MsgThreadClimaxFmt,
    MsgThreadSwapped,
    MsgThreadDressed,
    MsgThreadUndressed,

    // Common Scene Navigation Labels (for translateNavLabel)
    NavReturn,
    NavBack,
    NavNext,
    NavNextClimax,
    NavSwitchBedSide,
    NavExit,
    NavContinue,
    NavFinish,
    NavStop,
    NavUndress,
    NavClimax,
    NavPullout,
    NavIdle,
    NavRegular,
    NavStandUp,
    NavSitDown,
    NavLieDown,
    NavTurnAround,
    NavSwitchPos,
    NavApproach,
    NavUndressingMenu,
    NavBathingMenu,

    // APPEARANCE_MENU (Appearance / Anatomy)
    StartAppearance,
    SceneAppearance,
    AppTitle,
    AppSubInScene,
    AppSubDefault,
    AppTargetFemale,
    AppTargetMale,
    AppRowActor,
    AppRowNipples,
    AppRowAreolas,
    AppRowGenitals,
    AppRowGenitalPack,
    AppRowPubicHair,
    AppRowRemember,
    AppRowPreset,
    AppRowSaveNewPreset,
    AppRowOverwritePreset,
    AppRowDeletePreset,
    AppRowApplyAllF,
    AppRowApplyAllM,
    AppAreolaAutoSkin,
    AppAreolaNativeLucia,
    AppAreola0,
    AppAreola1,
    AppAreola2,
    AppAreola3,
    AppAreola4,
    AppAreola5,
    AppPackAuto,
    AppPack1,
    AppPack2,
    AppPack3,
    AppPackNativeLucia,
    AppPubicAuto,
    AppPubicShaved,
    AppPubicLight,
    AppPubic3D1,
    AppPubic3D2,
    AppPresetDefault,
    AppPresetSmooth,
    AppPresetNatural,
    AppPresetFull,
    AppDescActor,
    AppDescNipples,
    AppDescAreolas,
    AppDescGenitals,
    AppDescGenitalPack,
    AppDescPubicHair,
    AppDescRemember,
    AppDescSaveNew,
    AppDescOverwrite,
    AppDescDelete,
    AppDescApplyAllF,
    AppDescApplyAllM,
    AppNoteDressed,
    AppNoteBuiltinLocked,
    AppNoteLuciaNative,
    MsgAppPresetAppliedFmt,
    MsgAppPresetSavedFmt,
    MsgAppPresetOverwrittenFmt,
    MsgAppPresetDeletedFmt,
    MsgAppAppliedAllFmt,
    AppFooter,

    // ACTORS_MENU (Scene Characters & Saved 1:1 Characters)
    StartSavedChars,
    SceneActors,
    ActorsTitleInScene,
    ActorsTitleSaved,
    ActorsSubInSceneFmt,
    ActorsSubIdleFmt,
    ActorsRowSceneChar,
    ActorsRowSave1to1,
    ActorsRowSavePlayer1to1,
    ActorsRowRemoveFromScene,
    ActorsRowReturnPlayer,
    ActorsRowSavedChar,
    ActorsNoSaved,
    ActorsRowReplaceSelected,
    ActorsRowAddToScene,
    ActorsRowRenameSaved,
    ActorsRowDeleteSaved,
    ActorsRenamePrompt,
    ActorsDescSceneChar,
    ActorsDescSave1to1,
    ActorsDescSavePlayer1to1,
    ActorsDescRemoveFromScene,
    ActorsDescReturnPlayer,
    ActorsDescSavedChar,
    ActorsDescReplaceSelected,
    ActorsDescAddToScene,
    ActorsDescRenameSaved,
    ActorsDescDeleteSaved,
    ActorsNoteMinOne,
    ActorsNoteMaxActors,
    ActorsFooterInScene,
    ActorsFooterIdle,
    ActorsFooterRename,
    MsgCharSavedFmt,
    MsgCharSaveErr,
    MsgCharReplacedFmt,
    MsgCharAddedFmt,
    MsgCharRemovedFmt,
    MsgPlayerHiddenCenter,
    MsgPlayerReturned,
    MsgCharRenamedFmt,
    MsgCharDeletedFmt,
    MsgCharSpawnErr,

    // ---- v2.2.0: PPA, Facial/Orgasm Overhaul, Edging/Afterglow/SlowMo, Cinematic Camera & POV ----
    BadgeCine,
    BadgePov,
    BadgeEdge,
    BadgeAfterglow,
    HudCine,
    SceneCinematicCam,
    KbCinematicCam,
    SetPPA,
    SetPPAStrength,
    SetBreathingSpasms,
    SetAfterglow,
    SetClimaxAhegao,
    SetEdging,
    SetClimaxSlowMo,
    SetAutoEyeContact,
    SetCineAutoStart,
    SetCineCutInterval,
    SetCineClimaxFocus,
    SetCineHandheld,
    SetCineWallAvoid,
    MsgCineDirectorOn,
    MsgCinePovFmt,
    MsgCineOff,
    MsgCineNextShot,
    SetVsuMode,
    SetUndressAnim,
    VsuOff,
    VsuStaged,
    VsuBottomOnly,
    SetCumEffects,
    SetCumDecals,
    SetCumStrength,
    SetCumJetIntensity,
    SetCumSprayHeight,
    SetCumSpraySide,
    SetCumSprayWidth,
    SetCumColorRed,
    SetCumColorGreen,
    SetCumColorBlue,
    SetCumOpacity,
    SetCumThickness,
    SetCumViscosity,
    SetCumSpurtCount,
    SetCumDuration,
    ValNever,
    SetSweat,
    SetSweatStyle,
    SweatStyleClassic,
    SweatStyleGlossy,
    SetSweatStrength,
    SetSweatDropsStrength,
    SetSweatPoreScale,
    SetBlush,
    SetBlushStrength,
    SetInflation,
    SetInflationStrength,
    SetInflationDuration,
    SetPenisLength,
    SetPenisGirth,
    SceneCleanActors,
    MsgActorsCleaned,
    MsgWaterWashed,
    SetVoicePackFemale,
    SetVoicePackMale,
    SetFemaleVoiceVolume,
    SetMaleVoiceVolume,
    ActorsRowVoiceVol,
    ActorsRowErection,
    SetAudioLipSync,
    SetLipSyncStrength,

    // Modular Undressing Clothing Slots
    SlotHeadgear,
    SlotOuterUpper,
    SlotHands,
    SlotBodyGear,
    SlotMidUpper,
    SlotMidLower,
    SlotShoes,
    SlotSocks,
    SlotUnderUpper,
    SlotUnderLower,

    // Instant Invite, Companion & Native Smartphone App
    SetShowNpcFocusPrompt,
    SetShowInstantInvitePrompt,
    SetInstantInvitePromptAction,
    SetEnablePhoneApp,
    KbInstantInvite,
    SetGamepadBindInstantInvite,
    PromptInstantInvite,
    MsgCompanionJoinedFmt,
    MsgCompanionDismissedFmt,
    MsgCompanionLost,
    MsgContactSummonedFmt,
    MsgContactSummonErr,
    MsgContactDeletedFmt,
    PhoneAppTitle,
    PhoneCallOver,
    PhoneDismiss,
    PhoneDelete,
    PhoneConfirmDelete,
    PhoneEmptyContacts,
    PhoneEmptyHint,
    PhoneStatusActive,
    PhoneStatusSaved,

    // ---- UI/UX Overhaul (v5.9: Categories, Tabs, Confirmations & Full 12-Lang Coverage) ----
    HintsCompact,
    HintsFull,
    HudHideUi,
    HudPhoto,
    HudLight,
    HudRoles,
    KbHideAllUi,
    KbPhotoMode,
    KbAutoLight,
    KbSeqNext,
    HudCompactPhotoFmt,
    HudCompactFreeCamPad,
    HudCompactFreeCamFmt,
    HudCompactCineFmt,
    HudCompactPovFmt,
    HudCompactNormalPadFmt,
    HudCompactNormalFmt,
    HudCompactEdgingFmt,
    HudFullPhotoFmt,
    HudFullFreeCamPad,
    HudFullFreeCamFmt,
    HudFullCineFmt,
    HudFullPovFmt,
    HudFullCamFmt,
    HudFullNormalPadFmt,
    HudRecArmed,
    HudSeqPrefix,
    HudClimaxTag,

    QuickAlignHoldFmt,
    QuickAlignToggleFmt,

    StartCastPreset,
    NoPresets,

    SceneTabScene,
    SceneTabActors,
    SceneTabCamera,
    SceneTabSettings,
    SceneWardrobe,
    SceneFluids,
    ScenePhotoDof,
    SceneStudioLight,
    SceneSettingsCtrl,
    SceneFooterCompactFmt,
    SceneFooterTabFmt,

    SettingsCatWorld,
    SettingsCatPhysics,
    SettingsCatClothing,
    SettingsCatOrgasm,
    SettingsCatPhysiology,
    SettingsCatAutoMode,
    SettingsCatAudioFacial,
    SettingsCatCameraHud,
    SettingsCatControls,
    SettingsSubSkinBody,
    SettingsSubOCum,
    SettingsSubOCumLook,
    SettingsSubAudio,
    SettingsSubFacial,
    SettingsSubCamera,
    SettingsSubHud,
    SettingsSubLightDof,
    SettingsSubKeyboard,
    SettingsSubGamepad,
    SettingsAutoSaveSub,
    SettingsCatFooter,
    SettingsDetailFooter,
    SettingsDetailSubTabFooter,
    ConfirmEnterAgain,
    ConfirmDelAgain,
    SetAutoLightMode,
    SetAutoLightPreset,
    SetAutoLightIntensity,
    SetAutoLightRange,
    SetAutoLightRim,
    SetAutoLightFill,
    SetDofEnabled,
    SetDofAutoFocus,
    SetDofStrength,
    SetDofDirector,
    SetPhotoRollStep,
    VoiceDefault,
    VoiceDefaultNoPacks,
    VoiceRandom,

    AppTabAnatomy,
    AppTabMorphs,
    AppTabPresets,
    AppMorphGroupLabel,
    AppMorphResetAll,
    AppMorphFooter,
    AppPresetsFooter,
    AppPresetApply,
    PlayerLabel,
    MorphGrpBasic,
    MorphGrpBreasts,
    MorphGrpHipsButt,
    MorphGrpBellyWaist,
    MorphGrpLegs,
    MorphGrpArms,
    MorphGrpBackNeck,
    MorphBreastSize,
    MorphBreastHeight,
    MorphBreastLift,
    MorphHipWidth,
    MorphButtSize,
    MorphWaist,
    MorphBellyFat,
    MorphBreastSpacing,
    MorphBreastRoundness,
    MorphCleavage,
    MorphChestHeight,
    MorphChestFat,
    MorphChestMuscle,
    MorphHipHeight,
    MorphHipFat,
    MorphHipMuscle,
    MorphButtFat,
    MorphButtMuscle,
    MorphBellyRoundness,
    MorphBellyMuscle,
    MorphLoveHandlesMuscle,
    MorphThighFat,
    MorphThighMuscle,
    MorphCalfFat,
    MorphCalfMuscle,
    MorphShoulderFat,
    MorphShoulderMuscle,
    MorphUpperArmFat,
    MorphUpperArmMuscle,
    MorphBiceps,
    MorphTriceps,
    MorphForearmFat,
    MorphForearmMuscle,
    MorphBackFat,
    MorphBackMuscle,
    MorphNeckFat,
    MorphNeckMuscle,

    ActorsTabInScene,
    ActorsTabSaved,
    ActorsTabCasts,
    ActorsCastPreset,
    ActorsLoadCast,
    ActorsStartCast,
    ActorsSaveCast,
    ActorsRenameCast,
    ActorsDeleteCast,
    ActorsGenderRow,
    ActorsReplaceTargetFmt,
    ActorsEmptyCastsHint,
    ActorsEmptySavedHint,
    ActorsVoiceDefaultFmt,
    ActorsVoiceMuted,
    ActorsVoiceCustomFmt,
    ActorsErectAuto,
    ActorsErectOn,
    ActorsErectOff,
    ActorsDescCastPreset,
    ActorsDescLoadCast,
    ActorsDescStartCast,
    ActorsDescSaveCast,
    ActorsDescRenameCast,
    ActorsDescDeleteCast,
    ActorsDescVoiceVol,
    ActorsDescErection,
    ActorsDescGender,

    SearchQueueTitleDraft,
    SearchQueueTitleEdit,
    SearchQueueSubFmt,
    SearchQueueEmptySub,
    SearchQueueFooterFmt,
    SearchModeAllCasts,
    SearchModeLockedFmt,
    SearchFilterPackPrefix,
    SearchFilterStagePrefix,

    AlignBreadcrumb,
    AlignFooterQE,

    PhotoTitle,
    PhotoTabPhoto,
    PhotoTabLight,
    PhotoSubLive,
    PhotoSubFrozen,
    PhotoSubPhotoFmt,
    PhotoSubLightFmt,
    PhotoOutdoor,
    PhotoInterior,
    PhotoFreeze,
    PhotoFrameStep,
    PhotoFreezeFirst,
    PhotoRoll,
    PhotoDof,
    PhotoDofAuto,
    PhotoFocusDist,
    PhotoAutoPrefix,
    PhotoDofBlur,
    PhotoDofCine,
    PhotoActorFacial,
    PhotoFacialExpr,
    PhotoResetRollFacial,
    LightModeOff,
    LightModeAuto,
    LightModeOn,
    LightPresetNeutral,
    LightPresetSunset,
    LightPresetNeon,
    LightPresetMoon,
    LightPresetCandle,
    LightCustomSlot,
    LightPlaceCam,
    LightSnapFaceCenter,
    LightSnapVal,
    LightSlotColor,
    LightBrightRange,
    LightResetCustom,
    FacialAuto,
    FacialNeutral,
    FacialPleasure,
    FacialIntense,
    FacialClimax,
    FacialAhegao,
    FacialAfterglow,
    FacialKiss,
    FacialOpenMouth,
    FacialShy,
    FacialSmile,
    PhotoFooter,

    SeqTitle,
    SeqSubIdle,
    SeqSubPlayingFmt,
    SeqSubPausedFmt,
    SeqRecordStop,
    SeqRecordStart,
    SeqNeedScene,
    SeqRecArmed,
    SeqDraftRow,
    SeqBuildQueue,
    SeqPickBadge,
    SeqPause,
    SeqResume,
    SeqStepRow,
    SeqDurScale,
    SeqRepeat,
    SeqStopKeepScene,
    SeqReloadFiles,
    SeqStepsShort,
    SeqEventsShort,
    SeqMissingScenes,
    SeqEmptyList,
    SeqFooterMain,
    SeqBuilderTitle,
    SeqStepsTitleFmt,
    SeqReadOnly,
    SeqAddFromCatalog,
    SeqSaveAndPlay,
    SeqSaveQueue,
    SeqLoopQueue,
    SeqPlaySeq,
    SeqLoopSaved,
    SeqScaleAll,
    SeqRename,
    SeqRenamePrompt,
    SeqOnePass,
    SeqEmptyQueue,
    SeqFooterEdit,

    WardrobeTitle,
    WardrobeBreadcrumb,
    WardrobeTabSlots,
    WardrobeTabPresets,
    WardrobeWornStrip,
    WardrobeStrippedWear,
    WardrobeNotWorn,
    WardrobeSavePreset,
    WardrobeSlotsCountFmt,
    WardrobeSlotsDelFmt,
    WardrobeFooter,

    FluidsTitle,
    FluidsBreadcrumb,
    FluidsAmount,
    FluidsAmtLight,
    FluidsAmtMedium,
    FluidsAmtHeavy,
    FluidsClearActor,
    FluidsClearAll,
    FluidsRowHint,
    FluidsFooter,
    FluidFace,
    FluidHair,
    FluidNeck,
    FluidChest,
    FluidBelly,
    FluidLowerBelly,
    FluidBack,
    FluidButtocks,
    FluidLeftShoulder,
    FluidRightShoulder,
    FluidLeftArm,
    FluidRightArm,
    FluidLeftThigh,
    FluidRightThigh,
    FluidLeftCalf,
    FluidRightCalf,

    // --- Part 1 ---
    PhoneRename,
    MsgContactRenamedFmt,
    StartDismissCompanion,
    ContactRenameTitle,
    ContactRenameFooter,
    AlignSaveOffset,
    AlignResetOffset,
    MsgAnchorOffsetSaved,
    MsgAnchorOffsetReset,
    KbMarkTarget,
    MsgTargetMarkedFmt,
    MsgTargetCleared,
    MsgTargetNoneFound,
    SetLockGameControls,
    // --- Part 2 ---
    ActorsRowPenisLen,
    ActorsRowPenisGirth,
    ActorsPenisGlobalFmt,
    ActorsPenisCustomFmt,
    ActorsDescPenisLen,
    ActorsDescPenisGirth,
    CatFavorites,
    SceneFavoriteAdd,
    SceneFavoriteRemove,
    MsgFavoriteAddedFmt,
    MsgFavoriteRemovedFmt,
    SearchEmptyFavorites,
    SetHideWorldPrompts,
    SetKeepJewelry,
    StartFreeroamUndress,
    StartFreeroamRedress,
    MsgFreeroamUndressed,
    MsgFreeroamRedressed,
    MsgFreeroamNoNpc,
    ScenePlaybackMult,
    SetPlaybackSpeedMult,
    GrpAll,
    GrpForeplayM,
    GrpForeplayF,
    GrpForeplayMutual,
    GrpConsensual,
    GrpRough,
    GrpVaginal,
    GrpAnal,
    GrpMissionary,
    GrpDoggy,
    GrpCowgirl,
    GrpRevCowgirl,
    GrpStanding,
    GrpOral,
    Grp69,
    GrpManual,
    SearchFilterGroupPrefix,
    MsgRandomGroupPickedFmt,
    MsgRandomGroupEmptyFmt,
    SetCumDripDuration,

    COUNT
};

constexpr size_t kStrCount = static_cast<size_t>(Str::COUNT);

// ============================================================================
//  Translation Table: [Str][Lang]
//  Column order: EN, FR, DE, IT, ES, PT, PL, RU, KO, JA, ZH_CN, ZH_TW, TR
// ============================================================================
inline constexpr const char* kTable[kStrCount][kLangCount] = {
    // ---- Scene Categories ----
    /* CatAll */
    {"All", "Tous", "Alle", "Tutti", "Todos", "Todos", "Wszyst.", "Все", "전체", "すべて", "全部", "全部", "Tümü"},
    /* CatIdle */
    {"Idle", "Attente", "Ruhe", "Attesa", "Espera", "Espera", "Spocz.", "Ожидание", "대기", "待機", "待机", "待機", "Bekleme"},
    /* CatForeplay */
    {"Foreplay", "Prél.", "Vorsp.", "Prelim.", "Previo", "Prelim.", "Wstęp", "Прелюдия", "전희", "前戯", "前戏", "前戲", "Ön sev."},
    /* CatOral */
    {"Oral", "Oral", "Oral", "Orale", "Oral", "Oral", "Oral", "Орал", "오럴", "オーラル", "口交", "口交", "Oral"},
    /* CatSex */
    {"Sex", "Sexe", "Sex", "Sesso", "Sexo", "Sexo", "Seks", "Секс", "섹스", "セックス", "性爱", "性愛", "Seks"},
    /* CatFurniture */
    {"Furn.", "Meub.", "Möbel", "Mobili", "Mueble", "Móvel", "Meble", "Мебель", "가구", "家具", "家具", "家具", "Mobilya"},
    /* CatSolo */
    {"Solo", "Solo", "Solo", "Solo", "Solo", "Solo", "Solo", "Соло", "솔로", "ソロ", "单人", "單人", "Solo"},

    // ---- Settings Tabs ----
    /* TabGeneral */
    {"General", "Général", "Allg.", "Generali", "General", "Geral", "Ogólne", "Общие", "일반", "一般", "常规", "一般", "Genel"},
    /* TabUndressing */
    {"Clothes", "Habits", "Kleid.", "Abiti", "Ropa", "Roupas", "Ubiór", "Одежда", "의상", "服装", "服装", "服裝", "Giysi"},
    /* TabOrgasm */
    {"Orgasm", "Orgasme", "Orgasm.", "Orgasmo", "Orgasmo", "Orgasmo", "Orgazm", "Оргазм", "절정", "絶頂", "高潮", "高潮", "Orgazm"},
    /* TabAutoMode */
    {"Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Авто", "자동", "オート", "自动", "自動", "Oto"},
    /* TabAudioFacial */
    {"Audio/Face", "Son/Vis.", "Ton/Ges.", "Audio/Vis.", "Audio/Cara", "Som/Rosto", "Dźw./Tw.", "Звук/Лицо", "소리/표정", "音/表情", "声音/表情", "聲音/表情", "Ses/Yüz"},
    /* TabCameraHud */
    {"Cam/HUD", "Cam/HUD", "Kam/HUD", "Cam/HUD", "Cám/HUD", "Câm/HUD", "Kam/HUD", "Кам./HUD", "카메라/HUD", "カメラ/HUD", "镜头/HUD", "鏡頭/HUD", "Kam/HUD"},
    /* TabGamepad */
    {"Gamepad", "Manette", "Pad", "Pad", "Mando", "Pad", "Pad", "Геймпад", "패드", "パッド", "手柄", "手把", "Gamepad"},

    // ---- Common Values, Units & Entities ----
    /* On */
    {"ON", "OUI", "EIN", "ON", "SÍ", "ON", "WŁ", "ВКЛ", "켜짐", "オン", "开", "開", "AÇIK"},
    /* Off */
    {"OFF", "NON", "AUS", "OFF", "NO", "OFF", "WYŁ", "ВЫКЛ", "꺼짐", "オフ", "关", "關", "KAPALI"},
    /* UnitSec */
    {"s", "s", "s", "s", "s", "s", "s", "с", "초", "秒", "秒", "秒", "sn"},
    /* UnitMeters */
    {"m", "m", "m", "m", "m", "m", "m", "м", "m", "m", "米", "米", "m"},
    /* UnitMetersPerSec */
    {"m/s", "m/s", "m/s", "m/s", "m/s", "m/s", "m/s", "м/с", "m/s", "m/s", "米/秒", "米/秒", "m/sn"},
    /* UnitPerSec */
    {"/s", "/s", "/s", "/s", "/s", "/s", "/s", "/с", "/초", "/秒", "/秒", "/秒", "/sn"},
    /* LangAuto */
    {"Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Авто", "자동", "自動", "自动", "自動", "Otomatik"},
    /* GenderFemale */
    {"Female", "Femme", "Frau", "Donna", "Mujer", "Mulher", "Kobieta", "Женщина", "여성", "女性", "女性", "女性", "Kadın"},
    /* GenderMale */
    {"Male", "Homme", "Mann", "Uomo", "Hombre", "Homem", "Mężczyzna", "Мужчина", "남성", "男性", "男性", "男性", "Erkek"},
    /* GenderShortF */
    {"F", "F", "W", "F", "M", "F", "K", "Ж", "여", "女", "女", "女", "K"},
    /* GenderShortM */
    {"M", "H", "M", "M", "H", "M", "M", "М", "남", "男", "男", "男", "E"},
    /* ActorLabel */
    {"Actor", "Acteur", "Akteur", "Attore", "Actor", "Ator", "Aktor", "Актёр", "배우", "アクター", "角色", "角色", "Oyuncu"},
    /* Partner */
    {"Partner", "Partenaire", "Partner", "Partner", "Pareja", "Parceiro", "Partner", "Партнёр", "파트너", "パートナー", "伴侣", "伴侶", "Partner"},
    /* OnGround */
    {"On ground", "Au sol", "Am Boden", "A terra", "En el suelo", "No chão", "Na ziemi", "На земле", "바닥", "地面", "地面", "地面", "Yerde"},
    /* FurnBed */
    {"Bed", "Lit", "Bett", "Letto", "Cama", "Cama", "Łóżko", "Кровать", "침대", "ベッド", "床", "床", "Yatak"},
    /* FurnBench */
    {"Bench", "Banc", "Bank", "Panca", "Banco", "Banco", "Ławka", "Скамья", "벤치", "ベンチ", "长椅", "長椅", "Bank"},
    /* FurnChair */
    {"Chair", "Chaise", "Stuhl", "Sedia", "Silla", "Cadeira", "Krzesło", "Стул", "의자", "椅子", "椅子", "椅子", "Sandalye"},
    /* FurnTable */
    {"Table", "Table", "Tisch", "Tavolo", "Mesa", "Mesa", "Stół", "Стол", "테이블", "テーブル", "桌子", "桌子", "Masa"},
    /* FurnWall */
    {"Wall", "Mur", "Wand", "Muro", "Pared", "Parede", "Ściana", "Стена", "벽", "壁", "墙面", "牆面", "Duvar"},

    // ---- HUD & Hotkey Strip ----
    /* BadgeAuto */
    {"AUTO", "AUTO", "AUTO", "AUTO", "AUTO", "AUTO", "AUTO", "АВТО", "자동", "自動", "自动", "自動", "OTO"},
    /* BadgeCam */
    {"CAM", "CAM", "KAM", "CAM", "CÁM", "CÂM", "KAM", "КАМЕРА", "카메라", "カメラ", "镜头", "鏡頭", "KAM"},
    /* ClimaxPeak */
    {"PEAK!", "PIC !", "PIK!", "PICCO!", "¡PICO!", "PICO!", "SZCZYT!", "ПИК!", "절정!", "絶頂!", "高潮!", "高潮!", "DORUK!"},
    /* HudMenu */
    {"Menu", "Menu", "Menü", "Menu", "Menú", "Menu", "Menu", "Меню", "메뉴", "メニュー", "菜单", "選單", "Menü"},
    /* HudSpeed */
    {"Speed", "Vitesse", "Tempo", "Veloc.", "Veloc.", "Veloc.", "Prędk.", "Скорость", "속도", "速度", "速度", "速度", "Hız"},
    /* HudAlign */
    {"Move/Pos", "Pos.", "Pos.", "Sposta", "Mover", "Mover", "Pozycja", "Позиция", "이동/위치", "移動/位置", "移动/位置", "移動/位置", "Konum"},
    /* HudSearch */
    {"Search", "Cherch.", "Suche", "Cerca", "Buscar", "Buscar", "Szukaj", "Поиск", "검색", "検索", "搜索", "搜尋", "Ara"},
    /* HudAuto */
    {"Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Авто", "자동", "自動", "自动", "自動", "Oto"},
    /* HudPullout */
    {"Pullout", "Retrait", "Pullout", "Pullout", "Pullout", "Pullout", "Pullout", "Выход", "풀아웃", "プルアウト", "抽出", "抽出", "Geri çek"},
    /* HudStop */
    {"Stop", "Stop", "Stopp", "Stop", "Parar", "Parar", "Stop", "Стоп", "종료", "終了", "停止", "停止", "Durdur"},
    /* HudWheelZoom */
    {"[Wheel] Zoom", "[Molette] Zoom", "[Rad] Zoom", "[Rotella] Zoom", "[Rueda] Zoom", "[Roda] Zoom", "[Kółko] Zoom", "[Колёсико] Зум", "[휠] 줌", "[ホイール] ズーム", "[滚轮] 缩放", "[滾輪] 縮放", "[Tekerlek] Yakınlaştır"},

    // ---- START_MENU ----
    /* StartSubFmt */
    {"Scenes: %d (%d packs)  |  Engine: %s",
     "Scènes : %d (%d packs)  |  Moteur : %s",
     "Szenen: %d (%d Packs)  |  Engine: %s",
     "Scene: %d (%d pack)  |  Motore: %s",
     "Escenas: %d (%d packs)  |  Motor: %s",
     "Cenas: %d (%d pacotes)  |  Motor: %s",
     "Sceny: %d (%d pacz.)  |  Silnik: %s",
     "Сцен: %d (%d пак.)  |  Движок: %s",
     "장면: %d (%d 팩)  |  엔진: %s",
     "シーン: %d (%d パック)  |  エンジン: %s",
     "场景: %d (%d 个包)  |  引擎: %s",
     "場景: %d (%d 個包)  |  引擎: %s", "Sahne: %d (%d paket)  |  Motor: %s"},
    /* EngineReady */
    {"Ready", "Prêt", "Bereit", "Pronto", "Listo", "Pronto", "Gotowy", "Готов", "준비됨", "準備完了", "就绪", "就緒", "Hazır"},
    /* EngineWaiting */
    {"Waiting", "Attente", "Wartet", "Attesa", "Espera", "Aguard.", "Czeka", "Ожидание", "대기 중", "待機中", "等待中", "等待中", "Bekliyor"},
    /* NoNpcNearby */
    {"No NPC nearby", "Aucun PNJ proche", "Kein NPC nah", "Nessun NPC", "Sin NPC cerca", "Sem NPC perto", "Brak NPC", "Нет NPC рядом", "주변 NPC 없음", "近くにNPCなし", "附近无NPC", "附近無NPC", "Yakında NPC yok"},
    /* Need2NpcFmt */
    {"Need 2 NPCs (%d)", "2 PNJ requis (%d)", "2 NPCs nötig (%d)", "Servono 2 NPC (%d)", "Faltan 2 NPC (%d)", "Precisa 2 NPC (%d)", "Wymaga 2 NPC (%d)", "Нужно 2 NPC (%d)", "NPC 2명 필요 (%d)", "NPC 2人必要 (%d)", "需要2名NPC (%d)", "需要2名NPC (%d)", "2 NPC gerekli (%d)"},
    /* CatalogCountFmt */
    {"%d scenes ▸", "%d scènes ▸", "%d Szenen ▸", "%d scene ▸", "%d escenas ▸", "%d cenas ▸", "%d scen ▸", "%d сцен ▸", "%d 장면 ▸", "%d シーン ▸", "%d 场景 ▸", "%d 場景 ▸", "%d sahne ▸"},
    /* FurnNearbyFmt */
    {"%zu nearby", "%zu proche(s)", "%zu nah", "%zu vicini", "%zu cerca", "%zu perto", "%zu obok", "%zu рядом", "%zu 주변", "%zu 付近", "%zu 附近", "%zu 附近", "Yakında %zu"},
    /* Start2P */
    {"Start 2P Scene (Nearest NPC)",
     "Lancer scène 2P (PNJ proche)",
     "2P-Szene starten (nächster NPC)",
     "Avvia scena 2P (NPC vicino)",
     "Iniciar escena 2P (NPC cercano)",
     "Iniciar cena 2P (NPC próximo)",
     "Rozpocznij scenę 2P (bliski NPC)",
     "Начать 2P сцену (ближайший NPC)",
     "2P 장면 시작 (가장 가까운 NPC)",
     "2Pシーン開始 (最寄りNPC)",
     "开始2P场景 (最近NPC)",
     "開始2P場景 (最近NPC)", "2 kişilik sahne (en yakın NPC)"},
    /* Start3P */
    {"Start 3P Scene (Player + 2 NPCs)",
     "Lancer scène 3P (Joueur + 2 PNJ)",
     "3P-Szene starten (Spieler + 2 NPCs)",
     "Avvia scena 3P (Gioc. + 2 NPC)",
     "Iniciar escena 3P (Jugador + 2 NPC)",
     "Iniciar cena 3P (Jogador + 2 NPC)",
     "Rozpocznij scenę 3P (Gracz + 2 NPC)",
     "Начать сцену 3P (Игрок + 2 NPC)",
     "3P 장면 시작 (플레이어 + 2 NPC)",
     "3Pシーン開始 (プレイヤー+2NPC)",
     "开始3P场景 (玩家 + 2名NPC)",
     "開始3P場景 (玩家 + 2名NPC)", "3 kişilik sahne (oyuncu + 2 NPC)"},
    /* Start1P */
    {"Start 1P Solo Scene (Player)",
     "Lancer scène 1P Solo (Joueur)",
     "1P-Solo-Szene starten (Spieler)",
     "Avvia scena 1P Solo (Giocatore)",
     "Iniciar escena 1P Solo (Jugador)",
     "Iniciar cena 1P Solo (Jogador)",
     "Rozpocznij scenę 1P Solo (Gracz)",
     "Начать 1P соло-сцену (игрок)",
     "1P 솔로 장면 시작 (플레이어)",
     "1Pソロシーン開始 (プレイヤー)",
     "开始1P单人场景 (玩家)",
     "開始1P單人場景 (玩家)", "Solo sahne başlat (oyuncu)"},
    /* StartCatalog */
    {"Scene Catalog 1P-5P (Search)...",
     "Catalogue 1P-5P (Recherche)...",
     "Szenenkatalog 1P-5P (Suche)...",
     "Catalogo scene 1P-5P (Cerca)...",
     "Catálogo 1P-5P (Buscar)...",
     "Catálogo 1P-5P (Buscar)...",
     "Katalog scen 1P-5P (Szukaj)...",
     "Каталог сцен 1P-5P (Поиск)...",
     "장면 카탈로그 1P-5P (검색)...",
     "シーンカタログ 1P-5P (検索)...",
     "场景目录 1P-5P (搜索)...",
     "場景目錄 1P-5P (搜尋)...", "Sahne kataloğu 1P-5P (Ara)..."},
    /* StartFurniture */
    {"Select Nearby Furniture...",
     "Choisir un meuble proche...",
     "Möbel in der Nähe wählen...",
     "Seleziona mobili vicini...",
     "Elegir mueble cercano...",
     "Escolher móvel próximo...",
     "Wybierz mebel w pobliżu...",
     "Выбрать мебель рядом...",
     "주변 가구 선택...",
     "近くの家具を選択...",
     "选择附近家具...",
     "選擇附近家具...", "Yakındaki mobilyayı seç..."},
    /* StartSettings */
    {"OStimGTA Settings...",
     "Paramètres OStimGTA...",
     "OStimGTA-Einstellungen...",
     "Impostazioni OStimGTA...",
     "Ajustes de OStimGTA...",
     "Configurações OStimGTA...",
     "Ustawienia OStimGTA...",
     "Настройки OStimGTA...",
     "OStimGTA 설정...",
     "OStimGTA 設定...",
     "OStimGTA 设置...",
     "OStimGTA 設定...", "OStimGTA ayarları..."},
    /* StartKeybinds */
    {"Keybinds...",
     "Raccourcis clavier...",
     "Tastenbelegung...",
     "Tasti rapidi...",
     "Atajos de teclado...",
     "Teclas de atalho...",
     "Skróty klawiszowe...",
     "Клавиши (бинды)...",
     "단축키 설정...",
     "キー設定...",
     "快捷键设置...",
     "快捷鍵設定...", "Tuş atamaları..."},
    /* StartDumpSkeleton */
    {"Dump Player Skeleton (JSON)",
     "Exporter squelette joueur (JSON)",
     "Spielerskelett exportieren (JSON)",
     "Esporta scheletro (JSON)",
     "Volcar esqueleto jugador (JSON)",
     "Exportar esqueleto (JSON)",
     "Zrzut szkieletu gracza (JSON)",
     "Дамп скелета игрока (JSON)",
     "플레이어 스켈레톤 덤프 (JSON)",
     "スケルトン出力 (JSON)",
     "导出玩家骨骼 (JSON)",
     "匯出玩家骨骼 (JSON)", "Oyuncu iskeletini aktar (JSON)"},
    /* StartFooter */
    {"↑/↓ Select   Enter Start   Esc Close   Hold %s = Solo",
     "↑/↓ Choisir   Entrée Lancer   Échap Fermer   Maint. %s = Solo",
     "↑/↓ Wahl   Enter Start   Esc Zu   Halten %s = Solo",
     "↑/↓ Scegli   Invio Avvia   Esc Chiudi   Tieni %s = Solo",
     "↑/↓ Elegir   Enter Iniciar   Esc Cerrar   Mant. %s = Solo",
     "↑/↓ Escolher   Enter Iniciar   Esc Fechar   Seg. %s = Solo",
     "↑/↓ Wybór   Enter Start   Esc Zamknij   Przytrzym. %s = Solo",
     "↑/↓ Выбор   Enter Старт   Esc Закрыть   Удерж. %s = Соло",
     "↑/↓ 선택   Enter 시작   Esc 닫기   %s 길게 = 솔로",
     "↑/↓ 選択   Enter 開始   Esc 閉じる   %s長押し=ソロ",
     "↑/↓ 选择   Enter 开始   Esc 关闭   长按 %s = 单人",
     "↑/↓ 選擇   Enter 開始   Esc 關閉   長按 %s = 單人", "↑/↓ Seç   Enter Başlat   Esc Kapat   %s basılı = Solo"},

    // ---- SCENE_MENU ----
    /* SceneSubSpeed */
    {"Speed", "Vitesse", "Tempo", "Velocità", "Velocidad", "Velocidade", "Prędkość", "Скорость", "속도", "速度", "速度", "速度", "Hız"},
    /* SceneSpeedAdjust */
    {"Speed +/-", "Vitesse +/-", "Tempo +/-", "Velocità +/-", "Velocidad +/-", "Velocidade +/-", "Prędkość +/-", "Скорость +/-", "속도 +/-", "速度 +/-", "速度 +/-", "速度 +/-", "Hız +/-"},
    /* SceneUndressToggle */
    {"Undress / Dress", "Déshabiller / Habiller", "Aus- / Anziehen", "Spoglia / Vesti", "Desvestir / Vestir", "Despir / Vestir", "Rozbierz / Ubierz", "Раздеть / Одеть", "탈의 / 착의", "脱衣 / 着衣", "脱衣 / 穿衣", "脫衣 / 穿衣", "Soyun / Giyin"},
    /* StateUndressed */
    {"UNDRESSED", "NU(S)", "NACKT", "NUDI", "DESNUDOS", "DESPIDOS", "ROZEBR.", "РАЗДЕТЫ", "탈의됨", "脱衣中", "已脱衣", "已脫衣", "ÇIPLAK"},
    /* StateDressed */
    {"DRESSED", "HABILLÉ", "ANGEZ.", "VESTITI", "VESTIDOS", "VESTIDOS", "UBRANI", "ОДЕТЫ", "착의됨", "着衣中", "已穿衣", "已穿衣", "GİYİNİK"},
    /* SceneSwapRoles */
    {"Swap Roles", "Échanger rôles", "Rollen tauschen", "Scambia ruoli", "Cambiar roles", "Trocar papéis", "Zamień role", "Поменять роли", "역할 바꾸기", "役割交代", "互换角色", "互換角色", "Rolleri değiştir"},
    /* SceneFreeCam */
    {"FreeCam", "Caméra libre", "Freie Kamera", "FreeCam", "Cámara libre", "Câmera livre", "Wolna kamera", "Свободная камера", "자유 카메라", "フリーカメラ", "自由镜头", "自由鏡頭", "Serbest kamera"},
    /* SceneAlign */
    {"Move & Position", "Déplacer / Position", "Bewegen / Position", "Sposta / Posizione", "Mover / Posición", "Mover / Posição", "Przesuń / Pozycja", "Переместить / Позиция", "이동 및 위치", "移動 / 位置調整", "移动与位置", "移動與位置", "Taşı ve konumlandır"},
    /* SceneSearch */
    {"Browse All Scenes", "Parcourir les scènes", "Alle Szenen suchen", "Sfoglia scene", "Explorar escenas", "Explorar cenas", "Przeglądaj sceny", "Поиск всех сцен", "모든 장면 검색", "全シーン検索", "浏览所有场景", "瀏覽所有場景", "Tüm sahnelere göz at"},
    /* SceneFurniture */
    {"Select Furniture", "Choisir meuble", "Möbel wählen", "Scegli mobili", "Elegir mueble", "Escolher móvel", "Wybierz mebel", "Выбор мебели", "가구 선택", "家具選択", "选择家具", "選擇家具", "Mobilya seç"},
    /* SceneAutoMode */
    {"Auto-Mode", "Mode Auto", "Auto-Modus", "Modalità Auto", "Modo Auto", "Modo Auto", "Tryb Auto", "Авто-режим", "자동 모드", "オートモード", "自动模式", "自動模式", "Oto mod"},
    /* SceneEnd */
    {"End Scene", "Terminer scène", "Szene beenden", "Termina scena", "Terminar escena", "Encerrar cena", "Zakończ scenę", "Завершить сцену", "장면 종료", "シーン終了", "结束场景", "結束場景", "Sahneyi bitir"},
    /* SceneFooterFmt */
    {"↑/↓ Navigate   Enter Select   Esc Hide   %d/%d",
     "↑/↓ Naviguer   Entrée Choisir   Échap Masquer   %d/%d",
     "↑/↓ Navigieren   Enter Wahl   Esc Ausbl.   %d/%d",
     "↑/↓ Naviga   Invio Scegli   Esc Nascondi   %d/%d",
     "↑/↓ Navegar   Enter Elegir   Esc Ocultar   %d/%d",
     "↑/↓ Navegar   Enter Escolher   Esc Ocultar   %d/%d",
     "↑/↓ Nawigacja   Enter Wybór   Esc Ukryj   %d/%d",
     "↑/↓ Навигация   Enter Выбор   Esc Скрыть   %d/%d",
     "↑/↓ 이동   Enter 선택   Esc 숨기기   %d/%d",
     "↑/↓ 移動   Enter 選択   Esc 非表示   %d/%d",
     "↑/↓ 导航   Enter 选择   Esc 隐藏   %d/%d",
     "↑/↓ 導覽   Enter 選擇   Esc 隱藏   %d/%d", "↑/↓ Gezin   Enter Seç   Esc Gizle   %d/%d"},

    // ---- ALIGN_MENU ----
    /* AlignTitle */
    {"Move & Position", "Déplacer et Position", "Bewegen & Position", "Sposta e Posizione", "Mover y Posición", "Mover e Posição", "Przesuń i Pozycja", "Перемещение и позиция", "이동 및 위치 조정", "移動・位置調整", "移动与位置调整", "移動與位置調整", "Taşı ve konumlandır"},
    /* AlignSubtitle */
    {"Move all characters or fine-tune one",
     "Déplacer tous les persos ou ajuster un",
     "Alle bewegen oder einzelnen anpassen",
     "Sposta tutti o regola un personaggio",
     "Mover todos o ajustar un personaje",
     "Mover todos ou ajustar um personagem",
     "Przesuń wszystkich lub jedną postać",
     "Сдвиг всех персонажей или подгонка одного",
     "전체 이동 또는 개별 캐릭터 조정",
     "全員移動または個別キャラ調整",
     "整体移动角色或微调单个角色",
     "整體移動角色或微調單一角色", "Herkesi taşıyın veya birine ince ayar yapın"},
    /* AlignActor */
    {"Target", "Cible", "Ziel", "Target", "Objetivo", "Alvo", "Cel", "Кого двигать", "대상", "対象", "目标", "目標", "Hedef"},
    /* AlignAllScene */
    {"All Actors (Scene)", "Tous (Scène)", "Alle (Szene)", "Tutti (Scena)", "Todos (Escena)", "Todos (Cena)", "Wszyscy (Scena)", "Все актёры (Сцена)", "전체 배우 (장면)", "全員 (シーン)", "全部角色 (场景)", "全部角色 (場景)", "Tüm oyuncular (sahne)"},
    /* AlignStep */
    {"Step Size", "Pas", "Schrittweite", "Passo", "Paso", "Passo", "Krok", "Шаг смещения", "조정 단위", "調整幅", "步进", "步進", "Adım boyu"},
    /* AlignOffsetX */
    {"Left / Right (X)", "Gauche / Droite (X)", "Links / Rechts (X)", "Sinistra / Destra (X)", "Izq. / Der. (X)", "Esq. / Dir. (X)", "Lewo / Prawo (X)", "Влево / Вправо (X)", "좌 / 우 (X)", "左 / 右 (X)", "左 / 右 (X)", "左 / 右 (X)", "Sol / Sağ (X)"},
    /* AlignOffsetY */
    {"Forward / Back (Y)", "Avant / Arrière (Y)", "Vor / Zurück (Y)", "Avanti / Indietro (Y)", "Adelante / Atrás (Y)", "Frente / Trás (Y)", "Przód / Tył (Y)", "Вперёд / Назад (Y)", "앞 / 뒤 (Y)", "前 / 後 (Y)", "前 / 后 (Y)", "前 / 後 (Y)", "İleri / Geri (Y)"},
    /* AlignOffsetZ */
    {"Up / Down (Z)", "Haut / Bas (Z)", "Hoch / Runter (Z)", "Su / Giù (Z)", "Arriba / Abajo (Z)", "Cima / Baixo (Z)", "Góra / Dół (Z)", "Вверх / Вниз (Z)", "위 / 아래 (Z)", "上 / 下 (Z)", "上 / 下 (Z)", "上 / 下 (Z)", "Yukarı / Aşağı (Z)"},
    /* AlignRotation */
    {"Rotation (°)", "Rotation (°)", "Drehung (°)", "Rotazione (°)", "Rotación (°)", "Rotação (°)", "Obrót (°)", "Поворот (°)", "회전 (°)", "回転 (°)", "旋转 (°)", "旋轉 (°)", "Döndürme (°)"},
    /* AlignTiltFwd */
    {"Body Tilt Fwd / Back (°)", "Inclin. corps Av / Arr (°)", "Körperneig. Vor / Zur (°)", "Inclin. corpo Av / Ind (°)", "Inclin. cuerpo Ad / At (°)", "Inclin. corpo Fr / Tr (°)", "Pochyl. ciała Prz / Tył (°)", "Наклон тела вперёд/назад (°)", "몸체 앞 / 뒤 기울기 (°)", "体全体の前後傾き (°)", "全身前 / 后倾斜 (°)", "全身前 / 後傾斜 (°)", "Öne / arkaya eğim (°)"},
    /* AlignTiltSide */
    {"Body Roll Left / Right (°)", "Roulis corps G / D (°)", "Körperneig. L / R (°)", "Rollio corpo S / D (°)", "Ladeo cuerpo Iz / Dr (°)", "Inclin. corpo Esq / Dir (°)", "Przechył ciała L / P (°)", "Крен тела влево/вправо (°)", "몸체 좌 / 우 기울기 (°)", "体全体の左右傾き (°)", "全身左 / 右倾斜 (°)", "全身左 / 右傾斜 (°)", "Sola / sağa yatış (°)"},
    /* AlignScale */
    {"Scale", "Échelle", "Skalierung", "Scala", "Escala", "Escala", "Skala", "Масштаб", "크기", "スケール", "缩放", "縮放", "Ölçek"},
    /* AlignSosBend */
    {"SoS Bend", "Angle SoS", "SoS-Winkel", "Angolo SoS", "Ángulo SoS", "Ângulo SoS", "Kąt SoS", "Угол члена (SoS)", "SoS 각도", "SoS 角度", "SoS 角度", "SoS 角度", "SoS eğimi"},
    /* AlignSosFlaccid */
    {"Flaccid (-10)", "Flasque (-10)", "Schlaff (-10)", "Flaccido (-10)", "Flácido (-10)", "Flácido (-10)", "Wiotki (-10)", "Вялый (-10)", "이완 (-10)", "弛緩 (-10)", "松弛 (-10)", "鬆弛 (-10)", "Gevşek (-10)"},
    /* AlignReset */
    {"Reset Pose", "Réinitialiser pose", "Pose zurücksetzen", "Ripristina posa", "Restablecer pose", "Redefinir pose", "Resetuj pozę", "Сбросить позу", "포즈 초기화", "ポーズ初期化", "重置姿势", "重置姿勢", "Pozu sıfırla"},
    /* AlignResetScene */
    {"Reset Scene Position", "Réinit. position scène", "Szenenposition zurücks.", "Ripristina pos. scena", "Restablecer posición", "Redefinir pos. cena", "Resetuj pozycję sceny", "Сбросить позицию сцены", "장면 위치 초기화", "シーン位置をリセット", "重置场景位置", "重設場景位置", "Sahne konumunu sıfırla"},
    /* AlignCopyStages */
    {"Copy to All Stages", "Copier à toutes les étapes", "Auf alle Stufen kopieren", "Copia in tutte le fasi", "Copiar a todas las fases", "Copiar p/ todas as fases", "Kopiuj do wszystkich etapów", "Копировать во все стадии", "모든 단계에 복사", "全ステージにコピー", "复制到所有阶段", "複製到所有階段", "Tüm aşamalara kopyala"},
    /* AlignSave */
    {"Save to alignment.json", "Enreg. alignment.json", "In alignment.json sp.", "Salva alignment.json", "Guardar alignment.json", "Salvar alignment.json", "Zapisz alignment.json", "Сохранить в alignment.json", "alignment.json 저장", "alignment.json に保存", "保存到 alignment.json", "儲存到 alignment.json", "alignment.json'a kaydet"},
    /* AlignFooter */
    {"↑/↓ Row  ←/→ Move  Shift+←/→ 5×  Esc Back",
     "↑/↓ Ligne  ←/→ Bouger  Shift+←/→ 5×  Échap Retour",
     "↑/↓ Zeile  ←/→ Bewegen  Shift+←/→ 5×  Esc Zurück",
     "↑/↓ Riga  ←/→ Sposta  Shift+←/→ 5×  Esc Indietro",
     "↑/↓ Fila  ←/→ Mover  Shift+←/→ 5×  Esc Atrás",
     "↑/↓ Linha  ←/→ Mover  Shift+←/→ 5×  Esc Voltar",
     "↑/↓ Wiersz  ←/→ Przesuń  Shift+←/→ 5×  Esc Wstecz",
     "↑/↓ Строка  ←/→ Сдвиг  Shift+←/→ 5×  Esc Назад",
     "↑/↓ 항목  ←/→ 이동  Shift+←/→ 5×  Esc 뒤로",
     "↑/↓ 項目  ←/→ 移動  Shift+←/→ 5×  Esc 戻る",
     "↑/↓ 行  ←/→ 移动  Shift+←/→ 5×  Esc 返回",
     "↑/↓ 列  ←/→ 移動  Shift+←/→ 5×  Esc 返回", "↑/↓ Satır  ←/→ Taşı  Shift+←/→ 5×  Esc Geri"},

    // ---- SEARCH_MENU ----
    /* SearchTitle */
    {"OStim Scene Browser", "Navigateur de scènes OStim", "OStim-Szenenbrowser", "Browser scene OStim", "Buscador de escenas OStim", "Navegador de cenas OStim", "Przeglądarka scen OStim", "Поиск сцен OStim", "OStim 장면 브라우저", "OStim シーン検索", "OStim 场景浏览", "OStim 場景瀏覽", "OStim sahne tarayıcısı"},
    /* SearchSubActiveFmt */
    {"Category: %s  •  Found: %d  •  Filter: %dP",
     "Catégorie : %s  •  Trouvé : %d  •  Filtre : %dP",
     "Kategorie: %s  •  Gefunden: %d  •  Filter: %dP",
     "Categoria: %s  •  Trovate: %d  •  Filtro: %dP",
     "Categoría: %s  •  Halladas: %d  •  Filtro: %dP",
     "Categoria: %s  •  Achadas: %d  •  Filtro: %dP",
     "Kategoria: %s  •  Znalez.: %d  •  Filtr: %dP",
     "Категория: %s  •  Найдено: %d  •  Фильтр: %dP",
     "분류: %s  •  검색됨: %d  •  필터: %dP",
     "分類: %s  •  件数: %d  •  フィルタ: %dP",
     "分类: %s  •  找到: %d  •  筛选: %dP",
     "分類: %s  •  找到: %d  •  篩選: %dP", "Kategori: %s  •  Bulunan: %d  •  Filtre: %dP"},
    /* SearchSubIdleFmt */
    {"Category: %s  •  Found: %d  •  All (1P-5P)",
     "Catégorie : %s  •  Trouvé : %d  •  Tous (1P-5P)",
     "Kategorie: %s  •  Gefunden: %d  •  Alle (1P-5P)",
     "Categoria: %s  •  Trovate: %d  •  Tutte (1P-5P)",
     "Categoría: %s  •  Halladas: %d  •  Todas (1P-5P)",
     "Categoria: %s  •  Achadas: %d  •  Todas (1P-5P)",
     "Kategoria: %s  •  Znalez.: %d  •  Wszyst. (1P-5P)",
     "Категория: %s  •  Найдено: %d  •  Все (1P-5P)",
     "분류: %s  •  검색됨: %d  •  전체 (1P-5P)",
     "分類: %s  •  件数: %d  •  すべて (1P-5P)",
     "分类: %s  •  找到: %d  •  全部 (1P-5P)",
     "分類: %s  •  找到: %d  •  全部 (1P-5P)", "Kategori: %s  •  Bulunan: %d  •  Tümü (1P-5P)"},
    /* SearchLabel */
    {"Search", "Recherche", "Suche", "Cerca", "Buscar", "Buscar", "Szukaj", "Поиск", "검색", "検索", "搜索", "搜尋", "Arama"},
    /* SearchPlaceholder */
    {"Search: [ / or F to type name ]",
     "Recherche : [ / ou F pour taper ]",
     "Suche: [ / oder F zum Tippen ]",
     "Cerca: [ / o F per digitare ]",
     "Buscar: [ / o F para escribir ]",
     "Buscar: [ / ou F para digitar ]",
     "Szukaj: [ / lub F aby wpisać ]",
     "Поиск: [ / или F — ввести название ]",
     "검색: [ / 또는 F 입력 ]",
     "検索: [ / または F で入力 ]",
     "搜索: [ 按 / 或 F 输入名称 ]",
     "搜尋: [ 按 / 或 F 輸入名稱 ]", "Ara: [ ad yazmak için / veya F ]"},
    /* SearchMatchesTypingFmt */
    {"%d matches  •  TYPING", "%d rés.  •  SAISIE", "%d Treffer  •  TIPPEN", "%d ris.  •  DIGITA", "%d coinc.  •  ESCR.", "%d res.  •  DIGIT.", "%d wyn.  •  WPIS.", "%d совп.  •  ВВОД", "%d 일치  •  입력 중", "%d件  •  入力中", "%d 匹配  •  输入中", "%d 符合  •  輸入中", "%d eşleşme  •  YAZILIYOR"},
    /* SearchMatchesClearFmt */
    {"%d matches  [Del clear]", "%d rés.  [Suppr eff.]", "%d Treffer  [Entf leer]", "%d ris.  [Canc pul.]", "%d coinc.  [Supr limp.]", "%d res.  [Del limp.]", "%d wyn.  [Del czyść]", "%d совп.  [Del сброс]", "%d 일치  [Del 지우기]", "%d件  [Del クリア]", "%d 匹配  [Del 清除]", "%d 符合  [Del 清除]", "%d eşleşme  [Del temizle]"},
    /* SearchTotalFmt */
    {"Total: %d", "Total : %d", "Gesamt: %d", "Totale: %d", "Total: %d", "Total: %d", "Razem: %d", "Всего: %d", "전체: %d", "合計: %d", "总计: %d", "總計: %d", "Toplam: %d"},
    /* SearchPackFmt — pack, scenes found with the current query/filters, (pack total) */
    {"◄ Pack: %s — %d (%d) ►", "◄ Pack : %s — %d (%d) ►", "◄ Pack: %s — %d (%d) ►", "◄ Pack: %s — %d (%d) ►", "◄ Pack: %s — %d (%d) ►", "◄ Pacote: %s — %d (%d) ►", "◄ Paczka: %s — %d (%d) ►", "◄ Пак: %s — %d (%d) ►", "◄ 팩: %s — %d (%d) ►", "◄ パック: %s — %d (%d) ►", "◄ 动作包: %s — %d (%d) ►", "◄ 動作包: %s — %d (%d) ►", "◄ Paket: %s — %d (%d) ►"},
    /* SearchPackFallbackFmt */
    {"Pack: %s — %d (%d)", "Pack : %s — %d (%d)", "Pack: %s — %d (%d)", "Pack: %s — %d (%d)", "Pack: %s — %d (%d)", "Pacote: %s — %d (%d)", "Paczka: %s — %d (%d)", "Пак: %s — %d (%d)", "팩: %s — %d (%d)", "パック: %s — %d (%d)", "动作包: %s — %d (%d)", "動作包: %s — %d (%d)", "Paket: %s — %d (%d)"},
    /* SearchPackHint */
    {"Q/E — pack  |  PgUp/PgDn — page",
     "Q/E — pack  |  PgUp/PgDn — page",
     "Q/E — Pack  |  Bild↑/↓ — Seite",
     "Q/E — cambia pack  |  PgSu/Giù — pag.",
     "Q/E — cambiar pack  |  Re/AvPág — pág.",
     "Q/E — trocar pacote  |  PgUp/Dn — pág.",
     "Q/E — zmień paczkę  |  PgUp/Dn — str.",
     "Q/E — пак  |  PgUp/PgDn — стр.",
     "Q/E — 팩 전환  |  PgUp/PgDn — 페이지",
     "Q/E — パック切替  |  PgUp/Dn — ページ",
     "Q/E — 切换包  |  PgUp/PgDn — 翻页",
     "Q/E — 切換包  |  PgUp/PgDn — 翻頁", "Q/E — paket  |  PgUp/PgDn — sayfa"},
    /* SearchEmptyQueryFmt */
    {"No scenes matching \"%s\"",
     "Aucune scène pour « %s »",
     "Keine Szenen für „%s“",
     "Nessuna scena per «%s»",
     "Sin escenas para «%s»",
     "Nenhuma cena para \"%s\"",
     "Brak scen dla „%s”",
     "Нет сцен по запросу «%s»",
     "\"%s\"에 맞는 장면 없음",
     "「%s」に一致するシーンなし",
     "未找到匹配“%s”的场景",
     "找不到符合「%s」的場景", "\"%s\" ile eşleşen sahne yok"},
    /* SearchEmptyFilter */
    {"No scenes for selected pack & category",
     "Aucune scène pour ce pack et catégorie",
     "Keine Szenen für Pack & Kategorie",
     "Nessuna scena per pack e categoria",
     "Sin escenas para el pack y categoría",
     "Sem cenas para este pacote e categoria",
     "Brak scen dla tej paczki i kategorii",
     "Нет сцен для выбранного пака и категории",
     "선택한 팩과 분류에 장면 없음",
     "選択したパック・分類にシーンなし",
     "所选动作包和分类下无场景",
     "所選動作包和分類下無場景", "Seçili paket ve kategoride sahne yok"},
    /* SearchFooterTyping */
    {"Typing  Bksp Del  Del Clear  ↑/↓ List  Enter/Esc Done",
     "Saisie  Retour Eff.  Suppr Vider  ↑/↓ Liste  Entrée/Échap OK",
     "Tippen  Bksp Löschen  Entf Leer  ↑/↓ Liste  Enter/Esc Fertig",
     "Digita  Bksp Canc.  Canc Pul.  ↑/↓ Lista  Invio/Esc Fine",
     "Escrib.  Bksp Borr.  Supr Limp.  ↑/↓ Lista  Enter/Esc Listo",
     "Digit.  Bksp Apag.  Del Limp.  ↑/↓ Lista  Enter/Esc OK",
     "Wpisyw.  Bksp Usuń  Del Czyść  ↑/↓ Lista  Enter/Esc Gotowe",
     "Ввод текста  Bksp Удал.  Del Очист.  ↑/↓ Список  Enter/Esc Готово",
     "입력 중  Bksp 삭제  Del 지우기  ↑/↓ 목록  Enter/Esc 완료",
     "入力中  Bksp 削除  Del クリア  ↑/↓ 一覧  Enter/Esc 完了",
     "输入中  Bksp 删除  Del 清空  ↑/↓ 列表  Enter/Esc 完成",
     "輸入中  Bksp 刪除  Del 清空  ↑/↓ 清單  Enter/Esc 完成", "Yazılıyor  Bksp Sil  Del Temizle  ↑/↓ Liste  Enter/Esc Bitti"},
    /* SearchFooterQueryFmt (Del clears: shown in the search bar) */
    {"F Search  ←/→ Cat.  Q/E Pack  R Stage  X Expand  Enter Start  %d/%d",
     "F Cherch.  ←/→ Cat.  Q/E Pack  R Étape  X Déplier  Entrée OK  %d/%d",
     "F Suche  ←/→ Kat.  Q/E Pack  R Phase  X Aufklapp.  Enter Start  %d/%d",
     "F Cerca  ←/→ Cat.  Q/E Pack  R Fase  X Espandi  Invio Avvia  %d/%d",
     "F Buscar  ←/→ Cat.  Q/E Pack  R Fase  X Expandir  Enter Ini.  %d/%d",
     "F Buscar  ←/→ Cat.  Q/E Pack  R Fase  X Expandir  Enter Ini.  %d/%d",
     "F Szukaj  ←/→ Kat.  Q/E Pacz.  R Etap  X Rozwiń  Enter Start  %d/%d",
     "F Поиск  ←/→ Кат.  Q/E Пак  R Этап  X Раскрыть  Enter Старт  %d/%d",
     "F 검색  ←/→ 분류  Q/E 팩  R 단계  X 펼치기  Enter 시작  %d/%d",
     "F 検索  ←/→ 分類  Q/E パック  R 段階  X 展開  Enter 開始  %d/%d",
     "F 搜索  ←/→ 分类  Q/E 包  R 阶段  X 展开  Enter 开始  %d/%d",
     "F 搜尋  ←/→ 分類  Q/E 包  R 階段  X 展開  Enter 開始  %d/%d", "F Ara  ←/→ Kat.  Q/E Paket  R Aşama  X Genişlet  Enter Başlat  %d/%d"},
    /* SearchFooterDefaultFmt (PgUp/PgDn: shown in the pack bar) */
    {"F Search  ←/→ Cat.  Q/E Pack  R Stage  X Expand  Enter Start  %d/%d",
     "F Cherch.  ←/→ Cat.  Q/E Pack  R Étape  X Déplier  Entrée OK  %d/%d",
     "F Suche  ←/→ Kat.  Q/E Pack  R Phase  X Aufklapp.  Enter Start  %d/%d",
     "F Cerca  ←/→ Cat.  Q/E Pack  R Fase  X Espandi  Invio Avvia  %d/%d",
     "F Buscar  ←/→ Cat.  Q/E Pack  R Fase  X Expandir  Enter Ini.  %d/%d",
     "F Buscar  ←/→ Cat.  Q/E Pack  R Fase  X Expandir  Enter Ini.  %d/%d",
     "F Szukaj  ←/→ Kat.  Q/E Pacz.  R Etap  X Rozwiń  Enter Start  %d/%d",
     "F Поиск  ←/→ Кат.  Q/E Пак  R Этап  X Раскрыть  Enter Старт  %d/%d",
     "F 검색  ←/→ 분류  Q/E 팩  R 단계  X 펼치기  Enter 시작  %d/%d",
     "F 検索  ←/→ 分類  Q/E パック  R 段階  X 展開  Enter 開始  %d/%d",
     "F 搜索  ←/→ 分类  Q/E 包  R 阶段  X 展开  Enter 开始  %d/%d",
     "F 搜尋  ←/→ 分類  Q/E 包  R 階段  X 展開  Enter 開始  %d/%d", "F Ara  ←/→ Kat.  Q/E Paket  R Aşama  X Genişlet  Enter Başlat  %d/%d"},
    /* SearchStageAll — stage tabs: position in a pack's ordered "Next" sequence */
    {"All stages", "Toutes", "Alle Phasen", "Tutte le fasi", "Todas", "Todas", "Wszystkie", "Все этапы", "모든 단계", "全段階", "全部阶段", "全部階段", "Tüm aşamalar"},
    /* SearchStageFirst */
    {"First", "Débuts", "Anfang", "Inizi", "Inicios", "Inícios", "Początki", "Первые", "처음", "最初", "开头", "開頭", "Başlangıç"},
    /* SearchStageMiddle */
    {"Middle", "Milieu", "Mitte", "Intermedie", "Intermedias", "Intermediárias", "Środkowe", "Промежуточные", "중간", "途中", "中间", "中間", "Orta"},
    /* SearchStageLast */
    {"Endings", "Fins", "Enden", "Finali", "Finales", "Finais", "Zakończenia", "Окончания", "마무리", "終わり", "结尾", "結尾", "Bitişler"},
    /* SearchEmptyStage */
    {"No scenes at this stage: no Next-chains here",
     "Aucune scène à cette étape : pas de chaîne « Suivant »",
     "Keine Szenen dieser Phase: keine Weiter-Ketten",
     "Nessuna scena in questa fase: niente catene «Avanti»",
     "Sin escenas de esta fase: no hay cadenas «Siguiente»",
     "Sem cenas nesta fase: não há cadeias \"Próximo\"",
     "Brak scen tego etapu: brak łańcuchów „Dalej”",
     "Нет сцен этого этапа: нет цепочек «Далее»",
     "이 단계의 장면 없음: '다음' 연결 없음",
     "この段階のシーンなし:「次へ」の連続なし",
     "此阶段无场景:没有“下一步”链",
     "此階段無場景:沒有「下一步」鏈", "Bu aşamada sahne yok: burada Sonraki zinciri yok"},

    // ---- FURNITURE_MENU ----
    /* FurnTitle */
    {"Select Furniture", "Choisir un meuble", "Möbel wählen", "Seleziona mobili", "Elegir mueble", "Escolher móvel", "Wybierz mebel", "Выбор мебели", "가구 선택", "家具を選択", "选择家具", "選擇家具", "Mobilya seç"},
    /* FurnSubFmt */
    {"Nearby objects detected: %d",
     "Objets détectés à proximité : %d",
     "Objekte in der Nähe: %d",
     "Oggetti rilevati vicini: %d",
     "Objetos cercanos detectados: %d",
     "Objetos próximos detectados: %d",
     "Wykryte obiekty w pobliżu: %d",
     "Обнаружено объектов поблизости: %d",
     "감지된 주변 가구: %d",
     "検出された近くの家具: %d",
     "附近检测到的家具: %d",
     "附近偵測到的家具: %d", "Algılanan yakın nesne: %d"},
    /* FurnGroundPos */
    {"On ground (current position)",
     "Au sol (position actuelle)",
     "Am Boden (aktuelle Position)",
     "A terra (posizione attuale)",
     "En el suelo (posición actual)",
     "No chão (posição atual)",
     "Na ziemi (obecna pozycja)",
     "На земле (текущая позиция)",
     "바닥 (현재 위치)",
     "地面 (現在位置)",
     "地面 (当前位置)",
     "地面 (目前位置)", "Yerde (mevcut konum)"},
    /* FurnRescan */
    {"↻ Scan nearby furniture",
     "↻ Scanner les meubles proches",
     "↻ Möbel in der Nähe scannen",
     "↻ Scansiona mobili vicini",
     "↻ Escanear muebles cercanos",
     "↻ Escanear móveis próximos",
     "↻ Skanuj meble w pobliżu",
     "↻ Сканировать мебель рядом",
     "↻ 주변 가구 다시 검색",
     "↻ 近くの家具を再スキャン",
     "↻ 重新扫描附近家具",
     "↻ 重新掃描附近家具", "↻ Yakındaki mobilyaları tara"},
    /* FurnFooter */
    {"↑/↓ Select   Enter Apply   Esc Back",
     "↑/↓ Choisir   Entrée Appliquer   Échap Retour",
     "↑/↓ Wahl   Enter Anwenden   Esc Zurück",
     "↑/↓ Scegli   Invio Applica   Esc Indietro",
     "↑/↓ Elegir   Enter Aplicar   Esc Atrás",
     "↑/↓ Escolher   Enter Aplicar   Esc Voltar",
     "↑/↓ Wybór   Enter Zastosuj   Esc Wstecz",
     "↑/↓ Выбор   Enter Применить   Esc Назад",
     "↑/↓ 선택   Enter 적용   Esc 뒤로",
     "↑/↓ 選択   Enter 適用   Esc 戻る",
     "↑/↓ 选择   Enter 应用   Esc 返回",
     "↑/↓ 選擇   Enter 套用   Esc 返回", "↑/↓ Seç   Enter Uygula   Esc Geri"},

    // ---- SETTINGS_MENU Chrome & Actions ----
    /* SettingsTitle */
    {"OStimGTA Settings", "Paramètres OStimGTA", "OStimGTA-Einstellungen", "Impostazioni OStimGTA", "Ajustes de OStimGTA", "Configurações OStimGTA", "Ustawienia OStimGTA", "Настройки OStimGTA", "OStimGTA 설정", "OStimGTA 設定", "OStimGTA 设置", "OStimGTA 設定", "OStimGTA Ayarları"},
    /* SettingsSubFmt */
    {"Tab: %s (%d)  •  Instant  •  OStimGTA.ini",
     "Onglet : %s (%d)  •  Direct  •  OStimGTA.ini",
     "Reiter: %s (%d)  •  Sofort  •  OStimGTA.ini",
     "Scheda: %s (%d)  •  Subito  •  OStimGTA.ini",
     "Pestaña: %s (%d)  •  Inmed.  •  OStimGTA.ini",
     "Aba: %s (%d)  •  Imediato  •  OStimGTA.ini",
     "Zakł.: %s (%d)  •  Od razu  •  OStimGTA.ini",
     "Раздел: %s (%d)  •  Сразу  •  OStimGTA.ini",
     "탭: %s (%d)  •  즉시 적용  •  OStimGTA.ini",
     "タブ: %s (%d)  •  即時反映  •  OStimGTA.ini",
     "分页: %s (%d)  •  即时生效  •  OStimGTA.ini",
     "分頁: %s (%d)  •  即時生效  •  OStimGTA.ini", "Sekme: %s (%d)  •  Anında  •  OStimGTA.ini"},
    /* SettingsSaveIni */
    {"Save to OStimGTA.ini", "Enreg. dans OStimGTA.ini", "In OStimGTA.ini speichern", "Salva in OStimGTA.ini", "Guardar en OStimGTA.ini", "Salvar em OStimGTA.ini", "Zapisz do OStimGTA.ini", "Сохранить в OStimGTA.ini", "OStimGTA.ini에 저장", "OStimGTA.ini に保存", "保存到 OStimGTA.ini", "儲存到 OStimGTA.ini", "OStimGTA.ini'ye kaydet"},
    /* SettingsResetDefaults */
    {"Reset to Defaults", "Réinitialiser par défaut", "Auf Standard zurücksetzen", "Ripristina predefiniti", "Restablecer valores", "Restaurar padrões", "Przywróć domyślne", "Сбросить настройки по умолчанию", "기본값으로 초기화", "デフォルトに戻す", "恢复默认设置", "重設為預設值", "Varsayılanlara sıfırla"},
    /* SettingsFooter */
    {"Q/E Tab | ↑/↓ Item | ←/→ Change | Esc Back",
     "Q/E Onglet | ↑/↓ Option | ←/→ Changer | Échap Retour",
     "Q/E Reiter | ↑/↓ Punkt | ←/→ Ändern | Esc Zurück",
     "Q/E Scheda | ↑/↓ Voce | ←/→ Cambia | Esc Indietro",
     "Q/E Pestaña | ↑/↓ Opción | ←/→ Cambiar | Esc Atrás",
     "Q/E Aba | ↑/↓ Item | ←/→ Alterar | Esc Voltar",
     "Q/E Zakł. | ↑/↓ Opcja | ←/→ Zmień | Esc Wstecz",
     "Q/E Вкладка | ↑/↓ Пункт | ←/→ Изменить | Esc Назад",
     "Q/E 탭 | ↑/↓ 항목 | ←/→ 변경 | Esc 뒤로",
     "Q/E タブ | ↑/↓ 項目 | ←/→ 変更 | Esc 戻る",
     "Q/E 分页 | ↑/↓ 选项 | ←/→ 更改 | Esc 返回",
     "Q/E 分頁 | ↑/↓ 選項 | ←/→ 變更 | Esc 返回", "Q/E Sekme | ↑/↓ Öğe | ←/→ Değiştir | Esc Geri"},

    // ---- Settings Tab 1: General ----
    /* SetLanguage */
    {"Language", "Langue", "Sprache", "Lingua", "Idioma", "Idioma", "Język", "Язык", "언어", "言語", "语言", "語言", "Dil"},
    /* SetResetPosOnEnd */
    {"Reset position on end", "Rétablir position à la fin", "Position am Ende zurücks.", "Ripristina pos. alla fine", "Restablecer pos. al final", "Restaurar pos. no final", "Przywróć pozycję na końcu", "Возврат позиции в конце", "종료 시 위치 복원", "終了時に位置を戻す", "结束时还原位置", "結束時還原位置", "Bitince konumu sıfırla"},
    /* SetAutoScaleActors */
    {"Auto-scale actors", "Échelle auto des acteurs", "Akteure auto-skalieren", "Scala auto attori", "Auto-escalar actores", "Auto-escala de atores", "Auto-skalowanie aktorów", "Авто-масштаб актёров", "배우 자동 크기 조절", "アクター自動スケール", "自动缩放角色", "自動縮放角色", "Oyuncuları oto ölçekle"},
    /* SetContactIK */
    {"Hand-to-body contact (IK)", "IK de contact (Contact IK)", "Kontakt-IK (Contact IK)", "IK di contatto (Contact IK)", "IK de contacto (Contact IK)", "IK de contato (Contact IK)", "Kontaktowe IK (Contact IK)", "Контакт рук с телом", "접촉 IK (Contact IK)", "コンタクトIK", "接触逆运动学 (Contact IK)", "接觸逆運動學 (Contact IK)", "El-vücut teması (IK)"},
    /* SetHeadIK */
    {"Head & neck tracking", "IK tête et cou", "Kopf- & Nacken-IK", "IK testa e collo", "IK de cabeza y cuello", "IK de cabeça e pescoço", "IK głowy i szyi", "Поворот головы и шеи", "머리·목 IK", "頭・首IK", "头颈IK", "頭頸IK", "Baş ve boyun takibi"},
    /* SetLegIK */
    {"Planted feet on floor", "IK des pieds au sol", "Fuß-Boden-IK", "IK piedi a terra", "IK de pies apoyados", "IK de pés apoiados", "IK stóp na podłożu", "Упор ног на пол", "발 고정 IK", "接地足IK", "脚部着地IK", "腳部著地IK", "Ayakları yere sabitle"},
    /* SetBodyPhysics */
    {"Body physics", "Physique du corps", "Körperphysik", "Fisica del corpo", "Física corporal", "Física corporal", "Fizyka ciała", "Физика тел", "바디 물리", "ボディ物理", "身体物理", "身體物理", "Vücut fiziği"},
    /* SetBodyPhysStrength */
    {"Body physics strength", "Intensité physique corps", "Körperphysik-Stärke", "Intensità fisica corpo", "Intensidad física corp.", "Intensidade física corp.", "Siła fizyki ciała", "Сила физики тел", "바디 물리 강도", "ボディ物理の強さ", "身体物理强度", "身體物理強度", "Vücut fiziği gücü"},
    /* SetHairBaldFix */
    {"Hair baldness fix", "Correctif cheveux (calvitie)", "Haar-Glatzen-Fix", "Fix calvizie capelli", "Corrección calvicie", "Correção de calvície", "Poprawka łysienia włosów", "Фикс лысины волос", "헤어 탈모 수정", "ヘア禿げ修正", "头发秃顶修复", "頭髮禿頂修復", "Saç kelliği düzeltmesi"},
    /* SetNpcSearchRadius */
    {"NPC search radius", "Rayon recherche PNJ", "NPC-Suchradius", "Raggio ricerca NPC", "Radio búsqueda NPC", "Raio de busca NPC", "Promień szukania NPC", "Радиус поиска NPC", "NPC 검색 반경", "NPC検索半径", "NPC搜索半径", "NPC搜尋半徑", "NPC arama yarıçapı"},
    /* SetFurnSearchRadius */
    {"Furniture search radius", "Rayon recherche meubles", "Möbel-Suchradius", "Raggio ricerca mobili", "Radio búsqueda muebles", "Raio de busca móveis", "Promień szukania mebli", "Радиус поиска мебели", "가구 검색 반경", "家具検索半径", "家具搜索半径", "家具搜尋半徑", "Mobilya arama yarıçapı"},
    /* SetAutoUseFurniture */
    {"Auto-select furniture", "Choix auto de meuble", "Möbel auto-wählen", "Scelta auto mobili", "Auto-elegir mueble", "Auto-escolher móvel", "Auto-wybór mebli", "Авто-выбор мебели", "가구 자동 선택", "家具を自動選択", "自动选择家具", "自動選擇家具", "Mobilyayı oto seç"},
    /* SetSuppressWanted */
    {"Suppress wanted level", "Bloquer indice de recherche", "Fahndungslevel unterdrücken", "Disattiva livello sospetto", "Suprimir nivel de búsqueda", "Suprimir nível de procurado", "Blokuj poziom pościgu", "Подавлять розыск в сцене", "수배 레벨 억제", "手配度を抑制", "场景中屏蔽通缉", "場景中屏蔽通緝", "Aranma seviyesini bastır"},
    /* SetPenetrationAim */
    {"Penetration aiming", "Visée de pénétration", "Penetrations-Ausrichtung", "Mira penetrazione", "Guía de penetración", "Mira de penetração", "Celowanie penetracji", "Наведение при проникновении", "삽입 조준", "挿入の照準", "插入对准", "插入對準", "Penetrasyon hizalama"},
    /* SetMaxPartnerScale */
    {"Max partner resize", "Redim. max du partenaire", "Max. Partner-Skalierung", "Ridimens. max partner", "Escala máx. de pareja", "Escala máx. do parceiro", "Maks. skalowanie partnera", "Макс. изменение роста партнёра", "파트너 최대 크기 변경", "相手の最大サイズ変更", "伴侣最大缩放", "伴侶最大縮放", "Azami partner ölçekleme"},

    // ---- Settings Tab 2: Undressing ----
    /* SetAutoUndress */
    {"Auto-undress", "Déshabillage auto", "Auto-Ausziehen", "Spogliazione auto", "Desvestido automático", "Despir automaticamente", "Auto-rozbieranie", "Авто-раздевание", "자동 탈의", "自動脱衣", "自动脱衣", "自動脫衣", "Otomatik soyunma"},
    /* SetUndressAtStart */
    {"Undress at scene start", "Déshabiller au début", "Zu Beginn ausziehen", "Spoglia all'inizio", "Desvestir al inicio", "Despir no início", "Rozbierz na początku", "Раздевать в начале сцены", "장면 시작 시 탈의", "シーン開始時に脱衣", "场景开始时脱衣", "場景開始時脫衣", "Sahne başında soyun"},
    /* SetPartialUndress */
    {"Partial undressing", "Déshabillage partiel", "Teilweises Ausziehen", "Spogliazione parziale", "Desvestido parcial", "Despir parcialmente", "Częściowe rozbieranie", "Частичное раздевание", "부분 탈의", "部分脱衣", "部分脱衣", "部分脫衣", "Kısmi soyunma"},
    /* SetApplyAnatomy */
    {"Anatomy", "Anatomie", "Anatomie", "Anatomia", "Anatomía", "Anatomia", "Anatomia", "Анатомия", "신체 디테일", "ボディ詳細", "身体细节", "身體細節", "Anatomi"},
    /* SetRedressOnEnd */
    {"Redress on end", "Rhabiller à la fin", "Am Ende anziehen", "Rivesti alla fine", "Vestir al terminar", "Vestir ao encerrar", "Ubierz na końcu", "Одевать при завершении", "종료 시 착의", "終了時に着衣", "结束时穿回衣物", "結束時穿回衣物", "Bitince giyin"},
    /* SetNoDirt */
    {"Don't get dirty", "Ne pas se salir", "Nicht schmutzig werden", "Non sporcarsi", "No ensuciarse", "Não se sujar", "Nie brudzić się", "Не пачкаться (смывать грязь)", "더러워지지 않기", "汚れない", "不沾污垢", "不沾汙垢", "Kirlenme"},

    // ---- Settings Tab 3: Orgasm ----
    /* SetMaleExcMult */
    {"Excitement rate (M)", "Vitesse excitation (H)", "Erregungsrate (M)", "Velocità eccit. (M)", "Vel. excitación (H)", "Taxa excitação (M)", "Tempo podniec. (M)", "Скорость возб. (М)", "흥분 속도 (남)", "興奮速度 (男)", "兴奋速度 (男)", "興奮速度 (男)", "Tahrik hızı (E)"},
    /* SetFemaleExcMult */
    {"Excitement rate (F)", "Vitesse excitation (F)", "Erregungsrate (W)", "Velocità eccit. (F)", "Vel. excitación (M)", "Taxa excitação (F)", "Tempo podniec. (K)", "Скорость возб. (Ж)", "흥분 속도 (여)", "興奮速度 (女)", "兴奋速度 (女)", "興奮速度 (女)", "Tahrik hızı (K)"},
    /* SetExcDecayRate */
    {"Excitement decay", "Baisse d'excitation", "Erregungsabfall", "Calo eccitazione", "Caída de excitación", "Queda de excitação", "Spadek podniecenia", "Спад возбуждения", "흥분 감소율", "興奮減衰率", "兴奋衰减率", "興奮衰減率", "Tahrik azalması"},
    /* SetPostOrgasmExc */
    {"Post-orgasm excitement", "Excitation post-orgasme", "Erregung nach Orgasmus", "Eccit. post-orgasmo", "Excit. post-orgasmo", "Excitação pós-orgasmo", "Podniec. po orgazmie", "Возб. после оргазма", "절정 후 흥분도", "絶頂後の興奮度", "高潮后剩余兴奋", "高潮後剩餘興奮", "Orgazm sonrası tahrik"},
    /* SetClimaxDuration */
    {"Climax duration", "Durée de l'orgasme", "Orgasmus-Dauer", "Durata orgasmo", "Duración del clímax", "Duração do clímax", "Czas trwania orgazmu", "Длительность кульминации", "절정 지속 시간", "絶頂持続時間", "高潮持续时间", "高潮持續時間", "Doruk süresi"},
    /* SetAutoClimaxAnims */
    {"Auto climax animations", "Anim. d'orgasme auto", "Auto-Orgasmus-Anims", "Anim. orgasmo auto", "Anim. clímax auto", "Anim. clímax auto", "Auto-animacja orgazmu", "Авто-анимация оргазма", "자동 절정 애니메이션", "自動絶頂アニメ", "自动高潮动画", "自動高潮動畫", "Oto doruk animasyonları"},
    /* SetEndOnPlayerOrgasm */
    {"End on player orgasm", "Fin à l'orgasme joueur", "Ende bei Spieler-Org.", "Fine a orgasmo gioc.", "Fin al orgasmo jugador", "Fim no orgasmo jogador", "Koniec po org. gracza", "Конец при оргазме игрока", "플레이어 절정 시 종료", "プレイヤー絶頂で終了", "玩家高潮时结束", "玩家高潮時結束", "Oyuncu orgazmında bitir"},
    /* SetEndOnAllOrgasm */
    {"End on all orgasms", "Fin quand tous jouissent", "Ende wenn alle fertig", "Fine a tutti orgasmi", "Fin al orgasmo de todos", "Fim no orgasmo de todos", "Koniec po org. wszystkich", "Конец при оргазме всех", "모두 절정 시 종료", "全員絶頂で終了", "全部高潮时结束", "全部高潮時結束", "Herkes orgazm olunca bitir"},

    // ---- Settings Tab 4: AutoMode ----
    /* SetAutoModeDefault */
    {"Auto-Mode by default", "Mode Auto par défaut", "Auto-Modus als Standard", "Modo Auto predefinito", "Modo Auto por defecto", "Modo Auto padrão", "Tryb Auto domyślnie", "Авто-режим по умолчанию", "기본 자동 모드", "デフォルトでオート", "默认开启自动模式", "預設開啟自動模式", "Oto mod varsayılan"},
    /* SetAutoSpeedControl */
    {"Auto speed control", "Contrôle vitesse auto", "Auto-Tempokontrolle", "Controllo veloc. auto", "Control velocidad auto", "Controle veloc. auto", "Auto-kontrola prędkości", "Авто-контроль скорости", "자동 속도 조절", "自動速度制御", "自动速度控制", "自動速度控制", "Otomatik hız kontrolü"},
    /* SetAutoNextStage */
    {"Auto-Next stage", "Étape suivante auto", "Auto-Weiter (Stufe)", "Avanzamento auto (Next)", "Avance auto (Next)", "Avanço auto (Next)", "Auto-następny etap", "Авто-переход Next", "자동 다음 단계 (Next)", "自動Next進行", "自动下一阶段 (Next)", "自動下一階段 (Next)", "Aşamayı oto ilerlet"},
    /* SetAutoNextLoops */
    {"Loops before Auto-Next", "Boucles avant Auto-Next", "Loops vor Auto-Weiter", "Cicli prima di Auto-Next", "Ciclos antes Auto-Next", "Ciclos antes Auto-Next", "Pętle przed Auto-Next", "Циклов до Auto-Next", "자동 전환 전 반복", "自動Next前のループ数", "自动切换前循环次数", "自動切換前循環次數", "Oto geçiş öncesi döngü"},
    /* SetTransitionBlend */
    {"Stage transition blend", "Fondu de transition", "Übergangs-Blending", "Sfumatura transizione", "Mezcla de transición", "Suavização transição", "Płynność przejść", "Плавность переходов", "단계 전환 블렌딩", "ステージ遷移ブレンド", "阶段过渡平滑", "階段過渡平滑", "Aşama geçiş yumuşatma"},
    /* SetAutoAnimDur */
    {"Scene duration (Auto)", "Durée scène (Auto)", "Szenendauer (Auto)", "Durata scena (Auto)", "Duración escena (Auto)", "Duração cena (Auto)", "Czas sceny (Auto)", "Длительность сцены (Авто)", "장면 지속 시간 (자동)", "シーン時間 (オート)", "场景时长 (自动)", "場景時長 (自動)", "Sahne süresi (Oto)"},
    /* SetAutoForeplayThresh */
    {"Foreplay threshold", "Seuil préliminaires", "Vorspiel-Schwelle", "Soglia preliminari", "Umbral preliminares", "Limite preliminares", "Próg gry wstępnej", "Порог прелюдии", "전희 임계값", "前戯しきい値", "前戏阈值", "前戲閾值", "Ön sevişme eşiği"},
    /* SetAutoForeplayDur */
    {"Foreplay duration", "Durée préliminaires", "Vorspiel-Dauer", "Durata preliminari", "Duración preliminares", "Duração preliminares", "Czas gry wstępnej", "Длительность прелюдии", "전희 지속 시간", "前戯時間", "前戏时长", "前戲時長", "Ön sevişme süresi"},
    /* SetAutoPullout */
    {"Auto-pullout before climax", "Retrait auto (Pullout)", "Auto-Pullout", "Pullout automatico", "Pullout automático", "Pullout automático", "Auto-Pullout", "Авто-финиш снаружи", "자동 풀아웃 (Pullout)", "自動プルアウト", "自动抽出 (Pullout)", "自動抽出 (Pullout)", "Doruktan önce oto geri çek"},
    /* SetAutoPulloutThresh */
    {"Auto-pullout threshold", "Seuil Pullout", "Pullout-Schwelle", "Soglia Pullout", "Umbral Pullout", "Limite Pullout", "Próg Pullout", "Порог авто-финиша", "풀아웃 임계값", "プルアウト閾値", "抽出阈值", "抽出閾值", "Oto geri çekme eşiği"},

    // ---- Settings Tab 5: Audio & Facial ----
    /* SetEnableAudio */
    {"OStim audio", "Audio OStim", "OStim-Audio", "Audio OStim", "Audio OStim", "Áudio OStim", "Dźwięk OStim", "Звуки OStim", "OStim 오디오", "OStim 音声", "OStim 音效", "OStim 音效", "OStim sesleri"},
    /* SetAudioVolume */
    {"Master volume", "Volume général", "Gesamtlautstärke", "Volume principale", "Volumen general", "Volume geral", "Głośność główna", "Общая громкость", "마스터 볼륨", "マスター音量", "主音量", "主音量", "Ana ses düzeyi"},
    /* SetMoanVolume */
    {"Moan volume", "Volume gémissements", "Stöhn-Lautstärke", "Volume gemiti", "Volumen gemidos", "Volume gemidos", "Głośność jęków", "Громкость стонов", "신음 볼륨", "喘ぎ声音量", "呻吟音量", "呻吟音量", "İnleme sesi"},
    /* SetSfxVolume */
    {"SFX volume", "Volume effets (SFX)", "Effekt-Lautstärke (SFX)", "Volume effetti (SFX)", "Volumen efectos (SFX)", "Volume efeitos (SFX)", "Głośność efektów (SFX)", "Громкость эффектов (SFX)", "효과음 볼륨 (SFX)", "効果音音量 (SFX)", "特效音量 (SFX)", "特效音量 (SFX)", "Efekt sesi"},
    /* SetMoanInterval */
    {"Moan interval", "Intervalle gémissements", "Stöhn-Intervall", "Intervallo gemiti", "Intervalo gemidos", "Intervalo gemidos", "Interwał jęków", "Интервал стонов", "신음 간격", "喘ぎ声間隔", "呻吟间隔", "呻吟間隔", "İnleme aralığı"},
    /* SetStrokeFoley */
    {"Rhythm & skin slap SFX", "Sons de rythme (Foley)", "Rhythmus-Foley", "Suoni ritmo (Foley)", "Sonidos ritmo (Foley)", "Sons de ritmo (Foley)", "Dźwięki rytmu (Foley)", "Звуки ритма и шлепков", "리듬 효과음 (Foley)", "リズム効果音 (Foley)", "节奏拟音 (Foley)", "節奏擬音 (Foley)", "Ritim ve ten sesi efekti"},
    /* SetEnableFacial */
    {"Facial expressions", "Expressions faciales", "Gesichtsausdrücke", "Espressioni facciali", "Expresiones faciales", "Expressões faciais", "Mimika twarzy", "Мимика лица", "얼굴 표정", "表情アニメ", "面部表情", "面部表情", "Yüz ifadeleri"},
    /* SetUseNativeMood */
    {"Base GTA facial mood", "Humeur PNJ (Native)", "NPC-Stimmung (Native)", "Umore NPC (Native)", "Ánimo NPC (Native)", "Humor NPC (Native)", "Nastrój NPC (Native)", "Базовые эмоции лица NPC", "NPC 기분 (Native)", "NPCムード (Native)", "NPC情绪 (Native)", "NPC情緒 (Native)", "GTA temel yüz ifadesi"},
    /* SetFacialIntensity */
    {"Facial intensity", "Intensité faciale", "Mimik-Intensität", "Intensità facciale", "Intensidad facial", "Intensidade facial", "Intensywność mimiki", "Интенсивность мимики", "표정 강도", "表情の強度", "表情强度", "表情強度", "Yüz ifadesi yoğunluğu"},

    // ---- Settings Tab 6: Camera & HUD ----
    /* SetFreeCamAutoStart */
    {"Auto FreeCam on start", "FreeCam auto au début", "Auto-FreeCam beim Start", "FreeCam auto all'avvio", "FreeCam auto al iniciar", "FreeCam auto ao iniciar", "Auto FreeCam na starcie", "Авто FreeCam при старте", "시작 시 자동 FreeCam", "開始時にFreeCam自動", "开始时自动自由镜头", "開始時自動自由鏡頭", "Başlarken serbest kamera"},
    /* SetFreeCamOrbit */
    {"FreeCam: orbit around scene", "FreeCam en mode Orbite", "FreeCam im Orbit-Modus", "FreeCam modalità Orbita", "FreeCam modo Órbita", "FreeCam modo Órbita", "FreeCam w trybie Orbit", "FreeCam: вращение вокруг сцены", "FreeCam 궤도 모드", "FreeCam オービット", "自由镜头环绕模式", "自由鏡頭環繞模式", "Serbest kamera: yörünge"},
    /* SetFreeCamSpeed */
    {"FreeCam speed", "Vitesse FreeCam", "FreeCam-Tempo", "Velocità FreeCam", "Velocidad FreeCam", "Velocidade FreeCam", "Prędkość FreeCam", "Скорость FreeCam", "FreeCam 속도", "FreeCam 速度", "自由镜头速度", "自由鏡頭速度", "Serbest kamera hızı"},
    /* SetFreeCamFov */
    {"Camera FOV", "FOV caméra", "Kamera-FOV", "FOV telecamera", "FOV cámara", "FOV da câmera", "FOV kamery", "FOV камеры", "카메라 FOV", "カメラFOV", "镜头视野 (FOV)", "鏡頭視野 (FOV)", "Kamera FOV"},
    /* SetShowExcBars */
    {"Excitement bars", "Barres d'excitation", "Erregungsbalken", "Barre eccitazione", "Barras de excitación", "Barras de excitação", "Paski podniecenia", "Полосы возбуждения", "흥분도 게이지", "興奮度バー", "兴奋度条", "興奮度條", "Tahrik çubukları"},
    /* SetMatchBarColor */
    {"Gender bar colors", "Couleur par genre", "Balkenfarbe nach Geschl.", "Colori barre per sesso", "Color barras por sexo", "Cor barras por gênero", "Kolor pasków wg płci", "Цвет полос по полу", "성별별 게이지 색상", "性別ごとのバー色", "按性别着色进度条", "按性別著色進度條", "Cinsiyete göre çubuk rengi"},
    /* SetShowKeyHints */
    {"Key hints (65%)", "Aide touches (65%)", "Tastenhinweise (65%)", "Suggerimenti tasti (65%)", "Ayuda de teclas (65%)", "Dicas de teclas (65%)", "Podpowiedzi klawiszy", "Подсказки клавиш (65%)", "단축키 힌트 (65%)", "キーヒント (65%)", "按键提示 (65%)", "按鍵提示 (65%)", "Tuş ipuçları (%65)"},
    /* SetGamepadEnabled */
    {"Gamepad support", "Manette", "Controller", "Controller", "Mando", "Controle", "Kontroler", "Поддержка геймпада", "게임패드 지원", "コントローラー対応", "手柄支持", "手把支援", "Gamepad desteği"},
    /* SetGamepadStickSens */
    {"Gamepad stick sens.", "Sensibilité stick", "Stick-Empfindl.", "Sensibilità stick", "Sensib. stick", "Sensib. analógico", "Czułość drążka", "Чувствит. стика", "스틱 감도", "スティック感度", "摇杆灵敏度", "搖桿靈敏度", "Çubuk hassasiyeti"},
    /* SetGamepadDeadzone */
    {"Gamepad deadzone", "Zone morte stick", "Stick-Totzone", "Zona morta stick", "Zona muerta", "Zona morta", "Martwa strefa", "Мёртвая зона стика", "스틱 데드존", "デッドゾーン", "摇杆死区", "搖桿死區", "Gamepad ölü bölgesi"},
    /* SetGamepadInvertY */
    {"Gamepad invert Y", "Inverser axe Y", "Y-Achse invertieren", "Inverti asse Y", "Invertir eje Y", "Inverter eixo Y", "Odwróć oś Y", "Инверсия оси Y", "Y축 반전", "Y軸反転", "反转Y轴", "反轉Y軸", "Gamepad Y ekseni ters"},
    /* SetGamepadMenuChord */
    {"Menu open chord", "Accord ouv. menu", "Menü-Tastenkombi", "Combo apri menu", "Combo abrir menú", "Combo abrir menu", "Skrót menu", "Комбинация меню", "메뉴 열기 조합", "メニュー開閉組合せ", "打开菜单组合键", "開啟選單組合鍵", "Menü açma kombinasyonu"},
    /* SetGamepadEndScene */
    {"End scene bind", "Fin de scène", "Szene beenden", "Termina scena", "Finalizar escena", "Encerrar cena", "Zakończ scenę", "Завершить сцену", "장면 종료 버튼", "シーン終了操作", "结束场景按键", "結束場景按鍵", "Sahne bitirme ataması"},
    /* SetGamepadBindSpeed */
    {"Speed - / + bind", "Vitesse - / +", "Tempo - / +", "Velocità - / +", "Velocidad - / +", "Velocidade - / +", "Tempo - / +", "Скорость - / +", "속도 - / + 버튼", "速度 - / + 操作", "速度 - / + 按键", "速度 - / + 按鍵", "Hız - / + ataması"},
    /* SetGamepadBindAutoMode */
    {"Auto-Mode bind", "Mode Auto", "Auto-Modus", "Modalità Auto", "Modo Auto", "Modo Auto", "Tryb Auto", "Авто-режим", "자동 모드 버튼", "オートモード", "自动模式按键", "自動模式按鍵", "Oto mod ataması"},
    /* SetGamepadBindPullout */
    {"Pullout / Climax", "Retrait / Org.", "Rückzug / Org.", "Ritiro / Climax", "Retirada / Clímax", "Retirada / Clímax", "Finał / Orgazm", "Финал / Оргазм", "절정 / 빼기 버튼", "絶頂 / フィニッシュ", "高潮 / 抽出按键", "高潮 / 抽出按鍵", "Geri çek / Doruk"},
    /* SetGamepadBindFreeCam */
    {"FreeCam bind", "Caméra libre", "Freie Kamera", "Telecam. libera", "Cámara libre", "Câmera livre", "Wolna kamera", "Свободн. камера", "자유 카메라 버튼", "フリーカメラ", "自由镜头按键", "自由鏡頭按鍵", "Serbest kamera ataması"},
    /* SetGamepadBindCineCam */
    {"Cinematic / POV", "Cinéma / POV", "Kino / POV", "Cinema / POV", "Cine / POV", "Cinema / POV", "Kino / POV", "Кино / POV", "시네마틱 / POV", "シネマ / POV", "电影 / POV 按键", "電影 / POV 按鍵", "Sinematik / POV"},
    /* SetGamepadBindSwapRoles */
    {"Swap roles bind", "Inverser rôles", "Rollen tauschen", "Scambia ruoli", "Cambiar roles", "Trocar papéis", "Zamień role", "Смена ролей", "역할 전환 버튼", "役割切替", "切换角色按键", "切換角色按鍵", "Rol değiştirme ataması"},
    /* SetGamepadBindSearchMenu */
    {"Scene browser", "Parcourir scènes", "Szenen-Browser", "Sfoglia scene", "Buscar escenas", "Explorar cenas", "Przegląd scen", "Поиск сцен", "장면 검색 버튼", "シーン検索", "场景浏览按键", "場景瀏覽按鍵", "Sahne tarayıcısı"},
    /* SetGamepadBindToggleHud */
    {"Toggle HUD bind", "Afficher HUD", "HUD umschalten", "Mostra/Nascondi HUD", "Mostrar HUD", "Alternar HUD", "Przełącz HUD", "Скрыть / Пок. HUD", "HUD 전환 버튼", "HUD切替", "切换 HUD 按键", "切換 HUD 按鍵", "HUD aç/kapat ataması"},
    /* SetGamepadQuickAlign */
    {"Quick-Align (closed menu)", "Align. rapide (menu fermé)", "Schnell-Ausrichten", "Allin. rapido (chiuso)", "Alineación rápida", "Alinhamento rápido", "Szybkie wyrównanie", "Быстр. выравнивание", "빠른 정렬 (메뉴 닫힘)", "クイック調整 (閉メニュー)", "快速对齐 (关菜单)", "快速對齊 (關選單)", "Hızlı hizalama (menü kapalı)"},

    // ---- KEYBINDS_MENU ----
    /* KeybindsTitle */
    {"Keybinds", "Raccourcis clavier", "Tastenbelegung", "Tasti rapidi", "Atajos de teclado", "Teclas de atalho", "Skróty klawiszowe", "Клавиши (бинды)", "단축키 설정", "キー設定", "快捷键设置", "快捷鍵設定", "Tuş atamaları"},
    /* KeybindsSubtitle */
    {"Enter to rebind • Instant • OStimGTA.ini",
     "Entrée changer • Direct • OStimGTA.ini",
     "Enter ändern • Sofort • OStimGTA.ini",
     "Invio cambia • Subito • OStimGTA.ini",
     "Enter cambiar • Inmed. • OStimGTA.ini",
     "Enter alterar • Imed. • OStimGTA.ini",
     "Enter zmień • Od razu • OStimGTA.ini",
     "Enter — изменить • сразу • OStimGTA.ini",
     "Enter 변경 • 즉시 적용 • OStimGTA.ini",
     "Enter 変更 • 即時反映 • OStimGTA.ini",
     "Enter 更改 • 即时生效 • OStimGTA.ini",
     "Enter 變更 • 即時生效 • OStimGTA.ini", "Atamak için Enter • Anında • OStimGTA.ini"},
    /* KbMenuStart */
    {"Menu / Start", "Menu / Lancer", "Menü / Start", "Menu / Avvia", "Menú / Iniciar", "Menu / Iniciar", "Menu / Start", "Меню / Старт", "메뉴 / 시작", "メニュー / 開始", "菜单 / 开始", "選單 / 開始", "Menü / Başlat"},
    /* KbEndScene */
    {"End Scene", "Terminer scène", "Szene beenden", "Termina scena", "Terminar escena", "Encerrar cena", "Zakończ scenę", "Завершить сцену", "장면 종료", "シーン終了", "结束场景", "結束場景", "Sahneyi bitir"},
    /* KbFreeCam */
    {"FreeCam", "FreeCam", "FreeCam", "FreeCam", "FreeCam", "FreeCam", "FreeCam", "FreeCam", "FreeCam", "FreeCam", "自由镜头", "自由鏡頭", "Serbest kamera"},
    /* KbSpeedDown */
    {"Speed −", "Vitesse −", "Tempo −", "Velocità −", "Velocidad −", "Velocidade −", "Prędkość −", "Скорость −", "속도 −", "速度 −", "速度 −", "速度 −", "Hız −"},
    /* KbSpeedUp */
    {"Speed +", "Vitesse +", "Tempo +", "Velocità +", "Velocidad +", "Velocidade +", "Prędkość +", "Скорость +", "속도 +", "速度 +", "速度 +", "速度 +", "Hız +"},
    /* KbAlignMenu */
    {"Move & Position", "Déplacer / Position", "Bewegen / Position", "Sposta / Posizione", "Mover / Posición", "Mover / Posição", "Przesuń / Pozycja", "Перемещение / Позиция", "이동 및 위치", "移動・位置調整", "移动与位置", "移動與位置", "Taşı ve konumlandır"},
    /* KbSearchMenu */
    {"Scene Search", "Recherche scènes", "Szenensuche", "Ricerca scene", "Buscar escenas", "Buscar cenas", "Szukaj scen", "Поиск сцен", "장면 검색", "シーン検索", "场景搜索", "場景搜尋", "Sahne arama"},
    /* KbAutoMode */
    {"Auto-Mode", "Mode Auto", "Auto-Modus", "Modalità Auto", "Modo Auto", "Modo Auto", "Tryb Auto", "Авто-режим", "자동 모드", "オートモード", "自动模式", "自動模式", "Oto mod"},
    /* KbPullout */
    {"Pullout / Climax", "Retrait / Orgasme", "Pullout / Orgasmus", "Pullout / Orgasmo", "Pullout / Clímax", "Pullout / Clímax", "Pullout / Orgazm", "Pullout / кульминация", "풀아웃 / 절정", "プルアウト / 絶頂", "抽出 / 高潮", "抽出 / 高潮", "Geri çek / Doruk"},
    /* KbToggleHud */
    {"Toggle HUD", "Afficher/masquer HUD", "HUD ein/aus", "Mostra/nascondi HUD", "Mostrar/ocultar HUD", "Mostrar/ocultar HUD", "Pokaż/ukryj HUD", "Показать/скрыть HUD", "HUD 표시/숨기기", "HUD 表示切替", "显示/隐藏 HUD", "顯示/隱藏 HUD", "HUD aç/kapat"},
    /* KbPressKey */
    {"‹press a key›", "‹appuyez touche›", "‹Taste drücken›", "‹premi un tasto›", "‹pulsa una tecla›", "‹aperte tecla›", "‹naciśnij klawisz›", "‹нажмите клавишу›", "‹키를 누르세요›", "‹キーを押す›", "‹请按键›", "‹請按鍵›", "‹bir tuşa basın›"},
    /* KbResetDefaults */
    {"Reset to Defaults", "Réinitialiser défaut", "Standard herstellen", "Ripristina predefiniti", "Restablecer defecto", "Restaurar padrões", "Przywróć domyślne", "Сбросить по умолчанию", "기본값으로 초기화", "デフォルトに戻す", "恢复默认", "重設為預設", "Varsayılanlara sıfırla"},
    /* KbFooterCapture */
    {"Press new key…   Esc Cancel",
     "Nouvelle touche…   Échap Annuler",
     "Neue Taste…   Esc Abbrechen",
     "Premi nuovo tasto…   Esc Annulla",
     "Pulsa nueva tecla…   Esc Cancelar",
     "Pressione nova tecla…   Esc Cancelar",
     "Naciśnij nowy klawisz…   Esc Anuluj",
     "Нажмите новую клавишу…   Esc Отмена",
     "새 키를 누르세요…   Esc 취소",
     "新しいキーを押す…   Esc キャンセル",
     "请按新按键…   Esc 取消",
     "請按新按鍵…   Esc 取消", "Yeni tuşa basın…   Esc İptal"},
    /* KbFooterDefault */
    {"↑/↓ Select   Enter / ←→ Change   Esc Back",
     "↑/↓ Choisir   Entrée / ←→ Changer   Échap Retour",
     "↑/↓ Wahl   Enter / ←→ Ändern   Esc Zurück",
     "↑/↓ Scegli   Invio / ←→ Cambia   Esc Indietro",
     "↑/↓ Elegir   Enter / ←→ Cambiar   Esc Atrás",
     "↑/↓ Escolher   Enter / ←→ Alterar   Esc Voltar",
     "↑/↓ Wybór   Enter / ←→ Zmień   Esc Wstecz",
     "↑/↓ Выбор   Enter / ←→ Изменить   Esc Назад",
     "↑/↓ 선택   Enter / ←→ 변경   Esc 뒤로",
     "↑/↓ 選択   Enter / ←→ 変更   Esc 戻る",
     "↑/↓ 选择   Enter / ←→ 更改   Esc 返回",
     "↑/↓ 選擇   Enter / ←→ 變更   Esc 返回", "↑/↓ Seç   Enter / ←→ Değiştir   Esc Geri"},

    // ---- Notifications & Toasts ----
    /* MsgFurnFoundFmt */
    {"Nearby furniture found: %zu",
     "Meubles trouvés à proximité : %zu",
     "Möbel in der Nähe gefunden: %zu",
     "Mobili trovati vicini: %zu",
     "Muebles cercanos encontrados: %zu",
     "Móveis próximos encontrados: %zu",
     "Znaleziono meble w pobliżu: %zu",
     "Найдено мебели рядом: %zu",
     "주변 가구 발견: %zu",
     "近くの家具を発見: %zu",
     "附近发现家具: %zu",
     "附近發現家具: %zu", "Yakında bulunan mobilya: %zu"},
    /* MsgEngineNotReadyDump */
    {"Engine 1.0.2.1 not ready for skeleton dump",
     "Moteur 1.0.2.1 non prêt pour le dump",
     "Engine 1.0.2.1 nicht bereit für Skelett-Dump",
     "Motore 1.0.2.1 non pronto per il dump",
     "Motor 1.0.2.1 no listo para volcado",
     "Motor 1.0.2.1 não pronto para dump",
     "Silnik 1.0.2.1 niegotowy do zrzutu",
     "Движок 1.0.2.1 не готов для дампа скелета",
     "엔진 1.0.2.1 스켈레톤 덤프 준비 안 됨",
     "エンジン1.0.2.1はスケルトン出力未準備",
     "引擎 1.0.2.1 尚未就绪，无法导出骨骼",
     "引擎 1.0.2.1 尚未就緒，無法匯出骨骼", "İskelet aktarımı için 1.0.2.1 motoru hazır değil"},
    /* MsgPlayerNotFoundDump */
    {"Player not found for skeleton dump",
     "Joueur introuvable pour le dump",
     "Spieler für Skelett-Dump nicht gefunden",
     "Giocatore non trovato per il dump",
     "Jugador no encontrado para volcado",
     "Jogador não encontrado para dump",
     "Nie znaleziono gracza do zrzutu",
     "Игрок не найден для дампа скелета",
     "스켈레톤 덤프할 플레이어 없음",
     "スケルトン出力用のプレイヤー未検出",
     "未找到玩家，无法导出骨骼",
     "找不到玩家，無法匯出骨骼", "İskelet aktarımı için oyuncu bulunamadı"},
    /* MsgSkeletonSavedFmt */
    {"Skeleton saved: %d bones -> OStimGTA_skeleton_dump.json",
     "Squelette sauvé : %d os -> OStimGTA_skeleton_dump.json",
     "Skelett gespeichert: %d Knochen -> OStimGTA_skeleton_dump.json",
     "Scheletro salvato: %d ossa -> OStimGTA_skeleton_dump.json",
     "Esqueleto guardado: %d huesos -> OStimGTA_skeleton_dump.json",
     "Esqueleto salvo: %d ossos -> OStimGTA_skeleton_dump.json",
     "Szkielet zapisany: %d kości -> OStimGTA_skeleton_dump.json",
     "Скелет сохранён: %d костей -> OStimGTA_skeleton_dump.json",
     "스켈레톤 저장됨: %d 본 -> OStimGTA_skeleton_dump.json",
     "スケルトン保存完了: %d ボーン -> OStimGTA_skeleton_dump.json",
     "骨骼已保存: %d 根骨骼 -> OStimGTA_skeleton_dump.json",
     "骨骼已儲存: %d 根骨骼 -> OStimGTA_skeleton_dump.json", "İskelet kaydedildi: %d kemik -> OStimGTA_skeleton_dump.json"},
    /* MsgSkeletonSaveErr */
    {"Failed to save OStimGTA_skeleton_dump.json",
     "Échec sauvegarde OStimGTA_skeleton_dump.json",
     "Fehler beim Speichern von OStimGTA_skeleton_dump.json",
     "Errore salvataggio OStimGTA_skeleton_dump.json",
     "Error al guardar OStimGTA_skeleton_dump.json",
     "Erro ao salvar OStimGTA_skeleton_dump.json",
     "Błąd zapisu OStimGTA_skeleton_dump.json",
     "Ошибка сохранения OStimGTA_skeleton_dump.json",
     "OStimGTA_skeleton_dump.json 저장 실패",
     "OStimGTA_skeleton_dump.json の保存に失敗",
     "保存 OStimGTA_skeleton_dump.json 失败",
     "儲存 OStimGTA_skeleton_dump.json 失敗", "OStimGTA_skeleton_dump.json kaydedilemedi"},
    /* MsgEngineRequired */
    {"OStimGTA: GTA VI 1.0.2.1 required (engine disabled)",
     "OStimGTA : GTA VI 1.0.2.1 requis (moteur désactivé)",
     "OStimGTA: GTA VI 1.0.2.1 benötigt (Engine deaktiviert)",
     "OStimGTA: Richiesto GTA VI 1.0.2.1 (motore disattivato)",
     "OStimGTA: Se requiere GTA VI 1.0.2.1 (motor desactivado)",
     "OStimGTA: Requer GTA VI 1.0.2.1 (motor desativado)",
     "OStimGTA: Wymagane GTA VI 1.0.2.1 (silnik wyłączony)",
     "OStimGTA: Требуется GTA VI 1.0.2.1 (движок отключён)",
     "OStimGTA: GTA VI 1.0.2.1 필요 (엔진 비활성화)",
     "OStimGTA: GTA VI 1.0.2.1 が必要です (エンジン無効)",
     "OStimGTA: 需要 GTA VI 1.0.2.1 (引擎已禁用)",
     "OStimGTA: 需要 GTA VI 1.0.2.1 (引擎已停用)", "OStimGTA: GTA VI 1.0.2.1 gerekli (motor devre dışı)"},
    /* MsgNoScenesLoaded */
    {"OStimGTA: No scenes loaded (check OStimGTA\\data\\scenes)",
     "OStimGTA : Aucune scène chargée (vérifiez OStimGTA\\data\\scenes)",
     "OStimGTA: Keine Szenen geladen (OStimGTA\\data\\scenes prüfen)",
     "OStimGTA: Nessuna scena caricata (controlla OStimGTA\\data\\scenes)",
     "OStimGTA: Sin escenas cargadas (revisa OStimGTA\\data\\scenes)",
     "OStimGTA: Nenhuma cena carregada (verifique OStimGTA\\data\\scenes)",
     "OStimGTA: Brak załadowanych scen (sprawdź OStimGTA\\data\\scenes)",
     "OStimGTA: Нет загруженных сцен (проверьте OStimGTA\\data\\scenes)",
     "OStimGTA: 로드된 장면 없음 (OStimGTA\\data\\scenes 확인)",
     "OStimGTA: シーン未読込 (OStimGTA\\data\\scenes を確認)",
     "OStimGTA: 未加载场景 (请检查 OStimGTA\\data\\scenes)",
     "OStimGTA: 未載入場景 (請檢查 OStimGTA\\data\\scenes)", "OStimGTA: Sahne yüklenmedi (OStimGTA\\data\\scenes klasörünü denetleyin)"},
    /* MsgPoseHookErr */
    {"OStimGTA: Failed to install skeleton hook (0x04DA5740)",
     "OStimGTA : Échec du hook squelette (0x04DA5740)",
     "OStimGTA: Skelett-Hook fehlgeschlagen (0x04DA5740)",
     "OStimGTA: Errore hook scheletro (0x04DA5740)",
     "OStimGTA: Error al instalar hook de esqueleto (0x04DA5740)",
     "OStimGTA: Falha ao instalar hook de esqueleto (0x04DA5740)",
     "OStimGTA: Błąd instalacji hooka szkieletu (0x04DA5740)",
     "OStimGTA: Ошибка установки хука скелета (0x04DA5740)",
     "OStimGTA: 스켈레톤 훅 설치 실패 (0x04DA5740)",
     "OStimGTA: スケルトンフックのインストール失敗 (0x04DA5740)",
     "OStimGTA: 骨骼钩子安装失败 (0x04DA5740)",
     "OStimGTA: 骨骼掛鉤安裝失敗 (0x04DA5740)", "OStimGTA: İskelet kancası kurulamadı (0x04DA5740)"},
    /* MsgAdultOnlyBlocked */
    {"OStimGTA: Blocked invalid ped (adults only)",
     "OStimGTA : PNJ invalide bloqué (adultes uniquement)",
     "OStimGTA: Ungültiger Ped blockiert (nur Erwachsene)",
     "OStimGTA: Ped non valido bloccato (solo adulti)",
     "OStimGTA: Ped inválido bloqueado (solo adultos)",
     "OStimGTA: Ped inválido bloqueado (apenas adultos)",
     "OStimGTA: Zablokowano nieprawidłowego NPC (tylko dorośli)",
     "OStimGTA: Заблокирован неподходящий пед (только взрослые NPC)",
     "OStimGTA: 부적합한 NPC 차단됨 (성인만 허용)",
     "OStimGTA: 無効なNPCをブロック (成人のみ)",
     "OStimGTA: 已拦截无效角色 (仅限成年NPC)",
     "OStimGTA: 已攔截無效角色 (僅限成年NPC)", "OStimGTA: Geçersiz karakter engellendi (yalnızca yetişkinler)"},
    /* MsgNoCompatScene */
    {"OStimGTA: No compatible scene found for selected actors",
     "OStimGTA : Aucune scène compatible pour ces acteurs",
     "OStimGTA: Keine kompatible Szene für diese Akteure",
     "OStimGTA: Nessuna scena compatibile per questi attori",
     "OStimGTA: No hay escena compatible para estos actores",
     "OStimGTA: Nenhuma cena compatível para estes atores",
     "OStimGTA: Brak zgodnej sceny dla wybranych aktorów",
     "OStimGTA: Не найдена совместимая сцена для выбранных актёров",
     "OStimGTA: 선택한 배우에 호환되는 장면 없음",
     "OStimGTA: 選択したアクターに互換シーンなし",
     "OStimGTA: 未找到适用于所选角色的兼容场景",
     "OStimGTA: 找不到適用於所選角色的相容場景", "OStimGTA: Seçili oyunculara uygun sahne bulunamadı"},
    /* MsgPlayerNotReady */
    {"OStimGTA: Player not ready",
     "OStimGTA : Joueur non prêt",
     "OStimGTA: Spieler nicht bereit",
     "OStimGTA: Giocatore non pronto",
     "OStimGTA: Jugador no listo",
     "OStimGTA: Jogador não pronto",
     "OStimGTA: Gracz niegotowy",
     "OStimGTA: Игрок не готов",
     "OStimGTA: 플레이어 준비 안 됨",
     "OStimGTA: プレイヤー準備未完了",
     "OStimGTA: 玩家尚未就绪",
     "OStimGTA: 玩家尚未就緒", "OStimGTA: Oyuncu hazır değil"},
    /* MsgUnsupportedActorsFmt */
    {"Unsupported actor count: %dP (max %dP)",
     "Nombre d'acteurs non supporté : %dP (max %dP)",
     "Nicht unterstützte Akteuranzahl: %dP (max. %dP)",
     "Numero attori non supportato: %dP (max %dP)",
     "Número de actores no soportado: %dP (máx. %dP)",
     "Número de atores não suportado: %dP (máx. %dP)",
     "Nieobsługiwana liczba aktorów: %dP (maks. %dP)",
     "Неподдерживаемое число актёров: %dP (макс. %dP)",
     "지원하지 않는 배우 수: %dP (최대 %dP)",
     "非対応のアクター数: %dP (最大 %dP)",
     "不支持的角色数量: %dP (最多 %dP)",
     "不支援的角色數量: %dP (最多 %dP)", "Desteklenmeyen oyuncu sayısı: %dP (azami %dP)"},
    /* MsgNeedMoreNpcsFmt */
    {"Need %d more NPC(s) nearby (within %.0fm) for %dP scene",
     "%d PNJ de plus requis (dans %.0fm) pour scène %dP",
     "%d weitere(r) NPC(s) im Umkreis von %.0fm für %dP nötig",
     "Servono altri %d NPC (entro %.0fm) per scena %dP",
     "Faltan %d NPC más (en %.0fm) para escena %dP",
     "Precisa de mais %d NPC(s) (em %.0fm) para cena %dP",
     "Potrzeba jeszcze %d NPC (w promieniu %.0fm) do sceny %dP",
     "Нужно ещё %d NPC рядом (в радиусе %.0fм) для сцены %dP",
     "%dP 장면에 주변(%.0fm 이내) NPC %d명 더 필요",
     "%dPシーンには周囲%.0fm以内にあと%d人のNPCが必要",
     "%dP场景还需附近(%.0f米内)%d名NPC",
     "%dP場景還需附近(%.0f米內)%d名NPC", "Yakında %d NPC daha gerekli (%.0fm içinde, %dP sahne için)"},
    /* MsgSceneRequiresActorsFmt */
    {"Scene '%s' requires %dP (current: %dP)",
     "La scène '%s' requiert %dP (actuel : %dP)",
     "Szene '%s' benötigt %dP (aktuell: %dP)",
     "La scena '%s' richiede %dP (attuale: %dP)",
     "La escena '%s' requiere %dP (actual: %dP)",
     "A cena '%s' requer %dP (atual: %dP)",
     "Scena '%s' wymaga %dP (obecnie: %dP)",
     "Сцена '%s' требует %dP (сейчас %dP)",
     "'%s' 장면은 %dP 필요 (현재: %dP)",
     "シーン '%s' は %dP 必要 (現在: %dP)",
     "场景 '%s' 需要 %dP (当前: %dP)",
     "場景 '%s' 需要 %dP (目前: %dP)", "'%s' sahnesi %dP gerektiriyor (şu an: %dP)"},
    /* MsgFreeCamOff */
    {"FreeCam: OFF", "FreeCam : DÉSACTIVÉE", "FreeCam: AUS", "FreeCam: OFF", "FreeCam: DESACTIVADA", "FreeCam: DESLIGADA", "FreeCam: WYŁ.", "FreeCam: ВЫКЛ", "FreeCam: 꺼짐", "FreeCam: オフ", "自由镜头: 关", "自由鏡頭: 關", "Serbest kamera: KAPALI"},
    /* MsgFreeCamOrbitHint */
    {"FreeCam: Orbit  (Tab/O — FreeFly, Wheel — Zoom, Z/X — FOV)",
     "FreeCam : Orbite  (Tab/O — Libre, Molette — Zoom, Z/X — FOV)",
     "FreeCam: Orbit  (Tab/O — FreeFly, Rad — Zoom, Z/X — FOV)",
     "FreeCam: Orbita  (Tab/O — Libera, Rotella — Zoom, Z/X — FOV)",
     "FreeCam: Órbita  (Tab/O — Libre, Rueda — Zoom, Z/X — FOV)",
     "FreeCam: Órbita  (Tab/O — Livre, Roda — Zoom, Z/X — FOV)",
     "FreeCam: Orbit  (Tab/O — FreeFly, Kółko — Zoom, Z/X — FOV)",
     "FreeCam: Orbit  (Tab/O — FreeFly, Колёсико — Зум, Z/X — FOV)",
     "FreeCam: 궤도  (Tab/O — 자유, 휠 — 줌, Z/X — FOV)",
     "FreeCam: オービット  (Tab/O — 自由, ホイール — ズーム, Z/X — FOV)",
     "自由镜头: 环绕  (Tab/O — 自由, 滚轮 — 缩放, Z/X — FOV)",
     "自由鏡頭: 環繞  (Tab/O — 自由, 滾輪 — 縮放, Z/X — FOV)", "Serbest kamera: Yörünge  (Tab/O — Uçuş, Tekerlek — Yakınlık, Z/X — FOV)"},
    /* MsgFreeCamFreeFlyHint */
    {"FreeCam: FreeFly  (Tab/O — Orbit, Wheel — Zoom, Z/X — FOV)",
     "FreeCam : Libre  (Tab/O — Orbite, Molette — Zoom, Z/X — FOV)",
     "FreeCam: FreeFly  (Tab/O — Orbit, Rad — Zoom, Z/X — FOV)",
     "FreeCam: Libera  (Tab/O — Orbita, Rotella — Zoom, Z/X — FOV)",
     "FreeCam: Libre  (Tab/O — Órbita, Rueda — Zoom, Z/X — FOV)",
     "FreeCam: Livre  (Tab/O — Órbita, Roda — Zoom, Z/X — FOV)",
     "FreeCam: FreeFly  (Tab/O — Orbit, Kółko — Zoom, Z/X — FOV)",
     "FreeCam: FreeFly  (Tab/O — Orbit, Колёсико — Зум, Z/X — FOV)",
     "FreeCam: 자유  (Tab/O — 궤도, 휠 — 줌, Z/X — FOV)",
     "FreeCam: 自由  (Tab/O — オービット, ホイール — ズーム, Z/X — FOV)",
     "自由镜头: 自由  (Tab/O — 环绕, 滚轮 — 缩放, Z/X — FOV)",
     "自由鏡頭: 自由  (Tab/O — 環繞, 滾輪 — 縮放, Z/X — FOV)", "Serbest kamera: Uçuş  (Tab/O — Yörünge, Tekerlek — Yakınlık, Z/X — FOV)"},
    /* MsgSurfaceGround */
    {"Surface: On ground", "Surface : Au sol", "Fläche: Am Boden", "Superficie: A terra", "Superficie: En el suelo", "Superfície: No chão", "Powierzchnia: Na ziemi", "Поверхность: На земле", "표면: 바닥", "場所: 地面", "表面: 地面", "表面: 地面", "Yüzey: Yerde"},
    /* MsgFurnitureSelected */
    {"Selected furniture: ", "Meuble sélectionné : ", "Gewähltes Möbel: ", "Mobile selezionato: ", "Mueble seleccionado: ", "Móvel selecionado: ", "Wybrany mebel: ", "Выбрана мебель: ", "선택한 가구: ", "選択した家具: ", "已选家具: ", "已選家具: ", "Seçilen mobilya: "},
    /* MsgAlignReset */
    {"Alignment reset", "Alignement réinitialisé", "Ausrichtung zurückgesetzt", "Allineamento ripristinato", "Alineación restablecida", "Alinhamento redefinido", "Wyrównanie zresetowane", "Выравнивание сброшено", "위치 정렬 초기화됨", "位置調整をリセット", "对齐已重置", "對齊已重設", "Hizalama sıfırlandı"},
    /* MsgScenePosReset */
    {"Scene position reset", "Position de la scène réinit.", "Szenenposition zurückgesetzt", "Posizione scena ripristinata", "Posición de escena restablecida", "Posição da cena redefinida", "Pozycja sceny zresetowana", "Позиция сцены сброшена", "장면 위치 초기화됨", "シーン位置をリセットしました", "场景位置已重置", "場景位置已重設", "Sahne konumu sıfırlandı"},
    /* MsgAlignSaved */
    {"Alignment saved to alignment.json", "Alignement sauvé dans alignment.json", "Ausrichtung in alignment.json gespeichert", "Allineamento salvato in alignment.json", "Alineación guardada en alignment.json", "Alinhamento salvo em alignment.json", "Wyrównanie zapisane w alignment.json", "Выравнивание сохранено в alignment.json", "alignment.json에 정렬 저장됨", "alignment.json に保存しました", "对齐已保存到 alignment.json", "對齊已儲存至 alignment.json", "Hizalama alignment.json dosyasına kaydedildi"},
    /* MsgAlignSaveErr */
    {"Failed to save alignment.json", "Échec sauvegarde alignment.json", "Fehler beim Speichern von alignment.json", "Errore salvataggio alignment.json", "Error al guardar alignment.json", "Erro ao salvar alignment.json", "Błąd zapisu alignment.json", "Ошибка сохранения alignment.json", "alignment.json 저장 실패", "alignment.json の保存に失敗", "保存 alignment.json 失败", "儲存 alignment.json 失敗", "alignment.json kaydedilemedi"},
    /* MsgConfigSaved */
    {"Settings saved to OStimGTA.ini", "Paramètres sauvés dans OStimGTA.ini", "Einstellungen in OStimGTA.ini gespeichert", "Impostazioni salvate in OStimGTA.ini", "Ajustes guardados en OStimGTA.ini", "Configurações salvas em OStimGTA.ini", "Ustawienia zapisane w OStimGTA.ini", "Настройки сохранены в OStimGTA.ini", "OStimGTA.ini에 설정 저장됨", "OStimGTA.ini に設定を保存しました", "设置已保存到 OStimGTA.ini", "設定已儲存至 OStimGTA.ini", "Ayarlar OStimGTA.ini dosyasına kaydedildi"},
    /* MsgConfigSaveErr */
    {"Failed to save OStimGTA.ini", "Échec sauvegarde OStimGTA.ini", "Fehler beim Speichern von OStimGTA.ini", "Errore salvataggio OStimGTA.ini", "Error al guardar OStimGTA.ini", "Erro ao salvar OStimGTA.ini", "Błąd zapisu OStimGTA.ini", "Ошибка сохранения OStimGTA.ini", "OStimGTA.ini 저장 실패", "OStimGTA.ini の保存に失敗", "保存 OStimGTA.ini 失败", "儲存 OStimGTA.ini 失敗", "OStimGTA.ini kaydedilemedi"},
    /* MsgLoadedFmt */
    {"OStimGTA loaded: %zu scenes (%s — menu, hold — solo)",
     "OStimGTA chargé : %zu scènes (%s — menu, maint. — solo)",
     "OStimGTA geladen: %zu Szenen (%s — Menü, halten — Solo)",
     "OStimGTA caricato: %zu scene (%s — menu, tieni — solo)",
     "OStimGTA cargado: %zu escenas (%s — menú, mant. — solo)",
     "OStimGTA carregado: %zu cenas (%s — menu, segurar — solo)",
     "OStimGTA załadowano: %zu scen (%s — menu, przytrzym. — solo)",
     "OStimGTA загружен: %zu сцен (%s — меню, удерж. — соло)",
     "OStimGTA 로드됨: %zu 장면 (%s — 메뉴, 길게 — 솔로)",
     "OStimGTA 読込完了: %zu シーン (%s — メニュー, 長押し — ソロ)",
     "OStimGTA 已加载: %zu 个场景 (%s — 菜单, 长按 — 单人)",
     "OStimGTA 已載入: %zu 個場景 (%s — 選單, 長按 — 單人)", "OStimGTA yüklendi: %zu sahne (%s — menü, basılı tut — solo)"},
    /* MsgAssetsNotFound */
    {"OStimGTA: Assets OStimGTA\\ not found (check OStimGTA.ini)",
     "OStimGTA : Fichiers OStimGTA\\ introuvables (vérifiez OStimGTA.ini)",
     "OStimGTA: Assets OStimGTA\\ nicht gefunden (OStimGTA.ini prüfen)",
     "OStimGTA: Asset OStimGTA\\ non trovati (controlla OStimGTA.ini)",
     "OStimGTA: No se hallaron archivos OStimGTA\\ (revisa OStimGTA.ini)",
     "OStimGTA: Arquivos OStimGTA\\ não encontrados (verifique OStimGTA.ini)",
     "OStimGTA: Nie znaleziono zasobów OStimGTA\\ (sprawdź OStimGTA.ini)",
     "OStimGTA: Не найдены ассеты OStimGTA\\ (проверьте OStimGTA.ini)",
     "OStimGTA: OStimGTA\\ 에셋을 찾을 수 없음 (OStimGTA.ini 확인)",
     "OStimGTA: OStimGTA\\ アセット未検出 (OStimGTA.ini を確認)",
     "OStimGTA: 未找到 OStimGTA\\ 资源目录 (请检查 OStimGTA.ini)",
     "OStimGTA: 找不到 OStimGTA\\ 資源目錄 (請檢查 OStimGTA.ini)", "OStimGTA: OStimGTA\\ varlıkları bulunamadı (OStimGTA.ini'yi denetleyin)"},
    /* MsgThreadNoActors */
    {"OStim: No actors selected.", "OStim : Aucun acteur sélectionné.", "OStim: Keine Akteure gewählt.", "OStim: Nessun attore selezionato.", "OStim: Sin actores seleccionados.", "OStim: Nenhum ator selecionado.", "OStim: Nie wybrano aktorów.", "OStim: Актёры не выбраны.", "OStim: 선택된 배우 없음.", "OStim: アクター未選択。", "OStim: 未选择角色。", "OStim: 未選擇角色。", "OStim: Oyuncu seçilmedi."},
    /* MsgThreadSceneStarted */
    {"OStim started: ", "OStim lancé : ", "OStim gestartet: ", "OStim avviato: ", "OStim iniciado: ", "OStim iniciado: ", "OStim uruchomiono: ", "Сцена OStim: ", "OStim 시작: ", "OStim 開始: ", "OStim 已开始: ", "OStim 已開始: ", "OStim başladı: "},
    /* MsgThreadSceneEnded */
    {"OStim scene ended.", "Scène OStim terminée.", "OStim-Szene beendet.", "Scena OStim terminata.", "Escena OStim terminada.", "Cena OStim encerrada.", "Scena OStim zakończona.", "Сцена OStim завершена.", "OStim 장면 종료됨.", "OStim シーン終了。", "OStim 场景已结束。", "OStim 場景已結束。", "OStim sahnesi bitti."},
    /* MsgThreadAutoOn */
    {"OStim AutoMode: ON", "Mode Auto OStim : ACTIVÉ", "OStim Auto-Modus: EIN", "OStim Auto: ON", "OStim Modo Auto: SÍ", "OStim Modo Auto: ON", "OStim Tryb Auto: WŁ.", "Авто-режим OStim: ВКЛ", "OStim 자동 모드: 켜짐", "OStim オート: オン", "OStim 自动模式: 开", "OStim 自動模式: 開", "OStim oto modu: AÇIK"},
    /* MsgThreadAutoOff */
    {"OStim AutoMode: OFF", "Mode Auto OStim : DÉSACTIVÉ", "OStim Auto-Modus: AUS", "OStim Auto: OFF", "OStim Modo Auto: NO", "OStim Modo Auto: OFF", "OStim Tryb Auto: WYŁ.", "Авто-режим OStim: ВЫКЛ", "OStim 자동 모드: 꺼짐", "OStim オート: オフ", "OStim 自动模式: 关", "OStim 自動模式: 關", "OStim oto modu: KAPALI"},
    /* MsgThreadClimaxFmt */
    {"%s reached climax!", "%s atteint l'orgasme !", "%s erreicht Höhepunkt!", "%s ha raggiunto il culmine!", "¡%s alcanzó el clímax!", "%s atingiu o clímax!", "%s osiąga orgazm!", "%s: оргазм!", "%s 절정 도달!", "%s 絶頂!", "%s 达到高潮!", "%s 達到高潮!", "%s doruğa ulaştı!"},
    /* MsgThreadSwapped */
    {"OStim: Swapped actor roles.", "OStim : Rôles échangés.", "OStim: Rollen getauscht.", "OStim: Ruoli scambiati.", "OStim: Roles intercambiados.", "OStim: Papéis trocados.", "OStim: Zamieniono role.", "OStim: Роли актёров поменяны.", "OStim: 배우 역할 교체됨.", "OStim: アクター役割を交代。", "OStim: 已互换角色。", "OStim: 已互換角色。", "OStim: Roller değiştirildi."},
    /* MsgThreadDressed */
    {"OStim: Actors dressed.", "OStim : Acteurs habillés.", "OStim: Akteure angezogen.", "OStim: Attori vestiti.", "OStim: Actores vestidos.", "OStim: Atores vestidos.", "OStim: Aktorzy ubrani.", "OStim: Актёры одеты.", "OStim: 배우 착의 완료.", "OStim: アクター着衣。", "OStim: 角色已穿衣。", "OStim: 角色已穿衣。", "OStim: Oyuncular giyindi."},
    /* MsgThreadUndressed */
    {"OStim: Actors undressed.", "OStim : Acteurs déshabillés.", "OStim: Akteure ausgezogen.", "OStim: Attori spogliati.", "OStim: Actores desvestidos.", "OStim: Atores despidos.", "OStim: Aktorzy rozebrani.", "OStim: Актёры раздеты.", "OStim: 배우 탈의 완료.", "OStim: アクター脱衣。", "OStim: 角色已脱衣。", "OStim: 角色已脫衣。", "OStim: Oyuncular soyundu."},

    // ---- Common Scene Navigation Labels ----
    /* NavReturn */
    {"Return", "Retour", "Zurück", "Indietro", "Volver", "Voltar", "Powrót", "Назад", "돌아가기", "戻る", "返回", "返回", "Dön"},
    /* NavBack */
    {"Back", "Retour", "Zurück", "Indietro", "Atrás", "Voltar", "Wstecz", "Назад", "뒤로", "戻る", "返回", "返回", "Geri"},
    /* NavNext */
    {"Next", "Suivant", "Weiter", "Avanti", "Siguiente", "Próximo", "Dalej", "Далее", "다음", "次へ", "下一步", "下一步", "Sonraki"},
    /* NavNextClimax */
    {"Next (Climax)", "Suivant (Orgasme)", "Weiter (Orgasmus)", "Avanti (Orgasmo)", "Siguiente (Clímax)", "Próximo (Clímax)", "Dalej (Orgazm)", "Далее (Кульминация)", "다음 (절정)", "次へ (絶頂)", "下一步 (高潮)", "下一步 (高潮)", "Sonraki (Doruk)"},
    /* NavSwitchBedSide */
    {"Switch Bed Side", "Changer côté du lit", "Bettseite wechseln", "Cambia lato letto", "Cambiar lado cama", "Trocar lado da cama", "Zmień stronę łóżka", "Сменить сторону кровати", "침대 방향 전환", "ベッドの向き変更", "切换床边方向", "切換床邊方向", "Yatağın tarafını değiştir"},
    /* NavExit */
    {"Exit", "Quitter", "Beenden", "Esci", "Salir", "Sair", "Wyjście", "Выход", "나가기", "終了", "退出", "退出", "Çık"},
    /* NavContinue */
    {"Continue", "Continuer", "Weiter", "Continua", "Continuar", "Continuar", "Kontynuuj", "Продолжить", "계속", "続ける", "继续", "繼續", "Devam et"},
    /* NavFinish */
    {"Finish", "Terminer", "Beenden", "Finisci", "Terminar", "Finalizar", "Zakończ", "Завершить", "마무리", "完了", "结束", "結束", "Bitir"},
    /* NavStop */
    {"Stop", "Arrêter", "Stopp", "Ferma", "Detener", "Parar", "Stop", "Стоп", "중지", "停止", "停止", "停止", "Durdur"},
    /* NavUndress */
    {"Undress", "Déshabiller", "Ausziehen", "Spoglia", "Desvestir", "Despir", "Rozbierz", "Раздеть", "탈의", "脱衣", "脱衣", "脫衣", "Soyun"},
    /* NavClimax */
    {"Climax", "Orgasme", "Orgasmus", "Orgasmo", "Clímax", "Clímax", "Orgazm", "Кульминация", "절정", "絶頂", "高潮", "高潮", "Doruk"},
    /* NavPullout */
    {"Pullout", "Retrait", "Pullout", "Pullout", "Retirar", "Retirar", "Pullout", "Выход (Pullout)", "풀아웃", "プルアウト", "抽出", "抽出", "Geri çek"},
    /* NavIdle */
    {"Idle", "Attente", "Ruhepose", "Attesa", "Espera", "Espera", "Spoczynek", "Ожидание", "대기", "待機", "待机", "待機", "Bekleme"},
    /* NavRegular */
    {"Regular", "Normal", "Normal", "Normale", "Normal", "Normal", "Zwykły", "Обычный", "일반", "通常", "常规", "常規", "Normal"},
    /* NavStandUp */
    {"Stand up", "Se lever", "Aufstehen", "Alzarsi", "Levantarse", "Levantar", "Wstań", "Встать", "일어서기", "立つ", "站起", "站起", "Ayağa kalk"},
    /* NavSitDown */
    {"Sit down", "S'asseoir", "Hinsetzen", "Sedersi", "Sentarse", "Sentar", "Usiądź", "Сесть", "앉기", "座る", "坐下", "坐下", "Otur"},
    /* NavLieDown */
    {"Lie down", "S'allonger", "Hinlegen", "Sdraiarsi", "Acostarse", "Deitar", "Połóż się", "Лечь", "눕기", "横になる", "躺下", "躺下", "Uzan"},
    /* NavTurnAround */
    {"Turn around", "Se retourner", "Umdrehen", "Girarsi", "Darse la vuelta", "Virar-se", "Obróć się", "Повернуться", "돌아서기", "振り向く", "转身", "轉身", "Arkanı dön"},
    /* NavSwitchPos */
    {"Switch positions", "Changer positions", "Position wechseln", "Cambia posizioni", "Cambiar posiciones", "Trocar posições", "Zmień pozycje", "Сменить позиции", "자세 바꾸기", "体位変更", "切换姿势", "切換姿勢", "Pozisyon değiştir"},
    /* NavApproach */
    {"Approach", "Approcher", "Annähern", "Avvicinarsi", "Acercarse", "Aproximar", "Podejdź", "Подойти", "다가가기", "近づく", "靠近", "靠近", "Yaklaş"},
    /* NavUndressingMenu */
    {"Undressing menu", "Menu déshabillage", "Auszieh-Menü", "Menu spogliazione", "Menú desvestir", "Menu de roupas", "Menu rozbierania", "Меню раздевания", "탈의 메뉴", "脱衣メニュー", "脱衣菜单", "脫衣選單", "Soyunma menüsü"},
    /* NavBathingMenu */
    {"Bathing menu", "Menu bain", "Bade-Menü", "Menu bagno", "Menú baño", "Menu banho", "Menu kąpieli", "Меню купания", "목욕 메뉴", "入浴メニュー", "沐浴菜单", "沐浴選單", "Yıkanma menüsü"},

    // ---- APPEARANCE_MENU (Appearance / Anatomy) ----
    /* StartAppearance */
    {"Appearance / Anatomy...",
     "Apparence / Anatomie...",
     "Aussehen / Anatomie...",
     "Aspetto / Anatomia...",
     "Apariencia / Anatomía...",
     "Aparência / Anatomia...",
     "Wygląd / Anatomia...",
     "Внешний вид / Анатомия...",
     "외형 / 해부학...",
     "外見 / 身体設定...",
     "外观 / 身体细节...",
     "外觀 / 身體細節...", "Görünüm / Anatomi..."},
    /* SceneAppearance */
    {"Appearance / Anatomy",
     "Apparence / Anatomie",
     "Aussehen / Anatomie",
     "Aspetto / Anatomia",
     "Apariencia / Anatomía",
     "Aparência / Anatomia",
     "Wygląd / Anatomia",
     "Внешний вид / Анатомия",
     "외형 / 해부학",
     "外見 / 身体設定",
     "外观 / 身体细节",
     "外觀 / 身體細節", "Görünüm / Anatomi"},
    /* AppTitle */
    {"Appearance / Anatomy",
     "Apparence / Anatomie",
     "Aussehen / Anatomie",
     "Aspetto / Anatomia",
     "Apariencia / Anatomía",
     "Aparência / Anatomia",
     "Wygląd / Anatomia",
     "Внешний вид / Анатомия",
     "외형 / 해부학",
     "外見 / 身体設定",
     "外观 / 身体细节",
     "外觀 / 身體細節", "Görünüm / Anatomi"},
    /* AppSubInScene */
    {"In-Scene (Live Preview)",
     "En scène (aperçu direct)",
     "In Szene (Live-Vorschau)",
     "In scena (dal vivo)",
     "En escena (en vivo)",
     "Em cena (ao vivo)",
     "W scenie (na żywo)",
     "В сцене (живое обновление)",
     "장면 내 (실시간 적용)",
     "シーン内 (リアルタイム)",
     "场景中 (实时预览)",
     "場景中 (即時預覽)", "Sahne içi (canlı önizleme)"},
    /* AppSubDefault */
    {"Default Settings",
     "Paramètres par défaut",
     "Standard-Einstellungen",
     "Impostazioni predefinite",
     "Ajustes predeterminados",
     "Configurações padrão",
     "Ustawienia domyślne",
     "По умолчанию",
     "기본 설정",
     "デフォルト設定",
     "默认设置",
     "預設設定", "Varsayılan ayarlar"},
    /* AppTargetFemale */
    {"Female Characters (F)",
     "Personnages féminins (F)",
     "Weibliche Charaktere (W)",
     "Personaggi femminili (F)",
     "Personajes femeninos (M)",
     "Personagens femininas (F)",
     "Postacie kobiece (K)",
     "Женские персонажи (Ж)",
     "여성 캐릭터 (여)",
     "女性キャラクター (女)",
     "女性角色 (女)",
     "女性角色 (女)", "Kadın karakterler (K)"},
    /* AppTargetMale */
    {"Male Characters (M)",
     "Personnages masculins (H)",
     "Männliche Charaktere (M)",
     "Personaggi maschili (M)",
     "Personajes masculinos (H)",
     "Personagens masculinos (M)",
     "Postacie męskie (M)",
     "Мужские персонажи (М)",
     "남성 캐릭터 (남)",
     "男性キャラクター (男)",
     "男性角色 (男)",
     "男性角色 (男)", "Erkek karakterler (E)"},
    /* AppRowActor */
    {"Character", "Personnage", "Charakter", "Personaggio", "Personaje", "Personagem", "Postać", "Персонаж", "캐릭터", "キャラクター", "角色", "角色", "Karakter"},
    /* AppRowNipples */
    {"Nipples", "Mamelons", "Brustwarzen", "Capezzoli", "Pezones", "Mamilos", "Sutki", "Соски", "유두", "乳首", "乳头", "乳頭", "Meme uçları"},
    /* AppRowAreolas */
    {"Areolas", "Aréoles", "Warzenhöfe", "Areole", "Areolas", "Aréolas", "Otoczki", "Ареолы", "유륜", "乳輪", "乳晕", "乳暈", "Areolalar"},
    /* AppRowGenitals */
    {"Genitals", "Organes génitaux", "Genitalien", "Genitali", "Genitales", "Genitais", "Genitalia", "Гениталии", "성기", "性器", "生殖器", "生殖器", "Cinsel organlar"},
    /* AppRowGenitalPack */
    {"Variant (NPC)", "Variante (PNJ)", "Variante (NPC)", "Variante (NPC)", "Variante (NPC)", "Variante (NPC)", "Wariant (NPC)", "Вариант (NPC)", "변형 (NPC)", "バリエーション (NPC)", "样式变体 (NPC)", "樣式變體 (NPC)", "Varyant (NPC)"},
    /* AppRowPubicHair */
    {"Pubic Hair", "Poils pubiens", "Schambehaarung", "Peli pubici", "Vello púbico", "Pelos pubianos", "Owłosienie łonowe", "Лобковые волосы", "음모", "陰毛", "阴毛", "陰毛", "Kasık kılı"},
    /* AppRowRemember */
    {"Remember Settings", "Mémoriser les réglages", "Einstellungen merken", "Ricorda impostazioni", "Recordar ajustes", "Lembrar configurações", "Zapamiętaj ustawienia", "Запоминать настройки", "설정 기억", "設定を記憶", "记住设置", "記住設定", "Ayarları hatırla"},
    /* AppRowPreset */
    {"Preset", "Préréglage", "Vorlage", "Preset", "Preajuste", "Predefinição", "Preset", "Пресет", "프리셋", "プリセット", "预设", "預設", "Ön ayar"},
    /* AppRowSaveNewPreset */
    {"Save New Preset", "Enregistrer nouveau préréglage", "Als neue Vorlage speichern", "Salva nuovo preset", "Guardar nuevo preajuste", "Salvar nova predefinição", "Zapisz nowy preset", "Сохранить новый пресет", "새 프리셋 저장", "新規プリセット保存", "保存为新预设", "儲存為新預設", "Yeni ön ayar kaydet"},
    /* AppRowOverwritePreset */
    {"Overwrite Preset", "Écraser le préréglage", "Vorlage überschreiben", "Sovrascrivi preset", "Sobrescribir preajuste", "Sobrescrever predefinição", "Nadpisz preset", "Перезаписать пресет", "프리셋 덮어쓰기", "プリセット上書き", "覆盖当前预设", "覆蓋目前預設", "Ön ayarın üzerine yaz"},
    /* AppRowDeletePreset */
    {"Delete Preset", "Supprimer le préréglage", "Vorlage löschen", "Elimina preset", "Eliminar preajuste", "Excluir predefinição", "Usuń preset", "Удалить пресет", "프리셋 삭제", "プリセット削除", "删除预设", "刪除預設", "Ön ayarı sil"},
    /* AppRowApplyAllF */
    {"Apply to All (F)", "Appliquer à toutes (F)", "Auf alle (W) anwenden", "Applica a tutte (F)", "Aplicar a todas (M)", "Aplicar a todas (F)", "Zastosuj dla wszystkich (K)", "Применить ко всем (Ж)", "모든 여성에 적용 (여)", "全女性に適用 (女)", "应用到所有女性 (女)", "套用到所有女性 (女)", "Tümüne uygula (K)"},
    /* AppRowApplyAllM */
    {"Apply to All (M)", "Appliquer à tous (H)", "Auf alle (M) anwenden", "Applica a tutti (M)", "Aplicar a todos (H)", "Aplicar a todos (M)", "Zastosuj dla wszystkich (M)", "Применить ко всем (М)", "모든 남성에 적용 (남)", "全男性に適用 (男)", "应用到所有男性 (男)", "套用到所有男性 (男)", "Tümüne uygula (E)"},
    /* AppAreolaAutoSkin */
    {"Auto (by skin)", "Auto (selon peau)", "Auto (nach Haut)", "Auto (per pelle)", "Auto (según piel)", "Auto (por pele)", "Auto (do skóry)", "Авто (по коже)", "자동 (피부색)", "自動 (肌色連動)", "自动 (随肤色)", "自動 (隨膚色)", "Oto (tene göre)"},
    /* AppAreolaNativeLucia */
    {"Native (Lucia)", "Origine (Lucia)", "Original (Lucia)", "Originale (Lucia)", "Original (Lucia)", "Original (Lucia)", "Oryginalne (Lucia)", "Родные (Lucia)", "기본 (Lucia)", "固有 (Lucia)", "原生 (Lucia)", "原生 (Lucia)", "Özgün (Lucia)"},
    /* AppAreola0 */
    {"1. Light Pink", "1. Rose clair", "1. Hellrosa", "1. Rosa chiaro", "1. Rosa claro", "1. Rosa claro", "1. Jasnoróżowe", "1. Светло-розовые", "1. 연한 분홍", "1. 明るいピンク", "1. 浅粉色", "1. 淺粉色", "1. Açık pembe"},
    /* AppAreola1 */
    {"2. Light Natural", "2. Naturel clair", "2. Hell natürlich", "2. Chiaro naturale", "2. Claro natural", "2. Claro natural", "2. Jasnonaturalne", "2. Светло-натуральные", "2. 연한 자연색", "2. 明るいナチュラル", "2. 浅自然色", "2. 淺自然色", "2. Açık doğal"},
    /* AppAreola2 */
    {"3. Classic", "3. Classique", "3. Klassisch", "3. Classico", "3. Clásico", "3. Clássico", "3. Klasyczne", "3. Классические", "3. 클래식", "3. クラシック", "3. 经典色", "3. 經典色", "3. Klasik"},
    /* AppAreola3 */
    {"4. Warm Tan", "4. Hâlé chaud", "4. Warm gebräunt", "4. Ambrato caldo", "4. Bronceado cálido", "4. Bronzeado quente", "4. Ciepły brąz", "4. Тёплые смуглые", "4. 따뜻한 갈색", "4. 温かみのある褐色", "4. 暖小麦色", "4. 暖小麥色", "4. Sıcak bronz"},
    /* AppAreola4 */
    {"5. Soft Olive", "5. Olive doux", "5. Sanftes Oliv", "5. Olivo morbido", "5. Oliva suave", "5. Oliva suave", "5. Miękka oliwka", "5. Мягкие оливковые", "5. 부드러운 올리브", "5. ソフトオリーブ", "5. 柔和橄榄色", "5. 柔和橄欖色", "5. Yumuşak buğday"},
    /* AppAreola5 */
    {"6. Dark", "6. Foncé", "6. Dunkel", "6. Scuro", "6. Oscuro", "6. Escuro", "6. Ciemne", "6. Тёмные", "6. 어두운 색", "6. ダーク", "6. 深色", "6. 深色", "6. Koyu"},
    /* AppPackAuto */
    {"Auto (per character)", "Auto (par perso)", "Auto (je Charakter)", "Auto (per personaggio)", "Auto (por personaje)", "Auto (por personagem)", "Auto (wg postaci)", "Авто (по персонажу)", "자동 (캐릭터별)", "自動 (キャラ別)", "自动 (按角色)", "自動 (依角色)", "Oto (karaktere göre)"},
    /* AppPack1 */
    {"Variant 1", "Variante 1", "Variante 1", "Variante 1", "Variante 1", "Variante 1", "Wariant 1", "Вариант 1", "변형 1", "バリエーション 1", "样式 1", "樣式 1", "Varyant 1"},
    /* AppPack2 */
    {"Variant 2", "Variante 2", "Variante 2", "Variante 2", "Variante 2", "Variante 2", "Wariant 2", "Вариант 2", "변형 2", "バリエーション 2", "样式 2", "樣式 2", "Varyant 2"},
    /* AppPack3 */
    {"Variant 3", "Variante 3", "Variante 3", "Variante 3", "Variante 3", "Variante 3", "Wariant 3", "Вариант 3", "변형 3", "バリエーション 3", "样式 3", "樣式 3", "Varyant 3"},
    /* AppPackNativeLucia */
    {"Native (Lucia)", "Origine (Lucia)", "Original (Lucia)", "Originale (Lucia)", "Original (Lucia)", "Original (Lucia)", "Oryginalne (Lucia)", "Родные (Lucia)", "기본 (Lucia)", "固有 (Lucia)", "原生 (Lucia)", "原生 (Lucia)", "Özgün (Lucia)"},
    /* AppPubicAuto */
    {"Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Auto", "Авто", "자동", "自動", "自动", "自動", "Otomatik"},
    /* AppPubicShaved */
    {"Shaved (Smooth)", "Rasé (lisse)", "Rasiert (glatt)", "Rasato (liscio)", "Afeitado (suave)", "Depilado (liso)", "Gładko ogolone", "Брито (гладко)", "제모 (매끈함)", "パイパン (無毛)", "全剃 (光滑)", "全剃 (光滑)", "Tıraşlı (pürüzsüz)"},
    /* AppPubicLight */
    {"Light (Trimmed)", "Léger (taillé)", "Leicht (getrimmt)", "Leggero (curato)", "Ligero (recortado)", "Leve (aparado)", "Lekkie (przycięte)", "Лёгкие (подстриж.)", "가벼움 (정리됨)", "薄め (整え)", "稀疏 (修剪)", "稀疏 (修剪)", "Hafif (kısaltılmış)"},
    /* AppPubic3D1 */
    {"Full 3D — #1", "Fourni 3D — #1", "Voll 3D — #1", "Folto 3D — #1", "Denso 3D — #1", "Cheio 3D — #1", "Gęste 3D — #1", "Густые 3D — #1", "풍성한 3D — #1", "濃密 3D — #1", "浓密 3D — #1", "濃密 3D — #1", "Tam 3D — #1"},
    /* AppPubic3D2 */
    {"Full 3D — #2", "Fourni 3D — #2", "Voll 3D — #2", "Folto 3D — #2", "Denso 3D — #2", "Cheio 3D — #2", "Gęste 3D — #2", "Густые 3D — #2", "풍성한 3D — #2", "濃密 3D — #2", "浓密 3D — #2", "濃密 3D — #2", "Tam 3D — #2"},
    /* AppPresetDefault */
    {"Default (Auto)", "Par défaut (Auto)", "Standard (Auto)", "Predefinito (Auto)", "Predeterminado (Auto)", "Padrão (Auto)", "Domyślny (Auto)", "По умолчанию (Авто)", "기본값 (자동)", "デフォルト (自動)", "默认 (自动)", "預設 (自動)", "Varsayılan (Oto)"},
    /* AppPresetSmooth */
    {"Smooth (Shaved)", "Lisse (Rasé)", "Glatt (Rasiert)", "Liscio (Rasato)", "Suave (Afeitado)", "Liso (Depilado)", "Gładki (Ogolony)", "Гладкий (Брито)", "매끈함 (제모)", "スムーズ (無毛)", "光滑 (全剃)", "光滑 (全剃)", "Pürüzsüz (tıraşlı)"},
    /* AppPresetNatural */
    {"Natural (Trimmed)", "Naturel (Taillé)", "Natürlich (Getrimmt)", "Naturale (Curato)", "Natural (Recortado)", "Natural (Aparado)", "Naturalny (Przycięty)", "Натуральный (Подстриж.)", "내추럴 (정리됨)", "ナチュラル (整え)", "自然 (修剪)", "自然 (修剪)", "Doğal (kısaltılmış)"},
    /* AppPresetFull */
    {"Full (3D)", "Fourni (3D)", "Voll (3D)", "Folto (3D)", "Denso (3D)", "Cheio (3D)", "Pełny (3D)", "Пышный (3D)", "풍성함 (3D)", "濃密 (3D)", "浓密 (3D)", "濃密 (3D)", "Tam (3D)"},
    /* AppDescActor */
    {"Switch character or gender to customize (Q/E or ◄/►).",
     "Changer de personnage ou de genre à régler (Q/E ou ◄/►).",
     "Charakter oder Geschlecht zum Anpassen wechseln (Q/E oder ◄/►).",
     "Cambia personaggio o genere da personalizzare (Q/E o ◄/►).",
     "Cambia personaje o género a personalizar (Q/E o ◄/►).",
     "Alternar personagem ou gênero para editar (Q/E ou ◄/►).",
     "Zmień postać lub płeć do edycji (Q/E lub ◄/►).",
     "Выбор персонажа или пола для настройки (Q/E или ◄/►).",
     "커스터마이즈할 캐릭터 또는 성별 전환 (Q/E 또는 ◄/►).",
     "カスタマイズするキャラまたは性別を切替 (Q/E または ◄/►)。",
     "切换要自定义的角色或性别 (Q/E 或 ◄/►)。",
     "切換要自訂的角色或性別 (Q/E 或 ◄/►)。", "Düzenlenecek karakteri veya cinsiyeti seçin (Q/E veya ◄/►)."},
    /* AppDescNipples */
    {"Show or hide female nipples anatomy.",
     "Afficher ou masquer les mamelons féminins.",
     "Weibliche Brustwarzen anzeigen oder ausblenden.",
     "Mostra o nascondi i capezzoli femminili.",
     "Mostrar u ocultar los pezones femeninos.",
     "Mostrar ou ocultar mamilos femininos.",
     "Pokaż lub ukryj kobiece sutki.",
     "Показать или скрыть женские соски.",
     "여성 유두 표시 여부를 전환합니다.",
     "女性の乳首の表示を切り替えます。",
     "显示或隐藏女性乳头细节。",
     "顯示或隱藏女性乳頭細節。", "Kadın meme ucu anatomisini gösterin veya gizleyin."},
    /* AppDescAreolas */
    {"Select areola tone (Auto matches character skin tone).",
     "Choisir la teinte d'aréole (Auto suit la couleur de peau).",
     "Warzenhof-Ton wählen (Auto passt sich der Hautfarbe an).",
     "Scegli tono areole (Auto si adatta alla pelle).",
     "Elegir tono de areolas (Auto coincide con la piel).",
     "Escolher tom da aréola (Auto segue o tom de pele).",
     "Wybierz odcień otoczek (Auto dobiera do koloru skóry).",
     "Выбор оттенка ареол (Авто подбирает по тону кожи).",
     "유륜 톤을 선택합니다 (자동은 피부색에 맞춤).",
     "乳輪の色味を選択 (自動は肌色に合わせます)。",
     "选择乳晕色调 (自动将匹配角色肤色)。",
     "選擇乳暈色調 (自動將匹配角色膚色)。", "Areola tonunu seçin (Oto, karakterin ten rengine uyar)."},
    /* AppDescGenitals */
    {"Show or hide anatomical genitals.",
     "Afficher ou masquer l'anatomie génitale.",
     "Anatomische Genitalien anzeigen oder ausblenden.",
     "Mostra o nascondi i genitali anatomici.",
     "Mostrar u ocultar los genitales anatómicos.",
     "Mostrar ou ocultar genitais anatômicos.",
     "Pokaż lub ukryj anatomię genitaliów.",
     "Показать или скрыть анатомию гениталий.",
     "성기 해부학 표시 여부를 전환합니다.",
     "性器モデルの表示を切り替えます。",
     "显示或隐藏生殖器细节。",
     "顯示或隱藏生殖器細節。", "Anatomik cinsel organları gösterin veya gizleyin."},
    /* AppDescGenitalPack */
    {"Choose female NPC genital mesh variant (3 styles).",
     "Choisir la variante de maillage génital PNJ (3 styles).",
     "Weibliche NPC-Genitalvariante wählen (3 Stile).",
     "Scegli variante mesh genitali NPC (3 stili).",
     "Elegir variante de genitales para NPC femeninas (3 estilos).",
     "Escolher variante genital de NPC feminina (3 estilos).",
     "Wybierz wariant genitaliów dla kobiecych NPC (3 style).",
     "Выбор варианта меша гениталий для женских NPC (3 вида).",
     "여성 NPC 성기 메쉬 변형을 선택합니다 (3종).",
     "女性NPCの性器バリエーションを選択 (3種類)。",
     "选择女性NPC生殖器模型样式 (3种)。",
     "選擇女性NPC生殖器模型樣式 (3種)。", "Kadın NPC genital model varyantını seçin (3 stil)."},
    /* AppDescPubicHair */
    {"Select pubic hair style (Auto, shaved, trimmed, or 3D).",
     "Choisir le style de poils pubiens (Auto, rasé, taillé, 3D).",
     "Schamhaar-Stil wählen (Auto, rasiert, getrimmt, 3D).",
     "Scegli stile peli pubici (Auto, rasato, curato, 3D).",
     "Elegir estilo de vello púbico (Auto, afeitado, recortado, 3D).",
     "Escolher estilo de pelos pubianos (Auto, depilado, aparado, 3D).",
     "Wybierz styl owłosienia łonowego (Auto, gładko, przycięte, 3D).",
     "Стиль лобковых волос (Авто, брито, подстриж. или 3D).",
     "음모 스타일을 선택합니다 (자동, 제모, 정리됨, 3D).",
     "陰毛スタイルを選択 (自動・無毛・整え・3D)。",
     "选择阴毛样式 (自动、全剃、修剪或3D)。",
     "選擇陰毛樣式 (自動、全剃、修剪或3D)。", "Kasık kılı stilini seçin (oto, tıraşlı, kısa veya 3D)."},
    /* AppDescRemember */
    {"Save changes to OStimGTA.ini as defaults for new scenes.",
     "Sauver dans OStimGTA.ini par défaut pour les futures scènes.",
     "Änderungen in OStimGTA.ini für künftige Szenen speichern.",
     "Salva in OStimGTA.ini come predefinito per nuove scene.",
     "Guardar en OStimGTA.ini como valor por defecto.",
     "Salvar em OStimGTA.ini como padrão para novas cenas.",
     "Zapisuj zmiany w OStimGTA.ini dla przyszłych scen.",
     "Сохранять изменения в OStimGTA.ini для будущих сцен.",
     "변경 사항을 OStimGTA.ini에 저장해 다음 장면에 적용합니다.",
     "変更をOStimGTA.iniに保存し次回以降も適用します。",
     "将更改保存到 OStimGTA.ini 并用于后续场景。",
     "將變更儲存到 OStimGTA.ini 並用於後續場景。", "Yeni sahneler için varsayılan olarak OStimGTA.ini'ye kaydeder."},
    /* AppDescSaveNew */
    {"Save current F & M appearance as a new custom preset.",
     "Enregistrer l'apparence F/H actuelle comme nouveau préréglage.",
     "Aktuelles W/M-Aussehen als neue Vorlage speichern.",
     "Salva l'aspetto F/M attuale come nuovo preset.",
     "Guardar apariencia M/H actual como nuevo preajuste.",
     "Salvar aparência F/M atual como nova predefinição.",
     "Zapisz obecny wygląd K/M jako nowy własny preset.",
     "Сохранить текущие настройки Ж и М как новый пресет.",
     "현재 여/남 외형 설정을 새 사용자 프리셋으로 저장합니다.",
     "現在の男女設定を新規プリセットとして保存します。",
     "将当前男女外观保存为新的自定义预设。",
     "將目前男女外觀儲存為新的自訂預設。", "Mevcut K ve E görünümünü yeni ön ayar olarak kaydeder."},
    /* AppDescOverwrite */
    {"Overwrite the selected custom preset with current values.",
     "Écraser le préréglage personnalisé sélectionné.",
     "Ausgewählte eigene Vorlage mit aktuellen Werten überschreiben.",
     "Sovrascrivi il preset personalizzato selezionato.",
     "Sobrescribir el preajuste personalizado seleccionado.",
     "Sobrescrever a predefinição personalizada selecionada.",
     "Nadpisz wybrany własny preset bieżącymi ustawieniami.",
     "Перезаписать выбранный пользовательский пресет текущими настройками.",
     "선택한 사용자 프리셋을 현재 설정으로 덮어씁니다.",
     "選択中のカスタムプリセットを現在の設定で上書きします。",
     "用当前设置覆盖所选的自定义预设。",
     "用目前設定覆蓋所選的自訂預設。", "Seçili özel ön ayarın üzerine mevcut değerleri yazar."},
    /* AppDescDelete */
    {"Permanently delete the selected custom preset.",
     "Supprimer définitivement le préréglage personnalisé.",
     "Ausgewählte eigene Vorlage dauerhaft löschen.",
     "Elimina definitivamente il preset personalizzato.",
     "Eliminar permanentemente el preajuste seleccionado.",
     "Excluir permanentemente a predefinição selecionada.",
     "Trwale usuń wybrany własny preset.",
     "Удалить выбранный пользовательский пресет безвозвратно.",
     "선택한 사용자 프리셋을 영구 삭제합니다.",
     "選択中のカスタムプリセットを削除します。",
     "永久删除所选的自定义预设。",
     "永久刪除所選的自訂預設。", "Seçili özel ön ayarı kalıcı olarak siler."},
    /* AppDescApplyAllF */
    {"Apply these settings to all female actors in the scene.",
     "Appliquer ces réglages à toutes les actrices de la scène.",
     "Diese Einstellungen auf alle weiblichen Akteure anwenden.",
     "Applica queste impostazioni a tutte le attrici nella scena.",
     "Aplicar estos ajustes a todas las actrices de la escena.",
     "Aplicar estas configurações a todas as atrizes na cena.",
     "Zastosuj te ustawienia do wszystkich kobiet w scenie.",
     "Применить эти настройки ко всем женским актёрам в сцене.",
     "이 설정을 장면 내 모든 여성 배우에게 적용합니다.",
     "この設定をシーン内の全女性アクターに適用します。",
     "将这些设置应用到场景中的所有女性角色。",
     "將這些設定套用到場景中的所有女性角色。", "Bu ayarları sahnedeki tüm kadın oyunculara uygular."},
    /* AppDescApplyAllM */
    {"Apply these settings to all male actors in the scene.",
     "Appliquer ces réglages à tous les acteurs de la scène.",
     "Diese Einstellungen auf alle männlichen Akteure anwenden.",
     "Applica queste impostazioni a tutti gli attori nella scena.",
     "Aplicar estos ajustes a todos los actores de la escena.",
     "Aplicar estas configurações a todos os atores na cena.",
     "Zastosuj te ustawienia do wszystkich mężczyzn w scenie.",
     "Применить эти настройки ко всем мужским актёрам в сцене.",
     "이 설정을 장면 내 모든 남성 배우에게 적용합니다.",
     "この設定をシーン内の全男性アクターに適用します。",
     "将这些设置应用到场景中的所有男性角色。",
     "將這些設定套用到場景中的所有男性角色。", "Bu ayarları sahnedeki tüm erkek oyunculara uygular."},
    /* AppNoteDressed */
    {"Actor is dressed — changes will apply upon undressing.",
     "Acteur habillé — les changements s'appliqueront nu(e).",
     "Akteur angezogen — Änderungen gelten nach dem Ausziehen.",
     "Attore vestito — le modifiche si applicano allo spogliarsi.",
     "Actor vestido — se aplicará al desvestirse.",
     "Ator vestido — as mudanças serão aplicadas ao despir.",
     "Aktor jest ubrany — zmiany zadziałają po rozebraniu.",
     "Актёр одет — изменения применятся при раздевании.",
     "배우가 옷을 입고 있습니다 — 탈의 시 변경 사항이 적용됩니다.",
     "着衣中です — 脱衣時に変更が反映されます。",
     "角色当前穿着衣物 — 脱衣后将生效。",
     "角色目前穿著衣物 — 脫衣後將生效。", "Oyuncu giyinik — değişiklikler soyununca uygulanır."},
    /* AppNoteBuiltinLocked */
    {"Built-in preset cannot be overwritten or deleted.",
     "Un préréglage intégré ne peut être modifié ou supprimé.",
     "Integrierte Vorlage kann nicht geändert/gelöscht werden.",
     "I preset integrati non possono essere modificati/eliminati.",
     "Los preajustes integrados no se pueden modificar ni borrar.",
     "Predefinições integradas não podem ser alteradas/excluídas.",
     "Wbudowanego presetu nie można zmienić ani usunąć.",
     "Встроенный пресет нельзя изменить или удалить.",
     "기본 제공 프리셋은 덮어쓰거나 삭제할 수 없습니다.",
     "組み込みプリセットは変更・削除できません。",
     "内置预设不可覆盖或删除。",
     "內建預設不可覆蓋或刪除。", "Yerleşik ön ayar değiştirilemez veya silinemez."},
    /* AppNoteLuciaNative */
    {"Lucia uses her native mesh — NPC variants do not apply.",
     "Lucia utilise son maillage d'origine (pas de variante PNJ).",
     "Lucia nutzt ihr Original-Mesh — NPC-Varianten gelten nicht.",
     "Lucia usa la mesh originale — varianti NPC non applicabili.",
     "Lucia usa su malla original — las variantes NPC no aplican.",
     "Lucia usa malha original — variantes NPC não se aplicam.",
     "Lucia używa oryginalnego modelu — warianty NPC nie działają.",
     "У Лусии родной меш — варианты для NPC не применяются.",
     "Lucia는 고유 메쉬를 사용하므로 NPC 변형이 적용되지 않습니다.",
     "Luciaは固有モデルのためNPCバリエーションは適用外です。",
     "Lucia 使用原生模型 — NPC样式变体不适用。",
     "Lucia 使用原生模型 — NPC樣式變體不適用。", "Lucia özgün modelini kullanır — NPC varyantları uygulanmaz."},
    /* MsgAppPresetAppliedFmt */
    {"Preset applied: %s",
     "Préréglage appliqué : %s",
     "Vorlage angewendet: %s",
     "Preset applicato: %s",
     "Preajuste aplicado: %s",
     "Predefinição aplicada: %s",
     "Zastosowano preset: %s",
     "Пресет применён: %s",
     "프리셋 적용됨: %s",
     "プリセット適用: %s",
     "已应用预设: %s",
     "已套用預設: %s", "Ön ayar uygulandı: %s"},
    /* MsgAppPresetSavedFmt */
    {"New preset saved: %s",
     "Nouveau préréglage sauvé : %s",
     "Neue Vorlage gespeichert: %s",
     "Nuovo preset salvato: %s",
     "Nuevo preajuste guardado: %s",
     "Nova predefinição salva: %s",
     "Zapisano nowy preset: %s",
     "Новый пресет сохранён: %s",
     "새 프리셋 저장됨: %s",
     "新規プリセット保存: %s",
     "已保存新预设: %s",
     "已儲存新預設: %s", "Yeni ön ayar kaydedildi: %s"},
    /* MsgAppPresetOverwrittenFmt */
    {"Preset overwritten: %s",
     "Préréglage écrasé : %s",
     "Vorlage überschrieben: %s",
     "Preset sovrascritto: %s",
     "Preajuste sobrescrito: %s",
     "Predefinição sobrescrita: %s",
     "Nadpisano preset: %s",
     "Пресет перезаписан: %s",
     "프리셋 덮어쓰기 완료: %s",
     "プリセット上書き: %s",
     "已覆盖预设: %s",
     "已覆蓋預設: %s", "Ön ayarın üzerine yazıldı: %s"},
    /* MsgAppPresetDeletedFmt */
    {"Preset deleted: %s",
     "Préréglage supprimé : %s",
     "Vorlage gelöscht: %s",
     "Preset eliminato: %s",
     "Preajuste eliminado: %s",
     "Predefinição excluída: %s",
     "Usunięto preset: %s",
     "Пресет удалён: %s",
     "프리셋 삭제됨: %s",
     "プリセット削除: %s",
     "已删除预设: %s",
     "已刪除預設: %s", "Ön ayar silindi: %s"},
    /* MsgAppAppliedAllFmt */
    {"Appearance applied to %d actors",
     "Apparence appliquée à %d acteurs",
     "Aussehen auf %d Akteure angewendet",
     "Aspetto applicato a %d attori",
     "Apariencia aplicada a %d actores",
     "Aparência aplicada a %d atores",
     "Wygląd zastosowano dla %d aktorów",
     "Внешний вид применён ко всем актёрам (%d)",
     "배우 %d명에게 외형이 적용되었습니다",
     "%d人のアクターに外見を適用しました",
     "已将外观应用到 %d 名角色",
     "已將外觀套用到 %d 名角色", "Görünüm %d oyuncuya uygulandı"},
    /* AppFooter */
    {"Q/E Tab   ◄/► Change   Enter Apply   Esc Back",
     "Q/E Onglet   ◄/► Changer   Entrée Appliquer   Échap Retour",
     "Q/E Tab   ◄/► Ändern   Enter Anwenden   Esc Zurück",
     "Q/E Scheda   ◄/► Cambia   Invio Applica   Esc Indietro",
     "Q/E Pestaña   ◄/► Cambiar   Enter Aplicar   Esc Volver",
     "Q/E Aba   ◄/► Alterar   Enter Aplicar   Esc Volver",
     "Q/E Karta   ◄/► Zmień   Enter Zastosuj   Esc Wróć",
     "Q/E Вкладка   ◄/► Изменить   Enter Применить   Esc Назад",
     "Q/E 탭   ◄/► 변경   Enter 적용   Esc 뒤로",
     "Q/E タブ   ◄/► 変更   Enter 適用   Esc 戻る",
     "Q/E 标签   ◄/► 更改   Enter 应用   Esc 返回",
     "Q/E 分頁   ◄/► 變更   Enter 套用   Esc 返回", "Q/E Sekme   ◄/► Değiştir   Enter Uygula   Esc Geri"},

    /* StartSavedChars */
    {"Saved Characters",
     "Personnages sauvés",
     "Gespeicherte Charaktere",
     "Personaggi salvati",
     "Personajes guardados",
     "Personagens salvos",
     "Zapisane postacie",
     "Сохранённые персонажи",
     "저장된 캐릭터",
     "保存済みキャラクター",
     "已保存角色",
     "已儲存角色", "Kayıtlı karakterler"},
    /* SceneActors */
    {"Scene Characters",
     "Personnages de la scène",
     "Szenen-Charaktere",
     "Personaggi della scena",
     "Personajes de la escena",
     "Personagens da cena",
     "Postacie w scenie",
     "Персонажи сцены",
     "장면 캐릭터",
     "シーンのキャラクター",
     "场景角色",
     "場景角色", "Sahne karakterleri"},
    /* ActorsTitleInScene */
    {"Scene Characters",
     "Personnages de la scène",
     "Szenen-Charaktere",
     "Personaggi della scena",
     "Personajes de la escena",
     "Personagens da cena",
     "Postacie w scenie",
     "Персонажи сцены",
     "장면 캐릭터",
     "シーンのキャラクター",
     "场景角色",
     "場景角色", "Sahne karakterleri"},
    /* ActorsTitleSaved */
    {"Saved Characters",
     "Personnages sauvés",
     "Gespeicherte Charaktere",
     "Personaggi salvati",
     "Personajes guardados",
     "Personagens salvos",
     "Zapisane postacie",
     "Сохранённые персонажи",
     "저장된 캐릭터",
     "保存済みキャラクター",
     "已保存角色",
     "已儲存角色", "Kayıtlı karakterler"},
    /* ActorsSubInSceneFmt */
    {"%d in scene • %d saved (1:1)",
     "%d en scène • %d sauvé(s) (1:1)",
     "%d in Szene • %d gespeichert (1:1)",
     "%d in scena • %d salvati (1:1)",
     "%d en escena • %d guardado(s) (1:1)",
     "%d na cena • %d salvo(s) (1:1)",
     "%d w scenie • %d zapisanych (1:1)",
     "%d в сцене • %d сохранённых (1:1)",
     "장면 %d명 • 저장됨 %d명 (1:1)",
     "シーン内 %d人 • 保存済み %d人 (1:1)",
     "场景中 %d 人 • 已保存 %d 人 (1:1)",
     "場景中 %d 人 • 已儲存 %d 人 (1:1)", "Sahnede %d • %d kayıtlı (1:1)"},
    /* ActorsSubIdleFmt */
    {"%d saved 1:1 characters",
     "%d personnage(s) sauvé(s) (1:1)",
     "%d gespeicherte 1:1-Charaktere",
     "%d personaggi salvati (1:1)",
     "%d personaje(s) guardado(s) (1:1)",
     "%d personagem(ns) salvo(s) (1:1)",
     "Zapisane postacie (1:1): %d",
     "Сохранённых персонажей (1:1): %d",
     "저장된 1:1 캐릭터: %d명",
     "保存済み 1:1 キャラクター: %d人",
     "已保存 1:1 角色: %d 人",
     "已儲存 1:1 角色: %d 人", "%d kayıtlı 1:1 karakter"},
    /* ActorsRowSceneChar */
    {"Scene Character",
     "Personnage en scène",
     "Szenen-Charakter",
     "Personaggio in scena",
     "Personaje en escena",
     "Personagem na cena",
     "Postać w scenie",
     "Персонаж в сцене",
     "장면 캐릭터",
     "シーン内キャラ",
     "场景角色",
     "場景角色", "Sahne karakteri"},
    /* ActorsRowSave1to1 */
    {"Save Character (1:1)",
     "Sauver l'apparence (1:1)",
     "Charakter speichern (1:1)",
     "Salva aspetto (1:1)",
     "Guardar personaje (1:1)",
     "Salvar personagem (1:1)",
     "Zapisz wygląd (1:1)",
     "Сохранить внешность (1:1)",
     "캐릭터 저장 (1:1)",
     "外見を保存 (1:1)",
     "保存角色外观 (1:1)",
     "儲存角色外觀 (1:1)", "Karakteri kaydet (1:1)"},
    /* ActorsRowSavePlayer1to1 */
    {"Save Player (1:1)",
     "Sauver le joueur (1:1)",
     "Spieler speichern (1:1)",
     "Salva giocatore (1:1)",
     "Guardar jugador (1:1)",
     "Salvar jogador (1:1)",
     "Zapisz gracza (1:1)",
     "Сохранить игрока (1:1)",
     "플레이어 저장 (1:1)",
     "プレイヤーを保存 (1:1)",
     "保存玩家外观 (1:1)",
     "儲存玩家外觀 (1:1)", "Oyuncuyu kaydet (1:1)"},
    /* ActorsRowRemoveFromScene */
    {"Remove from Scene",
     "Retirer de la scène",
     "Aus Szene entfernen",
     "Rimuovi dalla scena",
     "Quitar de la escena",
     "Remover da cena",
     "Usuń ze sceny",
     "Удалить из сцены",
     "장면에서 제거",
     "シーンから削除",
     "移出场景",
     "移出場景", "Sahneden çıkar"},
    /* ActorsRowReturnPlayer */
    {"Return Player to Scene",
     "Ramener le joueur en scène",
     "Spieler in Szene zurückholen",
     "Riporta giocatore in scena",
     "Devolver jugador a la escena",
     "Retornar jogador à cena",
     "Przywróć gracza do sceny",
     "Вернуть игрока в сцену",
     "플레이어를 장면으로 복귀",
     "プレイヤーをシーンに戻す",
     "将玩家返回场景",
     "將玩家返回場景", "Oyuncuyu sahneye döndür"},
    /* ActorsRowSavedChar */
    {"Saved Character",
     "Sauvegardé",
     "Gespeichert",
     "Salvato",
     "Guardado",
     "Salvo",
     "Zapisany",
     "Сохранённый",
     "저장된 캐릭터",
     "保存済み",
     "已保存角色",
     "已儲存角色", "Kayıtlı karakter"},
    /* ActorsNoSaved */
    {"No saved characters",
     "Aucun personnage sauvé",
     "Keine gespeicherten Charaktere",
     "Nessun personaggio salvato",
     "Sin personajes guardados",
     "Nenhum personagem salvo",
     "Brak zapisanych postaci",
     "Нет сохранённых",
     "저장된 캐릭터 없음",
     "保存済みキャラなし",
     "暂无已保存角色",
     "暫無已儲存角色", "Kayıtlı karakter yok"},
    /* ActorsRowReplaceSelected */
    {"Replace Selected Actor",
     "Remplacer l'acteur sélectionné",
     "Gewählten Akteur ersetzen",
     "Sostituisci attore selezionato",
     "Reemplazar actor seleccionado",
     "Substituir ator selecionado",
     "Zastąp wybraną postać",
     "Заменить выбранного в сцене",
     "선택한 배우 교체",
     "選択中のキャラを置換",
     "替换当前选中角色",
     "替換目前選中角色", "Seçili oyuncuyu değiştir"},
    /* ActorsRowAddToScene */
    {"Add to Scene (+1)",
     "Ajouter à la scène (+1)",
     "Zur Szene hinzufügen (+1)",
     "Aggiungi alla scena (+1)",
     "Añadir a la escena (+1)",
     "Adicionar à cena (+1)",
     "Dodaj do sceny (+1)",
     "Добавить в сцену (+1)",
     "장면에 추가 (+1)",
     "シーンに追加 (+1)",
     "添加到场景 (+1)",
     "加入到場景 (+1)", "Sahneye ekle (+1)"},
    /* ActorsRowRenameSaved */
    {"Rename Saved",
     "Renommer",
     "Umbenennen",
     "Rinomina",
     "Renombrar",
     "Renomear",
     "Zmień nazwę",
     "Переименовать",
     "이름 변경",
     "名前を変更",
     "重命名",
     "重新命名", "Kaydı yeniden adlandır"},
    /* ActorsRowDeleteSaved */
    {"Delete Saved",
     "Supprimer la sauvegarde",
     "Gespeicherten löschen",
     "Elimina salvato",
     "Eliminar guardado",
     "Excluir salvo",
     "Usuń zapisaną postać",
     "Удалить из сохранённых",
     "저장된 캐릭터 삭제",
     "保存済みを削除",
     "删除已保存角色",
     "刪除已儲存角色", "Kaydı sil"},
    /* ActorsRenamePrompt */
    {"Enter name... Enter — save, Esc — cancel",
     "Entrez un nom... Entrée — sauver, Échap — annuler",
     "Name eingeben... Enter — speichern, Esc — abbrechen",
     "Inserisci nome... Invio — salva, Esc — annulla",
     "Escribe el nombre... Enter — guardar, Esc — cancelar",
     "Digite o nome... Enter — salvar, Esc — cancelar",
     "Wpisz nazwę... Enter — zapisz, Esc — anuluj",
     "Введите имя... Enter — сохранить, Esc — отмена",
     "이름 입력... Enter — 저장, Esc — 취소",
     "名前を入力... Enter — 保存, Esc — キャンセル",
     "输入名称... Enter — 保存, Esc — 取消",
     "輸入名稱... Enter — 儲存, Esc — 取消", "Ad girin... Enter — kaydet, Esc — iptal"},
    /* ActorsDescSceneChar */
    {"Select an actor in the scene (Q/E or ◄/►). Highlighted above head.",
     "Choisissez un acteur de la scène (Q/E ou ◄/►). Marqué au-dessus de la tête.",
     "Wähle einen Akteur in der Szene (Q/E oder ◄/►). Über dem Kopf markiert.",
     "Seleziona un attore nella scena (Q/E o ◄/►). Indicato sopra la testa.",
     "Elige un actor de la escena (Q/E o ◄/►). Marcado sobre su cabeza.",
     "Selecione um ator na cena (Q/E ou ◄/►). Marcado acima da cabeça.",
     "Wybierz postać w scenie (Q/E lub ◄/►). Wskaźnik nad głową.",
     "Выбор актёра в сцене (Q/E или ◄/►). Выбранный подсвечен над головой.",
     "장면 내 배우를 선택합니다 (Q/E 또는 ◄/►). 머리 위에 표시됩니다.",
     "シーン内のアクターを選択します (Q/E または ◄/►)。頭上にマーカー表示。",
     "选择场景中的角色 (Q/E 或 ◄/►)，头顶会显示标记。",
     "選擇場景中的角色 (Q/E 或 ◄/►)，頭頂會顯示標記。", "Sahneden bir oyuncu seçin (Q/E veya ◄/►). Başının üstü vurgulanır."},
    /* ActorsDescSave1to1 */
    {"Capture selected actor's 1:1 look, outfit, morphs, and anatomy.",
     "Capture l'apparence 1:1, la tenue, les morphs et l'anatomie de l'acteur.",
     "Speichert 1:1-Look, Outfit, Morphs und Anatomie des gewählten Akteurs.",
     "Salva aspetto 1:1, abiti, morph e anatomia dell'attore selezionato.",
     "Guarda el aspecto 1:1, atuendo, morphs y anatomía del actor.",
     "Salva aparência 1:1, roupas, morphs e anatomia do ator selecionado.",
     "Zapisuje 1:1 wygląd, strój, morfy i anatomię wybranej postaci.",
     "Сохраняет 1:1 внешность, одежду, морфы и анатомию выбранного актёра.",
     "선택한 배우의 1:1 외형, 의상, 모프 및 해부학 설정을 저장합니다.",
     "選択キャラの1:1外見・衣装・モーフ・解剖学設定を保存します。",
     "保存选中角色的 1:1 外观、服装、形变和解剖设置。",
     "儲存選中角色的 1:1 外觀、服裝、形變與解剖設定。", "Seçili oyuncunun görünümünü, kıyafetini ve anatomisini 1:1 kaydeder."},
    /* ActorsDescSavePlayer1to1 */
    {"Capture the player's 1:1 look, outfit, morphs, and anatomy.",
     "Capture l'apparence 1:1, la tenue, les morphs et l'anatomie du joueur.",
     "Speichert 1:1-Look, Outfit, Morphs und Anatomie des Spielers.",
     "Salva aspetto 1:1, abiti, morph e anatomia del giocatore.",
     "Guarda el aspecto 1:1, atuendo, morphs y anatomía del jugador.",
     "Salva aparência 1:1, roupas, morphs e anatomia do jogador.",
     "Zapisuje 1:1 wygląd, strój, morfy i anatomię gracza.",
     "Сохраняет 1:1 внешность, одежду, морфы и анатомию игрока.",
     "플레이어의 1:1 외형, 의상, 모프 및 해부학 설정을 저장합니다.",
     "プレイヤーの1:1外見・衣装・モーフ・解剖学設定を保存します。",
     "保存玩家的 1:1 外观、服装、形变和解剖设置。",
     "儲存玩家的 1:1 外觀、服裝、形變與解剖設定。", "Oyuncunun görünümünü, kıyafetini ve anatomisini 1:1 kaydeder."},
    /* ActorsDescRemoveFromScene */
    {"Remove selected actor from the scene and switch to a compatible N-1 scene.",
     "Retire l'acteur sélectionné et passe à une scène N-1 compatible.",
     "Entfernt den gewählten Akteur und wechselt zu einer N-1-Szene.",
     "Rimuove l'attore selezionato e passa a una scena N-1 compatibile.",
     "Quita al actor seleccionado y cambia a una escena N-1 compatible.",
     "Remove o ator selecionado e muda para uma cena N-1 compatível.",
     "Usuwa wybraną postać i przełącza na zgodną scenę N-1.",
     "Удаляет выбранного актёра и переключает на совместимую сцену (N-1).",
     "선택한 배우를 장면에서 제거하고 호환되는 N-1 장면으로 전환합니다.",
     "選択アクターをシーンから外し、互換性のある N-1 シーンへ切り替えます。",
     "将选中角色移出场景并切换到兼容的 N-1 场景。",
     "將選中角色移出場景並切換至相容的 N-1 場景。", "Seçili oyuncuyu çıkarır ve uyumlu N-1 sahnesine geçer."},
    /* ActorsDescReturnPlayer */
    {"Bring the hidden player back into the active scene (+1 actor).",
     "Ramène le joueur caché dans la scène active (+1 acteur).",
     "Holt den versteckten Spieler zurück in die aktive Szene (+1 Akteur).",
     "Riporta il giocatore nascosto nella scena attiva (+1 attore).",
     "Devuelve al jugador oculto a la escena activa (+1 actor).",
     "Traz o jogador oculto de volta à cena ativa (+1 ator).",
     "Przywraca ukrytego gracza do aktywnej sceny (+1 postać).",
     "Возвращает скрытого игрока обратно в активную сцену (+1 актёр).",
     "숨겨진 플레이어를 현재 장면으로 다시 불러옵니다 (+1 배우).",
     "非表示のプレイヤーを現在のシーンに戻します (+1 アクター)。",
     "将隐藏的玩家重新加入当前场景 (+1 角色)。",
     "將隱藏的玩家重新加入目前場景 (+1 角色)。", "Gizlenen oyuncuyu etkin sahneye geri getirir (+1 oyuncu)."},
    /* ActorsDescSavedChar */
    {"Browse saved 1:1 characters (◄/►).",
     "Parcourir les personnages 1:1 sauvés (◄/►).",
     "Gespeicherte 1:1-Charaktere durchblättern (◄/►).",
     "Sfoglia i personaggi 1:1 salvati (◄/►).",
     "Explorar personajes 1:1 guardados (◄/►).",
     "Navegar pelos personagens 1:1 salvos (◄/►).",
     "Przeglądaj zapisane postacie 1:1 (◄/►).",
     "Выбор сохранённого персонажа 1:1 (◄/►).",
     "저장된 1:1 캐릭터를 탐색합니다 (◄/►).",
     "保存済みの 1:1 キャラクターを選択します (◄/►)。",
     "浏览已保存的 1:1 角色 (◄/►)。",
     "瀏覽已儲存的 1:1 角色 (◄/►)。", "Kayıtlı 1:1 karakterlere göz atın (◄/►)."},
    /* ActorsDescReplaceSelected */
    {"Spawn saved character 1:1 and replace the selected scene actor.",
     "Fait apparaître le perso 1:1 et remplace l'acteur sélectionné.",
     "Spawnt den 1:1-Charakter und ersetzt den gewählten Akteur.",
     "Genera il personaggio 1:1 e sostituisce l'attore selezionato.",
     "Genera el personaje 1:1 y reemplaza al actor seleccionado.",
     "Gera o personagem 1:1 e substitui o ator selecionado.",
     "Spawnuje zapisaną postać 1:1 i zastępuje wybranego aktora.",
     "Спавнит сохранённого 1:1 и заменяет выбранного актёра в сцене.",
     "저장된 1:1 캐릭터를 소환하여 선택한 배우를 교체합니다.",
     "保存済み 1:1 キャラをスポーンし選択アクターと置換します。",
     "生成已保存的 1:1 角色并替换当前选中的场景角色。",
     "生成已儲存的 1:1 角色並替換目前選中的場景角色。", "Kayıtlı karakteri 1:1 oluşturup seçili oyuncunun yerine koyar."},
    /* ActorsDescAddToScene */
    {"Spawn saved character 1:1 and add them to the active scene (+1).",
     "Fait apparaître le perso 1:1 et l'ajoute à la scène (+1).",
     "Spawnt den 1:1-Charakter und fügt ihn zur Szene hinzu (+1).",
     "Genera il personaggio 1:1 e lo aggiunge alla scena (+1).",
     "Genera el personaje 1:1 y lo añade a la escena (+1).",
     "Gera o personagem 1:1 e o adiciona à cena (+1).",
     "Spawnuje zapisaną postać 1:1 i dodaje ją do sceny (+1).",
     "Спавнит сохранённого 1:1 и добавляет его в сцену (+1 актёр).",
     "저장된 1:1 캐릭터를 소환하여 장면에 추가합니다 (+1).",
     "保存済み 1:1 キャラをスポーンしシーンに追加します (+1)。",
     "生成已保存的 1:1 角色并将其添加到当前场景 (+1)。",
     "生成已儲存的 1:1 角色並將其加入到目前場景 (+1)。", "Kayıtlı karakteri 1:1 oluşturup etkin sahneye ekler (+1)."},
    /* ActorsDescRenameSaved */
    {"Edit the saved character's display name inline.",
     "Modifie le nom du personnage sauvé directement ici.",
     "Bearbeitet den Namen des gespeicherten Charakters direkt hier.",
     "Modifica il nome del personaggio salvato direttamente qui.",
     "Edita el nombre del personaje guardado directamente.",
     "Edita o nome do personagem salvo diretamente aqui.",
     "Edytuje nazwę zapisanej postaci bezpośrednio w menu.",
     "Переименовать сохранённого персонажа прямо в меню.",
     "저장된 캐릭터의 표시 이름을 바로 수정합니다.",
     "保存済みキャラクターの表示名をその場で変更します。",
     "直接编辑已保存角色的显示名称。",
     "直接編輯已儲存角色的顯示名稱。", "Kayıtlı karakterin görünen adını yerinde düzenleyin."},
    /* ActorsDescDeleteSaved */
    {"Permanently remove the selected saved character from disk.",
     "Supprime définitivement le personnage sauvé du disque.",
     "Löscht den gespeicherten Charakter dauerhaft von der Festplatte.",
     "Elimina definitivamente il personaggio salvato dal disco.",
     "Elimina permanentemente el personaje guardado del disco.",
     "Exclui permanentemente o personagem salvo do disco.",
     "Trwale usuwa wybraną zapisaną postać z dysku.",
     "Удаляет выбранного сохранённого персонажа из файла.",
     "선택한 저장된 캐릭터를 영구적으로 삭제합니다.",
     "選択した保存済みキャラクターを完全に削除します。",
     "永久删除选中的已保存角色。",
     "永久刪除選中的已儲存角色。", "Seçili kayıtlı karakteri diskten kalıcı olarak siler."},
    /* ActorsNoteMinOne */
    {"At least 1 actor must remain in the scene.",
     "Au moins 1 acteur doit rester dans la scène.",
     "Mindestens 1 Akteur muss in der Szene bleiben.",
     "Almeno 1 attore deve rimanere nella scena.",
     "Debe quedar al menos 1 actor en la escena.",
     "Pelo menos 1 ator deve permanecer na cena.",
     "W scenie musi pozostać co najmniej 1 postać.",
     "В сцене должен оставаться хотя бы 1 актёр.",
     "장면에는 최소 1명의 배우가 남아 있어야 합니다.",
     "シーンには最低1人のアクターが必要です。",
     "场景中必须至少保留 1 名角色。",
     "場景中必須至少保留 1 名角色。", "Sahnede en az 1 oyuncu kalmalı."},
    /* ActorsNoteMaxActors */
    {"Maximum of 8 actors in a scene reached.",
     "Limite maximale de 8 acteurs atteinte.",
     "Maximum von 8 Akteuren in einer Szene erreicht.",
     "Raggiunto il limite massimo di 8 attori nella scena.",
     "Se alcanzó el máximo de 8 actores en la escena.",
     "Limite máximo de 8 atores na cena atingido.",
     "Osiągnięto limit 8 postaci w scenie.",
     "Достигнут лимит: максимум 8 актёров в сцене.",
     "장면당 최대 8명의 배우 제한에 도달했습니다.",
     "シーンの最大人数(8人)に達しています。",
     "已达到场景最大角色数 (8 人)。",
     "已達到場景最大角色數 (8 人)。", "Sahnede azami 8 oyuncu sınırına ulaşıldı."},
    /* ActorsFooterInScene */
    {"Q/E Tab   ◄/► Select   Enter Action   Del Delete   Esc Back",
     "Q/E Onglet   ◄/► Choisir   Entrée Action   Suppr Suppr.   Échap Retour",
     "Q/E Tab   ◄/► Wählen   Enter Aktion   Entf Löschen   Esc Zurück",
     "Q/E Scheda   ◄/► Scegli   Invio Azione   Canc Elimina   Esc Indietro",
     "Q/E Pestaña   ◄/► Elegir   Enter Acción   Supr Borrar   Esc Volver",
     "Q/E Aba   ◄/► Escolher   Enter Ação   Del Apagar   Esc Voltar",
     "Q/E Karta   ◄/► Wybierz   Enter Akcja   Del Usuń   Esc Wróć",
     "Q/E Вкладка   ◄/► Выбор   Enter Действие   Del Удалить   Esc Назад",
     "Q/E 탭   ◄/► 선택   Enter 실행   Del 삭제   Esc 뒤로",
     "Q/E タブ   ◄/► 選択   Enter 実行   Del 削除   Esc 戻る",
     "Q/E 标签   ◄/► 选择   Enter 执行   Del 删除   Esc 返回",
     "Q/E 分頁   ◄/► 選擇   Enter 執行   Del 刪除   Esc 返回", "Q/E Sekme   ◄/► Seç   Enter İşlem   Del Sil   Esc Geri"},
    /* ActorsFooterIdle */
    {"Q/E Tab   ◄/► Select   Enter Action   Del Delete   Esc Back",
     "Q/E Onglet   ◄/► Choisir   Entrée Action   Suppr Suppr.   Échap Retour",
     "Q/E Tab   ◄/► Wählen   Enter Aktion   Entf Löschen   Esc Zurück",
     "Q/E Scheda   ◄/► Scegli   Invio Azione   Canc Elimina   Esc Indietro",
     "Q/E Pestaña   ◄/► Elegir   Enter Acción   Supr Borrar   Esc Volver",
     "Q/E Aba   ◄/► Escolher   Enter Ação   Del Apagar   Esc Voltar",
     "Q/E Karta   ◄/► Wybierz   Enter Akcja   Del Usuń   Esc Wróć",
     "Q/E Вкладка   ◄/► Выбор   Enter Действие   Del Удалить   Esc Назад",
     "Q/E 탭   ◄/► 선택   Enter 실행   Del 삭제   Esc 뒤로",
     "Q/E タブ   ◄/► 選択   Enter 実行   Del 削除   Esc 戻る",
     "Q/E 标签   ◄/► 选择   Enter 执行   Del 删除   Esc 返回",
     "Q/E 分頁   ◄/► 選擇   Enter 執行   Del 刪除   Esc 返回", "Q/E Sekme   ◄/► Seç   Enter İşlem   Del Sil   Esc Geri"},
    /* ActorsFooterRename */
    {"Type name   Enter Save   Backspace Delete   Esc Cancel",
     "Tapez le nom   Entrée Sauver   Retour Effacer   Échap Annuler",
     "Name tippen   Enter Speichern   Rück Löschen   Esc Abbrechen",
     "Scrivi nome   Invio Salva   Backspace Cancella   Esc Annulla",
     "Escribe nombre   Enter Guardar   Retroceso Borrar   Esc Cancelar",
     "Digite o nome   Enter Salvar   Backspace Apagar   Esc Cancelar",
     "Wpisz nazwę   Enter Zapisz   Backspace Usuń   Esc Anuluj",
     "Ввод имени   Enter Сохранить   Backspace Стереть   Esc Отмена",
     "이름 입력   Enter 저장   Backspace 지우기   Esc 취소",
     "名前入力   Enter 保存   Backspace 削除   Esc キャンセル",
     "输入名称   Enter 保存   Backspace 删除   Esc 取消",
     "輸入名稱   Enter 儲存   Backspace 刪除   Esc 取消", "Ad yazın   Enter Kaydet   Backspace Sil   Esc İptal"},
    /* MsgCharSavedFmt */
    {"Saved 1:1 character: %s",
     "Personnage sauvé (1:1) : %s",
     "1:1-Charakter gespeichert: %s",
     "Personaggio salvato (1:1): %s",
     "Personaje guardado (1:1): %s",
     "Personagem salvo (1:1): %s",
     "Zapisano postać (1:1): %s",
     "Сохранён (1:1): %s",
     "1:1 캐릭터 저장됨: %s",
     "1:1キャラを保存しました: %s",
     "已保存 1:1 角色: %s",
     "已儲存 1:1 角色: %s", "1:1 karakter kaydedildi: %s"},
    /* MsgCharSaveErr */
    {"Failed to capture character appearance.",
     "Échec de la capture de l'apparence.",
     "Charakter konnte nicht gespeichert werden.",
     "Impossibile salvare l'aspetto del personaggio.",
     "No se pudo guardar el personaje.",
     "Falha ao capturar a aparência do personagem.",
     "Nie udało się zapisać wyglądu postaci.",
     "Не удалось сохранить внешность персонажа.",
     "캐릭터 외형 캡처에 실패했습니다.",
     "キャラクターの外見保存に失敗しました。",
     "捕获角色外观失败。",
     "擷取角色外觀失敗。", "Karakter görünümü kaydedilemedi."},
    /* MsgCharReplacedFmt */
    {"Replaced scene actor with: %s",
     "Acteur remplacé par : %s",
     "Akteur ersetzt durch: %s",
     "Attore sostituito con: %s",
     "Actor reemplazado por: %s",
     "Ator substituído por: %s",
     "Zastąpiono aktora: %s",
     "Актёр заменён на: %s",
     "배우가 교체되었습니다: %s",
     "アクターを置換しました: %s",
     "已替换角色为: %s",
     "已替換角色為: %s", "Sahnedeki oyuncu şununla değiştirildi: %s"},
    /* MsgCharAddedFmt */
    {"Added to scene: %s",
     "Ajouté à la scène : %s",
     "Zur Szene hinzugefügt: %s",
     "Aggiunto alla scena: %s",
     "Añadido a la escena: %s",
     "Adicionado à cena: %s",
     "Dodano do sceny: %s",
     "Добавлен в сцену: %s",
     "장면에 추가됨: %s",
     "シーンに追加しました: %s",
     "已添加到场景: %s",
     "已加入到場景: %s", "Sahneye eklendi: %s"},
    /* MsgCharRemovedFmt */
    {"Removed from scene: %s",
     "Retiré de la scène : %s",
     "Aus Szene entfernt: %s",
     "Rimosso dalla scena: %s",
     "Quitado de la escena: %s",
     "Removido da cena: %s",
     "Usunięto ze sceny: %s",
     "Удалён из сцены: %s",
     "장면에서 제거됨: %s",
     "シーンから削除しました: %s",
     "已移出场景: %s",
     "已移出場景: %s", "Sahneden çıkarıldı: %s"},
    /* MsgPlayerHiddenCenter */
    {"Player hidden at scene center (camera kept).",
     "Joueur caché au centre de la scène (caméra conservée).",
     "Spieler in Szenenmitte versteckt (Kamera bleibt).",
     "Giocatore nascosto al centro scena (telecamera attiva).",
     "Jugador oculto en el centro (cámara conservada).",
     "Jogador oculto no centro da cena (câmera mantida).",
     "Gracz ukryty w centrum sceny (kamera zachowana).",
     "Игрок скрыт в центре сцены (камера сохранена).",
     "플레이어가 장면 중앙에 숨겨졌습니다 (카메라 유지).",
     "プレイヤーをシーン中央で非表示にしました（カメラ維持）。",
     "玩家已隐藏在场景中心（保留相机）。",
     "玩家已隱藏在場景中心（保留鏡頭）。", "Oyuncu sahne merkezinde gizlendi (kamera korundu)."},
    /* MsgPlayerReturned */
    {"Player returned to scene.",
     "Joueur revenu dans la scène.",
     "Spieler ist in die Szene zurückgekehrt.",
     "Giocatore tornato nella scena.",
     "Jugador devuelto a la escena.",
     "Jogador retornou à cena.",
     "Gracz wrócił do sceny.",
     "Игрок возвращён в сцену.",
     "플레이어가 장면으로 복귀했습니다.",
     "プレイヤーがシーンに戻りました。",
     "玩家已返回场景。",
     "玩家已返回場景。", "Oyuncu sahneye döndü."},
    /* MsgCharRenamedFmt */
    {"Renamed to: %s",
     "Renommé en : %s",
     "Umbenannt in: %s",
     "Rinominato in: %s",
     "Renombrado a: %s",
     "Renomeado para: %s",
     "Zmieniono nazwę na: %s",
     "Переименовано: %s",
     "이름 변경됨: %s",
     "名前を変更しました: %s",
     "已重命名为: %s",
     "已重新命名為: %s", "Yeni ad: %s"},
    /* MsgCharDeletedFmt */
    {"Deleted saved character: %s",
     "Personnage supprimé : %s",
     "Gespeicherter Charakter gelöscht: %s",
     "Personaggio eliminato: %s",
     "Personaje eliminado: %s",
     "Personagem excluído: %s",
     "Usunięto postać: %s",
     "Удалён из сохранённых: %s",
     "저장된 캐릭터 삭제됨: %s",
     "保存済みキャラを削除しました: %s",
     "已删除保存的角色: %s",
     "已刪除儲存的角色: %s", "Kayıtlı karakter silindi: %s"},
    /* MsgCharSpawnErr */
    {"Failed to spawn saved character.",
     "Échec de l'apparition du personnage sauvé.",
     "Gespeicherter Charakter konnte nicht gespawnt werden.",
     "Impossibile generare il personaggio salvato.",
     "Error al generar el personaje guardado.",
     "Falha ao gerar o personagem salvo.",
     "Błąd spawnu zapisanej postaci.",
     "Ошибка спавна сохранённого персонажа.",
     "저장된 캐릭터 소환에 실패했습니다.",
     "保存済みキャラクターのスポーンに失敗しました。",
     "生成已保存角色失败。",
     "生成已儲存角色失敗。", "Kayıtlı karakter oluşturulamadı."},
    /* BadgeCine */
    {"CINE", "CINÉ", "KINO", "CINE", "CINE", "CINE", "KINO", "КИНО", "시네", "シネマ", "电影", "電影", "SİNE"},
    /* BadgePov */
    {"POV", "POV", "POV", "POV", "POV", "POV", "POV", "POV", "POV", "POV", "第一人称", "第一人稱", "POV"},
    /* BadgeEdge */
    {"96% HOLD", "96% STOP", "96% HALT", "96% STOP", "96% STOP", "96% STOP", "96% STOP", "96% СТОП", "96% 대기", "96%停止", "96%暂停", "96%暫停", "%96 TUT"},
    /* BadgeAfterglow */
    {"AFTERGLOW", "APRÈS-EXTASE", "NACHGLÜHEN", "DOPO-ESTASI", "RESPLANDOR", "PÓS-CLÍMAX", "BŁOGOŚĆ", "ОТДЫХ", "여운", "余韻", "余韵", "餘韻", "RAHATLAMA"},
    /* HudCine */
    {"Cine/POV", "Ciné/POV", "Kino/POV", "Cine/POV", "Cine/POV", "Cine/POV", "Kino/POV", "Кино/POV", "시네/POV", "シネマ/POV", "电影/POV", "電影/POV", "Sine/POV"},
    /* SceneCinematicCam */
    {"Cinematic / POV Camera",
     "Caméra Cinématique / POV",
     "Kino- / POV-Kamera",
     "Camera Cinematica / POV",
     "Cámara Cinemática / POV",
     "Câmera Cinemática / POV",
     "Kamera Kinowa / POV",
     "Кинематографическая / POV камера",
     "시네마틱 / 1인칭 POV 카메라",
     "シネマティック / 一人称POVカメラ",
     "电影导演 / 第一人称POV镜头",
     "電影導演 / 第一人稱POV鏡頭", "Sinematik / POV kamera"},
    /* KbCinematicCam */
    {"Cinematic / POV Camera",
     "Caméra Cinématique / POV",
     "Kino- / POV-Kamera",
     "Camera Cinematica / POV",
     "Cámara Cinemática / POV",
     "Câmera Cinemática / POV",
     "Kamera Kinowa / POV",
     "Кино / POV камера",
     "시네마틱 / POV 카메라",
     "シネマティック / POVカメラ",
     "电影 / POV镜头",
     "電影 / POV鏡頭", "Sinematik / POV kamera"},
    /* SetPPA */
    {"Penis Physics (Inertia/Erection)",
     "Physique du Pénis (Inertie/Érection)",
     "Penis-Physik (Trägheit/Erektion)",
     "Fisica del Pene (Inerzia/Erezione)",
     "Física del Pene (Inercia/Erección)",
     "Física do Pênis (Inércia/Ereção)",
     "Fizyka Penisa (Bezwładność/Erekcja)",
     "Физика пениса (инерция/эрекция)",
     "남성 물리 (관성/발기)",
     "男性物理 (慣性・勃起)",
     "男性物理 (惯性/勃起)",
     "男性物理 (慣性/勃起)", "Penis fiziği (atalet/ereksiyon)"},
    /* SetPPAStrength */
    {"Penis Physics Strength",
     "Intensité Physique du Pénis",
     "Penis-Physikstärke",
     "Intensità Fisica Pene",
     "Intensidad Física Pene",
     "Intensidade Física Pênis",
     "Siła Fizyki Penisa",
     "Сила физики пениса",
     "남성 물리 강도",
     "男性物理強度",
     "男性物理强度",
     "男性物理強度", "Penis fiziği gücü"},
    /* SetBreathingSpasms */
    {"Breathing & Orgasm Body Spasms",
     "Respiration & Spasmes d'Orgasme",
     "Atmung & Orgasmus-Zuckungen",
     "Respiro & Spasmi dell'Orgasmo",
     "Respiración y Espasmos de Orgasmo",
     "Respiração e Espasmos de Orgasmo",
     "Oddech i Skurcze Orgazmu",
     "Дыхание и спазмы при оргазме",
     "호흡 및 오르가즘 전신 경련",
     "呼吸＆オーガズム全身痙攣",
     "胸腹呼吸与高潮身体痉挛",
     "胸腹呼吸與高潮身體痙攣", "Nefes ve orgazm kasılmaları"},
    /* SetAfterglow */
    {"Post-Orgasm Relaxation (7.5s)",
     "Détente Après-Orgasme (7.5s)",
     "Entspannung nach Orgasmus (7.5s)",
     "Rilassamento Post-Orgasmo (7.5s)",
     "Relajación Post-Orgasmo (7.5s)",
     "Relaxamento Pós-Orgasmo (7.5s)",
     "Relaks po Orgazmie (7.5s)",
     "Расслабление после оргазма",
     "오르가즘 후 이완 표정 (7.5초)",
     "オーガズム後の余韻リラックス",
     "高潮后放松余韵 (7.5秒)",
     "高潮後放鬆餘韻 (7.5秒)", "Orgazm sonrası rahatlama (7,5 sn)"},
    /* SetClimaxAhegao */
    {"Climax Eye-Roll Peak",
     "Révulsion des Yeux au Climax",
     "Augenrollen beim Höhepunkt",
     "Occhi Rovesciati al Climax",
     "Ojos en Blanco en Clímax",
     "Revirar de Olhos no Clímax",
     "Przewracanie Oczami w Szczycie",
     "Закатывание глаз на пике оргазма",
     "클라이맥스 눈 뒤집힘",
     "絶頂時の白目ピーク",
     "高潮翻白眼峰值",
     "高潮翻白眼峰值", "Dorukta göz devirme"},
    /* SetEdging */
    {"No Auto-Orgasm (Hold at 96%)",
     "Sans Orgasme Auto (Bloquer à 96%)",
     "Kein Auto-Orgasmus (Bei 96% halten)",
     "Niente Orgasmo Auto (Ferma al 96%)",
     "Sin Orgasmo Auto (Frenar al 96%)",
     "Sem Orgasmo Auto (Parar em 96%)",
     "Bez Auto-Orgazmu (Stop na 96%)",
     "Без авто-оргазма (стоп на 96%)",
     "자동 오르가즘 끄기 (96% 정지)",
     "自動絶頂なし (96%で停止)",
     "关闭自动高潮 (停在96%)",
     "關閉自動高潮 (停在96%)", "Oto orgazm yok (%96'da tut)"},
    /* SetClimaxSlowMo */
    {"Climax Slow-Motion Effect",
     "Ralenti au Climax",
     "Zeitlupe beim Höhepunkt",
     "Rallentatore al Climax",
     "Cámara Lenta en Clímax",
     "Câmera Lenta no Clímax",
     "Zwolnione Tempo w Orgazmie",
     "Замедление времени на пике оргазма",
     "클라이맥스 슬로우 모션",
     "絶頂スローモーション演出",
     "高潮慢动作演出",
     "高潮慢動作演出", "Dorukta ağır çekim"},
    /* SetAutoEyeContact */
    {"Auto Partner Eye Contact",
     "Contact Visuel Automatique",
     "Automatischer Augenkontakt",
     "Contatto Visivo Automatico",
     "Contacto Visual Automático",
     "Contato Visual Automático",
     "Automatyczny Kontakt Wzrokowy",
     "Автоматический зрительный контакт",
     "자동 파트너 시선 맞춤",
     "自動アイコンタクト",
     "自动伴侣眼神交流",
     "自動伴侶眼神交流", "Partnerle oto göz teması"},
    /* SetCineAutoStart */
    {"Cinematic Cam Auto on Start",
     "Caméra Ciné Auto au Démarrage",
     "Kino-Kamera beim Start",
     "Camera Cine Auto all'Avvio",
     "Cámara Cine Auto al Iniciar",
     "Câmera Cine Auto ao Iniciar",
     "Auto Kamera Kinowa na Start",
     "Автозапуск кинокамеры в сцене",
     "씬 시작 시 시네마틱 카메라 자동",
     "シーン開始時にシネマティックカメラ自動",
     "场景开始自动启用电影镜头",
     "場景開始自動啟用電影鏡頭", "Başlarken sinematik kamera"},
    /* SetCineCutInterval */
    {"Cinematic Cut Interval (s)",
     "Intervalle de Coupe Ciné (s)",
     "Kino-Schnittintervall (s)",
     "Intervallo Tagli Cine (s)",
     "Intervalo de Corte Cine (s)",
     "Intervalo de Corte Cine (s)",
     "Interwał Cięć Kinowych (s)",
     "Интервал смены ракурсов (с)",
     "시네마틱 컷 전환 간격 (초)",
     "シネマティックカット間隔 (秒)",
     "电影镜头切换间隔 (秒)",
     "電影鏡頭切換間隔 (秒)", "Sinematik kesme aralığı (sn)"},
    /* SetCineClimaxFocus */
    {"Cinematic Orgasm Close-Up Cut",
     "Gros Plan Auto à l'Orgasme",
     "Automatische Orgasmus-Nahaufnahme",
     "Primo Piano Auto all'Orgasmo",
     "Primer Plano Auto en Orgasmo",
     "Close-Up Auto no Orgasmo",
     "Zbliżenie na Twarz przy Orgazmie",
     "Крупный план лица при оргазме",
     "오르가즘 시 얼굴 클로즈업 컷",
     "オーガズム時の顔クローズアップ",
     "高潮自动面部特写切换",
     "高潮自動面部特寫切換", "Orgazmda yakın çekim"},
    /* SetCineHandheld */
    {"Cinematic Handheld Sway",
     "Mouvement Caméra à l'Épaule",
     "Handkamera-Bewegung",
     "Oscillazione Camera a Mano",
     "Balanceo Cámara en Mano",
     "Movimento Câmera na Mão",
     "Ruch Kamery z Ręki",
     "Покачивание ручной камеры",
     "핸드헬드 카메라 흔들림",
     "手持ちカメラの揺れ",
     "手持电影镜头微晃",
     "手持電影鏡頭微晃", "Sinematik el kamerası salınımı"},
    /* SetCineWallAvoid */
    {"Cinematic Wall Collision Avoid",
     "Évitement des Murs (Caméra Ciné)",
     "Kino-Kamera Wandkollision meiden",
     "Evita Collisioni Muri (Cam Cine)",
     "Evitar Colisión con Paredes",
     "Evitar Colisão com Paredes",
     "Unikanie Ścian (Kamera Kinowa)",
     "Обход стен кинокамерой",
     "시네마틱 카메라 벽 충돌 회피",
     "シネマティックカメラ壁衝突回避",
     "电影镜头防穿墙回拉",
     "電影鏡頭防穿牆回拉", "Sinematik kamera duvardan kaçınsın"},
    /* MsgCineDirectorOn */
    {"Cinematic Camera: Director Mode ON (Tab: Next Cut, Scroll: Zoom)",
     "Caméra Ciné : Mode Réalisateur ACTIVÉ (Tab : Plan suivant)",
     "Kino-Kamera: Regie-Modus AN (Tab: Nächster Schnitt)",
     "Camera Cine: Modalità Regista ON (Tab: Prossima inquadratura)",
     "Cámara Cine: Modo Director ACTIVO (Tab: Siguiente plano)",
     "Câmera Cine: Modo Diretor ATIVO (Tab: Próximo ângulo)",
     "Kamera Kinowa: Tryb Reżysera WŁ. (Tab: Następne ujęcie)",
     "Кинокамера: Режим режиссёра ВКЛ (Tab: след. ракурс, Колесо: зум)",
     "시네마틱 카메라: 디렉터 모드 켜짐 (Tab: 다음 컷)",
     "シネマティックカメラ: 監督モード ON (Tab: 次のカット)",
     "电影镜头：导演模式已开启 (Tab: 切换机位, 滚轮: 缩放)",
     "電影鏡頭：導演模式已開啟 (Tab: 切換機位, 滾輪: 縮放)", "Sinematik kamera: Yönetmen modu AÇIK (Tab: sonraki çekim, tekerlek: yakınlık)"},
    /* MsgCinePovFmt */
    {"First-Person POV: %s (Mouse: Glance, Tab: Switch Actor)",
     "Vue POV : %s (Souris : Regarder, Tab : Changer d'acteur)",
     "Ego-Perspektive: %s (Maus: Umschauen, Tab: Wechsel)",
     "Prima Persona POV: %s (Mouse: Sguardo, Tab: Cambia attore)",
     "Primera Persona POV: %s (Ratón: Mirar, Tab: Cambiar actor)",
     "Primeira Pessoa POV: %s (Mouse: Olhar, Tab: Trocar ator)",
     "Widok POV: %s (Mysz: Rozglądanie, Tab: Zmień postać)",
     "Вид от 1-го лица (POV): %s (Мышь: взгляд, Tab: сменить актёра)",
     "1인칭 POV: %s (마우스: 시선, Tab: 배우 전환)",
     "一人称POV: %s (マウス: 見回し, Tab: キャラ切替)",
     "第一人称POV：%s (鼠标: 环视, Tab: 切换角色)",
     "第一人稱POV：%s (滑鼠: 環視, Tab: 切換角色)", "Birinci şahıs POV: %s (Fare: bakış, Tab: oyuncu değiştir)"},
    /* MsgCineOff */
    {"Cinematic / POV Camera OFF.",
     "Caméra Cinématique / POV DÉSACTIVÉE.",
     "Kino- / POV-Kamera AUS.",
     "Camera Cinematica / POV OFF.",
     "Cámara Cinemática / POV DESACTIVADA.",
     "Câmera Cinemática / POV DESATIVADA.",
     "Kamera Kinowa / POV WYŁ.",
     "Кино / POV камера ВЫКЛ.",
     "시네마틱 / POV 카메라 꺼짐.",
     "シネマティック / POVカメラ OFF。",
     "电影 / POV镜头已关闭。",
     "電影 / POV鏡頭已關閉。", "Sinematik / POV kamera KAPALI."},
    /* MsgCineNextShot */
    {"Cinematic Cut: %s",
     "Plan Ciné : %s",
     "Kino-Schnitt: %s",
     "Inquadratura: %s",
     "Plano Cine: %s",
     "Ângulo Cine: %s",
     "Ujęcie Kinowe: %s",
     "Ракурс кинокамеры: %s",
     "시네마틱 컷: %s",
     "シネマティックカット: %s",
     "电影镜头切换：%s",
     "電影鏡頭切換：%s", "Sinematik çekim: %s"},
    /* SetVsuMode */
    {"Staged Undressing (VSU)",
     "Déshabillage par Étapes (VSU)",
     "Stufenweises Ausziehen (VSU)",
     "Svestizione a Fasi (VSU)",
     "Desvestido Progresivo (VSU)",
     "Despir por Etapas (VSU)",
     "Stopniowe Rozbieranie (VSU)",
     "Пошаговое раздевание (VSU)",
     "단계별 탈의 (VSU)",
     "段階的脱衣 (VSU)",
     "分阶段脱衣 (VSU)",
     "分階段脫衣 (VSU)", "Aşamalı soyunma (VSU)"},
    /* SetUndressAnim */
    {"VSU Step Cadence",
     "Cadence des Étapes VSU",
     "VSU-Stufen-Rhythmus",
     "Ritmo Fasi VSU",
     "Ritmo de Pasos VSU",
     "Cadência das Etapas VSU",
     "Tempo Etapów VSU",
     "Плавный ритм раздевания",
     "VSU 단계 간격",
     "VSU ステップ間隔",
     "分阶段脱衣节奏",
     "分階段脫衣節奏", "VSU adım temposu"},
    /* VsuOff */
    {"Off (Classic)",
     "Désactivé (Classique)",
     "Aus (Klassisch)",
     "Off (Classico)",
     "Desactivado (Clásico)",
     "Desligado (Clássico)",
     "Wył. (Klasyczny)",
     "Выкл (Классика)",
     "끔 (클래식)",
     "オフ (従来)",
     "关闭 (经典)",
     "關閉 (經典)", "Kapalı (Klasik)"},
    /* VsuStaged */
    {"Staged (3 Layers)",
     "Par Étapes (3 Couches)",
     "Stufenweise (3 Ebenen)",
     "A Fasi (3 Strati)",
     "Progresivo (3 Capas)",
     "Por Etapas (3 Camadas)",
     "Stopniowo (3 Warstwy)",
     "По слоям (3 этапа)",
     "단계별 (3단계)",
     "段階的 (3段階)",
     "分阶段 (3层)",
     "分階段 (3層)", "Aşamalı (3 katman)"},
    /* VsuBottomOnly */
    {"Bottom Only (Quickie)",
     "Bas Seulement (Rapide)",
     "Nur Untenrum (Quickie)",
     "Solo Parte Bassa",
     "Solo Parte Inferior",
     "Apenas Parte de Baixo",
     "Tylko Dół (Szybki)",
     "Только низ (Quickie)",
     "하의만 탈의 (퀵)",
     "ボトムのみ (クイック)",
     "仅脱下装 (快速)",
     "僅脫下裝 (快速)", "Yalnız alt (hızlı)"},
    /* SetCumEffects */
    {"Climax Particle Jets (OCum)",
     "Jets de Particules (OCum)",
     "Höhepunkt-Partikel (OCum)",
     "Effetti Particelle (OCum)",
     "Efectos de Partículas (OCum)",
     "Efeitos de Partículas (OCum)",
     "Efekty Cząsteczek (OCum)",
     "Эффекты частиц оргазма (OCum)",
     "절정 파티클 효과 (OCum)",
     "絶頂パーティクル効果 (OCum)",
     "高潮粒子喷射 (OCum)",
     "高潮粒子噴射 (OCum)", "Doruk parçacık fışkırması (OCum)"},
    /* SetCumDecals */
    {"Body & Floor Stains (OCum)",
     "Traces Corps & Sol (OCum)",
     "Körper- & Bodenspuren (OCum)",
     "Segni Corpo & Suolo (OCum)",
     "Marcas Cuerpo y Suelo (OCum)",
     "Marcas Corpo e Chão (OCum)",
     "Ślady na Ciele i Podłodze",
     "Следы на теле и полу (OCum)",
     "신체 및 바닥 흔적 (OCum)",
     "体・床の跡 (OCum)",
     "身体与地面痕迹 (OCum)",
     "身體與地面痕跡 (OCum)", "Vücut ve zemin lekeleri (OCum)"},
    /* SetCumStrength */
    {"OCum Intensity",
     "Intensité OCum",
     "OCum-Stärke",
     "Intensità OCum",
     "Intensidad OCum",
     "Intensidade OCum",
     "Siła OCum",
     "Интенсивность OCum",
     "OCum 강도",
     "OCum 強度",
     "OCum 强度",
     "OCum 強度", "OCum yoğunluğu"},
    /* SetCumJetIntensity */
    {"OCum Jet Intensity",
     "Puissance du Jet OCum",
     "OCum-Strahlstärke",
     "Intensità Getto OCum",
     "Intensidad del Chorro OCum",
     "Intensidade do Jato OCum",
     "Siła Strumienia OCum",
     "Интенсивность струи (OCum)",
     "OCum 분사 강도",
     "OCum 噴射強度",
     "OCum 喷射强度",
     "OCum 噴射強度", "OCum fışkırma gücü"},
    /* SetCumSprayHeight */
    {"OCum Spray Height",
     "Hauteur du Jet OCum",
     "OCum-Strahlhöhe",
     "Altezza Getto OCum",
     "Altura del Chorro OCum",
     "Altura do Jato OCum",
     "Wysokość Strumienia OCum",
     "Высота струи (OCum)",
     "OCum 분사 높이",
     "OCum 噴射の高さ",
     "OCum 喷射高度",
     "OCum 噴射高度", "OCum püskürtme yüksekliği"},
    /* SetCumSpraySide */
    {"OCum Spray Left / Right",
     "Jet OCum Gauche / Droite",
     "OCum-Strahl Links / Rechts",
     "Getto OCum Sin. / Des.",
     "Chorro OCum Izq. / Der.",
     "Jato OCum Esq. / Dir.",
     "Strumień OCum Lewo / Prawo",
     "Струя влево / вправо (OCum)",
     "OCum 분사 좌/우",
     "OCum 噴射 左/右",
     "OCum 喷射 左/右",
     "OCum 噴射 左/右", "OCum püskürtme sol / sağ"},
    /* SetCumSprayWidth */
    {"OCum Spray Width",
     "Largeur du Jet OCum",
     "OCum-Strahlbreite",
     "Ampiezza Getto OCum",
     "Anchura del Chorro OCum",
     "Largura do Jato OCum",
     "Szerokość Strumienia OCum",
     "Ширина струи (OCum)",
     "OCum 분사 폭",
     "OCum 噴射の幅",
     "OCum 喷射宽度",
     "OCum 噴射寬度", "OCum püskürtme genişliği"},
    /* SetCumColorRed */
    {"OCum Colour: Red", "Couleur OCum : Rouge", "OCum-Farbe: Rot", "Colore OCum: Rosso", "Color OCum: Rojo", "Cor OCum: Vermelho", "Kolor OCum: Czerwony", "Цвет OCum: красный", "OCum 색상: 빨강", "OCum 色: 赤", "OCum 颜色：红", "OCum 顏色：紅", "OCum rengi: Kırmızı"},
    /* SetCumColorGreen */
    {"OCum Colour: Green", "Couleur OCum : Vert", "OCum-Farbe: Grün", "Colore OCum: Verde", "Color OCum: Verde", "Cor OCum: Verde", "Kolor OCum: Zielony", "Цвет OCum: зелёный", "OCum 색상: 초록", "OCum 色: 緑", "OCum 颜色：绿", "OCum 顏色：綠", "OCum rengi: Yeşil"},
    /* SetCumColorBlue */
    {"OCum Colour: Blue", "Couleur OCum : Bleu", "OCum-Farbe: Blau", "Colore OCum: Blu", "Color OCum: Azul", "Cor OCum: Azul", "Kolor OCum: Niebieski", "Цвет OCum: синий", "OCum 색상: 파랑", "OCum 色: 青", "OCum 颜色：蓝", "OCum 顏色：藍", "OCum rengi: Mavi"},
    /* SetCumOpacity */
    {"OCum Opacity", "Opacité OCum", "OCum-Deckkraft", "Opacità OCum", "Opacidad OCum", "Opacidade OCum", "Krycie OCum", "Непрозрачность OCum", "OCum 불투명도", "OCum 不透明度", "OCum 不透明度", "OCum 不透明度", "OCum opaklığı"},
    /* SetCumThickness */
    {"OCum Thickness", "Épaisseur OCum", "OCum-Dicke", "Spessore OCum", "Grosor OCum", "Espessura OCum", "Grubość OCum", "Толщина OCum", "OCum 두께", "OCum 厚み", "OCum 厚度", "OCum 厚度", "OCum kalınlığı"},
    /* SetCumViscosity */
    {"OCum Viscosity", "Viscosité OCum", "OCum-Zähflüssigkeit", "Viscosità OCum", "Viscosidad OCum", "Viscosidade OCum", "Lepkość OCum", "Вязкость OCum", "OCum 점도", "OCum 粘度", "OCum 粘稠度", "OCum 黏稠度", "OCum akışkanlığı"},
    /* SetCumSpurtCount */
    {"OCum Spurt Count",
     "Nombre de Jets OCum",
     "OCum-Stöße Anzahl",
     "Numero di Getti OCum",
     "Cantidad de Chorros OCum",
     "Quantidade de Jatos OCum",
     "Liczba Wystrzałów OCum",
     "Количество выстрелов (OCum)",
     "OCum 발사 횟수",
     "OCum 噴射回数",
     "OCum 喷射次数",
     "OCum 噴射次數", "OCum fışkırma sayısı"},
    /* SetCumDuration */
    {"OCum Drying Duration",
     "Durée de Séchage OCum",
     "OCum-Trocknungsdauer",
     "Durata Asciugatura OCum",
     "Duración de Secado OCum",
     "Duração de Secagem OCum",
     "Czas Wysychania OCum",
     "Время высыхания следов",
     "OCum 유지 시간",
     "OCum 持続時間",
     "OCum 干燥时间",
     "OCum 乾燥時間", "OCum kuruma süresi"},
    /* ValNever */
    {"Never",
     "Jamais",
     "Nie",
     "Mai",
     "Nunca",
     "Nunca",
     "Nigdy",
     "Никогда",
     "안 함",
     "なし",
     "永不",
     "永不", "Asla"},
    /* SetSweat */
    {"Dynamic Skin Sweat (OSweat)",
     "Sueur Dynamique (OSweat)",
     "Dynamischer Schweiß (OSweat)",
     "Sudore Dinamico (OSweat)",
     "Sudor Dinámico (OSweat)",
     "Suor Dinâmico (OSweat)",
     "Dynamiczny Pot (OSweat)",
     "Динамический пот и блеск кожи",
     "동적 피부 땀 효과 (OSweat)",
     "動的スキン発汗 (OSweat)",
     "动态皮肤汗湿 (OSweat)",
     "動態皮膚汗濕 (OSweat)", "Dinamik ten teri (OSweat)"},
    /* SetSweatStyle */
    {"Sweat Surface Style",
     "Style de Surface Sueur",
     "Schweiß-Oberflächenstil",
     "Stile Superficie Sudore",
     "Estilo de Superficie Sudor",
     "Estilo de Superfície Suor",
     "Styl Powierzchni Potu",
     "Стиль поверхности пота",
     "땀 표면 스타일",
     "発汗サーフェススタイル",
     "汗湿表面风格",
     "汗濕表面風格", "Ter yüzeyi stili"},
    /* SweatStyleClassic */
    {"Classic (Pores)",
     "Classique (Pores)",
     "Klassisch (Poren)",
     "Classico (Pori)",
     "Clásico (Poros)",
     "Clássico (Poros)",
     "Klasyczny (Pory)",
     "Классика (поры)",
     "클래식 (모공)",
     "クラシック (毛穴)",
     "经典 (毛孔微浮雕)",
     "經典 (毛孔微浮雕)", "Klasik (Gözenek)"},
    /* SweatStyleGlossy */
    {"Glossy (Latex)",
     "Brillant (Latex)",
     "Glänzend (Latex)",
     "Lucido (Lattice)",
     "Brillante (Látex)",
     "Brilhante (Látex)",
     "Połysk (Lateks)",
     "Глянец (латекс)",
     "광택 (라텍스)",
     "グロッシー (ラテックス)",
     "高光 (乳胶光泽)",
     "高光 (乳膠光澤)", "Parlak (Lateks)"},
    /* SetSweatStrength */
    {"Sweat & Wetness Strength",
     "Intensité Sueur & Humidité",
     "Schweiß- & Nässestärke",
     "Intensità Sudore",
     "Intensidad de Sudor",
     "Intensidade do Suor",
     "Siła Potu i Połysku",
     "Сила пота и влажности",
     "땀 및 윤기 강도",
     "発汗・濡れ強度",
     "汗湿光泽强度",
     "汗濕光澤強度", "Ter ve ıslaklık gücü"},
    /* SetSweatDropsStrength */
    {"Sweat Droplets & Trickles",
     "Gouttes & Filets de Sueur",
     "Schweißtropfen & Rinnsale",
     "Gocce e Rivoli di Sudore",
     "Gotas y Regueros de Sudor",
     "Gotas e Filetes de Suor",
     "Krople i Strużki Potu",
     "Капли и подтёки пота",
     "땀방울 및 흐름",
     "汗の粒と垂れ",
     "汗珠与流淌水痕",
     "汗珠與流淌水痕", "Ter damlaları ve akıntı"},
    /* SetSweatPoreScale */
    {"Pore Micro-Relief",
     "Micro-Relief des Pores",
     "Poren-Mikrorelief",
     "Micro-Rilievo Pori",
     "Micro-Relieve de Poros",
     "Micro-Relevo dos Poros",
     "Mikrorelief Porów",
     "Микрорельеф пор",
     "모공 미세 요철",
     "毛穴微細レリーフ",
     "毛孔微浮雕强度",
     "毛孔微浮雕強度", "Gözenek kabartması"},
    /* SetBlush */
    {"Dynamic Facial Blush (OBlush)",
     "Rougeur du Visage (OBlush)",
     "Dynamisches Erröten (OBlush)",
     "Rossore Facciale (OBlush)",
     "Rubor Facial Dinámico (OBlush)",
     "Rubor Facial Dinâmico (OBlush)",
     "Dynamiczny Rumieniec (OBlush)",
     "Динамический румянец (OBlush)",
     "동적 얼굴 홍조 (OBlush)",
     "動的頬の紅潮 (OBlush)",
     "动态面部红晕 (OBlush)",
     "動態面部紅暈 (OBlush)", "Dinamik yüz kızarması (OBlush)"},
    /* SetBlushStrength */
    {"Facial Blush Strength",
     "Intensité de la Rougeur",
     "Errötungsstärke",
     "Intensità Rossore",
     "Intensidad del Rubor",
     "Intensidade do Rubor",
     "Siła Rumieńca",
     "Сила румянца лица",
     "얼굴 홍조 강도",
     "頬の紅潮強度",
     "面部红晕强度",
     "面部紅暈強度", "Yüz kızarması gücü"},
    /* SetInflation */
    {"Belly Morph Inflation (OInflation)",
     "Gonflement du Ventre (OInflation)",
     "Bauch-Morphing (OInflation)",
     "Morphing Addome (OInflation)",
     "Inflación Abdominal (OInflation)",
     "Inflação Abdominal (OInflation)",
     "Morfing Brzucha (OInflation)",
     "Морфинг живота (OInflation)",
     "복부 팽창 모핑 (OInflation)",
     "腹部モーフ膨張 (OInflation)",
     "腹部膨胀变形 (OInflation)",
     "腹部膨脹變形 (OInflation)", "Karın şişmesi (OInflation)"},
    /* SetInflationStrength */
    {"Belly Inflation Strength",
     "Force de Gonflement",
     "Bauch-Morph-Stärke",
     "Intensità Inflazione",
     "Intensidad de Inflación",
     "Intensidade da Inflação",
     "Siła Morfingu Brzucha",
     "Сила морфинга живота",
     "복부 팽창 강도",
     "腹部膨張強度",
     "腹部膨胀强度",
     "腹部膨脹強度", "Karın şişmesi gücü"},
    /* SetInflationDuration */
    {"Belly Deflation Duration",
     "Durée de Dégonflement",
     "Abklingdauer Bauch-Morph",
     "Durata Rientro Addome",
     "Duración de Desinflado",
     "Duração de Desinchar",
     "Czas Powrotu Brzucha",
     "Время спада морфинга живота",
     "복부 복원 시간",
     "腹部復元時間",
     "腹部恢复时间",
     "腹部恢復時間", "Karnın inme süresi"},
    /* SetPenisLength */
    {"Penis Length",
     "Longueur du Pénis",
     "Penislänge",
     "Lunghezza Pene",
     "Longitud del Pene",
     "Comprimento do Pênis",
     "Długość Penisa",
     "Длина пениса",
     "음경 길이",
     "ペニスの長さ",
     "阴茎长度",
     "陰莖長度", "Penis Uzunluğu"},
    /* SetPenisGirth */
    {"Penis Girth",
     "Épaisseur du Pénis",
     "Penisumfang",
     "Spessore Pene",
     "Grosor del Pene",
     "Grossura do Pênis",
     "Grubość Penisa",
     "Толщина пениса",
     "음경 굵기",
     "ペニスの太さ",
     "阴茎粗细",
     "陰莖粗細", "Penis Kalınlığı"},
    /* SceneCleanActors */
    {"Clean / Wash Actors",
     "Nettoyer / Laver les Acteurs",
     "Akteure Reinigen / Waschen",
     "Pulisci / Lava Attori",
     "Limpiar / Lavar Actores",
     "Limpar / Lavar Atores",
     "Umyj / Oczyść Postacie",
     "Очистить / помыть актёров",
     "배우 씻기 / 정리",
     "キャラクターを洗浄",
     "清洁 / 清洗角色",
     "清潔 / 清洗角色", "Oyuncuları temizle / yıka"},
    /* MsgActorsCleaned */
    {"Actors cleaned (stains, sweat, blush & belly reset).",
     "Acteurs nettoyés (traces, sueur, rougeur et ventre réinitialisés).",
     "Akteure gereinigt (Spuren, Schweiß, Erröten & Bauch zurückgesetzt).",
     "Attori puliti (segni, sudore, rossore e addome ripristinati).",
     "Actores limpiados (marcas, sudor, rubor y abdomen reiniciados).",
     "Atores limpos (marcas, suor, rubor e abdômen redefinidos).",
     "Postacie oczyszczone (ślady, pot, rumieniec i brzuch zresetowane).",
     "Актёры очищены (следы, пот, румянец и живот сброшены).",
     "배우가 깨끗이 씻겨졌습니다.",
     "キャラクターを洗浄しました。",
     "角色已清洁（痕迹、汗湿、红晕与腹部已重置）。",
     "角色已清潔（痕跡、汗濕、紅暈與腹部已重置）。", "Oyuncular temizlendi (leke, ter, kızarma ve karın sıfırlandı)."},
    /* MsgWaterWashed */
    {"Water washed away body stains.",
     "L'eau a lavé les traces corporelles.",
     "Wasser hat Körperspuren abgewaschen.",
     "L'acqua ha lavato via i segni.",
     "El agua lavó las marcas corporales.",
     "A água lavou as marcas corporais.",
     "Woda zmyła ślady z ciała.",
     "Вода смыла следы с тела.",
     "물에 들어가 몸의 흔적이 씻겼습니다.",
     "水に入って体の跡が洗い流されました。",
     "进入水中已冲净身体痕迹。",
     "進入水中已沖淨身體痕跡。", "Su, vücuttaki lekeleri yıkadı."},
    /* SetVoicePackFemale */
    {"Female Voice Pack",
     "Pack Voix Féminine",
     "Weibliches Stimmpaket",
     "Pacchetto Voce Femminile",
     "Paquete de Voz Femenina",
     "Pacote de Voz Feminina",
     "Pakiet Głosu (Kobieta)",
     "Голосовой пак (жен.)",
     "여성 보이스 팩",
     "女性ボイスパック",
     "女性语音包",
     "女性語音包", "Kadın ses paketi"},
    /* SetVoicePackMale */
    {"Male Voice Pack",
     "Pack Voix Masculine",
     "Männliches Stimmpaket",
     "Pacchetto Voce Maschile",
     "Paquete de Voz Masculina",
     "Pacote de Voz Masculina",
     "Pakiet Głosu (Mężczyzna)",
     "Голосовой пак (муж.)",
     "남성 보이스 팩",
     "男性ボイスパック",
     "男性语音包",
     "男性語音包", "Erkek ses paketi"},
    /* SetFemaleVoiceVolume */
    {"Female Voice Volume",
     "Volume Voix Féminines",
     "Lautstärke Weibliche Stimmen",
     "Volume Voci Femminili",
     "Volumen Voces Femeninas",
     "Volume Vozes Femininas",
     "Głośność Głosów Kobiecych",
     "Громкость женских голосов",
     "여성 보이스 볼륨",
     "女性ボイス音量",
     "女性语音音量",
     "女性語音音量", "Kadın ses düzeyi"},
    /* SetMaleVoiceVolume */
    {"Male Voice Volume",
     "Volume Voix Masculines",
     "Lautstärke Männliche Stimmen",
     "Volume Voci Maschili",
     "Volumen Voces Masculinas",
     "Volume Vozes Masculinas",
     "Głośność Głosów Męskich",
     "Громкость мужских голосов",
     "남성 보이스 볼륨",
     "男性ボイス音量",
     "男性语音音量",
     "男性語音音量", "Erkek ses düzeyi"},
    /* ActorsRowVoiceVol */
    {"Voice Volume",
     "Volume de la voix",
     "Stimmlautstärke",
     "Volume voce",
     "Volumen de voz",
     "Volume da voz",
     "Głośność głosu",
     "Громкость голоса",
     "보이스 볼륨",
     "ボイス音量",
     "语音音量",
     "語音音量", "Ses düzeyi"},
    /* ActorsRowErection */
    {"Erection",
     "Érection",
     "Erektion",
     "Erezione",
     "Erección",
     "Ereção",
     "Erekcja",
     "Эрекция",
     "발기 상태",
     "勃起状態",
     "勃起状态",
     "勃起狀態", "Ereksiyon"},
    /* SetAudioLipSync */
    {"Audio Mouth Lip-Sync",
     "Synchro Labiale Audio",
     "Audio-Lippensynchronisation",
     "Lip-Sync Audio Bocca",
     "Sincronización Labial Audio",
     "Sincronia Labial de Áudio",
     "Synchronizacja Ust z Audio",
     "Липсинк рта по аудио",
     "오디오 입술 싱크",
     "音声リップシンク",
     "音频嘴部口型同步",
     "音訊嘴部口型同步", "Sesle dudak senkronu"},
    /* SetLipSyncStrength */
    {"Lip-Sync Strength",
     "Intensité Synchro Labiale",
     "Lippensync-Stärke",
     "Intensità Lip-Sync",
     "Intensidad de Lip-Sync",
     "Intensidade da Sincronia Labial",
     "Siła Synchronizacji Ust",
     "Сила липсинка рта",
     "립싱크 강도",
     "リップシンク強度",
     "口型同步强度",
     "口型同步強度", "Dudak senkronu gücü"},
    /* SlotHeadgear */
    {"Headgear / Glasses",
     "Chapeau / Lunettes",
     "Kopfbedeckung / Brille",
     "Copricapo / Occhiali",
     "Sombrero / Gafas",
     "Chapéu / Óculos",
     "Nakrycie głowy / Okulary",
     "Голова / Очки",
     "모자 / 안경",
     "帽子 / メガネ",
     "头饰 / 眼镜",
     "頭飾 / 眼鏡", "Başlık / Gözlük"},
    /* SlotOuterUpper */
    {"Outerwear (Jacket/Vest)",
     "Vêtement ext. (Veste)",
     "Oberbekleidung (Jacke)",
     "Capospalla (Giacca)",
     "Abrigo / Chaqueta",
     "Casaco / Jaqueta",
     "Odzież wierzchnia",
     "Верхняя одежда",
     "겉옷 (재킷/조끼)",
     "アウター (ジャケット)",
     "外套 / 马甲",
     "外套 / 背心", "Dış giyim (ceket/yelek)"},
    /* SlotHands */
    {"Gloves / Hands",
     "Gants / Mains",
     "Handschuhe",
     "Guanti / Mani",
     "Guantes / Manos",
     "Luvas / Mãos",
     "Rękawiczki",
     "Перчатки",
     "장갑",
     "手袋",
     "手套",
     "手套", "Eldiven / Eller"},
    /* SlotBodyGear */
    {"Belts / Holsters",
     "Ceintures / Étuis",
     "Gürtel / Holster",
     "Cinture / Fondine",
     "Cinturones / Fundas",
     "Cintos / Coldres",
     "Paski / Kabury",
     "Ремни / Снаряжение",
     "벨트 / 홀스터",
     "ベルト / ホルスター",
     "腰带 / 装备",
     "腰帶 / 裝備", "Kemer / Kılıf"},
    /* SlotMidUpper */
    {"Shirt / Top",
     "Chemise / Haut",
     "Hemd / Oberteil",
     "Maglia / Top",
     "Camisa / Top",
     "Camisa / Blusa",
     "Koszula / Top",
     "Футболка / Рубашка",
     "셔츠 / 상의",
     "シャツ / トップス",
     "上衣 / 衬衫",
     "上衣 / 襯衫", "Gömlek / Üst"},
    /* SlotMidLower */
    {"Pants / Shorts",
     "Pantalon / Short",
     "Hose / Shorts",
     "Pantaloni / Shorts",
     "Pantalones / Shorts",
     "Calças / Shorts",
     "Spodnie / Szorty",
     "Штаны / Шорты",
     "바지 / 반바지",
     "ズボン / ショートパンツ",
     "裤子 / 短裤",
     "褲子 / 短褲", "Pantolon / Şort"},
    /* SlotShoes */
    {"Shoes / Boots",
     "Chaussures / Bottes",
     "Schuhe / Stiefel",
     "Scarpe / Stivali",
     "Zapatos / Botas",
     "Sapatos / Botas",
     "Buty / Kozaki",
     "Обувь",
     "신발 / 부츠",
     "靴 / ブーツ",
     "鞋子 / 靴子",
     "鞋子 / 靴子", "Ayakkabı / Bot"},
    /* SlotSocks */
    {"Socks",
     "Chaussettes",
     "Socken",
     "Calzini",
     "Calcetines",
     "Meias",
     "Skarpetki",
     "Носки",
     "양말",
     "靴下",
     "袜子",
     "襪子", "Çorap"},
    /* SlotUnderUpper */
    {"Bra / Upper Underwear",
     "Soutien-gorge",
     "BH / Ober-Unterwäsche",
     "Reggiseno",
     "Sujetador",
     "Sutiã",
     "Biustonosz",
     "Бельё (верх)",
     "속옷 (상의)",
     "下着 (上)",
     "内衣 (上)",
     "內衣 (上)", "Sütyen / Üst iç çamaşırı"},
    /* SlotUnderLower */
    {"Panties / Lower Underwear",
     "Culotte / Sous-vêtement",
     "Slip / Unterhose",
     "Mutandine / Slip",
     "Ropa interior (abajo)",
     "Cueca / Calcinha",
     "Bielizna (dół)",
     "Бельё (низ)",
     "속옷 (하의)",
     "下着 (下)",
     "内衣 (下)",
     "內衣 (下)", "Külot / Alt iç çamaşırı"},

    /* SetShowNpcFocusPrompt */
    {"Show OStim NPC Prompt",
     "Afficher invite PNJ OStim",
     "OStim-NPC-Hinweis anzeigen",
     "Mostra avviso PNG OStim",
     "Mostrar aviso PNJ OStim",
     "Mostrar aviso NPC OStim",
     "Pokaż podpowiedź NPC OStim",
     "Подсказка OStim на NPC",
     "OStim NPC 프롬프트 표시",
     "OStim NPCプロンプト表示",
     "显示 OStim NPC 提示",
     "顯示 OStim NPC 提示", "NPC'de OStim ipucunu göster"},

    /* SetShowInstantInvitePrompt */
    {"Show Instant Invite Prompt",
     "Afficher invite d'invitation",
     "Sofort-Einladung anzeigen",
     "Mostra avviso Invito rapido",
     "Mostrar aviso Invitación rápida",
     "Mostrar aviso Convite rápido",
     "Pokaż podpowiedź Zaproszenia",
     "Показывать приглашение",
     "즉시 초대 프롬프트 표시",
     "即座に招待プロンプト表示",
     "显示即时邀请提示",
     "顯示即時邀請提示", "Hızlı davet ipucunu göster"},

    /* SetInstantInvitePromptAction */
    {"Instant Invite Button",
     "Bouton Invitation rapide",
     "Taste Sofort-Einladung",
     "Tasto Invito rapido",
     "Botón Invitación rápida",
     "Botão Convite rápido",
     "Przycisk Zaproszenia",
     "Кнопка приглашения",
     "즉시 초대 버튼",
     "即座に招待ボタン",
     "即时邀请按键",
     "即時邀請按鍵", "Hızlı davet düğmesi"},

    /* SetEnablePhoneApp */
    {"OStim Contacts Phone App",
     "App téléphone OStim Contacts",
     "OStim-Kontakte Handy-App",
     "App telefono OStim Contacts",
     "App móvil OStim Contacts",
     "App de celular OStim Contacts",
     "Aplikacja telefonu OStim Contacts",
     "Приложение OStim Contacts в телефоне",
     "OStim 연락처 휴대폰 앱",
     "OStim連絡先スマホアプリ",
     "手机应用 OStim Contacts",
     "手機應用 OStim Contacts", "OStim Contacts Telefon Uygulaması"},

    /* KbInstantInvite */
    {"Instant Invite NPC",
     "Invitation rapide PNJ",
     "Sofort-Einladung NPC",
     "Invito rapido PNG",
     "Invitación rápida PNJ",
     "Convite rápido NPC",
     "Szybkie zaproszenie NPC",
     "Быстрое приглашение NPC",
     "NPC 즉시 초대",
     "NPCを即座に招待",
     "即时邀请 NPC",
     "即時邀請 NPC", "NPC'yi hızlı davet et"},

    /* SetGamepadBindInstantInvite */
    {"Instant Invite Button",
     "Bouton Invitation rapide",
     "Taste Sofort-Einladung",
     "Tasto Invito rapido",
     "Botón Invitación rápida",
     "Botão Convite rápido",
     "Przycisk Szybkiego zaproszenia",
     "Кнопка быстрого приглашения",
     "즉시 초대 버튼",
     "即座に招待ボタン",
     "即时邀请按键",
     "即時邀請按鍵", "Hızlı davet düğmesi"},

    /* PromptInstantInvite */
    {"Invite",
     "Inviter",
     "Einladen",
     "Invita",
     "Invitar",
     "Convidar",
     "Zaproś",
     "Пригласить",
     "초대",
     "誘う",
     "邀请",
     "邀請", "Davet et"},

    /* MsgCompanionJoinedFmt */
    {"%s is now following you (saved to OStim Phone)",
     "%s vous suit maintenant (enregistré dans le téléphone OStim)",
     "%s folgt dir jetzt (im OStim-Handy gespeichert)",
     "%s ora ti segue (salvato nel telefono OStim)",
     "%s ahora te sigue (guardado en el teléfono OStim)",
     "%s agora está te seguindo (salvo no celular OStim)",
     "%s teraz za tobą podąża (zapisano w telefonie OStim)",
     "%s теперь идёт с вами (сохранено в телефоне OStim)",
     "%s님이 따라옵니다 (OStim 휴대폰에 저장됨)",
     "%sが同行します (OStimスマホに保存)",
     "%s 现在跟随你（已保存到 OStim 手机）",
     "%s 現在跟隨你（已儲存至 OStim 手機）", "%s artık sizi takip ediyor (OStim Telefonuna kaydedildi)"},

    /* MsgCompanionDismissedFmt */
    {"Dismissed %s",
     "%s renvoyé(e)",
     "%s entlassen",
     "%s congedato/a",
     "%s despedido/a",
     "%s dispensado(a)",
     "Odesłano: %s",
     "Спутник отпущен: %s",
     "%s님을 돌려보냈습니다",
     "%sを解散しました",
     "已解散 %s",
     "已解散 %s", "Yoldaşlıktan çıkarıldı: %s"},

    /* MsgCompanionLost */
    {"Companion is no longer nearby",
     "Le compagnon n'est plus là",
     "Begleiter ist nicht mehr da",
     "Il compagno non è più vicino",
     "El acompañante ya no está cerca",
     "O acompanhante não está mais perto",
     "Towarzysz zniknął",
     "Спутник больше не рядом",
     "동료가 사라졌습니다",
     "同行者がいなくなりました",
     "同伴已离开",
     "同伴已離開", "Yoldaş artık yakında değil"},

    /* MsgContactSummonedFmt */
    {"Called %s over",
     "%s appelé(e) à vous rejoindre",
     "%s herbeigerufen",
     "%s chiamato/a qui",
     "Llamaste a %s",
     "Chamou %s até você",
     "Wezwano: %s",
     "Вызван контакт: %s",
     "%s님을 호출했습니다",
     "%sを呼び出しました",
     "已呼叫 %s 过来",
     "已呼叫 %s 過來", "%s yanınıza çağrıldı"},

    /* MsgContactSummonErr */
    {"Could not summon contact here",
     "Impossible d'appeler le contact ici",
     "Kontakt konnte hier nicht gerufen werden",
     "Impossibile chiamare il contatto qui",
     "No se pudo llamar al contacto aquí",
     "Não foi possível chamar o contato aqui",
     "Nie można wezwać kontaktu tutaj",
     "Не удалось вызвать контакт здесь",
     "여기에 연락처를 호출할 수 없습니다",
     "ここに連絡先を呼び出せませんでした",
     "无法在此处呼叫联系人",
     "無法在此處呼叫聯絡人", "Kişi buraya çağrılamadı"},

    /* MsgContactDeletedFmt */
    {"Deleted contact: %s",
     "Contact supprimé : %s",
     "Kontakt gelöscht: %s",
     "Contatto eliminato: %s",
     "Contacto eliminado: %s",
     "Contato excluído: %s",
     "Usunięto kontakt: %s",
     "Контакт удалён: %s",
     "연락처 삭제됨: %s",
     "連絡先を削除: %s",
     "已删除联系人：%s",
     "已刪除聯絡人：%s", "Kişi silindi: %s"},

    /* PhoneAppTitle */
    {"OStim Contacts",
     "Contacts OStim",
     "OStim-Kontakte",
     "Contatti OStim",
     "Contactos OStim",
     "Contatos OStim",
     "Kontakty OStim",
     "Контакты OStim",
     "OStim 연락처",
     "OStim連絡先",
     "OStim 联系人",
     "OStim 聯絡人", "OStim Kişileri"},

    /* PhoneCallOver */
    {"Call Over / Summon",
     "Appeler ici",
     "Herbeirufen",
     "Chiama qui",
     "Llamar aquí",
     "Chamar até aqui",
     "Wezwij tutaj",
     "Позвать к себе",
     "여기로 부르기",
     "呼び出す",
     "呼叫过来",
     "呼叫過來", "Yanına çağır"},

    /* PhoneDismiss */
    {"Dismiss Companion",
     "Renvoyer le compagnon",
     "Begleiter entlassen",
     "Congeda compagno",
     "Despedir acompañante",
     "Dispensar acompanhante",
     "Odeślij towarzysza",
     "Отпустить спутника",
     "동료 돌려보내기",
     "同行者を解散",
     "解散同伴",
     "解散同伴", "Yoldaşlıktan çıkar"},

    /* PhoneDelete */
    {"Delete Contact",
     "Supprimer le contact",
     "Kontakt löschen",
     "Elimina contatto",
     "Eliminar contacto",
     "Excluir contato",
     "Usuń kontakt",
     "Удалить контакт",
     "연락처 삭제",
     "連絡先を削除",
     "删除联系人",
     "刪除聯絡人", "Kişiyi sil"},

    /* PhoneConfirmDelete */
    {"Confirm Delete? (Press again)",
     "Confirmer suppression ? (Appuyez)",
     "Löschen bestätigen? (Nochmal)",
     "Conferma eliminazione? (Premi)",
     "¿Confirmar borrado? (Pulsa)",
     "Confirmar exclusão? (Pressione)",
     "Potwierdź usunięcie (Naciśnij)",
     "Удалить точно? (Нажмите ещё раз)",
     "삭제 확인? (다시 누르기)",
     "本当に削除？(もう一度押す)",
     "确认删除？（再按一次）",
     "確認刪除？（再按一次）", "Silinsin mi? (Tekrar basın)"},

    /* PhoneEmptyContacts */
    {"No contacts",
     "Aucun contact",
     "Keine Kontakte",
     "Nessun contatto",
     "Sin contactos",
     "Sem contatos",
     "Brak kontaktów",
     "Нет контактов",
     "연락처 없음",
     "連絡先なし",
     "暂无联系人",
     "尚無聯絡人", "Kişi yok"},

    /* PhoneEmptyHint */
    {"Focus an NPC",
     "Visez un PNJ",
     "NPC anvisieren",
     "Inquadra un PNG",
     "Enfoca a un PNJ",
     "Foque um NPC",
     "Namierz NPC",
     "Наведитесь на NPC",
     "NPC를 조준하세요",
     "NPCに注目",
     "对准一名 NPC",
     "對準一名 NPC", "Bir NPC'ye odaklanın"},

    /* PhoneStatusActive */
    {"Following you",
     "Vous suit",
     "Folgt dir",
     "Ti segue",
     "Te sigue",
     "Seguindo você",
     "Podąża za tobą",
     "Идёт с вами",
     "동행 중",
     "同行中",
     "正在跟随你",
     "正在跟隨你", "Sizi takip ediyor"},

    /* PhoneStatusSaved */
    {"Saved contact",
     "Contact enregistré",
     "Gespeicherter Kontakt",
     "Contatto salvato",
     "Contacto guardado",
     "Contato salvo",
     "Zapisany kontakt",
     "Сохранённый контакт",
     "저장된 연락처",
     "保存済み連絡先",
     "已保存联系人",
     "已儲存聯絡人", "Kayıtlı kişi"},

    // ---- UI/UX Overhaul (v5.9) ----
    /* HintsCompact */
    {"Compact", "Compact", "Kompakt", "Compatto", "Compacto", "Compacto", "Kompakt", "Компакт", "간소화", "コンパクト", "精简", "精簡", "Kompakt"},
    /* HintsFull */
    {"Full", "Complet", "Voll", "Completo", "Completo", "Completo", "Pełny", "Полный", "전체", "フル", "完整", "完整", "Tam"},
    /* HudHideUi */
    {"Hide UI", "Masq. UI", "UI aus", "Nascondi UI", "Ocultar UI", "Ocultar UI", "Ukryj UI", "Скрыть UI", "UI 숨김", "UI非表示", "隐藏UI", "隱藏UI", "Arayüzü gizle"},
    /* HudPhoto */
    {"Photo", "Photo", "Foto", "Foto", "Foto", "Foto", "Foto", "Фото", "포토", "フォト", "拍照", "拍照", "Foto"},
    /* HudLight */
    {"Light", "Lumière", "Licht", "Luce", "Luz", "Luz", "Światło", "Свет", "조명", "ライト", "灯光", "燈光", "Işık"},
    /* HudRoles */
    {"Roles", "Rôles", "Rollen", "Ruoli", "Roles", "Papéis", "Role", "Роли", "역할", "役割", "角色", "角色", "Roller"},
    /* KbHideAllUi */
    {"Hide All UI", "Masquer tout UI", "Alles UI aus", "Nascondi tutto UI", "Ocultar todo UI", "Ocultar toda UI", "Ukryj cały UI", "Скрыть весь UI", "모든 UI 숨기기", "全UI非表示", "隐藏全部UI", "隱藏全部UI", "Tüm arayüzü gizle"},
    /* KbPhotoMode */
    {"PhotoMode (Freeze-Frame)", "Mode Photo (Arrêt)", "Fotomodus (Standbild)", "Modalità Foto (Fermo)", "Modo Foto (Pausa)", "Modo Foto (Congelar)", "Tryb Foto (Stop-klatka)", "Фоторежим (Стоп-кадр)", "포토 모드 (정지 화면)", "フォトモード (静止)", "拍照模式 (定格)", "拍照模式 (定格)", "Fotoğraf Modu (Dondur)"},
    /* KbAutoLight */
    {"AutoLight / Studio", "AutoLight / Studio", "AutoLight / Studio", "AutoLight / Studio", "AutoLight / Estudio", "AutoLight / Estúdio", "AutoLight / Studio", "Авто-свет / Студия", "자동 조명 / 스튜디오", "オートライト / スタジオ", "自动补光 / 影棚", "自動補光 / 影棚", "Oto Işık / Stüdyo"},
    /* KbSeqNext */
    {"Sequence Next Step", "Étape suiv. séquence", "Sequenz nächster Schritt", "Passo succ. sequenza", "Siguiente paso secuencia", "Próximo passo sequência", "Następny krok sekwencji", "След. шаг последовательности", "시퀀스 다음 단계", "シーケンス次へ", "序列下一步", "序列下一步", "Sıra Sonraki Adım"},
    /* HudCompactPhotoFmt */
    {"FREEZE:  [,/.] ±0.05s  [N/M] Roll  [%s] Hide UI  [%s] Resume",
     "ARRÊT :  [,/.] ±0.05s  [N/M] Incl.  [%s] Masq. UI  [%s] Reprendre",
     "STOPP:  [,/.] ±0.05s  [N/M] Neig.  [%s] UI aus  [%s] Weiter",
     "FERMO:  [,/.] ±0.05s  [N/M] Roll  [%s] Nasc. UI  [%s] Riprendi",
     "PAUSA:  [,/.] ±0.05s  [N/M] Giro  [%s] Ocultar  [%s] Seguir",
     "PAUSA:  [,/.] ±0.05s  [N/M] Giro  [%s] Ocultar  [%s] Retomar",
     "PAUZA:  [,/.] ±0.05s  [N/M] Kąt  [%s] Ukryj UI  [%s] Wznów",
     "СТОП-КАДР:  [,/.] ±0.05с  [N/M] Крен  [%s] Скрыть UI  [%s] Продолжить",
     "정지:  [,/.] ±0.05초  [N/M] 기울기  [%s] UI 숨김  [%s] 재개",
     "静止:  [,/.] ±0.05秒  [N/M] 傾き  [%s] UI非表示  [%s] 再開",
     "定格:  [,/.] ±0.05秒  [N/M] 倾角  [%s] 隐藏UI  [%s] 继续",
     "定格:  [,/.] ±0.05秒  [N/M] 傾角  [%s] 隱藏UI  [%s] 繼續", "DONDUR:  [,/.] ±0.05sn  [N/M] Eğim  [%s] UI Gizle  [%s] Devam"},
    /* HudCompactFreeCamPad */
    {"FreeCam:  [LS] Move  [RS] Look  [LT/RT] Z  [Y] Orbit  [B/RB] Exit",
     "FreeCam :  [LS] Dépl.  [RS] Vue  [LT/RT] Z  [Y] Orbite  [B/RB] Quitter",
     "FreeCam:  [LS] Bew.  [RS] Blick  [LT/RT] Z  [Y] Orbit  [B/RB] Ende",
     "FreeCam:  [LS] Muovi  [RS] Vista  [LT/RT] Z  [Y] Orbita  [B/RB] Esci",
     "FreeCam:  [LS] Mover  [RS] Ver  [LT/RT] Z  [Y] Órbita  [B/RB] Salir",
     "FreeCam:  [LS] Mover  [RS] Olhar  [LT/RT] Z  [Y] Órbita  [B/RB] Sair",
     "FreeCam:  [LS] Ruch  [RS] Widok  [LT/RT] Z  [Y] Orbit  [B/RB] Wyjdź",
     "FreeCam:  [LS] Полёт  [RS] Обзор  [LT/RT] Z  [Y] Орбита  [B/RB] Выход",
     "FreeCam:  [LS] 이동  [RS] 시점  [LT/RT] Z  [Y] 궤도  [B/RB] 종료",
     "FreeCam:  [LS] 移動  [RS] 視点  [LT/RT] Z  [Y] 軌道  [B/RB] 終了",
     "自由镜头:  [LS] 移动  [RS] 视角  [LT/RT] 高度  [Y] 环绕  [B/RB] 退出",
     "自由鏡頭:  [LS] 移動  [RS] 視角  [LT/RT] 高度  [Y] 環繞  [B/RB] 退出", "FreeCam:  [LS] Hareket  [RS] Bakış  [LT/RT] Z  [Y] Yörünge  [B/RB] Çıkış"},
    /* HudCompactFreeCamFmt */
    {"FreeCam:  [WASD/QE] Move  [Tab] Orbit  [Wheel] Zoom  [%s] Photo  [%s] Exit",
     "FreeCam :  [WASD/QE] Dépl.  [Tab] Orbite  [Mol.] Zoom  [%s] Photo  [%s] Quitter",
     "FreeCam:  [WASD/QE] Bew.  [Tab] Orbit  [Rad] Zoom  [%s] Foto  [%s] Ende",
     "FreeCam:  [WASD/QE] Muovi  [Tab] Orbita  [Rot.] Zoom  [%s] Foto  [%s] Esci",
     "FreeCam:  [WASD/QE] Mover  [Tab] Órbita  [Rueda] Zoom  [%s] Foto  [%s] Salir",
     "FreeCam:  [WASD/QE] Mover  [Tab] Órbita  [Roda] Zoom  [%s] Foto  [%s] Sair",
     "FreeCam:  [WASD/QE] Ruch  [Tab] Orbit  [Kółko] Zoom  [%s] Foto  [%s] Wyjdź",
     "FreeCam:  [WASD/QE] Полёт  [Tab] Орбита  [Колёсико] Зум  [%s] Фото  [%s] Выход",
     "FreeCam:  [WASD/QE] 이동  [Tab] 궤도  [휠] 줌  [%s] 포토  [%s] 종료",
     "FreeCam:  [WASD/QE] 移動  [Tab] 軌道  [ホイール] ズーム  [%s] フォト  [%s] 終了",
     "自由镜头:  [WASD/QE] 移动  [Tab] 环绕  [滚轮] 缩放  [%s] 拍照  [%s] 退出",
     "自由鏡頭:  [WASD/QE] 移動  [Tab] 環繞  [滾輪] 縮放  [%s] 拍照  [%s] 退出", "FreeCam:  [WASD/QE] Hareket  [Tab] Yörünge  [Teker] Yakınlaş  [%s] Foto  [%s] Çıkış"},
    /* HudCompactCineFmt */
    {"DIRECTOR:  [Tab] Next Shot  [Wheel] Zoom  [%s] Cam  [%s] Photo  [%s] Menu",
     "CINÉ :  [Tab] Plan suiv.  [Mol.] Zoom  [%s] Cam  [%s] Photo  [%s] Menu",
     "KINO:  [Tab] Nächst. Bild  [Rad] Zoom  [%s] Kam  [%s] Foto  [%s] Menü",
     "REGIA:  [Tab] Pross. piano  [Rot.] Zoom  [%s] Cam  [%s] Foto  [%s] Menu",
     "CINE:  [Tab] Sig. plano  [Rueda] Zoom  [%s] Cám  [%s] Foto  [%s] Menú",
     "CINE:  [Tab] Próx. âng.  [Roda] Zoom  [%s] Câm  [%s] Foto  [%s] Menu",
     "KINO:  [Tab] Nast. kadr  [Kółko] Zoom  [%s] Kam  [%s] Foto  [%s] Menu",
     "КИНО:  [Tab] Ракурс  [Колёсико] Зум  [%s] Камера  [%s] Фото  [%s] Меню",
     "감독:  [Tab] 다음 앵글  [휠] 줌  [%s] 카메라  [%s] 포토  [%s] 메뉴",
     "シネマ:  [Tab] 次アングル  [ホイール] ズーム  [%s] カメラ  [%s] フォト  [%s] メニュー",
     "电影镜头:  [Tab] 切换机位  [滚轮] 缩放  [%s] 镜头  [%s] 拍照  [%s] 菜单",
     "電影鏡頭:  [Tab] 切換機位  [滾輪] 縮放  [%s] 鏡頭  [%s] 拍照  [%s] 選單", "YÖNETMEN:  [Tab] Sonraki Çekim  [Teker] Yakınlaş  [%s] Kam  [%s] Foto  [%s] Menü"},
    /* HudCompactPovFmt */
    {"POV %d:  [Mouse] Look  [Wheel] Zoom  [%s] Cam  [%s] Photo  [%s] Menu",
     "POV %d :  [Souris] Vue  [Mol.] Zoom  [%s] Cam  [%s] Photo  [%s] Menu",
     "POV %d:  [Maus] Blick  [Rad] Zoom  [%s] Kam  [%s] Foto  [%s] Menü",
     "POV %d:  [Mouse] Vista  [Rot.] Zoom  [%s] Cam  [%s] Foto  [%s] Menu",
     "POV %d:  [Ratón] Ver  [Rueda] Zoom  [%s] Cám  [%s] Foto  [%s] Menú",
     "POV %d:  [Mouse] Olhar  [Roda] Zoom  [%s] Câm  [%s] Foto  [%s] Menu",
     "POV %d:  [Mysz] Widok  [Kółko] Zoom  [%s] Kam  [%s] Foto  [%s] Menu",
     "POV %d:  [Мышь] Осмотр  [Колёсико] Зум  [%s] Камера  [%s] Фото  [%s] Меню",
     "POV %d:  [마우스] 시점  [휠] 줌  [%s] 카메라  [%s] 포토  [%s] 메뉴",
     "POV %d:  [マウス] 視点  [ホイール] ズーム  [%s] カメラ  [%s] フォト  [%s] メニュー",
     "POV %d:  [鼠标] 环顾  [滚轮] 缩放  [%s] 镜头  [%s] 拍照  [%s] 菜单",
     "POV %d:  [滑鼠] 環顧  [滾輪] 縮放  [%s] 鏡頭  [%s] 拍照  [%s] 選單", "POV %d:  [Fare] Bakış  [Teker] Yakınlaş  [%s] Kam  [%s] Foto  [%s] Menü"},
    /* HudCompactNormalPadFmt */
    {"[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] 自由镜头  [LB] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] 自由鏡頭  [LB] %s  [LB+B] %s", "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [LB+B] %s"},
    /* HudCompactNormalFmt */
    {"[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] 自由镜头  [%s] %s  [%s] %s",
     "[%s] %s  [%s/%s] %s  [%s] %s  [%s] 自由鏡頭  [%s] %s  [%s] %s", "[%s] %s  [%s/%s] %s  [%s] %s  [%s] FreeCam  [%s] %s  [%s] %s"},
    /* HudCompactEdgingFmt */
    {"  |  [%s] Climax (96%%)",
     "  |  [%s] Orgasme (96%%)",
     "  |  [%s] Orgasmus (96%%)",
     "  |  [%s] Climax (96%%)",
     "  |  [%s] Clímax (96%%)",
     "  |  [%s] Clímax (96%%)",
     "  |  [%s] Orgazm (96%%)",
     "  |  [%s] Финал (96%%)",
     "  |  [%s] 절정 (96%%)",
     "  |  [%s] 絶頂 (96%%)",
     "  |  [%s] 手动高潮 (96%%)",
     "  |  [%s] 手動高潮 (96%%)", "  |  [%s] Doruk (96%%)"},
    /* HudFullPhotoFmt */
    {"PHOTOMODE (FROZEN):  [,/.] Step ±0.05s  [N/M] Roll (0 Reset)  [Shift+%s] Studio  [%s] Resume",
     "MODE PHOTO (ARRÊT) :  [,/.] Pas ±0.05s  [N/M] Incl. (0 RàZ)  [Shift+%s] Studio  [%s] Reprendre",
     "FOTOMODUS (STOPP):  [,/.] Schritt ±0.05s  [N/M] Neig. (0 Reset)  [Shift+%s] Studio  [%s] Weiter",
     "FOTO (FERMO):  [,/.] Passo ±0.05s  [N/M] Roll (0 Reset)  [Shift+%s] Studio  [%s] Riprendi",
     "FOTO (PAUSA):  [,/.] Paso ±0.05s  [N/M] Giro (0 Reset)  [Shift+%s] Estudio  [%s] Seguir",
     "FOTO (PAUSA):  [,/.] Passo ±0.05s  [N/M] Giro (0 Reset)  [Shift+%s] Estúdio  [%s] Retomar",
     "FOTO (STOP):  [,/.] Krok ±0.05s  [N/M] Kąt (0 Reset)  [Shift+%s] Studio  [%s] Wznów",
     "ФОТОРЕЖИМ (СТОП-КАДР):  [,/.] Кадр ±0.05с  [N/M] Крен (0 Сброс)  [Shift+%s] Студия  [%s] Продолжить",
     "포토 모드 (정지):  [,/.] ±0.05초  [N/M] 기울기 (0 초기화)  [Shift+%s] 스튜디오  [%s] 재개",
     "フォト (静止):  [,/.] ±0.05秒  [N/M] 傾き (0 リセット)  [Shift+%s] スタジオ  [%s] 再開",
     "拍照模式 (定格):  [,/.] 步进 ±0.05秒  [N/M] 倾角 (0 重置)  [Shift+%s] 影棚  [%s] 继续",
     "拍照模式 (定格):  [,/.] 步進 ±0.05秒  [N/M] 傾角 (0 重設)  [Shift+%s] 影棚  [%s] 繼續", "FOTOĞRAF MODU (DONDURULDU):  [,/.] Adım ±0.05sn  [N/M] Eğim (0 Sıfırla)  [Shift+%s] Stüdyo  [%s] Devam"},
    /* HudFullFreeCamPad */
    {"FreeCam [Pad]:  [LS] Move  [RS] Look/Orbit  [LT/RT] Down/Up  [LB+LT/RT] FOV  [Y] Orbit  [B/RB] Exit",
     "FreeCam [Pad] :  [LS] Dépl.  [RS] Vue/Orbite  [LT/RT] Bas/Haut  [LB+LT/RT] FOV  [Y] Orbite  [B/RB] Quitter",
     "FreeCam [Pad]:  [LS] Bew.  [RS] Blick/Orbit  [LT/RT] Ab/Auf  [LB+LT/RT] FOV  [Y] Orbit  [B/RB] Ende",
     "FreeCam [Pad]:  [LS] Muovi  [RS] Vista/Orbita  [LT/RT] Giù/Su  [LB+LT/RT] FOV  [Y] Orbita  [B/RB] Esci",
     "FreeCam [Pad]:  [LS] Mover  [RS] Ver/Órbita  [LT/RT] Abajo/Arr.  [LB+LT/RT] FOV  [Y] Órbita  [B/RB] Salir",
     "FreeCam [Pad]:  [LS] Mover  [RS] Olhar/Órbita  [LT/RT] Baixo/Cima  [LB+LT/RT] FOV  [Y] Órbita  [B/RB] Sair",
     "FreeCam [Pad]:  [LS] Ruch  [RS] Widok/Orbit  [LT/RT] Dół/Góra  [LB+LT/RT] FOV  [Y] Orbit  [B/RB] Wyjdź",
     "FreeCam [Pad]:  [LS] Полёт  [RS] Обзор  [LT/RT] Низ/Верх  [LB+LT/RT] FOV  [Y] Орбита  [B/RB] Выход",
     "FreeCam [패드]:  [LS] 이동  [RS] 시점/궤도  [LT/RT] 하/상  [LB+LT/RT] FOV  [Y] 궤도  [B/RB] 종료",
     "FreeCam [Pad]:  [LS] 移動  [RS] 視点/軌道  [LT/RT] 下/上  [LB+LT/RT] FOV  [Y] 軌道  [B/RB] 終了",
     "自由镜头 [手柄]:  [LS] 移动  [RS] 视角/环绕  [LT/RT] 降/升  [LB+LT/RT] FOV  [Y] 环绕  [B/RB] 退出",
     "自由鏡頭 [手把]:  [LS] 移動  [RS] 視角/環繞  [LT/RT] 降/升  [LB+LT/RT] FOV  [Y] 環繞  [B/RB] 退出", "FreeCam [Pad]:  [LS] Hareket  [RS] Bakış/Yörünge  [LT/RT] Aşağı/Yukarı  [LB+LT/RT] FOV  [Y] Yörünge  [B/RB] Çıkış"},
    /* HudFullFreeCamFmt */
    {"FreeCam:  [WASD] Move  [Q/E] Up/Down  [N/M] Roll (0 Reset)  [Tab] Orbit  [Wheel/[ ]] Zoom  [%s] Photo  [%s] Exit",
     "FreeCam :  [WASD] Dépl.  [Q/E] Haut/Bas  [N/M] Incl. (0 RàZ)  [Tab] Orbite  [Mol./[ ]] Zoom  [%s] Photo  [%s] Quitter",
     "FreeCam:  [WASD] Bew.  [Q/E] Auf/Ab  [N/M] Neig. (0 Reset)  [Tab] Orbit  [Rad/[ ]] Zoom  [%s] Foto  [%s] Ende",
     "FreeCam:  [WASD] Muovi  [Q/E] Su/Giù  [N/M] Roll (0 Reset)  [Tab] Orbita  [Rot./[ ]] Zoom  [%s] Foto  [%s] Esci",
     "FreeCam:  [WASD] Mover  [Q/E] Arr./Ab.  [N/M] Giro (0 Reset)  [Tab] Órbita  [Rueda/[ ]] Zoom  [%s] Foto  [%s] Salir",
     "FreeCam:  [WASD] Mover  [Q/E] Cima/Bx  [N/M] Giro (0 Reset)  [Tab] Órbita  [Roda/[ ]] Zoom  [%s] Foto  [%s] Sair",
     "FreeCam:  [WASD] Ruch  [Q/E] Góra/Dół  [N/M] Kąt (0 Reset)  [Tab] Orbit  [Kółko/[ ]] Zoom  [%s] Foto  [%s] Wyjdź",
     "FreeCam:  [WASD] Полёт  [Q/E] Верх/Низ  [N/M] Крен (0 Сброс)  [Tab] Орбита  [Колёсико/[ ]] Зум  [%s] Фото  [%s] Выход",
     "FreeCam:  [WASD] 이동  [Q/E] 상/하  [N/M] 기울기 (0 초기화)  [Tab] 궤도  [휠/[ ]] 줌  [%s] 포토  [%s] 종료",
     "FreeCam:  [WASD] 移動  [Q/E] 上/下  [N/M] 傾き (0 リセット)  [Tab] 軌道  [ホイール/[ ]] ズーム  [%s] フォト  [%s] 終了",
     "自由镜头:  [WASD] 移动  [Q/E] 升/降  [N/M] 倾角 (0 重置)  [Tab] 环绕  [滚轮/[ ]] 缩放  [%s] 拍照  [%s] 退出",
     "自由鏡頭:  [WASD] 移動  [Q/E] 升/降  [N/M] 傾角 (0 重設)  [Tab] 環繞  [滾輪/[ ]] 縮放  [%s] 拍照  [%s] 退出", "FreeCam:  [WASD] Hareket  [Q/E] Yukarı/Aşağı  [N/M] Eğim (0 Sıfırla)  [Tab] Yörünge  [Teker/[ ]] Yakınlaş  [%s] Foto  [%s] Çıkış"},
    /* HudFullCineFmt */
    {"DIRECTOR:  [Tab] Next Shot  [Wheel/[ ]] Zoom  [%s] Photo  [%s] Light  [Shift+%s] Prev Cam",
     "CINÉ :  [Tab] Plan suiv.  [Mol./[ ]] Zoom  [%s] Photo  [%s] Lumière  [Shift+%s] Cam préc.",
     "KINO:  [Tab] Nächst. Bild  [Rad/[ ]] Zoom  [%s] Foto  [%s] Licht  [Shift+%s] Vorh. Kam",
     "REGIA:  [Tab] Pross. piano  [Rot./[ ]] Zoom  [%s] Foto  [%s] Luce  [Shift+%s] Cam prec.",
     "CINE:  [Tab] Sig. plano  [Rueda/[ ]] Zoom  [%s] Foto  [%s] Luz  [Shift+%s] Cám ant.",
     "CINE:  [Tab] Próx. âng.  [Roda/[ ]] Zoom  [%s] Foto  [%s] Luz  [Shift+%s] Câm ant.",
     "KINO:  [Tab] Nast. kadr  [Kółko/[ ]] Zoom  [%s] Foto  [%s] Światło  [Shift+%s] Poprz. kam",
     "КИНО:  [Tab] Сменить ракурс  [Колёсико/[ ]] Зум  [%s] Фото  [%s] Свет  [Shift+%s] Пред. камера",
     "감독:  [Tab] 다음 앵글  [휠/[ ]] 줌  [%s] 포토  [%s] 조명  [Shift+%s] 이전 카메라",
     "シネマ:  [Tab] 次アングル  [ホイール/[ ]] ズーム  [%s] フォト  [%s] ライト  [Shift+%s] 前カメラ",
     "电影镜头:  [Tab] 下个机位  [滚轮/[ ]] 缩放  [%s] 拍照  [%s] 灯光  [Shift+%s] 上个镜头",
     "電影鏡頭:  [Tab] 下個機位  [滾輪/[ ]] 縮放  [%s] 拍照  [%s] 燈光  [Shift+%s] 上個鏡頭", "YÖNETMEN:  [Tab] Sonraki Çekim  [Teker/[ ]] Yakınlaş  [%s] Foto  [%s] Işık  [Shift+%s] Önceki Kam"},
    /* HudFullPovFmt */
    {"POV %d:  [Mouse] Look  [Wheel/[ ]] Zoom (FOV)  [%s] Photo  [Shift+%s] Prev Cam",
     "POV %d :  [Souris] Vue  [Mol./[ ]] Zoom (FOV)  [%s] Photo  [Shift+%s] Cam préc.",
     "POV %d:  [Maus] Blick  [Rad/[ ]] Zoom (FOV)  [%s] Foto  [Shift+%s] Vorh. Kam",
     "POV %d:  [Mouse] Vista  [Rot./[ ]] Zoom (FOV)  [%s] Foto  [Shift+%s] Cam prec.",
     "POV %d:  [Ratón] Ver  [Rueda/[ ]] Zoom (FOV)  [%s] Foto  [Shift+%s] Cám ant.",
     "POV %d:  [Mouse] Olhar  [Roda/[ ]] Zoom (FOV)  [%s] Foto  [Shift+%s] Câm ant.",
     "POV %d:  [Mysz] Widok  [Kółko/[ ]] Zoom (FOV)  [%s] Foto  [Shift+%s] Poprz. kam",
     "POV %d:  [Мышь] Осмотр  [Колёсико/[ ]] Зум (FOV)  [%s] Фото  [Shift+%s] Пред. камера",
     "POV %d:  [마우스] 시점  [휠/[ ]] 줌 (FOV)  [%s] 포토  [Shift+%s] 이전 카메라",
     "POV %d:  [マウス] 視点  [ホイール/[ ]] ズーム (FOV)  [%s] フォト  [Shift+%s] 前カメラ",
     "POV %d:  [鼠标] 环顾  [滚轮/[ ]] 缩放 (FOV)  [%s] 拍照  [Shift+%s] 上个镜头",
     "POV %d:  [滑鼠] 環顧  [滾輪/[ ]] 縮放 (FOV)  [%s] 拍照  [Shift+%s] 上個鏡頭", "POV %d:  [Fare] Bakış  [Teker/[ ]] Yakınlaş (FOV)  [%s] Foto  [Shift+%s] Önceki Kam"},
    /* HudFullCamFmt */
    {"Studio:  [%s] PhotoMode  [%s] Light  [Shift+%s] Studio Panel",
     "Studio :  [%s] Mode Photo  [%s] Lumière  [Shift+%s] Panneau Studio",
     "Studio:  [%s] Fotomodus  [%s] Licht  [Shift+%s] Studio-Menü",
     "Studio:  [%s] Modalità Foto  [%s] Luce  [Shift+%s] Pannello Studio",
     "Estudio:  [%s] Modo Foto  [%s] Luz  [Shift+%s] Panel Estudio",
     "Estúdio:  [%s] Modo Foto  [%s] Luz  [Shift+%s] Painel Estúdio",
     "Studio:  [%s] Tryb Foto  [%s] Światło  [Shift+%s] Panel Studia",
     "Студия:  [%s] Фоторежим  [%s] Свет  [Shift+%s] Студия",
     "스튜디오:  [%s] 포토 모드  [%s] 조명  [Shift+%s] 스튜디오",
     "スタジオ:  [%s] フォトモード  [%s] ライト  [Shift+%s] スタジオ",
     "影棚:  [%s] 拍照模式  [%s] 灯光  [Shift+%s] 影棚面板",
     "影棚:  [%s] 拍照模式  [%s] 燈光  [Shift+%s] 影棚面板", "Stüdyo:  [%s] Fotoğraf Modu  [%s] Işık  [Shift+%s] Stüdyo Paneli"},
    /* HudFullNormalPadFmt */
    {"[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] 自由镜头  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s",
     "[%s] %s  [LT/RT] %s  [RB] 自由鏡頭  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s", "[%s] %s  [LT/RT] %s  [RB] FreeCam  [LB] %s  [Y] %s  [X] %s  [D-Up] %s  [D-Dn] %s  [LB+B] %s"},
    /* HudRecArmed */
    {"ARMED (pick pose)", "PRÊT (choisir pose)", "BEREIT (Pose wählen)", "PRONTO (scegli posa)", "LISTO (elige pose)", "PRONTO (escolher pose)", "GOTOWE (wybierz pozę)", "ОЖИДАНИЕ (выберите позу)", "대기 중 (포즈 선택)", "待機中 (ポーズ選択)", "待命 (选择姿势)", "待命 (選擇姿勢)", "HAZIR (poz seçin)"},
    /* HudSeqPrefix */
    {"Seq", "Séq.", "Seq.", "Seq.", "Sec.", "Seq.", "Sekw.", "Очередь", "시퀀스", "連番", "队列", "佇列", "Sıra"},
    /* HudClimaxTag */
    {"[climax]", "[pic]", "[Höhep.]", "[climax]", "[clímax]", "[clímax]", "[szczyt]", "[до пика]", "[절정]", "[絶頂]", "[至高潮]", "[至高潮]", "[doruk]"},

    /* QuickAlignHoldFmt */
    {"Quick Align (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Rot | D-L/R: Target",
     "Align. (LB) : %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Rot | D-G/D: Cible",
     "Ausrichten (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Dreh. | D-L/R: Ziel",
     "Allin. (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Rot | D-S/D: Bers.",
     "Alinear (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Giro | D-I/D: Obj.",
     "Alinhar (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Giro | D-E/D: Alvo",
     "Wyrówn. (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Obrót | D-L/P: Cel",
     "Выравнивание (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Поворот | D-L/R: Цель",
     "빠른 정렬 (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: 회전 | D-L/R: 대상",
     "クイック調整 (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: 回転 | D-L/R: 対象",
     "快速对齐 (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: 旋转 | D-L/R: 目标",
     "快速對齊 (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: 旋轉 | D-L/R: 目標", "Hızlı Hizalama (LB): %s | RS: X/Y | LT/RT: Z | LS-X / RB+LT/RT: Döndür | D-L/R: Hedef"},
    /* QuickAlignToggleFmt */
    {"Quick Align: %s | LS: X/Y | LT/RT: Z | RS: Rot | D-L/R: Target | A: Save | LB+R3/B: Exit",
     "Align. : %s | LS: X/Y | LT/RT: Z | RS: Rot | D-G/D: Cible | A: Sauv. | LB+R3/B: Quitter",
     "Ausrichten: %s | LS: X/Y | LT/RT: Z | RS: Dreh. | D-L/R: Ziel | A: Speich. | LB+R3/B: Ende",
     "Allin.: %s | LS: X/Y | LT/RT: Z | RS: Rot | D-S/D: Bers. | A: Salva | LB+R3/B: Esci",
     "Alinear: %s | LS: X/Y | LT/RT: Z | RS: Giro | D-I/D: Obj. | A: Guardar | LB+R3/B: Salir",
     "Alinhar: %s | LS: X/Y | LT/RT: Z | RS: Giro | D-E/D: Alvo | A: Salvar | LB+R3/B: Sair",
     "Wyrówn.: %s | LS: X/Y | LT/RT: Z | RS: Obrót | D-L/P: Cel | A: Zapisz | LB+R3/B: Wyjdź",
     "Выравнивание: %s | LS: X/Y | LT/RT: Z | RS: Поворот | D-L/R: Цель | A: Сохр | LB+R3/B: Выход",
     "빠른 정렬: %s | LS: X/Y | LT/RT: Z | RS: 회전 | D-L/R: 대상 | A: 저장 | LB+R3/B: 종료",
     "クイック調整: %s | LS: X/Y | LT/RT: Z | RS: 回転 | D-L/R: 対象 | A: 保存 | LB+R3/B: 終了",
     "快速对齐: %s | LS: X/Y | LT/RT: Z | RS: 旋转 | D-L/R: 目标 | A: 保存 | LB+R3/B: 退出",
     "快速對齊: %s | LS: X/Y | LT/RT: Z | RS: 旋轉 | D-L/R: 目標 | A: 儲存 | LB+R3/B: 退出", "Hızlı Hizalama: %s | LS: X/Y | LT/RT: Z | RS: Döndür | D-L/R: Hedef | A: Kaydet | LB+R3/B: Çıkış"},

    /* StartCastPreset */
    {"Cast Preset", "Préréglage casting", "Besetzungs-Preset", "Preset cast", "Preajuste elenco", "Predef. elenco", "Preset obsady", "Пресет состава", "캐스트 프리셋", "キャストプリセット", "阵容预设", "陣容預設", "Kadro ön ayarı"},
    /* NoPresets */
    {"No presets", "Aucun préréglage", "Keine Presets", "Nessun preset", "Sin preajustes", "Sem predef.", "Brak presetów", "Нет пресетов", "프리셋 없음", "プリセットなし", "无预设", "無預設", "Ön ayar yok"},

    /* SceneTabScene */
    {"Scene", "Scène", "Szene", "Scena", "Escena", "Cena", "Scena", "Сцена", "장면", "シーン", "场景", "場景", "Sahne"},
    /* SceneTabActors */
    {"Actors", "Acteurs", "Akteure", "Attori", "Actores", "Atores", "Aktorzy", "Актёры", "배우", "アクター", "角色", "角色", "Oyuncular"},
    /* SceneTabCamera */
    {"Camera", "Caméra", "Kamera", "Camera", "Cámara", "Câmera", "Kamera", "Камера", "카메라", "カメラ", "镜头", "鏡頭", "Kamera"},
    /* SceneTabSettings */
    {"Settings", "Options", "Optionen", "Opzioni", "Ajustes", "Opções", "Opcje", "Настройки", "설정", "設定", "设置", "設定", "Ayarlar"},
    /* SceneWardrobe */
    {"Wardrobe (Slots & Presets)", "Garde-robe (Slots/Presets)", "Garderobe (Slots/Presets)", "Guardaroba (Slot/Preset)", "Armario (Ranuras/Presets)", "Guarda-roupa (Slots/Pred.)", "Garderoba (Sloty/Presety)", "Гардероб (слоты и пресеты)", "의상실 (슬롯 및 프리셋)", "衣装 (部位・プリセット)", "衣橱 (部位与预设)", "衣櫥 (部位與預設)", "Gardırop (Yuvalar ve Ön Ayarlar)"},
    /* SceneFluids */
    {"Fluids (Manual OCum)", "Fluides (OCum manuel)", "Flüssigkeiten (OCum)", "Fluidi (OCum manuale)", "Fluidos (OCum manual)", "Fluidos (OCum manual)", "Płyny (OCum ręcznie)", "Жидкости (OCum вручную)", "체액 (OCum 수동)", "体液 (OCum 手動)", "液体 (手动 OCum)", "液體 (手動 OCum)", "Sıvılar (Elle OCum)"},
    /* ScenePhotoDof */
    {"PhotoMode & DoF", "Mode Photo & DoF", "Fotomodus & DoF", "Modalità Foto & DoF", "Modo Foto y DoF", "Modo Foto e DoF", "Tryb Foto i DoF", "Фоторежим и DoF", "포토 모드 & DoF", "フォト & DoF", "拍照模式与景深", "拍照模式與景深", "Fotoğraf Modu ve DoF"},
    /* SceneStudioLight */
    {"Studio Lighting", "Éclairage studio", "Studiobeleuchtung", "Luci studio", "Iluminación estudio", "Iluminação estúdio", "Oświetlenie studia", "Студийный свет", "스튜디오 조명", "スタジオ照明", "影棚灯光", "影棚燈光", "Stüdyo Işıklandırması"},
    /* SceneSettingsCtrl */
    {"Settings & Controls", "Paramètres & Contrôles", "Einstellungen & Steuerung", "Impostazioni & Comandi", "Ajustes y Controles", "Configurações e Controles", "Ustawienia i Sterowanie", "Настройки и управление", "설정 및 조작", "設定と操作", "设置与控制", "設定與控制", "Ayarlar ve Kontroller"},
    /* SceneFooterCompactFmt */
    {"Enter Select  Tab Full  %d/%d",
     "Entrée Choisir  Tab Complet  %d/%d",
     "Enter Wahl  Tab Voll  %d/%d",
     "Invio Scegli  Tab Completo  %d/%d",
     "Enter Elegir  Tab Completo  %d/%d",
     "Enter Escolher  Tab Completo  %d/%d",
     "Enter Wybierz  Tab Pełny  %d/%d",
     "Enter Выбор  Tab Полное  %d/%d",
     "Enter 선택  Tab 전체  %d/%d",
     "Enter 選択  Tab フル  %d/%d",
     "Enter 选择  Tab 完整  %d/%d",
     "Enter 選擇  Tab 完整  %d/%d", "Enter Seç  Tab Tam  %d/%d"},
    /* SceneFooterTabFmt */
    {"Q/E Tab  Enter Select  Tab Compact  %d/%d",
     "Q/E Onglet  Entrée Choisir  Tab Compact  %d/%d",
     "Q/E Tab  Enter Wahl  Tab Kompakt  %d/%d",
     "Q/E Scheda  Invio Scegli  Tab Compatto  %d/%d",
     "Q/E Pestaña  Enter Elegir  Tab Compacto  %d/%d",
     "Q/E Aba  Enter Escolher  Tab Compacto  %d/%d",
     "Q/E Karta  Enter Wybierz  Tab Kompakt  %d/%d",
     "Q/E Вкладка  Enter Выбор  Tab Компакт  %d/%d",
     "Q/E 탭  Enter 선택  Tab 간소화  %d/%d",
     "Q/E タブ  Enter 選択  Tab コンパクト  %d/%d",
     "Q/E 切换  Enter 选择  Tab 精简  %d/%d",
     "Q/E 切換  Enter 選擇  Tab 精簡  %d/%d", "Q/E Sekme  Enter Seç  Tab Kompakt  %d/%d"},

    /* SettingsCatWorld */
    {"Scene & World", "Scène et monde", "Szene & Welt", "Scena e mondo", "Escena y mundo", "Cena e mundo", "Scena i świat", "Сцена и мир", "장면 및 월드", "シーンとワールド", "场景与世界", "場景與世界", "Sahne ve Dünya"},
    /* SettingsCatPhysics */
    {"Physics & IK", "Physique et IK", "Physik & IK", "Fisica e IK", "Física e IK", "Física e IK", "Fizyka i IK", "Физика и IK", "물리 및 IK", "物理とIK", "物理与 IK", "物理與 IK", "Fizik ve IK"},
    /* SettingsCatClothing */
    {"Clothing & Hygiene", "Vêtements et hygiène", "Kleidung & Hygiene", "Abiti e igiene", "Ropa e higiene", "Roupas e higiene", "Ubiór i higiena", "Одежда и гигиена", "의상 및 청결", "服装と衛生", "服装与清洁", "服裝與清潔", "Giysi ve Hijyen"},
    /* SettingsCatOrgasm */
    {"Arousal & Orgasm", "Excitation et orgasme", "Erregung & Orgasmus", "Eccitazione e orgasmo", "Excitación y orgasmo", "Excitação e orgasmo", "Podniecenie i orgazm", "Возбуждение и оргазм", "흥분 및 절정", "興奮と絶頂", "兴奋与高潮", "興奮與高潮", "Tahrik ve Orgazm"},
    /* SettingsCatPhysiology */
    {"Physiology & Effects", "Physiologie et effets", "Physiologie & Effekte", "Fisiologia ed effetti", "Fisiología y efectos", "Fisiologia e efeitos", "Fizjologia i efekty", "Физиология и эффекты", "생리 및 효과", "生理とエフェクト", "生理与特效", "生理與特效", "Fizyoloji ve Efektler"},
    /* SettingsCatAutoMode */
    {"Auto-Mode", "Mode Auto", "Auto-Modus", "Modalità Auto", "Modo Auto", "Modo Auto", "Tryb Auto", "Авто-режим", "자동 모드", "オートモード", "自动模式", "自動模式", "Oto mod"},
    /* SettingsCatAudioFacial */
    {"Audio & Facial", "Audio et visage", "Audio & Mimik", "Audio e volto", "Audio y rostro", "Áudio e rosto", "Dźwięk i mimika", "Звук и мимика", "오디오 및 표정", "音声と表情", "音频与表情", "音訊與表情", "Ses ve Yüz İfadesi"},
    /* SettingsCatCameraHud */
    {"Camera, Light & HUD", "Caméra, lumière et HUD", "Kamera, Licht & HUD", "Camera, luce e HUD", "Cámara, luz y HUD", "Câmera, luz e HUD", "Kamera, światło i HUD", "Камера, свет и HUD", "카메라, 조명 및 HUD", "カメラ・照明・HUD", "镜头、灯光与 HUD", "鏡頭、燈光與 HUD", "Kamera, Işık ve HUD"},
    /* SettingsCatControls */
    {"Controls (Keys & Pad)", "Contrôles (Clavier/Pad)", "Steuerung (Tasten/Pad)", "Comandi (Tasti/Pad)", "Controles (Teclas/Mando)", "Controles (Teclas/Pad)", "Sterowanie (Klaw./Pad)", "Управление (Клав./Пад)", "조작 (키보드/패드)", "操作 (キー・パッド)", "控制 (键盘与手柄)", "控制 (鍵盤與手把)", "Kontroller (Klavye / Pad)"},
    /* SettingsSubSkinBody */
    {"Skin & Body", "Peau et corps", "Haut & Körper", "Pelle e corpo", "Piel y cuerpo", "Pele e corpo", "Skóra i ciało", "Кожа и тело", "피부 및 신체", "肌と体", "皮肤与身体", "皮膚與身體", "Ten ve Vücut"},
    /* SettingsSubOCum */
    {"OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum", "OCum"},
    /* SettingsSubOCumLook */
    {"OCum Look", "Aspect OCum", "OCum-Optik", "Aspetto OCum", "Aspecto OCum", "Visual OCum", "Wygląd OCum", "Вид OCum", "OCum 외형", "OCum 外観", "OCum 外观", "OCum 外觀", "OCum Görünümü"},
    /* SettingsSubAudio */
    {"Audio", "Audio", "Audio", "Audio", "Audio", "Áudio", "Dźwięk", "Звук", "오디오", "音声", "音频", "音訊", "Ses"},
    /* SettingsSubFacial */
    {"Facial", "Visage", "Mimik", "Volto", "Rostro", "Rosto", "Mimika", "Мимика", "표정", "表情", "表情", "表情", "Yüz"},
    /* SettingsSubCamera */
    {"Camera", "Caméra", "Kamera", "Camera", "Cámara", "Câmera", "Kamera", "Камера", "카메라", "カメラ", "镜头", "鏡頭", "Kamera"},
    /* SettingsSubHud */
    {"HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD", "HUD"},
    /* SettingsSubLightDof */
    {"Light & DoF", "Lumière & DoF", "Licht & DoF", "Luce & DoF", "Luz y DoF", "Luz e DoF", "Światło i DoF", "Свет и DoF", "조명 및 DoF", "照明とDoF", "灯光与景深", "燈光與景深", "Işık ve DoF"},
    /* SettingsSubKeyboard */
    {"Keyboard", "Clavier", "Tastatur", "Tastiera", "Teclado", "Teclado", "Klawiatura", "Клавиатура", "키보드", "キーボード", "键盘", "鍵盤", "Klavye"},
    /* SettingsSubGamepad */
    {"Gamepad", "Manette", "Gamepad", "Gamepad", "Mando", "Controle", "Pad", "Геймпад", "게임패드", "ゲームパッド", "手柄", "手把", "Gamepad"},
    /* SettingsAutoSaveSub */
    {"Auto-save • OStimGTA.ini", "Sauv. auto • OStimGTA.ini", "Auto-Speich. • OStimGTA.ini", "Salva auto • OStimGTA.ini", "Auto-guard. • OStimGTA.ini", "Salv. auto • OStimGTA.ini", "Autozapis • OStimGTA.ini", "Автосохранение • OStimGTA.ini", "자동 저장 • OStimGTA.ini", "自動保存 • OStimGTA.ini", "自动保存 • OStimGTA.ini", "自動儲存 • OStimGTA.ini", "Otomatik kayıt • OStimGTA.ini"},
    /* SettingsCatFooter */
    {"↑/↓ Category   Enter Open   Bksp Back",
     "↑/↓ Catégorie   Entrée Ouvrir   Retour",
     "↑/↓ Kategorie   Enter Öffnen   Zurück",
     "↑/↓ Categoria   Invio Apri   Indietro",
     "↑/↓ Categoría   Enter Abrir   Atrás",
     "↑/↓ Categoria   Enter Abrir   Voltar",
     "↑/↓ Kategoria   Enter Otwórz   Wstecz",
     "↑/↓ Раздел   Enter Открыть   Bksp Назад",
     "↑/↓ 항목   Enter 열기   Bksp 뒤로",
     "↑/↓ カテゴリ   Enter 開く   Bksp 戻る",
     "↑/↓ 分类   Enter 打开   Bksp 返回",
     "↑/↓ 分類   Enter 開啟   Bksp 返回", "↑/↓ Kategori   Enter Aç   Bksp Geri"},
    /* SettingsDetailFooter */
    {"↑/↓ Select   ◄/► Change   Enter Toggle   Bksp Back",
     "↑/↓ Choisir   ◄/► Changer   Entrée Basc.   Retour",
     "↑/↓ Wahl   ◄/► Ändern   Enter Umsch.   Zurück",
     "↑/↓ Scegli   ◄/► Cambia   Invio Attiva   Indietro",
     "↑/↓ Elegir   ◄/► Cambiar   Enter Alt.   Atrás",
     "↑/↓ Escolher   ◄/► Alterar   Enter Alt.   Voltar",
     "↑/↓ Wybór   ◄/► Zmień   Enter Przeł.   Wstecz",
     "↑/↓ Выбор   ◄/► Изменить   Enter Перекл.   Bksp Назад",
     "↑/↓ 선택   ◄/► 변경   Enter 전환   Bksp 뒤로",
     "↑/↓ 選択   ◄/► 変更   Enter 切替   Bksp 戻る",
     "↑/↓ 选择   ◄/► 调整   Enter 切换   Bksp 返回",
     "↑/↓ 選擇   ◄/► 調整   Enter 切換   Bksp 返回", "↑/↓ Seç   ◄/► Değiştir   Enter Aç/Kapat   Bksp Geri"},
    /* SettingsDetailSubTabFooter */
    {"Q/E Sub-tab   ◄/► Change   Enter Toggle   Bksp Back",
     "Q/E Onglet   ◄/► Changer   Entrée Basc.   Retour",
     "Q/E Tab   ◄/► Ändern   Enter Umsch.   Zurück",
     "Q/E Scheda   ◄/► Cambia   Invio Attiva   Indietro",
     "Q/E Pestaña   ◄/► Cambiar   Enter Alt.   Atrás",
     "Q/E Aba   ◄/► Alterar   Enter Alt.   Voltar",
     "Q/E Karta   ◄/► Zmień   Enter Przeł.   Wstecz",
     "Q/E Подвкладка   ◄/► Изменить   Enter Перекл.   Bksp Назад",
     "Q/E 하위 탭   ◄/► 변경   Enter 전환   Bksp 뒤로",
     "Q/E サブタブ   ◄/► 変更   Enter 切替   Bksp 戻る",
     "Q/E 子标签   ◄/► 调整   Enter 切换   Bksp 返回",
     "Q/E 子標籤   ◄/► 調整   Enter 切換   Bksp 返回", "Q/E Alt sekme   ◄/► Değiştir   Enter Aç/Kapat   Bksp Geri"},
    /* ConfirmEnterAgain */
    {"Enter again to confirm!", "Entrée encore pour confirmer !", "Enter erneut bestätigen!", "Invio ancora per confermare!", "¡Enter otra vez para confirmar!", "Enter de novo p/ confirmar!", "Enter ponownie aby potwierdzić!", "Enter ещё раз — подтвердить!", "확인하려면 Enter 다시 누름!", "もう一度Enterで確認!", "再按 Enter 确认!", "再按 Enter 確認!", "Onaylamak için tekrar Enter!"},
    /* ConfirmDelAgain */
    {"Del again to delete!", "Suppr encore pour supprimer !", "Entf erneut zum Löschen!", "Canc ancora per eliminare!", "¡Supr otra vez para borrar!", "Del de novo para excluir!", "Del ponownie aby usunąć!", "Del ещё раз — удалить!", "삭제하려면 Del 다시 누름!", "もう一度Delで削除!", "再按 Del 确认删除!", "再按 Del 確認刪除!", "Silmek için tekrar Del!"},
    /* SetAutoLightMode */
    {"AutoLight mode", "Mode AutoLight", "AutoLight-Modus", "Modalità AutoLight", "Modo AutoLight", "Modo AutoLight", "Tryb AutoLight", "Режим AutoLight", "AutoLight 모드", "AutoLight モード", "自动补光模式", "自動補光模式", "Oto Işık modu"},
    /* SetAutoLightPreset */
    {"Light color preset", "Teinte lumière", "Lichtfarbe", "Tinta luce", "Tono de luz", "Tom da luz", "Barwa światła", "Цветовая температура", "조명 색온도", "ライト色温度", "灯光色温预设", "燈光色溫預設", "Işık renk ön ayarı"},
    /* SetAutoLightIntensity */
    {"FaceLight brightness", "Luminosité FaceLight", "FaceLight-Helligkeit", "Luminosità FaceLight", "Brillo FaceLight", "Brilho FaceLight", "Jasność FaceLight", "Яркость FaceLight", "FaceLight 밝기", "FaceLight 明るさ", "面部补光亮度", "面部補光亮度", "Yüz ışığı parlaklığı"},
    /* SetAutoLightRange */
    {"Light range", "Portée lumière", "Lichtreichweite", "Portata luce", "Alcance de luz", "Alcance da luz", "Zasięg światła", "Радиус освещения", "조명 범위", "ライト距離", "灯光范围", "燈光範圍", "Işık menzili"},
    /* SetAutoLightRim */
    {"RimLight strength", "Force RimLight", "RimLight-Stärke", "Forza RimLight", "Fuerza RimLight", "Força RimLight", "Siła RimLight", "Контровой свет (Rim)", "림라이트 강도", "リムライト強度", "轮廓光强度", "輪廓光強度", "Kontur ışığı (Rim) gücü"},
    /* SetAutoLightFill */
    {"Scene fill light", "Éclairage d'appoint", "Aufhelllicht Szene", "Luce riempimento", "Luz de relleno", "Luz de preench.", "Światło wypełniające", "Заполняющий свет", "장면 보조광", "シーン補助光", "场景补光", "場景補光", "Sahne dolgu ışığı"},
    /* SetDofEnabled */
    {"Depth of Field (DoF)", "Profondeur de champ", "Tiefenschärfe (DoF)", "Profondità di campo", "Profundidad de campo", "Profundidade de campo", "Głębia ostrości (DoF)", "Глубина резкости (DoF)", "피사계 심도 (DoF)", "被写界深度 (DoF)", "景深 (DoF)", "景深 (DoF)", "Alan Derinliği (DoF)"},
    /* SetDofAutoFocus */
    {"DoF auto-focus", "Autofocus DoF", "DoF-Autofokus", "Autofocus DoF", "Autoenfoque DoF", "Autofoco DoF", "Autofokus DoF", "Автофокус DoF", "DoF 자동 초점", "DoF オートフォーカス", "景深自动对焦", "景深自動對焦", "DoF otomatik odak"},
    /* SetDofStrength */
    {"DoF blur strength", "Force flou DoF", "DoF-Unschärfe", "Intensità sfocatura", "Fuerza desenfoque", "Força desfoque DoF", "Siła rozmycia DoF", "Сила размытия DoF", "DoF 흐림 강도", "DoF ボケ強度", "景深模糊强度", "景深模糊強度", "DoF bulanıklık gücü"},
    /* SetDofDirector */
    {"DoF in Cinematic / POV", "DoF en Cinéma / POV", "DoF in Kino / POV", "DoF in Regia / POV", "DoF en Cine / POV", "DoF em Cine / POV", "DoF w Kino / POV", "DoF в Кино / POV", "시네마/POV DoF", "シネマ/POV で DoF", "电影/第一人称景深", "電影/第一人稱景深", "Sinematik / POV'da DoF"},
    /* SetPhotoRollStep */
    {"Camera roll step", "Pas d'inclinaison", "Kamera-Neigeschritt", "Passo rollio camera", "Paso de giro cámara", "Passo inclinação câm.", "Krok przechyłu kamery", "Шаг крена камеры", "카메라 기울기 단위", "カメラ傾きステップ", "镜头倾角步进", "鏡頭傾角步進", "Kamera eğim adımı"},
    /* VoiceDefault */
    {"Default", "Par défaut", "Standard", "Predefinito", "Predeterminado", "Padrão", "Domyślny", "По умолчанию", "기본값", "デフォルト", "默认", "預設", "Varsayılan"},
    /* VoiceDefaultNoPacks */
    {"Default (no packs)", "Défaut (aucun pack)", "Standard (keine Packs)", "Predef. (nessun pack)", "Predet. (sin packs)", "Padrão (sem pacotes)", "Domyślny (brak paczek)", "По умолчанию (нет паков)", "기본값 (팩 없음)", "デフォルト (パックなし)", "默认 (无语音包)", "預設 (無語音包)", "Varsayılan (paket yok)"},
    /* VoiceRandom */
    {"Random", "Aléatoire", "Zufällig", "Casuale", "Aleatorio", "Aleatório", "Losowy", "Случайный", "랜덤", "ランダム", "随机", "隨機", "Rastgele"},

    /* AppTabAnatomy */
    {"Anatomy", "Anatomie", "Anatomie", "Anatomia", "Anatomía", "Anatomia", "Anatomia", "Анатомия", "해부학", "解剖", "细节", "細節", "Anatomi"},
    /* AppTabMorphs */
    {"Body Morphs", "Morphs corps", "Körper-Morphs", "Morph corpo", "Morfos cuerpo", "Morfos corpo", "Morfy ciała", "Морфы тела", "체형 모프", "体型モーフ", "体型调节", "體型調節", "Vücut Morfları"},
    /* AppTabPresets */
    {"Presets", "Préréglages", "Presets", "Preset", "Preajustes", "Predef.", "Presety", "Пресеты", "프리셋", "プリセット", "预设", "預設", "Ön Ayarlar"},
    /* AppMorphGroupLabel */
    {"Body group", "Groupe corps", "Körpergruppe", "Gruppo corpo", "Grupo corporal", "Grupo corporal", "Grupa ciała", "Группа морфов", "부위 그룹", "部位グループ", "部位分组", "部位分組", "Vücut grubu"},
    /* AppMorphResetAll */
    {"Reset all body morphs", "Réinit. tous morphs", "Alle Morphs zurücks.", "Ripristina tutti morph", "Restablecer morfos", "Redefinir todos morfos", "Resetuj wszystkie morfy", "Сбросить все морфы", "모든 체형 초기화", "全モーフ初期化", "重置全部体型", "重設全部體型", "Tüm vücut morflarını sıfırla"},
    /* AppMorphFooter */
    {"Q/E Tab   ◄/► ±5% (Shift ±20%)   Enter 0%   Bksp Back",
     "Q/E Onglet   ◄/► ±5% (Shift ±20%)   Entrée 0%   Retour",
     "Q/E Tab   ◄/► ±5% (Shift ±20%)   Enter 0%   Zurück",
     "Q/E Scheda   ◄/► ±5% (Shift ±20%)   Invio 0%   Indietro",
     "Q/E Pestaña   ◄/► ±5% (Shift ±20%)   Enter 0%   Atrás",
     "Q/E Aba   ◄/► ±5% (Shift ±20%)   Enter 0%   Voltar",
     "Q/E Karta   ◄/► ±5% (Shift ±20%)   Enter 0%   Wstecz",
     "Q/E Вкладка   ◄/► ±5% (Shift ±20%)   Enter 0%   Bksp Назад",
     "Q/E 탭   ◄/► ±5% (Shift ±20%)   Enter 0%   Bksp 뒤로",
     "Q/E タブ   ◄/► ±5% (Shift ±20%)   Enter 0%   Bksp 戻る",
     "Q/E 切换   ◄/► ±5% (Shift ±20%)   Enter 归零   Bksp 返回",
     "Q/E 切換   ◄/► ±5% (Shift ±20%)   Enter 歸零   Bksp 返回", "Q/E Sekme   ◄/► ±5% (Shift ±20%)   Enter 0%   Bksp Geri"},
    /* AppPresetsFooter */
    {"Q/E Tab   ◄/► Pick   Enter Apply   Del Delete   Bksp Back",
     "Q/E Onglet   ◄/► Choisir   Entrée Appl.   Suppr   Retour",
     "Q/E Tab   ◄/► Wahl   Enter Anw.   Entf Löschen   Zurück",
     "Q/E Scheda   ◄/► Scegli   Invio Appl.   Canc   Indietro",
     "Q/E Pestaña   ◄/► Elegir   Enter Aplic.   Supr   Atrás",
     "Q/E Aba   ◄/► Escolher   Enter Aplic.   Del   Voltar",
     "Q/E Karta   ◄/► Wybór   Enter Zast.   Del Usuń   Wstecz",
     "Q/E Вкладка   ◄/► Выбор   Enter Прим.   Del Удал.   Bksp Назад",
     "Q/E 탭   ◄/► 선택   Enter 적용   Del 삭제   Bksp 뒤로",
     "Q/E タブ   ◄/► 選択   Enter 適用   Del 削除   Bksp 戻る",
     "Q/E 切换   ◄/► 选择   Enter 应用   Del 删除   Bksp 返回",
     "Q/E 切換   ◄/► 選擇   Enter 套用   Del 刪除   Bksp 返回", "Q/E Sekme   ◄/► Seç   Enter Uygula   Del Sil   Bksp Geri"},
    /* AppPresetApply */
    {"Apply selected preset", "Appliquer préréglage", "Preset anwenden", "Applica preset", "Aplicar preajuste", "Aplicar predefinição", "Zastosuj preset", "Применить пресет", "프리셋 적용", "プリセットを適用", "应用所选预设", "套用所選預設", "Seçili ön ayarı uygula"},
    /* PlayerLabel */
    {"Player", "Joueur", "Spieler", "Giocatore", "Jugador", "Jogador", "Gracz", "Игрок", "플레이어", "プレイヤー", "玩家", "玩家", "Oyuncu"},
    /* MorphGrpBasic */
    {"Basic", "Basique", "Basis", "Base", "Básico", "Básico", "Podstawowe", "Базовые", "기본", "基本", "基础", "基礎", "Temel"},
    /* MorphGrpBreasts */
    {"Breasts & Chest", "Poitrine", "Brust", "Seno e petto", "Pecho", "Peito", "Klatka i biust", "Грудь", "가슴", "胸", "胸部", "胸部", "Göğüs"},
    /* MorphGrpHipsButt */
    {"Hips & Butt", "Hanches & Fesses", "Hüfte & Po", "Fianchi e glutei", "Cadera y glúteos", "Quadril e glúteos", "Biodra i pośladki", "Таз и ягодицы", "골반 및 엉덩이", "腰・お尻", "臀胯", "臀胯", "Kalça ve Basen"},
    /* MorphGrpBellyWaist */
    {"Belly & Waist", "Ventre & Taille", "Bauch & Taille", "Pancia e vita", "Vientre y cintura", "Barriga e cintura", "Brzuch i talia", "Живот и талия", "복부 및 허리", "腹・ウエスト", "腰腹", "腰腹", "Karın ve Bel"},
    /* MorphGrpLegs */
    {"Legs", "Jambes", "Beine", "Gambe", "Piernas", "Pernas", "Nogi", "Ноги", "다리", "脚", "腿部", "腿部", "Bacaklar"},
    /* MorphGrpArms */
    {"Arms & Shoulders", "Bras & Épaules", "Arme & Schultern", "Braccia e spalle", "Brazos y hombros", "Braços e ombros", "Ramiona i barki", "Руки и плечи", "팔 및 어깨", "腕・肩", "手臂与肩", "手臂與肩", "Kollar ve Omuzlar"},
    /* MorphGrpBackNeck */
    {"Back & Neck", "Dos & Cou", "Rücken & Nacken", "Schiena e collo", "Espalda y cuello", "Costas e pescoço", "Plecy i szyja", "Спина и шея", "등 및 목", "背中・首", "背颈", "背頸", "Sırt ve Boyun"},
    /* MorphBreastSize */
    {"Breast Size", "Taille poitrine", "Brustgröße", "Taglia seno", "Tamaño pecho", "Tam. seios", "Rozmiar biustu", "Размер груди", "가슴 크기", "胸のサイズ", "胸部大小", "胸部大小", "Göğüs Boyutu"},
    /* MorphBreastHeight */
    {"Breast Height", "Hauteur poitrine", "Brusthöhe", "Altezza seno", "Altura pecho", "Altura seios", "Wysokość biustu", "Высота посадки груди", "가슴 높이", "胸の高さ", "胸部高度", "胸部高度", "Göğüs Yüksekliği"},
    /* MorphBreastLift */
    {"Breast Lift (Perky)", "Rehausse poitrine", "Brust-Lifting", "Seno alto", "Elevación pecho", "Elevação seios", "Uniesienie biustu", "Подтяжка груди (лифт)", "가슴 리프트", "胸リフト", "胸部挺拔", "胸部挺拔", "Göğüs Kaldırma (Dik)"},
    /* MorphHipWidth */
    {"Hip Width", "Largeur hanches", "Hüftbreite", "Larghezza fianchi", "Ancho caderas", "Largura quadril", "Szerokość bioder", "Ширина таза / бёдер", "골반 너비", "腰の幅", "胯宽", "胯寬", "Basen Genişliği"},
    /* MorphButtSize */
    {"Butt Size", "Taille fesses", "Po-Größe", "Taglia glutei", "Tamaño glúteos", "Tam. glúteos", "Rozmiar pośladków", "Размер ягодиц", "엉덩이 크기", "お尻のサイズ", "臀部大小", "臀部大小", "Kalça Boyutu"},
    /* MorphWaist */
    {"Waist / Love Handles", "Taille / Poignées", "Taille / Hüftspeck", "Vita / Fianchi", "Cintura / Flancos", "Cintura / Flancos", "Talia / Boczki", "Талия (бока)", "허리 / 옆구리", "ウエスト", "腰围", "腰圍", "Bel / Yan Yağlar"},
    /* MorphBellyFat */
    {"Belly Fat", "Graisse ventre", "Bauchfett", "Grasso pancia", "Grasa abdominal", "Gordura barriga", "Tłuszcz brzucha", "Живот", "복부 지방", "腹の脂肪", "腹部脂肪", "腹部脂肪", "Karın Yağı"},
    /* MorphBreastSpacing */
    {"Breast Spacing", "Écart poitrine", "Brustabstand", "Distanza seno", "Separación pecho", "Espaço seios", "Rozstaw biustu", "Расстояние груди", "가슴 간격", "胸の間隔", "胸距", "胸距", "Göğüs Aralığı"},
    /* MorphBreastRoundness */
    {"Breast Roundness", "Rondeur poitrine", "Brustrundung", "Rotondità seno", "Redondez pecho", "Redondez seios", "Okrągłość biustu", "Округлость груди", "가슴 볼륨", "胸の丸み", "胸部圆润度", "胸部圓潤度", "Göğüs Yuvarlaklığı"},
    /* MorphCleavage */
    {"Cleavage", "Décolleté", "Dekolleté", "Décolleté", "Escote", "Decote", "Dekolt", "Ложбинка (декольте)", "가슴골", "谷間", "乳沟", "乳溝", "Göğüs Dekoltesi"},
    /* MorphChestHeight */
    {"Chest Height", "Hauteur torse", "Brustkorbhöhe", "Altezza torace", "Altura tórax", "Altura tórax", "Wysokość klatki", "Высота грудной клетки", "흉부 높이", "胸郭の高さ", "胸廓高度", "胸廓高度", "Göğüs Kafesi Yüksekliği"},
    /* MorphChestFat */
    {"Chest Fat", "Graisse torse", "Brustfett", "Grasso torace", "Grasa tórax", "Gordura tórax", "Tłuszcz klatki", "Жир грудной клетки", "흉부 지방", "胸部の脂肪", "胸部脂肪", "胸部脂肪", "Göğüs Kafesi Yağı"},
    /* MorphChestMuscle */
    {"Chest Muscle", "Muscles torse", "Brustmuskeln", "Muscoli torace", "Músculo tórax", "Músculo tórax", "Mięśnie klatki", "Мышцы груди", "흉부 근육", "胸筋", "胸肌", "胸肌", "Göğüs Kası"},
    /* MorphHipHeight */
    {"Hip Height", "Hauteur hanches", "Hüfthöhe", "Altezza fianchi", "Altura caderas", "Altura quadril", "Wysokość bioder", "Высота бёдер", "골반 높이", "腰の高さ", "胯高", "胯高", "Basen Yüksekliği"},
    /* MorphHipFat */
    {"Hip Fat", "Graisse hanches", "Hüftfett", "Grasso fianchi", "Grasa caderas", "Gordura quadril", "Tłuszcz bioder", "Жир таза / бёдер", "골반 지방", "腰の脂肪", "胯部脂肪", "胯部脂肪", "Basen Yağı"},
    /* MorphHipMuscle */
    {"Hip Muscle", "Muscles hanches", "Hüftmuskeln", "Muscoli fianchi", "Músculo caderas", "Músculo quadril", "Mięśnie bioder", "Мышцы таза", "골반 근육", "腰の筋肉", "胯部肌肉", "胯部肌肉", "Basen Kası"},
    /* MorphButtFat */
    {"Butt Fat", "Graisse fesses", "Po-Fett", "Grasso glutei", "Grasa glúteos", "Gordura glúteos", "Tłuszcz pośladków", "Жир ягодиц", "엉덩이 지방", "お尻の脂肪", "臀部脂肪", "臀部脂肪", "Kalça Yağı"},
    /* MorphButtMuscle */
    {"Butt Muscle", "Muscles fesses", "Po-Muskeln", "Muscoli glutei", "Músculo glúteos", "Músculo glúteos", "Mięśnie pośladków", "Мышцы ягодиц", "엉덩이 근육", "お尻の筋肉", "臀部肌肉", "臀部肌肉", "Kalça Kası"},
    /* MorphBellyRoundness */
    {"Belly Roundness", "Rondeur ventre", "Bauchrundung", "Rotondità pancia", "Redondez vientre", "Redondez barriga", "Okrągłość brzucha", "Округлость живота", "복부 둥글기", "腹の丸み", "腹部圆度", "腹部圓度", "Karın Yuvarlaklığı"},
    /* MorphBellyMuscle */
    {"Belly Muscle", "Abdominaux", "Bauchmuskeln", "Addominali", "Abdominales", "Abdominais", "Mięśnie brzucha", "Пресс (мышцы живота)", "복근", "腹筋", "腹肌", "腹肌", "Karın Kası"},
    /* MorphLoveHandlesMuscle */
    {"Love Handles Muscle", "Muscles obliques", "Seitl. Bauchm.", "Muscoli fianchi", "Músculos oblicuos", "Músculos oblíquos", "Mięśnie boków", "Мышцы боков", "옆구리 근육", "腹斜筋", "腰侧肌肉", "腰側肌肉", "Yan Karın Kası"},
    /* MorphThighFat */
    {"Thigh Fat", "Graisse cuisses", "Oberschenkelfett", "Grasso cosce", "Grasa muslos", "Gordura coxas", "Tłuszcz ud", "Жир бёдер (ног)", "허벅지 지방", "太もも脂肪", "大腿脂肪", "大腿脂肪", "Uyluk Yağı"},
    /* MorphThighMuscle */
    {"Thigh Muscle", "Muscles cuisses", "Oberschenkelm.", "Muscoli cosce", "Músculo muslos", "Músculo coxas", "Mięśnie ud", "Мышцы бёдер (ног)", "허벅지 근육", "太もも筋肉", "大腿肌肉", "大腿肌肉", "Uyluk Kası"},
    /* MorphCalfFat */
    {"Calf Fat", "Graisse mollets", "Wadenfett", "Grasso polpacci", "Grasa pantorr.", "Gordura panturr.", "Tłuszcz łydek", "Жир икр", "종아리 지방", "ふくらはぎ脂肪", "小腿脂肪", "小腿脂肪", "Baldır Yağı"},
    /* MorphCalfMuscle */
    {"Calf Muscle", "Muscles mollets", "Wadenmuskeln", "Muscoli polpacci", "Músculo pantorr.", "Músculo panturr.", "Mięśnie łydek", "Мышцы икр", "종아리 근육", "ふくらはぎ筋肉", "小腿肌肉", "小腿肌肉", "Baldır Kası"},
    /* MorphShoulderFat */
    {"Shoulder Fat", "Graisse épaules", "Schulterfett", "Grasso spalle", "Grasa hombros", "Gordura ombros", "Tłuszcz barków", "Жир плеч", "어깨 지방", "肩の脂肪", "肩部脂肪", "肩部脂肪", "Omuz Yağı"},
    /* MorphShoulderMuscle */
    {"Shoulder Muscle", "Muscles épaules", "Schultermuskeln", "Muscoli spalle", "Músculo hombros", "Músculo ombros", "Mięśnie barków", "Мышцы плеч", "어깨 근육", "肩の筋肉", "肩部肌肉", "肩部肌肉", "Omuz Kası"},
    /* MorphUpperArmFat */
    {"Upper Arm Fat", "Graisse bras sup.", "Oberarmfett", "Grasso braccia", "Grasa brazo sup.", "Gordura braço", "Tłuszcz ramion", "Жир верха рук", "상완 지방", "上腕の脂肪", "上臂脂肪", "上臂脂肪", "Üst Kol Yağı"},
    /* MorphUpperArmMuscle */
    {"Upper Arm Muscle", "Muscles bras sup.", "Oberarmmuskeln", "Muscoli braccia", "Músculo brazo", "Músculo braço", "Mięśnie ramion", "Мышцы верха рук", "상완 근육", "上腕の筋肉", "上臂肌肉", "上臂肌肉", "Üst Kol Kası"},
    /* MorphBiceps */
    {"Biceps", "Biceps", "Bizeps", "Bicipiti", "Bíceps", "Bíceps", "Biceps", "Бицепс", "이두근", "上腕二頭筋", "二头肌", "二頭肌", "Pazı (Biceps)"},
    /* MorphTriceps */
    {"Triceps", "Triceps", "Trizeps", "Tricipiti", "Tríceps", "Tríceps", "Triceps", "Трицепс", "삼두근", "上腕三頭筋", "三头肌", "三頭肌", "Arka Kol (Triceps)"},
    /* MorphForearmFat */
    {"Forearm Fat", "Graisse avant-bras", "Unterarmfett", "Grasso avambr.", "Grasa antebrazo", "Gordura antebr.", "Tłuszcz przedram.", "Жир предплечий", "전완 지방", "前腕の脂肪", "前臂脂肪", "前臂脂肪", "Ön Kol Yağı"},
    /* MorphForearmMuscle */
    {"Forearm Muscle", "Muscles avant-bras", "Unterarmmuskeln", "Muscoli avambr.", "Músculo antebr.", "Músculo antebr.", "Mięśnie przedram.", "Мышцы предплечий", "전완 근육", "前腕の筋肉", "前臂肌肉", "前臂肌肉", "Ön Kol Kası"},
    /* MorphBackFat */
    {"Back Fat", "Graisse dos", "Rückenfett", "Grasso schiena", "Grasa espalda", "Gordura costas", "Tłuszcz pleców", "Жир спины", "등 지방", "背中の脂肪", "背部脂肪", "背部脂肪", "Sırt Yağı"},
    /* MorphBackMuscle */
    {"Back Muscle", "Muscles dos", "Rückenmuskeln", "Muscoli schiena", "Músculo espalda", "Músculo costas", "Mięśnie pleców", "Мышцы спины", "등 근육", "背筋", "背肌", "背肌", "Sırt Kası"},
    /* MorphNeckFat */
    {"Neck Fat", "Graisse cou", "Nackenfett", "Grasso collo", "Grasa cuello", "Gordura pescoço", "Tłuszcz szyi", "Жир шеи", "목 지방", "首の脂肪", "颈部脂肪", "頸部脂肪", "Boyun Yağı"},
    /* MorphNeckMuscle */
    {"Neck Muscle", "Muscles cou", "Nackenmuskeln", "Muscoli collo", "Músculo cuello", "Músculo pescoço", "Mięśnie szyi", "Мышцы шеи", "목 근육", "首の筋肉", "颈部肌肉", "頸部肌肉", "Boyun Kası"},

    /* ActorsTabInScene */
    {"In Scene", "En scène", "In Szene", "In scena", "En escena", "Em cena", "W scenie", "В сцене", "장면 중", "シーン中", "当前场景", "當前場景", "Sahnede"},
    /* ActorsTabSaved */
    {"Saved", "Sauvegardés", "Gespeichert", "Salvati", "Guardados", "Salvos", "Zapisani", "Сохранённые", "저장됨", "保存済み", "已保存", "已儲存", "Kayıtlı"},
    /* ActorsTabCasts */
    {"Casts", "Castings", "Besetzungen", "Cast", "Elencos", "Elencos", "Obsady", "Составы", "캐스트", "キャスト", "阵容", "陣容", "Kadrolar"},
    /* ActorsCastPreset */
    {"Cast Preset", "Préréglage casting", "Besetzungs-Preset", "Preset cast", "Preajuste elenco", "Predef. elenco", "Preset obsady", "Пресет состава", "캐스트 프리셋", "キャストプリセット", "阵容预设", "陣容預設", "Kadro ön ayarı"},
    /* ActorsLoadCast */
    {"Load Cast into Scene", "Charger le casting", "Besetzung laden", "Carica cast in scena", "Cargar elenco", "Carregar elenco", "Wczytaj obsadę", "Загрузить состав", "장면에 캐스트 불러오기", "シーンに読込", "加载阵容到场景", "載入陣容到場景", "Kadroyu sahneye yükle"},
    /* ActorsStartCast */
    {"Start Scene with Cast", "Lancer avec casting", "Szene mit Besetzung", "Avvia con cast", "Iniciar con elenco", "Iniciar com elenco", "Start z obsadą", "Запустить состав", "캐스트로 장면 시작", "このキャストで開始", "用此阵容开始场景", "用此陣容開始場景", "Kadroyla sahne başlat"},
    /* ActorsSaveCast */
    {"Save Current Cast", "Sauv. casting actuel", "Besetzung speichern", "Salva cast attuale", "Guardar elenco actual", "Salvar elenco atual", "Zapisz bieżącą obsadę", "Сохранить текущий состав", "현재 캐스트 저장", "現在のキャスト保存", "保存当前阵容", "儲存當前陣容", "Mevcut kadroyu kaydet"},
    /* ActorsRenameCast */
    {"Rename Cast Preset", "Renommer casting", "Preset umbenennen", "Rinomina preset", "Renombrar preajuste", "Renomear predef.", "Zmień nazwę presetu", "Переименовать пресет", "프리셋 이름 변경", "プリセット名変更", "重命名阵容预设", "重新命名陣容預設", "Kadro ön ayarını yeniden adlandır"},
    /* ActorsDeleteCast */
    {"Delete Cast Preset", "Supprimer casting", "Preset löschen", "Elimina preset", "Eliminar preajuste", "Excluir predef.", "Usuń preset", "Удалить пресет", "프리셋 삭제", "プリセット削除", "删除阵容预设", "刪除陣容預設", "Kadro ön ayarını sil"},
    /* ActorsGenderRow */
    {"Character Gender", "Genre personnage", "Geschlecht", "Genere personaggio", "Género personaje", "Gênero personagem", "Płeć postaci", "Пол персонажа", "캐릭터 성별", "キャラの性別", "角色性别", "角色性別", "Karakter cinsiyeti"},
    /* ActorsReplaceTargetFmt */
    {"Replace: %s", "Remplacer : %s", "Ersetzen: %s", "Sostituisci: %s", "Reemplazar: %s", "Substituir: %s", "Zastąp: %s", "Заменить: %s", "교체: %s", "置換: %s", "替换: %s", "替換: %s", "Değiştir: %s"},
    /* ActorsEmptyCastsHint */
    {"No cast presets yet. Start a scene and save its cast here.",
     "Aucun préréglage. Lancez une scène et sauvegardez son casting ici.",
     "Noch keine Presets. Starte eine Szene und speichere die Besetzung hier.",
     "Nessun preset cast. Avvia una scena e salva il cast qui.",
     "Sin preajustes de elenco. Inicia una escena y guárdalo aquí.",
     "Sem predefinições. Inicie uma cena e salve o elenco aqui.",
     "Brak presetów. Uruchom scenę i zapisz jej obsadę tutaj.",
     "Пресетов состава пока нет. Запустите сцену и сохраните состав здесь.",
     "캐스트 프리셋이 없습니다. 장면을 시작하고 여기서 저장하세요.",
     "キャストプリセットがありません。シーン中にここから保存できます。",
     "暂无阵容预设。开始场景后可在此保存当前阵容。",
     "尚無陣容預設。開始場景後可在此儲存當前陣容。", "Henüz kadro ön ayarı yok. Bir sahne başlatıp kadrosunu buradan kaydedin."},
    /* ActorsEmptySavedHint */
    {"No saved characters yet. Save an actor 1:1 from a scene or player.",
     "Aucun personnage sauvé. Sauvegardez un acteur 1:1 ou le joueur.",
     "Noch keine Charaktere. Speichere einen Akteur 1:1 oder den Spieler.",
     "Nessun personaggio salvato. Salva un attore 1:1 o il giocatore.",
     "Sin personajes guardados. Guarda un actor 1:1 o al jugador.",
     "Nenhum personagem salvo. Salve um ator 1:1 ou o jogador.",
     "Brak zapisanych postaci. Zapisz aktora 1:1 lub gracza.",
     "Сохранённых персонажей пока нет. Сохраните актёра 1:1 или игрока.",
     "저장된 캐릭터가 없습니다. 배우나 플레이어를 1:1로 저장하세요.",
     "保存済みキャラがいません。アクターかプレイヤーを1:1保存してください。",
     "暂无已保存角色。可在场景中保存角色或保存玩家 1:1 外观。",
     "尚無已儲存角色。可在場景中儲存角色或儲存玩家 1:1 外觀。", "Henüz kayıtlı karakter yok. Bir sahneden veya oyuncudan 1:1 kaydedin."},
    /* ActorsVoiceDefaultFmt */
    {"◄ Default (%d%%) ►", "◄ Défaut (%d%%) ►", "◄ Standard (%d%%) ►", "◄ Predef. (%d%%) ►", "◄ Predet. (%d%%) ►", "◄ Padrão (%d%%) ►", "◄ Domyślne (%d%%) ►", "◄ По умолч. (%d%%) ►", "◄ 기본값 (%d%%) ►", "◄ 標準 (%d%%) ►", "◄ 默认 (%d%%) ►", "◄ 預設 (%d%%) ►", "◄ Varsayılan (%d%%) ►"},
    /* ActorsVoiceMuted */
    {"◄ Muted ►", "◄ Muet ►", "◄ Stumm ►", "◄ Muto ►", "◄ Silencio ►", "◄ Mudo ►", "◄ Wyciszony ►", "◄ Выкл ►", "◄ 음소거 ►", "◄ ミュート ►", "◄ 静音 ►", "◄ 靜音 ►", "◄ Sessiz ►"},
    /* ActorsVoiceCustomFmt */
    {"◄ %d%% (custom) ►", "◄ %d%% (perso) ►", "◄ %d%% (manuell) ►", "◄ %d%% (pers.) ►", "◄ %d%% (manual) ►", "◄ %d%% (manual) ►", "◄ %d%% (własne) ►", "◄ %d%% (вручную) ►", "◄ %d%% (수동) ►", "◄ %d%% (手動) ►", "◄ %d%% (手动) ►", "◄ %d%% (手動) ►", "◄ %d%% (özel) ►"},
    /* ActorsErectAuto */
    {"◄ Auto (PPA) ►", "◄ Auto (PPA) ►", "◄ Auto (PPA) ►", "◄ Auto (PPA) ►", "◄ Auto (PPA) ►", "◄ Auto (PPA) ►", "◄ Auto (PPA) ►", "◄ Авто (PPA) ►", "◄ 자동 (PPA) ►", "◄ 自動 (PPA) ►", "◄ 自动 (PPA) ►", "◄ 自動 (PPA) ►", "◄ Otomatik (PPA) ►"},
    /* ActorsErectOn */
    {"◄ Erect (forced) ►", "◄ Érigé (forcé) ►", "◄ Erigiert (fest) ►", "◄ Eretto (forz.) ►", "◄ Erecto (forz.) ►", "◄ Ereto (forç.) ►", "◄ Erekcja (wym.) ►", "◄ Вкл (принуд.) ►", "◄ 발기 (강제) ►", "◄ 勃起 (強制) ►", "◄ 勃起 (强制) ►", "◄ 勃起 (強制) ►", "◄ Dik (sabit) ►"},
    /* ActorsErectOff */
    {"◄ Flaccid (forced) ►", "◄ Flasque (forcé) ►", "◄ Schlaff (fest) ►", "◄ Flaccido (forz.) ►", "◄ Flácido (forz.) ►", "◄ Flácido (forç.) ►", "◄ Brak (wym.) ►", "◄ Выкл (принуд.) ►", "◄ 이완 (강제) ►", "◄ 弛緩 (強制) ►", "◄ 软态 (强制) ►", "◄ 軟態 (強制) ►", "◄ Gevşek (sabit) ►"},
    /* ActorsDescCastPreset */
    {"◄/► select cast preset • Enter load/start", "◄/► choisir casting • Entrée charger", "◄/► Preset wählen • Enter laden", "◄/► scegli cast • Invio carica", "◄/► elegir elenco • Enter cargar", "◄/► escolher elenco • Enter carregar", "◄/► wybierz obsadę • Enter wczytaj", "◄/► выбор пресета • Enter загрузить/запустить", "◄/► 프리셋 선택 • Enter 불러오기", "◄/► プリセット選択 • Enter 読込", "◄/► 选择阵容预设 • Enter 加载/开始", "◄/► 選擇陣容預設 • Enter 載入/開始", "◄/► kadro ön ayarı seç • Enter yükle/başlat"},
    /* ActorsDescLoadCast */
    {"Replace current scene actors with the selected cast preset", "Remplacer les acteurs actuels par ce casting", "Aktuelle Akteure durch dieses Preset ersetzen", "Sostituisci gli attori attuali con questo cast", "Reemplazar actores actuales por este elenco", "Substituir atores atuais por este elenco", "Zastąp bieżących aktorów wybraną obsadą", "Заменить участников сцены на состав из пресета", "현재 장면 배우를 선택한 캐스트로 교체", "現在のアクターをこのキャストに置換", "将当前场景角色替换为所选阵容预设", "將當前場景角色替換為所選陣容預設", "Mevcut sahne oyuncularını seçili kadro ön ayarıyla değiştir"},
    /* ActorsDescStartCast */
    {"Start a new scene immediately using this saved cast", "Lancer immédiatement une scène avec ce casting", "Sofort eine Szene mit dieser Besetzung starten", "Avvia subito una scena con questo cast", "Iniciar una escena al instante con este elenco", "Iniciar uma cena imediatamente com este elenco", "Rozpocznij scenę od razu z tą obsadą", "Сразу запустить сцену с актёрами из этого пресета", "저장된 캐스트로 즉시 장면 시작", "保存済みキャストで即座にシーン開始", "立即使用此已保存阵容开始新场景", "立即使用此已儲存陣容開始新場景", "Bu kayıtlı kadroyla hemen yeni bir sahne başlat"},
    /* ActorsDescSaveCast */
    {"Save all current scene actors 1:1 as a reusable cast preset", "Sauvegarder tous les acteurs actuels 1:1 en préréglage", "Alle aktuellen Akteure 1:1 als Besetzungs-Preset speichern", "Salva tutti gli attori attuali 1:1 come preset cast", "Guardar todos los actores actuales 1:1 como elenco", "Salvar todos os atores atuais 1:1 como elenco", "Zapisz wszystkich aktorów sceny 1:1 jako preset obsady", "Запомнить всех участников сцены 1:1 как пресет состава", "현재 장면의 모든 배우를 1:1 캐스트 프리셋으로 저장", "現在の全アクターを1:1キャストとして保存", "将当前场景全部角色 1:1 保存为阵容预设", "將當前場景全部角色 1:1 儲存為陣容預設", "Tüm mevcut sahne oyuncularını yeniden kullanılabilir kadro olarak 1:1 kaydet"},
    /* ActorsDescRenameCast */
    {"Rename the selected cast preset", "Renommer le préréglage de casting", "Ausgewähltes Besetzungs-Preset umbenennen", "Rinomina il preset cast selezionato", "Renombrar el preajuste de elenco", "Renomear a predefinição de elenco", "Zmień nazwę wybranego presetu obsady", "Переименовать выбранный пресет состава", "선택한 캐스트 프리셋 이름 변경", "選択したキャストプリセット名を変更", "重命名所选阵容预设", "重新命名所選陣容預設", "Seçili kadro ön ayarını yeniden adlandır"},
    /* ActorsDescDeleteCast */
    {"Delete the selected cast preset (requires confirmation)", "Supprimer ce casting (confirmation requise)", "Besetzungs-Preset löschen (mit Bestätigung)", "Elimina il preset cast (richiede conferma)", "Eliminar preajuste de elenco (con confirmación)", "Excluir predefinição de elenco (com confirmação)", "Usuń preset obsady (wymaga potwierdzenia)", "Удалить пресет состава (с подтверждением)", "선택한 캐스트 프리셋 삭제 (확인 필요)", "キャストプリセットを削除 (確認あり)", "删除所选阵容预设 (需二次确认)", "刪除所選陣容預設 (需二次確認)", "Seçili kadro ön ayarını sil (onay gerekir)"},
    /* ActorsDescVoiceVol */
    {"◄/► per-actor voice volume • Enter reset to Default", "◄/► volume voix acteur • Entrée défaut", "◄/► Stimmlautstärke Akteur • Enter Standard", "◄/► volume voce attore • Invio predef.", "◄/► volumen voz actor • Enter predet.", "◄/► volume voz ator • Enter padrão", "◄/► głośność głosu aktora • Enter domyślna", "◄/► громкость этого актёра • Enter — по умолчанию", "◄/► 배우별 음성 볼륨 • Enter 기본값", "◄/► 個別ボイス音量 • Enter 標準に戻す", "◄/► 单角色语音音量 • Enter 恢复默认", "◄/► 單角色語音音量 • Enter 恢復預設", "◄/► oyuncuya özel ses düzeyi • Enter varsayılana sıfırlar"},
    /* ActorsDescErection */
    {"◄/► manual erection override (Auto PPA / Erect / Flaccid)", "◄/► contrôle manuel d'érection (Auto / Érigé / Flasque)", "◄/► manuelle Erektion (Auto / Erigiert / Schlaff)", "◄/► erezione manuale (Auto / Eretto / Flaccido)", "◄/► erección manual (Auto / Erecto / Flácido)", "◄/► ereção manual (Auto / Ereto / Flácido)", "◄/► ręczna erekcja (Auto / Wł. / Wył.)", "◄/► ручная эрекция актёра (Авто PPA / Вкл / Выкл)", "◄/► 수동 발기 제어 (자동 PPA / 발기 / 이완)", "◄/► 手動勃起切替 (自動 / 勃起 / 弛緩)", "◄/► 手动勃起覆盖 (自动 PPA / 勃起 / 软态)", "◄/► 手動勃起覆蓋 (自動 PPA / 勃起 / 軟態)", "◄/► elle ereksiyon ayarı (Oto PPA / Dik / Gevşek)"},
    /* ActorsDescGender */
    {"Toggle saved character gender (M/F) and save", "Inverser le genre (H/F) et sauvegarder", "Geschlecht (M/W) umschalten und speichern", "Cambia genere (M/F) e salva", "Cambiar género (H/M) y guardar", "Alternar gênero (M/F) e salvar", "Zmień płeć (M/K) i zapisz", "Переключить пол персонажа (М/Ж) и сохранить", "저장된 캐릭터 성별(남/여) 전환 및 저장", "保存キャラの性別(男/女)を切替・保存", "切换已保存角色性别 (男/女) 并保存", "切換已儲存角色性別 (男/女) 並儲存", "Kayıtlı karakter cinsiyetini değiştir (E/K) ve kaydet"},

    /* SearchQueueTitleDraft */
    {"Queue Builder: Pick Scenes", "File d'attente : Choisir", "Warteschlange: Szenen wählen", "Coda: Scegli scene", "Cola: Elegir escenas", "Fila: Escolher cenas", "Kolejka: Wybierz sceny", "Конструктор очереди", "대기열: 장면 선택", "キュー作成: シーン選択", "队列构建: 选择场景", "佇列建構: 選擇場景", "Sıra Oluşturucu: Sahne Seç"},
    /* SearchQueueTitleEdit */
    {"Add Steps to Sequence", "Ajouter des étapes", "Schritte hinzufügen", "Aggiungi passi", "Añadir pasos", "Adicionar etapas", "Dodaj kroki", "Добавить шаги", "시퀀스에 단계 추가", "ステップを追加", "添加步骤到队列", "新增步驟到佇列", "Sıraya Adım Ekle"},
    /* SearchQueueSubFmt */
    {"Queue: %d st. (%dP · ~%s)  Last: %s",
     "File : %d ét. (%dP · ~%s)  Dern. : %s",
     "Liste: %d Schr. (%dP · ~%s)  Letzte: %s",
     "Coda: %d pas. (%dP · ~%s)  Ult.: %s",
     "Cola: %d pas. (%dP · ~%s)  Últ.: %s",
     "Fila: %d et. (%dP · ~%s)  Últ.: %s",
     "Kolejka: %d kr. (%dP · ~%s)  Ost.: %s",
     "Очередь: %d шаг. (%dP · ~%s)  Посл.: %s",
     "대기열: %d단계 (%dP · ~%s)  최근: %s",
     "キュー: %d件 (%dP · ~%s)  最後: %s",
     "队列: %d步 (%dP · ~%s)  末项: %s",
     "佇列: %d步 (%dP · ~%s)  末項: %s", "Sıra: %d adım (%dP · ~%s)  Son: %s"},
    /* SearchQueueEmptySub */
    {"Queue empty — press Enter to add animations",
     "File vide — Entrée pour ajouter des scènes",
     "Liste leer — Enter fügt Animationen hinzu",
     "Coda vuota — Invio per aggiungere animazioni",
     "Cola vacía — Enter para añadir animaciones",
     "Fila vazia — Enter para adicionar animações",
     "Kolejka pusta — Enter dodaje animacje",
     "Очередь пуста — Enter добавляет анимации",
     "대기열 비어 있음 — Enter로 애니메이션 추가",
     "キュー空 — Enterでアニメーションを追加",
     "队列为空 — 按 Enter 添加动画",
     "佇列為空 — 按 Enter 新增動畫", "Sıra boş — animasyon eklemek için Enter'a basın"},
    /* SearchQueueFooterFmt */
    {"Enter +Add  Shift+Enter Chain  Z Undo  P Preview  Bksp Done  %d/%d",
     "Entrée +Ajout  Shift+Entrée Chaîne  Z Annul.  P Aperçu  Retour  %d/%d",
     "Enter +Hinzu  Shift+Enter Kette  Z Rückg.  P Vorschau  Zurück  %d/%d",
     "Invio +Agg.  Shift+Invio Catena  Z Annul.  P Antepr.  Indietro  %d/%d",
     "Enter +Añad.  Shift+Enter Cadena  Z Desh.  P Vista  Atrás  %d/%d",
     "Enter +Adic.  Shift+Enter Cadeia  Z Desf.  P Prévia  Voltar  %d/%d",
     "Enter +Dodaj  Shift+Enter Ciąg  Z Cofnij  P Podgl.  Wstecz  %d/%d",
     "Enter +Шаг  Shift+Enter Цепочка  Z Отмена  P Предпр.  Bksp Готово  %d/%d",
     "Enter +추가  Shift+Enter 체인  Z 취소  P 미리보기  Bksp 완료  %d/%d",
     "Enter +追加  Shift+Enter 連続  Z 戻す  P 試聴  Bksp 完了  %d/%d",
     "Enter +添加  Shift+Enter 整链  Z 撤销  P 预览  Bksp 完成  %d/%d",
     "Enter +新增  Shift+Enter 整鏈  Z 復原  P 預覽  Bksp 完成  %d/%d", "Enter +Ekle  Shift+Enter Zincir  Z Geri al  P Önizle  Bksp Bitti  %d/%d"},
    /* SearchModeAllCasts */
    {"All casts (1P–5P)", "Tous castings (1P–5P)", "Alle Besetzungen (1P–5P)", "Tutti i cast (1P–5P)", "Todos los elencos (1P–5P)", "Todos os elencos (1P–5P)", "Wszystkie obsady (1P–5P)", "Все составы (1P–5P)", "모든 구성 (1P–5P)", "全人数 (1P–5P)", "所有人数 (1P–5P)", "所有人數 (1P–5P)", "Tüm kadrolar (1P–5P)"},
    /* SearchModeLockedFmt */
    {"Active scene • %dP", "Scène active • %dP", "Aktive Szene • %dP", "Scena attiva • %dP", "Escena activa • %dP", "Cena ativa • %dP", "Aktywna scena • %dP", "Активная сцена • %dP", "진행 중 장면 • %dP", "再生中シーン • %dP", "当前场景 • %dP", "當前場景 • %dP", "Aktif sahne • %dP"},
    /* SearchFilterPackPrefix */
    {"Pack [Q/E]:", "Pack [Q/E] :", "Pack [Q/E]:", "Pack [Q/E]:", "Pack [Q/E]:", "Pacote [Q/E]:", "Pak [Q/E]:", "Пак [Q/E]:", "팩 [Q/E]:", "パック[Q/E]:", "包 [Q/E]:", "包 [Q/E]:", "Paket [Q/E]:"},
    /* SearchFilterStagePrefix */
    {"Stage [R]:", "Étape [R] :", "Stufe [R]:", "Fase [R]:", "Etapa [R]:", "Fase [R]:", "Etap [R]:", "Этап [R]:", "단계 [R]:", "段階[R]:", "阶段 [R]:", "階段 [R]:", "Aşama [R]:"},

    /* AlignBreadcrumb */
    {"Scene › Camera › Position", "Scène › Caméra › Position", "Szene › Kamera › Position", "Scena › Camera › Posizione", "Escena › Cámara › Posición", "Cena › Câmera › Posição", "Scena › Kamera › Pozycja", "Сцена › Камера › Позиция", "장면 › 카메라 › 위치", "シーン › カメラ › 位置", "场景 › 镜头 › 位置", "場景 › 鏡頭 › 位置", "Sahne › Kamera › Konum"},
    /* AlignFooterQE */
    {"Q/E Target   ◄/► Adjust (Shift ×5)   Enter Action   Bksp Back",
     "Q/E Cible   ◄/► Ajuster (Shift ×5)   Entrée Action   Retour",
     "Q/E Ziel   ◄/► Anpassen (Shift ×5)   Enter Aktion   Zurück",
     "Q/E Bers.   ◄/► Regola (Shift ×5)   Invio Azione   Indietro",
     "Q/E Obj.   ◄/► Ajustar (Shift ×5)   Enter Acción   Atrás",
     "Q/E Alvo   ◄/► Ajustar (Shift ×5)   Enter Ação   Voltar",
     "Q/E Cel   ◄/► Zmień (Shift ×5)   Enter Akcja   Wstecz",
     "Q/E Цель   ◄/► Изм. (Shift ×5)   Enter Действие   Bksp Назад",
     "Q/E 대상   ◄/► 조정 (Shift ×5)   Enter 실행   Bksp 뒤로",
     "Q/E 対象   ◄/► 調整 (Shift ×5)   Enter 実行   Bksp 戻る",
     "Q/E 目标   ◄/► 调整 (Shift ×5)   Enter 执行   Bksp 返回",
     "Q/E 目標   ◄/► 調整 (Shift ×5)   Enter 執行   Bksp 返回", "Q/E Hedef   ◄/► Ayarla (Shift ×5)   Enter İşlem   Bksp Geri"},

    /* PhotoTitle */
    {"PhotoMode & Studio", "Mode Photo & Studio", "Fotomodus & Studio", "Foto & Studio", "Modo Foto y Estudio", "Foto e Estúdio", "Tryb Foto i Studio", "Фото и Студия", "포토 & 스튜디오", "フォト＆スタジオ", "拍照与影棚", "拍照與影棚", "Fotoğraf Modu ve Stüdyo"},
    /* PhotoTabPhoto */
    {"Photo / DoF / Facial", "Photo / DoF / Visage", "Foto / DoF / Mimik", "Foto / DoF / Volto", "Foto / DoF / Rostro", "Foto / DoF / Rosto", "Foto / DoF / Mimika", "Фото / DoF / Мимика", "포토 / DoF / 표정", "フォト / DoF / 表情", "拍照 / 景深 / 表情", "拍照 / 景深 / 表情", "Foto / DoF / Yüz"},
    /* PhotoTabLight */
    {"Lighting & Lights", "Éclairage & Lampes", "Licht & Lampen", "Luci & Faretti", "Luz y Focos", "Luz e Lâmpadas", "Światło i Lampy", "Свет и Лампы", "조명 및 램프", "照明とライト", "灯光与补光灯", "燈光與補光燈", "Işıklandırma ve Lambalar"},
    /* PhotoSubLive */
    {"Live", "Direct", "Live", "Live", "En vivo", "Ao vivo", "Na żywo", "Живая сцена", "실시간", "ライブ", "实时", "即時", "Canlı"},
    /* PhotoSubFrozen */
    {"FROZEN", "ARRÊT", "STOPP", "FERMO", "PAUSA", "CONGEL.", "PAUZA", "СТОП-КАДР", "정지됨", "静止", "已定格", "已定格", "DONDURULDU"},
    /* PhotoSubPhotoFmt */
    {"%s  •  Roll %.0f°  •  Focus %.2fm",
     "%s  •  Incl. %.0f°  •  Focus %.2fm",
     "%s  •  Neig. %.0f°  •  Fokus %.2fm",
     "%s  •  Roll %.0f°  •  Fuoco %.2fm",
     "%s  •  Giro %.0f°  •  Foco %.2fm",
     "%s  •  Giro %.0f°  •  Foco %.2fm",
     "%s  •  Kąt %.0f°  •  Ostrość %.2fm",
     "%s  •  Крен %.0f°  •  Фокус %.2fм",
     "%s  •  기울기 %.0f°  •  초점 %.2fm",
     "%s  •  傾き %.0f°  •  焦点 %.2fm",
     "%s  •  倾角 %.0f°  •  对焦 %.2fm",
     "%s  •  傾角 %.0f°  •  對焦 %.2fm", "%s  •  Eğim %.0f°  •  Odak %.2fm"},
    /* PhotoSubLightFmt */
    {"Lights: %d  •  %02d:00 (%s)",
     "Lampes : %d  •  %02d:00 (%s)",
     "Lichter: %d  •  %02d:00 (%s)",
     "Luci: %d  •  %02d:00 (%s)",
     "Luces: %d  •  %02d:00 (%s)",
     "Luzes: %d  •  %02d:00 (%s)",
     "Lampy: %d  •  %02d:00 (%s)",
     "Ламп: %d  •  %02d:00 (%s)",
     "조명: %d  •  %02d:00 (%s)",
     "ライト: %d  •  %02d:00 (%s)",
     "灯光: %d  •  %02d:00 (%s)",
     "燈光: %d  •  %02d:00 (%s)", "Işık: %d  •  %02d:00 (%s)"},
    /* PhotoOutdoor */
    {"Outdoor", "Extérieur", "Außen", "Esterno", "Exterior", "Exterior", "Zewnątrz", "Улица", "실외", "屋外", "室外", "室外", "Dış mekân"},
    /* PhotoInterior */
    {"Interior", "Intérieur", "Innen", "Interno", "Interior", "Interior", "Wnętrze", "Интерьер", "실내", "屋内", "室内", "室內", "İç mekân"},
    /* PhotoFreeze */
    {"Freeze-Frame PhotoMode", "Arrêt sur image", "Standbild (Fotomodus)", "Fermo immagine", "Congelar fotograma", "Congelar quadro", "Stop-klatka", "Стоп-кадр", "정지 화면", "静止フレーム", "画面定格", "畫面定格", "Kare Dondurma (Fotoğraf Modu)"},
    /* PhotoFrameStep */
    {"Frame Step (±0.05s)", "Pas image (±0.05s)", "Bildschritt (±0.05s)", "Passo frame (±0.05s)", "Paso cuadro (±0.05s)", "Passo quadro (±0.05s)", "Krok klatki (±0.05s)", "Шаг кадра (±0.05с)", "프레임 이동 (±0.05초)", "コマ送り (±0.05秒)", "逐帧步进 (±0.05秒)", "逐幀步進 (±0.05秒)", "Kare Adımı (±0.05sn)"},
    /* PhotoFreezeFirst */
    {"(Freeze first)", "(Figer d'abord)", "(Erst anhalten)", "(Ferma prima)", "(Congela primero)", "(Congele antes)", "(Najpierw zatrzymaj)", "(Вкл. стоп-кадр)", "(먼저 정지)", "(先に静止)", "(请先定格)", "(請先定格)", "(Önce dondurun)"},
    /* PhotoRoll */
    {"Camera Roll (Dutch Angle)", "Inclinaison caméra", "Kamera-Neigung", "Rollio camera", "Giro de cámara", "Inclinação câmera", "Przechył kamery", "Крен камеры", "카메라 기울기", "カメラ傾き", "镜头倾角", "鏡頭傾角", "Kamera Eğimi (Dutch Angle)"},
    /* PhotoDof */
    {"Depth of Field (DoF)", "Profondeur de champ", "Tiefenschärfe (DoF)", "Profondità di campo", "Profundidad de campo", "Profundidade de campo", "Głębia ostrości (DoF)", "Глубина резкости (DoF)", "피사계 심도 (DoF)", "被写界深度 (DoF)", "景深 (DoF)", "景深 (DoF)", "Alan Derinliği (DoF)"},
    /* PhotoDofAuto */
    {"DoF Auto-Focus", "Autofocus DoF", "DoF-Autofokus", "Autofocus DoF", "Autoenfoque DoF", "Autofoco DoF", "Autofokus DoF", "Автофокус DoF", "DoF 자동 초점", "DoF オートフォーカス", "景深自动对焦", "景深自動對焦", "DoF Otomatik Odak"},
    /* PhotoFocusDist */
    {"Focus Distance", "Distance focus", "Fokusdistanz", "Distanza fuoco", "Distancia enfoque", "Distância foco", "Dystans ostrości", "Дистанция фокуса", "초점 거리", "焦点距離", "对焦距离", "對焦距離", "Odak Mesafesi"},
    /* PhotoAutoPrefix */
    {"Auto:", "Auto :", "Auto:", "Auto:", "Auto:", "Auto:", "Auto:", "Авто:", "자동:", "自動:", "自动:", "自動:", "Oto:"},
    /* PhotoDofBlur */
    {"DoF Blur Strength", "Force du flou", "Unschärfe-Stärke", "Forza sfocatura", "Fuerza desenfoque", "Força desfoque", "Siła rozmycia", "Сила размытия", "흐림 강도", "ボケ強度", "模糊强度", "模糊強度", "DoF Bulanıklık Gücü"},
    /* PhotoDofCine */
    {"DoF in Cinematic / POV", "DoF en Cinéma / POV", "DoF in Kino / POV", "DoF in Regia / POV", "DoF en Cine / POV", "DoF em Cine / POV", "DoF w Kino / POV", "DoF в Кино / POV", "시네마/POV DoF", "シネマ/POV DoF", "电影/POV 景深", "電影/POV 景深", "Sinematik / POV'da DoF"},
    /* PhotoActorFacial */
    {"Actor (Facial)", "Acteur (Visage)", "Akteur (Mimik)", "Attore (Volto)", "Actor (Rostro)", "Ator (Rosto)", "Aktor (Mimika)", "Актёр (мимика)", "배우 (표정)", "アクター (表情)", "角色 (表情)", "角色 (表情)", "Oyuncu (Yüz İfadesi)"},
    /* PhotoFacialExpr */
    {"Facial Expression", "Expression faciale", "Gesichtsausdruck", "Espressione volto", "Expresión facial", "Expressão facial", "Wyraz twarzy", "Выражение лица", "얼굴 표정", "表情プリセット", "面部表情", "面部表情", "Yüz İfadesi"},
    /* PhotoResetRollFacial */
    {"Reset Roll & Facial", "Réinit. incl. & visage", "Neig. & Mimik zurücks.", "Ripristina roll & volto", "Restablecer giro y cara", "Redefinir giro e rosto", "Reset przechyłu i mimiki", "Сбросить крен и мимику", "기울기 및 표정 초기화", "傾きと表情をリセット", "重置倾角与表情", "重設傾角與表情", "Eğimi ve Yüz İfadesini Sıfırla"},
    /* LightModeOff */
    {"Off", "Désactivé", "Aus", "Spento", "Apagado", "Desligado", "Wył.", "Выкл", "끄기", "オフ", "关", "關", "Kapalı"},
    /* LightModeAuto */
    {"Auto (Night/Int.)", "Auto (Nuit/Int.)", "Auto (Nacht/Innen)", "Auto (Notte/Int.)", "Auto (Noche/Int.)", "Auto (Noite/Int.)", "Auto (Noc/Wnętrze)", "Авто (Ночь/Интерьер)", "자동 (야간/실내)", "自動 (夜・屋内)", "自动 (夜间/室内)", "自動 (夜間/室內)", "Oto (Gece/İç mekân)"},
    /* LightModeOn */
    {"Always On", "Toujours actif", "Immer an", "Sempre acceso", "Siempre activo", "Sempre ligado", "Zawsze wł.", "Всегда Вкл", "항상 켜짐", "常時オン", "常开", "常開", "Her Zaman Açık"},
    /* LightPresetNeutral */
    {"Neutral (5600K)", "Neutre (5600K)", "Neutral (5600K)", "Neutro (5600K)", "Neutro (5600K)", "Neutro (5600K)", "Neutralny (5600K)", "Нейтральный (5600K)", "중립 (5600K)", "標準 (5600K)", "中性 (5600K)", "中性 (5600K)", "Nötr (5600K)"},
    /* LightPresetSunset */
    {"Warm Sunset (3200K)", "Coucher chaud (3200K)", "Sonnenunterg. (3200K)", "Tramonto caldo (3200K)", "Atardecer (3200K)", "Pôr do sol (3200K)", "Ciepły zachód (3200K)", "Тёплый закат (3200K)", "따뜻한 석양 (3200K)", "夕焼け (3200K)", "暖日落 (3200K)", "暖日落 (3200K)", "Sıcak Gün Batımı (3200K)"},
    /* LightPresetNeon */
    {"Vice Neon", "Néon Vice", "Vice Neon", "Neon Vice", "Neón Vice", "Neon Vice", "Vice Neon", "Vice Неон", "바이스 네온", "バイスネオン", "霓虹粉青", "霓虹粉青", "Vice Neon"},
    /* LightPresetMoon */
    {"Moonlight (7200K)", "Clair de lune (7200K)", "Mondlicht (7200K)", "Luce lunare (7200K)", "Luz lunar (7200K)", "Luar (7200K)", "Blask księżyca (7200K)", "Лунный свет (7200K)", "달빛 (7200K)", "月明かり (7200K)", "冷月光 (7200K)", "冷月光 (7200K)", "Ay Işığı (7200K)"},
    /* LightPresetCandle */
    {"Candle (2400K)", "Bougie (2400K)", "Kerze (2400K)", "Candela (2400K)", "Vela (2400K)", "Vela (2400K)", "Świeca (2400K)", "Свеча (2400K)", "촛불 (2400K)", "キャンドル (2400K)", "烛光 (2400K)", "燭光 (2400K)", "Mum (2400K)"},
    /* LightCustomSlot */
    {"Custom Light Slot", "Slot lampe perso", "Eigene Lampe", "Slot luce perso", "Foco manual", "Lâmpada manual", "Slot lampy ręcznej", "Слот ручной лампы", "수동 조명 슬롯", "カスタムライト枠", "自定义灯位", "自訂燈位", "Özel Işık Yuvası"},
    /* LightPlaceCam */
    {"Place Light at Camera", "Placer à la caméra", "An Kamera platzieren", "Posiziona su camera", "Colocar en cámara", "Colocar na câmera", "Ustaw przy kamerze", "Поставить в камеру", "카메라 위치에 배치", "カメラ位置に配置", "放置于镜头处", "放置於鏡頭處", "Işığı Kameraya Yerleştir"},
    /* LightSnapFaceCenter */
    {"Snap to Face / Center", "Coller visage / centre", "An Gesicht / Mitte", "Aggancia volto / centro", "Fijar a rostro / centro", "Fixar rosto / centro", "Przypnij twarz / środek", "Привязать к лицу / центру", "얼굴 / 중앙에 맞춤", "顔 / 中央にスナップ", "吸附面部 / 中心", "吸附面部 / 中心", "Yüze / Merkeze Hizala"},
    /* LightSnapVal */
    {"◄ Face | Center ►", "◄ Visage | Centre ►", "◄ Gesicht | Mitte ►", "◄ Volto | Centro ►", "◄ Rostro | Centro ►", "◄ Rosto | Centro ►", "◄ Twarz | Środek ►", "◄ Лицо | Центр ►", "◄ 얼굴 | 중앙 ►", "◄ 顔 | 中央 ►", "◄ 面部 | 中心 ►", "◄ 面部 | 中心 ►", "◄ Yüz | Merkez ►"},
    /* LightSlotColor */
    {"Slot Color Preset", "Teinte du slot", "Farbe der Lampe", "Colore slot", "Color del foco", "Cor da lâmpada", "Barwa lampy", "Цвет ручной лампы", "슬롯 색상", "ライト色", "灯位颜色", "燈位顏色", "Yuva Renk Ön Ayarı"},
    /* LightBrightRange */
    {"Brightness / Range (Shift)", "Luminosité / Portée (Shift)", "Helligk. / Reichw. (Shift)", "Lumin. / Portata (Shift)", "Brillo / Alcance (Shift)", "Brilho / Alcance (Shift)", "Jasność / Zasięg (Shift)", "Яркость / Радиус (Shift)", "밝기 / 범위 (Shift)", "明るさ / 範囲 (Shift)", "亮度 / 范围 (Shift)", "亮度 / 範圍 (Shift)", "Parlaklık / Menzil (Shift)"},
    /* LightResetCustom */
    {"Turn Off All Custom Lights", "Éteindre lampes perso", "Alle Lampen aus", "Spegni luci perso", "Apagar focos manuales", "Desligar lâmpadas", "Wyłącz ręczne lampy", "Выкл. все ручные лампы", "수동 조명 모두 끄기", "カスタムライト全消灯", "关闭全部自定义灯", "關閉全部自訂燈", "Tüm Özel Işıkları Kapat"},
    /* FacialAuto */
    {"Auto (Scene)", "Auto (Scène)", "Auto (Szene)", "Auto (Scena)", "Auto (Escena)", "Auto (Cena)", "Auto (Scena)", "Авто (сцена)", "자동 (장면)", "自動 (シーン)", "自动 (场景)", "自動 (場景)", "Oto (Sahne)"},
    /* FacialNeutral */
    {"Neutral", "Neutre", "Neutral", "Neutro", "Neutral", "Neutro", "Neutralny", "Нейтральное", "무표정", "ニュートラル", "中性", "中性", "Nötr"},
    /* FacialPleasure */
    {"Pleasure", "Plaisir", "Lust", "Piacere", "Placer", "Prazer", "Rozkosz", "Удовольствие", "쾌감", "快感", "愉悦", "愉悅", "Zevk"},
    /* FacialIntense */
    {"Intense", "Intense", "Intensiv", "Intenso", "Intenso", "Intenso", "Intensywne", "Интенсивное", "격렬함", "激しい", "强烈", "強烈", "Yoğun"},
    /* FacialClimax */
    {"Climax", "Orgasme", "Höhepunkt", "Climax", "Clímax", "Clímax", "Szczyt", "Кульминация", "절정", "絶頂", "高潮", "高潮", "Doruk"},
    /* FacialAhegao */
    {"Ahegao", "Ahegao", "Ahegao", "Ahegao", "Ahegao", "Ahegao", "Ahegao", "Ахегао", "아헤가오", "アヘ顔", "阿黑颜", "阿黑顏", "Ahegao"},
    /* FacialAfterglow */
    {"Afterglow", "Rémanence", "Nachglühen", "Afterglow", "Resplandor", "Pós-clímax", "Błogostan", "Послевкусие", "여운", "余韻", "余韵", "餘韻", "Doruk sonrası"},
    /* FacialKiss */
    {"Kiss", "Baiser", "Kuss", "Bacio", "Beso", "Beijo", "Pocałunek", "Поцелуй", "키스", "キス", "亲吻", "親吻", "Öpüşme"},
    /* FacialOpenMouth */
    {"Open Mouth", "Bouche ouverte", "Offener Mund", "Bocca aperta", "Boca abierta", "Boca aberta", "Otwarte usta", "Открытый рот", "입 벌림", "開口", "张嘴", "張嘴", "Açık Ağız"},
    /* FacialShy */
    {"Shy", "Timide", "Schüchtern", "Timido", "Tímido", "Tímido", "Nieśmiały", "Смущение", "수줍음", "照れ", "害羞", "害羞", "Utangaç"},
    /* FacialSmile */
    {"Smile", "Sourire", "Lächeln", "Sorriso", "Sonrisa", "Sorriso", "Uśmiech", "Улыбка", "미소", "笑顔", "微笑", "微笑", "Gülümseme"},
    /* PhotoFooter */
    {"Q/E Tab   ◄/► Adjust   Enter Action   Bksp Back",
     "Q/E Onglet   ◄/► Ajuster   Entrée Action   Retour",
     "Q/E Tab   ◄/► Ändern   Enter Aktion   Zurück",
     "Q/E Scheda   ◄/► Regola   Invio Azione   Indietro",
     "Q/E Pestaña   ◄/► Ajustar   Enter Acción   Atrás",
     "Q/E Aba   ◄/► Ajustar   Enter Ação   Voltar",
     "Q/E Karta   ◄/► Zmień   Enter Akcja   Wstecz",
     "Q/E Вкладка   ◄/► Значение   Enter Действие   Bksp Назад",
     "Q/E 탭   ◄/► 조정   Enter 실행   Bksp 뒤로",
     "Q/E タブ   ◄/► 調整   Enter 実行   Bksp 戻る",
     "Q/E 切换   ◄/► 调整   Enter 执行   Bksp 返回",
     "Q/E 切換   ◄/► 調整   Enter 執行   Bksp 返回", "Q/E Sekme   ◄/► Ayarla   Enter İşlem   Bksp Geri"},

    /* SeqTitle */
    {"Sequences", "Séquences", "Sequenzen", "Sequenze", "Secuencias", "Sequências", "Sekwencje", "Последовательности", "시퀀스", "シーケンス", "动画序列", "動畫序列", "Sıralar"},
    /* SeqSubIdle */
    {"Recording, queue builder & playlists", "Enregistrement, file et playlists", "Aufnahme, Warteschlange & Playlists", "Registrazione, coda e playlist", "Grabación, cola y listas", "Gravação, fila e playlists", "Nagrywanie, kolejka i playlisty", "Запись, конструктор очереди и плейлисты", "녹화, 대기열 및 재생목록", "録画・キュー作成・再生リスト", "录制、队列构建与播放列表", "錄製、佇列建構與播放清單", "Kayıt, sıra oluşturucu ve oynatma listeleri"},
    /* SeqSubPlayingFmt */
    {"Playing: %s  %d/%d", "Lecture : %s  %d/%d", "Läuft: %s  %d/%d", "In corso: %s  %d/%d", "Reprod.: %s  %d/%d", "Tocando: %s  %d/%d", "Odtwarza: %s  %d/%d", "Играет: %s  %d/%d", "재생 중: %s  %d/%d", "再生中: %s  %d/%d", "播放中: %s  %d/%d", "播放中: %s  %d/%d", "Oynatılıyor: %s  %d/%d"},
    /* SeqSubPausedFmt */
    {"Paused: %s  %d/%d", "Pause : %s  %d/%d", "Pausiert: %s  %d/%d", "Pausa: %s  %d/%d", "Pausa: %s  %d/%d", "Pausado: %s  %d/%d", "Pauza: %s  %d/%d", "Пауза: %s  %d/%d", "일시정지: %s  %d/%d", "一時停止: %s  %d/%d", "已暂停: %s  %d/%d", "已暫停: %s  %d/%d", "Duraklatıldı: %s  %d/%d"},
    /* SeqRecordStop */
    {"Stop & Save Recording", "Arrêter et sauvegarder", "Aufnahme stoppen & speich.", "Ferma e salva registraz.", "Detener y guardar", "Parar e salvar gravação", "Zatrzymaj i zapisz", "Остановить и сохранить запись", "녹화 중지 및 저장", "録画停止・保存", "停止并保存录制", "停止並儲存錄製", "Kaydı Durdur ve Kaydet"},
    /* SeqRecordStart */
    {"Record New Sequence", "Enregistrer séquence", "Neue Sequenz aufnehmen", "Registra nuova sequenza", "Grabar nueva secuencia", "Gravar nova sequência", "Nagraj nową sekwencję", "Записать новую (авто-обрезка)", "새 시퀀스 녹화", "新規シーケンス録画", "录制新序列", "錄製新序列", "Yeni Sıra Kaydet"},
    /* SeqNeedScene */
    {"need scene", "scène requise", "Szene nötig", "serve scena", "falta escena", "precisa cena", "wymaga sceny", "нужна сцена", "장면 필요", "シーン必要", "需在场景中", "需在場景中", "sahne gerekli"},
    /* SeqRecArmed */
    {"● ARMED", "● PRÊT", "● BEREIT", "● PRONTO", "● LISTO", "● PRONTO", "● GOTOWE", "● ОЖИДАНИЕ", "● 대기", "● 待機", "● 待命", "● 待命", "● HAZIR"},
    /* SeqDraftRow */
    {"Queue Builder (Draft)", "Constructeur (Brouillon)", "Warteschlange (Entwurf)", "Costruttore coda (Bozza)", "Constructor cola (Borr.)", "Construtor fila (Rasc.)", "Kreator kolejki (Szkic)", "Конструктор очереди (черновик)", "대기열 작성기 (초안)", "キュー作成 (下書き)", "队列构建器 (草稿)", "佇列建構器 (草稿)", "Sıra Oluşturucu (Taslak)"},
    /* SeqBuildQueue */
    {"Build Queue from Catalog", "Créer file du catalogue", "Liste aus Katalog bauen", "Crea coda dal catalogo", "Crear cola del catálogo", "Criar fila do catálogo", "Zbuduj kolejkę z katalogu", "Собрать очередь из каталога", "카탈로그에서 대기열 생성", "カタログからキュー作成", "从目录构建队列", "從目錄建構佇列", "Katalogdan Sıra Oluştur"},
    /* SeqPickBadge */
    {"[+ Pick] ▸", "[+ Choisir] ▸", "[+ Wählen] ▸", "[+ Scegli] ▸", "[+ Elegir] ▸", "[+ Escolher] ▸", "[+ Wybierz] ▸", "[+ Выбор] ▸", "[+ 선택] ▸", "[+ 選択] ▸", "[+ 选择] ▸", "[+ 選擇] ▸", "[+ Seç] ▸"},
    /* SeqPause */
    {"Pause", "Pause", "Pause", "Pausa", "Pausa", "Pausar", "Pauza", "Пауза", "일시정지", "一時停止", "暂停", "暫停", "Duraklat"},
    /* SeqResume */
    {"Resume", "Reprendre", "Fortsetzen", "Riprendi", "Reanudar", "Retomar", "Wznów", "Продолжить", "재개", "再開", "继续", "繼續", "Devam Et"},
    /* SeqStepRow */
    {"Previous / Next Step", "Étape préc. / suiv.", "Vorh. / Nächst. Schritt", "Passo prec. / succ.", "Paso ant. / sig.", "Etapa ant. / próx.", "Poprz. / Nast. krok", "Предыдущий / следующий шаг", "이전 / 다음 단계", "前 / 次のステップ", "上一步 / 下一步", "上一步 / 下一步", "Önceki / Sonraki Adım"},
    /* SeqDurScale */
    {"Duration Scale", "Échelle de durée", "Dauer-Faktor", "Scala durata", "Escala de duración", "Escala de duração", "Skala czasu", "Множитель длительности", "지속 시간 배율", "再生時間倍率", "时长倍率", "時長倍率", "Süre Çarpanı"},
    /* SeqRepeat */
    {"Repeat", "Répéter", "Wiederholen", "Ripeti", "Repetir", "Repetir", "Powtarzaj", "Повторять", "반복", "リピート", "循环播放", "循環播放", "Tekrarla"},
    /* SeqStopKeepScene */
    {"Stop Sequence", "Arrêter la séquence", "Sequenz stoppen", "Ferma sequenza", "Detener secuencia", "Parar sequência", "Zatrzymaj sekwencję", "Остановить очередь", "시퀀스 중지", "シーケンス停止", "停止序列", "停止序列", "Sırayı Durdur"},
    /* SeqReloadFiles */
    {"Reload Files", "Recharger fichiers", "Dateien neu laden", "Ricarica file", "Recargar archivos", "Recarregar arquivos", "Przeładuj pliki", "Перечитать файлы", "파일 새로고침", "ファイル再読込", "重新加载文件", "重新載入檔案", "Dosyaları Yeniden Yükle"},
    /* SeqStepsShort */
    {"st.", "ét.", "Schr.", "pas.", "pas.", "et.", "kr.", "шаг.", "단계", "件", "步", "步", "adım"},
    /* SeqEventsShort */
    {"ev", "év.", "Er.", "ev.", "ev.", "ev.", "zd.", "соб.", "이벤", "イベ", "事件", "事件", "olay"},
    /* SeqMissingScenes */
    {"scenes missing", "scènes manquantes", "Szenen fehlen", "scene mancanti", "faltan escenas", "cenas ausentes", "brak scen", "сцены не найдены", "장면 없음", "シーン不足", "缺少场景", "缺少場景", "sahneler eksik"},
    /* SeqEmptyList */
    {"Nothing here yet. Record one in a scene or build a queue.",
     "Vide pour l'instant. Enregistrez en scène ou créez une file.",
     "Noch leer. In einer Szene aufnehmen oder Liste bauen.",
     "Ancora vuoto. Registra in scena o crea una coda.",
     "Vacío aún. Graba en escena o crea una cola.",
     "Ainda vazio. Grave em cena ou monte uma fila.",
     "Pusto. Nagraj w scenie lub zbuduj kolejkę.",
     "Пока пусто. Запишите в сцене или соберите очередь.",
     "비어 있습니다. 장면에서 녹화하거나 대기열을 만드세요.",
     "まだありません。シーンで録画するかキューを作成してください。",
     "暂无序列。可在场景中录制或从目录构建队列。",
     "尚無序列。可在場景中錄製或從目錄建構佇列。", "Henüz bir şey yok. Sahnede kaydedin veya katalogdan sıra oluşturun."},
    /* SeqFooterMain */
    {"Enter Play   → Steps   Del Delete   Bksp Back",
     "Entrée Lire   → Étapes   Suppr   Retour",
     "Enter Start   → Schritte   Entf   Zurück",
     "Invio Avvia   → Passi   Canc   Indietro",
     "Enter Repr.   → Pasos   Supr   Atrás",
     "Enter Tocar   → Etapas   Del   Voltar",
     "Enter Odtw.   → Kroki   Del Usuń   Wstecz",
     "Enter Пуск   → Шаги   Del Удал.   Bksp Назад",
     "Enter 재생   → 단계   Del 삭제   Bksp 뒤로",
     "Enter 再生   → ステップ   Del 削除   Bksp 戻る",
     "Enter 播放   → 步骤   Del 删除   Bksp 返回",
     "Enter 播放   → 步驟   Del 刪除   Bksp 返回", "Enter Oynat   → Adımlar   Del Sil   Bksp Geri"},
    /* SeqBuilderTitle */
    {"Sequence Queue Builder", "Constructeur de file", "Warteschlangen-Editor", "Costruttore coda", "Constructor de cola", "Construtor de fila", "Kreator kolejki", "Конструктор очереди", "시퀀스 대기열 작성기", "シーケンスキュー作成", "序列队列构建器", "序列佇列建構器", "Sıra Oluşturucu"},
    /* SeqStepsTitleFmt */
    {"Steps: %s", "Étapes : %s", "Schritte: %s", "Passi: %s", "Pasos: %s", "Etapas: %s", "Kroki: %s", "Шаги: %s", "단계: %s", "ステップ: %s", "步骤: %s", "步驟: %s", "Adımlar: %s"},
    /* SeqReadOnly */
    {" (read-only)", " (lecture seule)", " (schreibgeschützt)", " (sola lettura)", " (solo lectura)", " (somente leitura)", " (tylko odczyt)", " (только чтение)", " (읽기 전용)", " (読取専用)", " (只读)", " (唯讀)", " (salt okunur)"},
    /* SeqAddFromCatalog */
    {"+ Add Scenes from Catalog", "+ Ajouter du catalogue", "+ Aus Katalog hinzufügen", "+ Aggiungi dal catalogo", "+ Añadir del catálogo", "+ Adicionar do catálogo", "+ Dodaj z katalogu", "+ Добавить из каталога", "+ 카탈로그에서 추가", "+ カタログから追加", "+ 从目录添加场景", "+ 從目錄新增場景", "+ Katalogdan Sahne Ekle"},
    /* SeqSaveAndPlay */
    {"Save & Play", "Sauvegarder et lire", "Speichern & Starten", "Salva e avvia", "Guardar y reproducir", "Salvar e tocar", "Zapisz i uruchom", "Сохранить и запустить", "저장 및 재생", "保存して再生", "保存并播放", "儲存並播放", "Kaydet ve Oynat"},
    /* SeqSaveQueue */
    {"Save Queue (Del: clear)", "Sauver file (Suppr: vider)", "Speichern (Entf: leeren)", "Salva coda (Canc: svuota)", "Guardar cola (Supr: vaciar)", "Salvar fila (Del: limpar)", "Zapisz (Del: wyczyść)", "Сохранить (Del: очистить)", "저장 (Del: 비우기)", "保存 (Del: クリア)", "保存队列 (Del: 清空)", "儲存佇列 (Del: 清空)", "Sırayı Kaydet (Del: temizle)"},
    /* SeqLoopQueue */
    {"Loop Queue", "Boucler la file", "Schleife", "Ripeti coda", "Repetir cola", "Repetir fila", "Zapętl kolejkę", "Повторять очередь", "대기열 반복", "キューをループ", "循环队列", "循環佇列", "Sırayı Döngüye Al"},
    /* SeqPlaySeq */
    {"Play Sequence", "Lire la séquence", "Sequenz abspielen", "Avvia sequenza", "Reproducir secuencia", "Tocar sequência", "Odtwórz sekwencję", "Запустить последовательность", "시퀀스 재생", "シーケンスを再生", "播放序列", "播放序列", "Sırayı Oynat"},
    /* SeqLoopSaved */
    {"Loop (saved to file)", "Boucler (sauvé)", "Schleife (gespeichert)", "Ripeti (salvato)", "Repetir (guardado)", "Repetir (salvo)", "Zapętl (zapisane)", "Повторять (в файл)", "반복 (파일 저장)", "ループ (保存)", "循环 (写入文件)", "循環 (寫入檔案)", "Döngü (dosyaya kaydedilir)"},
    /* SeqScaleAll */
    {"Scale All Durations", "Échelle des durées", "Alle Zeiten skalieren", "Scala tutte le durate", "Escalar duraciones", "Escalar durações", "Skaluj wszystkie czasy", "Длительность всех шагов", "모든 시간 배율 조정", "全ステップ時間調整", "缩放全部时长", "縮放全部時長", "Tüm Süreleri Ölçekle"},
    /* SeqRename */
    {"Rename Sequence", "Renommer séquence", "Sequenz umbenennen", "Rinomina sequenza", "Renombrar secuencia", "Renomear sequência", "Zmień nazwę sekwencji", "Переименовать", "시퀀스 이름 변경", "シーケンス名変更", "重命名序列", "重新命名序列", "Sırayı Yeniden Adlandır"},
    /* SeqRenamePrompt */
    {"Rename sequence:", "Renommer la séquence :", "Sequenz umbenennen:", "Rinomina sequenza:", "Renombrar secuencia:", "Renomear sequência:", "Zmień nazwę sekwencji:", "Новое имя последовательности:", "시퀀스 이름:", "シーケンス名:", "重命名序列：", "重新命名序列：", "Yeni sıra adı:"},
    /* SeqOnePass */
    {"1 pass", "1 cycle", "1 Durchl.", "1 ciclo", "1 ciclo", "1 ciclo", "1 cykl", "1 цикл", "1회", "1周", "1遍", "1遍", "1 tur"},
    /* SeqEmptyQueue */
    {"Queue is empty — select '+ Add Scenes from Catalog'.",
     "File vide — cliquez sur « + Ajouter du catalogue ».",
     "Liste leer — wähle '+ Aus Katalog hinzufügen'.",
     "Coda vuota — scegli '+ Aggiungi dal catalogo'.",
     "Cola vacía — elige '+ Añadir del catálogo'.",
     "Fila vazia — escolha '+ Adicionar do catálogo'.",
     "Kolejka pusta — wybierz '+ Dodaj z katalogu'.",
     "Очередь пуста — нажмите «+ Добавить из каталога».",
     "대기열이 비어 있습니다 — '+ 카탈로그에서 추가'를 선택하세요.",
     "キューが空です — '+ カタログから追加' を選択してください。",
     "队列为空 — 请选择「+ 从目录添加场景」。",
     "佇列為空 — 請選擇「+ 從目錄新增場景」。", "Sıra boş — '+ Katalogdan Sahne Ekle' seçeneğini seçin."},
    /* SeqFooterEdit */
    {"◄/► Dur.  Q/E Order  Enter Climax  Del Remove  Bksp Back",
     "◄/► Dur.  Q/E Ordre  Entrée Pic  Suppr  Retour",
     "◄/► Dauer  Q/E Reihenf.  Enter Höhep.  Entf  Zurück",
     "◄/► Dur.  Q/E Ordine  Invio Climax  Canc  Indietro",
     "◄/► Dur.  Q/E Orden  Enter Clímax  Supr  Atrás",
     "◄/► Dur.  Q/E Ordem  Enter Clímax  Del  Voltar",
     "◄/► Czas  Q/E Kolejn.  Enter Szczyt  Del  Wstecz",
     "◄/► Длит.  Q/E Порядок  Enter Пик  Del Удал.  Bksp Назад",
     "◄/► 시간  Q/E 순서  Enter 절정  Del 제거  Bksp 뒤로",
     "◄/► 時間  Q/E 順序  Enter 絶頂  Del 削除  Bksp 戻る",
     "◄/► 时长  Q/E 顺序  Enter 高潮  Del 移除  Bksp 返回",
     "◄/► 時長  Q/E 順序  Enter 高潮  Del 移除  Bksp 返回", "◄/► Süre  Q/E Sıra  Enter Doruk  Del Kaldır  Bksp Geri"},

    /* WardrobeTitle */
    {"Wardrobe & Presets", "Garde-robe & Prérégl.", "Garderobe & Presets", "Guardaroba & Preset", "Armario y Preajustes", "Guarda-roupa & Pred.", "Garderoba i Presety", "Гардероб и пресеты", "의상실 및 프리셋", "衣装とプリセット", "衣橱与预设", "衣櫥與預設", "Gardırop ve Ön Ayarlar"},
    /* WardrobeBreadcrumb */
    {"Scene › Actors › Wardrobe", "Scène › Acteurs › Garde-robe", "Szene › Akteure › Garderobe", "Scena › Attori › Guardaroba", "Escena › Actores › Armario", "Cena › Atores › Guarda-roupa", "Scena › Aktorzy › Garderoba", "Сцена › Актёры › Гардероб", "장면 › 배우 › 의상실", "シーン › アクター › 衣装", "场景 › 角色 › 衣橱", "場景 › 角色 › 衣櫥", "Sahne › Oyuncular › Gardırop"},
    /* WardrobeTabSlots */
    {"Slots (1 by 1)", "Slots (1 par 1)", "Slots (einzeln)", "Slot (1 a 1)", "Ranuras (1 a 1)", "Slots (1 por 1)", "Sloty (po 1)", "Слоты (по 1)", "슬롯 (개별)", "部位別", "单件部位", "單件部位", "Yuvalar (Tek tek)"},
    /* WardrobeTabPresets */
    {"Undress Presets", "Préréglages tenue", "Auszieh-Presets", "Preset spogliarello", "Preajustes ropa", "Predef. roupas", "Presety ubioru", "Пресеты снятия", "탈의 프리셋", "脱衣プリセット", "脱衣预设", "脫衣預設", "Soyunma Ön Ayarları"},
    /* WardrobeWornStrip */
    {"[Worn] → Strip", "[Porté] → Retirer", "[An] → Ausziehen", "[Indoss.] → Togli", "[Puesto] → Quitar", "[Vestido] → Tirar", "[Założ.] → Zdejmij", "[Надето] → Снять", "[착용] → 벗기기", "[着用] → 脱がす", "[已穿] → 脱下", "[已穿] → 脫下", "[Giyili] → Çıkar"},
    /* WardrobeStrippedWear */
    {"[Stripped] → Wear", "[Retiré] → Remettre", "[Aus] → Anziehen", "[Tolto] → Indossa", "[Quitado] → Poner", "[Tirado] → Vestir", "[Zdjęte] → Załóż", "[Снято] → Надеть", "[탈의] → 입히기", "[脱衣] → 着せる", "[已脱] → 穿上", "[已脫] → 穿上", "[Çıkarıldı] → Giy"},
    /* WardrobeNotWorn */
    {"Not worn", "Non porté", "Nicht getragen", "Non indossato", "No llevado", "Não vestido", "Brak na postaci", "Нет на персонаже", "미착용", "未装着", "未穿戴", "未穿戴", "Giymiyor"},
    /* WardrobeSavePreset */
    {"+ Save Current as Preset", "+ Sauver état en préréglage", "+ Aktuell als Preset speich.", "+ Salva stato come preset", "+ Guardar como preajuste", "+ Salvar como predefinição", "+ Zapisz jako preset", "+ Сохранить как пресет", "+ 현재 상태 프리셋 저장", "+ 現在をプリセット保存", "+ 保存当前状态为预设", "+ 儲存當前狀態為預設", "+ Ön Ayar Olarak Kaydet"},
    /* WardrobeSlotsCountFmt */
    {"[%d sl.] Enter", "[%d sl.] Entrée", "[%d Sl.] Enter", "[%d sl.] Invio", "[%d ran.] Enter", "[%d sl.] Enter", "[%d sl.] Enter", "[%d сл.] Enter", "[%d칸] Enter", "[%d部位] Enter", "[%d部位] Enter", "[%d部位] Enter", "[%d yuva] Enter"},
    /* WardrobeSlotsDelFmt */
    {"[%d sl.] Enter / Del", "[%d sl.] Entrée / Suppr", "[%d Sl.] Enter / Entf", "[%d sl.] Invio / Canc", "[%d ran.] Enter / Supr", "[%d sl.] Enter / Del", "[%d sl.] Enter / Del", "[%d сл.] Enter / Del", "[%d칸] Enter / Del", "[%d部位] Enter / Del", "[%d部位] Enter / Del", "[%d部位] Enter / Del", "[%d yuva] Enter / Del"},
    /* WardrobeFooter */
    {"Q/E Tab   Enter Toggle/Apply   Del Delete   Bksp Back",
     "Q/E Onglet   Entrée Basc.   Suppr   Retour",
     "Q/E Tab   Enter Umsch.   Entf   Zurück",
     "Q/E Scheda   Invio Appl.   Canc   Indietro",
     "Q/E Pestaña   Enter Aplic.   Supr   Atrás",
     "Q/E Aba   Enter Aplic.   Del   Voltar",
     "Q/E Karta   Enter Zast.   Del   Wstecz",
     "Q/E Вкладка   Enter Прим.   Del Удал.   Bksp Назад",
     "Q/E 탭   Enter 적용   Del 삭제   Bksp 뒤로",
     "Q/E タブ   Enter 適用   Del 削除   Bksp 戻る",
     "Q/E 切换   Enter 应用   Del 删除   Bksp 返回",
     "Q/E 切換   Enter 套用   Del 刪除   Bksp 返回", "Q/E Sekme   Enter Aç/Uygula   Del Sil   Bksp Geri"},

    /* FluidsTitle */
    {"Fluids (Manual OCum)", "Fluides (OCum manuel)", "Flüssigkeiten (OCum)", "Fluidi (OCum manuale)", "Fluidos (OCum manual)", "Fluidos (OCum manual)", "Płyny (OCum ręcznie)", "OCum: нанести вручную", "체액 (OCum 수동)", "体液 (OCum 手動)", "OCum: 手动涂抹", "OCum: 手動塗抹", "Sıvılar (Elle OCum)"},
    /* FluidsBreadcrumb */
    {"Scene › Actors › Fluids", "Scène › Acteurs › Fluides", "Szene › Akteure › Flüssig.", "Scena › Attori › Fluidi", "Escena › Actores › Fluidos", "Cena › Atores › Fluidos", "Scena › Aktorzy › Płyny", "Сцена › Актёры › Жидкости", "장면 › 배우 › 체액", "シーン › アクター › 体液", "场景 › 角色 › 液体", "場景 › 角色 › 液體", "Sahne › Oyuncular › Sıvılar"},
    /* FluidsAmount */
    {"Amount", "Quantité", "Menge", "Quantità", "Cantidad", "Quantidade", "Ilość", "Количество", "양", "量", "用量", "用量", "Miktar"},
    /* FluidsAmtLight */
    {"◄ Light ►", "◄ Léger ►", "◄ Wenig ►", "◄ Poco ►", "◄ Poco ►", "◄ Pouco ►", "◄ Mało ►", "◄ Мало ►", "◄ 적음 ►", "◄ 少なめ ►", "◄ 少量 ►", "◄ 少量 ►", "◄ Az ►"},
    /* FluidsAmtMedium */
    {"◄ Medium ►", "◄ Moyen ►", "◄ Mittel ►", "◄ Medio ►", "◄ Medio ►", "◄ Médio ►", "◄ Średnio ►", "◄ Средне ►", "◄ 보통 ►", "◄ 普通 ►", "◄ 中等 ►", "◄ 中等 ►", "◄ Orta ►"},
    /* FluidsAmtHeavy */
    {"◄ Heavy ►", "◄ Fort ►", "◄ Viel ►", "◄ Molto ►", "◄ Mucho ►", "◄ Muito ►", "◄ Dużo ►", "◄ Много ►", "◄ 많음 ►", "◄ 多め ►", "◄ 大量 ►", "◄ 大量 ►", "◄ Yoğun ►"},
    /* FluidsClearActor */
    {"Clear this actor", "Nettoyer cet acteur", "Diesen Akteur reinigen", "Pulisci questo attore", "Limpiar este actor", "Limpar este ator", "Wyczyść tego aktora", "Очистить этого актёра", "이 배우 씻기기", "このアクターを清掃", "清理此角色", "清理此角色", "Bu oyuncuyu temizle"},
    /* FluidsClearAll */
    {"Clear everyone & floor", "Tout nettoyer (et sol)", "Alle & Boden reinigen", "Pulisci tutti e suolo", "Limpiar todos y suelo", "Limpar todos e chão", "Wyczyść wszystkich i pod.", "Очистить всех и пол", "모두 및 바닥 청소", "全員と床を清掃", "清理全部与地面", "清理全部與地面", "Herkesi ve zemini temizle"},
    /* FluidsRowHint */
    {"Enter + / Del −", "Entrée + / Suppr −", "Enter + / Entf −", "Invio + / Canc −", "Enter + / Supr −", "Enter + / Del −", "Enter + / Del −", "Enter + / Del −", "Enter + / Del −", "Enter + / Del −", "Enter + / Del −", "Enter + / Del −", "Enter + / Del −"},
    /* FluidsFooter */
    {"Q/E Actor   Enter/→ Add   Del/← Clear   Bksp Back",
     "Q/E Acteur   Entrée/→ Ajout   Suppr/← Eff.   Retour",
     "Q/E Akteur   Enter/→ Auftr.   Entf/← Entf.   Zurück",
     "Q/E Attore   Invio/→ Agg.   Canc/← Pul.   Indietro",
     "Q/E Actor   Enter/→ Añad.   Supr/← Limp.   Atrás",
     "Q/E Ator   Enter/→ Aplic.   Del/← Limp.   Voltar",
     "Q/E Aktor   Enter/→ Nałóż   Del/← Usuń   Wstecz",
     "Q/E Актёр   Enter/→ Нанести   Del/← Убрать   Bksp Назад",
     "Q/E 배우   Enter/→ 적용   Del/← 제거   Bksp 뒤로",
     "Q/E アクター   Enter/→ 追加   Del/← 消去   Bksp 戻る",
     "Q/E 角色   Enter/→ 涂抹   Del/← 清除   Bksp 返回",
     "Q/E 角色   Enter/→ 塗抹   Del/← 清除   Bksp 返回", "Q/E Oyuncu   Enter/→ Ekle   Del/← Temizle   Bksp Geri"},
    /* FluidFace */
    {"Face", "Visage", "Gesicht", "Viso", "Rostro", "Rosto", "Twarz", "Лицо", "얼굴", "顔", "面部", "面部", "Yüz"},
    /* FluidHair */
    {"Hair", "Cheveux", "Haare", "Capelli", "Cabello", "Cabelo", "Włosy", "Волосы", "머리카락", "髪", "头发", "頭髮", "Saç"},
    /* FluidNeck */
    {"Neck", "Cou", "Hals", "Collo", "Cuello", "Pescoço", "Szyja", "Шея", "목", "首", "颈部", "頸部", "Boyun"},
    /* FluidChest */
    {"Chest", "Poitrine", "Brust", "Petto", "Pecho", "Peito", "Klatka", "Грудь", "가슴", "胸", "胸部", "胸部", "Göğüs"},
    /* FluidBelly */
    {"Belly", "Ventre", "Bauch", "Pancia", "Vientre", "Barriga", "Brzuch", "Живот", "배", "腹", "腹部", "腹部", "Karın"},
    /* FluidLowerBelly */
    {"Lower belly", "Bas-ventre", "Unterbauch", "Basso ventre", "Bajo vientre", "Baixo ventre", "Podbrzusze", "Низ живота", "아랫배", "下腹部", "小腹", "小腹", "Alt karın"},
    /* FluidBack */
    {"Back", "Dos", "Rücken", "Schiena", "Espalda", "Costas", "Plecy", "Спина", "등", "背中", "背部", "背部", "Geri"},
    /* FluidButtocks */
    {"Buttocks", "Fesses", "Gesäß", "Glutei", "Glúteos", "Nádegas", "Pośladki", "Ягодицы", "엉덩이", "お尻", "臀部", "臀部", "Kalça"},
    /* FluidLeftShoulder */
    {"Left shoulder", "Épaule gauche", "Linke Schulter", "Spalla sinistra", "Hombro izquierdo", "Ombro esquerdo", "Lewe ramię", "Левое плечо", "왼쪽 어깨", "左肩", "左肩", "左肩", "Sol omuz"},
    /* FluidRightShoulder */
    {"Right shoulder", "Épaule droite", "Rechte Schulter", "Spalla destra", "Hombro derecho", "Ombro direito", "Prawe ramię", "Правое плечо", "오른쪽 어깨", "右肩", "右肩", "右肩", "Sağ omuz"},
    /* FluidLeftArm */
    {"Left arm", "Bras gauche", "Linker Arm", "Braccio sinistro", "Brazo izquierdo", "Braço esquerdo", "Lewa ręka", "Левая рука", "왼팔", "左腕", "左臂", "左臂", "Sol kol"},
    /* FluidRightArm */
    {"Right arm", "Bras droit", "Rechter Arm", "Braccio destro", "Brazo derecho", "Braço direito", "Prawa ręka", "Правая рука", "오른팔", "右腕", "右臂", "右臂", "Sağ kol"},
    /* FluidLeftThigh */
    {"Left thigh", "Cuisse gauche", "Linker Obersch.", "Coscia sinistra", "Muslo izquierdo", "Coxa esquerda", "Lewe udo", "Левое бедро", "왼쪽 허벅지", "左太もも", "左大腿", "左大腿", "Sol uyluk"},
    /* FluidRightThigh */
    {"Right thigh", "Cuisse droite", "Rechter Obersch.", "Coscia destra", "Muslo derecho", "Coxa direita", "Prawe udo", "Правое бедро", "오른쪽 허벅지", "右太もも", "右大腿", "右大腿", "Sağ uyluk"},
    /* FluidLeftCalf */
    {"Left calf", "Mollet gauche", "Linke Wade", "Polpaccio sin.", "Pantorrilla izq.", "Panturrilha esq.", "Lewa łydka", "Левая голень", "왼쪽 종아리", "左ふくらはぎ", "左小腿", "左小腿", "Sol baldır"},
    /* FluidRightCalf */
    {"Right calf", "Mollet droit", "Rechte Wade", "Polpaccio des.", "Pantorrilla der.", "Panturrilha dir.", "Prawa łydka", "Правая голень", "오른쪽 종아리", "右ふくらはぎ", "右小腿", "右小腿", "Sağ baldır"},

    // --- Part 1 ---
    /* PhoneRename */
    {"Rename Contact",
     "Renommer le contact",
     "Kontakt umbenennen",
     "Rinomina contatto",
     "Renombrar contacto",
     "Renomear contato",
     "Zmień nazwę kontaktu",
     "Переименовать контакт",
     "연락처 이름 변경",
     "連絡先名を変更",
     "重命名联系人",
     "重新命名聯絡人",
     "Kişiyi yeniden adlandır"},
    /* MsgContactRenamedFmt */
    {"Renamed contact: %s",
     "Contact renommé : %s",
     "Kontakt umbenannt: %s",
     "Contatto rinominato: %s",
     "Contacto renombrado: %s",
     "Contato renomeado: %s",
     "Zmieniono nazwę: %s",
     "Контакт переименован: %s",
     "연락처 이름 변경됨: %s",
     "連絡先名を変更しました: %s",
     "已重命名联系人：%s",
     "已重新命名聯絡人：%s",
     "Kişi yeniden adlandırıldı: %s"},
    /* StartDismissCompanion */
    {"Dismiss Companion",
     "Renvoyer le compagnon",
     "Begleiter entlassen",
     "Congeda compagno",
     "Despedir acompañante",
     "Dispensar acompanhante",
     "Odeślij towarzysza",
     "Отпустить спутника",
     "동료 돌려보내기",
     "同行者を解散",
     "解散同伴",
     "解散同伴",
     "Yoldaşlıktan çıkar"},
    /* ContactRenameTitle */
    {"Rename Contact",
     "Renommer le contact",
     "Kontakt umbenennen",
     "Rinomina contatto",
     "Renombrar contacto",
     "Renomear contato",
     "Zmień nazwę kontaktu",
     "Переименование контакта",
     "연락처 이름 변경",
     "連絡先名の変更",
     "重命名联系人",
     "重新命名聯絡人",
     "Kişiyi Yeniden Adlandır"},
    /* ContactRenameFooter */
    {"[Type] Name   [Enter] Save   [Esc] Cancel",
     "[Taper] Nom   [Entrée] Sauver   [Échap] Annuler",
     "[Tippen] Name   [Enter] Speichern   [Esc] Abbrechen",
     "[Scrivi] Nome   [Invio] Salva   [Esc] Annulla",
     "[Escribir] Nombre   [Enter] Guardar   [Esc] Cancelar",
     "[Digitar] Nome   [Enter] Salvar   [Esc] Cancelar",
     "[Wpisz] Nazwa   [Enter] Zapisz   [Esc] Anuluj",
     "[Ввод] Имя   [Enter] Сохранить   [Esc] Отмена",
     "[입력] 이름   [Enter] 저장   [Esc] 취소",
     "[入力] 名前   [Enter] 保存   [Esc] キャンセル",
     "[输入] 名称   [Enter] 保存   [Esc] 取消",
     "[輸入] 名稱   [Enter] 儲存   [Esc] 取消",
     "[Yaz] Ad   [Enter] Kaydet   [Esc] İptal"},
    /* AlignSaveOffset */
    {"Save Anchor Offset",
     "Sauver décalage ancre",
     "Anker-Versatz speichern",
     "Salva offset ancoraggio",
     "Guardar desfase de ancla",
     "Salvar deslocamento",
     "Zapisz przesunięcie",
     "Сохранить сдвиг опоры",
     "앵커 오프셋 저장",
     "アンカー位置を保存",
     "保存锚点偏移",
     "儲存錨點偏移",
     "Sabitleme Kaymasını Kaydet"},
    /* AlignResetOffset */
    {"Reset Anchor Offset",
     "Réinitialiser décalage",
     "Anker-Versatz zurücksetzen",
     "Ripristina offset",
     "Restablecer desfase",
     "Redefinir deslocamento",
     "Resetuj przesunięcie",
     "Сбросить сдвиг опоры",
     "앵커 오프셋 초기화",
     "アンカー位置をリセット",
     "重置锚点偏移",
     "重設錨點偏移",
     "Sabitleme Kaymasını Sıfırla"},
    /* MsgAnchorOffsetSaved */
    {"Furniture/wall anchor offset saved",
     "Décalage meuble/mur enregistré",
     "Möbel-/Wand-Versatz gespeichert",
     "Offset mobile/parete salvato",
     "Desfase de mueble/pared guardado",
     "Deslocamento de móvel/parede salvo",
     "Zapisano przesunięcie mebla/ściany",
     "Сдвиг мебели/стены сохранён",
     "가구/벽 오프셋 저장됨",
     "家具・壁のオフセットを保存しました",
     "已保存家具/墙体偏移",
     "已儲存家具/牆面偏移",
     "Mobilya/duvar kayması kaydedildi"},
    /* MsgAnchorOffsetReset */
    {"Furniture/wall anchor offset reset",
     "Décalage meuble/mur réinitialisé",
     "Möbel-/Wand-Versatz zurückgesetzt",
     "Offset mobile/parete ripristinato",
     "Desfase de mueble/pared restablecido",
     "Deslocamento de móvel/parede redefinido",
     "Zresetowano przesunięcie mebla/ściany",
     "Сдвиг мебели/стены сброшен",
     "가구/벽 오프셋 초기화됨",
     "家具・壁のオフセットをリセットしました",
     "已重置家具/墙体偏移",
     "已重設家具/牆面偏移",
     "Mobilya/duvar kayması sıfırlandı"},
    /* KbMarkTarget */
    {"Mark Target NPC",
     "Marquer PNJ cible",
     "Ziel-NPC markieren",
     "Seleziona PNG bersaglio",
     "Marcar PNJ objetivo",
     "Marcar NPC alvo",
     "Oznacz docelowego NPC",
     "Выбрать целевого NPC",
     "대상 NPC 지정",
     "対象NPCをマーク",
     "标记目标NPC",
     "標記目標NPC",
     "Hedef NPC İşaretle"},
    /* MsgTargetMarkedFmt */
    {"Target NPC locked: %s (%.1fm)",
     "PNJ cible verrouillé : %s (%.1fm)",
     "Ziel-NPC fixiert: %s (%.1fm)",
     "PNG bersaglio bloccato: %s (%.1fm)",
     "PNJ objetivo fijado: %s (%.1fm)",
     "NPC alvo fixado: %s (%.1fm)",
     "Zablokowano NPC: %s (%.1fm)",
     "Выбран целевой NPC: %s (%.1fм)",
     "대상 NPC 고정됨: %s (%.1fm)",
     "対象NPCをロック: %s (%.1fm)",
     "已锁定目标NPC：%s (%.1f米)",
     "已鎖定目標NPC：%s (%.1f米)",
     "Hedef NPC kilitlendi: %s (%.1fm)"},
    /* MsgTargetCleared */
    {"Target NPC lock cleared",
     "Verrouillage PNJ effacé",
     "Ziel-NPC-Markierung aufgehoben",
     "Selezione PNG rimossa",
     "Selección de PNJ borrada",
     "Marcação de NPC removida",
     "Usunięto oznaczenie NPC",
     "Выбор целевого NPC сброшен",
     "대상 NPC 지정 해제됨",
     "対象NPCのロックを解除しました",
     "已清除目标NPC锁定",
     "已清除目標NPC鎖定",
     "Hedef NPC kilidi kaldırıldı"},
    /* MsgTargetNoneFound */
    {"No adult NPC in view to mark",
     "Aucun PNJ adulte en vue",
     "Kein erwachsener NPC im Blickfeld",
     "Nessun PNG adulto in vista",
     "Ningún PNJ adulto a la vista",
     "Nenhum NPC adulto à vista",
     "Brak dorosłego NPC w polu widzenia",
     "В поле зрения нет подходящего NPC",
     "시야에 지정할 성인 NPC가 없습니다",
     "視界に対象NPCが見つかりません",
     "视野内没有可标记的成年NPC",
     "視野內沒有可標記的成年NPC",
     "Görüş alanında işaretlenecek NPC yok"},
    /* SetLockGameControls */
    {"Lock Game Controls in Scene",
     "Verrouiller contrôles en scène",
     "Spielsteuerung in Szene sperren",
     "Blocca controlli in scena",
     "Bloquear controles en escena",
     "Bloquear controles na cena",
     "Blokuj sterowanie gry w scenie",
     "Блокировать управление игрой в сцене",
     "장면 중 게임 조작 잠금",
     "シーン中のゲーム操作を無効化",
     "场景中锁定游戏操作",
     "場景中鎖定遊戲操作",
     "Sahnede Oyun Kontrollerini Kilitle"},
    // --- Part 2 ---
    /* ActorsRowPenisLen */
    {"Penis Length", "Longueur pénis", "Penislänge", "Lunghezza pene", "Largo del pene", "Comp. do pênis", "Długość penisa", "Длина пениса", "음경 길이", "陰茎の長さ", "阴茎长度", "陰莖長度", "Penis Uzunluğu"},
    /* ActorsRowPenisGirth */
    {"Penis Girth", "Épaisseur pénis", "Penisumfang", "Spessore pene", "Grosor del pene", "Grossura pênis", "Grubość penisa", "Толщина пениса", "음경 굵기", "陰茎の太さ", "阴茎粗细", "陰莖粗細", "Penis Kalınlığı"},
    /* ActorsPenisGlobalFmt */
    {"◄ Global (%.2fx) ►", "◄ Global (%.2fx) ►", "◄ Global (%.2fx) ►", "◄ Globale (%.2fx) ►", "◄ Global (%.2fx) ►", "◄ Global (%.2fx) ►", "◄ Globalnie (%.2fx) ►", "◄ Общ. (%.2fx) ►", "◄ 전역 (%.2fx) ►", "◄ 全体 (%.2fx) ►", "◄ 全局 (%.2fx) ►", "◄ 全域 (%.2fx) ►", "◄ Genel (%.2fx) ►"},
    /* ActorsPenisCustomFmt */
    {"◄ %.2fx ► [Del: Global]", "◄ %.2fx ► [Suppr: Glob.]", "◄ %.2fx ► [Entf: Glob.]", "◄ %.2fx ► [Canc: Glob.]", "◄ %.2fx ► [Supr: Glob.]", "◄ %.2fx ► [Del: Global]", "◄ %.2fx ► [Del: Global]", "◄ %.2fx ► [Del: Общ.]", "◄ %.2fx ► [Del: 전역]", "◄ %.2fx ► [Del: 全体]", "◄ %.2fx ► [Del: 全局]", "◄ %.2fx ► [Del: 全域]", "◄ %.2fx ► [Del: Genel]"},
    /* ActorsDescPenisLen */
    {"Per-actor penis length override (0.50x..2.00x). Enter/Del resets to global setting.", "Longueur individuelle du pénis (0.50x..2.00x). Entrée/Suppr réinitialise au réglage global.", "Individuelle Penislänge für diesen Akteur (0.50x..2.00x). Enter/Entf = global.", "Lunghezza pene individuale (0.50x..2.00x). Invio/Canc ripristina il valore globale.", "Largo de pene individual (0.50x..2.00x). Enter/Supr restablece al ajuste global.", "Comprimento individual do pênis (0.50x..2.00x). Enter/Del restaura o global.", "Indywidualna długość penisa aktora (0.50x..2.00x). Enter/Del resetuje do globalnej.", "Индивидуальная длина пениса актёра (0.50x..2.00x). Enter/Del — сброс к общей настройке.", "배우별 음경 길이 재정의 (0.50x..2.00x). Enter/Del로 전역 설정 복원.", "アクター個別の陰茎の長さ倍率 (0.50x..2.00x)。Enter/Delで全体設定に戻します。", "单个角色的阴茎长度倍率 (0.50x..2.00x)。按 Enter/Del 恢复全局设置。", "單一角色的陰莖長度倍率 (0.50x..2.00x)。按 Enter/Del 恢復全域設定。", "Aktöre özel penis uzunluğu (0.50x..2.00x). Enter/Del ile genel ayara döner."},
    /* ActorsDescPenisGirth */
    {"Per-actor penis girth override (0.50x..2.00x). Enter/Del resets to global setting.", "Épaisseur individuelle du pénis (0.50x..2.00x). Entrée/Suppr réinitialise au réglage global.", "Individueller Penisumfang für diesen Akteur (0.50x..2.00x). Enter/Entf = global.", "Spessore pene individuale (0.50x..2.00x). Invio/Canc ripristina il valore globale.", "Grosor de pene individual (0.50x..2.00x). Enter/Supr restablece al ajuste global.", "Grossura individual do pênis (0.50x..2.00x). Enter/Del restaura o global.", "Indywidualna grubość penisa aktora (0.50x..2.00x). Enter/Del resetuje do globalnej.", "Индивидуальная толщина пениса актёра (0.50x..2.00x). Enter/Del — сброс к общей настройке.", "배우별 음경 굵기 재정의 (0.50x..2.00x). Enter/Del로 전역 설정 복원.", "アクター個別の陰茎の太さ倍率 (0.50x..2.00x)。Enter/Delで全体設定に戻します。", "单个角色的阴茎粗细倍率 (0.50x..2.00x)。按 Enter/Del 恢复全局设置。", "單一角色的陰莖粗細倍率 (0.50x..2.00x)。按 Enter/Del 恢復全域設定。", "Aktöre özel penis kalınlığı (0.50x..2.00x). Enter/Del ile genel ayara döner."},
    /* CatFavorites */
    {"★ Fav", "★ Fav", "★ Fav", "★ Pref", "★ Fav", "★ Fav", "★ Ulub", "★ Избр.", "★ 즐겨찾기", "★ お気", "★ 收藏", "★ 收藏", "★ Fav"},
    /* SceneFavoriteAdd */
    {"Add to Favorites", "Ajouter aux favoris", "Zu Favoriten", "Aggiungi ai preferiti", "Añadir a favoritos", "Adicionar aos fav.", "Dodaj do ulubionych", "В избранное", "즐겨찾기 추가", "お気に入りに追加", "添加到收藏", "加入收藏", "Favorilere Ekle"},
    /* SceneFavoriteRemove */
    {"Remove Favorite", "Retirer des favoris", "Aus Favoriten", "Rimuovi dai preferiti", "Quitar de favoritos", "Remover dos fav.", "Usuń z ulubionych", "Убрать из избр.", "즐겨찾기 제거", "お気に入りから削除", "取消收藏", "移除收藏", "Favorilerden Çıkar"},
    /* MsgFavoriteAddedFmt */
    {"★ Added to Favorites: %s", "★ Ajouté aux favoris : %s", "★ Zu Favoriten hinzugefügt: %s", "★ Aggiunto ai preferiti: %s", "★ Añadido a favoritos: %s", "★ Adicionado aos favoritos: %s", "★ Dodano do ulubionych: %s", "★ Добавлено в избранное: %s", "★ 즐겨찾기에 추가됨: %s", "★ お気に入りに追加: %s", "★ 已添加到收藏: %s", "★ 已加入收藏: %s", "★ Favorilere eklendi: %s"},
    /* MsgFavoriteRemovedFmt */
    {"Removed from Favorites: %s", "Retiré des favoris : %s", "Aus Favoriten entfernt: %s", "Rimosso dai preferiti: %s", "Eliminado de favoritos: %s", "Removido dos favoritos: %s", "Usunięto z ulubionych: %s", "Удалено из избранного: %s", "즐겨찾기에서 제거됨: %s", "お気に入りから削除: %s", "已从收藏移除: %s", "已從收藏移除: %s", "Favorilerden çıkarıldı: %s"},
    /* SearchEmptyFavorites */
    {"No favorite scenes yet — press V on any scene", "Aucun favori — appuyez sur V sur une scène", "Noch keine Favoriten — V bei einer Szene drücken", "Nessun preferito — premi V su una scena", "Sin favoritos aún — pulsa V en una escena", "Sem favoritos — pressione V em uma cena", "Brak ulubionych — naciśnij V na scenie", "В избранном пусто — нажмите V на любой сцене", "즐겨찾기가 없습니다 — 장면에서 V를 누르세요", "お気に入りがありません — シーンでVを押してください", "暂无收藏场景 — 在任意场景按 V 收藏", "尚無收藏場景 — 在任意場景按 V 收藏", "Henüz favori yok — herhangi bir sahnede V'ye basın"},
    /* SetHideWorldPrompts */
    {"Hide World Prompts in Scene", "Masquer invites du monde", "Welt-Hinweise ausblenden", "Nascondi avvisi mondo", "Ocultar avisos del mundo", "Ocultar avisos do mundo", "Ukryj podpowiedzi świata", "Скрывать подсказки мира", "장면 중 월드 프롬프트 숨김", "シーン中ワールド表示を隠す", "场景中隐藏世界交互提示", "場景中隱藏世界互動提示", "Sahnede Dünya İstemlerini Gizle"},
    /* SetKeepJewelry */
    {"Keep Jewelry on Undress", "Garder les bijoux", "Schmuck behalten", "Mantieni i gioielli", "Conservar joyas", "Manter joias", "Zostaw biżuterię", "Оставлять украшения", "탈의 시 장신구 유지", "脱衣時に装飾品を維持", "脱衣时保留饰品", "脫衣時保留飾品", "Soyunurken Takıları Koru"},
    /* StartFreeroamUndress */
    {"Undress Nearest NPC", "Déshabiller PNJ proche", "Nächsten NPC ausziehen", "Spoglia PNG vicino", "Desvestir PNJ cercano", "Despir NPC próximo", "Rozbierz najbliższego NPC", "Раздеть ближайшего NPC", "가까운 NPC 탈의", "最寄りのNPCを脱がす", "脱去最近NPC的衣物", "脫去最近NPC的衣物", "En Yakın NPC'yi Soy"},
    /* StartFreeroamRedress */
    {"Redress Nearest NPC", "Rhabiller PNJ proche", "Nächsten NPC anziehen", "Rivesti PNG vicino", "Vestir PNJ cercano", "Vestir NPC próximo", "Ubierz najbliższego NPC", "Одеть ближайшего NPC", "가까운 NPC 착의", "最寄りのNPCを着せる", "为最近NPC穿回衣物", "為最近NPC穿回衣物", "En Yakın NPC'yi Giydir"},
    /* MsgFreeroamUndressed */
    {"Freeroam: nearest NPC undressed", "Libre : PNJ proche déshabillé", "Freeroam: Nächster NPC ausgezogen", "Freeroam: PNG vicino spogliato", "Libre: PNJ cercano desvestido", "Livre: NPC próximo despido", "Swobodna gra: rozebrano NPC", "Свободный режим: ближайший NPC раздет", "자유 모드: 가까운 NPC 탈의 완료", "フリーローム: 最寄りのNPCを脱衣", "自由模式：已脱去最近NPC衣物", "自由模式：已脫去最近NPC衣物", "Serbest mod: en yakın NPC soyuldu"},
    /* MsgFreeroamRedressed */
    {"Freeroam: nearest NPC redressed", "Libre : PNJ proche rhabillé", "Freeroam: Nächster NPC angezogen", "Freeroam: PNG vicino rivestito", "Libre: PNJ cercano vestido", "Livre: NPC próximo vestido", "Swobodna gra: ubrano NPC", "Свободный режим: ближайший NPC одет", "자유 모드: 가까운 NPC 착의 완료", "フリーローム: 最寄りのNPCを着衣", "自由模式：已为最近NPC穿回衣物", "自由模式：已為最近NPC穿回衣物", "Serbest mod: en yakın NPC giydirildi"},
    /* MsgFreeroamNoNpc */
    {"No eligible adult NPC within 6m", "Aucun PNJ adulte éligible à moins de 6 m", "Kein passender erwachsener NPC im 6m-Umkreis", "Nessun PNG adulto idoneo entro 6 m", "Ningún PNJ adulto elegible a menos de 6 m", "Nenhum NPC adulto elegível em 6 m", "Brak dorosłego NPC w promieniu 6 m", "Нет подходящего взрослого NPC в пределах 6 м", "6m 이내에 대상 성인 NPC가 없습니다", "6m以内に対象の成人NPCがいません", "6米内没有符合条件的成年NPC", "6公尺內沒有符合條件的成年NPC", "6m içinde uygun yetişkin NPC yok"},
    /* ScenePlaybackMult */
    {"Anim Speed Multiplier", "Multiplicateur vitesse", "Tempo-Multiplikator", "Moltiplicatore velocità", "Multiplicador velocidad", "Multiplicador veloc.", "Mnożnik tempa animacji", "Множитель скорости", "애니메이션 속도 배율", "再生速度倍率", "动画速度倍率", "動畫速度倍率", "Animasyon Hız Çarpanı"},
    /* SetPlaybackSpeedMult */
    {"Animation Speed Multiplier", "Vitesse d'animation (x)", "Animationsgeschwindigkeit", "Velocità animazione (x)", "Velocidad de animación", "Velocidade da animação", "Mnożnik szybkości anim.", "Множитель скорости аним.", "애니메이션 재생 속도 배율", "アニメーション再生速度倍率", "动画播放速度倍率", "動畫播放速度倍率", "Animasyon Oynatma Hızı"},
    /* GrpAll */
    {"All", "Toutes", "Alle", "Tutte", "Todas", "Todas", "Wszystkie", "Все", "전체", "すべて", "全部", "全部", "Tümü"},
    /* GrpForeplayM */
    {"Foreplay (M)", "Prél. (H)", "Vorspiel (M)", "Prelim. (U)", "Prelim. (H)", "Prelim. (M)", "Gra wst. (M)", "Прелюдия (М)", "전희 (남)", "前戯(男受)", "前戏(男)", "前戲(男)", "Ön Sevişme (E)"},
    /* GrpForeplayF */
    {"Foreplay (F)", "Prél. (F)", "Vorspiel (W)", "Prelim. (D)", "Prelim. (M)", "Prelim. (F)", "Gra wst. (K)", "Прелюдия (Ж)", "전희 (여)", "前戯(女受)", "前戏(女)", "前戲(女)", "Ön Sevişme (K)"},
    /* GrpForeplayMutual */
    {"Foreplay (Mut)", "Prél. (Mut)", "Vorspiel (Geg)", "Prelim. (Mut)", "Prelim. (Mut)", "Prelim. (Mút)", "Gra wst. (Wsp)", "Прелюдия (Вз)", "전희 (상호)", "前戯(相互)", "前戏(互动)", "前戲(互動)", "Ön Sevişme (Ortak)"},
    /* GrpConsensual */
    {"Consensual", "Consentant", "Einvernehmlich", "Consensuale", "Consensual", "Consensual", "Konsensualne", "Нежный", "합의", "ソフト", "温柔", "溫柔", "Yumuşak"},
    /* GrpRough */
    {"Rough", "Brutal", "Hart", "Ruvido", "Rudo", "Intenso", "Ostre", "Жёсткий", "거친", "ハード", "激烈", "激烈", "Sert"},
    /* GrpVaginal */
    {"Vaginal", "Vaginal", "Vaginal", "Vaginale", "Vaginal", "Vaginal", "Waginalny", "Вагинальный", "질내", "正常/挿入", "阴道", "陰道", "Vajinal"},
    /* GrpAnal */
    {"Anal", "Anal", "Anal", "Anale", "Anal", "Anal", "Analny", "Анальный", "애널", "アナル", "肛交", "肛交", "Anal"},
    /* GrpMissionary */
    {"Missionary", "Missionnaire", "Missionar", "Missionario", "Misionero", "Missionário", "Misjonarz", "Миссионерская", "정상위", "正常位", "传教士", "傳教士", "Misyoner"},
    /* GrpDoggy */
    {"Doggy", "Levrette", "Doggy", "Pecorina", "Perrito", "De quatro", "Od tyłu", "Догги", "후배위", "後背位", "后入", "後入", "Arkadan"},
    /* GrpCowgirl */
    {"Cowgirl", "Cavalière", "Reiter", "Smorzacandela", "Vaquera", "Cavalgada", "Na jeźdźca", "Наездница", "기승위", "騎乗位", "女上位", "女上位", "Kovboy"},
    /* GrpRevCowgirl */
    {"Rev. Cowgirl", "Cav. inversée", "Umgek. Reiter", "Smorz. inv.", "Vaq. inv.", "Cav. inv.", "Odwr. jeździec", "Обр. наездница", "역기승위", "背面騎乗位", "反向女上", "反向女上", "Ters Kovboy"},
    /* GrpStanding */
    {"Standing", "Debout", "Stehend", "In piedi", "De pie", "Em pé", "Na stojąco", "Стоя", "입위", "立ちバック", "站姿", "站姿", "Ayakta"},
    /* GrpOral */
    {"Oral", "Oral", "Oral", "Orale", "Oral", "Oral", "Oralny", "Оральный", "오럴", "オーラル", "口交", "口交", "Oral"},
    /* Grp69 */
    {"69", "69", "69", "69", "69", "69", "69", "69", "69", "69", "69", "69", "69"},
    /* GrpManual */
    {"Manual", "Manuel", "Manuell", "Manuale", "Manual", "Manual", "Manualny", "Руками", "수음", "手コキ等", "手部", "手部", "Elle"},
    /* SearchFilterGroupPrefix */
    {"[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]", "[G]"},
    /* MsgRandomGroupPickedFmt */
    {"Random (%s): %s", "Aléatoire (%s) : %s", "Zufall (%s): %s", "Casuale (%s): %s", "Aleatorio (%s): %s", "Aleatório (%s): %s", "Losowa (%s): %s", "Случайная (%s): %s", "무작위 (%s): %s", "ランダム (%s): %s", "随机 (%s): %s", "隨機 (%s): %s", "Rastgele (%s): %s"},
    /* MsgRandomGroupEmptyFmt */
    {"No compatible scenes in group: %s", "Aucune scène compatible dans : %s", "Keine passende Szene in: %s", "Nessuna scena compatibile in: %s", "Sin escenas compatibles en: %s", "Nenhuma cena compatível em: %s", "Brak pasujących scen w: %s", "Нет подходящих сцен в группе: %s", "그룹에 호환 장면 없음: %s", "グループに適合シーンなし: %s", "该分组无兼容场景: %s", "該分組無相容場景: %s", "Grupta uyumlu sahne yok: %s"},
    /* SetCumDripDuration */
    {"Post-Orgasm Drip Duration", "Durée goutte post-orgasme", "Nachtropfdauer (Orgasmus)", "Durata gocce post-orgasmo", "Duración goteo post-orgasmo", "Duração gotej. pós-orgasmo", "Czas kapania po orgazmie", "Длит. капель после оргазма", "절정 후 액체 흐름 시간", "絶頂後の滴り時間", "高潮后滴落持续时间", "高潮後滴落持續時間", "Orgazm Sonrası Damlama"},
};

static_assert(sizeof(kTable) / sizeof(kTable[0]) == kStrCount, "kTable row count mismatch");

// Primary O(1) lookup
inline const char* tr(Str id) {
    const size_t sIdx = static_cast<size_t>(id);
    if (sIdx >= kStrCount) return "";
    const size_t lIdx = static_cast<size_t>(getLang());
    const char* res = kTable[sIdx][lIdx < kLangCount ? lIdx : 0u];
    return (res && *res) ? res : kTable[sIdx][0u];
}

// Formats the Language setting value for SETTINGS_MENU (e.g. "◄ Auto (Русский) ►" or "◄ English ►")
inline void formatLanguageSettingValue(const char* cfgCode, char* outBuf, size_t outSize) {
    if (!outBuf || outSize == 0) return;
    const int opt = configCodeToOptionIndex(cfgCode);
    if (opt == 0) {
        std::snprintf(outBuf, outSize, "◄ %s (%s) ►",
                      tr(Str::LangAuto), langNativeName(getDetectedLang()));
    } else {
        std::snprintf(outBuf, outSize, "◄ %s ►",
                      langNativeName(static_cast<Lang>(opt - 1)));
    }
}

// Translates canonical furniture type ("bed", "bench", "chair", "table", "wall") to active language.
// Returns raw unchanged if unknown, or "" if empty/"none"/"ground".
inline const char* translateFurnitureType(const char* rawType) {
    if (!rawType || !*rawType) return "";
    if (_stricmp(rawType, "none") == 0 || _stricmp(rawType, "ground") == 0) return "";
    if (_stricmp(rawType, "bed") == 0 || _stricmp(rawType, "doublebed") == 0 ||
        _stricmp(rawType, "singlebed") == 0 || _stricmp(rawType, "bedroll") == 0) {
        return tr(Str::FurnBed);
    }
    if (_stricmp(rawType, "bench") == 0) return tr(Str::FurnBench);
    if (_stricmp(rawType, "chair") == 0) return tr(Str::FurnChair);
    if (_stricmp(rawType, "table") == 0 || _stricmp(rawType, "alchemytable") == 0 ||
        _stricmp(rawType, "enchantingtable") == 0) {
        return tr(Str::FurnTable);
    }
    if (_stricmp(rawType, "wall") == 0) return tr(Str::FurnWall);
    return rawType;
}

// Translates common English scene navigation transition labels (case-insensitive, trimmed).
// Returns `raw` unchanged for unique / custom scene descriptions.
inline const char* translateNavLabel(const char* raw) {
    if (!raw || !*raw) return raw ? raw : "";

    // Trim leading/trailing ASCII whitespace into a small stack buffer (zero heap allocs)
    const char* s = raw;
    while (*s && std::isspace(static_cast<unsigned char>(*s))) ++s;
    const char* e = s + std::strlen(s);
    while (e > s && std::isspace(static_cast<unsigned char>(*(e - 1)))) --e;
    const size_t len = static_cast<size_t>(e - s);
    if (len == 0 || len >= 40) return raw;

    char low[40];
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        low[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
    }
    low[len] = '\0';

    struct NavMapEntry {
        const char* key;
        Str         strId;
    };
    static constexpr NavMapEntry kNavMap[] = {
        {"return",          Str::NavReturn},
        {"return...",       Str::NavReturn},
        {"back",            Str::NavBack},
        {"go back",         Str::NavBack},
        {"next",            Str::NavNext},
        {"next(climax)",    Str::NavNextClimax},
        {"next (climax)",   Str::NavNextClimax},
        {"switch bed side", Str::NavSwitchBedSide},
        {"exit",            Str::NavExit},
        {"continue",        Str::NavContinue},
        {"keep going",      Str::NavContinue},
        {"finish",          Str::NavFinish},
        {"stop",            Str::NavStop},
        {"undress",         Str::NavUndress},
        {"climax",          Str::NavClimax},
        {"pullout",         Str::NavPullout},
        {"pull out",        Str::NavPullout},
        {"idle",            Str::NavIdle},
        {"regular",         Str::NavRegular},
        {"stand up",        Str::NavStandUp},
        {"sit down",        Str::NavSitDown},
        {"lie down",        Str::NavLieDown},
        {"turn around",     Str::NavTurnAround},
        {"switch positions",Str::NavSwitchPos},
        {"approach",        Str::NavApproach},
        {"undressing menu", Str::NavUndressingMenu},
        {"bathing menu",    Str::NavBathingMenu},
    };

    for (const NavMapEntry& entry : kNavMap) {
        if (std::strcmp(low, entry.key) == 0) {
            return tr(entry.strId);
        }
    }
    return raw;
}

// Plain-language 1-line explanation for the currently highlighted setting in SETTINGS_MENU.
inline const char* settingDesc(Str id) {
    const bool ru = (getLang() == Lang::RU);
    switch (id) {
        case Str::SetContactIK:
            return ru ? "Подтягивает кисти и пальцы к телу партнёра, чтобы руки не висели в воздухе."
                      : "Pulls hands and fingers onto the partner's body so they don't float.";
        case Str::SetHeadIK:
            return ru ? "Плавно доворачивает голову и шею актёров в сторону партнёра."
                      : "Gently turns actors' head and neck toward their partner.";
        case Str::SetLegIK:
            return ru ? "Фиксирует ступни на полу в стоячих позах, убирая скольжение."
                      : "Plants feet onto the floor in standing poses to prevent sliding.";
        case Str::SetBodyPhysics:
            return ru ? "Реалистичная физика груди, ягодиц, живота и мошонки при движении."
                      : "Real-time breast, glute, belly, and scrotum physics during motion.";
        case Str::SetPPA:
            return ru ? "Плавная эрекция по возбуждению, инерция при толчках и пульсация на оргазме."
                      : "Arousal-driven erection, thrust inertia, and climax throbbing.";
        case Str::SetPPAStrength:
            return ru ? "Множитель амплитуды инерции и пульсации пениса (0 = выкл, 1 = норма)."
                      : "Multiplier for penis inertia and climax pulse strength (1.0 = normal).";
        case Str::SetBreathingSpasms:
            return ru ? "Живое движение груди/живота от дыхания и мелкая дрожь тела при оргазме."
                      : "Chest/belly breathing motion and subtle body tremors during climax.";
        case Str::SetHairBaldFix:
            return ru ? "Убирает просвечивание скальпа (лысину) у длинных волос при наклоне головы."
                      : "Prevents strand-hair scalp baldness when the head tilts back.";
        case Str::SetPenetrationAim:
            return ru ? "Автоматически выравнивает направление контакта и не даёт выходить через живот."
                      : "Aligns penetration aim automatically and blocks belly clipping.";
        case Str::SetAutoScaleActors:
            return ru ? "Подгоняет рост партнёров друг под друга, чтобы позы сходились точно."
                      : "Adjusts partner height so poses align cleanly.";
        case Str::SetMaxPartnerScale:
            return ru ? "Максимально допустимое изменение роста партнёра при авто-подгонке."
                      : "Maximum allowed partner height scaling during auto-alignment.";
        case Str::SetPartialUndress:
            return ru ? "Снимает только нужную для текущей позы одежду (верх или низ), а не всё сразу."
                      : "Removes only clothes needed for the current pose instead of everything.";
        case Str::SetApplyAnatomy:
            return ru ? "Включает соски и гениталии при раздевании и спавне."
                      : "Applies nipples and genitals when undressed.";
        case Str::SetExcDecayRate:
            return ru ? "Как быстро падает шкала возбуждения в паузах и спокойных позах."
                      : "How fast excitement drops during pauses or idle poses.";
        case Str::SetPostOrgasmExc:
            return ru ? "До какого процента опустится шкала возбуждения после оргазма."
                      : "Excitement percentage remaining after an orgasm finishes.";
        case Str::SetAutoClimaxAnims:
            return ru ? "Автоматически переключает на специальную анимацию кульминации при 100%."
                      : "Automatically switches to a climax animation at 100% excitement.";
        case Str::SetAfterglow:
            return ru ? "7.5 сек расслабленной мимики и спокойного дыхания сразу после оргазма."
                      : "7.5s of relaxed facial mood and soft breathing after climax.";
        case Str::SetClimaxAhegao:
            return ru ? "Закатывание глаз вверх и приоткрытый рот на пике оргазма."
                      : "Upward eye-roll and open-mouth expression at orgasm peak.";
        case Str::SetEdging:
            return ru ? "Останавливает шкалу на 96% без авто-оргазма; кончить вручную — клавишей [P]."
                      : "Holds excitement at 96% without auto-orgasm; press [P] for manual climax.";
        case Str::SetClimaxSlowMo:
            return ru ? "Плавное кинематографичное замедление анимации на пике оргазма."
                      : "Subtle cinematic animation slow-motion during climax peak.";
        case Str::SetAutoSpeedControl:
            return ru ? "Автоматически повышает скорость сцены по фазам возбуждения до климакса (отключается в текущей сцене, если переключить вручную)."
                      : "Automatically ramps scene speed across excitement phases up to climax (disabled for the current scene if you change speed manually).";
        case Str::SetAutoNextStage:
            return ru ? "Автоматически переходит к следующей стадии по ссылке Next после завершения текущей анимации (ручные Next/Back сохраняются)."
                      : "Automatically follows the existing Next link when the current stage finishes playing (manual Next/Back controls remain active).";
        case Str::SetAutoNextLoops:
            return ru ? "Сколько полных циклов проигрывается текущая стадия перед автоматическим переходом на Next."
                      : "Number of full animation loops to play on the current stage before Auto-Next advances.";
        case Str::SetTransitionBlend:
            return ru ? "Длительность плавного смешивания поз (smoothstep SLERP) при переключении стадий (0.0с — мгновенно)."
                      : "Smoothstep pose crossfade duration when switching animation stages (0.0s = instant switch).";
        case Str::SetAutoPullout:
            return ru ? "В авто-режиме сам переходит на финиш снаружи перед оргазмом."
                      : "In Auto-Mode, automatically switches to a pullout finish near climax.";
        case Str::SetAutoPulloutThresh:
            return ru ? "Процент возбуждения, на котором авто-режим запускает финиш снаружи."
                      : "Excitement percentage that triggers automatic pullout in Auto-Mode.";
        case Str::SetAutoForeplayThresh:
            return ru ? "Уровень возбуждения, после которого авто-режим переходит от прелюдии к сексу."
                      : "Excitement threshold where Auto-Mode moves from foreplay to sex.";
        case Str::SetStrokeFoley:
            return ru ? "Синхронные звуки ритма и шлепков кожи в такт анимации."
                      : "Rhythm-synced skin contact and slap sound effects.";
        case Str::SetUseNativeMood:
            return ru ? "Использует встроенные игровые эмоции лица GTA поверх процедурной мимики."
                      : "Layers GTA's built-in facial moods underneath procedural expressions.";
        case Str::SetAutoEyeContact:
            return ru ? "Актёры сами смотрят друг другу в глаза (и в камеру в режиме POV)."
                      : "Actors automatically make eye contact (and look at you in POV).";
        case Str::SetVoicePackFemale:
            return ru ? "Выбор женского голосового пака (папки в OStimGTA\\sounds\\voices\\<Имя>)."
                      : "Select female voice addon pack (drop WAV folders into OStimGTA\\sounds\\voices\\<Name>).";
        case Str::SetVoicePackMale:
            return ru ? "Выбор мужского голосового пака (папки в OStimGTA\\sounds\\voices\\<Имя>)."
                      : "Select male voice addon pack (drop WAV folders into OStimGTA\\sounds\\voices\\<Name>).";
        case Str::SetFemaleVoiceVolume:
            return ru ? "Общая громкость женских голосов (перекрывается индивидуальной настройкой в «Персонажи сцены»)."
                      : "Global female voice volume (overridden by per-actor volume in Scene Characters).";
        case Str::SetMaleVoiceVolume:
            return ru ? "Общая громкость мужских голосов (перекрывается индивидуальной настройкой в «Персонажи сцены»)."
                      : "Global male voice volume (overridden by per-actor volume in Scene Characters).";
        case Str::SetAudioLipSync:
            return ru ? "Синхронизирует движение челюсти и губ актёров с реальной звуковой волной голоса."
                      : "Syncs actor jaw and lip movement in real time to the playing vocal audio waveform.";
        case Str::SetLipSyncStrength:
            return ru ? "Множитель амплитуды открытия рта и артикуляции губ при аудио-липсинке."
                      : "Multiplier for mouth opening and lip articulation driven by vocal audio lip-sync.";
        case Str::SetFreeCamOrbit:
            return ru ? "Свободная камера крутится вокруг сцены вместо свободного полёта (Tab — перекл.)."
                      : "FreeCam orbits around the scene instead of free-fly (Tab toggles).";
        case Str::SetCineAutoStart:
            return ru ? "Сразу включает режим кинокамеры (Director) при старте сцены вместо POV."
                      : "Starts scenes directly in Cinematic Director mode instead of POV.";
        case Str::SetCineCutInterval:
            return ru ? "Через сколько секунд кинокамера сама меняет ракурс (вручную — Tab)."
                      : "Seconds between automatic Director shot cuts (manual cut: Tab).";
        case Str::SetCineClimaxFocus:
            return ru ? "Мгновенно переключает кинокамеру на крупный план лица в момент оргазма."
                      : "Cuts straight to a hero face close-up when orgasm triggers.";
        case Str::SetCineHandheld:
            return ru ? "Сила лёгкого живого покачивания камеры, как при съёмке с рук."
                      : "Strength of subtle organic handheld camera sway.";
        case Str::SetCineWallAvoid:
            return ru ? "Подтягивает кинокамеру ближе, чтобы она не проваливалась сквозь стены."
                      : "Pulls the cinematic camera inward to avoid clipping through walls.";
        case Str::SetVsuMode:
            return ru ? "Поэтапное снятие слоёв одежды (верхняя -> бельё -> нагота) или режим Quickie (только низ)."
                      : "Progressive clothing layers (Outerwear -> Underwear -> Nude) or Bottom-Only Quickie mode.";
        case Str::SetUndressAnim:
            return ru ? "Делает короткую паузу между снятием слоёв одежды вместо мгновенного переключения."
                      : "Spaces out VSU clothing layer removals smoothly instead of stripping all at once.";
        case Str::SetCumEffects:
            return ru ? "Направленные частицы в момент оргазма, синхронизированные с пульсацией PPA."
                      : "Directed particle bursts at climax synced to PPA throbbing pulses.";
        case Str::SetCumDecals:
            return ru ? "Контекстные следы на теле (лицо, грудь, живот, спина, бёдра) и полу; смываются в воде."
                      : "Context-aware body and floor stains; dry over time or wash off in water.";
        case Str::SetCumStrength:
            return ru ? "Интенсивность и масштаб эффектов и следов OCum (1.0x = норма)."
                      : "Scale and intensity multiplier for OCum particle jets and stains.";
        case Str::SetCumJetIntensity:
            return ru ? "Напор, скорость, дальность и объём баллистической струи OCum (1.0x = норма)."
                      : "Ballistic pressure, velocity, reach, and volume of OCum ejaculation jets.";
        case Str::SetCumSprayHeight:
            return ru ? "Направление струи ниже (−) или выше (+) естественного. 0° = как в оригинале."
                      : "Aims the spray lower (-) or higher (+) than the natural direction. 0 = original.";
        case Str::SetCumSpraySide:
            return ru ? "Направление струи влево (−) или вправо (+). 0° = прямо."
                      : "Aims the spray left (-) or right (+). 0 = straight ahead.";
        case Str::SetCumSprayWidth:
            return ru ? "Разброс направлений между выстрелами. 0° = узкая струя, 45° = максимально широкая."
                      : "Spreads bursts in different directions. 0 = narrow, 45 = widest.";
        case Str::SetCumColorRed:
            return ru ? "Доля красного в цвете. 100% = как в оригинале. Действует сразу."
                      : "Red share of the fluid colour. 100% = original. Changes at once.";
        case Str::SetCumColorGreen:
            return ru ? "Доля зелёного в цвете. 100% = как в оригинале. Действует сразу."
                      : "Green share of the fluid colour. 100% = original. Changes at once.";
        case Str::SetCumColorBlue:
            return ru ? "Доля синего в цвете. Меньше = кремовее. 100% = как в оригинале."
                      : "Blue share of the fluid colour. Lower = creamier. 100% = original.";
        case Str::SetCumOpacity:
            return ru ? "Меньше = прозрачнее, больше = плотнее. 100% = как в оригинале."
                      : "Lower = clearer, higher = more solid. 100% = original.";
        case Str::SetCumThickness:
            return ru ? "Насколько широкой и выпуклой выглядит жидкость. 100% = как в оригинале."
                      : "How wide, raised and rounded the fluid is. 100% = original.";
        case Str::SetCumViscosity:
            return ru ? "Больше = гуще: течёт медленнее, капает позже. 100% = как в оригинале."
                      : "Higher = thicker: runs slower and drips later. 100% = original.";
        case Str::SetCumSpurtCount:
            return ru ? "Количество выстрелов за оргазм (Авто = по силе OCum, или 1..15 вручную)."
                      : "Number of ejaculation spurts per climax (Auto = by OCum intensity, or 1..15).";
        case Str::SetCumDuration:
            return ru ? "Через сколько секунд следы высыхают сами (Никогда = не высыхают до воды/очистки; до 7200с)."
                      : "Seconds before stains dry naturally (Never = stay indefinitely until washed in water/cleaned; up to 7200s).";
        case Str::SetCumDripDuration:
            return ru ? "Сколько секунд после оргазма продолжается стекание/капание (Никогда = до воды/высыхания; до 7200с)."
                      : "Seconds post-orgasm dripping continues (Never = keeps dripping until washed/dried; up to 7200s).";
        case Str::SetSweat:
            return ru ? "Постепенный пот и влажный блеск кожи от возбуждения, темпа и усталости."
                      : "Progressive skin sweat and glossy wetness driven by excitement, tempo, and fatigue.";
        case Str::SetSweatStyle:
            return ru ? "Переключение стиля OSweat: Классика (влажные поры, по умолчанию) или Глянец (гладкий латекс/масло). Румянец, капли и подтёки работают в обоих режимах."
                      : "Switch OSweat surface style: Classic (dewy pore micro-relief, default) or Glossy (smooth oiled/latex clearcoat). Flush, droplets, and trickles work in both modes.";
        case Str::SetSweatStrength:
            return ru ? "Множитель скорости и силы появления пота и блеска кожи."
                      : "Multiplier for sweat buildup speed and wet specular sheen.";
        case Str::SetSweatDropsStrength:
            return ru ? "Интенсивность 3D-микрокапель пота и стекающих дорожек (0.0x = выкл; работает и в Классике, и в Глянце)."
                      : "Intensity of 3D sweat micro-beads and gravity trickles (0.0x = off; active in both Classic and Glossy styles).";
        case Str::SetSweatPoreScale:
            return ru ? "Масштаб микрорельефа пор кожи (0.0x = идеально гладкий блеск; работает и в Классике, и в Глянце)."
                      : "Scale of dermal pore micro-relief (0.0x = mirror-smooth sheen; active in both Classic and Glossy styles).";
        case Str::SetBlush:
            return ru ? "Живой румянец на щеках от возбуждения, усиливающийся на оргазме и в Afterglow."
                      : "Dynamic facial blush rising with arousal and peaking during climax & afterglow.";
        case Str::SetBlushStrength:
            return ru ? "Множитель насыщенности румянца лица."
                      : "Intensity multiplier for the dynamic facial blush overlay.";
        case Str::SetInflation:
            return ru ? "Плавное округление живота через нативные морфы CrExpressions при внутреннем финале."
                      : "Smooth native CrExpressions belly inflation on internal climaxes with gradual deflation.";
        case Str::SetInflationStrength:
            return ru ? "Амплитуда морфинга живота (складывается при повторных оргазмах)."
                      : "Amplitude of belly morph inflation (stacks gently across multiple climaxes).";
        case Str::SetInflationDuration:
            return ru ? "Время плавного возврата живота к исходной форме после оргазма (Никогда = держится до сброса; до 7200с)."
                      : "Seconds for belly inflation to deflate back to baseline (Never = stays full until reset/washed; up to 7200s).";
        case Str::SetHideWorldPrompts:
            return ru ? "Скрывает мировые подсказки взаимодействия (двери, транспорт, подборы) во время активной сцены OStim."
                      : "Hides world interaction prompts (doors, vehicles, pickups) while an OStim scene is active.";
        case Str::SetKeepJewelry:
            return ru ? "Сохраняет серьги, колье, браслеты, кольца и часы при раздевании актёров."
                      : "Preserves earrings, necklaces, bracelets, rings, and watches when undressing actors.";
        case Str::SetPlaybackSpeedMult:
            return ru ? "Плавный глобальный множитель скорости анимации в сцене (0.50x..2.50x)."
                      : "Smooth global multiplier for scene animation playback speed (0.50x..2.50x).";
        case Str::SetPenisLength:
            return ru ? "Множитель длины мужского пениса в сценах (0.50x..2.00x; сохраняется в INI)."
                      : "Male penis length multiplier in scenes (0.50x..2.00x; saved in INI).";
        case Str::SetPenisGirth:
            return ru ? "Множитель толщины (обхвата) мужского пениса в сценах (0.50x..2.00x; сохраняется в INI)."
                      : "Male penis thickness/girth multiplier in scenes (0.50x..2.00x; saved in INI).";
        case Str::SetGamepadEnabled:
            return ru ? "Включает/отключает встроенную поддержку геймпада (XInput / PlayStation через ViceHook)."
                      : "Enable or disable built-in controller support (XInput / PlayStation via ViceHook).";
        case Str::SetGamepadStickSens:
            return ru ? "Чувствительность правого стика в свободной камере и режиме от первого лица (POV)."
                      : "Right-stick look sensitivity in FreeCam and First-Person POV modes.";
        case Str::SetGamepadDeadzone:
            return ru ? "Множитель мёртвой зоны стиков (увеличьте, если стики слегка дрейфуют)."
                      : "Analog stick deadzone multiplier (increase slightly if your sticks drift).";
        case Str::SetGamepadInvertY:
            return ru ? "Инвертировать вертикальную ось правого стика в FreeCam и POV."
                      : "Invert right-stick vertical look axis in FreeCam and First-Person POV.";
        case Str::SetGamepadMenuChord:
            return ru ? "Комбинация кнопок для открытия меню OStim (удержание 1 с вне сцены запускает соло)."
                      : "Controller chord to open the OStim menu (hold 1s out of scene to start solo).";
        case Str::SetGamepadEndScene:
            return ru ? "Кнопка или комбинация для завершения активной сцены (Off = только через меню)."
                      : "Controller chord or hold to end the active scene (Off = end via menu only).";
        case Str::SetGamepadBindSpeed:
            return ru ? "Кнопки изменения скорости анимации (или шага кадра в стоп-кадре Фоторежима)."
                      : "Buttons for animation speed down/up (or frame stepping while PhotoMode is frozen).";
        case Str::SetGamepadBindAutoMode:
            return ru ? "Кнопка геймпада для включения/выключения Авто-режима во время сцены."
                      : "Controller button to toggle Auto-Mode during an active scene.";
        case Str::SetGamepadBindPullout:
            return ru ? "Кнопка геймпада для ручного оргазма / финала (Pullout) во время сцены."
                      : "Controller button to trigger Pullout / Climax during an active scene.";
        case Str::SetGamepadBindFreeCam:
            return ru ? "Кнопка геймпада для переключения свободной камеры (FreeCam) во время сцены."
                      : "Controller button to toggle FreeCam during an active scene.";
        case Str::SetGamepadBindCineCam:
            return ru ? "Кнопка геймпада для переключения кинокамеры Director и вида от первого лица (POV)."
                      : "Controller button to cycle Cinematic Director and First-Person POV camera.";
        case Str::SetGamepadBindSwapRoles:
            return ru ? "Кнопка геймпада для смены ролей актёров во время сцены."
                      : "Controller button to swap actor roles during an active scene.";
        case Str::SetGamepadBindSearchMenu:
            return ru ? "Кнопка геймпада для быстрого открытия браузера поиска сцен."
                      : "Controller button to open the Scene Search Browser during an active scene.";
        case Str::SetGamepadBindToggleHud:
            return ru ? "Кнопка геймпада для скрытия/показа HUD во время сцены (по умолчанию выкл.)."
                      : "Controller button to toggle the in-scene HUD overlay (Off by default).";
        case Str::SetSuppressWanted:
            return ru ? "Отключает розыск и реакцию полиции, пока активна сцена OStim (восстанавливается после выхода)."
                      : "Suppresses wanted stars and police response while an OStim scene is active (restored on exit).";
        case Str::SetLockGameControls:
            return ru ? "Блокирует телефон, оружие, удары и обычное движение во время активной сцены, сохраняя вращение камеры и FreeCam."
                      : "Blocks phone, weapons, combat, and normal movement during an active scene while keeping camera rotation and FreeCam working.";
        case Str::SetGamepadQuickAlign:
            return ru ? "Выравнивание стиками геймпада при закрытом меню OSD (VISF-стиль): Перекл. LB+R3 или Удерж. LB."
                      : "Adjust alignment with controller sticks while OSD menu is closed (VISF-style): Toggle LB+R3 or Hold LB.";
        case Str::SetShowNpcFocusPrompt:
            return ru ? "Показывать всплывающую подсказку OStim при наведении/фокусе на взрослого NPC."
                      : "Show the contextual OStim prompt badge when focusing/targeting an adult NPC.";
        case Str::SetShowInstantInvitePrompt:
            return ru ? "Нативная подсказка приглашения GTA VI в меню фокуса NPC (ПКМ / LT)."
                      : "Native GTA VI Instant Invite prompt inside the NPC focus menu (RMB / LT).";
        case Str::SetInstantInvitePromptAction:
            return ru ? "Нативная кнопка GTA VI для приглашения (обновляется сразу без перезапуска)."
                      : "Native GTA VI button for Instant Invite (updates live without restart).";
        case Str::SetEnablePhoneApp:
            return ru ? "Показывать приложение OStim Contacts на главном экране смартфона (применяется при следующем открытии телефона)."
                      : "Show the OStim Contacts app tile on the in-game smartphone home screen (takes effect next time you open the phone).";
        case Str::SetGamepadBindInstantInvite:
            return ru ? "Кнопка геймпада для быстрого приглашения NPC в спутники и сохранения в телефон OStim."
                      : "Controller button to Instant Invite a focused adult NPC as companion and save to OStim Phone.";
        case Str::SetLanguage:
            return ru ? "Язык интерфейса OStimGTA (Авто подстраивается под язык GTA VI)."
                      : "OStimGTA interface language (Auto matches GTA VI's language).";
        case Str::SetResetPosOnEnd:
            return ru ? "Возвращает актёров в исходные координаты мира после завершения сцены."
                      : "Returns actors to their original world positions when a scene ends.";
        case Str::SetBodyPhysStrength:
            return ru ? "Множитель амплитуды колебаний и гравитации мягких тканей тела (1.0x = норма)."
                      : "Multiplier for soft-tissue spring bounce and gravity sag (1.0x = normal).";
        case Str::SetNpcSearchRadius:
            return ru ? "Радиус поиска ближайших взрослых NPC при запуске 2P/3P сцен."
                      : "Search radius in meters for nearby adult NPCs when starting 2P/3P scenes.";
        case Str::SetFurnSearchRadius:
            return ru ? "Радиус сканирования подходящей мебели (кровати, диваны, стулья, стены)."
                      : "Search radius in meters when scanning for nearby beds, benches, chairs, and walls.";
        case Str::SetAutoUseFurniture:
            return ru ? "Автоматически привязывать новую сцену к ближайшей подходящей мебели."
                      : "Automatically snap newly started scenes onto the nearest compatible furniture.";
        case Str::SetAutoUndress:
            return ru ? "Автоматически снимает одежду актёров при переходе в интимные позы."
                      : "Automatically undresses actors when transitioning into intimate poses.";
        case Str::SetUndressAtStart:
            return ru ? "Раздевать участников сразу в момент запуска сцены."
                      : "Undress all participating actors immediately when a scene begins.";
        case Str::SetRedressOnEnd:
            return ru ? "Автоматически возвращает снятую одежду актёрам после завершения сцены."
                      : "Automatically restores removed clothing to actors when the scene ends.";
        case Str::SetNoDirt:
            return ru ? "Смывает уличную грязь и кровь с актёров в сцене (тату, макияж и пот сохраняются)."
                      : "Keeps actors clear of street dirt and blood during scenes (tattoos, makeup & sweat preserved).";
        case Str::SetMaleExcMult:
            return ru ? "Скорость набора возбуждения у мужских персонажей (0 = выкл, 1.0x = норма)."
                      : "Excitement buildup rate multiplier for male actors (0 = disabled, 1.0x = normal).";
        case Str::SetFemaleExcMult:
            return ru ? "Скорость набора возбуждения у женских персонажей (0 = выкл, 1.0x = норма)."
                      : "Excitement buildup rate multiplier for female actors (0 = disabled, 1.0x = normal).";
        case Str::SetClimaxDuration:
            return ru ? "Длительность фазы кульминации/оргазма в секундах."
                      : "Duration of the climax / orgasm peak phase in seconds.";
        case Str::SetEndOnPlayerOrgasm:
            return ru ? "Автоматически завершать сцену после оргазма игрока."
                      : "Automatically end the scene once the player reaches orgasm.";
        case Str::SetEndOnAllOrgasm:
            return ru ? "Автоматически завершать сцену, когда оргазма достигнут все участники."
                      : "Automatically end the scene after every actor has reached orgasm.";
        case Str::SetAutoModeDefault:
            return ru ? "Включать Авто-режим сразу при старте каждой новой сцены."
                      : "Start every new scene with Auto-Mode enabled by default.";
        case Str::SetAutoAnimDur:
            return ru ? "Средняя длительность одной анимации перед сменой позы в Авто-режиме."
                      : "Average duration in seconds before Auto-Mode switches to another pose.";
        case Str::SetAutoForeplayDur:
            return ru ? "Минимальная длительность этапа прелюдии в Авто-режиме."
                      : "Minimum duration of the foreplay phase in Auto-Mode.";
        case Str::SetEnableAudio:
            return ru ? "Включает голосовые стоны и звуки контакта OStim во время сцен."
                      : "Enables OStim vocal moans and contact sound effects during scenes.";
        case Str::SetAudioVolume:
            return ru ? "Общая мастер-громкость всех звуков OStimGTA."
                      : "Master volume multiplier for all OStimGTA audio.";
        case Str::SetMoanVolume:
            return ru ? "Громкость голосовых стонов и вздохов относительно мастер-громкости."
                      : "Volume level of vocal moans and breaths relative to master volume.";
        case Str::SetSfxVolume:
            return ru ? "Громкость звуковых эффектов контакта (шлепки, ритм, фоли)."
                      : "Volume level of contact sound effects and rhythm foley.";
        case Str::SetMoanInterval:
            return ru ? "Множитель паузы между стонами (меньше = чаще, больше = реже)."
                      : "Delay multiplier between vocal moans (lower = more frequent, higher = sparser).";
        case Str::SetEnableFacial:
            return ru ? "Включает живую процедурную мимику лица актёров в сценах."
                      : "Enables dynamic procedural facial expressions during scenes.";
        case Str::SetFacialIntensity:
            return ru ? "Общая выразительность мимики лица (100% = норма)."
                      : "Overall strength of facial expressions (100% = default).";
        case Str::SetFreeCamAutoStart:
            return ru ? "Автоматически включать свободную камеру при запуске сцены."
                      : "Automatically activate FreeCam whenever a scene starts.";
        case Str::SetFreeCamSpeed:
            return ru ? "Скорость полёта свободной камеры (м/с)."
                      : "Movement speed of FreeCam in meters per second.";
        case Str::SetFreeCamFov:
            return ru ? "Базовый угол обзора (FOV) свободной камеры в градусах."
                      : "Default Field of View (FOV) for FreeCam in degrees.";
        case Str::SetShowExcBars:
            return ru ? "Показывать карточку с полосами возбуждения актёров в правом верхнем углу."
                      : "Show the top-right actor excitement card during scenes.";
        case Str::SetMatchBarColor:
            return ru ? "Окрашивать полосы возбуждения по полу (розовый/синий) вместо цвета слота."
                      : "Color excitement bars by gender (pink/blue) instead of per-slot accent colors.";
        case Str::SetShowKeyHints:
            return ru ? "Режим нижней полосы подсказок (Выкл / Компакт — 1 строка / Полный — 2 строки; скрывается при открытом меню)."
                      : "Bottom hotkey bar mode (Off / Compact 1-line / Full 2-line; auto-hides whenever a menu is open).";
        case Str::SetAutoLightMode:
            return ru ? "Студийное освещение сцены: Выкл, Авто (ночь и интерьеры) или Всегда Вкл."
                      : "Scene studio lighting mode: Off, Auto (night & interiors), or Always On.";
        case Str::SetAutoLightPreset:
            return ru ? "Цветовая температура и стиль освещения AutoLight по умолчанию."
                      : "Default color temperature and aesthetic preset for AutoLight.";
        case Str::SetAutoLightIntensity:
            return ru ? "Базовая яркость лицевого света FaceLight."
                      : "Default brightness multiplier for the FaceLight rig.";
        case Str::SetAutoLightRange:
            return ru ? "Базовый радиус действия студийного освещения в метрах."
                      : "Default lighting falloff range in meters.";
        case Str::SetAutoLightRim:
            return ru ? "Сила контрового света (подсветка контура волос и плеч)."
                      : "Intensity of rear RimLight separating hair and shoulders from the background.";
        case Str::SetAutoLightFill:
            return ru ? "Мягкая заполняющая подсветка центра сцены."
                      : "Soft midpoint fill light illuminating the center of the scene.";
        case Str::SetDofEnabled:
            return ru ? "Включает эффект размытия фона (глубину резкости) в Фоторежиме и FreeCam."
                      : "Enables background blur (Depth of Field) in PhotoMode and FreeCam.";
        case Str::SetDofAutoFocus:
            return ru ? "Автоматически фокусирует DoF на лице активного актёра."
                      : "Automatically tracks and focuses Depth of Field onto the active actor's face.";
        case Str::SetDofStrength:
            return ru ? "Интенсивность размытия фона (сила апертуры DoF)."
                      : "Background blur intensity (aperture strength) for Depth of Field.";
        case Str::SetDofDirector:
            return ru ? "Применять глубину резкости также в режимах Кино (Director) и POV."
                      : "Also apply Depth of Field while Cinematic Director or POV camera is active.";
        case Str::SetPhotoRollStep:
            return ru ? "Угол поворота крена камеры за одно нажатие [N/M] в градусах."
                      : "Camera roll (Dutch angle) increment in degrees per [N/M] key tap.";
        default:
            return nullptr;
    }
}

}  // namespace ostim::i18n
