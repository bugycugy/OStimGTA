<div align="center">

# OStimGTA

**Grand Theft Auto VI (`1.0.2.1`) 向け OStim Standalone アニメーション＆シーンフレームワーク**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · 🇯🇵 **日本語** · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#動作要件)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** は、**Grand Theft Auto VI（VODKA / Larp / VIctory / Darner 上の Xbox Series ビルド `1.0.2.1` および Linux PengVIn）** 向けのネイティブプラグインです。**OStim Standalone** アニメーションフレームワークを GTA VI へ統合し、リアルタイムキャラクターアニメーション、自然な身体接触、軟組織＆プロシージャル物理、生理エフェクト、フォトモード＆スタジオライティング、豊かな表情表現、3D オーディオ、段階的脱衣＆解剖学的カスタマイズ、保存済みアクター、シネマティックディレクター / 一人称 POV / FreeCam、そして日本語を含む全 13 言語対応のゲーム内 UI を備えています。

> [!IMPORTANT]
> **18歳以上対象の成人向け Mod です。** 未成年・動物・死亡済み NPC はすべてのシーンから自動的に除外されます。  
> **クリーン配布：** 配布アーカイブにアニメーションパックは同梱されていません。付属の `OStimGTA_Installer.exe` がオープンライセンスの OStimNG ベースパックを自動導入し、GitHub リンクやローカルの `.zip` / `.7z` アーカイブから任意の OStim Standalone アニメーションパックをインポートできます。

---

