---
name: game-test
description: Token-efficient automated in-game testing of GTA VI mods using game-mcp (GameMCPBridge.asi + game_ctl.py + game_mcp_server.py). Use whenever launching, hot-reloading, testing, screenshotting, recording clips, measuring FPS, or closing GTA VI to verify mod behavior visually and via ViceHook.log.
---

# GTA VI Automated In-Game Testing (`game-mcp`)

Use the project's **`game-mcp`** MCP server (auto-registered in [`.mcp.json`](../../../.mcp.json)) or its standalone CLI fallback (`python tools/game_mcp/game_ctl.py`), backed by `GameMCPBridge.asi` (`\\.\pipe\GameMCPBridge`).

See [`tools/game_mcp/README.md`](../../../tools/game_mcp/README.md) for full setup instructions, local `.env` / environment overrides (`GTA6_RUNNER_EXE`, `GTA6_MODS_DIR`, `GTA6_GAME_DIR`), and OStimGTA-specific menu/QA recipes.

---

## First-Time Prerequisite Check

Before your first live test run on a machine:
1. Ensure Python deps are installed: `pip install -r tools/game_mcp/requirements.txt` (`psutil`, `Pillow`, `pywin32`).
2. Configure `GTA6_RUNNER_EXE`, `GTA6_MODS_DIR`, and `GTA6_GAME_DIR` in your environment or in a local gitignored `tools/game_mcp/.env` file.
3. Ensure `GameMCPBridge.asi` is built and deployed:
   ```bat
   tools\game_mcp\build_bridge.bat
   tools\game_mcp\deploy_bridge.bat
   ```
   *(Optional zero-focus capture helpers: `build_wgc_shot.bat`, `build_vdd_helper.bat`, and `ffmpeg` on `PATH` for GIF clips.)*
4. If GTA VI is not installed on the current machine, report that live QA cannot run locally and give the user a concise manual verification checklist instead.

---

## Core Efficiency & Isolation Rules (MANDATORY)

1. **Delegate heavy QA runs to a subagent when your agent harness supports subagents.**
   - Keep the main conversation context clean of raw `ViceHook.log` dumps and trial-and-error frames.
   - Give the QA runner a clear checklist: what to deploy, exact test conditions, Pre-Capture Shot Specification, pass/fail criteria, and ask for a compact verdict (`PASS`/`FAIL` per check, log evidence, and paths to proof screenshots/GIFs).

2. **NEVER do screenshot → click → screenshot → click loops.**
   - Do **not** take screenshots to check if the game finished loading, where the player is, or whether an NPC is nearby.
   - `game_start` launches the game, passes the title/account picker screen, and polls `GameMCPBridge.asi` until `ingame: true`. Wait ~12–17 s after `ingame: true` (or poll `game_status` until `uptime_ms >= 16000` and `dist(pos, cam_pos) < 8.0 m`) for the intro camera zoom to settle.
   - `game_status` and `game_peds` return player coords/heading, camera pose, and up to 16 nearby adult NPCs with 128-bit IDs (`"0xA:0xB"`) and live 3D `head`/`pelvis` coordinates as tiny JSON (**0 image tokens**).
   - `game_logs` (`which="vicehook"`, with `grep`) verifies mod init, hooks, and errors without screenshots.

3. **Batch multi-step tests into ONE `game_run_scenario` / `game_ctl.py run` call.**
   - Combine setup, actions, shots, log checks, and teardown into a single JSON scenario instead of turn-by-turn shell calls (remember: short-lived shell commands on Windows may terminate detached child processes unless batched or properly detached):
     ```json
     [
       {"action": "start"},
       {"action": "sleep", "seconds": 15},
       {"action": "find_spot", "radius": 18, "min_clear": 2.5, "face_sun": true},
       {"action": "bring_npc", "radius": 50, "dist": 1.5},
       {"action": "key", "key": ";"},
       {"action": "sleep", "seconds": 0.5},
       {"action": "key", "key": "enter"},
       {"action": "sleep", "seconds": 2.5},
       {"action": "cam_frame", "ped1": "player", "ped2": "nearest_female", "azimuth": 0, "elev": 10, "fov": 38, "focus": "sharp"},
       {"action": "shot", "name": "verify_scene.jpg"},
       {"action": "cam_release"},
       {"action": "key", "key": "end"},
       {"action": "sleep", "seconds": 1.5},
       {"action": "logs", "which": "vicehook", "lines": 30, "grep": "OStim"},
       {"action": "stop"}
     ]
     ```

