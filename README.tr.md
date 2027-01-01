<div align="center">

# OStimGTA

**Grand Theft Auto VI (`1.0.2.1`) için OStim Standalone animasyon ve sahne altyapısı**

[🇬🇧 English](README.md) · [🇷🇺 Русский](README.ru.md) · 🇹🇷 **Türkçe** · [🇫🇷 Français](README.fr.md) · [🇩🇪 Deutsch](README.de.md) · [🇮🇹 Italiano](README.it.md) · [🇪🇸 Español](README.es.md)  
[🇵🇹 Português](README.pt.md) · [🇵🇱 Polski](README.pl.md) · [🇰🇷 한국어](README.ko.md) · [🇯🇵 日本語](README.ja.md) · [🇨🇳 简体中文](README.zh-CN.md) · [🇹🇼 繁體中文](README.zh-TW.md)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Latest Release](https://img.shields.io/github/v/release/charleskleinman/OStimGTA?label=Release)](https://github.com/charleskleinman/OStimGTA/releases/latest)
[![Official Mirror](https://img.shields.io/badge/Mirror-GitGud.io-purple.svg)](https://gitgud.io/charleskleinman/OStimGTA)
[![Platform](https://img.shields.io/badge/GTA%20VI-1.0.2.1%20%7C%20ViceHook%20%7C%20VISE%20%7C%20PengVIn-informational)](#gereksinimler)
[![Support via Tribute](https://img.shields.io/badge/%E2%99%A5_Support-Tribute-E93F8F.svg)](https://github.com/charleskleinman/OStimGTA/blob/main/.github/FUNDING.yml)

</div>

---

**OStimGTA**, **OStim Standalone** animasyon altyapısını GTA VI'ya taşıyan, **Grand Theft Auto VI** için yerel bir eklentidir (VODKA / Larp / VIctory / Darner altında Xbox Series `1.0.2.1` derlemesi ve Linux PengVIn). Gerçek zamanlı karakter animasyonları, doğal vücut teması, yumuşak doku ve prosedürel fizik, fizyoloji efektleri, Fotoğraf Modu ve stüdyo ışıklandırması, yüz ifadeleri, 3B ses, aşamalı soyunma ve anatomi özelleştirmesi, kayıtlı oyuncular, sinematik kamera / birinci şahıs / serbest kamera ve Türkçe dahil 13 dilli oyun içi arayüz sunar.

> [!IMPORTANT]
> **Yalnızca 18 yaş ve üzeri için yetişkin modu.** Reşit olmayanlar, hayvanlar ve ölü NPC'ler tüm sahnelerin dışında otomatik olarak tutulur.  
> **Temiz dağıtım:** Arşivde animasyon paketi bulunmaz. `OStimGTA_Installer.exe`, açık lisanslı OStimNG temel paketini otomatik kurar ve herhangi bir OStim Standalone animasyon paketini GitHub bağlantısından veya yerel `.zip` / `.7z` arşivinden içe aktarmanıza olanak tanır.

---

> [!TIP]
> **OStimGTA geliştirmesine katkıda bulunmak ister misiniz? Teknik bilgi gerekmez!**  
> Kodlama deneyiminiz olmasa bile yalnızca bir yapay zekâ kodlama ajanı aboneliğiyle (**Claude Code**, **Codex**, **Antigravity**, **Cursor** vb.) katkıda bulunabilirsiniz. Ajanınıza bu deponun bağlantısını verin ve eklemek istediğiniz özelliği ya da düzeltmek istediğiniz hatayı anlatın — depoyu kendisi klonlayabilir. Depoda hazır ajan yönergeleri ([`CLAUDE.md`](CLAUDE.md), [`AGENTS.md`](AGENTS.md)), oyun motoru kılavuzu ([`docs/GTA6_ENGINE_GUIDE.md`](docs/GTA6_ENGINE_GUIDE.md)), uçtan uca geliştirme yetenekleri (`.claude/skills/`) ve `vodka-mcp` ([`.mcp.json`](.mcp.json)) ile otomatik oyun içi test altyapısı bulunur — ajan değişiklikleri kendi başına tasarlayıp derleyip test eder, size yalnızca sonucu **Pull Request** olarak göndermek kalır!  
> **Geliştirecek özellik fikirleri mi arıyorsunuz?** 13 dilli etkileşimli [**Özellik Fikirleri Kataloğu**](https://charleskleinman.github.io/OStimGTA/ostim_ideas_catalog.html?lang=tr) sayfasına göz atın (çevrimdışı dosya: [`docs/ostim_ideas_catalog.html`](docs/ostim_ideas_catalog.html)). **Çekirdek PR'larda öncelik doğrudan sahnelerle ilgili mekaniklerdedir** (sahne kontrolü, fizik/IK, fizyoloji, giysi/aksesuarlar, mobilya/araçlar, ses/yüz ifadeleri, kamera/Fotoğraf Modu ve sahne arayüzü); daha geniş dünya/ekonomi/suç sistemleri çekirdek eklenti için daha düşük önceliklidir ve [`docs/EXTERNAL_API.md`](docs/EXTERNAL_API.md) üzerinden ayrı eşlikçi modlar olarak geliştirmeye daha uygundur.

## Özellikler

- **1, 2 ve 3+ kişilik sahneler, evrensel paket içe aktarıcı:** OStimNG temel sahne kitaplığını ve GitHub bağlantısı, Nexus Mods klasörü veya yerel arşivle eklenen OStim Standalone paketlerini destekler; geçişler, hız kademeleri, Oto Mod, geri çekme/doruk ve mobilya algılama içerir.
- **Doğal temas ve sahne konumlandırma (`/`):** Öpüşme, oral, elle (iki elle dahil) uyarma ve penetrasyon için otomatik hizalama; bacak çakışmasını önleyen sabit ayaklar; parmak ucu yüzey hizalaması; tüm sahneyi veya tek bir oyuncuyu 6 eksende ayarlayan Taşıma ve Konum Düzenleyici; saç kelliği ve zemin çarpışması düzeltmeleri.
- **Fizyoloji motoru (`OCum`, `OSweat` / `OBlush`, `OInflation`) ve aşamalı soyunma (VSU):** Doruk efektleri ve ten üzerinde döngülü damlamalar, ter ve kızarma birikimi, şişme, suyla temizlenme, iç çamaşırını dikkate alan katmanlı soyunma ve giyinme.
- **PPA (prosedürel penis animasyonları) ve 3B vücut fiziği:** Göğüs, kalça, karın, skrotum ve 6 parçalı gövde için yay-sönümleyici atalet ve yerçekimi; tahrike bağlı ereksiyon, sonrasında yumuşama, partnerin yumuşak dokusuna darbe aktarımı, prosedürel nefes ve orgazm titremeleri.
- **Yüz ifadeleri ve otomatik göz teması:** 3 aşamalı doruk ifadesi, doğal yüz asimetrisi, dayanıklılığa bağlı nefes, partnerle otomatik göz teması, `%96`'da tutma, doruk anında ağır çekim ve yönlü 3B ses.
- **Fotoğraf Modu (`J`) ve stüdyo ışıkları (`U` / `Shift+U`):** Anında kare dondurma, kare kare ilerleme, eğik kamera açısı, alan derinliği, canlı yüz ifadesi seçimi, sahneye duyarlı otomatik ışık ve taşınabilir özel stüdyo ışıkları.
- **Görünüm, 37 kanallı vücut şekillendirme ve kayıtlı karakterler (1:1):** Yerleşik soyunma/giyinme, 36 yerel vücut morfu ve doğrudan kemik düzeyinde göğüs kaldırma (`±%200`), bağımsız çalışan "Kirlenme" seçeneği, **VicePeds (`F3`)** uyumu ve NPC'leri birebir kaydetme/oluşturma.
- **Sinematik kamera yönetmeni, birinci şahıs ve serbest kamera (`C` / `'`):** Sahneye duyarlı 6 çekim tipi, orgazmda otomatik yakın çekim, duvar çarpışmasında geri çekilme, el kamerası salınımı, ufuk sabitlemeli göz kamerası, uçuş/yörünge modları ve fare tekerleğiyle yakınlaştırma ve boştayken (AFK) devreye giren kameranın bastırılması.
- **Akıllı sahne arama (`K`) ve arayüzü gizleyerek gezinme (`H`):** Sırasız çok sözcüklü arama, aşama/paket/kategori filtreleri (`R`), sıraları yerinde açma (`X`), kadro ön ayarları, kompakt arayüz ve tüm arayüzü gizleyip `↑/↓` + `Enter` ile sahne değiştirme.
- **13 arayüz dili ve oyun içi tuş atama:** Türkçe, İngilizce, Rusça, Fransızca, Almanca, İtalyanca, İspanyolca, Portekizce, Lehçe, Korece, Japonca, Basitleştirilmiş ve Geleneksel Çince; dil otomatik algılanır veya oyun içinden seçilir. Ayarlar `OStimGTA.ini` dosyasına kaydedilir. Bazı metinler henüz yalnızca İngilizce veya Rusça görünür.
- **Çoklu yükleyici ve mod uyumu:** **ViceHook** (`mods\`), **VISE** (`plugins\`, `.vise-hot` gölge kopyalı canlı yeniden yükleme dahil) ve **Linux PengVIn** (`libostimgta.so`) üzerinde; `Kerosene.asi`, `VISF`, `VicePeds` ve `BBC Mods` ile birlikte çalışır.

---

## Gereksinimler

- **Grand Theft Auto VI (Xbox Series derlemesi `1.0.2.1`)**; **VODKA**, **Larp**, **VIctory**, **Darner** veya **Linux PengVIn** ile.
- **Mod yükleyici (aşağıdakilerden biri):**
  - **VISE** veya **ViceHook** (`>= 0.3.2`); biri yeterlidir (VISE, ViceHook'u zaten içerir).
  - **VISE (VI Script Extender)** ([letilav0/VISE](https://github.com/letilav0/VISE/releases)): `OStimGTA.asi` dosyasını ve `OStimGTA\` klasörünü VISE'ın `plugins\` klasörüne kurun; `vise.ini` içinde `enable_overlay = true` olduğundan emin olun (yeni VISE kurulumlarında varsayılandır).
  - **PengVIn (Linux):** `./build_pengvin.sh` ile `libostimgta.so` dosyasını derleyin; `dist/pengvin/ostimgta/` ve `OStimGTA/` varlık klasörünüzü PengVIn'in `mods/` klasörüne kopyalayın.
- **Bağımsız çalışır:** Harici anatomi veya trainer modu (ör. `Kerosene.asi`) gerekmez; kuruluysa tamamen uyumludur.

---

## Linux / PengVIn kurulumu (Steam Deck ve masaüstü Linux)

> [!IMPORTANT]
> **Linux/PengVIn için iki parça gerekir:**
> 1. `OStimGTA_PengVIn_v*.zip` içindeki (veya `install_pengvin.sh` ile derlenen) **yerel Linux eklentisi** (`mod.toml` + `libostimgta.so`) **VE**
> 2. **`OStimGTA/` varlık klasörü** (`animations/`, `data/`, `icons/`, `sounds/`, `translations/`).
>
> `OStimGTA_PengVIn_v*.zip` **yalnızca yerel ikili dosyayı** içerir; animasyon veya varlık içermez. `OStimGTA/` klasörünü oluşturmadan yalnızca bu zip'i içe aktarırsanız günlükte `failed to find assets` görünür.

### A seçeneği: Otomatik kurulum (önerilir)
Oyunu kapatın, depoyu klonlayın ve kurulum betiğini çalıştırın (`git`, `g++` 11+, `python3` 3.11+, `numpy` ve `pillow` gerekir):
```bash
git clone https://github.com/charleskleinman/OStimGTA.git
cd OStimGTA
bash install_pengvin.sh
```
- İlk çalıştırmada `libostimgta.so` derlenir, açık lisanslı **OStimNG** temel paketi indirilip `OStimGTA/` klasörüne dönüştürülür ve her şey `config.toml` içindeki PengVIn `title.mods` klasörüne kurulur. Windows kurucusu veya ViceHook gerekmez.
- Sonraki çalıştırmalar, kurulu paketlerinize veya `OStimGTA.ini` dosyasına dokunmadan `libostimgta.so` dosyasını günceller.
- Standart dışı yollar için `PENGVIN_MODS=/path/to/mods` (isteğe bağlı olarak `pengvin_mod.h` içeren `PENGVIN_SDK_INCLUDE=/path/to/include`) ayarlayın; aksi halde depodaki `pengvin/include/pengvin_mod.h` kullanılır.

### B seçeneği: Hazır `OStimGTA_PengVIn_v*.zip` ile elle kurulum
1. [GitHub Releases](https://github.com/charleskleinman/OStimGTA/releases/latest) sayfasından (veya [GitGud yansısından](https://gitgud.io/charleskleinman/OStimGTA/-/releases)) hem `OStimGTA_PengVIn_v*.zip` hem de ana `OStimGTA_v*.zip` dosyasını indirin.
2. `OStimGTA_PengVIn_v*.zip` dosyasını PengVIn `mods/` klasörüne açın; `<pengvin_mods>/ostimgta/mod.toml` ve `<pengvin_mods>/ostimgta/libostimgta.so` oluşmalıdır.
3. `OStimGTA/` varlık klasörünü iki yoldan biriyle oluşturun:
   - **Doğrudan Linux'ta:** `OStimGTA_v*.zip` dosyasını açın, `python3 _installer/launcher.py` (git'ten `python3 tools/launcher.py`; `python3-tk` gerekir) komutunu çalıştırın, hedef olarak `<pengvin_mods>/ostimgta/` klasörünü gösterin, paketleri seçin ve **Kur / Güncelle**'ye tıklayın.
   - **Windows / Wine / Steam Deck masaüstü ile:** `OStimGTA_Installer.exe` dosyasını çalıştırın, ardından oluşan `OStimGTA/` klasörünü `<pengvin_mods>/ostimgta/OStimGTA/` konumuna kopyalayın.
4. Klasör ağacının **tam olarak** şöyle olduğunu doğrulayın:

```text
<pengvin_mods>/
  ostimgta/
    mod.toml
    libostimgta.so
    OStimGTA/          # ZORUNLU: animations/, data/, icons/, sounds/, translations/
```

5. PengVIn'de kapalıysa **OStimGTA**'yı etkinleştirin, GTA VI'yı başlatın ve menüyü açmak için `;` tuşuna (oyun kolunda `LB+RB`) basın.

## Windows kurulumu

> [!TIP]
> **Adım adım kurulum ve başlatma videosu:** https://pixeldrain.com/u/2oA1WWfi

1. Sürüm arşivini [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases/latest) sayfasından (veya [**GitGud yansısından**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)) indirip açın.
2. **`OStimGTA_Installer.exe`** dosyasını çalıştırın.
3. Hedef klasörü doğrulayın (**ViceHook** için `mods\`, genellikle `%LOCALAPPDATA%\VODKA\mods`; **VISE** için çalıştırıcınızın `plugins\` klasörü) ve **"OStimGTA.asi dosyasını kur / güncelle"** işaretli kalsın.
4. Eklentiyi ve temel OStimNG paketini kurmak için **Kur / Güncelle**'ye tıklayın. Daha fazla paket için pencerenin üstündeki içe aktarıcıya bir GitHub bağlantısı yapıştırın veya yerel `.zip` / `.7z` arşivi seçin.
5. GTA VI'yı başlatın. `OStimGTA.ini` ilk çalıştırmada otomatik oluşturulur.

---

## Varsayılan tuşlar (%65 klavye, tümü oyun içinden değiştirilebilir)

### Sahne dışında
| Tuş | İşlev |
|---|---|
| `;` — **kısa basış** | **Başlangıç menüsünü** açar (1P/2P/3P+, kadro ön ayarları, kayıtlı karakterler, görünüm, mobilya, ayarlar) |
| `;` — **≥ 1 sn basılı tutma** | Hemen **solo** sahne başlatır |

### Sahne sırasında
| Tuş | İşlev |
|---|---|
| `;` | **Sahne menüsünü** açar/kapatır |
| `End` | Sahneyi hemen bitirir |
| `'` | **Serbest kamera** (`Tab` / `O`: uçuş ↔ yörünge; `WASD` / `Space` `E` / `Ctrl` `Q`; `Z`/`X` veya `[`/`]`: FOV) |
| `C` | **Sinematik yönetmen → birinci şahıs (oyuncu başına) → kapalı** arasında geçer (`Tab` / `O`: sonraki çekim / POV; `[`/`]` veya tekerlek: FOV) |
| **Fare tekerleği** | Yakınlaştırır / uzaklaştırır |
| `,` / `.` | Hızı azaltır / artırır |
| `/` | **Taşıma ve Konum Düzenleyici**'yi açar/kapatır |
| `K` | **Sahne aramasını** açar/kapatır (`R`: aşama filtresi, `X`: sırayı aç) |
| `L` | **Oto Modu** açar/kapatır |
| `P` | **Geri çek / Doruk** |
| `J` | **Fotoğraf Modu**'nda kareyi dondurur |
| `U` / `Shift+U` | **Otomatik ışık** seçenekleri / **Fotoğraf ve ışık stüdyosu** |
| `-` | HUD'u gösterir / gizler |
| `H` | **Tüm OStim arayüzünü** gizler / gösterir |

Menüde gezinme: ok tuşları; `Enter` onaylar; `Backspace` / `Esc` geri döner veya kapatır.

---

## Değişiklik günlüğü

Sürüm notları için [**GitHub Releases**](https://github.com/charleskleinman/OStimGTA/releases) sayfasına (veya [**GitGud yansısına**](https://gitgud.io/charleskleinman/OStimGTA/-/releases)) bakın.

---

## Harici entegrasyon API'si (mod uyumluluk katmanı)

OStimGTA, üçüncü taraf GTA VI modları (**VISF**, **Intimacy**, **Adult Enterprise**, romantizm/suç/ekonomi eklentileri ve köprüler) için açık bir entegrasyon standardı olarak tasarlanmış, yalnızca başlık dosyasından oluşan sürümlü bir **C ABI** (`sdk/ostim_external_api.h`) sunar:

- Bağlama zamanında bağımlılık yoktur (Windows'ta `GetProcAddress(GetModuleHandleW(L"OStimGTA.asi"), "OStimGTA_GetExternalApi")`, Linux PengVIn'de `dlsym`).
- Çalışma zamanında yetenek anlaşması (`GetCapabilities()`), sahne kataloğu ve canlı durum sorguları, eşzamansız olay abonelikleri (`scene.*`, `actor.*`, `environment.*`) ve **mobilya ile konum çapası geçersiz kılmaları** (`OSTIM_CAP_SCENE_ANCHOR`).
- Tam belirtim ve C++ köprü örnekleri (İngilizce): [**`docs/EXTERNAL_API.md`**](docs/EXTERNAL_API.md).

---

## Topluluk, katkı ve destek

- **Resmî yansı (kod ve sürümler):** [gitgud.io/charleskleinman/OStimGTA](https://gitgud.io/charleskleinman/OStimGTA)
- **Yardım ve resmî mod sayfaları:** [SUPPORT.md](SUPPORT.md).
- **Kod, düzeltme veya çeviri katkısı:** [CONTRIBUTING.md](CONTRIBUTING.md).
- **Güvenlik sorunu bildirme:** [SECURITY.md](SECURITY.md).
- **Topluluk kuralları:** [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## Lisans ve emeği geçenler

OStimGTA, **GNU Genel Kamu Lisansı v3.0** ([LICENSE](LICENSE)) ile yayımlanır.  
Üçüncü taraf lisansları ve emeği geçenler için [NOTICE.md](NOTICE.md) dosyasına bakın:
- **ViceHook** (Ethan Aldrich), **GTA VI NativeDB** (`modpapi/scripthook-vi`), **Kerosene** (ACDevkit)
- Açık lisanslı animasyon paketleri: **OStim Standalone / OStimNG** (VersuchDrei, Sairion350, Qudix, Ace, Moon, Gus Crow, Keed), **OARE** (`acepleiades`, Frolique) ve **Sole Purpose** (`CallMeMoon`).
- Yazarlar tarafından açıkça izin verilenler (pakete dahil değildir, isteğe bağlı yerel içe aktarma): **NCK30** (`tetherball88` uyarlaması).
- Önizleme/tanıtım animasyonları (pakete dahil değildir, isteğe bağlı yerel içe aktarma): **FlufyFox**, **Mitos** ve **Mike24** (`Foamimi` uyarlamaları).
