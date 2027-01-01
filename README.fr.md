<div align="center">

# OStimGTA

**Framework d'animations et de scènes OStim Standalone pour Grand Theft Auto VI (`1.0.2.1`)**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · 🇫🇷 **Français** · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#configuration-requise)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** est un plugin natif pour **Grand Theft Auto VI (build Xbox Series `1.0.2.1` sous VODKA / Larp / VIctory / Darner, ainsi que Linux PengVIn)** qui intègre le framework d'animations **OStim Standalone** dans GTA VI — avec animations de personnages en temps réel, contact corporel naturel, physique des tissus mous et procédurale, effets physiologiques, Mode Photo et éclairage de studio, visages expressifs, audio 3D, déshabillage progressif et personnalisation anatomique, acteurs sauvegardés, Réalisateur cinématique / POV / FreeCam, ainsi qu'une interface complète en jeu disponible en 13 langues.

> [!IMPORTANT]
> **Modification strictement réservée aux adultes (18+).** Les mineurs, les animaux et les PNJ décédés sont automatiquement exclus de toutes les scènes.  
> **Distribution propre :** aucun pack d'animations n'est inclus dans l'archive. L'installateur `OStimGTA_Installer.exe` fourni configure automatiquement la base sous licence ouverte OStimNG et vous permet d'importer n'importe quel pack d'animations OStim Standalone depuis un lien GitHub ou une archive locale `.zip` / `.7z`.

---

