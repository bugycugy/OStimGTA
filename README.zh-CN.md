<div align="center">

# OStimGTA

**适用于《Grand Theft Auto VI》（`1.0.2.1`）的 OStim Standalone 动画与场景框架**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · 🇨🇳 **简体中文** · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#系统要求)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** 是一款面向 **Grand Theft Auto VI（运行于 VODKA / Larp / VIctory / Darner 的 Xbox Series `1.0.2.1` 版本，以及 Linux PengVIn）** 的原生插件，将 **OStim Standalone** 动画框架完整引入 GTA VI —— 涵盖实时角色动画、自然身体接触、软组织与程序化物理、生理特效、拍照模式与影棚灯光、丰富面部表情、3D 音效、分阶段脱衣与身体细节自定义、已保存角色、电影导演镜头 / 第一人称 POV / 自由镜头，以及完整的 13 国语言游戏内界面。

> [!IMPORTANT]
> **仅限 18+ 成人模组。** 未成年人、动物与已死亡的 NPC 会自动排除在所有场景之外。  
> **纯净分发：** 发行压缩包内不捆绑任何动画包。随附的 `OStimGTA_Installer.exe` 会自动配置开源许可的 OStimNG 基础包，并支持通过 GitHub 链接或本地 `.zip` / `.7z` 压缩包导入任意 OStim Standalone 动画包。

---