> [!TIP]
> **OStimGTA の開発に協力してみませんか？プログラミング経験は不要です！**  
> コーディングの知識がなくても、AI コーディングエージェント（**Claude Code**、**Codex**、**Antigravity**、**Cursor** など）のサブスクリプションさえあれば、新機能の追加や不具合修正に貢献できます。エージェントにこのリポジトリのリンクを渡して、追加・修正したい内容を伝えるだけで、エージェントが自分でリポジトリをクローンして進められます。リポジトリにはエージェント向けガイド（[`CLAUDE.md`](CLAUDE.md)、[`AGENTS.md`](AGENTS.md)）、エンジン内部仕様（[`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)）、エンドツーエンドの開発ワークフロースキル（`.claude/skills/`）、および `vodka-mcp`（[`.mcp.json`](.mcp.json)）による自動ゲーム内テスト環境が最初から揃っているため、設計・実装・ビルド・テストまでエージェントが自律的に完結できます。あとは結果を **Pull Request** として送るだけです！  
> **実装する機能のアイデアをお探しですか？** 全 13 言語対応のインタラクティブな [**機能アイデアカタログ**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=ja)（オフライン版：[`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)）をご覧ください。**本体 PR ではシーンに直接関わるメカニクスを優先します**（シーン制御、物理/IK、生理表現、衣装/小道具、家具/車両、音声/表情、カメラ/フォトモード、シーン UI/UX など）。ワールド全体や経済・犯罪などの広範なシステムは本体プラグインでは優先度が低く、[`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md) を利用した独立コンパニオン Mod としての開発に適しています。

## 主な機能

- **1P・2P・3P+ シーン＆汎用パックインポーター：** OStimNG ベースシーンライブラリに加え、GitHub リンク、Nexus Mods ディレクトリ、ローカルの `.zip` / `.7z` アーカイブから追加した任意の OStim Standalone アニメーションパックに対応。シーン遷移、速度段階、オートモード、プルアウト／絶頂、家具の自動検出をサポートします。
- **自然な身体接触＆シーン全体の位置調整（`/`）：** キス、オーラル、ハンドジョブ（両手を含む）、挿入の自動位置合わせ、脚のめり込みを防ぐ足元接地、指先の表面フィット、シーン全体をまとめて移動したり個別アクターを 6 自由度（6-DOF）で微調整できる移動＆位置エディタ、さらにストランドヘアの地肌透け・床貫通修正を搭載しています。
- **生理エンジン（`OCum`、`OSweat` / `OBlush`、`OInflation`）＆段階的脱衣（VSU）：** GTA VI 1.0.2.1 で検証済みの PTFX 絶頂エフェクト＆肌上のループ滴り、汗・紅潮の蓄積、腹部膨張、水による洗い流し、下着を考慮した段階的脱衣とレイヤー別の再着用に対応します。
- **PPA（プロシージャルペニスアニメーション）＆ 3D ボディ物理：** 胸・尻・腹部・陰嚢および 6 セグメントのスプライン構造によるシャフトのしなりに対するリアルタイム 3D バネ・ダンパー慣性と相対重力。興奮度に応じた勃起、アフターグロー時の軟化、ピストン衝撃のパートナー軟組織へのリアルタイム連動、プロシージャル呼吸、絶頂時の身体の震えを再現します。
- **豊かな表情、オーガズム刷新＆自動アイコンタクト：** 3 段階の絶頂表情アーク（高揚の立ち上がり → オプションの白目ロールを伴う痙攣ピーク → 解放＆ `Afterglow`）、自然な顔の非対称性、スタミナ連動の呼吸、パートナーへの自動アイコンタクト追従、寸止め（`96%`）、位相を保つ絶頂スローモーション、指向性 3D オーディオを備えています。
- **フォトモード（`J`）＆スタジオライティング（`U` / `Shift+U`）：** 即時フリーズフレーム、コマ送り、カメラのダッチアングル傾き（ロール）、被写界深度（DoF）、リアルタイム表情オーバーライド、シーンに応じた自動オートライト、自由に配置できるカスタムスタジオライトを搭載。
- **外見カスタマイズ、37 チャンネル体型モーフ＆キャラクター保存（1:1）：** 内蔵の脱衣／着用機能、36 種類のネイティブ体型モーフ＋ボーン直接制御のバストリフト（`±200%`）、「汚れ防止」自動クリーンアップ（**完全スタンドアロン**）、**VicePeds（`F3`）** 完全互換、NPC の 1:1 保存／スポーンに対応します。
- **シネマティックカメラディレクター、一人称 POV＆FreeCam（`C` / `'`）：** シーンに応じた 6 種のショットタイプ、オーガズム時の自動ヒーロー・クローズアップカット、壁衝突回避の引き戻し、手持ちカメラ揺れ、水平安定化付きの目線アタッチ一人称 POV、フリーフライ／オービット切替可能な FreeCam、マウスホイールズーム、放置時（AFK）アイドルカメラの抑制に対応。
- **スマートシーン検索（`K`）＆ブラインド UI 非表示ナビゲーション（`H`）：** 語順不問の複数キーワード検索、ステージ／パック／カテゴリフィルタ（`R`）、シーケンスのインライン展開（`X`）、キャストプリセット、コンパクト UI モード、さらに全 UI 非表示（`H`）のまま `↑/↓` ＋ `Enter` でブラインド遷移できる操作に対応します。
- **13 言語 UI＆ゲーム内キーバインド変更：** 英語、ロシア語、トルコ語、フランス語、ドイツ語、イタリア語、スペイン語、ポルトガル語、ポーランド語、韓国語、日本語、簡体字中国語、繁体字中国語に対応。GTA VI の言語設定から自動判別されるほか、ゲーム内で任意に切り替えでき、設定は `OStimGTA.ini` に保存されます。
- **マルチローダー＆他 Mod 互換性：** **ViceHook**（`mods\`）、**VISE**（`plugins\`、`.vise-hot` シャドウコピーによるホットリロード対応）、**Linux PengVIn**（`libostimgta.so`）上で動作し、`Kerosene.asi`、`VISF`、`VicePeds`、`BBC Mods` と共存できます。

---

## 動作要件

- **Grand Theft Auto VI（Xbox Series ビルド `1.0.2.1`）**（**VODKA**、**Larp**、**VIctory**、**Darner**、または **Linux PengVIn** 経由）。
- **Mod ローダー（以下のいずれか）：**
  - **VISE** または **ViceHook**（`>= 0.3.2`）— どちらか一方で動作します（VISE には ViceHook が含まれています）。
  - **VISE（VI Script Extender）**（[letilav0/VISE](https://github.com/letilav0/VISE/releases)）— `OStimGTA.asi` と `OStimGTA\` フォルダを VISE の `plugins\` ディレクトリに配置し、`vise.ini` で `enable_overlay = true` が設定されていることを確認してください（新規 VISE 導入時はデフォルトで有効です）。
  - **PengVIn（Linux）** — `./build_pengvin.sh` で `libostimgta.so` をビルドし、`dist/pengvin/ostimgta/` と `OStimGTA/` アセットフォルダを PengVIn の `mods/` ディレクトリへコピーしてください。
- **スタンドアロン動作：** 外部の解剖系 Mod やトレーナー Mod（`Kerosene.asi` など）は不要です（`Kerosene.asi` が導入されている場合も 100% 互換性があります）。

---

## Linux / PengVIn へのインストール（Steam Deck およびデスクトップ Linux）

> [!IMPORTANT]
> **Linux / PengVIn では 2 つの要素が必要です：**
> 1. `OStimGTA_PengVIn_v*.zip` に含まれる（または `install_pengvin.sh` でビルドされる）**ネイティブ Linux プラグイン**（`mod.toml` + `libostimgta.so`）、**および**
> 2. **`OStimGTA/` アセットフォルダ**（`animations/`、`data/`、`icons/`、`sounds/`、`translations/`）。
>
> `OStimGTA_PengVIn_v*.zip` には **ネイティブバイナリのみ** が含まれており、アニメーションやアセットは同梱されて**いません**。`OStimGTA/` フォルダを作成・コピーせずに PengVIn 用 zip だけを導入すると、ログに `failed to find assets` と表示されます。

### 方法 A — オールインワン自動インストール（推奨）
ゲームを終了し、このリポジトリをクローンしてネイティブインストーラースクリプトを実行します（`git`、`g++` 11+、`python3` 3.11+、`numpy`、`pillow` が必要です）：
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- 初回実行時に `libostimgta.so` をコンパイルし、オープンライセンスの **OStimNG** ベースパックをダウンロード＆変換して `OStimGTA/` を生成したうえ、`config.toml` に設定された PengVIn の `title.mods` ディレクトリへ一括インストールします。Windows 版インストーラーや ViceHook は不要です。
- 2 回目以降の実行では、導入済みのパックや `OStimGTA.ini` を上書きせず、`libostimgta.so` のみをクリーンに更新します。
- 標準以外のパスを使う場合は、`PENGVIN_MODS=/path/to/mods`（必要に応じて `pengvin_mod.h` を含む `PENGVIN_SDK_INCLUDE=/path/to/include`）を設定してください。未設定の場合は同梱の `pengvin/include/pengvin_mod.h` が自動で使用されます。

### 方法 B — ビルド済み `OStimGTA_PengVIn_v*.zip` を使った手動インストール
1. [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest)（または [GitGud ミラー](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）から、`OStimGTA_PengVIn_v*.zip` **と** 本体の `OStimGTA_v*.zip` の**両方**をダウンロードします。
2. `OStimGTA_PengVIn_v*.zip` を PengVIn の `mods/` ディレクトリへ展開し、`<pengvin_mods>/ostimgta/mod.toml` と `<pengvin_mods>/ostimgta/libostimgta.so` が配置されるようにします。
3. 以下のいずれかの方法で `OStimGTA/` アセットフォルダを生成します：
   - **Linux 上で直接生成：** `OStimGTA_v*.zip` を展開して `python3 _installer/launcher.py`（git クローンからは `python3 tools/launcher.py`、`python3-tk` が必要）を実行し、対象フォルダに `<pengvin_mods>/ostimgta/` を指定してパックを選択し、**「インストール / 更新」** をクリックします。
   - **Windows / Wine / Steam Deck デスクトップ経由：** Windows（または Wine）上で `OStimGTA_Installer.exe` を実行し、生成された `OStimGTA/` フォルダを `<pengvin_mods>/ostimgta/OStimGTA/` へコピーします。
4. 最終的なディレクトリ構成が**正確に**以下の通りになっていることを確認してください：

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # 必須: animations/, data/, icons/, sounds/, translations/
```

5. PengVIn で **OStimGTA** が無効になっている場合は有効化し、GTA VI を起動して `;`（コントローラーでは `LB+RB`）を押すとメニューが開きます。

## Windows へのインストール

> [!TIP]
> **手順ごとのインストール＆起動動画ガイド：** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **v1.5.x からのアップグレードについて：** 旧バージョンのインストーラーはサポート終了となりました。最新のリリースアーカイブをダウンロードし、新しい `OStimGTA_Installer.exe`（PyInstaller/UPX 不使用のクリーンなネイティブスタブ＋署名済み PSF Python で構成）を実行してください。**「インストール / 更新」** をクリックすると、`OStimGTA.asi` が更新され、導入済みパックの接触データも**既存パックを失ったり再ダウンロードしたりすることなく**自動生成されます。

1. [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest)（または [**GitGud ミラー**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）から最新のリリースアーカイブをダウンロードして展開します。
2. **`OStimGTA_Installer.exe`** を実行します。
3. 対象フォルダを確認し（**ViceHook** の場合は `mods\`（通常 `%LOCALAPPDATA%\VODKA\mods`）、**VISE** の場合はランナーの `plugins\` フォルダを選択）、**「OStimGTA.asi をインストール / 更新」** にチェックが入った状態のままにします。
4. **「インストール / 更新」** をクリックしてプラグインと OStimNG ベースパックを導入します。さらにアニメーションパックを追加したい場合は、ウィンドウ上部のインポーターに GitHub パックのリンクを貼り付けるか、ローカルの `.zip` / `.7z` アーカイブを選択してください。
5. GTA VI を起動します。初回起動時に `OStimGTA.ini` が自動生成されます。

---

## デフォルト操作（65% キーボード対応 — ゲーム内で自由にキー変更可能）

### 通常時（シーン外）
| キー | 操作 |
|---|---|
| `;` — **短押し** | **スタートメニュー**を開く（1P/2P/3P+、キャストプリセット、保存済みキャラクター、外見、家具、設定） |
| `;` — **長押し（1.0 秒以上）** | **1P ソロ**シーンを即座に開始 |

### シーン再生中
| キー | 操作 |
|---|---|
| `;` | **シーンメニュー**の表示切替 |
| `End` | シーンを即座に終了 |
| `'` | **FreeCam** のオン／オフ（`Tab` / `O` — フリーフライ ↔ オービット、`WASD` / `Space` `E` / `Ctrl` `Q`、`Z`/`X` または `[`/`]` — FOV） |
| `C` | **シネマティックディレクター → 一人称 POV（アクター別）→ オフ**を切替（`Tab` / `O` — 次のカット / POV 切替、`[`/`]` またはホイール — FOV） |
| **マウスホイール** | カメラのズームイン／ズームアウト |
| `,` / `.` | 再生速度を下げる／上げる |
| `/` | **移動＆位置エディタ**を開く／閉じる（全アクターの一括シーン移動、または単体アクターの 6-DOF 微調整） |
| `K` | **シーン検索**を開く／閉じる（`R` — ステージフィルタ、`X` — シーケンス展開） |
| `L` | **オートモード**のオン／オフ |
| `P` | **プルアウト／絶頂** |
| `J` | **フリーズフレーム フォトモード**のオン／オフ |
| `U` / `Shift+U` | **オートライト**切替（`Off / Auto / On`）／**フォト＆ライティングスタジオ**を開く |
| `-` | HUD の表示／非表示 |
| `H` | **すべての OStim UI** を非表示／表示（メニュー＋HUD＋ヒント。非表示のまま `↑/↓` ＋ `Enter` でブラインド操作可能） |

メニュー操作：矢印キーで移動、`Enter` で決定、`Backspace` / `Esc` で戻る／閉じる。

---

## 更新履歴

> 以下には最新マイナーバージョン（`6.0.x`）の変更点のみ記載しています。全バージョンの詳細な変更履歴は [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases)（または [**GitGud Releases ミラー**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)）をご覧ください。

### v6.0.0.1
- **Windows Defender パッケージング誤検知対策（`Trojan:Script/Wacatac.B!ml` 誤検出）：** `tools/build_portable_installer.py` におけるリリース `.zip` のエントリ格納順を修正し、ルート直下のドキュメント＆バイナリ（`LICENSE`、`NOTICE.md`、`OStimGTA.asi`、`OStimGTA_Installer.exe`、`README*.md`）を `_installer/` ランタイムおよび `.py` スクリプトより先に配置するようにしました。以前は Windows の大文字・小文字を区別しないパスソートにより `_installer/*.py` がアーカイブのバイトオフセット 0 に配置され、`OStimGTA_v6.0.0.zip` で Windows Defender Cloud のスクリプトアーカイブ ML 誤検出（`Trojan:Script/Wacatac.B!ml`）が誘発されていました。標準 Windows 11 Hyper-V VM 上でライブ MAPS クラウドを有効にし、`Default`・`HighPlus`・`ZeroTolerance` の全レベルで脅威ゼロ（クリーン）であることを確認済みです。
- **インストーラーのパック一覧 — 作者が明示的に許可（`NCK30`）：** `OStimGTA_Installer` のオープンライセンス直後に、全 13 言語対応・導入用リンクコピーボタン付きの専用セクション **「作者が明示的に許可」** および `NOTICE.md` への記載を追加し、**NCK30's Animations (Adapted)**（`tetherball88` による移植）を掲載しました。
- **補足：** `OStimGTA_Installer.exe` は v5.7.0 から変更ありません（WDSI ホワイトリスト登録済みの同一ネイティブスタブ、`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`）。

### v6.0.0
- **ネイティブ GTA VI スマホアプリ、連絡先、コンパニオン AI＆即座に招待プロンプト：** カスタムブランドアイコン（RDS5 フック）付きのネイティブゲーム内 GTA VI スマートフォンアプリ、永続連絡先（`OStimGTA/contacts.ini`）、状況に応じた呼び出し／解散アクション、シーン場所まで同行するコンパニオン AI、および RMB/LT の NPC フォーカスメニューに表示されるネイティブ `HUD::_UI_PROMPT_*` 即座に招待プロンプト（`showInstantInvitePrompt`、`instantInvitePromptAction`）を追加しました。
- **2D オーバーレイ UI/UX 刷新＆ブランドロゴ：** ゲーム内オーバーレイを統一デザイン指標によるタブ式パネル（設定、外見、アクター、衣装、体液、位置調整、シーケンス）へ再編。3 段階キーヒント（`showKeyHints`: Off / Compact / Full）、適用中の体液部位バッジのリアルタイム表示、オーバーレイ非表示時のネイティブ通知フォールバック、オーバーレイ＆インストーラー共通の新 OStimGTA ロゴ、さらに FreeCam 中もメニューの長押しスクロールや修飾キーが確実に動作するよう `NtUserGetAsyncKeyState` を修正しました。
- **ゲーム内 UI＆インストーラーの完全 13 言語ローカライズ（トルコ語 / `Türkçe` 追加）：** ゲーム内 UI（全 760 文字列）、インストーラー（`launcher_i18n.py`）、Linux PengVIn（`LANG=tr*`）、および [`README.tr.md`](README.tr.md) で**トルコ語（`Türkçe`）**に完全対応（`bugycugy` によるコミュニティ PR #19 を移植・拡張）。インストーラーには OS 言語自動検出付きの 13 言語切替ドロップダウンを追加しました。
- **次世代コンタクト IK、双方向弾性ペニスグリップ＆軟組織コンフォーマンス：** 汎用モーフ対応ボディ SDF、時間軸安定化ハンドコンタクト IK、双方向弾性ペニスグリップ物理、軟組織コンタクトコンフォーマンス、シャフト IK＆谷間パイズリソルバー、膝ポールクリアランス、胴体クリアランス自動分離、さらに Skyrim/OStim リターゲットクリップにおける極端な首の軸ねじれ補正を追加しました。
- **生理表現・体液＆衛生機能の強化（コンタクト AO、シャワー／洗面台での洗浄、高輝度ジェット＆PengVIn フォールバック）：** D3D12 コンタクトアンビエントオクルージョンパス、OCum/OSweat シェーダーの改良、オーラル時の唇カットアウト修正、暗い屋内でも見やすい高輝度・白色の弾道体液ジェット、屋内のシャワー＆洗面台での洗浄（「身だしなみを整える（Freshen Up）」：体液・汗・紅潮を除去）、および Linux/PengVIn 向けの非 D3D12 ネイティブ OCum/OSweat PTFX＋`SET_PED_SWEAT` フォールバック（`renderer=d3d12|ptfx-fallback`）を追加しました。
- **60 FPS 毎フレーム・オートライト：** オートライトがフレーム単位カメラフックと時間的スムージングによりフル 60 FPS で描画されるようになりました。
- **ゲームパッド刷新（DualSense/DS4 HID、GameInput 抑制、クイック位置調整＆PengVIn コントローラー修正）：** ネイティブ DualSense / DualShock 4 の `winmm` HID 対応、メニュー操作中の GameInput 入力抑制オプション（`gamepadBlockGameInMenu`）、`gamepadMenuChord=OFF`、クイック位置調整の改良（`Toggle LB+R3` は入力残りのないリリース時トグル、`Hold LB` = `LB+RB+LT/RT`）、および Linux/PengVIn での Xbox コントローラー操作不能問題を修正しました。
- **モーフの永続保存、衣装／Modmee 互換性＆脱衣／設定周りの修正：** 体型モーフのオーバーライドを `saved_characters.ini` に `modelKey` ごとで永続保存、脱衣／再着用時にベース以外のウェアラブル衣装状態を保持、再着用時のスーツジャケット透けや男性解剖パーツの無条件剥奪を修正、Modmee やカスタム衣装との互換性向上のため保存済み衣装カテゴリを重複排除、さらに `OStimGTA.ini` パーサーを強化しました（行内 `;`/`#` コメント、`[Undressing]` の優先順位、`.vise-hot` パス、起動時の `Config:` ログ）。
- **Virt-A-Mate（`.var`）インポーター、VISE 自動オーバーレイ＆PengVIn Mod ブラウザ対応（PR #16）：** AcidBubbles Timeline `SerializeMode=2` のコンパクト 16 進デコード、VaM アクター性別の自動推定、腰ピストン／保存ポーズ／クロスアトム親子関係／マルチレイヤー `.vap` クリップの保持、VISE `plugins/` 導入時の `vise.ini` への `enable_overlay = true` 自動設定、ローカルパック展開キャッシュ、および PengVIn Mod ブラウザ向けリリースパッケージングを追加しました。
- **補足：** `OStimGTA_Installer.exe` は v5.7.0 から変更ありません（WDSI ホワイトリスト登録済みの同一ネイティブスタブ、`SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`）。

---

## 外部連携 API（Mod 互換レイヤー）

OStimGTA は、サードパーティ製 GTA VI Mod（**VISF**、**Intimacy**、**Adult Enterprise**、ロマンス／犯罪／経済プラグイン、コンパニオンブリッジなど）向けのオープンな統合標準として、ヘッダーオンリーかつバージョニングされた **C ABI（`sdk/ostim_external_api.h`）** を同梱しています：

- リンク時依存ゼロ（Windows では `GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")`、Linux PengVIn では `dlsym` を使用）。
- ランタイム機能ネゴシエーション（`GetCapabilities()`）、シーンカタログおよびライブ状態クエリ、非同期イベント購読（`scene.*`、`actor.*`、`environment.*`）、および明示的な**家具＆配置アンカーの上書き**（`OSTIM_CAP_SCENE_ANCHOR` — ワールド座標、向き、サーフェス高さ、任意のエンティティハンドル、シーン遷移後も維持される自動検出オーバーライド）。
- 完全な仕様および C++ ブリッジ実装例：[**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md)。

---

## コミュニティ・貢献・サポート

- **公式ミラー（コード＆リリース）：** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **ヘルプが必要な場合や公式 Mod ページをお探しの場合：** [SUPPORT.md](SUPPORT.md) をご覧ください。
- **コード・修正・翻訳での貢献を希望される場合：** [CONTRIBUTING.md](CONTRIBUTING.md) をご覧ください。
- **セキュリティ上の問題を報告する場合：** [SECURITY.md](SECURITY.md) をご覧ください。
- **コミュニティ行動規範：** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) をご覧ください。

---

## ライセンス＆クレジット

OStimGTA は **GNU General Public License v3.0**（[LICENSE](LICENSE)）の下で公開されています。  
サードパーティライセンスおよびクレジットの詳細は [NOTICE.md](NOTICE.md) をご覧ください：
- **ViceHook**（Ethan Aldrich）、**GTA VI NativeDB**（`modpapi/scripthook-vi`）、**Kerosene**（ACDevkit）
- オープンライセンスのアニメーションパック：**OStim Standalone / OStimNG**（VersuchDrei、Sairion350、Qudix、Ace、Moon、Gus Crow、Keed）、**OARE**（`acepleiades`、Frolique）、**Sole Purpose**（`CallMeMoon`）。
- 作者により明示的に許可されたパック（非同梱、任意でローカル導入）：**NCK30**（`tetherball88` による OStim Standalone 移植版）。
- プレビュー／紹介用アニメーション（非同梱、任意でローカル導入）：**FlufyFox**、**Mitos**、**Mike24**（`Foamimi` による移植版）。
