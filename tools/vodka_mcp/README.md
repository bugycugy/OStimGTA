# VODKA MCP & Standalone Automation Bridge (`VodkaMCPBridge.asi`)

Standalone ViceHook `.asi` mod + Python CLI (`game_ctl.py`) + zero-dependency MCP server (`vodka_mcp_server.py`) for automated GTA VI / VODKA testing without wasting LLM tokens.

## First-Time Setup (Windows)

1. **Install Python dependencies** (Python 3.10+):
   ```powershell
   pip install -r tools/vodka_mcp/requirements.txt
   ```
2. **Build and deploy the in-game bridge plugin** (requires Visual Studio 2022+ C++ x64 tools):
   ```bat
   tools\vodka_mcp\build_bridge.bat
   tools\vodka_mcp\deploy_bridge.bat
   ```
3. **Optional zero-focus capture helpers** (recommended so tests never disturb your main monitor):
   - `tools\vodka_mcp\build_wgc_shot.bat` — Windows.Graphics.Capture helper (`wgc_shot.exe`) for zero-focus D3D12 screenshots.
   - `tools\vodka_mcp\build_vdd_helper.bat` — Parsec Virtual Display Driver helper (`vdd_helper.exe`, requires Parsec VDD installed; automatically skipped if absent).
   - `ffmpeg` on `PATH` — only required for `record-clip` GIF/MP4 capture.
4. **Paths & configuration:**
   - By default `game_ctl.py` reads `paths.larpExe` and `paths.gameDir` from VODKA Launcher's `%APPDATA%\app.skuza.vodka\launcher-config.json` and installs plugins to `%LOCALAPPDATA%\VODKA\mods\`.
   - Override any path via environment variables if your setup differs: `GTA6_GAME_DIR`, `VODKA_DIR`, `VODKA_MODS_DIR`, `VODKA_EXE`.
5. **MCP auto-discovery:**
   - The repository root includes [`.mcp.json`](../../.mcp.json), which registers `vodka-mcp` automatically in **Claude Code** (approve the project MCP server prompt when opening the repo).
   - For other MCP clients, point stdio MCP to `python tools/vodka_mcp/vodka_mcp_server.py`.

## Components

