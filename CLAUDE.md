# OStimGTA — Contributor & AI Agent Guide (`CLAUDE.md`)

**OStimGTA** is a native C++20 plugin (`OStimGTA.asi` on Windows ViceHook/VISE, `libostimgta.so` on Linux PengVIn) + Python installer/converter suite bringing the **OStim Standalone** animation & scene framework to **Grand Theft Auto VI (Xbox Series `1.0.2.1`)**.

> **Default End-to-End Workflow:** Whenever the user asks to **add a feature, fix a bug, or change behavior**, run the full contributor pipeline automatically — read and follow [`.claude/skills/feature-pipeline/SKILL.md`](.claude/skills/feature-pipeline/SKILL.md) (design → implement across C++/INI/13-lang i18n/PengVIn → build → offline unit tests → live in-game QA via `vodka-mcp` when available → clean diff & PR readiness).

---

## 1. Repository Map

| Path | Responsibility |
|---|---|
| `src/OStimGTA.cpp` | Entry point (`DllMain`), two ViceHook fibers (`scriptMain` for logic/natives, `uiScriptMain` for pure 2D overlay), input queue, subsystem wiring. |
| `src/config.h` | Canonical `OStimGTA.ini` schema, defaults, 65% keyboard defaults (`;`, `End`, `'`, `,`, `.`, `/`, `K`, `L`, `P`, `J`, `U`, `C`, `-`, `H`, `]`), and gamepad binds. |
| `src/i18n.h` | Header-only **13-language** UTF-8 localization (`EN, FR, DE, IT, ES, PT, PL, RU, KO, JA, ZH_CN, ZH_TW, TR`), zero `.tls`, lock-free active language. |
| `src/skeleton_engine.h`, `body_ik.h`, `hand_contact_ik.h`, `hand_ik_temporal.h`, `body_sdf.h`, `shaft_ik.h`, `penis_grip_physics.h`, `soft_tissue_contact.h`, `body_physics.h`, `ppa_engine.h`, `self_touch.h`, `contact_tracks.h`, `oanim.h` | Skyrim/OStim → GTA VI retargeting, worker-thread Contact IK, morph-aware body SDF, soft-tissue/PPA physics, `.oanim` playback. |
| `src/cloth_pose_hook.h`, `hair_floor_collider.h`, `hair_bald_fix.h`, `smh_hooks.h` | Strand-hair / cloth motion-tree hooks (`MotionTreeClothJob`, `CollectHairColliders`, POV hair culling). |
| `src/ostim_graph.h`, `ostim_thread.h`, `ostim_sequence.h`, `ostim_alignment.h`, `ostim_furniture.h` | Scene graph, multi-actor thread simulation, sequences, alignment persistence, furniture detection. |
| `src/physiology_engine.h`, `ocum_d3d12.h`, `ocum_fluid_shader.h`, `vsu_undress.h`, `undress_metaped.h`, `vicepeds_compat.h`, `appearance_config.h`, `saved_characters.h` | `OCum` (D3D12 pre-DoF + Linux PTFX fallback), `OSweat`, `OBlush`, `OInflation`, VSU staged undressing, MetaPed anatomy/wardrobe, 1:1 saved actors. |
| `src/facial_engine.h`, `facial_expressions.h`, `audio_engine.h` | `face_engine` native moods, eyeball/tongue control, audio lip-sync, process-persistent XAudio2 3D audio. |
| `src/freecam.h`, `cinematic_cam.h`, `cam_perframe_hook.h`, `photomode.h`, `scene_lighting.h` | FreeCam, Cinematic Director, First-Person POV, 60 FPS per-frame camera/AutoLight hooks, PhotoMode & DoF. |
| `src/ui_overlay.h`, `gamepad_input.h`, `scancode_map.h`, `phone_app.h`, `phone_ui_hooks.h`, `phone_icon_hook.h`, `contacts_store.h`, `companion_ai.h`, `native_prompt.h` | 2D ViceHook tabbed overlay, XInput/DualSense HID gamepad layer, native GTA VI smartphone app, contacts, companion AI, RMB/LT Instant Invite prompt. |
| `src/hook_stub.h`, `addr_resolver.h`, `sigscan.h`, `sig_patterns.inc`, `natives.h` | Process-persistent reload-safe `VirtualAlloc` hook trampolines, signature/RVA resolver, 64-bit native wrappers. |
| `src/external_api.h`, `src/external_api_engine.inc`, `sdk/ostim_external_api.h` | Stable versioned C ABI (`OStimGTA_GetExternalApi`) for third-party mod integrations. See [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md). |
| `pengvin/` | Native Linux x86-64 PengVIn host (`pengvin_host.cpp`), Win32/XAudio2 compat shims (`pengvin/compat/`), `mod.toml`. See [`PENGVIN.md`](PENGVIN.md). |
| `tools/` | `launcher.py` + `launcher_i18n.py` (13-language GUI installer & universal pack importer), `convert_*.py` (OStim/SLAL/Sims4 WW/VaM), `bake_contacts.py`, `audit_animations.py`, `build_portable_installer.py`, `video_scene/`. |
| `tools/vodka_mcp/` | Standalone automated GTA VI / VODKA test bridge (`VodkaMCPBridge.asi`), Python controller (`game_ctl.py`), and stdio MCP server (`vodka_mcp_server.py`, registered in [`.mcp.json`](.mcp.json)). |
| `tests/` | Standalone C++20 and Python unit/regression test suites. |
| `docs/` | [`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md) (GTA VI `1.0.2.1` engine internals), [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md) (C ABI spec), [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html) (13-language interactive feature ideas catalog; [live GitHub Pages](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html)). |

---

## 2. Non-Negotiable Invariants (Read Before Editing)

1. **Strict 18+ Adult-Only Safeguards & SFW Repository:**
   - Minors, animals, and dead NPCs MUST remain excluded from all scenes and code paths. Never weaken or bypass these checks.
   - Keep all commits, PR text, docs, comments, and filenames strictly **SFW** (no explicit screenshots, GIFs, videos, or links to external adult forum threads in git).
   - **GPL-3.0 Clean Repo:** Never commit third-party animation packs, `.hkx`/`.oanim` archives, copyrighted game assets, compiled binaries (`*.asi`, `*.exe`, `*.so`, `*.obj`), or local `.ini`/`.log` files.
2. **NEVER Modify, Bump, or Recompile `OStimGTA_Installer.exe`:**
   - Do **not** edit `tools/installer_stub.rc` or recompile the native launcher stub unless the user explicitly asks to change the C++ stub itself.
   - Release packaging MUST reuse the WDSI-whitelisted prebuilt stub `tools/prebuilt/OStimGTA_Installer.exe` (`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`) byte-for-byte so Microsoft Defender Cloud reputation is never reset.
3. **Bare Universal Pack Importer (`tools/launcher.py`):**
   - The pack importer is intentionally a bare universal importer (paste URL or pick `.zip`/`.7z` → download/extract → convert → install). Do **not** add pack-blocking gates or license-enforcement walls to the importer.
4. **C++ Plugin Safety & Hot-Reload Rules (details in [`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)):**
   - **Zero `.tls` section:** NEVER use `thread_local`. Use `std::atomic` (e.g., `ostim::rng`) or stack variables.
   - **MSVC SEH (`/EHa`):** NEVER declare C++ objects with non-trivial destructors (`std::string`, `std::vector`, etc.) inside functions containing `__try / __except`.
   - **Worker threads (`SkeletonPose`/`PoseJob`/`CopyJob`/`MotionTreeClothJob`/`CollectHairColliders`):** ZERO heap allocations, ZERO blocking locks, ZERO game native calls.
   - **Hot-reload (`Insert` / VISE `.vise-hot`):** All IAT and code-detour hooks MUST go through process-persistent chainable stubs (`src/hook_stub.h`). In `DllMain(DLL_PROCESS_DETACH)`, detach hooks and wait for `inFlight == 0` BEFORE freeing state; NEVER touch XAudio2/COM or patch executable game memory inside `DllMain`.
   - **Cross-platform PengVIn compatibility:** Guard Windows-only APIs (D3D12, XAudio2, Win32 HID/GDI, SEH) with `#ifndef OSTIM_PENGVIN` so `./build_pengvin.sh` stays green under Linux GCC.
   - **Compiler cleanliness:** Keep builds warning-free under MSVC `/W4` and GCC `-Wall`.
