<div align="center">

# OStimGTA

**Framework de animações e cenas OStim Standalone para Grand Theft Auto VI (`1.0.2.1`)**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · [🇹🇷 Türkçe](README.tr.md) · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
🇵🇹 **Português** · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#requisitos)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA** é um plugin nativo para **Grand Theft Auto VI (build `1.0.2.1` de Xbox Series via VODKA / Larp / VIctory / Darner, além do Linux PengVIn)** que traz o framework de animações **OStim Standalone** para o GTA VI — completo com animações de personagens em tempo real, contato corporal natural, física procedural e de tecidos moles, efeitos fisiológicos, Modo Foto e Iluminação de Estúdio, expressões faciais, áudio 3D, remoção gradual de roupas e personalização anatômica, personagens salvos, Diretor Cinemático / Primeira Pessoa (POV) / FreeCam e uma interface no jogo totalmente traduzida em 13 idiomas.

> [!IMPORTANT]
> **Modificação Exclusiva para Maiores de 18 Anos.** Menores de idade, animais e NPCs mortos são automaticamente excluídos de todas as cenas.  
> **Distribuição Limpa:** Nenhum pacote de animações está incluído no arquivo compactado. O `OStimGTA_Installer.exe` incluso configura automaticamente a base OStimNG de licença aberta e permite importar qualquer pacote de animações OStim Standalone a partir de um link do GitHub ou de um arquivo local `.zip` / `.7z`.

---

