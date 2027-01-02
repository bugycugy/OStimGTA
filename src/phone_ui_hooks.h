// src/phone_ui_hooks.h — Reload-safe, chainable runtime hooks for OStimGTA's native GTA VI smartphone app.
//
// Architecture (100% runtime-only, ZERO .rpf or .ttpf disk patching):
//   - Registers a dedicated process-persistent DataModel root (`kOStimPhoneRoot = 0x5053544D`) backed by
//     RAGE 9 `parStructure` metadata & backing structs allocated on a process-persistent VirtualAlloc arena
//     rediscovered across ViceHook `Insert` reloads via `__OSTIMGTA_PHONE_ARENA_V1`.
//   - Appends an OStim app tile to the tail of the native smartphone Home Grid (`0x5AF9E133.0x5BB4C195`)
//     using the container's live child count so stock apps keep exact indices and sibling mods coexist cleanly.
//   - Scopes focused-app banner overrides (`0x5AF9E133.{0xC76B4D6F, 0xD1DDB326, 0xFC9C5015}`) via a clean
//     `UiPropPushS23` (`0x0100B0C0`) source-property substitution using native `parDataModelProperty` layout.
//   - Reuses the native WhatUp messenger shell (`0xFACE6FBE`) strictly while our state machine is open
//     (`ContactsList` / `ContactDetail`), preserving stock WhatUp 100% untouched when closed or unfocused.
//   - Wraps all 6 engine detours in process-persistent, RtlAddFunctionTable-registered, FF 25 / E9 chainable
//     around-stubs with atomic `activeHook = nullptr` + `inFlight` spin-wait drain on DLL unload.
//   - Strictly checks `addr::g_resolution.featureOk(addr::kPhoneUi)` so unknown builds and PengVIn degrade
//     cleanly to a no-op without touching game code.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "contacts_store.h"
#include "phone_app.h"

#ifndef OSTIM_PENGVIN
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "addr_resolver.h"
#include "hook_stub.h"
#include "i18n.h"
#include "phone_icon_hook.h"
#endif

namespace ostim::phone_ui {

using LogFn = void (*)(const char*);

// ============================================================================
//  Callbacks executed strictly on the main scriptMain fiber during tick()
// ============================================================================
struct HostCallbacks {
    void (*onSummonContact)(uint32_t contactId)   = nullptr;
    void (*onDismissCompanion)()                  = nullptr;
    void (*onDeleteContact)(uint32_t contactId)   = nullptr;
    void (*onDeleteArmed)(uint32_t contactId)     = nullptr;
    void (*onRenameContact)(uint32_t contactId)   = nullptr;
    void (*onStateChanged)()                      = nullptr;
};

#ifdef OSTIM_PENGVIN

// Graceful no-op stub on PengVIn / Linux builds.
class PhoneUiBridge {
public:
    static PhoneUiBridge& instance() {
        static PhoneUiBridge s_inst;
        return s_inst;
    }
    bool install(uintptr_t, LogFn) { return false; }
    void shutdown(uintptr_t, bool) {}
    void setCallbacks(const HostCallbacks&) {}
    void syncContacts(const std::vector<ContactEntry>&, uint32_t, const std::string&) {}
    void tick(uint64_t) {}
    bool isInstalled() const { return false; }
    bool isAppOpen() const { return false; }
    bool isPhoneActive() const { return false; }
    void closePhoneIfOpen() {}
    void setAppEnabled(bool) {}
    bool isAppEnabled() const { return false; }
    uint64_t lastFreshenPromptMs() const { return 0ULL; }
    void playConfirmSound() {}
};

#else

// ============================================================================
//  Verified GTA VI 1.0.2.1 Smartphone UI Protocol Constants
// ============================================================================
namespace ui_proto {
static constexpr uint32_t kChannelCellphone   = 0xC44A10D7u;

// App roots & pages
static constexpr uint32_t kRootHomeScreen     = 0x5AF9E133u;
static constexpr uint32_t kRootTextMessenger  = 0xFACE6FBEu;
static constexpr uint32_t kPageHome           = 0xEDD9ECCDu;
static constexpr uint32_t kPageWhatUpList     = 0x85AAEE7Du;
static constexpr uint32_t kPageWhatUpThread   = 0xE6D50FCCu;

// Router transitions on CELLPHONE channel
static constexpr uint32_t kTransOpenHome      = 0x7543087Au;
static constexpr uint32_t kTransExitApp       = 0xF3D4D121u;
static constexpr uint32_t kTransOpenList      = 0xAEBD6A85u;
static constexpr uint32_t kTransOpenThread    = 0x88930F92u;
static constexpr uint32_t kTransBackToList    = 0x696A83F2u;

// Home screen paths
static constexpr uint32_t kHomeGridList       = 0x5BB4C195u;
static constexpr uint32_t kHomeBannerVis      = 0xFC9C5015u;
static constexpr uint32_t kHomeBannerName     = 0xC76B4D6Fu;
static constexpr uint32_t kHomeBannerTitle    = 0xD1DDB326u;

// Home tile fields (direct children of kFldHomeTile; verified via canon cnt=3 [5053544D,50536001,<field>])
static constexpr uint32_t kTileAppId          = 0x6F050917u;
static constexpr uint32_t kTileIconTex        = 0xB650AEA9u;
static constexpr uint32_t kTileIsEnabled      = 0xEA3508CAu;
static constexpr uint32_t kTileHasNotif       = 0xF43EB017u;
static constexpr uint32_t kTileIsPulsing      = 0x5FEF3696u;

// WhatUp list view collections & row fields
static constexpr uint32_t kListSuggested      = 0x101CA94Au;
static constexpr uint32_t kListMessages       = 0xB00A3B5Eu;
static constexpr uint32_t kListCountField     = 0x7342C67Cu;  // Suggested section item count / visibility (int32)
static constexpr uint32_t kRowItemId          = 0x3F7648D4u;
static constexpr uint32_t kRowNameHash        = 0x93F17AA6u;
static constexpr uint32_t kRowNameRaw         = 0x839A6092u;
static constexpr uint32_t kRowPreviewHash     = 0x918E6D3Eu;
static constexpr uint32_t kRowPreviewRaw      = 0x9CA0BD54u;
static constexpr uint32_t kRowAvatarTex       = 0xF10443C6u;
static constexpr uint32_t kRowAuxTex1         = 0x8E753B07u;
static constexpr uint32_t kRowAuxTex2         = 0x13BBC709u;
static constexpr uint32_t kRowAuxHash1        = 0x0AA6A57Fu;
static constexpr uint32_t kRowAuxHash2        = 0x70687C7Fu;
static constexpr uint32_t kRowUnreadDot       = 0x03E594BDu;
static constexpr uint32_t kRowFlag2           = 0xBC5419D1u;

// WhatUp thread view header fields & messages list
static constexpr uint32_t kThreadMessages     = 0x6914D740u;
static constexpr uint32_t kHdrNameHash        = 0x93F17AA6u;
static constexpr uint32_t kHdrSubHash         = 0x7CECD7BDu;
static constexpr uint32_t kHdrAvatarTex       = 0xF10443C6u;
static constexpr uint32_t kHdrIsTyping        = 0x3C9165CCu;
static constexpr uint32_t kHdrAcceptLbl       = 0x4F4249EFu;
static constexpr uint32_t kHdrAcceptVis       = 0x1488AF49u;
static constexpr uint32_t kHdrBackLbl         = 0xC8B7F3BEu;
static constexpr uint32_t kHdrBackVis         = 0x719936F2u;

// Thread templates & fields
static constexpr uint32_t kTplResponse        = 0x31863B16u;
static constexpr uint32_t kTplIncomingMsg     = 0xA51F28D6u;
static constexpr uint32_t kTplMsgBodyItem     = 0xEE5CC3BDu;
static constexpr uint32_t kTplDivider         = 0xED9C0B99u;

static constexpr uint32_t kRespActionId       = 0x3E738A0Du;
static constexpr uint32_t kRespLabelHash      = 0x4A990DEBu;
static constexpr uint32_t kRespLabelRaw       = 0x958BF39Fu;

static constexpr uint32_t kMsgId              = 0x3E738A0Du;
static constexpr uint32_t kMsgSenderHash      = 0xA43309D0u;
static constexpr uint32_t kMsgAvatarTex       = 0xF7E47244u;
static constexpr uint32_t kMsgAuxHash         = 0x3E0CFD89u;
static constexpr uint32_t kMsgFlag1           = 0xCBA63599u;
static constexpr uint32_t kMsgFlag2           = 0x989BF6BFu;
static constexpr uint32_t kMsgBodyList        = 0xD4057215u;

static constexpr uint32_t kBodyTextHash       = 0x99D9E34Eu;
static constexpr uint32_t kBodyTextRaw        = 0xD356E051u;
static constexpr uint32_t kDividerLabelHash   = 0x0651CEB4u;

// Stock WhatUp localized section headers (scoped overrides strictly while OStim app is open)
static constexpr uint32_t kTxtWhatUpSuggested = 0xEF8CA568u;
static constexpr uint32_t kTxtWhatUpMessages  = 0xF32D9425u;
static constexpr uint32_t kTxtWhatUpAppName   = 0xF5C9D58Eu;
static constexpr uint32_t kTxtPromptSelect    = 0xD7ED7F0Cu;
static constexpr uint32_t kTxtPromptBack      = 0xE5FC11CDu;

// Verified resident stock textures in ttdb_ui.ttpf
// Note: GTA VI 1.0.2.1 removed legacy GTA V PEDHEADSHOT natives (0 hits in game_scarlett_master.exe);
// WhatUp avatars resolve strictly via 64-bit ttdb_ui.ttpf texture keys, so custom NPC portraits route
// through PhoneIconRedirector's RDS5 128x128 BC7 redirect slots with clean fallback to stock portraits.
static constexpr uint64_t kTexHomeAppIcon     = 0x904F71E17BE02FFCULL;  // Crisp green phone/contacts tile icon
static constexpr uint64_t kTexAvatarFemale    = 0x3A05722D58C81772ULL;  // Female resident portrait
static constexpr uint64_t kTexAvatarMale      = 0xABD7C36A9CA51033ULL;  // Male resident portrait

// OStim Phone DataModel root & child member hashes (disjoint 0x5053xxxx space)
static constexpr uint32_t kOStimPhoneRoot     = 0x5053544Du;  // "PSTM"
static constexpr uint32_t kFldHomeTile        = 0x50536001u;
static constexpr uint32_t kFldBannerName      = 0x50536002u;
static constexpr uint32_t kFldBannerVis       = 0x50536003u;
static constexpr uint32_t kFldActiveRow       = 0x50536004u;
static constexpr uint32_t kFldEmptyRow        = 0x50536005u;
static constexpr uint32_t kFldHeader          = 0x50536006u;
static constexpr uint32_t kFldActSummon       = 0x50536007u;
static constexpr uint32_t kFldActDismiss      = 0x50536008u;
static constexpr uint32_t kFldActDelete       = 0x50536009u;
static constexpr uint32_t kFldInfoMsg         = 0x5053600Au;
static constexpr uint32_t kFldInfoBody        = 0x5053600Bu;
static constexpr uint32_t kFldDivider         = 0x5053600Cu;
static constexpr uint32_t kFldListSuggested   = 0x5053600Du;
static constexpr uint32_t kFldListMessages    = 0x5053600Eu;
static constexpr uint32_t kFldThreadMessages  = 0x5053600Fu;
static constexpr uint32_t kFldActRename       = 0x50536010u;
static constexpr uint32_t kFldContactRowBase  = 0x50536100u;  // +0..127 (0x50536100..0x5053617F)

// Custom localized text hash space (0x50538000..0x505381FF, 512 slots for up to 128 contacts)
static constexpr uint32_t kTxtBase            = 0x50538000u;
static constexpr uint32_t kTxtAppName         = 0x50538000u;
static constexpr uint32_t kTxtSectionActive   = 0x50538001u;
static constexpr uint32_t kTxtSectionContacts = 0x50538002u;
static constexpr uint32_t kTxtEmptyTitle      = 0x50538003u;
static constexpr uint32_t kTxtEmptySub        = 0x50538004u;
static constexpr uint32_t kTxtQuickDismissNm  = 0x50538005u;
static constexpr uint32_t kTxtQuickDismissSub = 0x50538006u;
static constexpr uint32_t kTxtActSummon       = 0x50538007u;
static constexpr uint32_t kTxtActDismiss      = 0x50538008u;
static constexpr uint32_t kTxtActDelete       = 0x50538009u;
static constexpr uint32_t kTxtDetailName      = 0x5053800Au;
static constexpr uint32_t kTxtDetailSub       = 0x5053800Bu;
static constexpr uint32_t kTxtDetailBody      = 0x5053800Cu;
static constexpr uint32_t kTxtDetailDivider   = 0x5053800Du;
static constexpr uint32_t kTxtActDeleteConfirm = 0x5053800Eu;
static constexpr uint32_t kTxtPromptInstantInvite = 0x5053800Fu;
static constexpr uint32_t kTxtActRename       = 0x50538010u;
static constexpr uint32_t kTxtRowNameBase     = 0x50538040u;  // +0..127 (0x50538040..0x505380BF)
static constexpr uint32_t kTxtRowSubBase      = 0x50538100u;  // +0..127 (0x50538100..0x5053817F)
static constexpr size_t   kMaxPhoneTextSlots  = 512;
static constexpr uint32_t kDetailInfoMsgId    = 0x5053A008u;

// Frontend sound hash (joaat("Text_Alert") = 0x3C2A6569? Use joaat("Menu_Accept")/("Phone_Generic_Key_01"))
static constexpr uint32_t kSndMenuAccept      = 0x2A321F2Du;  // joaat("Menu_Accept")

static constexpr uint32_t kICollectionIfaceId = 0x8044C160u;
}  // namespace ui_proto

// ============================================================================
//  RAGE 9 Engine Interop Structs (Verified against 1.0.2.1 disassembly)
// ============================================================================
struct UiPathBuffer {
    uint32_t* segs      = nullptr;  // +0x00
    uint64_t  count     = 0;        // +0x08
    uint32_t  data[48]  = {};       // +0x10..+0xCF
    uint32_t  inlineCnt = 0;        // +0xD0
    uint32_t  padD4     = 0;        // +0xD4
};
static_assert(offsetof(UiPathBuffer, count) == 0x08, "UiPathBuffer::count offset");
static_assert(offsetof(UiPathBuffer, data) == 0x10, "UiPathBuffer::data offset");
static_assert(offsetof(UiPathBuffer, inlineCnt) == 0xD0, "UiPathBuffer::inlineCnt offset");

struct UiDataContext {
    void*     vtbl      = nullptr;  // +0x00 = base + UiDataCtxVtbl
    uint32_t  flags08   = 0;        // +0x08
    uint32_t  pad0C     = 0;        // +0x0C
    uint32_t* segs      = nullptr;  // +0x10 = &inlineSegs[0]
    uint64_t  count     = 0;        // +0x18
    uint32_t  inlineSegs[48] = {};  // +0x20..+0xDF
    uint32_t  inlineCnt = 0;        // +0xE0
    uint32_t  padE4     = 0;        // +0xE4
};
static_assert(sizeof(UiDataContext) == 0xE8, "UiDataContext size must be 0xE8");
static_assert(offsetof(UiDataContext, inlineSegs) == 0x20, "UiDataContext::inlineSegs offset");
static_assert(offsetof(UiDataContext, inlineCnt) == 0xE0, "UiDataContext::inlineCnt offset");

struct UiItemCreateReq {
    uint64_t            reserved00[3] = {};       // +0x00..+0x17
    const UiDataContext* dataCtx      = nullptr;  // +0x18
    uint32_t            templateHash  = 0;        // +0x20
    uint32_t            pad24         = 0;        // +0x24
    uint8_t             notifyLayout  = 1;        // +0x28
    uint8_t             pad29[7]      = {};       // +0x29..+0x2F
};
static_assert(offsetof(UiItemCreateReq, dataCtx) == 0x18, "UiItemCreateReq::dataCtx offset");
static_assert(offsetof(UiItemCreateReq, templateHash) == 0x20, "UiItemCreateReq::templateHash offset");
static_assert(offsetof(UiItemCreateReq, notifyLayout) == 0x28, "UiItemCreateReq::notifyLayout offset");

struct DmSharedPtr {
    void* node = nullptr;
    void* ctrl = nullptr;
};

struct alignas(8) FakeParProp {
    void*    vtbl      = nullptr;   // +0x00 = base + UiParPropVtbl
    uint8_t  pad08[0xF0] = {};      // +0x08..+0xF7
    void*    parMember = nullptr;   // +0xF8
    void*    dataPtr   = nullptr;   // +0x100
    uint64_t pad108    = 0;         // +0x108
};
static_assert(offsetof(FakeParProp, parMember) == 0xF8, "FakeParProp::parMember offset");
static_assert(offsetof(FakeParProp, dataPtr) == 0x100, "FakeParProp::dataPtr offset");

// ============================================================================
//  parStructureStaticData / parMember::CommonData Builders (RAGE 9 Verified)
// ============================================================================
#pragma pack(push, 1)
struct ParMemberCommonBlob {
    uint64_t extraAttributes;  // +0x00 = ParRwAttr singleton
    uint64_t reserved08;       // +0x08 = 0
    uint64_t offset;           // +0x10 = filled by BuildStructureFromStaticData
    uint32_t nameHash;         // +0x18
    uint8_t  type;             // +0x1C: 0x00=bool, 0x05=u32, 0x0B=str, 0x0C=struct, 0x1F=u64
    uint8_t  subType;          // +0x1D: 0x00
    uint16_t flags1;           // +0x1E = 0x0001
    uint16_t flags2;           // +0x20 = 0xFFFF
    uint16_t pad22;            // +0x22 = 0
    uint64_t extra24;          // +0x24: parStructure* (for 0x0C) or inline str len (for 0x0B sub 0)
    uint64_t extra2C;          // +0x2C = 0
    uint64_t extra34;          // +0x34 = 0
};
#pragma pack(pop)
static_assert(offsetof(ParMemberCommonBlob, nameHash) == 0x18, "ParMemberCommonBlob::nameHash");
static_assert(offsetof(ParMemberCommonBlob, type) == 0x1C, "ParMemberCommonBlob::type");
static_assert(offsetof(ParMemberCommonBlob, extra24) == 0x24, "ParMemberCommonBlob::extra24");

template <size_t N>
struct ParStaticStructStorage {
    // parStructureStaticData header + N uint32_t offsets
    #pragma pack(push, 1)
    struct StaticData {
        void*       parStructure;    // +0x00
        const void* metaBlob;        // +0x08
        uint32_t    nameHash;        // +0x10
        uint32_t    structSize;      // +0x14
        uint16_t    packedFlags;     // +0x18 (0x0180 -> align 8)
        uint32_t    offsets[N];      // +0x1A
    } sd{};
    struct MetaBlob {
        uint8_t             flags;       // +0x00 = 0
        uint16_t            count;       // +0x01 = N
        uint16_t            relOffs[N];  // +0x03
        ParMemberCommonBlob members[N];
    } blob{};
    #pragma pack(pop)