5. **13-Language UI Consistency:**
   - Any new user-facing UI string MUST be added to all 13 languages in `src/i18n.h` (UTF-8 without BOM issues; check `kLangCount == 13`). Any new installer string goes into `tools/launcher_i18n.py`.
6. **External C ABI Stability (`sdk/ostim_external_api.h`):**
   - Never break existing struct layouts, field order, or capability bit numbers; only append new capability bits and backward-compatible JSON fields.
7. **Never Guess Keybinds, Paths, or INI Keys:**
   - Always verify defaults directly from `src/config.h` and `README.md` before documenting or writing test scripts.

---

## 3. Build & Test Commands

### Windows Plugin (`OStimGTA.asi` — MSVC 2022+ x64)
```bat
build.bat
```
Verify **0 errors** and **zero `.tls` section** (check `dumpbin /headers OStimGTA.asi | findstr /I ".tls"` returns nothing).

### Linux Native Plugin (`libostimgta.so` — PengVIn, GCC 11+ / WSL)
```bash
bash build_pengvin.sh
```
GitHub Actions (`.github/workflows/pengvin.yml`) runs the PengVIn build and `tests/test_pengvin_assets.cpp` on PRs touching `src/`, `sdk/`, `pengvin/`, `tools/`, or `*pengvin*`.

