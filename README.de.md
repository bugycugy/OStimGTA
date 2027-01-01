<div align="center">

# OStimGTA

**OStim Standalone Animations- & Szenen-Framework für Grand Theft Auto VI (`1.0.2.1`)**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · 🇩🇪 **Deutsch** · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#systemanforderungen)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** ist ein natives Plugin für **Grand Theft Auto VI (Xbox-Series-Build `1.0.2.1` unter VODKA / Larp / VIctory / Darner sowie Linux PengVIn)**, das das **OStim Standalone**-Animations-Framework in GTA VI bringt — komplett mit Charakteranimationen in Echtzeit, natürlichem Körperkontakt, Weichgewebe- & prozeduraler Physik, Physiologie-Effekten, Fotomodus & Studiobeleuchtung, ausdrucksstarker Mimik, 3D-Audio, stufenweisem Ausziehen & Anatomie-Anpassung, gespeicherten Charakteren, Kino-Regisseur / POV / FreeCam sowie einer vollständigen 13-sprachigen Benutzeroberfläche im Spiel.

> [!IMPORTANT]
> **Modifikation ausschließlich ab 18 Jahren (Adult-Only).** Minderjährige, Tiere und tote NPCs werden automatisch aus allen Szenen ausgeschlossen.  
> **Saubere Verteilung:** Im Archiv sind keine Animationspakete enthalten. Die mitgelieferte `OStimGTA_Installer.exe` richtet die Open-License-Basis OStimNG automatisch ein und ermöglicht den Import beliebiger OStim-Standalone-Animationspakete über einen GitHub-Link oder ein lokales `.zip`- / `.7z`-Archiv.

---