    void init(uint32_t structHash, uint32_t structSize, uint64_t rwAttrPtr) {
        std::memset(this, 0, sizeof(*this));
        sd.metaBlob    = &blob;
        sd.nameHash    = structHash;
        sd.structSize  = structSize;
        sd.packedFlags = 0x0180u;
        blob.flags     = 0u;
        blob.count     = static_cast<uint16_t>(N);
        const auto* blobBase = reinterpret_cast<const uint8_t*>(&blob);
        for (size_t i = 0; i < N; ++i) {
            blob.relOffs[i] = static_cast<uint16_t>(
                reinterpret_cast<const uint8_t*>(&blob.members[i]) - blobBase);
            blob.members[i].extraAttributes = rwAttrPtr;
            blob.members[i].flags1          = 0x0001u;
            blob.members[i].flags2          = 0xFFFFu;
        }
    }

    void setMember(size_t idx, uint32_t memberHash, uint8_t type, uint32_t structOff,
                   uint64_t extra24 = 0, uint8_t subType = 0) {
        if (idx >= N) return;
        sd.offsets[idx]           = structOff;
        blob.members[idx].nameHash = memberHash;
        blob.members[idx].type     = type;
        blob.members[idx].subType  = subType;
        blob.members[idx].extra24  = extra24;
    }
};

// ============================================================================
//  Backing DataModel Structs (Stored in Process-Persistent Arena)
// ============================================================================
struct alignas(8) OStimHomeTileData {
    uint32_t appId        = phone_const::kOStimAppId;
    uint32_t pad04        = 0;
    uint64_t iconTex      = ui_proto::kTexHomeAppIcon;
    uint8_t  isEnabled    = 1;
    uint8_t  hasNotif     = 0;
    uint8_t  isPulsing    = 0;
    uint8_t  pad13[5]     = {};
};

struct alignas(8) OStimContactRowData {
    uint32_t itemId       = 0;
    uint32_t nameHash     = 0;
    uint32_t previewHash  = 0;
    uint32_t auxHash1     = 0;
    uint32_t auxHash2     = 0;
    uint32_t pad14        = 0;
    uint64_t avatarTex    = ui_proto::kTexAvatarFemale;
    uint64_t auxTex1      = 0;
    uint64_t auxTex2      = 0;
    uint8_t  unreadDot    = 0;
    uint8_t  flag2        = 0;
    uint8_t  pad32[6]     = {};
    char     nameRaw[16]  = {};
    char     prevRaw[16]  = {};
};

struct alignas(8) OStimThreadResponseData {
    uint32_t actionId     = 0;
    uint32_t labelHash    = 0;
    char     labelRaw[16] = {};
};

struct alignas(8) OStimListStubData {
    int32_t  count        = 0;
    uint32_t pad04        = 0;
};

struct alignas(8) OStimThreadBodyData {
    uint32_t textHash     = 0;
    uint32_t pad04        = 0;
    char     textRaw[16]  = {};
};

struct alignas(8) OStimThreadMessageData {
    uint32_t          msgId      = 0;
    uint32_t          senderHash = 0;
    uint32_t          auxHash    = 0;
    uint32_t          pad0C      = 0;
    OStimListStubData bodyList{};
    uint64_t          avatarTex  = ui_proto::kTexAvatarFemale;
    uint8_t           flag1      = 0;
    uint8_t           flag2      = 0;
    uint8_t           pad22[6]   = {};
};

struct alignas(8) OStimThreadDividerData {
    uint32_t labelHash    = 0;
    uint32_t pad04        = 0;
};

struct alignas(8) OStimThreadHeaderData {
    uint32_t nameHash     = 0;
    uint32_t subHash      = 0;
    uint32_t acceptLbl    = ui_proto::kTxtPromptSelect;
    uint32_t backLbl      = ui_proto::kTxtPromptBack;
    uint64_t avatarTex    = ui_proto::kTexAvatarFemale;
    uint8_t  isTyping     = 0;
    uint8_t  acceptVis    = 1;
    uint8_t  backVis      = 1;
    uint8_t  pad1B[5]     = {};
};

struct alignas(8) OStimPhoneRootData {
    uint32_t                bannerName   = ui_proto::kTxtAppName;
    uint8_t                 bannerVis    = 1;
    uint8_t                 pad05[3]     = {};
    OStimHomeTileData       homeTile{};
    OStimListStubData       listSuggested{};
    OStimListStubData       listMessages{};
    OStimListStubData       threadMessages{};
    OStimContactRowData     activeRow{};
    OStimContactRowData     emptyRow{};
    OStimContactRowData     contactRows[phone_const::kMaxPhoneContacts]{};
    OStimThreadHeaderData   header{};
    OStimThreadResponseData actSummon{};
    OStimThreadResponseData actDismiss{};
    OStimThreadResponseData actRename{};
    OStimThreadResponseData actDelete{};
    OStimThreadMessageData  infoMsg{};
    OStimThreadBodyData     infoBody{};
    OStimThreadDividerData  divider{};
};

// ============================================================================
//  Process-Persistent DataModel & Text Arena (Survives ViceHook Insert Reload!)
// ============================================================================
static constexpr uint64_t    kPhoneArenaMagic = 0x364E52414E48504FULL;  // "OPHNRN6"
static constexpr const char* kPhoneArenaEnv   = "__OSTIMGTA_PHONE_ARENA_V6";
static constexpr size_t      kRootMemberCount = 16 + phone_const::kMaxPhoneContacts;  // 144 members

struct alignas(16) PersistentPhoneArena {
    uint64_t magic;
    uint32_t registered;
    uint32_t pad0C;
    uint64_t gameBase;

    // Persistent strong ref to our registered root DataModelNode (NEVER freed while process lives)
    DmSharedPtr rootNode;

    // Registered parStructure descriptors (engine keeps pointers to these forever!)
    ParStaticStructStorage<1>                sdListStub;
    ParStaticStructStorage<5>                sdHomeTile;
    ParStaticStructStorage<12>               sdContactRow;
    ParStaticStructStorage<3>                sdResponse;
    ParStaticStructStorage<2>                sdBody;
    ParStaticStructStorage<7>                sdMessage;
    ParStaticStructStorage<1>                sdDivider;
    ParStaticStructStorage<8>                sdHeader;
    ParStaticStructStorage<kRootMemberCount> sdRoot;

    // Cached parMember* pointers & FakeParProp structs for banner override in UiPropPushS23
    FakeParProp fakeBannerName;
    FakeParProp fakeBannerVis;

    // Live DataModel backing storage
    OStimPhoneRootData data;

    // Process-persistent leaf RW attribute object (works on 1.0.2.1 AND signature-resolved builds!)
    void*     rwAttrVtblPtr;         // &rwAttrVtbl[0]  <-- this address is passed as m_ExtraAttributes
    void*     rwAttrVtbl[3];         // {fnHas, fnFind, fnCount}
    uint64_t  rwAttrKeyAddr;         // &g_uiBindingKeyHash (base + ParRwAttrKey)
    uint32_t  rwAttrValTwo;          // 2 = ReadWrite
    uint32_t  rwAttrPad;
    uint8_t   rwAttrCode[64];        // Leaf machine code (zero stack usage; page allocated RWX)

