<div align="center">

# OStimGTA

**Grand Theft Auto VI (`1.0.2.1`)용 OStim Standalone 애니메이션 및 장면 프레임워크**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · 🇰🇷 **한국어** · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#요구-사항)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA**는 **Grand Theft Auto VI (VODKA / Larp / VIctory / Darner 환경의 Xbox Series `1.0.2.1` 빌드 및 Linux PengVIn)** 전용 네이티브 플러그인으로, **OStim Standalone** 애니메이션 프레임워크를 GTA VI에 그대로 구현합니다. 실시간 캐릭터 애니메이션, 자연스러운 신체 접촉, 연조직 및 절차적 물리 효과, 생리 효과, 포토 모드 및 스튜디오 조명, 풍부한 얼굴 표정, 3D 오디오, 단계별 탈의 및 신체 커스터마이징, 저장된 캐릭터, 시네마틱 디렉터 / 1인칭 POV / FreeCam, 그리고 한국어를 포함한 13개 언어 게임 내 UI를 모두 제공합니다.

> [!IMPORTANT]
> **만 18세 이상 성인 전용 모드입니다.** 미성년자, 동물, 사망한 NPC는 모든 장면에서 자동으로 제외됩니다.  
> **클린 배포:** 배포 아카이브에는 애니메이션 팩이 포함되어 있지 않습니다. 동봉된 `OStimGTA_Installer.exe`가 오픈 라이선스 OStimNG 기본 팩을 자동으로 설치하며, GitHub 링크나 로컬 `.zip` / `.7z` 파일로 원하는 OStim Standalone 애니메이션 팩을 손쉽게 가져올 수 있습니다.

---