4. **Use programmatic bridge primitives instead of fighting FreeCam or walking manually.**
   - **Scout terrain & lighting first:** Use `game_find_spot` / `game_scan_area` / `game_probe_point` to find flat, obstacle-free, sunlit ground and teleport directly there. Set deterministic lighting with `game_set_time(hour, min, 0, lock=True)` and `game_set_weather("EXTRASUNNY")`.
   - **Move/position actors programmatically:** Use `game_tp`, `game_bring_npc`, or `game_spawn`.
   - **Aim cameras & autofocus deterministically:** Use `game_cam_frame` (`ped1`, optional `ped2`, `part` = `auto`/`face`/`head`/`chest`/`pelvis`/`thighs`/`floor`/bone name, `dist` = `0` auto-fit or explicit meters, `azimuth`, `elev`, `fov`, `focus` = `sharp`/`bokeh`/`manual`, `avoid_wall=true`) instead of nudging FreeCam. Leave OStimGTA's FreeCam (`'`) and CinematicCam OFF when using `game_cam_frame`. Always call `game_cam_release` before exiting scenes or hot-reloading.
   - **Safe hot-reload:** Before calling `game_reload` or `game_deploy_mod(asi_path, mode="hot")`, **ALWAYS** call `game_cam_release`, exit any active OStimGTA scene (`Backspace` x2–3 → `End`, or `;` → `Up` x1 → `Enter` on Tab 0 with Compact mode OFF to trigger `End Scene`), wait ~1.5–2 s, and verify scene cleanup in `ViceHook.log`. Reloading mid-scene leaves actors/hooks dirty.

5. **Respect exclusive session locks, zero focus steal, configs, and cleanup.**
   - **Global Exclusive Session Lock:** `game_ctl.py` and `game_mcp_server.py` enforce `tools/game_mcp/logs/game_mcp_session.lock` (Win32 mutex `Local\GameMcpSessionLockMutex`). Pass `--owner <task-id> --wait-lock 300` on CLI commands or let `game_ctl.py run` manage the PID-bound lock automatically. Never kill the game process to bypass `GAME_LOCKED`.
   - **Zero focus steal:** Bridge commands (`KEY`, `KEY_HOLD`, `CAM_*`, `OVERLAY_SHOT`) and background screenshots run without stealing focus or moving the user's cursor. Do not pass `focus=True` unless raw engine input (e.g., `mouse_hold` RMB NPC focus) strictly requires it.
   - **Never leave `OStimGTA.ini` dirty:** Before any test that toggles settings or keybinds, back up `%GTA6_MODS_DIR%\OStimGTA.ini` and restore it verbatim at teardown.
   - **Crash triage logs:** If the game crashes or exits unexpectedly, inspect `%GTA6_MODS_DIR%\ViceHook.log`, `tools/game_mcp/logs/game_last.log`, and any configured `GTA6_LAUNCHER_LOG`.
   - **Always stop the game** (`game_stop`) when the test run finishes unless the user asked to leave it open.

---

## Verification Precision & Visual Audit Rules (MANDATORY)

1. **Formulate a Pre-Capture Shot Specification BEFORE running the scenario — and audit every frame afterward.**
   - Specify in advance:
     - **Full lifecycle coverage:** before state → active execution/contact/impact → immediate consequence & persistent aftermath.
     - **Unobstructed framing:** exact angle, distance, and focus mode with zero occlusion (no limbs, props, walls, or stale notifications hiding the subject; use `overlay=false` for pure 3D rendering checks).
     - **Clear visual pass/fail criteria:** what "working as designed" must visibly look like.
   - **Post-Capture Audit:** Inspect every captured image. If a frame is occluded, out of focus, mistimed, or incomplete, reject it as invalid evidence, adjust framing/timing, and re-shoot.

2. **Never infer `PASS` from logs alone.**
   - Log lines only prove code executed — not that rendering, alignment, physics, lighting, or UI actually look right. If an effect is broken, distorted, barely visible, or fails to persist, mark **`FAIL`**.

3. **Capture GIF/MP4 clips for dynamic motion effects & FPS telemetry for perf-sensitive changes.**
   - Use `record_clip` (with nested `during` steps) for physics, fluids, camera transitions, and cloth/hair motion (`tools/game_mcp/shots/*.gif` — keep out of git!).
   - Use `measure_fps` (`MEASURE_FPS`) to check baseline vs in-scene vs post-scene FPS regressions.

4. **Engineer clean, controlled test conditions.**
   - Move to flat sunlit terrain (`find_spot`), set optimal time/weather (`set_time`, `set_weather`) for the feature under test (e.g., night for AutoLight, sunlit + shadow split for fluid shaders), and keep default QA actor pairings clean and deterministic (avoid unrequested edge cases unless specifically testing them).

5. **Keep QA media out of git.**
   - Screenshots and clips belong in `tools/game_mcp/shots/` (gitignored). **NEVER** commit screenshots, GIFs, or videos to the repository.

---

## Continuous Improvement of `game-mcp`

Whenever a test step fails, flakes, or requires an awkward workaround, ask: *"Can a clean, reusable improvement to `tools/game_mcp/` (`GameMCPBridge.cpp`, `game_ctl.py`, `game_mcp_server.py`) eliminate this root cause?"* If yes, upgrade `game-mcp` (rebuild/deploy `GameMCPBridge.asi` if C++ changed) and update the relevant reference sections in [`tools/game_mcp/README.md`](../../../tools/game_mcp/README.md) in place, pruning any superseded or obsolete notes.

---

## CLI Fallback Reference
```powershell
python tools/game_mcp/game_ctl.py start
python tools/game_mcp/game_ctl.py status
python tools/game_mcp/game_ctl.py peds
python tools/game_mcp/game_ctl.py find-spot --radius 18 --min-clear 2.5
python tools/game_mcp/game_ctl.py run <scenario.json>
python tools/game_mcp/game_ctl.py deploy OStimGTA.asi --mode hot
python tools/game_mcp/game_ctl.py logs --which vicehook --lines 40 --grep OStim
python tools/game_mcp/game_ctl.py stop
```
