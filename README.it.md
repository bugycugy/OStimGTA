<div align="center">

# OStimGTA

**Framework di animazioni e scene OStim Standalone per Grand Theft Auto VI (`1.0.2.1`)**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · 🇮🇹 **Italiano** · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#requisiti)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** è un plugin nativo per **Grand Theft Auto VI (build Xbox Series `1.0.2.1` su VODKA / Larp / VIctory / Darner, oltre a Linux PengVIn)** che porta il framework di animazioni **OStim Standalone** in GTA VI — completo di animazioni dei personaggi in tempo reale, contatto corporeo naturale, fisica dei tessuti molli e procedurale, effetti fisiologici, Modalità Foto e Illuminazione da Studio, espressioni facciali realistiche, audio 3D, svestizione graduale e personalizzazione anatomica, attori salvati, Regia Cinematografica / POV / FreeCam e un'interfaccia di gioco completa in 13 lingue.

> [!IMPORTANT]
> **Mod riservata a un pubblico adulto (18+).** Minori, animali e NPC morti vengono esclusi automaticamente da tutte le scene.  
> **Distribuzione pulita:** nessun pacchetto di animazioni è incluso nell'archivio. L'installer incluso `OStimGTA_Installer.exe` configura automaticamente la base OStimNG a licenza aperta e ti permette di importare qualsiasi pacchetto di animazioni OStim Standalone da un link GitHub o da un archivio locale `.zip` / `.7z`.

---