> [!TIP]
> **Du möchtest bei der Entwicklung von OStimGTA mithelfen? Programmierkenntnisse sind nicht erforderlich!**  
> Selbst ohne Programmiererfahrung kannst du allein mit einem Abo für einen KI-Coding-Agenten (**Claude Code**, **Codex**, **Antigravity**, **Cursor** usw.) Funktionen und Fehlerbehebungen beisteuern. Gib deinem Agenten einfach den Link zu diesem Repository und beschreibe, was du hinzufügen oder beheben möchtest — er kann es selbst klonen. Das Repository enthält bereits Anweisungen für Agenten ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), Engine-Interna ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), End-to-End-Workflow-Skills (`.claude/skills/`) sowie automatisierte In-Game-Tests über `vodka-mcp` ([`.mcp.json`](.mcp.json)), sodass der Agent alles eigenständig entwerfen, implementieren, kompilieren und testen kann — reiche das Ergebnis einfach als **Pull Request** ein!  
> **Du suchst nach Ideen für neue Funktionen?** Stöbere im interaktiven 13-sprachigen [**Feature-Ideenkatalog**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=de) (auch offline verfügbar unter [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **Priorität für Core-PRs haben Mechaniken mit direktem Bezug zu Szenen** (Szenensteuerung, Physik/IK, Physiologie, Kleidung/Props, Möbel/Fahrzeuge, Audio/Mimik, Kamera/Fotomodus sowie Szenen-UI/UX); weitergehende Welt-, Wirtschafts- oder Kriminalitätssysteme haben für das Kern-Plugin geringere Priorität und eignen sich besser als eigenständige Begleitmods über [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Funktionen

- **1P-, 2P- & 3P+-Szenen mit Universal-Paket-Importer:** Unterstützt die OStimNG-Basisszenenbibliothek sowie beliebige OStim-Standalone-Animationspakete per GitHub-Link, Nexus-Mods-Verzeichnis oder lokalem `.zip`- / `.7z`-Archiv — inklusive Übergängen, Geschwindigkeitsstufen, Auto-Modus, Pullout/Höhepunkt und Möbelerkennung.
- **Natürlicher Kontakt & Gesamtszenen-Positionierung (`/`):** Automatische Ausrichtung für Küssen, Oral, Handjobs (auch beidhändig) und Penetration; fest aufgesetzte Füße mit Bein-Kollisionsvermeidung; Oberflächenausrichtung der Fingerspitzen; Bewegen- & Positions-Editor für die gesamte Szene (alle Akteure gemeinsam verschieben oder einzelne Akteure in 6-DOF feinjustieren) sowie Korrekturen gegen kahle Stellen bei Strähnenhaar und Bodenkollisionen.
- **Physiologie-Engine (`OCum`, `OSweat` / `OBlush`, `OInflation`) & stufenweises Ausziehen (VSU):** Verifizierte PTFX-Höhepunkteffekte für GTA VI 1.0.2.1 und fortlaufende Haut-Tropfeffekte, Schweiß- und Errötungsaufbau, Bauchdehnung (Inflation), Reinigung im Wasser sowie unterwäschebewusstes stufenweises Ausziehen mit schichtweisem Wiederanziehen.
- **PPA (Prozedurale Penis-Animationen) & 3D-Körperphysik:** 3D-Feder-Dämpfer-Trägheit in Echtzeit und relative Schwerkraft für Brüste, Gesäß, Bauch, Skrotum sowie 6-Segment-Spline-Biegung des Schafts — mit erregungsabhängiger Erektion, Erschlaffung im Nachglühen, Live-Stoßimpuls-Kopplung in das Weichgewebe des Partners, prozeduraler Atmung und Orgasmus-Körperzittern.
- **Ausdrucksstarke Mimik, Orgasmus-Überarbeitung & automatischer Blickkontakt:** 3-phasige Höhepunkt-Mimikbögen (Anstieg → Krampfspitze mit optionalem Augenrollen → Entspannung & `Afterglow`), organische Gesichtsasymmetrie, ausdauerabhängige Atmung, automatische Blickkontaktverfolgung zum Partner, Edging (`96%`), phasenerhaltende Höhepunkt-Zeitlupe und gerichtetes 3D-Audio.
- **Fotomodus (`J`) & Studiobeleuchtung (`U` / `Shift+U`):** Sofortiges Standbild (Freeze-Frame), Bild-für-Bild-Weiterschaltung, schräge Kameraneigung (Dutch-Angle-Roll), Tiefenschärfe (DoF), Live-Überschreibung von Gesichtsausdrücken, automatisches szenenbewusstes AutoLight und frei positionierbare Studiolichter.
- **Aussehen, 37-Kanal-Körpermorphs & Gespeicherte Charaktere (1:1):** Integriertes Aus- und Anziehen, 36 native Körpermorphs + direktes knochenbasiertes Brust-Lifting (`±200%`), automatische Reinigung „Nicht schmutzig werden“ (**vollständig eigenständig**), volle Kompatibilität mit **VicePeds (`F3`)** sowie 1:1-Speichern und -Spawnen von NPCs.
- **Cinematischer Kamera-Regisseur, Egoperspektive (POV) & FreeCam (`C` / `'`):** 6 szenenbewusste Aufnahme-Archetypen mit automatischen Orgasmus-Hero-Nahaufnahmen, Wandkollisions-Rückzug, Handkamera-Bewegung, augengebundene Egoperspektive (First-Person POV) mit Horizontstabilisierung, FreeFly-/Orbit-FreeCam, Mausrad-Zoom sowie Unterdrückung der AFK-Leerlaufkamera.
- **Intelligente Szenensuche (`K`) & blinde Navigation bei ausgeblendeter UI (`H`):** Mehrwortsuche in beliebiger Reihenfolge, Phasen-/Paket-/Kategoriefilter (`R`), direktes Aufklappen von Sequenzen (`X`), Besetzungs-Presets, kompakter UI-Modus und vollständiges Ausblenden der UI (`H`) mit blinden Szenenwechseln über `↑/↓` + `Enter`.
- **13 UI-Sprachen & Tastenbelegung direkt im Spiel:** Englisch, Russisch, Türkisch, Französisch, Deutsch, Italienisch, Spanisch, Portugiesisch, Polnisch, Koreanisch, Japanisch, vereinfachtes Chinesisch und traditionelles Chinesisch — automatisch aus GTA VI erkannt oder im Spiel auswählbar; Einstellungen werden in `OStimGTA.ini` gespeichert.
- **Multi-Loader- & Mod-Kompatibilität:** Funktioniert mit **ViceHook** (`mods\`), **VISE** (`plugins\`, einschließlich `.vise-hot`-Shadow-Copy-Hot-Reload) und **Linux PengVIn** (`libostimgta.so`) sowie gemeinsam mit `Kerosene.asi`, `VISF`, `VicePeds` und `BBC Mods`.

---

## Systemanforderungen

- **Grand Theft Auto VI (Xbox-Series-Build `1.0.2.1`)** über **VODKA**, **Larp**, **VIctory**, **Darner** oder **Linux PengVIn**.
- **Mod-Loader (einer der folgenden):**
  - **VISE** oder **ViceHook** (`>= 0.3.2`) — beide funktionieren (VISE enthält ViceHook bereits).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — installiere `OStimGTA.asi` und den Ordner `OStimGTA\` im `plugins\`-Verzeichnis von VISE und stelle sicher, dass `enable_overlay = true` in `vise.ini` gesetzt ist (Standard bei neuen VISE-Installationen).
  - **PengVIn (Linux)** — kompiliere `libostimgta.so` über `./build_pengvin.sh` und kopiere `dist/pengvin/ostimgta/` sowie deinen `OStimGTA/`-Asset-Ordner in das `mods/`-Verzeichnis von PengVIn.
- **Eigenständig (Standalone):** Es werden keine externen Anatomie- oder Trainer-Mods (wie `Kerosene.asi`) benötigt (und `Kerosene.asi` ist zu 100 % kompatibel, falls installiert).

---

## Installation unter Linux / PengVIn (Steam Deck & Desktop-Linux)

> [!IMPORTANT]
> **Unter Linux/PengVIn werden zwei Bestandteile benötigt:**
> 1. Das **native Linux-Plugin** (`mod.toml` + `libostimgta.so`) aus `OStimGTA_PengVIn_v*.zip` (oder über `install_pengvin.sh` kompiliert) **UND**
> 2. Der **Asset-Ordner `OStimGTA/`** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` enthält **ausschließlich die native Binärdatei** — es bündelt **keine** Animationen oder Assets. Wenn nur das PengVIn-ZIP ohne Erstellen/Kopieren des Ordners `OStimGTA/` importiert wird, erscheint im Protokoll `failed to find assets`.

### Option A — Automatische Komplettinstallation (Empfohlen)
Schließe das Spiel, klone dieses Repository und führe das native Installationsskript aus (erfordert `git`, `g++` 11+, `python3` 3.11+, `numpy` und `pillow`):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- Beim ersten Durchlauf wird `libostimgta.so` kompiliert, das Open-License-Basispaket **OStimNG** heruntergeladen und nach `OStimGTA/` konvertiert sowie alles in das in `config.toml` konfigurierte `title.mods`-Verzeichnis von PengVIn installiert. Es werden weder der Windows-Installer noch ViceHook benötigt.
- Spätere Durchläufe aktualisieren `libostimgta.so` sauber, ohne deine installierten Pakete oder `OStimGTA.ini` zu überschreiben.
- Für abweichende Pfade setze `PENGVIN_MODS=/path/to/mods` (und optional `PENGVIN_SDK_INCLUDE=/path/to/include` mit `pengvin_mod.h`; andernfalls wird automatisch die mitgelieferte `pengvin/include/pengvin_mod.h` verwendet).

### Option B — Manuelle Installation mit vorgefertigtem `OStimGTA_PengVIn_v*.zip`
1. Lade **sowohl** `OStimGTA_PengVIn_v*.zip` **als auch** das Hauptarchiv `OStimGTA_v*.zip` von [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (oder vom [GitGud-Mirror](https://gitgud.io/charleskleinman/OStimGTA/-/releases)) herunter.
2. Entpacke `OStimGTA_PengVIn_v*.zip` in dein PengVIn-`mods/`-Verzeichnis, sodass `<pengvin_mods>/ostimgta/mod.toml` und `<pengvin_mods>/ostimgta/libostimgta.so` vorhanden sind.
3. Erstelle den Asset-Ordner `OStimGTA/` auf einem der beiden Wege:
   - **Direkt unter Linux:** Entpacke `OStimGTA_v*.zip`, führe `python3 _installer/launcher.py` (oder `python3 tools/launcher.py` aus Git; erfordert `python3-tk`) aus, wähle `<pengvin_mods>/ostimgta/` als Zielordner, wähle deine Pakete aus und klicke auf **Installieren / Aktualisieren**.
   - **Über Windows / Wine / Steam-Deck-Desktop:** Führe `OStimGTA_Installer.exe` unter Windows (oder mit Wine) aus und kopiere anschließend den erzeugten Ordner `OStimGTA/` nach `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Überprüfe, ob deine endgültige Verzeichnisstruktur **genau** so aussieht:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # ERFORDERLICH: animations/, data/, icons/, sounds/, translations/
```

5. Aktiviere **OStimGTA** in PengVIn, falls es deaktiviert war, starte GTA VI und tippe `;` (oder `LB+RB` auf dem Controller), um das Menü zu öffnen.

## Installation unter Windows

> [!TIP]
> **Schritt-für-Schritt-Videoanleitung für Installation & Start:** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Upgrade von v1.5.x:** Ältere Installer werden nicht mehr unterstützt — lade das neueste Release-Archiv herunter und führe die neue `OStimGTA_Installer.exe` aus (erstellt mit einem sauberen nativen Stub + signiertem PSF-Python, ohne PyInstaller/UPX). Klicke auf **Installieren / Aktualisieren**, um `OStimGTA.asi` zu aktualisieren und automatisch Kontaktdaten für deine bereits installierten Pakete zu generieren, **ohne sie zu verlieren oder erneut herunterzuladen**.

1. Lade das neueste Release-Archiv von [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (oder vom [**GitGud-Mirror**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)) herunter und entpacke es.
2. Starte **`OStimGTA_Installer.exe`**.
3. Bestätige den Zielordner — wähle für **ViceHook** `mods\` (üblicherweise `%LOCALAPPDATA%\VODKA\mods`) oder für **VISE** den Ordner `plugins\` deines Runners — und lasse **„OStimGTA.asi installieren / aktualisieren“** aktiviert.
4. Klicke auf **Installieren / Aktualisieren**, um das Plugin und das Basispaket OStimNG zu installieren. Um weitere Animationspakete hinzuzufügen, füge im Importer oben im Fenster einen beliebigen GitHub-Paketlink ein oder wähle ein lokales `.zip`- / `.7z`-Archiv aus.
5. Starte GTA VI. `OStimGTA.ini` wird beim ersten Start automatisch erstellt.

---

## Standardsteuerung (65%-Tastatur — komplett im Spiel anpassbar)

### Im Leerlauf (außerhalb einer Szene)
| Taste | Aktion |
|---|---|
| `;` — **Kurz drücken** | **Startmenü** öffnen (1P/2P/3P+, Besetzungs-Presets, Gespeicherte Charaktere, Aussehen, Möbel, Einstellungen) |
| `;` — **Gedrückt halten ≥ 1,0 s** | Sofortige **1P-Solo**-Szene |

### Aktive Szene
| Taste | Aktion |
|---|---|
| `;` | **Szenenmenü** öffnen / schließen |
| `End` | Szene sofort beenden |
| `'` | **FreeCam** umschalten (`Tab` / `O` — FreeFly ↔ Orbit; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` oder `[`/`]` — FOV) |
| `C` | Durchschalten: **Kino-Regisseur → Egoperspektive / POV (je Akteur) → Aus** (`Tab` / `O` — nächster Schnitt / POV wechseln; `[`/`]` oder Mausrad — FOV) |
| **Mausrad** | Kamera hinein- / herauszoomen |
| `,` / `.` | Geschwindigkeit verringern / erhöhen |
| `/` | **Bewegen- & Positions-Editor** öffnen / schließen (Gesamtszenen-Verschiebung aller Akteure oder 6-DOF-Feinjustierung einzelner Akteure) |
| `K` | **Szenensuche** öffnen / schließen (`R` — Phasenfilter, `X` — Sequenz aufklappen) |
| `L` | **Auto-Modus** umschalten |
| `P` | **Pullout / Höhepunkt** |
| `J` | **Standbild-Fotomodus** umschalten |
| `U` / `Shift+U` | **AutoLight** durchschalten (`Aus / Auto / Ein`) / **Foto- & Lichtstudio** öffnen |
| `-` | HUD ein- / ausblenden |
| `H` | **Gesamte OStim-UI** aus- / einblenden (Menüs + HUD + Hinweise; unterstützt blinde Navigation mit `↑/↓` + `Enter`) |

Menünavigation: Pfeiltasten, `Enter` — bestätigen, `Backspace` / `Esc` — zurück / schließen.

---

## Änderungsprotokoll

> Unten sind nur die Änderungen der neuesten Minor-Version (`6.0.x`) aufgeführt. Das vollständige Änderungsprotokoll über alle Versionen hinweg findest du unter [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (oder auf dem [**GitGud-Releases-Mirror**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Windows-Defender-Paketierungsfix (Fehlalarm `Trojan:Script/Wacatac.B!ml`):** Die Reihenfolge der Einträge im Release-`.zip` wurde in `tools/build_portable_installer.py` so korrigiert, dass Stamm-Dokumentation und Binärdateien (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) vor der `_installer/`-Runtime und den `.py`-Skripten gepackt werden. Zuvor platzierte die Windows-Sortierung ohne Beachtung von Groß-/Kleinschreibung `_installer/*.py` an Byte-Offset 0 des Archivs, was in der Windows Defender Cloud den ML-Fehlalarm für Skript-Archive (`Trojan:Script/Wacatac.B!ml`) bei `OStimGTA_v6.0.0.zip` auslöste. Verifiziert sauber (0 Bedrohungen) in einer unveränderten Windows-11-Hyper-V-VM mit aktiver MAPS-Cloud über `Default`, `HighPlus` und `ZeroTolerance`.
- **Installer-Paketverzeichnis — Von den Autoren ausdrücklich erlaubt (`NCK30`):** Direkt nach den Offenen Lizenzen wurde in `OStimGTA_Installer` (in allen 13 Sprachen lokalisiert, mit Schaltfläche zum direkten Kopieren des Installationslinks) und in `NOTICE.md` ein eigener Abschnitt **„Von den Autoren ausdrücklich erlaubt“** mit **NCK30's Animations (Adapted)** (Portierung von `tetherball88`) hinzugefügt.
- **Hinweis:** `OStimGTA_Installer.exe` ist gegenüber v5.7.0 unverändert (derselbe WDSI-freigegebene native Stub, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **Native GTA-VI-Smartphone-App, Kontakte, Begleiter-KI & Soforteinladung-Prompt:** Eine native In-Game-Smartphone-App für GTA VI mit eigenem Marken-Symbol zur Laufzeit (RDS5-Hook), dauerhaften Kontakten (`OStimGTA/contacts.ini`), kontextabhängigen Aktionen zum Rufen/Entlassen von Begleitern, Begleiter-KI, die dir zum Szenenort folgt, sowie einem nativen `HUD::_UI_PROMPT_*`-Soforteinladungs-Prompt im RMB/LT-NPC-Fokusmenü (`showInstantInvitePrompt`, `instantInvitePromptAction`) hinzugefügt.
- **Überarbeitung des 2D-Overlay-UI/UX & Markenlogo:** Das In-Game-Overlay wurde in Registerkarten-Panels (Einstellungen, Aussehen, Akteure, Garderobe, Flüssigkeiten, Ausrichtung, Sequenzen) mit einheitlichen Design-Metriken, 3-stufigen Tastenhinweisen (`showKeyHints`: Aus / Kompakt / Voll), Live-Badges für aktive Flüssigkeitszonen, nativem Benachrichtigungs-Fallback bei geschlossenem Overlay, neuem OStimGTA-Logo in Overlay & Installer sowie einem `NtUserGetAsyncKeyState`-Fix neu strukturiert, sodass Gedrückthalten zum Scrollen und Modifikatortasten auch in der FreeCam zuverlässig funktionieren.
- **Vollständige 13-Sprachen-Lokalisierung (inkl. Türkisch / `Türkçe`) in Spiel-UI & Installer:** Volle Unterstützung für **Türkisch (`Türkçe`)** in der gesamten In-Game-UI (alle 760 Zeichenketten), im Installer (`launcher_i18n.py`), unter Linux PengVIn (`LANG=tr*`) sowie in [`README.tr.md`](README.tr.md) hinzugefügt (portiert & erweitert aus Community-PR #19 von `bugycugy`), zuzüglich einer 13-sprachigen Dropdown-Auswahl im Installer mit automatischer Erkennung der Betriebssystemsprache.
- **Next-Gen-Kontakt-IK, bidirektional elastischer Penis-Griff & Weichgewebe-Anpassung:** Universelles morph-bewusstes Körper-SDF, zeitlich stabilisierte Hand-Kontakt-IK, bidirektional elastische Penis-Griff-Physik, Weichgewebe-Kontaktanpassung, Schaft-IK & Dekolleté-Mulden-Boobjob-Solver, Kniepol-Freiraum, automatische Kern-Abstandstrennung sowie Bereinigung extremer axialer Halsverdrehungen bei retargeteten Skyrim-/OStim-Clips hinzugefügt.
- **Upgrades für Physiologie, Flüssigkeiten & Hygiene (Kontakt-AO, Dusche/Waschbecken, hellere Strahlen & PengVIn-Fallback):** D3D12-Contact-Ambient-Occlusion-Pass, verfeinerte OCum-/OSweat-Shader, Korrektur des oralen Lippen-Ausschnitts, hellere/weißere ballistische OCum-Strahlen in dunklen Innenräumen, Waschen in Innenräumen an Dusche & Waschbecken („Frisch machen“ — entfernt OCum, Schweiß & Erröten) sowie nativer Nicht-D3D12-Fallback unter Linux/PengVIn für OCum/OSweat mittels PTFX + `SET_PED_SWEAT` (`renderer=d3d12|ptfx-fallback`) hinzugefügt.
- **AutoLight mit 60 FPS pro Frame:** AutoLight rendert nun über den Per-Frame-Kamera-Hook mit zeitlicher Glättung bei vollen 60 FPS.
- **Gamepad-Überarbeitung (DualSense/DS4 HID, GameInput-Unterdrückung, Schnell-Ausrichten & PengVIn-Pad-Fix):** Native `winmm`-HID-Unterstützung für DualSense / DualShock 4, optionale GameInput-Menüunterdrückung (`gamepadBlockGameInMenu`), `gamepadMenuChord=OFF`, verfeinertes Schnell-Ausrichten (`Toggle LB+R3` Auslösen beim Loslassen ohne Hängenbleiben; `Hold LB` = `LB+RB+LT/RT`) sowie Behebung der Xbox-Controller-Sperre unter Linux/PengVIn hinzugefügt.
- **Dauerhafte Morphs, Garderobe-/Modmee-Kompatibilität & Auszieh-/Konfigurationsfixes:** Überschreibungen von Körpermorphs bleiben nun pro `modelKey` in `saved_characters.ini` erhalten, Tragezustände von Nicht-Basiskleidungsstücken bleiben beim Aus- und Wiederanziehen bewahrt, durchsichtige Anzugsjacken und das bedingungslose Entfernen männlicher Anatomie beim Wiederanziehen wurden behoben, gespeicherte Kleidungskategorien für Modmee-/Custom-Kleidung dedupliziert und das Parsing von `OStimGTA.ini` gehärtet (Inline-Kommentare mit `;`/`#`, `[Undressing]`-Vorrang, `.vise-hot`-Pfad, `Config:`-Startprotokoll).
- **Virt-A-Mate-(`.var`)-Importer, VISE-Auto-Overlay & PengVIn Mod Browser (PR #16):** Kompakte Hex-Dekodierung für AcidBubbles Timeline `SerializeMode=2`, automatische Geschlechtserkennung für VaM-Akteure, Beibehaltung von Hüftstößen / speicherbaren Posen / Cross-Atom-Parents / mehrschichtigen `.vap`-Clips, automatisches Setzen von `enable_overlay = true` in `vise.ini` bei VISE-`plugins/`-Installationen, zwischengespeicherte lokale Paket-Entpackungen sowie PengVIn-Mod-Browser-Release-Paketierung hinzugefügt.
- **Hinweis:** `OStimGTA_Installer.exe` ist gegenüber v5.7.0 unverändert (derselbe WDSI-freigegebene native Stub, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## Externe Integrations-API (Mod-Kompatibilitätsschicht)

OStimGTA enthält eine reine Header-Bibliothek mit versionierter **C-ABI (`sdk/ostim_external_api.h`)**, konzipiert als offener Integrationsstandard für GTA-VI-Mods von Drittanbietern (**VISF**, **Intimacy**, **Adult Enterprise**, Romantik-/Kriminalitäts-/Wirtschafts-Plugins sowie Begleit-Bridges):

- Keine Abhängigkeit zur Linkzeit (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` unter Windows / `dlsym` unter Linux PengVIn).
- Funktionsaushandlung zur Laufzeit (`GetCapabilities()`), Abfragen des Szenenkatalogs und des Live-Zustands, asynchrone Ereignis-Abonnements (`scene.*`, `actor.*`, `environment.*`) sowie explizite **Überschreibungen für Möbel- & Positionsanker** (`OSTIM_CAP_SCENE_ANCHOR` — Weltkoordinaten, Ausrichtung, Oberflächenhöhe, optionales Entity-Handle und Überschreibung der Auto-Erkennung, die über Übergänge hinweg erhalten bleibt).
- Vollständige Spezifikation & C++-Bridge-Beispiele: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Community, Mitwirken & Support

- **Offizieller Mirror (Code & Releases):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Du brauchst Hilfe oder suchst die offiziellen Mod-Seiten?** Siehe [SUPPORT.md](SUPPORT.md).
- **Du möchtest Code, Korrekturen oder Übersetzungen beisteuern?** Siehe [CONTRIBUTING.md](CONTRIBUTING.md).
- **Ein Sicherheitsproblem melden?** Siehe [SECURITY.md](SECURITY.md).
- **Community-Richtlinien:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Lizenz & Danksagungen

OStimGTA steht unter der **GNU General Public License v3.0** ([LICENSE](LICENSE)).  
Vollständige Lizenzen und Danksagungen für Drittanbieter findest du in [NOTICE.md](NOTICE.md):
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Open-License-Animationspakete: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) und **Sole Purpose** (`CallMeMoon`).
- Von den Autoren ausdrücklich erlaubt (nicht enthalten, optionaler lokaler Import): **NCK30** (OStim-Standalone-Portierung von `tetherball88`).
- Vorschau-/Showcase-Animationen (nicht enthalten, optionaler lokaler Import): **FlufyFox**, **Mitos** und **Mike24** (Portierungen von `Foamimi`).
