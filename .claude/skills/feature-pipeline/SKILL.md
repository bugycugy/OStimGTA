---
name: feature-pipeline
description: End-to-end contributor workflow for OStimGTA — turns a plain-language feature request or bug report into a designed, implemented, built, unit-tested, live-verified (via vodka-mcp when available), and PR-ready change across Windows (ViceHook/VISE) and Linux (PengVIn).
---

# OStimGTA End-to-End Feature & Bugfix Pipeline

Run this pipeline whenever a user asks to **implement a feature**, **fix a bug**, or **improve an existing subsystem** in OStimGTA. Keep the user's effort minimal: ask clarifying questions ONLY when requirements are genuinely ambiguous; otherwise drive the full pipeline autonomously from design to verified, clean `git diff`.

---

## Phase 0 — Scope & Invariant Gate

Before designing or writing code, verify the request against [`CLAUDE.md`](../../../CLAUDE.md) and [`CONTRIBUTING.md`](../../../CONTRIBUTING.md):
1. **Safeguards & Policy:** Confirm the change preserves all adult-only safeguards (minors, animals, dead NPCs excluded), stays SFW in git, and is GPL-3.0 clean (no bundled packs or copyrighted game assets).
2. **Frozen Components:**
   - Do **not** touch `tools/installer_stub.rc` or recompile `OStimGTA_Installer.exe` unless explicitly requested.
   - Keep `tools/launcher.py`'s universal pack importer free of pack-blocking gates.
   - Keep `sdk/ostim_external_api.h` backward-compatible (append-only capability bits and JSON fields).
3. **Environment Check:** Note what is available on this machine:
   - Windows MSVC (`build.bat`),
   - Linux / WSL GCC (`build_pengvin.sh`),
   - Local VODKA + GTA VI (`%LOCALAPPDATA%\VODKA\vodka.exe` + `%APPDATA%\app.skuza.vodka\launcher-config.json` or `GTA6_GAME_DIR`) for automated live QA.
4. **Feature Backlog & Scene-Core Priority:** If the contributor asks for ideas to build or picks from the roadmap, consult [`docs/ostim_ideas_catalog.html`](../../../docs/ostim_ideas_catalog.html) (13 languages, [live web catalog](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html)). Always prioritize **mechanics directly related to scenes** (`tier: "core"`: scene control, physics/IK, physiology, clothing/props, furniture/vehicles, audio/facial, camera/PhotoMode, scene UI/UX) for PRs into core OStimGTA; suggest standalone companion mods via [`docs/EXTERNAL_API.md`](../../../docs/EXTERNAL_API.md) for broader world/economy/crime/social loops.

---

## Phase 1 — Codebase & Engine Recon

1. Read the canonical source files for every subsystem touched (never guess keybinds, INI names, struct layouts, or menu indices — check `src/config.h`, `src/ui_overlay.h`, `src/OStimGTA.cpp`, and the specific subsystem header).
2. If the task touches **engine hooks, natives, MetaPed, `CrExpressions`, skeleton/IK, hair/cloth, facial moods, or hot-reload**, read [`docs/GTA6_ENGINE_GUIDE.md`](../../../docs/GTA6_ENGINE_GUIDE.md) first.
3. For non-trivial features (3+ files or architectural tradeoffs), write a brief plan (files to change, INI keys, UI strings, test plan) before editing.

---

## Phase 2 — Clean Cross-Layer Implementation

Implement all required layers together so nothing is left half-wired:

1. **Core C++ (`src/`):**
   - Follow [`docs/GTA6_ENGINE_GUIDE.md`](../../../docs/GTA6_ENGINE_GUIDE.md) safety rules:
     - **0 `.tls`:** No `thread_local`.
     - **SEH (`/EHa`):** No C++ objects with destructors inside `__try / __except`.
     - **Worker threads:** Zero heap allocations, zero blocking locks, zero native calls.
     - **Hot-reload:** Route new hooks through process-persistent chainable stubs (`src/hook_stub.h`); never touch XAudio2/COM or patch executable game memory inside `DllMain(DLL_PROCESS_DETACH)`.
     - **Radians:** Remember GTA VI `1.0.2.1` heading/camera natives use **radians**, not degrees.
     - **128-bit `Ped` handles & 64-bit model keys:** Never truncate to `int32_t`.