> [!TIP]
> **Vuoi contribuire allo sviluppo di OStimGTA? Non servono competenze di programmazione!**  
> Anche senza esperienza di programmazione, puoi contribuire con nuove funzionalità e correzioni usando semplicemente un abbonamento a un agente AI di sviluppo (**Claude Code**, **Codex**, **Antigravity**, **Cursor**, ecc.). Ti basta dare al tuo agente il link di questo repository e descrivere cosa vuoi aggiungere o correggere: potrà clonarlo da solo. Il repository include già le istruzioni per gli agenti ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), la guida agli interni del motore ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), le skill di flusso di lavoro end-to-end (`.claude/skills/`) e i test automatici in gioco tramite `vodka-mcp` ([`.mcp.json`](.mcp.json)), così l'agente può progettare, implementare, compilare e testare tutto in autonomia — ti basterà inviare i risultati come **Pull Request**!  
> **Cerchi idee per nuove funzionalità da sviluppare?** Esplora il [**Catalogo delle idee per funzionalità**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=it) interattivo in 13 lingue (disponibile anche offline in [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **La priorità per le PR sul nucleo va alle meccaniche direttamente legate alle scene** (controllo scena, fisica/IK, fisiologia, abbigliamento/oggetti di scena, mobili/veicoli, audio/espressioni facciali, telecamera/Modalità Foto e UI/UX di scena); sistemi più ampi di mondo/economia/crimine hanno priorità inferiore per il plugin principale e si adattano meglio come mod complementari separate tramite [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Funzionalità

- **Scene 1P, 2P e 3P+ con importatore universale di pacchetti:** supporta la libreria di scene base OStimNG e qualsiasi pacchetto di animazioni OStim Standalone aggiunto tramite link GitHub, elenco di Nexus Mods o archivio locale `.zip` / `.7z` — con transizioni, livelli di velocità, Auto-Mode, pullout/climax e rilevamento dei mobili.
- **Contatto naturale e posizionamento dell'intera scena (`/`):** allineamento automatico per baci, stimolazione orale, manuale (anche a due mani) e penetrazione; piedi ben piantati a terra con prevenzione delle compenetrazioni tra gambe; allineamento dei polpastrelli alle superfici; Editor Spostamento e Posizione per l'intera scena (sposta tutti gli attori insieme o regola di fino un singolo attore in 6-DOF); correzioni per la calvizie dei capelli a ciocche e la collisione con il pavimento.
- **Motore fisiologico (`OCum`, `OSweat` / `OBlush`, `OInflation`) e svestizione graduale (VSU):** effetti PTFX di climax verificati per GTA VI 1.0.2.1 e gocciolamenti continui sulla pelle, accumulo di sudore/rossore, rigonfiamento, pulizia con l'acqua e svestizione graduale con riconoscimento della biancheria intima e rivestizione a strati.
- **PPA (Procedural Penis Animations) e fisica corporea 3D:** inerzia molla-smorzatore 3D in tempo reale e gravità relativa per seno, glutei, addome, scroto e flessione spline a 6 segmenti dell'asta — con erezione guidata dall'eccitazione, rilassamento post-orgasmo, accoppiamento in tempo reale degli impatti sui tessuti molli del partner, respirazione procedurale e tremori corporei durante l'orgasmo.
- **Volti espressivi, revisione dell'orgasmo e contatto visivo automatico:** archi espressivi di climax in 3 fasi (picco iniziale → culmine con spasmi ed eventuale eye-roll → rilascio e `Afterglow`), asimmetria facciale organica, respirazione basata sulla resistenza, tracciamento automatico del contatto visivo con il partner, edging (`96%`), rallentatore del climax che preserva la fase dell'animazione e audio 3D direzionale.
- **Modalità Foto (`J`) e Illuminazione da Studio (`U` / `Shift+U`):** fermo immagine istantaneo (Freeze-Frame), avanzamento fotogramma per fotogramma, inclinazione Dutch-angle della telecamera, profondità di campo (DoF), override in tempo reale dell'espressione facciale, AutoLight automatica sensibile alla scena e luci da studio personalizzabili e spostabili.
- **Aspetto, 37 canali di morphing corporeo e personaggi salvati (1:1):** svestizione/rivestizione integrata, 36 morph corporei nativi + sollevamento seno diretto a livello scheletrico (`±200%`), pulizia automatica «Non sporcarsi» (**completamente standalone**), piena compatibilità con **VicePeds (`F3`)** e salvataggio/generazione 1:1 degli NPC.
- **Regia cinematografica, POV in prima persona e FreeCam (`C` / `'`):** 6 archetipi di inquadratura sensibili alla scena con stacchi automatici Orgasm Hero Close-Up, arretramento per collisione con le pareti, oscillazione camera a mano, POV in prima persona ancorato agli occhi con stabilizzazione dell'orizzonte, FreeCam FreeFly/Orbit, zoom con rotellina del mouse e soppressione della telecamera di inattività AFK.
- **Ricerca intelligente delle scene (`K`) e navigazione a UI nascosta (`H`):** ricerca multi-parola in qualsiasi ordine, filtri per fase/pacchetto/categoria (`R`), espansione in linea delle sequenze (`X`), preset del cast, modalità UI compatta e occultamento completo dell'interfaccia (`H`) con transizioni di scena alla cieca tramite `↑/↓` + `Enter`.
- **13 lingue dell'interfaccia e rimappatura tasti in gioco:** inglese, russo, turco, francese, tedesco, italiano, spagnolo, portoghese, polacco, coreano, giapponese, cinese semplificato e cinese tradizionale — rilevata automaticamente da GTA VI o selezionabile in gioco, con impostazioni salvate in `OStimGTA.ini`.
- **Compatibilità multi-loader e con altre mod:** funziona su **ViceHook** (`mods\`), **VISE** (`plugins\`, incluso hot-reload con copia shadow `.vise-hot`) e **Linux PengVIn** (`libostimgta.so`), affiancato a `Kerosene.asi`, `VISF`, `VicePeds` e `BBC Mods`.

---

## Requisiti

- **Grand Theft Auto VI (build Xbox Series `1.0.2.1`)** tramite **VODKA**, **Larp**, **VIctory**, **Darner** o **Linux PengVIn**.
- **Mod Loader (uno dei seguenti):**
  - **VISE** o **ViceHook** (`>= 0.3.2`) — entrambi sono supportati (VISE include già ViceHook).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — installa `OStimGTA.asi` e la cartella `OStimGTA\` nella directory `plugins\` di VISE e assicurati che in `vise.ini` sia impostato `enable_overlay = true` (valore predefinito nelle installazioni pulite di VISE).
  - **PengVIn (Linux)** — compila `libostimgta.so` tramite `./build_pengvin.sh` e copia `dist/pengvin/ostimgta/` + la tua cartella risorse `OStimGTA/` nella directory `mods/` di PengVIn.
- **Standalone:** non è richiesta alcuna mod esterna per anatomia o trainer (come `Kerosene.asi`), e `Kerosene.asi` è comunque compatibile al 100% se installata.

---

## Installazione su Linux / PengVIn (Steam Deck e Linux Desktop)

> [!IMPORTANT]
> **Su Linux/PengVIn sono necessarie due parti:**
> 1. Il **plugin Linux nativo** (`mod.toml` + `libostimgta.so`) da `OStimGTA_PengVIn_v*.zip` (oppure compilato tramite `install_pengvin.sh`), **E**
> 2. La **cartella risorse `OStimGTA/`** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` contiene **solo il binario nativo** — **non** include animazioni né risorse. Importare solo lo zip PengVIn senza creare o copiare la cartella `OStimGTA/` mostrerà `failed to find assets` nel log.

### Opzione A — Installazione automatica All-in-One (Consigliata)
Chiudi il gioco, clona questo repository ed esegui lo script di installazione nativo (richiede `git`, `g++` 11+, `python3` 3.11+, `numpy` e `pillow`):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- Al primo avvio compila `libostimgta.so`, scarica e converte il pacchetto base **OStimNG** a licenza aperta in `OStimGTA/` e installa tutto nella directory `title.mods` di PengVIn letta da `config.toml`. Non servono né l'installer Windows né ViceHook.
- Le esecuzioni successive aggiornano `libostimgta.so` in modo pulito senza sovrascrivere i pacchetti già installati né `OStimGTA.ini`.
- Per percorsi non standard, imposta `PENGVIN_MODS=/path/to/mods` (e opzionalmente `PENGVIN_SDK_INCLUDE=/path/to/include` contenente `pengvin_mod.h`; altrimenti viene usato automaticamente il file incluso `pengvin/include/pengvin_mod.h`).

### Opzione B — Installazione manuale con `OStimGTA_PengVIn_v*.zip` precompilato
1. Scarica **entrambi** i file `OStimGTA_PengVIn_v*.zip` **e** l'archivio principale `OStimGTA_v*.zip` da [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (oppure dal [mirror GitGud](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Estrai `OStimGTA_PengVIn_v*.zip` nella directory `mods/` di PengVIn in modo da avere `<pengvin_mods>/ostimgta/mod.toml` e `<pengvin_mods>/ostimgta/libostimgta.so`.
3. Genera la cartella risorse `OStimGTA/` in uno dei due modi seguenti:
   - **Direttamente su Linux:** estrai `OStimGTA_v*.zip`, esegui `python3 _installer/launcher.py` (oppure `python3 tools/launcher.py` da git; richiede `python3-tk`), imposta `<pengvin_mods>/ostimgta/` come cartella di destinazione, seleziona i pacchetti e clicca **Installa / Aggiorna**.
   - **Tramite Windows / Wine / Steam Deck Desktop:** esegui `OStimGTA_Installer.exe` su Windows (o tramite Wine), poi copia la cartella `OStimGTA/` generata in `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Verifica che la struttura finale delle cartelle sia **esattamente** questa:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # OBBLIGATORIA: animations/, data/, icons/, sounds/, translations/
```

5. Attiva **OStimGTA** in PengVIn se era disabilitato, avvia GTA VI e premi `;` (o `LB+RB` sul controller) per aprire il menu.

## Installazione su Windows

> [!TIP]
> **Videoguida passo-passo per installazione e avvio:** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Aggiornamento dalla v1.5.x:** i vecchi installer non sono più supportati — scarica l'archivio dell'ultima release ed esegui il nuovo `OStimGTA_Installer.exe` (realizzato con uno stub nativo pulito + Python PSF firmato, senza PyInstaller/UPX). Clicca **Installa / Aggiorna** per aggiornare `OStimGTA.asi` e generare automaticamente i dati di contatto per i pacchetti già installati **senza perderli né doverli riscaricare**.

1. Scarica ed estrai l'archivio dell'ultima release da [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (oppure dal [**mirror GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Avvia **`OStimGTA_Installer.exe`**.
3. Conferma la cartella di destinazione — per **ViceHook** scegli `mods\` (di solito `%LOCALAPPDATA%\VODKA\mods`), oppure per **VISE** scegli la cartella `plugins\` del tuo runner — e lascia selezionata l'opzione **"Installa / aggiorna OStimGTA.asi"**.
4. Clicca **Installa / Aggiorna** per installare il plugin e il pacchetto base OStimNG. Per aggiungere altri pacchetti di animazioni, incolla un link GitHub di un pacchetto o scegli un archivio locale `.zip` / `.7z` nell'importatore in cima alla finestra.
5. Avvia GTA VI. `OStimGTA.ini` viene creato automaticamente al primo avvio.

---

## Comandi predefiniti (Tastiera 65% — Completamente rimappabili in gioco)

### Fuori scena
| Tasto | Azione |
|---|---|
| `;` — **Pressione breve** | Apre il **Menu iniziale** (1P/2P/3P+, Preset del cast, Personaggi salvati, Aspetto, Mobili, Impostazioni) |
| `;` — **Tieni premuto ≥ 1,0 s** | Avvia subito una scena **1P Solo** |

### Scena attiva
| Tasto | Azione |
|---|---|
| `;` | Mostra / nasconde il **Menu di scena** |
| `End` | Termina immediatamente la scena |
| `'` | Attiva / disattiva **FreeCam** (`Tab` / `O` — FreeFly ↔ Orbit; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` o `[`/`]` — FOV) |
| `C` | Alterna **Regia cinematografica → POV in prima persona (per attore) → Off** (`Tab` / `O` — stacco successivo / cambia POV; `[`/`]` o rotellina — FOV) |
| **Rotellina del mouse** | Avvicina / allontana lo zoom della telecamera |
| `,` / `.` | Riduci / aumenta la velocità |
| `/` | Apre / chiude l'**Editor Spostamento e Posizione** (spostamento globale di tutti gli attori o regolazione fine 6-DOF di un singolo attore) |
| `K` | Apre / chiude la **Ricerca scene** (`R` — filtro fase, `X` — espandi sequenza) |
| `L` | Attiva / disattiva **Auto-Mode** |
| `P` | **Pullout / Climax** |
| `J` | Attiva / disattiva la **Modalità Foto Freeze-Frame** |
| `U` / `Shift+U` | Cicla **AutoLight** (`Off / Auto / On`) / apre **Studio Foto e Luci** |
| `-` | Mostra / nasconde l'HUD |
| `H` | Nasconde / mostra **tutta l'UI di OStim** (menu + HUD + suggerimenti; supporta navigazione alla cieca con `↑/↓` + `Enter`) |

Navigazione nei menu: tasti freccia, `Enter` — conferma, `Backspace` / `Esc` — indietro / chiudi.

---

## Registro delle modifiche

> Di seguito sono elencate solo le modifiche dell'ultima versione minore (`6.0.x`). Per il registro completo di tutte le versioni, consulta [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (oppure il [**mirror GitGud Releases**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Correzione pacchettizzazione per Windows Defender (falso positivo `Trojan:Script/Wacatac.B!ml`):** corretto l'ordine delle voci nell'archivio `.zip` di release in `tools/build_portable_installer.py` in modo che la documentazione e i binari principali (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) siano compressi prima del runtime `_installer/` e degli script `.py`. In precedenza l'ordinamento case-insensitive dei percorsi di Windows collocava `_installer/*.py` all'offset di byte 0 dell'archivio, attivando il falso positivo ML di Windows Defender Cloud per gli archivi di script (`Trojan:Script/Wacatac.B!ml`) su `OStimGTA_v6.0.0.zip`. Verificato pulito (0 minacce) in una VM Hyper-V Windows 11 standard con MAPS cloud attivo sui livelli `Default`, `HighPlus` e `ZeroTolerance`.
- **Elenco pacchetti dell'installer — Autorizzati esplicitamente dagli autori (`NCK30`):** aggiunta una sezione dedicata **"Autorizzati esplicitamente dagli autori"** subito dopo le Licenze aperte in `OStimGTA_Installer` (localizzata in tutte le 13 lingue, con pulsante di copia rapida del link di installazione) e in `NOTICE.md`, con **NCK30's Animations (Adapted)** (porting di `tetherball88`).
- **Nota:** `OStimGTA_Installer.exe` è invariato rispetto alla v5.7.0 (stesso stub nativo in whitelist WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **App nativa Smartphone GTA VI, Contatti, IA Compagni e prompt di invito istantaneo:** aggiunta un'app nativa sullo smartphone di GTA VI con icona personalizzata caricata a runtime (hook RDS5), rubrica contatti persistente (`OStimGTA/contacts.ini`), azioni contestuali Chiama/Congeda per i compagni, IA Compagno che ti segue fino al luogo della scena e un prompt nativo `HUD::_UI_PROMPT_*` di invito istantaneo nel menu di focus NPC RMB/LT (`showInstantInvitePrompt`, `instantInvitePromptAction`).
- **Rinnovamento UI/UX dell'overlay 2D e nuovo logo:** riorganizzato l'overlay in gioco in pannelli a schede (Impostazioni, Aspetto, Attori, Guardaroba, Fluidi, Allineamento, Sequenze) con metriche visive unificate, suggerimenti tasti a 3 stati (`showKeyHints`: Off / Compatto / Completo), badge in tempo reale per le zone con fluidi attivi, notifiche native di fallback a overlay chiuso, nuovo logo OStimGTA su overlay e installer e correzione di `NtUserGetAsyncKeyState` affinché lo scorrimento continuo nei menu e i tasti modificatori funzionino in modo affidabile in FreeCam.
- **Localizzazione completa in 13 lingue (incluso turco / `Türkçe`) nell'UI di gioco e nell'installer:** aggiunto il supporto completo al **turco (`Türkçe`)** nell'interfaccia di gioco (tutte le 760 stringhe), nell'installer (`launcher_i18n.py`), su Linux PengVIn (`LANG=tr*`) e in [`README.tr.md`](README.tr.md) (portato ed esteso dalla PR della community #19 di `bugycugy`), oltre a un menu a tendina a 13 lingue nell'installer con rilevamento automatico della lingua del sistema operativo.
- **Contact IK di nuova generazione, presa elastica bidirezionale e conformazione dei tessuti molli:** aggiunti SDF corporeo universale consapevole dei morph, Contact IK delle mani stabilizzato temporalmente, fisica elastica bidirezionale della presa sul pene, conformazione al contatto dei tessuti molli, solver shaft IK e del solco mammario per boobjob, spazio libero per il polo del ginocchio, auto-separazione di sicurezza del tronco e correzione delle torsioni assiali estreme del collo per le clip Skyrim/OStim riadattate.
- **Miglioramenti a fisiologia, fluidi e igiene (Contact AO, lavaggio doccia/lavandino, getti più visibili e fallback PengVIn):** aggiunto pass D3D12 di Contact Ambient Occlusion, shader OCum/OSweat perfezionati, correzione del ritaglio delle labbra nelle scene orali, getti balistici di fluido più luminosi e bianchi negli interni scuri, lavaggio al chiuso con doccia e lavandino («Rinfrescati», rimuove fluidi, sudore e rossore) e fallback nativo Linux/PengVIn non-D3D12 per OCum/OSweat tramite PTFX + `SET_PED_SWEAT` (`renderer=d3d12|ptfx-fallback`).
- **AutoLight a 60 FPS per fotogramma:** AutoLight ora aggiorna la luce a 60 FPS completi tramite l'hook per-frame della telecamera con smussamento temporale.
- **Rinnovamento Gamepad (HID DualSense/DS4, soppressione GameInput, Quick-Align e fix controller PengVIn):** aggiunto supporto HID nativo `winmm` per DualSense / DualShock 4, soppressione opzionale di GameInput nei menu (`gamepadBlockGameInMenu`), `gamepadMenuChord=OFF`, Quick-Align perfezionato (`Toggle LB+R3` con attivazione al rilascio senza blocchi; `Hold LB` = `LB+RB+LT/RT`) e risolto il blocco del controller Xbox su Linux/PengVIn.
- **Morph persistenti, compatibilità Guardaroba / Modmee e correzioni a svestizione/configurazione:** le modifiche ai morph corporei ora vengono salvate per `modelKey` in `saved_characters.ini`, gli stati dei capi non di base vengono preservati tra svestizione e rivestizione, risolti la giacca trasparente e la rimozione forzata dell'anatomia maschile alla rivestizione, deduplicate le categorie di capi salvati per compatibilità con Modmee/abiti personalizzati e reso più robusto il parser di `OStimGTA.ini` (commenti inline `;`/`#`, precedenza di `[Undressing]`, percorso `.vise-hot`, log `Config:` all'avvio).
- **Importatore Virt-A-Mate (`.var`), Auto-Overlay VISE e PengVIn Mod Browser (PR #16):** aggiunti decodifica esadecimale compatta AcidBubbles Timeline `SerializeMode=2`, inferenza automatica del genere degli attori VaM, conservazione di spinte pelviche / pose memorizzabili / parent cross-atom / clip `.vap` multistrato, attivazione automatica di `enable_overlay = true` in `vise.ini` per installazioni VISE in `plugins/`, cache locale delle estrazioni dei pacchetti e pacchettizzazione release per PengVIn Mod Browser.
- **Nota:** `OStimGTA_Installer.exe` è invariato rispetto alla v5.7.0 (stesso stub nativo in whitelist WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## API di integrazione esterna (livello di compatibilità mod)

OStimGTA include una **C ABI (`sdk/ostim_external_api.h`)** versionata header-only progettata come standard di integrazione aperto per mod di terze parti per GTA VI (**VISF**, **Intimacy**, **Adult Enterprise**, plugin di romance/crimine/economia e bridge complementari):

- Zero dipendenze a tempo di linking (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` su Windows / `dlsym` su Linux PengVIn).
- Negoziazione delle capacità a runtime (`GetCapabilities()`), catalogo scene e interrogazione dello stato in tempo reale, sottoscrizioni asincrone agli eventi (`scene.*`, `actor.*`, `environment.*`) e **override espliciti degli ancoraggi per mobili e posizionamento** (`OSTIM_CAP_SCENE_ANCHOR` — coordinate nel mondo, orientamento, altezza della superficie, handle opzionale dell'entità e override del rilevamento automatico conservato attraverso le transizioni).
- Specifiche complete ed esempi di bridge C++: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Community, contributi e supporto

- **Mirror ufficiale (codice e release):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Hai bisogno di aiuto o cerchi le pagine ufficiali della mod?** Consulta [SUPPORT.md](SUPPORT.md).
- **Vuoi contribuire con codice, correzioni o traduzioni?** Consulta [CONTRIBUTING.md](CONTRIBUTING.md).
- **Segnalazione di un problema di sicurezza:** consulta [SECURITY.md](SECURITY.md).
- **Standard della community:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Licenza e crediti

OStimGTA è rilasciato sotto licenza **GNU General Public License v3.0** ([LICENSE](LICENSE)).  
Consulta [NOTICE.md](NOTICE.md) per tutte le licenze e i crediti di terze parti:
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Pacchetti di animazioni a licenza aperta: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) e **Sole Purpose** (`CallMeMoon`).
- Autorizzati esplicitamente dagli autori (non inclusi, importazione locale opzionale): **NCK30** (porting OStim Standalone di `tetherball88`).
- Animazioni di anteprima/showcase (non incluse, importazione locale opzionale): **FlufyFox**, **Mitos** e **Mike24** (porting di `Foamimi`).