> [!TIP]
> **OStimGTA 개발에 참여하고 싶으신가요? 코딩 실력이 없어도 괜찮습니다!**  
> 프로그래밍 경험이 없더라도 AI 코딩 에이전트 구독(**Claude Code**, **Codex**, **Antigravity**, **Cursor** 등)만 있으면 기능 추가와 버그 수정에 기여할 수 있습니다. 에이전트에 이 저장소 링크만 전달하고 추가하고 싶은 기능이나 고치고 싶은 문제를 설명하면, 에이전트가 직접 저장소를 클론해 진행할 수 있습니다. 저장소에는 에이전트 지침서([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), 엔진 내부 가이드([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), 엔드투엔드 워크플로 스킬(`.claude/skills/`), 그리고 `vodka-mcp`([`.mcp.json`](.mcp.json)) 기반 게임 내 자동 테스트 환경이 이미 갖추어져 있어 에이전트가 설계·구현·빌드·테스트를 스스로 수행합니다. 결과물만 **Pull Request**로 제출하시면 됩니다!  
> **구현할 기능 아이디어를 찾고 계신가요?** 13개 언어를 지원하는 대화형 [**기능 아이디어 카탈로그**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=ko)를 둘러보세요(오프라인 버전: [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **코어 PR에서는 장면과 직접 연관된 메커니즘을 우선적으로 검토합니다**(장면 제어, 물리/IK, 생리 효과, 의상/소품, 가구/차량, 오디오/표정, 카메라/포토 모드, 장면 UI/UX). 더 넓은 월드·경제·범죄 시스템은 코어 플러그인에서 우선순위가 낮으며, [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md)를 활용한 별도의 컴패니언 모드로 제작하는 편이 더 적합합니다.

## 주요 기능

- **1인·2인·3인 이상 장면 및 범용 팩 임포터:** OStimNG 기본 장면 라이브러리는 물론 GitHub 링크, Nexus Mods 디렉터리 또는 로컬 `.zip` / `.7z` 아카이브로 추가한 모든 OStim Standalone 애니메이션 팩을 지원하며, 장면 전환, 속도 단계, 자동 모드(Auto-Mode), 풀아웃/절정, 가구 자동 감지를 제공합니다.
- **자연스러운 신체 접촉 및 전체 장면 위치 조정 (`/`):** 키스, 오럴, 핸드잡(양손 포함) 및 삽입 동작을 자동으로 정렬하며, 다리 겹침을 방지하는 발 고정, 손끝 표면 밀착, 전체 장면 이동 및 위치 편집기(모든 캐릭터 동시 이동 또는 개별 캐릭터 6자유도(6-DOF) 미세 조정), 스트랜드 헤어 탈모 현상 및 바닥 충돌 수정이 포함되어 있습니다.
- **생리 엔진 (`OCum`, `OSweat` / `OBlush`, `OInflation`) 및 단계별 탈의 (VSU):** GTA VI 1.0.2.1에서 검증된 PTFX 절정 이펙트 및 피부 위 반복 물방울 연출, 땀·홍조 누적, 복부 팽창, 물로 씻어내기, 속옷을 인식하는 단계별 탈의 및 레이어별 재착용을 지원합니다.
- **PPA (절차적 음경 애니메이션) 및 3D 바디 물리:** 가슴, 엉덩이, 복부, 음낭 및 6분할 스플라인 굴곡에 실시간 3D 스프링-댐퍼 관성과 상대 중력을 적용합니다. 흥분도에 따른 발기, 여운 단계에서의 이완, 피스톤 충격이 파트너 연조직으로 실시간 전달되는 연동 물리, 절차적 호흡 및 절정 시 신체 떨림을 지원합니다.
- **풍부한 얼굴 표정, 절정 연출 개편 및 자동 시선 맞춤:** 3단계 절정 표정 곡선(고조 → 선택적 눈 뒤집힘을 동반한 경련 정점 → 이완 및 `Afterglow`), 자연스러운 안면 비대칭, 스태미나 연동 호흡, 파트너 자동 시선 추적, 에징(`96%`), 위상을 유지하는 절정 슬로모션, 방향성 3D 오디오를 제공합니다.
- **포토 모드 (`J`) 및 스튜디오 조명 (`U` / `Shift+U`):** 즉시 정지 화면(Freeze-Frame), 프레임 단위 이동, 카메라 더치 앵글 롤, 피사계 심도(DoF), 실시간 얼굴 표정 수동 지정, 장면을 인식하는 자동 조명(AutoLight), 자유롭게 이동 가능한 커스텀 스튜디오 조명을 지원합니다.
- **외형, 37채널 바디 모프 및 저장된 캐릭터 (1:1):** 내장 탈의/재착용 기능, 36종 네이티브 바디 모프 + 본(Bone) 단위 직접 제어 가슴 리프트(`±200%`), **완전 독립형** "더러워지지 않기" 자동 세척 기능, **VicePeds (`F3`)** 완벽 호환, 그리고 NPC 1:1 저장 및 스폰을 지원합니다.
- **시네마틱 카메라 디렉터, 1인칭 POV 및 FreeCam (`C` / `'`):** 장면에 맞춘 6가지 촬영 아키타입과 자동 절정 히어로 클로즈업 컷, 벽 충돌 시 자동 당김, 핸드헬드 흔들림, 수평 안정화가 적용된 눈 위치 고정 1인칭 POV, FreeFly/Orbit FreeCam, 마우스 휠 줌, AFK 대기 카메라 억제 기능을 제공합니다.
- **스마트 장면 검색 (`K`) 및 UI 숨김 상태 탐색 (`H`):** 순서에 상관없는 다중 키워드 검색, 단계/팩/카테고리 필터(`R`), 인라인 시퀀스 펼치기(`X`), 캐스트 프리셋, 컴팩트 UI 모드, 그리고 모든 UI를 숨긴(`H`) 상태에서도 `↑/↓` + `Enter`로 장면을 전환하는 블라인드 탐색을 지원합니다.
- **13개 UI 언어 및 게임 내 키 바인딩 재설정:** 영어, 러시아어, 튀르키예어, 프랑스어, 독일어, 이탈리아어, 스페인어, 포르투갈어, 폴란드어, 한국어, 일본어, 중국어 간체 및 번체를 지원하며, GTA VI 설정에서 자동 감지하거나 게임 내에서 직접 선택할 수 있습니다. 모든 설정은 `OStimGTA.ini`에 저장됩니다.
- **멀티 로더 및 모드 호환성:** **ViceHook** (`mods\`), **VISE** (`plugins\`, `.vise-hot` 섀도 카피 핫 리로드 포함) 및 **Linux PengVIn** (`libostimgta.so`)에서 모두 작동하며, `Kerosene.asi`, `VISF`, `VicePeds`, `BBC Mods`와 함께 사용할 수 있습니다.

---

## 요구 사항

- **Grand Theft Auto VI (Xbox Series 빌드 `1.0.2.1`)** — **VODKA**, **Larp**, **VIctory**, **Darner** 또는 **Linux PengVIn** 환경.
- **모드 로더 (아래 중 하나 선택):**
  - **VISE** 또는 **ViceHook** (`>= 0.3.2`) — 둘 중 하나만 있으면 됩니다(VISE에는 ViceHook이 이미 포함되어 있습니다).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — `OStimGTA.asi`와 `OStimGTA\` 폴더를 VISE의 `plugins\` 디렉터리에 설치하고, `vise.ini`에 `enable_overlay = true`가 설정되어 있는지 확인하세요(신규 VISE 설치 시 기본값).
  - **PengVIn (Linux)** — `./build_pengvin.sh`로 `libostimgta.so`를 빌드한 뒤 `dist/pengvin/ostimgta/`와 `OStimGTA/` 에셋 폴더를 PengVIn의 `mods/` 디렉터리에 복사하세요.
- **독립 실행 (Standalone):** 별도의 외부 신체 모델이나 트레이너 모드(예: `Kerosene.asi`)가 필요하지 않습니다(`Kerosene.asi`가 설치되어 있어도 100% 호환됩니다).

---

## Linux / PengVIn 설치 (Steam Deck 및 데스크톱 Linux)

> [!IMPORTANT]
> **Linux/PengVIn 환경에서는 두 가지 구성 요소가 모두 필요합니다:**
> 1. `OStimGTA_PengVIn_v*.zip`에 포함된(또는 `install_pengvin.sh`로 빌드한) **네이티브 Linux 플러그인** (`mod.toml` + `libostimgta.so`), **그리고**
> 2. **`OStimGTA/` 에셋 폴더** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip`에는 **네이티브 바이너리만** 들어 있으며 애니메이션이나 에셋은 포함되어 있지 않습니다. `OStimGTA/` 폴더를 생성하거나 복사하지 않고 PengVIn용 zip만 가져오면 로그에 `failed to find assets` 오류가 표시됩니다.

### 방법 A — 자동 올인원 설치 (권장)
게임을 종료하고 이 저장소를 클론한 뒤 네이티브 설치 스크립트를 실행하세요(`git`, `g++` 11+, `python3` 3.11+, `numpy`, `pillow` 필요):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- 처음 실행하면 `libostimgta.so`를 컴파일하고 오픈 라이선스 **OStimNG** 기본 팩을 다운로드 및 변환하여 `OStimGTA/`에 구성한 뒤, `config.toml`에 지정된 PengVIn의 `title.mods` 디렉터리에 모든 파일을 설치합니다. Windows 설치 관리자나 ViceHook은 필요하지 않습니다.
- 이후 다시 실행하면 설치된 팩이나 `OStimGTA.ini`를 덮어쓰지 않고 `libostimgta.so`만 깔끔하게 업데이트합니다.
- 비표준 경로를 사용하는 경우 `PENGVIN_MODS=/path/to/mods`를 설정하세요(선택적으로 `pengvin_mod.h`가 있는 `PENGVIN_SDK_INCLUDE=/path/to/include`도 지정할 수 있으며, 미지정 시 저장소에 포함된 `pengvin/include/pengvin_mod.h`가 자동 사용됩니다).

### 방법 B — 사전 빌드된 `OStimGTA_PengVIn_v*.zip` 수동 설치
1. [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest)(또는 [GitGud 미러](https://gitgud.io/charleskleinman/OStimGTA/-/releases))에서 `OStimGTA_PengVIn_v*.zip`과 메인 `OStimGTA_v*.zip`을 **모두** 다운로드하세요.
2. `OStimGTA_PengVIn_v*.zip`의 압축을 PengVIn의 `mods/` 디렉터리에 풀어 `<pengvin_mods>/ostimgta/mod.toml`과 `<pengvin_mods>/ostimgta/libostimgta.so`가 배치되도록 하세요.
3. 다음 두 가지 방법 중 하나로 `OStimGTA/` 에셋 폴더를 생성하세요:
   - **Linux에서 직접 생성:** `OStimGTA_v*.zip`의 압축을 풀고 `python3 _installer/launcher.py`(git 저장소에서는 `python3 tools/launcher.py`, `python3-tk` 필요)를 실행한 뒤 대상 폴더를 `<pengvin_mods>/ostimgta/`로 지정하고 원하는 팩을 선택해 **설치 / 업데이트**를 클릭하세요.
   - **Windows / Wine / Steam Deck 데스크톱 모드 이용:** Windows(또는 Wine)에서 `OStimGTA_Installer.exe`를 실행한 뒤, 생성된 `OStimGTA/` 폴더를 `<pengvin_mods>/ostimgta/OStimGTA/`로 복사하세요.
4. 최종 디렉터리 구조가 아래 예시와 **정확히** 일치하는지 확인하세요:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # 필수: animations/, data/, icons/, sounds/, translations/
```

5. PengVIn에서 **OStimGTA**가 비활성화되어 있다면 활성화한 뒤 GTA VI를 실행하고 `;` 키(컨트롤러는 `LB+RB`)를 눌러 메뉴를 여세요.

## Windows 설치

> [!TIP]
> **단계별 설치 및 실행 영상 가이드:** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **v1.5.x에서 업그레이드하는 경우:** 구버전 설치 관리자는 더 이상 지원되지 않습니다. 최신 릴리스 아카이브를 다운로드해 새 `OStimGTA_Installer.exe`(PyInstaller/UPX 없이 클린 네이티브 스텁 + 서명된 PSF Python으로 빌드)를 실행하세요. **설치 / 업데이트**를 클릭하면 이미 설치된 팩을 **잃거나 다시 다운로드하지 않고도** `OStimGTA.asi`를 업데이트하고 기존 팩의 접촉 데이터를 자동으로 생성합니다.

1. [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest)(또는 [**GitGud 미러**](https://gitgud.io/charleskleinman/OStimGTA/-/releases))에서 최신 릴리스 아카이브를 다운로드하고 압축을 해제하세요.
2. **`OStimGTA_Installer.exe`** 파일을 실행하세요.
3. 대상 폴더를 확인하고(**ViceHook**은 `mods\`(보통 `%LOCALAPPDATA%\VODKA\mods`), **VISE**는 런처의 `plugins\` 폴더 선택), **"OStimGTA.asi 설치 / 업데이트"** 체크박스를 유지하세요.
4. **설치 / 업데이트**를 클릭해 플러그인과 OStimNG 기본 팩을 설치하세요. 애니메이션 팩을 더 추가하려면 창 상단의 임포터에 GitHub 팩 링크를 붙여넣거나 로컬 `.zip` / `.7z` 아카이브를 선택하세요.
5. GTA VI를 실행하세요. 첫 실행 시 `OStimGTA.ini`가 자동으로 생성됩니다.

---

## 기본 조작법 (65% 키보드 기준 — 게임 내에서 자유롭게 재설정 가능)

### 대기 상태 (장면 외)
| 키 | 동작 |
|---|---|
| `;` — **짧게 누르기** | **시작 메뉴** 열기 (1P/2P/3P+, 캐스트 프리셋, 저장된 캐릭터, 외형, 가구, 설정) |
| `;` — **1.0초 이상 길게 누르기** | 즉시 **1P 솔로** 장면 시작 |

### 장면 진행 중
| 키 | 동작 |
|---|---|
| `;` | **장면 메뉴** 열기 / 닫기 |
| `End` | 장면 즉시 종료 |
| `'` | **FreeCam** 켜기 / 끄기 (`Tab` / `O` — FreeFly ↔ Orbit 전환; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` 또는 `[`/`]` — FOV) |
| `C` | **시네마틱 디렉터 → 1인칭 POV (캐릭터별) → 끄기** 순환 (`Tab` / `O` — 다음 컷 / POV 전환; `[`/`]` 또는 휠 — FOV) |
| **마우스 휠** | 카메라 확대 / 축소 |
| `,` / `.` | 속도 감소 / 증가 |
| `/` | **이동 및 위치 편집기** 열기 / 닫기 (전체 캐릭터 동시 이동 또는 개별 캐릭터 6-DOF 미세 조정) |
| `K` | **장면 검색** 열기 / 닫기 (`R` — 단계 필터, `X` — 시퀀스 펼치기) |
| `L` | **자동 모드** 켜기 / 끄기 |
| `P` | **풀아웃 / 절정** |
| `J` | **포토 모드 (정지 화면)** 켜기 / 끄기 |
| `U` / `Shift+U` | **자동 조명(AutoLight)** 순환 (`끄기 / 자동 / 켜기`) / **포토 및 조명 스튜디오** 열기 |
| `-` | HUD 표시 / 숨기기 |
| `H` | **모든 OStim UI** 숨기기 / 표시 (메뉴 + HUD + 조작 힌트; 숨긴 상태에서 `↑/↓` + `Enter` 블라인드 탐색 지원) |

메뉴 탐색: 방향키 이동, `Enter` — 확인, `Backspace` / `Esc` — 뒤로 / 닫기.

---

## 변경 로그

> 아래에는 최신 마이너 버전(`6.0.x`)의 변경 사항만 기재되어 있습니다. 모든 버전의 전체 변경 로그는 [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases)(또는 [**GitGud Releases 미러**](https://gitgud.io/charleskleinman/OStimGTA/-/releases))를 참고하세요.

### v6.0.0.1
- **Windows Defender 패키징 수정 (`Trojan:Script/Wacatac.B!ml` 오탐 해결):** `tools/build_portable_installer.py`의 릴리스 `.zip` 엔트리 정렬 순서를 수정하여 루트 문서 및 바이너리(`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`)가 `_installer/` 런타임 및 `.py` 스크립트보다 먼저 패키징되도록 개선했습니다. 기존에는 대소문자를 구분하지 않는 Windows 경로 정렬로 `_installer/*.py`가 아카이브의 바이트 오프셋 0에 배치되어 `OStimGTA_v6.0.0.zip`에서 Windows Defender Cloud의 스크립트 아카이브 ML 오탐(`Trojan:Script/Wacatac.B!ml`)을 유발했습니다. 실시간 MAPS 클라우드가 활성화된 순정 Windows 11 Hyper-V VM에서 `Default`, `HighPlus`, `ZeroTolerance` 세 단계 모두 위협 0건으로 검증을 완료했습니다.
- **설치 관리자 팩 디렉터리 — 제작자가 명시적으로 허용함 (`NCK30`):** `OStimGTA_Installer`(13개 언어 전체 번역 및 직접 설치 링크 복사 버튼 포함)와 `NOTICE.md`의 오픈 라이선스 바로 아래에 **"제작자가 명시적으로 허용함"** 섹션을 신설하고 **NCK30's Animations (Adapted)** (`tetherball88` 포팅)를 추가했습니다.
- **참고:** `OStimGTA_Installer.exe`는 v5.7.0과 동일합니다(동일한 WDSI 화이트리스트 등재 네이티브 스텁, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **GTA VI 네이티브 스마트폰 앱, 연락처, 동료 AI 및 즉시 초대 프롬프트:** 커스텀 런타임 브랜드 아이콘(RDS5 훅)을 갖춘 GTA VI 네이티브 게임 내 스마트폰 앱, 영구 연락처(`OStimGTA/contacts.ini`), 상황에 맞는 동료 부르기/돌려보내기 액션, 장면 위치까지 플레이어를 따라오는 동료 AI, 그리고 RMB/LT NPC 포커스 메뉴에 표시되는 네이티브 `HUD::_UI_PROMPT_*` 즉시 초대 프롬프트(`showInstantInvitePrompt`, `instantInvitePromptAction`)를 추가했습니다.
- **2D 오버레이 UI/UX 전면 개편 및 브랜드 로고:** 게임 내 오버레이를 통일된 디자인 규격의 탭 패널(설정, 외형, 장면 캐릭터, 의상실, 체액, 위치 정렬, 시퀀스)로 재구성하고, 3단계 키 힌트(`showKeyHints`: 끄기 / 컴팩트 / 전체), 실시간 활성 체액 부위 배지, 오버레이가 닫혀 있을 때의 네이티브 알림 폴백, 오버레이와 설치 관리자 전반에 적용된 신규 OStimGTA 로고를 추가했습니다. 또한 FreeCam에서도 메뉴 길게 눌러 스크롤과 조합 키가 안정적으로 작동하도록 `NtUserGetAsyncKeyState` 문제를 수정했습니다.
- **게임 UI 및 설치 관리자 13개 언어 완전 현지화 (튀르키예어 / `Türkçe` 포함):** 게임 내 UI(전체 760개 문자열), 설치 관리자(`launcher_i18n.py`), Linux PengVIn(`LANG=tr*`), 그리고 [`README.tr.md`](README.tr.md)에 완전한 **튀르키예어 (`Türkçe`)** 지원을 추가했으며(커뮤니티 `bugycugy`의 PR #19 포팅 및 확장), OS 언어 자동 감지 기능이 포함된 설치 관리자 13개 언어 드롭다운 선택기를 추가했습니다.
- **차세대 접촉 IK, 양방향 탄성 그립 및 연조직 순응 물리:** 모프 인식 범용 바디 SDF, 시간축 안정화 손 접촉 IK, 양방향 탄성 음경 그립 물리, 연조직 접촉 순응 변형, 축 IK 및 가슴골(클리비지) 솔버, 무릎 폴 여유 간격, 코어 간격 자동 분리, 그리고 리타기팅된 Skyrim/OStim 클립의 극단적인 목 축 비틀림 보정 기능을 추가했습니다.
- **생리·체액·위생 기능 업그레이드 (Contact AO, 샤워/세면대 세척, 더 선명한 분사 및 PengVIn 폴백):** D3D12 접촉 앰비언트 오클루전(Contact AO) 패스, 개선된 OCum/OSweat 셰이더, 오럴 입술 컷아웃 수정, 어두운 실내에서도 더 밝고 선명하게 보이는 탄도형 체액 분사, 실내 샤워기 및 세면대("씻어내기") 세척 기능(체액·땀·홍조 제거), 그리고 네이티브 Linux/PengVIn 비-D3D12 환경용 OCum/OSweat PTFX + `SET_PED_SWEAT` 폴백(`renderer=d3d12|ptfx-fallback`)을 추가했습니다.
- **60 FPS 프레임별 AutoLight:** 이제 AutoLight가 프레임별 카메라 훅과 시간축 스무딩을 통해 완전한 60 FPS로 작동합니다.
- **게임패드 전면 개편 (DualSense/DS4 HID, GameInput 억제, 빠른 정렬 및 PengVIn 패드 수정):** 네이티브 DualSense / DualShock 4 `winmm` HID 지원, 선택적 메뉴 내 GameInput 억제(`gamepadBlockGameInMenu`), `gamepadMenuChord=OFF`, 개선된 빠른 정렬(걸림 없이 키를 뗄 때 작동하는 `Toggle LB+R3` 및 `Hold LB` = `LB+RB+LT/RT`), 그리고 Linux/PengVIn 환경의 Xbox 컨트롤러 입력 잠금 오류 수정을 적용했습니다.
- **영구 모프, 의상실 / Modmee 호환성 및 탈의/설정 수정:** 바디 모프 재정의가 이제 `saved_characters.ini`에 `modelKey`별로 영구 저장되며, 탈의/재착용 시 기본 의상이 아닌 착용 아이템 상태가 유지됩니다. 재착용 시 정장 재킷이 비쳐 보이는 문제와 남성 신체가 무조건 해제되던 버그를 수정했고, Modmee/커스텀 의상 호환성을 위해 저장된 의상 카테고리의 중복을 제거했으며, `OStimGTA.ini` 파싱을 강화했습니다(인라인 `;`/`#` 주석, `[Undressing]` 우선순위, `.vise-hot` 경로, 시작 시 `Config:` 로그 출력).
- **Virt-A-Mate (`.var`) 임포터, VISE 자동 오버레이 및 PengVIn 모드 브라우저 (PR #16):** AcidBubbles Timeline `SerializeMode=2` 컴팩트 16진수 디코딩, VaM 액터 성별 자동 추론, 힙 스러스트·저장 포즈·교차 아톰 부모·멀티 레이어 `.vap` 클립 보존, VISE `plugins/` 설치 시 `vise.ini`에 `enable_overlay = true` 자동 설정, 로컬 팩 압축 해제 캐싱, 그리고 PengVIn 모드 브라우저용 릴리스 패키징을 추가했습니다.
- **참고:** `OStimGTA_Installer.exe`는 v5.7.0과 동일합니다(동일한 WDSI 화이트리스트 등재 네이티브 스텁, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## 외부 연동 API (모드 호환성 계층)

OStimGTA는 서드파티 GTA VI 모드(**VISF**, **Intimacy**, **Adult Enterprise**, 로맨스/범죄/경제 플러그인 및 컴패니언 브리지)를 위한 개방형 연동 표준으로 설계된 헤더 전용 버전 관리 **C ABI (`sdk/ostim_external_api.h`)**를 제공합니다.

- 링크 타임 의존성 제로 (Windows에서는 `GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")`, Linux PengVIn에서는 `dlsym` 사용).
- 런타임 기능 협상(`GetCapabilities()`), 장면 카탈로그 및 실시간 상태 조회, 비동기 이벤트 구독(`scene.*`, `actor.*`, `environment.*`), 그리고 명시적 **가구 및 배치 앵커 재정의**(`OSTIM_CAP_SCENE_ANCHOR` — 월드 좌표, 방향, 표면 높이, 선택적 엔티티 핸들, 장면 전환 시에도 유지되는 자동 감지 재정의)를 지원합니다.
- 전체 명세 및 C++ 브리지 예제: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## 커뮤니티, 기여 및 지원

- **공식 미러 (소스 코드 및 릴리스):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **도움이 필요하거나 공식 모드 페이지를 찾고 계신가요?** [SUPPORT.md](SUPPORT.md)를 확인하세요.
- **코드, 버그 수정 또는 번역에 기여하고 싶으신가요?** [CONTRIBUTING.md](CONTRIBUTING.md)를 참고하세요.
- **보안 취약점을 제보하시겠습니까?** [SECURITY.md](SECURITY.md)를 확인하세요.
- **커뮤니티 행동 강령:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## 라이선스 및 크레딧

OStimGTA는 **GNU General Public License v3.0** ([LICENSE](LICENSE))에 따라 배포됩니다.  
서드파티 라이선스 및 크레딧 전문은 [NOTICE.md](NOTICE.md)에서 확인할 수 있습니다.
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- 오픈 라이선스 애니메이션 팩: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique), **Sole Purpose** (`CallMeMoon`).
- 제작자가 명시적으로 허용함 (미포함, 선택적 로컬 가져오기): **NCK30** (`tetherball88`의 OStim Standalone 포팅).
- 미리보기/쇼케이스 애니메이션 (미포함, 선택적 로컬 가져오기): **FlufyFox**, **Mitos**, **Mike24** (`Foamimi` 포팅).
