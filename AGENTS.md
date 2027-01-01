# OStimGTA — Coding Agent Instructions (`AGENTS.md`)

This repository uses **[`CLAUDE.md`](CLAUDE.md)** as the single canonical entry point for all AI coding agents (Claude Code, Codex, Antigravity, Cursor, GitHub Copilot, etc.).

## Quick Start for Any Agent
1. **Read [`CLAUDE.md`](CLAUDE.md)** first for the repository map, non-negotiable invariants, and build/test commands.
2. **For any feature request or bug fix**, follow the end-to-end pipeline in **[`.claude/skills/feature-pipeline/SKILL.md`](.claude/skills/feature-pipeline/SKILL.md)**.
3. **Before editing engine hooks, natives, MetaPed, skeleton, hair, or facial code**, read **[`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)**.
4. **Before running live GTA VI / VODKA verification**, read **[`.claude/skills/vodka-test/SKILL.md`](.claude/skills/vodka-test/SKILL.md)** and **[`tools/vodka_mcp/README.md`](tools/vodka_mcp/README.md)**.
   - The standalone MCP server is configured in **[`.mcp.json`](.mcp.json)** (`python tools/vodka_mcp/vodka_mcp_server.py`) and has a full CLI fallback via `python tools/vodka_mcp/game_ctl.py`.
5. **Need feature ideas to implement?** Check the 13-language **[`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)** ([live GitHub Pages](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html)). **Prioritize mechanics directly related to scenes** (`tier: "core"`) for PRs into core OStimGTA; broader world/economy/crime systems fit better as companion mods via [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Hard Safety Summary (Never Violate)
- Keep all 18+ safeguards (excluding minors, animals, and dead NPCs) intact and all git content strictly **SFW** & **GPL-3.0**.
- **NEVER** modify `tools/installer_stub.rc` or recompile `OStimGTA_Installer.exe` unless explicitly asked; preserve `tools/prebuilt/OStimGTA_Installer.exe` byte-for-byte.
- **ZERO `.tls` sections** (no `thread_local`), no C++ destructors inside MSVC `__try`, zero heap/locks/natives on animation worker threads, and process-persistent reload-safe hooks (`src/hook_stub.h`).
- Update all **13 languages** in `src/i18n.h` for new UI text and preserve Linux **PengVIn** (`#ifndef OSTIM_PENGVIN`) builds.
- Never commit compiled binaries (`*.asi`, `*.exe`, `*.so`, `*.obj`), screenshots (`tools/vodka_mcp/shots/`), logs, local `.ini` files, or third-party animation packs.
