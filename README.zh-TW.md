<div align="center">

# OStimGTA

**適用於 Grand Theft Auto VI（`1.0.2.1`）的 OStim Standalone 動畫與場景框架**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · 🇹🇼 **繁體中文**

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#系統需求)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** 是一款專為 **Grand Theft Auto VI（在 VODKA / Larp / VIctory / Darner 下執行的 Xbox Series `1.0.2.1` 版本，以及 Linux PengVIn）** 打造的原生外掛程式，將 **OStim Standalone** 動畫框架完整引入 GTA VI —— 具備即時角色動畫、自然身體接觸、軟組織與程序化物理效果、生理表現特效、拍照模式與攝影棚燈光、生動臉部表情、3D 立體音效、分階段脫衣與身體構造自訂、已儲存角色、電影導演 / 第一人稱 POV / 自由鏡頭，以及完整的 13 種語言遊戲內介面。

> [!IMPORTANT]
> **僅限 18 歲以上成年人使用之模組。** 所有場景皆會自動排除未成年人、動物及已死亡的 NPC。  
> **純淨發佈：** 壓縮檔內不隨附任何動畫包。內附的 `OStimGTA_Installer.exe` 會自動設定開放授權的 OStimNG 基礎包，並可讓你透過 GitHub 連結或本機 `.zip` / `.7z` 壓縮檔匯入任何 OStim Standalone 動畫包。

---

