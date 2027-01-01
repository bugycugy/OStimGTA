# GTA VI (`1.0.2.1`) Engine & Modding Reference

> **Target Build:** Grand Theft Auto VI Xbox Series `1.0.2.1` (`game_scarlett_master.exe`, PE timestamp `1794606036`, `SizeOfImage = 0x0B06D000`) running under **VODKA / Larp / VIctory / Darner** (Windows, ViceHook / VISE) or **PengVIn** (Linux x86-64).

This guide captures verified engine internals, RVAs, 64-bit native hashes, skeleton/facial/MetaPed rules, and hot-reload invariants used across `OStimGTA`.

---

## 1. Plugin Architecture (ViceHook / VISE / PengVIn)

```mermaid
flowchart LR
    A["DllMain (ATTACH)"] --> B["scriptRegister(scriptMain)"]
    A --> C["scriptRegister(uiScriptMain)"]
    A --> D["keyboardHandlerRegister(onKey)"]
    B --> E["Game logic / Natives / MetaPed / Physics"]
    C --> F["Pure 2D overlay drawRect/drawText (WAIT 0)"]
    D --> G["Input handling -> mutex command queue"]
    G --> B
```

### Core ViceHook Rules
1. **Separate game logic and 2D UI onto two fibers:**
   - `scriptMain()` runs heavy native operations (streaming, spawning, MetaPed changes, `WAIT(...)`).
   - `uiScriptMain()` renders the 2D overlay every frame (`WAIT(0)` when open, **zero native calls**). Mixing slow native waits with overlay drawing causes severe UI flicker.
2. **No native 2D drawing API in GTA VI:** Use ViceHook's `drawRect`, `drawText`, `createTexture`, and `drawImage` (normalized `0.0..1.0` screen space, `0xRRGGBBAA` color).
3. **Entity / Ped handles are 16 bytes (`uint64_t a, b`), NEVER `int32_t`:** In GTA VI `1.0.2.1`, `a` can be shared across peds while `b` distinguishes individuals. Always store and compare the full 128-bit handle.
4. **Model hashes are 64-bit (`uint64_t`), NOT 32-bit JOAAT:** Computed via `MurmurHash3_x64_128(lowercase_name, seed=0)` taking the low 64 bits (`h1`).
5. **Selective keyboard filtering & reading keys while input is blocked:**
   - `blockGameInput(VH_BLOCK_KEYBOARD)` blocks all keyboard input and ViceHook hooks `user32.dll!GetAsyncKeyState` via MinHook, returning `0` even to `.asi` plugins while blocked.
   - To read live key states inside FreeCam or overlays when game input is suppressed, call `win32u.dll!NtUserGetAsyncKeyState` (see `src/freecam.h`) or track transitions in `KeyboardHandler`.
   - Selective key suppression (e.g., blocking menu arrows or FreeCam WASD while allowing everything else) uses process-persistent IAT hooks on `user32.dll` (`GetAsyncKeyState`, `GetKeyState`, `GetKeyboardState`, `GetRawInputData`) in `vodka.exe` / `SDL3.dll` (see `src/hook_stub.h`).

### Reserved Hotkeys (Avoid Conflicts)
| Keys | Owner |
|---|---|
| `F5`–`F10` | VODKA overlay / FPS / settings |
| `F2`–`F4`, `F11`–`F12` | Kerosene / sibling trainers |
| `~`, `Insert` | ViceHook console & plugin reload |
| `=` / `+` (`VK_OEM_PLUS`) | Frame Generation overlays |
| `;`, `End`, `'`, `,`, `.`, `/`, `K`, `L`, `P`, `J`, `U`, `C`, `-`, `H`, `]`, `RAlt + ;` | OStimGTA (65% keyboard defaults; see `src/config.h`) |

---

## 2. Verified Engine RVA Map (`1.0.2.1`) & 64-Bit Natives

> **Safety Gate:** Always resolve addresses through `src/addr_resolver.h` + `src/sig_patterns.inc` (which checks PE timestamp `1794606036`, `SizeOfImage == 0x0B06D000`, and prologue bytes — or signature scans when `allowSignatureResolve=true`). Note that runners may install a 10-byte `E9 rel32 + 5x NOP` detour on `0x027AB720` (`RemoveCategories`); accept both clean prologues and detours.

