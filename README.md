<div align="center">

# OStimGTA

**OStim Standalone animation & scene framework for Grand Theft Auto VI (`1.0.2.1`)**

🇬🇧 **English** · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#requirements)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** is a native plugin for **Grand Theft Auto VI (Xbox Series build `1.0.2.1` under VODKA / Larp / VIctory / Darner, plus Linux PengVIn)** that brings the **OStim Standalone** animation framework into GTA VI — complete with real-time character animations, natural body contact, soft-tissue & procedural physics, physiology effects, PhotoMode & Studio Lighting, expressive faces, 3D audio, staged undressing & anatomy customization, saved actors, Cinematic Director / POV / FreeCam, and a full 13-language in-game UI.

> [!IMPORTANT]
> **18+ Adult-Only Modification.** Minors, animals, and dead NPCs are automatically excluded from all scenes.  
> **Clean Distribution:** No animation packs are bundled in the archive. The included `OStimGTA_Installer.exe` sets up the open-license OStimNG base automatically and lets you import any OStim Standalone animation pack from a GitHub link or a local `.zip` / `.7z` archive.

---

> [!TIP]
> **Want to help develop OStimGTA? No coding skills required!**  
> Even without programming experience, you can contribute features and fixes with just an AI coding agent subscription (**Claude Code**, **Codex**, **Antigravity**, **Cursor**, etc.). Just give your agent the link to this repository and describe what you want to add or fix — it can clone the repo on its own. The repo already includes agent instructions ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), engine internals ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), end-to-end workflow skills (`.claude/skills/`), and automated in-game testing via `vodka-mcp` ([`.mcp.json`](.mcp.json)) so the agent can design, implement, build, and test everything on its own — just submit the results as a **Pull Request**!  
> **Looking for feature ideas to build?** Browse the interactive 13-language [**Feature Ideas Catalog**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=en) (also available offline at [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **Priority for core PRs goes to mechanics directly related to scenes** (scene control, physics/IK, physiology, clothing/props, furniture/vehicles, audio/facial, camera/PhotoMode, and scene UI/UX); broader world/economy/crime systems are lower priority for the core plugin and fit better as separate companion mods via [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Features

- **1P, 2P & 3P+ Scenes with Universal Pack Importer:** Supports the base OStimNG scene library plus any OStim Standalone animation pack added via GitHub link, Nexus Mods directory, or local `.zip` / `.7z` archive — with transitions, speed tiers, Auto-Mode, pullout/climax, and furniture detection.
- **Natural Contact & Whole-Scene Positioning (`/`):** Automatic alignment for kissing, oral, handjobs (including two-handed), and penetration; planted feet with leg collision avoidance; fingertip surface alignment; whole-scene Move & Position Editor (shift all actors together or fine-tune any single actor in 6-DOF); and strand-hair baldness & floor collision fixes.
- **Physiology Engine (`OCum`, `OSweat` / `OBlush`, `OInflation`) & Staged Undressing (VSU):** Verified GTA VI 1.0.2.1 PTFX climax effects & looped skin drips, sweat/blush buildup, inflation, water-wash cleanup, and underwear-aware staged undressing with layered redressing.
- **PPA (Procedural Penis Animations) & 3D Body Physics:** Real-time 3D spring-damper inertia and relative gravity for breasts, glutes, belly, scrotum, and 6-segment shaft spline flex — with arousal-driven erection, afterglow softening, live thrust-impact coupling into partner soft tissue, procedural breathing, and orgasm body tremors.
- **Expressive Faces, Orgasm Overhaul & Auto-Eye Contact:** 3-phase climax expression arcs (onset surge → spasm peak with optional eye-roll → release & `Afterglow`), organic facial asymmetry, stamina-driven breathing, automatic partner eye-contact tracking, edging (`96%`), phase-preserving climax slow-motion, and directional 3D audio.
- **PhotoMode (`J`) & Studio Lighting (`U` / `Shift+U`):** Instant Freeze-Frame, frame-by-frame stepping, camera Dutch-angle roll, Depth of Field (DoF), live facial expression override, automatic scene-aware AutoLight, and custom movable studio lights.
- **Appearance, 37-Channel Body Morphs & Saved Characters (1:1):** Built-in undressing/redressing, 36 native body morphs + direct bone-level Breast Lift (`±200%`), "Don't get dirty" auto-cleaning (**fully standalone**), full **VicePeds (`F3`)** compatibility, and 1:1 NPC saving/spawning.
- **Cinematic Camera Director, First-Person POV & FreeCam (`C` / `'`):** 6 scene-aware shot archetypes with automatic Orgasm Hero Close-Up cuts, wall-collision pullback, handheld sway, eye-attached First-Person POV with horizon stabilization, FreeFly/Orbit FreeCam, mouse-wheel zoom, and AFK idle camera suppression.
- **Smart Scene Search (`K`) & Blind Hide-UI Navigation (`H`):** Multi-word search in any order, stage/pack/category filters (`R`), inline sequence expansion (`X`), Cast Presets, Compact UI mode, and full UI hiding (`H`) with blind `↑/↓` + `Enter` scene transitions.
- **13 UI Languages & In-Game Keybind Remapping:** English, Russian, Turkish, French, German, Italian, Spanish, Portuguese, Polish, Korean, Japanese, Simplified Chinese, and Traditional Chinese — auto-detected from GTA VI or selectable in-game, with settings saved to `OStimGTA.ini`.
- **Multi-Loader & Mod Compatibility:** Works on **ViceHook** (`mods\`), **VISE** (`plugins\`, including `.vise-hot` shadow-copy hot-reload), and **Linux PengVIn** (`libostimgta.so`), alongside `Kerosene.asi`, `VISF`, `VicePeds`, and `BBC Mods`.

---

## Requirements

- **Grand Theft Auto VI (Xbox Series build `1.0.2.1`)** via **VODKA**, **Larp**, **VIctory**, **Darner**, or **Linux PengVIn**.
- **Mod Loader (one of the following):**
  - **VISE** or **ViceHook** (`>= 0.3.2`) — either one works (VISE already includes ViceHook).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — install `OStimGTA.asi` and the `OStimGTA\` folder into VISE's `plugins\` directory and ensure `enable_overlay = true` is set in `vise.ini` (default on fresh VISE installs).
  - **PengVIn (Linux)** — build `libostimgta.so` via `./build_pengvin.sh` and copy `dist/pengvin/ostimgta/` + your `OStimGTA/` assets folder into PengVIn's `mods/` directory.
- **Standalone:** No external anatomy or trainer mods (such as `Kerosene.asi`) are required (and `Kerosene.asi` is 100% compatible if installed).

---

## Linux / PengVIn Installation (Steam Deck & Desktop Linux)

> [!IMPORTANT]
> **Two parts are required on Linux/PengVIn:**
> 1. The **native Linux plugin** (`mod.toml` + `libostimgta.so`) from `OStimGTA_PengVIn_v*.zip` (or built via `install_pengvin.sh`), **AND**
> 2. The **`OStimGTA/` assets folder** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` contains **only the native binary** — it does **not** bundle animations or assets. Importing only the PengVIn zip without creating/copying the `OStimGTA/` folder will show `failed to find assets` in the log.

### Option A — Automatic All-in-One Install (Recommended)
Close the game, clone this repository, and run the native installer script (requires `git`, `g++` 11+, `python3` 3.11+, `numpy`, and `pillow`):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- On first run, this compiles `libostimgta.so`, downloads & converts the open-license **OStimNG** base pack into `OStimGTA/`, and installs everything into PengVIn's `title.mods` directory from `config.toml`. No Windows installer or ViceHook is needed.
- Later runs update `libostimgta.so` cleanly without overwriting your installed packs or `OStimGTA.ini`.
- For nonstandard paths, set `PENGVIN_MODS=/path/to/mods` (and optionally `PENGVIN_SDK_INCLUDE=/path/to/include` containing `pengvin_mod.h`; otherwise the bundled `pengvin/include/pengvin_mod.h` is used automatically).

### Option B — Manual Install Using Prebuilt `OStimGTA_PengVIn_v*.zip`
1. Download **both** `OStimGTA_PengVIn_v*.zip` **and** the main `OStimGTA_v*.zip` from [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (or from the [GitGud mirror](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Extract `OStimGTA_PengVIn_v*.zip` into your PengVIn `mods/` directory so you have `<pengvin_mods>/ostimgta/mod.toml` and `<pengvin_mods>/ostimgta/libostimgta.so`.
3. Generate the `OStimGTA/` assets folder in one of two ways:
   - **On Linux directly:** extract `OStimGTA_v*.zip`, run `python3 _installer/launcher.py` (or `python3 tools/launcher.py` from git; requires `python3-tk`), point the target folder at `<pengvin_mods>/ostimgta/`, select your packs, and click **Install / Update**.
   - **Via Windows / Wine / Steam Deck Desktop:** run `OStimGTA_Installer.exe` on Windows (or under Wine), then copy the generated `OStimGTA/` folder into `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Verify your final directory tree looks **exactly** like this:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # REQUIRED: animations/, data/, icons/, sounds/, translations/
```

5. Enable **OStimGTA** in PengVIn if it was disabled, launch GTA VI, and tap `;` (or `LB+RB` on controller) to open the menu.

## Windows installation

> [!TIP]
> **Step-by-step installation & launch video guide:** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Upgrading from v1.5.x:** Older installers are no longer supported — download the latest release archive and run the new `OStimGTA_Installer.exe` (built with a clean native stub + signed PSF Python, no PyInstaller/UPX). Click **Install / Update** to update `OStimGTA.asi` and automatically generate contact data for your already-installed packs **without losing or re-downloading them**.

1. Download and extract the latest release archive from [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (or the [**GitGud mirror**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Run **`OStimGTA_Installer.exe`**.
3. Confirm the target folder — for **ViceHook** choose `mods\` (usually `%LOCALAPPDATA%\VODKA\mods`), or for **VISE** choose your runner's `plugins\` folder — and keep **"Install / update OStimGTA.asi"** checked.
4. Click **Install / Update** to install the plugin and base OStimNG pack. To add more animation packs, paste any GitHub pack link or pick a local `.zip` / `.7z` archive in the importer at the top of the window.
5. Launch GTA VI. `OStimGTA.ini` is created automatically on first run.

---

## Default Controls (65% Keyboard — Fully Rebindable In-Game)

### Idle (Out of Scene)
| Key | Action |
|---|---|
| `;` *(RU `Ж`)* — **Tap** | Open **Start Menu** (1P/2P/3P+, Cast Presets, Saved Characters, Appearance, Furniture, Settings) |
| `;` *(RU `Ж`)* — **Hold ≥ 1.0s** | Instant **1P Solo** scene |

### Active Scene
| Key | Action |
|---|---|
| `;` *(RU `Ж`)* | Toggle **Scene Menu** |
| `End` | End scene immediately |
| `'` *(RU `Э`)* | Toggle **FreeCam** (`Tab` / `O` — FreeFly ↔ Orbit; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` or `[`/`]` — FOV) |
| `C` *(RU `С`)* | Cycle **Cinematic Director → First-Person POV (per actor) → Off** (`Tab` / `O` — next cut / switch POV; `[`/`]` or wheel — FOV) |
| **Mouse Wheel** | Zoom camera in / out |
| `,` / `.` | Decrease / increase speed |
| `/` | Open / close **Move & Position Editor** (All Actors whole-scene shift or single-actor 6-DOF fine-tuning) |
| `K` | Open / close **Scene Search** (`R` — stage filter, `X` — expand sequence) |
| `L` | Toggle **Auto-Mode** |
| `P` | **Pullout / Climax** |
| `J` | Toggle **Freeze-Frame PhotoMode** |
| `U` / `Shift+U` | Cycle **AutoLight** (`Off / Auto / On`) / open **Photo & Lighting Studio** |
| `-` | Show / hide HUD |
| `H` | Hide / show **All OStim UI** (menus + HUD + hints; supports blind `↑/↓` + `Enter` navigation) |

Menu navigation: Arrow keys, `Enter` — confirm, `Backspace` / `Esc` — back / close.

---

## Changelog

> Only changes from the latest minor version (`6.0.x`) are listed below. For the full changelog across all versions, see [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (or the [**GitGud Releases mirror**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Windows Defender Packaging Fix (`Trojan:Script/Wacatac.B!ml` False Positive):** Fixed release `.zip` entry ordering in `tools/build_portable_installer.py` so root documentation & binaries (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) are packed before `_installer/` runtime and `.py` scripts. Previously, case-insensitive Windows path sorting placed `_installer/*.py` at byte offset 0 of the archive, triggering Windows Defender Cloud's script-archive ML false positive (`Trojan:Script/Wacatac.B!ml`) on `OStimGTA_v6.0.0.zip`. Verified clean (0 threats) in a stock Windows 11 Hyper-V VM with live MAPS cloud across `Default`, `HighPlus`, and `ZeroTolerance`.
- **Installer Pack Directory — Explicitly Permitted by Authors (`NCK30`):** Added a dedicated **"Explicitly permitted by the authors"** section right after Open Licences in `OStimGTA_Installer` (localized across all 13 languages, with direct install-link copy button) and `NOTICE.md`, featuring **NCK30's Animations (Adapted)** (port by `tetherball88`).
- **Note:** `OStimGTA_Installer.exe` is unchanged from v5.7.0 (same WDSI-whitelisted native stub, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **Native GTA VI Smartphone App, Contacts, Companion AI & Instant Invite Prompt:** Added a native in-game GTA VI smartphone app with a custom runtime branded icon (RDS5 hook), persistent contacts (`OStimGTA/contacts.ini`), contextual Summon/Dismiss companion actions, Companion AI that follows you to a scene location, and a native `HUD::_UI_PROMPT_*` Instant Invite prompt in the RMB/LT NPC focus menu (`showInstantInvitePrompt`, `instantInvitePromptAction`).
- **2D Overlay UI/UX Overhaul & Branded Logo:** Reorganized the in-game overlay into tabbed panels (Settings, Appearance, Actors, Wardrobe, Fluids, Align, Sequences) with unified design metrics, 3-state key hints (`showKeyHints`: Off / Compact / Full), live active-fluid zone badges, native notification fallback when overlay is closed, new OStimGTA logo across overlay & installer, and `NtUserGetAsyncKeyState` fix so menu hold-to-scroll and modifiers work reliably in FreeCam.
- **Full 13-Language Localization (incl. Turkish / `Türkçe`) in Game UI & Installer:** Added full **Turkish (`Türkçe`)** support across the in-game UI (all 760 strings), installer (`launcher_i18n.py`), Linux PengVIn (`LANG=tr*`), and [`README.tr.md`](README.tr.md) (ported & extended from community PR #19 by `bugycugy`), plus a 13-language installer dropdown selector with OS language auto-detection.
- **Next-Gen Contact IK, Bidirectional Elastic Penis Grip & Soft-Tissue Conformance:** Added universal morph-aware body SDF, temporally stabilized hand contact IK, bidirectional elastic penis grip physics, soft-tissue contact conformance, shaft IK & cleavage-trough boobjob solver, knee-pole clearance, core-clearance auto-separation, and extreme axial neck-twist sanitization for retargeted Skyrim/OStim clips.
- **Physiology, Fluids & Hygiene Upgrades (Contact AO, Shower/Sink Wash, Brighter Jets & PengVIn Fallback):** Added D3D12 Contact Ambient Occlusion pass, refined OCum/OSweat shaders, oral lip cutout fix, brighter/whiter ballistic cum jets in dark interiors, indoor Shower & Sink ("Freshen Up") washing (clears cum, sweat & blush), and native Linux/PengVIn non-D3D12 OCum/OSweat PTFX + `SET_PED_SWEAT` fallback (`renderer=d3d12|ptfx-fallback`).
- **60 FPS Per-Frame AutoLight:** AutoLight now emits at full 60 FPS via the per-frame camera hook with temporal smoothing.
- **Gamepad Overhaul (DualSense/DS4 HID, GameInput Suppression, Quick-Align & PengVIn Pad Fix):** Added native DualSense / DualShock 4 `winmm` HID support, optional GameInput menu suppression (`gamepadBlockGameInMenu`), `gamepadMenuChord=OFF`, refined Quick-Align (`Toggle LB+R3` tap-on-release without sticking; `Hold LB` = `LB+RB+LT/RT`), and fixed Linux/PengVIn Xbox controller lockout.
- **Persistent Morphs, Wardrobe / Modmee Compatibility & Undress/Config Fixes:** Body morph overrides now persist per `modelKey` in `saved_characters.ini`, non-base garment wearable states are preserved across undress/redress, fixed see-through suit jacket & unconditional male anatomy strip on redress, deduplicated saved garment categories for Modmee/custom clothing compatibility, and hardened `OStimGTA.ini` parsing (inline `;`/`#` comments, `[Undressing]` precedence, `.vise-hot` path, startup `Config:` log).
- **Virt-A-Mate (`.var`) Importer, VISE Auto-Overlay & PengVIn Mod Browser (PR #16):** Added AcidBubbles Timeline `SerializeMode=2` compact hex decoding, automatic VaM actor gender inference, preserved hip thrust / storable poses / cross-atom parents / multi-layer `.vap` clips, automatic `enable_overlay = true` in `vise.ini` for VISE `plugins/` installs, cached local pack extracts, and PengVIn Mod Browser release packaging.
- **Note:** `OStimGTA_Installer.exe` is unchanged from v5.7.0 (same WDSI-whitelisted native stub, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## External Integration API (Mod Compatibility Layer)

OStimGTA ships a header-only, versioned **C ABI (`sdk/ostim_external_api.h`)** designed as an open integration standard for third-party GTA VI mods (**VISF**, **Intimacy**, **Adult Enterprise**, romance/crime/economy plugins, and companion bridges):

- Zero link-time dependency (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` on Windows / `dlsym` on Linux PengVIn).
- Runtime capability negotiation (`GetCapabilities()`), scene catalog & live state queries, async event subscriptions (`scene.*`, `actor.*`, `environment.*`), and explicit **furniture & positioning anchor overrides** (`OSTIM_CAP_SCENE_ANCHOR` — world coordinates, heading, surface height, optional entity handle, and auto-detect override preserved across transitions).
- Full specification & C++ bridge examples: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Community, Contributing & Support

- **Official Mirror (Code & Releases):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Need help or looking for official mod pages?** See [SUPPORT.md](SUPPORT.md).
- **Want to contribute code, fixes, or translations?** See [CONTRIBUTING.md](CONTRIBUTING.md).
- **Reporting a security issue?** See [SECURITY.md](SECURITY.md).
- **Community standards:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## License & Credits

OStimGTA is released under the **GNU General Public License v3.0** ([LICENSE](LICENSE)).  
See [NOTICE.md](NOTICE.md) for full third-party licenses and credits:
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Open-license animation packs: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique), and **Sole Purpose** (`CallMeMoon`).
- Explicitly permitted by authors (not bundled, optional local import): **NCK30** (OStim Standalone port by `tetherball88`).
- Preview/showcase animations (not bundled, optional local import): **FlufyFox**, **Mitos**, and **Mike24** (ports by `Foamimi`).