> [!TIP]
> **想協助開發 OStimGTA 嗎？完全不需要程式設計背景！**  
> 即使沒有寫程式的經驗，只要擁有 AI 程式碼代理（AI coding agent）訂閱服務（如 **Claude Code**、**Codex**、**Antigravity**、**Cursor** 等），就能貢獻新功能與錯誤修正。只需把此儲存庫連結交給你的代理工具，並描述想新增的功能或修正的問題即可——代理能自行複製儲存庫並開始作業。本儲存庫已內建代理操作指南（[`CLAUDE.md`](CLAUDE.md)、[`AGENTS.md`](AGENTS.md)）、遊戲引擎內部參考（[`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)）、端對端開發流程技能（`.claude/skills/`），以及透過 `vodka-mcp`（[`.mcp.json`](.mcp.json)）運作的遊戲內自動化測試環境，讓代理能自主完成設計、實作、建置與測試 —— 你只需要將成果提交為 **Pull Request** 即可！  
> **正在尋找可實作的功能靈感？** 歡迎瀏覽互動式 13 種語言 [**功能構想目錄**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=zh-TW)（亦提供離線版 [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)）。**核心 PR 將優先採納與場景直接相關的機制**（場景控制、物理/IK、生理表現、服裝/道具、家具/載具、音訊/表情、鏡頭/拍照模式，以及場景 UI/UX）；至於較廣泛的世界、經濟或犯罪系統，在核心外掛中的優先順序較低，更適合透過 [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md) 開發成獨立的輔助模組。

## 功能特色

- **1P、2P 與 3P+ 場景與通用動畫包匯入器：** 支援 OStimNG 基礎場景庫，以及透過 GitHub 連結、Nexus Mods 目錄或本機 `.zip` / `.7z` 壓縮檔加入的任何 OStim Standalone 動畫包 —— 具備場景過渡、速度檔位、自動模式、抽出/高潮與家具偵測。
- **自然接觸與整體場景定位（`/`）：** 針對親吻、口交、手交（含雙手）及插入提供自動對齊；穩固落地腳步與腿部碰撞避讓；指尖表面貼合對齊；整體場景「移動與位置編輯器」（可同步移動所有角色，或對單一角色進行六自由度 6-DOF 微調）；以及髮絲防禿頭與地面穿透修正。
- **生理表現引擎（`OCum`、`OSweat` / `OBlush`、`OInflation`）與分階段脫衣（VSU）：** 經 GTA VI 1.0.2.1 驗證的 PTFX 高潮粒子特效與循環肌膚滴落效果、汗水與紅暈累積、腹部膨脹、遇水清洗清除，以及可辨識內衣物的分階段脫衣與多層次穿回系統。
- **PPA（程序化男性部位動畫）與 3D 身體物理：** 針對胸部、臀部、腹部、陰囊及 6 節段軸體樣條彎曲提供即時 3D 彈簧阻尼慣性與相對重力運算 —— 包含隨興奮度變化的勃起狀態、餘韻軟化、抽插衝擊對伴侶軟組織的即時連動、程序化呼吸起伏，以及高潮身體顫抖。
- **生動臉部表情、高潮系統重製與自動眼神接觸：** 具備三階段高潮表情演變（蓄勢攀升 → 痙攣峰值，可選翻白眼效果 → 釋放與「餘韻（`Afterglow`）」）、自然臉部非對稱性、隨體力變化的呼吸節奏、自動追蹤伴侶眼神接觸、寸止控制（`96%`）、保留動作相位的慢動作高潮，以及空間定位 3D 音效。
- **拍照模式（`J`）與攝影棚燈光（`U` / `Shift+U`）：** 即時畫面定格、逐格步進、鏡頭荷蘭角傾斜旋轉（Dutch-angle）、景深（DoF）、即時臉部表情覆寫、感知場景的自動補光（AutoLight），以及可自由移動的自訂攝影棚燈具。
- **外觀、37 通道體型塑形與已儲存角色（1:1）：** 內建脫衣/穿衣系統、36 項原生體型變形參數與直接骨架層級的胸部挺拔調整（`±200%`）、「不沾汙垢」自動清潔（**完全獨立運作**）、完整相容 **VicePeds（`F3`）**，以及 1:1 還原的 NPC 儲存與生成功能。
- **電影導演鏡頭、第一人稱 POV 與自由鏡頭（`C` / `'`）：** 6 種場景感知運鏡模式並支援高潮自動特寫切換、防穿牆自動回拉、手持微晃效果、附著於眼部且具水平穩定的第一人稱 POV、自由飛行/環繞模式的自由鏡頭、滑鼠滾輪縮放，以及抑制掛機閒置鏡頭（AFK idle camera）。
- **智慧場景搜尋（`K`）與隱藏介面盲操導覽（`H`）：** 支援不限順序的多關鍵字搜尋、階段/動畫包/分類篩選（`R`）、行內展開動作序列（`X`）、陣容預設、精簡介面模式，以及完整隱藏所有 UI（`H`）後仍可透過 `↑/↓` + `Enter` 盲操切換場景。
- **13 種介面語言與遊戲內按鍵重設：** 支援英文、俄文、土耳其文、法文、德文、義大利文、西班牙文、葡萄牙文、波蘭文、韓文、日文、簡體中文與繁體中文 —— 可自動偵測 GTA VI 語言或在遊戲內手動切換，所有設定皆儲存於 `OStimGTA.ini`。
- **多載入器與模組相容性：** 支援 **ViceHook**（`mods\`）、**VISE**（`plugins\`，包含 `.vise-hot` 陰影複製熱重載）及 **Linux PengVIn**（`libostimgta.so`），並可與 `Kerosene.asi`、`VISF`、`VicePeds` 與 `BBC Mods` 共存運作。

---

## 系統需求

- **Grand Theft Auto VI（Xbox Series `1.0.2.1` 版本）**，透過 **VODKA**、**Larp**、**VIctory**、**Darner** 或 **Linux PengVIn** 執行。
- **模組載入器（擇一即可）：**
  - **VISE** 或 **ViceHook**（`>= 0.3.2`）—— 任選其一即可運作（VISE 已內建 ViceHook）。
  - **VISE（VI Script Extender）**（[letilav0/VISE](https://github.com/letilav0/VISE/releases)）—— 將 `OStimGTA.asi` 與 `OStimGTA\` 資料夾安裝至 VISE 的 `plugins\` 目錄，並確認 `vise.ini` 中已設定 `enable_overlay = true`（全新安裝 VISE 時為預設開啟）。
  - **PengVIn（Linux）** —— 透過 `./build_pengvin.sh` 編譯 `libostimgta.so`，並將 `dist/pengvin/ostimgta/` 與你的 `OStimGTA/` 資源資料夾複製到 PengVIn 的 `mods/` 目錄中。
- **完全獨立運作：** 不需要任何外部身體構造或修改器模組（例如 `Kerosene.asi`）；若已安裝 `Kerosene.asi`，亦可 100% 完全相容。

---

## Linux / PengVIn 安裝指南（Steam Deck 與桌面版 Linux）

> [!IMPORTANT]
> **在 Linux / PengVIn 上安裝必須同時具備以下兩部分：**
> 1. 來自 `OStimGTA_PengVIn_v*.zip`（或透過 `install_pengvin.sh` 編譯產生）的 **原生 Linux 外掛**（`mod.toml` + `libostimgta.so`），**以及**
> 2. **`OStimGTA/` 資源資料夾**（`animations/`、`data/`、`icons/`、`sounds/`、`translations/`）。
>
> `OStimGTA_PengVIn_v*.zip` **僅包含原生二進位執行檔** —— 並**未**隨附動畫或資源檔案。若只匯入 PengVIn 壓縮檔而未建立或複製 `OStimGTA/` 資料夾，日誌中將會出現 `failed to find assets` 錯誤。

### 方案 A —— 全自動一鍵安裝（推薦）
關閉遊戲、複製（clone）此儲存庫並執行原生安裝腳本（需安裝 `git`、`g++` 11+、`python3` 3.11+、`numpy` 與 `pillow`）：
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- 首次執行時，腳本會自動編譯 `libostimgta.so`、下載並轉換開放授權的 **OStimNG** 基礎包至 `OStimGTA/`，並將所有檔案安裝到 `config.toml` 所指定的 PengVIn `title.mods` 目錄中。不需要 Windows 安裝程式或 ViceHook。
- 日後再次執行時會乾淨地更新 `libostimgta.so`，不會覆蓋你已安裝的動畫包或 `OStimGTA.ini`。
- 若使用非標準路徑，可設定環境變數 `PENGVIN_MODS=/path/to/mods`（亦可選擇性設定包含 `pengvin_mod.h` 的 `PENGVIN_SDK_INCLUDE=/path/to/include`；否則將自動使用內附的 `pengvin/include/pengvin_mod.h`）。

### 方案 B —— 使用預先編譯的 `OStimGTA_PengVIn_v*.zip` 手動安裝
1. 從 [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest)（或 [GitGud 鏡像站](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）**同時**下載 `OStimGTA_PengVIn_v*.zip` **與**主壓縮檔 `OStimGTA_v*.zip`。
2. 將 `OStimGTA_PengVIn_v*.zip` 解壓縮至 PengVIn 的 `mods/` 目錄，使其包含 `<pengvin_mods>/ostimgta/mod.toml` 與 `<pengvin_mods>/ostimgta/libostimgta.so`。
3. 透過以下任一方式產生 `OStimGTA/` 資源資料夾：
   - **直接在 Linux 上操作：** 解壓縮 `OStimGTA_v*.zip`，執行 `python3 _installer/launcher.py`（或從 git 執行 `python3 tools/launcher.py`；需要 `python3-tk`），將目標資料夾指向 `<pengvin_mods>/ostimgta/`、勾選所需動畫包，並點擊 **安裝 / 更新**。
   - **透過 Windows / Wine / Steam Deck 桌面模式：** 在 Windows（或透過 Wine）執行 `OStimGTA_Installer.exe`，再將產生的 `OStimGTA/` 資料夾複製到 `<pengvin_mods>/ostimgta/OStimGTA/`。
4. 確認最終的目錄結構**完全**如下所示：

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # 必要項目：animations/、data/、icons/、sounds/、translations/
```

5. 若 **OStimGTA** 在 PengVIn 中處於停用狀態請先啟用，啟動 GTA VI 後輕按 `;`（或手把 `LB+RB`）即可開啟選單。

## Windows 安裝指南

> [!TIP]
> **逐步安裝與啟動教學影片：** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **從 v1.5.x 升級：** 舊版安裝程式已不再支援 —— 請下載最新版發佈壓縮檔並執行全新的 `OStimGTA_Installer.exe`（採用純淨原生啟動器搭配已簽章的 PSF Python，未使用 PyInstaller / UPX）。點擊 **安裝 / 更新** 即可更新 `OStimGTA.asi` 並為你已安裝的動畫包自動產生接觸資料，**無須重新下載，也不會遺失原有動畫包**。

1. 從 [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest)（或 [**GitGud 鏡像站**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）下載並解壓縮最新版發佈壓縮檔。
2. 執行 **`OStimGTA_Installer.exe`**。
3. 確認目標資料夾 —— 若使用 **ViceHook** 請選擇 `mods\`（通常位於 `%LOCALAPPDATA%\VODKA\mods`），若使用 **VISE** 請選擇執行器的 `plugins\` 資料夾 —— 並保持勾選 **「安裝 / 更新 OStimGTA.asi」**。
4. 點擊 **安裝 / 更新** 以安裝外掛程式與 OStimNG 基礎包。若想新增更多動畫包，請在視窗頂端的匯入器貼上任意 GitHub 動畫包連結，或選擇本機的 `.zip` / `.7z` 壓縮檔。
5. 啟動 GTA VI。首次執行時會自動建立 `OStimGTA.ini`。

---

## 預設操作按鍵（65% 鍵盤配置 —— 可於遊戲內完全自訂）

### 閒置狀態（非場景中）
| 按鍵 | 功能 |
|---|---|
| `;` — **輕按** | 開啟 **開始選單**（1P/2P/3P+、陣容預設、已儲存角色、外觀、家具、設定） |
| `;` — **長按 ≥ 1.0 秒** | 立即開始 **1P 單人**場景 |

### 進行中場景
| 按鍵 | 功能 |
|---|---|
| `;` | 開關 **場景選單** |
| `End` | 立即結束場景 |
| `'` | 開關 **自由鏡頭（FreeCam）**（`Tab` / `O` — 自由飛行 ↔ 環繞；`WASD` / `Space` `E` / `Ctrl` `Q`；`Z`/`X` 或 `[`/`]` — 視野 FOV） |
| `C` | 循環切換 **電影導演 → 第一人稱 POV（依角色切換）→ 關閉**（`Tab` / `O` — 下一個鏡頭 / 切換 POV；`[`/`]` 或滾輪 — 視野 FOV） |
| **滑鼠滾輪** | 鏡頭拉近 / 拉遠 |
| `,` / `.` | 降低 / 提高速度 |
| `/` | 開啟 / 關閉 **移動與位置編輯器**（全角色整體平移，或單一角色 6-DOF 微調） |
| `K` | 開啟 / 關閉 **場景搜尋**（`R` — 階段篩選，`X` — 展開序列） |
| `L` | 開關 **自動模式（Auto-Mode）** |
| `P` | **抽出 / 高潮** |
| `J` | 開關 **畫面定格拍照模式** |
| `U` / `Shift+U` | 循環切換 **自動補光（AutoLight）**（`關閉 / 自動 / 開啟`）/ 開啟 **拍照與燈光攝影棚** |
| `-` | 顯示 / 隱藏 HUD |
| `H` | 隱藏 / 顯示 **所有 OStim 介面**（選單 + HUD + 提示；支援 `↑/↓` + `Enter` 盲操切換場景） |

選單導覽：方向鍵、`Enter` — 確認、`Backspace` / `Esc` — 返回 / 關閉。

---

## 更新日誌

> 以下僅列出最新次要版本（`6.0.x`）的變更內容。如需查看所有版本的完整更新日誌，請造訪 [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases)（或 [**GitGud Releases 鏡像站**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）。

### v6.0.0.1
- **Windows Defender 封裝誤報修正（`Trojan:Script/Wacatac.B!ml`）：** 修正 `tools/build_portable_installer.py` 中發佈 `.zip` 檔的項目排序，使根目錄文件與二進位檔案（`LICENSE`、`NOTICE.md`、`OStimGTA.asi`、`OStimGTA_Installer.exe`、`README*.md`）先於 `_installer/` 執行環境與 `.py` 腳本封裝。先前因 Windows 不區分大小寫的路徑排序將 `_installer/*.py` 置於壓縮檔位元組位移 0 處，導致 `OStimGTA_v6.0.0.zip` 觸發 Windows Defender 雲端對腳本壓縮檔的機器學習誤報（`Trojan:Script/Wacatac.B!ml`）。已在啟用即時 MAPS 雲端的標準 Windows 11 Hyper-V 虛擬機中，於 `Default`、`HighPlus` 與 `ZeroTolerance` 三種等級下驗證完全乾淨（0 項威脅）。
- **安裝程式動畫包目錄 —— 作者明確許可（`NCK30`）：** 於 `OStimGTA_Installer`（完整在地化為 13 種語言，附一鍵複製安裝連結按鈕）的「開源授權」區塊後方以及 `NOTICE.md` 中，新增專屬的 **「作者明確許可」** 分區，收錄 **NCK30's Animations (Adapted)**（由 `tetherball88` 移植）。
- **備註：** `OStimGTA_Installer.exe` 與 v5.7.0 完全相同（維持同一個通過 WDSI 白名單的原生啟動器，`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`）。

### v6.0.0
- **原生 GTA VI 智慧型手機應用程式、聯絡人、夥伴 AI 與即時邀請提示：** 新增遊戲內原生 GTA VI 智慧型手機應用程式，搭配執行期自訂品牌圖示（RDS5 hook）、持久儲存聯絡人（`OStimGTA/contacts.ini`）、情境式召喚/解散夥伴操作、會跟隨玩家前往場景地點的夥伴 AI，以及在 RMB/LT 鎖定 NPC 選單中顯示的原生 `HUD::_UI_PROMPT_*` 即時邀請提示（`showInstantInvitePrompt`、`instantInvitePromptAction`）。
- **2D 覆蓋介面 UI/UX 全面重製與全新品牌標誌：** 將遊戲內覆蓋介面重組為分頁式面板（設定、外觀、角色、衣櫥、液體、對齊、動畫序列）並統一視覺設計規範；新增三段式按鍵提示（`showKeyHints`：關閉 / 精簡 / 完整）、即時液體覆蓋部位徽章、覆蓋介面關閉時的原生通知備援、覆蓋介面與安裝程式通用的全新 OStimGTA 標誌，以及修正 `NtUserGetAsyncKeyState`，確保自由鏡頭下長按捲動選單與組合鍵皆能穩定運作。
- **遊戲介面與安裝程式完整 13 種語言在地化（新增土耳其文 / `Türkçe`）：** 全面支援**土耳其文（`Türkçe`）**，涵蓋遊戲內介面（全部 760 條字串）、安裝程式（`launcher_i18n.py`）、Linux PengVIn（`LANG=tr*`）及 [`README.tr.md`](README.tr.md)（移植並擴充自社群成員 `bugycugy` 的 PR #19），同時在安裝程式中加入 13 種語言下拉式選單與作業系統語言自動偵測功能。
- **次世代接觸 IK、雙向彈性握持與軟組織貼合變形：** 新增支援體型變形感知的通用身體距離場（SDF）、時間軸穩定的手部接觸 IK、雙向彈性陰莖握持物理、軟組織接觸貼合、軸體 IK 與乳溝包夾解算器、膝蓋極向量間隙控制、核心間距自動分離，以及針對 Skyrim/OStim 重定向片段的極端頸部軸向扭轉修正。
- **生理表現、液體與清潔系統升級（接觸 AO、淋浴/洗手台清洗、更明亮噴射與 PengVIn 備援）：** 新增 D3D12 接觸環境光遮蔽（Contact AO）算繪通道、最佳化 OCum/OSweat 著色器、修正口交唇部裁切問題、提升陰暗室內環境下拋物線射精軌跡的亮度與顯色、新增室內淋浴與洗手台「梳洗清潔」（Freshen Up）互動（可清除體液、汗水與紅暈），以及為原生 Linux / PengVIn 環境提供非 D3D12 的 OCum/OSweat PTFX 搭配 `SET_PED_SWEAT` 備援方案（`renderer=d3d12|ptfx-fallback`）。
- **60 FPS 逐影格自動補光（AutoLight）：** 自動補光現改由逐影格鏡頭 hook 以完整 60 FPS 運作，並搭配時間平滑處理。
- **遊戲手把全面升級（DualSense/DS4 HID、GameInput 攔截、快速對齊與 PengVIn 手把修正）：** 新增原生 DualSense / DualShock 4 的 `winmm` HID 支援、選用式選單開啟時攔截 GameInput 輸入（`gamepadBlockGameInMenu`）、`gamepadMenuChord=OFF` 選項、改進快速對齊操作（`Toggle LB+R3` 放開即觸發不再卡鍵；`Hold LB` = `LB+RB+LT/RT`），並修正 Linux / PengVIn 上 Xbox 控制器輸入鎖死的問題。
- **持久化體型塑形、衣櫥 / Modmee 相容性與脫衣/設定檔修正：** 體型變形覆寫現可依 `modelKey` 持久儲存於 `saved_characters.ini`；脫衣與穿回過程中保留非基礎服裝的穿戴狀態；修正西裝外套穿透變透明與穿回時無條件強制移除男性構造的問題；去除重複的已儲存服裝分類以相容 Modmee 與自訂服裝；並強化 `OStimGTA.ini` 解析邏輯（支援行內 `;`/`#` 註解、`[Undressing]` 區段優先權、`.vise-hot` 路徑，以及啟動時的 `Config:` 日誌輸出）。
- **Virt-A-Mate（`.var`）匯入器、VISE 自動啟用覆蓋層與 PengVIn 模組瀏覽器（PR #16）：** 新增 AcidBubbles Timeline `SerializeMode=2` 精簡十六進位解碼、VaM 角色性別自動推斷、完整保留骨盆抽動 / storable 姿勢 / 跨 atom 父層關係 / 多圖層 `.vap` 片段；安裝至 VISE `plugins/` 時自動於 `vise.ini` 啟用 `enable_overlay = true`；支援本機動畫包解壓縮快取，以及 PengVIn Mod Browser 專用發佈封裝。
- **備註：** `OStimGTA_Installer.exe` 與 v5.7.0 完全相同（維持同一個通過 WDSI 白名單的原生啟動器，`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`）。

---

## 外部整合 API（模組相容層）

OStimGTA 提供僅標頭檔、具版本控制的 **C ABI（`sdk/ostim_external_api.h`）**，作為第三方 GTA VI 模組（**VISF**、**Intimacy**、**Adult Enterprise**、戀愛/犯罪/經濟外掛以及輔助橋接模組）的開放整合標準：

- 零連結期相依性（Windows 使用 `GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")`，Linux PengVIn 使用 `dlsym`）。
- 支援執行期功能協商（`GetCapabilities()`）、場景目錄與即時狀態查詢、非同步事件訂閱（`scene.*`、`actor.*`、`environment.*`），以及明確的**家具與定位錨點覆寫**（`OSTIM_CAP_SCENE_ANCHOR` —— 世界座標、朝向角度、表面高度、選用實體控制代碼，並在場景過渡時保留自動偵測覆寫設定）。
- 完整規格書與 C++ 橋接範例請參閱：[**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md)。

---

## 社群、參與貢獻與支援

- **官方鏡像站（原始碼與發佈版本）：** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **需要協助或尋找官方模組頁面？** 請參閱 [SUPPORT.md](SUPPORT.md)。
- **想貢獻程式碼、錯誤修正或翻譯？** 請參閱 [CONTRIBUTING.md](CONTRIBUTING.md)。
- **回報安全性問題？** 請參閱 [SECURITY.md](SECURITY.md)。
- **社群行為準則：** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)。

---

## 授權條款與致謝

OStimGTA 採用 **GNU General Public License v3.0** 授權條款發佈（[LICENSE](LICENSE)）。  
完整的第三方授權條款與致謝名單請參閱 [NOTICE.md](NOTICE.md)：
- **ViceHook**（Ethan Aldrich）、**GTA VI NativeDB**（`modpapi/scripthook-vi`）、**Kerosene**（ACDevkit）
- 開放授權動畫包：**OStim Standalone / OStimNG**（VersuchDrei、Sairion350、Qudix、Ace、Moon、Gus Crow、Keed）、**OARE**（`acepleiades`、Frolique）以及 **Sole Purpose**（`CallMeMoon`）。
- 作者明確許可（未隨附於壓縮檔，可選擇性於本機匯入）：**NCK30**（由 `tetherball88` 移植至 OStim Standalone）。
- 預覽/展示動畫（未隨附於壓縮檔，可選擇性於本機匯入）：**FlufyFox**、**Mitos** 與 **Mike24**（由 `Foamimi` 移植）。
