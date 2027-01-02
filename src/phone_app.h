// src/phone_app.h — Pure, platform-independent state machine for OStimGTA's Native
// In-Game Smartphone App ("OStim Contacts").
// Manages Home-screen tile focus/launch, Contacts list & Contact detail views,
// Back-before-Select event priority, focus-latch discipline, Back debounce,
// two-step Delete arm/confirm, and deferred UI rebuild signaling.
// Zero Win32/engine dependencies so it compiles cleanly in unit tests and PengVIn.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ostim {

namespace phone_const {

// Cellphone UI event channel & stock event-type hashes (verified in GTA VI 1.0.2.1).
constexpr uint32_t kChannelCellphone     = 0xC44A10D7u;  // CI_JOAAT("CELLPHONE")
constexpr uint32_t kEvtItemFocused       = 0x984750E7u;
constexpr uint32_t kEvtItemUnfocused     = 0xDA4D50F6u;
constexpr uint32_t kEvtItemSelected      = 0xB841988Cu;

// Verified cellphone action/hotkey hashes (probe v2 & v3).
constexpr uint32_t kActLaunchFocused     = 0xE15DE0A1u;  // Home screen Select/Launch
constexpr uint32_t kActAccept            = 0x5DAFDC72u;  // Sub-app Accept / Select / Send
constexpr uint32_t kActBack              = 0x728E4B44u;  // Sub-app Back (Ctrl / B)
constexpr uint32_t kActBackAlt           = 0x37418674u;  // Generic Back hotkey binding
constexpr uint32_t kActClosePhone        = 0xDE4D21CBu;  // Home screen Exit / Pocket phone
constexpr uint32_t kActExitApp           = 0xF3D4D121u;  // CI_JOAAT("exit_app")

// Verified cellphone transition hashes on channel CELLPHONE (probe v2 & v3).
constexpr uint32_t kTransOpenHome        = 0x7543087Au;
constexpr uint32_t kTransExitApp         = 0xF3D4D121u;
constexpr uint32_t kTransOpenMessenger   = 0xAEBD6A85u;  // UiTextMessengerApp list
constexpr uint32_t kTransOpenThread      = 0x88930F92u;  // UiTextMessengerApp detail
constexpr uint32_t kTransBackToList      = 0x696A83F2u;  // UiTextMessengerApp detail -> list

// Disjoint OStimGTA synthetic object/item IDs (guaranteed non-colliding with stock phone IDs).
constexpr uint32_t kOStimAppId           = 0x5053544Du;  // "OSTM" home-screen app tile ID
constexpr uint32_t kContactRowIdBase     = 0x50531000u;  // + slot index (0..127)
constexpr uint32_t kContactRowIdMask     = 0xFFFFFF00u;
constexpr uint32_t kActionSummonId       = 0x5053A001u;  // Call Over / Summon contact
constexpr uint32_t kActionDismissId      = 0x5053A002u;  // Dismiss active companion
constexpr uint32_t kActionDeleteId       = 0x5053A003u;  // Delete saved contact (two-step)
constexpr uint32_t kActionRenameId       = 0x5053A004u;  // Rename saved contact (opens inline editor)
constexpr uint32_t kEmptyInfoRowId       = 0x5053A009u;  // Placeholder row when 0 contacts

constexpr size_t   kMaxPhoneContacts     = 128;
constexpr size_t   kPhonePageSize        = 32;
constexpr uint64_t kBackDebounceMs       = 250ULL;
constexpr uint64_t kDeleteArmMinMs       = 250ULL;
constexpr uint64_t kDeleteArmTimeoutMs   = 4000ULL;

inline bool isBackOrExitHash(uint32_t h) {
    return h == kActBack || h == kActBackAlt || h == kActClosePhone || h == kActExitApp;
}

inline bool isSelectOrAcceptHash(uint32_t h) {
    return h == kActAccept || h == kActLaunchFocused;
}

inline uint32_t makeContactRowId(size_t slotIdx) {
    return kContactRowIdBase + static_cast<uint32_t>(slotIdx & 0xFFu);
}

inline bool isContactRowId(uint32_t id, size_t& outSlotIdx) {
    if ((id & kContactRowIdMask) != kContactRowIdBase) return false;
    const size_t idx = static_cast<size_t>(id & 0xFFu);
    if (idx >= kMaxPhoneContacts) return false;
    outSlotIdx = idx;
    return true;
}

}  // namespace phone_const