### 2.1. Key Engine RVAs (`game_scarlett_master.exe`)
| RVA | Purpose | Notes |
|---|---|---|
| `0x0526E340` | `ResolvePed` (`Ped{a,b}` → `CPed*`) | `uint64_t(const uint64_t ref[2])` |
| `0x00FE83B0` | `GetMetaPed` (ECS handle → `CMetaPed*`) | `ecs = *(uint32_t*)(CPed + 0x9C)` |
| `0x000BF810` | `ModelInfo` (`modelKey64` → `CModelInfo*` + `modelNum`) | `uint64_t(uint64_t key, uint32_t* numOut, uint8_t skipCheck)` |
| `0x05B56080` | `DefaultLook` (12-byte Look `#N` key) | `uint8_t*(uint8_t key16[16], uint32_t modelNum, uint32_t lookIdx)` |
| `0x02778940` | `OutfitRecord` (loaded Look record + item list) | Stamp at `+0x3D8` |
| `0x01A67930` | `BuildItemKey` (12-byte MetaPed item key) | `uint8_t*(uint8_t key16[16], uint32_t item, uint32_t gender, uint32_t pack)` |
| `0x019E4DD0` | `IsMetaPedAssetResident` | `uint8_t(const uint8_t key16[16])` |
| `0x007A0E80` | `RequestMetaPedAsset` (async stream request) | Pass zeroed 32-byte `Delegate{}` |
| `0x019E4E60` | `DirectEquipItem` (`mode=1` piece, `mode=2` Look) | Requires resident asset |
| `0x027AB720` | `RemoveCategories` (strip MetaPed categories) | `flags = 0x1D` |
| `0x019E50C0` | `RemoveMetaPedItem` (strip single item ID) | `void(uint32_t ecs, uint32_t item, uint32_t hideProxy=0)` |
| `0x00065FB0` | `LookupItem` (find `itemDef*`) | `uint64_t(uint32_t gender, uint32_t item)` |
| `0x03E49960` | `LookupIntimateGate` (tag `0x92F4B557` check) | Patch `31 C0 C3` (`xor eax, eax; ret`) unlocks intimate pieces |
| `0x04D9FA40` | `GetAnimRoot` (entity animation/ECS root) | `uint64_t(uint32_t ecs)` |
| `0x04F95310` | `SetExprParam` (write `CrExpressions` morph) | `void(uint64_t exprObj, uint32_t hash, float val)` |
| `0x0ABC3B18`, `0x099A9FE8`, `0x0A95DF30` | Global slot-index bytes `idx1`, `idx2`, `idx3` | Used in 3-layer chain to `exprObj` |
| `0x04DA5740` | `SkeletonPose` (`crFrame` → `crSkeleton` pose) | Primary animation/facial/IK hook (`rcx=skel, rdx=crFrame, r8=boneFrameMap`) |
| `0x04DA4DB0` | `SkeletonUpdateObjectSpace` | Recomputes object-space matrices from local slots |
| `0x04DA4E20` | `SkeletonUpdateBone` | **Scale multiplies cumulatively:** `S_obj = S_par * S_loc` |
| `0x048AB3F0` | `PoseJob` (motion-tree job calling `SkeletonPose`) | `+0x28=workFrame, +0x30=skel, +0x38=map, +0x40=owner` |
| `0x048ADB00` | `CopyJob` (`crFrame` copy for hair/lashes/cloth/state) | `+0x28=to, +0x30=from, +0x38=pairMap, +0x40=plain, +0x50=lim, +0x58=owner` |
| `0x048B0590` | `MotionTreeClothJob` (`crmtNodeCloth`) | **Runs BEFORE `PoseJob`!** Feeds `LazyCrFrameEvaluator` (`0x050893A0`) → `UpdateClothCapsules` (`0x0508F010`) |
| `0x0518B610` | `CollectHairColliders` (`smh_sim` collider packer) | Packs `0x54`-byte `HairCollider` records at `[comp+0xC0]` (`{capacity, count, data*}`) |
| `0x000746E0` | `GetBoneIndexByJoaat` | `bool(uintptr_t skel, uint32_t joaatId, int* outIdx)` |
| `0x04FB4F10` | `GetBoneWorldPos` | `void(uintptr_t skel, V4* outAlign16, int boneIdx)` |
| `0x05129280` | `GetBoneWorldRot` | `void(uintptr_t skel, V4* outAlign16, int boneIdx)` |

