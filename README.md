<div align="center">

# OStimGTA

**OStim Standalone animation & scene framework for Grand Theft Auto VI (`1.0.2.1`)**

🇬🇧 **English** · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md)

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

> Only changes from the latest minor version (`5.8.x`) are listed below. For the full changelog across all versions, see [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (or the [**GitGud Releases mirror**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v5.8.0.3
- **Mouse-Look / Camera Rotation Compatibility Fix (truekeys, larp-more-better, suspect):** Completely removed the DirectInput8 (dinput8.dll) mouse-wheel poller introduced in v5.8.0.2, whose Acquire() call on GUID_SysMouse internally invoked RegisterRawInputDevices (DIEmWin), hijacking process-wide Raw Input mouse delivery and breaking mouse camera rotation alongside truekeys, larp-more-better, and suspect. Replaced with a reload-safe game-window WndProc trampoline reusing StubPage/StubSlot (WM_MOUSEWHEEL + read-only WM_INPUT peek, zero overhead outside active wheel zoom, Loader-Lock-safe Insert hot-reload teardown). Keeps zero Windows Defender / antivirus false-positive imports (SetWindowsHookExW, CallNextHookEx, UnhookWindowsHookEx, dinput8, RegisterRawInputDevices all absent from OStimGTA.asi).
- **External Integration API — Scene Anchors (OSTIM_CAP_SCENE_ANCHOR) & Public Spec (refs #15):** Added OSTIM_CAP_SCENE_ANCHOR (1ull << 12, 100% ABI-compatible with External API v1) so companion gameplay mods like ViSF and Adult Enterprise can launch OStimGTA scenes directly aligned to specific furniture, walls, and vehicles (anchor with furniture, x/y/z, heading/headingDeg, surfaceHeight/surfaceZ, entity, overrideAutoDetect). Preserves external anchor & surfaceZ across compatible stage transitions, emits full anchor metadata in snapshots/events, reports actual plugin version (5.8.0.3) instead of stale 5.0.0, and publishes docs/EXTERNAL_API.md.
- **Note:** OStimGTA_Installer.exe is unchanged from v5.7.0 (same WDSI-whitelisted native stub, SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79).

### v5.8.0.2
- **Antivirus / Windows Defender False-Positive Fix (DirectInput8 Mouse Wheel Fallback):** Replaced the global SetWindowsHookExW(WH_MOUSE_LL) hook and background message thread (added after v5.0.0.1 for mouse-wheel compatibility alongside input mods) with a process-local, hot-reload-safe DirectInput8 (dinput8.dll) mouse poller, removing SetWindowsHookExW / CallNextHookEx / UnhookWindowsHookEx imports from the unsigned OStimGTA.asi DLL.
- **Map/Pause Suppression, Duplicate ASI Guard & Hot-Reload Fix:** Suppressed GTA map/pause actions in OStim menus and FreeCam (fixing M camera roll opening the map), added a hot-reload-safe single-instance semaphore guard so duplicate OStimGTA.asi copies in sibling folders cannot load twice, and fixed an Insert hot-reload unload crash during background OCumD3D12 shader compilation.
- **Verified Redress & Manual Wardrobe Slot Hold:** Hardened post-scene and manual redress verification and kept manually toggled 1-by-1 Wardrobe slots held during active scenes without enforcement re-stripping them.
- **Smooth Stage Crossfade & Auto-Next Navigation (Issue #12):** Added automatic Next stage progression and smoothstep crossfade blending between poses/stages.
- **Scene Sequences Upgrades:** Added armed auto-trim recording, direct queue builder, clip progress HUD, and in-menu tooltips.
- **Incremental Pack Installer & UX (Issue #14):** Added true incremental pack installs (direct Sims 4 WW / VaM reads without re-downloading OStimNG, incremental OCTK contact merge), zero-jump anchored scroll, automatic sibling duplicate ASI cleanup, and kept imported packs intact when switching mods folders.

### v5.8.0.1
- **Gamepad Menu Selection (A / B / D-Pad) & DualSense Fix:** Switched polling priority to prefer ViceHook 0.3.3+'s getPadState() (never blocked by VH_BLOCK_PAD_NAV, merges XInput + SDL3/PlayStation pads under larp) ahead of direct XInputGetState(). Fixes Xbox controllers being able to open/scroll OStim menus while A/B/D-Pad were eaten by VH_BLOCK_PAD_NAV, and improves out-of-the-box DualSense support under larp.
- **Male Genitals Clipping Fix on Manual Redress:** Updated applyPedUndressMask() to always strip kCatMaleGenitals when restoring lower garments on male actors (matching redressPed()), preventing Jason's penis from clipping through pants/shorts even after a scene with redressOnEnd disabled.

### v5.8.0
- **Scene Sequences, Live Recorder & Inline Step Editor:** Load & play OStim JSON sequence packs (data/sequences/**/*.json) with Pause/Resume, Step Skip, Repeat, and a live Duration Scale (0.25x..3.00x). Live recording captures poses, speeds, per-actor excitement curves, and timed in-scene events (manual P & auto climaxes, role swaps, full/slot/preset undressing, manual OCum apply/clear/clean, and manual facial expressions). Press Right on any sequence to edit individual step durations, bulk-scale all steps, toggle until-climax, save loop to JSON, or delete recordings (double Del).
- **Manual OCum Fluid Controls & 9 Live Appearance Sliders:** New "OCum: Apply Manually" menu to apply (Light/Medium/Heavy) or clear OCum across 16 body zones per actor (with gender-colored actor selector across Fluids, Wardrobe & PhotoStudio) or clear everyone & floor, plus 9 live OCum spray direction & appearance/viscosity sliders saved to OStimGTA.ini.
- **Whole-Body Tilt / Roll & Copy Alignment to All Stages:** Per-actor Body Tilt Fwd/Back (±90°) and Body Roll Left/Right (±90°) around the hips with IK/contact support and alignment.json persistence, plus Copy to All Stages (5s confirm) and direct Save to alignment.json in Whole Scene mode (based on community patches by 3242342342342 on LoversLab, polished & extended).
- **AMD RDNA2 D3D12 OCum Split HDR Shader:** Split the monolithic OCum HDR pixel shader into lightweight OCUM_PASS_DROP (22 temps) and OCUM_PASS_DECAL (28 temps, 0 indexableTemp, depth-1 loops only) to eliminate DXGI_ERROR_DEVICE_HUNG TDR crashes on AMD RDNA2 GPUs (RX 6700 XT / 6900 XT).
- **Manual Per-Actor Erection Override & Gamepad Quick-Align:** Added per-actor Erection override (Auto PPA / Force Erect / Force Flaccid) in Scene Characters for male actors (MxM-friendly), and VISF-style Gamepad Quick-Align while the OSD menu is closed (Settings -> Gamepad: Toggle LB+R3 by default, Hold LB, or Off).
- **Suppress Wanted Level, 4P Saved Character Fix, Kind-3 Undress & 0.0x Excitement:** Added optional "Suppress wanted level during scenes" toggle (Settings -> General, ON by default), fixed duplicate Saved Character spawns & cleanup in 3P/4P scenes, resolved Kind-3 undress enforcement tug-of-war, and allowed 0.0x excitement multiplier.
- **Menu Input, Installer & Linux PengVIn Docs:** Restored non-conflicting WASD movement while OStim menus are open (still suppressing phone/radar/HUD/combat), fixed Down-arrow hold auto-repeat scrolling, added data/installed_packs.json manifest in launcher.py so 0-scene animation dependency packs remain tracked when switching mods folders, and clarified Linux/PengVIn OStimGTA/ assets setup.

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
- Preview/showcase animations (not bundled, optional local import): **NCK30** (port by `tetherball88`), **FlufyFox**, **Mitos**, and **Mike24** (ports by `Foamimi`).