> [!TIP]
> **Envie d'aider au développement d'OStimGTA ? Aucune compétence en programmation requise !**  
> Même sans expérience en développement, vous pouvez contribuer à de nouvelles fonctionnalités et corrections simplement à l'aide d'un abonnement à un agent de codage IA (**Claude Code**, **Codex**, **Antigravity**, **Cursor**, etc.). Donnez simplement à votre agent le lien vers ce dépôt et décrivez ce que vous souhaitez ajouter ou corriger — il peut le cloner lui-même. Le dépôt inclut déjà les instructions pour agents ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), la documentation interne du moteur ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), des workflows complets (`.claude/skills/`) et des tests automatisés en jeu via `vodka-mcp` ([`.mcp.json`](.mcp.json)) afin que l'agent puisse tout concevoir, implémenter, compiler et tester de manière autonome — il vous suffit ensuite de soumettre le résultat sous forme de **Pull Request** !  
> **À la recherche d'idées de fonctionnalités à développer ?** Parcourez le [**Catalogue d'idées de fonctionnalités**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=fr) interactif en 13 langues (également disponible hors ligne dans [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **La priorité pour les PR du plugin principal va aux mécaniques directement liées aux scènes** (contrôle de scène, physique/IK, physiologie, vêtements/accessoires, mobilier/véhicules, audio/expressions faciales, caméra/Mode Photo et UI/UX de scène) ; les systèmes plus généraux liés au monde, à l'économie ou à la criminalité sont moins prioritaires pour le cœur du plugin et s'intègrent mieux en tant que mods compagnons distincts via [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Fonctionnalités

- **Scènes 1P, 2P et 3P+ avec importateur universel de packs :** prend en charge la bibliothèque de scènes de base OStimNG ainsi que tout pack d'animations OStim Standalone ajouté via un lien GitHub, un répertoire Nexus Mods ou une archive locale `.zip` / `.7z` — avec transitions, paliers de vitesse, Mode Auto, retrait/orgasme et détection de mobilier.
- **Contact naturel et positionnement global de la scène (`/`) :** alignement automatique pour les baisers, les scènes orales, manuelles (y compris à deux mains) et la pénétration ; pieds ancrés au sol avec évitement des collisions de jambes ; alignement des doigts sur les surfaces ; Éditeur de déplacement et de position globale de scène (déplacer tous les acteurs ensemble ou ajuster précisément un seul acteur sur 6 degrés de liberté) ; et corrections de calvitie sur les cheveux à mèches ainsi que des collisions avec le sol.
- **Moteur physiologique (`OCum`, `OSweat` / `OBlush`, `OInflation`) et déshabillage progressif (VSU) :** effets PTFX d'orgasme vérifiés sur GTA VI 1.0.2.1 et ruissellements en boucle sur la peau, accumulation de sueur et de rougeur, gonflement, nettoyage au contact de l'eau, et déshabillage progressif tenant compte des sous-vêtements avec rhabillage par couches.
- **PPA (animations procédurales du pénis) et physique corporelle 3D :** inertie 3D à ressort-amortisseur et gravité relative en temps réel pour la poitrine, les fessiers, le ventre, le scrotum et la flexion par spline à 6 segments de la verge — avec érection guidée par l'excitation, relâchement post-orgasmique, couplage en direct des impacts de poussée sur les tissus mous du partenaire, respiration procédurale et tremblements corporels lors de l'orgasme.
- **Visages expressifs, refonte de l'orgasme et contact visuel automatique :** arcs d'expressions d'orgasme en 3 phases (montée soudaine → pic spasmodique avec révulsion oculaire optionnelle → relâchement et `Afterglow`), asymétrie faciale organique, respiration pilotée par l'endurance, suivi automatique du contact visuel avec le partenaire, maintien à la limite (`96%`), ralenti d'orgasme préservant la phase, et audio 3D directionnel.
- **Mode Photo (`J`) et éclairage de studio (`U` / `Shift+U`) :** arrêt sur image instantané, avance image par image, inclinaison de la caméra (angle hollandais), profondeur de champ (DoF), forçage d'expression faciale en direct, AutoLight automatique adapté à la scène et projecteurs de studio déplaçables personnalisés.
- **Apparence, morphs corporels sur 37 canaux et personnages sauvegardés (1:1) :** déshabillage/rhabillage intégré, 36 morphs corporels natifs + rehaussement de poitrine direct au niveau de l'os (`±200%`), nettoyage automatique « Ne pas se salir » (**entièrement autonome**), compatibilité totale avec **VicePeds (`F3`)** et sauvegarde/apparition de PNJ à l'identique (1:1).
- **Réalisateur cinématique, vue POV à la première personne et FreeCam (`C` / `'`) :** 6 archétypes de plans adaptés à la scène avec gros plans automatiques d'orgasme (Hero Close-Up), recul anti-collision murale, balancement caméra à l'épaule, vue POV à la première personne ancrée aux yeux avec stabilisation d'horizon, FreeCam en mode vol libre / orbite, zoom à la molette de la souris et suppression de la caméra d'inactivité AFK.
- **Recherche intelligente de scènes (`K`) et navigation à l'aveugle interface masquée (`H`) :** recherche multi-mots dans n'importe quel ordre, filtres par étape/pack/catégorie (`R`), dépliage en ligne des séquences (`X`), préréglages de casting, mode d'interface compacte et masquage complet de l'interface (`H`) avec transitions de scènes à l'aveugle via `↑/↓` + `Enter`.
- **Interface en 13 langues et réattribution des touches en jeu :** anglais, russe, turc, français, allemand, italien, espagnol, portugais, polonais, coréen, japonais, chinois simplifié et chinois traditionnel — langue détectée automatiquement depuis GTA VI ou sélectionnable en jeu, avec paramètres enregistrés dans `OStimGTA.ini`.
- **Compatibilité multi-chargeurs et multi-mods :** fonctionne avec **ViceHook** (`mods\`), **VISE** (`plugins\`, y compris le rechargement à chaud par copie fantôme `.vise-hot`) et **Linux PengVIn** (`libostimgta.so`), ainsi qu'aux côtés de `Kerosene.asi`, `VISF`, `VicePeds` et `BBC Mods`.

---

## Configuration requise

- **Grand Theft Auto VI (build Xbox Series `1.0.2.1`)** via **VODKA**, **Larp**, **VIctory**, **Darner** ou **Linux PengVIn**.
- **Chargeur de mods (l'un des suivants) :**
  - **VISE** ou **ViceHook** (`>= 0.3.2`) — l'un ou l'autre fonctionne (VISE inclut déjà ViceHook).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — installez `OStimGTA.asi` et le dossier `OStimGTA\` dans le répertoire `plugins\` de VISE et assurez-vous que `enable_overlay = true` est défini dans `vise.ini` (activé par défaut lors d'une installation neuve de VISE).
  - **PengVIn (Linux)** — compilez `libostimgta.so` via `./build_pengvin.sh` et copiez `dist/pengvin/ostimgta/` ainsi que votre dossier de ressources `OStimGTA/` dans le répertoire `mods/` de PengVIn.
- **Autonome :** aucun mod externe d'anatomie ou trainer (comme `Kerosene.asi`) n'est requis (et `Kerosene.asi` est compatible à 100 % s'il est installé).

---

## Installation sous Linux / PengVIn (Steam Deck et Linux de bureau)

> [!IMPORTANT]
> **Deux éléments sont requis sous Linux/PengVIn :**
> 1. Le **plugin Linux natif** (`mod.toml` + `libostimgta.so`) issu de `OStimGTA_PengVIn_v*.zip` (ou compilé via `install_pengvin.sh`), **ET**
> 2. Le **dossier de ressources `OStimGTA/`** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` contient **uniquement le binaire natif** — il n'inclut **pas** les animations ni les ressources. Si vous importez uniquement l'archive zip PengVIn sans créer ou copier le dossier `OStimGTA/`, le journal affichera `failed to find assets`.

### Option A — Installation automatique tout-en-un (recommandée)
Fermez le jeu, clonez ce dépôt et lancez le script d'installation natif (nécessite `git`, `g++` 11+, `python3` 3.11+, `numpy` et `pillow`) :
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- Lors de la première exécution, le script compile `libostimgta.so`, télécharge et convertit le pack de base sous licence ouverte **OStimNG** dans `OStimGTA/`, et installe le tout dans le répertoire `title.mods` de PengVIn défini dans `config.toml`. Aucun installateur Windows ni ViceHook n'est nécessaire.
- Les exécutions suivantes mettent à jour `libostimgta.so` proprement sans écraser vos packs installés ni `OStimGTA.ini`.
- Pour des chemins non standard, définissez `PENGVIN_MODS=/path/to/mods` (et éventuellement `PENGVIN_SDK_INCLUDE=/path/to/include` contenant `pengvin_mod.h` ; sinon le fichier inclus `pengvin/include/pengvin_mod.h` est utilisé automatiquement).

### Option B — Installation manuelle avec l'archive précompilée `OStimGTA_PengVIn_v*.zip`
1. Téléchargez **à la fois** `OStimGTA_PengVIn_v*.zip` **et** l'archive principale `OStimGTA_v*.zip` depuis [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (ou depuis le [miroir GitGud](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Extrayez `OStimGTA_PengVIn_v*.zip` dans votre répertoire `mods/` de PengVIn afin d'obtenir `<pengvin_mods>/ostimgta/mod.toml` et `<pengvin_mods>/ostimgta/libostimgta.so`.
3. Générez le dossier de ressources `OStimGTA/` de l'une des deux manières suivantes :
   - **Directement sous Linux :** extrayez `OStimGTA_v*.zip`, lancez `python3 _installer/launcher.py` (ou `python3 tools/launcher.py` depuis git ; nécessite `python3-tk`), pointez le dossier cible vers `<pengvin_mods>/ostimgta/`, sélectionnez vos packs et cliquez sur **Installer / Mettre à jour**.
   - **Via Windows / Wine / mode Bureau du Steam Deck :** lancez `OStimGTA_Installer.exe` sous Windows (ou sous Wine), puis copiez le dossier `OStimGTA/` généré dans `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Vérifiez que votre arborescence finale correspond **exactement** à ceci :

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # REQUIS : animations/, data/, icons/, sounds/, translations/
```

5. Activez **OStimGTA** dans PengVIn s'il était désactivé, lancez GTA VI et appuyez brièvement sur `;` (ou `LB+RB` à la manette) pour ouvrir le menu.

## Installation sous Windows

> [!TIP]
> **Guide vidéo étape par étape d'installation et de lancement :** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Mise à niveau depuis la v1.5.x :** les anciens installateurs ne sont plus pris en charge — téléchargez la dernière archive de version et exécutez le nouvel `OStimGTA_Installer.exe` (compilé avec un stub natif propre et Python signé par la PSF, sans PyInstaller/UPX). Cliquez sur **Installer / Mettre à jour** pour mettre à jour `OStimGTA.asi` et générer automatiquement les données de contact pour vos packs déjà installés **sans les perdre ni les retélécharger**.

1. Téléchargez et extrayez la dernière archive de version depuis [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (ou le [**miroir GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Exécutez **`OStimGTA_Installer.exe`**.
3. Confirmez le dossier cible — pour **ViceHook**, choisissez `mods\` (généralement `%LOCALAPPDATA%\VODKA\mods`), ou pour **VISE**, choisissez le dossier `plugins\` de votre lanceur — et laissez **« Installer / mettre à jour OStimGTA.asi »** coché.
4. Cliquez sur **Installer / Mettre à jour** pour installer le plugin et le pack de base OStimNG. Pour ajouter d'autres packs d'animations, collez n'importe quel lien GitHub de pack ou choisissez une archive locale `.zip` / `.7z` dans l'importateur en haut de la fenêtre.
5. Lancez GTA VI. `OStimGTA.ini` est créé automatiquement au premier lancement.

---

## Commandes par défaut (clavier 65 % — entièrement personnalisables en jeu)

### Hors scène (inactif)
| Touche | Action |
|---|---|
| `;` — **Appui bref** | Ouvrir le **Menu principal** (1P/2P/3P+, Préréglages de casting, Personnages sauvegardés, Apparence, Mobilier, Paramètres) |
| `;` — **Maintien ≥ 1,0 s** | Lancer instantanément une scène **1P Solo** |

### Pendant une scène active
| Touche | Action |
|---|---|
| `;` | Ouvrir / fermer le **Menu de scène** |
| `End` | Terminer la scène immédiatement |
| `'` | Activer / désactiver **FreeCam** (`Tab` / `O` — Vol libre ↔ Orbite ; `WASD` / `Space` `E` / `Ctrl` `Q` ; `Z`/`X` ou `[`/`]` — FOV) |
| `C` | Alterner **Réalisateur cinématique → Vue POV 1re personne (par acteur) → Désactivé** (`Tab` / `O` — plan suivant / changer de POV ; `[`/`]` ou molette — FOV) |
| **Molette de la souris** | Zoomer / dézoomer la caméra |
| `,` / `.` | Diminuer / augmenter la vitesse |
| `/` | Ouvrir / fermer l'**Éditeur de déplacement et de position** (déplacement global de tous les acteurs ou réglage fin 6-DOF par acteur) |
| `K` | Ouvrir / fermer la **Recherche de scènes** (`R` — filtre d'étape, `X` — déplier la séquence) |
| `L` | Activer / désactiver le **Mode Auto** |
| `P` | **Retrait / Orgasme** |
| `J` | Activer / désactiver le **Mode Photo (arrêt sur image)** |
| `U` / `Shift+U` | Alterner **AutoLight** (`Off / Auto / On`) / ouvrir le **Studio Photo et Éclairage** |
| `-` | Afficher / masquer le HUD |
| `H` | Masquer / afficher **toute l'interface OStim** (menus + HUD + aides ; prend en charge la navigation à l'aveugle `↑/↓` + `Enter`) |

Navigation dans les menus : touches fléchées, `Enter` — confirmer, `Backspace` / `Esc` — retour / fermer.

---

## Historique des versions

> Seuls les changements de la dernière version mineure (`6.0.x`) sont listés ci-dessous. Pour l'historique complet de toutes les versions, consultez [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (ou le [**miroir GitGud Releases**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Correctif d'empaquetage Windows Defender (faux positif `Trojan:Script/Wacatac.B!ml`) :** correction de l'ordre des entrées dans l'archive `.zip` de version dans `tools/build_portable_installer.py` afin que la documentation et les binaires racine (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) soient empaquetés avant l'environnement d'exécution `_installer/` et les scripts `.py`. Auparavant, le tri de chemins insensible à la casse sous Windows plaçait `_installer/*.py` à l'offset d'octet 0 de l'archive, déclenchant un faux positif ML de Windows Defender Cloud sur les archives contenant des scripts (`Trojan:Script/Wacatac.B!ml`) pour `OStimGTA_v6.0.0.zip`. Vérifié sain (0 menace) sur une VM Hyper-V Windows 11 standard avec le cloud MAPS actif en modes `Default`, `HighPlus` et `ZeroTolerance`.
- **Répertoire de packs de l'installateur — Autorisés explicitement par les auteurs (`NCK30`) :** ajout d'une section dédiée **« Autorisés explicitement par les auteurs »** juste après les licences ouvertes dans `OStimGTA_Installer` (traduite dans les 13 langues, avec bouton de copie directe du lien d'installation) et dans `NOTICE.md`, incluant **NCK30's Animations (Adapted)** (portage par `tetherball88`).
- **Remarque :** `OStimGTA_Installer.exe` est inchangé par rapport à la v5.7.0 (même stub natif approuvé par WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **Application smartphone native de GTA VI, Contacts, IA compagnon et invite d'invitation instantanée :** ajout d'une application smartphone native dans GTA VI dotée d'une icône personnalisée à l'exécution (hook RDS5), de contacts persistants (`OStimGTA/contacts.ini`), d'actions contextuelles Appeler / Renvoyer un compagnon, d'une IA compagnon qui vous suit jusqu'au lieu de la scène, ainsi que d'une invite native `HUD::_UI_PROMPT_*` d'invitation instantanée dans le menu de focus PNJ `RMB/LT` (`showInstantInvitePrompt`, `instantInvitePromptAction`).
- **Refonte UI/UX de l'overlay 2D et nouveau logo :** réorganisation de l'overlay en jeu en panneaux à onglets (Paramètres, Apparence, Acteurs, Garde-robe, Fluides, Alignement, Séquences) avec des métriques visuelles unifiées, aides de touches à 3 états (`showKeyHints` : Désactivé / Compact / Complet), badges de zones de fluides actives en temps réel, notifications natives de secours lorsque l'overlay est fermé, nouveau logo OStimGTA dans l'overlay et l'installateur, et correctif `NtUserGetAsyncKeyState` assurant le bon fonctionnement du défilement par maintien et des touches modificatrices en FreeCam.
- **Localisation complète en 13 langues (dont le turc / `Türkçe`) dans le jeu et l'installateur :** ajout de la prise en charge complète du **turc (`Türkçe`)** dans l'interface en jeu (l'ensemble des 760 chaînes), l'installateur (`launcher_i18n.py`), Linux PengVIn (`LANG=tr*`) et [`README.tr.md`](README.tr.md) (porté et étendu depuis la PR communautaire #19 de `bugycugy`), ainsi qu'un menu déroulant de sélection des 13 langues dans l'installateur avec détection automatique de la langue du système.
- **IK de contact nouvelle génération, prise élastique bidirectionnelle du pénis et conformité des tissus mous :** ajout d'un champ de distance signé (SDF) corporel universel tenant compte des morphs, d'un IK de contact des mains stabilisé temporellement, d'une physique de prise élastique bidirectionnelle du pénis, de la conformité des tissus mous au contact, d'un solveur d'IK de la verge et du sillon inter-mammaire (boobjob), du dégagement des pôles des genoux, de la séparation automatique de dégagement du tronc, et de l'assainissement des torsions axiales extrêmes du cou pour les animations Skyrim/OStim converties.
- **Améliorations de la physiologie, des fluides et de l'hygiène (Contact AO, lavage douche/lavabo, jets plus lumineux et mode de secours PengVIn) :** ajout d'une passe d'occlusion ambiante de contact (Contact AO) en D3D12, shaders OCum/OSweat affinés, correction du découpage oral au niveau des lèvres, jets balistiques plus lumineux et plus blancs dans les intérieurs sombres, lavage en intérieur sous la douche et au lavabo (« Se rafraîchir », éliminant fluides, sueur et rougeur), et mode de secours natif Linux/PengVIn sans D3D12 via PTFX OCum/OSweat + `SET_PED_SWEAT` (`renderer=d3d12|ptfx-fallback`).
- **AutoLight à 60 FPS image par image :** AutoLight émet désormais à 60 FPS complets via le hook de caméra par image avec lissage temporel.
- **Refonte des manettes (DualSense/DS4 HID, suppression GameInput, Quick-Align et correctif manette PengVIn) :** ajout de la prise en charge HID `winmm` native pour DualSense / DualShock 4, suppression optionnelle des entrées GameInput dans les menus (`gamepadBlockGameInMenu`), option `gamepadMenuChord=OFF`, Quick-Align affiné (`Toggle LB+R3` déclenché au relâchement sans blocage ; `Hold LB` = `LB+RB+LT/RT`), et correction du blocage des manettes Xbox sous Linux/PengVIn.
- **Morphs persistants, compatibilité Garde-robe / Modmee et correctifs de déshabillage / configuration :** les remplacements de morphs corporels sont désormais persistés par `modelKey` dans `saved_characters.ini`, les états portés des vêtements hors tenue de base sont préservés lors du déshabillage/rhabillage, correction de la veste de costume transparente et du retrait inconditionnel de l'anatomie masculine au rhabillage, déduplication des catégories de vêtements sauvegardées pour la compatibilité Modmee / vêtements personnalisés, et renforcement du parseur `OStimGTA.ini` (commentaires en ligne `;`/`#`, priorité `[Undressing]`, chemin `.vise-hot`, journal `Config:` au démarrage).
- **Importateur Virt-A-Mate (`.var`), activation automatique de l'overlay VISE et PengVIn Mod Browser (PR #16) :** ajout du décodage hexadécimal compact AcidBubbles Timeline `SerializeMode=2`, inférence automatique du genre des acteurs VaM, préservation des mouvements de bassin / poses enregistrables / parents inter-atomes / clips `.vap` multicouches, activation automatique de `enable_overlay = true` dans `vise.ini` pour les installations VISE `plugins/`, mise en cache des extractions locales de packs, et empaquetage de version pour le PengVIn Mod Browser.
- **Remarque :** `OStimGTA_Installer.exe` est inchangé par rapport à la v5.7.0 (même stub natif approuvé par WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## API d'intégration externe (couche de compatibilité entre mods)

OStimGTA fournit une **ABI C (`sdk/ostim_external_api.h`)** versionnée, uniquement sous forme de fichier d'en-tête, conçue comme un standard d'intégration ouvert pour les mods tiers de GTA VI (**VISF**, **Intimacy**, **Adult Enterprise**, plugins de romance/criminalité/économie et ponts compagnons) :

- Aucune dépendance à l'édition de liens (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` sous Windows / `dlsym` sous Linux PengVIn).
- Négociation dynamique des capacités à l'exécution (`GetCapabilities()`), requêtes du catalogue de scènes et de l'état en direct, abonnements aux événements asynchrones (`scene.*`, `actor.*`, `environment.*`), et **remplacements explicites d'ancrage de mobilier et de positionnement** (`OSTIM_CAP_SCENE_ANCHOR` — coordonnées dans le monde, orientation, hauteur de surface, handle d'entité optionnel et remplacement de la détection automatique conservé entre les transitions).
- Spécification complète et exemples de ponts C++ : [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Communauté, contribution et assistance

- **Miroir officiel (code et versions) :** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Besoin d'aide ou recherche des pages officielles du mod ?** Consultez [SUPPORT.md](SUPPORT.md).
- **Envie de contribuer au code, aux correctifs ou aux traductions ?** Consultez [CONTRIBUTING.md](CONTRIBUTING.md).
- **Signaler un problème de sécurité ?** Consultez [SECURITY.md](SECURITY.md).
- **Règles de la communauté :** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Licence et crédits

OStimGTA est publié sous licence **GNU General Public License v3.0** ([LICENSE](LICENSE)).  
Consultez [NOTICE.md](NOTICE.md) pour la liste complète des licences tierces et des crédits :
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Packs d'animations sous licence ouverte : **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) et **Sole Purpose** (`CallMeMoon`).
- Autorisés explicitement par les auteurs (non inclus, import local facultatif) : **NCK30** (portage OStim Standalone par `tetherball88`).
- Animations d'aperçu / démonstration (non incluses, import local facultatif) : **FlufyFox**, **Mitos** et **Mike24** (portages par `Foamimi`).