    // Process-persistent UTF-8 string table served by TextLookup hook (0x50538000..0x5053807F)
    char textBufs[ui_proto::kMaxPhoneTextSlots][160];
};

// ============================================================================
//  Process-Persistent, Chainable 6-Arg Around-Hook Stub (hook_stub.h pattern)
// ============================================================================
struct alignas(16) AroundStubPage {
    uint64_t         magic;
    uint64_t         target;
    void* volatile   activeHook;
    volatile LONG    inFlight;
    uint32_t         installed;
    uint8_t          saved[24];
    uint64_t         tramp;
    RUNTIME_FUNCTION rf;
    uint8_t          unwind[8];
    uint8_t          stub[0x60];
    uint8_t          trampCode[0x48];
};
static_assert(offsetof(AroundStubPage, unwind) % 4 == 0, "UNWIND_INFO must be 4-byte aligned");
static_assert(sizeof(AroundStubPage) <= 0x1000, "AroundStubPage must fit in one 4KB page");

struct AroundHookSlot {
    const char*     envVar;
    uint64_t        magic;
    size_t          patchLen;
    size_t          matchPrefixLen;  // bytes to compare for CleanPrologue (<= patchLen)
    bool            relocLeaR14At11; // true ONLY for UiTextLookup (0x00B85CF0)
    const uint8_t*  origBytes;
    uintptr_t       target = 0;
    AroundStubPage* stub   = nullptr;
};

inline void buildAroundStubPage(AroundStubPage* h, const AroundHookSlot& slot,
                                uintptr_t target, uint64_t chainTarget) {
    std::memset(h, 0, sizeof(*h));
    h->magic  = slot.magic;
    h->target = target;
    std::memcpy(h->saved, reinterpret_cast<const void*>(target), slot.patchLen);

    // 1. Build trampoline (chains to sibling mod detour OR replays stolen prologue + jumps back)
    uint8_t* t = h->trampCode;
    if (chainTarget != 0) {
        hooks::pose_hook::emitBytes(t, {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
        std::memcpy(t, &chainTarget, 8);
    } else if (slot.relocLeaR14At11 && slot.patchLen == 18) {
        // First 11 bytes: push r15..rbx; sub rsp, 0x20
        std::memcpy(t, h->saved, 11);
        t += 11;
        // Bytes 11..17: 4C 8D 35 <disp32> (lea r14, [rip + disp32]) -> relocate to `mov r14, abs64`
        int32_t disp = 0;
        std::memcpy(&disp, h->saved + 14, 4);
        const uint64_t absTarget = static_cast<uint64_t>(static_cast<intptr_t>(target + 18) + disp);
        hooks::pose_hook::emitBytes(t, {0x49, 0xBE});  // mov r14, imm64
        std::memcpy(t, &absTarget, 8);
        t += 8;
        hooks::pose_hook::emitBytes(t, {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
        const uint64_t resumeAddr = target + 18;
        std::memcpy(t, &resumeAddr, 8);
    } else {
        std::memcpy(t, h->saved, slot.patchLen);
        t += slot.patchLen;
        hooks::pose_hook::emitBytes(t, {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});
        const uint64_t resumeAddr = target + slot.patchLen;
        std::memcpy(t, &resumeAddr, 8);
    }
    h->tramp = reinterpret_cast<uint64_t>(h->trampCode);

    // 2. Build 6-arg x64 around-hook wrapper with uniform frame (sub rsp, 0x38):
    //   00: 48 83 EC 38              sub  rsp, 0x38         ; 16-byte aligned + 32B shadow + 16B stack args
    //   04: F0 FF 05 [inFlight]      lock inc [inFlight]
    //   0B: 48 8B 05 [activeHook]    mov  rax, [activeHook]
    //   12: 48 85 C0                 test rax, rax
    //   15: 74 <rel8>                jz   .fallthrough
    //   17: 4C 8B 54 24 60           mov  r10, [rsp+0x60]   ; orig arg5
    //   1C: 4C 8B 5C 24 68           mov  r11, [rsp+0x68]   ; orig arg6
    //   21: 4C 89 54 24 20           mov  [rsp+0x20], r10   ; fwd arg5
    //   26: 4C 89 5C 24 28           mov  [rsp+0x28], r11   ; fwd arg6
    //   2B: FF D0                    call rax
    //   2D: F0 FF 0D [inFlight]      lock dec [inFlight]
    //   34: 48 83 C4 38              add  rsp, 0x38
    //   38: C3                       ret
    // .fallthrough:
    //   39: F0 FF 0D [inFlight]      lock dec [inFlight]
    //   40: 48 83 C4 38              add  rsp, 0x38
    //   44: FF 25 [tramp]            jmp  [tramp]
    uint8_t* p = h->stub;
    hooks::pose_hook::emitBytes(p, {0x48, 0x83, 0xEC, 0x38});
    hooks::pose_hook::emitBytes(p, {0xF0, 0xFF, 0x05}); hooks::pose_hook::emitRel32(p, &h->inFlight);
    hooks::pose_hook::emitBytes(p, {0x48, 0x8B, 0x05}); hooks::pose_hook::emitRel32(p, &h->activeHook);
    hooks::pose_hook::emitBytes(p, {0x48, 0x85, 0xC0, 0x74});
    uint8_t* jzDisp = p++;
    hooks::pose_hook::emitBytes(p, {0x4C, 0x8B, 0x54, 0x24, 0x60,
                                    0x4C, 0x8B, 0x5C, 0x24, 0x68,
                                    0x4C, 0x89, 0x54, 0x24, 0x20,
                                    0x4C, 0x89, 0x5C, 0x24, 0x28,
                                    0xFF, 0xD0});
    hooks::pose_hook::emitBytes(p, {0xF0, 0xFF, 0x0D}); hooks::pose_hook::emitRel32(p, &h->inFlight);
    hooks::pose_hook::emitBytes(p, {0x48, 0x83, 0xC4, 0x38, 0xC3});
    *jzDisp = static_cast<uint8_t>(p - (jzDisp + 1));
    hooks::pose_hook::emitBytes(p, {0xF0, 0xFF, 0x0D}); hooks::pose_hook::emitRel32(p, &h->inFlight);
    hooks::pose_hook::emitBytes(p, {0x48, 0x83, 0xC4, 0x38});
    hooks::pose_hook::emitBytes(p, {0xFF, 0x25}); hooks::pose_hook::emitRel32(p, &h->tramp);

    // UNWIND_INFO: Version=1, Flags=0, PrologSize=4, CountOfCodes=1: UWOP_ALLOC_SMALL 0x38 @4 -> (0x38-8)/8=6 -> 0x62
    const uint8_t uw[8] = {0x01, 0x04, 0x01, 0x00, 0x04, 0x62, 0x00, 0x00};
    std::memcpy(h->unwind, uw, sizeof(uw));

    const uintptr_t base = reinterpret_cast<uintptr_t>(h);
    h->rf.BeginAddress = static_cast<DWORD>(reinterpret_cast<uintptr_t>(h->stub) - base);
    h->rf.EndAddress   = static_cast<DWORD>(reinterpret_cast<uintptr_t>(p) - base);
    h->rf.UnwindData   = static_cast<DWORD>(reinterpret_cast<uintptr_t>(h->unwind) - base);
}

inline AroundStubPage* findExistingAroundStub(const AroundHookSlot& s, uintptr_t target) {
    char envBuf[48] = {};
    const DWORD n = GetEnvironmentVariableA(s.envVar, envBuf, static_cast<DWORD>(sizeof(envBuf)));
    if (n == 0 || n >= sizeof(envBuf)) return nullptr;
    const uintptr_t addr = static_cast<uintptr_t>(_strtoui64(envBuf, nullptr, 16));
    AroundStubPage probe{};
    if (addr < 0x10000 || !hooks::isReadable(addr, sizeof(AroundStubPage)) ||
        !hooks::guardedPeek(addr, &probe, sizeof(probe))) {
        return nullptr;
    }
    if (probe.magic != s.magic || probe.target != target) return nullptr;
    return reinterpret_cast<AroundStubPage*>(addr);
}

inline bool prepareAroundHook(AroundHookSlot& s, uintptr_t target, hooks::PreparedPatch& outPlan) {
    outPlan = hooks::PreparedPatch{};
    s.target = target;
    if (!target || s.patchLen < 14 || s.patchLen > sizeof(AroundStubPage::saved)) return false;

    if (!s.stub) s.stub = findExistingAroundStub(s, target);
    if (s.stub && s.stub->installed) return true;

    // Inspect target prologue (supports partial prefix match for UiTextLookup's RIP-relative lea)
    uint8_t curBytes[24] = {};
    if (!hooks::guardedPeek(target, curBytes, s.patchLen)) return false;

    hooks::TargetDetourMode mode = hooks::TargetDetourMode::Invalid;
    uint64_t chainTarget = 0;
    uintptr_t ptrPatchAddr = 0;
    AroundStubPage* matchedOurs = nullptr;

    if (std::memcmp(curBytes, s.origBytes, s.matchPrefixLen) == 0) {
        mode = hooks::TargetDetourMode::CleanPrologue;
    } else {
        mode = hooks::inspectTargetDetour<AroundStubPage>(
            target, s.origBytes, s.patchLen, s.magic, &chainTarget, &ptrPatchAddr, &matchedOurs);
    }

    if (mode == hooks::TargetDetourMode::Invalid) return false;
    if (mode == hooks::TargetDetourMode::AlreadyOurs && matchedOurs) {
        s.stub = matchedOurs;
        s.stub->installed = 1;
        char envBuf[48] = {};
        std::snprintf(envBuf, sizeof(envBuf), "%llX",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(s.stub)));
        SetEnvironmentVariableA(s.envVar, envBuf);
        return true;
    }

    uint8_t* nearRelay = nullptr;
    if (mode == hooks::TargetDetourMode::PatchNearE9) {
        nearRelay = static_cast<uint8_t*>(hooks::allocNearExecutablePage(target));
        if (!nearRelay) return false;
        const int64_t delta = reinterpret_cast<intptr_t>(nearRelay) - static_cast<intptr_t>(target + 5);
        if (delta < INT32_MIN || delta > INT32_MAX) {
            VirtualFree(nearRelay, 0, MEM_RELEASE);
            return false;
        }
    }

    if (!s.stub) {
        auto* h = static_cast<AroundStubPage*>(
            VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!h) {
            if (nearRelay) VirtualFree(nearRelay, 0, MEM_RELEASE);
            return false;
        }
        buildAroundStubPage(h, s, target, chainTarget);
        FlushInstructionCache(GetCurrentProcess(), h, 0x1000);
        RtlAddFunctionTable(&h->rf, 1, reinterpret_cast<DWORD64>(h));
        char envBuf[48] = {};
        std::snprintf(envBuf, sizeof(envBuf), "%llX",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h)));
        SetEnvironmentVariableA(s.envVar, envBuf);
        s.stub = h;
    }

    hooks::finalizePatchPlan(mode, target, s.patchLen, ptrPatchAddr, nearRelay,
                             reinterpret_cast<uint64_t>(s.stub->stub), outPlan);
    return outPlan.kind != hooks::PatchKind::None;
}

inline void detachAroundHook(AroundHookSlot& s, bool waitForDrain) {
    if (!s.stub && s.target) s.stub = findExistingAroundStub(s, s.target);
    if (!s.stub) return;
    InterlockedExchangePointer(&s.stub->activeHook, nullptr);
    if (!waitForDrain) return;
    const ULONGLONG t0 = GetTickCount64();
    uint32_t spins = 0;
    while (InterlockedCompareExchange(&s.stub->inFlight, 0, 0) > 0 &&
           (GetTickCount64() - t0) < 1000ULL) {
        if (spins < 256u) {
            ++spins;
            SwitchToThread();
        } else {
            Sleep(1);
        }
    }
}

// ============================================================================
//  Verified 1.0.2.1 Clean Prologues for All 6 Hooked Phone UI Functions
// ============================================================================
inline constexpr uint8_t kOrigStatRefresh[15] = {
    0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x4C, 0x8D, 0x74, 0x24, 0x28
};
inline constexpr uint8_t kOrigStatCollChg[14] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x40
};
inline constexpr uint8_t kOrigCanonicalize[17] = {
    0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x41, 0x08
};
inline constexpr uint8_t kOrigPropPushS23[19] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
    0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00
};
inline constexpr uint8_t kOrigPushEvent[19] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
    0x48, 0x81, 0xEC, 0x78, 0x01, 0x00, 0x00
};
inline constexpr uint8_t kOrigTextLookup[18] = {
    0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20,
    0x4C, 0x8D, 0x35, 0xB6, 0xE7, 0xFB, 0x09
};
inline constexpr uint8_t kOrigLocTextResolve[17] = {
    0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x50,
    0x48, 0x89, 0xCE, 0x48, 0x8B, 0x49, 0x10
};

// ============================================================================
//  PhoneUiBridge — Complete Native Smartphone App Engine Controller
// ============================================================================
class PhoneUiBridge {
public:
    static PhoneUiBridge& instance() {
        static PhoneUiBridge s_inst;
        return s_inst;
    }

    void setCallbacks(const HostCallbacks& cb) {
        std::lock_guard<std::mutex> lk(mtx_);
        cb_ = cb;
    }

    bool isInstalled() const { return installed_.load(std::memory_order_acquire); }
    bool isLocTextHookInstalled() const { return locTextInstalled_.load(std::memory_order_acquire); }
    bool isAppOpen() const {
        return appOpenAtomic_.load(std::memory_order_acquire);
    }
    bool isPhoneActive() const { return phoneActiveCached_.load(std::memory_order_relaxed); }

    // Safely closes the in-game smartphone UI if it is currently open (call on scriptMain fiber).
    void closePhoneIfOpen() {
        if (!installed_.load(std::memory_order_acquire)) return;
        if (isPhoneActive() || isAppOpen()) {
            {
                std::lock_guard<std::mutex> lk(mtx_);
                if (sm_.isAppOpen() || sm_.bannerOverrideActive()) {
                    sm_.resetAll();
                    publishSmAtomicsLocked();
                }
                headerRedirectActive_.store(false, std::memory_order_release);
                pendingHeaderUnlinkMs_ = 0;
            }
            fireCellphoneTransition(ui_proto::kTransExitApp);
            notifyHomeBanner();
        }
    }

    void setAppEnabled(bool enabled) {
        const bool prev = appEnabled_.exchange(enabled, std::memory_order_acq_rel);
        if (prev && !enabled) {
            std::lock_guard<std::mutex> lk(mtx_);
            if (sm_.isAppOpen() || sm_.bannerOverrideActive()) {
                sm_.resetAll();
                publishSmAtomicsLocked();
            }
            headerRedirectActive_.store(false, std::memory_order_release);
            pendingHeaderUnlinkMs_ = 0;
        }
    }
    bool isAppEnabled() const { return appEnabled_.load(std::memory_order_acquire); }
    uint64_t lastFreshenPromptMs() const { return lastFreshenPromptMs_.load(std::memory_order_relaxed); }

    void refreshLocalizedTexts() {
        std::lock_guard<std::mutex> lk(mtx_);
        if (arena_) refreshTextBuffersLocked();
    }

