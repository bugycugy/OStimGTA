<div align="center">

# OStimGTA

**Framework animacji i scen OStim Standalone dla Grand Theft Auto VI (`1.0.2.1`)**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · 🇵🇱 **Polski** · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#wymagania)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** to natywna wtyczka dla **Grand Theft Auto VI (kompilacja Xbox Series `1.0.2.1` uruchamiana przez VODKA / Larp / VIctory / Darner oraz Linux PengVIn)**, przenosząca framework animacji **OStim Standalone** do GTA VI — wraz z animacjami postaci w czasie rzeczywistym, naturalnym kontaktem ciał, fizyką tkanek miękkich i fizyką proceduralną, efektami fizjologicznymi, Trybem Foto i oświetleniem studyjnym, wyrazistą mimiką, dźwiękiem 3D, etapowym rozbieraniem i personalizacją anatomii, zapisanymi aktorami, Reżyserem Kamery / widokiem POV / FreeCam oraz pełnym interfejsem w grze w 13 językach.

> [!IMPORTANT]
> **Modyfikacja wyłącznie dla dorosłych (18+).** Osoby nieletnie, zwierzęta oraz martwi NPC są automatycznie wykluczani ze wszystkich scen.  
> **Czysta dystrybucja:** Archiwum nie zawiera żadnych pakietów animacji. Dołączony instalator `OStimGTA_Installer.exe` automatycznie konfiguruje otwartolicencyjną bazę OStimNG i pozwala zaimportować dowolny pakiet animacji OStim Standalone z linku GitHub lub lokalnego archiwum `.zip` / `.7z`.

---