> [!TIP]
> **Quer ajudar a desenvolver o OStimGTA? Não é preciso saber programar!**  
> Mesmo sem experiência em programação, você pode contribuir com recursos e correções usando apenas uma assinatura de agente de codificação por IA (**Claude Code**, **Codex**, **Antigravity**, **Cursor**, etc.). Basta passar ao seu agente o link deste repositório e descrever o que você deseja adicionar ou corrigir — ele mesmo pode clonar o projeto. O repositório já inclui instruções para agentes ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), documentação interna do motor gráfico ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), fluxos de trabalho completos (`.claude/skills/`) e testes automatizados no jogo via `vodka-mcp` ([`.mcp.json`](.mcp.json)), para que o agente possa projetar, implementar, compilar e testar tudo por conta própria — basta enviar o resultado como um **Pull Request**!  
> **Procurando ideias de recursos para implementar?** Explore o [**Catálogo de Ideias de Recursos**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=pt) interativo em 13 idiomas (também disponível offline em [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **A prioridade para PRs no núcleo vai para mecânicas diretamente ligadas às cenas** (controle de cena, física/IK, fisiologia, roupas/acessórios, móveis/veículos, áudio/expressões faciais, câmera/Modo Foto e interface/UX de cenas); sistemas mais amplos de mundo, economia ou crime têm menor prioridade no plugin principal e se encaixam melhor como mods complementares separados via [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md).

## Recursos

- **Cenas 1P, 2P e 3P+ com Importador Universal de Pacotes:** Compatível com a biblioteca base de cenas OStimNG e qualquer pacote de animações OStim Standalone adicionado via link do GitHub, diretório do Nexus Mods ou arquivo local `.zip` / `.7z` — com transições, níveis de velocidade, Modo Automático, retirada/clímax e detecção de móveis.
- **Contato Natural e Posicionamento de Toda a Cena (`/`):** Alinhamento automático para beijos, sexo oral, masturbação manual (inclusive com as duas mãos) e penetração; pés firmes no chão com prevenção de colisão entre pernas; alinhamento das pontas dos dedos à superfície; Editor de Movimento e Posição para a cena inteira (mova todos os atores juntos ou faça ajustes finos em qualquer ator individual em 6-DOF); e correções para calvície em cabelos por fios e colisão com o piso.
- **Motor de Fisiologia (`OCum`, `OSweat` / `OBlush`, `OInflation`) e Remoção Gradual de Roupas (VSU):** Efeitos PTFX de clímax verificados para GTA VI 1.0.2.1 com gotas contínuas na pele, acúmulo de suor e rubor, inflação, limpeza na água e remoção gradual de roupas sensível a peças íntimas com revestimento em camadas.
- **PPA (Animações Procedurais Penianas) e Física Corporal 3D:** Inércia mola-amortecedor 3D em tempo real e gravidade relativa para seios, glúteos, barriga, escroto e flexão de spline de 6 segmentos do corpo peniano — com ereção guiada pela excitação, relaxamento pós-clímax, acoplamento em tempo real do impacto das investidas nos tecidos moles do parceiro, respiração procedural e tremores corporais de orgasmo.
- **Expressões Faciais, Reformulação do Orgasmo e Contato Visual Automático:** Arcos de expressão de clímax em 3 fases (crescimento inicial → pico de espasmos com opção de revirar os olhos → liberação e `Afterglow`), assimetria facial orgânica, respiração baseada em vigor, rastreamento automático de contato visual com o parceiro, *edging* (`96%`), câmera lenta de clímax com preservação de fase e áudio 3D direcional.
- **Modo Foto (`J`) e Iluminação de Estúdio (`U` / `Shift+U`):** Congelamento instantâneo de quadro (Freeze-Frame), avanço quadro a quadro, rotação holandesa da câmera (Dutch-angle), Profundidade de Campo (DoF), substituição ao vivo de expressões faciais, AutoLight automático adaptado à cena e luzes de estúdio móveis personalizadas.
- **Aparência, Morfos Corporais de 37 Canais e Personagens Salvos (1:1):** Remoção e reposição de roupas integradas, 36 morfos corporais nativos + elevação de seios direta no nível ósseo (`±200%`), limpeza automática "Não sujar" (**totalmente independente**), compatibilidade total com **VicePeds (`F3`)** e salvamento/invocação 1:1 de NPCs.
- **Diretor de Câmera Cinemática, Primeira Pessoa (POV) e FreeCam (`C` / `'`):** 6 arquétipos de enquadramento adaptados à cena com cortes automáticos de Close-Up Heroico no Orgasmo, recuo por colisão com paredes, balanço de câmera na mão, Primeira Pessoa (POV) acoplada aos olhos com estabilização de horizonte, FreeCam em modo FreeFly/Órbita, zoom pela roda do mouse e supressão da câmera ociosa (AFK).
- **Busca Inteligente de Cenas (`K`) e Navegação Cega com UI Oculta (`H`):** Busca por múltiplas palavras em qualquer ordem, filtros de estágio/pacote/categoria (`R`), expansão de sequências em linha (`X`), Predefinições de Elenco, modo de UI Compacta e ocultação completa da interface (`H`) com transições de cena cegas usando `↑/↓` + `Enter`.
- **13 Idiomas de Interface e Remapeamento de Teclas no Jogo:** Inglês, russo, turco, francês, alemão, italiano, espanhol, português, polonês, coreano, japonês, chinês simplificado e chinês tradicional — detectado automaticamente a partir do GTA VI ou selecionável no jogo, com as configurações salvas em `OStimGTA.ini`.
- **Compatibilidade Multi-Loader e com Outros Mods:** Funciona no **ViceHook** (`mods\`), no **VISE** (`plugins\`, incluindo recarregamento dinâmico via cópia sombra `.vise-hot`) e no **Linux PengVIn** (`libostimgta.so`), ao lado de `Kerosene.asi`, `VISF`, `VicePeds` e `BBC Mods`.

---

## Requisitos

- **Grand Theft Auto VI (build `1.0.2.1` de Xbox Series)** via **VODKA**, **Larp**, **VIctory**, **Darner** ou **Linux PengVIn**.
- **Carregador de Mods (um dos seguintes):**
  - **VISE** ou **ViceHook** (`>= 0.3.2`) — qualquer um dos dois funciona (o VISE já inclui o ViceHook).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)) — instale `OStimGTA.asi` e a pasta `OStimGTA\` no diretório `plugins\` do VISE e certifique-se de que `enable_overlay = true` esteja definido em `vise.ini` (padrão em instalações novas do VISE).
  - **PengVIn (Linux)** — compile `libostimgta.so` via `./build_pengvin.sh` e copie `dist/pengvin/ostimgta/` + sua pasta de recursos `OStimGTA/` para o diretório `mods/` do PengVIn.
- **Independente (Standalone):** Nenhum mod externo de anatomia ou trainer (como `Kerosene.asi`) é necessário (e `Kerosene.asi` é 100% compatível caso esteja instalado).

---

## Instalação no Linux / PengVIn (Steam Deck e Linux Desktop)

> [!IMPORTANT]
> **São necessárias duas partes no Linux/PengVIn:**
> 1. O **plugin nativo do Linux** (`mod.toml` + `libostimgta.so`) vindo de `OStimGTA_PengVIn_v*.zip` (ou compilado via `install_pengvin.sh`), **E**
> 2. A **pasta de recursos `OStimGTA/`** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` contém **apenas o binário nativo** — ele **não** inclui animações nem recursos. Importar apenas o zip do PengVIn sem criar/copiar a pasta `OStimGTA/` exibirá `failed to find assets` no log.

### Opção A — Instalação Automática Completa (Recomendada)
Feche o jogo, clone este repositório e execute o script de instalação nativo (requer `git`, `g++` 11+, `python3` 3.11+, `numpy` e `pillow`):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- Na primeira execução, o script compila `libostimgta.so`, baixa e converte o pacote base **OStimNG** de licença aberta para `OStimGTA/` e instala tudo no diretório `title.mods` do PengVIn definido em `config.toml`. Não é necessário usar o instalador do Windows nem o ViceHook.
- Execuções posteriores atualizam `libostimgta.so` de forma limpa, sem sobrescrever seus pacotes instalados nem o seu `OStimGTA.ini`.
- Para caminhos fora do padrão, defina `PENGVIN_MODS=/path/to/mods` (e opcionalmente `PENGVIN_SDK_INCLUDE=/path/to/include` contendo `pengvin_mod.h`; caso contrário, o arquivo `pengvin/include/pengvin_mod.h` incluso no repositório é usado automaticamente).

### Opção B — Instalação Manual Usando o `OStimGTA_PengVIn_v*.zip` Pré-compilado
1. Baixe **ambos** os arquivos `OStimGTA_PengVIn_v*.zip` **e** o pacote principal `OStimGTA_v*.zip` no [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) (ou no [espelho do GitGud](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Extraia `OStimGTA_PengVIn_v*.zip` no diretório `mods/` do seu PengVIn para que você tenha `<pengvin_mods>/ostimgta/mod.toml` e `<pengvin_mods>/ostimgta/libostimgta.so`.
3. Gere a pasta de recursos `OStimGTA/` de uma das duas maneiras:
   - **Diretamente no Linux:** extraia `OStimGTA_v*.zip`, execute `python3 _installer/launcher.py` (ou `python3 tools/launcher.py` a partir do git; requer `python3-tk`), aponte a pasta de destino para `<pengvin_mods>/ostimgta/`, selecione seus pacotes e clique em **Instalar / Atualizar**.
   - **Via Windows / Wine / Modo Desktop do Steam Deck:** execute `OStimGTA_Installer.exe` no Windows (ou via Wine) e depois copie a pasta `OStimGTA/` gerada para `<pengvin_mods>/ostimgta/OStimGTA/`.
4. Verifique se a árvore final de diretórios está **exatamente** assim:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # OBRIGATÓRIO: animations/, data/, icons/, sounds/, translations/
```

5. Ative o **OStimGTA** no PengVIn caso esteja desativado, inicie o GTA VI e dê um toque em `;` (ou `LB+RB` no controle) para abrir o menu.

## Instalação no Windows

> [!TIP]
> **Guia em vídeo passo a passo de instalação e inicialização:** https://pixeldrain.com/u/2oA1WWfi

> [!NOTE]
> **Atualizando da v1.5.x:** Instaladores antigos não são mais suportados — baixe o arquivo da versão mais recente e execute o novo `OStimGTA_Installer.exe` (criado com um stub nativo limpo + Python assinado pela PSF, sem PyInstaller/UPX). Clique em **Instalar / Atualizar** para atualizar `OStimGTA.asi` e gerar automaticamente os dados de contato para os pacotes já instalados **sem perdê-los nem precisar baixá-los novamente**.

1. Baixe e extraia o arquivo da versão mais recente em [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) (ou no [**espelho do GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).
2. Execute **`OStimGTA_Installer.exe`**.
3. Confirme a pasta de destino — para **ViceHook**, escolha `mods\` (geralmente `%LOCALAPPDATA%\VODKA\mods`), ou para **VISE**, escolha a pasta `plugins\` do seu executor — e mantenha marcada a opção **"Instalar / atualizar OStimGTA.asi"**.
4. Clique em **Instalar / Atualizar** para instalar o plugin e o pacote base OStimNG. Para adicionar mais pacotes de animações, cole qualquer link de pacote do GitHub ou selecione um arquivo local `.zip` / `.7z` no importador na parte superior da janela.
5. Inicie o GTA VI. O arquivo `OStimGTA.ini` é criado automaticamente na primeira execução.

---

## Controles Padrão (Teclado 65% — Totalmente Remapeáveis no Jogo)

### Inativo (Fora de Cena)
| Tecla | Ação |
|---|---|
| `;` — **Toque rápido** | Abrir o **Menu Inicial** (1P/2P/3P+, Predefinições de Elenco, Personagens Salvos, Aparência, Móveis, Configurações) |
| `;` — **Segurar ≥ 1,0s** | Iniciar cena **Solo 1P** instantaneamente |

### Cena Ativa
| Tecla | Ação |
|---|---|
| `;` | Alternar o **Menu de Cena** |
| `End` | Encerrar a cena imediatamente |
| `'` | Alternar **FreeCam** (`Tab` / `O` — FreeFly ↔ Órbita; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` ou `[`/`]` — FOV) |
| `C` | Alternar **Diretor Cinemático → Primeira Pessoa POV (por ator) → Desligado** (`Tab` / `O` — próximo corte / trocar POV; `[`/`]` ou roda do mouse — FOV) |
| **Roda do Mouse** | Aproximar / afastar a câmera (zoom) |
| `,` / `.` | Diminuir / aumentar a velocidade |
| `/` | Abrir / fechar o **Editor de Movimento e Posição** (deslocamento da cena inteira com Todos os Atores ou ajuste fino individual em 6-DOF) |
| `K` | Abrir / fechar a **Busca de Cenas** (`R` — filtro de estágio, `X` — expandir sequência) |
| `L` | Alternar o **Modo Automático** |
| `P` | **Retirada / Clímax** |
| `J` | Alternar **Modo Foto (Freeze-Frame)** |
| `U` / `Shift+U` | Alternar **AutoLight** (`Off / Auto / On`) / abrir o **Estúdio de Foto e Iluminação** |
| `-` | Mostrar / ocultar o HUD |
| `H` | Ocultar / mostrar **Toda a UI do OStim** (menus + HUD + dicas; suporta navegação cega com `↑/↓` + `Enter`) |

Navegação nos menus: Teclas direcionais (setas), `Enter` — confirmar, `Backspace` / `Esc` — voltar / fechar.

---

## Histórico de Alterações

> Apenas as alterações da versão secundária mais recente (`6.0.x`) estão listadas abaixo. Para o histórico completo de todas as versões, consulte [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) (ou o [**espelho de lançamentos no GitGud**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)).

### v6.0.0.1
- **Correção de Empacotamento para o Windows Defender (Falso Positivo `Trojan:Script/Wacatac.B!ml`):** Corrigida a ordenação das entradas do arquivo `.zip` de lançamento em `tools/build_portable_installer.py` para que a documentação e os binários na raiz (`LICENSE`, `NOTICE.md`, `OStimGTA.asi`, `OStimGTA_Installer.exe`, `README*.md`) sejam empacotados antes do runtime `_installer/` e dos scripts `.py`. Anteriormente, a ordenação de caminhos do Windows sem distinção de maiúsculas e minúsculas colocava `_installer/*.py` no deslocamento de byte 0 do arquivo compactado, acionando o falso positivo de aprendizado de máquina de arquivos de script do Windows Defender Cloud (`Trojan:Script/Wacatac.B!ml`) em `OStimGTA_v6.0.0.zip`. Verificado como limpo (0 ameaças) em uma VM Hyper-V padrão do Windows 11 com nuvem MAPS ativa nos níveis `Default`, `HighPlus` e `ZeroTolerance`.
- **Diretório de Pacotes do Instalador — Explicitamente Permitidos pelos Autores (`NCK30`):** Adicionada uma seção dedicada **"Explicitamente permitidos pelos autores"** logo após Licenças Abertas no `OStimGTA_Installer` (traduzida em todos os 13 idiomas, com botão direto de cópia do link de instalação) e em `NOTICE.md`, destacando **NCK30's Animations (Adapted)** (port por `tetherball88`).
- **Nota:** `OStimGTA_Installer.exe` permanece inalterado desde a v5.7.0 (mesmo stub nativo aprovado na lista branca da WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

### v6.0.0
- **App Nativo de Smartphone do GTA VI, Contatos, IA de Companheiro e Aviso de Convite Instantâneo:** Adicionado um aplicativo nativo de smartphone no GTA VI com ícone personalizado em tempo real (hook RDS5), contatos persistentes (`OStimGTA/contacts.ini`), ações contextuais Chamar/Dispensar companheiro, IA de Companheiro que segue você até o local da cena e um aviso nativo `HUD::_UI_PROMPT_*` de Convite Instantâneo no menu de foco em NPCs via RMB/LT (`showInstantInvitePrompt`, `instantInvitePromptAction`).
- **Reformulação de UI/UX da Sobreposição 2D e Novo Logotipo:** Reorganizada a sobreposição no jogo em painéis com abas (Configurações, Aparência, Atores, Guarda-Roupa, Fluidos, Alinhamento, Sequências) com métricas visuais unificadas, dicas de teclas em 3 estados (`showKeyHints`: Off / Compact / Full), indicadores ao vivo de zonas de fluidos ativos, notificações nativas de fallback quando a sobreposição está fechada, novo logotipo OStimGTA na sobreposição e no instalador, e correção em `NtUserGetAsyncKeyState` para que a rolagem contínua ao segurar teclas e os modificadores funcionem de forma confiável no FreeCam.
- **Localização Completa em 13 Idiomas (incluindo Turco / `Türkçe`) na UI do Jogo e no Instalador:** Adicionado suporte completo ao **turco (`Türkçe`)** na interface do jogo (todas as 760 strings), no instalador (`launcher_i18n.py`), no Linux PengVIn (`LANG=tr*`) e em [`README.tr.md`](README.tr.md) (portado e ampliado a partir do PR #19 da comunidade por `bugycugy`), além de um seletor suspenso de 13 idiomas no instalador com detecção automática do idioma do sistema operacional.
- **IK de Contato de Nova Geração, Pegada Elástica Bidirecional Peniana e Conformação de Tecidos Moles:** Adicionado SDF corporal universal sensível a morfos, IK de contato das mãos com estabilização temporal, física de pegada elástica bidirecional peniana, conformação de tecidos moles por contato, solucionador de IK peniano e sulco intermamário (*boobjob*), folga de polo dos joelhos, separação automática de folga central e sanitização de torção axial extrema do pescoço para clipes retargetados de Skyrim/OStim.
- **Melhorias de Fisiologia, Fluidos e Higiene (AO de Contato, Banho em Chuveiro/Pia, Jatos Mais Brilhantes e Fallback do PengVIn):** Adicionado passe D3D12 de Oclusão Ambiental de Contato (Contact AO), shaders aprimorados de OCum/OSweat, correção do recorte labial em cenas orais, jatos balísticos mais brilhantes e brancos em interiores escuros, lavagem interna em Chuveiros e Pias ("Refrescar-se" — remove fluidos, suor e rubor) e fallback nativo não-D3D12 para Linux/PengVIn de PTFX OCum/OSweat + `SET_PED_SWEAT` (`renderer=d3d12|ptfx-fallback`).
- **AutoLight a 60 FPS por Quadro:** O AutoLight agora emite em 60 FPS constantes através do hook de câmera por quadro com suavização temporal.
- **Reformulação de Controles (DualSense/DS4 HID, Supressão do GameInput, Alinhamento Rápido e Correção de Controle no PengVIn):** Adicionado suporte nativo `winmm` HID para DualSense / DualShock 4, supressão opcional do GameInput nos menus (`gamepadBlockGameInMenu`), `gamepadMenuChord=OFF`, Alinhamento Rápido aprimorado (`Toggle LB+R3` acionado ao soltar sem travar; `Hold LB` = `LB+RB+LT/RT`) e correção do bloqueio de controles Xbox no Linux/PengVIn.
- **Morfos Persistentes, Compatibilidade com Guarda-Roupa / Modmee e Correções de Remoção de Roupas/Configuração:** As substituições de morfos corporais agora persistem por `modelKey` em `saved_characters.ini`, os estados vestíveis de peças não básicas são preservados entre despir/vestir, corrigidos o paletó transparente e a remoção incondicional da anatomia masculina ao se vestir novamente, deduplicadas as categorias de roupas salvas para compatibilidade com Modmee/roupas personalizadas e reforçado o analisador de `OStimGTA.ini` (comentários em linha `;`/`#`, precedência de `[Undressing]`, caminho `.vise-hot` e log `Config:` na inicialização).
- **Importador de Virt-A-Mate (`.var`), Auto-Overlay do VISE e Navegador de Mods do PengVIn (PR #16):** Adicionada decodificação hexadecimal compacta do AcidBubbles Timeline `SerializeMode=2`, inferência automática de gênero de atores do VaM, preservação de investidas de quadril, poses armazenáveis, pais entre átomos e clipes `.vap` multicamadas, ativação automática de `enable_overlay = true` em `vise.ini` para instalações em `plugins/` do VISE, cache de extrações de pacotes locais e empacotamento de lançamento para o PengVIn Mod Browser.
- **Nota:** `OStimGTA_Installer.exe` permanece inalterado desde a v5.7.0 (mesmo stub nativo aprovado na lista branca da WDSI, `SHA-256: 7E3B4E10E6F166A946B612CFBE3CC42DD68B36032CB1E77A4D454C2F5D88BF79`).

---

## API de Integração Externa (Camada de Compatibilidade de Mods)

O OStimGTA inclui uma **C ABI versionada e somente de cabeçalho (`sdk/ostim_external_api.h`)**, projetada como um padrão aberto de integração para mods de terceiros do GTA VI (**VISF**, **Intimacy**, **Adult Enterprise**, plugins de romance/crime/economia e pontes complementares):

- Zero dependência em tempo de vinculação (`GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")` no Windows / `dlsym` no Linux PengVIn).
- Negociação de capacidades em tempo de execução (`GetCapabilities()`), consultas ao catálogo de cenas e ao estado ao vivo, assinaturas assíncronas de eventos (`scene.*`, `actor.*`, `environment.*`) e **substituições explícitas de âncora de móveis e posicionamento** (`OSTIM_CAP_SCENE_ANCHOR` — coordenadas no mundo, orientação, altura da superfície, identificador opcional de entidade e substituição de detecção automática preservada entre transições).
- Especificação completa e exemplos de ponte em C++: [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Comunidade, Contribuição e Suporte

- **Espelho Oficial (Código e Lançamentos):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Precisa de ajuda ou procura as páginas oficiais do mod?** Consulte [SUPPORT.md](SUPPORT.md).
- **Quer contribuir com código, correções ou traduções?** Consulte [CONTRIBUTING.md](CONTRIBUTING.md).
- **Reportar uma falha de segurança?** Consulte [SECURITY.md](SECURITY.md).
- **Padrões da comunidade:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Licença e Créditos

O OStimGTA é distribuído sob a licença **GNU General Public License v3.0** ([LICENSE](LICENSE)).  
Consulte [NOTICE.md](NOTICE.md) para ver todas as licenças e créditos de terceiros:
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Pacotes de animações de licença aberta: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) e **Sole Purpose** (`CallMeMoon`).
- Explicitamente permitidos pelos autores (não incluídos, importação local opcional): **NCK30** (port para OStim Standalone por `tetherball88`).
- Animações de prévia/demonstração (não incluídas, importação local opcional): **FlufyFox**, **Mitos** e **Mike24** (ports por `Foamimi`).
