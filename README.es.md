<div align="center">

# OStimGTA

**Framework de animaciones y escenas OStim Standalone para Grand Theft Auto VI (`1.0.2.1`)**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · 🇪🇸 **Español**  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#requisitos)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** es un plugin nativo para **Grand Theft Auto VI (compilación de Xbox Series `1.0.2.1` bajo VODKA / Larp / VIctory / Darner, además de Linux PengVIn)** que integra el framework de animaciones **OStim Standalone** en GTA VI, completo con animaciones de personajes en tiempo real, contacto corporal natural, física de tejidos blandos y procedimental, efectos fisiológicos, Modo Foto e Iluminación de Estudio, expresiones faciales, audio 3D, desvestido por etapas y personalización anatómica, personajes guardados, Director Cinematográfico / POV / FreeCam y una interfaz de usuario completa en el juego en 13 idiomas.

> [!IMPORTANT]
> **Modificación exclusiva para adultos (18+).** Los menores, animales y NPC muertos quedan excluidos automáticamente de todas las escenas.  
> **Distribución limpia:** El archivo no incluye ningún paquete de animaciones. El instalador `OStimGTA_Installer.exe` incluido configura automáticamente la base OStimNG de licencia abierta y te permite importar cualquier paquete de animaciones de OStim Standalone desde un enlace de GitHub o desde un archivo local `.zip` / `.7z`.

---