    bool install(uintptr_t gameBase, LogFn log) {
        if (installed_.load(std::memory_order_acquire)) return true;
        if (!gameBase) return false;
        if (!addr::g_resolution.featureOk(addr::kPhoneUi)) {
            if (log) log("[OStimGTA] phone: native smartphone UI addresses incomplete on this build; phone app disabled");
            return false;
        }

        gameBase_ = gameBase;
        log_      = log;

        auto rva = [](addr::Id id) -> uintptr_t {
            return addr::g_resolution.forFeature(addr::kPhoneUi, id);
        };

        fnRegisterRoot_     = gameBase + rva(addr::UiDmRegisterRoot);
        fnBuildPath_        = gameBase + rva(addr::UiDmBuildPath);
        fnNotifyProp_       = gameBase + rva(addr::UiDmNotifyProp);
        fnCanonicalize_     = gameBase + rva(addr::UiDmCanonicalize);
        fnParRegister_      = gameBase + rva(addr::ParRegisterStruct);
        fnParCreateNode_    = gameBase + rva(addr::ParCreateDmNode);
        fnParBindNode_      = gameBase + rva(addr::ParBindDmNode);
        fnStatRefresh_      = gameBase + rva(addr::UiItemStatRefresh);
        fnStatCollChg_      = gameBase + rva(addr::UiItemStatCollChg);
        fnStatCreateWrap_   = gameBase + rva(addr::UiItemStatCreateW);
        fnItemClear_        = gameBase + rva(addr::UiItemClear);
        fnPropPushS23_      = gameBase + rva(addr::UiPropPushS23);
        fnPushEvent_        = gameBase + rva(addr::UiScriptPushEvent);
        fnFireTransition_   = gameBase + rva(addr::UiRouterFireTrans);
        fnIsAppActive_      = gameBase + rva(addr::UiAppIsActive);
        fnGetCurPage_       = gameBase + rva(addr::UiAppGetCurPage);
        fnTextLookup_       = gameBase + rva(addr::UiTextLookup);
        fnPlayFrontSound_   = gameBase + rva(addr::UiPlayFrontSound);
        const uint32_t locTextRva = addr::g_resolution.forFeature(addr::kPromptText, addr::UiLocTextResolve);
        fnLocTextResolve_   = locTextRva ? (gameBase + locTextRva) : 0u;

        addrDataModelMgr_   = gameBase + rva(addr::UiDataModelMgr);
        addrParManager_     = gameBase + rva(addr::ParManager);
        addrParRwAttrKey_   = gameBase + rva(addr::ParRwAttrKey);
        addrDataCtxVtbl_    = gameBase + rva(addr::UiDataCtxVtbl);
        addrParPropVtbl_    = gameBase + rva(addr::UiParPropVtbl);
        addrScriptEventMgr_ = gameBase + rva(addr::UiScriptEventMgr);
        addrAppMgr_         = gameBase + rva(addr::UiAppMgr);

        // Resolve container interface UUID getter directly from OnFullRefresh+0x1B (E8 <rel32>)
        {
            uint8_t callOp[5] = {};
            if (hooks::guardedPeek(fnStatRefresh_ + 0x1Bu, callOp, 5) && callOp[0] == 0xE8) {
                int32_t rel = 0;
                std::memcpy(&rel, callOp + 1, 4);
                fnGetContainerUuid_ = static_cast<uintptr_t>(
                    static_cast<intptr_t>(fnStatRefresh_ + 0x20u) + static_cast<intptr_t>(rel));
            }
        }
        if (!fnGetContainerUuid_) {
            if (log) log("[OStimGTA] phone: failed to resolve container interface helper from OnFullRefresh+0x1B");
            return false;
        }

        // 1. Install runtime-only Tribute logo DirectStorage texture redirector (optional; falls back cleanly)
        phone_icon::PhoneIconRedirector::instance().install(gameBase, log);

        // 2. Obtain or initialize process-persistent DataModel & text arena
        if (!ensurePersistentArena()) {
            phone_icon::PhoneIconRedirector::instance().shutdown(false);
            if (log) log("[OStimGTA] phone: failed to allocate or register persistent DataModel arena");
            return false;
        }

        // 3. Populate initial localized text table and home tile icon key immediately (important on Insert hot-reload)
        syncArenaDataLocked();
        refreshTextBuffersLocked();

        // 3. Prepare all 6 core phone hooks (+ optional 7th LocalizedText hook for native HUD prompts)
        //    and apply all WriteCode patches in ONE SuspendThread batch.
        const int hookCount = fnLocTextResolve_ ? 7 : 6;
        hooks::PreparedPatch plans[7]{};
        const uintptr_t targets[7] = {
            fnStatRefresh_, fnStatCollChg_, fnCanonicalize_,
            fnPropPushS23_, fnPushEvent_, fnTextLookup_, fnLocTextResolve_
        };
        for (int i = 0; i < hookCount; ++i) {
            if (!prepareAroundHook(slots_[i], targets[i], plans[i])) {
                if (i == 6) {
                    if (log) log("[OStimGTA] phone: optional LocalizedText hook skipped (prologue mismatch)");
                    fnLocTextResolve_ = 0;
                    break;
                }
                if (log) {
                    char msg[160];
                    std::snprintf(msg, sizeof(msg), "[OStimGTA] phone: failed to prepare hook slot %d (rva=0x%08X)",
                                  i, static_cast<uint32_t>(targets[i] - gameBase));
                    log(msg);
                }
                return false;
            }
        }
        const int activeCount = fnLocTextResolve_ ? 7 : 6;

        // First apply any AtomicPtr64 chain swaps
        for (int i = 0; i < activeCount; ++i) {
            if (plans[i].kind == hooks::PatchKind::AtomicPtr64) {
                if (!hooks::applyAtomicPtr64(plans[i].patchAddr, plans[i].ptrVal)) {
                    if (log) log("[OStimGTA] phone: failed atomic detour chain swap");
                    return false;
                }
                slots_[i].stub->installed = 1;
            }
        }

        // Batch all WriteCode prologues into a single SuspendThread window
        hooks::pose_hook::CodePatch batch[7]{};
        int batchMap[7]{};
        int batchCount = 0;
        for (int i = 0; i < activeCount; ++i) {
            if (plans[i].kind == hooks::PatchKind::WriteCode) {
                batch[batchCount]    = {plans[i].patchAddr, plans[i].bytes, plans[i].len, plans[i].guardLen};
                batchMap[batchCount] = i;
                ++batchCount;
            }
        }
        if (batchCount > 0) {
            bool applied[7]{};
            int res = -2;
            for (int attempt = 0; attempt < 24 && res == -2; ++attempt) {
                res = hooks::pose_hook::patchCodeBatchSuspended(batch, batchCount, applied);
                if (res == -2) SwitchToThread();
            }
            if (res < 0) {
                if (log) log("[OStimGTA] phone: failed suspended batch patch for phone UI hooks");
                return false;
            }
            for (int b = 0; b < batchCount; ++b) {
                if (applied[b]) slots_[batchMap[b]].stub->installed = 1;
            }
        }

        // 4. Arm all activeHook callbacks atomically
        void* const callbacks[7] = {
            reinterpret_cast<void*>(&hookOnFullRefresh),
            reinterpret_cast<void*>(&hookOnCollectionChanged),
            reinterpret_cast<void*>(&hookCanonicalizePath),
            reinterpret_cast<void*>(&hookUiPropPushS23),
            reinterpret_cast<void*>(&hookPushEvent),
            reinterpret_cast<void*>(&hookTextLookup),
            reinterpret_cast<void*>(&hookLocTextResolve),
        };
        for (int i = 0; i < activeCount; ++i) {
            if (slots_[i].stub && slots_[i].stub->installed) {
                InterlockedExchangePointer(&slots_[i].stub->activeHook, callbacks[i]);
            }
        }

        locTextInstalled_.store(activeCount == 7 && slots_[6].stub && slots_[6].stub->installed != 0,
                                std::memory_order_release);
        installed_.store(true, std::memory_order_release);
        if (log) {
            char msg[192];
            std::snprintf(msg, sizeof(msg),
                          "[OStimGTA] phone: native smartphone app installed (root=0x%08X arena=0x%llX hooks=%d)",
                          ui_proto::kOStimPhoneRoot,
                          static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(arena_)),
                          activeCount);
            log(msg);
        }
        return true;
    }

    // Reload-safe unload: reset state, restore banner if phone open, atomically null activeHook + drain inFlight.
    void shutdown(uintptr_t /*gameBase*/, bool processTerminating) {
        if (!installed_.exchange(false, std::memory_order_acq_rel)) return;
        locTextInstalled_.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lk(mtx_);
            sm_.resetAll();
            publishSmAtomicsLocked();
        }
        headerRedirectActive_.store(false, std::memory_order_release);
        pendingHeaderUnlinkMs_ = 0;
        for (int i = 0; i < 7; ++i) {
            detachAroundHook(slots_[i], !processTerminating);
        }
        phone_icon::PhoneIconRedirector::instance().shutdown(processTerminating);
    }

    void syncContacts(const std::vector<ContactEntry>& contacts, uint32_t activeCompanionId,
                      const std::string& activeCompanionName) {
        std::vector<PhoneContactItem> views;
        views.reserve(std::min(contacts.size(), phone_const::kMaxPhoneContacts));
        for (const auto& c : contacts) {
            if (views.size() >= phone_const::kMaxPhoneContacts) break;
            PhoneContactItem v{};
            v.id                = c.id;
            v.name              = c.character.name;
            v.isFemale          = c.character.isFemale;
            v.pieces            = static_cast<int>(c.character.pieces.size());
            v.isActiveCompanion = (activeCompanionId != 0 && c.id == activeCompanionId);
            v.avatarTexKey      = c.portraitTexKey;
            v.portraitFile      = c.portraitFile;
            views.push_back(std::move(v));
        }

        std::lock_guard<std::mutex> lk(mtx_);
        const bool hadCompBefore = (sm_.activeCompanionId() != 0);
        const size_t cntBefore   = sm_.contacts().size();
        activeCompanionName_ = activeCompanionName;
        sm_.syncContacts(views, activeCompanionId);
        publishSmAtomicsLocked();
        if (hadCompBefore != (activeCompanionId != 0) || cntBefore != sm_.contacts().size()) {
            structuralDirty_ = true;
            sm_.markUiDirty();
        }
        if (arena_) {
            syncArenaDataLocked();
            refreshTextBuffersLocked();
        }
    }

    void playConfirmSound() {
        if (!installed_.load(std::memory_order_acquire) || !fnPlayFrontSound_) return;
        using FnPlay = void (*)(uint32_t soundHash, const char* soundSet, bool a3);
        __try {
            reinterpret_cast<FnPlay>(fnPlayFrontSound_)(
                ui_proto::kSndMenuAccept, "Phone_SoundSet_Default", false);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    // Must be called every frame on the main scriptMain fiber.
    void tick(uint64_t nowMs) {
        if (!installed_.load(std::memory_order_acquire) || !arena_) return;

        // 1. Poll live native phone active state & current page
        const bool phoneOpen = pollPhoneActive();
        phoneActiveCached_.store(phoneOpen, std::memory_order_relaxed);
        const uint32_t curPage = phoneOpen ? pollCurrentPage() : 0u;

        bool wasOpenOrOverride = false;
        std::vector<PhoneAppCommand> pendingCmds;
        std::vector<std::string> pendingLogs;
        bool needUiDirty = false;
        bool needStructuralRebuild = false;
        bool notifyBannerRestore = false;
        uint32_t newlyArmedDeleteId = 0;
        PhoneAppScreen curScreen = PhoneAppScreen::Closed;
        bool bannerOn = false;
        HostCallbacks cbCopy{};

        {
            std::lock_guard<std::mutex> lk(mtx_);
            cbCopy = cb_;
            pendingLogs.swap(diagLogQueue_);
            wasOpenOrOverride = sm_.isAppOpen() || sm_.bannerOverrideActive();

            bool hasPendingOpen = false;
            for (const auto& c : cmdQueue_) {
                if (c.type == PhoneAppCommandType::OpenHostList ||
                    c.type == PhoneAppCommandType::OpenHostDetail) {
                    hasPendingOpen = true;
                    break;
                }
            }
            if (hasPendingOpen) {
                ignoreHomeResetUntilMs_ = nowMs + 900ULL;
            }
            if (curPage == ui_proto::kPageWhatUpList || curPage == ui_proto::kPageWhatUpThread) {
                ignoreHomeResetUntilMs_ = 0;
            }

            if (!phoneOpen && wasOpenOrOverride) {
                sm_.resetAll();
                ignoreHomeResetUntilMs_ = 0;
                notifyBannerRestore = true;
            } else if (phoneOpen && sm_.isAppOpen() && curPage == ui_proto::kPageHome &&
                       nowMs >= ignoreHomeResetUntilMs_) {
                // User returned to Home screen via game-side transition (e.g. closed app)
                sm_.resetAll();
                notifyBannerRestore = true;
            }

            // Symmetric unlink guard: keep header path redirect alive until phone exits host page
            // so DataModel unlink resolves the exact same redirected path that link registered.
            if (!sm_.isAppOpen() && headerRedirectActive_.load(std::memory_order_acquire)) {
                const bool onHostPage = phoneOpen &&
                    (curPage == ui_proto::kPageWhatUpList || curPage == ui_proto::kPageWhatUpThread);
                if (!onHostPage || (pendingHeaderUnlinkMs_ != 0 && nowMs >= pendingHeaderUnlinkMs_)) {
                    headerRedirectActive_.store(false, std::memory_order_release);
                    pendingHeaderUnlinkMs_ = 0;
                }
            }

            // Expire Delete two-step confirmation timer cleanly so label resets after 4s
            sm_.tick(nowMs);
            const bool armedNow = sm_.isDeleteArmedFor(sm_.selectedContactId(), nowMs);
            if (armedNow != lastDeleteArmed_) {
                lastDeleteArmed_ = armedNow;
                sm_.markUiDirty();
                if (armedNow) newlyArmedDeleteId = sm_.selectedContactId();
                char abuf[96];
                std::snprintf(abuf, sizeof(abuf), "[OStimGTA] phone: deleteConfirm=%d contact=%u",
                              armedNow ? 1 : 0, sm_.selectedContactId());
                if (diagLogQueue_.size() < 48) diagLogQueue_.emplace_back(abuf);
            }

            pendingCmds.swap(cmdQueue_);
            needUiDirty = sm_.consumeUiDirty();
            const bool needStructural = structuralDirty_;
            structuralDirty_ = false;
            curScreen   = sm_.screen();
            bannerOn    = sm_.bannerOverrideActive();
            publishSmAtomicsLocked();

            if (needUiDirty || notifyBannerRestore) {
                syncArenaDataLocked();
                refreshTextBuffersLocked();
            }
            needStructuralRebuild = needStructural;
        }

        // Flush queued diagnostic logs safely on the main fiber
        if (log_) {
            for (const auto& line : pendingLogs) {
                log_(line.c_str());
            }
        }
        if (newlyArmedDeleteId != 0 && cbCopy.onDeleteArmed) {
            playConfirmSound();
            cbCopy.onDeleteArmed(newlyArmedDeleteId);
        }

        // 2. Execute queued state-machine commands safely outside event hooks
        for (const auto& cmd : pendingCmds) {
            if (log_) {
                char lbuf[128];
                std::snprintf(lbuf, sizeof(lbuf), "[OStimGTA] phone: exec cmd=%u contact=%u",
                              static_cast<unsigned>(cmd.type), cmd.contactId);
                log_(lbuf);
            }
            switch (cmd.type) {
                case PhoneAppCommandType::OpenHostList:
                    headerRedirectActive_.store(true, std::memory_order_release);
                    pendingHeaderUnlinkMs_ = 0;
                    ignoreHomeResetUntilMs_ = nowMs + 900ULL;
                    fireCellphoneTransition(ui_proto::kTransExitApp);
                    fireCellphoneTransition(ui_proto::kTransOpenList);
                    notifyHostList();
                    break;
                case PhoneAppCommandType::OpenHostDetail:
                    headerRedirectActive_.store(true, std::memory_order_release);
                    pendingHeaderUnlinkMs_ = 0;
                    ignoreHomeResetUntilMs_ = nowMs + 900ULL;
                    notifyHostDetail();
                    fireCellphoneTransition(ui_proto::kTransOpenThread);
                    notifyHostDetail();
                    break;
                case PhoneAppCommandType::ReturnToHostList:
                    fireCellphoneTransition(ui_proto::kTransBackToList);
                    notifyHostList();
                    break;
                case PhoneAppCommandType::ExitToHome:
                    // Keep headerRedirectActive_ true across router unlink until curPage reaches Home (or 500ms)
                    pendingHeaderUnlinkMs_ = nowMs + 500ULL;
                    fireCellphoneTransition(ui_proto::kTransExitApp);
                    notifyHomeBanner();
                    break;
                case PhoneAppCommandType::SummonContact:
                    playConfirmSound();
                    if (cbCopy.onSummonContact) cbCopy.onSummonContact(cmd.contactId);
                    break;
                case PhoneAppCommandType::DismissCompanion:
                    playConfirmSound();
                    if (cbCopy.onDismissCompanion) cbCopy.onDismissCompanion();
                    break;
                case PhoneAppCommandType::DeleteContact:
                    playConfirmSound();
                    if (cbCopy.onDeleteContact) cbCopy.onDeleteContact(cmd.contactId);
                    fireCellphoneTransition(ui_proto::kTransBackToList);
                    notifyHostList();
                    break;
                case PhoneAppCommandType::RenameContact:
                    playConfirmSound();
                    if (cbCopy.onRenameContact) cbCopy.onRenameContact(cmd.contactId);
                    break;
                default:
                    break;
            }
            if (cbCopy.onStateChanged) cbCopy.onStateChanged();
        }

        // 3. Flush deferred NotifyPropertyChanged notifications safely on main tick
        if (notifyBannerRestore || (needUiDirty && (curScreen == PhoneAppScreen::Closed ||
                                                    curScreen == PhoneAppScreen::HomeFocused))) {
            notifyHomeBanner();
        }
        if (needUiDirty && curScreen == PhoneAppScreen::ContactsList) {
            notifyHostList();
        } else if (needUiDirty && curScreen == PhoneAppScreen::ContactDetail) {
            if (needStructuralRebuild) {
                notifyHostDetail();
            } else {
                notifyHostDetailTextOnly();
            }
        }

        // Refresh host view once when router finishes entering list/thread page
        if (curPage != lastCurPage_) {
            lastCurPage_ = curPage;
            if (curScreen == PhoneAppScreen::ContactsList && curPage == ui_proto::kPageWhatUpList) {
                notifyHostList();
            } else if (curScreen == PhoneAppScreen::ContactDetail && curPage == ui_proto::kPageWhatUpThread) {
                notifyHostDetail();
            }
        }

        // Keep banner override pushed cleanly when transitioning focus onto/off our Home tile
        if (bannerOn != lastBannerNotified_) {
            lastBannerNotified_ = bannerOn;
            notifyHomeBanner();
        }
    }

private:
    PhoneUiBridge() = default;

    // ---- Persistent Arena Discovery / First-Time RAGE 9 parStructure Registration ----
    bool ensurePersistentArena() {
        // 1. Check process environment variable for existing arena from prior reload
        char envBuf[48] = {};
        const DWORD n = GetEnvironmentVariableA(kPhoneArenaEnv, envBuf, static_cast<DWORD>(sizeof(envBuf)));
        if (n > 0 && n < sizeof(envBuf)) {
            const uintptr_t addr = static_cast<uintptr_t>(_strtoui64(envBuf, nullptr, 16));
            uint64_t magic = 0;
            if (addr >= 0x10000 && hooks::isReadable(addr, sizeof(PersistentPhoneArena)) &&
                hooks::guardedPeek(addr, &magic, sizeof(magic)) && magic == kPhoneArenaMagic) {
                auto* existing = reinterpret_cast<PersistentPhoneArena*>(addr);
                if (existing->registered && existing->gameBase == gameBase_) {
                    arena_ = existing;
                    return true;
                }
            }
        }

        // 2. First load in this game process: allocate persistent arena (RWX for tiny leaf rwAttr thunks)
        const size_t allocSize = (sizeof(PersistentPhoneArena) + 0xFFFu) & ~size_t{0xFFFu};
        auto* a = static_cast<PersistentPhoneArena*>(
            VirtualAlloc(nullptr, allocSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!a) return false;
        std::memset(a, 0, sizeof(PersistentPhoneArena));
        a->magic    = kPhoneArenaMagic;
        a->gameBase = gameBase_;

        // Emit tiny process-persistent leaf thunks for parAttributeList (ReadWrite = 2 for ParRwAttrKey)
        a->rwAttrKeyAddr = static_cast<uint64_t>(addrParRwAttrKey_);
        a->rwAttrValTwo  = 2u;
        {
            uint8_t* c = a->rwAttrCode;
            // slot[0] HasAttr(this, keyHash=edx): mov rax, [rip+rwAttrKeyAddr]; cmp [rax], edx; sete al; ret
            a->rwAttrVtbl[0] = c;
            hooks::pose_hook::emitBytes(c, {0x48, 0x8B, 0x05}); hooks::pose_hook::emitRel32(c, &a->rwAttrKeyAddr);
            hooks::pose_hook::emitBytes(c, {0x39, 0x10, 0x0F, 0x94, 0xC0, 0xC3});
            // slot[1] FindAttr(this, keyHash=edx): xor eax,eax; mov r8,[rip+rwAttrKeyAddr]; cmp [r8],edx; lea rcx,[rip+rwAttrValTwo]; cmove rax,rcx; ret
            a->rwAttrVtbl[1] = c;
            hooks::pose_hook::emitBytes(c, {0x31, 0xC0, 0x4C, 0x8B, 0x05}); hooks::pose_hook::emitRel32(c, &a->rwAttrKeyAddr);
            hooks::pose_hook::emitBytes(c, {0x41, 0x39, 0x10, 0x48, 0x8D, 0x0D}); hooks::pose_hook::emitRel32(c, &a->rwAttrValTwo);
            hooks::pose_hook::emitBytes(c, {0x48, 0x0F, 0x44, 0xC1, 0xC3});
            // slot[2] GetCount(this): mov eax, 1; ret
            a->rwAttrVtbl[2] = c;
            hooks::pose_hook::emitBytes(c, {0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3});
            FlushInstructionCache(GetCurrentProcess(), a->rwAttrCode, sizeof(a->rwAttrCode));
        }
        a->rwAttrVtblPtr = a->rwAttrVtbl;
        addrParRwAttr_   = reinterpret_cast<uintptr_t>(&a->rwAttrVtblPtr);

        // Initialize default data
        a->data = OStimPhoneRootData{};

        const uint64_t rwAttr = static_cast<uint64_t>(addrParRwAttr_);

        // Leaf 0: OStimListStubData (1 field: int32 count for Suggested visibility & collection binding)
        a->sdListStub.init(0x50537000u, sizeof(OStimListStubData), rwAttr);
        a->sdListStub.setMember(0, ui_proto::kListCountField, 0x06, offsetof(OStimListStubData, count));

        // Leaf 1: OStimHomeTileData (5 fields)
        a->sdHomeTile.init(0x50537001u, sizeof(OStimHomeTileData), rwAttr);
        a->sdHomeTile.setMember(0, ui_proto::kTileAppId,     0x05, offsetof(OStimHomeTileData, appId));
        a->sdHomeTile.setMember(1, ui_proto::kTileIconTex,   0x1F, offsetof(OStimHomeTileData, iconTex));
        a->sdHomeTile.setMember(2, ui_proto::kTileIsEnabled, 0x00, offsetof(OStimHomeTileData, isEnabled));
        a->sdHomeTile.setMember(3, ui_proto::kTileHasNotif,  0x00, offsetof(OStimHomeTileData, hasNotif));
        a->sdHomeTile.setMember(4, ui_proto::kTileIsPulsing, 0x00, offsetof(OStimHomeTileData, isPulsing));

        // Leaf 2: OStimContactRowData (12 fields)
        a->sdContactRow.init(0x50537002u, sizeof(OStimContactRowData), rwAttr);
        a->sdContactRow.setMember(0,  ui_proto::kRowItemId,      0x05, offsetof(OStimContactRowData, itemId));
        a->sdContactRow.setMember(1,  ui_proto::kRowNameHash,    0x05, offsetof(OStimContactRowData, nameHash));
        a->sdContactRow.setMember(2,  ui_proto::kRowPreviewHash, 0x05, offsetof(OStimContactRowData, previewHash));
        a->sdContactRow.setMember(3,  ui_proto::kRowAuxHash1,    0x05, offsetof(OStimContactRowData, auxHash1));
        a->sdContactRow.setMember(4,  ui_proto::kRowAuxHash2,    0x05, offsetof(OStimContactRowData, auxHash2));
        a->sdContactRow.setMember(5,  ui_proto::kRowAvatarTex,   0x1F, offsetof(OStimContactRowData, avatarTex));
        a->sdContactRow.setMember(6,  ui_proto::kRowAuxTex1,     0x1F, offsetof(OStimContactRowData, auxTex1));
        a->sdContactRow.setMember(7,  ui_proto::kRowAuxTex2,     0x1F, offsetof(OStimContactRowData, auxTex2));
        a->sdContactRow.setMember(8,  ui_proto::kRowUnreadDot,   0x00, offsetof(OStimContactRowData, unreadDot));
        a->sdContactRow.setMember(9,  ui_proto::kRowFlag2,       0x00, offsetof(OStimContactRowData, flag2));
        a->sdContactRow.setMember(10, ui_proto::kRowNameRaw,     0x0B, offsetof(OStimContactRowData, nameRaw), 16, 0);
        a->sdContactRow.setMember(11, ui_proto::kRowPreviewRaw,  0x0B, offsetof(OStimContactRowData, prevRaw), 16, 0);

        // Leaf 3: OStimThreadResponseData (3 fields)
        a->sdResponse.init(0x50537003u, sizeof(OStimThreadResponseData), rwAttr);
        a->sdResponse.setMember(0, ui_proto::kRespActionId,  0x05, offsetof(OStimThreadResponseData, actionId));
        a->sdResponse.setMember(1, ui_proto::kRespLabelHash, 0x05, offsetof(OStimThreadResponseData, labelHash));
        a->sdResponse.setMember(2, ui_proto::kRespLabelRaw,  0x0B, offsetof(OStimThreadResponseData, labelRaw), 16, 0);

        // Leaf 4: OStimThreadBodyData (2 fields)
        a->sdBody.init(0x50537004u, sizeof(OStimThreadBodyData), rwAttr);
        a->sdBody.setMember(0, ui_proto::kBodyTextHash, 0x05, offsetof(OStimThreadBodyData, textHash));
        a->sdBody.setMember(1, ui_proto::kBodyTextRaw,  0x0B, offsetof(OStimThreadBodyData, textRaw), 16, 0);

        // Leaf 5: OStimThreadMessageData (7 fields; bodyList registered as 0x0C embedded OStimListStubData after psListStub)
        a->sdMessage.init(0x50537005u, sizeof(OStimThreadMessageData), rwAttr);
        a->sdMessage.setMember(0, ui_proto::kMsgId,         0x05, offsetof(OStimThreadMessageData, msgId));
        a->sdMessage.setMember(1, ui_proto::kMsgSenderHash, 0x05, offsetof(OStimThreadMessageData, senderHash));
        a->sdMessage.setMember(2, ui_proto::kMsgAuxHash,    0x05, offsetof(OStimThreadMessageData, auxHash));
        a->sdMessage.setMember(3, ui_proto::kMsgBodyList,   0x0C, offsetof(OStimThreadMessageData, bodyList), 0);
        a->sdMessage.setMember(4, ui_proto::kMsgAvatarTex,  0x1F, offsetof(OStimThreadMessageData, avatarTex));
        a->sdMessage.setMember(5, ui_proto::kMsgFlag1,      0x00, offsetof(OStimThreadMessageData, flag1));
        a->sdMessage.setMember(6, ui_proto::kMsgFlag2,      0x00, offsetof(OStimThreadMessageData, flag2));

        // Leaf 6: OStimThreadDividerData (1 field)
        a->sdDivider.init(0x50537006u, sizeof(OStimThreadDividerData), rwAttr);
        a->sdDivider.setMember(0, ui_proto::kDividerLabelHash, 0x05, offsetof(OStimThreadDividerData, labelHash));

        // Leaf 7: OStimThreadHeaderData (8 fields)
        a->sdHeader.init(0x50537007u, sizeof(OStimThreadHeaderData), rwAttr);
        a->sdHeader.setMember(0, ui_proto::kHdrNameHash,  0x05, offsetof(OStimThreadHeaderData, nameHash));
        a->sdHeader.setMember(1, ui_proto::kHdrSubHash,   0x05, offsetof(OStimThreadHeaderData, subHash));
        a->sdHeader.setMember(2, ui_proto::kHdrAcceptLbl, 0x05, offsetof(OStimThreadHeaderData, acceptLbl));
        a->sdHeader.setMember(3, ui_proto::kHdrBackLbl,   0x05, offsetof(OStimThreadHeaderData, backLbl));
        a->sdHeader.setMember(4, ui_proto::kHdrAvatarTex, 0x1F, offsetof(OStimThreadHeaderData, avatarTex));
        a->sdHeader.setMember(5, ui_proto::kHdrIsTyping,  0x00, offsetof(OStimThreadHeaderData, isTyping));
        a->sdHeader.setMember(6, ui_proto::kHdrAcceptVis, 0x00, offsetof(OStimThreadHeaderData, acceptVis));
        a->sdHeader.setMember(7, ui_proto::kHdrBackVis,   0x00, offsetof(OStimThreadHeaderData, backVis));

        // Register all 7 leaf structures with RAGE parManager
        using FnRegStruct = void* (*)(void* staticData, void* callbacks);
        auto regStruct = reinterpret_cast<FnRegStruct>(fnParRegister_);

        void* psTile = nullptr;
        void* psRow  = nullptr;
        void* psResp = nullptr;
        void* psBody = nullptr;
        void* psMsg  = nullptr;
        void* psDiv  = nullptr;
        void* psHdr  = nullptr;
        void* psRoot = nullptr;

        if (!registerAllStructuresSeh(a, regStruct, psTile, psRow, psResp, psBody, psMsg, psDiv, psHdr, psRoot)) {
            VirtualFree(a, 0, MEM_RELEASE);
            return false;
        }

        // Extract parMember* pointers for bannerName and bannerVis from registered psRoot
        // (parStructure+0x20 is parMember** array, +0x28 is uint16_t count, member+0x08 -> CommonData+0x18 = nameHash)
        void** rootMembers = nullptr;
        uint16_t rootMemberCount = 0;
        if (!hooks::guardedPeek(reinterpret_cast<uintptr_t>(psRoot) + 0x20u, &rootMembers, sizeof(rootMembers)) ||
            !hooks::guardedPeek(reinterpret_cast<uintptr_t>(psRoot) + 0x28u, &rootMemberCount, sizeof(rootMemberCount)) ||
            !rootMembers || rootMemberCount < 2) {
            VirtualFree(a, 0, MEM_RELEASE);
            return false;
        }
        void* pmBannerName = nullptr;
        void* pmBannerVis  = nullptr;
        for (uint16_t mi = 0; mi < rootMemberCount; ++mi) {
            void* pm = nullptr;
            void* common = nullptr;
            uint32_t mHash = 0;
            if (hooks::guardedPeek(reinterpret_cast<uintptr_t>(rootMembers + mi), &pm, sizeof(void*)) && pm &&
                hooks::guardedPeek(reinterpret_cast<uintptr_t>(pm) + 0x08u, &common, sizeof(void*)) && common &&
                hooks::guardedPeek(reinterpret_cast<uintptr_t>(common) + 0x18u, &mHash, sizeof(uint32_t))) {
                if (mHash == ui_proto::kFldBannerName) pmBannerName = pm;
                else if (mHash == ui_proto::kFldBannerVis) pmBannerVis = pm;
            }
        }
        if (!pmBannerName || !pmBannerVis) {
            VirtualFree(a, 0, MEM_RELEASE);
            return false;
        }

        a->fakeBannerName.vtbl      = reinterpret_cast<void*>(addrParPropVtbl_);
        a->fakeBannerName.parMember = pmBannerName;
        a->fakeBannerName.dataPtr   = &a->data.bannerName;

        a->fakeBannerVis.vtbl       = reinterpret_cast<void*>(addrParPropVtbl_);
        a->fakeBannerVis.parMember  = pmBannerVis;
        a->fakeBannerVis.dataPtr    = &a->data.bannerVis;

        // Create, bind, and register our persistent DataModel root node
        if (!createAndRegisterRootSeh(a, psRoot)) {
            VirtualFree(a, 0, MEM_RELEASE);
            return false;
        }

        a->registered = 1;
        arena_ = a;

        std::snprintf(envBuf, sizeof(envBuf), "%llX",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(a)));
        SetEnvironmentVariableA(kPhoneArenaEnv, envBuf);
        return true;
    }

    bool registerAllStructuresSeh(PersistentPhoneArena* a, void* (*regStruct)(void*, void*),
                                  void*& psTile, void*& psRow, void*& psResp, void*& psBody,
                                  void*& psMsg, void*& psDiv, void*& psHdr, void*& psRoot) {
        __try {
            void* psListStub = regStruct(&a->sdListStub.sd, nullptr);
            if (!psListStub) return false;
            a->sdMessage.blob.members[3].extra24 = reinterpret_cast<uint64_t>(psListStub);

            psTile = regStruct(&a->sdHomeTile.sd, nullptr);
            psRow  = regStruct(&a->sdContactRow.sd, nullptr);
            psResp = regStruct(&a->sdResponse.sd, nullptr);
            psBody = regStruct(&a->sdBody.sd, nullptr);
            psMsg  = regStruct(&a->sdMessage.sd, nullptr);
            psDiv  = regStruct(&a->sdDivider.sd, nullptr);
            psHdr  = regStruct(&a->sdHeader.sd, nullptr);
            if (!psTile || !psRow || !psResp || !psBody || !psMsg || !psDiv || !psHdr) return false;

            const uint64_t rwAttr = static_cast<uint64_t>(addrParRwAttr_);
            a->sdRoot.init(ui_proto::kOStimPhoneRoot, sizeof(OStimPhoneRootData), rwAttr);
            // Index 0 & 1 MUST remain bannerName & bannerVis so FakeParProp extracts them deterministically
            a->sdRoot.setMember(0,  ui_proto::kFldBannerName,     0x05, offsetof(OStimPhoneRootData, bannerName));
            a->sdRoot.setMember(1,  ui_proto::kFldBannerVis,      0x00, offsetof(OStimPhoneRootData, bannerVis));
            a->sdRoot.setMember(2,  ui_proto::kFldHomeTile,       0x0C, offsetof(OStimPhoneRootData, homeTile),       reinterpret_cast<uint64_t>(psTile));
            a->sdRoot.setMember(3,  ui_proto::kFldActiveRow,      0x0C, offsetof(OStimPhoneRootData, activeRow),      reinterpret_cast<uint64_t>(psRow));
            a->sdRoot.setMember(4,  ui_proto::kFldEmptyRow,       0x0C, offsetof(OStimPhoneRootData, emptyRow),       reinterpret_cast<uint64_t>(psRow));
            a->sdRoot.setMember(5,  ui_proto::kFldHeader,         0x0C, offsetof(OStimPhoneRootData, header),         reinterpret_cast<uint64_t>(psHdr));
            a->sdRoot.setMember(6,  ui_proto::kFldActSummon,      0x0C, offsetof(OStimPhoneRootData, actSummon),      reinterpret_cast<uint64_t>(psResp));
            a->sdRoot.setMember(7,  ui_proto::kFldActDismiss,     0x0C, offsetof(OStimPhoneRootData, actDismiss),     reinterpret_cast<uint64_t>(psResp));
            a->sdRoot.setMember(8,  ui_proto::kFldActDelete,      0x0C, offsetof(OStimPhoneRootData, actDelete),      reinterpret_cast<uint64_t>(psResp));
            a->sdRoot.setMember(9,  ui_proto::kFldInfoMsg,        0x0C, offsetof(OStimPhoneRootData, infoMsg),        reinterpret_cast<uint64_t>(psMsg));
            a->sdRoot.setMember(10, ui_proto::kFldInfoBody,       0x0C, offsetof(OStimPhoneRootData, infoBody),       reinterpret_cast<uint64_t>(psBody));
            a->sdRoot.setMember(11, ui_proto::kFldDivider,        0x0C, offsetof(OStimPhoneRootData, divider),        reinterpret_cast<uint64_t>(psDiv));
            a->sdRoot.setMember(12, ui_proto::kFldListSuggested,  0x0C, offsetof(OStimPhoneRootData, listSuggested),  reinterpret_cast<uint64_t>(psListStub));
            a->sdRoot.setMember(13, ui_proto::kFldListMessages,   0x0C, offsetof(OStimPhoneRootData, listMessages),   reinterpret_cast<uint64_t>(psListStub));
            a->sdRoot.setMember(14, ui_proto::kFldThreadMessages, 0x0C, offsetof(OStimPhoneRootData, threadMessages), reinterpret_cast<uint64_t>(psListStub));
            a->sdRoot.setMember(15, ui_proto::kFldActRename,      0x0C, offsetof(OStimPhoneRootData, actRename),      reinterpret_cast<uint64_t>(psResp));
            for (size_t i = 0; i < phone_const::kMaxPhoneContacts; ++i) {
                a->sdRoot.setMember(16 + i,
                                    ui_proto::kFldContactRowBase + static_cast<uint32_t>(i),
                                    0x0C,
                                    static_cast<uint32_t>(offsetof(OStimPhoneRootData, contactRows) +
                                                          i * sizeof(OStimContactRowData)),
                                    reinterpret_cast<uint64_t>(psRow));
            }
            psRoot = regStruct(&a->sdRoot.sd, nullptr);
            return psRoot != nullptr;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    bool createAndRegisterRootSeh(PersistentPhoneArena* a, void* psRoot) {
        __try {
            void* dmMgr = nullptr;
            if (!hooks::guardedPeek(addrDataModelMgr_, &dmMgr, sizeof(dmMgr)) || !dmMgr) return false;

            using FnCreate = void (*)(DmSharedPtr* outSp, const uint32_t* rootHash);
            // Verified 1.0.2.1 ParBindDmNode (0x01B18240):
            //   mov [rcx+0x4B8], rdx  (dataPtr)
            //   mov [rcx+0x4C0], r8   (parStructure*)
            //   mov [rcx+0x4C8], r9d  (flags)
            using FnBind   = void (*)(void* node, void* dataPtr, void* parStruct, uint32_t flags);
            using FnReg    = void (*)(void* dmMgr, DmSharedPtr* sp);

            const uint32_t rootHash = ui_proto::kOStimPhoneRoot;
            DmSharedPtr sp{};
            reinterpret_cast<FnCreate>(fnParCreateNode_)(&sp, &rootHash);
            if (!sp.node || !sp.ctrl) return false;

            reinterpret_cast<FnBind>(fnParBindNode_)(sp.node, &a->data, psRoot, 0u);

            // Upcast ParDataModelNode* -> IDataModelNode* (+0x08) before RegisterRoot, matching
            // the engine caller (0x014E7238: lea r14, [rax + 8]). RegisterRoot reads rootHash at
            // [subobj+0x4A8] and vtable2 at [subobj+0x18]; unadjusted sp.node caused +0x2302360 AV.
            DmSharedPtr baseSp{reinterpret_cast<uint8_t*>(sp.node) + 8u, sp.ctrl};

            // Bump strong refcount at ctrl+0x08 BEFORE RegisterRoot because RegisterRoot consumes
            // one strong ref while storing a weak_ptr in the DataModel registry!
            InterlockedIncrement(reinterpret_cast<volatile LONG*>(
                reinterpret_cast<uintptr_t>(baseSp.ctrl) + 8u));
            a->rootNode = baseSp;

            DmSharedPtr callSp = baseSp;
            reinterpret_cast<FnReg>(fnRegisterRoot_)(dmMgr, &callSp);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // ---- Sync Backing Structs & Localized Text Ring (Caller holds mtx_) ----
    void setArenaText(uint32_t hash, const char* utf8) {
        if (!arena_ || hash < ui_proto::kTxtBase) return;
        const size_t idx = static_cast<size_t>(hash - ui_proto::kTxtBase);
        if (idx >= ui_proto::kMaxPhoneTextSlots) return;
        std::snprintf(arena_->textBufs[idx], sizeof(arena_->textBufs[idx]), "%s", utf8 ? utf8 : "");
    }

    void refreshTextBuffersLocked() {
        if (!arena_) return;
        using i18n::Str;
        using i18n::tr;

        setArenaText(ui_proto::kTxtAppName,         tr(Str::PhoneAppTitle));
        setArenaText(ui_proto::kTxtSectionActive,   tr(Str::PhoneStatusActive));
        setArenaText(ui_proto::kTxtSectionContacts, tr(Str::PhoneAppTitle));
        setArenaText(ui_proto::kTxtEmptyTitle,      tr(Str::PhoneEmptyContacts));
        setArenaText(ui_proto::kTxtEmptySub,        tr(Str::PhoneEmptyHint));
        setArenaText(ui_proto::kTxtActSummon,        tr(Str::PhoneCallOver));
        setArenaText(ui_proto::kTxtActDismiss,       tr(Str::PhoneDismiss));
        setArenaText(ui_proto::kTxtActRename,        tr(Str::PhoneRename));
        setArenaText(ui_proto::kTxtActDelete,        tr(Str::PhoneDelete));
        setArenaText(ui_proto::kTxtActDeleteConfirm, tr(Str::PhoneConfirmDelete));
        setArenaText(ui_proto::kTxtPromptInstantInvite, tr(Str::PromptInstantInvite));

        if (sm_.activeCompanionId() != 0) {
            setArenaText(ui_proto::kTxtQuickDismissNm,  tr(Str::PhoneDismiss));
            setArenaText(ui_proto::kTxtQuickDismissSub, activeCompanionName_.c_str());
        } else {
            setArenaText(ui_proto::kTxtQuickDismissNm,  "");
            setArenaText(ui_proto::kTxtQuickDismissSub, "");
        }

        const auto& list = sm_.contacts();
        const size_t count = std::min(list.size(), phone_const::kMaxPhoneContacts);
        for (size_t i = 0; i < count; ++i) {
            const auto& c = list[i];
            setArenaText(ui_proto::kTxtRowNameBase + static_cast<uint32_t>(i), c.name.c_str());
            char sub[128];
            std::snprintf(sub, sizeof(sub), "%s | %s",
                          tr(c.isFemale ? Str::GenderFemale : Str::GenderMale),
                          tr(c.isActiveCompanion ? Str::PhoneStatusActive : Str::PhoneStatusSaved));
            setArenaText(ui_proto::kTxtRowSubBase + static_cast<uint32_t>(i), sub);
        }

        const PhoneContactItem* sel = sm_.selectedContact();
        if (sel) {
            setArenaText(ui_proto::kTxtDetailName, sel->name.c_str());
            setArenaText(ui_proto::kTxtDetailSub,
                         tr(sel->isActiveCompanion ? Str::PhoneStatusActive : Str::PhoneStatusSaved));
            char body[156];
            std::snprintf(body, sizeof(body), "%s | %s",
                          tr(sel->isFemale ? Str::GenderFemale : Str::GenderMale),
                          tr(sel->isActiveCompanion ? Str::PhoneStatusActive : Str::PhoneStatusSaved));
            setArenaText(ui_proto::kTxtDetailBody, body);
            setArenaText(ui_proto::kTxtDetailDivider, tr(Str::PhoneAppTitle));
        } else {
            setArenaText(ui_proto::kTxtDetailName,    tr(Str::PhoneAppTitle));
            setArenaText(ui_proto::kTxtDetailSub,     "");
            setArenaText(ui_proto::kTxtDetailBody,    tr(Str::PhoneEmptyContacts));
            setArenaText(ui_proto::kTxtDetailDivider, "");
        }
    }

    void syncArenaDataLocked() {
        if (!arena_) return;
        auto& d = arena_->data;

        d.bannerName         = ui_proto::kTxtAppName;
        d.bannerVis          = 1;
        d.homeTile.appId     = phone_const::kOStimAppId;
        d.homeTile.iconTex   = phone_icon::PhoneIconRedirector::instance().homeAppIconTexKey();
        d.homeTile.isEnabled = 1;
        d.homeTile.hasNotif  = (sm_.activeCompanionId() != 0 || !sm_.contacts().empty()) ? 1 : 0;
        d.homeTile.isPulsing = 0;

        const auto& list = sm_.contacts();
        const size_t count = std::min(list.size(), phone_const::kMaxPhoneContacts);
        const bool hasComp = (sm_.activeCompanionId() != 0);

        d.listSuggested.count  = hasComp ? 1 : 0;
        d.listMessages.count   = static_cast<int32_t>(count == 0 ? 1 : count);
        d.threadMessages.count = 5;  // Contextual Summon/Dismiss + Rename + Delete + Info + Divider

        auto resolveAvatar = [](const PhoneContactItem& c) -> uint64_t {
            const uint64_t boundKey = phone_icon::PhoneIconRedirector::instance().portraitTexKeyForContact(c.id);
            return phone_icon::resolveContactAvatarTex(
                c.avatarTexKey, boundKey, c.isFemale,
                ui_proto::kTexAvatarFemale, ui_proto::kTexAvatarMale);
        };

        // Quick-dismiss row (Suggested section when companion active; match active companion's portrait/gender)
        uint64_t compAvatar = ui_proto::kTexAvatarFemale;
        if (hasComp) {
            for (const auto& c : list) {
                if (c.id == sm_.activeCompanionId()) {
                    compAvatar = resolveAvatar(c);
                    break;
                }
            }
        }
        d.activeRow             = OStimContactRowData{};
        d.activeRow.itemId      = phone_const::kActionDismissId;
        d.activeRow.nameHash    = ui_proto::kTxtQuickDismissNm;
        d.activeRow.previewHash = ui_proto::kTxtQuickDismissSub;
        d.activeRow.avatarTex   = compAvatar;
        d.activeRow.unreadDot   = 1;

        // Empty-state info row
        d.emptyRow             = OStimContactRowData{};
        d.emptyRow.itemId      = phone_const::kEmptyInfoRowId;
        d.emptyRow.nameHash    = ui_proto::kTxtEmptyTitle;
        d.emptyRow.previewHash = ui_proto::kTxtEmptySub;
        d.emptyRow.avatarTex   = ui_proto::kTexAvatarFemale;

        // Saved contacts list rows
        for (size_t i = 0; i < count; ++i) {
            const auto& c = list[i];
            auto& row       = d.contactRows[i];
            row             = OStimContactRowData{};
            row.itemId      = phone_const::makeContactRowId(i);
            row.nameHash    = ui_proto::kTxtRowNameBase + static_cast<uint32_t>(i);
            row.previewHash = ui_proto::kTxtRowSubBase  + static_cast<uint32_t>(i);
            row.avatarTex   = resolveAvatar(c);
            row.unreadDot   = c.isActiveCompanion ? 1 : 0;
        }

        // Detail screen header & action bubbles
        const PhoneContactItem* sel = sm_.selectedContact();
        const uint64_t selAvatar = sel ? resolveAvatar(*sel) : ui_proto::kTexAvatarFemale;

        d.header           = OStimThreadHeaderData{};
        d.header.nameHash  = ui_proto::kTxtDetailName;
        d.header.subHash   = 0u;  // 0x7CECD7BD is group-chat member count (0 = hide "X Members" subtitle)
        d.header.avatarTex = selAvatar;
        d.header.acceptLbl = ui_proto::kTxtPromptSelect;
        d.header.acceptVis = 1;
        d.header.backLbl   = ui_proto::kTxtPromptBack;
        d.header.backVis   = 1;

        d.actSummon           = OStimThreadResponseData{};
        d.actSummon.actionId  = phone_const::kActionSummonId;
        d.actSummon.labelHash = ui_proto::kTxtActSummon;

        d.actDismiss           = OStimThreadResponseData{};
        d.actDismiss.actionId  = phone_const::kActionDismissId;
        d.actDismiss.labelHash = ui_proto::kTxtActDismiss;

        d.actRename           = OStimThreadResponseData{};
        d.actRename.actionId  = phone_const::kActionRenameId;
        d.actRename.labelHash = ui_proto::kTxtActRename;

        d.actDelete           = OStimThreadResponseData{};
        d.actDelete.actionId  = phone_const::kActionDeleteId;
        d.actDelete.labelHash = lastDeleteArmed_ ? ui_proto::kTxtActDeleteConfirm : ui_proto::kTxtActDelete;

        d.infoMsg                = OStimThreadMessageData{};
        d.infoMsg.msgId          = ui_proto::kDetailInfoMsgId;
        d.infoMsg.senderHash     = ui_proto::kTxtDetailName;
        d.infoMsg.bodyList.count = 1;
        d.infoMsg.avatarTex      = selAvatar;

        d.infoBody          = OStimThreadBodyData{};
        d.infoBody.textHash = ui_proto::kTxtDetailBody;

        d.divider           = OStimThreadDividerData{};
        d.divider.labelHash = ui_proto::kTxtDetailDivider;
    }

    // ---- Native Engine Helpers (SEH-guarded) ----
    bool pollPhoneActive() const {
        if (!addrAppMgr_ || !fnIsAppActive_) return false;
        __try {
            void* appMgr = nullptr;
            if (!hooks::guardedPeek(addrAppMgr_, &appMgr, sizeof(appMgr)) || !appMgr) return false;
            void* entries = nullptr;
            uint16_t count = 0;
            if (!hooks::guardedPeek(reinterpret_cast<uintptr_t>(appMgr) + 0x20u, &entries, sizeof(entries)) ||
                !hooks::guardedPeek(reinterpret_cast<uintptr_t>(appMgr) + 0x28u, &count, sizeof(count)) ||
                !entries || count == 0) {
                return false;
            }
            using FnIsAct = bool (*)(void*, uint16_t, uint32_t);
            return reinterpret_cast<FnIsAct>(fnIsAppActive_)(entries, count, ui_proto::kChannelCellphone);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    uint32_t pollCurrentPage() const {
        if (!addrAppMgr_ || !fnGetCurPage_) return 0u;
        __try {
            void* appMgr = nullptr;
            if (!hooks::guardedPeek(addrAppMgr_, &appMgr, sizeof(appMgr)) || !appMgr) return 0u;
            void* entries = nullptr;
            uint16_t count = 0;
            if (!hooks::guardedPeek(reinterpret_cast<uintptr_t>(appMgr) + 0x20u, &entries, sizeof(entries)) ||
                !hooks::guardedPeek(reinterpret_cast<uintptr_t>(appMgr) + 0x28u, &count, sizeof(count)) ||
                !entries || count == 0) {
                return 0u;
            }
            uint32_t outPage = 0u;
            using FnCurPage = void (*)(void*, uint16_t, uint32_t*, uint32_t);
            reinterpret_cast<FnCurPage>(fnGetCurPage_)(entries, count, &outPage, ui_proto::kChannelCellphone);
            return outPage;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0u;
        }
    }

    void fireCellphoneTransition(uint32_t transHash) const {
        if (!fnFireTransition_) return;
        __try {
            using FnFire = bool (*)(uint32_t channel, uint32_t trans);
            reinterpret_cast<FnFire>(fnFireTransition_)(ui_proto::kChannelCellphone, transHash);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    void notifyPath(const uint32_t* segs, size_t segCount) const {
        if (!addrDataModelMgr_ || !fnBuildPath_ || !fnNotifyProp_ || !segs || segCount < 2) return;
        __try {
            void* dmMgr = nullptr;
            if (!hooks::guardedPeek(addrDataModelMgr_, &dmMgr, sizeof(dmMgr)) || !dmMgr) return;
            uint32_t built[2] = {};
            using FnBuild  = void (*)(uint32_t* out2, const uint32_t* segs, size_t n);
            using FnNotify = void (*)(void* dmMgr, const uint32_t* built2);
            reinterpret_cast<FnBuild>(fnBuildPath_)(built, segs, segCount);
            reinterpret_cast<FnNotify>(fnNotifyProp_)(dmMgr, built);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    void notifyHomeBanner() const {
        const uint32_t p1[2] = {ui_proto::kRootHomeScreen, ui_proto::kHomeBannerVis};
        const uint32_t p2[2] = {ui_proto::kRootHomeScreen, ui_proto::kHomeBannerName};
        const uint32_t p3[2] = {ui_proto::kRootHomeScreen, ui_proto::kHomeBannerTitle};
        notifyPath(p1, 2);
        notifyPath(p2, 2);
        notifyPath(p3, 2);
    }

    void notifyHostList() const {
        const uint32_t pSugCnt[3] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldListSuggested, ui_proto::kListCountField};
        const uint32_t pSug[2]    = {ui_proto::kOStimPhoneRoot, ui_proto::kFldListSuggested};
        const uint32_t pMsg[2]    = {ui_proto::kOStimPhoneRoot, ui_proto::kFldListMessages};
        notifyPath(pSugCnt, 3);
        notifyPath(pSug, 2);
        notifyPath(pMsg, 2);
    }

    void notifyHostDetailTextOnly() const {
        const uint32_t hdrFields[] = {
            ui_proto::kHdrNameHash, ui_proto::kHdrSubHash, ui_proto::kHdrAvatarTex,
            ui_proto::kHdrAcceptLbl, ui_proto::kHdrAcceptVis,
            ui_proto::kHdrBackLbl, ui_proto::kHdrBackVis
        };
        for (uint32_t f : hdrFields) {
            const uint32_t p[3] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldHeader, f};
            notifyPath(p, 3);
        }
        const uint32_t pDel[3]  = {ui_proto::kOStimPhoneRoot, ui_proto::kFldActDelete, ui_proto::kRespLabelHash};
        const uint32_t pBody[3] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldInfoBody, ui_proto::kBodyTextHash};
        notifyPath(pDel, 3);
        notifyPath(pBody, 3);
    }

    void notifyHostDetail() const {
        notifyHostDetailTextOnly();
        const uint32_t pThread[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldThreadMessages};
        notifyPath(pThread, 2);
    }

    static bool getPropPath(void* prop, UiPathBuffer& out) {
        if (!prop) return false;
        __try {
            out = UiPathBuffer{};
            void** vtbl = *reinterpret_cast<void***>(prop);
            if (!vtbl) return false;
            using FnGetPath = void (*)(void*, UiPathBuffer*);
            reinterpret_cast<FnGetPath>(vtbl[16])(prop, &out);
            return out.segs != nullptr && out.count > 0 && out.count <= 48;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    void* queryContainer(void* targetObj) const {
        if (!targetObj || !fnGetContainerUuid_) return nullptr;
        __try {
            uint32_t uuid = 0u;
            using FnGetUuid = void (*)(uint32_t*);
            reinterpret_cast<FnGetUuid>(fnGetContainerUuid_)(&uuid);
            void** vtbl = *reinterpret_cast<void***>(targetObj);
            if (!vtbl) return nullptr;
            using FnQi = void* (*)(void*, uint32_t*);
            return reinterpret_cast<FnQi>(vtbl[1])(targetObj, &uuid);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return nullptr;
        }
    }

    void insertChildItem(void* creator, void* container, const uint32_t* pathSegs, size_t segCount,
                         uint32_t templateHash, int insertIdx, bool notifyLayout) const {
        if (!creator || !container || !fnStatCreateWrap_ || !addrDataCtxVtbl_) return;
        __try {
            UiDataContext ctx{};
            ctx.vtbl      = reinterpret_cast<void*>(addrDataCtxVtbl_);
            ctx.flags08   = 1u;  // Verified 0x0100CD11: mov dword ptr [rbx + 8], 1 (absolute DataModel path)
            ctx.segs      = ctx.inlineSegs;
            ctx.count     = segCount;
            ctx.inlineCnt = static_cast<uint32_t>(segCount);
            for (size_t i = 0; i < segCount && i < 48; ++i) {
                ctx.inlineSegs[i] = pathSegs[i];
            }

            UiItemCreateReq req{};
            req.dataCtx      = &ctx;
            req.templateHash = templateHash;
            req.notifyLayout = notifyLayout ? 1u : 0u;

            using FnCreateWrap = void (*)(void* creator, void* container, const UiItemCreateReq* req, int idx);
            reinterpret_cast<FnCreateWrap>(fnStatCreateWrap_)(creator, container, &req, insertIdx);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    void clearContainer(void* creator, void* container) const {
        if (!creator || !container || !fnItemClear_) return;
        __try {
            using FnClear = void (*)(void* creator, void* container);
            reinterpret_cast<FnClear>(fnItemClear_)(creator, container);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static bool isHeaderRedirectField(uint32_t f) {
        return f == ui_proto::kHdrNameHash  || f == ui_proto::kHdrSubHash   ||
               f == ui_proto::kHdrAvatarTex || f == ui_proto::kHdrIsTyping  ||
               f == ui_proto::kHdrAcceptLbl || f == ui_proto::kHdrAcceptVis ||
               f == ui_proto::kHdrBackLbl   || f == ui_proto::kHdrBackVis;
    }

    // ---- 6 Hook Callbacks (Static -> Instance) ----
    static uint64_t hookOnFullRefresh(void* creator, void* listProp, void* targetObj,
                                      uint64_t, uint64_t, uint64_t) {
        auto& self = instance();
        using FnOrig = uint64_t (*)(void*, void*, void*);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[0].stub->tramp);

        UiPathBuffer pb{};
        if (!getPropPath(listProp, pb)) return orig(creator, listProp, targetObj);

        const uint32_t r0 = pb.segs[0];
        const uint32_t r1 = (pb.count >= 2) ? pb.segs[1] : 0u;
        const uint32_t rLast = pb.segs[pb.count - 1];

        // Case A: Home Screen App Grid -> let vanilla run first, then append our OStim tile at the live tail!
        if (pb.count == 2 && r0 == ui_proto::kRootHomeScreen && r1 == ui_proto::kHomeGridList) {
            const uint64_t res = orig(creator, listProp, targetObj);
            if (!self.appEnabled_.load(std::memory_order_acquire)) {
                return res;
            }
            if (!self.inOuterRefresh_.exchange(true, std::memory_order_acq_rel)) {
                void* container = self.queryContainer(targetObj);
                if (container) {
                    uint32_t liveCount = 0;
                    if (hooks::guardedPeek(reinterpret_cast<uintptr_t>(container) + 0x16Cu, &liveCount, 4)) {
                        // Also ensure root is registered synchronously on the UI thread (in case
                        // startup scriptMain cross-thread registration was deferred or dropped).
                        self.ensureRootRegisteredOnUiThreadSeh();
                        const uint32_t tilePath[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldHomeTile};
                        // notifyLayout=false prevents the phone home grid from auto-scrolling/jumping
                        // focus straight down to the newly appended OStim Contacts tile on phone open.
                        self.insertChildItem(creator, container, tilePath, 2, 0u,
                                             static_cast<int>(liveCount), false);
                        char lbuf[160];
                        std::snprintf(lbuf, sizeof(lbuf),
                                      "[OStimGTA] phone: home tile appended (idx=%u, appId=0x%08X, icon=0x%016llX)",
                                      liveCount,
                                      static_cast<unsigned>(phone_const::kOStimAppId),
                                      static_cast<unsigned long long>(
                                          phone_icon::PhoneIconRedirector::instance().homeAppIconTexKey()));
                        self.enqueueDiagLog(lbuf);
                    }
                }
                self.inOuterRefresh_.store(false, std::memory_order_release);
            }
            return res;
        }

        // Case B: Nested IncomingMessage body list inside our ContactDetail screen (separate re-entrancy guard!)
        if (rLast == ui_proto::kMsgBodyList &&
            (r0 == ui_proto::kOStimPhoneRoot || r0 == ui_proto::kRootTextMessenger)) {
            PhoneAppScreen sc = PhoneAppScreen::Closed;
            {
                std::lock_guard<std::mutex> lk(self.mtx_);
                sc = self.sm_.screen();
            }
            if (sc == PhoneAppScreen::ContactDetail) {
                if (!self.inNestedRefresh_.exchange(true, std::memory_order_acq_rel)) {
                    void* container = self.queryContainer(targetObj);
                    if (container) {
                        self.clearContainer(creator, container);
                        const uint32_t bodyPath[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldInfoBody};
                        self.insertChildItem(creator, container, bodyPath, 2, ui_proto::kTplMsgBodyItem, 0, true);
                    }
                    self.inNestedRefresh_.store(false, std::memory_order_release);
                    return 2u;
                }
            }
        }

        // Case C: WhatUp Host Screen lists strictly while OStim app is open
        // (Matches both canonicalized [kOStimPhoneRoot, kFldList*] and stock [kRootTextMessenger, kList*])
        const bool isHostListRoot = (pb.count == 2 &&
                                     (r0 == ui_proto::kRootTextMessenger || r0 == ui_proto::kOStimPhoneRoot));
        if (isHostListRoot) {
            PhoneAppScreen sc = PhoneAppScreen::Closed;
            size_t contactCount = 0;
            bool hasComp = false;
            bool selIsActiveComp = false;
            {
                std::lock_guard<std::mutex> lk(self.mtx_);
                sc           = self.sm_.screen();
                contactCount = std::min(self.sm_.contacts().size(), phone_const::kMaxPhoneContacts);
                hasComp      = (self.sm_.activeCompanionId() != 0);
                const PhoneContactItem* sel = self.sm_.selectedContact();
                selIsActiveComp = (sel != nullptr && sel->isActiveCompanion);
            }

            const bool isSuggested = (r1 == ui_proto::kListSuggested || r1 == ui_proto::kFldListSuggested);
            const bool isMessages  = (r1 == ui_proto::kListMessages  || r1 == ui_proto::kFldListMessages);
            const bool isThread    = (r1 == ui_proto::kThreadMessages || r1 == ui_proto::kFldThreadMessages);

            if (sc == PhoneAppScreen::ContactsList && (isSuggested || isMessages)) {
                if (!self.inOuterRefresh_.exchange(true, std::memory_order_acq_rel)) {
                    void* container = self.queryContainer(targetObj);
                    if (container) {
                        self.clearContainer(creator, container);
                        if (isSuggested) {
                            if (hasComp) {
                                const uint32_t p[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldActiveRow};
                                self.insertChildItem(creator, container, p, 2, 0u, 0, true);
                            }
                        } else {
                            if (contactCount == 0) {
                                const uint32_t p[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldEmptyRow};
                                self.insertChildItem(creator, container, p, 2, 0u, 0, true);
                            } else {
                                for (size_t i = 0; i < contactCount; ++i) {
                                    const uint32_t p[2] = {
                                        ui_proto::kOStimPhoneRoot,
                                        ui_proto::kFldContactRowBase + static_cast<uint32_t>(i)
                                    };
                                    self.insertChildItem(creator, container, p, 2, 0u,
                                                         static_cast<int>(i), i + 1 == contactCount);
                                }
                            }
                        }
                    }
                    self.inOuterRefresh_.store(false, std::memory_order_release);
                    if (isMessages) {
                        char lbuf[128];
                        std::snprintf(lbuf, sizeof(lbuf),
                                      "[OStimGTA] phone: populated ContactsList (contacts=%zu, activeComp=%d)",
                                      contactCount, hasComp ? 1 : 0);
                        self.enqueueDiagLog(lbuf);
                    }
                    return 2u;
                }
            } else if (sc == PhoneAppScreen::ContactDetail && isThread) {
                if (!self.inOuterRefresh_.exchange(true, std::memory_order_acq_rel)) {
                    void* container = self.queryContainer(targetObj);
                    if (container) {
                        self.clearContainer(creator, container);
                        int idx = 0;
                        if (selIsActiveComp) {
                            const uint32_t pDismiss[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldActDismiss};
                            self.insertChildItem(creator, container, pDismiss, 2, ui_proto::kTplResponse, idx++, false);
                        } else {
                            const uint32_t pSummon[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldActSummon};
                            self.insertChildItem(creator, container, pSummon, 2, ui_proto::kTplResponse, idx++, false);
                        }

                        const uint32_t pRename[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldActRename};
                        self.insertChildItem(creator, container, pRename, 2, ui_proto::kTplResponse, idx++, false);

                        const uint32_t pDelete[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldActDelete};
                        self.insertChildItem(creator, container, pDelete, 2, ui_proto::kTplResponse, idx++, false);

                        const uint32_t pMsg[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldInfoMsg};
                        self.insertChildItem(creator, container, pMsg, 2, ui_proto::kTplIncomingMsg, idx++, false);

                        const uint32_t pDiv[2] = {ui_proto::kOStimPhoneRoot, ui_proto::kFldDivider};
                        self.insertChildItem(creator, container, pDiv, 2, ui_proto::kTplDivider, idx++, true);
                    }
                    self.inOuterRefresh_.store(false, std::memory_order_release);
                    {
                        uint32_t selId = 0;
                        {
                            std::lock_guard<std::mutex> lk(self.mtx_);
                            selId = self.sm_.selectedContactId();
                        }
                        char lbuf[128];
                        std::snprintf(lbuf, sizeof(lbuf),
                                      "[OStimGTA] phone: populated ContactDetail (contact=%u, activeComp=%d)",
                                      selId, hasComp ? 1 : 0);
                        self.enqueueDiagLog(lbuf);
                    }
                    return 2u;
                }
            }
        }

        return orig(creator, listProp, targetObj);
    }

    static uint64_t hookOnCollectionChanged(void* creator, void* listProp, void* targetObj,
                                            void* changeArgs, uint64_t, uint64_t) {
        auto& self = instance();
        using FnOrig = uint64_t (*)(void*, void*, void*, void*);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[1].stub->tramp);

        UiPathBuffer pb{};
        if (getPropPath(listProp, pb) &&
            (pb.segs[0] == ui_proto::kRootTextMessenger || pb.segs[0] == ui_proto::kOStimPhoneRoot)) {
            if (self.appOpenAtomic_.load(std::memory_order_acquire)) {
                return 1u;  // Suppress vanilla incremental mutations while OStim owns host screen
            }
        }
        return orig(creator, listProp, targetObj, changeArgs);
    }

    static void tryRewriteHeaderPathSeh(UiPathBuffer* pb) {
        __try {
            if (!pb->segs || pb->segs[0] != ui_proto::kRootTextMessenger) return;
            if (pb->count == 2) {
                const uint32_t fld = pb->segs[1];
                if (isHeaderRedirectField(fld)) {
                    // Symmetric redirect for BOTH link and unlink:
                    // [0xFACE6FBE, hdrField] -> [kOStimPhoneRoot, kFldHeader, hdrField]
                    pb->data[0]   = ui_proto::kOStimPhoneRoot;
                    pb->data[1]   = ui_proto::kFldHeader;
                    pb->data[2]   = fld;
                    pb->segs      = pb->data;
                    pb->count     = 3;
                    pb->inlineCnt = 3;
                } else if (fld == ui_proto::kListSuggested || fld == ui_proto::kListMessages ||
                           fld == ui_proto::kThreadMessages) {
                    uint32_t dstFld = ui_proto::kFldListMessages;
                    if (fld == ui_proto::kListSuggested) dstFld = ui_proto::kFldListSuggested;
                    else if (fld == ui_proto::kThreadMessages) dstFld = ui_proto::kFldThreadMessages;
                    pb->data[0]   = ui_proto::kOStimPhoneRoot;
                    pb->data[1]   = dstFld;
                    pb->segs      = pb->data;
                    pb->count     = 2;
                    pb->inlineCnt = 2;
                }
            } else if (pb->count == 3 && pb->segs[1] == ui_proto::kListSuggested &&
                       pb->segs[2] == ui_proto::kListCountField) {
                // Suggested section visibility/count: [0xFACE6FBE, 0x101CA94A, 0x7342C67C] -> [kOStimPhoneRoot, kFldListSuggested, 0x7342C67C]
                pb->data[0]   = ui_proto::kOStimPhoneRoot;
                pb->data[1]   = ui_proto::kFldListSuggested;
                pb->data[2]   = ui_proto::kListCountField;
                pb->segs      = pb->data;
                pb->count     = 3;
                pb->inlineCnt = 3;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static uint64_t hookCanonicalizePath(UiPathBuffer* pb, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t) {
        auto& self = instance();
        using FnOrig = void (*)(UiPathBuffer*);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[2].stub->tramp);
        orig(pb);

        if (pb && self.headerRedirectActive_.load(std::memory_order_acquire)) {
            tryRewriteHeaderPathSeh(pb);
        }
        return 0;
    }

    static uint64_t hookUiPropPushS23(void* dstProp, void* srcProp, uint64_t flags,
                                      uint64_t a4, uint64_t a5, uint64_t a6) {
        auto& self = instance();
        using FnOrig = uint64_t (*)(void*, void*, uint64_t, uint64_t, uint64_t, uint64_t);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[3].stub->tramp);

        if (self.arena_ && srcProp && self.bannerOverrideAtomic_.load(std::memory_order_acquire)) {
            UiPathBuffer pb{};
            if (getPropPath(srcProp, pb) && pb.count == 2 && pb.segs[0] == ui_proto::kRootHomeScreen) {
                const uint32_t f = pb.segs[1];
                if (f == ui_proto::kHomeBannerName || f == ui_proto::kHomeBannerTitle) {
                    srcProp = &self.arena_->fakeBannerName;
                } else if (f == ui_proto::kHomeBannerVis) {
                    srcProp = &self.arena_->fakeBannerVis;
                }
            }
        }
        return orig(dstProp, srcProp, flags, a4, a5, a6);
    }

    static uint64_t hookPushEvent(void* evtMgr, uint32_t channelHash, void* evtStruct,
                                  uint64_t, uint64_t, uint64_t) {
        auto& self = instance();
        using FnOrig = uint64_t (*)(void*, uint32_t, void*);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[4].stub->tramp);

        if (channelHash == ui_proto::kChannelCellphone && evtStruct &&
            (self.appEnabled_.load(std::memory_order_acquire) ||
             self.appOpenAtomic_.load(std::memory_order_acquire))) {
            // Verified 24-byte UiScriptEvent layout in GTA VI 1.0.2.1 (0x01B96570 / 0x04035020 / 0x011CF120 / 0x04035030):
            //   +0x00 uint32_t eventTypeHash  (0x984750E7 Focused / 0xDA4D50F6 Unfocused / 0xB841988C Selected)
            //   +0x04 int32_t  intParam
            //   +0x08 uint32_t hashParam      (itemId / appId / hotkey action hash)
            //   +0x0C uint32_t pad0C
            //   +0x10 uint32_t extraHash
            //   +0x14 uint32_t pad14
            struct UiScriptEventRaw {
                uint32_t eventTypeHash;
                int32_t  intParam;
                uint32_t hashParam;
                uint32_t pad0C;
                uint32_t extraHash;
                uint32_t pad14;
            } rawEvt{};
            if (hooks::guardedPeek(reinterpret_cast<uintptr_t>(evtStruct), &rawEvt, sizeof(rawEvt))) {
                const uint64_t nowMs = GetTickCount64();

                PhoneEventResult dec{};
                PhoneAppScreen prevScr = PhoneAppScreen::Closed;
                PhoneAppScreen nextScr = PhoneAppScreen::Closed;
                {
                    std::lock_guard<std::mutex> lk(self.mtx_);
                    prevScr = self.sm_.screen();
                    dec = self.sm_.onCellphoneEvent(rawEvt.eventTypeHash, rawEvt.intParam, rawEvt.hashParam, nowMs);
                    nextScr = self.sm_.screen();
                    self.publishSmAtomicsLocked();
                    if (dec.cmd.type != PhoneAppCommandType::None && self.cmdQueue_.size() < 32) {
                        self.cmdQueue_.push_back(dec.cmd);
                    }
                    const bool notable = (prevScr != nextScr) ||
                                         (dec.cmd.type != PhoneAppCommandType::None);
                    if (notable && self.diagLogQueue_.size() < 48) {
                        char lbuf[160];
                        std::snprintf(lbuf, sizeof(lbuf),
                                      "[OStimGTA] phone: screen=%u->%u evt=0x%08X hash=0x%08X cmd=%u",
                                      static_cast<unsigned>(prevScr), static_cast<unsigned>(nextScr),
                                      rawEvt.eventTypeHash, rawEvt.hashParam,
                                      static_cast<unsigned>(dec.cmd.type));
                        self.diagLogQueue_.emplace_back(lbuf);
                    }
                }
                if (dec.consume) {
                    return 1u;  // Consumed by OStim phone app; do NOT forward to stock phone script
                }
            }
        }
        return orig(evtMgr, channelHash, evtStruct);
    }

    static uint64_t hookTextLookup(void* ctx, uint32_t textHash, uint64_t emptyIfMissing,
                                   uint64_t, uint64_t, uint64_t) {
        // Guard against re-entrancy / hook-chaining recursion cycles (e.g. sibling localization
        // mods hooking UiTextLookup 0x00B85CF0), which otherwise overflow the stack (0xC00000FD).
        static thread_local uint32_t s_depth    = 0;
        static thread_local uint32_t s_lastHash = 0;
        struct DepthGuard {
            uint32_t prevHash;
            explicit DepthGuard(uint32_t h) : prevHash(s_lastHash) {
                ++s_depth;
                s_lastHash = h;
            }
            ~DepthGuard() {
                s_lastHash = prevHash;
                --s_depth;
            }
        };

        auto& self = instance();
        using FnOrig = const char* (*)(void*, uint32_t, uint8_t);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[5].stub->tramp);

        if (s_depth > 0 && (textHash == s_lastHash || s_depth >= 6u)) {
            static std::atomic<bool> s_loggedCycle{false};
            if (!s_loggedCycle.exchange(true, std::memory_order_relaxed)) {
                char lbuf[160];
                std::snprintf(lbuf, sizeof(lbuf),
                              "[OStimGTA] phone: hookTextLookup re-entrancy cycle broken (hash=0x%08X depth=%u)",
                              textHash, s_depth);
                self.enqueueDiagLog(lbuf);
            }
            return reinterpret_cast<uint64_t>("");
        }

        if (s_depth == 0 && self.arena_) {
            // 1. Disjoint OStim custom text hash range (0x50538000..0x5053807F)
            if (textHash >= ui_proto::kTxtBase &&
                textHash < ui_proto::kTxtBase + static_cast<uint32_t>(ui_proto::kMaxPhoneTextSlots)) {
                const size_t idx = static_cast<size_t>(textHash - ui_proto::kTxtBase);
                return reinterpret_cast<uint64_t>(self.arena_->textBufs[idx]);
            }

            // 2. Scoped WhatUp shell section header overrides STRICTLY while OStim app is open
            if ((textHash == ui_proto::kTxtWhatUpSuggested ||
                 textHash == ui_proto::kTxtWhatUpMessages  ||
                 textHash == ui_proto::kTxtWhatUpAppName) &&
                self.appOpenAtomic_.load(std::memory_order_acquire)) {
                uint32_t mapped = ui_proto::kTxtAppName;
                if (textHash == ui_proto::kTxtWhatUpSuggested) mapped = ui_proto::kTxtSectionActive;
                else if (textHash == ui_proto::kTxtWhatUpMessages) mapped = ui_proto::kTxtSectionContacts;
                const size_t idx = static_cast<size_t>(mapped - ui_proto::kTxtBase);
                return reinterpret_cast<uint64_t>(self.arena_->textBufs[idx]);
            }
        }

        // Language-independent GTA VI UI text hash for the sink "[F] FRESHEN UP" prompt
        if (textHash == 0x1E151D3Cu) {
            self.lastFreshenPromptMs_.store(GetTickCount64(), std::memory_order_relaxed);
        }

        DepthGuard dg(textHash);
        return reinterpret_cast<uint64_t>(orig(ctx, textHash, static_cast<uint8_t>(emptyIfMissing & 1u)));
    }

    // Intercepts LocalizedText::Resolve (RVA 0x00C3F3E0) used by HUD::UI_PROMPT_SET_TEXT so our
    // disjoint 0x505380xx custom hashes resolve cleanly to localized UTF-8 prompt labels.
    static uint64_t hookLocTextResolve(void* selfObj, const char* overrideStr,
                                       uint64_t, uint64_t, uint64_t, uint64_t) {
        auto& self = instance();
        using FnOrig = void (*)(void*, const char*);
        auto orig = reinterpret_cast<FnOrig>(self.slots_[6].stub->tramp);

        if (self.arena_ && selfObj && !overrideStr) {
            uint32_t textHash = 0;
            if (hooks::guardedPeek(reinterpret_cast<uintptr_t>(selfObj) + 0x28u, &textHash, sizeof(textHash)) &&
                textHash >= ui_proto::kTxtBase &&
                textHash < ui_proto::kTxtBase + static_cast<uint32_t>(ui_proto::kMaxPhoneTextSlots)) {
                const size_t idx = static_cast<size_t>(textHash - ui_proto::kTxtBase);
                const char* customUtf8 = self.arena_->textBufs[idx];
                if (customUtf8[0] != '\0') {
                    auto* flagsByte = reinterpret_cast<uint8_t*>(selfObj) + 0x2Fu;
                    *flagsByte = static_cast<uint8_t>((*flagsByte) | 0x01u);
                    orig(selfObj, customUtf8);
                    return 0;
                }
            }
        }
        orig(selfObj, overrideStr);
        return 0;
    }

    void ensureRootRegisteredOnUiThreadSeh() {
        if (!arena_ || !arena_->rootNode.node || !arena_->rootNode.ctrl || !fnRegisterRoot_) return;
        if (uiThreadRegDone_.exchange(true, std::memory_order_acq_rel)) return;
        __try {
            void* dmMgr = nullptr;
            if (!hooks::guardedPeek(addrDataModelMgr_, &dmMgr, sizeof(dmMgr)) || !dmMgr) return;
            using FnReg = void (*)(void* dmMgr, DmSharedPtr* sp);
            InterlockedIncrement(reinterpret_cast<volatile LONG*>(
                reinterpret_cast<uintptr_t>(arena_->rootNode.ctrl) + 8u));
            DmSharedPtr callSp = arena_->rootNode;
            reinterpret_cast<FnReg>(fnRegisterRoot_)(dmMgr, &callSp);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    void enqueueDiagLog(const char* msg) {
        if (!msg) return;
        std::lock_guard<std::mutex> lk(mtx_);
        if (diagLogQueue_.size() < 48) diagLogQueue_.emplace_back(msg);
    }

    void publishSmAtomicsLocked() {
        const bool open = sm_.isAppOpen();
        appOpenAtomic_.store(open, std::memory_order_release);
        if (open) headerRedirectActive_.store(true, std::memory_order_release);
        bannerOverrideAtomic_.store(sm_.bannerOverrideActive(), std::memory_order_release);
    }

    // ---- Member State ----
    uintptr_t gameBase_           = 0;
    LogFn     log_                = nullptr;

    uintptr_t fnRegisterRoot_     = 0;
    uintptr_t fnBuildPath_        = 0;
    uintptr_t fnNotifyProp_       = 0;
    uintptr_t fnCanonicalize_     = 0;
    uintptr_t fnParRegister_      = 0;
    uintptr_t fnParCreateNode_    = 0;
    uintptr_t fnParBindNode_      = 0;
    uintptr_t fnStatRefresh_      = 0;
    uintptr_t fnStatCollChg_      = 0;
    uintptr_t fnStatCreateWrap_   = 0;
    uintptr_t fnItemClear_        = 0;
    uintptr_t fnPropPushS23_      = 0;
    uintptr_t fnPushEvent_        = 0;
    uintptr_t fnFireTransition_   = 0;
    uintptr_t fnIsAppActive_      = 0;
    uintptr_t fnGetCurPage_       = 0;
    uintptr_t fnTextLookup_       = 0;
    uintptr_t fnLocTextResolve_   = 0;
    uintptr_t fnPlayFrontSound_   = 0;
    uintptr_t fnGetContainerUuid_ = 0;

    uintptr_t addrDataModelMgr_   = 0;
    uintptr_t addrParManager_     = 0;
    uintptr_t addrParRwAttrKey_   = 0;
    uintptr_t addrParRwAttr_      = 0;
    uintptr_t addrDataCtxVtbl_    = 0;
    uintptr_t addrParPropVtbl_    = 0;
    uintptr_t addrScriptEventMgr_ = 0;
    uintptr_t addrAppMgr_         = 0;

    PersistentPhoneArena* arena_  = nullptr;

    AroundHookSlot slots_[7] = {
        {"__OSTIMGTA_PHN_REF_V1",  0x314645524E48504FULL, 15, 15, false, kOrigStatRefresh},
        {"__OSTIMGTA_PHN_CHG_V1",  0x314748434E48504FULL, 14, 14, false, kOrigStatCollChg},
        {"__OSTIMGTA_PHN_CAN_V1",  0x314E41434E48504FULL, 17, 17, false, kOrigCanonicalize},
        {"__OSTIMGTA_PHN_S23_V1",  0x313332534E48504FULL, 19, 19, false, kOrigPropPushS23},
        {"__OSTIMGTA_PHN_EVT_V1",  0x315456454E48504FULL, 19, 19, false, kOrigPushEvent},
        {"__OSTIMGTA_PHN_TXT_V1",  0x315458544E48504FULL, 18, 14, true,  kOrigTextLookup},
        {"__OSTIMGTA_PHN_LTX_V1",  0x3158544C4E48504FULL, 17, 17, false, kOrigLocTextResolve},
    };

    std::atomic<bool> installed_{false};
    std::atomic<bool> appEnabled_{true};
    std::atomic<uint64_t> lastFreshenPromptMs_{0ULL};
    std::atomic<bool> locTextInstalled_{false};
    std::atomic<bool> phoneActiveCached_{false};
    std::atomic<bool> appOpenAtomic_{false};
    std::atomic<bool> headerRedirectActive_{false};
    std::atomic<bool> bannerOverrideAtomic_{false};
    std::atomic<bool> inOuterRefresh_{false};
    std::atomic<bool> inNestedRefresh_{false};
    std::atomic<bool> uiThreadRegDone_{false};
    uint64_t          pendingHeaderUnlinkMs_  = 0;
    uint64_t          ignoreHomeResetUntilMs_ = 0;
    uint32_t          lastCurPage_            = 0;

    mutable std::mutex            mtx_;
    PhoneAppStateMachine          sm_;
    std::string                   activeCompanionName_;
    std::vector<PhoneAppCommand>  cmdQueue_;
    std::vector<std::string>      diagLogQueue_;
    HostCallbacks                 cb_;
    bool                          lastDeleteArmed_    = false;
    bool                          lastBannerNotified_ = false;
    bool                          structuralDirty_    = false;
};

#endif  // OSTIM_PENGVIN

}  // namespace ostim::phone_ui