2. **Configuration (`src/config.h`):**
   - If adding a user setting or keybind: add the struct field with safe default, wire `resetGameplayDefaults()` (unless it's a keybind/path), wire INI load + save, and keep backward compatibility with older `OStimGTA.ini` files.
3. **13-Language Localization (`src/i18n.h` / `tools/launcher_i18n.py`):**
   - If adding or changing any UI label, tooltip, or notification, add clean UTF-8 translations for **all 13 languages** (`EN, FR, DE, IT, ES, PT, PL, RU, KO, JA, ZH_CN, ZH_TW, TR`) in `src/i18n.h` (or `tools/launcher_i18n.py` for installer UI).
4. **Linux PengVIn Compatibility (`pengvin/` & `#ifdef OSTIM_PENGVIN`):**
   - Any Windows-only code (D3D12, XAudio2, Win32 HID/GDI, SEH `__try`) MUST have an `#ifndef OSTIM_PENGVIN` guard and a clean Linux fallback or no-op stub so `build_pengvin.sh` compiles cleanly under GCC.
5. **Python Tools (`tools/`):**
   - If changing `.oanim`, contact baking, or pack conversion, keep `tools/oanim_writer.py`, `tools/bake_contacts.py`, and `tools/audit_animations.py` consistent with `src/`.

---

## Phase 3 — Build & Offline Verification

Execute all applicable offline checks and fix **all** errors/warnings before moving on:

1. **Windows Build (`build.bat`):**
   ```bat
   build.bat
   ```
   Confirm:
   - Exit code `0`, zero compiler warnings introduced under `/W4`.
   - Zero `.tls` section in `OStimGTA.asi` (`dumpbin /headers OStimGTA.asi | findstr /I ".tls"` returns empty).
2. **Linux PengVIn Build (if on Linux or WSL with `g++`):**
   ```bash
   bash build_pengvin.sh
   ```
3. **Unit & Regression Tests (`tests/`):**
   - Run all existing C++ and Python tests relevant to the modified subsystems (check compile commands in the top comment of each `tests/test_*.cpp`).
   - **Add a focused unit test** in `tests/` whenever introducing new pure logic, state machines, parsers, math/IK, or config persistence.
   - **Contact/IK Verification Rigor:** When changing contact IK, finger poses, or retargeting, do NOT stop at an aggregate pass — add/run a targeted symptom probe dumping per-frame joint angles, hand/elbow positions, or target transitions to confirm the concrete symptom improved without regressions.
   - Clean up any temporary test `.exe` / `.obj` binaries after running them.

---

## Phase 4 — Automated In-Game Verification (Live QA)

### When VODKA + GTA VI are available locally
Follow **[`.claude/skills/vodka-test/SKILL.md`](../vodka-test/SKILL.md)** strictly:
1. If `tools/vodka_mcp/VodkaMCPBridge.asi` is not yet built/deployed, build and deploy it once (`tools\vodka_mcp\build_bridge.bat` + `tools\vodka_mcp\deploy_bridge.bat`) and ensure `pip install -r tools/vodka_mcp/requirements.txt`.
2. Back up `%LOCALAPPDATA%\VODKA\mods\OStimGTA.ini` before testing if your scenario modifies settings.
3. Deploy the freshly built `OStimGTA.asi` (`vodka_deploy_mod` or `python tools/vodka_mcp/game_ctl.py deploy OStimGTA.asi --mode hot` — always end any active scene first!).
4. Formulate a **Pre-Capture Shot Specification** (before → active → aftermath, unobstructed camera angle, explicit visual pass/fail criteria).
5. Run a single batched `vodka_run_scenario` / `game_ctl.py run` scenario using `FIND_SPOT` + `CAM_FRAME` (and `record_clip` for motion/physics effects, `measure_fps` for performance-sensitive changes).
6. Inspect every captured screenshot/GIF and `ViceHook.log`. Never declare `PASS` from logs alone; if a visual defect or occluded frame appears, fix/re-shoot until proof is unambiguous.
7. Restore `OStimGTA.ini` from backup and stop the game (`vodka_stop`) when finished.

### When VODKA / GTA VI are NOT available locally
Do not fake or skip reporting test coverage:
- State clearly which offline builds and unit tests passed.
- Provide a concise, step-by-step **Manual In-Game Test Checklist** (exact hotkeys from `src/config.h`, expected visual/audio behavior, and `ViceHook.log`/`vise.log` lines to check).

---

## Phase 5 — Cleanup & PR Readiness Audit

Before handing the result back to the user:
1. Run `git status` and `git diff --stat`:
   - Confirm NO stray `*.obj`, `*.exe`, `*.asi`, `*.so`, `*.log`, `*.ini`, or QA screenshots (`tools/vodka_mcp/shots/`) are staged or untracked outside `.gitignore`.
   - Confirm `tools/prebuilt/OStimGTA_Installer.exe` and `tools/installer_stub.rc` are untouched.
2. Check every box from [`.github/PULL_REQUEST_TEMPLATE.md`](../../../.github/PULL_REQUEST_TEMPLATE.md):
   - Clean build (Windows MSVC and/or Linux GCC)
   - Relevant tests run & passing
   - SFW & GPL-3.0 compliant, adult-only safeguards intact
3. Present a concise summary to the user:
   - What changed (with clickable file links)
   - Build & test results (offline + live QA verdict with screenshot/GIF paths if run)
   - Any open trade-offs or follow-ups before committing/opening a PR.