enum class PhoneAppScreen : uint8_t {
    Closed        = 0,  // Stock phone or pocketed
    HomeFocused   = 1,  // On phone Home screen with OStim tile focused
    ContactsList  = 2,  // Inside OStim Contacts list view (host: WhatUp list)
    ContactDetail = 3,  // Inside OStim Contact detail view (host: WhatUp thread)
};

enum class PhoneAppCommandType : uint8_t {
    None             = 0,
    OpenHostList     = 1,  // Launch WhatUp host list screen
    OpenHostDetail   = 2,  // Launch WhatUp host detail screen
    ReturnToHostList = 3,  // Return from detail to list screen
    ExitToHome       = 4,  // Exit host screen back to Home screen
    SummonContact    = 5,  // Spawn 1:1 contact & adopt as active companion
    DismissCompanion = 6,  // Dismiss currently active companion
    DeleteContact    = 7,  // Permanently delete saved contact & return to list
    RenameContact    = 8,  // Trigger inline rename prompt for selected contact
};

struct PhoneAppCommand {
    PhoneAppCommandType type      = PhoneAppCommandType::None;
    uint32_t            contactId = 0;
};

struct PhoneEventResult {
    bool            consume = false;  // Swallow event so stock phone scripts don't react
    PhoneAppCommand cmd{};
};

struct PhoneContactItem {
    uint32_t    id       = 0;
    std::string name;
    bool        isFemale = true;
    int         pieces   = 0;
    bool        isActiveCompanion = false;
    uint64_t    avatarTexKey      = 0;  // 0 = auto-resolve (bound RDS5 portrait or stock gender avatar)
    std::string portraitFile;
};

// Pure state machine for OStimGTA's native smartphone app.
class PhoneAppStateMachine {
public:
    PhoneAppStateMachine() = default;

    PhoneAppScreen screen() const { return screen_; }
    bool           isAppOpen() const {
        return screen_ == PhoneAppScreen::ContactsList || screen_ == PhoneAppScreen::ContactDetail;
    }
    bool           isHomeTileFocused() const { return screen_ == PhoneAppScreen::HomeFocused; }
    uint32_t       selectedContactId() const { return selectedContactId_; }
    uint32_t       lastFocusedId() const { return lastFocusedId_; }
    bool           bannerOverrideActive() const { return screen_ == PhoneAppScreen::HomeFocused; }

    bool isDeleteArmedFor(uint32_t contactId, uint64_t nowMs) const {
        if (deleteArmedContactId_ == 0 || deleteArmedContactId_ != contactId) return false;
        return (nowMs >= deleteArmedAtMs_) && (nowMs - deleteArmedAtMs_ <= phone_const::kDeleteArmTimeoutMs);
    }

    bool consumeUiDirty() {
        const bool d = uiDirty_;
        uiDirty_ = false;
        return d;
    }

    void markUiDirty() { uiDirty_ = true; }

    // Synchronizes contact roster (clamped to kMaxPhoneContacts) and active companion ID.
    void syncContacts(const std::vector<PhoneContactItem>& items, uint32_t activeCompanionContactId) {
        contacts_.clear();
        const size_t n = (items.size() < phone_const::kMaxPhoneContacts)
                             ? items.size()
                             : phone_const::kMaxPhoneContacts;
        contacts_.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            PhoneContactItem copy = items[i];
            copy.isActiveCompanion = (activeCompanionContactId != 0 && copy.id == activeCompanionContactId);
            contacts_.push_back(std::move(copy));
        }
        activeCompanionId_ = activeCompanionContactId;