### 2.2. Critical Native Gotchas (`src/natives.h`)
- **All angles are in RADIANS, NOT degrees** (`GET_ENTITY_HEADING`, `SET_ENTITY_HEADING`, `SET_PED_DESIRED_HEADING`, `GET_GAMEPLAY_CAM_ROT`, `SET_CAM_ROT`, `GET_FINAL_RENDERED_CAM_ROT`).
- **`SET_ENTITY_COORDS` adds half capsule height (~0.97–1.03 m)** while `GET_ENTITY_COORDS` returns the capsule center. Always calibrate `coordsZShift` from `actual.z - desired.z` (and re-check after removing shoes).
- **`FREEZE_ENTITY_POSITION(true)` does NOT lock player yaw:** Moving the mouse/camera still rotates `m_fDesiredHeading`. Read live `GET_ENTITY_HEADING(ped)` and if drift `> 0.004 rad`, apply `SET_ENTITY_HEADING` + `SET_PED_DESIRED_HEADING` + `FORCE_ALL_HEADING_VALUES_TO_ALIGN`.
- **`TASK_PLAY_ANIM`, `CREATE_SYNCHRONIZED_SCENE`, and `INVALIDATE_IDLE_CAM` do not exist in `1.0.2.1`:** Custom animations run through `SkeletonPose` + `PoseJob` / `CopyJob` / `MotionTreeClothJob`; AFK idle camera is cancelled per-tick via `CAMERA::IS_CINEMATIC_IDLE_CAM_RENDERING` (`0x7A1B32DF74B52D9A`) → `CAMERA::_TRIGGER_CINEMATIC_CAM_EXIT` (`0x2C3F3E766539A5C9`).
- **Hash trap:** `0xE140157F368C1995` is `CLOCK::_IS_CLOCK_PAUSED`, **not** `IS_CINEMATIC_IDLE_CAM_RENDERING` (`0x7A1B32DF74B52D9A`).
- **`SET_ENTITY_COLLISION` ignores `keepPhysics` on `CPed`:** It only sets bucket `2` (`0x48391B87`) in `PedPhysicsCtrl`. To disable ped-vs-ped collision without disabling world collision, use `SET_ENTITY_NO_COLLISION_ENTITY`.
- **Never call `PAUSE_CLOCK`** from an `.asi` plugin (null-script access violation). Lock time by periodically re-applying `SET_CLOCK_TIME` (`0x04D21127C5AD3A60`, `p3=FALSE`).

---

## 3. Character Subsystems

### 3.1. MetaPed (Clothing, Hair, Anatomy, Outfits)
- **12-byte item key layout:**
  - `[0..3]`: `uint32_t item` (opaque MetaPed ID, NOT a JOAAT drawable name).
  - `[4..7]`: `uint32_t pack` (`0x44E21C90` = `joaat("base")` by default).
  - `[8]`: `(keyGender << 4) | type` (`type`: `1 = piece`, `4 = whole Look`).
  - `[9]`: flags (`|= 0x04`), `[10]`: LOD mask (`0x0F`), `[11]`: `0xFF`.