- `src/VodkaMCPBridge.cpp` — Independent ViceHook `.asi` plugin exposing Named Pipe `\\.\pipe\VodkaMCPBridge` (`PING`, `STATUS`, `PEDS`, `MEASURE_FPS`, `CAM_FRAME`, `CAM_SET`, `CAM_FOCUS`, `CAM_RELEASE`, `PROBE_POINT`, `SCAN_AREA`, `FIND_SPOT`, `SET_TIME`, `SET_WEATHER`, `TP`, `TP_REL`, `BRING_NPC`, `SPAWN_PED`, `SPAWN_VEH`, `NOTIFY`, `SET_INVINCIBLE`, `FREEZE`, `KEY`, `KEY_HOLD`, `OVERLAY_SHOT`, `BLIPS`, `NATIVE_CALL`, `NATIVE_TICK`, `RELOAD`).
- `build_bridge.bat` / `deploy_bridge.bat` — Compile and install `VodkaMCPBridge.asi` into `%LOCALAPPDATA%\VODKA\mods\`.
- `src/wgc_shot.cpp` / `src/vdd_helper.cpp` — Optional background Windows.Graphics.Capture and Parsec VDD helpers.
- `game_ctl.py` — Standalone CLI & Python library for lifecycle (`start`, `stop`, `reload`, `deploy`), in-game actions, screenshots, GIF/MP4 clips, logs, session locking, and batch JSON scenarios (`run`).
- `vodka_mcp_server.py` — Stdio MCP server registered as `vodka-mcp` in root `.mcp.json`.

## Capabilities & Command Reference

### 1. Character-Targeted Camera Framing & Native DoF Autofocus
- **128-bit Unique Ped IDs (`STATUS` / `PEDS` / `vodka_peds`):** Lists the player and up to 16 nearby living human NPCs with full `"0xA:0xB"` 128-bit handles, distances, headings, models, gender, and live 3D `head` / `pelvis` world coordinates.
- **`CAM_FRAME` (`vodka_cam_frame` / `game_ctl.py cam-frame`):**
  - Holds a drift-free scripted camera (`DEFAULT_SCRIPTED_CAMERA`) immune to desktop mouse/keyboard input, aimed at 1 or 2 characters (`ped1`, optional `ped2`) or exact body parts/bones (`part`: `auto`/`body`, `head`/`face`, `neck`, `chest`, `belly`, `pelvis`/`groin`/`vulva`, `thighs`, `knees`, `floor`/`ground`, or any bone name).
  - Ped selectors: `player`/`p0`, `nearest`/`partner`/`p1`, `nearest_female`/`female`, `nearest_male`/`male`, `nearby:<idx>`, or exact `"0xA:0xB"` / `"0xB"`.
  - With **2 characters**, `azimuth=0` frames side-by-side (`ped1` left, `ped2` right), `+90` looks from behind `ped2` toward `ped1`, `-90` from behind `ped1` toward `ped2`; `dist=0` auto-fits both characters. With **1 character**, `azimuth=0` faces front and `180` faces back.
  - Tracking modes (`track`): `aim` (locked position, live aim + autofocus), `full` (follows moving actors), `static` (frozen position + angle, live autofocus only).
  - `avoid_wall=true` raycasts `target -> camPos` against world/vehicles/props and clamps distance forward (`wall_clamped: true`) to prevent wall/car clipping.
- **Native DoF Autofocus (`focus` + `CAM_FOCUS` / `vodka_cam_focus`):**
  - `focus=sharp` locks tack-sharp focus onto the skin surface (applies an anatomical front-surface bias at macro distances so eyes/nose/skin stay sharp instead of back-focusing on the skull pivot).
  - `focus=bokeh` (`dof=0.5..0.9`) keeps both specified characters in focus while blurring the background.
  - `focus=manual` + `focus_dist=<m>` locks a fixed focus plane.
- **`CAM_SET` / `cam_sweep` / `CAM_RELEASE`:**
  - `CAM_SET` places the scripted camera at exact world `(x, y, z)` looking at `(tx, ty, tz)` or `(yaw, pitch)`.
  - `cam_sweep` (scenario action) drives smooth ~30 Hz sinusoidal `yaw`, `pitch`, or lateral `strafe` oscillation around the current camera pose for parallax / render-sync QA.
  - Always call `CAM_RELEASE` (`vodka_cam_release` / `game_ctl.py cam-release`) before exiting scenes or hot-reloading.

### 2. Spatial Terrain, Obstacle & Lighting Reconnaissance
- **`PROBE_POINT` (`vodka_probe_point` / `game_ctl.py probe-point`):** Returns `ground_z`, surface `normal`, `slope_deg`, `roughness_cm` (curb/step check), 8-direction clearance radar (`clear`/`world`/`vehicle`/`prop`, foliage-aware via `kObstacleFlags = 1|2|16|256`), `open_sky` + `ceiling_m`, physical sun-raycast `direct_sun`, `light_level`/`light_tag`, and `sun_face_heading`.
- **`SCAN_AREA` (`vodka_scan_area` / `game_ctl.py scan-area`):** Scans up to an 11×11 grid in <40 ms; returns sun vector, terrain summary, nearby vehicles, top-5 ranked spots, and a north-up ASCII map (`*=best @=center S=flat+sun .=flat+shade V=vehicle #=obstacle ^=slope/curb R=roof`).
- **`FIND_SPOT` (`vodka_find_spot` / `game_ctl.py find-spot`):** Runs `SCAN_AREA` and teleports the player onto the highest-scoring flat, vehicle/obstacle-free, sunlit spot (`tp=1`), optionally facing the sun (`face_sun=1`).