> [!TIP]
> **Chcesz pomóc w rozwoju OStimGTA? Nie musisz umieć programować!**  
> Nawet bez doświadczenia programistycznego możesz dodawać nowe funkcje i poprawki, mając jedynie subskrypcję agenta AI do kodowania (**Claude Code**, **Codex**, **Antigravity**, **Cursor** itp.). Po prostu podaj swojemu agentowi link do tego repozytorium i opisz, co chcesz dodać lub naprawić — sam je sklonuje. Repozytorium zawiera już instrukcje dla agentów ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), dokumentację mechanizmów silnika ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), kompletne przepływy pracy (`.claude/skills/`) oraz automatyczne testy w grze przez `vodka-mcp` ([`.mcp.json`](.mcp.json)), dzięki czemu agent samodzielnie zaprojektuje, zaimplementuje, skompiluje i przetestuje zmiany — wystarczy wysłać wynik jako **Pull Request**!  
> **Szukasz pomysłów na funkcje do zaimplementowania?** Sprawdź interaktywny, 13-języczny [**Katalog Pomysłów na Funkcje**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=pl) (dostępny także offline w pliku [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **Priorytet w Pull Requestach do rdzenia projektu mają mechaniki bezpośrednio związane ze scenami** (sterowanie sceną, fizyka/IK, fizjologia, ubrania/rekwizyty, meble/pojazdy, dźwięk/mimika, kamera/Tryb Foto oraz interfejs sceny); szersze systemy świata, ekonomii i przestępczości mają niższy priorytet dla głównej wtyczki i lepiej sprawdzają się jako osobne mody towarzyszące korzystające z [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Funkcje

- **Sceny 1P, 2P i 3P+ z uniwersalnym importerem pakietów:** Obsługuje bazową bibliotekę scen OStimNG oraz dowolny pakiet animacji OStim Standalone dodany z linku GitHub, katalogu Nexus Mods lub lokalnego archiwum `.zip` / `.7z` — wraz z przejściami, poziomami prędkości, Trybem Auto, pullout/kulminacją oraz wykrywaniem mebli.
- **Naturalny kontakt i pozycjonowanie całej sceny (`/`):** Automatyczne dopasowanie przy pocałunkach, scenach oralnych, stymulacji dłonią (w tym oburącz) i penetracji; stabilnie osadzone stopy z unikaniem kolizji nóg; dopasowanie opuszków palców do powierzchni ciała; Edytor przesunięcia i pozycji całej sceny (przesuwanie wszystkich aktorów naraz lub precyzyjne ustawienie pojedynczego aktora w 6 stopniach swobody — 6-DOF); a także poprawki łysienia pasm włosów i ich kolizji z podłogą.
- **Silnik fizjologii (`OCum`, `OSweat` / `OBlush`, `OInflation`) i etapowe rozbieranie (VSU):** Zweryfikowane efekty cząsteczkowe PTFX dla GTA VI 1.0.2.1 podczas kulminacji i zapętlone krople na skórze, narastanie potu i rumieńców, inflacja, zmywanie wodą oraz etapowe rozbieranie uwzględniające bieliznę z warstwowym ubieraniem.
- **PPA (proceduralne animacje penisa) i fizyka ciała 3D:** Bezwładność sprężynowo-tłumiąca 3D w czasie rzeczywistym i grawitacja względna dla piersi, pośladków, brzucha, moszny oraz 6-segmentowego elastycznego splajnu trzonu — z erekcją zależną od podniecenia, mięknięciem w fazie po orgazmie, przenoszeniem siły pchnięć na tkanki miękkie partnera, proceduralnym oddychaniem i drżeniem ciała podczas orgazmu.
- **Wyrazista mimika, przebudowany orgazm i automatyczny kontakt wzrokowy:** 3-fazowe łuki ekspresji kulminacji (narastanie → szczyt ze skurczami i opcjonalnym przewracaniem oczu → rozluźnienie i `Afterglow`), naturalna asymetria twarzy, oddech zależny od kondycji, automatyczne śledzenie kontaktu wzrokowego z partnerem, edging (`96%`), zwolnienie tempa podczas kulminacji zachowujące fazę animacji oraz kierunkowy dźwięk 3D.
- **Tryb Foto (`J`) i oświetlenie studyjne (`U` / `Shift+U`):** Natychmiastowa stop-klatka, przesuwanie klatka po klatce, przechył kamery (Dutch-angle), głębia ostrości (DoF), nadpisywanie mimiki na żywo, automatyczne oświetlenie AutoLight dopasowane do sceny oraz własne ruchome lampy studyjne.
- **Wygląd, 37-kanałowe morfy ciała i zapisane postacie (1:1):** Wbudowane rozbieranie i ubieranie, 36 natywnych morfów ciała + bezpośrednie Uniesienie biustu na poziomie kości (`±200%`), automatyczne czyszczenie „Nie brudzić się” (**w pełni samodzielne**), pełna zgodność z **VicePeds (`F3`)** oraz zapisywanie i przywoływanie NPC w skali 1:1.
- **Reżyser kamery filmowej, widok pierwszoosobowy POV i FreeCam (`C` / `'`):** 6 archetypów ujęć dopasowanych do sceny z automatycznymi zbliżeniami na orgazm, cofaniem kamery przy kolizji ze ścianą, kołysaniem z ręki, widokiem POV zamocowanym na oczach ze stabilizacją horyzontu, kamerą FreeCam w trybach FreeFly/Orbit, przybliżaniem kółkiem myszy oraz blokowaniem kamery bezczynności (AFK).
- **Inteligentne wyszukiwanie scen (`K`) i nawigacja z ukrytym interfejsem (`H`):** Wielowyrazowe wyszukiwanie w dowolnej kolejności słów, filtry etapu/pakietu/kategorii (`R`), rozwijanie sekwencji na miejscu (`X`), Presety obsady, tryb kompaktowego interfejsu oraz pełne ukrywanie UI (`H`) z obsługą nawigacji „w ciemno” przez `↑/↓` + `Enter`.
- **13 języków interfejsu i zmiana skrótów klawiszowych w grze:** Angielski, rosyjski, turecki, francuski, niemiecki, włoski, hiszpański, portugalski, polski, koreański, japoński, chiński uproszczony i chiński tradycyjny — wykrywane automatycznie z GTA VI lub wybierane w grze, z zapisem ustawień w `OStimGTA.ini`.
- **Obsługa wielu loaderów i zgodność z modami:** Działa z **ViceHook** (`mods\`), **VISE** (`plugins\`, w tym hot-reload przez kopię w tle `.vise-hot`) oraz **Linux PengVIn** (`libostimgta.so`), a także współpracuje z `Kerosene.asi`, `VISF`, `VicePeds` i `BBC Mods`.

---

## Wymagania

- **Grand Theft Auto VI (kompilacja Xbox Series `1.0.2.1`)** uruchamiane przez **VODKA**, **Larp**, **VIctory**, **Darner** lub **Linux PengVIn**.
- **Loader modów (jeden z poniższych):**
  - **VISE** lub **ViceHook** (`>= 0.3.2`) — wystarczy jeden z nich (VISE zawiera już ViceHook).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — zainstaluj plik `OStimGTA.asi` oraz folder `OStimGTA\` w katalogu `plugins\` VISE i upewnij się, że w pliku `vise.ini` ustawiono `enable_overlay = true` (wartość domyślna przy świeżej instalacji VISE).
  - **PengVIn (Linux)** — skompiluj `libostimgta.so` za pomocą `./build_pengvin.sh`, a następnie skopiuj `dist/pengvin/ostimgta/` oraz swój folder zasobów `OStimGTA/` do katalogu `mods/` PengVIn.
- **Samodzielne działanie:** Nie wymaga zewnętrznych modów anatomicznych ani trainerów (takich jak `Kerosene.asi`), przy czym `Kerosene.asi` jest w 100% kompatybilne, jeśli masz je zainstalowane.

---

## Instalacja na Linuksie / PengVIn (Steam Deck i desktopowy Linux)

> [!IMPORTANT]
> **Na Linuksie/PengVIn wymagane są dwie części:**
> 1. **Natywna wtyczka dla Linuksa** (`mod.toml` + `libostimgta.so`) z archiwum `OStimGTA_PengVIn_v*.zip` (lub skompilowana przez `install_pengvin.sh`) **ORAZ**
> 2. **Folder zasobów `OStimGTA/`** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> Archiwum `OStimGTA_PengVIn_v*.zip` zawiera **wyłącznie natywną binarkę** — **nie** zawiera animacji ani zasobów. Zaimportowanie samego archiwum PengVIn bez utworzenia lub skopiowania folderu `OStimGTA/` spowoduje błąd `failed to find assets` w logu.

### Opcja A — Automatyczna instalacja „wszystko w jednym” (zalecana)
Zamknij grę, sklonuj to repozytorium i uruchom natywny skrypt instalacyjny (wymaga `git`, `g++` 11+, `python3` 3.11+, `numpy` oraz `pillow`):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- Przy pierwszym uruchomieniu skrypt kompiluje `libostimgta.so`, pobiera i konwertuje otwartolicencyjny pakiet bazowy **OStimNG** do folderu `OStimGTA/`, a następnie instaluje wszystko w katalogu `title.mods` PengVIn odczytanym z `config.toml`. Instalator Windows ani ViceHook nie są potrzebne.
- Kolejne uruchomienia czysto aktualizują `libostimgta.so` bez nadpisywania zainstalowanych pakietów ani pliku `OStimGTA.ini`.
- Dla niestandardowych ścieżek ustaw `PENGVIN_MODS=/path/to/mods` (oraz opcjonalnie `PENGVIN_SDK_INCLUDE=/path/to/include` z plikiem `pengvin_mod.h`; w przeciwnym razie automatycznie używany jest dołączony plik `pengvin/include/pengvin_mod.h`).

### Opcja B — Ręczna instalacja z gotowego archiwum `OStimGTA_PengVIn_v*.zip`
1. Pobierz **zarówno** `OStimGTA_PengVIn_v*.zip`, **jak i** główne archiwum `OStimGTA_v*.zip` z [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (lub z [mirrora GitGud](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Rozpakuj `OStimGTA_PengVIn_v*.zip` do katalogu `mods/` PengVIn, tak aby uzyskać pliki `<pengvin_mods>/ostimgta/mod.toml` oraz `<pengvin_mods>/ostimgta/libostimgta.so`.
3. Wygeneruj folder zasobów `OStimGTA/` na jeden z dwóch sposobów:
   - **Bezpośrednio na Linuksie:** rozpakuj `OStimGTA_v*.zip`, uruchom `python3 _installer/launcher.py` (lub `python3 tools/launcher.py` z repozytorium git; wymaga `python3-tk`), wskaż `<pengvin_mods>/ostimgta/` jako folder docelowy, wybierz pakiety i kliknij **Zainstaluj / Aktualizuj**.
   - **Przez Windows / Wine / tryb pulpitu Steam Decka:** uruchom `OStimGTA_Installer.exe` w systemie Windows (lub pod Wine), a następnie skopiuj wygenerowany folder `OStimGTA/` do `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Upewnij się, że docelowa struktura katalogów wygląda **dokładnie** tak:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # WYMAGANE: animations/, data/, icons/, sounds/, translations/
```

5. Włącz **OStimGTA** w PengVIn, jeśli był wyłączony, uruchom GTA VI i naciśnij `;` (lub `LB+RB` na padzie), aby otworzyć menu.

## Instalacja w systemie Windows

> [!TIP]
> **Poradnik wideo krok po kroku (instalacja i uruchomienie):** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Aktualizacja z wersji v1.5.x:** Starsze instalatory nie są już obsługiwane — pobierz najnowsze archiwum wydania i uruchom nowy `OStimGTA_Installer.exe` (zbudowany z czystego natywnego stuba + podpisanego Pythona PSF, bez PyInstallera/UPX). Kliknij **Zainstaluj / Aktualizuj**, aby zaktualizować `OStimGTA.asi` i automatycznie wygenerować dane kontaktów dla już zainstalowanych pakietów **bez ich utraty ani ponownego pobierania**.

1. Pobierz i rozpakuj najnowsze archiwum wydania z [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (lub z [**mirrora GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Uruchom **`OStimGTA_Installer.exe`**.
3. Potwierdź folder docelowy — dla **ViceHook** wybierz `mods\` (zazwyczaj `%LOCALAPPDATA%\VODKA\mods`), a dla **VISE** folder `plugins\` swojego launchera — i pozostaw zaznaczoną opcję **„Zainstaluj / zaktualizuj OStimGTA.asi”**.
4. Kliknij **Zainstaluj / Aktualizuj**, aby zainstalować wtyczkę i bazowy pakiet OStimNG. Aby dodać kolejne pakiety animacji, wklej dowolny link do pakietu na GitHubie lub wybierz lokalne archiwum `.zip` / `.7z` w importerze na górze okna.
5. Uruchom GTA VI. Plik `OStimGTA.ini` zostanie utworzony automatycznie przy pierwszym uruchomieniu.

---

## Domyślne sterowanie (klawiatura 65% — w pełni konfigurowalne w grze)

### Poza sceną
| Klawisz | Działanie |
|---|---|
| `;` — **krótkie naciśnięcie** | Otwórz **Menu startowe** (1P/2P/3P+, Presety obsady, Zapisane postacie, Wygląd, Meble, Ustawienia) |
| `;` — **przytrzymanie ≥ 1,0 s** | Natychmiastowa scena **1P Solo** |

### Aktywna scena
| Klawisz | Działanie |
|---|---|
| `;` | Otwórz / zamknij **Menu sceny** |
| `End` | Natychmiast zakończ scenę |
| `'` | Przełącz **FreeCam** (`Tab` / `O` — FreeFly ↔ Orbit; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` lub `[`/`]` — FOV) |
| `C` | Przełączaj **Reżyser kamery → Pierwszoosobowy POV (dla każdego aktora) → Wył.** (`Tab` / `O` — następne ujęcie / zmiana POV; `[`/`]` lub kółko myszy — FOV) |
| **Kółko myszy** | Przybliżanie / oddalanie kamery |
| `,` / `.` | Zmniejsz / zwiększ prędkość |
| `/` | Otwórz / zamknij **Edytor przesunięcia i pozycji** (przesuwanie wszystkich aktorów naraz lub precyzyjne ustawienie pojedynczego aktora w 6-DOF) |
| `K` | Otwórz / zamknij **Wyszukiwanie scen** (`R` — filtr etapu, `X` — rozwiń sekwencję) |
| `L` | Przełącz **Tryb Auto** |
| `P` | **Pullout / Orgazm** |
| `J` | Przełącz **Tryb Foto (Stop-klatka)** |
| `U` / `Shift+U` | Przełączaj **AutoLight** (`Wył. / Auto / Wł.`) / otwórz **Studio Foto i Oświetlenia** |
| `-` | Pokaż / ukryj HUD |
| `H` | Ukryj / pokaż **cały interfejs OStim** (menu + HUD + podpowiedzi; obsługuje nawigację „w ciemno” przez `↑/↓` + `Enter`) |

Nawigacja w menu: klawisze strzałek, `Enter` — zatwierdź, `Backspace` / `Esc` — wstecz / zamknij.

---

## Lista zmian

> Poniżej wymieniono wyłącznie zmiany z najnowszej wersji pobocznej (`6.0.x`). Pełną listę zmian ze wszystkich wersji znajdziesz w [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (lub na [**mirrorze GitGud Releases**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Poprawka pakowania dla Windows Defender (fałszywy alarm `Trojan:Script/Wacatac.B!ml`):** Naprawiono kolejność wpisów w archiwum `.zip` wydania w skrypcie `tools/build_portable_installer.py`, tak aby dokumentacja i pliki binarne z katalogu głównego (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) były pakowane przed środowiskiem uruchomieniowym `_installer/` i skryptami `.py`. Wcześniej sortowanie ścieżek bez rozróżniania wielkości liter w systemie Windows umieszczało `_installer/*.py` na bajcie 0 archiwum, wywołując fałszywy alarm ML chmury Windows Defender dla archiwów skryptowych (`Trojan:Script/Wacatac.B!ml`) na pliku `OStimGTA_v6.0.0.zip`. Zweryfikowano jako czyste (0 zagrożeń) na czystej maszynie wirtualnej Windows 11 Hyper-V z aktywną chmurą MAPS w profilach `Default`, `HighPlus` i `ZeroTolerance`.
- **Katalog pakietów instalatora — wyraźna zgoda autorów (`NCK30`):** Dodano dedykowaną sekcję **„Wyraźna zgoda autorów”** zaraz po sekcji otwartych licencji w `OStimGTA_Installer` (zlokalizowaną na wszystkie 13 języków, z przyciskiem bezpośredniego kopiowania linku do instalacji) oraz w `NOTICE.md`, prezentującą **NCK30's Animations (Adapted)** (port: `tetherball88`).
- **Uwaga:** Plik `OStimGTA_Installer.exe` nie zmienił się od wersji v5.7.0 (ten sam natywny stub z białej listy WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **Natywna aplikacja smartfonowa GTA VI, Kontakty, AI towarzysza i natychmiastowe zaproszenie:** Dodano natywną aplikację w smartfonie GTA VI z własną markową ikoną ładowaną w locie (hook RDS5), trwałą listę kontaktów (`OStimGTA/contacts.ini`), kontekstowe akcje przywołania/odprawienia towarzysza, AI towarzysza podążające za graczem na miejsce sceny oraz natywną podpowiedź natychmiastowego zaproszenia `HUD::_UI_PROMPT_*` w menu skupienia na NPC po przytrzymaniu `RMB/LT` (`showInstantInvitePrompt`, `instantInvitePromptAction`).
- **Przebudowa nakładki 2D UI/UX i nowe logo:** Zreorganizowano nakładkę w grze w panele z zakładkami (Ustawienia, Wygląd, Aktorzy, Garderoba, Płyny, Wyrównanie, Sekwencje) o spójnej metryce wizualnej, 3-stanowe podpowiedzi klawiszy (`showKeyHints`: Wył. / Kompaktowe / Pełne), aktywne znaczniki stref płynów na żywo, natywny fallback powiadomień przy zamkniętej nakładce, nowe logo OStimGTA w nakładce i instalatorze oraz poprawkę `NtUserGetAsyncKeyState`, dzięki której przytrzymanie przewijania w menu i klawisze modyfikujące działają niezawodnie w FreeCam.
- **Pełna lokalizacja na 13 języków (w tym turecki / `Türkçe`) w interfejsie gry i instalatorze:** Dodano pełne wsparcie dla języka **tureckiego (`Türkçe`)** w interfejsie gry (wszystkie 760 ciągów tekstowych), instalatorze (`launcher_i18n.py`), Linux PengVIn (`LANG=tr*`) oraz [`README.tr.md`](README.tr.md) (przeniesione i rozszerzone z PR społeczności #19 autorstwa `bugycugy`), a także rozwijaną listę 13 języków w instalatorze z automatycznym wykrywaniem języka systemu.
- **Kontakt IK nowej generacji, dwukierunkowy elastyczny chwyt penisa i dopasowanie tkanek miękkich:** Dodano uniwersalne pole odległości SDF ciała uwzględniające morfy, ustabilizowaną czasowo kinematykę odwrotną (IK) kontaktu dłoni, dwukierunkową elastyczną fizykę chwytu penisa, dopasowanie tkanek miękkich w miejscu kontaktu, solver IK trzonu i bruzdy między piersiami do scen boobjob, kontrolę luzu bieguna kolan, automatyczne rozsuwanie kolizji tułowia oraz korektę ekstremalnych osiowych skręceń szyi w klipach przekonwertowanych ze Skyrim/OStim.
- **Ulepszenia fizjologii, płynów i higieny (Contact AO, mycie pod prysznicem i przy umywalce, jaśniejsze strumienie i fallback PengVIn):** Dodano przebieg D3D12 Contact Ambient Occlusion, dopracowane shadery OCum/OSweat, poprawkę wycinania na ustach w scenach oralnych, jaśniejsze i bielsze balistyczne strumienie płynów w ciemnych wnętrzach, mycie wewnątrz budynków pod prysznicem i przy umywalce („Odśwież się” — zmywa OCum, pot i rumieńce) oraz natywny fallback bez D3D12 na Linuksie/PengVIn z efektami PTFX OCum/OSweat + `SET_PED_SWEAT` (`renderer=d3d12|ptfx-fallback`).
- **AutoLight w 60 FPS na każdą klatkę:** AutoLight emituje teraz światło w pełnych 60 FPS poprzez hook kamery wywoływany w każdej klatce z wygładzaniem czasowym.
- **Przebudowa obsługi padów (DualSense/DS4 HID, blokowanie GameInput, Szybkie wyrównanie i poprawka pada na PengVIn):** Dodano natywne wsparcie HID `winmm` dla DualSense / DualShock 4, opcjonalne blokowanie wejścia GameInput w menu (`gamepadBlockGameInMenu`), opcję `gamepadMenuChord=OFF`, dopracowane Szybkie wyrównanie (`Toggle LB+R3` reagujące po puszczeniu bez zacinania się; `Hold LB` = `LB+RB+LT/RT`) oraz poprawkę blokowania kontrolera Xbox na Linuksie/PengVIn.
- **Trwałe morfy, zgodność z Garderobą / Modmee oraz poprawki rozbierania i konfiguracji:** Nadpisania morfów ciała są teraz zapisywane trwale per `modelKey` w `saved_characters.ini`, stany noszenia ubrań spoza bazy są zachowywane podczas rozbierania i ponownego ubierania, naprawiono prześwitującą marynarkę oraz bezwarunkowe zdejmowanie męskiej anatomii przy ubieraniu, zdeduplikowano zapisane kategorie ubrań dla zgodności z Modmee i niestandardowymi strojami oraz wzmocniono parser `OStimGTA.ini` (komentarze w linii `;`/`#`, pierwszeństwo sekcji `[Undressing]`, ścieżka `.vise-hot`, wpis `Config:` w logu startowym).
- **Importer Virt-A-Mate (`.var`), automatyczna nakładka VISE i PengVIn Mod Browser (PR #16):** Dodano dekodowanie kompaktowego formatu szesnastkowego AcidBubbles Timeline `SerializeMode=2`, automatyczne wnioskowanie płci aktora VaM, zachowywanie ruchów bioder / zapisywalnych póz / relacji parent między atomami / wielowarstwowych klipów `.vap`, automatyczne ustawianie `enable_overlay = true` w `vise.ini` przy instalacji w `plugins/` VISE, buforowanie rozpakowanych lokalnych pakietów oraz pakowanie wydań pod PengVIn Mod Browser.
- **Uwaga:** Plik `OStimGTA_Installer.exe` nie zmienił się od wersji v5.7.0 (ten sam natywny stub z białej listy WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## Zewnętrzne API integracji (warstwa zgodności modów)

OStimGTA zawiera wersjonowane, wyłącznie nagłówkowe **C ABI (`sdk/ostim_external_api.h`)**, zaprojektowane jako otwarty standard integracji dla zewnętrznych modów do GTA VI (**VISF**, **Intimacy**, **Adult Enterprise**, wtyczek romansowych/kryminalnych/ekonomicznych oraz mostów towarzyszących):

- Brak zależności na etapie linkowania (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` w systemie Windows / `dlsym` na Linuksie PengVIn).
- Negocjacja możliwości w czasie rzeczywistym (`GetCapabilities()`), katalog scen i zapytania o bieżący stan, asynchroniczne subskrypcje zdarzeń (`scene.*`, `actor.*`, `environment.*`) oraz jawne **nadpisywanie kotwic mebli i pozycjonowania** (`OSTIM_CAP_SCENE_ANCHOR` — współrzędne świata, kierunek, wysokość powierzchni, opcjonalny uchwyt encji oraz nadpisanie autowykrywania zachowywane między przejściami).
- Pełna specyfikacja i przykłady mostów C++: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Społeczność, współtworzenie i wsparcie

- **Oficjalny mirror (kod i wydania):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Potrzebujesz pomocy lub szukasz oficjalnych stron moda?** Zobacz [SUPPORT.md](SUPPORT.md).
- **Chcesz dodać kod, poprawki lub tłumaczenia?** Zobacz [CONTRIBUTING.md](CONTRIBUTING.md).
- **Zgłaszanie luki bezpieczeństwa:** zobacz [SECURITY.md](SECURITY.md).
- **Zasady społeczności:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Licencja i podziękowania

OStimGTA jest udostępniany na licencji **GNU General Public License v3.0** ([LICENSE](LICENSE)).  
Pełną listę licencji zewnętrznych i podziękowań znajdziesz w [NOTICE.md](NOTICE.md):
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Pakiety animacji na otwartych licencjach: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) oraz **Sole Purpose** (`CallMeMoon`).
- Za wyraźną zgodą autorów (nie dołączone do archiwum, opcjonalny import lokalny): **NCK30** (port OStim Standalone: `tetherball88`).
- Animacje podglądowe/prezentacyjne (nie dołączone do archiwum, opcjonalny import lokalny): **FlufyFox**, **Mitos** oraz **Mike24** (porty: `Foamimi`).