- **`keyGender` is NOT biological gender:** `CPedModelInfo + 0x264` is a MetaPed DB table slot (`0` covers **both male and female** human catalog items). Always check biological sex via native `IS_PED_MALE` (`0x8B7745B99260A055`), and pass `keyGender = 0` to `BuildItemKey` / `LookupItem` for all human peds.
- **State 7 Streaming Poisoning (CRITICAL):** NEVER call `RequestMetaPedAsset` (`0x007A0E80`) for an item from a donor `.zkit` before confirming registration via `BuildItemKey` (`0x01A67930`). Requesting an unregistered item permanently poisons that asset slot to `State 7 (failed)` until game restart. Pin a donor model's Look `#0` via `DefaultLook` + `RequestMetaPedAsset` first.
- **Safe undressing:** Only strip `fullbody` / `basetops` / `basebottoms` if underlying skin layers (`bodyuppers` `0x3817131D` + `bodylowers` `0x44925BFD`) are present; otherwise holes appear in the mesh.
- **Reading equipped items on a live ped:** `CPed + 0x9C` → `ecs` → `GetMetaPed(ecs)` → `count = *(u32*)(meta + 0x160)`, blocks of 3 entries × `0x28` bytes at `*(u64*)(meta + 0x168 + (i/3)*8)`. Each entry has `def = *(u64*)(entry + 0x00)` (`item` at `+0x50`, `cat` at `+0x54`) and `rec = *(u64*)(entry + 0x08)` containing the original 12-byte `PieceKey`.
- **Extra accessory categories:** `beltattachments` (`0xCB9390D3`/`0xB4D1B198`/`0x499877B7`), `holsterswaist` (`0x0BEFAAF4`/`0x2E012B8E`/`0xD20D04A5`), `armorloadout` (`0x62835DE4`/`0xEA5195CA`/`0x53C9F582`), `anklets` (`0xC612EE21`/`0xDBD1BC65`/`0x70D18ACE`), `specs` (`0xAA762282`/`0x429C8851`/`0xC783FBDC`).

### 3.2. Native Body Morphs (`CrExpressions`)
- **3-layer path to `exprObj` (works on player and NPCs):**
  1. `root = GetAnimRoot(ecs)` (`0x04D9FA40`)
  2. `n1 = findNodeSlot(root, *(u8*)(base + 0xABC3B18))` → `p1 = *(u64*)(n1 + 0x08)`
  3. `n2 = findNodeSlot(p1, *(u8*)(base + 0x99A9FE8))` → `p2 = *(u64*)(n2 + 0x18)`
  4. `slot3 = *(u8*)(p2 + 0xC0 + *(u8*)(base + 0xA95DF30))` → `exprObj = *(u64*)(p2 + 0x10 + slot3 * 8)`
- Write morphs via `SetExprParam(exprObj, hash, val)` (`0x04F95310`, safe range `[-0.5 .. +1.5]`). The engine periodically resets controls on outfit/animation changes; re-apply per tick and back off controls the animation actively fights.

### 3.3. Body Size, 32 m Tile Sectors, Skeleton & Hair Colliders
- **32 m sector coordinates (`CPed + 0x40` Mat34V):** `m[12..14]` stores tile-local XY (within a 32 m sector) and world Z; `m[15]` (`CPed + 0x7C`) packs `int16_t sec[2]`. World position = `{m[12] + sec[0]*32, m[13] + sec[1]*32, m[14]}`.
- **Body Size scaling:** Writes `scale - 1.0f` into `w1` (`+0x1C`, `m[7]`) and `w2` (`+0x2C`, `m[11]`) across 4 matrices (`CPed + 0x40`, `*(u64*)(CPed+0x28) + 0x160/+0x1E0`, `*(u64*)(CPed+0x38) + 0x50`) after validating `w1 ≈ w2` and matching positions.
- **Dynamic skeleton parts (`crSkeleton` via `CPed` vtable `+0xA8`):** Equipping/removing MetaPed parts (e.g., male anatomy Part 2, bones `603..612`) changes `partCount`, `totalBones`, `n`, or `skelObj` asynchronously. Always check and rebind bone slots dynamically.
- **`crFrame` / `boneFrameMap` sentinel (`0xFFFFFFFFu`):** Each bone entry is 12 bytes `{u16 tOff, rOff, sOff}` (byte offset `(off & 0x7FFF) * 4`). **NEVER write to slots equal to `0xFFFFFFFFu`** — that is the shared unauthored sentinel; writing it explodes meshes/hair.
- **Hair & Cloth Sync (`PoseJob` + `CopyJob` + `MotionTreeClothJob` + `CollectHairColliders`):**
  - `workFrames` come from a shared engine scratch pool exceeding 64 entries on active NPCs (`kMaxWorkFrames >= 256` in `src/skeleton_engine.h`).
  - In `CopyJob` (`0x048ADB00`), skip ONLY the input copy (`isWorkFrame(to)`); **patch BOTH output buffers** (`out` and `storedState`), otherwise strand hair oscillates toward the standing pose.
  - `MotionTreeClothJob` (`0x048B0590`) runs **BEFORE `PoseJob`** and evaluates head/torso collision capsules directly from the unpatched `crFrame` via `LazyCrFrameEvaluator`. Patching `[job + 0x28]` in a PRE-hook (`src/cloth_pose_hook.h`) keeps skull/shoulder colliders synced with custom poses.
  - `CollectHairColliders` (`0x0518B610`) packs `0x54`-byte colliders (first `0x50` bytes sent to GPU `smh_sim`) in unscaled ped object space sorted by descending priority byte `+0x50`. `src/hair_floor_collider.h` injects a `30 m` floor/furniture collision sphere at index `0` (copied from an existing body capsule `(typeBits & 0x3F) == 2` to preserve genuine layer/flag bits).