> [!TIP]
> **¿Quieres ayudar a desarrollar OStimGTA? ¡No se requieren conocimientos de programación!**  
> Incluso sin experiencia en programación, puedes contribuir con funciones y correcciones utilizando únicamente una suscripción a un agente de programación con IA (**Claude Code**, **Codex**, **Antigravity**, **Cursor**, etc.). Solo dale a tu agente el enlace a este repositorio y describe lo que deseas añadir o corregir: podrá clonarlo por sí mismo. El repositorio ya incluye instrucciones para agentes ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), documentación interna del motor ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), habilidades de flujo de trabajo de extremo a extremo (`.claude/skills/`) y pruebas automatizadas en el juego mediante `vodka-mcp` ([`.mcp.json`](.mcp.json)) para que el agente pueda diseñar, implementar, compilar y probar todo por sí mismo; ¡solo envía el resultado como un **Pull Request**!  
> **¿Buscas ideas de funciones para desarrollar?** Explora el [**Catálogo interactivo de ideas de funciones**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=es) en 13 idiomas (también disponible sin conexión en [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **La prioridad para los PR del núcleo son las mecánicas directamente relacionadas con las escenas** (control de escenas, física/IK, fisiología, ropa/accesorios, muebles/vehículos, audio/expresiones faciales, cámara/Modo Foto e interfaz/UX de escenas); los sistemas más amplios de mundo, economía o crimen tienen menor prioridad para el plugin principal y encajan mejor como mods complementarios independientes mediante [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Características

- **Escenas 1P, 2P y 3P+ con importador universal de paquetes:** Compatible con la biblioteca de escenas base OStimNG y cualquier paquete de animaciones de OStim Standalone añadido mediante enlace de GitHub, directorio de Nexus Mods o archivo local `.zip` / `.7z`, con transiciones, niveles de velocidad, Modo Auto, retirada/clímax y detección de muebles.
- **Contacto natural y posicionamiento de escena completa (`/`):** Alineación automática para besos, sexo oral, masturbación manual (incluso a dos manos) y penetración; pies firmemente apoyados con evasión de colisiones de piernas; alineación de las yemas de los dedos a la superficie; Editor de Movimiento y Posición de escena completa (mueve a todos los actores juntos o ajusta con precisión a cualquier actor individual en 6-DOF); y correcciones de calvicie en cabello por mechones y colisiones con el suelo.
- **Motor de fisiología (`OCum`, `OSweat` / `OBlush`, `OInflation`) y desvestido por etapas (VSU):** Efectos PTFX de clímax verificados para GTA VI 1.0.2.1 y goteos en bucle sobre la piel, acumulación de sudor/rubor, hinchazón, limpieza al lavarse con agua y desvestido por etapas consciente de la ropa interior con vestido por capas.
- **PPA (Animaciones Procedimentales del Pene) y física corporal 3D:** Inercia 3D de resorte-amortiguador y gravedad relativa en tiempo real para pechos, glúteos, abdomen, escroto y flexión por spline de 6 segmentos del cuerpo del pene, con erección impulsada por la excitación, relajación tras el clímax, acoplamiento en tiempo real del impacto de los empujes sobre el tejido blando de la pareja, respiración procedimental y temblores corporales del orgasmo.
- **Rostros expresivos, rediseño de orgasmos y contacto visual automático:** Arcos de expresión de clímax en 3 fases (impulso inicial → pico de espasmos con giro ocular opcional → liberación y `Afterglow`), asimetría facial orgánica, respiración guiada por la resistencia, seguimiento automático del contacto visual con la pareja, *edging* (`96%`), cámara lenta de clímax con preservación de fase y audio 3D direccional.
- **Modo Foto (`J`) e Iluminación de Estudio (`U` / `Shift+U`):** Congelación instantánea de fotograma, avance fotograma a fotograma, inclinación lateral de cámara (*Dutch angle*), profundidad de campo (DoF), anulación de expresiones faciales en vivo, AutoLight automático adaptado a la escena y luces de estudio móviles personalizadas.
- **Apariencia, morphs corporales de 37 canales y personajes guardados (1:1):** Desvestido/vestido integrado, 36 morphs corporales nativos + elevación de pecho directa a nivel de hueso (`±200%`), autolimpieza «No ensuciarse» (**totalmente independiente**), compatibilidad completa con **VicePeds (`F3`)** y guardado/generación 1:1 de NPC.
- **Director de Cámara Cinematográfico, POV en primera persona y FreeCam (`C` / `'`):** 6 arquetipos de plano adaptados a la escena con cortes automáticos de primer plano heroico en el orgasmo, retroceso ante colisiones con paredes, balanceo de cámara en mano, POV en primera persona fijado a los ojos con estabilización de horizonte, FreeCam FreeFly/Órbita, zoom con la rueda del ratón y supresión de la cámara inactiva AFK.
- **Búsqueda inteligente de escenas (`K`) y navegación a ciegas sin interfaz (`H`):** Búsqueda multipalabra en cualquier orden, filtros por fase/paquete/categoría (`R`), expansión de secuencias en línea (`X`), Preajustes de reparto, modo de interfaz compacta y ocultación completa de la interfaz (`H`) con transiciones de escena a ciegas usando `↑/↓` + `Enter`.
- **13 idiomas de interfaz y reasignación de teclas en el juego:** Inglés, ruso, turco, francés, alemán, italiano, español, portugués, polaco, coreano, japonés, chino simplificado y chino tradicional, detectados automáticamente desde GTA VI o seleccionables en el juego, con ajustes guardados en `OStimGTA.ini`.
- **Compatibilidad multicargador y con mods:** Funciona en **ViceHook** (`mods\`), **VISE** (`plugins\`, incluida la recarga en caliente con copia sombra `.vise-hot`) y **Linux PengVIn** (`libostimgta.so`), junto con `Kerosene.asi`, `VISF`, `VicePeds` y `BBC Mods`.

---

## Requisitos

- **Grand Theft Auto VI (compilación de Xbox Series `1.0.2.1`)** mediante **VODKA**, **Larp**, **VIctory**, **Darner** o **Linux PengVIn**.
- **Cargador de mods (uno de los siguientes):**
  - **VISE** o **ViceHook** (`>= 0.3.2`) — cualquiera de los dos funciona (VISE ya incluye ViceHook).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — instala `OStimGTA.asi` y la carpeta `OStimGTA\` dentro del directorio `plugins\` de VISE y asegúrate de que `enable_overlay = true` esté configurado en `vise.ini` (valor predeterminado en instalaciones nuevas de VISE).
  - **PengVIn (Linux)** — compila `libostimgta.so` con `./build_pengvin.sh` y copia `dist/pengvin/ostimgta/` + tu carpeta de recursos `OStimGTA/` dentro del directorio `mods/` de PengVIn.
- **Independiente:** No se requiere ningún mod externo de anatomía ni entrenador (como `Kerosene.asi`), y `Kerosene.asi` es 100% compatible si está instalado.

---

## Instalación en Linux / PengVIn (Steam Deck y Linux de escritorio)

> [!IMPORTANT]
> **Se necesitan dos partes en Linux/PengVIn:**
> 1. El **plugin nativo de Linux** (`mod.toml` + `libostimgta.so`) de `OStimGTA_PengVIn_v*.zip` (o compilado mediante `install_pengvin.sh`), **Y**
> 2. La **carpeta de recursos `OStimGTA/`** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` contiene **únicamente el binario nativo** — **no** incluye animaciones ni recursos. Importar solo el archivo zip de PengVIn sin crear o copiar la carpeta `OStimGTA/` mostrará `failed to find assets` en el registro.

### Opción A — Instalación automática todo en uno (Recomendada)
Cierra el juego, clona este repositorio y ejecuta el script instalador nativo (requiere `git`, `g++` 11+, `python3` 3.11+, `numpy` y `pillow`):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- En la primera ejecución, esto compila `libostimgta.so`, descarga y convierte el paquete base de licencia abierta **OStimNG** en `OStimGTA/`, e instala todo en el directorio `title.mods` de PengVIn según `config.toml`. No se necesita instalador de Windows ni ViceHook.
- Las ejecuciones posteriores actualizan `libostimgta.so` de forma limpia sin sobrescribir tus paquetes instalados ni `OStimGTA.ini`.
- Para rutas no estándar, define `PENGVIN_MODS=/path/to/mods` (y opcionalmente `PENGVIN_SDK_INCLUDE=/path/to/include` que contenga `pengvin_mod.h`; de lo contrario, se usará automáticamente el archivo incluido `pengvin/include/pengvin_mod.h`).

### Opción B — Instalación manual usando el `OStimGTA_PengVIn_v*.zip` precompilado
1. Descarga **tanto** `OStimGTA_PengVIn_v*.zip` **como** el archivo principal `OStimGTA_v*.zip` desde [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (o desde el [espejo en GitGud](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Extrae `OStimGTA_PengVIn_v*.zip` en tu directorio `mods/` de PengVIn de modo que tengas `<pengvin_mods>/ostimgta/mod.toml` y `<pengvin_mods>/ostimgta/libostimgta.so`.
3. Genera la carpeta de recursos `OStimGTA/` de una de estas dos maneras:
   - **Directamente en Linux:** extrae `OStimGTA_v*.zip`, ejecuta `python3 _installer/launcher.py` (o `python3 tools/launcher.py` desde git; requiere `python3-tk`), selecciona `<pengvin_mods>/ostimgta/` como carpeta de destino, elige tus paquetes y haz clic en **Instalar / Actualizar**.
   - **Mediante Windows / Wine / modo Escritorio de Steam Deck:** ejecuta `OStimGTA_Installer.exe` en Windows (o bajo Wine) y luego copia la carpeta `OStimGTA/` generada en `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Verifica que la estructura final de carpetas se vea **exactamente** así:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # OBLIGATORIO: animations/, data/, icons/, sounds/, translations/
```

5. Activa **OStimGTA** en PengVIn si estaba desactivado, inicia GTA VI y pulsa `;` (o `LB+RB` en el mando) para abrir el menú.

## Instalación en Windows

> [!TIP]
> **Videoguía paso a paso de instalación e inicio:** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Actualización desde v1.5.x:** Los instaladores antiguos ya no son compatibles — descarga el último archivo de lanzamiento y ejecuta el nuevo `OStimGTA_Installer.exe` (compilado con un stub nativo limpio + Python firmado por PSF, sin PyInstaller/UPX). Haz clic en **Instalar / Actualizar** para actualizar `OStimGTA.asi` y generar automáticamente los datos de contacto para tus paquetes ya instalados **sin perderlos ni volver a descargarlos**.

1. Descarga y extrae el último archivo de lanzamiento desde [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (o el [**espejo en GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Ejecuta **`OStimGTA_Installer.exe`**.
3. Confirma la carpeta de destino — para **ViceHook** elige `mods\` (normalmente `%LOCALAPPDATA%\VODKA\mods`), o para **VISE** elige la carpeta `plugins\` de tu lanzador — y mantén marcada la opción **«Instalar / actualizar OStimGTA.asi»**.
4. Haz clic en **Instalar / Actualizar** para instalar el plugin y el paquete base OStimNG. Para añadir más paquetes de animaciones, pega cualquier enlace de paquete de GitHub o elige un archivo local `.zip` / `.7z` en el importador en la parte superior de la ventana.
5. Inicia GTA VI. `OStimGTA.ini` se creará automáticamente en la primera ejecución.

---

## Controles predeterminados (Teclado 65% — Totalmente reasignables en el juego)

### En reposo (Fuera de escena)
| Tecla | Acción |
|---|---|
| `;` — **Pulsación corta** | Abrir **Menú de inicio** (1P/2P/3P+, Preajustes de reparto, Personajes guardados, Apariencia, Muebles, Ajustes) |
| `;` — **Mantener ≥ 1.0s** | Escena **1P en solitario** instantánea |

### Escena activa
| Tecla | Acción |
|---|---|
| `;` | Mostrar / ocultar **Menú de escena** |
| `End` | Finalizar escena inmediatamente |
| `'` | Activar / desactivar **FreeCam** (`Tab` / `O` — FreeFly ↔ Órbita; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` o `[`/`]` — FOV) |
| `C` | Alternar **Director Cinematográfico → POV en primera persona (por actor) → Desactivado** (`Tab` / `O` — siguiente plano / cambiar POV; `[`/`]` o rueda — FOV) |
| **Rueda del ratón** | Acercar / alejar cámara |
| `,` / `.` | Disminuir / aumentar velocidad |
| `/` | Abrir / cerrar **Editor de Movimiento y Posición** (mover a todos los actores en bloque o ajuste fino 6-DOF de un solo actor) |
| `K` | Abrir / cerrar **Búsqueda de escenas** (`R` — filtro de fase, `X` — expandir secuencia) |
| `L` | Activar / desactivar **Modo Auto** |
| `P` | **Retirada / Clímax** |
| `J` | Activar / desactivar **Modo Foto (Congelar fotograma)** |
| `U` / `Shift+U` | Alternar **AutoLight** (`Desactivado / Auto / Activado`) / abrir **Estudio de Foto e Iluminación** |
| `-` | Mostrar / ocultar HUD |
| `H` | Ocultar / mostrar **toda la interfaz de OStim** (menús + HUD + pistas; admite navegación a ciegas con `↑/↓` + `Enter`) |

Navegación en menús: teclas de flecha, `Enter` — confirmar, `Backspace` / `Esc` — atrás / cerrar.

---

## Registro de cambios

> A continuación solo se muestran los cambios de la última versión menor (`6.0.x`). Para consultar el registro completo de cambios de todas las versiones, visita [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (o el [**espejo de lanzamientos en GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Corrección de empaquetado para Windows Defender (falso positivo `Trojan:Script/Wacatac.B!ml`):** Se corrigió el orden de entradas del archivo `.zip` de lanzamiento en `tools/build_portable_installer.py` para que la documentación y los binarios de la raíz (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) se empaqueten antes del entorno de ejecución `_installer/` y los scripts `.py`. Anteriormente, la ordenación de rutas de Windows sin distinción entre mayúsculas y minúsculas colocaba `_installer/*.py` en el desplazamiento de byte 0 del archivo, lo que provocaba el falso positivo de aprendizaje automático para archivos de scripts de Windows Defender Cloud (`Trojan:Script/Wacatac.B!ml`) en `OStimGTA_v6.0.0.zip`. Verificado limpio (0 amenazas) en una máquina virtual Hyper-V de Windows 11 limpia con MAPS Cloud activo en los niveles `Default`, `HighPlus` y `ZeroTolerance`.
- **Directorio de paquetes del instalador — Permitidos explícitamente por los autores (`NCK30`):** Se añadió una sección dedicada **«Permitidos explícitamente por los autores»** justo después de Licencias abiertas en `OStimGTA_Installer` (traducida a los 13 idiomas, con botón para copiar directamente el enlace de instalación) y en `NOTICE.md`, con **NCK30's Animations (Adapted)** (port de `tetherball88`).
- **Nota:** `OStimGTA_Installer.exe` no ha cambiado desde v5.7.0 (el mismo stub nativo en lista blanca de WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **App nativa de smartphone de GTA VI, Contactos, IA de acompañantes e Invitación instantánea:** Se añadió una aplicación nativa en el smartphone dentro del juego en GTA VI con un icono de marca propio generado en tiempo de ejecución (hook RDS5), contactos persistentes (`OStimGTA/contacts.ini`), acciones contextuales de Llamar/Despedir acompañante, IA de acompañante que te sigue hasta la ubicación de la escena y un aviso nativo `HUD::_UI_PROMPT_*` de Invitación instantánea en el menú de enfoque de NPC con RMB/LT (`showInstantInvitePrompt`, `instantInvitePromptAction`).
- **Rediseño de la interfaz 2D (UI/UX) y logotipo de marca:** Se reorganizó la superposición en el juego en paneles con pestañas (Ajustes, Apariencia, Actores, Armario, Fluidos, Alineación, Secuencias) con métricas de diseño unificadas, pistas de teclas de 3 estados (`showKeyHints`: Desactivado / Compacto / Completo), insignias en vivo de zonas con fluidos activos, notificaciones nativas de respaldo cuando la superposición está cerrada, nuevo logotipo de OStimGTA en la superposición y el instalador, y corrección de `NtUserGetAsyncKeyState` para que mantener pulsado para desplazarse y las teclas modificadoras funcionen de forma fiable en FreeCam.
- **Localización completa en 13 idiomas (incluido turco / `Türkçe`) en la interfaz del juego y el instalador:** Se añadió soporte completo para **turco (`Türkçe`)** en toda la interfaz del juego (las 760 cadenas), el instalador (`launcher_i18n.py`), Linux PengVIn (`LANG=tr*`) y [`README.tr.md`](README.tr.md) (portado y ampliado a partir del PR comunitario #19 de `bugycugy`), además de un menú desplegable de 13 idiomas en el instalador con detección automática del idioma del sistema operativo.
- **IK de contacto de nueva generación, agarre elástico bidireccional del pene y adaptación de tejidos blandos:** Se añadió un SDF corporal universal sensible a los morphs, IK de contacto de manos estabilizado temporalmente, física de agarre elástico bidireccional del pene, adaptación de tejidos blandos al contacto, solucionador de IK del cuerpo del pene y canal de escote para *boobjob*, holgura del polo de la rodilla, autoseparación de distancia central y saneamiento de torsiones axiales extremas del cuello en clips retargeteados de Skyrim/OStim.
- **Mejoras de fisiología, fluidos e higiene (Contact AO, lavado en ducha/lavabo, chorros más brillantes y respaldo en PengVIn):** Se añadió una pasada de oclusión ambiental de contacto (Contact AO) en D3D12, shaders refinados de OCum/OSweat, corrección del recorte labial en escenas orales, chorros balísticos de semen más brillantes y blancos en interiores oscuros, lavado en duchas y lavabos interiores («Refrescarse», que limpia semen, sudor y rubor) y respaldo nativo no-D3D12 en Linux/PengVIn para PTFX de OCum/OSweat + `SET_PED_SWEAT` (`renderer=d3d12|ptfx-fallback`).
- **AutoLight a 60 FPS por fotograma:** AutoLight ahora emite a 60 FPS completos mediante el hook de cámara por fotograma con suavizado temporal.
- **Rediseño de mandos (DualSense/DS4 HID, supresión de GameInput, Quick-Align y corrección en PengVIn):** Se añadió soporte nativo `winmm` HID para DualSense / DualShock 4, supresión opcional de GameInput en menús (`gamepadBlockGameInMenu`), `gamepadMenuChord=OFF`, Quick-Align perfeccionado (modo `Toggle LB+R3` al soltar sin quedarse atascado; `Hold LB` = `LB+RB+LT/RT`), y se corrigió el bloqueo del mando de Xbox en Linux/PengVIn.
- **Morphs persistentes, compatibilidad con Armario / Modmee y correcciones de desvestido y configuración:** Las anulaciones de morphs corporales ahora persisten por `modelKey` en `saved_characters.ini`, se preservan los estados de uso de prendas no base al desvestir/vestir, se corrigió la chaqueta de traje transparente y el retiro incondicional de anatomía masculina al volver a vestirse, se deduplicaron las categorías de prendas guardadas para compatibilidad con Modmee/ropa personalizada, y se endureció el análisis de `OStimGTA.ini` (comentarios en línea `;`/`#`, precedencia de `[Undressing]`, ruta `.vise-hot` y registro de inicio `Config:`).
- **Importador de Virt-A-Mate (`.var`), auto-overlay en VISE y PengVIn Mod Browser (PR #16):** Se añadió decodificación hexadecimal compacta de AcidBubbles Timeline `SerializeMode=2`, inferencia automática del género de actores VaM, preservación de empuje de cadera / poses almacenables / padres entre átomos / clips `.vap` multicapa, configuración automática de `enable_overlay = true` en `vise.ini` para instalaciones en `plugins/` de VISE, caché de extracciones de paquetes locales y empaquetado de lanzamientos para PengVIn Mod Browser.
- **Nota:** `OStimGTA_Installer.exe` no ha cambiado desde v5.7.0 (el mismo stub nativo en lista blanca de WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## API de integración externa (Capa de compatibilidad de mods)

OStimGTA incluye una **ABI en C (`sdk/ostim_external_api.h`)** versionada y de solo encabezados, diseñada como estándar abierto de integración para mods de terceros de GTA VI (**VISF**, **Intimacy**, **Adult Enterprise**, plugins de romance/crimen/economía y puentes complementarios):

- Sin dependencias en tiempo de enlace (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` en Windows / `dlsym` en Linux PengVIn).
- Negociación de capacidades en tiempo de ejecución (`GetCapabilities()`), consultas del catálogo de escenas y estado en vivo, suscripciones asíncronas a eventos (`scene.*`, `actor.*`, `environment.*`) y **anulaciones explícitas de anclaje de muebles y posicionamiento** (`OSTIM_CAP_SCENE_ANCHOR`: coordenadas del mundo, orientación, altura de superficie, identificador de entidad opcional y anulación de autodetección preservada entre transiciones).
- Especificación completa y ejemplos de puentes en C++: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Comunidad, contribuciones y soporte

- **Espejo oficial (Código y lanzamientos):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **¿Necesitas ayuda o buscas las páginas oficiales del mod?** Consulta [SUPPORT.md](SUPPORT.md).
- **¿Quieres contribuir con código, correcciones o traducciones?** Consulta [CONTRIBUTING.md](CONTRIBUTING.md).
- **¿Reportar un problema de seguridad?** Consulta [SECURITY.md](SECURITY.md).
- **Normas de la comunidad:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Licencia y créditos

OStimGTA se distribuye bajo la **Licencia Pública General de GNU v3.0** ([LICENSE](LICENSE)).  
Consulta [NOTICE.md](NOTICE.md) para ver todas las licencias y créditos de terceros:
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Paquetes de animaciones de licencia abierta: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) y **Sole Purpose** (`CallMeMoon`).
- Permitidos explícitamente por los autores (no incluidos, importación local opcional): **NCK30** (port a OStim Standalone por `tetherball88`).
- Animaciones de vista previa/demostración (no incluidas, importación local opcional): **FlufyFox**, **Mitos** y **Mike24** (ports de `Foamimi`).
