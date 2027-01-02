// src/ui_overlay.h — Decoupled OStimGTA ViceHook 2D Overlay UI (Russian + English).
//
// Threading & Architecture Contract:
//   - scriptMain fiber produces `UiViewState` snapshots via `UiOverlay::setViewState(...)`
//     and consumes `UiCommand` items via `UiOverlay::drainCommands(...)`.
//   - uiScriptMain fiber ONLY calls `UiOverlay::renderFrame()` (reads `UiViewState` under a
//     short mutex lock and invokes ViceHook 2D draw calls: drawRect / drawText / drawImage).
//     ZERO game native calls ever occur on the UI fiber!
//   - keyboardHandler forwards key transitions into `UiOverlay::handleMenuKey(...)` which
//     updates local panel navigation and pushes `UiCommand`s for scriptMain.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "appearance_config.h"
#include "config.h"
#include "i18n.h"
#include "main.h"
#include "ostim_graph.h"  // scene_search (SEARCH_MENU word matching)
#include "phone_icon_data.h"
#include "saved_characters.h"
#include "scancode_map.h"
#include "vsu_undress.h"

namespace ostim::ui {

// ============================================================================
//  Color Palette — Dark Translucent Glass + OStim Accents (0xRRGGBBAA)
// ============================================================================
namespace col {
constexpr uint32_t kPanelBg        = 0x0D1117D8u;  // Dark glass panel
constexpr uint32_t kHeaderBg       = 0x161B22EEu;  // Darker glass header
constexpr uint32_t kFooterBg       = 0x11161DE8u;  // Subtle footer strip
constexpr uint32_t kBorder         = 0x30363DD8u;  // Crisp hairline border
constexpr uint32_t kAccentPink     = 0xEC4899FFu;  // OStim signature magenta/pink
constexpr uint32_t kAccentPinkSoft = 0xEC489938u;  // Selected row fill
constexpr uint32_t kAccentBlue     = 0x3B82F6FFu;  // Actor 0 / Blue accent
constexpr uint32_t kAccentPurple   = 0xA855F7FFu;  // Actor 2 / Purple accent
constexpr uint32_t kAccentTeal     = 0x14B8A6FFu;  // Actor 3+ / Active badge
constexpr uint32_t kAccentAmber    = 0xF59E0BFFu;  // Warning / Furniture badge
constexpr uint32_t kAccentGreen    = 0x22C55EFFu;  // Active / ON state
constexpr uint32_t kAccentRed      = 0xEF4444FFu;  // Stop / Danger
constexpr uint32_t kTextPrimary    = 0xF3F4F6FFu;  // Primary white-gray
constexpr uint32_t kTextSecondary  = 0x9CA3AFFFu;  // Muted label
constexpr uint32_t kTextDim        = 0x6B7280FFu;  // Subtle hint
constexpr uint32_t kRowHoverBg     = 0x1F2937CCu;  // Selected/hovered row
constexpr uint32_t kBarTrackBg     = 0x1F2937E0u;  // Progress bar background
constexpr uint32_t kSeparator      = 0x374151AAu;  // Horizontal divider
constexpr uint32_t kTabActiveBg    = 0xEC489955u;  // Active tab pill
constexpr uint32_t kTabInactiveBg  = 0x1F293788u;  // Inactive tab pill
constexpr uint32_t kBadgeBg        = 0x1F2937DDu;  // Status badge pill
}  // namespace col

// ============================================================================
//  Unified Design System Metrics (all 2D panels)
// ============================================================================
inline constexpr float kPanelXBase     = 0.018f;  // panelWidth(kPanelXBase)
inline constexpr float kPanelY         = 0.045f;
inline constexpr float kPanelWStandard = 0.320f;  // panelWidth(kPanelWStandard)
inline constexpr float kPanelWCompact  = 0.245f;  // panelWidth(kPanelWCompact)
inline constexpr float kHeaderHStd     = 0.056f;
inline constexpr ULONGLONG kConfirmTimeoutMs = 4000ULL;

// ============================================================================
//  UI Panel Modes & Search Categories
// ============================================================================
// Body areas offered by FLUIDS_MENU. `zone` is the numeric phys::CumZone value.
struct FluidAreaDef { int zone; i18n::Str labelId; };
inline constexpr FluidAreaDef kFluidAreas[] = {
    {0,  i18n::Str::FluidFace},
    {9,  i18n::Str::FluidHair},
    {6,  i18n::Str::FluidNeck},
    {1,  i18n::Str::FluidChest},
    {2,  i18n::Str::FluidBelly},
    {5,  i18n::Str::FluidLowerBelly},
    {3,  i18n::Str::FluidBack},
    {13, i18n::Str::FluidButtocks},
    {7,  i18n::Str::FluidLeftShoulder},
    {8,  i18n::Str::FluidRightShoulder},
    {18, i18n::Str::FluidLeftArm},
    {19, i18n::Str::FluidRightArm},
    {14, i18n::Str::FluidLeftThigh},
    {15, i18n::Str::FluidRightThigh},
    {16, i18n::Str::FluidLeftCalf},
    {17, i18n::Str::FluidRightCalf},
};
inline constexpr int kFluidAreaCount = static_cast<int>(sizeof(kFluidAreas) / sizeof(kFluidAreas[0]));
// Rows: person, amount, clear person, clear everyone, then the areas.
inline constexpr int kFluidFirstAreaRow = 4;
inline constexpr int kFluidRowCount     = kFluidFirstAreaRow + kFluidAreaCount;

enum class UiPanel : uint8_t {
    NONE = 0,
    HUD_ONLY,
    START_MENU,
    SCENE_MENU,
    ALIGN_MENU,
    SEARCH_MENU,
    FURNITURE_MENU,
    SETTINGS_MENU,
    KEYBINDS_MENU,
    APPEARANCE_MENU,
    BODY_MORPH_MENU,
    ACTORS_MENU,
    PHOTO_STUDIO_MENU,
    WARDROBE_MENU,
    FLUIDS_MENU,
    SEQUENCES_MENU,
    CONTACT_RENAME_MODAL,
};

enum class SceneCategory : uint8_t {
    ALL = 0,
    FAVORITES,
    SEX,
    ORAL,
    FURNITURE,
    SOLO,
    FOREPLAY,
    IDLE,
    COUNT,
};

inline const char* categoryLabel(SceneCategory c) {
    using ostim::i18n::Str;
    using ostim::i18n::tr;
    switch (c) {
        case SceneCategory::ALL:       return tr(Str::CatAll);
        case SceneCategory::FAVORITES: return tr(Str::CatFavorites);
        case SceneCategory::IDLE:      return tr(Str::CatIdle);
        case SceneCategory::FOREPLAY:  return tr(Str::CatForeplay);
        case SceneCategory::ORAL:      return tr(Str::CatOral);
        case SceneCategory::SEX:       return tr(Str::CatSex);
        case SceneCategory::FURNITURE: return tr(Str::CatFurniture);
        case SceneCategory::SOLO:      return tr(Str::CatSolo);
        default:                       return tr(Str::CatAll);
    }
}

// Position of a scene in its pack's linear "Next" sequence (SceneNode::seqPos). As a SEARCH_MENU filter ALL shows
// everything; as a per-scene value (SceneEntryView::stage) ALL means "not part of an ordered sequence".
enum class SceneStage : uint8_t {
    ALL = 0,
    LAST,
    FIRST,
    MIDDLE,
    COUNT,
};

inline const char* stageLabel(SceneStage s) {
    using ostim::i18n::Str;
    using ostim::i18n::tr;
    switch (s) {
        case SceneStage::FIRST:  return tr(Str::SearchStageFirst);
        case SceneStage::MIDDLE: return tr(Str::SearchStageMiddle);
        case SceneStage::LAST:   return tr(Str::SearchStageLast);
        default:                 return tr(Str::SearchStageAll);
    }
}

inline const char* curatedGroupLabel(ostim::CuratedGroup g) {
    using ostim::CuratedGroup;
    using ostim::i18n::Str;
    using ostim::i18n::tr;
    switch (g) {
        case CuratedGroup::ForeplayMaleRecv:   return tr(Str::GrpForeplayM);
        case CuratedGroup::ForeplayFemaleRecv: return tr(Str::GrpForeplayF);
        case CuratedGroup::ForeplayMutual:     return tr(Str::GrpForeplayMutual);
        case CuratedGroup::Consensual:         return tr(Str::GrpConsensual);
        case CuratedGroup::Rough:              return tr(Str::GrpRough);
        case CuratedGroup::Vaginal:            return tr(Str::GrpVaginal);
        case CuratedGroup::Anal:               return tr(Str::GrpAnal);
        case CuratedGroup::Missionary:         return tr(Str::GrpMissionary);
        case CuratedGroup::Doggy:              return tr(Str::GrpDoggy);
        case CuratedGroup::Cowgirl:            return tr(Str::GrpCowgirl);
        case CuratedGroup::ReverseCowgirl:     return tr(Str::GrpRevCowgirl);
        case CuratedGroup::Standing:           return tr(Str::GrpStanding);
        case CuratedGroup::Oral:               return tr(Str::GrpOral);
        case CuratedGroup::SixtyNine:          return tr(Str::Grp69);
        case CuratedGroup::Manual:             return tr(Str::GrpManual);
        default:                               return tr(Str::GrpAll);
    }
}

// 9 clean top-level settings categories (directory -> detail, with spacious sub-tabs where needed)
enum class SettingsCat : uint8_t {
    WORLD = 0,
    PHYSICS,
    CLOTHING,
    ORGASM,
    PHYSIOLOGY,
    AUTOMODE,
    AUDIO_FACIAL,
    CAMERA_HUD,
    CONTROLS,
    COUNT,
};

inline const char* settingsCatLabel(SettingsCat c) {
    using ostim::i18n::Str;
    using ostim::i18n::tr;
    switch (c) {
        case SettingsCat::WORLD:        return tr(Str::SettingsCatWorld);
        case SettingsCat::PHYSICS:      return tr(Str::SettingsCatPhysics);
        case SettingsCat::CLOTHING:     return tr(Str::SettingsCatClothing);
        case SettingsCat::ORGASM:       return tr(Str::SettingsCatOrgasm);
        case SettingsCat::PHYSIOLOGY:   return tr(Str::SettingsCatPhysiology);
        case SettingsCat::AUTOMODE:     return tr(Str::SettingsCatAutoMode);
        case SettingsCat::AUDIO_FACIAL: return tr(Str::SettingsCatAudioFacial);
        case SettingsCat::CAMERA_HUD:   return tr(Str::SettingsCatCameraHud);
        case SettingsCat::CONTROLS:     return tr(Str::SettingsCatControls);
        default:                        return tr(Str::SettingsCatWorld);
    }
}

inline int settingsSubTabCount(SettingsCat c) {
    switch (c) {
        case SettingsCat::PHYSIOLOGY:   return 3;  // Skin & Body | OCum | OCum Look
        case SettingsCat::AUDIO_FACIAL: return 2;  // Audio | Facial
        case SettingsCat::CAMERA_HUD:   return 3;  // Camera | HUD | Light & DoF
        case SettingsCat::CONTROLS:     return 2;  // Keyboard | Gamepad
        default:                        return 0;
    }
}

inline const char* settingsSubTabLabel(SettingsCat c, int sub) {
    using ostim::i18n::Str;
    using ostim::i18n::tr;
    switch (c) {
        case SettingsCat::PHYSIOLOGY:
            return (sub == 1) ? tr(Str::SettingsSubOCum)
                              : (sub == 2 ? tr(Str::SettingsSubOCumLook) : tr(Str::SettingsSubSkinBody));
        case SettingsCat::AUDIO_FACIAL:
            return (sub == 1) ? tr(Str::SettingsSubFacial) : tr(Str::SettingsSubAudio);
        case SettingsCat::CAMERA_HUD:
            return (sub == 1) ? tr(Str::SettingsSubHud)
                              : (sub == 2 ? tr(Str::SettingsSubLightDof) : tr(Str::SettingsSubCamera));
        case SettingsCat::CONTROLS:
            return (sub == 1) ? tr(Str::SettingsSubGamepad) : tr(Str::SettingsSubKeyboard);
        default:
            return "";
    }
}

// ============================================================================
//  Decoupled View State (Written by scriptMain, Read by uiScriptMain)
// ============================================================================
struct ActorHudView {
    int              slotIndex   = 0;
    std::string      label;                  // e.g. "Актёр 0 (М)" / "Игрок"
    bool             isPlayer    = false;
    bool             isFemale    = false;
    float            excitement  = 0.0f;     // 0.0 .. 100.0
    bool             isClimaxing = false;
    bool             isAfterglow = false;
    bool             isUndressed         = false;
    float            voiceVolumeOverride = -1.0f;  // <0 = Default (global gender volume), 0..1 = manual per-actor override
    int8_t           erectionOverride    = 0;      // 0=Auto (PPA), 1=Force Erect, 2=Force Flaccid
    float            penisLengthOverride = -1.0f;  // <0 = Global, 0.50..2.00 = per-actor length scale
    float            penisGirthOverride  = -1.0f;  // <0 = Global, 0.50..2.00 = per-actor girth scale
    uint16_t         wornSlotMask        = 0;
    uint16_t         strippedSlotMask    = 0;
    uint32_t         activeFluidZoneMask = 0;  // bitmask of active phys::CumZone stains
    FemaleAppearance femaleApp{};
    MaleAppearance   maleApp{};
    float            bodyMorphs[kBodyMorphChannelCount] = {};
};

struct NavItemView {
    std::string destinationId;          // Target OStim scene ID
    std::string label;                  // Translated description
    std::string iconPath;               // e.g. "OStim/symbols/gender_mf"
    bool        isTransition = false;
};

struct SceneEntryView {
    std::string   sceneId;
    std::string   name;                 // Translated display name
    std::string   modpack;              // Pack display name (e.g. "OStim", "OARE")
    int           packIndex    = 0;     // Index in UiViewState::availablePacks (1..N; 0 = unknown)
    std::string   iconPath;
    int           actorCount   = 2;
    std::string   furnitureType;        // Empty if ground scene
    uint32_t      categoryMask = 0;     // Bitmask of (1u << static_cast<uint8_t>(SceneCategory))
    std::string   searchKey;            // scene_search::buildKey(name, file id, pack): lowercase words
    SceneStage    stage        = SceneStage::ALL;  // FIRST/MIDDLE/LAST in an ordered sequence, ALL = unordered
    int           seqPos       = 0;     // 1-based position in the sequence (0 = none)
    int           seqLen       = 0;     // scenes in the sequence
    int           seqHeadIdx   = -1;    // index in UiViewState::allScenes of the sequence's first scene
    int           seqNextIdx   = -1;    // index in UiViewState::allScenes of the next scene (-1 = last)
    bool          isFavorite   = false; // persistent user favorite (favorites.ini)
    uint32_t      curatedGroupMask = 0; // bitmask of ostim::curatedGroupBit(CuratedGroup)
};

struct PackOptionView {
    std::string   name;                 // Empty for "Все", else exact modpack name
    std::string   label;                // Display label ("Все", "OStim", "OARE", ...)
    int           sceneCount   = 0;
};

struct FurnitureSpotView {
    int         spotIndex = 0;
    std::string type;                   // e.g. "bed", "chair", "bench", "wall"
    std::string label;                  // e.g. "Кровать", "Диван", "Стул"
    float       distanceMeters = 0.0f;
};

// SEQUENCES_MENU editor rows before step list
inline constexpr int kSeqEditFirstRow = 4;
inline constexpr int kSeqEditNone     = -2;
inline constexpr int kSeqEditDraft    = -1;

struct SequenceStepView {
    std::string sceneName;
    float       durationSec = 0.0f;
    int         speed       = -1;
    bool        untilClimax = false;
    bool        hasClimaxEv = false;
    int         eventCount  = 0;
    bool        playable    = false;
};

struct SequenceEntryView {
    std::string                   name;
    std::string                   pack;
    std::string                   furniture;
    int                           actorCount = 0;
    int                           steps      = 0;
    int                           playable   = 0;
    int                           totalSec   = 0;
    int                           eventCount = 0;
    bool                          loop       = false;
    bool                          editable   = false;
    std::vector<SequenceStepView> stepViews;
};

struct AlignSlotView {
    std::string label;                  // e.g. "Актёр 0 (Игрок)"
    float       offsetX   = 0.0f;       // meters
    float       offsetY   = 0.0f;       // meters
    float       offsetZ   = 0.0f;       // meters
    float       rotation  = 0.0f;       // degrees (-180..180)
    float       tiltFwd   = 0.0f;       // degrees (-90..90)
    float       tiltSide  = 0.0f;       // degrees (-90..90)
    float       scale     = 1.0f;       // 0.70..1.30
    int         sosBend   = 0;          // -10 (flaccid) .. +9
};

struct KeyHintLabels {
    std::string menuStart  = ";";
    std::string endScene   = "End";
    std::string freeCam    = "'";
    std::string speedDown  = ",";
    std::string speedUp    = ".";
    std::string alignMenu  = "/";
    std::string searchMenu = "K";
    std::string autoMode   = "L";
    std::string pullout      = "P";
    std::string toggleHud    = "-";
    std::string cinematicCam = "C";
    std::string hideAllUi    = "H";
    std::string photoMode     = "J";
    std::string autoLight     = "U";

    static KeyHintLabels fromConfig(const OStimConfig& cfg) {
        KeyHintLabels k;
        k.menuStart     = OStimConfig::vkToShortLabel(cfg.keyMenuStart);
        k.endScene      = OStimConfig::vkToShortLabel(cfg.keyEndScene);
        k.freeCam       = OStimConfig::vkToShortLabel(cfg.keyFreeCam);
        k.speedDown     = OStimConfig::vkToShortLabel(cfg.keySpeedDown);
        k.speedUp       = OStimConfig::vkToShortLabel(cfg.keySpeedUp);
        k.alignMenu     = OStimConfig::vkToShortLabel(cfg.keyAlignMenu);
        k.searchMenu    = OStimConfig::vkToShortLabel(cfg.keySearchMenu);
        k.autoMode      = OStimConfig::vkToShortLabel(cfg.keyAutoMode);
        k.pullout       = OStimConfig::vkToShortLabel(cfg.keyPullout);
        k.toggleHud     = OStimConfig::vkToShortLabel(cfg.keyToggleHud);
        k.cinematicCam  = OStimConfig::vkToShortLabel(cfg.keyCinematicCam);
        k.hideAllUi     = OStimConfig::vkToShortLabel(cfg.keyHideAllUi);
        k.photoMode     = OStimConfig::vkToShortLabel(cfg.keyPhotoMode);
        k.autoLight     = OStimConfig::vkToShortLabel(cfg.keyAutoLight);
        return k;
    }
};

struct UiViewState {
    // Asset root for IconCache
    std::string dataDir;

    // Engine health
    bool        engineReady      = false;
    bool        poseHookActive   = false;
    int         loadedSceneCount = 0;

    // Active scene state
    bool        sceneActive      = false;
    std::string sceneId;
    std::string sceneTitle;             // Translated scene title
    std::string furnitureLabel;         // Empty if on ground
    int         actorCount       = 0;
    int         speedIndex       = 0;   // 0-based (displays as S1..SN)
    int         speedCount       = 1;
    int         rolePermIndex    = 0;
    int         rolePermTotal    = 1;
    float       speedMultiplier   = 1.0f;
    float       playbackSpeedMult = 1.0f;
    bool        autoModeActive    = false;
    bool        freeCamActive    = false;
    int         cinematicCamMode = 0;   // 0=Off, 1=Director, 2=FirstPersonPOV
    int         cinematicPovIdx  = 0;
    std::string cinematicShotTag;
    bool        edgingActive     = false;
    bool        actorsUndressed        = false;
    bool        actorsPartialUndressed = false;
    bool        hudVisible             = true;
    bool        currentSceneIsFavorite = false;

    // Block 2: PhotoMode (Freeze-Frame / Roll / DoF / Facial) & Studio Lighting live state
    bool        photoFrozen          = false;
    float       cameraRollDeg        = 0.0f;
    bool        dofEnabled           = false;
    bool        dofAutoFocus         = true;
    float       dofFocusDist         = 1.6f;
    float       dofManualDist        = 1.6f;
    float       dofStrength          = 0.65f;
    bool        dofDirectorEnabled   = false;
    int         actorFacialPreset[8] = {};
    int         autoLightMode        = 1;     // 0=Off, 1=Auto, 2=AlwaysOn
    int         autoLightPreset      = 0;     // 0..4
    float       autoLightIntensity   = 1.35f;
    float       autoLightRange       = 4.5f;
    float       autoLightRimStrength = 0.75f;
    bool        autoLightCrotchFill  = true;
    float       autoLightDarkness    = 0.0f;
    bool        autoLightInterior    = false;
    int         autoLightHour        = 12;
    int         activeLightCount     = 0;
    struct CustomLightView {
        bool  enabled   = false;
        int   preset    = 0;
        float intensity = 1.60f;
        float range     = 5.0f;
    };
    CustomLightView customLights[3]{};

    // Nearest adult NPC info (for START_MENU)
    bool        hasNearestNpc       = false;
    float       nearestNpcDist      = 0.0f;
    bool        nearestNpcFemale    = false;
    std::string nearestNpcName;
    int         nearbyAdultNpcCount = 0;
    bool        nearestNpcFreeroamUndressed = false;
    int         freeroamUndressedCount      = 0;

    // Active companion display name (Instant Invite uses native GTA VI HUD::_UI_PROMPT_* in RMB/LT focus menu)
    std::string activeCompanionName;

    // Actors (excitement bars & alignment)
    std::vector<ActorHudView>      actors;
    std::vector<AlignSlotView>     alignSlots;
    float                          sceneShiftX   = 0.0f;  // whole-scene shift (Left/Right, meters)
    float                          sceneShiftY   = 0.0f;  // whole-scene shift (Forward/Back, meters)
    float                          sceneShiftZ   = 0.0f;  // whole-scene shift (Up/Down, meters)
    float                          sceneShiftRot = 0.0f;  // whole-scene yaw offset (degrees)

    // Outbound navigation items for current scene
    std::vector<NavItemView>       navItems;

    // Sequence packs & Queue Builder (SEQUENCES_MENU / SEARCH_MENU)
    std::shared_ptr<const std::vector<SequenceEntryView>> sequences;
    SequenceEntryView              seqDraft{};
    int                            seqPlayingIdx      = -1;  // -1 = nothing is playing
    int                            seqStep            = 0;   // 1-based
    int                            seqStepCount       = 0;
    bool                           seqPaused          = false;
    bool                           seqLoop            = false;
    float                          seqStepElapsedSec  = 0.0f;
    float                          seqStepDurationSec = 0.0f;
    bool                           seqStepUntilClimax = false;
    bool                           seqRecording       = false;
    bool                           seqRecArmed        = false;
    int                            seqRecSteps        = 0;
    int                            seqRecEvents       = 0;
    int                            seqRecSec          = 0;
    float                          seqDurationScale   = 1.0f;

    // Live animation clip loop progress (HUD indicator for recording & playback)
    float                          clipElapsedRealSec  = 0.0f;
    float                          clipDurationRealSec = 0.0f;
    float                          clipProgress        = 0.0f;
    int                            clipLoopCount       = 0;

    // Discovered voice packs for Settings UI ("default", custom folders, optional "random")
    std::vector<std::string>       voicePacksFemale;
    std::vector<std::string>       voicePacksMale;

    // Scene browser catalog & pack list (shared immutable pointers — zero per-frame deep copies/allocs!)
    std::shared_ptr<const std::vector<SceneEntryView>> allScenes;
    std::shared_ptr<const std::vector<PackOptionView>> availablePacks;

    // Scanned nearby furniture
    std::vector<FurnitureSpotView> nearbyFurniture;

    // Live editable settings mirror
    OStimConfig   settings;
    KeyHintLabels keyHints;

    // Gamepad live indicator & chord label
    bool        gamepadConnected   = false;
    std::string gamepadChordLabel  = "LB+RB";

    // Appearance / Anatomy state & presets
    bool                          rememberAppearance = false;
    FemaleAppearance              defaultFemale{};
    MaleAppearance                defaultMale{};
    float                         playerBodyMorphs[kBodyMorphChannelCount] = {};
    std::vector<AppearancePreset> appearancePresets;

    // Scene Characters & Saved 1:1 Characters state
    bool playerHiddenForScene = false;
    struct SavedCharSummary {
        std::string name;
        bool        isFemale    = true;
        bool        isVicePeds  = false;
        int         pieceCount  = 0;
        int         pubicStyle  = -1;
        int         areolaStyle = -1;
    };
    std::vector<SavedCharSummary> savedChars;

    struct CastPresetSummary {
        std::string name;
        int         actorCount = 0;
        std::string actorsDesc;  // e.g. "Jason (M), Niger (Ж)"
    };
    std::vector<CastPresetSummary> castPresets;

    struct UndressPresetView {
        std::string name;
        uint16_t    stripMask = 0;
        bool        builtin   = false;
    };
    std::vector<UndressPresetView> undressPresets;
    // Transient status banner (e.g. "Скелет сохранён в skeleton_dump.json")
    std::string statusBanner;
    ULONGLONG   statusBannerUntilMs = 0;
};

struct HeadMarkerView {
    bool        visible  = false;
    float       sx       = 0.5f;
    float       sy       = 0.5f;
    bool        isFemale = true;
    std::string label;
};

// ============================================================================
//  UI -> scriptMain Commands
// ============================================================================
enum class UiCommandType : uint8_t {
    NONE = 0,
    START_2P_SCENE,
    START_3P_SCENE,
    START_1P_SOLO,
    START_CAST_PRESET,          // intValue = castPresetIdx (starts scene directly from saved cast preset)
    END_SCENE,
    NAVIGATE_SCENE,         // strArg = destination sceneId
    JUMP_TO_SCENE,          // strArg = sceneId
    JUMP_RANDOM_IN_GROUP,   // intArg = static_cast<int>(ostim::CuratedGroup)
    TOGGLE_FAVORITE_SCENE,  // strArg = sceneId (empty = current active scene)
    SPEED_DELTA,            // intArg = -1 or +1
    SET_PLAYBACK_SPEED_MULT,// floatArg = 0.50..2.50 (<=0 resets to 1.00)
    TOGGLE_UNDRESS,
    FREEROAM_TOGGLE_UNDRESS_NEAREST, // freeroam undress/redress nearest adult NPC outside scene
    CLEAN_ACTORS,           // manual wash: cum stains, sweat, blush, belly inflation, dirt & blood
    SWAP_ROLES,
    TOGGLE_FREECAM,
    TOGGLE_CINEMATIC_CAM,
    TOGGLE_AUTOMODE,
    TRIGGER_PULLOUT,
    SCAN_FURNITURE,
    SELECT_FURNITURE,       // intArg = spotIndex (-1 = ground)
    ALIGN_ADJUST,           // intArg = actorSlot, subArg = axis(0=X,1=Y,2=Z,3=Rot,4=Scale,5=SoS,6=TiltFwd,7=TiltSide), floatArg = delta
    ALIGN_COPY_STAGES,      // intArg = actorSlot (-1 = all): copy this stage's alignment to the other stages
    ALIGN_RESET,            // intArg = actorSlot (-1 = all)
    ALIGN_SAVE,
    SCENE_SHIFT,            // subArg = axis(0=Left/Right,1=Fwd/Back,2=Up/Down,3=Rot), floatArg = delta
    SCENE_SHIFT_RESET,      // resets whole-scene anchor position/rotation back to start
    APPLY_SETTINGS,         // configPayload = updated OStimConfig
    SAVE_CONFIG,            // configPayload = updated OStimConfig
    DUMP_SKELETON,
    SET_ACTOR_APPEARANCE,       // intValue = slot (0..N-1) or -1 (def F) / -2 (def M); femApp, maleApp
    APPLY_APPEARANCE_TO_GENDER, // boolValue = isFemale; femApp, maleApp
    SET_REMEMBER_APPEARANCE,    // boolValue = remember
    APPLY_APPEARANCE_PRESET,    // intValue = presetIdx, intValue2 = targetSlot / -1 / -2
    SAVE_NEW_APPEARANCE_PRESET, // femApp, maleApp
    OVERWRITE_APPEARANCE_PRESET,// intValue = presetIdx; femApp, maleApp
    DELETE_APPEARANCE_PRESET,   // intValue = presetIdx
    SAVE_ACTOR_CHARACTER,       // intValue = actorSlot (or -1 for player outside scene)
    REPLACE_SCENE_ACTOR,        // intValue = actorSlot, intValue2 = savedCharIdx
    ADD_SAVED_ACTOR_TO_SCENE,   // intValue = savedCharIdx
    REMOVE_SCENE_ACTOR,         // intValue = actorSlot
    RESTORE_PLAYER_TO_SCENE,
    RENAME_SAVED_CHARACTER,     // intValue = savedCharIdx, strArg = new name
    DELETE_SAVED_CHARACTER,     // intValue = savedCharIdx
    TOGGLE_SAVED_CHAR_GENDER,   // intValue = savedCharIdx (persists VicePeds override or saved char gender)
    SET_ACTOR_BODY_MORPH,       // intValue = actorSlot, subArg = channelIdx (0..11 or -1 reset), floatArg = val
    SET_ACTOR_VOICE_VOLUME,     // intValue = actorSlot, floatArg = -1.0 (default/global) or 0.0..1.0 (manual override)
    SET_ACTOR_ERECTION,         // intValue = actorSlot, intValue2 = 0 (Auto), 1 (Force Erect), 2 (Force Flaccid)
    SET_ACTOR_PENIS_SCALE,      // intValue = actorSlot, subArg = 0 (length) / 1 (girth), floatArg = -1.0 (global) or 0.50..2.00
    SAVE_CAST_PRESET,           // captures all current scene actors 1:1 into a cast preset
    APPLY_CAST_PRESET,          // intValue = castPresetIdx
    RENAME_CAST_PRESET,         // intValue = castPresetIdx, strArg = new name
    DELETE_CAST_PRESET,         // intValue = castPresetIdx
    // Block 2: PhotoMode & Studio Lighting commands
    TOGGLE_PHOTOMODE,           // instant Freeze-Frame PhotoMode toggle
    PHOTO_STEP_FRAME,           // floatArg = deltaSec (±0.05s) while frozen
    PHOTO_ADJUST_ROLL,          // floatArg = deltaDeg, boolValue = true resets roll to 0
    PHOTO_SET_DOF,              // subArg: 0=toggle, 1=autoFocus, 2=manualDist delta, 3=strength delta, 4=directorDof
    PHOTO_SET_FACIAL,           // intArg = actorSlot, subArg = deltaPreset (-1/+1) or -99 clear all
    PHOTO_RESET_ALL,            // reset roll + clear all manual facial overrides
    LIGHT_SET_AUTO,             // subArg: 0=mode delta, 1=preset delta, 2=intensity delta, 3=range delta, 4=rim delta, 5=toggle crotchFill
    LIGHT_CUSTOM_OP,            // intArg = slot (0..2), subArg: 0=toggle, 1=placeCam, 2=snapFace, 3=snapCenter, 4=preset delta, 5=intensity delta, 6=range delta, 7=resetAll
    // Per-slot undressing & saveable type-based presets
    SEQ_PLAY,                   // intArg = index into UiViewState::sequences
    SEQ_PAUSE,                  // pause / resume
    SEQ_SKIP,                   // intArg = +1 next step, -1 previous step
    SEQ_STOP,
    SEQ_LOOP,                   // toggle repeat for the running sequence
    SEQ_DURATION_SCALE,         // floatArg = delta (±0.25f) for live playback duration multiplier
    SEQ_RECORD,                 // start / stop and save
    SEQ_RELOAD,                 // read the files again
    SEQ_DELETE,                 // intArg = sequence index (deletes editable file)
    SEQ_RENAME,                 // intArg = sequence index, strArg = new name
    SEQ_EDIT_LOOP,              // intArg = sequence index (toggles & saves loop)
    SEQ_EDIT_SCALE_ALL,         // intArg = sequence index, floatArg = multiplier (0.9 / 1.1)
    SEQ_EDIT_STEP_DUR,          // intArg = sequence index (-1=draft), subArg = step index, floatArg = deltaSec
    SEQ_EDIT_STEP_CLIMAX,       // intArg = sequence index (-1=draft), subArg = step index (toggle until:climax)
    SEQ_EDIT_STEP_DEL,          // intArg = sequence index (-1=draft), subArg = step index (delete step)
    SEQ_QUEUE_ADD,              // intArg = target (-1=draft, >=0=seq idx), strArg = sceneId, intValue = 1 for whole chain
    SEQ_QUEUE_UNDO,             // intArg = target (-1=draft, >=0=seq idx) — remove last step
    SEQ_QUEUE_MOVE,             // intArg = target (-1=draft, >=0=seq idx), subArg = stepIdx, intValue = -1 up / +1 down
    SEQ_QUEUE_CLEAR,            // clear draft queue
    SEQ_QUEUE_SAVE,             // intValue = 1 save & play, 0 save only
    TOGGLE_CLOTH_SLOT,          // intArg = actorSlot, intValue = ClothSlot (0..9)
    APPLY_UNDRESS_PRESET,       // intArg = actorSlot, intValue = presetIdx
    SAVE_UNDRESS_PRESET,        // intArg = actorSlot
    DELETE_UNDRESS_PRESET,      // intValue = presetIdx
    FLUID_APPLY,                // intArg = actorSlot, intValue = CumZone, subArg = amount (0..2)
    FLUID_CLEAR,                // intArg = actorSlot (-1 = everyone + ground), intValue = CumZone (-1 = all)
    // Part 1: Phone Contacts & Companion quick controls
    DISMISS_COMPANION,
    RENAME_CONTACT,             // intValue = contactId, strArg = new display name
    // Part 1: Furniture/wall anchor offset persistence
    ALIGN_SAVE_OFFSET,
    ALIGN_RESET_OFFSET,
};

struct UiCommand {
    UiCommandType    type       = UiCommandType::NONE;
    int              intArg     = 0;
    int              subArg     = 0;
    float            floatArg   = 0.0f;
    std::string      strArg;
    OStimConfig      configPayload;
    bool             boolValue  = false;
    int              intValue   = 0;
    int              intValue2  = 0;
    FemaleAppearance femApp{};
    MaleAppearance   maleApp{};
};

// ============================================================================
//  IconCache — Safe ViceHook Texture Loader with Core Priority & Graceful Fallback
//
//  ViceHook Texture API Note (verified against sdk/main.h & ViceHook overlay.cpp):
//    - ViceHook only exports `createTexture(utf8Path)` and `drawImage(...)`; there is
//      NO `destroyTexture` / unload API.
//    - Newer ViceHook deduplicates texture IDs by path and LRU-evicts decoded D2D bitmaps
//      at kDecodedMax = 64; older builds keep registered textures resident.
//    - To stay leak-free and safely under 64 textures across all ViceHook builds even with
//      10 animation packs (500+ distinct icons), we cap total registered textures at
//      kMaxTextures = 60 and reserve kCoreReserve = 12 slots strictly for core UI icons
//      ("logo" and "OStim/symbols/*"). Once the dynamic slot budget fills, non-core icons
//      return -1 immediately (zero disk stats, zero createTexture calls, zero log spam)
//      and menus draw crisp category/pack glyph badges instead.
// ============================================================================
class IconCache {
public:
    static constexpr size_t kMaxTextures   = 60;
    static constexpr size_t kCoreReserve   = 12;
    static constexpr size_t kMaxDynamic    = kMaxTextures - kCoreReserve;
    static constexpr size_t kMaxFailedKeys = 2048;

    void setDataDir(const std::string& dir) {
        if (dir == dataDir_) return;
        dataDir_ = dir;
        failed_.clear();
        brandedLogoReady_ = false;
    }

    // Call once per renderFrame() to cap synchronous disk/PNG decodes per frame (zero UI stutter on scene switch).
    void beginFrame(size_t maxNewLoadsPerFrame = 2) {
        frameLoadsRemaining_ = maxNewLoadsPerFrame;
    }

    // Must ONLY be called from uiScriptMain fiber!
    // Returns valid texture id (>= 0) or -1 if unavailable / budget reached.
    int get(const std::string& iconRelPath) {
        if (iconRelPath.empty() || dataDir_.empty()) return -1;

        auto it = cache_.find(iconRelPath);
        if (it != cache_.end()) return it->second;

        if (failed_.count(iconRelPath) != 0) return -1;

        const bool core = isCoreIcon(iconRelPath);
        if (cache_.size() >= kMaxTextures) return -1;
        if (!core && dynamicLoadedCount_ >= kMaxDynamic) return -1;
        if (frameLoadsRemaining_ == 0) return -1;  // Defer disk/PNG decode to next frame so text renders on Frame 0
        --frameLoadsRemaining_;

        const std::string resolved = resolvePath(iconRelPath);
        if (resolved.empty()) {
            rememberFailed(iconRelPath);
            return -1;
        }

        const int tex = createTexture(resolved.c_str());
        if (tex < 0) {
            rememberFailed(iconRelPath);
            return -1;
        }

        cache_.emplace(iconRelPath, tex);
        if (!core) ++dynamicLoadedCount_;
        return tex;
    }

    int getLogo() {
        ensureBrandedLogoOnDisk();
        const int branded = get("ostimgta_logo");
        if (branded >= 0) return branded;
        return get("logo");
    }

    size_t loadedCount() const { return cache_.size(); }

private:
    static bool isCoreIcon(const std::string& path) {
        if (path == "ostimgta_logo" || path == "logo") return true;
        if (path.size() >= 14 && _strnicmp(path.c_str(), "OStim/symbols/", 14) == 0) return true;
        if (path.size() >= 14 && _strnicmp(path.c_str(), "OStim\\symbols\\", 14) == 0) return true;
        return false;
    }

    void ensureBrandedLogoOnDisk() {
        if (brandedLogoReady_ || dataDir_.empty()) return;
        brandedLogoReady_ = true;
#ifdef OSTIM_PENGVIN
        const char sep = '/';
#else
        const char sep = '\\';
#endif
        const std::string iconsDir = dataDir_ + sep + "icons";
        const std::string logoPath = iconsDir + sep + "ostimgta_logo.png";

        bool needsWrite = true;
        {
            std::ifstream in(logoPath, std::ios::binary | std::ios::ate);
            if (in.is_open() && static_cast<size_t>(in.tellg()) == phone_icon::kOStimLogoPngSize) {
                needsWrite = false;
            }
        }
        if (!needsWrite) return;

#ifndef OSTIM_PENGVIN
        CreateDirectoryA(iconsDir.c_str(), nullptr);
#endif
        std::ofstream out(logoPath, std::ios::binary | std::ios::trunc);
        if (out.is_open()) {
            out.write(reinterpret_cast<const char*>(phone_icon::kOStimLogoPng),
                      static_cast<std::streamsize>(phone_icon::kOStimLogoPngSize));
            out.flush();
            failed_.erase("ostimgta_logo");
        }
    }

    void rememberFailed(const std::string& key) {
        if (failed_.size() >= kMaxFailedKeys) {
            failed_.clear();
        }
        failed_.insert(key);
    }

    static bool fileExists(const std::string& p) {
        const DWORD a = GetFileAttributesA(p.c_str());
        return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) == 0);
    }

    std::string resolvePath(const std::string& raw) const {
#ifdef OSTIM_PENGVIN
        const char sep = '/';
#else
        const char sep = '\\';
#endif
        std::string norm = raw;
        for (char& c : norm) {
            if (c == '/' || c == '\\') c = sep;
        }
        while (!norm.empty() && norm.front() == sep) norm.erase(norm.begin());

        const bool hasPng = (norm.size() >= 4 &&
                             _stricmp(norm.c_str() + norm.size() - 4, ".png") == 0);
        const std::string withExt = hasPng ? norm : (norm + ".png");

        // Check standard layout (<dataDir>/icons/<path>.png), then converted OStim tree
        // (<dataDir>/icons/icons/<path>.png), then direct (<dataDir>/<path>.png).
        const std::string c1 = dataDir_ + sep + "icons" + sep + withExt;
        if (fileExists(c1)) return c1;
        const std::string c2 = dataDir_ + sep + "icons" + sep + "icons" + sep + withExt;
        if (fileExists(c2)) return c2;
        const std::string c3 = dataDir_ + sep + withExt;
        if (fileExists(c3)) return c3;

        return {};
    }

    std::string                          dataDir_;
    std::unordered_map<std::string, int> cache_;
    std::unordered_set<std::string>      failed_;
    size_t                               dynamicLoadedCount_  = 0;
    size_t                               frameLoadsRemaining_ = 2;
    bool                                 brandedLogoReady_    = false;
};

// ============================================================================
//  UiOverlay — Complete OStimGTA 2D UI State Machine & Renderer
// ============================================================================
class UiOverlay {
public:
    static constexpr int kMaxVisibleRows = 12;

    // ---- scriptMain-side API (thread-safe) ----
    void setViewState(UiViewState st) {
        std::lock_guard<std::mutex> lk(stateMtx_);
        const bool wasActive = view_.sceneActive;
        const std::string prevSceneId = view_.sceneId;
        const size_t prevPresetCount     = view_.appearancePresets.size();
        const size_t prevSavedCount      = view_.savedChars.size();
        const size_t prevCastPresetCount = view_.castPresets.size();
        view_ = std::move(st);
        // Auto-transition panels cleanly when a scene starts or ends
        if (!wasActive && view_.sceneActive) {
            sceneMenuTab_ = 0;
            if (!view_.autoModeActive) {
                // Auto-Mode is OFF: open/keep SCENE_MENU immediately so user can pick transitions right away
                // (setPanelLocked calls leaveSearchPanelLocked to preserve SEARCH_MENU pack/query/scroll state).
                setPanelLocked(UiPanel::SCENE_MENU);
            } else {
                // Auto-Mode is ON: close menu so user watches unobstructed
                if (panel_ == UiPanel::START_MENU || panel_ == UiPanel::FURNITURE_MENU ||
                    panel_ == UiPanel::SEARCH_MENU || panel_ == UiPanel::APPEARANCE_MENU ||
                    panel_ == UiPanel::BODY_MORPH_MENU || panel_ == UiPanel::ACTORS_MENU ||
                    panel_ == UiPanel::SEQUENCES_MENU) {
                    leaveSearchPanelLocked();
                    setRenamingSavedLocked(false);
                    panel_ = view_.hudVisible ? UiPanel::HUD_ONLY : UiPanel::NONE;
                } else if (panel_ == UiPanel::NONE) {
                    panel_ = view_.hudVisible ? UiPanel::HUD_ONLY : UiPanel::NONE;
                }
            }
        } else if (wasActive && !view_.sceneActive) {
            if (panel_ == UiPanel::SCENE_MENU || panel_ == UiPanel::ALIGN_MENU ||
                panel_ == UiPanel::SEARCH_MENU || panel_ == UiPanel::APPEARANCE_MENU ||
                panel_ == UiPanel::BODY_MORPH_MENU || panel_ == UiPanel::ACTORS_MENU ||
                panel_ == UiPanel::PHOTO_STUDIO_MENU || panel_ == UiPanel::WARDROBE_MENU ||
                panel_ == UiPanel::FLUIDS_MENU || panel_ == UiPanel::HUD_ONLY) {
                leaveSearchPanelLocked();
                setRenamingSavedLocked(false);
                panel_ = UiPanel::NONE;
            }
        } else if (wasActive && view_.sceneActive && panel_ == UiPanel::SCENE_MENU &&
                   sceneMenuTab_ == 0 && prevSceneId != view_.sceneId) {
            // If user navigated via a "Back" transition, keep cursor on "Back" in the new scene;
            // otherwise reset cursor/scroll cleanly to top.
            cursor_ = 0;
            scroll_ = 0;
            if (preferBackNavOnNextScene_) {
                int matchIdx = -1;
                for (int i = 0; i < static_cast<int>(view_.navItems.size()); ++i) {
                    const auto& nav = view_.navItems[static_cast<size_t>(i)];
                    if (isBackNavItem(nav)) {
                        if (!lastBackNavIcon_.empty() && nav.iconPath == lastBackNavIcon_) {
                            matchIdx = i;
                            break;
                        }
                        if (matchIdx < 0) matchIdx = i;
                    }
                }
                if (matchIdx >= 0) {
                    const int total = sceneMenuRowCount(view_, 0, sceneMenuCompact_);
                    cursor_ = matchIdx;
                    clampScroll(cursor_, scroll_, total);
                }
                preferBackNavOnNextScene_ = false;
                lastBackNavIcon_.clear();
            }
        }
        const int nPacks = view_.availablePacks ? static_cast<int>(view_.availablePacks->size()) : 0;
        if (searchPackIdx_ < 0 || (nPacks > 0 && searchPackIdx_ >= nPacks)) {
            searchPackIdx_ = 0;
        }
        const int nPresets = static_cast<int>(view_.appearancePresets.size());
        if (appSelectNewestPreset_ && view_.appearancePresets.size() > prevPresetCount) {
            selectedPresetIdx_ = nPresets - 1;
            appSelectNewestPreset_ = false;
        }
        if (nPresets <= 0) {
            selectedPresetIdx_ = 0;
        } else {
            selectedPresetIdx_ = std::clamp(selectedPresetIdx_, 0, nPresets - 1);
        }
        const int appTargetCount = (view_.sceneActive && !view_.actors.empty())
                                       ? static_cast<int>(view_.actors.size())
                                       : 2;
        appTargetIdx_ = std::clamp(appTargetIdx_, 0, std::max(0, appTargetCount - 1));

        const int nSaved = static_cast<int>(view_.savedChars.size());
        if (actorsSelectNewestSaved_ && view_.savedChars.size() > prevSavedCount) {
            selectedSavedIdx_ = nSaved - 1;
            actorsSelectNewestSaved_ = false;
        }
        if (nSaved <= 0) {
            selectedSavedIdx_ = 0;
            if (!renamingCastPreset_) setRenamingSavedLocked(false);
        } else {
            selectedSavedIdx_ = std::clamp(selectedSavedIdx_, 0, nSaved - 1);
        }
        const int nCastPresets = static_cast<int>(view_.castPresets.size());
        if (actorsSelectNewestCastPreset_ && view_.castPresets.size() > prevCastPresetCount) {
            selectedCastPresetIdx_ = nCastPresets - 1;
            actorsSelectNewestCastPreset_ = false;
        }
        if (nCastPresets <= 0) {
            selectedCastPresetIdx_ = 0;
            if (renamingCastPreset_) setRenamingSavedLocked(false);
        } else {
            selectedCastPresetIdx_ = std::clamp(selectedCastPresetIdx_, 0, nCastPresets - 1);
        }
        const int actorCnt = static_cast<int>(view_.actors.size());
        if (actorCnt <= 0) {
            actorsMenuTargetIdx_ = 0;
            alignActorIdx_       = 0;
        } else {
            actorsMenuTargetIdx_ = std::clamp(actorsMenuTargetIdx_, 0, actorCnt - 1);
            // alignActorIdx_: 0 = All Actors (Whole Scene), 1..actorCnt = individual actor slot 0..actorCnt-1
            alignActorIdx_       = std::clamp(alignActorIdx_, 0, actorCnt);
        }
        updateHighlightedActorLocked();
    }

    void setHeadMarker(const HeadMarkerView& hm) {
        std::lock_guard<std::mutex> lk(headMarkerMtx_);
        headMarker_ = hm;
    }

    int getHighlightedActorIndex() const {
        return highlightedActorIdx_.load(std::memory_order_relaxed);
    }

    void drainCommands(std::vector<UiCommand>& out) {
        std::lock_guard<std::mutex> lk(cmdMtx_);
        while (!cmdQueue_.empty()) {
            out.push_back(std::move(cmdQueue_.front()));
            cmdQueue_.pop_front();
        }
    }

    void pushCommand(UiCommand cmd) {
        std::lock_guard<std::mutex> lk(cmdMtx_);
        if (cmdQueue_.size() < 64) {
            cmdQueue_.push_back(std::move(cmd));
        }
    }

    // ---- Panel Control (callable from keyboardHandler or scriptMain) ----
    UiPanel currentPanel() const {
        std::lock_guard<std::mutex> lk(stateMtx_);
        return panel_;
    }

    bool isMenuOpen() const {
        std::lock_guard<std::mutex> lk(stateMtx_);
        return !allUiHidden_ && panel_ != UiPanel::NONE && panel_ != UiPanel::HUD_ONLY;
    }

    bool isAllUiHidden() const {
        return allUiHiddenAtomic_.load(std::memory_order_relaxed);
    }

    bool isBlindSceneNavActive() const {
        std::lock_guard<std::mutex> lk(stateMtx_);
        return allUiHidden_ && view_.sceneActive;
    }

    bool toggleAllUiHidden() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        allUiHidden_ = !allUiHidden_;
        allUiHiddenAtomic_.store(allUiHidden_, std::memory_order_relaxed);
        return allUiHidden_;
    }

    void setAllUiHidden(bool hidden) {
        std::lock_guard<std::mutex> lk(stateMtx_);
        allUiHidden_ = hidden;
        allUiHiddenAtomic_.store(hidden, std::memory_order_relaxed);
    }

    bool wantsKeyboardBlock() const {
        return isMenuOpen();
    }

    // Lock-free queries for onKey / kb_filter
    bool isSearchTyping() const {
        return searchTypingAtomic_.load(std::memory_order_relaxed);
    }

    bool isRenamingSaved() const {
        return renamingSavedAtomic_.load(std::memory_order_relaxed);
    }

    bool isRenamingContact() const {
        return renamingContactAtomic_.load(std::memory_order_relaxed);
    }

    bool isTextInputActive() const {
        return isSearchTyping() || isRenamingSaved() || isRenamingContact();
    }

    void beginContactRename(uint32_t contactId, const std::string& currentName) {
        if (contactId == 0) return;
        std::lock_guard<std::mutex> lk(stateMtx_);
        leaveSearchPanelLocked();
        setRenamingSavedLocked(false);
        clearPendingConfirmsLocked();
        rebindCapture_     = -1;
        searchQueueTarget_ = kSeqEditNone;
        renameContactId_   = contactId;
        const size_t copyLen = std::min(currentName.size(), static_cast<size_t>(kRenameBufMaxLen));
        if (copyLen > 0) {
            std::memcpy(renameBuf_, currentName.data(), copyLen);
        }
        renameBuf_[copyLen] = '\0';
        renameBufLen_       = static_cast<int>(copyLen);
        setRenamingContactLocked(true);
        panel_ = UiPanel::CONTACT_RENAME_MODAL;
        updateHighlightedActorLocked();
    }

    void openPanel(UiPanel p) {
        std::lock_guard<std::mutex> lk(stateMtx_);
        searchQueueTarget_ = kSeqEditNone;
        if (p == UiPanel::SCENE_MENU) {
            sceneMenuTab_ = 0;
        }
        setPanelLocked(p);
    }

    void togglePhotoStudio(int tab = -1) {
        std::lock_guard<std::mutex> lk(stateMtx_);
        if (panel_ == UiPanel::PHOTO_STUDIO_MENU && (tab < 0 || photoStudioTab_ == tab)) {
            panel_ = (view_.sceneActive && view_.hudVisible) ? UiPanel::HUD_ONLY : UiPanel::NONE;
            updateHighlightedActorLocked();
        } else {
            if (tab >= 0 && tab <= 1) {
                photoStudioTab_ = tab;
            }
            setPanelLocked(UiPanel::PHOTO_STUDIO_MENU);
        }
    }

    void closeMenu() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        rebindCapture_     = -1;
        searchQueueTarget_ = kSeqEditNone;
        leaveSearchPanelLocked();
        setRenamingSavedLocked(false);
        setRenamingContactLocked(false);
        panel_ = (view_.sceneActive && view_.hudVisible) ? UiPanel::HUD_ONLY : UiPanel::NONE;
        updateHighlightedActorLocked();
    }

    void closeMenuOnSceneEnd() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        view_.sceneActive = false;
        allUiHidden_ = false;
        allUiHiddenAtomic_.store(false, std::memory_order_relaxed);
        rebindCapture_     = -1;
        searchQueueTarget_ = kSeqEditNone;
        leaveSearchPanelLocked();
        setRenamingSavedLocked(false);
        setRenamingContactLocked(false);
        panel_ = UiPanel::NONE;
        updateHighlightedActorLocked();
    }

    void toggleMainMenu() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        searchQueueTarget_ = kSeqEditNone;
        if (panel_ != UiPanel::NONE && panel_ != UiPanel::HUD_ONLY) {
            leaveSearchPanelLocked();
            setRenamingSavedLocked(false);
            setRenamingContactLocked(false);
            panel_ = (view_.sceneActive && view_.hudVisible) ? UiPanel::HUD_ONLY : UiPanel::NONE;
            updateHighlightedActorLocked();
        } else {
            sceneMenuTab_ = 0;
            setPanelLocked(view_.sceneActive ? UiPanel::SCENE_MENU : UiPanel::START_MENU);
        }
    }

    void toggleHud() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        view_.hudVisible = !view_.hudVisible;
        if (panel_ == UiPanel::HUD_ONLY && !view_.hudVisible) {
            panel_ = UiPanel::NONE;
        } else if (panel_ == UiPanel::NONE && view_.sceneActive && view_.hudVisible) {
            panel_ = UiPanel::HUD_ONLY;
        }
    }

    // Blind scene-transition navigation while Master Hide-All-UI is active during a scene.
    // Walks strictly over view_.navItems (Up/Down/Enter/Space/Gamepad) so the user can switch
    // scenes blindly without ever hitting quick-actions (Settings / End Scene) by mistake.
    bool handleBlindSceneKey(DWORD vk, bool isUp) {
        if (isUp) return false;
        std::lock_guard<std::mutex> lk(stateMtx_);
        if (!allUiHidden_ || !view_.sceneActive) return false;

        const bool isNavUp   = (vk == VK_UP     || vk == VK_GAMEPAD_DPAD_UP);
        const bool isNavDown = (vk == VK_DOWN   || vk == VK_GAMEPAD_DPAD_DOWN);
        const bool isSelect  = (vk == VK_RETURN || vk == VK_SPACE || vk == VK_GAMEPAD_A);
        if (!isNavUp && !isNavDown && !isSelect) return false;

        const int navCount = static_cast<int>(view_.navItems.size());
        if (navCount <= 0) return true;

        if (cursor_ < 0 || cursor_ >= navCount) {
            cursor_ = 0;
            scroll_ = 0;
        }
        stepCursor(cursor_, scroll_, navCount, isNavUp, isNavDown);
        if (isSelect && cursor_ >= 0 && cursor_ < navCount) {
            const NavItemView& nav = view_.navItems[static_cast<size_t>(cursor_)];
            if (isBackNavItem(nav)) {
                preferBackNavOnNextScene_ = true;
                lastBackNavIcon_          = nav.iconPath;
            } else {
                preferBackNavOnNextScene_ = false;
                lastBackNavIcon_.clear();
            }
            UiCommand cmd;
            cmd.type   = UiCommandType::NAVIGATE_SCENE;
            cmd.strArg = nav.destinationId;
            pushCommand(std::move(cmd));
        }
        return true;
    }

    // Handles navigation keys when a menu panel is open (Up/Down/Left/Right/Enter/Backspace/Esc).
    // Returns true if the key was consumed by the active menu.
    bool handleMenuKey(DWORD vk, bool isUp) {
        if (isUp) return false;

        std::lock_guard<std::mutex> lk(stateMtx_);
        if (panel_ == UiPanel::NONE || panel_ == UiPanel::HUD_ONLY) return false;

        // ---- Active text-typing mode inside SEARCH_MENU ----
        if (panel_ == UiPanel::SEARCH_MENU && searchTyping_) {
            handleSearchTypingKeyLocked(vk);
            return true;  // Always swallow all keys while typing
        }

        // ---- Active inline rename mode inside ACTORS_MENU ----
        if (panel_ == UiPanel::ACTORS_MENU && renamingSaved_) {
            handleActorsRenameKeyLocked(vk);
            return true;  // Always swallow all keys while renaming
        }

        // ---- Active inline rename mode inside SEQUENCES_MENU ----
        if (panel_ == UiPanel::SEQUENCES_MENU && renamingSeq_) {
            handleSeqRenameKeyLocked(vk);
            return true;  // Always swallow all keys while renaming
        }

        // ---- Active contact rename modal (from Phone Contacts) ----
        if (panel_ == UiPanel::CONTACT_RENAME_MODAL && renamingContact_) {
            handleContactRenameKeyLocked(vk);
            return true;  // Always swallow all keys while typing new contact name
        }

        const bool isNavUp    = (vk == VK_UP    || vk == VK_GAMEPAD_DPAD_UP);
        const bool isNavDown  = (vk == VK_DOWN  || vk == VK_GAMEPAD_DPAD_DOWN);
        const bool isNavLeft  = (vk == VK_LEFT  || vk == VK_GAMEPAD_DPAD_LEFT);
        const bool isNavRight = (vk == VK_RIGHT || vk == VK_GAMEPAD_DPAD_RIGHT);
        const bool isSelect   = (vk == VK_RETURN || vk == VK_SPACE || vk == VK_GAMEPAD_A);
        const bool isBack     = (vk == VK_ESCAPE || vk == VK_BACK || vk == VK_GAMEPAD_B);
        const bool shiftDown  = scancode::rawKeyDown(VK_SHIFT);

        // SCENE_MENU compact mode toggle (Tab): keeps only the scene transitions list
        if (panel_ == UiPanel::SCENE_MENU && vk == VK_TAB) {
            sceneMenuCompact_ = !sceneMenuCompact_;
            if (sceneMenuCompact_) sceneMenuTab_ = 0;
            const int total = sceneMenuRowCount(view_, sceneMenuTab_, sceneMenuCompact_);
            clampScroll(cursor_, scroll_, total);
            return true;
        }

        // SEARCH_MENU-only controls: text search (/ / F / Tab), quick clear (Del),
        // fast pack switching (Q/E) & fast paging (PgUp/PgDn/Home/End)
        const bool isSearchPanel = (panel_ == UiPanel::SEARCH_MENU);
        if (isSearchPanel && (vk == VK_OEM_2 || vk == 'F' || vk == VK_TAB)) {
            setSearchTypingLocked(true);
            return true;
        }
        if (isSearchPanel && vk == VK_DELETE) {
            if (searchQueryLen_ > 0) {
                clearSearchQueryLocked();
            } else if (searchQueueTarget_ != kSeqEditNone) {
                UiCommand cmd{};
                cmd.type   = UiCommandType::SEQ_QUEUE_UNDO;
                cmd.intArg = searchQueueTarget_;
                pushCommand(std::move(cmd));
            }
            return true;
        }
        if (isSearchPanel && (vk == 'R' || vk == VK_GAMEPAD_Y)) {  // stage filter (Shift+R = back)
            cycleSearchStageLocked(shiftDown ? -1 : +1);
            return true;
        }
        if (isSearchPanel && (vk == 'G')) {  // curated group filter (Shift+G = back)
            cycleSearchGroupLocked(shiftDown ? -1 : +1);
            return true;
        }
        if (isSearchPanel && (vk == 'N') && searchQueueTarget_ == kSeqEditNone) {  // random scene from active group
            UiCommand cmd{};
            cmd.type   = UiCommandType::JUMP_RANDOM_IN_GROUP;
            cmd.intArg = static_cast<int>(searchGroup_);
            pushCommand(std::move(cmd));
            if (view_.sceneActive) {
                setPanelLocked(UiPanel::SCENE_MENU);
            }
            return true;
        }
        if (isSearchPanel && (vk == 'X' || vk == VK_GAMEPAD_X)) {  // expand / fold a sequence
            toggleSearchExpandLocked();
            return true;
        }
        const bool isSearchQuickAdd  = isSearchPanel && (vk == VK_OEM_PLUS || vk == VK_ADD || vk == VK_INSERT);
        const bool isSearchQueueUndo = isSearchPanel && (searchQueueTarget_ != kSeqEditNone) && (vk == 'Z');
        const bool isSearchPreview   = isSearchPanel && (searchQueueTarget_ != kSeqEditNone) && (vk == 'P');
        const bool isSearchFavToggle = isSearchPanel && (vk == 'V');

        const bool isQEPrev = (vk == 'Q' || vk == VK_GAMEPAD_LEFT_SHOULDER);
        const bool isQENext = (vk == 'E' || vk == VK_GAMEPAD_RIGHT_SHOULDER);
        const bool isDelKey = (vk == VK_DELETE);

        const bool isSceneQE         = (panel_ == UiPanel::SCENE_MENU && !sceneMenuCompact_) && (isQEPrev || isQENext);
        const bool isAlignQE         = (panel_ == UiPanel::ALIGN_MENU) && (isQEPrev || isQENext);
        const bool isFluidsQE        = (panel_ == UiPanel::FLUIDS_MENU) && (isQEPrev || isQENext);
        const bool isSettingsQE      = (panel_ == UiPanel::SETTINGS_MENU && settingsCat_ >= 0) && (isQEPrev || isQENext);
        const bool isAppearanceQE    = (panel_ == UiPanel::APPEARANCE_MENU) && (isQEPrev || isQENext);
        const bool isAppearanceDel   = (panel_ == UiPanel::APPEARANCE_MENU) && isDelKey;
        const bool isActorsQE        = (panel_ == UiPanel::ACTORS_MENU) && (isQEPrev || isQENext);
        const bool isActorsDel       = (panel_ == UiPanel::ACTORS_MENU) && isDelKey;
        const bool isPhotoQE         = (panel_ == UiPanel::PHOTO_STUDIO_MENU) && (isQEPrev || isQENext);
        const bool isWardrobeQE      = (panel_ == UiPanel::WARDROBE_MENU) && (isQEPrev || isQENext);
        const bool isWardrobeDel     = (panel_ == UiPanel::WARDROBE_MENU) && isDelKey;
        const bool isFluidDel        = (panel_ == UiPanel::FLUIDS_MENU) && isDelKey;
        const bool isSeqDel          = (panel_ == UiPanel::SEQUENCES_MENU) && isDelKey;
        const bool isSeqMoveUp       = (panel_ == UiPanel::SEQUENCES_MENU) && (seqEditIdx_ != kSeqEditNone) && isQEPrev;
        const bool isSeqMoveDown     = (panel_ == UiPanel::SEQUENCES_MENU) && (seqEditIdx_ != kSeqEditNone) && isQENext;

        const bool isPackPrev    = isSearchPanel && isQEPrev;
        const bool isPackNext    = isSearchPanel && isQENext;
        const bool isPageUp      = isSearchPanel && (vk == VK_PRIOR || vk == VK_GAMEPAD_LEFT_TRIGGER);
        const bool isPageDown    = isSearchPanel && (vk == VK_NEXT  || vk == VK_GAMEPAD_RIGHT_TRIGGER);
        const bool isJumpHome    = isSearchPanel && (vk == VK_HOME);
        const bool isJumpEnd     = isSearchPanel && (vk == VK_END);

        if (!isNavUp && !isNavDown && !isNavLeft && !isNavRight && !isSelect && !isBack &&
            !isPackPrev && !isPackNext && !isPageUp && !isPageDown && !isJumpHome && !isJumpEnd &&
            !isSearchQuickAdd && !isSearchQueueUndo && !isSearchPreview && !isSearchFavToggle &&
            !isSceneQE && !isAlignQE && !isFluidsQE && !isSettingsQE &&
            !isAppearanceQE && !isAppearanceDel && !isActorsQE && !isActorsDel &&
            !isPhotoQE && !isWardrobeQE && !isWardrobeDel && !isFluidDel && !isSeqDel &&
            !isSeqMoveUp && !isSeqMoveDown) {
            return false;
        }

        if (isBack) {
            clearPendingConfirmsLocked();
            if (panel_ == UiPanel::SETTINGS_MENU && settingsCat_ >= 0) {
                rebindCapture_  = -1;
                settingsCat_    = -1;
                settingsSubTab_ = 0;
                if (settingsFromSceneTab_ && view_.sceneActive) {
                    settingsFromSceneTab_ = false;
                    setPanelLocked(UiPanel::SCENE_MENU);
                    sceneMenuTab_ = 3;
                    cursor_       = settingsDirCursor_;
                    scroll_       = settingsDirScroll_;
                } else {
                    settingsFromSceneTab_ = false;
                    cursor_               = settingsDirCursor_;
                    scroll_               = settingsDirScroll_;
                }
            } else if (panel_ == UiPanel::SEARCH_MENU && searchQueueTarget_ != kSeqEditNone) {
                const int retTarget = searchQueueTarget_;
                setPanelLocked(UiPanel::SEQUENCES_MENU);
                seqEditIdx_ = retTarget;
                cursor_     = 0;
                scroll_     = 0;
            } else if (panel_ == UiPanel::SEQUENCES_MENU && seqEditIdx_ != kSeqEditNone) {
                seqEditIdx_ = kSeqEditNone;
                cursor_     = seqSavedCursor_;
                scroll_     = seqSavedScroll_;
            } else if (panel_ == UiPanel::ALIGN_MENU || panel_ == UiPanel::SEARCH_MENU ||
                       panel_ == UiPanel::FURNITURE_MENU || panel_ == UiPanel::SETTINGS_MENU ||
                       panel_ == UiPanel::KEYBINDS_MENU || panel_ == UiPanel::APPEARANCE_MENU ||
                       panel_ == UiPanel::BODY_MORPH_MENU || panel_ == UiPanel::ACTORS_MENU ||
                       panel_ == UiPanel::PHOTO_STUDIO_MENU || panel_ == UiPanel::WARDROBE_MENU ||
                       panel_ == UiPanel::FLUIDS_MENU || panel_ == UiPanel::SEQUENCES_MENU) {
                setPanelLocked(view_.sceneActive ? UiPanel::SCENE_MENU : UiPanel::START_MENU);
            } else {
                panel_ = (view_.sceneActive && view_.hudVisible) ? UiPanel::HUD_ONLY : UiPanel::NONE;
                updateHighlightedActorLocked();
            }
            return true;
        }

        switch (panel_) {
            case UiPanel::START_MENU:
                handleStartMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect);
                break;
            case UiPanel::SCENE_MENU:
                handleSceneMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                           isSceneQE && isQEPrev, isSceneQE && isQENext, shiftDown);
                break;
            case UiPanel::ALIGN_MENU:
                handleAlignMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                           isAlignQE && isQEPrev, isAlignQE && isQENext, shiftDown);
                break;
            case UiPanel::SEARCH_MENU:
                handleSearchMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                            isPackPrev, isPackNext, isPageUp, isPageDown, isJumpHome, isJumpEnd,
                                            shiftDown, isSearchQuickAdd, isSearchQueueUndo, isSearchPreview,
                                            isSearchFavToggle);
                break;
            case UiPanel::FURNITURE_MENU:
                handleFurnitureMenuInputLocked(isNavUp, isNavDown, isSelect);
                break;
            case UiPanel::SETTINGS_MENU:
                handleSettingsMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                              isSettingsQE && isQEPrev, isSettingsQE && isQENext, shiftDown);
                break;
            case UiPanel::APPEARANCE_MENU:
                handleAppearanceMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                                isAppearanceQE && isQEPrev, isAppearanceQE && isQENext,
                                                isAppearanceDel, shiftDown);
                break;
            case UiPanel::ACTORS_MENU:
                handleActorsMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                            isActorsQE && isQEPrev, isActorsQE && isQENext,
                                            isActorsDel, shiftDown);
                break;
            case UiPanel::PHOTO_STUDIO_MENU:
                handlePhotoStudioMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                                 isPhotoQE && isQEPrev, isPhotoQE && isQENext, shiftDown);
                break;
            case UiPanel::SEQUENCES_MENU:
                handleSequencesMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect, isSeqDel,
                                               shiftDown, isSeqMoveUp, isSeqMoveDown);
                break;
            case UiPanel::WARDROBE_MENU:
                handleWardrobeMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                              isWardrobeQE && isQEPrev, isWardrobeQE && isQENext, isWardrobeDel);
                break;
            case UiPanel::FLUIDS_MENU:
                handleFluidsMenuInputLocked(isNavUp, isNavDown, isNavLeft, isNavRight, isSelect,
                                            isFluidsQE && isQEPrev, isFluidsQE && isQENext, isFluidDel, shiftDown);
                break;
            default:
                break;
        }
        return true;
    }

    // ---- Smooth Analog Gamepad Stick Control for Sliders & Alignment (VISF-style) ----
    // Called every tick from tickGamepad() while a menu is open.
    //   - ALIGN_MENU: Right Stick X/Y smoothly move X/Y, LT/RT move Z (or Rot while RB is held),
    //     and Left Stick X smoothly adjusts the currently highlighted axis row (2..6).
    //   - Slider/Value menus (BODY_MORPH_MENU, PHOTO_STUDIO_MENU, SETTINGS_MENU, APPEARANCE_MENU,
    //     ACTORS_MENU): Right Stick X drives proportional smooth stepping (2..26 steps/sec, zero
    //     initial repeat delay) while D-Pad Left/Right keeps crisp 1-step precision.
    void setGamepadAlignBoost(bool boost) {
        std::lock_guard<std::mutex> lk(stateMtx_);
        gamepadAlignBoost_ = boost;
    }

    bool handleGamepadAnalogMenu(float lx, float ly, float rx, float ry,
                                 float lt, float rt, bool lbHeld, bool rbHeld, float dtSec,
                                 bool boostHeld = false) {
        if (dtSec <= 0.0f || dtSec > 0.25f) dtSec = 0.016f;
        std::lock_guard<std::mutex> lk(stateMtx_);
        if (panel_ == UiPanel::NONE) return false;
        if (rebindCapture_ >= 0) return false;

        auto curve = [](float v) -> float {
            const float a = std::fabs(v);
            if (a < 0.08f) return 0.0f;
            return (v >= 0.0f ? 1.0f : -1.0f) * a * a;
        };

        bool consumed = false;

        if (panel_ == UiPanel::ALIGN_MENU) {
            const int actorCount  = std::max(1, static_cast<int>(view_.alignSlots.size()));
            const int targetCount = actorCount + 1;
            alignActorIdx_ = std::clamp(alignActorIdx_, 0, targetCount - 1);
            alignStepIdx_  = std::clamp(alignStepIdx_, 0, kAlignStepCount - 1);
            const bool wholeScene = (alignActorIdx_ == 0);
            const int  slot       = alignActorIdx_ - 1;
            const float speedMul  = boostHeld ? gamepad::kAlignBoostMultiplier
                                              : (lbHeld ? gamepad::kAlignFineMultiplier : 1.0f);
            // Base continuous speed scales with selected Align Step (10 steps/sec at full stick tilt)
            const float posRate   = kAlignPosSteps[alignStepIdx_] * 10.0f * speedMul;
            const float rotRate   = kAlignRotSteps[alignStepIdx_] * 10.0f * speedMul;
            const float sclRate   = kAlignSclSteps[alignStepIdx_] * 10.0f * speedMul;

            auto emitAxis = [&](int axis, float delta) {
                if (std::fabs(delta) < 1e-6f) return;
                UiCommand cmd{};
                cmd.type     = wholeScene ? UiCommandType::SCENE_SHIFT : UiCommandType::ALIGN_ADJUST;
                cmd.intArg   = wholeScene ? 0 : slot;
                cmd.subArg   = axis;
                cmd.floatArg = delta;
                pushCommand(std::move(cmd));
                consumed = true;
            };

            const float crx = curve(rx);
            const float cry = curve(ry);
            if (crx != 0.0f) emitAxis(0, crx * posRate * dtSec);  // X (Left/Right)
            if (cry != 0.0f) emitAxis(1, cry * posRate * dtSec);  // Y (Fwd/Back)

            const float trig = rt - lt;
            if (std::fabs(trig) > 0.06f) {
                if (rbHeld) emitAxis(3, trig * rotRate * dtSec);  // Rotation
                else        emitAxis(2, trig * posRate * dtSec);  // Z (Up/Down)
            }

            // Left Stick X smoothly adjusts highlighted axis row (2=X,3=Y,4=Z,5=Rot,6=Tilt Fwd,7=Tilt Side,8=Scale)
            if (cursor_ >= 2 && cursor_ <= (wholeScene ? 5 : 8) &&
                std::fabs(lx) > 0.15f && std::fabs(lx) > std::fabs(ly) * 1.15f) {
                const int axis = kAlignRowAxis[cursor_ - 2];
                const float rate = (axis == 3 || axis == 6 || axis == 7) ? rotRate : ((axis == 4) ? sclRate : posRate);
                emitAxis(axis, curve(lx) * rate * dtSec);
            }
            return consumed;
        }

        // Smooth proportional analog scrolling on slider/value menus via Right Stick X
        const bool isSettingsSlider =
            (panel_ == UiPanel::SETTINGS_MENU && settingsCat_ >= 0 &&
             !(settingsCat_ == static_cast<int>(SettingsCat::CONTROLS) && settingsSubTab_ == 0));
        const bool isSliderPanel =
            (panel_ == UiPanel::PHOTO_STUDIO_MENU ||
             isSettingsSlider                     ||
             panel_ == UiPanel::APPEARANCE_MENU   ||
             panel_ == UiPanel::ACTORS_MENU);
        static float s_sliderAccum = 0.0f;
        if (!isSliderPanel) {
            s_sliderAccum = 0.0f;
            return false;
        }

        if (std::fabs(rx) > 0.14f && std::fabs(rx) >= std::fabs(ry) * 0.7f) {
            const float speedMul = lbHeld ? 0.35f : (rbHeld ? 1.8f : 1.0f);
            const float sign     = (rx >= 0.0f) ? 1.0f : -1.0f;
            const float mag      = std::pow(std::fabs(rx), 1.6f);
            // Smooth continuous rate: ~1.5 steps/sec at light tilt up to ~24 steps/sec at full tilt
            const float stepsPerSec = (1.5f + mag * 22.5f) * speedMul;
            if ((s_sliderAccum > 0.0f && sign < 0.0f) || (s_sliderAccum < 0.0f && sign > 0.0f)) {
                s_sliderAccum = 0.0f;
            }
            s_sliderAccum += sign * stepsPerSec * dtSec;

            int steps = static_cast<int>(s_sliderAccum);
            if (steps != 0) {
                s_sliderAccum -= static_cast<float>(steps);
                const bool goRight = (steps > 0);
                const int  n       = std::min(std::abs(steps), 4);
                for (int i = 0; i < n; ++i) {
                    switch (panel_) {
                        case UiPanel::PHOTO_STUDIO_MENU:
                            handlePhotoStudioMenuInputLocked(false, false, !goRight, goRight, false, false, false, false);
                            break;
                        case UiPanel::SETTINGS_MENU:
                            handleSettingsMenuInputLocked(false, false, !goRight, goRight, false, false, false, false);
                            break;
                        case UiPanel::APPEARANCE_MENU:
                            handleAppearanceMenuInputLocked(false, false, !goRight, goRight, false, false, false, false, false);
                            break;
                        case UiPanel::ACTORS_MENU:
                            handleActorsMenuInputLocked(false, false, !goRight, goRight, false, false, false, false, false);
                            break;
                        default:
                            break;
                    }
                }
                consumed = true;
            }
        } else {
            s_sliderAccum = 0.0f;
        }
        return consumed;
    }

    // ---- VISF-Style Quick-Alignment While OSD Menu Is Closed (Gamepad) ----
    // holdMode == false (Toggle LB+R3): LS X/Y -> X/Y, LT/RT -> Z, RS X -> Rot, RS Y -> Tilt Fwd (single actor),
    //   D-Pad L/R -> cycle target (All Actors / Actor N), D-Pad U/D -> cycle step, A -> Save, Y -> Reset.
    // holdMode == true (Hold LB): RS X/Y -> X/Y, LT/RT -> Z (RB+LT/RT -> Rot), D-Pad L/R -> cycle target.
    bool handleGamepadQuickAlign(float lx, float ly, float rx, float ry,
                                 float lt, float rt, bool rbHeld, bool holdMode,
                                 bool dpadLeft, bool dpadRight, bool dpadUp, bool dpadDown,
                                 bool btnA, bool btnY, float dtSec,
                                 std::string& outStatus,
                                 bool boostHeld = false) {
        if (dtSec <= 0.0f || dtSec > 0.25f) dtSec = 0.016f;
        std::lock_guard<std::mutex> lk(stateMtx_);
        if (!view_.sceneActive) return false;

        const int actorCount  = std::max(1, static_cast<int>(view_.alignSlots.size()));
        const int targetCount = actorCount + 1;  // 0 = All Actors (Scene), 1..N = individual actor
        alignActorIdx_ = std::clamp(alignActorIdx_, 0, targetCount - 1);
        alignStepIdx_  = std::clamp(alignStepIdx_, 0, kAlignStepCount - 1);

        bool changed = false;
        if (dpadLeft || dpadRight) {
            alignActorIdx_ = (alignActorIdx_ + (dpadRight ? +1 : -1) + targetCount) % targetCount;
            changed = true;
        }
        if (!holdMode && (dpadUp || dpadDown)) {
            alignStepIdx_ = (alignStepIdx_ + (dpadUp ? +1 : -1) + kAlignStepCount) % kAlignStepCount;
            changed = true;
        }

        const bool wholeScene = (alignActorIdx_ == 0);
        const int  slot       = alignActorIdx_ - 1;
        const float speedMul  = boostHeld ? gamepad::kAlignBoostMultiplier : 1.0f;
        const float posRate   = kAlignPosSteps[alignStepIdx_] * 10.0f * speedMul;
        const float rotRate   = kAlignRotSteps[alignStepIdx_] * 10.0f * speedMul;

        auto curve = [](float v) -> float {
            const float a = std::fabs(v);
            if (a < 0.08f) return 0.0f;
            return (v >= 0.0f ? 1.0f : -1.0f) * a * a;
        };
        auto emitAxis = [&](int axis, float delta) {
            if (std::fabs(delta) < 1e-6f) return;
            UiCommand cmd{};
            cmd.type     = wholeScene ? UiCommandType::SCENE_SHIFT : UiCommandType::ALIGN_ADJUST;
            cmd.intArg   = wholeScene ? 0 : slot;
            cmd.subArg   = axis;
            cmd.floatArg = delta;
            pushCommand(std::move(cmd));
            changed = true;
        };

        if (holdMode) {
            const float crx = curve(rx);
            const float cry = curve(ry);
            const float clx = curve(lx);
            const float cly = curve(ly);
            if (crx != 0.0f) emitAxis(0, crx * posRate * dtSec);
            if (cry != 0.0f) emitAxis(1, cry * posRate * dtSec);
            if (clx != 0.0f) emitAxis(3, clx * rotRate * dtSec);
            if (!wholeScene && cly != 0.0f) emitAxis(6, cly * rotRate * dtSec);  // Pitch / Tilt Fwd
            const float trig = rt - lt;
            if (std::fabs(trig) > 0.06f) {
                if (rbHeld) emitAxis(3, trig * rotRate * dtSec);
                else        emitAxis(2, trig * posRate * dtSec);
            }
        } else {
            const float clx = curve(lx);
            const float cly = curve(ly);
            const float crx = curve(rx);
            const float cry = curve(ry);
            if (clx != 0.0f) emitAxis(0, clx * posRate * dtSec);
            if (cly != 0.0f) emitAxis(1, cly * posRate * dtSec);
            const float trig = rt - lt;
            if (std::fabs(trig) > 0.06f) emitAxis(2, trig * posRate * dtSec);
            if (crx != 0.0f) emitAxis(3, crx * rotRate * dtSec);
            if (!wholeScene && cry != 0.0f) emitAxis(6, cry * rotRate * dtSec);  // Pitch / Tilt Fwd
            if (btnA) {
                pushCommand({UiCommandType::ALIGN_SAVE});
                changed = true;
            }
            if (btnY) {
                if (wholeScene) pushCommand({UiCommandType::SCENE_SHIFT_RESET});
                else            pushCommand({UiCommandType::ALIGN_RESET, slot});
                changed = true;
            }
        }

        std::string targetNm;
        if (wholeScene) {
            targetNm = i18n::tr(i18n::Str::AlignAllScene);
        } else if (slot >= 0 && slot < static_cast<int>(view_.actors.size()) &&
                   !view_.actors[static_cast<size_t>(slot)].label.empty()) {
            targetNm = view_.actors[static_cast<size_t>(slot)].label;
        } else {
            targetNm = std::string(i18n::tr(i18n::Str::ActorLabel)) + " " + std::to_string(slot + 1);
        }
        char buf[240];
        std::snprintf(buf, sizeof(buf),
                      i18n::tr(holdMode ? i18n::Str::QuickAlignHoldFmt : i18n::Str::QuickAlignToggleFmt),
                      targetNm.c_str());
        outStatus = buf;
        if (boostHeld) {
            outStatus += " [3x]";
        }
        return changed;
    }

    // ---- Keybind capture bridge (called from the keyboard-handler thread) ----
    // While capturing, the next key press from onKey replaces the selected bind.
    int rebindCaptureIndex() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        return rebindCapture_;
    }
    void cancelRebindCapture() {
        std::lock_guard<std::mutex> lk(stateMtx_);
        rebindCapture_ = -1;
    }
    bool applyRebindCapture(DWORD vk) {
        std::lock_guard<std::mutex> lk(stateMtx_);
        if (rebindCapture_ < 0 || rebindCapture_ >= kKeybindCount) { rebindCapture_ = -1; return false; }
        // Guard against accidental menu-navigation / modifier / system key rebinds (e.g. VK_DOWN = 0x28!)
        switch (vk) {
            case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
            case VK_RETURN: case VK_BACK: case VK_TAB:
            case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
            case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
            case VK_MENU: case VK_LMENU: case VK_RMENU:
            case VK_LWIN: case VK_RWIN: case VK_SNAPSHOT: case VK_CAPITAL:
                return false;
            default:
                break;
        }
        view_.settings.*(keybindRows()[rebindCapture_].field) = vk;
        rebindCapture_ = -1;
        pushSaveConfigLocked();
        return true;
    }

    // ---- uiScriptMain-side Renderer (ZERO native calls!) ----
    // Returns true while any menu, active scene HUD, or status banner needs per-frame rendering;
    // returns false when completely idle so uiScriptMain can sleep cooperatively (WAIT(25)).
    bool renderFrame() {
        const ULONGLONG nowMs = GetTickCount64();

        UiViewState st;
        UiPanel     curPanel = UiPanel::NONE;
        int         cursor   = 0;
        int         scroll   = 0;
        int         alignActor = 0;
        int         alignStep  = 1;
        SceneCategory searchCat = SceneCategory::ALL;
        int         searchPack  = 0;
        SceneStage  searchStg   = SceneStage::ALL;
        ostim::CuratedGroup searchGrp = ostim::CuratedGroup::All;
        int         searchExp   = -1;
        char        searchQ[kSearchQueryCap] = {};
        int         searchQLen  = 0;
        bool        searchType  = false;
        int         settingsCat = -1;
        int         settingsSub = 0;
        ULONGLONG   settingsResetConfirmMs = 0;
        int         rebindCap   = -1;
        int         appTab      = 0;
        int         appMorphGrp = 0;
        int         appTarget   = 0;
        int         appPreset   = 0;
        ULONGLONG   appDelConfirmMs = 0;
        ULONGLONG   appMorphResetConfirmMs = 0;
        int         actorsTab   = 0;
        int         actorsTarget = 0;
        int         savedIdx     = 0;
        int         castPresetIdx = 0;
        ULONGLONG   actorsDelConfirmMs = 0;
        bool        renaming     = false;
        bool        renamingCast = false;
        int         sceneTab     = 0;
        bool        sceneCompact = false;
        int         photoTab     = 0;
        int         photoActor   = 0;
        int         customLight  = 0;
        int         wardrobeTab  = 0;
        int         wardrobeAct  = 0;
        int         wardrobeDelIdx = -1;
        ULONGLONG   wardrobeDelMs  = 0;
        int         fluidAct     = 0;
        int         fluidAmt     = 0;
        int         seqEdit      = kSeqEditNone;
        int         seqDelIdx    = -1;
        ULONGLONG   seqDelMs     = 0;
        bool        renamingSeq  = false;
        int         searchQueueT = kSeqEditNone;
        char        renameBuf[kRenameBufCap] = {};

        {
            std::lock_guard<std::mutex> lk(stateMtx_);
            if (allUiHidden_) {
                return view_.sceneActive;  // Master Hide-All-UI active: render nothing
            }
            const bool hasBanner = (!view_.statusBanner.empty() && nowMs < view_.statusBannerUntilMs);
            if (panel_ == UiPanel::NONE && !hasBanner) {
                return view_.sceneActive;  // Zero allocations & zero copies while idle!
            }
            st            = view_;
            curPanel      = panel_;
            cursor        = cursor_;
            scroll        = scroll_;
            alignActor    = alignActorIdx_;
            alignStep     = alignStepIdx_;
            searchCat     = searchCategory_;
            searchPack    = searchPackIdx_;
            searchStg     = searchStage_;
            searchGrp     = searchGroup_;
            searchExp     = searchExpandedIdx_;
            std::memcpy(searchQ, searchQuery_, sizeof(searchQ));
            searchQLen    = searchQueryLen_;
            searchType    = searchTyping_;
            settingsCat   = settingsCat_;
            settingsSub   = settingsSubTab_;
            settingsResetConfirmMs = settingsResetConfirmMs_;
            rebindCap     = rebindCapture_;
            appTab        = appTab_;
            appMorphGrp   = appMorphGroup_;
            appTarget     = appTargetIdx_;
            appPreset     = selectedPresetIdx_;
            appDelConfirmMs = appDelConfirmMs_;
            appMorphResetConfirmMs = appMorphResetConfirmMs_;
            actorsTab     = actorsTab_;
            actorsTarget  = actorsMenuTargetIdx_;
            savedIdx      = selectedSavedIdx_;
            castPresetIdx = selectedCastPresetIdx_;
            actorsDelConfirmMs = actorsDelConfirmMs_;
            renaming      = renamingSaved_;
            renamingCast  = renamingCastPreset_;
            sceneTab      = sceneMenuTab_;
            sceneCompact  = sceneMenuCompact_;
            photoTab      = photoStudioTab_;
            photoActor    = photoActorIdx_;
            customLight   = photoLightSlot_;
            wardrobeTab   = wardrobeTab_;
            wardrobeAct   = wardrobeActorIdx_;
            wardrobeDelIdx = wardrobeDelConfirmIdx_;
            wardrobeDelMs  = wardrobeDelConfirmMs_;
            fluidAct      = fluidActorIdx_;
            fluidAmt      = fluidAmount_;
            seqEdit       = seqEditIdx_;
            seqDelIdx     = seqDelConfirmIdx_;
            seqDelMs      = seqDelConfirmMs_;
            renamingSeq   = renamingSeq_;
            searchQueueT  = searchQueueTarget_;
            std::memcpy(renameBuf, renameBuf_, sizeof(renameBuf));
        }

        HeadMarkerView hm{};
        if (st.sceneActive &&
            (curPanel == UiPanel::APPEARANCE_MENU ||
             curPanel == UiPanel::ACTORS_MENU ||
             curPanel == UiPanel::ALIGN_MENU ||
             curPanel == UiPanel::WARDROBE_MENU ||
             curPanel == UiPanel::FLUIDS_MENU ||
             (curPanel == UiPanel::PHOTO_STUDIO_MENU && photoTab == 0))) {
            std::lock_guard<std::mutex> lk(headMarkerMtx_);
            hm = headMarker_;
        }

        if (!st.dataDir.empty()) {
            iconCache_.setDataDir(st.dataDir);
        }
        iconCache_.beginFrame(2);

        // 3D -> 2D head pointer over currently highlighted actor (drawn behind menu panels)
        if (hm.visible) {
            drawHeadMarker(hm);
        }

        // Draw Excitement HUD when scene is active; auto-hide bottom hotkey strip whenever a menu is open!
        if (st.sceneActive && st.hudVisible && curPanel != UiPanel::NONE) {
            if (st.settings.showExcitementBars) {
                drawExcitementHud(st, nowMs, sceneCompact && curPanel == UiPanel::SCENE_MENU);
            }
            if (curPanel == UiPanel::HUD_ONLY && st.settings.showKeyHints > 0) {
                drawHotkeyStrip(st);
            }
        }

        // Draw active interactive panel
        switch (curPanel) {
            case UiPanel::START_MENU:
                drawStartMenu(st, cursor, castPresetIdx);
                break;
            case UiPanel::SCENE_MENU:
                drawSceneMenu(st, cursor, scroll, sceneTab, sceneCompact, settingsResetConfirmMs, nowMs);
                break;
            case UiPanel::ALIGN_MENU:
                drawAlignMenu(st, cursor, alignActor, alignStep);
                break;
            case UiPanel::SEARCH_MENU:
                drawSearchMenu(st, cursor, scroll, searchCat, searchPack, searchQ, searchQLen, searchType, nowMs,
                               searchStg, searchExp, searchQueueT, searchGrp);
                break;
            case UiPanel::FURNITURE_MENU:
                drawFurnitureMenu(st, cursor, scroll);
                break;
            case UiPanel::SETTINGS_MENU:
                drawSettingsMenu(st, cursor, scroll, settingsCat, settingsSub, rebindCap, settingsResetConfirmMs, nowMs);
                break;
            case UiPanel::APPEARANCE_MENU:
                drawAppearanceMenu(st, cursor, scroll, appTab, appMorphGrp, appTarget, appPreset,
                                   appDelConfirmMs, appMorphResetConfirmMs, nowMs);
                break;
            case UiPanel::ACTORS_MENU:
                drawActorsMenu(st, cursor, scroll, actorsTab, actorsTarget, savedIdx, castPresetIdx,
                               renaming, renamingCast, renameBuf, actorsDelConfirmMs, nowMs);
                break;
            case UiPanel::PHOTO_STUDIO_MENU:
                drawPhotoStudioMenu(st, cursor, scroll, photoTab, photoActor, customLight);
                break;
            case UiPanel::SEQUENCES_MENU:
                drawSequencesMenu(st, cursor, scroll, seqEdit, seqDelIdx, seqDelMs, renamingSeq, renameBuf, nowMs);
                break;
            case UiPanel::WARDROBE_MENU:
                drawWardrobeMenu(st, cursor, scroll, wardrobeTab, wardrobeAct, wardrobeDelIdx, wardrobeDelMs, nowMs);
                break;
            case UiPanel::FLUIDS_MENU:
                drawFluidsMenu(st, cursor, scroll, fluidAct, fluidAmt);
                break;
            case UiPanel::CONTACT_RENAME_MODAL:
                drawContactRenameModal(renameBuf, nowMs);
                break;
            default:
                break;
        }

        // Transient status banner at top-center
        if (!st.statusBanner.empty() && nowMs < st.statusBannerUntilMs) {
            drawStatusBanner(st.statusBanner);
        }
        return true;
    }

private:
    static constexpr int   kAlignStepCount = 6;
    static constexpr float kAlignPosSteps[kAlignStepCount] = {0.005f, 0.01f, 0.05f, 0.10f, 0.25f, 0.50f};
    // ALIGN_MENU rows 2..8 (one actor) -> ALIGN_ADJUST axis: X, Y, Z, Rot, Tilt Fwd, Tilt Side, Scale
    static constexpr int   kAlignRowAxis[7] = {0, 1, 2, 3, 6, 7, 4};
    static constexpr float kAlignRotSteps[kAlignStepCount] = {1.0f,   5.0f,  15.0f, 30.0f, 45.0f, 90.0f};
    static constexpr float kAlignSclSteps[kAlignStepCount] = {0.005f, 0.01f, 0.02f, 0.05f, 0.05f, 0.10f};
    static constexpr int   kSearchQueryCap        = 64;
    static constexpr int   kSearchQueryMaxLen     = kSearchQueryCap - 1;
    static constexpr int   kRenameBufCap          = 48;
    static constexpr int   kRenameBufMaxLen       = kRenameBufCap - 1;

    // ---- Categorized OStim Settings Descriptors (9 categories + sub-tabs) ----
    enum class SettingKind : uint8_t {
        Bool = 0,
        Language,     // Auto (GTA) + 13 languages, live-applied & saved immediately
        VsuMode,      // 0=Off, 1=Staged, 2=BottomOnly
        KeyHintsMode, // 0=Off, 1=Compact, 2=Full
        LightMode,    // 0=Off, 1=Auto, 2=AlwaysOn
        LightPreset,  // 0=Neutral, 1=WarmSunset, 2=ViceNeon, 3=Moonlight, 4=Candle
        SweatStyle,   // 0=Classic (dewy pores), 1=Glossy (smooth latex)
        FloatPct,     // 0.0..3.0 stored as ratio, shown as %
        FloatMult,    // e.g. 1.0x
        FloatSec,     // e.g. 5.0s
        FloatSecOrNever, // 0 = Never, or 30..7200s (adaptive step)
        FloatMeters,  // e.g. 12m or 4.5m
        FloatSpeed,   // e.g. 3.0 m/s
        FloatDeg,     // e.g. 55°
        FloatRate,    // e.g. 0.35/s
        FloatRawPct,  // 0..100 stored as %, shown as %
        IntAutoCount, // 0 = Auto, 1..N = explicit integer count
        VoicePackFemale,
        VoicePackMale,
        GamepadMenuChord,
        GamepadEndScene,
        GamepadSpeedBind,
        GamepadActionBind,
        GamepadQuickAlign,
        NativePromptAction,
    };

    struct SettingItemDesc {
        i18n::Str            labelId;
        SettingKind          kind;
        bool  OStimConfig::* bField;
        float OStimConfig::* fField;
        float                minVal;
        float                maxVal;
        float                step;
        int   OStimConfig::* iField = nullptr;
    };

    static const SettingItemDesc* settingsCategoryItems(SettingsCat cat, int subTab, int& outCount) {
        using i18n::Str;
        // 1. Scene & World (9)
        static const SettingItemDesc kWorld[] = {
            {Str::SetLanguage,         SettingKind::Language,    nullptr,                             nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetResetPosOnEnd,    SettingKind::Bool,        &OStimConfig::resetPositionOnEnd,    nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAutoScaleActors,  SettingKind::Bool,        &OStimConfig::autoScaleActors,       nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetMaxPartnerScale,  SettingKind::FloatPct,    nullptr, &OStimConfig::maxPartnerScaleChange, 0.0f, 0.25f, 0.01f},
            {Str::SetNpcSearchRadius,  SettingKind::FloatMeters, nullptr, &OStimConfig::npcSearchRadius,       4.0f, 40.0f, 2.0f},
            {Str::SetFurnSearchRadius, SettingKind::FloatMeters, nullptr, &OStimConfig::furnitureSearchRadius, 2.0f, 20.0f, 1.0f},
            {Str::SetAutoUseFurniture, SettingKind::Bool,        &OStimConfig::autoUseFurniture,      nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetSuppressWanted,   SettingKind::Bool,        &OStimConfig::suppressWantedInScene, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetLockGameControls, SettingKind::Bool,        &OStimConfig::lockGameControlsInScene, nullptr, 0.0f, 0.0f, 0.0f},
        };
        // 2. Physics & IK (9)
        static const SettingItemDesc kPhysics[] = {
            {Str::SetContactIK,        SettingKind::Bool,      &OStimConfig::enableContactIK,          nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetHeadIK,           SettingKind::Bool,      &OStimConfig::enableHeadIK,             nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetLegIK,            SettingKind::Bool,      &OStimConfig::enableLegIK,              nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetPenetrationAim,   SettingKind::Bool,      &OStimConfig::enablePenetrationAim,     nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetBodyPhysics,      SettingKind::Bool,      &OStimConfig::enableBodyPhysics,        nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetBodyPhysStrength, SettingKind::FloatMult, nullptr, &OStimConfig::bodyPhysicsStrength, 0.0f, 2.0f, 0.1f},
            {Str::SetPPA,              SettingKind::Bool,      &OStimConfig::enablePPA,                nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetPPAStrength,      SettingKind::FloatMult, nullptr, &OStimConfig::ppaStrength,       0.0f, 2.0f, 0.1f},
            {Str::SetBreathingSpasms,  SettingKind::Bool,      &OStimConfig::enableBreathingAndSpasms, nullptr, 0.0f, 0.0f, 0.0f},
        };
        // 3. Clothing & Hygiene (9)
        static const SettingItemDesc kClothing[] = {
            {Str::SetAutoUndress,    SettingKind::Bool,    &OStimConfig::autoUndress,          nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetVsuMode,        SettingKind::VsuMode, nullptr,                            nullptr, 0.0f, 2.0f, 1.0f, &OStimConfig::vsuMode},
            {Str::SetUndressAnim,    SettingKind::Bool,    &OStimConfig::enableUndressAnim,    nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetUndressAtStart, SettingKind::Bool,    &OStimConfig::undressAtStart,       nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetPartialUndress, SettingKind::Bool,    &OStimConfig::partialUndressing,    nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetApplyAnatomy,   SettingKind::Bool,    &OStimConfig::applyAnatomy,         nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetRedressOnEnd,   SettingKind::Bool,    &OStimConfig::redressOnEnd,         nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetKeepJewelry,    SettingKind::Bool,    &OStimConfig::keepJewelryOnUndress, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetNoDirt,         SettingKind::Bool,    &OStimConfig::noDirt,               nullptr, 0.0f, 0.0f, 0.0f},
        };
        // 4. Excitement & Orgasm (12)
        static const SettingItemDesc kOrgasm[] = {
            {Str::SetMaleExcMult,      SettingKind::FloatMult,   nullptr, &OStimConfig::maleExcitementMult,   0.0f,  5.0f, 0.1f},
            {Str::SetFemaleExcMult,    SettingKind::FloatMult,   nullptr, &OStimConfig::femaleExcitementMult, 0.0f,  5.0f, 0.1f},
            {Str::SetExcDecayRate,     SettingKind::FloatRate,   nullptr, &OStimConfig::excitementDecayRate,  0.0f,  5.0f, 0.05f},
            {Str::SetPostOrgasmExc,    SettingKind::FloatRawPct, nullptr, &OStimConfig::postOrgasmExcitement, 0.0f, 80.0f, 5.0f},
            {Str::SetClimaxDuration,   SettingKind::FloatSec,    nullptr, &OStimConfig::climaxDurationSec,    1.0f, 20.0f, 0.5f},
            {Str::SetAutoClimaxAnims,  SettingKind::Bool,        &OStimConfig::useAutoClimaxAnims,  nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAfterglow,        SettingKind::Bool,        &OStimConfig::enableAfterglow,     nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetClimaxAhegao,     SettingKind::Bool,        &OStimConfig::enableClimaxAhegao,  nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetEdging,           SettingKind::Bool,        &OStimConfig::enableEdging,        nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetClimaxSlowMo,     SettingKind::Bool,        &OStimConfig::enableClimaxSlowMo,  nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetEndOnPlayerOrgasm,SettingKind::Bool,        &OStimConfig::endOnPlayerOrgasm,   nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetEndOnAllOrgasm,   SettingKind::Bool,        &OStimConfig::endOnAllOrgasm,      nullptr, 0.0f, 0.0f, 0.0f},
        };
        // 5a. Physiology -> Skin & Body (10)
        static const SettingItemDesc kPhysSkin[] = {
            {Str::SetSweat,             SettingKind::Bool,       &OStimConfig::enableSweat,     nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetSweatStyle,        SettingKind::SweatStyle, nullptr,                       nullptr, 0.0f, 1.0f, 1.0f, &OStimConfig::sweatStyle},
            {Str::SetSweatStrength,     SettingKind::FloatMult,  nullptr, &OStimConfig::sweatStrength,        0.0f,   3.0f,  0.1f},
            {Str::SetSweatDropsStrength,SettingKind::FloatMult,  nullptr, &OStimConfig::sweatDropsStrength,   0.0f,   3.0f,  0.1f},
            {Str::SetSweatPoreScale,    SettingKind::FloatMult,  nullptr, &OStimConfig::sweatPoreScale,       0.0f,   3.0f,  0.1f},
            {Str::SetBlush,             SettingKind::Bool,       &OStimConfig::enableBlush,     nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetBlushStrength,    SettingKind::FloatMult, nullptr, &OStimConfig::blushStrength,        0.0f,   2.0f,  0.1f},
            {Str::SetInflation,        SettingKind::Bool,      &OStimConfig::enableInflation, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetInflationStrength,SettingKind::FloatMult, nullptr, &OStimConfig::inflationStrength,    0.0f,   2.0f,  0.1f},
            {Str::SetInflationDuration,SettingKind::FloatSecOrNever, nullptr, &OStimConfig::inflationDurationSec, 0.0f, 7200.0f, 30.0f},
            {Str::SetPenisLength,      SettingKind::FloatMult, nullptr, &OStimConfig::penisLengthScale,     0.50f,  2.00f,  0.05f},
            {Str::SetPenisGirth,       SettingKind::FloatMult, nullptr, &OStimConfig::penisGirthScale,      0.50f,  2.00f,  0.05f},
        };
        // 5b. Physiology -> OCum (9)
        static const SettingItemDesc kPhysCum[] = {
            {Str::SetCumEffects,     SettingKind::Bool,            &OStimConfig::enableCumEffects, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetCumDecals,      SettingKind::Bool,            &OStimConfig::enableCumDecals,  nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetCumStrength,    SettingKind::FloatMult,       nullptr, &OStimConfig::cumStrength,        0.0f,    2.0f,  0.1f},
            {Str::SetCumJetIntensity,SettingKind::FloatMult,       nullptr, &OStimConfig::cumJetIntensity,    0.2f,    2.5f,  0.1f},
            {Str::SetCumSpurtCount,  SettingKind::IntAutoCount,    nullptr, nullptr,                          0.0f,   15.0f,  1.0f, &OStimConfig::cumSpurtCount},
            {Str::SetCumDuration,    SettingKind::FloatSecOrNever, nullptr, &OStimConfig::cumDurationSec,     0.0f, 7200.0f, 30.0f},
            {Str::SetCumDripDuration,SettingKind::FloatSecOrNever, nullptr, &OStimConfig::cumDripDurationSec, 0.0f, 7200.0f, 30.0f},
            {Str::SetCumSprayHeight, SettingKind::FloatDeg,     nullptr, &OStimConfig::cumSprayHeightDeg,-60.0f,  60.0f,  5.0f},
            {Str::SetCumSpraySide,   SettingKind::FloatDeg,     nullptr, &OStimConfig::cumSpraySideDeg,  -60.0f,  60.0f,  5.0f},
            {Str::SetCumSprayWidth,  SettingKind::FloatDeg,     nullptr, &OStimConfig::cumSprayWidthDeg,   0.0f,  45.0f,  5.0f},
        };
        // 5c. Physiology -> OCum Look (6)
        static const SettingItemDesc kPhysCumLook[] = {
            {Str::SetCumColorRed,   SettingKind::FloatPct, nullptr, &OStimConfig::cumColorRed,   0.0f,  1.5f, 0.05f},
            {Str::SetCumColorGreen, SettingKind::FloatPct, nullptr, &OStimConfig::cumColorGreen, 0.0f,  1.5f, 0.05f},
            {Str::SetCumColorBlue,  SettingKind::FloatPct, nullptr, &OStimConfig::cumColorBlue,  0.0f,  1.5f, 0.05f},
            {Str::SetCumOpacity,    SettingKind::FloatPct, nullptr, &OStimConfig::cumOpacity,    0.1f,  3.0f, 0.1f},
            {Str::SetCumThickness,  SettingKind::FloatPct, nullptr, &OStimConfig::cumThickness,  0.2f,  3.0f, 0.1f},
            {Str::SetCumViscosity,  SettingKind::FloatPct, nullptr, &OStimConfig::cumViscosity,  0.25f, 4.0f, 0.25f},
        };
        // 6. AutoMode & Transitions (11)
        static const SettingItemDesc kAutoMode[] = {
            {Str::SetAutoModeDefault,  SettingKind::Bool,        &OStimConfig::enableAutoModeDefault,   nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAutoSpeedControl, SettingKind::Bool,        &OStimConfig::autoSpeedControl,        nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetPlaybackSpeedMult,SettingKind::FloatMult,   nullptr, &OStimConfig::playbackSpeedMult,       0.50f, 2.50f, 0.10f},
            {Str::SetAutoNextStage,    SettingKind::Bool,        &OStimConfig::autoNextStage,           nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAutoNextLoops,    SettingKind::IntAutoCount,nullptr, nullptr,                               1.0f, 10.0f, 1.0f, &OStimConfig::autoNextLoops},
            {Str::SetTransitionBlend,  SettingKind::FloatSec,    nullptr, &OStimConfig::transitionBlendSec,      0.0f,  1.5f, 0.1f},
            {Str::SetAutoAnimDur,      SettingKind::FloatSec,    nullptr, &OStimConfig::autoModeAnimDurationSec,     5.0f, 90.0f, 2.0f},
            {Str::SetAutoForeplayThresh,SettingKind::FloatRawPct,nullptr, &OStimConfig::autoModeForeplayThreshold,  10.0f, 90.0f, 5.0f},
            {Str::SetAutoForeplayDur,  SettingKind::FloatSec,    nullptr, &OStimConfig::autoModeForeplayDurationSec, 4.0f, 90.0f, 2.0f},
            {Str::SetAutoPullout,      SettingKind::Bool,        &OStimConfig::autoModePullout,         nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAutoPulloutThresh,SettingKind::FloatRawPct, nullptr, &OStimConfig::autoModePulloutThreshold,   50.0f, 98.0f, 2.0f},
        };
        // 7a. Audio & Facial -> Audio (10)
        static const SettingItemDesc kAudio[] = {
            {Str::SetEnableAudio,       SettingKind::Bool,            &OStimConfig::enableAudio,       nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAudioVolume,       SettingKind::FloatPct,        nullptr, &OStimConfig::audioVolume,       0.0f, 1.0f, 0.05f},
            {Str::SetMoanVolume,        SettingKind::FloatPct,        nullptr, &OStimConfig::moanVolume,        0.0f, 1.0f, 0.05f},
            {Str::SetFemaleVoiceVolume, SettingKind::FloatPct,        nullptr, &OStimConfig::femaleVoiceVolume, 0.0f, 1.0f, 0.05f},
            {Str::SetMaleVoiceVolume,   SettingKind::FloatPct,        nullptr, &OStimConfig::maleVoiceVolume,   0.0f, 1.0f, 0.05f},
            {Str::SetSfxVolume,         SettingKind::FloatPct,        nullptr, &OStimConfig::sfxVolume,         0.0f, 1.0f, 0.05f},
            {Str::SetMoanInterval,      SettingKind::FloatMult,       nullptr, &OStimConfig::moanIntervalScale, 0.3f, 3.0f, 0.1f},
            {Str::SetStrokeFoley,       SettingKind::Bool,            &OStimConfig::enableStrokeFoley, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetVoicePackFemale,   SettingKind::VoicePackFemale, nullptr, nullptr,                         0.0f, 0.0f, 0.0f},
            {Str::SetVoicePackMale,     SettingKind::VoicePackMale,   nullptr, nullptr,                         0.0f, 0.0f, 0.0f},
        };
        // 7b. Audio & Facial -> Facial (6)
        static const SettingItemDesc kFacial[] = {
            {Str::SetEnableFacial,    SettingKind::Bool,      &OStimConfig::enableFacial,         nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetUseNativeMood,   SettingKind::Bool,      &OStimConfig::useNativeMood,        nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetFacialIntensity, SettingKind::FloatPct,  nullptr, &OStimConfig::facialIntensity, 0.2f, 1.5f, 0.1f},
            {Str::SetAutoEyeContact,  SettingKind::Bool,      &OStimConfig::enableAutoEyeContact, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetAudioLipSync,    SettingKind::Bool,      &OStimConfig::enableAudioLipSync,   nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetLipSyncStrength, SettingKind::FloatMult, nullptr, &OStimConfig::lipSyncStrength, 0.2f, 2.0f, 0.1f},
        };
        // 8a. Camera, Light & HUD -> Camera (9)
        static const SettingItemDesc kCamera[] = {
            {Str::SetFreeCamAutoStart, SettingKind::Bool,       &OStimConfig::freeCamAutoOnStart,   nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetFreeCamOrbit,     SettingKind::Bool,       &OStimConfig::freeCamStartOrbit,    nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetFreeCamSpeed,     SettingKind::FloatSpeed, nullptr, &OStimConfig::freeCamSpeed,             0.5f,  15.0f, 0.5f},
            {Str::SetFreeCamFov,       SettingKind::FloatDeg,   nullptr, &OStimConfig::freeCamFov,              25.0f, 100.0f, 5.0f},
            {Str::SetCineAutoStart,    SettingKind::Bool,       &OStimConfig::cinematicAutoOnStart, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetCineCutInterval,  SettingKind::FloatSec,   nullptr, &OStimConfig::cinematicCutIntervalSec,  3.0f,  30.0f, 1.0f},
            {Str::SetCineClimaxFocus,  SettingKind::Bool,       &OStimConfig::cinematicClimaxFocus, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetCineHandheld,     SettingKind::FloatPct,   nullptr, &OStimConfig::cinematicHandheld,        0.0f,   1.5f, 0.1f},
            {Str::SetCineWallAvoid,    SettingKind::Bool,       &OStimConfig::cinematicWallAvoid,   nullptr, 0.0f, 0.0f, 0.0f},
        };
        // 8b. Camera, Light & HUD -> HUD (6)
        static const SettingItemDesc kHud[] = {
            {Str::SetShowExcBars,             SettingKind::Bool,         &OStimConfig::showExcitementBars,      nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetMatchBarColor,           SettingKind::Bool,         &OStimConfig::matchBarColorToGender,   nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetShowKeyHints,            SettingKind::KeyHintsMode, nullptr,                               nullptr, 0.0f, 2.0f, 1.0f, &OStimConfig::showKeyHints},
            {Str::SetHideWorldPrompts,        SettingKind::Bool,         &OStimConfig::hideWorldPromptsInScene, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetShowInstantInvitePrompt, SettingKind::Bool,         &OStimConfig::showInstantInvitePrompt, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetEnablePhoneApp,          SettingKind::Bool,         &OStimConfig::enablePhoneApp,          nullptr, 0.0f, 0.0f, 0.0f},
        };
        // 8c. Camera, Light & HUD -> Light & DoF (11)
        static const SettingItemDesc kLightDof[] = {
            {Str::SetAutoLightMode,      SettingKind::LightMode,   nullptr,                          nullptr, 0.0f, 2.0f, 1.0f, &OStimConfig::autoLightMode},
            {Str::SetAutoLightPreset,    SettingKind::LightPreset, nullptr,                          nullptr, 0.0f, 4.0f, 1.0f, &OStimConfig::autoLightPreset},
            {Str::SetAutoLightIntensity, SettingKind::FloatMult,   nullptr, &OStimConfig::autoLightIntensity,   0.2f,  4.0f, 0.15f},
            {Str::SetAutoLightRange,     SettingKind::FloatMeters, nullptr, &OStimConfig::autoLightRange,       1.5f, 12.0f, 0.5f},
            {Str::SetAutoLightRim,       SettingKind::FloatPct,    nullptr, &OStimConfig::autoLightRimStrength, 0.0f,  2.0f, 0.10f},
            {Str::SetAutoLightFill,      SettingKind::Bool,        &OStimConfig::autoLightCrotchFill, nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetDofEnabled,         SettingKind::Bool,        &OStimConfig::dofEnabled,          nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetDofAutoFocus,       SettingKind::Bool,        &OStimConfig::dofAutoFocus,        nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetDofStrength,        SettingKind::FloatPct,    nullptr, &OStimConfig::dofStrength,          0.0f,  1.0f, 0.05f},
            {Str::SetDofDirector,        SettingKind::Bool,        &OStimConfig::dofDirectorEnabled,  nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetPhotoRollStep,      SettingKind::FloatDeg,    nullptr, &OStimConfig::photoModeRollStepDeg, 1.0f, 15.0f, 1.0f},
        };
        // 9b. Controls -> Gamepad (15; Instant Invite Prompt button lives solely in Keyboard sub-tab)
        static const SettingItemDesc kGamepad[] = {
            {Str::SetGamepadEnabled,        SettingKind::Bool,              &OStimConfig::gamepadEnabled,          nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetGamepadStickSens,      SettingKind::FloatMult,         nullptr, &OStimConfig::gamepadStickSensitivity, 0.25f, 3.0f, 0.1f},
            {Str::SetGamepadDeadzone,       SettingKind::FloatMult,         nullptr, &OStimConfig::gamepadDeadzone,         0.25f, 2.0f, 0.1f},
            {Str::SetGamepadInvertY,        SettingKind::Bool,              &OStimConfig::gamepadInvertY,          nullptr, 0.0f, 0.0f, 0.0f},
            {Str::SetGamepadMenuChord,      SettingKind::GamepadMenuChord,  nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadMenuChord},
            {Str::SetGamepadEndScene,       SettingKind::GamepadEndScene,   nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadEndSceneBind},
            {Str::SetGamepadBindSpeed,      SettingKind::GamepadSpeedBind,  nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindSpeed},
            {Str::SetGamepadBindAutoMode,   SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindAutoMode},
            {Str::SetGamepadBindPullout,    SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindPullout},
            {Str::SetGamepadBindFreeCam,    SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindFreeCam},
            {Str::SetGamepadBindCineCam,    SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindCineCam},
            {Str::SetGamepadBindSwapRoles,  SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindSwapRoles},
            {Str::SetGamepadBindSearchMenu, SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindSearchMenu},
            {Str::SetGamepadBindToggleHud,  SettingKind::GamepadActionBind, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadBindToggleHud},
            {Str::SetGamepadQuickAlign,     SettingKind::GamepadQuickAlign, nullptr, nullptr, 0.0f, 0.0f, 1.0f, &OStimConfig::gamepadQuickAlignMode},
        };

        auto ret = [&](const auto& arr) -> const SettingItemDesc* {
            outCount = static_cast<int>(sizeof(arr) / sizeof(arr[0]));
            return arr;
        };
        switch (cat) {
            case SettingsCat::WORLD:        return ret(kWorld);
            case SettingsCat::PHYSICS:      return ret(kPhysics);
            case SettingsCat::CLOTHING:     return ret(kClothing);
            case SettingsCat::ORGASM:       return ret(kOrgasm);
            case SettingsCat::PHYSIOLOGY:
                if (subTab == 1) return ret(kPhysCum);
                if (subTab == 2) return ret(kPhysCumLook);
                return ret(kPhysSkin);
            case SettingsCat::AUTOMODE:     return ret(kAutoMode);
            case SettingsCat::AUDIO_FACIAL:
                return (subTab == 1) ? ret(kFacial) : ret(kAudio);
            case SettingsCat::CAMERA_HUD:
                if (subTab == 1) return ret(kHud);
                if (subTab == 2) return ret(kLightDof);
                return ret(kCamera);
            case SettingsCat::CONTROLS:
                if (subTab == 1) return ret(kGamepad);
                outCount = 0;
                return nullptr;
            default:
                return ret(kWorld);
        }
    }

    static int settingsCatTotalCount(SettingsCat cat) {
        if (cat == SettingsCat::CONTROLS) {
            int padCnt = 0;
            settingsCategoryItems(cat, 1, padCnt);
            return (kKeybindCount + 1) + padCnt;
        }
        const int nSub = settingsSubTabCount(cat);
        if (nSub <= 1) {
            int cnt = 0;
            settingsCategoryItems(cat, 0, cnt);
            return cnt;
        }
        int total = 0;
        for (int s = 0; s < nSub; ++s) {
            int cnt = 0;
            settingsCategoryItems(cat, s, cnt);
            total += cnt;
        }
        return total;
    }

    // ---- Rebindable keys (Settings -> Controls -> Keyboard) ----
    static constexpr int kKeybindCount            = 16;
    static constexpr int kKeybindInstantInviteRow = kKeybindCount;      // native RMB/LT prompt button preset cycler
    static constexpr int kKeybindResetRow         = kKeybindCount + 1;  // reset all keybinds + invite button
    static constexpr int kKeybindTotalRows        = kKeybindCount + 2;
    struct KeybindRow {
        i18n::Str            labelId;
        DWORD OStimConfig::* field;
    };
    static const KeybindRow* keybindRows() {
        using i18n::Str;
        static const KeybindRow rows[kKeybindCount] = {
            {Str::KbMenuStart,     &OStimConfig::keyMenuStart},
            {Str::KbEndScene,      &OStimConfig::keyEndScene},
            {Str::KbFreeCam,       &OStimConfig::keyFreeCam},
            {Str::KbCinematicCam,  &OStimConfig::keyCinematicCam},
            {Str::KbSpeedDown,     &OStimConfig::keySpeedDown},
            {Str::KbSpeedUp,       &OStimConfig::keySpeedUp},
            {Str::KbAlignMenu,     &OStimConfig::keyAlignMenu},
            {Str::KbSearchMenu,    &OStimConfig::keySearchMenu},
            {Str::KbAutoMode,      &OStimConfig::keyAutoMode},
            {Str::KbPullout,       &OStimConfig::keyPullout},
            {Str::KbToggleHud,     &OStimConfig::keyToggleHud},
            {Str::KbHideAllUi,     &OStimConfig::keyHideAllUi},
            {Str::KbPhotoMode,     &OStimConfig::keyPhotoMode},
            {Str::KbAutoLight,     &OStimConfig::keyAutoLight},
            {Str::KbSeqNext,       &OStimConfig::keySeqNext},
            {Str::KbMarkTarget,    &OStimConfig::keyMarkTarget},
        };
        return rows;
    }

    static uint32_t actorAccentColor(int slot) {
        switch (slot) {
            case 0:  return col::kAccentBlue;
            case 1:  return col::kAccentPink;
            case 2:  return col::kAccentPurple;
            case 3:  return col::kAccentTeal;
            case 4:  return col::kAccentAmber;
            default: return col::kAccentGreen;
        }
    }

    static size_t utf8Codepoints(const char* s) {
        size_t n = 0;
        for (; s && *s; ++s) n += (static_cast<unsigned char>(*s) & 0xC0u) != 0x80u;
        return n;
    }

    // Decodes one UTF-8 codepoint starting at s[i], returns byte length (1..4) and writes cp.
    static size_t decodeUtf8Cp(const std::string& s, size_t i, uint32_t& outCp) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        size_t adv = 1;
        uint32_t cp = c;
        if ((c & 0x80u) == 0u) {
            adv = 1;
            cp = c;
        } else if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) {
            adv = 2;
            cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
        } else if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) {
            adv = 3;
            cp = ((c & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
        } else if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) {
            adv = 4;
            cp = ((c & 0x07u) << 18) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
        }
        if (i + adv > s.size()) adv = s.size() - i;
        outCp = cp;
        return adv;
    }

    static bool isWideGlyph(uint32_t cp) {
        return (cp >= 0x2E80u && cp <= 0x9FFFu) ||
               (cp >= 0xAC00u && cp <= 0xD7AFu) ||
               (cp >= 0xF900u && cp <= 0xFAFFu) ||
               (cp >= 0xFF01u && cp <= 0xFF60u);
    }

    static size_t utf8DisplayCols(const char* s) {
        if (!s || !s[0]) return 0;
        const std::string str(s);
        size_t cols = 0;
        for (size_t i = 0; i < str.size(); ) {
            uint32_t cp = 0;
            i += decodeUtf8Cp(str, i, cp);
            cols += isWideGlyph(cp) ? 2u : 1u;
        }
        return cols;
    }

    // Word-wraps UTF-8 text into lines of at most `maxCols` visual columns.
    // NEVER truncates or appends "..." — every character of the input is preserved across lines.
    static std::vector<std::string> wrapUtf8Lines(const std::string& s, size_t maxCols) {
        std::vector<std::string> out;
        if (s.empty()) return out;
        const size_t limit = std::max<size_t>(maxCols, 4u);

        size_t pos = 0;
        while (pos < s.size()) {
            // Honor explicit newlines
            size_t nl = s.find('\n', pos);
            const size_t segEnd = (nl == std::string::npos) ? s.size() : nl;
            size_t lineStart = pos;
            while (lineStart < segEnd) {
                // Skip leading spaces on wrapped continuation lines (not explicit empty lines)
                if (lineStart > pos) {
                    while (lineStart < segEnd && s[lineStart] == ' ') ++lineStart;
                    if (lineStart >= segEnd) break;
                }
                size_t i = lineStart;
                size_t cols = 0;
                size_t lastBreakByte = 0;      // exclusive byte end of clean word break
                size_t lastBreakNext = 0;      // byte start of next line after break
                bool   overflowed = false;

                while (i < segEnd) {
                    uint32_t cp = 0;
                    const size_t adv = decodeUtf8Cp(s, i, cp);
                    const size_t w = isWideGlyph(cp) ? 2u : 1u;
                    if (cols + w > limit && i > lineStart) {
                        overflowed = true;
                        break;
                    }
                    cols += w;
                    i += adv;
                    if (cp == ' ' || cp == '\t') {
                        lastBreakByte = i - adv;
                        lastBreakNext = i;
                    } else if (cp == '-' || cp == '/' || cp == '_' || isWideGlyph(cp)) {
                        lastBreakByte = i;
                        lastBreakNext = i;
                    }
                }

                if (!overflowed) {
                    size_t e = segEnd;
                    while (e > lineStart && s[e - 1] == ' ') --e;
                    out.push_back(s.substr(lineStart, e - lineStart));
                    lineStart = segEnd;
                } else if (lastBreakByte > lineStart) {
                    size_t e = lastBreakByte;
                    while (e > lineStart && s[e - 1] == ' ') --e;
                    out.push_back(s.substr(lineStart, e - lineStart));
                    lineStart = lastBreakNext;
                } else {
                    // Single unbroken token wider than `limit`: hard-break at codepoint boundary
                    out.push_back(s.substr(lineStart, i - lineStart));
                    lineStart = i;
                }
            }
            if (nl == std::string::npos) break;
            if (segEnd == pos) out.emplace_back();
            pos = nl + 1;
        }
        return out;
    }

    static std::vector<std::string> wrapUtf8Lines(const char* s, size_t maxCols) {
        return (s && s[0] != '\0') ? wrapUtf8Lines(std::string(s), maxCols) : std::vector<std::string>{};
    }

    static void drawWrappedLines(const std::vector<std::string>& lines, float x, float y,
                                 float fontSize, float lineStep, uint32_t color, int align = 0) {
        for (size_t i = 0; i < lines.size(); ++i) {
            if (!lines[i].empty()) {
                drawText(lines[i].c_str(), x, y + static_cast<float>(i) * lineStep, fontSize, color, align);
            }
        }
    }

    // Returns the game window's actual client aspect ratio (so icons & logo stay 1:1 square
    // even when the game runs at 16:9 on a 21:9/32:9 monitor).
    static float getViewportAspect() {
#ifndef OSTIM_PENGVIN
        static HWND s_cachedHwnd = nullptr;
        static DWORD s_lastCheckTick = 0;
        const DWORD now = GetTickCount();
        if (!s_cachedHwnd || !IsWindow(s_cachedHwnd) || (now - s_lastCheckTick) > 2000) {
            s_lastCheckTick = now;
            const DWORD myPid = GetCurrentProcessId();
            HWND fg = GetForegroundWindow();
            DWORD fgPid = 0;
            if (fg && GetWindowThreadProcessId(fg, &fgPid) && fgPid == myPid) {
                RECT r{};
                if (GetClientRect(fg, &r) && (r.right - r.left) >= 320 && (r.bottom - r.top) >= 200) {
                    s_cachedHwnd = fg;
                }
            }
            if (!s_cachedHwnd || !IsWindow(s_cachedHwnd)) {
                struct FindCtx { DWORD pid; HWND best; long bestArea; };
                FindCtx ctx{ myPid, nullptr, 0 };
                EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<FindCtx*>(lp);
                    if (!IsWindowVisible(h)) return TRUE;
                    DWORD p = 0;
                    GetWindowThreadProcessId(h, &p);
                    if (p != c->pid) return TRUE;
                    RECT r{};
                    if (GetClientRect(h, &r)) {
                        const long w = r.right - r.left;
                        const long ht = r.bottom - r.top;
                        if (w >= 320 && ht >= 200 && (w * ht) > c->bestArea) {
                            c->best = h;
                            c->bestArea = w * ht;
                        }
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&ctx));
                if (ctx.best) s_cachedHwnd = ctx.best;
            }
        }
        if (s_cachedHwnd && IsWindow(s_cachedHwnd)) {
            RECT r{};
            if (GetClientRect(s_cachedHwnd, &r)) {
                const int w = r.right - r.left;
                const int h = r.bottom - r.top;
                if (w >= 320 && h >= 200) {
                    return static_cast<float>(w) / static_cast<float>(h);
                }
            }
        }
#endif
        const int cx = GetSystemMetrics(SM_CXSCREEN);
        const int cy = GetSystemMetrics(SM_CYSCREEN);
        return (cx > 0 && cy > 0) ? (static_cast<float>(cx) / static_cast<float>(cy)) : (16.0f / 9.0f);
    }

    // Computes aspect-correct width for a square icon of fixed normalized height (prevents squishing on 16:9 / 21:9 / 32:9).
    static float iconWidthForHeight(float targetH) {
        return targetH / std::clamp(getViewportAspect(), 1.0f, 4.0f);
    }

    // Estimates how many UTF-8 codepoints fit in `availW` (normalized X) at `fontSize` (normalized Y).
    static size_t maxCharsForWidth(float availW, float fontSize, size_t minChars = 8) {
        const float charW = iconWidthForHeight(fontSize) * 0.52f;
        if (charW <= 1e-5f || availW <= 0.0f) return minChars;
        const int n = static_cast<int>(availW / charW);
        return static_cast<size_t>(std::clamp(n, static_cast<int>(minChars), 200));
    }

    // Converts a 16:9-reference normalized X width to the current screen's aspect ratio
    // so menus & HUD stay compact and never stretch across 21:9 / 32:9 ultrawide screens.
    static float panelWidth(float w16x9) {
        const int cx = GetSystemMetrics(SM_CXSCREEN);
        const int cy = GetSystemMetrics(SM_CYSCREEN);
        const float aspect = (cx > 0 && cy > 0) ? (static_cast<float>(cx) / static_cast<float>(cy)) : (16.0f / 9.0f);
        constexpr float kRefAspect = 16.0f / 9.0f;
        return w16x9 * (kRefAspect / std::clamp(aspect, 1.25f, 4.0f));
    }

    static void drawFrameBox(float x, float y, float w, float h, uint32_t bg, uint32_t border = col::kBorder) {
        drawRect(x, y, w, h, bg);
        const float bx = panelWidth(0.0012f);
        constexpr float by = 0.0020f;
        drawRect(x, y, w, by, border);
        drawRect(x, y + h - by, w, by, border);
        drawRect(x, y, bx, h, border);
        drawRect(x + w - bx, y, bx, h, border);
    }

    static void clampScroll(int& cursor, int& scroll, int total) {
        if (total <= 0) {
            cursor = 0;
            scroll = 0;
            return;
        }
        cursor = std::clamp(cursor, 0, total - 1);
        if (cursor < scroll) scroll = cursor;
        if (cursor >= scroll + kMaxVisibleRows) scroll = cursor - kMaxVisibleRows + 1;
        const int maxScroll = std::max(0, total - kMaxVisibleRows);
        scroll = std::clamp(scroll, 0, maxScroll);
    }

    static void stepCursor(int& cursor, int& scroll, int total, bool up, bool down) {
        if (total <= 0) return;
        if (up)   cursor = (cursor - 1 + total) % total;
        if (down) cursor = (cursor + 1) % total;
        clampScroll(cursor, scroll, total);
    }

    // Moves cursor normally, or jumps between divider-separated sections when Shift is held.
    // In the last section Shift+Down jumps to the very end (total - 1); in the first section
    // Shift+Up jumps to the very beginning (0).
    static void stepCursorSection(int& cursor, int& scroll, int total, bool up, bool down,
                                  bool shiftDown, const int* secStarts, int secCount) {
        if (total <= 0) return;
        if (!shiftDown || (!up && !down)) {
            stepCursor(cursor, scroll, total, up, down);
            return;
        }
        if (secStarts == nullptr || secCount < 2) {
            cursor = down ? (total - 1) : 0;
            clampScroll(cursor, scroll, total);
            return;
        }
        int curSec = 0;
        for (int s = secCount - 1; s >= 0; --s) {
            if (cursor >= secStarts[s]) {
                curSec = s;
                break;
            }
        }
        if (down) {
            if (curSec >= secCount - 1) {
                cursor = total - 1;
            } else {
                cursor = std::clamp(secStarts[curSec + 1], 0, total - 1);
            }
        } else if (up) {
            if (curSec <= 0) {
                cursor = 0;
            } else {
                cursor = std::clamp(secStarts[curSec - 1], 0, total - 1);
            }
        }
        clampScroll(cursor, scroll, total);
    }

    static bool isBackNavItem(const NavItemView& nav) {
        if (!nav.label.empty()) {
            const char* trLbl = i18n::translateNavLabel(nav.label.c_str());
            if (trLbl && std::strcmp(trLbl, i18n::tr(i18n::Str::NavBack)) == 0) return true;
            if (containsIgnoreCaseAscii(nav.label, "back", 4) ||
                containsIgnoreCaseAscii(nav.label, "return", 6) ||
                containsIgnoreCaseAscii(nav.label, "prev", 4)) {
                return true;
            }
        }
        if (!nav.iconPath.empty()) {
            if (containsIgnoreCaseAscii(nav.iconPath, "back", 4) ||
                containsIgnoreCaseAscii(nav.iconPath, "return", 6) ||
                containsIgnoreCaseAscii(nav.iconPath, "prev", 4)) {
                return true;
            }
        }
        return false;
    }

    static inline unsigned char toLowerAscii(unsigned char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
    }

    static bool containsIgnoreCaseAscii(const std::string& haystack, const char* needle, int needleLen) {
        if (needleLen <= 0) return true;
        const size_t nLen = static_cast<size_t>(needleLen);
        if (haystack.size() < nLen) return false;
        const size_t limit = haystack.size() - nLen;
        const unsigned char first = toLowerAscii(static_cast<unsigned char>(needle[0]));
        for (size_t i = 0; i <= limit; ++i) {
            if (toLowerAscii(static_cast<unsigned char>(haystack[i])) != first) continue;
            bool match = true;
            for (size_t j = 1; j < nLen; ++j) {
                if (toLowerAscii(static_cast<unsigned char>(haystack[i + j])) !=
                    toLowerAscii(static_cast<unsigned char>(needle[j]))) {
                    match = false;
                    break;
                }
            }
            if (match) return true;
        }
        return false;
    }

    // Plain substring test on name / id, used only for entries that have no search key.
    static bool matchesAllWordsPlain(const SceneEntryView& sc, const char* query, int queryLen) {
        int i = 0;
        while (i < queryLen) {
            while (i < queryLen && (query[i] == ' ' || query[i] == '\t')) ++i;
            const int start = i;
            while (i < queryLen && query[i] != ' ' && query[i] != '\t') ++i;
            const int len = i - start;
            if (len <= 0) continue;
            if (!containsIgnoreCaseAscii(sc.name, query + start, len) &&
                !containsIgnoreCaseAscii(sc.sceneId, query + start, len)) {
                return false;
            }
        }
        return true;
    }

    // Rows of the SEARCH_MENU list. Every query word must match the scene's search key, in any order
    // ("bed oare" finds "OARE Bed ..."): words shorter than 4 characters must start a word of the name,
    // file id or pack ("ffm" no longer hits "XFffmistress"), gender codes match their exact f/m count ("ffm" =
    // "MFF"), longer words may occur anywhere ("mist" -> "Mistress"), and bj/hj/fj/tj/cg/rcg/gb also match their
    // long forms. If expandedIdx is the first scene of an ordered sequence, the whole sequence follows it in order
    // whatever the filters, and its other scenes are not listed anywhere else. outMatched receives the number of
    // scenes that pass the filters (each once, however the list is unfolded).
    static const SequenceEntryView* queueTargetView(const UiViewState& st, int targetIdx) {
        if (targetIdx == kSeqEditDraft) return &st.seqDraft;
        if (targetIdx >= 0 && st.sequences && targetIdx < static_cast<int>(st.sequences->size())) {
            return &(*st.sequences)[static_cast<size_t>(targetIdx)];
        }
        return nullptr;
    }

    static int queueForceActorCount(const UiViewState& st, int targetIdx) {
        if (const SequenceEntryView* q = queueTargetView(st, targetIdx)) {
            if (q->actorCount > 0) return q->actorCount;
        }
        return 0;
    }

    static std::vector<const SceneEntryView*> filterScenes(const UiViewState& st,
                                                           SceneCategory cat,
                                                           int packIdx,
                                                           const char* query = nullptr,
                                                           int queryLen = 0,
                                                           SceneStage stage = SceneStage::ALL,
                                                           int expandedIdx = -1,
                                                           int* outMatched = nullptr,
                                                           int forceActorCount = 0,
                                                           ostim::CuratedGroup grp = ostim::CuratedGroup::All) {
        if (outMatched != nullptr) *outMatched = 0;
        std::vector<const SceneEntryView*> out;
        if (!st.allScenes || st.allScenes->empty()) return out;
        const std::vector<SceneEntryView>& all = *st.allScenes;
        const int n = static_cast<int>(all.size());
        const uint32_t bit    = (cat == SceneCategory::ALL) ? 0u : (1u << static_cast<uint8_t>(cat));
        const uint32_t grpBit = ostim::curatedGroupBit(grp);
        const int targetActors = (forceActorCount > 0)
                                     ? forceActorCount
                                     : ((cat == SceneCategory::SOLO) ? 1 : (st.sceneActive ? st.actorCount : 0));
        const bool hasQuery = (query != nullptr && queryLen > 0);
        scene_search::QueryWord words[scene_search::kMaxQueryWords];
        const int nWords = hasQuery ? scene_search::parseQuery(query, queryLen, words, scene_search::kMaxQueryWords)
                                    : 0;
        const bool expand = (expandedIdx >= 0 && expandedIdx < n &&
                             all[static_cast<size_t>(expandedIdx)].stage == SceneStage::FIRST);

        out.reserve((packIdx > 0 || hasQuery || stage != SceneStage::ALL || grpBit != 0u) ? 256 : std::min<size_t>(all.size(), 4096));
        for (int i = 0; i < n; ++i) {
            const SceneEntryView& sc = all[static_cast<size_t>(i)];
            if (packIdx > 0 && sc.packIndex != packIdx) continue;
            if (forceActorCount > 0 && sc.actorCount != forceActorCount) continue;
            if (cat == SceneCategory::SOLO) {
                if (sc.actorCount != 1) continue;
            } else if (cat == SceneCategory::FAVORITES) {
                if (targetActors > 0 && sc.actorCount != targetActors) continue;
                if (!sc.isFavorite) continue;
            } else {
                if (targetActors > 0 && sc.actorCount != targetActors) continue;
                if (bit != 0u && (sc.categoryMask & bit) == 0u) continue;
            }
            if (grpBit != 0u && (sc.curatedGroupMask & grpBit) == 0u) continue;
            if (stage != SceneStage::ALL && sc.stage != stage) continue;
            if (hasQuery) {
                const bool ok = sc.searchKey.empty() ? matchesAllWordsPlain(sc, query, queryLen)
                                                     : scene_search::matchesAll(sc.searchKey, words, nWords);
                if (!ok) continue;
            }
            if (outMatched != nullptr) ++*outMatched;
            if (expand && i != expandedIdx && sc.seqHeadIdx == expandedIdx) continue;  // listed under its first scene
            out.push_back(&sc);
            if (expand && i == expandedIdx) {
                int guard = 0;
                for (int j = sc.seqNextIdx; j >= 0 && j < n && guard < 255;
                     j = all[static_cast<size_t>(j)].seqNextIdx, ++guard) {
                    out.push_back(&all[static_cast<size_t>(j)]);
                }
            }
        }
        return out;
    }

    // Is this row one of the scenes listed under an expanded sequence head?
    static bool isSequenceChildRow(const UiViewState& st, const SceneEntryView& sc, int expandedIdx) {
        if (expandedIdx < 0 || !st.allScenes || expandedIdx >= static_cast<int>(st.allScenes->size())) return false;
        return sc.seqHeadIdx == expandedIdx && &sc != &(*st.allScenes)[static_cast<size_t>(expandedIdx)];
    }

    std::vector<const SceneEntryView*> filterSearchRowsLocked() const {
        const int forceActors = (searchQueueTarget_ != kSeqEditNone)
                                    ? queueForceActorCount(view_, searchQueueTarget_)
                                    : 0;
        return filterScenes(view_, searchCategory_, searchPackIdx_, searchQuery_, searchQueryLen_,
                            searchStage_, searchExpandedIdx_, nullptr, forceActors, searchGroup_);
    }

    void resetSearchListLocked() {
        cursor_       = 0;
        scroll_       = 0;
        searchCursor_ = 0;
        searchScroll_ = 0;
    }

    // R / Shift+R: All stages -> First -> Middle -> Endings of ordered sequences.
    void cycleSearchStageLocked(int dir) {
        constexpr int nStages = static_cast<int>(SceneStage::COUNT);
        searchStage_       = static_cast<SceneStage>((static_cast<int>(searchStage_) + dir + nStages) % nStages);
        searchExpandedIdx_ = -1;
        resetSearchListLocked();
    }

    // G / Shift+G: cycle unified curated groups (All, Foreplay M/F/Mut, Consensual, Rough, Vaginal, Anal, ...)
    void cycleSearchGroupLocked(int dir) {
        constexpr int nGrps = static_cast<int>(ostim::CuratedGroup::COUNT);
        searchGroup_       = static_cast<ostim::CuratedGroup>((static_cast<int>(searchGroup_) + dir + nGrps) % nGrps);
        searchExpandedIdx_ = -1;
        resetSearchListLocked();
    }

    // X: on the first scene of a sequence, list the whole sequence in order under it; on it again (or on one of the
    // listed scenes) fold it back. One sequence is expanded at a time.
    void toggleSearchExpandLocked() {
        const auto rows = filterSearchRowsLocked();
        const int total = static_cast<int>(rows.size());
        if (!view_.allScenes || cursor_ < 0 || cursor_ >= total) return;
        const SceneEntryView* base = view_.allScenes->data();
        const SceneEntryView& sc   = *rows[static_cast<size_t>(cursor_)];
        const int idx = static_cast<int>(&sc - base);

        int focusIdx = -1;  // allScenes index whose row gets the cursor afterwards
        int showRows = 1;   // rows from it that should be visible
        if (searchExpandedIdx_ >= 0 && (idx == searchExpandedIdx_ || isSequenceChildRow(view_, sc, searchExpandedIdx_))) {
            focusIdx           = searchExpandedIdx_;
            searchExpandedIdx_ = -1;
        } else if (sc.stage == SceneStage::FIRST && sc.seqNextIdx >= 0) {
            searchExpandedIdx_ = idx;
            focusIdx           = idx;
            showRows           = std::max(1, sc.seqLen);
        } else {
            return;
        }

        const auto after = filterSearchRowsLocked();
        const int newTotal = static_cast<int>(after.size());
        for (int r = 0; r < newTotal; ++r) {
            if (after[static_cast<size_t>(r)] == base + focusIdx) {
                cursor_ = r;
                break;
            }
        }
        clampScroll(cursor_, scroll_, newTotal);
        // Bring the whole sequence into view while keeping its first scene visible.
        const int lastRow = cursor_ + showRows - 1;
        if (lastRow >= scroll_ + kMaxVisibleRows) {
            scroll_ = std::min(cursor_, lastRow - kMaxVisibleRows + 1);
            clampScroll(cursor_, scroll_, newTotal);
        }
        searchCursor_ = cursor_;
        searchScroll_ = scroll_;
    }

    void setSearchTypingLocked(bool typing) {
        searchTyping_ = typing;
        searchTypingAtomic_.store(typing, std::memory_order_relaxed);
    }

    void setRenamingSavedLocked(bool renaming) {
        renamingSaved_ = renaming;
        renamingSavedAtomic_.store(renaming, std::memory_order_relaxed);
    }

    void setRenamingContactLocked(bool renaming) {
        renamingContact_ = renaming;
        renamingContactAtomic_.store(renaming, std::memory_order_relaxed);
        if (!renaming) {
            renameContactId_ = 0;
        }
    }

    void updateHighlightedActorLocked() {
        int hi = -1;
        if (view_.sceneActive && !view_.actors.empty()) {
            const int n = static_cast<int>(view_.actors.size());
            if (panel_ == UiPanel::APPEARANCE_MENU) {
                hi = std::clamp(appTargetIdx_, 0, n - 1);
            } else if (panel_ == UiPanel::ACTORS_MENU && actorsTab_ != 2) {
                hi = std::clamp(actorsMenuTargetIdx_, 0, n - 1);
            } else if (panel_ == UiPanel::ALIGN_MENU) {
                hi = (alignActorIdx_ > 0) ? std::clamp(alignActorIdx_ - 1, 0, n - 1) : -1;
            } else if (panel_ == UiPanel::PHOTO_STUDIO_MENU && photoStudioTab_ == 0) {
                hi = std::clamp(photoActorIdx_, 0, n - 1);
            } else if (panel_ == UiPanel::WARDROBE_MENU) {
                hi = std::clamp(wardrobeActorIdx_, 0, n - 1);
            } else if (panel_ == UiPanel::FLUIDS_MENU) {
                hi = std::clamp(fluidActorIdx_, 0, n - 1);
            }
        }
        highlightedActorIdx_.store(hi, std::memory_order_relaxed);
    }

    void leaveSearchPanelLocked() {
        if (panel_ == UiPanel::SEARCH_MENU) {
            searchCursor_ = cursor_;
            searchScroll_ = scroll_;
        }
        setSearchTypingLocked(false);
    }

    void clearSearchQueryLocked() {
        searchQuery_[0] = '\0';
        searchQueryLen_ = 0;
        cursor_         = 0;
        scroll_         = 0;
        searchCursor_   = 0;
        searchScroll_   = 0;
    }

    void clearPendingConfirmsLocked() {
        settingsResetConfirmMs_ = 0;
        appDelConfirmMs_        = 0;
        appMorphResetConfirmMs_ = 0;
        actorsDelConfirmMs_     = 0;
        wardrobeDelConfirmIdx_  = -1;
        wardrobeDelConfirmMs_   = 0;
        seqDelConfirmIdx_       = -1;
        seqDelConfirmMs_        = 0;
    }

    static bool isConfirmActive(ULONGLONG armedMs, ULONGLONG nowMs) {
        return armedMs != 0 && nowMs >= armedMs && (nowMs - armedMs) < kConfirmTimeoutMs;
    }

    void setPanelLocked(UiPanel p) {
        leaveSearchPanelLocked();
        setRenamingSavedLocked(false);
        if (p != UiPanel::CONTACT_RENAME_MODAL) {
            setRenamingContactLocked(false);
        }
        clearPendingConfirmsLocked();
        rebindCapture_ = -1;

        // Seamless compatibility redirects for retired standalone panels
        if (p == UiPanel::KEYBINDS_MENU) {
            p = UiPanel::SETTINGS_MENU;
            settingsCat_    = static_cast<int>(SettingsCat::CONTROLS);
            settingsSubTab_ = 0;
        } else if (p == UiPanel::BODY_MORPH_MENU) {
            p = UiPanel::APPEARANCE_MENU;
            appTab_ = 1;
        } else if (p == UiPanel::SETTINGS_MENU && panel_ != UiPanel::SETTINGS_MENU) {
            settingsCat_          = -1;
            settingsSubTab_       = 0;
            settingsFromSceneTab_ = false;
        } else if (p == UiPanel::APPEARANCE_MENU && panel_ != UiPanel::APPEARANCE_MENU) {
            appTab_ = 0;
        }

        if (p != UiPanel::SEARCH_MENU) {
            searchQueueTarget_ = kSeqEditNone;
        }
        if (p != UiPanel::SEQUENCES_MENU) {
            seqEditIdx_ = kSeqEditNone;
            if (renamingSeq_) {
                renamingSeq_ = false;
                setRenamingSavedLocked(false);
            }
        }
        panel_ = p;
        if (p == UiPanel::SEARCH_MENU) {
            cursor_ = searchCursor_;
            scroll_ = searchScroll_;
            const auto filtered = filterSearchRowsLocked();
            clampScroll(cursor_, scroll_, static_cast<int>(filtered.size()));
            searchCursor_ = cursor_;
            searchScroll_ = scroll_;
        } else {
            cursor_ = 0;
            scroll_ = 0;
        }
        if (p == UiPanel::ALIGN_MENU) {
            const int maxTarget = static_cast<int>(view_.alignSlots.size());
            if (alignActorIdx_ < 0 || alignActorIdx_ > maxTarget) {
                alignActorIdx_ = 0;
            }
        }
        if (p == UiPanel::APPEARANCE_MENU) {
            const int targetCount = (view_.sceneActive && !view_.actors.empty())
                                        ? static_cast<int>(view_.actors.size())
                                        : 2;
            appTargetIdx_ = std::clamp(appTargetIdx_, 0, std::max(0, targetCount - 1));
            const int nPresets = static_cast<int>(view_.appearancePresets.size());
            selectedPresetIdx_ = (nPresets > 0) ? std::clamp(selectedPresetIdx_, 0, nPresets - 1) : 0;
        }
        if (p == UiPanel::ACTORS_MENU) {
            const int nActors = static_cast<int>(view_.actors.size());
            actorsMenuTargetIdx_ = (nActors > 0) ? std::clamp(actorsMenuTargetIdx_, 0, nActors - 1) : 0;
            const int nSaved = static_cast<int>(view_.savedChars.size());
            selectedSavedIdx_ = (nSaved > 0) ? std::clamp(selectedSavedIdx_, 0, nSaved - 1) : 0;
            const int nCast = static_cast<int>(view_.castPresets.size());
            selectedCastPresetIdx_ = (nCast > 0) ? std::clamp(selectedCastPresetIdx_, 0, nCast - 1) : 0;
            // Default to tab 0 (In Scene when in-scene, or Saved when idle)
            actorsTab_ = 0;
        }
        updateHighlightedActorLocked();
    }

    // ---- START_MENU Dynamic Row Builder (3 groups; Cast Preset shown only if >= 1 preset exists) ----
    enum class StartRowKind : uint8_t {
        Start2P = 0,
        Start3P,
        Start1P,
        CastPreset,
        DismissCompanion,
        FreeroamUndress,
        Catalog,
        Sequences,
        Furniture,
        Appearance,
        SavedChars,
        Settings,
    };

    static int buildStartRows(const UiViewState& st, StartRowKind out[12]) {
        int n = 0;
        out[n++] = StartRowKind::Start2P;
        out[n++] = StartRowKind::Start3P;
        out[n++] = StartRowKind::Start1P;
        if (!st.castPresets.empty()) {
            out[n++] = StartRowKind::CastPreset;
        }
        if (!st.activeCompanionName.empty()) {
            out[n++] = StartRowKind::DismissCompanion;
        }
        out[n++] = StartRowKind::FreeroamUndress;
        out[n++] = StartRowKind::Catalog;
        out[n++] = StartRowKind::Sequences;
        out[n++] = StartRowKind::Furniture;
        out[n++] = StartRowKind::Appearance;
        out[n++] = StartRowKind::SavedChars;
        out[n++] = StartRowKind::Settings;
        return n;
    }

    // ---- Input Handlers (called with stateMtx_ held) ----
    void handleStartMenuInputLocked(bool up, bool down, bool left, bool right, bool select) {
        StartRowKind rows[12];
        const int count = buildStartRows(view_, rows);
        stepCursor(cursor_, scroll_, count, up, down);
        if (cursor_ < 0 || cursor_ >= count) return;

        const StartRowKind rk = rows[cursor_];
        if (rk == StartRowKind::CastPreset) {
            const int castCount = static_cast<int>(view_.castPresets.size());
            if (castCount > 0) {
                selectedCastPresetIdx_ = std::clamp(selectedCastPresetIdx_, 0, castCount - 1);
                if (left || right) {
                    selectedCastPresetIdx_ = (selectedCastPresetIdx_ + (right ? +1 : -1) + castCount) % castCount;
                } else if (select) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::START_CAST_PRESET;
                    cmd.intValue = selectedCastPresetIdx_;
                    pushCommand(std::move(cmd));
                }
            }
            return;
        }

        if (!select) return;

        switch (rk) {
            case StartRowKind::Start2P:
                pushCommand({UiCommandType::START_2P_SCENE});
                break;
            case StartRowKind::Start3P:
                pushCommand({UiCommandType::START_3P_SCENE});
                break;
            case StartRowKind::Start1P:
                pushCommand({UiCommandType::START_1P_SOLO});
                break;
            case StartRowKind::DismissCompanion:
                pushCommand({UiCommandType::DISMISS_COMPANION});
                break;
            case StartRowKind::FreeroamUndress:
                pushCommand({UiCommandType::FREEROAM_TOGGLE_UNDRESS_NEAREST});
                break;
            case StartRowKind::Catalog:
                setPanelLocked(UiPanel::SEARCH_MENU);
                break;
            case StartRowKind::Sequences:
                setPanelLocked(UiPanel::SEQUENCES_MENU);
                break;
            case StartRowKind::Furniture:
                pushCommand({UiCommandType::SCAN_FURNITURE});
                setPanelLocked(UiPanel::FURNITURE_MENU);
                break;
            case StartRowKind::Appearance:
                setPanelLocked(UiPanel::APPEARANCE_MENU);
                break;
            case StartRowKind::SavedChars:
                setPanelLocked(UiPanel::ACTORS_MENU);
                break;
            case StartRowKind::Settings:
                setPanelLocked(UiPanel::SETTINGS_MENU);
                break;
            default:
                break;
        }
    }

    // Must be called with stateMtx_ held; pushCommand locks a different mutex (cmdMtx_).
    void pushSaveConfigLocked() {
        UiCommand cmd;
        cmd.type          = UiCommandType::SAVE_CONFIG;
        cmd.configPayload = view_.settings;
        pushCommand(std::move(cmd));
    }

    // ---- SCENE_MENU 4-Tab Layout Helpers ----
    // Tab 0 (Scene):    [navItems...] + [Speed if speedCount>1, PlaybackMult, Catalog, Favorite, Sequences, AutoMode, Furniture, EndScene]
    // Tab 1 (Actors):   Characters (Scene Actors), SwapRoles, UndressToggle, Wardrobe, CleanActors, Fluids, Appearance
    // Tab 2 (Camera):   FreeCam, Cinematic/POV, Align, PhotoMode/DoF, StudioLighting
    // Tab 3 (Settings): Direct 9-Category Settings & Controls directory + Reset All Defaults
    enum class SceneActionKind : uint8_t {
        Speed = 0,
        PlaybackMult,
        Catalog,
        FavoriteToggle,
        Sequences,
        AutoMode,
        Furniture,
        EndScene,
        Actors,
        SwapRoles,
        UndressToggle,
        Wardrobe,
        CleanActors,
        Fluids,
        Appearance,
        FreeCam,
        CinematicCam,
        Align,
        PhotoMode,
        StudioLight,
    };

    static int buildSceneTabActions(const UiViewState& st, int tab, SceneActionKind out[10]) {
        int n = 0;
        if (tab == 0) {
            if (st.speedCount > 1) out[n++] = SceneActionKind::Speed;
            out[n++] = SceneActionKind::PlaybackMult;
            out[n++] = SceneActionKind::Catalog;
            out[n++] = SceneActionKind::FavoriteToggle;
            out[n++] = SceneActionKind::Sequences;
            out[n++] = SceneActionKind::AutoMode;
            out[n++] = SceneActionKind::Furniture;
            out[n++] = SceneActionKind::EndScene;
        } else if (tab == 1) {
            out[n++] = SceneActionKind::Actors;
            out[n++] = SceneActionKind::SwapRoles;
            out[n++] = SceneActionKind::UndressToggle;
            out[n++] = SceneActionKind::Wardrobe;
            out[n++] = SceneActionKind::CleanActors;
            out[n++] = SceneActionKind::Fluids;
            out[n++] = SceneActionKind::Appearance;
        } else if (tab == 2) {
            out[n++] = SceneActionKind::FreeCam;
            out[n++] = SceneActionKind::CinematicCam;
            out[n++] = SceneActionKind::Align;
            out[n++] = SceneActionKind::PhotoMode;
            out[n++] = SceneActionKind::StudioLight;
        }
        return n;
    }

    static int sceneMenuRowCount(const UiViewState& st, int tab, bool compactMode) {
        const int navCount = static_cast<int>(st.navItems.size());
        if (compactMode && navCount > 0) return navCount;
        if (tab == 3) return static_cast<int>(SettingsCat::COUNT) + 1;
        SceneActionKind acts[10];
        const int actCount = buildSceneTabActions(st, tab, acts);
        return (tab == 0) ? (navCount + actCount) : actCount;
    }

    void handleSceneMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                    bool tabPrev, bool tabNext, bool shiftDown) {
        if (tabPrev || tabNext) {
            sceneMenuTab_           = (sceneMenuTab_ + (tabNext ? 1 : 3)) % 4;
            settingsResetConfirmMs_ = 0;
            cursor_                 = 0;
            scroll_                 = 0;
            return;
        }

        const int  navCount      = static_cast<int>(view_.navItems.size());
        const bool compactActive = sceneMenuCompact_ && navCount > 0;

        // Tab 3 (Settings): direct 9-category Settings & Controls directory + Reset All Defaults
        if (!compactActive && sceneMenuTab_ == 3) {
            constexpr int kCatCount = static_cast<int>(SettingsCat::COUNT);
            const int totalRows     = kCatCount + 1;
            if (up || down) {
                const int secs[2] = {0, kCatCount};
                stepCursorSection(cursor_, scroll_, totalRows, up, down, shiftDown, secs, 2);
                settingsResetConfirmMs_ = 0;
                return;
            }
            if (cursor_ >= 0 && cursor_ < kCatCount) {
                if (select || right) {
                    const int chosenCat     = cursor_;
                    settingsDirCursor_      = cursor_;
                    settingsDirScroll_      = scroll_;
                    settingsResetConfirmMs_ = 0;
                    setPanelLocked(UiPanel::SETTINGS_MENU);
                    settingsFromSceneTab_   = true;
                    settingsCat_            = chosenCat;
                    settingsSubTab_         = 0;
                    rebindCapture_          = -1;
                    cursor_                 = 0;
                    scroll_                 = 0;
                }
                return;
            }
            if (cursor_ == kCatCount && select) {
                const ULONGLONG now = GetTickCount64();
                if (isConfirmActive(settingsResetConfirmMs_, now)) {
                    settingsResetConfirmMs_ = 0;
                    view_.settings.resetGameplayDefaults();
                    i18n::applyConfigLanguage(view_.settings.language);
                    pushSaveConfigLocked();
                } else {
                    settingsResetConfirmMs_ = now;
                }
            }
            return;
        }

        SceneActionKind acts[10];
        const int actCount = buildSceneTabActions(view_, sceneMenuTab_, acts);
        const int navRows  = (sceneMenuTab_ == 0) ? navCount : 0;
        const int total    = compactActive ? navCount : (navRows + actCount);

        if (!compactActive && navRows > 0) {
            const int secs[2] = {0, navRows};
            stepCursorSection(cursor_, scroll_, total, up, down, shiftDown, secs, 2);
        } else {
            stepCursor(cursor_, scroll_, total, up, down);
        }

        if (cursor_ < navRows) {
            if (select) {
                const NavItemView& nav = view_.navItems[static_cast<size_t>(cursor_)];
                if (isBackNavItem(nav)) {
                    preferBackNavOnNextScene_ = true;
                    lastBackNavIcon_          = nav.iconPath;
                } else {
                    preferBackNavOnNextScene_ = false;
                    lastBackNavIcon_.clear();
                }
                UiCommand cmd;
                cmd.type   = UiCommandType::NAVIGATE_SCENE;
                cmd.strArg = nav.destinationId;
                pushCommand(std::move(cmd));
            }
            return;
        }

        const int actIdx = cursor_ - navRows;
        if (actIdx < 0 || actIdx >= actCount) return;
        const SceneActionKind ak = acts[actIdx];

        if (ak == SceneActionKind::Speed) {
            if (left)                 pushCommand({UiCommandType::SPEED_DELTA, -1});
            else if (right || select) pushCommand({UiCommandType::SPEED_DELTA, +1});
            return;
        }
        if (ak == SceneActionKind::PlaybackMult) {
            if (left || right) {
                const float step = shiftDown ? 0.25f : 0.10f;
                const float cur  = std::clamp(view_.playbackSpeedMult, 0.50f, 2.50f);
                const float nxt  = std::round(std::clamp(cur + (right ? +step : -step), 0.50f, 2.50f) * 20.0f) / 20.0f;
                UiCommand cmd{};
                cmd.type     = UiCommandType::SET_PLAYBACK_SPEED_MULT;
                cmd.floatArg = nxt;
                pushCommand(std::move(cmd));
            } else if (select) {
                UiCommand cmd{};
                cmd.type     = UiCommandType::SET_PLAYBACK_SPEED_MULT;
                cmd.floatArg = 1.0f;
                pushCommand(std::move(cmd));
            }
            return;
        }
        if (ak == SceneActionKind::SwapRoles) {
            if (left || right || select) {
                UiCommand cmd{};
                cmd.type     = UiCommandType::SWAP_ROLES;
                cmd.intValue = left ? -1 : +1;
                pushCommand(std::move(cmd));
            }
            return;
        }
        if (ak == SceneActionKind::CinematicCam) {
            if (left || right || select) {
                UiCommand cmd{};
                cmd.type     = UiCommandType::TOGGLE_CINEMATIC_CAM;
                cmd.intValue = left ? -1 : +1;
                pushCommand(std::move(cmd));
            }
            return;
        }

        if (!select) return;
        switch (ak) {
            case SceneActionKind::Catalog:
                setPanelLocked(UiPanel::SEARCH_MENU);
                break;
            case SceneActionKind::FavoriteToggle: {
                UiCommand cmd{};
                cmd.type   = UiCommandType::TOGGLE_FAVORITE_SCENE;
                cmd.strArg = view_.sceneId;
                pushCommand(std::move(cmd));
                break;
            }
            case SceneActionKind::Sequences:
                setPanelLocked(UiPanel::SEQUENCES_MENU);
                break;
            case SceneActionKind::AutoMode:
                pushCommand({UiCommandType::TOGGLE_AUTOMODE});
                break;
            case SceneActionKind::Furniture:
                pushCommand({UiCommandType::SCAN_FURNITURE});
                setPanelLocked(UiPanel::FURNITURE_MENU);
                break;
            case SceneActionKind::EndScene:
                pushCommand({UiCommandType::END_SCENE});
                panel_ = UiPanel::NONE;
                updateHighlightedActorLocked();
                break;
            case SceneActionKind::UndressToggle:
                pushCommand({UiCommandType::TOGGLE_UNDRESS});
                break;
            case SceneActionKind::Wardrobe:
                setPanelLocked(UiPanel::WARDROBE_MENU);
                break;
            case SceneActionKind::CleanActors:
                pushCommand({UiCommandType::CLEAN_ACTORS});
                break;
            case SceneActionKind::Fluids:
                setPanelLocked(UiPanel::FLUIDS_MENU);
                break;
            case SceneActionKind::Appearance:
                setPanelLocked(UiPanel::APPEARANCE_MENU);
                break;
            case SceneActionKind::Actors:
                setPanelLocked(UiPanel::ACTORS_MENU);
                break;
            case SceneActionKind::FreeCam:
                pushCommand({UiCommandType::TOGGLE_FREECAM});
                break;
            case SceneActionKind::Align:
                setPanelLocked(UiPanel::ALIGN_MENU);
                break;
            case SceneActionKind::PhotoMode:
                photoStudioTab_ = 0;
                setPanelLocked(UiPanel::PHOTO_STUDIO_MENU);
                break;
            case SceneActionKind::StudioLight:
                photoStudioTab_ = 1;
                setPanelLocked(UiPanel::PHOTO_STUDIO_MENU);
                break;
            default:
                break;
        }
    }

    static const char* sequencesTitle() {
        return i18n::tr(i18n::Str::SeqTitle);
    }

    // Contextual SEQUENCES_MENU header rows: playback controls appear ONLY while playing!
    enum class SeqCtrlRow : uint8_t {
        Record = 0,
        QueueBuilder,
        PauseResume,
        StepSkip,
        DurScale,
        Loop,
        Stop,
        Reload,
    };

    static int buildSeqCtrlRows(bool playing, SeqCtrlRow out[8]) {
        int n = 0;
        out[n++] = SeqCtrlRow::Record;
        out[n++] = SeqCtrlRow::QueueBuilder;
        if (playing) {
            out[n++] = SeqCtrlRow::PauseResume;
            out[n++] = SeqCtrlRow::StepSkip;
            out[n++] = SeqCtrlRow::Loop;
            out[n++] = SeqCtrlRow::Stop;
        }
        out[n++] = SeqCtrlRow::DurScale;
        out[n++] = SeqCtrlRow::Reload;
        return n;
    }

    void openSearchQueuePickerLocked(int targetIdx) {
        searchQueueTarget_ = targetIdx;
        searchExpandedIdx_ = -1;
        setPanelLocked(UiPanel::SEARCH_MENU);
    }

    void handleSequencesMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                        bool delKey, bool shiftDown, bool moveUp, bool moveDown) {
        const int listCount = view_.sequences ? static_cast<int>(view_.sequences->size()) : 0;

        // Inline step editor / Draft Queue Builder mode
        if (seqEditIdx_ != kSeqEditNone) {
            const bool isDraft = (seqEditIdx_ == kSeqEditDraft);
            if (!isDraft && (seqEditIdx_ < 0 || seqEditIdx_ >= listCount)) {
                seqEditIdx_ = kSeqEditNone;
                cursor_     = 0;
                scroll_     = 0;
                return;
            }
            const SequenceEntryView& e = isDraft ? view_.seqDraft
                                                 : (*view_.sequences)[static_cast<size_t>(seqEditIdx_)];
            const bool editable = isDraft || e.editable;
            const int stepCount    = static_cast<int>(e.stepViews.size());
            const int firstStepRow = isDraft ? kSeqEditFirstRow : (kSeqEditFirstRow + 1);
            const int total        = firstStepRow + stepCount;
            if (up || down) {
                const int secs[2] = {0, firstStepRow};
                stepCursorSection(cursor_, scroll_, total, up, down, shiftDown, secs, stepCount > 0 ? 2 : 1);
                return;
            }
            cursor_ = std::clamp(cursor_, 0, std::max(0, total - 1));
            UiCommand cmd{};
            if (isDraft) {
                switch (cursor_) {
                    case 0:
                        if (!select) return;
                        openSearchQueuePickerLocked(kSeqEditDraft);
                        return;
                    case 1:
                        if (!select || e.playable <= 0) return;
                        cmd.type     = UiCommandType::SEQ_QUEUE_SAVE;
                        cmd.intValue = 1;  // Save & Play
                        seqEditIdx_  = kSeqEditNone;
                        cursor_      = 0;
                        scroll_      = 0;
                        break;
                    case 2:
                        if (delKey && stepCount > 0) {
                            cmd.type = UiCommandType::SEQ_QUEUE_CLEAR;
                            break;
                        }
                        if (!select || stepCount <= 0) return;
                        cmd.type     = UiCommandType::SEQ_QUEUE_SAVE;
                        cmd.intValue = 0;  // Save only
                        seqEditIdx_  = kSeqEditNone;
                        cursor_      = 0;
                        scroll_      = 0;
                        break;
                    case 3:
                        if (!(select || left || right)) return;
                        cmd.type   = UiCommandType::SEQ_EDIT_LOOP;
                        cmd.intArg = kSeqEditDraft;
                        break;
                    default: {
                        const int sIdx = cursor_ - kSeqEditFirstRow;
                        if (sIdx < 0 || sIdx >= stepCount) return;
                        if (moveUp || moveDown) {
                            const int dir = moveUp ? -1 : +1;
                            if (sIdx + dir < 0 || sIdx + dir >= stepCount) return;
                            cmd.type     = UiCommandType::SEQ_QUEUE_MOVE;
                            cmd.intArg   = kSeqEditDraft;
                            cmd.subArg   = sIdx;
                            cmd.intValue = dir;
                            cursor_     += dir;
                            clampScroll(cursor_, scroll_, total);
                        } else if (left || right) {
                            const float step = shiftDown ? 5.0f : 1.0f;
                            cmd.type     = UiCommandType::SEQ_EDIT_STEP_DUR;
                            cmd.intArg   = kSeqEditDraft;
                            cmd.subArg   = sIdx;
                            cmd.floatArg = left ? -step : +step;
                        } else if (select) {
                            cmd.type   = UiCommandType::SEQ_EDIT_STEP_CLIMAX;
                            cmd.intArg = kSeqEditDraft;
                            cmd.subArg = sIdx;
                        } else if (delKey) {
                            cmd.type   = UiCommandType::SEQ_EDIT_STEP_DEL;
                            cmd.intArg = kSeqEditDraft;
                            cmd.subArg = sIdx;
                            if (sIdx == stepCount - 1 && cursor_ > kSeqEditFirstRow) --cursor_;
                        } else {
                            return;
                        }
                        break;
                    }
                }
            } else {
                switch (cursor_) {
                    case 0:
                        if (!select || e.playable <= 0) return;
                        cmd.type   = UiCommandType::SEQ_PLAY;
                        cmd.intArg = seqEditIdx_;
                        break;
                    case 1:
                        if (!select || !editable) return;
                        openSearchQueuePickerLocked(seqEditIdx_);
                        return;
                    case 2:
                        if (!(select || left || right) || !editable) return;
                        cmd.type   = UiCommandType::SEQ_EDIT_LOOP;
                        cmd.intArg = seqEditIdx_;
                        break;
                    case 3:
                        if (!(left || right) || !editable) return;
                        cmd.type     = UiCommandType::SEQ_EDIT_SCALE_ALL;
                        cmd.intArg   = seqEditIdx_;
                        cmd.floatArg = left ? (shiftDown ? 0.75f : 0.9f) : (shiftDown ? 1.25f : 1.1f);
                        break;
                    case 4: {
                        if (!select || !editable) return;
                        const size_t copyLen = std::min<size_t>(e.name.size(), static_cast<size_t>(kRenameBufMaxLen));
                        std::memcpy(renameBuf_, e.name.data(), copyLen);
                        renameBuf_[copyLen] = '\0';
                        renameBufLen_       = static_cast<int>(copyLen);
                        renamingSeq_        = true;
                        setRenamingSavedLocked(true);
                        return;
                    }
                    default: {
                        const int sIdx = cursor_ - firstStepRow;
                        if (sIdx < 0 || sIdx >= stepCount || !editable) return;
                        if (moveUp || moveDown) {
                            const int dir = moveUp ? -1 : +1;
                            if (sIdx + dir < 0 || sIdx + dir >= stepCount) return;
                            cmd.type     = UiCommandType::SEQ_QUEUE_MOVE;
                            cmd.intArg   = seqEditIdx_;
                            cmd.subArg   = sIdx;
                            cmd.intValue = dir;
                            cursor_     += dir;
                            clampScroll(cursor_, scroll_, total);
                        } else if (left || right) {
                            const float step = shiftDown ? 5.0f : 1.0f;
                            cmd.type     = UiCommandType::SEQ_EDIT_STEP_DUR;
                            cmd.intArg   = seqEditIdx_;
                            cmd.subArg   = sIdx;
                            cmd.floatArg = left ? -step : +step;
                        } else if (select) {
                            cmd.type   = UiCommandType::SEQ_EDIT_STEP_CLIMAX;
                            cmd.intArg = seqEditIdx_;
                            cmd.subArg = sIdx;
                        } else if (delKey) {
                            if (stepCount <= 1) return;
                            cmd.type   = UiCommandType::SEQ_EDIT_STEP_DEL;
                            cmd.intArg = seqEditIdx_;
                            cmd.subArg = sIdx;
                            if (sIdx == stepCount - 1 && cursor_ > firstStepRow) --cursor_;
                        } else {
                            return;
                        }
                        break;
                    }
                }
            }
            pushCommand(std::move(cmd));
            return;
        }

        const bool playing = view_.seqPlayingIdx >= 0;
        SeqCtrlRow ctrlRows[8];
        const int firstSeqRow = buildSeqCtrlRows(playing, ctrlRows);
        const int total       = firstSeqRow + listCount;
        if (up || down) {
            const int secs[2] = {0, firstSeqRow};
            stepCursorSection(cursor_, scroll_, total, up, down, shiftDown, secs, listCount > 0 ? 2 : 1);
            seqDelConfirmIdx_ = -1;
            return;
        }
        cursor_ = std::clamp(cursor_, 0, std::max(0, total - 1));
        UiCommand cmd{};
        if (cursor_ < firstSeqRow) {
            switch (ctrlRows[cursor_]) {
                case SeqCtrlRow::Record:
                    if (!select || (!view_.sceneActive && !view_.seqRecording)) return;
                    cmd.type = UiCommandType::SEQ_RECORD;
                    break;
                case SeqCtrlRow::QueueBuilder:
                    if (delKey && view_.seqDraft.steps > 0) {
                        cmd.type = UiCommandType::SEQ_QUEUE_CLEAR;
                        break;
                    }
                    if (!(select || right)) return;
                    seqSavedCursor_   = cursor_;
                    seqSavedScroll_   = scroll_;
                    seqDelConfirmIdx_ = -1;
                    if (select && view_.seqDraft.steps == 0) {
                        openSearchQueuePickerLocked(kSeqEditDraft);
                    } else {
                        seqEditIdx_ = kSeqEditDraft;
                        cursor_     = 0;
                        scroll_     = 0;
                    }
                    return;
                case SeqCtrlRow::PauseResume:
                    if (!select || !playing) return;
                    cmd.type = UiCommandType::SEQ_PAUSE;
                    break;
                case SeqCtrlRow::StepSkip:
                    if (!playing || !(left || right)) return;
                    cmd.type   = UiCommandType::SEQ_SKIP;
                    cmd.intArg = left ? -1 : +1;
                    break;
                case SeqCtrlRow::DurScale:
                    if (!(left || right || select)) return;
                    cmd.type     = UiCommandType::SEQ_DURATION_SCALE;
                    cmd.floatArg = select ? 0.0f : (left ? -0.25f : +0.25f);
                    break;
                case SeqCtrlRow::Loop:
                    if (!playing) return;
                    cmd.type = UiCommandType::SEQ_LOOP;
                    break;
                case SeqCtrlRow::Stop:
                    if (!select || !playing) return;
                    cmd.type = UiCommandType::SEQ_STOP;
                    break;
                case SeqCtrlRow::Reload:
                    if (!select) return;
                    cmd.type = UiCommandType::SEQ_RELOAD;
                    break;
            }
            pushCommand(std::move(cmd));
            return;
        }
        {
            const int idx = cursor_ - firstSeqRow;
            if (idx < 0 || idx >= listCount) return;
            const SequenceEntryView& e = (*view_.sequences)[static_cast<size_t>(idx)];
            if (right) {
                seqSavedCursor_   = cursor_;
                seqSavedScroll_   = scroll_;
                seqEditIdx_       = idx;
                seqDelConfirmIdx_ = -1;
                cursor_           = 0;
                scroll_           = 0;
                return;
            }
            if (delKey) {
                if (!e.editable) return;
                const ULONGLONG now = GetTickCount64();
                if (seqDelConfirmIdx_ == idx && isConfirmActive(seqDelConfirmMs_, now)) {
                    seqDelConfirmIdx_ = -1;
                    seqDelConfirmMs_  = 0;
                    cmd.type          = UiCommandType::SEQ_DELETE;
                    cmd.intArg        = idx;
                    pushCommand(std::move(cmd));
                    return;
                }
                seqDelConfirmIdx_ = idx;
                seqDelConfirmMs_  = now;
                return;
            }
            if (!select || e.playable <= 0) return;
            cmd.type   = UiCommandType::SEQ_PLAY;
            cmd.intArg = idx;
            pushCommand(std::move(cmd));
            return;
        }
    }

    void handleWardrobeMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                       bool tabPrev, bool tabNext, bool delKey) {
        if (tabPrev || tabNext) {
            wardrobeTab_ = (wardrobeTab_ + 1) % 2;
            cursor_ = 0;
            scroll_ = 0;
            wardrobeDelConfirmIdx_ = -1;
            wardrobeDelConfirmMs_  = 0;
            return;
        }

        const int actorCount = std::max(1, static_cast<int>(view_.actors.size()));
        if (wardrobeActorIdx_ >= actorCount) wardrobeActorIdx_ = 0;

        const int presetCount = static_cast<int>(view_.undressPresets.size());
        const int totalRows = (wardrobeTab_ == 0) ? (1 + vsu::kClothSlotCount) : (2 + presetCount);

        if (up) {
            cursor_ = (cursor_ - 1 + totalRows) % totalRows;
            clampScroll(cursor_, scroll_, totalRows);
            wardrobeDelConfirmIdx_ = -1;
            return;
        }
        if (down) {
            cursor_ = (cursor_ + 1) % totalRows;
            clampScroll(cursor_, scroll_, totalRows);
            wardrobeDelConfirmIdx_ = -1;
            return;
        }

        if (cursor_ == 0 && (left || right || select)) {
            if (actorCount > 1) {
                wardrobeActorIdx_ = (wardrobeActorIdx_ + (left ? (actorCount - 1) : 1)) % actorCount;
                updateHighlightedActorLocked();
            }
            return;
        }

        if (wardrobeTab_ == 0) {
            const int slotIdx = cursor_ - 1;
            if (slotIdx >= 0 && slotIdx < vsu::kClothSlotCount && (select || left || right)) {
                UiCommand cmd{};
                cmd.type     = UiCommandType::TOGGLE_CLOTH_SLOT;
                cmd.intArg   = wardrobeActorIdx_;
                cmd.intValue = slotIdx;
                pushCommand(std::move(cmd));
            }
        } else {
            if (cursor_ == 1 && select) {
                UiCommand cmd{};
                cmd.type   = UiCommandType::SAVE_UNDRESS_PRESET;
                cmd.intArg = wardrobeActorIdx_;
                pushCommand(std::move(cmd));
            } else if (cursor_ >= 2) {
                const int pIdx = cursor_ - 2;
                if (pIdx >= 0 && pIdx < presetCount) {
                    if (delKey && !view_.undressPresets[static_cast<size_t>(pIdx)].builtin) {
                        const ULONGLONG now = GetTickCount64();
                        if (wardrobeDelConfirmIdx_ == pIdx && isConfirmActive(wardrobeDelConfirmMs_, now)) {
                            wardrobeDelConfirmIdx_ = -1;
                            wardrobeDelConfirmMs_  = 0;
                            UiCommand cmd{};
                            cmd.type     = UiCommandType::DELETE_UNDRESS_PRESET;
                            cmd.intValue = pIdx;
                            pushCommand(std::move(cmd));
                        } else {
                            wardrobeDelConfirmIdx_ = pIdx;
                            wardrobeDelConfirmMs_  = now;
                        }
                    } else if (select) {
                        wardrobeDelConfirmIdx_ = -1;
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::APPLY_UNDRESS_PRESET;
                        cmd.intArg   = wardrobeActorIdx_;
                        cmd.intValue = pIdx;
                        pushCommand(std::move(cmd));
                    }
                }
            }
        }
    }

    void handleFluidsMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                     bool targetPrev, bool targetNext, bool delKey, bool shiftDown) {
        const int actorCount = std::max(1, static_cast<int>(view_.actors.size()));
        if (fluidActorIdx_ >= actorCount) fluidActorIdx_ = 0;

        if ((targetPrev || targetNext) && actorCount > 1) {
            fluidActorIdx_ = (fluidActorIdx_ + (targetNext ? 1 : (actorCount - 1))) % actorCount;
            updateHighlightedActorLocked();
            return;
        }

        if (up || down) {
            const int secs[2] = {0, kFluidFirstAreaRow};
            stepCursorSection(cursor_, scroll_, kFluidRowCount, up, down, shiftDown, secs, 2);
            return;
        }
        if (cursor_ == 0) {
            if ((left || right || select) && actorCount > 1) {
                fluidActorIdx_ = (fluidActorIdx_ + (left ? (actorCount - 1) : 1)) % actorCount;
                updateHighlightedActorLocked();
            }
            return;
        }
        if (cursor_ == 1) {
            if (left || right || select) fluidAmount_ = (fluidAmount_ + (left ? 2 : 1)) % 3;
            return;
        }
        UiCommand cmd{};
        cmd.intArg = fluidActorIdx_;
        if (cursor_ == 2 || cursor_ == 3) {
            if (!select) return;
            cmd.type = UiCommandType::FLUID_CLEAR;
            if (cursor_ == 3) cmd.intArg = -1;  // everyone + ground
            cmd.intValue = -1;                  // all areas
            pushCommand(std::move(cmd));
            return;
        }
        const int area = cursor_ - kFluidFirstAreaRow;
        if (area < 0 || area >= kFluidAreaCount) return;
        cmd.intValue = kFluidAreas[area].zone;
        if (delKey || left) {
            cmd.type = UiCommandType::FLUID_CLEAR;
        } else if (select || right) {
            cmd.type   = UiCommandType::FLUID_APPLY;
            cmd.subArg = fluidAmount_;
        } else {
            return;
        }
        pushCommand(std::move(cmd));
    }

    void handlePhotoStudioMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                          bool tabPrev, bool tabNext, bool shiftDown) {
        if (tabPrev || tabNext) {
            photoStudioTab_ = (photoStudioTab_ + (tabNext ? 1 : 1)) % 2;
            cursor_ = 0;
            scroll_ = 0;
            updateHighlightedActorLocked();
            return;
        }
        const int dir = right ? +1 : (left ? -1 : 0);
        const int actorCount = std::max(1, static_cast<int>(view_.actors.size()));
        photoActorIdx_ = std::clamp(photoActorIdx_, 0, actorCount - 1);
        photoLightSlot_ = std::clamp(photoLightSlot_, 0, 2);

        if (photoStudioTab_ == 0) {
            // Tab 0: PhotoMode (Freeze-Frame, Step, Roll, DoF, Facial Override)
            constexpr int kRows = 11;
            const int secs[3] = {0, 3, 8};
            stepCursorSection(cursor_, scroll_, kRows, up, down, shiftDown, secs, 3);
            if (dir == 0 && !select) return;

            switch (cursor_) {
                case 0:  // Freeze-Frame toggle
                    pushCommand({UiCommandType::TOGGLE_PHOTOMODE});
                    break;
                case 1:  // Frame Step (-0.05s / +0.05s)
                    if (dir != 0 || select) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::PHOTO_STEP_FRAME;
                        cmd.floatArg = (dir < 0) ? -0.05f : +0.05f;
                        pushCommand(std::move(cmd));
                    }
                    break;
                case 2: {  // Camera Roll (Dutch Angle)
                    UiCommand cmd{};
                    cmd.type = UiCommandType::PHOTO_ADJUST_ROLL;
                    if (select && dir == 0) {
                        cmd.boolValue = true;  // Enter resets roll to 0°
                    } else {
                        cmd.floatArg = static_cast<float>(dir) * std::clamp(view_.settings.photoModeRollStepDeg, 1.0f, 15.0f);
                    }
                    pushCommand(std::move(cmd));
                    break;
                }
                case 3: {  // Depth of Field On/Off
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::PHOTO_SET_DOF;
                    cmd.subArg = 0;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 4: {  // DoF Auto-Focus On/Off
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::PHOTO_SET_DOF;
                    cmd.subArg = 1;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 5: {  // Focus Distance (manual adjust)
                    if (dir != 0) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::PHOTO_SET_DOF;
                        cmd.subArg   = 2;
                        cmd.floatArg = static_cast<float>(dir) * 0.15f;
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 6: {  // DoF Blur Strength
                    if (dir != 0) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::PHOTO_SET_DOF;
                        cmd.subArg   = 3;
                        cmd.floatArg = static_cast<float>(dir) * 0.05f;
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 7: {  // DoF in Cinematic Director
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::PHOTO_SET_DOF;
                    cmd.subArg = 4;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 8: {  // Facial Override Target Actor
                    const int d = (dir != 0) ? dir : +1;
                    photoActorIdx_ = (photoActorIdx_ + d + actorCount) % actorCount;
                    updateHighlightedActorLocked();
                    break;
                }
                case 9: {  // Manual Facial Expression Preset
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::PHOTO_SET_FACIAL;
                    cmd.intArg = photoActorIdx_;
                    cmd.subArg = (dir != 0) ? dir : +1;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 10:  // Reset Roll & Facial Overrides
                    if (select) {
                        pushCommand({UiCommandType::PHOTO_RESET_ALL});
                    }
                    break;
                default:
                    break;
            }
        } else {
            // Tab 1: Studio Lighting (AutoLight Rig + 3 Custom Placeable Lights)
            constexpr int kRows = 12;
            const int secs[2] = {0, 6};
            stepCursorSection(cursor_, scroll_, kRows, up, down, shiftDown, secs, 2);
            if (dir == 0 && !select) return;

            switch (cursor_) {
                case 0: {  // AutoLight Mode (Off / Auto / Always On)
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::LIGHT_SET_AUTO;
                    cmd.subArg = 0;
                    cmd.intArg = (dir != 0) ? dir : +1;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 1: {  // Color Temperature / Aesthetic Preset
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::LIGHT_SET_AUTO;
                    cmd.subArg = 1;
                    cmd.intArg = (dir != 0) ? dir : +1;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 2: {  // AutoLight Brightness
                    if (dir != 0) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::LIGHT_SET_AUTO;
                        cmd.subArg   = 2;
                        cmd.floatArg = static_cast<float>(dir) * 0.15f;
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 3: {  // AutoLight Range
                    if (dir != 0) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::LIGHT_SET_AUTO;
                        cmd.subArg   = 3;
                        cmd.floatArg = static_cast<float>(dir) * 0.5f;
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 4: {  // Rim Light Strength
                    if (dir != 0) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::LIGHT_SET_AUTO;
                        cmd.subArg   = 4;
                        cmd.floatArg = static_cast<float>(dir) * 0.10f;
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 5: {  // Intimate / Scene Fill Toggle
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::LIGHT_SET_AUTO;
                    cmd.subArg = 5;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 6: {  // Custom Light Slot (1..3): Left/Right selects slot, Enter toggles ON/OFF
                    if (dir != 0) {
                        photoLightSlot_ = (photoLightSlot_ + dir + 3) % 3;
                    } else if (select) {
                        UiCommand cmd{};
                        cmd.type   = UiCommandType::LIGHT_CUSTOM_OP;
                        cmd.intArg = photoLightSlot_;
                        cmd.subArg = 0;  // toggle
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 7: {  // Place Selected Custom Light at Camera
                    if (select) {
                        UiCommand cmd{};
                        cmd.type   = UiCommandType::LIGHT_CUSTOM_OP;
                        cmd.intArg = photoLightSlot_;
                        cmd.subArg = 1;  // place at camera
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 8: {  // Snap Selected Light to Face (Enter/Left) or Scene Center (Right)
                    UiCommand cmd{};
                    cmd.type   = UiCommandType::LIGHT_CUSTOM_OP;
                    cmd.intArg = photoLightSlot_;
                    cmd.subArg = (right) ? 3 : 2;  // 2=face, 3=center
                    pushCommand(std::move(cmd));
                    break;
                }
                case 9: {  // Selected Light Color Preset
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::LIGHT_CUSTOM_OP;
                    cmd.intArg   = photoLightSlot_;
                    cmd.subArg   = 4;
                    cmd.intValue = (dir != 0) ? dir : +1;
                    pushCommand(std::move(cmd));
                    break;
                }
                case 10: {  // Selected Light Brightness & Range (Left/Right brightness; Shift+Left/Right range)
                    if (dir != 0) {
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::LIGHT_CUSTOM_OP;
                        cmd.intArg   = photoLightSlot_;
                        cmd.subArg   = shiftDown ? 6 : 5;
                        cmd.floatArg = static_cast<float>(dir) * (shiftDown ? 0.5f : 0.2f);
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                case 11: {  // Reset All Custom Lights
                    if (select) {
                        UiCommand cmd{};
                        cmd.type   = UiCommandType::LIGHT_CUSTOM_OP;
                        cmd.intArg = 0;
                        cmd.subArg = 7;
                        pushCommand(std::move(cmd));
                    }
                    break;
                }
                default:
                    break;
            }
        }
    }

    void handleAlignMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                    bool targetPrev, bool targetNext, bool shiftDown) {
        // Target 0 = All Actors (Whole Scene): 0=Target, 1=Step, 2=X, 3=Y, 4=Z, 5=Rot,
        //                                     6=Reset Scene, 7=Save Anchor Offset, 8=Reset Anchor Offset,
        //                                     9=Copy to stages, 10=Save
        // Target 1..N = Actor 0..N-1:          0=Target, 1=Step, 2=X, 3=Y, 4=Z, 5=Rot, 6=Tilt Fwd, 7=Tilt Side,
        //                                     8=Scale, 9=SoS Bend, 10=Reset, 11=Copy to stages, 12=Save
        const int actorCount  = std::max(1, static_cast<int>(view_.alignSlots.size()));
        const int targetCount = actorCount + 1;  // 0 = Whole Scene, 1..actorCount = per-actor
        alignActorIdx_ = std::clamp(alignActorIdx_, 0, targetCount - 1);
        alignStepIdx_  = std::clamp(alignStepIdx_, 0, kAlignStepCount - 1);

        if ((targetPrev || targetNext) && targetCount > 1) {
            alignActorIdx_ = (alignActorIdx_ + (targetNext ? +1 : -1) + targetCount) % targetCount;
            const int newCount = (alignActorIdx_ == 0) ? 11 : 13;
            if (cursor_ >= newCount) cursor_ = newCount - 1;
            updateHighlightedActorLocked();
            return;
        }

        const bool wholeScene = (alignActorIdx_ == 0);
        const int kCount      = wholeScene ? 11 : 13;
        const int secs[2]     = {0, wholeScene ? 6 : 10};
        stepCursorSection(cursor_, scroll_, kCount, up, down, shiftDown, secs, 2);

        const int dir = right ? +1 : (left ? -1 : 0);

        if (cursor_ == 0 && (dir != 0 || select)) {
            const int d = (dir != 0) ? dir : +1;
            alignActorIdx_ = (alignActorIdx_ + d + targetCount) % targetCount;
            const int newCount = (alignActorIdx_ == 0) ? 11 : 13;
            if (cursor_ >= newCount) cursor_ = newCount - 1;
            updateHighlightedActorLocked();
        } else if (cursor_ == 1 && (dir != 0 || select)) {
            const int d = (dir != 0) ? dir : +1;
            alignStepIdx_ = (alignStepIdx_ + d + kAlignStepCount) % kAlignStepCount;
        } else if (wholeScene) {
            if (cursor_ >= 2 && cursor_ <= 5 && dir != 0) {
                const int axis = cursor_ - 2;  // 0=Left/Right, 1=Fwd/Back, 2=Up/Down, 3=Rot
                float step = (axis == 3) ? kAlignRotSteps[alignStepIdx_] : kAlignPosSteps[alignStepIdx_];
                if (shiftDown) step *= (axis == 3) ? 2.0f : 5.0f;
                else if (gamepadAlignBoost_) step *= gamepad::kAlignBoostMultiplier;
                UiCommand cmd;
                cmd.type     = UiCommandType::SCENE_SHIFT;
                cmd.subArg   = axis;
                cmd.floatArg = step * static_cast<float>(dir);
                pushCommand(std::move(cmd));
            } else if (cursor_ == 6 && select) {
                pushCommand({UiCommandType::SCENE_SHIFT_RESET});
            } else if (cursor_ == 7 && select) {
                pushCommand({UiCommandType::ALIGN_SAVE_OFFSET});
            } else if (cursor_ == 8 && select) {
                pushCommand({UiCommandType::ALIGN_RESET_OFFSET});
            } else if (cursor_ == 9 && select) {
                pushCommand({UiCommandType::ALIGN_COPY_STAGES, -1});
            } else if (cursor_ == 10 && select) {
                pushCommand({UiCommandType::ALIGN_SAVE});
            }
        } else {
            const int slot = alignActorIdx_ - 1;
            if (cursor_ >= 2 && cursor_ <= 8 && dir != 0) {
                const int  axis  = kAlignRowAxis[cursor_ - 2];
                const bool isDeg = (axis == 3 || axis == 6 || axis == 7);
                float step = kAlignPosSteps[alignStepIdx_];
                if (isDeg) step = kAlignRotSteps[alignStepIdx_];
                if (axis == 4) step = kAlignSclSteps[alignStepIdx_];
                if (shiftDown) step *= (isDeg || axis == 4) ? 2.0f : 5.0f;
                else if (gamepadAlignBoost_) step *= gamepad::kAlignBoostMultiplier;
                UiCommand cmd;
                cmd.type     = UiCommandType::ALIGN_ADJUST;
                cmd.intArg   = slot;
                cmd.subArg   = axis;
                cmd.floatArg = step * static_cast<float>(dir);
                pushCommand(std::move(cmd));
            } else if (cursor_ == 9 && dir != 0) {
                UiCommand cmd;
                cmd.type     = UiCommandType::ALIGN_ADJUST;
                cmd.intArg   = slot;
                cmd.subArg   = 5;  // 5=SoS Bend (step 1, range -10..+9)
                cmd.floatArg = static_cast<float>(dir);
                pushCommand(std::move(cmd));
            } else if (cursor_ == 10 && select) {
                pushCommand({UiCommandType::ALIGN_RESET, slot});
            } else if (cursor_ == 11 && select) {
                pushCommand({UiCommandType::ALIGN_COPY_STAGES, slot});
            } else if (cursor_ == 12 && select) {
                pushCommand({UiCommandType::ALIGN_SAVE});
            }
        }
    }

    void handleSearchTypingKeyLocked(DWORD vk) {
        if (vk == VK_ESCAPE || vk == VK_RETURN) {
            setSearchTypingLocked(false);
            return;
        }

        if (vk == VK_DELETE) {
            if (searchQueryLen_ > 0) {
                clearSearchQueryLocked();
            }
            return;
        }

        if (vk == VK_BACK) {
            const bool ctrlDown = scancode::rawKeyDown(VK_CONTROL);
            if (ctrlDown) {
                if (searchQueryLen_ > 0) {
                    clearSearchQueryLocked();
                }
            } else if (searchQueryLen_ > 0) {
                --searchQueryLen_;
                searchQuery_[searchQueryLen_] = '\0';
                cursor_       = 0;
                scroll_       = 0;
                searchCursor_ = 0;
                searchScroll_ = 0;
            }
            return;
        }

        // Allow scrolling filtered results even while typing
        if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT) {
            const auto filtered = filterSearchRowsLocked();
            const int total = static_cast<int>(filtered.size());
            if (total > 0) {
                if (vk == VK_PRIOR) {
                    cursor_ = std::max(0, cursor_ - kMaxVisibleRows);
                    scroll_ = std::max(0, scroll_ - kMaxVisibleRows);
                    clampScroll(cursor_, scroll_, total);
                } else if (vk == VK_NEXT) {
                    cursor_ = std::min(total - 1, cursor_ + kMaxVisibleRows);
                    scroll_ = std::min(std::max(0, total - kMaxVisibleRows), scroll_ + kMaxVisibleRows);
                    clampScroll(cursor_, scroll_, total);
                } else {
                    stepCursor(cursor_, scroll_, total, vk == VK_UP, vk == VK_DOWN);
                }
            } else {
                cursor_ = 0;
                scroll_ = 0;
            }
            searchCursor_ = cursor_;
            searchScroll_ = scroll_;
            return;
        }

        // Map printable ASCII: A-Z, 0-9, space, '-', '_'
        char ch = 0;
        if (vk >= 'A' && vk <= 'Z') {
            ch = static_cast<char>(vk - 'A' + 'a');
        } else if (vk >= '0' && vk <= '9') {
            ch = static_cast<char>(vk);
        } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
            ch = static_cast<char>('0' + (vk - VK_NUMPAD0));
        } else if (vk == VK_SPACE) {
            ch = ' ';
        } else if (vk == VK_OEM_MINUS) {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            ch = shiftDown ? '_' : '-';
        } else if (vk == VK_SUBTRACT) {
            ch = '-';
        }

        if (ch != 0 && searchQueryLen_ < kSearchQueryMaxLen) {
            searchQuery_[searchQueryLen_++] = ch;
            searchQuery_[searchQueryLen_]   = '\0';
            cursor_       = 0;
            scroll_       = 0;
            searchCursor_ = 0;
            searchScroll_ = 0;
        }
    }

    void handleSearchMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                     bool packPrev, bool packNext,
                                     bool pageUp, bool pageDown, bool jumpHome, bool jumpEnd,
                                     bool shiftDown, bool quickAdd, bool queueUndo, bool preview,
                                     bool favToggle = false) {
        if (queueUndo && searchQueueTarget_ != kSeqEditNone) {
            UiCommand cmd{};
            cmd.type   = UiCommandType::SEQ_QUEUE_UNDO;
            cmd.intArg = searchQueueTarget_;
            pushCommand(std::move(cmd));
            return;
        }

        if (packPrev || packNext) {
            const int nPacks = view_.availablePacks ? static_cast<int>(view_.availablePacks->size()) : 1;
            if (nPacks > 1) {
                searchPackIdx_     = (searchPackIdx_ + (packNext ? 1 : -1) + nPacks) % nPacks;
                searchExpandedIdx_ = -1;
                resetSearchListLocked();
            }
            return;
        }

        if (left || right) {
            constexpr int nCat = static_cast<int>(SceneCategory::COUNT);
            int cur = static_cast<int>(searchCategory_);
            cur = (cur + (right ? 1 : -1) + nCat) % nCat;
            searchCategory_    = static_cast<SceneCategory>(cur);
            searchExpandedIdx_ = -1;
            resetSearchListLocked();
            return;
        }

        const auto filtered = filterSearchRowsLocked();
        const int total = static_cast<int>(filtered.size());

        if (total > 0) {
            if (jumpHome) {
                cursor_ = 0;
                scroll_ = 0;
            } else if (jumpEnd) {
                cursor_ = total - 1;
                clampScroll(cursor_, scroll_, total);
            } else if (pageUp) {
                cursor_ = std::max(0, cursor_ - kMaxVisibleRows);
                scroll_ = std::max(0, scroll_ - kMaxVisibleRows);
                clampScroll(cursor_, scroll_, total);
            } else if (pageDown) {
                cursor_ = std::min(total - 1, cursor_ + kMaxVisibleRows);
                scroll_ = std::min(std::max(0, total - kMaxVisibleRows), scroll_ + kMaxVisibleRows);
                clampScroll(cursor_, scroll_, total);
            } else {
                stepCursor(cursor_, scroll_, total, up, down);
            }
        } else {
            cursor_ = 0;
            scroll_ = 0;
        }
        searchCursor_ = cursor_;
        searchScroll_ = scroll_;

        if (cursor_ >= 0 && cursor_ < total) {
            const SceneEntryView* picked = filtered[static_cast<size_t>(cursor_)];
            if (favToggle) {
                UiCommand cmd{};
                cmd.type   = UiCommandType::TOGGLE_FAVORITE_SCENE;
                cmd.strArg = picked->sceneId;
                pushCommand(std::move(cmd));
                return;
            }
            const bool queueMode = (searchQueueTarget_ != kSeqEditNone);
            if ((queueMode && select) || quickAdd) {
                UiCommand cmd{};
                cmd.type     = UiCommandType::SEQ_QUEUE_ADD;
                cmd.intArg   = queueMode ? searchQueueTarget_ : kSeqEditDraft;
                cmd.strArg   = picked->sceneId;
                cmd.intValue = (shiftDown && picked->stage == SceneStage::FIRST && picked->seqLen >= 2) ? 1 : 0;
                pushCommand(std::move(cmd));
                return;
            }
            if (queueMode && preview && view_.sceneActive) {
                UiCommand cmd{};
                cmd.type   = UiCommandType::JUMP_TO_SCENE;
                cmd.strArg = picked->sceneId;
                pushCommand(std::move(cmd));
                return;
            }
            if (!queueMode && select) {
                UiCommand cmd{};
                cmd.type   = UiCommandType::JUMP_TO_SCENE;
                cmd.strArg = picked->sceneId;
                pushCommand(std::move(cmd));
                if (view_.sceneActive) {
                    setPanelLocked(UiPanel::SCENE_MENU);
                }
                // When idle, stay in SEARCH_MENU until setViewState observes sceneActive==true
                // (so missing-NPC toasts don't drop the user into an empty SCENE_MENU).
            }
        }
    }

    void handleFurnitureMenuInputLocked(bool up, bool down, bool select) {
        // Row 0: Ground, Rows 1..N: nearbyFurniture, Last row: Rescan
        const int nFurn = static_cast<int>(view_.nearbyFurniture.size());
        const int total = nFurn + 2;
        stepCursor(cursor_, scroll_, total, up, down);

        if (!select) return;
        if (cursor_ == 0) {
            pushCommand({UiCommandType::SELECT_FURNITURE, -1});
            panel_ = view_.sceneActive ? UiPanel::SCENE_MENU : UiPanel::HUD_ONLY;
        } else if (cursor_ <= nFurn) {
            const int spotIdx = view_.nearbyFurniture[static_cast<size_t>(cursor_ - 1)].spotIndex;
            pushCommand({UiCommandType::SELECT_FURNITURE, spotIdx});
            panel_ = view_.sceneActive ? UiPanel::SCENE_MENU : UiPanel::HUD_ONLY;
        } else {
            pushCommand({UiCommandType::SCAN_FURNITURE});
        }
    }

    void handleSettingsMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                       bool tabPrev, bool tabNext, bool shiftDown) {
        constexpr int kCatCount = static_cast<int>(SettingsCat::COUNT);

        // ---- Level 1: 9-Category Directory (settingsCat_ < 0) ----
        if (settingsCat_ < 0) {
            const int totalRows = kCatCount + 1;  // 9 categories + Reset All Defaults
            if (up || down) {
                const int secs[2] = {0, kCatCount};
                stepCursorSection(cursor_, scroll_, totalRows, up, down, shiftDown, secs, 2);
                settingsResetConfirmMs_ = 0;
                return;
            }
            if (cursor_ >= 0 && cursor_ < kCatCount) {
                if (select || right) {
                    settingsDirCursor_      = cursor_;
                    settingsDirScroll_      = scroll_;
                    settingsCat_            = cursor_;
                    settingsSubTab_         = 0;
                    settingsResetConfirmMs_ = 0;
                    rebindCapture_          = -1;
                    cursor_                 = 0;
                    scroll_                 = 0;
                }
                return;
            }
            // Row kCatCount: Reset All Defaults (2-step confirmation)
            if (cursor_ == kCatCount && select) {
                const ULONGLONG now = GetTickCount64();
                if (isConfirmActive(settingsResetConfirmMs_, now)) {
                    settingsResetConfirmMs_ = 0;
                    view_.settings.resetGameplayDefaults();
                    i18n::applyConfigLanguage(view_.settings.language);
                    pushSaveConfigLocked();
                } else {
                    settingsResetConfirmMs_ = now;
                }
            }
            return;
        }

        // ---- Level 2: Category Detail (with optional 2-3 sub-tabs via Q/E) ----
        const SettingsCat cat = static_cast<SettingsCat>(std::clamp(settingsCat_, 0, kCatCount - 1));
        const int nSub = settingsSubTabCount(cat);
        if ((tabPrev || tabNext) && nSub > 1) {
            rebindCapture_          = -1;
            settingsResetConfirmMs_ = 0;
            settingsSubTab_         = (settingsSubTab_ + (tabNext ? 1 : (nSub - 1))) % nSub;
            cursor_                 = 0;
            scroll_                 = 0;
            return;
        }
        if (nSub > 0) {
            settingsSubTab_ = std::clamp(settingsSubTab_, 0, nSub - 1);
        } else {
            settingsSubTab_ = 0;
        }

        OStimConfig& c = view_.settings;

        // ---- Special Sub-tab: Controls -> Keyboard (Inline Keybind Capture + Invite Prompt + 2-Step Reset) ----
        if (cat == SettingsCat::CONTROLS && settingsSubTab_ == 0) {
            if (up || down) {
                const int secs[3] = {0, kKeybindInstantInviteRow, kKeybindResetRow};
                stepCursorSection(cursor_, scroll_, kKeybindTotalRows, up, down, shiftDown, secs, 3);
                settingsResetConfirmMs_ = 0;
                return;
            }
            const int dir = right ? +1 : (left ? -1 : 0);
            if (cursor_ >= 0 && cursor_ < kKeybindCount) {
                if (select) {
                    rebindCapture_ = cursor_;
                }
            } else if (cursor_ == kKeybindInstantInviteRow && (dir != 0 || select)) {
                const int d = (dir != 0) ? dir : +1;
                const int n = native_prompt::presetCount();
                const int curVal = std::clamp(c.instantInvitePromptAction, 0, n - 1);
                c.instantInvitePromptAction = (curVal + d + n) % n;
                UiCommand cmd{};
                cmd.type          = UiCommandType::APPLY_SETTINGS;
                cmd.configPayload = c;
                pushCommand(std::move(cmd));
            } else if (cursor_ == kKeybindResetRow && select) {
                const ULONGLONG now = GetTickCount64();
                if (isConfirmActive(settingsResetConfirmMs_, now)) {
                    settingsResetConfirmMs_ = 0;
                    const OStimConfig def{};
                    for (int i = 0; i < kKeybindCount; ++i) {
                        c.*(keybindRows()[i].field) = def.*(keybindRows()[i].field);
                    }
                    c.instantInvitePromptAction = def.instantInvitePromptAction;
                    pushSaveConfigLocked();
                } else {
                    settingsResetConfirmMs_ = now;
                }
            }
            return;
        }

        // ---- Standard Category / Sub-tab Settings ----
        int itemCount = 0;
        const SettingItemDesc* items = settingsCategoryItems(cat, settingsSubTab_, itemCount);
        if (!items || itemCount <= 0) return;

        stepCursor(cursor_, scroll_, itemCount, up, down);
        const int dir = right ? +1 : (left ? -1 : 0);
        if (dir == 0 && !select) return;
        if (cursor_ < 0 || cursor_ >= itemCount) return;

        const SettingItemDesc& desc = items[cursor_];

        if (desc.kind == SettingKind::Language) {
            const int curOpt  = i18n::configCodeToOptionIndex(c.language);
            const int d       = (dir != 0) ? dir : +1;
            const int nextOpt = (curOpt + d + i18n::kLangOptionCount) % i18n::kLangOptionCount;
            std::snprintf(c.language, sizeof(c.language), "%s", i18n::optionIndexToConfigCode(nextOpt));
            i18n::applyConfigLanguage(c.language);
            pushSaveConfigLocked();
            return;
        } else if ((desc.kind == SettingKind::VsuMode ||
                    desc.kind == SettingKind::KeyHintsMode ||
                    desc.kind == SettingKind::LightMode) && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            int curVal = std::clamp(c.*(desc.iField), 0, 2);
            c.*(desc.iField) = (curVal + d + 3) % 3;
        } else if (desc.kind == SettingKind::LightPreset && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            int curVal = std::clamp(c.*(desc.iField), 0, 4);
            c.*(desc.iField) = (curVal + d + 5) % 5;
        } else if (desc.kind == SettingKind::SweatStyle && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            int curVal = std::clamp(c.*(desc.iField), 0, 1);
            c.*(desc.iField) = (curVal + d + 2) % 2;
        } else if (desc.kind == SettingKind::IntAutoCount && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int lo = static_cast<int>(std::lround(desc.minVal));
            const int hi = static_cast<int>(std::lround(desc.maxVal));
            int curVal = std::clamp(c.*(desc.iField), lo, hi);
            const int stepI = std::max(1, static_cast<int>(std::lround(desc.step)));
            c.*(desc.iField) = std::clamp(curVal + d * stepI, lo, hi);
        } else if (desc.kind == SettingKind::VoicePackFemale || desc.kind == SettingKind::VoicePackMale) {
            const bool isFem = (desc.kind == SettingKind::VoicePackFemale);
            const auto& opts = isFem ? view_.voicePacksFemale : view_.voicePacksMale;
            std::string& field = isFem ? c.voicePackFemale : c.voicePackMale;
            if (opts.size() <= 1) {
                field = opts.empty() ? "default" : opts[0];
            } else {
                int curIdx = 0;
                for (int oi = 0; oi < static_cast<int>(opts.size()); ++oi) {
                    if (_stricmp(opts[static_cast<size_t>(oi)].c_str(), field.c_str()) == 0) {
                        curIdx = oi;
                        break;
                    }
                }
                const int d = (dir != 0) ? dir : +1;
                const int n = static_cast<int>(opts.size());
                const int nextIdx = (curIdx + d + n) % n;
                field = opts[static_cast<size_t>(nextIdx)];
            }
        } else if (desc.kind == SettingKind::GamepadMenuChord && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int n = gamepad::kChordCount;
            const int curVal = std::clamp(c.*(desc.iField), 0, n - 1);
            c.*(desc.iField) = (curVal + d + n) % n;
        } else if (desc.kind == SettingKind::GamepadEndScene && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int n = gamepad::kEndBindCount;
            const int curVal = std::clamp(c.*(desc.iField), 0, n - 1);
            c.*(desc.iField) = (curVal + d + n) % n;
        } else if (desc.kind == SettingKind::GamepadSpeedBind && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int n = gamepad::kSpeedPresetCount;
            const int curVal = std::clamp(c.*(desc.iField), 0, n - 1);
            c.*(desc.iField) = (curVal + d + n) % n;
        } else if (desc.kind == SettingKind::GamepadActionBind && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int n = gamepad::kBindCount;
            const int curVal = std::clamp(c.*(desc.iField), 0, n - 1);
            c.*(desc.iField) = (curVal + d + n) % n;
        } else if (desc.kind == SettingKind::GamepadQuickAlign && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int n = gamepad::kQuickAlignCount;
            const int curVal = std::clamp(c.*(desc.iField), 0, n - 1);
            c.*(desc.iField) = (curVal + d + n) % n;
        } else if (desc.kind == SettingKind::NativePromptAction && desc.iField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const int n = native_prompt::presetCount();
            const int curVal = std::clamp(c.*(desc.iField), 0, n - 1);
            c.*(desc.iField) = (curVal + d + n) % n;
        } else if (desc.kind == SettingKind::Bool && desc.bField != nullptr) {
            c.*(desc.bField) = !(c.*(desc.bField));
        } else if (desc.kind == SettingKind::FloatSecOrNever && desc.fField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const float cur = c.*(desc.fField);
            float nextVal = cur;
            if (d > 0) {
                if (cur < 30.0f)        nextVal = 30.0f;
                else if (cur < 300.0f)  nextVal = cur + 30.0f;
                else if (cur < 1200.0f) nextVal = cur + 60.0f;
                else                    nextVal = std::min(desc.maxVal, cur + 300.0f);
            } else {
                if (cur <= 30.5f)        nextVal = 0.0f;
                else if (cur <= 300.0f)  nextVal = cur - 30.0f;
                else if (cur <= 1200.0f) nextVal = cur - 60.0f;
                else                     nextVal = cur - 300.0f;
            }
            c.*(desc.fField) = (nextVal <= 0.5f) ? 0.0f : std::clamp(std::round(nextVal), 30.0f, desc.maxVal);
        } else if (desc.fField != nullptr) {
            const int d = (dir != 0) ? dir : +1;
            const float nextVal = std::clamp(c.*(desc.fField) + desc.step * static_cast<float>(d),
                                             desc.minVal, desc.maxVal);
            const float snapped = std::round((nextVal - desc.minVal) / desc.step) * desc.step + desc.minVal;
            c.*(desc.fField) = std::clamp(snapped, desc.minVal, desc.maxVal);
        } else {
            return;
        }

        UiCommand cmd;
        cmd.type          = UiCommandType::APPLY_SETTINGS;
        cmd.configPayload = c;
        pushCommand(std::move(cmd));
    }

    // ---- APPEARANCE_MENU Helpers & 3-Tab Input Handler (Anatomy | Body Morphs | Presets) ----
    enum class AppRowKind : uint8_t {
        Actor = 0,
        Nipples,
        Areolas,
        Genitals,
        GenitalPack,
        PubicHair,
        ApplyAllGender,
        Remember,
        Preset,
        ApplyPreset,
        SaveNewPreset,
        OverwritePreset,
        DeletePreset,
    };

    static int buildAppearanceAnatomyRows(bool isFemale, bool hasApplyAll, AppRowKind outRows[10]) {
        int n = 0;
        outRows[n++] = AppRowKind::Actor;
        if (isFemale) {
            outRows[n++] = AppRowKind::Nipples;
            outRows[n++] = AppRowKind::Areolas;
            outRows[n++] = AppRowKind::Genitals;
            outRows[n++] = AppRowKind::GenitalPack;
            outRows[n++] = AppRowKind::PubicHair;
        } else {
            outRows[n++] = AppRowKind::Genitals;
            outRows[n++] = AppRowKind::PubicHair;
        }
        if (hasApplyAll) {
            outRows[n++] = AppRowKind::ApplyAllGender;
        }
        outRows[n++] = AppRowKind::Remember;
        return n;
    }

    static int buildAppearancePresetRows(bool hasPresets, bool isCustomPreset, AppRowKind outRows[8]) {
        int n = 0;
        outRows[n++] = AppRowKind::Actor;
        outRows[n++] = AppRowKind::Preset;
        if (hasPresets) {
            outRows[n++] = AppRowKind::ApplyPreset;
        }
        outRows[n++] = AppRowKind::SaveNewPreset;
        if (hasPresets && isCustomPreset) {
            outRows[n++] = AppRowKind::OverwritePreset;
            outRows[n++] = AppRowKind::DeletePreset;
        }
        return n;
    }

    struct BodyMorphRowDesc {
        int       channelIdx;  // 0..36 (kBodyMorphChannels / kBreastLiftChannelIdx)
        i18n::Str labelId;
    };

    static constexpr int kBodyMorphChannelListCount = 37;
    static constexpr int kBodyMorphGroupCount       = 7;
    struct BodyMorphGroupDef {
        i18n::Str nameId;
        int       startIdx;
        int       count;
    };
    static constexpr BodyMorphGroupDef kBodyMorphGroups[kBodyMorphGroupCount] = {
        {i18n::Str::MorphGrpBasic,      0,  7},
        {i18n::Str::MorphGrpBreasts,    7,  6},
        {i18n::Str::MorphGrpHipsButt,  13,  5},
        {i18n::Str::MorphGrpBellyWaist,18,  3},
        {i18n::Str::MorphGrpLegs,      21,  4},
        {i18n::Str::MorphGrpArms,      25,  8},
        {i18n::Str::MorphGrpBackNeck,  33,  4},
    };

    static const BodyMorphRowDesc* bodyMorphChannels() {
        using i18n::Str;
        static constexpr BodyMorphRowDesc kRows[kBodyMorphChannelListCount] = {
            // 0..6: Basic (7)
            {0,                     Str::MorphBreastSize},
            {1,                     Str::MorphBreastHeight},
            {kBreastLiftChannelIdx, Str::MorphBreastLift},
            {13,                    Str::MorphHipWidth},
            {17,                    Str::MorphButtSize},
            {11,                    Str::MorphWaist},
            {8,                     Str::MorphBellyFat},
            // 7..12: Breasts (6)
            {2,                     Str::MorphBreastSpacing},
            {3,                     Str::MorphBreastRoundness},
            {4,                     Str::MorphCleavage},
            {5,                     Str::MorphChestHeight},
            {6,                     Str::MorphChestFat},
            {7,                     Str::MorphChestMuscle},
            // 13..17: Hips & Butt (5)
            {14,                    Str::MorphHipHeight},
            {15,                    Str::MorphHipFat},
            {16,                    Str::MorphHipMuscle},
            {18,                    Str::MorphButtFat},
            {19,                    Str::MorphButtMuscle},
            // 18..20: Belly & Waist (3)
            {10,                    Str::MorphBellyRoundness},
            {9,                     Str::MorphBellyMuscle},
            {12,                    Str::MorphLoveHandlesMuscle},
            // 21..24: Legs (4)
            {20,                    Str::MorphThighFat},
            {21,                    Str::MorphThighMuscle},
            {22,                    Str::MorphCalfFat},
            {23,                    Str::MorphCalfMuscle},
            // 25..32: Arms & Shoulders (8)
            {24,                    Str::MorphShoulderFat},
            {25,                    Str::MorphShoulderMuscle},
            {26,                    Str::MorphUpperArmFat},
            {27,                    Str::MorphUpperArmMuscle},
            {28,                    Str::MorphBiceps},
            {29,                    Str::MorphTriceps},
            {30,                    Str::MorphForearmFat},
            {31,                    Str::MorphForearmMuscle},
            // 33..36: Back & Neck (4)
            {32,                    Str::MorphBackFat},
            {33,                    Str::MorphBackMuscle},
            {34,                    Str::MorphNeckFat},
            {35,                    Str::MorphNeckMuscle},
        };
        return kRows;
    }

    static int countSameGenderActors(const UiViewState& st, bool isFemale) {
        if (!st.sceneActive) return 0;
        int cnt = 0;
        for (const auto& a : st.actors) {
            if (a.isFemale == isFemale) ++cnt;
        }
        return cnt;
    }

    static const char* appearancePresetLabel(const AppearancePreset& p) {
        using i18n::Str;
        using i18n::tr;
        if (p.builtin) {
            switch (p.builtinId) {
                case 0:  return tr(Str::AppPresetDefault);
                case 1:  return tr(Str::AppPresetSmooth);
                case 2:  return tr(Str::AppPresetNatural);
                case 3:  return tr(Str::AppPresetFull);
                default: break;
            }
        }
        return p.name.c_str();
    }

    static const char* femaleAreolaLabel(int style, bool isPlayer) {
        using i18n::Str;
        using i18n::tr;
        switch (style) {
            case -1: return tr(isPlayer ? Str::AppAreolaNativeLucia : Str::AppAreolaAutoSkin);
            case 0:  return tr(Str::AppAreola0);
            case 1:  return tr(Str::AppAreola1);
            case 2:  return tr(Str::AppAreola2);
            case 3:  return tr(Str::AppAreola3);
            case 4:  return tr(Str::AppAreola4);
            case 5:  return tr(Str::AppAreola5);
            default: return tr(Str::AppAreolaAutoSkin);
        }
    }

    static const char* femalePackLabel(int pack, bool isPlayer) {
        using i18n::Str;
        using i18n::tr;
        if (isPlayer) return tr(Str::AppPackNativeLucia);
        switch (pack) {
            case -1: return tr(Str::AppPackAuto);
            case 0:  return tr(Str::AppPack1);
            case 1:  return tr(Str::AppPack2);
            case 2:  return tr(Str::AppPack3);
            default: return tr(Str::AppPackAuto);
        }
    }

    static const char* pubicStyleLabel(bool isFemale, int style) {
        using i18n::Str;
        using i18n::tr;
        if (isFemale) {
            switch (style) {
                case -1: return tr(Str::AppPubicAuto);
                case 0:  return tr(Str::AppPubicShaved);
                case 1:  return tr(Str::AppPubicLight);
                case 2:  return tr(Str::AppPubic3D1);
                case 3:  return tr(Str::AppPubic3D2);
                default: return tr(Str::AppPubicAuto);
            }
        }
        switch (style) {
            case -1: return tr(Str::AppPubicAuto);
            case 0:  return tr(Str::AppPubicShaved);
            case 1:  return tr(Str::AppPubic3D1);
            case 2:  return tr(Str::AppPubic3D2);
            default: return tr(Str::AppPubicAuto);
        }
    }

    void handleAppearanceMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                         bool tabPrev, bool tabNext, bool delKey, bool shiftDown) {
        // Q/E (or LB/RB) switches between 3 tabs: Anatomy | Body Morphs | Presets
        if (tabPrev || tabNext) {
            appTab_                 = (appTab_ + (tabNext ? 1 : 2)) % 3;
            cursor_                 = 0;
            scroll_                 = 0;
            appDelConfirmMs_        = 0;
            appMorphResetConfirmMs_ = 0;
            return;
        }
        appTab_ = std::clamp(appTab_, 0, 2);

        const bool inScene     = view_.sceneActive && !view_.actors.empty();
        const int  targetCount = inScene ? static_cast<int>(view_.actors.size()) : 2;
        appTargetIdx_          = std::clamp(appTargetIdx_, 0, std::max(0, targetCount - 1));

        // ---- Tab 1: Body Morphs (Grouped: Actor, Group selector, Group sliders, Reset All) ----
        if (appTab_ == 1) {
            const int morphTargetCount = inScene ? static_cast<int>(view_.actors.size()) : 1;
            if (inScene) {
                appTargetIdx_ = std::clamp(appTargetIdx_, 0, std::max(0, morphTargetCount - 1));
            }
            appMorphGroup_ = std::clamp(appMorphGroup_, 0, kBodyMorphGroupCount - 1);
            const BodyMorphGroupDef& grp = kBodyMorphGroups[appMorphGroup_];
            const int resetRow = 2 + grp.count;
            const int totalRows = resetRow + 1;

            if (up || down) {
                const int secs[3] = {0, 2, resetRow};
                stepCursorSection(cursor_, scroll_, totalRows, up, down, shiftDown, secs, 3);
                appMorphResetConfirmMs_ = 0;
                return;
            }
            cursor_ = std::clamp(cursor_, 0, totalRows - 1);
            const int dir = right ? +1 : (left ? -1 : 0);
            if (dir == 0 && !select) return;

            if (cursor_ == 0) {
                if (inScene && morphTargetCount > 1) {
                    const int d = (dir != 0) ? dir : +1;
                    appTargetIdx_ = (appTargetIdx_ + d + morphTargetCount) % morphTargetCount;
                    updateHighlightedActorLocked();
                }
                return;
            }
            if (cursor_ == 1) {
                const int d = (dir != 0) ? dir : +1;
                appMorphGroup_ = (appMorphGroup_ + d + kBodyMorphGroupCount) % kBodyMorphGroupCount;
                appMorphResetConfirmMs_ = 0;
                scroll_ = 0;
                return;
            }

            const int targetSlot = inScene ? appTargetIdx_ : -1;
            float* targetMorphs = inScene
                ? view_.actors[static_cast<size_t>(appTargetIdx_)].bodyMorphs
                : view_.playerBodyMorphs;

            if (cursor_ == resetRow) {
                if (select) {
                    const ULONGLONG now = GetTickCount64();
                    if (isConfirmActive(appMorphResetConfirmMs_, now)) {
                        appMorphResetConfirmMs_ = 0;
                        for (int i = 0; i < kBodyMorphChannelCount; ++i) {
                            targetMorphs[i] = 0.0f;
                        }
                        UiCommand cmd{};
                        cmd.type     = UiCommandType::SET_ACTOR_BODY_MORPH;
                        cmd.intValue = targetSlot;
                        cmd.subArg   = -1;
                        cmd.floatArg = 0.0f;
                        pushCommand(std::move(cmd));
                    } else {
                        appMorphResetConfirmMs_ = now;
                    }
                }
                return;
            }

            // Slider row: Left/Right steps +-5% (Shift +-20%); Enter resets single slider to 0%!
            const int chanOffset = cursor_ - 2;
            if (chanOffset < 0 || chanOffset >= grp.count) return;
            const BodyMorphRowDesc& desc = bodyMorphChannels()[grp.startIdx + chanOffset];
            float nextVal = targetMorphs[desc.channelIdx];
            if (select && dir == 0) {
                nextVal = 0.0f;
            } else if (dir != 0) {
                const float step = shiftDown ? 0.20f : 0.05f;
                nextVal = std::clamp(nextVal + step * static_cast<float>(dir), -2.0f, 2.0f);
                nextVal = std::round(nextVal * 20.0f) / 20.0f;
                if (std::fabs(nextVal) < 0.001f) nextVal = 0.0f;
            } else {
                return;
            }
            targetMorphs[desc.channelIdx] = nextVal;

            UiCommand cmd{};
            cmd.type     = UiCommandType::SET_ACTOR_BODY_MORPH;
            cmd.intValue = targetSlot;
            cmd.subArg   = desc.channelIdx;
            cmd.floatArg = nextVal;
            pushCommand(std::move(cmd));
            return;
        }

        // ---- Shared Target Resolution for Tab 0 (Anatomy) & Tab 2 (Presets) ----
        bool isFemale = true, isPlayer = false, hasApplyAll = false;
        FemaleAppearance femApp{};
        MaleAppearance   maleApp{};
        int targetSlot = -1;
        if (inScene) {
            const ActorHudView& a = view_.actors[static_cast<size_t>(appTargetIdx_)];
            isFemale    = a.isFemale;
            isPlayer    = a.isPlayer;
            hasApplyAll = (countSameGenderActors(view_, a.isFemale) >= 2);
            femApp      = a.femaleApp;
            maleApp     = a.maleApp;
            targetSlot  = appTargetIdx_;
        } else {
            isFemale    = (appTargetIdx_ == 0);
            isPlayer    = false;
            hasApplyAll = false;
            femApp      = view_.defaultFemale;
            maleApp     = view_.defaultMale;
            targetSlot  = isFemale ? -1 : -2;
        }

        const int nPresets = static_cast<int>(view_.appearancePresets.size());
        selectedPresetIdx_ = (nPresets > 0) ? std::clamp(selectedPresetIdx_, 0, nPresets - 1) : 0;
        const bool isCustomPreset = (nPresets > 0 && !view_.appearancePresets[static_cast<size_t>(selectedPresetIdx_)].builtin);

        AppRowKind rows[10];
        const int totalRows = (appTab_ == 0)
            ? buildAppearanceAnatomyRows(isFemale, hasApplyAll, rows)
            : buildAppearancePresetRows(nPresets > 0, isCustomPreset, rows);

        if (up || down) {
            int secs[3] = {0, 0, 0};
            int nSecs = 1;
            for (int i = 1; i < totalRows && nSecs < 3; ++i) {
                if (rows[i] == AppRowKind::ApplyAllGender || rows[i] == AppRowKind::Remember ||
                    rows[i] == AppRowKind::SaveNewPreset) {
                    secs[nSecs++] = i;
                }
            }
            stepCursorSection(cursor_, scroll_, totalRows, up, down, shiftDown, secs, nSecs);
            appDelConfirmMs_ = 0;
            return;
        }
        cursor_ = std::clamp(cursor_, 0, std::max(0, totalRows - 1));
        const int dir = right ? +1 : (left ? -1 : 0);
        if (dir == 0 && !select && !delKey) return;

        const AppRowKind row = rows[cursor_];

        auto commitActorAppearance = [&]() {
            femApp.clamp();
            maleApp.clamp();
            if (inScene) {
                view_.actors[static_cast<size_t>(appTargetIdx_)].femaleApp = femApp;
                view_.actors[static_cast<size_t>(appTargetIdx_)].maleApp   = maleApp;
                if (view_.rememberAppearance) {
                    if (isFemale) view_.defaultFemale = femApp;
                    else          view_.defaultMale   = maleApp;
                }
            } else {
                if (isFemale) view_.defaultFemale = femApp;
                else          view_.defaultMale   = maleApp;
            }
            UiCommand cmd{};
            cmd.type     = UiCommandType::SET_ACTOR_APPEARANCE;
            cmd.intValue = targetSlot;
            cmd.femApp   = femApp;
            cmd.maleApp  = maleApp;
            pushCommand(std::move(cmd));
        };

        auto buildCompletePresetPayload = [&](FemaleAppearance& outF, MaleAppearance& outM) {
            outF = isFemale ? femApp : view_.defaultFemale;
            outM = isFemale ? view_.defaultMale : maleApp;
            outF.clamp();
            outM.clamp();
        };

        auto handleDeletePresetConfirm = [&]() {
            if (!isCustomPreset) return;
            const ULONGLONG now = GetTickCount64();
            if (isConfirmActive(appDelConfirmMs_, now)) {
                appDelConfirmMs_ = 0;
                UiCommand cmd{};
                cmd.type     = UiCommandType::DELETE_APPEARANCE_PRESET;
                cmd.intValue = selectedPresetIdx_;
                pushCommand(std::move(cmd));
            } else {
                appDelConfirmMs_ = now;
            }
        };

        if (delKey) {
            if (appTab_ == 2 && (row == AppRowKind::Preset || row == AppRowKind::DeletePreset)) {
                handleDeletePresetConfirm();
            }
            return;
        }

        switch (row) {
            case AppRowKind::Actor:
                if (targetCount > 1) {
                    const int d = (dir != 0) ? dir : +1;
                    appTargetIdx_ = (appTargetIdx_ + d + targetCount) % targetCount;
                    updateHighlightedActorLocked();
                }
                break;

            case AppRowKind::Nipples:
                femApp.nipples = !femApp.nipples;
                commitActorAppearance();
                break;

            case AppRowKind::Areolas: {
                const int d = (dir != 0) ? dir : +1;
                int idx = (femApp.areolaStyle + 1 + d + 7) % 7;
                femApp.areolaStyle = idx - 1;
                commitActorAppearance();
                break;
            }

            case AppRowKind::Genitals:
                if (isFemale) femApp.genitals = !femApp.genitals;
                else          maleApp.genitals = !maleApp.genitals;
                commitActorAppearance();
                break;

            case AppRowKind::GenitalPack:
                if (isFemale && !isPlayer) {
                    const int d = (dir != 0) ? dir : +1;
                    int idx = (femApp.genitalPack + 1 + d + 4) % 4;
                    femApp.genitalPack = idx - 1;
                    commitActorAppearance();
                }
                break;

            case AppRowKind::PubicHair: {
                const int d = (dir != 0) ? dir : +1;
                if (isFemale) {
                    int idx = (femApp.pubicStyle + 1 + d + 5) % 5;
                    femApp.pubicStyle = idx - 1;
                } else {
                    int idx = (maleApp.pubicStyle + 1 + d + 4) % 4;
                    maleApp.pubicStyle = idx - 1;
                }
                commitActorAppearance();
                break;
            }

            case AppRowKind::ApplyAllGender:
                if (select && inScene) {
                    UiCommand cmd{};
                    cmd.type      = UiCommandType::APPLY_APPEARANCE_TO_GENDER;
                    cmd.boolValue = isFemale;
                    cmd.femApp    = femApp;
                    cmd.maleApp   = maleApp;
                    pushCommand(std::move(cmd));
                }
                break;

            case AppRowKind::Remember: {
                view_.rememberAppearance = !view_.rememberAppearance;
                UiCommand cmd{};
                cmd.type      = UiCommandType::SET_REMEMBER_APPEARANCE;
                cmd.boolValue = view_.rememberAppearance;
                pushCommand(std::move(cmd));
                break;
            }

            case AppRowKind::Preset:
                if (nPresets > 0) {
                    if (dir != 0) {
                        selectedPresetIdx_ = (selectedPresetIdx_ + dir + nPresets) % nPresets;
                        appDelConfirmMs_   = 0;
                    } else if (select) {
                        UiCommand cmd{};
                        cmd.type      = UiCommandType::APPLY_APPEARANCE_PRESET;
                        cmd.intValue  = selectedPresetIdx_;
                        cmd.intValue2 = targetSlot;
                        pushCommand(std::move(cmd));
                    }
                }
                break;

            case AppRowKind::ApplyPreset:
                if (select && nPresets > 0) {
                    UiCommand cmd{};
                    cmd.type      = UiCommandType::APPLY_APPEARANCE_PRESET;
                    cmd.intValue  = selectedPresetIdx_;
                    cmd.intValue2 = targetSlot;
                    pushCommand(std::move(cmd));
                }
                break;

            case AppRowKind::SaveNewPreset:
                if (select) {
                    UiCommand cmd{};
                    cmd.type = UiCommandType::SAVE_NEW_APPEARANCE_PRESET;
                    buildCompletePresetPayload(cmd.femApp, cmd.maleApp);
                    appSelectNewestPreset_ = true;
                    pushCommand(std::move(cmd));
                }
                break;

            case AppRowKind::OverwritePreset:
                if (select && isCustomPreset) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::OVERWRITE_APPEARANCE_PRESET;
                    cmd.intValue = selectedPresetIdx_;
                    buildCompletePresetPayload(cmd.femApp, cmd.maleApp);
                    pushCommand(std::move(cmd));
                }
                break;

            case AppRowKind::DeletePreset:
                if (select && isCustomPreset) {
                    handleDeletePresetConfirm();
                }
                break;
        }
    }

    // ---- ACTORS_MENU Helpers & Tabbed Input Handler (In Scene | Saved | Casts) ----
    enum class ActorsRowKind : uint8_t {
        SceneChar = 0,
        ActorVoiceVol,
        ActorErection,
        ActorPenisLength,
        ActorPenisGirth,
        Save1to1,
        RemoveFromScene,
        ReturnPlayer,
        SavePlayer1to1,
        SavedChar,
        ReplaceSelected,
        AddToScene,
        ToggleSavedGender,
        RenameSaved,
        DeleteSaved,
        SaveCastPreset,
        CastPreset,
        ApplyCastPreset,
        StartCastPreset,
        RenameCastPreset,
        DeleteCastPreset,
    };

    // logicalTab: 0 = In Scene (in-scene only), 1 = Saved, 2 = Casts
    static int buildActorsTabRows(int logicalTab, bool inScene, int actorCount,
                                  bool playerHidden, bool selIsMale,
                                  int savedCount, int castCount, ActorsRowKind outRows[10]) {
        int n = 0;
        if (logicalTab == 0 && inScene) {
            outRows[n++] = ActorsRowKind::SceneChar;
            outRows[n++] = ActorsRowKind::ActorVoiceVol;
            if (selIsMale) {
                outRows[n++] = ActorsRowKind::ActorErection;
                outRows[n++] = ActorsRowKind::ActorPenisLength;
                outRows[n++] = ActorsRowKind::ActorPenisGirth;
            }
            outRows[n++] = ActorsRowKind::Save1to1;
            if (actorCount > 1) {
                outRows[n++] = ActorsRowKind::RemoveFromScene;
            }
            if (playerHidden) {
                outRows[n++] = ActorsRowKind::ReturnPlayer;
            }
        } else if (logicalTab == 1) {
            if (!inScene) {
                outRows[n++] = ActorsRowKind::SavePlayer1to1;
            }
            if (savedCount > 0) {
                outRows[n++] = ActorsRowKind::SavedChar;
                if (inScene) {
                    outRows[n++] = ActorsRowKind::ReplaceSelected;
                    if (actorCount < 8) {
                        outRows[n++] = ActorsRowKind::AddToScene;
                    }
                }
                outRows[n++] = ActorsRowKind::ToggleSavedGender;
                outRows[n++] = ActorsRowKind::RenameSaved;
                outRows[n++] = ActorsRowKind::DeleteSaved;
            }
        } else {
            if (inScene) {
                outRows[n++] = ActorsRowKind::SaveCastPreset;
            }
            if (castCount > 0) {
                outRows[n++] = ActorsRowKind::CastPreset;
                outRows[n++] = inScene ? ActorsRowKind::ApplyCastPreset : ActorsRowKind::StartCastPreset;
                outRows[n++] = ActorsRowKind::RenameCastPreset;
                outRows[n++] = ActorsRowKind::DeleteCastPreset;
            }
        }
        return n;
    }

    void handleSeqRenameKeyLocked(DWORD vk) {
        if (vk == VK_ESCAPE) {
            renamingSeq_ = false;
            setRenamingSavedLocked(false);
            return;
        }
        if (vk == VK_RETURN) {
            std::string trimmed(renameBuf_, static_cast<size_t>(renameBufLen_));
            while (!trimmed.empty() && trimmed.front() == ' ') trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && trimmed.back() == ' ') trimmed.pop_back();
            const int listCount = view_.sequences ? static_cast<int>(view_.sequences->size()) : 0;
            if (!trimmed.empty() && seqEditIdx_ >= 0 && seqEditIdx_ < listCount) {
                UiCommand cmd{};
                cmd.type   = UiCommandType::SEQ_RENAME;
                cmd.intArg = seqEditIdx_;
                cmd.strArg = trimmed;
                pushCommand(std::move(cmd));
            }
            renamingSeq_ = false;
            setRenamingSavedLocked(false);
            return;
        }
        if (vk == VK_DELETE) {
            renameBuf_[0] = '\0';
            renameBufLen_ = 0;
            return;
        }
        if (vk == VK_BACK) {
            const bool ctrlDown = scancode::rawKeyDown(VK_CONTROL);
            if (ctrlDown) {
                renameBuf_[0] = '\0';
                renameBufLen_ = 0;
            } else if (renameBufLen_ > 0) {
                int pos = renameBufLen_ - 1;
                while (pos > 0 && (static_cast<unsigned char>(renameBuf_[pos]) & 0xC0u) == 0x80u) {
                    --pos;
                }
                renameBufLen_ = pos;
                renameBuf_[renameBufLen_] = '\0';
            }
            return;
        }
        char ch = 0;
        if (vk >= 'A' && vk <= 'Z') {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            const bool capsOn    = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
            const bool upper     = (shiftDown != capsOn);
            ch = upper ? static_cast<char>(vk) : static_cast<char>(vk - 'A' + 'a');
        } else if (vk >= '0' && vk <= '9') {
            ch = static_cast<char>(vk);
        } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
            ch = static_cast<char>('0' + (vk - VK_NUMPAD0));
        } else if (vk == VK_SPACE) {
            ch = ' ';
        } else if (vk == VK_OEM_MINUS) {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            ch = shiftDown ? '_' : '-';
        } else if (vk == VK_SUBTRACT) {
            ch = '-';
        }
        if (ch != 0 && renameBufLen_ < kRenameBufMaxLen) {
            renameBuf_[renameBufLen_++] = ch;
            renameBuf_[renameBufLen_]   = '\0';
        }
    }

    void handleActorsRenameKeyLocked(DWORD vk) {
        if (vk == VK_ESCAPE) {
            setRenamingSavedLocked(false);
            renamingCastPreset_ = false;
            return;
        }
        if (vk == VK_RETURN) {
            // Trim whitespace before submitting
            std::string trimmed(renameBuf_, static_cast<size_t>(renameBufLen_));
            while (!trimmed.empty() && trimmed.front() == ' ') trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && trimmed.back() == ' ') trimmed.pop_back();
            if (renamingCastPreset_) {
                const int nCast = static_cast<int>(view_.castPresets.size());
                if (!trimmed.empty() && nCast > 0 && selectedCastPresetIdx_ >= 0 && selectedCastPresetIdx_ < nCast) {
                    view_.castPresets[static_cast<size_t>(selectedCastPresetIdx_)].name = trimmed;
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::RENAME_CAST_PRESET;
                    cmd.intValue = selectedCastPresetIdx_;
                    cmd.strArg   = trimmed;
                    pushCommand(std::move(cmd));
                }
            } else {
                const int nSaved = static_cast<int>(view_.savedChars.size());
                if (!trimmed.empty() && nSaved > 0 && selectedSavedIdx_ >= 0 && selectedSavedIdx_ < nSaved) {
                    view_.savedChars[static_cast<size_t>(selectedSavedIdx_)].name = trimmed;
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::RENAME_SAVED_CHARACTER;
                    cmd.intValue = selectedSavedIdx_;
                    cmd.strArg   = trimmed;
                    pushCommand(std::move(cmd));
                }
            }
            setRenamingSavedLocked(false);
            renamingCastPreset_ = false;
            return;
        }
        if (vk == VK_DELETE) {
            renameBuf_[0] = '\0';
            renameBufLen_ = 0;
            return;
        }
        if (vk == VK_BACK) {
            const bool ctrlDown = scancode::rawKeyDown(VK_CONTROL);
            if (ctrlDown) {
                renameBuf_[0] = '\0';
                renameBufLen_ = 0;
            } else if (renameBufLen_ > 0) {
                // Pop one full UTF-8 codepoint cleanly
                int pos = renameBufLen_ - 1;
                while (pos > 0 && (static_cast<unsigned char>(renameBuf_[pos]) & 0xC0u) == 0x80u) {
                    --pos;
                }
                renameBufLen_ = pos;
                renameBuf_[renameBufLen_] = '\0';
            }
            return;
        }

        // Map printable ASCII: A-Z (with Shift/CapsLock), 0-9, Space, '-', '_'
        char ch = 0;
        if (vk >= 'A' && vk <= 'Z') {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            const bool capsOn    = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
            const bool upper     = (shiftDown != capsOn);
            ch = upper ? static_cast<char>(vk) : static_cast<char>(vk - 'A' + 'a');
        } else if (vk >= '0' && vk <= '9') {
            ch = static_cast<char>(vk);
        } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
            ch = static_cast<char>('0' + (vk - VK_NUMPAD0));
        } else if (vk == VK_SPACE) {
            ch = ' ';
        } else if (vk == VK_OEM_MINUS) {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            ch = shiftDown ? '_' : '-';
        } else if (vk == VK_SUBTRACT) {
            ch = '-';
        }

        if (ch != 0 && renameBufLen_ < kRenameBufMaxLen) {
            renameBuf_[renameBufLen_++] = ch;
            renameBuf_[renameBufLen_]   = '\0';
        }
    }

    void handleContactRenameKeyLocked(DWORD vk) {
        if (vk == VK_ESCAPE || vk == VK_GAMEPAD_B) {
            setRenamingContactLocked(false);
            panel_ = (view_.sceneActive && view_.hudVisible) ? UiPanel::HUD_ONLY : UiPanel::NONE;
            updateHighlightedActorLocked();
            return;
        }
        if (vk == VK_RETURN) {
            std::string trimmed(renameBuf_, static_cast<size_t>(renameBufLen_));
            while (!trimmed.empty() && trimmed.front() == ' ') trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && trimmed.back() == ' ') trimmed.pop_back();
            if (!trimmed.empty() && renameContactId_ != 0) {
                UiCommand cmd{};
                cmd.type     = UiCommandType::RENAME_CONTACT;
                cmd.intValue = static_cast<int>(renameContactId_);
                cmd.strArg   = trimmed;
                pushCommand(std::move(cmd));
            }
            setRenamingContactLocked(false);
            panel_ = (view_.sceneActive && view_.hudVisible) ? UiPanel::HUD_ONLY : UiPanel::NONE;
            updateHighlightedActorLocked();
            return;
        }
        if (vk == VK_DELETE) {
            renameBuf_[0] = '\0';
            renameBufLen_ = 0;
            return;
        }
        if (vk == VK_BACK) {
            const bool ctrlDown = scancode::rawKeyDown(VK_CONTROL);
            if (ctrlDown) {
                renameBuf_[0] = '\0';
                renameBufLen_ = 0;
            } else if (renameBufLen_ > 0) {
                int pos = renameBufLen_ - 1;
                while (pos > 0 && (static_cast<unsigned char>(renameBuf_[pos]) & 0xC0u) == 0x80u) {
                    --pos;
                }
                renameBufLen_ = pos;
                renameBuf_[renameBufLen_] = '\0';
            }
            return;
        }

        char ch = 0;
        if (vk >= 'A' && vk <= 'Z') {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            const bool capsOn    = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
            const bool upper     = (shiftDown != capsOn);
            ch = upper ? static_cast<char>(vk) : static_cast<char>(vk - 'A' + 'a');
        } else if (vk >= '0' && vk <= '9') {
            ch = static_cast<char>(vk);
        } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
            ch = static_cast<char>('0' + (vk - VK_NUMPAD0));
        } else if (vk == VK_SPACE) {
            ch = ' ';
        } else if (vk == VK_OEM_MINUS) {
            const bool shiftDown = scancode::rawKeyDown(VK_SHIFT);
            ch = shiftDown ? '_' : '-';
        } else if (vk == VK_SUBTRACT) {
            ch = '-';
        } else if (vk == VK_OEM_PERIOD) {
            ch = '.';
        } else if (vk == VK_OEM_7) {
            ch = '\'';
        }

        if (ch != 0 && renameBufLen_ < kRenameBufMaxLen) {
            renameBuf_[renameBufLen_++] = ch;
            renameBuf_[renameBufLen_]   = '\0';
        }
    }

    void handleActorsMenuInputLocked(bool up, bool down, bool left, bool right, bool select,
                                     bool tabPrev, bool tabNext, bool delKey, bool shiftDown) {
        const bool inScene    = view_.sceneActive && !view_.actors.empty();
        const int  actorCount = static_cast<int>(view_.actors.size());
        const int  savedCount = static_cast<int>(view_.savedChars.size());
        const int  castCount  = static_cast<int>(view_.castPresets.size());
        const int  tabCount   = inScene ? 3 : 2;

        if (tabPrev || tabNext) {
            actorsTab_          = (actorsTab_ + (tabNext ? 1 : (tabCount - 1))) % tabCount;
            cursor_             = 0;
            scroll_             = 0;
            actorsDelConfirmMs_ = 0;
            updateHighlightedActorLocked();
            return;
        }
        actorsTab_ = std::clamp(actorsTab_, 0, tabCount - 1);
        const int logicalTab = inScene ? actorsTab_ : (actorsTab_ + 1);  // 0=InScene, 1=Saved, 2=Casts

        actorsMenuTargetIdx_   = (actorCount > 0) ? std::clamp(actorsMenuTargetIdx_, 0, actorCount - 1) : 0;
        selectedSavedIdx_      = (savedCount > 0) ? std::clamp(selectedSavedIdx_, 0, savedCount - 1) : 0;
        selectedCastPresetIdx_ = (castCount > 0)  ? std::clamp(selectedCastPresetIdx_, 0, castCount - 1) : 0;

        const bool selIsMale = inScene && actorsMenuTargetIdx_ >= 0 && actorsMenuTargetIdx_ < actorCount &&
                               !view_.actors[static_cast<size_t>(actorsMenuTargetIdx_)].isFemale;
        ActorsRowKind rows[10];
        const int totalRows = buildActorsTabRows(logicalTab, inScene, actorCount,
                                                 view_.playerHiddenForScene, selIsMale,
                                                 savedCount, castCount, rows);
        if (totalRows <= 0) return;

        if (up || down) {
            int secs[3] = {0, 0, 0};
            int nSecs = 1;
            for (int i = 1; i < totalRows && nSecs < 3; ++i) {
                if (rows[i] == ActorsRowKind::Save1to1 || rows[i] == ActorsRowKind::SavedChar ||
                    rows[i] == ActorsRowKind::CastPreset || rows[i] == ActorsRowKind::RenameSaved ||
                    rows[i] == ActorsRowKind::RenameCastPreset) {
                    secs[nSecs++] = i;
                }
            }
            stepCursorSection(cursor_, scroll_, totalRows, up, down, shiftDown, secs, nSecs);
            actorsDelConfirmMs_ = 0;
            return;
        }
        cursor_ = std::clamp(cursor_, 0, totalRows - 1);

        const int dir = right ? +1 : (left ? -1 : 0);
        if (dir == 0 && !select && !delKey) return;

        const ActorsRowKind row = rows[cursor_];

        auto handleDeleteSavedConfirm = [&]() {
            if (savedCount <= 0) return;
            const ULONGLONG now = GetTickCount64();
            if (isConfirmActive(actorsDelConfirmMs_, now)) {
                actorsDelConfirmMs_ = 0;
                UiCommand cmd{};
                cmd.type     = UiCommandType::DELETE_SAVED_CHARACTER;
                cmd.intValue = selectedSavedIdx_;
                pushCommand(std::move(cmd));
            } else {
                actorsDelConfirmMs_ = now;
            }
        };

        auto handleDeleteCastConfirm = [&]() {
            if (castCount <= 0) return;
            const ULONGLONG now = GetTickCount64();
            if (isConfirmActive(actorsDelConfirmMs_, now)) {
                actorsDelConfirmMs_ = 0;
                UiCommand cmd{};
                cmd.type     = UiCommandType::DELETE_CAST_PRESET;
                cmd.intValue = selectedCastPresetIdx_;
                pushCommand(std::move(cmd));
            } else {
                actorsDelConfirmMs_ = now;
            }
        };

        if (delKey) {
            if (row == ActorsRowKind::SavedChar || row == ActorsRowKind::DeleteSaved) {
                handleDeleteSavedConfirm();
            } else if (row == ActorsRowKind::CastPreset || row == ActorsRowKind::DeleteCastPreset) {
                handleDeleteCastConfirm();
            }
            return;
        }

        switch (row) {
            case ActorsRowKind::SceneChar:
                if (inScene && actorCount > 1) {
                    const int d = (dir != 0) ? dir : +1;
                    actorsMenuTargetIdx_ = (actorsMenuTargetIdx_ + d + actorCount) % actorCount;
                    updateHighlightedActorLocked();
                }
                break;

            case ActorsRowKind::ActorVoiceVol:
                if (inScene && actorsMenuTargetIdx_ >= 0 && actorsMenuTargetIdx_ < actorCount) {
                    auto& act = view_.actors[static_cast<size_t>(actorsMenuTargetIdx_)];
                    const float globalVol = act.isFemale ? view_.settings.femaleVoiceVolume : view_.settings.maleVoiceVolume;
                    float nextVol = act.voiceVolumeOverride;
                    if (select) {
                        nextVol = -1.0f;
                    } else if (dir != 0) {
                        if (nextVol < 0.0f) {
                            nextVol = std::clamp(std::round((globalVol + 0.05f * static_cast<float>(dir)) * 20.0f) / 20.0f, 0.0f, 1.0f);
                        } else if (dir < 0 && nextVol <= 0.001f) {
                            nextVol = -1.0f;
                        } else {
                            nextVol = std::clamp(std::round((nextVol + 0.05f * static_cast<float>(dir)) * 20.0f) / 20.0f, 0.0f, 1.0f);
                        }
                    }
                    act.voiceVolumeOverride = nextVol;
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::SET_ACTOR_VOICE_VOLUME;
                    cmd.intValue = actorsMenuTargetIdx_;
                    cmd.floatArg = nextVol;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::ActorErection:
                if (inScene && actorsMenuTargetIdx_ >= 0 && actorsMenuTargetIdx_ < actorCount) {
                    auto& act = view_.actors[static_cast<size_t>(actorsMenuTargetIdx_)];
                    const int d = (dir != 0) ? dir : +1;
                    const int nextMode = ((static_cast<int>(act.erectionOverride) + d) % 3 + 3) % 3;
                    act.erectionOverride = static_cast<int8_t>(nextMode);
                    UiCommand cmd{};
                    cmd.type      = UiCommandType::SET_ACTOR_ERECTION;
                    cmd.intValue  = actorsMenuTargetIdx_;
                    cmd.intValue2 = nextMode;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::ActorPenisLength:
            case ActorsRowKind::ActorPenisGirth:
                if (inScene && actorsMenuTargetIdx_ >= 0 && actorsMenuTargetIdx_ < actorCount) {
                    auto& act = view_.actors[static_cast<size_t>(actorsMenuTargetIdx_)];
                    const bool isGirth = (row == ActorsRowKind::ActorPenisGirth);
                    const float globalVal = isGirth ? view_.settings.penisGirthScale : view_.settings.penisLengthScale;
                    float curVal = isGirth ? act.penisGirthOverride : act.penisLengthOverride;
                    float nextVal = curVal;
                    if (select || delKey) {
                        nextVal = -1.0f;
                    } else if (dir != 0) {
                        const float base = (curVal < 0.0f) ? std::clamp(globalVal, 0.50f, 2.00f) : curVal;
                        nextVal = std::clamp(std::round((base + 0.05f * static_cast<float>(dir)) * 20.0f) / 20.0f, 0.50f, 2.00f);
                    }
                    if (isGirth) act.penisGirthOverride = nextVal;
                    else         act.penisLengthOverride = nextVal;
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::SET_ACTOR_PENIS_SCALE;
                    cmd.intValue = actorsMenuTargetIdx_;
                    cmd.subArg   = isGirth ? 1 : 0;
                    cmd.floatArg = nextVal;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::Save1to1:
                if (select && inScene) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::SAVE_ACTOR_CHARACTER;
                    cmd.intValue = actorsMenuTargetIdx_;
                    actorsSelectNewestSaved_ = true;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::SavePlayer1to1:
                if (select && !inScene) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::SAVE_ACTOR_CHARACTER;
                    cmd.intValue = -1;
                    actorsSelectNewestSaved_ = true;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::RemoveFromScene:
                if (select && inScene && actorCount > 1) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::REMOVE_SCENE_ACTOR;
                    cmd.intValue = actorsMenuTargetIdx_;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::ReturnPlayer:
                if (select && inScene && view_.playerHiddenForScene) {
                    pushCommand({UiCommandType::RESTORE_PLAYER_TO_SCENE});
                }
                break;

            case ActorsRowKind::SavedChar:
                if (savedCount > 1 && (dir != 0 || select)) {
                    const int d = (dir != 0) ? dir : +1;
                    selectedSavedIdx_   = (selectedSavedIdx_ + d + savedCount) % savedCount;
                    actorsDelConfirmMs_ = 0;
                }
                break;

            case ActorsRowKind::ReplaceSelected:
                if (inScene && savedCount > 0) {
                    if (dir != 0 && actorCount > 1) {
                        // Left/Right on "Replace: <Target>" cycles which scene actor to replace!
                        actorsMenuTargetIdx_ = (actorsMenuTargetIdx_ + dir + actorCount) % actorCount;
                        updateHighlightedActorLocked();
                    } else if (select) {
                        UiCommand cmd{};
                        cmd.type      = UiCommandType::REPLACE_SCENE_ACTOR;
                        cmd.intValue  = actorsMenuTargetIdx_;
                        cmd.intValue2 = selectedSavedIdx_;
                        pushCommand(std::move(cmd));
                    }
                }
                break;

            case ActorsRowKind::AddToScene:
                if (select && inScene && savedCount > 0 && actorCount < 8) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::ADD_SAVED_ACTOR_TO_SCENE;
                    cmd.intValue = selectedSavedIdx_;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::ToggleSavedGender:
                if (savedCount > 0 && (dir != 0 || select)) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::TOGGLE_SAVED_CHAR_GENDER;
                    cmd.intValue = selectedSavedIdx_;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::RenameSaved:
                if (select && savedCount > 0) {
                    const std::string& curName = view_.savedChars[static_cast<size_t>(selectedSavedIdx_)].name;
                    const size_t copyLen = std::min<size_t>(curName.size(), static_cast<size_t>(kRenameBufMaxLen));
                    std::memcpy(renameBuf_, curName.data(), copyLen);
                    renameBuf_[copyLen] = '\0';
                    renameBufLen_ = static_cast<int>(copyLen);
                    renamingCastPreset_ = false;
                    setRenamingSavedLocked(true);
                }
                break;

            case ActorsRowKind::DeleteSaved:
                if (select) handleDeleteSavedConfirm();
                break;

            case ActorsRowKind::SaveCastPreset:
                if (select && inScene) {
                    actorsSelectNewestCastPreset_ = true;
                    pushCommand({UiCommandType::SAVE_CAST_PRESET});
                }
                break;

            case ActorsRowKind::CastPreset:
                if (castCount > 0) {
                    if (dir != 0) {
                        selectedCastPresetIdx_ = (selectedCastPresetIdx_ + dir + castCount) % castCount;
                        actorsDelConfirmMs_    = 0;
                    } else if (select) {
                        UiCommand cmd{};
                        cmd.type     = inScene ? UiCommandType::APPLY_CAST_PRESET : UiCommandType::START_CAST_PRESET;
                        cmd.intValue = selectedCastPresetIdx_;
                        pushCommand(std::move(cmd));
                    }
                }
                break;

            case ActorsRowKind::ApplyCastPreset:
                if (select && inScene && castCount > 0) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::APPLY_CAST_PRESET;
                    cmd.intValue = selectedCastPresetIdx_;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::StartCastPreset:
                if (select && !inScene && castCount > 0) {
                    UiCommand cmd{};
                    cmd.type     = UiCommandType::START_CAST_PRESET;
                    cmd.intValue = selectedCastPresetIdx_;
                    pushCommand(std::move(cmd));
                }
                break;

            case ActorsRowKind::RenameCastPreset:
                if (select && castCount > 0) {
                    const std::string& curName = view_.castPresets[static_cast<size_t>(selectedCastPresetIdx_)].name;
                    const size_t copyLen = std::min<size_t>(curName.size(), static_cast<size_t>(kRenameBufMaxLen));
                    std::memcpy(renameBuf_, curName.data(), copyLen);
                    renameBuf_[copyLen] = '\0';
                    renameBufLen_ = static_cast<int>(copyLen);
                    renamingCastPreset_ = true;
                    setRenamingSavedLocked(true);
                }
                break;

            case ActorsRowKind::DeleteCastPreset:
                if (select) handleDeleteCastConfirm();
                break;
        }
    }

    // ========================================================================
    //  2D Rendering Routines (uiScriptMain fiber ONLY)
    // ========================================================================

    // 1. HUD_ONLY: Top-Right OStim Excitement Bars + Scene Info Card (scales cleanly for 1P-8P)
    void drawExcitementHud(const UiViewState& st, ULONGLONG nowMs, bool compactHud = false) {
        const int nActors = std::min<int>(static_cast<int>(st.actors.size()), 8);
        const bool compact = (nActors >= 4);
        const bool showClipStrip = st.seqRecording || (st.seqPlayingIdx >= 0);
        const float w = panelWidth(compactHud ? 0.195f : 0.290f);
        const float x = 1.0f - w - panelWidth(0.014f);
        const float y = 0.028f;
        const float padX       = panelWidth(0.008f);
        const size_t titleMaxChars = maxCharsForWidth(w - padX * 2.0f, 0.0142f, 12);
        const auto titleLines  = wrapUtf8Lines(st.sceneTitle.empty() ? st.sceneId : st.sceneTitle, titleMaxChars);
        const size_t titleLineCount = std::max<size_t>(1u, titleLines.size());
        const float titleStep  = 0.0185f;
        const float metaYOff   = 0.0085f + static_cast<float>(titleLineCount) * titleStep;
        const float headerH    = metaYOff + 0.025f;
        const float rowH       = compact ? 0.028f : 0.034f;
        const float clipStripH = showClipStrip ? 0.033f : 0.0f;
        const float padB       = 0.008f;
        const float h          = headerH + static_cast<float>(std::max(1, nActors)) * rowH + clipStripH + padB;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawRect(x, y, w, 0.0032f, col::kAccentPink);

        // Scene title (multi-line wrap, zero ellipsis)
        drawWrappedLines(titleLines, x + padX, y + 0.007f, 0.0142f, titleStep, col::kTextPrimary, 0);

        char metaBuf[128];
        if (st.speedCount > 1) {
            std::snprintf(metaBuf, sizeof(metaBuf), "%dP • S%d/%d (%.2fx)",
                          std::max(1, st.actorCount), st.speedIndex + 1, st.speedCount, st.speedMultiplier);
        } else {
            std::snprintf(metaBuf, sizeof(metaBuf), "%dP", std::max(1, st.actorCount));
        }
        drawText(metaBuf, x + padX, y + metaYOff, 0.0118f, col::kTextSecondary, 0);

        // Guard right-aligned badges so they never collide with left meta text
        const float metaRightX = x + padX +
                                 static_cast<float>(utf8DisplayCols(metaBuf)) * iconWidthForHeight(0.0118f) * 0.62f +
                                 panelWidth(0.006f);
        float badgeX = x + w - panelWidth(0.007f);
        const float badgeGap = panelWidth(0.004f);
        auto tryBadge = [&](float bw, uint32_t bg, const char* txt, float txtSz, uint32_t tc) {
            if (badgeX - bw < metaRightX) return;
            badgeX -= bw;
            drawRect(badgeX, y + metaYOff - 0.001f, bw, 0.017f, bg);
            drawText(txt, badgeX + bw * 0.5f, y + metaYOff, txtSz, tc, 1);
            badgeX -= badgeGap;
        };

        if (st.autoModeActive) {
            tryBadge(panelWidth(0.034f), 0x22C55E38u, i18n::tr(i18n::Str::BadgeAuto), 0.0108f, col::kAccentGreen);
        }
        if (st.freeCamActive) {
            tryBadge(panelWidth(0.042f), 0x3B82F638u, i18n::tr(i18n::Str::BadgeCam), 0.0108f, col::kAccentBlue);
        } else if (st.cinematicCamMode != 0) {
            const bool isPov = (st.cinematicCamMode == 2);
            char cb[24];
            if (isPov) {
                std::snprintf(cb, sizeof(cb), "%s %d", i18n::tr(i18n::Str::BadgePov), st.cinematicPovIdx + 1);
            } else if (!st.cinematicShotTag.empty()) {
                std::snprintf(cb, sizeof(cb), "%s", st.cinematicShotTag.c_str());
            } else {
                std::snprintf(cb, sizeof(cb), "%s", i18n::tr(i18n::Str::BadgeCine));
            }
            tryBadge(panelWidth(0.042f), isPov ? 0xA855F740u : 0xEC489940u, cb, 0.0105f,
                     isPov ? col::kAccentPurple : col::kAccentPink);
        }
        if (st.photoFrozen) {
            tryBadge(panelWidth(0.044f), 0x14B8A644u, "FREEZE", 0.0102f, col::kAccentTeal);
        }
        if (st.dofEnabled && (st.freeCamActive || (st.cinematicCamMode != 0 && st.dofDirectorEnabled))) {
            tryBadge(panelWidth(0.028f), 0xA855F738u, "DoF", 0.0102f, col::kAccentPurple);
        }
        // Only show L:N badge when user explicitly forced Always-On lighting or placed a custom studio light
        const bool hasExplicitLight = (st.autoLightMode == 2) ||
                                      st.customLights[0].enabled || st.customLights[1].enabled || st.customLights[2].enabled;
        if (hasExplicitLight && st.activeLightCount > 0) {
            char lbuf[16];
            std::snprintf(lbuf, sizeof(lbuf), "L:%d", st.activeLightCount);
            tryBadge(panelWidth(0.034f), 0xF59E0B38u, lbuf, 0.0102f, col::kAccentAmber);
        }
        if (st.edgingActive) {
            tryBadge(panelWidth(0.038f), 0xF59E0B38u, i18n::tr(i18n::Str::BadgeEdge), 0.0105f, col::kAccentAmber);
        }
        if (!st.furnitureLabel.empty()) {
            const float furnW = static_cast<float>(utf8DisplayCols(st.furnitureLabel.c_str())) *
                                iconWidthForHeight(0.0108f) * 0.56f;
            if (badgeX - furnW >= metaRightX) {
                drawText(st.furnitureLabel.c_str(), badgeX, y + metaYOff, 0.0108f, col::kAccentAmber, 2);
            }
        }

        drawRect(x + padX, y + headerH - 0.004f, w - padX * 2.0f, 0.0018f, col::kSeparator);
        // Subtle live animation clip loop progress hairline along the header divider
        if (st.clipDurationRealSec > 0.05f) {
            const float cp    = std::clamp(st.clipProgress, 0.0f, 1.0f);
            const float cpCol = cp;
            const uint32_t hairCol = (st.seqRecording && cpCol >= 0.94f)
                                         ? col::kAccentGreen
                                         : ((st.seqRecording && cpCol >= 0.80f) ? col::kAccentAmber : col::kAccentTeal);
            drawRect(x + padX, y + headerH - 0.0042f, (w - padX * 2.0f) * cp, 0.0022f, hairCol);
        }

        // Actor Excitement Bars (OstimBar)
        const float pulse   = 0.5f + 0.5f * std::sin(static_cast<float>(nowMs % 100000ULL) * 0.009f);
        const float txtSize = compact ? 0.0110f : 0.0118f;
        const float barYOff = compact ? 0.0150f : 0.0180f;
        const float bh      = compact ? 0.0085f : 0.0098f;
        for (int i = 0; i < nActors; ++i) {
            const ActorHudView& a = st.actors[static_cast<size_t>(i)];
            const float ry = y + headerH + static_cast<float>(i) * rowH;
            const float pct = std::clamp(a.excitement, 0.0f, 100.0f);
            const uint32_t barCol = st.settings.matchBarColorToGender
                                        ? (a.isFemale ? col::kAccentPink : col::kAccentBlue)
                                        : actorAccentColor(a.slotIndex);

            const std::string actorName =
                a.label.empty()
                    ? (std::string(i18n::tr(i18n::Str::ActorLabel)) + " " + std::to_string(a.slotIndex))
                    : a.label;
            drawText(actorName.c_str(), x + padX, ry + 0.0015f, txtSize, col::kTextPrimary, 0);

            char pctBuf[48];
            if (a.isClimaxing) {
                std::snprintf(pctBuf, sizeof(pctBuf), "%s %.0f%%", i18n::tr(i18n::Str::ClimaxPeak), pct);
            } else if (a.isAfterglow) {
                std::snprintf(pctBuf, sizeof(pctBuf), "%s %.0f%%", i18n::tr(i18n::Str::BadgeAfterglow), pct);
            } else {
                std::snprintf(pctBuf, sizeof(pctBuf), "%.0f%%", pct);
            }
            const uint32_t pctCol = (a.isClimaxing || pct >= 90.0f)
                                        ? col::kAccentPink
                                        : (a.isAfterglow ? col::kAccentPurple : col::kTextSecondary);
            drawText(pctBuf, x + w - padX, ry + 0.0015f, txtSize, pctCol, 2);

            const float bx = x + padX;
            const float by = ry + barYOff;
            const float bw = w - padX * 2.0f;
            drawRect(bx, by, bw, bh, col::kBarTrackBg);
            if (pct > 0.2f) {
                const float fillW = bw * (pct / 100.0f);
                drawRect(bx, by, fillW, bh, barCol);

                // Climax glow pulse when >= 85% or climaxing
                if (a.isClimaxing || pct >= 85.0f) {
                    const uint32_t glowAlpha = static_cast<uint32_t>(40.0f + pulse * 145.0f);
                    const uint32_t glowCol   = 0xFFFFFF00u | (glowAlpha & 0xFFu);
                    drawRect(bx, by, fillW, bh, glowCol);
                    drawRect(bx - 0.0015f, by - 0.0020f, fillW + 0.0030f, bh + 0.0040f,
                             (barCol & 0xFFFFFF00u) | ((glowAlpha / 2u) & 0xFFu));
                }
            }
        }

        // Dedicated Recording / Sequence Playback + Live Clip Loop Progress Bar strip
        if (showClipStrip) {
            const float sy = y + headerH + static_cast<float>(std::max(1, nActors)) * rowH + 0.001f;
            const float bw = w - padX * 2.0f;
            drawRect(x + padX, sy, bw, 0.0014f, col::kSeparator);

            if (st.seqRecording) {
                char leftBuf[96], rightBuf[64];
                const bool blinkOn = ((nowMs / 450ULL) % 2ULL) == 0ULL;
                if (st.seqRecArmed) {
                    std::snprintf(leftBuf, sizeof(leftBuf), "%s %s",
                                  blinkOn ? "●" : "○", i18n::tr(i18n::Str::HudRecArmed));
                } else {
                    std::snprintf(leftBuf, sizeof(leftBuf), "%s REC %s (%d)",
                                  blinkOn ? "●" : "○",
                                  formatMinSec(st.seqRecSec).c_str(), st.seqRecSteps);
                }
                const float clipDur = std::max(0.1f, st.clipDurationRealSec);
                const float clipEl  = std::clamp(st.clipElapsedRealSec, 0.0f, clipDur);
                std::snprintf(rightBuf, sizeof(rightBuf), "%.1f/%.1fs · L%d",
                              clipEl, clipDur, st.clipLoopCount + 1);

                const uint32_t recCol = st.seqRecArmed ? col::kAccentAmber : col::kAccentRed;
                drawText(leftBuf, x + padX, sy + 0.0035f, 0.0108f, recCol, 0);
                const float cp = std::clamp(st.clipProgress, 0.0f, 1.0f);
                const uint32_t barCol = (cp >= 0.94f) ? col::kAccentGreen
                                                      : (cp >= 0.80f ? col::kAccentAmber : col::kAccentTeal);
                drawText(rightBuf, x + w - padX, sy + 0.0035f, 0.0104f, barCol, 2);

                const float by = sy + 0.0195f;
                drawRect(x + padX, by, bw, 0.0075f, col::kBarTrackBg);
                drawRect(x + padX, by, bw * cp, 0.0075f, barCol);
                drawRect(x + padX + bw * 0.80f, by - 0.001f, 0.0014f, 0.0095f, 0xFFFFFF55u);
            } else if (st.seqPlayingIdx >= 0) {
                char leftBuf[64], rightBuf[64];
                std::snprintf(leftBuf, sizeof(leftBuf), "%s %s %d/%d",
                              st.seqPaused ? "II" : "▶",
                              i18n::tr(i18n::Str::HudSeqPrefix),
                              st.seqStep, std::max(1, st.seqStepCount));
                float frac = 0.0f;
                if (st.seqStepUntilClimax) {
                    std::snprintf(rightBuf, sizeof(rightBuf), "%s", i18n::tr(i18n::Str::HudClimaxTag));
                    frac = std::clamp(st.clipProgress, 0.0f, 1.0f);
                } else {
                    const float sd = std::max(0.1f, st.seqStepDurationSec);
                    const float se = std::clamp(st.seqStepElapsedSec, 0.0f, sd);
                    std::snprintf(rightBuf, sizeof(rightBuf), "%.1f/%.1fs", se, sd);
                    frac = std::clamp(se / sd, 0.0f, 1.0f);
                }
                const uint32_t seqCol = st.seqPaused ? col::kAccentAmber : col::kAccentGreen;
                drawText(leftBuf, x + padX, sy + 0.0035f, 0.0108f, seqCol, 0);
                drawText(rightBuf, x + w - padX, sy + 0.0035f, 0.0104f, col::kTextSecondary, 2);

                const float by = sy + 0.0195f;
                drawRect(x + padX, by, bw, 0.0075f, col::kBarTrackBg);
                drawRect(x + padX, by, bw * frac, 0.0075f, st.seqStepUntilClimax ? col::kAccentPink : seqCol);
            }
        }
    }

    // Context-aware Hotkey Strip (Bottom Center, HUD_ONLY only):
    //   showKeyHints == 1 (Compact, default): ONE sleek context-adaptive bar (zero duplicate keys)
    //   showKeyHints == 2 (Full):             2-bar layout (mode context bar + general scene bar, zero duplicates)
    void drawHotkeyStrip(const UiViewState& st) {
        using i18n::Str;
        using i18n::tr;
        const int mode = std::clamp(st.settings.showKeyHints, 0, 2);
        if (mode <= 0) return;

        const KeyHintLabels& k = st.keyHints;

        // ---- Mode 1: Compact Single-Bar Strip (default) ----
        if (mode == 1) {
            char strip[320] = {};
            uint32_t accent = col::kAccentPink;
            if (st.photoFrozen) {
                accent = col::kAccentTeal;
                std::snprintf(strip, sizeof(strip), tr(Str::HudCompactPhotoFmt),
                              k.hideAllUi.c_str(), k.photoMode.c_str());
            } else if (st.freeCamActive) {
                accent = col::kAccentTeal;
                if (st.gamepadConnected) {
                    std::snprintf(strip, sizeof(strip), "%s", tr(Str::HudCompactFreeCamPad));
                } else {
                    std::snprintf(strip, sizeof(strip), tr(Str::HudCompactFreeCamFmt),
                                  k.photoMode.c_str(), k.freeCam.c_str());
                }
            } else if (st.cinematicCamMode == 1) {
                accent = col::kAccentPurple;
                std::snprintf(strip, sizeof(strip), tr(Str::HudCompactCineFmt),
                              k.cinematicCam.c_str(), k.photoMode.c_str(), k.menuStart.c_str());
            } else if (st.cinematicCamMode == 2) {
                accent = col::kAccentPink;
                std::snprintf(strip, sizeof(strip), tr(Str::HudCompactPovFmt),
                              st.cinematicPovIdx + 1, k.cinematicCam.c_str(), k.photoMode.c_str(), k.menuStart.c_str());
            } else if (st.gamepadConnected) {
                accent = col::kTextDim;
                std::snprintf(strip, sizeof(strip), tr(Str::HudCompactNormalPadFmt),
                              st.gamepadChordLabel.c_str(), tr(Str::HudMenu),
                              tr(Str::HudSpeed), tr(Str::HudCine), tr(Str::HudStop));
            } else {
                accent = col::kTextDim;
                std::snprintf(strip, sizeof(strip), tr(Str::HudCompactNormalFmt),
                              k.menuStart.c_str(), tr(Str::HudMenu),
                              k.speedDown.c_str(), k.speedUp.c_str(), tr(Str::HudSpeed),
                              k.cinematicCam.c_str(), tr(Str::HudCine),
                              k.freeCam.c_str(),
                              k.searchMenu.c_str(), tr(Str::HudSearch),
                              k.endScene.c_str(), tr(Str::HudStop));
            }

            if (st.edgingActive) {
                const size_t curLen = std::strlen(strip);
                if (curLen + 1 < sizeof(strip)) {
                    std::snprintf(strip + curLen, sizeof(strip) - curLen,
                                  tr(Str::HudCompactEdgingFmt), k.pullout.c_str());
                }
            }

            const float pad   = iconWidthForHeight(0.025f) * 1.8f;
            const float textW = static_cast<float>(utf8Codepoints(strip)) * iconWidthForHeight(0.0112f) * 0.72f;
            const float w     = std::clamp(textW + pad, panelWidth(0.20f), 0.94f);
            constexpr float h = 0.025f;
            const float x     = 0.5f - w * 0.5f;
            constexpr float y = 0.963f;
            drawFrameBox(x, y, w, h, 0x0D1117CCu, col::kBorder);
            if (accent != col::kTextDim) {
                drawRect(x + panelWidth(0.001f), y + 0.002f, panelWidth(0.0024f), h - 0.004f, accent);
            }
            drawText(strip, 0.5f, y + 0.0048f, 0.0112f,
                     (accent != col::kTextDim) ? col::kTextPrimary : col::kTextSecondary, 1);
            return;
        }

        // ---- Mode 2: Full 2-Bar Strip (Context bar + General bar, zero duplicate keys) ----
        char ctxStrip[320] = {};
        uint32_t ctxAccent = col::kAccentTeal;
        if (st.photoFrozen) {
            ctxAccent = col::kAccentTeal;
            std::snprintf(ctxStrip, sizeof(ctxStrip), tr(Str::HudFullPhotoFmt),
                          k.autoLight.c_str(), k.photoMode.c_str());
        } else if (st.freeCamActive) {
            ctxAccent = col::kAccentTeal;
            if (st.gamepadConnected) {
                std::snprintf(ctxStrip, sizeof(ctxStrip), "%s", tr(Str::HudFullFreeCamPad));
            } else {
                std::snprintf(ctxStrip, sizeof(ctxStrip), tr(Str::HudFullFreeCamFmt),
                              k.photoMode.c_str(), k.freeCam.c_str());
            }
        } else if (st.cinematicCamMode == 1) {
            ctxAccent = col::kAccentPurple;
            std::snprintf(ctxStrip, sizeof(ctxStrip), tr(Str::HudFullCineFmt),
                          k.photoMode.c_str(), k.autoLight.c_str(), k.cinematicCam.c_str());
        } else if (st.cinematicCamMode == 2) {
            ctxAccent = col::kAccentPink;
            std::snprintf(ctxStrip, sizeof(ctxStrip), tr(Str::HudFullPovFmt),
                          st.cinematicPovIdx + 1, k.photoMode.c_str(), k.cinematicCam.c_str());
        } else {
            ctxAccent = col::kTextDim;
            std::snprintf(ctxStrip, sizeof(ctxStrip), tr(Str::HudFullCamFmt),
                          k.photoMode.c_str(), k.autoLight.c_str(), k.autoLight.c_str());
        }

        if (st.edgingActive) {
            const size_t curLen = std::strlen(ctxStrip);
            if (curLen + 1 < sizeof(ctxStrip)) {
                std::snprintf(ctxStrip + curLen, sizeof(ctxStrip) - curLen,
                              tr(Str::HudCompactEdgingFmt), k.pullout.c_str());
            }
        }

        const float ctxPad   = iconWidthForHeight(0.024f) * 1.8f;
        const float ctxTextW = static_cast<float>(utf8Codepoints(ctxStrip)) * iconWidthForHeight(0.0110f) * 0.72f;
        const float ctxW     = std::clamp(ctxTextW + ctxPad, panelWidth(0.16f), 0.96f);
        constexpr float ctxH = 0.024f;
        const float ctxX     = 0.5f - ctxW * 0.5f;
        constexpr float ctxY = 0.935f;
        drawFrameBox(ctxX, ctxY, ctxW, ctxH, 0x0D1117D8u, col::kBorder);
        drawRect(ctxX + panelWidth(0.001f), ctxY + 0.002f, panelWidth(0.0024f), ctxH - 0.004f, ctxAccent);
        drawText(ctxStrip, 0.5f, ctxY + 0.0045f, 0.0110f, col::kTextPrimary, 1);

        char strip[384];
        if (st.gamepadConnected) {
            std::snprintf(strip, sizeof(strip), tr(Str::HudFullNormalPadFmt),
                          st.gamepadChordLabel.c_str(), tr(Str::HudMenu),
                          tr(Str::HudSpeed), tr(Str::HudCine),
                          tr(Str::HudRoles), tr(Str::HudSearch),
                          tr(Str::HudAuto), tr(Str::HudPullout), tr(Str::HudStop));
        } else {
            std::snprintf(strip, sizeof(strip),
                          "[%s] %s  [%s] %s  [%s] FreeCam  [%s][%s] %s  [%s] %s  [%s] %s  [%s] %s  [%s] %s  [%s] HUD  [%s] %s  [%s] %s",
                          k.menuStart.c_str(), tr(Str::HudMenu),
                          k.cinematicCam.c_str(), tr(Str::HudCine),
                          k.freeCam.c_str(),
                          k.speedDown.c_str(), k.speedUp.c_str(), tr(Str::HudSpeed),
                          k.alignMenu.c_str(), tr(Str::HudAlign),
                          k.searchMenu.c_str(), tr(Str::HudSearch),
                          k.autoMode.c_str(), tr(Str::HudAuto),
                          k.pullout.c_str(), tr(Str::HudPullout),
                          k.toggleHud.c_str(),
                          k.hideAllUi.c_str(), tr(Str::HudHideUi),
                          k.endScene.c_str(), tr(Str::HudStop));
        }

        const float pad   = iconWidthForHeight(0.026f) * 1.8f;
        const float textW = static_cast<float>(utf8Codepoints(strip)) * iconWidthForHeight(0.0114f) * 0.72f;
        const float w     = std::clamp(textW + pad, panelWidth(0.22f), 0.96f);
        constexpr float h = 0.026f;
        const float x     = 0.5f - w * 0.5f;
        constexpr float y = 0.963f;
        drawFrameBox(x, y, w, h, 0x0D1117CCu, col::kBorder);
        drawText(strip, 0.5f, y + 0.0052f, 0.0114f, col::kTextSecondary, 1);
    }

    // Panel Header Helper
    // Computes dynamic header height when title or subtitle wraps onto multiple lines (zero ellipsis).
    float measurePanelHeaderHeight(float w, float minHeaderH, const char* title, const char* subtitle,
                                   float extraBottomH = 0.0f) {
        const int logoTex = iconCache_.getLogo();
        float textXOff = 0.012f;
        if (logoTex >= 0) {
            const float logoH = (minHeaderH >= 0.068f) ? 0.036f : std::max(0.024f, minHeaderH - 0.018f);
            textXOff = 0.010f + iconWidthForHeight(logoH) + 0.008f;
        }
        const float availW = std::max(0.040f, w - textXOff - 0.010f);
        const auto titleLines = wrapUtf8Lines(title ? title : "", maxCharsForWidth(availW, 0.0185f, 8));
        const auto subLines   = (subtitle && subtitle[0] != '\0')
                                    ? wrapUtf8Lines(subtitle, maxCharsForWidth(availW, 0.0128f, 10))
                                    : std::vector<std::string>{};
        const size_t tCnt = std::max<size_t>(1u, titleLines.size());
        float needed = 0.010f + static_cast<float>(tCnt) * 0.0225f;
        if (!subLines.empty()) {
            needed += 0.001f + static_cast<float>(subLines.size()) * 0.0170f;
        }
        needed += 0.007f + extraBottomH;
        return std::max(minHeaderH, needed);
    }

    void drawPanelHeader(float x, float y, float w, float headerH,
                         const char* title, const char* subtitle, uint32_t accent = col::kAccentPink) {
        drawRect(x, y, w, headerH, col::kHeaderBg);
        drawRect(x, y, w, 0.0034f, accent);

        const int logoTex = iconCache_.getLogo();
        float textX = x + 0.012f;
        if (logoTex >= 0) {
            // Keep logo strictly above the speed bar (SCENE_MENU headerH>=0.068) and header bottom on all aspect ratios.
            const float logoH = (headerH >= 0.068f) ? 0.036f : std::max(0.024f, headerH - 0.018f);
            const float logoW = iconWidthForHeight(logoH);
            const float logoY = (headerH >= 0.068f) ? (y + 0.010f) : (y + (headerH - logoH) * 0.5f);
            drawImage(logoTex, x + 0.010f, logoY, logoW, logoH, 0.95f);
            textX = x + 0.010f + logoW + 0.008f;
        }
        const float availW = std::max(0.040f, (x + w - 0.010f) - textX);
        const auto titleLines = wrapUtf8Lines(title ? title : "", maxCharsForWidth(availW, 0.0185f, 8));
        const size_t tCnt = std::max<size_t>(1u, titleLines.size());
        drawWrappedLines(titleLines, textX, y + 0.010f, 0.0185f, 0.0225f, col::kTextPrimary, 0);
        if (subtitle && subtitle[0] != '\0') {
            const auto subLines = wrapUtf8Lines(subtitle, maxCharsForWidth(availW, 0.0128f, 10));
            const float subY = y + 0.0105f + static_cast<float>(tCnt) * 0.0225f;
            drawWrappedLines(subLines, textX, subY, 0.0128f, 0.0170f, col::kTextSecondary, 0);
        }
        drawRect(x, y + headerH - 0.0014f, w, 0.0014f, col::kSeparator);
    }

    // Scrollbar Helper
    static void drawScrollbar(float x, float y, float h, int scroll, int visible, int total) {
        if (total <= visible || total <= 0) return;
        const float sw = panelWidth(0.0035f);
        drawRect(x, y, sw, h, 0x1F293799u);
        const float thumbH = std::max(0.020f, h * (static_cast<float>(visible) / static_cast<float>(total)));
        const float maxScroll = static_cast<float>(std::max(1, total - visible));
        const float thumbY = y + (h - thumbH) * (static_cast<float>(scroll) / maxScroll);
        drawRect(x, thumbY, sw, thumbH, col::kAccentPink);
    }

    // Helper to strip legacy trailing "..." from existing i18n menu titles for clean uniform "▸" style
    static std::string stripTrailingDots(const char* s) {
        if (!s) return {};
        std::string out(s);
        while (out.size() >= 3 && out.compare(out.size() - 3, 3, "...") == 0) {
            out.erase(out.size() - 3);
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }

    // 2. START_MENU (3 Clean Visual Groups, Aligned Left Edge, Row 0 = 2P Start)
    void drawStartMenu(const UiViewState& st, int cursor, int castPresetIdx) {
        using i18n::Str;
        using i18n::tr;

        StartRowKind rows[12];
        const int rowCount = buildStartRows(st, rows);
        cursor = std::clamp(cursor, 0, std::max(0, rowCount - 1));

        const float x = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float rowH    = 0.035f;
        constexpr float sepGap  = 0.009f;
        constexpr float footerH = 0.030f;
        constexpr int   kDivCnt = 2;  // Between Launch/Content and Content/Characters+Settings
        const float h = headerH + static_cast<float>(rowCount) * rowH + static_cast<float>(kDivCnt) * sepGap + footerH + 0.012f;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);

        const int packCount = (st.availablePacks && st.availablePacks->size() > 1)
                                  ? static_cast<int>(st.availablePacks->size() - 1)
                                  : 1;
        char sub[160];
        std::snprintf(sub, sizeof(sub), tr(Str::StartSubFmt),
                      st.loadedSceneCount, packCount,
                      st.engineReady ? tr(Str::EngineReady) : tr(Str::EngineWaiting));
        drawPanelHeader(x, y, w, headerH, "OStimGTA", sub);

        char npcHint[96];
        if (st.hasNearestNpc) {
            std::snprintf(npcHint, sizeof(npcHint), "%.1f%s • %s",
                          st.nearestNpcDist, tr(Str::UnitMeters),
                          st.nearestNpcFemale ? tr(Str::GenderShortF) : tr(Str::GenderShortM));
        } else {
            std::snprintf(npcHint, sizeof(npcHint), "%s", tr(Str::NoNpcNearby));
        }

        char npc3pHint[64];
        if (st.nearbyAdultNpcCount >= 2) {
            std::snprintf(npc3pHint, sizeof(npc3pHint), "3P • %d NPC", st.nearbyAdultNpcCount);
        } else {
            std::snprintf(npc3pHint, sizeof(npc3pHint), tr(Str::Need2NpcFmt), st.nearbyAdultNpcCount);
        }

        char catalogHint[48];
        std::snprintf(catalogHint, sizeof(catalogHint), "%d ▸", st.loadedSceneCount);

        char seqHint[32];
        std::snprintf(seqHint, sizeof(seqHint), "%zu ▸", st.sequences ? st.sequences->size() : size_t{0});

        char furnHint[48];
        std::snprintf(furnHint, sizeof(furnHint), "%zu ▸", st.nearbyFurniture.size());

        char savedHint[32];
        if (!st.savedChars.empty()) {
            std::snprintf(savedHint, sizeof(savedHint), "%zu ▸", st.savedChars.size());
        } else {
            std::snprintf(savedHint, sizeof(savedHint), "▸");
        }

        const int castCount = static_cast<int>(st.castPresets.size());
        const int safeCast  = (castCount > 0) ? std::clamp(castPresetIdx, 0, castCount - 1) : 0;
        char castHint[128] = {};
        if (castCount > 0) {
            const auto& cp = st.castPresets[static_cast<size_t>(safeCast)];
            std::snprintf(castHint, sizeof(castHint), "◄ %s (%dP) ►", cp.name.c_str(), cp.actorCount);
        }

        char dismissHint[128] = {};
        if (!st.activeCompanionName.empty()) {
            std::snprintf(dismissHint, sizeof(dismissHint), "%s", st.activeCompanionName.c_str());
        }

        const float listY = y + headerH + 0.006f;
        float sepOff = 0.0f;
        for (int i = 0; i < rowCount; ++i) {
            const StartRowKind rk = rows[i];
            if (rk == StartRowKind::Catalog || rk == StartRowKind::Appearance) {
                sepOff += sepGap;
                const float sepY = listY + static_cast<float>(i) * rowH + sepOff - sepGap * 0.5f - 0.0007f;
                drawRect(x + 0.010f, sepY, w - 0.020f, 0.0014f, col::kSeparator);
            }

            const float ry = listY + static_cast<float>(i) * rowH + sepOff;
            const bool sel = (i == cursor);
            if (sel) {
                drawRect(x + 0.006f, ry + 0.002f, w - 0.012f, rowH - 0.004f, col::kAccentPinkSoft);
                drawRect(x + 0.006f, ry + 0.002f, 0.0032f, rowH - 0.004f, col::kAccentPink);
            }

            std::string title;
            const char* badge = "";
            uint32_t    badgeCol = col::kTextSecondary;
            switch (rk) {
                case StartRowKind::Start2P:
                    title    = tr(Str::Start2P);
                    badge    = npcHint;
                    badgeCol = st.hasNearestNpc ? col::kAccentGreen : col::kTextDim;
                    break;
                case StartRowKind::Start3P:
                    title    = tr(Str::Start3P);
                    badge    = npc3pHint;
                    badgeCol = (st.nearbyAdultNpcCount >= 2) ? col::kAccentPurple : col::kTextDim;
                    break;
                case StartRowKind::Start1P:
                    title    = tr(Str::Start1P);
                    badge    = "1P";
                    badgeCol = col::kAccentBlue;
                    break;
                case StartRowKind::CastPreset:
                    title    = tr(Str::StartCastPreset);
                    badge    = castHint;
                    badgeCol = col::kAccentPurple;
                    break;
                case StartRowKind::DismissCompanion:
                    title    = tr(Str::StartDismissCompanion);
                    badge    = dismissHint;
                    badgeCol = col::kAccentAmber;
                    break;
                case StartRowKind::FreeroamUndress: {
                    const bool inRange = st.hasNearestNpc && st.nearestNpcDist <= 6.0f;
                    title    = tr(st.nearestNpcFreeroamUndressed ? Str::StartFreeroamRedress : Str::StartFreeroamUndress);
                    badge    = inRange ? (st.nearestNpcFreeroamUndressed ? tr(Str::StateUndressed) : npcHint)
                                       : tr(Str::NoNpcNearby);
                    badgeCol = !inRange ? col::kTextDim
                                        : (st.nearestNpcFreeroamUndressed ? col::kAccentPink : col::kAccentTeal);
                    break;
                }
                case StartRowKind::Catalog:
                    title    = stripTrailingDots(tr(Str::StartCatalog));
                    badge    = catalogHint;
                    badgeCol = col::kAccentPurple;
                    break;
                case StartRowKind::Sequences:
                    title    = sequencesTitle();
                    badge    = seqHint;
                    badgeCol = col::kAccentGreen;
                    break;
                case StartRowKind::Furniture:
                    title    = stripTrailingDots(tr(Str::StartFurniture));
                    badge    = furnHint;
                    badgeCol = col::kAccentAmber;
                    break;
                case StartRowKind::Appearance:
                    title    = stripTrailingDots(tr(Str::StartAppearance));
                    badge    = "▸";
                    badgeCol = col::kAccentPink;
                    break;
                case StartRowKind::SavedChars:
                    title    = stripTrailingDots(tr(Str::StartSavedChars));
                    badge    = savedHint;
                    badgeCol = col::kAccentPink;
                    break;
                case StartRowKind::Settings:
                    title    = tr(Str::SceneSettingsCtrl);
                    badge    = "▸";
                    badgeCol = col::kAccentTeal;
                    break;
            }

            const float badgeEstW = static_cast<float>(utf8DisplayCols(badge)) * iconWidthForHeight(0.0120f) * 0.56f;
            const auto titleLines = wrapUtf8Lines(title, maxCharsForWidth(w - 0.032f - badgeEstW, 0.0138f, 10));
            drawWrappedLines(titleLines, x + 0.014f, ry + (titleLines.size() > 1 ? 0.003f : 0.009f),
                             0.0138f, 0.0155f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
            drawText(badge, x + w - 0.012f, ry + 0.010f, 0.0120f, badgeCol, 2);
        }

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        char startFoot[160];
        std::snprintf(startFoot, sizeof(startFoot), tr(Str::StartFooter), st.keyHints.menuStart.c_str());
        drawText(startFoot, x + 0.010f, fy + 0.007f, 0.0110f, col::kTextDim, 0);
    }

    // 2b. CONTACT_RENAME_MODAL (centered crisp input box triggered from Phone Contacts)
    void drawContactRenameModal(const char* renameBuf, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;

        const float w = panelWidth(0.30f);
        constexpr float h = 0.145f;
        const float x = 0.5f - w * 0.5f;
        constexpr float y = 0.34f;
        constexpr float headerH = 0.044f;
        constexpr float footerH = 0.028f;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kAccentPink);
        drawPanelHeader(x, y, w, headerH, tr(Str::ContactRenameTitle), "");

        const float boxX = x + 0.014f;
        const float boxY = y + headerH + 0.014f;
        const float boxW = w - 0.028f;
        constexpr float boxH = 0.040f;
        drawRect(boxX, boxY, boxW, boxH, col::kRowHoverBg);
        drawRect(boxX, boxY + boxH - 0.002f, boxW, 0.002f, col::kAccentPink);

        const bool blink = ((nowMs / 500ULL) & 1ULL) == 0;
        char textLine[kRenameBufCap + 4];
        std::snprintf(textLine, sizeof(textLine), "%s%s", renameBuf ? renameBuf : "", blink ? "_" : "");
        drawText(textLine, boxX + 0.010f, boxY + 0.011f, 0.0148f, col::kTextPrimary, 0);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::ContactRenameFooter), x + 0.012f, fy + 0.007f, 0.0112f, col::kTextDim, 0);
    }

    // 3. SCENE_MENU (4-Tab Categorized In-Scene Panel: Scene | Actors | Camera | Settings + Tab Compact Mode)
    void drawSceneMenu(const UiViewState& st, int cursor, int scroll, int tab, bool compactMode,
                       ULONGLONG resetConfirmMs, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;

        const int  navCount      = static_cast<int>(st.navItems.size());
        const bool compactActive = compactMode && navCount > 0;
        const int  safeTab       = compactActive ? 0 : std::clamp(tab, 0, 3);
        const bool isSettingsTab = (!compactActive && safeTab == 3);
        const bool hasMultiSpeed = (st.speedCount > 1);

        const float x = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w = panelWidth(compactActive ? kPanelWCompact : kPanelWStandard);
        const float headerH     = hasMultiSpeed ? 0.068f : kHeaderHStd;
        const float tabsH       = compactActive ? 0.0f : 0.028f;
        constexpr float rowH    = 0.033f;
        constexpr float footerH = 0.028f;

        constexpr int kCatCount = static_cast<int>(SettingsCat::COUNT);
        SceneActionKind acts[10];
        const int actCount   = isSettingsTab ? 0 : buildSceneTabActions(st, safeTab, acts);
        const int navRows    = (safeTab == 0) ? navCount : 0;
        const int total      = compactActive ? navCount : (isSettingsTab ? (kCatCount + 1) : (navRows + actCount));
        clampScroll(cursor, scroll, total);

        const int  visible    = std::min(std::max(1, total), kMaxVisibleRows);
        const int  divRowIdx  = isSettingsTab ? kCatCount : navRows;
        const bool hasDivider = (!compactActive && divRowIdx > 0 && scroll < divRowIdx && (scroll + visible) > divRowIdx);
        constexpr float sepGap = 0.009f;
        const float listH     = static_cast<float>(visible) * rowH + (hasDivider ? sepGap : 0.0f) + 0.010f;
        const std::string title = st.sceneTitle.empty() ? st.sceneId : st.sceneTitle;
        char sub[192];
        const char* surfLbl = st.furnitureLabel.empty() ? tr(Str::OnGround) : st.furnitureLabel.c_str();
        if (hasMultiSpeed) {
            std::snprintf(sub, sizeof(sub), "%s  •  S%d/%d (%.2fx)",
                          surfLbl, st.speedIndex + 1, st.speedCount, st.speedMultiplier);
        } else {
            std::snprintf(sub, sizeof(sub), "%dP  •  %s", std::max(1, st.actorCount), surfLbl);
        }
        const float dynHeaderH = measurePanelHeaderHeight(w, headerH, title.c_str(), sub, hasMultiSpeed ? 0.016f : 0.0f);
        const float h = dynHeaderH + tabsH + listH + footerH;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, dynHeaderH, title.c_str(), sub);

        // Speed segmented progress bar inside header (ONLY when scene has > 1 speeds)
        if (hasMultiSpeed) {
            const int segs = std::clamp(st.speedCount, 2, 6);
            const float barX = x + 0.012f;
            const float barY = y + dynHeaderH - 0.013f;
            const float barW = w - 0.024f;
            const float gap  = 0.004f;
            const float segW = (barW - gap * static_cast<float>(segs - 1)) / static_cast<float>(segs);
            for (int s = 0; s < segs; ++s) {
                const uint32_t sc = (s <= st.speedIndex) ? col::kAccentPink : col::kBarTrackBg;
                drawRect(barX + static_cast<float>(s) * (segW + gap), barY, segW, 0.0052f, sc);
            }
        }

        // 4-Tab Bar (Q/E): Scene | Actors | Camera | Settings
        if (!compactActive) {
            const float ty = y + dynHeaderH + 0.003f;
            const float tw = (w - 0.016f) / 4.0f;
            const char* tabNames[4] = {
                tr(Str::SceneTabScene),
                tr(Str::SceneTabActors),
                tr(Str::SceneTabCamera),
                tr(Str::SceneTabSettings),
            };
            const uint32_t tabAccents[4] = {col::kAccentPink, col::kAccentPurple, col::kAccentTeal, col::kAccentBlue};
            const uint32_t tabBgs[4]     = {col::kTabActiveBg, 0xA855F750u, 0x14B8A650u, 0x3B82F650u};
            for (int t = 0; t < 4; ++t) {
                const bool active = (t == safeTab);
                const float tx = x + 0.008f + static_cast<float>(t) * tw;
                drawRect(tx + 0.001f, ty, tw - 0.002f, tabsH - 0.006f,
                         active ? tabBgs[t] : col::kTabInactiveBg);
                if (active) {
                    drawRect(tx + 0.001f, ty + tabsH - 0.0085f, tw - 0.002f, 0.0025f, tabAccents[t]);
                }
                drawText(tabNames[t], tx + tw * 0.5f, ty + 0.0048f, 0.0106f,
                         active ? col::kTextPrimary : col::kTextSecondary, 1);
            }
        }

        const KeyHintLabels& k = st.keyHints;
        char speedVal[48];
        std::snprintf(speedVal, sizeof(speedVal), "◄ S%d/%d (%.2fx) ►",
                      st.speedIndex + 1, std::max(1, st.speedCount), st.speedMultiplier);

        const float listY = y + dynHeaderH + tabsH + 0.005f;
        for (int vi = 0; vi < visible; ++vi) {
            const int idx = scroll + vi;
            if (idx >= total) break;
            const float sepOff = (hasDivider && idx >= divRowIdx) ? sepGap : 0.0f;
            const float ry = listY + static_cast<float>(vi) * rowH + sepOff;
            const bool sel = (idx == cursor);

            if (hasDivider && idx == divRowIdx) {
                drawRect(x + 0.010f, ry - sepGap * 0.5f - 0.0007f, w - 0.020f, 0.0014f, col::kSeparator);
            }

            if (isSettingsTab) {
                const bool isReset = (idx == kCatCount);
                if (sel) {
                    drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f,
                             isReset ? 0xF59E0B34u : 0x3B82F638u);
                    drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f,
                             isReset ? col::kAccentAmber : col::kAccentBlue);
                }
                if (isReset) {
                    const bool armed = isConfirmActive(resetConfirmMs, nowMs);
                    const char* rt = armed ? tr(Str::ConfirmEnterAgain) : "[Enter]";
                    const float rEstW = static_cast<float>(utf8DisplayCols(rt)) * iconWidthForHeight(0.0114f) * 0.56f;
                    const auto rLines = wrapUtf8Lines(tr(Str::SettingsResetDefaults),
                                                      maxCharsForWidth(w - 0.030f - rEstW, 0.0130f, 10));
                    drawWrappedLines(rLines, x + 0.012f, ry + (rLines.size() > 1 ? 0.002f : 0.008f),
                                     0.0130f, 0.0150f,
                                     armed ? col::kAccentRed : (sel ? col::kTextPrimary : col::kTextSecondary), 0);
                    drawText(rt, x + w - 0.012f, ry + 0.0085f, 0.0114f,
                             armed ? col::kAccentRed : col::kAccentAmber, 2);
                } else {
                    const SettingsCat cId = static_cast<SettingsCat>(idx);
                    char cntBuf[24];
                    std::snprintf(cntBuf, sizeof(cntBuf), "%d ▸", settingsCatTotalCount(cId));
                    const float cEstW = static_cast<float>(utf8DisplayCols(cntBuf)) * iconWidthForHeight(0.0114f) * 0.56f;
                    const auto cLines = wrapUtf8Lines(settingsCatLabel(cId),
                                                      maxCharsForWidth(w - 0.030f - cEstW, 0.0132f, 10));
                    drawWrappedLines(cLines, x + 0.012f, ry + (cLines.size() > 1 ? 0.002f : 0.008f),
                                     0.0132f, 0.0150f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
                    drawText(cntBuf, x + w - 0.012f, ry + 0.0085f, 0.0114f,
                             sel ? col::kAccentBlue : col::kTextDim, 2);
                }
                continue;
            }

            if (sel) {
                drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f, col::kAccentPinkSoft);
                drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, col::kAccentPink);
            }

            if (idx < navRows) {
                const NavItemView& nav = st.navItems[static_cast<size_t>(idx)];
                const int tex = iconCache_.get(nav.iconPath);
                float tx = x + 0.015f;
                if (tex >= 0) {
                    constexpr float iconH = 0.023f;
                    const float iconW = iconWidthForHeight(iconH);
                    drawImage(tex, x + 0.013f, ry + (rowH - iconH) * 0.5f, iconW, iconH, sel ? 1.0f : 0.85f);
                    tx = x + 0.013f + iconW + 0.007f;
                } else {
                    drawRect(x + 0.014f, ry + 0.010f, 0.008f, 0.013f,
                             nav.isTransition ? col::kAccentBlue : col::kAccentPink);
                    tx = x + 0.028f;
                }
                const std::string& rawLbl = nav.label.empty() ? nav.destinationId : nav.label;
                const char* dispLbl = i18n::translateNavLabel(rawLbl.c_str());
                const auto navLines = wrapUtf8Lines(dispLbl, maxCharsForWidth((x + w - 0.024f) - tx, 0.0136f, 10));
                drawWrappedLines(navLines, tx, ry + (navLines.size() > 1 ? 0.002f : 0.008f),
                                 0.0136f, 0.0150f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
                drawText("▸", x + w - 0.016f, ry + 0.007f, 0.0150f,
                         sel ? col::kAccentPink : col::kTextDim, 2);
            } else {
                const int actIdx = idx - navRows;
                const SceneActionKind ak = acts[actIdx];
                std::string label;
                std::string rightTxt;
                uint32_t    rightCol = col::kTextSecondary;
                uint32_t    labelCol = sel ? col::kTextPrimary : col::kTextSecondary;

                switch (ak) {
                    case SceneActionKind::Speed:
                        label = tr(Str::SceneSpeedAdjust);
                        rightTxt = speedVal;
                        rightCol = col::kAccentPink;
                        break;
                    case SceneActionKind::PlaybackMult: {
                        char multBuf[48];
                        std::snprintf(multBuf, sizeof(multBuf), "◄ %.2fx ►", std::clamp(st.playbackSpeedMult, 0.50f, 2.50f));
                        label = tr(Str::ScenePlaybackMult);
                        rightTxt = multBuf;
                        rightCol = (std::fabs(st.playbackSpeedMult - 1.0f) > 0.01f) ? col::kAccentTeal : col::kTextSecondary;
                        break;
                    }
                    case SceneActionKind::Catalog:
                        label = stripTrailingDots(tr(Str::SceneSearch));
                        rightTxt = "(" + k.searchMenu + ") ▸";
                        rightCol = col::kAccentPurple;
                        break;
                    case SceneActionKind::FavoriteToggle:
                        label = tr(st.currentSceneIsFavorite ? Str::SceneFavoriteRemove : Str::SceneFavoriteAdd);
                        rightTxt = st.currentSceneIsFavorite ? "★" : "☆";
                        rightCol = st.currentSceneIsFavorite ? col::kAccentAmber : col::kTextDim;
                        break;
                    case SceneActionKind::Sequences:
                        label = sequencesTitle();
                        if (st.seqRecording) {
                            rightTxt = st.seqRecArmed ? (std::string(tr(Str::SeqRecArmed)) + " ▸") : "● REC ▸";
                            rightCol = st.seqRecArmed ? col::kAccentAmber : col::kAccentRed;
                        } else if (st.seqPlayingIdx >= 0) {
                            rightTxt = std::string(st.seqPaused ? "II " : "▶ ") + std::to_string(st.seqStep) + "/" +
                                       std::to_string(st.seqStepCount) + " ▸";
                            rightCol = col::kAccentGreen;
                        } else if (st.seqDraft.steps > 0) {
                            rightTxt = "+" + std::to_string(st.seqDraft.steps) + " ▸";
                            rightCol = col::kAccentTeal;
                        } else {
                            rightTxt = "▸";
                            rightCol = col::kAccentGreen;
                        }
                        break;
                    case SceneActionKind::AutoMode:
                        label = tr(Str::SceneAutoMode);
                        rightTxt = st.autoModeActive
                                       ? (std::string(tr(Str::On)) + " (" + k.autoMode + ")")
                                       : (std::string(tr(Str::Off)) + " (" + k.autoMode + ")");
                        rightCol = st.autoModeActive ? col::kAccentGreen : col::kTextDim;
                        break;
                    case SceneActionKind::Furniture:
                        label = stripTrailingDots(tr(Str::SceneFurniture));
                        rightTxt = "▸";
                        rightCol = col::kAccentAmber;
                        break;
                    case SceneActionKind::EndScene:
                        label = tr(Str::SceneEnd);
                        rightTxt = "(" + k.endScene + ")";
                        rightCol = col::kAccentRed;
                        labelCol = sel ? col::kAccentRed : 0xFCA5A5FFu;
                        break;
                    case SceneActionKind::SwapRoles:
                        label = tr(Str::SceneSwapRoles);
                        if (st.rolePermTotal > 1) {
                            char permBuf[32];
                            std::snprintf(permBuf, sizeof(permBuf), "◂ %d/%d ▸",
                                          st.rolePermIndex + 1, st.rolePermTotal);
                            rightTxt = permBuf;
                        } else {
                            rightTxt = "⇄";
                        }
                        rightCol = col::kAccentBlue;
                        break;
                    case SceneActionKind::UndressToggle: {
                        const bool ru = (i18n::getLang() == i18n::Lang::RU);
                        label = tr(Str::SceneUndressToggle);
                        rightTxt = st.actorsUndressed
                                       ? tr(Str::StateUndressed)
                                       : (st.actorsPartialUndressed
                                              ? (ru ? "ЧАСТИЧНО" : "PARTIAL")
                                              : tr(Str::StateDressed));
                        rightCol = st.actorsUndressed
                                       ? col::kAccentPink
                                       : (st.actorsPartialUndressed ? col::kAccentAmber : col::kAccentTeal);
                        break;
                    }
                    case SceneActionKind::Wardrobe:
                        label = tr(Str::SceneWardrobe);
                        rightTxt = "▸";
                        rightCol = col::kAccentPink;
                        break;
                    case SceneActionKind::CleanActors:
                        label = tr(Str::SceneCleanActors);
                        rightTxt = "✦";
                        rightCol = col::kAccentTeal;
                        break;
                    case SceneActionKind::Fluids:
                        label = tr(Str::SceneFluids);
                        rightTxt = "▸";
                        rightCol = col::kAccentPink;
                        break;
                    case SceneActionKind::Appearance:
                        label = stripTrailingDots(tr(Str::SceneAppearance));
                        rightTxt = "▸";
                        rightCol = col::kAccentPurple;
                        break;
                    case SceneActionKind::Actors: {
                        label = stripTrailingDots(tr(Str::SceneActors));
                        char actBuf[32];
                        std::snprintf(actBuf, sizeof(actBuf), "[%dP] ▸", std::max(1, st.actorCount));
                        rightTxt = actBuf;
                        rightCol = col::kAccentPink;
                        break;
                    }
                    case SceneActionKind::FreeCam:
                        label = tr(Str::SceneFreeCam);
                        rightTxt = st.freeCamActive ? (std::string(tr(Str::On)) + " (" + k.freeCam + ")") : ("(" + k.freeCam + ")");
                        rightCol = st.freeCamActive ? col::kAccentGreen : col::kTextDim;
                        break;
                    case SceneActionKind::CinematicCam:
                        label = tr(Str::SceneCinematicCam);
                        if (st.cinematicCamMode == 1) {
                            rightTxt = std::string(tr(Str::BadgeCine)) + " (" + k.cinematicCam + ")";
                            rightCol = col::kAccentPink;
                        } else if (st.cinematicCamMode == 2) {
                            rightTxt = std::string(tr(Str::BadgePov)) + " " + std::to_string(st.cinematicPovIdx + 1) + " (" + k.cinematicCam + ")";
                            rightCol = col::kAccentPurple;
                        } else {
                            rightTxt = std::string(tr(Str::Off)) + " (" + k.cinematicCam + ")";
                            rightCol = col::kTextDim;
                        }
                        break;
                    case SceneActionKind::Align:
                        label = stripTrailingDots(tr(Str::SceneAlign));
                        rightTxt = "(" + k.alignMenu + ") ▸";
                        rightCol = col::kAccentBlue;
                        break;
                    case SceneActionKind::PhotoMode:
                        label = tr(Str::ScenePhotoDof);
                        if (st.photoFrozen) {
                            rightTxt = "FREEZE (" + k.photoMode + ") ▸";
                            rightCol = col::kAccentTeal;
                        } else {
                            rightTxt = "(" + k.photoMode + ") ▸";
                            rightCol = col::kAccentTeal;
                        }
                        break;
                    case SceneActionKind::StudioLight:
                        label = tr(Str::SceneStudioLight);
                        if (st.activeLightCount > 0) {
                            rightTxt = "L:" + std::to_string(st.activeLightCount) + " (" + k.autoLight + ") ▸";
                            rightCol = col::kAccentAmber;
                        } else {
                            rightTxt = "(" + k.autoLight + ") ▸";
                            rightCol = col::kAccentAmber;
                        }
                        break;
                }
                const float rightEstW = static_cast<float>(utf8DisplayCols(rightTxt.c_str())) * iconWidthForHeight(0.0114f) * 0.56f;
                const auto lblLines = wrapUtf8Lines(label, maxCharsForWidth(w - 0.030f - rightEstW, 0.0132f, 10));
                drawWrappedLines(lblLines, x + 0.012f, ry + (lblLines.size() > 1 ? 0.002f : 0.008f),
                                 0.0132f, 0.0150f, labelCol, 0);
                drawText(rightTxt.c_str(), x + w - 0.012f, ry + 0.0085f, 0.0114f, rightCol, 2);
            }
        }

        drawScrollbar(x + w - 0.006f, listY, listH - 0.010f, scroll, visible, total);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        char foot[128];
        std::snprintf(foot, sizeof(foot),
                      tr(compactActive ? Str::SceneFooterCompactFmt : Str::SceneFooterTabFmt),
                      total > 0 ? (cursor + 1) : 0, std::max(1, total));
        drawText(foot, x + 0.008f, fy + 0.0065f, 0.0104f, col::kTextDim, 0);
    }

    // 4. ALIGN_MENU (Whole-Scene Move & Per-Actor 6-DOF Position Editor)
    void drawAlignMenu(const UiViewState& st, int cursor, int targetIdx, int stepIdx) {
        const bool wholeScene = (targetIdx <= 0);
        const int  safeStep   = std::clamp(stepIdx, 0, kAlignStepCount - 1);
        const int  rowCount   = wholeScene ? 11 : 13;

        const float x = panelWidth(kPanelXBase);
        constexpr float y = kPanelY;
        const float w = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float rowH    = 0.036f;
        constexpr float footerH = 0.030f;
        const float h           = headerH + static_cast<float>(rowCount) * rowH + footerH + 0.012f;

        using i18n::Str;
        using i18n::tr;
        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, headerH, tr(Str::AlignTitle),
                        tr(Str::AlignBreadcrumb), wholeScene ? col::kAccentTeal : col::kAccentBlue);

        const char* uM = tr(Str::UnitMeters);
        char stepBuf[48];
        std::snprintf(stepBuf, sizeof(stepBuf), "◄ %.3f%s / %.0f° ►",
                      kAlignPosSteps[safeStep], uM, kAlignRotSteps[safeStep]);

        constexpr int kMaxRows = 13;
        char        valBuf[kMaxRows][64]{};
        const char* labels[kMaxRows]{};

        if (wholeScene) {
            auto nz = [](float v) { return (std::fabs(v) < 5e-4f) ? 0.0f : v; };
            auto nr = [](float v) { return (std::fabs(v) < 5e-2f) ? 0.0f : v; };
            std::snprintf(valBuf[0], sizeof(valBuf[0]), "◄ %s ►", tr(Str::AlignAllScene));
            std::snprintf(valBuf[1], sizeof(valBuf[1]), "%s", stepBuf);
            std::snprintf(valBuf[2], sizeof(valBuf[2]), "◄ %+.3f %s ►", nz(st.sceneShiftX), uM);
            std::snprintf(valBuf[3], sizeof(valBuf[3]), "◄ %+.3f %s ►", nz(st.sceneShiftY), uM);
            std::snprintf(valBuf[4], sizeof(valBuf[4]), "◄ %+.3f %s ►", nz(st.sceneShiftZ), uM);
            std::snprintf(valBuf[5], sizeof(valBuf[5]), "◄ %+.1f° ►",  nr(st.sceneShiftRot));
            std::snprintf(valBuf[6], sizeof(valBuf[6]), "[Enter]");
            std::snprintf(valBuf[7], sizeof(valBuf[7]), "[Enter]");
            std::snprintf(valBuf[8], sizeof(valBuf[8]), "[Enter]");
            std::snprintf(valBuf[9], sizeof(valBuf[9]), "[Enter]");
            std::snprintf(valBuf[10], sizeof(valBuf[10]), "[Enter]");

            labels[0]  = tr(Str::AlignActor);
            labels[1]  = tr(Str::AlignStep);
            labels[2]  = tr(Str::AlignOffsetX);
            labels[3]  = tr(Str::AlignOffsetY);
            labels[4]  = tr(Str::AlignOffsetZ);
            labels[5]  = tr(Str::AlignRotation);
            labels[6]  = tr(Str::AlignResetScene);
            labels[7]  = tr(Str::AlignSaveOffset);
            labels[8]  = tr(Str::AlignResetOffset);
            labels[9]  = tr(Str::AlignCopyStages);
            labels[10] = tr(Str::AlignSave);
        } else {
            const int actorSlot = targetIdx - 1;
            AlignSlotView slot{};
            if (!st.alignSlots.empty()) {
                const size_t safeIdx = static_cast<size_t>(
                    std::clamp(actorSlot, 0, static_cast<int>(st.alignSlots.size()) - 1));
                slot = st.alignSlots[safeIdx];
            } else {
                slot.label = std::string(tr(Str::ActorLabel)) + " 0";
            }

            const std::string fallbackActor = std::string(tr(Str::ActorLabel)) + " " + std::to_string(actorSlot);
            std::snprintf(valBuf[0], sizeof(valBuf[0]), "◄ %s ►",
                          slot.label.empty() ? fallbackActor.c_str() : slot.label.c_str());
            std::snprintf(valBuf[1], sizeof(valBuf[1]), "%s", stepBuf);
            std::snprintf(valBuf[2], sizeof(valBuf[2]), "◄ %+.3f %s ►", slot.offsetX, uM);
            std::snprintf(valBuf[3], sizeof(valBuf[3]), "◄ %+.3f %s ►", slot.offsetY, uM);
            std::snprintf(valBuf[4], sizeof(valBuf[4]), "◄ %+.3f %s ►", slot.offsetZ, uM);
            std::snprintf(valBuf[5], sizeof(valBuf[5]), "◄ %+.1f° ►",  slot.rotation);
            std::snprintf(valBuf[6], sizeof(valBuf[6]), "◄ %+.1f° ►",  slot.tiltFwd);
            std::snprintf(valBuf[7], sizeof(valBuf[7]), "◄ %+.1f° ►",  slot.tiltSide);
            std::snprintf(valBuf[8], sizeof(valBuf[8]), "◄ %.2fx ►",   slot.scale);
            if (slot.sosBend <= -10) {
                std::snprintf(valBuf[9], sizeof(valBuf[9]), "◄ %s ►", tr(Str::AlignSosFlaccid));
            } else {
                std::snprintf(valBuf[9], sizeof(valBuf[9]), "◄ %+d ►", slot.sosBend);
            }
            for (int r = 10; r <= 12; ++r) std::snprintf(valBuf[r], sizeof(valBuf[r]), "[Enter]");

            labels[0] = tr(Str::AlignActor);
            labels[1] = tr(Str::AlignStep);
            labels[2] = tr(Str::AlignOffsetX);
            labels[3] = tr(Str::AlignOffsetY);
            labels[4] = tr(Str::AlignOffsetZ);
            labels[5] = tr(Str::AlignRotation);
            labels[6] = tr(Str::AlignTiltFwd);
            labels[7] = tr(Str::AlignTiltSide);
            labels[8] = tr(Str::AlignScale);
            labels[9] = tr(Str::AlignSosBend);
            labels[10] = tr(Str::AlignReset);
            labels[11] = tr(Str::AlignCopyStages);
            labels[12] = tr(Str::AlignSave);
        }

        const int sepRow = wholeScene ? 6 : 10;
        const uint32_t accent = wholeScene ? col::kAccentTeal : col::kAccentBlue;
        const uint32_t selBg  = wholeScene ? 0x14B8A638u : 0x3B82F638u;

        const float listY = y + headerH + 0.006f;
        for (int i = 0; i < rowCount; ++i) {
            const float ry = listY + static_cast<float>(i) * rowH;
            const bool sel = (i == cursor);
            if (i == sepRow) {
                drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            }
            if (sel) {
                drawRect(x + 0.006f, ry + 0.002f, w - 0.012f, rowH - 0.004f, selBg);
                drawRect(x + 0.006f, ry + 0.002f, 0.0032f, rowH - 0.004f, accent);
            }
            uint32_t vc = sel ? accent : col::kTextPrimary;
            if (wholeScene) {
                if (i == 0) vc = col::kAccentTeal;
                else if (i == 6 || i == 8) vc = col::kAccentAmber;
                else if (i == 7 || i == 10) vc = col::kAccentGreen;
            } else {
                if (i == 12) vc = col::kAccentGreen;
                else if (i == 10) vc = col::kAccentAmber;
            }
            drawText(labels[i], x + 0.014f, ry + 0.009f, 0.0140f,
                     sel ? col::kTextPrimary : col::kTextSecondary, 0);
            drawText(valBuf[i], x + w - 0.014f, ry + 0.009f, 0.0135f, vc, 2);
        }

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::AlignFooterQE),
                 x + 0.010f, fy + 0.007f, 0.0106f, col::kTextDim, 0);
    }

    // 5. SEARCH_MENU (Streamlined 3-Zone Scene Catalog & Queue Picker — single count, merged Pack+Stage bar)
    void drawSearchMenu(const UiViewState& st, int cursor, int scroll, SceneCategory cat, int packIdx,
                        const char* searchQuery, int searchQueryLen, bool searchTyping, ULONGLONG nowMs,
                        SceneStage stage = SceneStage::ALL, int expandedIdx = -1,
                        int queueTarget = kSeqEditNone,
                        ostim::CuratedGroup grp = ostim::CuratedGroup::All) {
        using i18n::Str;
        using i18n::tr;
        const bool queueMode = (queueTarget != kSeqEditNone);
        const SequenceEntryView* qView = queueMode ? queueTargetView(st, queueTarget) : nullptr;
        const int forceActors = queueMode ? queueForceActorCount(st, queueTarget) : 0;
        const bool actorsLocked = st.sceneActive || (forceActors > 0);

        const float x = panelWidth(kPanelXBase);
        constexpr float y = kPanelY;
        const float w = panelWidth(queueMode ? 0.335f : kPanelWStandard);
        constexpr float headerH    = kHeaderHStd;
        constexpr float searchBarH = 0.028f;
        constexpr float tabsH      = 0.026f;
        constexpr float filterBarH = 0.024f;  // Merged Pack [Q/E] • Group [G] • Stage [R] strip
        constexpr float rowH       = 0.032f;
        constexpr float footerH    = 0.028f;

        const int nPacks = st.availablePacks ? static_cast<int>(st.availablePacks->size()) : 0;
        const int safePackIdx = (nPacks > 0) ? std::clamp(packIdx, 0, nPacks - 1) : 0;

        int found = 0;
        const auto filtered = filterScenes(st, cat, safePackIdx, searchQuery, searchQueryLen, stage, expandedIdx,
                                           &found, forceActors, grp);
        const int total   = static_cast<int>(filtered.size());
        clampScroll(cursor, scroll, total);
        const int visible = std::min(std::max(1, total), kMaxVisibleRows);
        const bool showPackTag = (safePackIdx == 0);

        // Precompute wrapped scene names and dynamic row heights so long names wrap cleanly (zero ellipsis).
        struct SearchRowLayout {
            std::vector<std::string> nameLines;
            std::string              tagStr;
            float                    height = 0.032f;
            float                    tx     = 0.0f;
            float                    ix     = 0.0f;
            bool                     seqChild = false;
            bool                     hasFurn  = false;
        };
        std::vector<SearchRowLayout> rowLayouts;
        float listH = 0.010f;
        if (total == 0) {
            listH = rowH + 0.010f;
        } else {
            rowLayouts.reserve(static_cast<size_t>(visible));
            constexpr float iconH = 0.023f;
            const float iconW = iconWidthForHeight(iconH);
            const float nameCharW = iconWidthForHeight(0.0120f) * 0.54f;
            const float tagCharW  = iconWidthForHeight(0.0104f) * 0.54f;
            for (int vi = 0; vi < visible; ++vi) {
                const int idx = scroll + vi;
                if (idx >= total) break;
                const SceneEntryView& sc = *filtered[static_cast<size_t>(idx)];
                SearchRowLayout rl{};
                rl.seqChild = isSequenceChildRow(st, sc, expandedIdx);
                rl.ix       = x + (rl.seqChild ? 0.031f : 0.013f);
                rl.tx       = rl.ix + std::max(iconW, 0.016f) + 0.007f;

                const char* pkStr   = sc.modpack.empty() ? "OStim" : sc.modpack.c_str();
                const char* furnStr = i18n::translateFurnitureType(sc.furnitureType.c_str());
                rl.hasFurn = (furnStr && furnStr[0] != '\0');
                if (showPackTag) {
                    rl.tagStr += "[";
                    rl.tagStr += pkStr;
                    rl.tagStr += "]";
                }
                if (!actorsLocked) {
                    if (!rl.tagStr.empty()) rl.tagStr += " ";
                    rl.tagStr += "[" + std::to_string(sc.actorCount) + "P]";
                }
                if (rl.hasFurn) {
                    if (!rl.tagStr.empty()) rl.tagStr += " • ";
                    rl.tagStr += furnStr;
                }
                if (sc.seqPos > 0 && sc.seqLen > 0) {
                    if (!rl.tagStr.empty()) rl.tagStr += "  ";
                    rl.tagStr += std::to_string(sc.seqPos) + "/" + std::to_string(sc.seqLen);
                }

                const float tagLeft = (x + w - 0.012f) -
                                      static_cast<float>(utf8DisplayCols(rl.tagStr.c_str())) * tagCharW;
                const float room    = tagLeft - 0.009f - rl.tx;
                const size_t maxNameCols =
                    static_cast<size_t>(std::clamp(room / std::max(nameCharW, 1e-4f), 8.0f, 200.0f));
                const std::string& baseName = sc.name.empty() ? sc.sceneId : sc.name;
                const std::string favPrefix = sc.isFavorite ? "★ " : "";
                std::string fullName;
                if (sc.stage == SceneStage::FIRST && !rl.seqChild) {
                    const bool open = (st.allScenes && expandedIdx >= 0 &&
                                       expandedIdx < static_cast<int>(st.allScenes->size()) &&
                                       &sc == &(*st.allScenes)[static_cast<size_t>(expandedIdx)]);
                    fullName = favPrefix + std::string(open ? "[-] " : "[+] ") + baseName;
                } else {
                    fullName = favPrefix + baseName;
                }
                rl.nameLines = wrapUtf8Lines(fullName, maxNameCols);
                const size_t nLines = std::max<size_t>(1u, rl.nameLines.size());
                rl.height = rowH + static_cast<float>(nLines - 1u) * 0.0150f;
                listH += rl.height;
                rowLayouts.push_back(std::move(rl));
            }
        }

        // ---- Zone 1: Header (dynamic height if subtitle wraps) ----
        char sub[256];
        const char* hdrTitle = tr(Str::SearchTitle);
        uint32_t hdrAccent   = col::kAccentPurple;
        if (queueMode) {
            const int qSteps = qView ? qView->steps : 0;
            if (qSteps > 0 && qView) {
                const std::string lastNm = qView->stepViews.empty()
                                               ? std::string()
                                               : qView->stepViews.back().sceneName;
                std::snprintf(sub, sizeof(sub), tr(Str::SearchQueueSubFmt),
                              qSteps, std::max(1, qView->actorCount),
                              formatMinSec(qView->totalSec).c_str(), lastNm.c_str());
            } else {
                std::snprintf(sub, sizeof(sub), "%s", tr(Str::SearchQueueEmptySub));
            }
            hdrTitle  = tr((queueTarget == kSeqEditDraft) ? Str::SearchQueueTitleDraft : Str::SearchQueueTitleEdit);
            hdrAccent = col::kAccentGreen;
        } else {
            if (st.sceneActive) {
                std::snprintf(sub, sizeof(sub), tr(Str::SearchModeLockedFmt), std::max(1, st.actorCount));
            } else {
                std::snprintf(sub, sizeof(sub), "%s", tr(Str::SearchModeAllCasts));
            }
        }
        const float dynHeaderH = measurePanelHeaderHeight(w, headerH, hdrTitle, sub);
        const float h          = dynHeaderH + searchBarH + tabsH + filterBarH + listH + footerH;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, dynHeaderH, hdrTitle, sub, hdrAccent);

        // ---- Zone 2: Text Search Bar + Single Canonical Match Count ----
        const float sy = y + dynHeaderH + 0.004f;
        const float sbH = searchBarH - 0.005f;
        const uint32_t sbBg     = searchTyping ? 0x1F2937F0u : col::kFooterBg;
        const uint32_t sbBorder = searchTyping ? col::kAccentPink
                                               : (searchQueryLen > 0 ? col::kAccentPurple : col::kBorder);
        drawFrameBox(x + 0.008f, sy, w - 0.016f, sbH, sbBg, sbBorder);
        drawRect(x + 0.008f, sy, 0.0030f, sbH,
                 searchTyping ? col::kAccentPink : (searchQueryLen > 0 ? col::kAccentPurple : col::kTextDim));

        char searchLeft[128];
        uint32_t searchLeftCol = col::kTextDim;
        if (searchTyping) {
            const bool blink = ((nowMs / 450ULL) % 2ULL) == 0ULL;
            std::snprintf(searchLeft, sizeof(searchLeft), "%s: %s%s",
                          tr(Str::SearchLabel), searchQuery, blink ? "_" : " ");
            searchLeftCol = col::kTextPrimary;
        } else if (searchQueryLen > 0) {
            std::snprintf(searchLeft, sizeof(searchLeft), "%s: %s", tr(Str::SearchLabel), searchQuery);
            searchLeftCol = col::kAccentPink;
        } else {
            std::snprintf(searchLeft, sizeof(searchLeft), "%s", tr(Str::SearchPlaceholder));
            searchLeftCol = col::kTextDim;
        }
        drawText(searchLeft, x + 0.016f, sy + 0.0045f, 0.0120f, searchLeftCol, 0);

        char searchRight[64];
        uint32_t searchRightCol = col::kTextSecondary;
        if (searchTyping) {
            std::snprintf(searchRight, sizeof(searchRight), tr(Str::SearchMatchesTypingFmt), found);
            searchRightCol = (found == 0 && searchQueryLen > 0) ? col::kAccentRed : col::kAccentPink;
        } else if (searchQueryLen > 0) {
            std::snprintf(searchRight, sizeof(searchRight), tr(Str::SearchMatchesClearFmt), found);
            searchRightCol = (found == 0) ? col::kAccentRed : col::kAccentPurple;
        } else {
            std::snprintf(searchRight, sizeof(searchRight), tr(Str::SearchTotalFmt), found);
            searchRightCol = col::kTextDim;
        }
        drawText(searchRight, x + w - 0.015f, sy + 0.0052f, 0.0108f, searchRightCol, 2);

        // ---- Zone 3: Category Tabs + Merged Pack [Q/E] • Stage [R] Strip ----
        const float ty = y + dynHeaderH + searchBarH + 0.003f;
        constexpr int nTabs = static_cast<int>(SceneCategory::COUNT);
        const float tabW = (w - 0.012f) / static_cast<float>(nTabs);
        for (int t = 0; t < nTabs; ++t) {
            const SceneCategory sc = static_cast<SceneCategory>(t);
            const bool active = (sc == cat);
            const float tx = x + 0.006f + static_cast<float>(t) * tabW;
            drawRect(tx + 0.001f, ty, tabW - 0.002f, tabsH - 0.005f,
                     active ? col::kTabActiveBg : col::kTabInactiveBg);
            if (active) {
                drawRect(tx + 0.001f, ty + tabsH - 0.0075f, tabW - 0.002f, 0.0024f, col::kAccentPink);
            }
            drawText(categoryLabel(sc), tx + tabW * 0.5f, ty + 0.0040f, 0.0094f,
                     active ? col::kTextPrimary : col::kTextSecondary, 1);
        }

        // Single merged filter strip: Pack [Q/E] (left) • Group [G] (center) • Stage [R] (right)
        const float fyBar = y + dynHeaderH + searchBarH + tabsH + 0.002f;
        drawRect(x + 0.006f, fyBar, w - 0.012f, filterBarH - 0.004f, col::kFooterBg);
        drawRect(x + 0.006f, fyBar, 0.0028f, filterBarH - 0.004f,
                 (safePackIdx > 0 || stage != SceneStage::ALL || grp != ostim::CuratedGroup::All)
                     ? col::kAccentTeal
                     : col::kAccentPurple);

        const char* pkLbl = tr(Str::CatAll);
        if (nPacks > 0) {
            const PackOptionView& pk = (*st.availablePacks)[static_cast<size_t>(safePackIdx)];
            if (!pk.name.empty()) pkLbl = pk.label.c_str();
        }
        char packBuf[128];
        std::snprintf(packBuf, sizeof(packBuf), "%s %s",
                      tr(Str::SearchFilterPackPrefix), pkLbl);
        drawText(packBuf, x + 0.013f, fyBar + 0.0038f, 0.0098f,
                 (safePackIdx > 0) ? col::kAccentTeal : col::kTextSecondary, 0);

        char grpBuf[128];
        std::snprintf(grpBuf, sizeof(grpBuf), "%s %s",
                      tr(Str::SearchFilterGroupPrefix), curatedGroupLabel(grp));
        drawText(grpBuf, x + w * 0.52f, fyBar + 0.0038f, 0.0098f,
                 (grp != ostim::CuratedGroup::All) ? col::kAccentAmber : col::kTextSecondary, 1);

        char stageBuf[96];
        std::snprintf(stageBuf, sizeof(stageBuf), "%s %s",
                      tr(Str::SearchFilterStagePrefix), stageLabel(stage));
        drawText(stageBuf, x + w - 0.010f, fyBar + 0.0038f, 0.0098f,
                 (stage != SceneStage::ALL) ? col::kAccentPink : col::kTextSecondary, 2);

        const float listY = y + dynHeaderH + searchBarH + tabsH + filterBarH + 0.004f;
        if (total == 0) {
            if (stage != SceneStage::ALL &&
                !filterScenes(st, cat, safePackIdx, searchQuery, searchQueryLen).empty()) {
                drawText(tr(Str::SearchEmptyStage), x + w * 0.5f, listY + 0.009f, 0.0126f, col::kTextDim, 1);
            } else if (searchQueryLen > 0) {
                char emptyMsg[160];
                std::snprintf(emptyMsg, sizeof(emptyMsg), tr(Str::SearchEmptyQueryFmt), searchQuery);
                drawText(emptyMsg, x + w * 0.5f, listY + 0.009f, 0.0126f, col::kTextDim, 1);
            } else if (cat == SceneCategory::FAVORITES && searchQueryLen == 0) {
                drawText(tr(Str::SearchEmptyFavorites),
                         x + w * 0.5f, listY + 0.009f, 0.0118f, col::kAccentAmber, 1);
            } else {
                drawText(tr(Str::SearchEmptyFilter),
                         x + w * 0.5f, listY + 0.009f, 0.0126f, col::kTextDim, 1);
            }
        } else {
            float curY = listY;
            for (size_t vi = 0; vi < rowLayouts.size(); ++vi) {
                const int idx = scroll + static_cast<int>(vi);
                const SceneEntryView& sc = *filtered[static_cast<size_t>(idx)];
                const SearchRowLayout& rl = rowLayouts[vi];
                const float ry = curY;
                const float rh = rl.height;
                curY += rh;
                const bool sel = (idx == cursor);

                if (rl.seqChild) {
                    drawRect(x + 0.019f, ry, 0.0016f, rh, col::kAccentTeal);
                }
                if (sel) {
                    drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rh - 0.003f,
                             queueMode ? 0x22C55E34u : 0xA855F738u);
                    drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rh - 0.003f,
                             queueMode ? col::kAccentGreen : col::kAccentPurple);
                }

                const int tex = iconCache_.get(sc.iconPath);
                constexpr float iconH = 0.023f;
                const float iconW = iconWidthForHeight(iconH);
                if (tex >= 0) {
                    drawImage(tex, rl.ix, ry + (rh - iconH) * 0.5f, iconW, iconH, sel ? 1.0f : 0.80f);
                } else {
                    uint32_t gCol = col::kAccentBlue;
                    const char* glyph = "•";
                    if (sc.categoryMask & (1u << static_cast<uint8_t>(SceneCategory::SEX))) {
                        gCol = col::kAccentPink;
                        glyph = "♥";
                    } else if (sc.categoryMask & (1u << static_cast<uint8_t>(SceneCategory::ORAL))) {
                        gCol = col::kAccentPurple;
                        glyph = "♦";
                    } else if (sc.categoryMask & (1u << static_cast<uint8_t>(SceneCategory::FURNITURE))) {
                        gCol = col::kAccentAmber;
                        glyph = "■";
                    } else if (sc.categoryMask & (1u << static_cast<uint8_t>(SceneCategory::FOREPLAY))) {
                        gCol = col::kAccentTeal;
                        glyph = "✦";
                    } else if (sc.actorCount == 1) {
                        gCol = col::kAccentBlue;
                        glyph = "1";
                    } else if (sc.actorCount >= 3) {
                        gCol = col::kAccentPurple;
                        glyph = "+";
                    }
                    drawRect(rl.ix, ry + (rh - 0.021f) * 0.5f, 0.016f, 0.021f, (gCol & 0xFFFFFF00u) | 0x30u);
                    drawText(glyph, rl.ix + 0.008f, ry + (rh - 0.015f) * 0.5f, 0.0122f, gCol, 1);
                }

                drawWrappedLines(rl.nameLines, rl.tx, ry + (rl.nameLines.size() > 1 ? 0.0065f : 0.008f),
                                 0.0120f, 0.0150f,
                                 sel ? col::kTextPrimary : (sc.isFavorite ? col::kAccentAmber : col::kTextSecondary), 0);
                uint32_t tagCol = col::kTextDim;
                if (rl.hasFurn) {
                    tagCol = col::kAccentAmber;
                } else if (!actorsLocked && sc.actorCount >= 3) {
                    tagCol = col::kAccentPurple;
                } else if (!actorsLocked && sc.actorCount == 1) {
                    tagCol = col::kAccentBlue;
                } else if (showPackTag) {
                    tagCol = col::kTextSecondary;
                }
                if (!rl.tagStr.empty()) {
                    drawText(rl.tagStr.c_str(), x + w - 0.012f, ry + 0.0085f, 0.0104f, tagCol, 2);
                }
            }
            drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, total);
        }

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        char foot[256];
        if (searchTyping) {
            std::snprintf(foot, sizeof(foot), "%s", tr(Str::SearchFooterTyping));
        } else if (queueMode) {
            std::snprintf(foot, sizeof(foot), tr(Str::SearchQueueFooterFmt),
                          total > 0 ? (cursor + 1) : 0, total);
        } else if (searchQueryLen > 0) {
            char footFmt[208];
            std::snprintf(footFmt, sizeof(footFmt), tr(Str::SearchFooterQueryFmt),
                          total > 0 ? (cursor + 1) : 0, total);
            std::snprintf(foot, sizeof(foot), "%s • V:★ G/N:Rnd", footFmt);
        } else {
            char footFmt[208];
            std::snprintf(footFmt, sizeof(footFmt), tr(Str::SearchFooterDefaultFmt),
                          total > 0 ? (cursor + 1) : 0, total);
            std::snprintf(foot, sizeof(foot), "%s • V:★ G/N:Rnd", footFmt);
        }
        drawText(foot, x + 0.008f, fy + 0.0065f, 0.0094f,
                 searchTyping ? col::kAccentPink : (queueMode ? col::kAccentGreen : col::kTextDim), 0);
    }

    // 6. FURNITURE_MENU
    void drawFurnitureMenu(const UiViewState& st, int cursor, int scroll) {
        const float x = panelWidth(kPanelXBase);
        constexpr float y = kPanelY;
        const float w = panelWidth(kPanelWCompact);
        constexpr float headerH = kHeaderHStd;
        constexpr float rowH    = 0.036f;
        constexpr float footerH = 0.030f;

        const int nFurn   = static_cast<int>(st.nearbyFurniture.size());
        const int total   = nFurn + 2;
        const int visible = std::min(total, kMaxVisibleRows);
        const float listH = static_cast<float>(visible) * rowH + 0.010f;
        const float h     = headerH + listH + footerH;

        using i18n::Str;
        using i18n::tr;
        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        char sub[96];
        std::snprintf(sub, sizeof(sub), tr(Str::FurnSubFmt), nFurn);
        drawPanelHeader(x, y, w, headerH, tr(Str::FurnTitle), sub, col::kAccentAmber);

        const char* uM = tr(Str::UnitMeters);
        const float listY = y + headerH + 0.005f;
        for (int vi = 0; vi < visible; ++vi) {
            const int idx = scroll + vi;
            if (idx >= total) break;
            const float ry = listY + static_cast<float>(vi) * rowH;
            const bool sel = (idx == cursor);

            if (sel) {
                drawRect(x + 0.006f, ry + 0.002f, w - 0.016f, rowH - 0.004f, 0xF59E0B38u);
                drawRect(x + 0.006f, ry + 0.002f, 0.0032f, rowH - 0.004f, col::kAccentAmber);
            }

            if (idx == 0) {
                drawText(tr(Str::FurnGroundPos), x + 0.014f, ry + 0.009f, 0.0140f,
                         sel ? col::kTextPrimary : col::kTextSecondary, 0);
                char zeroDist[24];
                std::snprintf(zeroDist, sizeof(zeroDist), "0.0%s", uM);
                drawText(zeroDist, x + w - 0.016f, ry + 0.0095f, 0.0125f, col::kAccentGreen, 2);
            } else if (idx <= nFurn) {
                const FurnitureSpotView& f = st.nearbyFurniture[static_cast<size_t>(idx - 1)];
                const char* locName = i18n::translateFurnitureType(f.type.c_str());
                const char* dispName = (locName && locName[0]) ? locName : f.type.c_str();
                char distBuf[32];
                std::snprintf(distBuf, sizeof(distBuf), "%.1f%s", f.distanceMeters, uM);
                drawText(dispName, x + 0.014f, ry + 0.009f, 0.0138f,
                         sel ? col::kTextPrimary : col::kTextSecondary, 0);
                drawText(distBuf, x + w - 0.016f, ry + 0.0095f, 0.0125f, col::kAccentAmber, 2);
            } else {
                drawText(tr(Str::FurnRescan), x + 0.014f, ry + 0.009f, 0.0138f,
                         sel ? col::kAccentBlue : col::kTextSecondary, 0);
            }
        }

        drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, total);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::FurnFooter),
                 x + 0.010f, fy + 0.007f, 0.0110f, col::kTextDim, 0);
    }

    // 7. SETTINGS_MENU (2-Level: 9-Category Directory -> Spacious Category Detail + Sub-tabs + Inline Controls)
    void drawSettingsMenu(const UiViewState& st, int cursor, int scroll,
                          int catIdx, int subTab, int rebindCap,
                          ULONGLONG resetConfirmMs, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;
        constexpr int kCatCount = static_cast<int>(SettingsCat::COUNT);

        const float x           = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w           = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float rowH    = 0.034f;
        constexpr float footerH = 0.030f;

        // ---- Level 1: 9-Category Directory ----
        if (catIdx < 0) {
            const int totalRows = kCatCount + 1;  // 9 categories + Reset All Defaults
            clampScroll(cursor, scroll, totalRows);
            constexpr float sepGap = 0.008f;
            const int   visible = std::min(totalRows, kMaxVisibleRows);
            const float listH   = static_cast<float>(visible) * rowH + sepGap + 0.010f;
            const float h       = headerH + listH + footerH;

            drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
            drawPanelHeader(x, y, w, headerH, tr(Str::SettingsTitle),
                            tr(Str::SettingsAutoSaveSub), col::kAccentTeal);

            const float listY = y + headerH + 0.005f;
            for (int vi = 0; vi < visible; ++vi) {
                const int idx = scroll + vi;
                if (idx >= totalRows) break;
                const bool isReset = (idx == kCatCount);
                const float ry = listY + static_cast<float>(vi) * rowH + (isReset ? sepGap : 0.0f);
                const bool sel = (idx == cursor);

                if (isReset) {
                    drawRect(x + 0.010f, ry - sepGap * 0.5f - 0.0007f, w - 0.020f, 0.0014f, col::kSeparator);
                }
                if (sel) {
                    drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f,
                             isReset ? 0xF59E0B34u : 0x14B8A638u);
                    drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f,
                             isReset ? col::kAccentAmber : col::kAccentTeal);
                }

                if (isReset) {
                    const bool armed = isConfirmActive(resetConfirmMs, nowMs);
                    drawText(tr(Str::SettingsResetDefaults), x + 0.014f, ry + 0.008f, 0.0134f,
                             armed ? col::kAccentRed : (sel ? col::kTextPrimary : col::kTextSecondary), 0);
                    drawText(armed ? tr(Str::ConfirmEnterAgain) : "[Enter]",
                             x + w - 0.014f, ry + 0.0085f, 0.0120f,
                             armed ? col::kAccentRed : col::kAccentAmber, 2);
                } else {
                    const SettingsCat cId = static_cast<SettingsCat>(idx);
                    char cntBuf[24];
                    std::snprintf(cntBuf, sizeof(cntBuf), "%d ▸", settingsCatTotalCount(cId));
                    drawText(settingsCatLabel(cId), x + 0.014f, ry + 0.008f, 0.0136f,
                             sel ? col::kTextPrimary : col::kTextSecondary, 0);
                    drawText(cntBuf, x + w - 0.014f, ry + 0.0085f, 0.0120f,
                             sel ? col::kAccentTeal : col::kTextDim, 2);
                }
            }

            const float fy = y + h - footerH;
            drawRect(x, fy, w, footerH, col::kFooterBg);
            drawText(tr(Str::SettingsCatFooter), x + 0.010f, fy + 0.007f, 0.0108f, col::kTextDim, 0);
            return;
        }

        // ---- Level 2: Category Detail ----
        const SettingsCat cat = static_cast<SettingsCat>(std::clamp(catIdx, 0, kCatCount - 1));
        const int nSub    = settingsSubTabCount(cat);
        const int safeSub = (nSub > 0) ? std::clamp(subTab, 0, nSub - 1) : 0;
        const bool isKeyboardSub = (cat == SettingsCat::CONTROLS && safeSub == 0);
        const float tabsH = (nSub > 1) ? 0.030f : 0.0f;

        int itemCount = 0;
        const SettingItemDesc* items = isKeyboardSub ? nullptr : settingsCategoryItems(cat, safeSub, itemCount);
        const int totalRows = isKeyboardSub ? kKeybindTotalRows : itemCount;
        clampScroll(cursor, scroll, totalRows);

        const int visible = std::min(std::max(1, totalRows), kMaxVisibleRows);
        const float listH = static_cast<float>(visible) * rowH + 0.010f;

        char breadcrumb[224];
        if (nSub > 1) {
            std::snprintf(breadcrumb, sizeof(breadcrumb), "%s › %s › %s",
                          tr(Str::SettingsTitle), settingsCatLabel(cat), settingsSubTabLabel(cat, safeSub));
        } else {
            std::snprintf(breadcrumb, sizeof(breadcrumb), "%s › %s",
                          tr(Str::SettingsTitle), settingsCatLabel(cat));
        }
        const float dynHeaderH = measurePanelHeaderHeight(w, headerH, settingsCatLabel(cat), breadcrumb);

        // Precompute wrapped description lines so the description box expands dynamically (zero ellipsis).
        const char* curDesc = (!isKeyboardSub && cursor >= 0 && cursor < itemCount)
                                  ? i18n::settingDesc(items[cursor].labelId)
                                  : nullptr;
        const size_t maxDescCols = maxCharsForWidth(w - 0.022f, 0.0104f, 20);
        const auto descLines     = wrapUtf8Lines(curDesc, maxDescCols);
        const float descLineStep = 0.0155f;
        const float descH = isKeyboardSub
                                ? 0.0f
                                : std::max(0.032f, 0.015f + static_cast<float>(std::max<size_t>(1u, descLines.size())) * descLineStep);
        const float h = dynHeaderH + tabsH + listH + descH + footerH;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, dynHeaderH, settingsCatLabel(cat), breadcrumb, col::kAccentTeal);

        // Spacious 2-3 Sub-Tab Bar (Q/E) when category has sub-tabs
        if (nSub > 1) {
            const float ty   = y + dynHeaderH + 0.004f;
            const float tabW = (w - 0.016f) / static_cast<float>(nSub);
            for (int t = 0; t < nSub; ++t) {
                const bool active = (t == safeSub);
                const float tx = x + 0.008f + static_cast<float>(t) * tabW;
                drawRect(tx + 0.001f, ty, tabW - 0.002f, tabsH - 0.006f,
                         active ? 0x14B8A655u : col::kTabInactiveBg);
                if (active) {
                    drawRect(tx + 0.001f, ty + tabsH - 0.0085f, tabW - 0.002f, 0.0025f, col::kAccentTeal);
                }
                drawText(settingsSubTabLabel(cat, t), tx + tabW * 0.5f, ty + 0.0050f, 0.0112f,
                         active ? col::kTextPrimary : col::kTextSecondary, 1);
            }
        }

        const OStimConfig& c = st.settings;
        const float listY = y + dynHeaderH + tabsH + 0.004f;

        if (isKeyboardSub) {
            for (int vi = 0; vi < visible; ++vi) {
                const int idx = scroll + vi;
                if (idx >= totalRows) break;
                const float ry = listY + static_cast<float>(vi) * rowH;
                const bool sel = (idx == cursor);

                if (idx == kKeybindInstantInviteRow || idx == kKeybindResetRow) {
                    drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
                }
                if (sel) {
                    drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f, 0x14B8A638u);
                    drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, col::kAccentTeal);
                }

                if (idx < kKeybindCount) {
                    const auto& kr = keybindRows()[idx];
                    const DWORD vk = c.*(kr.field);
                    const bool capturing = (rebindCap == idx);
                    const std::string keyLbl = capturing ? std::string(tr(Str::KbPressKey))
                                                         : ("[ " + OStimConfig::vkToShortLabel(vk) + " ]");
                    const float valEstW = static_cast<float>(utf8DisplayCols(keyLbl.c_str())) * iconWidthForHeight(0.0124f) * 0.60f;
                    const size_t maxLbl = maxCharsForWidth(w - 0.036f - valEstW, 0.0130f, 10);
                    const auto lblLines = wrapUtf8Lines(tr(kr.labelId), maxLbl);
                    drawWrappedLines(lblLines, x + 0.014f, ry + (lblLines.size() > 1 ? 0.002f : 0.008f),
                                     0.0130f, 0.0145f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
                    drawText(keyLbl.c_str(), x + w - 0.014f, ry + 0.0085f, 0.0124f,
                             capturing ? col::kAccentAmber : (sel ? col::kTextPrimary : col::kAccentTeal), 2);
                } else if (idx == kKeybindInstantInviteRow) {
                    char valBuf[64];
                    std::snprintf(valBuf, sizeof(valBuf), "◄ %s ►",
                                  native_prompt::presetLabel(c.instantInvitePromptAction));
                    const float valEstW = static_cast<float>(utf8DisplayCols(valBuf)) * iconWidthForHeight(0.0118f) * 0.60f;
                    const size_t maxLbl = maxCharsForWidth(w - 0.036f - valEstW, 0.0128f, 10);
                    const auto lblLines = wrapUtf8Lines(tr(Str::SetInstantInvitePromptAction), maxLbl);
                    drawWrappedLines(lblLines, x + 0.014f, ry + (lblLines.size() > 1 ? 0.002f : 0.008f),
                                     0.0128f, 0.0145f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
                    drawText(valBuf, x + w - 0.014f, ry + 0.0085f, 0.0118f,
                             sel ? col::kTextPrimary : (c.showInstantInvitePrompt ? col::kAccentTeal : col::kTextDim), 2);
                } else {
                    const bool armed = isConfirmActive(resetConfirmMs, nowMs);
                    drawText(tr(Str::KbResetDefaults), x + 0.014f, ry + 0.008f, 0.0130f,
                             armed ? col::kAccentRed : (sel ? col::kTextPrimary : col::kTextSecondary), 0);
                    drawText(armed ? tr(Str::ConfirmEnterAgain) : "[Enter]",
                             x + w - 0.014f, ry + 0.0085f, 0.0120f,
                             armed ? col::kAccentRed : col::kAccentAmber, 2);
                }
            }

            drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, totalRows);

            const float fy = y + h - footerH;
            drawRect(x, fy, w, footerH, col::kFooterBg);
            const char* footer = (rebindCap >= 0) ? tr(Str::KbFooterCapture) : tr(Str::SettingsDetailSubTabFooter);
            drawText(footer, x + 0.010f, fy + 0.007f, 0.0104f,
                     (rebindCap >= 0) ? col::kAccentAmber : col::kTextDim, 0);
            return;
        }

        auto boolTxt = [](bool v) { return i18n::tr(v ? i18n::Str::On : i18n::Str::Off); };
        auto boolCol = [](bool v) { return v ? col::kAccentGreen : col::kTextDim; };

        for (int vi = 0; vi < visible; ++vi) {
            const int idx = scroll + vi;
            if (idx >= itemCount) break;
            const float ry = listY + static_cast<float>(vi) * rowH;
            const bool sel = (idx == cursor);

            if (sel) {
                drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f, 0x14B8A638u);
                drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, col::kAccentTeal);
            }

            const SettingItemDesc& desc = items[idx];
            char val[72] = {};
            uint32_t vc = col::kAccentTeal;

            if (desc.kind == SettingKind::Language) {
                i18n::formatLanguageSettingValue(c.language, val, sizeof(val));
                vc = col::kAccentPink;
            } else if (desc.kind == SettingKind::VsuMode && desc.iField != nullptr) {
                const int mv = std::clamp(c.*(desc.iField), 0, 2);
                const char* mTxt = (mv == 1) ? tr(Str::VsuStaged)
                                 : (mv == 2) ? tr(Str::VsuBottomOnly)
                                             : tr(Str::VsuOff);
                std::snprintf(val, sizeof(val), "◄ %s ►", mTxt);
                vc = (mv == 0) ? col::kTextDim : col::kAccentPink;
            } else if (desc.kind == SettingKind::KeyHintsMode && desc.iField != nullptr) {
                const int mv = std::clamp(c.*(desc.iField), 0, 2);
                const char* mTxt = (mv == 0) ? tr(Str::Off)
                                 : (mv == 2) ? tr(Str::HintsFull)
                                             : tr(Str::HintsCompact);
                std::snprintf(val, sizeof(val), "◄ %s ►", mTxt);
                vc = (mv == 0) ? col::kTextDim : ((mv == 1) ? col::kAccentGreen : col::kAccentTeal);
            } else if (desc.kind == SettingKind::LightMode && desc.iField != nullptr) {
                const int mv = std::clamp(c.*(desc.iField), 0, 2);
                std::snprintf(val, sizeof(val), "◄ %s ►", lightModeLabel(mv));
                vc = (mv == 0) ? col::kTextDim : col::kAccentGreen;
            } else if (desc.kind == SettingKind::LightPreset && desc.iField != nullptr) {
                const int mv = std::clamp(c.*(desc.iField), 0, 4);
                std::snprintf(val, sizeof(val), "◄ %s ►", lightPresetLabel(mv));
                vc = col::kAccentAmber;
            } else if (desc.kind == SettingKind::SweatStyle && desc.iField != nullptr) {
                const int mv = std::clamp(c.*(desc.iField), 0, 1);
                const char* mTxt = (mv == 1) ? tr(Str::SweatStyleGlossy) : tr(Str::SweatStyleClassic);
                std::snprintf(val, sizeof(val), "◄ %s ►", mTxt);
                vc = (mv == 1) ? col::kAccentTeal : col::kAccentGreen;
            } else if (desc.kind == SettingKind::IntAutoCount && desc.iField != nullptr) {
                const int iv = std::clamp(c.*(desc.iField),
                                          static_cast<int>(std::lround(desc.minVal)),
                                          static_cast<int>(std::lround(desc.maxVal)));
                if (iv <= 0) {
                    std::snprintf(val, sizeof(val), "◄ %s ►", tr(Str::LangAuto));
                    vc = col::kAccentTeal;
                } else {
                    std::snprintf(val, sizeof(val), "◄ %d ►", iv);
                    vc = col::kAccentPink;
                }
            } else if (desc.kind == SettingKind::VoicePackFemale || desc.kind == SettingKind::VoicePackMale) {
                const bool isFem = (desc.kind == SettingKind::VoicePackFemale);
                const auto& opts = isFem ? st.voicePacksFemale : st.voicePacksMale;
                const std::string& curPack = isFem ? c.voicePackFemale : c.voicePackMale;
                if (opts.size() <= 1) {
                    std::snprintf(val, sizeof(val), "%s", tr(Str::VoiceDefaultNoPacks));
                    vc = col::kTextDim;
                } else {
                    std::string disp = curPack.empty() ? "default" : curPack;
                    if (_stricmp(disp.c_str(), "default") == 0) {
                        disp = tr(Str::VoiceDefault);
                        vc = col::kAccentTeal;
                    } else if (_stricmp(disp.c_str(), "random") == 0) {
                        disp = tr(Str::VoiceRandom);
                        vc = col::kAccentAmber;
                    } else {
                        vc = col::kAccentPink;
                    }
                    std::snprintf(val, sizeof(val), "◄ %s ►", disp.c_str());
                }
            } else if (desc.kind == SettingKind::GamepadMenuChord && desc.iField != nullptr) {
                const int iv = std::clamp(c.*(desc.iField), 0, gamepad::kChordCount - 1);
                std::snprintf(val, sizeof(val), "◄ %s ►", gamepad::menuChordLabel(iv));
                vc = col::kAccentPink;
            } else if (desc.kind == SettingKind::GamepadEndScene && desc.iField != nullptr) {
                const int iv = std::clamp(c.*(desc.iField), 0, gamepad::kEndBindCount - 1);
                const char* lbl = (iv == gamepad::kEndDisabled) ? tr(Str::Off) : gamepad::endSceneBindLabel(iv);
                std::snprintf(val, sizeof(val), "◄ %s ►", lbl);
                vc = (iv == gamepad::kEndDisabled) ? col::kTextDim : col::kAccentAmber;
            } else if (desc.kind == SettingKind::GamepadSpeedBind && desc.iField != nullptr) {
                const int iv = std::clamp(c.*(desc.iField), 0, gamepad::kSpeedPresetCount - 1);
                const char* lbl = (iv == gamepad::kSpeedOff) ? tr(Str::Off) : gamepad::speedBindLabel(iv);
                std::snprintf(val, sizeof(val), "◄ %s ►", lbl);
                vc = (iv == gamepad::kSpeedOff) ? col::kTextDim : col::kAccentTeal;
            } else if (desc.kind == SettingKind::GamepadActionBind && desc.iField != nullptr) {
                const int iv = std::clamp(c.*(desc.iField), 0, gamepad::kBindCount - 1);
                const char* lbl = (iv == gamepad::kBindNone) ? tr(Str::Off) : gamepad::actionBindLabel(iv);
                std::snprintf(val, sizeof(val), "◄ %s ►", lbl);
                vc = (iv == gamepad::kBindNone) ? col::kTextDim : col::kAccentTeal;
            } else if (desc.kind == SettingKind::GamepadQuickAlign && desc.iField != nullptr) {
                const int iv = std::clamp(c.*(desc.iField), 0, gamepad::kQuickAlignCount - 1);
                const char* lbl = (iv == gamepad::kQuickAlignOff) ? tr(Str::Off) : gamepad::quickAlignModeLabel(iv);
                std::snprintf(val, sizeof(val), "◄ %s ►", lbl);
                vc = (iv == gamepad::kQuickAlignOff) ? col::kTextDim : col::kAccentPink;
            } else if (desc.kind == SettingKind::NativePromptAction && desc.iField != nullptr) {
                const int iv = native_prompt::clampPresetIndex(c.*(desc.iField));
                std::snprintf(val, sizeof(val), "◄ %s ►", native_prompt::presetLabel(iv));
                vc = c.showInstantInvitePrompt ? col::kAccentTeal : col::kTextDim;
            } else if (desc.kind == SettingKind::Bool && desc.bField != nullptr) {
                const bool bv = c.*(desc.bField);
                std::snprintf(val, sizeof(val), "%s", boolTxt(bv));
                vc = boolCol(bv);
            } else if (desc.fField != nullptr) {
                const float fv = c.*(desc.fField);
                switch (desc.kind) {
                    case SettingKind::FloatPct:
                        std::snprintf(val, sizeof(val), "◄ %d%% ►", static_cast<int>(std::lround(fv * 100.0f)));
                        break;
                    case SettingKind::FloatRawPct:
                        std::snprintf(val, sizeof(val), "◄ %.0f%% ►", fv);
                        break;
                    case SettingKind::FloatMult:
                        if (std::fabs(fv * 10.0f - std::round(fv * 10.0f)) > 0.05f) {
                            std::snprintf(val, sizeof(val), "◄ %.2fx ►", fv);
                        } else {
                            std::snprintf(val, sizeof(val), "◄ %.1fx ►", fv);
                        }
                        break;
                    case SettingKind::FloatSec:
                        std::snprintf(val, sizeof(val), "◄ %.1f%s ►", fv, tr(Str::UnitSec));
                        break;
                    case SettingKind::FloatSecOrNever:
                        if (fv <= 0.5f) {
                            std::snprintf(val, sizeof(val), "◄ %s ►", tr(Str::ValNever));
                            vc = col::kAccentGreen;
                        } else if (fv >= 600.0f) {
                            std::snprintf(val, sizeof(val), "◄ %.0f%s (%dm) ►",
                                          fv, tr(Str::UnitSec), static_cast<int>(std::lround(fv / 60.0f)));
                        } else {
                            std::snprintf(val, sizeof(val), "◄ %.0f%s ►", fv, tr(Str::UnitSec));
                        }
                        break;
                    case SettingKind::FloatMeters:
                        if (desc.step < 1.0f) {
                            std::snprintf(val, sizeof(val), "◄ %.1f%s ►", fv, tr(Str::UnitMeters));
                        } else {
                            std::snprintf(val, sizeof(val), "◄ %.0f%s ►", fv, tr(Str::UnitMeters));
                        }
                        break;
                    case SettingKind::FloatSpeed:
                        std::snprintf(val, sizeof(val), "◄ %.1f %s ►", fv, tr(Str::UnitMetersPerSec));
                        break;
                    case SettingKind::FloatDeg:
                        std::snprintf(val, sizeof(val), "◄ %.0f° ►", fv);
                        break;
                    case SettingKind::FloatRate:
                        std::snprintf(val, sizeof(val), "◄ %.2f%s ►", fv, tr(Str::UnitPerSec));
                        break;
                    default:
                        std::snprintf(val, sizeof(val), "◄ %.2f ►", fv);
                        break;
                }
            }

            const float valEstW = static_cast<float>(utf8DisplayCols(val)) * iconWidthForHeight(0.0124f) * 0.58f;
            const size_t maxLbl = maxCharsForWidth(w - 0.036f - valEstW, 0.0130f, 10);
            const auto lblLines = wrapUtf8Lines(tr(desc.labelId), maxLbl);
            drawWrappedLines(lblLines, x + 0.014f, ry + (lblLines.size() > 1 ? 0.002f : 0.008f),
                             0.0130f, 0.0145f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
            drawText(val, x + w - 0.014f, ry + 0.0085f, 0.0124f, vc, 2);
        }

        drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, itemCount);

        // Dynamic multi-line description box (wraps until ALL text is shown, zero ellipsis)
        const float dy = y + h - footerH - descH;
        drawRect(x, dy, w, descH, 0x0F172AE6u);
        drawRect(x, dy, w, 0.0014f, col::kSeparator);
        if (!descLines.empty()) {
            drawWrappedLines(descLines, x + 0.010f, dy + 0.0075f, 0.0104f, descLineStep,
                             col::kTextSecondary, 0);
        }

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(nSub > 1 ? Str::SettingsDetailSubTabFooter : Str::SettingsDetailFooter),
                 x + 0.010f, fy + 0.007f, 0.0104f, col::kTextDim, 0);
    }

    // 8. APPEARANCE_MENU (Unified 3-Tab Customizer: Anatomy | Body Morphs | Presets)
    void drawAppearanceMenu(const UiViewState& st, int cursor, int scroll,
                            int tab, int morphGroup, int targetIdx, int presetIdx,
                            ULONGLONG delConfirmMs, ULONGLONG morphResetConfirmMs, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;

        const int  safeTab     = std::clamp(tab, 0, 2);
        const bool inScene     = st.sceneActive && !st.actors.empty();
        const int  targetCount = inScene ? static_cast<int>(st.actors.size()) : 2;
        const int  safeTarget  = std::clamp(targetIdx, 0, std::max(0, targetCount - 1));

        const float x           = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w           = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float tabsH   = 0.030f;
        constexpr float rowH    = 0.032f;
        constexpr float footerH = 0.030f;

        const uint32_t tabAccents[3] = {col::kAccentPink, col::kAccentPurple, col::kAccentTeal};
        const uint32_t tabBgs[3]     = {col::kTabActiveBg, 0xA855F750u, 0x14B8A650u};
        const uint32_t accent        = tabAccents[safeTab];
        const uint32_t selBg         = (safeTab == 1) ? 0xA855F738u : ((safeTab == 2) ? 0x14B8A638u : col::kAccentPinkSoft);

        auto drawTabBar = [&](float hdrH) {
            const float ty = y + hdrH + 0.004f;
            const float tw = (w - 0.016f) / 3.0f;
            const char* tNames[3] = {tr(Str::AppTabAnatomy), tr(Str::AppTabMorphs), tr(Str::AppTabPresets)};
            for (int t = 0; t < 3; ++t) {
                const bool active = (t == safeTab);
                const float tx = x + 0.008f + static_cast<float>(t) * tw;
                drawRect(tx + 0.001f, ty, tw - 0.002f, tabsH - 0.006f, active ? tabBgs[t] : col::kTabInactiveBg);
                if (active) {
                    drawRect(tx + 0.001f, ty + tabsH - 0.0085f, tw - 0.002f, 0.0025f, tabAccents[t]);
                }
                drawText(tNames[t], tx + tw * 0.5f, ty + 0.0050f, 0.0110f,
                         active ? col::kTextPrimary : col::kTextSecondary, 1);
            }
        };

        // ---- Tab 1: Body Morphs (Grouped, 37 channels in 7 clean groups — zero scrolling!) ----
        if (safeTab == 1) {
            const int safeGrp = std::clamp(morphGroup, 0, kBodyMorphGroupCount - 1);
            const BodyMorphGroupDef& grp = kBodyMorphGroups[safeGrp];
            const int resetRow  = 2 + grp.count;
            const int totalRows = resetRow + 1;
            clampScroll(cursor, scroll, totalRows);

            float morphs[kBodyMorphChannelCount] = {};
            std::string targetLabel;
            uint32_t targetCol = col::kAccentPurple;
            if (inScene) {
                const int mTarget = std::clamp(targetIdx, 0, static_cast<int>(st.actors.size()) - 1);
                const ActorHudView& a = st.actors[static_cast<size_t>(mTarget)];
                std::memcpy(morphs, a.bodyMorphs, sizeof(morphs));
                char tbuf[128];
                const std::string fallbackNm = std::string(tr(Str::ActorLabel)) + " " + std::to_string(mTarget + 1);
                std::snprintf(tbuf, sizeof(tbuf), "[%d/%zu] %s",
                              mTarget + 1, st.actors.size(),
                              (a.label.empty() ? fallbackNm : a.label).c_str());
                targetLabel = tbuf;
                targetCol = a.isFemale ? col::kAccentPink : col::kAccentBlue;
            } else {
                std::memcpy(morphs, st.playerBodyMorphs, sizeof(morphs));
                targetLabel = tr(Str::PlayerLabel);
                targetCol   = col::kAccentTeal;
            }

            const int visible = std::min(totalRows, kMaxVisibleRows);
            constexpr float sepGap = 0.008f;
            const float listH = static_cast<float>(visible) * rowH + sepGap * 2.0f + 0.010f;
            char sub[192];
            std::snprintf(sub, sizeof(sub), "%s  •  %s (%d/%d)",
                          targetLabel.c_str(), tr(grp.nameId), safeGrp + 1, kBodyMorphGroupCount);
            const float dynHeaderH = measurePanelHeaderHeight(w, headerH, tr(Str::AppTitle), sub);
            const float h          = dynHeaderH + tabsH + listH + footerH;

            drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
            drawPanelHeader(x, y, w, dynHeaderH, tr(Str::AppTitle), sub, accent);
            drawTabBar(dynHeaderH);

            const BodyMorphRowDesc* allCh = bodyMorphChannels();
            const float listY = y + dynHeaderH + tabsH + 0.004f;
            float sepOff = 0.0f;
            for (int vi = 0; vi < visible; ++vi) {
                const int idx = scroll + vi;
                if (idx >= totalRows) break;
                if (idx == 2 || idx == resetRow) {
                    sepOff += sepGap;
                    const float sepY = listY + static_cast<float>(vi) * rowH + sepOff - sepGap * 0.5f - 0.0007f;
                    drawRect(x + 0.010f, sepY, w - 0.020f, 0.0014f, col::kSeparator);
                }
                const float ry = listY + static_cast<float>(vi) * rowH + sepOff;
                const bool sel = (idx == cursor);
                if (sel) {
                    drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f, selBg);
                    drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, accent);
                }

                const char* lbl = "";
                char val[96] = {};
                uint32_t lblCol = sel ? col::kTextPrimary : col::kTextSecondary;
                uint32_t valCol = col::kTextSecondary;

                if (idx == 0) {
                    lbl = tr(Str::AppRowActor);
                    if (inScene && st.actors.size() > 1) {
                        std::snprintf(val, sizeof(val), "◄ %s ►", targetLabel.c_str());
                    } else {
                        std::snprintf(val, sizeof(val), "%s", targetLabel.c_str());
                    }
                    valCol = targetCol;
                } else if (idx == 1) {
                    lbl = tr(Str::AppMorphGroupLabel);
                    std::snprintf(val, sizeof(val), "◄ %s (%d) ►", tr(grp.nameId), grp.count);
                    valCol = col::kAccentPurple;
                } else if (idx == resetRow) {
                    const bool armed = isConfirmActive(morphResetConfirmMs, nowMs);
                    lbl = tr(Str::AppMorphResetAll);
                    std::snprintf(val, sizeof(val), "%s", armed ? tr(Str::ConfirmEnterAgain) : "[Enter]");
                    lblCol = armed ? col::kAccentRed : lblCol;
                    valCol = armed ? col::kAccentRed : col::kAccentAmber;
                } else {
                    const BodyMorphRowDesc& desc = allCh[grp.startIdx + (idx - 2)];
                    lbl = tr(desc.labelId);
                    const int pct = static_cast<int>(std::lround(morphs[desc.channelIdx] * 100.0f));
                    if (pct > 0) {
                        std::snprintf(val, sizeof(val), "◄ +%d%% ►", pct);
                        valCol = col::kAccentPink;
                    } else if (pct < 0) {
                        std::snprintf(val, sizeof(val), "◄ %d%% ►", pct);
                        valCol = col::kAccentBlue;
                    } else {
                        std::snprintf(val, sizeof(val), "◄ 0%% ►");
                        valCol = col::kTextDim;
                    }
                }

                const float valEstW = static_cast<float>(utf8DisplayCols(val)) * iconWidthForHeight(0.0122f) * 0.58f;
                const size_t maxLbl = maxCharsForWidth(w - 0.036f - valEstW, 0.0128f, 10);
                const auto lblLines = wrapUtf8Lines(lbl, maxLbl);
                drawWrappedLines(lblLines, x + 0.014f, ry + (lblLines.size() > 1 ? 0.002f : 0.0075f),
                                 0.0128f, 0.0145f, lblCol, 0);
                drawText(val, x + w - 0.014f, ry + 0.0080f, 0.0122f, valCol, 2);
            }

            drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, totalRows);

            const float fy = y + h - footerH;
            drawRect(x, fy, w, footerH, col::kFooterBg);
            drawText(tr(Str::AppMorphFooter), x + 0.010f, fy + 0.007f, 0.0100f, col::kTextDim, 0);
            return;
        }

        // ---- Tab 0 (Anatomy) & Tab 2 (Presets) ----
        bool             isFemale    = true;
        bool             isPlayer    = false;
        bool             isDressed   = false;
        bool             hasApplyAll = false;
        FemaleAppearance femApp{};
        MaleAppearance   maleApp{};
        std::string      targetLabel;

        if (inScene) {
            const ActorHudView& a = st.actors[static_cast<size_t>(safeTarget)];
            isFemale    = a.isFemale;
            isPlayer    = a.isPlayer;
            isDressed   = !a.isUndressed;
            hasApplyAll = (countSameGenderActors(st, isFemale) >= 2);
            femApp      = a.femaleApp;
            maleApp     = a.maleApp;

            char tbuf[128];
            const std::string fallbackNm = std::string(tr(Str::ActorLabel)) + " " + std::to_string(safeTarget + 1);
            std::snprintf(tbuf, sizeof(tbuf), "[%d/%d] %s",
                          safeTarget + 1, targetCount,
                          (a.label.empty() ? fallbackNm : a.label).c_str());
            targetLabel = tbuf;
        } else {
            isFemale    = (safeTarget == 0);
            femApp      = st.defaultFemale;
            maleApp     = st.defaultMale;
            targetLabel = tr(isFemale ? Str::AppTargetFemale : Str::AppTargetMale);
        }

        const int nPresets = static_cast<int>(st.appearancePresets.size());
        const int safePreset = (nPresets > 0) ? std::clamp(presetIdx, 0, nPresets - 1) : 0;
        const AppearancePreset* curPreset = (nPresets > 0) ? &st.appearancePresets[static_cast<size_t>(safePreset)] : nullptr;
        const bool isCustomPreset = (curPreset != nullptr && !curPreset->builtin);

        AppRowKind rows[10];
        const int totalRows = (safeTab == 0)
            ? buildAppearanceAnatomyRows(isFemale, hasApplyAll, rows)
            : buildAppearancePresetRows(nPresets > 0, isCustomPreset, rows);
        clampScroll(cursor, scroll, totalRows);

        auto boolTxt = [](bool v) { return i18n::tr(v ? i18n::Str::On : i18n::Str::Off); };
        auto boolCol = [](bool v) { return v ? col::kAccentGreen : col::kTextDim; };

        // Precompute wrapped description + note lines so the box expands dynamically (zero ellipsis).
        const AppRowKind curRow = (cursor >= 0 && cursor < totalRows) ? rows[cursor] : AppRowKind::Actor;
        char descLine1[320] = {};
        if ((curRow == AppRowKind::Preset || curRow == AppRowKind::ApplyPreset) && curPreset != nullptr) {
            std::snprintf(descLine1, sizeof(descLine1), "%s: %s %s, %s | %s: %s, %s",
                          tr(Str::GenderShortF),
                          tr(Str::AppRowNipples), boolTxt(curPreset->female.nipples),
                          pubicStyleLabel(true, curPreset->female.pubicStyle),
                          tr(Str::GenderShortM),
                          boolTxt(curPreset->male.genitals),
                          pubicStyleLabel(false, curPreset->male.pubicStyle));
        } else {
            const char* d = "";
            switch (curRow) {
                case AppRowKind::Actor:           d = tr(Str::AppDescActor); break;
                case AppRowKind::Nipples:         d = tr(Str::AppDescNipples); break;
                case AppRowKind::Areolas:         d = tr(Str::AppDescAreolas); break;
                case AppRowKind::Genitals:        d = tr(Str::AppDescGenitals); break;
                case AppRowKind::GenitalPack:     d = tr(Str::AppDescGenitalPack); break;
                case AppRowKind::PubicHair:       d = tr(Str::AppDescPubicHair); break;
                case AppRowKind::Remember:        d = tr(Str::AppDescRemember); break;
                case AppRowKind::SaveNewPreset:   d = tr(Str::AppDescSaveNew); break;
                case AppRowKind::OverwritePreset: d = tr(Str::AppDescOverwrite); break;
                case AppRowKind::DeletePreset:    d = tr(Str::AppDescDelete); break;
                case AppRowKind::ApplyAllGender:  d = tr(isFemale ? Str::AppDescApplyAllF : Str::AppDescApplyAllM); break;
                default: break;
            }
            std::snprintf(descLine1, sizeof(descLine1), "%s", d);
        }
        const char* noteLine2 = nullptr;
        if (curRow == AppRowKind::GenitalPack && isFemale && isPlayer) {
            noteLine2 = tr(Str::AppNoteLuciaNative);
        } else if (safeTab == 2 && curPreset && curPreset->builtin && curRow == AppRowKind::Preset) {
            noteLine2 = tr(Str::AppNoteBuiltinLocked);
        } else if (inScene && isDressed) {
            noteLine2 = tr(Str::AppNoteDressed);
        }
        const size_t maxDescCols = maxCharsForWidth(w - 0.024f, 0.0108f, 20);
        const auto descLines     = wrapUtf8Lines(descLine1, maxDescCols);
        const auto noteLines     = wrapUtf8Lines(noteLine2, maxDescCols);
        const float descStep     = 0.0158f;
        const float noteStep     = 0.0152f;
        const float descBoxH     = std::max(0.044f,
            0.014f + static_cast<float>(std::max<size_t>(1u, descLines.size())) * descStep +
            (noteLines.empty() ? 0.0f : (0.004f + static_cast<float>(noteLines.size()) * noteStep)));

        const int   visible = std::min(std::max(1, totalRows), kMaxVisibleRows);
        const float listH   = static_cast<float>(visible) * rowH + 0.012f;
        const float h       = headerH + tabsH + listH + descBoxH + footerH;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, headerH, tr(Str::AppTitle),
                        tr(inScene ? Str::AppSubInScene : Str::AppSubDefault), accent);
        drawTabBar(headerH);

        const float listY = y + headerH + tabsH + 0.005f;
        for (int vi = 0; vi < visible; ++vi) {
            const int idx = scroll + vi;
            if (idx >= totalRows) break;
            const AppRowKind rk = rows[idx];
            const float ry = listY + static_cast<float>(vi) * rowH;
            const bool sel = (idx == cursor);

            if ((safeTab == 0 && (rk == AppRowKind::ApplyAllGender || (rk == AppRowKind::Remember && !hasApplyAll))) ||
                (safeTab == 2 && rk == AppRowKind::SaveNewPreset)) {
                drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            }
            if (sel) {
                drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f, selBg);
                drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, accent);
            }

            const char* lbl = "";
            char val[128] = {};
            uint32_t lblCol = sel ? col::kTextPrimary : col::kTextSecondary;
            uint32_t valCol = sel ? col::kTextPrimary : accent;

            switch (rk) {
                case AppRowKind::Actor:
                    lbl = tr(Str::AppRowActor);
                    std::snprintf(val, sizeof(val), "◄ %s ►", targetLabel.c_str());
                    valCol = isFemale ? col::kAccentPink : col::kAccentBlue;
                    break;
                case AppRowKind::Nipples:
                    lbl = tr(Str::AppRowNipples);
                    std::snprintf(val, sizeof(val), "%s", boolTxt(femApp.nipples));
                    valCol = boolCol(femApp.nipples);
                    break;
                case AppRowKind::Areolas:
                    lbl = tr(Str::AppRowAreolas);
                    std::snprintf(val, sizeof(val), "◄ %s ►", femaleAreolaLabel(femApp.areolaStyle, isPlayer));
                    valCol = col::kAccentPink;
                    break;
                case AppRowKind::Genitals: {
                    const bool gv = isFemale ? femApp.genitals : maleApp.genitals;
                    lbl = tr(Str::AppRowGenitals);
                    std::snprintf(val, sizeof(val), "%s", boolTxt(gv));
                    valCol = boolCol(gv);
                    break;
                }
                case AppRowKind::GenitalPack:
                    lbl = tr(Str::AppRowGenitalPack);
                    if (isPlayer) {
                        std::snprintf(val, sizeof(val), "%s", femalePackLabel(femApp.genitalPack, true));
                        lblCol = col::kTextDim;
                        valCol = col::kTextDim;
                    } else {
                        std::snprintf(val, sizeof(val), "◄ %s ►", femalePackLabel(femApp.genitalPack, false));
                        valCol = col::kAccentPink;
                    }
                    break;
                case AppRowKind::PubicHair: {
                    const int ps = isFemale ? femApp.pubicStyle : maleApp.pubicStyle;
                    lbl = tr(Str::AppRowPubicHair);
                    std::snprintf(val, sizeof(val), "◄ %s ►", pubicStyleLabel(isFemale, ps));
                    valCol = isFemale ? col::kAccentPink : col::kAccentBlue;
                    break;
                }
                case AppRowKind::ApplyAllGender:
                    lbl = tr(isFemale ? Str::AppRowApplyAllF : Str::AppRowApplyAllM);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = isFemale ? col::kAccentPink : col::kAccentBlue;
                    break;
                case AppRowKind::Remember:
                    lbl = tr(Str::AppRowRemember);
                    std::snprintf(val, sizeof(val), "%s", boolTxt(st.rememberAppearance));
                    valCol = boolCol(st.rememberAppearance);
                    break;
                case AppRowKind::Preset:
                    lbl = tr(Str::AppRowPreset);
                    if (curPreset) {
                        std::snprintf(val, sizeof(val), "◄ %s ►", appearancePresetLabel(*curPreset));
                        valCol = curPreset->builtin ? col::kAccentTeal : col::kAccentPurple;
                    } else {
                        std::snprintf(val, sizeof(val), "%s", tr(Str::NoPresets));
                        valCol = col::kTextDim;
                    }
                    break;
                case AppRowKind::ApplyPreset:
                    lbl = tr(Str::AppPresetApply);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentTeal;
                    break;
                case AppRowKind::SaveNewPreset:
                    lbl = tr(Str::AppRowSaveNewPreset);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentGreen;
                    break;
                case AppRowKind::OverwritePreset:
                    lbl = tr(Str::AppRowOverwritePreset);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentAmber;
                    break;
                case AppRowKind::DeletePreset: {
                    const bool armed = isConfirmActive(delConfirmMs, nowMs);
                    lbl = tr(Str::AppRowDeletePreset);
                    std::snprintf(val, sizeof(val), "%s", armed ? tr(Str::ConfirmEnterAgain) : "[Enter / Del]");
                    lblCol = armed ? col::kAccentRed : lblCol;
                    valCol = col::kAccentRed;
                    break;
                }
            }

            const float valEstW = static_cast<float>(utf8DisplayCols(val)) * iconWidthForHeight(0.0122f) * 0.58f;
            const size_t maxLbl = maxCharsForWidth(w - 0.036f - valEstW, 0.0128f, 10);
            const auto lblLines = wrapUtf8Lines(lbl, maxLbl);
            drawWrappedLines(lblLines, x + 0.014f, ry + (lblLines.size() > 1 ? 0.002f : 0.0075f),
                             0.0128f, 0.0145f, lblCol, 0);
            drawText(val, x + w - 0.014f, ry + 0.0080f, 0.0122f, valCol, 2);
        }

        drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, totalRows);

        // Dynamic multi-line description & contextual note box (wraps until ALL text is shown, zero ellipsis)
        const float descY = y + headerH + tabsH + listH;
        drawRect(x, descY, w, descBoxH, 0x11161DC8u);
        drawRect(x + 0.008f, descY, w - 0.016f, 0.0014f, col::kSeparator);
        drawWrappedLines(descLines, x + 0.012f, descY + 0.007f, 0.0108f, descStep, col::kTextPrimary, 0);
        if (!noteLines.empty()) {
            const float noteY = descY + 0.007f + static_cast<float>(std::max<size_t>(1u, descLines.size())) * descStep + 0.003f;
            drawWrappedLines(noteLines, x + 0.012f, noteY, 0.0104f, noteStep, col::kAccentAmber, 0);
        }

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(safeTab == 2 ? Str::AppPresetsFooter : Str::AppFooter),
                 x + 0.010f, fy + 0.007f, 0.0102f, col::kTextDim, 0);
    }

    // 9. ACTORS_MENU (Clean Tabbed Characters & Casts: In Scene | Saved | Casts)
    void drawActorsMenu(const UiViewState& st, int cursor, int scroll, int tab,
                        int targetIdx, int savedIdx, int castPresetIdx,
                        bool renaming, bool renamingCast, const char* renameBuf,
                        ULONGLONG delConfirmMs, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;

        const bool inScene    = st.sceneActive && !st.actors.empty();
        const int  actorCount = static_cast<int>(st.actors.size());
        const int  savedCount = static_cast<int>(st.savedChars.size());
        const int  castCount  = static_cast<int>(st.castPresets.size());
        const int  safeTarget = (actorCount > 0) ? std::clamp(targetIdx, 0, actorCount - 1) : 0;
        const int  safeSaved  = (savedCount > 0) ? std::clamp(savedIdx, 0, savedCount - 1) : 0;
        const int  safeCast   = (castCount > 0)  ? std::clamp(castPresetIdx, 0, castCount - 1) : 0;

        const int tabCount   = inScene ? 3 : 2;
        const int safeTab    = std::clamp(tab, 0, tabCount - 1);
        const int logicalTab = inScene ? safeTab : (safeTab + 1);  // 0=InScene, 1=Saved, 2=Casts

        const bool selIsMale = inScene && safeTarget >= 0 && safeTarget < actorCount &&
                               !st.actors[static_cast<size_t>(safeTarget)].isFemale;
        ActorsRowKind rows[10];
        const int totalRows = buildActorsTabRows(logicalTab, inScene, actorCount,
                                                 st.playerHiddenForScene, selIsMale,
                                                 savedCount, castCount, rows);
        clampScroll(cursor, scroll, totalRows);

        const float x            = panelWidth(kPanelXBase);
        constexpr float y        = kPanelY;
        const float w            = panelWidth(kPanelWStandard);
        constexpr float headerH  = kHeaderHStd;
        constexpr float tabsH    = 0.030f;
        constexpr float rowH     = 0.032f;
        constexpr float footerH  = 0.030f;

        const bool showEmptySaved = (logicalTab == 1 && savedCount == 0);
        const bool showEmptyCasts = (logicalTab == 2 && castCount == 0);

        // Precompute wrapped empty hint and description lines so the panel height grows cleanly (zero ellipsis).
        const char* emptyMsg = showEmptySaved ? tr(Str::ActorsEmptySavedHint)
                             : (showEmptyCasts ? tr(Str::ActorsEmptyCastsHint) : nullptr);
        const auto emptyLines = wrapUtf8Lines(emptyMsg, maxCharsForWidth(w - 0.028f, 0.0110f, 18));
        const float emptyH    = emptyLines.empty() ? 0.0f
                                                   : (0.010f + static_cast<float>(emptyLines.size()) * 0.0160f);

        const char* desc1 = "";
        if (renaming) {
            desc1 = tr(Str::ActorsRenamePrompt);
        } else if (totalRows == 0) {
            desc1 = showEmptySaved ? tr(Str::ActorsEmptySavedHint) : tr(Str::ActorsEmptyCastsHint);
        } else {
            const ActorsRowKind curRow = rows[std::clamp(cursor, 0, totalRows - 1)];
            switch (curRow) {
                case ActorsRowKind::SceneChar:       desc1 = tr(Str::ActorsDescSceneChar); break;
                case ActorsRowKind::ActorVoiceVol:   desc1 = tr(Str::ActorsDescVoiceVol); break;
                case ActorsRowKind::ActorErection:   desc1 = tr(Str::ActorsDescErection); break;
                case ActorsRowKind::ActorPenisLength:desc1 = tr(Str::ActorsDescPenisLen); break;
                case ActorsRowKind::ActorPenisGirth: desc1 = tr(Str::ActorsDescPenisGirth); break;
                case ActorsRowKind::Save1to1:        desc1 = tr(Str::ActorsDescSave1to1); break;
                case ActorsRowKind::SavePlayer1to1:  desc1 = tr(Str::ActorsDescSavePlayer1to1); break;
                case ActorsRowKind::RemoveFromScene: desc1 = tr(Str::ActorsDescRemoveFromScene); break;
                case ActorsRowKind::ReturnPlayer:    desc1 = tr(Str::ActorsDescReturnPlayer); break;
                case ActorsRowKind::SavedChar:       desc1 = tr(Str::ActorsDescSavedChar); break;
                case ActorsRowKind::ReplaceSelected: desc1 = tr(Str::ActorsDescReplaceSelected); break;
                case ActorsRowKind::AddToScene:      desc1 = tr(Str::ActorsDescAddToScene); break;
                case ActorsRowKind::ToggleSavedGender: desc1 = tr(Str::ActorsDescGender); break;
                case ActorsRowKind::RenameSaved:     desc1 = tr(Str::ActorsDescRenameSaved); break;
                case ActorsRowKind::DeleteSaved:     desc1 = tr(Str::ActorsDescDeleteSaved); break;
                case ActorsRowKind::SaveCastPreset:  desc1 = tr(Str::ActorsDescSaveCast); break;
                case ActorsRowKind::CastPreset:
                    if (castCount > 0 && !st.castPresets[static_cast<size_t>(safeCast)].actorsDesc.empty()) {
                        desc1 = st.castPresets[static_cast<size_t>(safeCast)].actorsDesc.c_str();
                    } else {
                        desc1 = tr(Str::ActorsDescCastPreset);
                    }
                    break;
                case ActorsRowKind::ApplyCastPreset: desc1 = tr(Str::ActorsDescLoadCast); break;
                case ActorsRowKind::StartCastPreset: desc1 = tr(Str::ActorsDescStartCast); break;
                case ActorsRowKind::RenameCastPreset:desc1 = tr(Str::ActorsDescRenameCast); break;
                case ActorsRowKind::DeleteCastPreset:desc1 = tr(Str::ActorsDescDeleteCast); break;
            }
        }
        const size_t maxDescCols = maxCharsForWidth(w - 0.024f, 0.0108f, 20);
        const auto descLines     = wrapUtf8Lines(desc1, maxDescCols);
        const float descStep     = 0.0160f;
        const float descBoxH     = std::max(0.038f,
            0.016f + static_cast<float>(std::max<size_t>(1u, descLines.size())) * descStep);

        const int  visible = std::min(std::max(0, totalRows), kMaxVisibleRows);
        const float listH  = static_cast<float>(std::max(emptyLines.empty() ? 1 : 0, visible)) * rowH + emptyH + 0.012f;
        const float h      = headerH + tabsH + listH + descBoxH + footerH;

        const uint32_t accent = (logicalTab == 2) ? col::kAccentPurple : ((logicalTab == 1) ? col::kAccentTeal : col::kAccentPink);
        const uint32_t selBg  = (logicalTab == 2) ? 0xA855F738u : ((logicalTab == 1) ? 0x14B8A638u : col::kAccentPinkSoft);

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);

        char sub[160];
        if (inScene) {
            std::snprintf(sub, sizeof(sub), tr(Str::ActorsSubInSceneFmt), actorCount, savedCount);
        } else {
            std::snprintf(sub, sizeof(sub), tr(Str::ActorsSubIdleFmt), savedCount);
        }
        drawPanelHeader(x, y, w, headerH,
                        tr(inScene ? Str::ActorsTitleInScene : Str::ActorsTitleSaved),
                        sub, accent);

        // Clean 2- or 3-Tab Bar (Q/E)
        const float ty = y + headerH + 0.004f;
        const float tw = (w - 0.016f) / static_cast<float>(tabCount);
        for (int t = 0; t < tabCount; ++t) {
            const int lTab = inScene ? t : (t + 1);
            const bool active = (t == safeTab);
            const float tx = x + 0.008f + static_cast<float>(t) * tw;
            const uint32_t tAccent = (lTab == 2) ? col::kAccentPurple : ((lTab == 1) ? col::kAccentTeal : col::kAccentPink);
            const uint32_t tBg     = active ? ((lTab == 2) ? 0xA855F750u : ((lTab == 1) ? 0x14B8A650u : col::kTabActiveBg))
                                            : col::kTabInactiveBg;
            drawRect(tx + 0.001f, ty, tw - 0.002f, tabsH - 0.006f, tBg);
            if (active) {
                drawRect(tx + 0.001f, ty + tabsH - 0.0085f, tw - 0.002f, 0.0025f, tAccent);
            }
            const char* tName = (lTab == 0) ? tr(Str::ActorsTabInScene)
                              : (lTab == 1) ? tr(Str::ActorsTabSaved)
                                            : tr(Str::ActorsTabCasts);
            drawText(tName, tx + tw * 0.5f, ty + 0.0050f, 0.0110f,
                     active ? col::kTextPrimary : col::kTextSecondary, 1);
        }

        const float listY = y + headerH + tabsH + 0.005f;
        for (int vi = 0; vi < visible; ++vi) {
            const int idx = scroll + vi;
            if (idx >= totalRows) break;
            const ActorsRowKind rk = rows[idx];
            const float ry = listY + static_cast<float>(vi) * rowH;
            const bool sel = (idx == cursor);

            if ((idx > 0) && (rk == ActorsRowKind::Save1to1 || rk == ActorsRowKind::SavedChar ||
                              rk == ActorsRowKind::CastPreset || rk == ActorsRowKind::RenameSaved ||
                              rk == ActorsRowKind::RenameCastPreset)) {
                drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            }
            if (sel) {
                drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f, selBg);
                drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, accent);
            }

            char lblBuf[128] = {};
            const char* lbl = lblBuf;
            char val[160] = {};
            uint32_t lblCol = sel ? col::kTextPrimary : col::kTextSecondary;
            uint32_t valCol = sel ? col::kTextPrimary : accent;

            switch (rk) {
                case ActorsRowKind::SceneChar: {
                    lbl = tr(Str::ActorsRowSceneChar);
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeTarget)];
                    const std::string fallbackNm = std::string(tr(Str::ActorLabel)) + " " + std::to_string(safeTarget + 1);
                    const std::string& nm = a.label.empty() ? fallbackNm : a.label;
                    std::snprintf(val, sizeof(val), "◄ [%d/%d] %s ►", safeTarget + 1, actorCount, nm.c_str());
                    valCol = a.isFemale ? col::kAccentPink : col::kAccentBlue;
                    break;
                }
                case ActorsRowKind::ActorVoiceVol: {
                    lbl = tr(Str::ActorsRowVoiceVol);
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeTarget)];
                    const float globalVol = a.isFemale ? st.settings.femaleVoiceVolume : st.settings.maleVoiceVolume;
                    if (a.voiceVolumeOverride < 0.0f) {
                        const int gPct = static_cast<int>(std::lround(std::clamp(globalVol, 0.0f, 1.0f) * 100.0f));
                        std::snprintf(val, sizeof(val), tr(Str::ActorsVoiceDefaultFmt), gPct);
                        valCol = col::kAccentTeal;
                    } else if (a.voiceVolumeOverride <= 0.001f) {
                        std::snprintf(val, sizeof(val), "%s", tr(Str::ActorsVoiceMuted));
                        valCol = col::kAccentRed;
                    } else {
                        const int cPct = static_cast<int>(std::lround(std::clamp(a.voiceVolumeOverride, 0.0f, 1.0f) * 100.0f));
                        std::snprintf(val, sizeof(val), tr(Str::ActorsVoiceCustomFmt), cPct);
                        valCol = col::kAccentAmber;
                    }
                    break;
                }
                case ActorsRowKind::ActorErection: {
                    lbl = tr(Str::ActorsRowErection);
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeTarget)];
                    if (a.erectionOverride == 1) {
                        std::snprintf(val, sizeof(val), "%s", tr(Str::ActorsErectOn));
                        valCol = col::kAccentPink;
                    } else if (a.erectionOverride == 2) {
                        std::snprintf(val, sizeof(val), "%s", tr(Str::ActorsErectOff));
                        valCol = col::kAccentAmber;
                    } else {
                        std::snprintf(val, sizeof(val), "%s", tr(Str::ActorsErectAuto));
                        valCol = col::kAccentTeal;
                    }
                    break;
                }
                case ActorsRowKind::ActorPenisLength: {
                    lbl = tr(Str::ActorsRowPenisLen);
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeTarget)];
                    if (a.penisLengthOverride < 0.0f) {
                        std::snprintf(val, sizeof(val), tr(Str::ActorsPenisGlobalFmt), st.settings.penisLengthScale);
                        valCol = col::kAccentTeal;
                    } else {
                        std::snprintf(val, sizeof(val), tr(Str::ActorsPenisCustomFmt), a.penisLengthOverride);
                        valCol = col::kAccentAmber;
                    }
                    break;
                }
                case ActorsRowKind::ActorPenisGirth: {
                    lbl = tr(Str::ActorsRowPenisGirth);
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeTarget)];
                    if (a.penisGirthOverride < 0.0f) {
                        std::snprintf(val, sizeof(val), tr(Str::ActorsPenisGlobalFmt), st.settings.penisGirthScale);
                        valCol = col::kAccentTeal;
                    } else {
                        std::snprintf(val, sizeof(val), tr(Str::ActorsPenisCustomFmt), a.penisGirthOverride);
                        valCol = col::kAccentAmber;
                    }
                    break;
                }
                case ActorsRowKind::Save1to1:
                    lbl = tr(Str::ActorsRowSave1to1);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentGreen;
                    break;
                case ActorsRowKind::SavePlayer1to1:
                    lbl = tr(Str::ActorsRowSavePlayer1to1);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentGreen;
                    break;
                case ActorsRowKind::RemoveFromScene:
                    lbl = tr(Str::ActorsRowRemoveFromScene);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentRed;
                    break;
                case ActorsRowKind::ReturnPlayer:
                    lbl = tr(Str::ActorsRowReturnPlayer);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentTeal;
                    break;
                case ActorsRowKind::SavedChar: {
                    lbl = tr(Str::ActorsRowSavedChar);
                    const auto& sc = st.savedChars[static_cast<size_t>(safeSaved)];
                    std::snprintf(val, sizeof(val), "◄ [%d/%d] %s (%s) ►",
                                  safeSaved + 1, savedCount, sc.name.c_str(),
                                  tr(sc.isFemale ? Str::GenderShortF : Str::GenderShortM));
                    valCol = sc.isFemale ? col::kAccentPink : col::kAccentBlue;
                    break;
                }
                case ActorsRowKind::ReplaceSelected: {
                    const ActorHudView& target = st.actors[static_cast<size_t>(safeTarget)];
                    const std::string fallbackNm = std::string(tr(Str::ActorLabel)) + " " + std::to_string(safeTarget + 1);
                    const std::string& tNm = target.label.empty() ? fallbackNm : target.label;
                    std::snprintf(lblBuf, sizeof(lblBuf), tr(Str::ActorsReplaceTargetFmt), tNm.c_str());
                    if (actorCount > 1) {
                        std::snprintf(val, sizeof(val), "◄ [%d/%d] ► [Enter]", safeTarget + 1, actorCount);
                    } else {
                        std::snprintf(val, sizeof(val), "[Enter]");
                    }
                    valCol = col::kAccentBlue;
                    break;
                }
                case ActorsRowKind::AddToScene:
                    lbl = tr(Str::ActorsRowAddToScene);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentPurple;
                    break;
                case ActorsRowKind::ToggleSavedGender: {
                    lbl = tr(Str::ActorsGenderRow);
                    const auto& sc = st.savedChars[static_cast<size_t>(safeSaved)];
                    std::snprintf(val, sizeof(val), "◄ %s ►",
                                  tr(sc.isFemale ? Str::GenderFemale : Str::GenderMale));
                    valCol = sc.isFemale ? col::kAccentPink : col::kAccentBlue;
                    break;
                }
                case ActorsRowKind::RenameSaved:
                    lbl = tr(Str::ActorsRowRenameSaved);
                    if (renaming && !renamingCast) {
                        const bool blink = ((nowMs / 450ULL) % 2ULL) == 0ULL;
                        std::snprintf(val, sizeof(val), "[ %s%s ]", renameBuf ? renameBuf : "", blink ? "_" : " ");
                        lblCol = col::kAccentPink;
                        valCol = col::kTextPrimary;
                    } else {
                        std::snprintf(val, sizeof(val), "[Enter]");
                        valCol = col::kAccentAmber;
                    }
                    break;
                case ActorsRowKind::DeleteSaved: {
                    const bool armed = isConfirmActive(delConfirmMs, nowMs);
                    lbl = tr(Str::ActorsRowDeleteSaved);
                    std::snprintf(val, sizeof(val), "%s", armed ? tr(Str::ConfirmEnterAgain) : "[Enter / Del]");
                    lblCol = armed ? col::kAccentRed : lblCol;
                    valCol = col::kAccentRed;
                    break;
                }
                case ActorsRowKind::SaveCastPreset:
                    lbl = tr(Str::ActorsSaveCast);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentGreen;
                    break;
                case ActorsRowKind::CastPreset: {
                    lbl = tr(Str::ActorsCastPreset);
                    const auto& cp = st.castPresets[static_cast<size_t>(safeCast)];
                    std::snprintf(val, sizeof(val), "◄ [%d/%d] %s (%dP) ►",
                                  safeCast + 1, castCount, cp.name.c_str(), cp.actorCount);
                    valCol = col::kAccentPurple;
                    break;
                }
                case ActorsRowKind::ApplyCastPreset:
                    lbl = tr(Str::ActorsLoadCast);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentTeal;
                    break;
                case ActorsRowKind::StartCastPreset:
                    lbl = tr(Str::ActorsStartCast);
                    std::snprintf(val, sizeof(val), "[Enter]");
                    valCol = col::kAccentGreen;
                    break;
                case ActorsRowKind::RenameCastPreset:
                    lbl = tr(Str::ActorsRenameCast);
                    if (renaming && renamingCast) {
                        const bool blink = ((nowMs / 450ULL) % 2ULL) == 0ULL;
                        std::snprintf(val, sizeof(val), "[ %s%s ]", renameBuf ? renameBuf : "", blink ? "_" : " ");
                        lblCol = col::kAccentPink;
                        valCol = col::kTextPrimary;
                    } else {
                        std::snprintf(val, sizeof(val), "[Enter]");
                        valCol = col::kAccentAmber;
                    }
                    break;
                case ActorsRowKind::DeleteCastPreset: {
                    const bool armed = isConfirmActive(delConfirmMs, nowMs);
                    lbl = tr(Str::ActorsDeleteCast);
                    std::snprintf(val, sizeof(val), "%s", armed ? tr(Str::ConfirmEnterAgain) : "[Enter / Del]");
                    lblCol = armed ? col::kAccentRed : lblCol;
                    valCol = col::kAccentRed;
                    break;
                }
            }

            const float valEstW = static_cast<float>(utf8DisplayCols(val)) * iconWidthForHeight(0.0120f) * 0.58f;
            const size_t maxLbl = maxCharsForWidth(w - 0.036f - valEstW, 0.0128f, 10);
            const auto lblLines = wrapUtf8Lines(lbl, maxLbl);
            drawWrappedLines(lblLines, x + 0.014f, ry + (lblLines.size() > 1 ? 0.002f : 0.0075f),
                             0.0128f, 0.0145f, lblCol, 0);
            drawText(val, x + w - 0.014f, ry + 0.0080f, 0.0120f, valCol, 2);
        }

        if (!emptyLines.empty()) {
            const float ey = listY + static_cast<float>(visible) * rowH + 0.006f;
            drawWrappedLines(emptyLines, x + 0.014f, ey, 0.0110f, 0.0160f, col::kTextDim, 0);
        }

        drawScrollbar(x + w - 0.007f, listY, listH - 0.010f, scroll, visible, totalRows);

        // Dynamic multi-line description box (wraps until ALL text is shown, zero ellipsis)
        const float descY = y + headerH + tabsH + listH;
        drawRect(x, descY, w, descBoxH, 0x11161DC8u);
        drawRect(x + 0.008f, descY, w - 0.016f, 0.0014f, col::kSeparator);
        drawWrappedLines(descLines, x + 0.012f, descY + 0.0085f, 0.0108f, descStep,
                         renaming ? col::kAccentPink : col::kTextPrimary, 0);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        const char* footStr = renaming ? tr(Str::ActorsFooterRename)
                                       : tr(inScene ? Str::ActorsFooterInScene : Str::ActorsFooterIdle);
        drawText(footStr, x + 0.010f, fy + 0.007f, 0.0102f,
                 renaming ? col::kAccentPink : col::kTextDim, 0);
    }

    // 3D -> 2D Highlighted Actor Head Marker (capsule + gender accent + downward pointer ▼)
    static void drawHeadMarker(const HeadMarkerView& hm) {
        if (!hm.visible) return;
        const uint32_t accent = hm.isFemale ? 0xFF4F8BFFu : 0x4FA8FFFFu;  // #FF4F8B (F) / #4FA8FF (M)
        const auto lblLines   = wrapUtf8Lines(hm.label, 28);
        size_t maxCols = 0;
        for (const auto& l : lblLines) maxCols = std::max(maxCols, utf8DisplayCols(l.c_str()));
        const float boxW = std::clamp(0.036f + static_cast<float>(maxCols) * 0.0068f, 0.090f, 0.240f);
        const float boxH = 0.012f + static_cast<float>(std::max<size_t>(1u, lblLines.size())) * 0.0160f;
        constexpr float arrowGap = 0.013f;

        const float bx = std::clamp(hm.sx - boxW * 0.5f, 0.010f, 0.990f - boxW);
        const float by = std::clamp(hm.sy - boxH - arrowGap, 0.012f, 0.940f - boxH);

        drawFrameBox(bx, by, boxW, boxH, 0x0D1117DCu, col::kBorder);
        // Left & bottom gender-colored accent bars
        drawRect(bx, by, 0.0032f, boxH, accent);
        drawRect(bx, by + boxH - 0.0024f, boxW, 0.0024f, accent);

        drawWrappedLines(lblLines, bx + boxW * 0.5f + 0.0015f, by + 0.0055f, 0.0132f, 0.0160f, col::kTextPrimary, 1);

        // Crisp downward pointer ▼ right below the capsule pointing to actor's head
        const float ax = std::clamp(hm.sx, bx + 0.010f, bx + boxW - 0.010f);
        const float ay = by + boxH - 0.0015f;
        drawText("▼", ax + 0.0008f, ay + 0.0012f, 0.0155f, 0x000000CCu, 1);
        drawText("▼", ax, ay, 0.0155f, accent, 1);
    }

    static const char* lightPresetLabel(int p) {
        using i18n::Str;
        using i18n::tr;
        switch (p) {
            case 1: return tr(Str::LightPresetSunset);
            case 2: return tr(Str::LightPresetNeon);
            case 3: return tr(Str::LightPresetMoon);
            case 4: return tr(Str::LightPresetCandle);
            default: return tr(Str::LightPresetNeutral);
        }
    }

    static const char* lightModeLabel(int m) {
        using i18n::Str;
        using i18n::tr;
        switch (m) {
            case 0: return tr(Str::LightModeOff);
            case 2: return tr(Str::LightModeOn);
            default: return tr(Str::LightModeAuto);
        }
    }

    static const char* facialPresetLabel(int p) {
        using i18n::Str;
        using i18n::tr;
        switch (p) {
            case 1:  return tr(Str::FacialNeutral);
            case 2:  return tr(Str::FacialPleasure);
            case 3:  return tr(Str::FacialIntense);
            case 4:  return tr(Str::FacialClimax);
            case 5:  return tr(Str::FacialAhegao);
            case 6:  return tr(Str::FacialAfterglow);
            case 7:  return tr(Str::FacialKiss);
            case 8:  return tr(Str::FacialOpenMouth);
            case 9:  return tr(Str::FacialShy);
            case 10: return tr(Str::FacialSmile);
            default: return tr(Str::FacialAuto);
        }
    }

    // 10. PHOTO_STUDIO_MENU — 2-Tab PhotoMode (Freeze/Roll/DoF/Facial) & Studio Lighting Toolkit
    void drawPhotoStudioMenu(const UiViewState& st, int cursor, int scroll,
                             int tab, int actorIdx, int lightSlot) {
        using i18n::Str;
        using i18n::tr;
        const int totalRows = (tab == 0) ? 11 : 12;
        clampScroll(cursor, scroll, totalRows);

        const float x = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float tabsH   = 0.030f;
        constexpr float rowH    = 0.032f;
        constexpr float footerH = 0.030f;

        const int visible = std::min(totalRows, kMaxVisibleRows);
        const float listH = static_cast<float>(visible) * rowH + 0.010f;
        const float h     = headerH + tabsH + listH + footerH;

        const uint32_t accent = (tab == 0) ? col::kAccentTeal : col::kAccentAmber;
        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);

        char sub[128];
        if (tab == 0) {
            std::snprintf(sub, sizeof(sub), tr(Str::PhotoSubPhotoFmt),
                          tr(st.photoFrozen ? Str::PhotoSubFrozen : Str::PhotoSubLive),
                          st.cameraRollDeg, st.dofFocusDist);
        } else {
            std::snprintf(sub, sizeof(sub), tr(Str::PhotoSubLightFmt),
                          st.activeLightCount, st.autoLightHour,
                          tr(st.autoLightInterior ? Str::PhotoInterior : Str::PhotoOutdoor));
        }
        drawPanelHeader(x, y, w, headerH, tr(Str::PhotoTitle), sub, accent);

        // 2-Tab Bar (Q / E)
        const float ty = y + headerH + 0.004f;
        const float tabW = (w - 0.016f) * 0.5f;
        const char* tabNames[2] = {tr(Str::PhotoTabPhoto), tr(Str::PhotoTabLight)};
        for (int t = 0; t < 2; ++t) {
            const bool active = (t == tab);
            const float tx = x + 0.008f + static_cast<float>(t) * tabW;
            const uint32_t tAccent = (t == 0) ? col::kAccentTeal : col::kAccentAmber;
            const uint32_t tBg     = active ? ((t == 0) ? 0x14B8A655u : 0xF59E0B55u) : col::kTabInactiveBg;
            drawRect(tx + 0.001f, ty, tabW - 0.002f, tabsH - 0.006f, tBg);
            if (active) {
                drawRect(tx + 0.001f, ty + tabsH - 0.0085f, tabW - 0.002f, 0.0025f, tAccent);
            }
            drawText(tabNames[t], tx + tabW * 0.5f, ty + 0.005f, 0.0112f,
                     active ? col::kTextPrimary : col::kTextSecondary, 1);
        }

        auto boolTxt = [](bool v) { return i18n::tr(v ? i18n::Str::On : i18n::Str::Off); };
        auto boolCol = [](bool v) { return v ? col::kAccentGreen : col::kTextDim; };

        const int actorCount = std::max(1, static_cast<int>(st.actors.size()));
        const int safeActor  = std::clamp(actorIdx, 0, actorCount - 1);
        const int safeSlot   = std::clamp(lightSlot, 0, 2);
        const char* uM       = tr(Str::UnitMeters);

        const float listY = y + headerH + tabsH + 0.004f;
        for (int vi = 0; vi < visible; ++vi) {
            const int idx = scroll + vi;
            if (idx >= totalRows) break;
            const float ry = listY + static_cast<float>(vi) * rowH;
            const bool sel = (idx == cursor);

            if ((tab == 0 && (idx == 3 || idx == 8)) || (tab == 1 && idx == 6)) {
                drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            }
            if (sel) {
                drawRect(x + 0.006f, ry + 0.0015f, w - 0.016f, rowH - 0.003f,
                         (tab == 0) ? 0x14B8A638u : 0xF59E0B38u);
                drawRect(x + 0.006f, ry + 0.0015f, 0.0032f, rowH - 0.003f, accent);
            }

            const char* lbl = "";
            char val[96] = {};
            uint32_t vc = accent;

            if (tab == 0) {
                switch (idx) {
                    case 0:
                        lbl = tr(Str::PhotoFreeze);
                        std::snprintf(val, sizeof(val), "%s (%s)", boolTxt(st.photoFrozen), st.keyHints.photoMode.c_str());
                        vc = boolCol(st.photoFrozen);
                        break;
                    case 1:
                        lbl = tr(Str::PhotoFrameStep);
                        std::snprintf(val, sizeof(val), "%s", st.photoFrozen ? "◄ -0.05 | +0.05 ►" : tr(Str::PhotoFreezeFirst));
                        vc = st.photoFrozen ? col::kAccentTeal : col::kTextDim;
                        break;
                    case 2:
                        lbl = tr(Str::PhotoRoll);
                        std::snprintf(val, sizeof(val), "◄ %+.0f° ►", st.cameraRollDeg);
                        vc = (std::fabs(st.cameraRollDeg) > 0.5f) ? col::kAccentPink : col::kTextSecondary;
                        break;
                    case 3:
                        lbl = tr(Str::PhotoDof);
                        std::snprintf(val, sizeof(val), "%s", boolTxt(st.dofEnabled));
                        vc = boolCol(st.dofEnabled);
                        break;
                    case 4:
                        lbl = tr(Str::PhotoDofAuto);
                        std::snprintf(val, sizeof(val), "%s", boolTxt(st.dofAutoFocus));
                        vc = boolCol(st.dofAutoFocus);
                        break;
                    case 5:
                        lbl = tr(Str::PhotoFocusDist);
                        if (st.dofAutoFocus) {
                            std::snprintf(val, sizeof(val), "%s %.2f%s", tr(Str::PhotoAutoPrefix), st.dofFocusDist, uM);
                            vc = col::kTextSecondary;
                        } else {
                            std::snprintf(val, sizeof(val), "◄ %.2f%s ►", st.dofManualDist, uM);
                            vc = col::kAccentTeal;
                        }
                        break;
                    case 6:
                        lbl = tr(Str::PhotoDofBlur);
                        std::snprintf(val, sizeof(val), "◄ %d%% ►", static_cast<int>(std::lround(st.dofStrength * 100.0f)));
                        vc = col::kAccentPurple;
                        break;
                    case 7:
                        lbl = tr(Str::PhotoDofCine);
                        std::snprintf(val, sizeof(val), "%s", boolTxt(st.dofDirectorEnabled));
                        vc = boolCol(st.dofDirectorEnabled);
                        break;
                    case 8: {
                        lbl = tr(Str::PhotoActorFacial);
                        const std::string aName = (safeActor < static_cast<int>(st.actors.size()) && !st.actors[static_cast<size_t>(safeActor)].label.empty())
                                                      ? st.actors[static_cast<size_t>(safeActor)].label
                                                      : (std::string(tr(Str::ActorLabel)) + " " + std::to_string(safeActor + 1));
                        std::snprintf(val, sizeof(val), "◄ [%d/%d] %s ►", safeActor + 1, actorCount, aName.c_str());
                        vc = (safeActor < static_cast<int>(st.actors.size()) && st.actors[static_cast<size_t>(safeActor)].isFemale)
                                 ? col::kAccentPink
                                 : col::kAccentBlue;
                        break;
                    }
                    case 9: {
                        lbl = tr(Str::PhotoFacialExpr);
                        const int ep = (safeActor < 8) ? st.actorFacialPreset[safeActor] : 0;
                        std::snprintf(val, sizeof(val), "◄ %s ►", facialPresetLabel(ep));
                        vc = (ep == 0) ? col::kTextSecondary : col::kAccentPink;
                        break;
                    }
                    case 10:
                        lbl = tr(Str::PhotoResetRollFacial);
                        std::snprintf(val, sizeof(val), "[Enter]");
                        vc = col::kAccentAmber;
                        break;
                    default:
                        break;
                }
            } else {
                const auto& cl = st.customLights[safeSlot];
                switch (idx) {
                    case 0:
                        lbl = tr(Str::SetAutoLightMode);
                        std::snprintf(val, sizeof(val), "◄ %s ►", lightModeLabel(st.autoLightMode));
                        vc = (st.autoLightMode == 0) ? col::kTextDim : col::kAccentGreen;
                        break;
                    case 1:
                        lbl = tr(Str::SetAutoLightPreset);
                        std::snprintf(val, sizeof(val), "◄ %s ►", lightPresetLabel(st.autoLightPreset));
                        vc = col::kAccentAmber;
                        break;
                    case 2:
                        lbl = tr(Str::SetAutoLightIntensity);
                        std::snprintf(val, sizeof(val), "◄ %.2fx ►", st.autoLightIntensity);
                        vc = col::kAccentAmber;
                        break;
                    case 3:
                        lbl = tr(Str::SetAutoLightRange);
                        std::snprintf(val, sizeof(val), "◄ %.1f%s ►", st.autoLightRange, uM);
                        vc = col::kAccentAmber;
                        break;
                    case 4:
                        lbl = tr(Str::SetAutoLightRim);
                        std::snprintf(val, sizeof(val), "◄ %d%% ►", static_cast<int>(std::lround(st.autoLightRimStrength * 100.0f)));
                        vc = col::kAccentTeal;
                        break;
                    case 5:
                        lbl = tr(Str::SetAutoLightFill);
                        std::snprintf(val, sizeof(val), "%s", boolTxt(st.autoLightCrotchFill));
                        vc = boolCol(st.autoLightCrotchFill);
                        break;
                    case 6:
                        lbl = tr(Str::LightCustomSlot);
                        std::snprintf(val, sizeof(val), "◄ #%d [%s] ►", safeSlot + 1, boolTxt(cl.enabled));
                        vc = cl.enabled ? col::kAccentGreen : col::kTextDim;
                        break;
                    case 7:
                        lbl = tr(Str::LightPlaceCam);
                        std::snprintf(val, sizeof(val), "[Enter]");
                        vc = col::kAccentTeal;
                        break;
                    case 8:
                        lbl = tr(Str::LightSnapFaceCenter);
                        std::snprintf(val, sizeof(val), "%s", tr(Str::LightSnapVal));
                        vc = col::kAccentBlue;
                        break;
                    case 9:
                        lbl = tr(Str::LightSlotColor);
                        std::snprintf(val, sizeof(val), "◄ %s ►", lightPresetLabel(cl.preset));
                        vc = col::kAccentPink;
                        break;
                    case 10:
                        lbl = tr(Str::LightBrightRange);
                        std::snprintf(val, sizeof(val), "◄ %.1fx / %.1f%s ►", cl.intensity, cl.range, uM);
                        vc = col::kAccentAmber;
                        break;
                    case 11:
                        lbl = tr(Str::LightResetCustom);
                        std::snprintf(val, sizeof(val), "[Enter]");
                        vc = col::kAccentRed;
                        break;
                    default:
                        break;
                }
            }

            const float valEstW = static_cast<float>(utf8DisplayCols(val)) * iconWidthForHeight(0.0114f) * 0.56f;
            const auto lblLines = wrapUtf8Lines(lbl, maxCharsForWidth(w - 0.030f - valEstW, 0.0128f, 10));
            drawWrappedLines(lblLines, x + 0.012f, ry + (lblLines.size() > 1 ? 0.002f : 0.008f),
                             0.0128f, 0.0145f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
            drawText(val, x + w - 0.012f, ry + 0.0085f, 0.0114f, vc, 2);
        }

        drawScrollbar(x + w - 0.006f, listY, listH - 0.010f, scroll, visible, totalRows);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::PhotoFooter),
                 x + 0.010f, fy + 0.007f, 0.0104f, col::kTextDim, 0);
    }

    static const char* clothSlotLabel(vsu::ClothSlot sl) {
        using i18n::Str;
        using i18n::tr;
        switch (sl) {
            case vsu::ClothSlot::Headgear:   return tr(Str::SlotHeadgear);
            case vsu::ClothSlot::OuterUpper: return tr(Str::SlotOuterUpper);
            case vsu::ClothSlot::Hands:      return tr(Str::SlotHands);
            case vsu::ClothSlot::BodyGear:   return tr(Str::SlotBodyGear);
            case vsu::ClothSlot::MidUpper:   return tr(Str::SlotMidUpper);
            case vsu::ClothSlot::MidLower:   return tr(Str::SlotMidLower);
            case vsu::ClothSlot::Shoes:      return tr(Str::SlotShoes);
            case vsu::ClothSlot::Socks:      return tr(Str::SlotSocks);
            case vsu::ClothSlot::UnderUpper: return tr(Str::SlotUnderUpper);
            case vsu::ClothSlot::UnderLower: return tr(Str::SlotUnderLower);
            default:                         return "";
        }
    }

    static std::string formatMinSec(int sec) {
        char b[24];
        std::snprintf(b, sizeof(b), "%d:%02d", std::max(0, sec) / 60, std::max(0, sec) % 60);
        return b;
    }

    void drawSequencesMenu(const UiViewState& st, int cursor, int scroll,
                           int editIdx, int delConfirmIdx, ULONGLONG delConfirmMs,
                           bool renamingSeq, const char* renameBuf, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;
        const int listCount = st.sequences ? static_cast<int>(st.sequences->size()) : 0;

        // Inline step editor / Draft Queue Builder view
        if (editIdx == kSeqEditDraft || (editIdx >= 0 && editIdx < listCount)) {
            const bool isDraft = (editIdx == kSeqEditDraft);
            const SequenceEntryView& e = isDraft ? st.seqDraft
                                                 : (*st.sequences)[static_cast<size_t>(editIdx)];
            const bool editable    = isDraft || e.editable;
            const int stepCount    = static_cast<int>(e.stepViews.size());
            const int firstStepRow = isDraft ? kSeqEditFirstRow : (kSeqEditFirstRow + 1);
            const int total        = firstStepRow + stepCount;
            clampScroll(cursor, scroll, total);

            const float x = panelWidth(kPanelXBase);
            constexpr float y       = kPanelY;
            const float w = panelWidth(kPanelWStandard);
            constexpr float headerH = kHeaderHStd;
            constexpr float rowH    = 0.034f;
            constexpr float footerH = 0.030f;
            const int   visible = std::min(total, kMaxVisibleRows);
            const float listH   = static_cast<float>(visible) * rowH + 0.010f;
            const float h       = headerH + listH + footerH + (stepCount == 0 ? rowH : 0.0f);

            char titleBuf[128];
            if (isDraft) {
                std::snprintf(titleBuf, sizeof(titleBuf), "%s", tr(Str::SeqBuilderTitle));
            } else {
                std::snprintf(titleBuf, sizeof(titleBuf), tr(Str::SeqStepsTitleFmt), e.name.c_str());
            }
            const std::string sub = std::to_string(e.steps) + " " + tr(Str::SeqStepsShort) + " · " +
                                    (e.actorCount > 0 ? (std::to_string(e.actorCount) + "P · ") : "") +
                                    formatMinSec(e.totalSec) +
                                    (e.eventCount > 0 ? (" · " + std::to_string(e.eventCount) + " " + tr(Str::SeqEventsShort)) : "") +
                                    (editable ? "" : tr(Str::SeqReadOnly));
            drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
            drawPanelHeader(x, y, w, headerH, titleBuf, sub.c_str(),
                            isDraft ? col::kAccentTeal : col::kAccentGreen);

            const float listY = y + headerH + 0.005f;
            for (int i = 0; i < visible; ++i) {
                const int idx = scroll + i;
                if (idx >= total) break;
                const float ry  = listY + static_cast<float>(i) * rowH;
                const bool  sel = (idx == cursor);
                if (idx == firstStepRow) drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
                if (sel) {
                    drawRect(x + 0.004f, ry, w - 0.012f, rowH - 0.002f, 0x22C55E30u);
                    drawRect(x + 0.004f, ry, 0.0025f, rowH - 0.002f, col::kAccentGreen);
                }
                std::string lbl, val;
                uint32_t vc = col::kTextSecondary;
                bool     on = true;
                if (isDraft) {
                    switch (idx) {
                        case 0:
                            lbl = tr(Str::SeqAddFromCatalog);
                            val = "[Enter] ▸";
                            vc  = col::kAccentGreen;
                            break;
                        case 1:
                            on  = e.playable > 0;
                            lbl = tr(Str::SeqSaveAndPlay);
                            val = on ? "[Enter]" : "—";
                            vc  = col::kAccentTeal;
                            break;
                        case 2:
                            on  = stepCount > 0;
                            lbl = tr(Str::SeqSaveQueue);
                            val = on ? "[Enter]" : "—";
                            vc  = col::kAccentBlue;
                            break;
                        case 3:
                            lbl = tr(Str::SeqLoopQueue);
                            val = tr(e.loop ? Str::On : Str::Off);
                            vc  = e.loop ? col::kAccentGreen : col::kTextDim;
                            break;
                        default: {
                            const int sIdx = idx - kSeqEditFirstRow;
                            const SequenceStepView& sv = e.stepViews[static_cast<size_t>(sIdx)];
                            on = sv.playable;
                            lbl = std::to_string(sIdx + 1) + ". " + sv.sceneName;
                            if (sv.speed >= 0) lbl += " [v" + std::to_string(sv.speed + 1) + "]";
                            char durBuf[32];
                            if (sv.durationSec <= 0.05f) {
                                std::snprintf(durBuf, sizeof(durBuf), "%s", tr(Str::SeqOnePass));
                            } else {
                                std::snprintf(durBuf, sizeof(durBuf), "%.1f%s", sv.durationSec, tr(Str::UnitSec));
                            }
                            val = "◄ " + std::string(durBuf) + " ►";
                            if (sv.untilClimax) val += std::string(" ") + tr(Str::HudClimaxTag);
                            vc = !on ? col::kTextDim : (sv.untilClimax ? col::kAccentPink : col::kAccentTeal);
                            break;
                        }
                    }
                } else {
                    switch (idx) {
                        case 0:
                            on  = e.playable > 0;
                            lbl = tr(Str::SeqPlaySeq);
                            val = on ? "[Enter]" : "—";
                            vc  = col::kAccentGreen;
                            break;
                        case 1:
                            on  = editable;
                            lbl = tr(Str::SeqAddFromCatalog);
                            val = on ? "[Enter] ▸" : "—";
                            vc  = col::kAccentTeal;
                            break;
                        case 2:
                            on  = editable;
                            lbl = tr(Str::SeqLoopSaved);
                            val = tr(e.loop ? Str::On : Str::Off);
                            vc  = e.loop ? col::kAccentGreen : col::kTextDim;
                            break;
                        case 3:
                            on  = editable;
                            lbl = tr(Str::SeqScaleAll);
                            val = on ? "◄ -10% | +10% ►" : "—";
                            vc  = col::kAccentBlue;
                            break;
                        case 4:
                            on  = editable;
                            if (renamingSeq) {
                                lbl = tr(Str::SeqRenamePrompt);
                                val = std::string(renameBuf ? renameBuf : "") + (((nowMs / 450ULL) % 2ULL == 0ULL) ? "_" : " ");
                                vc  = col::kAccentGreen;
                            } else {
                                lbl = tr(Str::SeqRename);
                                val = on ? ("[Enter] " + e.name) : "—";
                                vc  = col::kAccentAmber;
                            }
                            break;
                        default: {
                            const int sIdx = idx - firstStepRow;
                            const SequenceStepView& sv = e.stepViews[static_cast<size_t>(sIdx)];
                            on = sv.playable;
                            lbl = std::to_string(sIdx + 1) + ". " + sv.sceneName;
                            if (sv.speed >= 0) lbl += " [v" + std::to_string(sv.speed + 1) + "]";
                            char durBuf[32];
                            if (sv.durationSec <= 0.05f) {
                                std::snprintf(durBuf, sizeof(durBuf), "%s", tr(Str::SeqOnePass));
                            } else {
                                std::snprintf(durBuf, sizeof(durBuf), "%.1f%s", sv.durationSec, tr(Str::UnitSec));
                            }
                            val = (editable ? "◄ " : "") + std::string(durBuf) + (editable ? " ►" : "");
                            if (sv.untilClimax) val += std::string(" ") + tr(Str::HudClimaxTag);
                            else if (sv.hasClimaxEv) val += " ★";
                            if (sv.eventCount > 0) val += " +" + std::to_string(sv.eventCount);
                            vc = !on ? col::kTextDim : (sv.untilClimax || sv.hasClimaxEv ? col::kAccentPink : col::kAccentTeal);
                            break;
                        }
                    }
                }
                const float valEstW = static_cast<float>(utf8DisplayCols(val.c_str())) * iconWidthForHeight(0.0108f) * 0.56f;
                const auto lblLines = wrapUtf8Lines(lbl, maxCharsForWidth(w - 0.030f - valEstW, 0.0124f, 10));
                drawWrappedLines(lblLines, x + 0.012f, ry + (lblLines.size() > 1 ? 0.002f : 0.009f),
                                 0.0124f, 0.0145f,
                                 !on ? col::kTextDim : (sel ? col::kTextPrimary : col::kTextSecondary), 0);
                drawText(val.c_str(), x + w - 0.012f, ry + 0.0095f, 0.0108f, on ? vc : col::kTextDim, 2);
            }
            if (stepCount == 0) {
                drawText(tr(Str::SeqEmptyQueue),
                         x + 0.012f, listY + static_cast<float>(visible) * rowH + 0.009f, 0.0112f, col::kTextDim, 0);
            }
            drawScrollbar(x + w - 0.006f, listY, listH - 0.010f, scroll, visible, total);

            const float fy = y + h - footerH;
            drawRect(x, fy, w, footerH, col::kFooterBg);
            drawText(tr(renamingSeq ? Str::ActorsFooterRename : Str::SeqFooterEdit), x + 0.010f, fy + 0.007f, 0.0098f,
                     renamingSeq ? col::kAccentGreen : col::kTextDim, 0);
            return;
        }

        const bool playing = st.seqPlayingIdx >= 0;
        SeqCtrlRow ctrlRows[8];
        const int firstSeqRow = buildSeqCtrlRows(playing, ctrlRows);
        const int total       = firstSeqRow + listCount;
        clampScroll(cursor, scroll, total);

        const float x = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float rowH    = 0.034f;
        constexpr float footerH = 0.030f;
        const int   visible = std::min(total, kMaxVisibleRows);
        const float listH   = static_cast<float>(visible) * rowH + 0.010f;
        const float h       = headerH + listH + footerH + (listCount == 0 ? rowH : 0.0f);

        char subBuf[160];
        if (playing) {
            const std::string nm = (st.sequences && st.seqPlayingIdx < listCount)
                                       ? (*st.sequences)[static_cast<size_t>(st.seqPlayingIdx)].name : std::string();
            std::snprintf(subBuf, sizeof(subBuf),
                          tr(st.seqPaused ? Str::SeqSubPausedFmt : Str::SeqSubPlayingFmt),
                          nm.c_str(), st.seqStep, std::max(1, st.seqStepCount));
        } else {
            std::snprintf(subBuf, sizeof(subBuf), "%s", tr(Str::SeqSubIdle));
        }
        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, headerH, sequencesTitle(), subBuf, col::kAccentGreen);

        const float listY = y + headerH + 0.005f;
        for (int i = 0; i < visible; ++i) {
            const int idx = scroll + i;
            if (idx >= total) break;
            const float ry  = listY + static_cast<float>(i) * rowH;
            const bool  sel = (idx == cursor);
            if (idx == firstSeqRow) drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            if (sel) {
                drawRect(x + 0.004f, ry, w - 0.012f, rowH - 0.002f, 0x22C55E30u);
                drawRect(x + 0.004f, ry, 0.0025f, rowH - 0.002f, col::kAccentGreen);
            }
            std::string lbl, val;
            uint32_t vc = col::kTextSecondary;
            bool     on = true;
            if (idx < firstSeqRow) {
                switch (ctrlRows[idx]) {
                    case SeqCtrlRow::Record:
                        on = st.sceneActive || st.seqRecording;
                        if (st.seqRecording) {
                            lbl = tr(Str::SeqRecordStop);
                            if (st.seqRecArmed) {
                                val = tr(Str::SeqRecArmed);
                                vc  = col::kAccentAmber;
                            } else {
                                val = "● " + formatMinSec(st.seqRecSec) + " (" + std::to_string(st.seqRecSteps) +
                                      (st.seqRecEvents > 0 ? (" / +" + std::to_string(st.seqRecEvents)) : "") + ")";
                                vc  = col::kAccentRed;
                            }
                        } else {
                            lbl = tr(Str::SeqRecordStart);
                            val = on ? "●" : tr(Str::SeqNeedScene);
                            vc  = on ? col::kAccentRed : col::kTextDim;
                        }
                        break;
                    case SeqCtrlRow::QueueBuilder:
                        if (st.seqDraft.steps > 0) {
                            lbl = tr(Str::SeqDraftRow);
                            val = std::to_string(st.seqDraft.steps) + " " + tr(Str::SeqStepsShort) + " · " +
                                  formatMinSec(st.seqDraft.totalSec) + " ▸";
                            vc  = col::kAccentTeal;
                        } else {
                            lbl = tr(Str::SeqBuildQueue);
                            val = tr(Str::SeqPickBadge);
                            vc  = col::kAccentGreen;
                        }
                        break;
                    case SeqCtrlRow::PauseResume:
                        lbl = tr(st.seqPaused ? Str::SeqResume : Str::SeqPause);
                        val = "[Enter]";
                        vc  = col::kAccentAmber;
                        break;
                    case SeqCtrlRow::StepSkip:
                        lbl = tr(Str::SeqStepRow);
                        val = "◄ " + std::to_string(st.seqStep) + "/" + std::to_string(st.seqStepCount) + " ►";
                        vc  = col::kAccentBlue;
                        break;
                    case SeqCtrlRow::DurScale: {
                        char scBuf[24];
                        std::snprintf(scBuf, sizeof(scBuf), "◄ %.2fx ►", st.seqDurationScale);
                        lbl = tr(Str::SeqDurScale);
                        val = scBuf;
                        vc  = (std::fabs(st.seqDurationScale - 1.0f) < 0.01f) ? col::kAccentTeal : col::kAccentAmber;
                        break;
                    }
                    case SeqCtrlRow::Loop:
                        lbl = tr(Str::SeqRepeat);
                        val = tr(st.seqLoop ? Str::On : Str::Off);
                        vc  = st.seqLoop ? col::kAccentGreen : col::kTextDim;
                        break;
                    case SeqCtrlRow::Stop:
                        lbl = tr(Str::SeqStopKeepScene);
                        val = "[Enter]";
                        vc  = col::kAccentAmber;
                        break;
                    case SeqCtrlRow::Reload:
                        lbl = tr(Str::SeqReloadFiles);
                        val = "[Enter]";
                        vc  = col::kAccentTeal;
                        break;
                }
            } else {
                const int sIdx = idx - firstSeqRow;
                const SequenceEntryView& e = (*st.sequences)[static_cast<size_t>(sIdx)];
                on  = e.playable > 0;
                const bool confirmDel = (delConfirmIdx == sIdx && isConfirmActive(delConfirmMs, nowMs));
                lbl = std::string(sIdx == st.seqPlayingIdx ? "▶ " : "") + e.name;
                if (confirmDel) {
                    val = tr(Str::ConfirmDelAgain);
                    vc  = col::kAccentRed;
                } else if (!on) {
                    val = tr(Str::SeqMissingScenes);
                    vc  = col::kTextDim;
                } else {
                    val = std::to_string(e.actorCount) + "P  " +
                          (e.playable < e.steps ? std::to_string(e.playable) + "/" : std::string()) +
                          std::to_string(e.steps) + " " + tr(Str::SeqStepsShort) + "  " + formatMinSec(e.totalSec);
                    if (e.eventCount > 0) val += " ★" + std::to_string(e.eventCount);
                    if (!e.furniture.empty()) val = e.furniture + "  " + val;
                    vc = (e.playable < e.steps) ? col::kAccentAmber : col::kAccentGreen;
                }
            }
            const float valEstW = static_cast<float>(utf8DisplayCols(val.c_str())) * iconWidthForHeight(0.0110f) * 0.56f;
            const auto lblLines = wrapUtf8Lines(lbl, maxCharsForWidth(w - 0.030f - valEstW, 0.0130f, 10));
            drawWrappedLines(lblLines, x + 0.012f, ry + (lblLines.size() > 1 ? 0.002f : 0.009f),
                             0.0130f, 0.0145f,
                             !on ? col::kTextDim : (sel ? col::kTextPrimary : col::kTextSecondary), 0);
            drawText(val.c_str(), x + w - 0.012f, ry + 0.0095f, 0.0110f, on ? vc : col::kTextDim, 2);
        }
        if (listCount == 0) {
            drawText(tr(Str::SeqEmptyList),
                     x + 0.012f, listY + static_cast<float>(visible) * rowH + 0.009f, 0.0116f, col::kTextDim, 0);
        }
        drawScrollbar(x + w - 0.006f, listY, listH - 0.010f, scroll, visible, total);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::SeqFooterMain), x + 0.010f, fy + 0.007f, 0.0104f, col::kTextDim, 0);
    }

    void drawWardrobeMenu(const UiViewState& st, int cursor, int scroll, int tab, int actorIdx,
                          int delConfirmIdx, ULONGLONG delConfirmMs, ULONGLONG nowMs) {
        using i18n::Str;
        using i18n::tr;
        const int actorCount = static_cast<int>(st.actors.size());
        const int safeActor  = (actorCount > 0) ? std::clamp(actorIdx, 0, actorCount - 1) : 0;
        const int presetCount = static_cast<int>(st.undressPresets.size());
        const int totalRows   = (tab == 0) ? (1 + vsu::kClothSlotCount) : (2 + presetCount);
        clampScroll(cursor, scroll, totalRows);

        const float x           = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w           = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float tabsH   = 0.030f;
        constexpr float rowH    = 0.032f;
        constexpr float footerH = 0.028f;

        const int visible = std::min(totalRows, kMaxVisibleRows);
        const float listH = static_cast<float>(visible) * rowH + 0.010f;
        const float h     = headerH + tabsH + listH + footerH;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, headerH, tr(Str::WardrobeTitle), tr(Str::WardrobeBreadcrumb), col::kAccentPink);

        const float ty = y + headerH;
        const float tw = (w - 0.016f) * 0.5f;
        for (int t = 0; t < 2; ++t) {
            const bool active = (t == tab);
            const float tx = x + 0.008f + tw * static_cast<float>(t);
            drawRect(tx + 0.001f, ty + 0.003f, tw - 0.002f, tabsH - 0.006f,
                     active ? col::kTabActiveBg : col::kTabInactiveBg);
            if (active) {
                drawRect(tx + 0.001f, ty + tabsH - 0.0055f, tw - 0.002f, 0.0025f, col::kAccentPink);
            }
            const char* tLbl = tr(t == 0 ? Str::WardrobeTabSlots : Str::WardrobeTabPresets);
            drawText(tLbl, tx + tw * 0.5f, ty + 0.006f, 0.0114f,
                     active ? col::kTextPrimary : col::kTextSecondary, 1);
        }

        const float listY = ty + tabsH + 0.005f;
        const uint16_t wornMask     = (actorCount > 0) ? st.actors[static_cast<size_t>(safeActor)].wornSlotMask : 0;
        const uint16_t strippedMask = (actorCount > 0) ? st.actors[static_cast<size_t>(safeActor)].strippedSlotMask : 0;

        for (int i = 0; i < visible; ++i) {
            const int idx = scroll + i;
            if (idx >= totalRows) break;
            const float ry  = listY + static_cast<float>(i) * rowH;
            const bool  sel = (idx == cursor);
            if (idx == 1) {
                drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            }
            if (sel) {
                drawRect(x + 0.004f, ry, w - 0.012f, rowH - 0.002f, col::kAccentPinkSoft);
                drawRect(x + 0.004f, ry, 0.0025f, rowH - 0.002f, col::kAccentPink);
            }

            std::string lbl;
            std::string val;
            uint32_t vc = col::kTextSecondary;

            if (idx == 0) {
                lbl = tr(Str::ActorLabel);
                if (actorCount > 0) {
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeActor)];
                    val = "◄ " + a.label + " ►";
                    vc  = a.isFemale ? col::kAccentPink : col::kAccentBlue;
                } else {
                    val = "—";
                }
            } else if (tab == 0) {
                const auto sl = static_cast<vsu::ClothSlot>(idx - 1);
                const uint16_t bit = vsu::slotBit(sl);
                lbl = clothSlotLabel(sl);
                if (wornMask & bit) {
                    val = tr(Str::WardrobeWornStrip);
                    vc  = col::kAccentGreen;
                } else if (strippedMask & bit) {
                    val = tr(Str::WardrobeStrippedWear);
                    vc  = col::kAccentPink;
                } else {
                    val = tr(Str::WardrobeNotWorn);
                    vc  = col::kTextDim;
                }
            } else {
                if (idx == 1) {
                    lbl = tr(Str::WardrobeSavePreset);
                    val = "[Enter]";
                    vc  = col::kAccentTeal;
                } else {
                    const int pIdx = idx - 2;
                    const auto& pr = st.undressPresets[static_cast<size_t>(pIdx)];
                    lbl = pr.name;
                    int cnt = 0;
                    for (int b = 0; b < vsu::kClothSlotCount; ++b) {
                        if (pr.stripMask & (1u << b)) ++cnt;
                    }
                    if (!pr.builtin && delConfirmIdx == pIdx && isConfirmActive(delConfirmMs, nowMs)) {
                        val = tr(Str::ConfirmDelAgain);
                        vc  = col::kAccentRed;
                    } else {
                        char buf[48];
                        std::snprintf(buf, sizeof(buf),
                                      tr(pr.builtin ? Str::WardrobeSlotsCountFmt : Str::WardrobeSlotsDelFmt), cnt);
                        val = buf;
                        vc  = pr.builtin ? col::kAccentAmber : col::kAccentPink;
                    }
                }
            }

            const float valEstW = static_cast<float>(utf8DisplayCols(val.c_str())) * iconWidthForHeight(0.0112f) * 0.56f;
            const auto lblLines = wrapUtf8Lines(lbl, maxCharsForWidth(w - 0.030f - valEstW, 0.0126f, 10));
            drawWrappedLines(lblLines, x + 0.012f, ry + (lblLines.size() > 1 ? 0.002f : 0.008f),
                             0.0126f, 0.0145f, sel ? col::kTextPrimary : col::kTextSecondary, 0);
            drawText(val.c_str(), x + w - 0.012f, ry + 0.0085f, 0.0112f, vc, 2);
        }

        drawScrollbar(x + w - 0.006f, listY, listH - 0.010f, scroll, visible, totalRows);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::WardrobeFooter), x + 0.010f, fy + 0.007f, 0.0102f, col::kTextDim, 0);
    }

    void drawFluidsMenu(const UiViewState& st, int cursor, int scroll, int actorIdx, int amount) {
        using i18n::Str;
        using i18n::tr;
        const int actorCount = static_cast<int>(st.actors.size());
        const int safeActor  = (actorCount > 0) ? std::clamp(actorIdx, 0, actorCount - 1) : 0;
        const uint32_t activeMask = (actorCount > 0) ? st.actors[static_cast<size_t>(safeActor)].activeFluidZoneMask : 0u;
        clampScroll(cursor, scroll, kFluidRowCount);

        const float x           = panelWidth(kPanelXBase);
        constexpr float y       = kPanelY;
        const float w           = panelWidth(kPanelWStandard);
        constexpr float headerH = kHeaderHStd;
        constexpr float rowH    = 0.034f;
        constexpr float footerH = 0.030f;

        const int   visible = std::min(kFluidRowCount, kMaxVisibleRows);
        const float listH   = static_cast<float>(visible) * rowH + 0.010f;
        const float h       = headerH + listH + footerH;

        drawFrameBox(x, y, w, h, col::kPanelBg, col::kBorder);
        drawPanelHeader(x, y, w, headerH, tr(Str::FluidsTitle), tr(Str::FluidsBreadcrumb), col::kAccentPink);

        const float listY = y + headerH + 0.005f;
        for (int i = 0; i < visible; ++i) {
            const int idx = scroll + i;
            if (idx >= kFluidRowCount) break;
            const float ry  = listY + static_cast<float>(i) * rowH;
            const bool  sel = (idx == cursor);
            if (idx == kFluidFirstAreaRow) {
                drawRect(x + 0.010f, ry - 0.001f, w - 0.020f, 0.0014f, col::kSeparator);
            }
            if (sel) {
                drawRect(x + 0.004f, ry, w - 0.012f, rowH - 0.002f, col::kAccentPinkSoft);
                drawRect(x + 0.004f, ry, 0.0025f, rowH - 0.002f, col::kAccentPink);
            }

            std::string lbl;
            std::string val;
            uint32_t vc = col::kTextSecondary;
            if (idx == 0) {
                lbl = tr(Str::ActorLabel);
                if (actorCount > 0) {
                    const ActorHudView& a = st.actors[static_cast<size_t>(safeActor)];
                    val = "◄ " + a.label + " ►";
                    vc  = a.isFemale ? col::kAccentPink : col::kAccentBlue;
                } else {
                    val = "—";
                    vc  = col::kTextDim;
                }
            } else if (idx == 1) {
                const Str amtIds[3] = {Str::FluidsAmtLight, Str::FluidsAmtMedium, Str::FluidsAmtHeavy};
                lbl = tr(Str::FluidsAmount);
                val = tr(amtIds[std::clamp(amount, 0, 2)]);
                vc  = col::kAccentBlue;
            } else if (idx == 2) {
                lbl = tr(Str::FluidsClearActor);
                val = "[Enter]";
                vc  = col::kAccentTeal;
            } else if (idx == 3) {
                lbl = tr(Str::FluidsClearAll);
                val = "[Enter]";
                vc  = col::kAccentTeal;
            } else {
                const FluidAreaDef& a = kFluidAreas[idx - kFluidFirstAreaRow];
                const bool hasStain = (a.zone >= 0 && a.zone < 32) && ((activeMask & (1u << a.zone)) != 0u);
                lbl = (hasStain ? "● " : "  ") + std::string(tr(a.labelId));
                if (sel) {
                    val = tr(Str::FluidsRowHint);
                    vc  = col::kAccentPink;
                } else if (hasStain) {
                    val = "●";
                    vc  = col::kAccentPink;
                }
            }
            drawText(lbl.c_str(), x + 0.012f, ry + 0.009f, 0.0130f,
                     sel ? col::kTextPrimary : col::kTextSecondary, 0);
            if (!val.empty()) drawText(val.c_str(), x + w - 0.012f, ry + 0.0095f, 0.0114f, vc, 2);
        }
        drawScrollbar(x + w - 0.006f, listY, listH - 0.010f, scroll, visible, kFluidRowCount);

        const float fy = y + h - footerH;
        drawRect(x, fy, w, footerH, col::kFooterBg);
        drawText(tr(Str::FluidsFooter), x + 0.010f, fy + 0.007f, 0.0104f, col::kTextDim, 0);
    }

    static void drawStatusBanner(const std::string& msg) {
        size_t cpCount = 0;
        for (unsigned char ch : msg) {
            if ((ch & 0xC0u) != 0x80u) ++cpCount;
        }
        const float minW = panelWidth(0.32f);
        const float fitW = static_cast<float>(cpCount) * 0.0056f + 0.032f;
        const float w = std::clamp(std::max(minW, fitW), minW, 0.78f);
        constexpr float h = 0.032f;
        const float x = 0.5f - w * 0.5f;
        constexpr float y = 0.025f;
        drawFrameBox(x, y, w, h, 0x0D1117E8u, col::kAccentPink);
        drawText(msg.c_str(), 0.5f, y + 0.0065f, 0.0140f, col::kTextPrimary, 1);
    }

    // ---- Synchronized State ----
    mutable std::mutex    stateMtx_;
    UiViewState           view_;
    UiPanel               panel_          = UiPanel::NONE;
    int                   cursor_         = 0;
    int                   scroll_         = 0;
    int                   alignActorIdx_  = 0;  // 0 = All Actors (Whole Scene), 1..N = Actor 0..N-1
    int                   alignStepIdx_   = 2;  // Default 0.05m / 15°
    bool                  gamepadAlignBoost_ = false;
    SceneCategory         searchCategory_ = SceneCategory::ALL;
    int                   searchPackIdx_  = 0;  // 0 = "Все"
    SceneStage            searchStage_    = SceneStage::ALL;  // R: stage filter
    ostim::CuratedGroup   searchGroup_    = ostim::CuratedGroup::All;  // G: curated group filter
    int                   searchExpandedIdx_ = -1;  // X: allScenes index of the expanded sequence head (-1 = none)
    char                  searchQuery_[kSearchQueryCap] = {};
    int                   searchQueryLen_ = 0;
    bool                  searchTyping_   = false;
    std::atomic<bool>     searchTypingAtomic_{false};
    int                   searchCursor_          = 0;
    int                   searchScroll_          = 0;
    int                   settingsCat_           = -1;  // -1 = 9-category directory, 0..8 = category detail
    int                   settingsSubTab_        = 0;
    int                   settingsDirCursor_     = 0;
    int                   settingsDirScroll_     = 0;
    ULONGLONG             settingsResetConfirmMs_= 0;
    int                   rebindCapture_         = -1;  // >=0: capturing a new key for keybindRows()[idx]
    int                   appTab_                = 0;   // 0=Anatomy, 1=Morphs, 2=Presets
    int                   appMorphGroup_         = 0;   // 0..6 body morph group filter
    int                   appTargetIdx_          = 0;
    int                   selectedPresetIdx_     = 0;
    bool                  appSelectNewestPreset_ = false;
    ULONGLONG             appDelConfirmMs_       = 0;
    ULONGLONG             appMorphResetConfirmMs_= 0;
    int                   actorsTab_             = 0;   // In-scene: 0=InScene,1=Saved,2=Casts; Idle: 0=Saved,1=Casts
    int                   actorsMenuTargetIdx_   = 0;
    int                   selectedSavedIdx_      = 0;
    bool                  actorsSelectNewestSaved_ = false;
    int                   selectedCastPresetIdx_ = 0;
    bool                  actorsSelectNewestCastPreset_ = false;
    ULONGLONG             actorsDelConfirmMs_    = 0;
    bool                  renamingSaved_         = false;
    bool                  renamingCastPreset_    = false;
    bool                  renamingSeq_           = false;
    bool                  renamingContact_       = false;
    uint32_t              renameContactId_       = 0;
    int                   sceneMenuTab_          = 0;   // 0=Scene, 1=Actors, 2=Camera, 3=Settings
    bool                  sceneMenuCompact_      = false;
    bool                  settingsFromSceneTab_  = false;
    int                   photoStudioTab_        = 0;   // 0=PhotoMode/DoF/Facial, 1=Studio Lighting
    int                   photoActorIdx_         = 0;
    int                   photoLightSlot_        = 0;
    int                   fluidActorIdx_         = 0;
    int                   fluidAmount_           = 1;   // 0=Light, 1=Medium, 2=Heavy
    int                   seqEditIdx_            = kSeqEditNone; // kSeqEditDraft or >=0: step/queue editor
    int                   searchQueueTarget_     = kSeqEditNone; // != kSeqEditNone: Catalog Queue Picker Mode
    int                   seqSavedCursor_        = 0;
    int                   seqSavedScroll_        = 0;
    int                   seqDelConfirmIdx_      = -1;
    ULONGLONG             seqDelConfirmMs_       = 0;
    int                   wardrobeTab_           = 0;   // 0=Per-Slot (1 by 1), 1=Presets
    int                   wardrobeActorIdx_      = 0;
    int                   wardrobeDelConfirmIdx_ = -1;
    ULONGLONG             wardrobeDelConfirmMs_  = 0;
    bool                  allUiHidden_                 = false;
    std::atomic<bool>     allUiHiddenAtomic_{false};
    bool                  preferBackNavOnNextScene_    = false;
    std::string           lastBackNavIcon_;
    std::atomic<bool>     renamingSavedAtomic_{false};
    std::atomic<bool>     renamingContactAtomic_{false};
    char                  renameBuf_[kRenameBufCap] = {};
    int                   renameBufLen_            = 0;
    std::atomic<int>      highlightedActorIdx_{-1};

    mutable std::mutex    headMarkerMtx_;
    HeadMarkerView        headMarker_{};

    std::mutex            cmdMtx_;
    std::deque<UiCommand> cmdQueue_;

    // Used exclusively on uiScriptMain fiber
    IconCache             iconCache_;
};

}  // namespace ostim::ui