### 3.4. Skeleton Geometry, Fingers, Anatomy & Retargeting
- **Ped object space:** `Right = -X`, `Forward = -Y`, `Up = +Z` (`180°` around Z vs entity world basis).
- **`SKEL_Pelvis [1]` and `SKEL_Spine_Root [108]` are SIBLINGS under `SKEL_ROOT [0]`:** Translate `SKEL_ROOT` (never `SKEL_Pelvis` alone) and rotate `SKEL_Spine_Root` alongside `SKEL_Pelvis` so `SKEL_Spine0` never hits a `180°` local wrap that breaks `ExpressionJob` `BM_*/SEC_*` chest/torso helper bones.
- **Metacarpals vs Phalanges:** For fingers 1–4, `skel_*_finger10/20/30/40` are **6–7 cm metacarpal bones inside the palm**. True phalanges are **`finger*1` (MCP), `finger*2` (PIP), `finger*3` (DIP)** (thumb uses `finger00..02`). Writing MCP curl into `finger10..40` folds the palm in half.
- **2-Vector Arm/Hand Alignment:** Align `UpperArm`, `Forearm`, and `Hand` with a two-vector orthonormal basis (`math::twoVecAlignQuat` using `Hand -> Finger21` and `Finger41 -> Finger11`) rather than single-axis shortest-arc to `Finger20` (which induces `32.8°` wrist kink).
- **Cumulative scale warning (`0x04DA4F9A`):** `SkeletonUpdateBone` multiplies `objScale = parentObj.scale * localScale`. Never apply non-unit scale to consecutive bones in a chain — scale only one link (`1.0` on descendants).
- **`Watch_Root [534]`:** Direct child of `SKEL_ROOT`, evaluated before `SkeletonPose`; re-parent to `MH_L_Wrist` / `SKEL_L_Hand` after `SkeletonUpdateObjectSpace` so wristwatches stay on the wrist.
- **Male anatomy (Part 2, bones `603..612`):** `SKEL_Pelvis` → `BM_pelvis` → `BM_pelvisFront` → `MH_C_PenisBase [603]` .. `MH_C_Penis01..03` .. `Head [607]` / `Tip [608]`, plus `MH_C_Scrotum [609]` .. `MH_R_Testicle [612]`. All 6 shaft segments pitch around local `+Z` (`0°` straight down, `+90°` forward, `+180°` up toward belly). Scale only `MH_C_Penis01` (never multiple links).

### 3.5. Facial System (`face_engine` LOD0 vs `FB_*` Bones)
- **LOD0 skin is GPU `face_engine` blendshapes, NOT `FB_Jaw`:** On LOD0 heads (~8,983 verts), **0 skin vertices** are skinned to `FB_Jaw` or `FB_Retargeting_*`. `FB_Jaw [246]` moves **only lower teeth and tongue** — manually pitching `FB_Jaw` pushes teeth through a closed chin.
- **Skinned on LOD0:** `FB_L_Eyeball [598]` / `FB_R_Eyeball [594]` (`locX = Left (-pitch)`, `locY = Up (+yaw)`, `locZ = Forward` — never roll; disable background look-at via `SET_PED_CAN_USE_AUTO_CONVERSATION_LOOKAT(ped, false)` + `TASK_CLEAR_LOOK_AT`) and `FB_Tongue00..02` (only protrude when mouth is opened by a native mood).
- **Native moods (`_SET_PLAYER_FACIAL_MOOD`, `0x59791CA11BEAE9E6`):** Works on **any human ped** (player or NPC). Pass **`priority = 5` or `6`** (engine internals use priority ranks `24..41`; `5 → 47`, `6 → 50`). GTA VI mood names are lowercase without underscores:
  - `moodnormal` (`0xD4C40235`), `moodhappy` (`0x2C823F84`), `moodtired` (`0x8F43E955`), `moodstressed` (`0x8F4FA568`), `moodagitated` (`0xC51610D7`), `moodscared` (`0xDD86AA56`), `moodpanic` (`0xDE533BC6` — wide open mouth), `moodelectrocuted` (`0x6A5285B0` — climax spasm), `moodinjuredmedium` (`0x6F4C55A2`), `moodsleeping` (`0x0B416790` — closed eyes), `moodknockout` (`0x0E1642D7`), `moodangry` (`0x08322EB1`), `moodangryinjured` (`0xAB85D7C4`), `mooddisgust` (`0x4292F843`), `mooddead` (`0x89D0343A`), `mooddeaddrowning` (`0xBF510728`).