### 3. Deterministic Time, Weather & Actor Setup
- **`SET_TIME <hour> [min=0] [sec=0] [lock=0]` (`vodka_set_time` / `set-time`):** Uses `SET_CLOCK_TIME` (`0x04D21127C5AD3A60`, `p3=FALSE`). `lock=1` refreshes every 4 s inside `scriptMain` (avoids GTA VI `PAUSE_CLOCK`'s null-script access violation).
- **`SET_WEATHER <name_or_hex>` (`vodka_set_weather` / `set-weather`):** Switches weather immediately (`EXTRASUNNY`, `CLEAR`, `CLOUDS`, `OVERCAST`, `RAIN`, `THUNDER`, `FOGGY`, or hex hash).
- **`BRING_NPC [radius=45] [dist=1.5]` (`vodka_bring_npc` / `bring-npc`):** Places the nearest adult human NPC along the live gameplay camera forward direction and faces player and NPC toward each other.

### 4. Zero-Focus Input, Screenshots, Clips & FPS Telemetry
- **`KEY` (`vodka_key` / `key`, default `focus=False`):** Dispatches directly into `ViceHook.dll`'s `KeyboardHandler` vector over the Named Pipe — zero `SetForegroundWindow`, zero `SendInput`, zero cursor movement.
- **`KEY_HOLD <vk|clear> [duration_ms=400]` (`key-hold` / scenario `key_hold`):** Temporarily detours `win32u!NtUserGetAsyncKeyState` for timed background key holds (e.g., FreeCam `WASD`/`QE`/arrows/modifiers) with automatic expiry and clean unload restore.
- **`mouse_hold` (scenario action):** Holds `RMB`/`LMB` (with reentrant brief focus) while executing nested `during` steps (`sleep`, `shot`, `key`, `logs`) and always releases the button in `finally:`.
- **Zero-Focus Screenshots (`vodka_screenshot` / `shot`):** Captures `vodka.exe` via Parsec VDD `ImageGrab` / `wgc_shot.exe` / `PrintWindow` and composites transparent ViceHook 2D UI via `OVERLAY_SHOT` even while unfocused. Pass `overlay=False` (`--no-overlay`) for clean 3D-only captures without unfocused notification toasts. Scenario `shot` steps accept `"width"` as an alias for `"max_width"`, and `game_ctl.py run` reads UTF-8 JSON with or without BOM (`utf-8-sig`).
- **GIF / MP4 Clips (`record-clip` / scenario `record_clip`):** Captures motion clips via `ffmpeg` (`gdigrab` on Parsec VDD with automatic zero-focus `PrintWindow`/WGC fallback) with nested `during` steps and 2-pass `palettegen`/`paletteuse` GIF output:
  ```json
  {
    "action": "record_clip",
    "name": "motion_check.gif",
    "duration": 5.0,
    "fps": 16,
    "width": 800,
    "keep_mp4": true,
    "during": [
      {"action": "sleep", "seconds": 0.4},
      {"action": "key", "key": "enter"}
    ]
  }
  ```
- **FPS Telemetry (`MEASURE_FPS [duration_ms=2500]` / scenario `measure_fps`):** Samples `WAIT(0)` frames with `QueryPerformanceCounter` and returns `{frames, elapsed_ms, avg_fps, p5_fps, min_fps, max_frame_ms}`.

### 5. Global Exclusive Session Lock
- Backed by `%LOCALAPPDATA%\VODKA\vodka_mcp_session.lock` + Win32 mutex `Local\VodkaMcpSessionLockMutex` so concurrent agents/terminals never collide in `vodka.exe`.
- Subcommands: `lock-status`, `lock-acquire --owner <id> --wait 300 --reason "<what>"`, `lock-release --owner <id>` (and global `--owner` / `--wait-lock` flags or `VODKA_LOCK_OWNER` / `VODKA_LOCK_WAIT` env vars).
- `game_ctl.py run` automatically acquires a PID-bound lock with a 15 s heartbeat and releases it in `finally:` (crashed PIDs are cleared automatically). Read-only commands (`status`, `peds`, `logs`, `probe-point`, `scan-area`, `lock-status`) never block.

## Quick CLI Examples

```powershell
python tools/vodka_mcp/game_ctl.py start
python tools/vodka_mcp/game_ctl.py status
python tools/vodka_mcp/game_ctl.py peds
python tools/vodka_mcp/game_ctl.py find-spot --radius 18 --min-clear 2.5
python tools/vodka_mcp/game_ctl.py set-time 13 30 --lock
python tools/vodka_mcp/game_ctl.py set-weather EXTRASUNNY
python tools/vodka_mcp/game_ctl.py bring-npc
python tools/vodka_mcp/game_ctl.py cam-frame --ped1 player --ped2 nearest_female --azimuth 0 --elev 10 --fov 38 --focus sharp
python tools/vodka_mcp/game_ctl.py shot check.jpg
python tools/vodka_mcp/game_ctl.py cam-release
python tools/vodka_mcp/game_ctl.py deploy OStimGTA.asi --mode hot
python tools/vodka_mcp/game_ctl.py stop
```

## OStimGTA Testing Reference

- **Always end active scenes before hot-reload:** Before calling `reload` or `deploy OStimGTA.asi --mode hot`, call `cam_release`, exit any open menus (`Backspace` x2–3), press `End` (`keyEndScene`) — or open `SCENE_MENU` (`;`) on Tab 0 (Compact mode OFF) and press `Up` x1 → `Enter` (`End Scene`) — then wait ~1.5–2.0 s so OStimGTA cleanly releases actors, hooks, and outfits. *(Note: if a third-party `.asi` plugin crashes during ViceHook plugin reload, fall back to a clean `stop` + `start`.)*
- **Intro settle delay:** After `start` reports `ingame: true`, wait **12–17 s** (or poll `status` until `uptime_ms >= 16000` and `dist(pos, cam_pos) < 8.0 m`) so the intro camera zoom finishes before sending hotkeys.
- **Batch multi-step tests:** Short-lived shell commands on Windows may terminate child processes via Job Objects. Batch multi-step tests into a single `game_ctl.py run` / `vodka_run_scenario` call instead of separate shell turns.
- **Hotkeys to avoid in automated tests:**
  - **Never press `F11`** — toggles sibling trainer NoClip transparency.
  - **Prefer `Backspace` or `;` over `Esc`** to close OStimGTA menus — an extra `Esc` after closing menus opens the GTA VI Pause Menu and pauses the script fiber.
  - **Avoid `-` (`VK_OEM_MINUS`) outside text-typing focus** — toggles HUD (`keyToggleHud`).
  - **Toggle `Hide-All-UI` (`H`) OFF before opening menus** — while `H` is active in-scene, `Up`/`Down`/`Enter` drive blind scene transitions instead of normal menu UI.
- **Current OStimGTA menu layout (verified against `src/ui_overlay.h`):**
  - **`START_MENU` (`;` outside scene):** row `0` = `Start 2P`, row `1` = `Start 3P`, row `2` = `Start 1P`, optional `Cast Preset` (only shown if ≥ 1 preset is saved), then `Catalog`, `Sequences`, `Furniture`, `Appearance`, `Saved Characters`, `Settings`.
  - **`SCENE_MENU` (`;` in scene — 3 tabs switched via `Q`/`E`, `Tab` toggles Compact mode):**
    - **Tab 0 (`Scene`):** scene transitions (`navItems`) + `Speed` (if `speedCount > 1`), `Catalog`, `Sequences`, `AutoMode`, `Furniture`, `End Scene`.
    - **Tab 1 (`Actors`):** `Swap Roles`, `Toggle Undress`, `Wardrobe`, `Clean Actors`, `Fluids`, `Appearance`, `Characters`.
    - **Tab 2 (`Camera`):** `FreeCam`, `Cinematic/POV`, `Align`, `PhotoMode`, `Studio Lighting`, `Settings`.
  - **`SEARCH_MENU` (`K` in scene):** `Delete` clears the query, `F` / `/` / `Tab` enters typing mode, `Enter` confirms/launches, `R` cycles stage filter, `X` expands/folds a sequence, `Q`/`E` switches packs.
  - **`SETTINGS_MENU`:** 9 categories (`World`, `Physics`, `Clothing`, `Orgasm`, `Physiology`, `AutoMode`, `Audio & Facial`, `Camera & HUD`, `Controls`), with `Q`/`E` sub-tabs inside `Physiology`, `Audio & Facial`, `Camera & HUD`, and `Controls`.
- **Camera, angles & config hygiene:**
  - Leave OStimGTA FreeCam (`'`) and CinematicCam (`C`) OFF when using `CAM_FRAME` so OStimGTA's 3D D3D12 fluid renderer reads the exact MCP camera matrices.
  - `TP x y z heading` expects **radians** (matching `FIND_SPOT`'s `sun_face_heading`; add `pi` ≈ `3.14159` to rotate 180°).
  - Always back up `%LOCALAPPDATA%\VODKA\mods\OStimGTA.ini` before tests that modify settings and restore it verbatim at teardown.
