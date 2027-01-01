# Contributing to OStimGTA

Thank you for your interest in contributing to **OStimGTA**!  
This document explains how to build the project, what kinds of contributions are welcome, and how to submit a Pull Request.

> [!TIP]
> **AI-Assisted Contributing (No Coding Skills Required):** Even without programming experience, you can contribute using any AI coding agent (**Claude Code**, **Codex**, **Antigravity**, **Cursor**, etc.). Just give your agent the link to this repository and describe the feature or bug fix you want — it can clone the repo and follow [`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md), [`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md), `.claude/skills/`, and `vodka-mcp` ([`.mcp.json`](.mcp.json)) through design, implementation, builds, offline tests, and automated in-game QA automatically. Submit the resulting changes as a **Pull Request**.  
> **Feature Ideas & Priority:** See the interactive 13-language [**Feature Ideas Catalog**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=en) (offline: [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)) for implementation examples. **Top priority for core OStimGTA PRs is mechanics directly related to scenes** (scene control, physics/IK, physiology, clothing/props, furniture/vehicles, audio/facial, camera/PhotoMode, and scene UI/UX); broader world, economy, crime, and social gameplay loops are lower priority for core and fit better as separate companion mods built on [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

---

## Scope & Content Policy

Before contributing, please keep these project rules in mind:

1. **Strict 18+ Adult-Only Scope:** Minors, animals, and dead NPCs must remain excluded from all scenes and code paths. Any change weakening or bypassing these safeguards will be rejected.
2. **Clean Repository (No Bundled Packs):** Do **not** commit third-party OStim Standalone animation packs, `.hkx` / `.oanim` pack archives, copyrighted game assets, or compiled binaries (`*.asi`, `*.exe`, `*.obj`, `*.so`) to the repository.
3. **SFW Repository Policy:** Keep all issues, Pull Requests, commit messages, comments, and documentation **Safe For Work (SFW)** in accordance with GitHub's Acceptable Use Policies. Do not upload explicit screenshots or videos to Issues or PRs.
4. **License:** All contributions are licensed under the **GNU General Public License v3.0** ([LICENSE](LICENSE)). Do not submit code copied from proprietary or GPL-incompatible projects.

---

## What Contributions Are Welcome

- **Scene-core mechanics (Top Priority):** Scene control, animation/IK/soft-tissue physics, physiology, clothing/props, furniture & vehicle scene integration, audio/facial expression improvements, camera/PhotoMode tools, and scene UI/UX — see the [**Feature Ideas Catalog**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html) ([`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)) filtered to **Scene-Core Priority**.
- **Bug fixes** in the C++ plugin (`src/`), Linux PengVIn host (`pengvin/`), or Python installer/converter tools (`tools/`).
- **UI Translations & Localization Fixes** in `src/i18n.h` (UTF-8, covering the 13 supported languages or adding new ones).
- **Compatibility improvements** for **ViceHook**, **VISE**, **PengVIn**, and sibling mods (`Kerosene.asi`, `VISF`, etc.).
- **Documentation improvements** in `README.md` or comments.
- **Unit tests** in `tests/`.

For broader world, economy, crime, or romance systems not directly tied to scene mechanics, consider building a standalone companion mod using the External Integration C ABI ([`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md)) or opening a **Feature Request** issue first to discuss the design before spending time on implementation.

---

## Building From Source

### Windows (`OStimGTA.asi` — ViceHook / VISE)

**Prerequisites:**
- Windows x64
- Visual Studio 2022 (with **Desktop development with C++** / MSVC v143, C++20)

**Build:**
```bat
build.bat
```

This builds `sdk\ViceHook.lib` and compiles `src\OStimGTA.cpp` into `OStimGTA.asi` (`/std:c++20 /O2 /MT /utf-8 /W4`).

### Linux (`libostimgta.so` — PengVIn)

**Prerequisites:**
- x86_64 Linux
- `g++` (GCC 11+ with C++20 support)

**Build:**
```bash
./build_pengvin.sh
```

Output is placed in `dist/pengvin/ostimgta/libostimgta.so`.

### Python Tools & Tests

Python tools (`tools/`) and test scripts (`tests/`) require **Python 3.10+**.  
If you modify converter, contact-baking, or scene logic, please run the relevant tests in `tests/` before submitting your PR.

---

## Submitting a Pull Request

1. Fork the repository and create a topic branch from `main` (e.g., `fix/freecam-fov` or `i18n/de-fixes`).
2. Keep changes focused — one logical fix or feature per PR.
3. Match the existing code style:
   - UTF-8 encoding (especially important in `src/i18n.h`).
   - Avoid introducing compiler warnings under MSVC `/W4` or GCC `-Wall`.
   - Do not commit build artifacts, backup folders, or local `.ini` / log files.
4. Test your changes in-game (on ViceHook and/or VISE, or PengVIn for Linux changes) and run applicable unit tests.
5. Open a Pull Request against `main` and fill out the Pull Request template completely.

---

## Reporting Bugs & Requesting Features

- Use the **Bug Report** or **Feature Request** issue templates when opening an issue.
- Include your OStimGTA version, mod loader (**ViceHook** / **VISE** / **PengVIn**), runner (**VODKA / Larp / VIctory / Darner**), and relevant log excerpts (`ViceHook.log` or `vise.log`).
- For general installation questions or gameplay help, see [SUPPORT.md](SUPPORT.md).