### Offline Unit & Regression Tests (`tests/`)
Run every test covering subsystems you modified (and add new unit tests for new pure logic):
```powershell
# Python test suites (examples):
python -m unittest tests/test_convert_vam.py tests/test_launcher_incremental.py
python tests/test_video_scene_m0.py
python tests/test_video_scene_m2.py
python tests/test_video_scene_m3.py
python tests/test_video_scene_m4.py
python tests/test_video_scene_m5.py
```
C++20 standalone tests in `tests/test_*.cpp` have exact MSVC (`cl`) and GCC (`g++`) compile one-liners in their top file comments (e.g., `test_block1.cpp`, `test_block2.cpp`, `test_contacts_phone.cpp`, `test_external_api.cpp`, `test_gamepad.cpp`, `test_hygiene_and_pad.cpp`, `test_neck_sanitize.cpp`, `test_penis_grip.cpp`, `test_sequences.cpp`, `test_voice_lipsync.cpp`). Always delete temporary `.exe`/`.obj` test outputs afterwards so the working tree stays clean.

> **Verification Rigor Rule:** For contact/IK/pose changes, a green build and aggregate pass are NOT sufficient — add or run targeted symptom probes (per-frame joint angles, hand/elbow trajectories, target switches) and verify visually in-game.

---

## 4. Automated In-Game Testing (`vodka-mcp`)

This repository ships **`tools/vodka_mcp/`** and root **[`.mcp.json`](.mcp.json)** so Claude Code can launch GTA VI (VODKA), hot-deploy `OStimGTA.asi`, scout flat sunlit test spots, frame macro/2P cameras with DoF autofocus, capture zero-focus screenshots & GIFs, inspect `ViceHook.log`, and close the game automatically.

- **Full QA workflow & mandatory verification standards:** Read [`.claude/skills/vodka-test/SKILL.md`](.claude/skills/vodka-test/SKILL.md) and [`tools/vodka_mcp/README.md`](tools/vodka_mcp/README.md) before running any live game test.
- **First-time setup** (if `tools/vodka_mcp/VodkaMCPBridge.asi` is not built yet):
  ```powershell
  pip install -r tools/vodka_mcp/requirements.txt
  tools\vodka_mcp\build_bridge.bat
  tools\vodka_mcp\deploy_bridge.bat
  ```
- **If the contributor does not have VODKA / GTA VI installed locally**, complete all offline build + unit-test verification and present a concise manual in-game verification checklist instead of failing.

---

## 5. Deep Reference Docs

- [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html) ([live web version](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html)) — 13-language feature & mechanics catalog with implementation status and priority tiers. When picking or suggesting new features for core OStimGTA PRs, **prioritize mechanics directly related to scenes** (`tier: "core"` — scene control, physics/IK, physiology, clothing/props, furniture/vehicles, audio/facial, camera/PhotoMode, scene UI/UX); broader world/economy/crime/romance loops are lower priority for core and fit better as companion mods via [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).
- [`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md) — Verified GTA VI `1.0.2.1` RVAs, 64-bit native gotchas (radians, capsule Z-shift, yaw drift), MetaPed, `CrExpressions`, skeleton/hair/facial internals, and hot-reload invariants.
- [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md) — External Integration C ABI v1 specification.
- [`tools/vodka_mcp/README.md`](tools/vodka_mcp/README.md) — `vodka-mcp` commands, CLI examples, and OStimGTA menu/QA recipes.
- [`CONTRIBUTING.md`](CONTRIBUTING.md) & [`.github/PULL_REQUEST_TEMPLATE.md`](.github/PULL_REQUEST_TEMPLATE.md) — Contribution policy and PR checklist.