        // If the currently viewed contact was deleted externally, step back to ContactsList cleanly.
        if (screen_ == PhoneAppScreen::ContactDetail && findContactById(selectedContactId_) == nullptr) {
            selectedContactId_    = 0;
            deleteArmedContactId_ = 0;
            screen_               = PhoneAppScreen::ContactsList;
            uiDirty_              = true;
        }
    }

    const std::vector<PhoneContactItem>& contacts() const { return contacts_; }
    uint32_t activeCompanionId() const { return activeCompanionId_; }

    // Pagination helpers for large contact rosters (up to kMaxPhoneContacts = 128).
    size_t pageCount() const {
        if (contacts_.empty()) return 1u;
        return (contacts_.size() + phone_const::kPhonePageSize - 1u) / phone_const::kPhonePageSize;
    }
    size_t currentPage() const {
        const size_t pc = pageCount();
        return (currentPage_ < pc) ? currentPage_ : (pc - 1u);
    }
    void setCurrentPage(size_t p) {
        const size_t pc = pageCount();
        const size_t clamped = (p < pc) ? p : (pc - 1u);
        if (clamped != currentPage_) {
            currentPage_ = clamped;
            uiDirty_     = true;
        }
    }
    void nextPage() { setCurrentPage(currentPage() + 1u); }
    void prevPage() { setCurrentPage(currentPage() > 0u ? currentPage() - 1u : 0u); }

    const PhoneContactItem* selectedContact() const {
        return findContactById(selectedContactId_);
    }

    // Immediate cleanup when phone is pocketed, world reloads, or DLL unloads.
    void resetAll() {
        screen_               = PhoneAppScreen::Closed;
        selectedContactId_    = 0;
        lastFocusedId_        = 0;
        deleteArmedContactId_ = 0;
        deleteArmedAtMs_      = 0;
        debounceUntilMs_      = 0;
        uiDirty_              = false;
    }

    // Periodic tick to expire delete confirmation timeout cleanly.
    void tick(uint64_t nowMs) {
        if (deleteArmedContactId_ != 0 && nowMs >= deleteArmedAtMs_ + phone_const::kDeleteArmTimeoutMs) {
            deleteArmedContactId_ = 0;
            deleteArmedAtMs_      = 0;
            uiDirty_              = true;
        }
    }

    // Processes an incoming CELLPHONE channel UI script event.
    // Follows clean-room spec strictly:
    //  1) Check Back/Exit hashes BEFORE Select/Accept hashes.
    //  2) Update lastFocusedId on ITEM_FOCUSED; do NOT clear on ITEM_UNFOCUSED or hotkeys.
    //  3) Apply brief debounce after screen transitions.
    //  4) Two-step Delete arm & confirm (250ms..4000ms window).
    PhoneEventResult onCellphoneEvent(uint32_t eventType, int32_t intParam,
                                      uint32_t hashParam, uint64_t nowMs) {
        PhoneEventResult res{};
        (void)intParam;

        // ---- 1. ITEM_UNFOCUSED: swallow while our app is open; never clear lastFocusedId! ----
        if (eventType == phone_const::kEvtItemUnfocused) {
            if (isAppOpen()) {
                res.consume = true;
            }
            return res;
        }

        // ---- 2. ITEM_FOCUSED: maintain focus latch accurately ----
        if (eventType == phone_const::kEvtItemFocused) {
            if (screen_ == PhoneAppScreen::Closed || screen_ == PhoneAppScreen::HomeFocused) {
                if (hashParam == phone_const::kOStimAppId) {
                    screen_        = PhoneAppScreen::HomeFocused;
                    lastFocusedId_ = phone_const::kOStimAppId;
                    res.consume    = true;  // Prevent stock home script from blanking banner
                    uiDirty_       = true;
                    return res;
                }
                // Moved focus onto a vanilla app tile (or 0): release our focus latch & banner override.
                if (screen_ == PhoneAppScreen::HomeFocused) {
                    screen_        = PhoneAppScreen::Closed;
                    lastFocusedId_ = 0;
                    uiDirty_       = true;
                }
                return res;
            }

            // Inside our app screens (ContactsList or ContactDetail): track our item focus and swallow.
            res.consume = true;
            size_t slot = 0;
            if (phone_const::isContactRowId(hashParam, slot) ||
                hashParam == phone_const::kActionSummonId ||
                hashParam == phone_const::kActionDismissId ||
                hashParam == phone_const::kActionRenameId ||
                hashParam == phone_const::kActionDeleteId ||
                hashParam == phone_const::kEmptyInfoRowId) {
                if (hashParam != phone_const::kActionDeleteId && deleteArmedContactId_ != 0) {
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    uiDirty_              = true;
                }
                lastFocusedId_ = hashParam;
            } else {
                // Unrelated stock ID while our view is open: reset lastFocusedId to 0 safely.
                lastFocusedId_ = 0;
            }
            return res;
        }

        // ---- 3. ITEM_SELECTED / HOTKEY ----
        if (eventType == phone_const::kEvtItemSelected) {
            // (A) ALWAYS check Back/Exit hashes BEFORE Select/Accept!
            if (phone_const::isBackOrExitHash(hashParam)) {
                if (screen_ == PhoneAppScreen::HomeFocused) {
                    // Closing phone from our focused home tile: clear override, let stock close phone!
                    screen_        = PhoneAppScreen::Closed;
                    lastFocusedId_ = 0;
                    uiDirty_       = true;
                    return res;
                }
                if (screen_ == PhoneAppScreen::ContactDetail) {
                    res.consume           = true;
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    selectedContactId_    = 0;
                    lastFocusedId_        = 0;
                    screen_               = PhoneAppScreen::ContactsList;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::ReturnToHostList;
                    return res;
                }
                if (screen_ == PhoneAppScreen::ContactsList) {
                    res.consume           = true;
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    selectedContactId_    = 0;
                    lastFocusedId_        = 0;
                    screen_               = PhoneAppScreen::Closed;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::ExitToHome;
                    return res;
                }
                return res;
            }

            // (B) Home screen launch of our app tile
            if (screen_ == PhoneAppScreen::HomeFocused) {
                const bool launchOurTile =
                    (hashParam == phone_const::kOStimAppId) ||
                    (phone_const::isSelectOrAcceptHash(hashParam) &&
                     lastFocusedId_ == phone_const::kOStimAppId);
                if (launchOurTile) {
                    res.consume           = true;
                    screen_               = PhoneAppScreen::ContactsList;
                    selectedContactId_    = 0;
                    lastFocusedId_        = contacts_.empty()
                                                ? phone_const::kEmptyInfoRowId
                                                : phone_const::makeContactRowId(0);
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::OpenHostList;
                    return res;
                }
                return res;
            }

            // (C) ContactsList screen actions
            if (screen_ == PhoneAppScreen::ContactsList) {
                res.consume = true;
                if (nowMs < debounceUntilMs_) return res;

                uint32_t targetId = hashParam;
                if (phone_const::isSelectOrAcceptHash(hashParam)) {
                    targetId = lastFocusedId_;
                }

                // Quick Dismiss row (if active companion is shown at top or focused)
                if (targetId == phone_const::kActionDismissId) {
                    if (activeCompanionId_ != 0) {
                        res.cmd.type      = PhoneAppCommandType::DismissCompanion;
                        res.cmd.contactId = activeCompanionId_;
                        debounceUntilMs_  = nowMs + phone_const::kBackDebounceMs;
                        uiDirty_          = true;
                    }
                    return res;
                }

                size_t slot = 0;
                if (phone_const::isContactRowId(targetId, slot) && slot < contacts_.size()) {
                    selectedContactId_    = contacts_[slot].id;
                    screen_               = PhoneAppScreen::ContactDetail;
                    lastFocusedId_        = phone_const::kActionSummonId;
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::OpenHostDetail;
                    res.cmd.contactId     = selectedContactId_;
                }
                return res;
            }

            // (D) ContactDetail screen actions (Summon / Dismiss / Two-Step Delete)
            if (screen_ == PhoneAppScreen::ContactDetail) {
                res.consume = true;
                if (nowMs < debounceUntilMs_) return res;

                uint32_t targetId = hashParam;
                if (phone_const::isSelectOrAcceptHash(hashParam)) {
                    targetId = lastFocusedId_;
                }

                if (targetId == phone_const::kActionSummonId && selectedContactId_ != 0) {
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::SummonContact;
                    res.cmd.contactId     = selectedContactId_;
                    return res;
                }

                if (targetId == phone_const::kActionDismissId) {
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::DismissCompanion;
                    res.cmd.contactId     = activeCompanionId_;
                    return res;
                }

                if (targetId == phone_const::kActionRenameId && selectedContactId_ != 0) {
                    deleteArmedContactId_ = 0;
                    deleteArmedAtMs_      = 0;
                    debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                    uiDirty_              = true;
                    res.cmd.type          = PhoneAppCommandType::RenameContact;
                    res.cmd.contactId     = selectedContactId_;
                    return res;
                }

                if (targetId == phone_const::kActionDeleteId && selectedContactId_ != 0) {
                    if (deleteArmedContactId_ == selectedContactId_ &&
                        nowMs >= deleteArmedAtMs_ + phone_const::kDeleteArmMinMs &&
                        nowMs <= deleteArmedAtMs_ + phone_const::kDeleteArmTimeoutMs) {
                        // Second press within [250ms, 4000ms]: execute Delete!
                        const uint32_t delId  = selectedContactId_;
                        deleteArmedContactId_ = 0;
                        deleteArmedAtMs_      = 0;
                        selectedContactId_    = 0;
                        lastFocusedId_        = 0;
                        screen_               = PhoneAppScreen::ContactsList;
                        debounceUntilMs_      = nowMs + phone_const::kBackDebounceMs;
                        uiDirty_              = true;
                        res.cmd.type          = PhoneAppCommandType::DeleteContact;
                        res.cmd.contactId     = delId;
                    } else if (deleteArmedContactId_ != selectedContactId_ ||
                               nowMs > deleteArmedAtMs_ + phone_const::kDeleteArmTimeoutMs) {
                        // First press (or expired arm): arm delete confirmation.
                        deleteArmedContactId_ = selectedContactId_;
                        deleteArmedAtMs_      = nowMs;
                        uiDirty_              = true;
                    }
                    // Presses within < 250ms bounce window are safely ignored.
                    return res;
                }
                return res;
            }
        }

        return res;
    }

private:
    const PhoneContactItem* findContactById(uint32_t id) const {
        if (id == 0) return nullptr;
        for (const auto& c : contacts_) {
            if (c.id == id) return &c;
        }
        return nullptr;
    }

    PhoneAppScreen                screen_               = PhoneAppScreen::Closed;
    std::vector<PhoneContactItem> contacts_;
    uint32_t                      activeCompanionId_    = 0;
    uint32_t                      selectedContactId_    = 0;
    uint32_t                      lastFocusedId_        = 0;
    uint32_t                      deleteArmedContactId_ = 0;
    uint64_t                      deleteArmedAtMs_      = 0;
    uint64_t                      debounceUntilMs_      = 0;
    size_t                        currentPage_          = 0;
    bool                          uiDirty_              = false;
};

}  // namespace ostim