---

## 4. Hot-Reload (`Insert` / VISE `.vise-hot`), `DllMain` & Memory Safety

These invariants are mandatory for all C++ code in `src/`:

1. **Process-Persistent Chainable Hook Stubs (`src/hook_stub.h`):**
   - Sibling mods (e.g., `Kerosene.asi`) may chain on top of our IAT or code-detour hooks and remain resident across `Insert` reloads. Unloading a DLL that was hooked directly causes immediate `0xC0000005` into `*.asi_unloaded`.
   - Allocate a persistent 4 KB `VirtualAlloc(..., PAGE_EXECUTE_READWRITE)` stub page published via process env var (`__OSTIMGTA_*_STUB_*`), register `RUNTIME_FUNCTION` via `RtlAddFunctionTable` (so SEH unwind never crashes), atomically ref-count `inFlight`, and chain through existing `FF 25` stubs.
   - **Publish order:** Always write `origFn` BEFORE publishing `activeHook` (release semantics).
   - **Teardown order (`DllMain(DLL_PROCESS_DETACH)`):** Set `activeHook = nullptr` and wait for `inFlight == 0` (bounded timeout ~150–250 ms) **BEFORE** clearing or restoring any global state.
   - **NEVER patch executable game code** (e.g., `restoreIntimateGate`) from `DllMain(DLL_PROCESS_DETACH)` without suspending threads.
2. **XAudio2 Loader Lock Deadlock (`src/audio_engine.h`):**
   - Calling `IXAudio2::Release()`, `StopEngine()`, `DestroyVoice()`, or `FreeLibrary(xaudio2_9.dll)` inside `DllMain(DLL_PROCESS_DETACH)` deadlocks under the Windows Loader Lock.
   - Pin `xaudio2_9.dll` via `GET_MODULE_HANDLE_EX_FLAG_PIN`, store `PersistentXAudioCtx` and active PCM buffers on `GetProcessHeap()` (published via `__OSTIMGTA_XAUDIO_CTX_V1`), and never touch XAudio2/COM in `DLL_PROCESS_DETACH`.
3. **Zero `.tls` Section (No `thread_local`):**
   - Never use `thread_local` (especially `thread_local std::mt19937`, which inflates `.tls` by ~20 KB per engine thread and destabilizes dynamic load/unload). Use lock-free `std::atomic<uint64_t>` xorshift64* (`ostim::rng`) or stack locals.
4. **MSVC SEH (`/EHa`) Constraint:**
   - Never declare C++ objects with non-trivial destructors (`std::string`, `std::vector`, etc.) inside functions containing `__try / __except`. Isolate guarded raw memory reads/engine calls in tiny POD helper functions (`guardedXxx`).
5. **Worker-Thread Discipline:**
   - Code running inside `SkeletonPose` / `PoseJob` / `CopyJob` / `MotionTreeClothJob` / `CollectHairColliders` hooks runs on RAGE animation worker threads: **zero heap allocations, zero blocking mutexes, zero native calls**. Exchange state with `scriptMain` via lock-free triple-buffered / seqlock snapshots.
6. **VRAM & Engine TLS Safety:**
   - Always call `SET_MODEL_AS_NO_LONGER_NEEDED` after spawning, cap unique `.zkit` models spawned simultaneously, never invoke engine functions that read game TLS slot 0 (e.g., `LoadLook`) from script fibers, and pass zeroed 32-byte `Delegate{}` structs (never script-program callbacks).