> [!TIP]
> **想参与开发 OStimGTA 吗？无需编程基础！**  
> 即使没有编程经验，只要有 AI 编程助手订阅（**Claude Code**、**Codex**、**Antigravity**、**Cursor** 等）就能贡献新功能与修复。只需把本仓库链接发给你的 AI 助手，再描述你想新增的功能或想修复的问题即可——助手会自行克隆仓库并开始工作。仓库中已内置 AI 助手说明（[`CLAUDE.md`](CLAUDE.md)、[`AGENTS.md`](AGENTS.md)）、引擎内部技术文档（[`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)）、端到端开发工作流技能（`.claude/skills/`），以及基于 `vodka-mcp`（[`.mcp.json`](.mcp.json)）的游戏内自动化测试能力，助手可以自行完成设计、实现、编译和测试 —— 你只需将成果提交为 **Pull Request**！  
> **正在寻找可以开发的功能点子？** 欢迎浏览支持 13 种语言的交互式[**功能创意目录**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=zh-CN)（也可离线打开 [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)）。**核心仓库的 PR 优先接纳与场景直接相关的机制**（场景控制、物理/IK、生理特效、服装/道具、家具/载具、音频/表情、镜头/拍照模式以及场景 UI/UX）；更宏观的世界/经济/犯罪系统在核心插件中优先级较低，更适合通过 [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md) 开发为独立的配套模组。

## 主要特性

- **1P、2P 与 3P+ 场景及通用动画包导入器：** 支持基础 OStimNG 场景库，并可通过 GitHub 链接、Nexus Mods 目录或本地 `.zip` / `.7z` 压缩包导入任意 OStim Standalone 动画包 —— 具备场景过渡、多档速度、自动模式、抽出/高潮控制与家具检测。
- **自然接触与全局场景定位（`/`）：** 自动对齐接吻、口交、手部互动（含双手）与插入动作；脚部稳固着地并避免腿部穿模；指尖贴合体表；全局移动与位置编辑器（可整体平移所有角色，也可对单个角色进行 6 自由度微调）；修复发丝渲染秃顶及头发穿地问题。
- **生理特效引擎（`OCum`、`OSweat` / `OBlush`、`OInflation`）与分阶段脱衣（VSU）：** 针对 GTA VI 1.0.2.1 验证的 PTFX 高潮特效与体表循环滴落、汗液/红晕累积、腹部膨胀、遇水清洗，以及识别内衣层的分阶段脱衣与逐层穿衣。
- **PPA（程序化生殖器动画）与 3D 身体物理：** 面向胸部、臀部、腹部、阴囊及 6 段式样条弯曲的实时 3D 弹簧阻尼惯性与相对重力物理 —— 支持随兴奋度变化的勃起、高潮余韵回软、实时抽插冲击传导至伴侣软组织、程序化呼吸与高潮身体震颤。
- **丰富面部表情、高潮重制与自动眼神接触：** 三阶段高潮表情曲线（起势攀升 → 痉挛峰值与可选翻白眼 → 释放与余韵 `Afterglow`）、自然面部不对称、随体力变化的呼吸节奏、自动伴侣眼神追踪、边缘控制（`96%`）、保持动作相位的高潮慢动作以及 3D 空间定向音效。
- **拍照模式（`J`）与影棚灯光（`U` / `Shift+U`）：** 一键定格画面、逐帧步进、荷兰角镜头倾斜、景深（DoF）、实时覆盖面部表情、感知场景的自动补光（AutoLight）以及可自由移动的自定义影棚灯光。
- **外观、37 通道体型调节与 1:1 已保存角色：** 内置脱衣/穿衣功能、36 项原生体型调节 + 骨骼级胸部挺拔调节（`±200%`）、“不沾污垢”自动清洁（**完全独立运行**）、完整兼容 **VicePeds（`F3`）**，并支持 1:1 保存与生成 NPC。
- **电影导演镜头、第一人称 POV 与自由镜头（`C` / `'`）：** 6 种感知场景的运镜方案并支持高潮特写自动切镜、防穿墙回拉、手持镜头微晃、绑定眼部并带水平稳定的第一人称 POV、自由飞行/环绕轨道自由镜头、鼠标滚轮缩放，以及抑制挂机（AFK）空闲镜头。
- **智能场景搜索（`K`）与隐藏 UI 盲操作（`H`）：** 支持乱序多词搜索、阶段/动画包/分类筛选（`R`）、行内展开序列（`X`）、阵容预设、精简界面模式，以及一键隐藏全部 UI（`H`）并支持盲操 `↑/↓` + `Enter` 切换场景。
- **13 国界面语言与游戏内改键：** 支持英语、俄语、土耳其语、法语、德语、意大利语、西班牙语、葡萄牙语、波兰语、韩语、日语、简体中文和繁体中文 —— 自动识别 GTA VI 语言或在游戏内手动切换，设置自动保存至 `OStimGTA.ini`。
- **多加载器与模组兼容：** 兼容 **ViceHook**（`mods\`）、**VISE**（`plugins\`，含 `.vise-hot` 影子副本热重载）与 **Linux PengVIn**（`libostimgta.so`），并与 `Kerosene.asi`、`VISF`、`VicePeds` 和 `BBC Mods` 和谐共存。

---

## 系统要求

- **Grand Theft Auto VI（Xbox Series `1.0.2.1` 版本）**，通过 **VODKA**、**Larp**、**VIctory**、**Darner** 或 **Linux PengVIn** 运行。
- **模组加载器（任选其一）：**
  - **VISE** 或 **ViceHook**（`>= 0.3.2`）—— 二者皆可（VISE 已内置 ViceHook）。
  - **VISE（VI Script Extender）**（[letilav0/VISE](https://github.com/letilav0/VISE/releases)）—— 将 `OStimGTA.asi` 与 `OStimGTA\` 文件夹安装到 VISE 的 `plugins\` 目录，并确保 `vise.ini` 中启用了 `enable_overlay = true`（全新安装 VISE 时默认开启）。
  - **PengVIn（Linux）** —— 通过 `./build_pengvin.sh` 编译 `libostimgta.so`，并将 `dist/pengvin/ostimgta/` 以及你的 `OStimGTA/` 资源文件夹复制到 PengVIn 的 `mods/` 目录。
- **完全独立运行：** 无需安装任何外部身体细节或修改器模组（例如 `Kerosene.asi`）；如已安装 `Kerosene.asi`，亦可 100% 兼容。

---

## Linux / PengVIn 安装指南（Steam Deck 与桌面 Linux）

> [!IMPORTANT]
> **在 Linux / PengVIn 上需要同时具备两部分文件：**
> 1. 来自 `OStimGTA_PengVIn_v*.zip`（或通过 `install_pengvin.sh` 编译）的**原生 Linux 插件**（`mod.toml` + `libostimgta.so`），**以及**
> 2. **`OStimGTA/` 资源文件夹**（包含 `animations/`、`data/`、`icons/`、`sounds/`、`translations/`）。
>
> `OStimGTA_PengVIn_v*.zip` **仅包含原生二进制文件**，**不附带**任何动画或资源。如果只导入 PengVIn 压缩包而未创建或复制 `OStimGTA/` 文件夹，日志中将会报错 `failed to find assets`。

### 方式 A —— 全自动一键安装（推荐）
关闭游戏，克隆本仓库并运行原生安装脚本（需要 `git`、`g++` 11+、`python3` 3.11+、`numpy` 与 `pillow`）：
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- 首次运行时，脚本会自动编译 `libostimgta.so`，下载并转换开源许可的 **OStimNG** 基础包至 `OStimGTA/`，并将所有文件安装到 `config.toml` 中配置的 PengVIn `title.mods` 目录，无需 Windows 安装器或 ViceHook。
- 后续再次运行只会干净地更新 `libostimgta.so`，不会覆盖已安装的动画包或 `OStimGTA.ini`。
- 如需自定义路径，可设置环境变量 `PENGVIN_MODS=/path/to/mods`（以及可选的 `PENGVIN_SDK_INCLUDE=/path/to/include`，目录内须包含 `pengvin_mod.h`；未设置时会自动使用仓库自带的 `pengvin/include/pengvin_mod.h`）。

### 方式 B —— 使用预编译的 `OStimGTA_PengVIn_v*.zip` 手动安装
1. 前往 [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest)（或 [GitGud 镜像站](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）**同时**下载 `OStimGTA_PengVIn_v*.zip` 与主发布包 `OStimGTA_v*.zip`。
2. 将 `OStimGTA_PengVIn_v*.zip` 解压到 PengVIn 的 `mods/` 目录，确保路径下存在 `<pengvin_mods>/ostimgta/mod.toml` 与 `<pengvin_mods>/ostimgta/libostimgta.so`。
3. 通过以下任意一种方式生成 `OStimGTA/` 资源文件夹：
   - **直接在 Linux 中生成：** 解压 `OStimGTA_v*.zip`，运行 `python3 _installer/launcher.py`（若使用 git 仓库则运行 `python3 tools/launcher.py`；需要 `python3-tk`），将目标目录指向 `<pengvin_mods>/ostimgta/`，选择所需动画包并点击 **安装 / 更新**。
   - **通过 Windows / Wine / Steam Deck 桌面模式：** 在 Windows（或 Wine）下运行 `OStimGTA_Installer.exe`，再将生成的 `OStimGTA/` 文件夹复制到 `<pengvin_mods>/ostimgta/OStimGTA/`。
4. 确认最终目录结构**完全**如下所示：

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # 必需：animations/、data/、icons/、sounds/、translations/
```

5. 如果在 PengVIn 中禁用了 **OStimGTA**，请先将其启用，随后启动 GTA VI，轻按 `;`（手柄按 `LB+RB`）即可打开菜单。

## Windows 安装指南

> [!TIP]
> **分步安装与启动视频教程：** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **从 v1.5.x 升级说明：** 旧版安装器已不再受支持 —— 请下载最新版本的发行压缩包并运行新版 `OStimGTA_Installer.exe`（采用纯净原生引导程序 + 官方签名的 PSF Python，未使用 PyInstaller/UPX）。点击 **安装 / 更新** 即可更新 `OStimGTA.asi`，并为已安装的动画包自动生成接触数据，**不会丢失或重新下载已有动画包**。

1. 前往 [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest)（或 [**GitGud 镜像站**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）下载并解压最新发布包。
2. 运行 **`OStimGTA_Installer.exe`**。
3. 确认目标目录 —— 使用 **ViceHook** 时选择 `mods\`（通常为 `%LOCALAPPDATA%\VODKA\mods`），使用 **VISE** 时选择运行器的 `plugins\` 目录 —— 并保持勾选 **“安装 / 更新 OStimGTA.asi”**。
4. 点击 **安装 / 更新** 安装插件与 OStimNG 基础包。如需添加更多动画包，可在窗口顶部的导入器中粘贴任意 GitHub 动画包链接，或选择本地 `.zip` / `.7z` 压缩包。
5. 启动 GTA VI。首次运行会自动生成 `OStimGTA.ini`。

---

## 默认键位（65% 配列键盘 —— 游戏内可完全自定义改键）

### 非场景状态（空闲）
| 按键 | 功能 |
|---|---|
| `;` — **短按** | 打开**开始菜单**（1P/2P/3P+、阵容预设、已保存角色、外观、家具、设置） |
| `;` — **长按 ≥ 1.0 秒** | 立即开启 **1P 单人**场景 |

### 场景进行中
| 按键 | 功能 |
|---|---|
| `;` | 打开 / 关闭**场景菜单** |
| `End` | 立即结束场景 |
| `'` | 开启 / 关闭**自由镜头（FreeCam）**（`Tab` / `O` — 自由飞行 ↔ 环绕轨道；`WASD` / `Space` `E` / `Ctrl` `Q`；`Z`/`X` 或 `[`/`]` — 视野 FOV） |
| `C` | 循环切换**电影导演镜头 → 第一人称 POV（逐个角色）→ 关闭**（`Tab` / `O` — 切换机位 / 切换 POV 角色；`[`/`]` 或滚轮 — 视野 FOV） |
| **鼠标滚轮** | 拉近 / 拉远镜头 |
| `,` / `.` | 降低 / 提高速度 |
| `/` | 打开 / 关闭**移动与位置编辑器**（整体平移所有角色，或单个角色 6 自由度微调） |
| `K` | 打开 / 关闭**场景搜索**（`R` — 阶段筛选，`X` — 展开序列） |
| `L` | 开启 / 关闭**自动模式** |
| `P` | **抽出 / 高潮** |
| `J` | 开启 / 关闭**定格拍照模式** |
| `U` / `Shift+U` | 切换**自动补光（AutoLight）**（`关 / 自动 / 开`）/ 打开**拍照与影棚灯光** |
| `-` | 显示 / 隐藏 HUD |
| `H` | 隐藏 / 显示**全部 OStim UI**（菜单 + HUD + 提示；支持盲操 `↑/↓` + `Enter` 切换场景） |

菜单导航：方向键移动，`Enter` — 确认，`Backspace` / `Esc` — 返回 / 关闭。

---

## 更新日志

> 下方仅列出当前最新次版本（`6.0.x`）的更新内容。完整历史更新日志请前往 [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases)（或 [**GitGud Releases 镜像站**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）查看。

### v6.0.0.1
- **Windows Defender 打包误报修复（`Trojan:Script/Wacatac.B!ml`）：** 调整了 `tools/build_portable_installer.py` 中的发布版 `.zip` 文件打包顺序，将根目录文档与二进制文件（`LICENSE`、`NOTICE.md`、`OStimGTA.asi`、`OStimGTA_Installer.exe`、`README*.md`）置于 `_installer/` 运行时与 `.py` 脚本之前。此前由于 Windows 路径大小写不敏感排序将 `_installer/*.py` 放在了压缩包字节偏移 0 处，导致 Windows Defender 云端查杀对 `OStimGTA_v6.0.0.zip` 触发了脚本压缩包机器学习误报（`Trojan:Script/Wacatac.B!ml`）。已在纯净 Windows 11 Hyper-V 虚拟机中启用实时 MAPS 云查杀，并在 `Default`、`HighPlus` 与 `ZeroTolerance` 三档策略下验证为 0 威胁通过。
- **安装器动画包目录 —— 作者明确许可分组（`NCK30`）：** 在 `OStimGTA_Installer`（完整支持 13 种语言，附带一键复制安装链接按钮）与 `NOTICE.md` 的“开源许可”之后新增了专属的 **“作者明确许可”** 分组，收录了 **NCK30's Animations (Adapted)**（由 `tetherball88` 移植）。
- **说明：** `OStimGTA_Installer.exe` 自 v5.7.0 起保持不变（沿用同一已获 WDSI 白名单认证的原生引导程序，`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`）。

### v6.0.0
- **原生 GTA VI 智能手机应用、联系人、同伴 AI 与即时邀请提示：** 新增游戏内原生 GTA VI 智能手机应用，配备运行时自定义品牌图标（RDS5 hook）、持久化联系人列表（`OStimGTA/contacts.ini`）、情境式召唤/解散同伴操作、可跟随你前往场景地点的同伴 AI，以及位于 RMB/LT 锁定 NPC 菜单中的原生 `HUD::_UI_PROMPT_*` 即时邀请提示（`showInstantInvitePrompt`、`instantInvitePromptAction`）。
- **2D 叠加层 UI/UX 全面重制与全新品牌 Logo：** 将游戏内叠加层重构为多标签页面板（设置、外观、角色、衣橱、液体、位置对齐、序列），采用统一设计规范、三态按键提示（`showKeyHints`：关闭 / 精简 / 完整）、实时活跃液体部位徽标、叠加层关闭时的原生游戏通知回退、覆盖叠加层与安装器的全新 OStimGTA Logo，并修复 `NtUserGetAsyncKeyState`，使菜单长按滚动及修饰键在自由镜头下也能稳定响应。
- **游戏 UI 与安装器完整 13 国语言本地化（新增土耳其语 / `Türkçe`）：** 为游戏内界面（全部 760 条文本）、安装器（`launcher_i18n.py`）、Linux PengVIn（`LANG=tr*`）及 [`README.tr.md`](README.tr.md) 带来完整的**土耳其语（`Türkçe`）**支持（基于社区 `bugycugy` 的 PR #19 移植并扩展），同时在安装器中新增带系统语言自动检测的 13 国语言下拉选择器。
- **新一代接触 IK、双向弹性握持物理与软组织贴合：** 新增感知体型调节的通用身体有向距离场（SDF）、时序稳定的手部接触 IK、双向弹性生殖器握持物理、软组织接触贴合、茎部 IK 与乳沟凹槽求解器、膝部极向量避障、核心间距自动分离，以及针对重定向 Skyrim/OStim 动画的极端轴向颈部扭转修正。
- **生理、液体与卫生系统升级（接触 AO、淋浴/洗手池清洗、高亮射流与 PengVIn 回退）：** 新增 D3D12 接触环境光遮蔽（Contact AO）渲染通道，优化 OCum/OSweat 着色器，修复口交唇部裁切，提升暗光室内弹道体液射流的亮度与洁白度，新增室内淋浴与洗手池（“梳洗清洁”）功能（可清除体液、汗液与红晕），并为 Linux / PengVIn 提供非 D3D12 环境的原生 OCum/OSweat PTFX + `SET_PED_SWEAT` 回退方案（`renderer=d3d12|ptfx-fallback`）。
- **60 FPS 逐帧自动补光（AutoLight）：** AutoLight 现已通过逐帧镜头 hook 结合时序平滑，实现完整 60 FPS 输出。
- **手柄支持全面重制（DualSense/DS4 HID、GameInput 屏蔽、快速对齐与 PengVIn 手柄修复）：** 新增原生 DualSense / DualShock 4 `winmm` HID 支持、可选的菜单内 GameInput 游戏输入屏蔽（`gamepadBlockGameInMenu`）、`gamepadMenuChord=OFF` 选项、优化快速对齐（`Toggle LB+R3` 松开触发不粘连；`Hold LB` = `LB+RB+LT/RT`），并修复 Linux / PengVIn 下的 Xbox 手柄输入锁定问题。
- **持久化体型调节、衣橱 / Modmee 兼容与脱衣/配置修复：** 体型调节覆盖现按 `modelKey` 持久化保存至 `saved_characters.ini`；脱衣/穿衣过程会保留非基础服装的可穿戴状态；修复穿衣后西装外套变透明及男性身体细节无条件移除的问题；为兼容 Modmee 及自定义服装去重了已保存的衣物分类；加固 `OStimGTA.ini` 解析逻辑（支持行内 `;`/`#` 注释、`[Undressing]` 节优先级、`.vise-hot` 路径与启动时 `Config:` 日志输出）。
- **Virt-A-Mate（`.var`）导入器、VISE 自动叠加层与 PengVIn 模组浏览器支持（PR #16）：** 新增 AcidBubbles Timeline `SerializeMode=2` 紧凑十六进制解码、VaM 角色性别自动推断，保留髋部抽动 / 可存储姿态 / 跨原子父级 / 多层 `.vap` 片段；安装到 VISE `plugins/` 时自动在 `vise.ini` 写入 `enable_overlay = true`；支持缓存本地压缩包解压结果，并新增 PengVIn 模组浏览器发行打包支持。
- **说明：** `OStimGTA_Installer.exe` 自 v5.7.0 起保持不变（沿用同一已获 WDSI 白名单认证的原生引导程序，`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`）。

---

## 外部集成 API（模组兼容层）

OStimGTA 提供纯头文件、带版本管理的 **C ABI（`sdk/ostim_external_api.h`）**，旨在作为第三方 GTA VI 模组（**VISF**、**Intimacy**、**Adult Enterprise**、恋爱/犯罪/经济插件以及配套桥接模组）的开放集成标准：

- 零链接期依赖（Windows 下通过 `GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` 获取，Linux PengVIn 下通过 `dlsym` 获取）。
- 支持运行时能力协商（`GetCapabilities()`）、场景目录与实时状态查询、异步事件订阅（`scene.*`、`actor.*`、`environment.*`），以及显式的**家具与定位锚点覆盖**（`OSTIM_CAP_SCENE_ANCHOR` —— 世界坐标、朝向角、表面高度、可选实体句柄，以及在场景过渡中保持生效的自动检测覆盖）。
- 完整规范与 C++ 桥接示例请参阅：[**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md)。

---

## 社区、贡献与支持

- **官方镜像站（源码与发行版）：** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **需要帮助或查找官方模组发布页？** 请查看 [SUPPORT.md](SUPPORT.md)。
- **想贡献代码、修复或翻译？** 请查看 [CONTRIBUTING.md](CONTRIBUTING.md)。
- **报告安全问题？** 请查看 [SECURITY.md](SECURITY.md)。
- **社区行为准则：** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)。

---

## 许可证与致谢

OStimGTA 基于 **GNU General Public License v3.0** 协议发布（[LICENSE](LICENSE)）。  
完整的第三方许可证与致谢列表请参阅 [NOTICE.md](NOTICE.md)：
- **ViceHook**（Ethan Aldrich）、**GTA VI NativeDB**（`modpapi/scripthook-vi`）、**Kerosene**（ACDevkit）
- 开源许可动画包：**OStim Standalone / OStimNG**（VersuchDrei、Sairion350、Qudix、Ace、Moon、Gus Crow、Keed）、**OARE**（`acepleiades`、Frolique）与 **Sole Purpose**（`CallMeMoon`）。
- 作者明确许可（未捆绑，可选本地导入）：**NCK30**（由 `tetherball88` 移植至 OStim Standalone）。
- 预览/展示动画（未捆绑，可选本地导入）：**FlufyFox**、**Mitos** 与 **Mike24**（由 `Foamimi` 移植）。
