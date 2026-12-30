# Plan d'optimisation — plateforme PI_FB (Pi Zero W, framebuffer)

> Document de suivi. Rédigé le 2026-09-14 à partir de la lecture de
> `include/FramebufferPlatform.h`, `lib/fb/`, `src/DrzEngine_PGE.cpp`, du chemin
> de rendu d'`olcPixelGameEngine.h`, de la configuration Buildroot
> (`~/sdk/buildroot`, noyau `output/build/linux-custom/.config`) et des mesures
> x86 de `widgetbench` / `gfx3dbench`. Couvre le backend `drzenginepgefb` tel
> qu'il tourne sur le Pi Zero W, c'est-à-dire les plateformes vanassistant
> `PI_FB` (Raspberry Pi OS, hôte ssh `pizerodev`) et `BUILDROOT` (image de
> production) : même code, systèmes différents (§2.8).
>
> **Rien n'a encore été mesuré sur la cible.** Le plan commence donc par
> l'outillage de mesure (lot 0), et chaque chiffre annoncé pour le Pi est une
> estimation marquée comme telle, à remplacer par une mesure (§11).
>
> Règles d'exécution (CLAUDE.md des deux dépôts) :
> - **Checkpoint avant chaque lot** : commit + tag `checkpoint` dans les deux
>   dépôts ; l'utilisateur valide visuellement sur le Pi et revient par
>   `git reset --hard checkpoint` si le rendu se dégrade.
> - **Baseline → modification → `--compare`**, jamais une mesure avant et une
>   après. Sous 3 % sur x86 c'est du bruit ; le seuil sur le Pi est à établir au
>   lot 0 (mono-cœur, interruptions wifi/USB : attendre 5 % ou plus).
> - **Image bit-identique** : `widgetbench --verify` sur `menu | road | park`
>   et `gfx3dbench --verify` (x86) pour tout ce qui touche au tracé (lots 2 et
>   3). Le lot 1 change ce qui arrive dans `/dev/fb0` (§5.1) : validation par
>   capture du framebuffer et contrôle visuel.
> - **Ni `include/olcPixelGameEngine.h` ni `lib/fb/**` ne sont modifiés**
>   (vendored). Les chemins rapides vivent dans `FramebufferPlatform.h`,
>   `DrzEngine_PGE.{h,cpp}` et `src/DrzGraphics.cpp`.
> - Chaque changement se documente dans `CHANGELOG.md` (rubrique
>   *Performance*) au moment où il est appliqué, avec la mesure Pi.

---

## Progression

| #   | Élément                                                        | Lot | Dépôt        | État       |
| --- | -------------------------------------------------------------- | --- | ------------ | ---------- |
| 0.1 | Instrumentation de frame (`DRZENGINE_FRAME_STATS`)              | 0   | drzengine    | 🔧 appliqué (2026-09-15, non exécuté sur cible) |
| 0.2 | `widgetbench` / `gfx3dbench` cross-compilés pour le Pi         | 0   | vanassistant | 🔧 binaires prêts (`BENCH_FB=ON`, `va_qemu.sh build-bench`), rendu ARM bit-identique à x86 sous QEMU ; à exécuter sur le Pi |
| 0.3 | Micro-banc `fb-present-bench` (chemin de présentation seul)    | 0   | vanassistant | 🔧 écrit (`tools/fb-present-bench`, 6 passes), tourne sous QEMU ; à exécuter sur le Pi |
| 0.4 | Relevé système sur cible (gouverneur, bpp, vsync, fréquence)   | 0   | —            | ⏳ à faire |
| 0.5 | Harnais QEMU `raspi0` (test fonctionnel FB sans le Pi)          | 0   | vanassistant | ✅ 2026-09-15 (`va_qemu.sh`, skill `vanassistant-qemu`) |
| 1.1 | `DisplayFrame()` : conversion directe RGBA → fb, sans fbg      | 1   | drzengine    | 🔧 appliqué, validé sous QEMU `raspi0` (bcm2708_fb RGB565, image correcte) ; reste le Pi réel |
| 1.2 | Vsync explicite, mesurable, désactivable                       | 1   | drzengine    | 🔧 appliqué (l'ioctl passe sous QEMU mais n'y bloque pas ; l'attente réelle reste à voir sur le Pi) |
| 1.3 | Page flipping (`FBIOPAN_DISPLAY`) ou tampon intermédiaire      | 1   | drzengine    | ⏳ décision (variante (c) en place, voir §5.3) |
| 1.4 | Retrait de `lib/fb` (fbgraphics)                               | 1   | drzengine    | ⏳ décision |
| 1.5 | Rotation et agrandissement (`DRZENGINE_FB_ROTATE`, `DRZENGINE_FB_SCALE`) | 1 | drzengine | 🔧 appliqué (2026-12-30, éteint par défaut ; à voir sur la uConsole) |
| 1.6 | Limite de cadence facultative (`DRZENGINE_FB_MAX_FPS`)          | 1   | drzengine    | 🔧 appliqué (2026-12-30, éteint par défaut ; à voir sur la uConsole) |
| 2.0 | `GetPixelBuffer()` nul hors mode `NORMAL`                      | 2   | drzengine    | 🔧 appliqué (`--verify` identique) |
| 2.1 | `FillRect` : spans ligne par ligne (`NORMAL`, `MASK`, `ALPHA`)  | 2   | drzengine    | 🔧 appliqué (`--verify` + 4000 cas vs PGE) |
| 2.2 | `DrawSprite` / `DrawPartialSprite` : blit ligne par ligne      | 2   | drzengine    | 🔧 appliqué (`--verify` + 4000 cas vs PGE) |
| 2.3 | Texte : `_drawChar` par le tampon de pixels                    | 2   | drzengine    | 🔧 appliqué (`--verify` identique) |
| 2.4 | `DrawLine` / `DrawRect` : segments horizontaux et verticaux    | 2   | drzengine    | 🔧 appliqué (`--verify` + 4000 cas vs PGE) |
| 2.5 | `PixelGameEngineApp final`, `DrawPixel` sans reconstruction     | 2   | drzengine    | 🔧 appliqué |
| 3.1 | Baseline `gfx3dbench` sur le Pi, découpage géométrie / remplissage | 3 | —          | ⏳ à faire |
| 3.2 | Divisions et `sqrtf` sur VFPv2 dans le chemin par triangle      | 3   | drzengine    | ⏳ à faire |
| 3.3 | Scène 3D du menu : fréquence de rendu, profondeur locale       | 3   | vanassistant | ⏳ décision |
| 4.1 | Gouverneur CPU `performance` (700 → 1000 MHz)                   | 4   | vanassistant | ⏳ à faire |
| 4.2 | `framebuffer_depth=32` : à mesurer contre 16 bpp               | 4   | vanassistant | ⏳ décision |
| 4.3 | Cadence cible (60 ou 30 FPS) et budget CPU pour la voix        | 4   | vanassistant | ⏳ décision |
| 4.4 | Drapeaux de compilation ARM (`-mcpu`, LTO)                     | 4   | les deux     | ⏳ à faire |

Légende : ⏳ à faire · ⏳ décision (attend l'utilisateur, §10) · 🔧 appliqué
(en attente de validation visuelle) · ✅ validé · ❌ abandonné (motif au
journal).

Ordre : lot 0 (tout), puis 4.1 tout de suite (une ligne, sans code), puis
lot 1 → lot 2 → lot 3. Les décisions 4.2 et 4.3 se prennent avec les chiffres
du lot 1 en main.

**État au 2026-09-15** : le Pi n'étant pas sur le réseau, tout ce qui se
prouve sans lui a été appliqué en un seul lot (0.1, 1.1, 1.2, 2.0-2.5), état
précédent taggé `checkpoint-beforefbplan` dans les deux dépôts. À la
reconnexion du Pi, dans l'ordre : 0.4 (relevé système), 4.1 (gouverneur),
lancer le binaire `-DDRZENGINE_FRAME_STATS=ON` par ssh et lire la ligne
`drzengine frame stats`, contrôle visuel des quatre pages (couleurs : plus
d'assombrissement d'un LSB ; latence : une frame de moins), puis 0.2/0.3
pour avoir des chiffres avant/après par page. Si l'écran est noir ou faux :
`git reset --hard checkpoint-beforefbplan` dans les deux dépôts, et lire la
ligne `PGE Framebuffer: ... bpp, ... layout` de stdout — elle dit quel
convertisseur a été choisi (§5.1).

---

## 1. Contexte

### 1.1 La cible

- **BCM2835** : un cœur ARM1176JZF-S à 1 GHz (`arm_freq`), **700 MHz en
  gouverneur `powersave`** (§2.8), in-order, pas de NEON, VFPv2 (division et
  racine ~19 cycles, non pipelinées), caches L1 16 Ko I / 16 Ko D, L2 128 Ko
  côté GPU. Comptez 15 à 40 fois plus lent qu'un cœur x86 de bureau sur ce
  code scalaire, davantage sur le flottant.
- **Framebuffer firmware `bcm2708_fb`** (`CONFIG_FB_BCM2708=y`, `CONFIG_DRM_VC4=m`
  non chargé), 320×240 (`framebuffer_width/height` dans `config.txt`), **16 bpp
  RGB565 par défaut** (`framebuffer_depth` absent), mémoire GPU mappée
  write-combine (écritures séquentielles correctes, **lectures très lentes**).
  Le driver implémente `FBIO_WAITFORVSYNC` (mailbox firmware) et
  `FBIOPAN_DISPLAY`.
- Sortie HDMI ou composite : vsync à 60 Hz (ou 50 Hz en PAL).
- Noyau 6.1.93, `HZ=100`, `PREEMPT_VOLUNTARY`. Un seul cœur pour le rendu, la
  voix (SAM + callback miniaudio), la série et le système.

### 1.2 Le chemin d'une frame aujourd'hui

```
olc::PixelGameEngine::EngineThread            olcPixelGameEngine.h:3861   boucle sans pause
  olc_CoreUpdate                              :3896
    OnUserUpdate -> DrzEngine::Loop -> app     (widgets -> IDrzGraphics -> DrzEngine_PGE -> pge->Draw)
      draw target olc::Sprite 320x240 RGBA8888 = 307 Ko
    UpdateViewport / ClearBuffer / PrepareDrawing / DrawLayerQuad   no-ops (48ae37e)
    LinuxFBGRenderer::DisplayFrame            FramebufferPlatform.h:142
      76 800 x { spr->GetPixel(x, y)          bornes + copie de Pixel
                 fbg_pixela(b, g, r, a) }     fbgraphics.c:726  appel non inlinable (C, autre TU),
                                                                3 lectures-modifications-écritures
                                              -> back_buffer fbg RGB24 = 230 Ko
      fbg_draw                                fbg_fbdev.c:172
        ioctl FBIO_WAITFORVSYNC               :177  bloque jusqu'au prochain vsync
        16 bpp : 76 800 x conversion 24->16 octet par octet vers le fb mmap   :181-193
        32 bpp : memcpy 307 Ko vers le fb mmap                                 :196
        ... depuis disp_buffer = la frame PRECEDENTE (voir 2.1)
      fbg_flip                                :201  swap + gettimeofday (fbg_computeFramerate)
    SetWindowTitle une fois par seconde       :4023  std::cout "... FPS: n"
```

### 1.3 Ce que l'on sait (x86) et ce que l'on ne sait pas (Pi)

`widgetbench --frames 500` (x86, `-O2`, 320×240, 2026-09-14) :

| Page      | Frame   | Où va le temps                                                     |
| --------- | ------- | ------------------------------------------------------------------ |
| menu      | 0,33 ms | `WidgetJ7Scene3d` 94 % (GFX3D), `Starfield` 3 %                    |
| road      | 0,23 ms | `RoadWidget` 55 % (spans `FillRect` h=1 en `ALPHA`, sprite en `MASK`), `DistanceWidget` 17 %, `CompassWidget` 8 % (sprites partiels) |
| assistant | 0,11 ms | 100 % texte (`_drawChar` pixel par pixel)                          |
| park      | 0,005 ms| rien — page statique, utile comme référence                        |

`gfx3dbench` : 0,211 ms par frame (J7, `--direct`), géométrie ≈ remplissage.

Ces chiffres excluent `DisplayFrame()` (les bancs rendent dans un
`olc::Sprite`, jamais dans un fb) et ne donnent que la **répartition** ; le
rapport x86 → ARM11 n'est pas uniforme (flottant, mémoire, appels virtuels).
Sur le Pi on ne connaît ni le FPS effectif, ni la part de `DisplayFrame()`, ni
si le vsync bloque réellement. D'où le lot 0.

---

## 2. Diagnostic

### 2.1 `DisplayFrame()` : trois passes par pixel, un blend inutile, une frame de retard

- **Où** : `include/FramebufferPlatform.h:142-152`, `lib/fb/src/fbgraphics.c:726-736`,
  `lib/fb/src/fbg_fbdev.c:172-218`.
- **Constat** :
  - `spr->GetPixel(x, y)` (`olcPixelGameEngine.h:1606`) teste `modeSample` et
    quatre bornes par pixel, alors que la boucle parcourt exactement le sprite.
  - `fbg_pixela()` est en C dans une autre unité (pas de LTO) : un appel par
    pixel, deux multiplications d'adresse, puis trois
    `(a*c + (255-a)*old) >> 8` — lecture-modification-écriture d'un tampon que
    l'on écrase entièrement. Avec `a = 255` cela donne `255*c >> 8 = c - 1` :
    **chaque canal non nul est assombri d'un LSB** (le « slightly darkening »
    du changelog).
  - `fbg_fbdevSetup(fbdev, 0)` (`FramebufferPlatform.h:26`) désactive le page
    flipping ; en 16 bpp fbg le refuse de toute façon (`fbg_fbdev.c:74-78`) et
    travaille en RGB24 : `fbg_fbdevDraw` reconvertit ensuite chaque pixel en
    RGB565 **octet par octet** vers la mémoire write-combine (`:181-193`).
  - `fbg_draw` copie `disp_buffer`, et c'est `fbg_flip` (appelé après) qui
    échange les tampons : **la frame affichée est celle du tour précédent**.
    Avec le vsync, la latence visuelle est de deux frames.
- **Coût estimé** (à confirmer en 0.3) : ~50 instructions/pixel pour la
  première passe, ~15 pour la conversion, soit ~5 M instructions par frame →
  **5 à 7 ms à 700 MHz**, sur un budget de 16,7 ms. Probablement le premier
  poste de la plateforme, et il est payé par toutes les pages.

### 2.2 Le vsync fixe le plafond, donc le FPS n'est pas la métrique

- **Où** : `lib/fb/src/fbg_fbdev.c:175-178`.
- **Constat** : `FBIO_WAITFORVSYNC` est défini dans les deux sysroots et
  `bcm2708_fb` l'implémente : chaque `fbg_draw` bloque jusqu'au vsync. Le FPS
  affiché ne peut dépasser le taux de rafraîchissement, et une frame qui
  dépasse 16,7 ms de calcul tombe d'un coup à 30 FPS (quantification vsync).
  Tant que le rendu tient dans le budget, le thread dort dans l'ioctl et le
  CPU est libre pour le reste.
- **Conséquence** : mesurer le **temps CPU par frame** (application + présentation,
  hors attente vsync), pas le FPS. Le FPS ne sert qu'à vérifier que le vsync
  est actif (≈ 60 ou 50 constant).
- Si le vsync n'est pas actif (fb DRM sur `pizerodev` par exemple, §2.8), la
  boucle `EngineThread` tourne sans pause (`olcPixelGameEngine.h:3861`) :
  100 % du seul cœur, la voix et la série en pâtissent.

### 2.3 Primitives 2D de PGE : un appel virtuel par pixel, en colonnes

- **Où** : `olcPixelGameEngine.h:2152` (`Draw`), `:2422` (`FillRect`), `:2756`
  et `:2793` (`DrawSprite`, `DrawPartialSprite`). Appelées par
  `DrzEngine_PGE::FillRect/DrawSprite/DrawPartialSprite` (`src/DrzEngine_PGE.cpp`).
- **Constat** : `FillRect` et les deux blits de sprite itèrent **`x` à
  l'extérieur, `y` à l'intérieur** : chaque pixel est à 1 280 octets du
  précédent, ce qui défait les 16 Ko de cache L1 sur toute forme un peu large.
  Chaque pixel passe par `Draw()` (virtuel, test du mode de pixel, bornes)
  et, pour les sprites, par `GetPixel()` (bornes à nouveau, copie). En mode
  `ALPHA`, `Draw()` fait le blend en flottant (`:2167-2176`).
- **Qui paie** : la page `road` presque entièrement (`RoadWidget` : spans
  `FillRect(x, y, w, 1)` en `ALPHA` par ligne de route + sprite J7 en `MASK` ;
  `DistanceWidget`, `CompassWidget`, `IconWidget` : sprites partiels).
  22 appels `FillRect`, 11 `DrawSprite`/`DrawPartialSprite` dans l'app.

### 2.4 Texte : deux appels virtuels par pixel de glyphe

- **Où** : `src/DrzGraphics.cpp:116` (`_drawChar`) → `instance->DrawPixel()`
  (virtuel, `IDrzGraphics`) → `pge->Draw()` (virtuel) → `SetPixel()` (bornes).
- **Qui paie** : la page `assistant` (100 % texte), les menus, les
  compteurs. Le rasteriseur a déjà le tampon direct à sa disposition
  (`GetPixelBuffer()`), mais la règle actuelle interdit de l'utiliser hors du
  rasteriseur 3D parce qu'il ignore `SetPaintMode` — voir 2.0 (§6) pour lever
  cette restriction proprement.

### 2.5 Pipeline 3D sur VFPv2

- **Où** : `src/gfx3d.cpp` (94 % de la page `menu`).
- **Constat** : optimisé et vérifié sur x86 (−28,6 % puis −7 %), jamais mesuré
  sur ARM. Sur VFPv2 les divisions et `sqrtf` coûtent ~19 cycles non
  pipelinés : la part « géométrie » (transformation, `Vec_Normalise` des
  triangles éclairés, projection avec sa division par `w`) pèse sûrement plus
  que la moitié observée sur x86. `ClearDepth()` est un `memset` de 307 Ko par
  frame (`:712`) pour une scène qui n'occupe qu'un rectangle du menu.
- Note : l'entrée *Known issues* du changelog « `PipeLine::Render` allocates
  per frame, and a `std::list` per triangle » est **obsolète** — corrigée dans
  `a85e0ef` (deux tampons de pile, `gfx3d.cpp:1032-1040`), l'entrée n'a pas été
  retirée. À déplacer au prochain commit qui touche le changelog.

### 2.6 Drapeaux de compilation

- `PI_FB` (toolchain `~/sdk/crosspigcc/toolchain.cmake`) : `-march=armv6
  -mfpu=vfp -mfloat-abi=hard -marm`, `CMAKE_BUILD_TYPE` vide → drzengine force
  `-O2 -fno-math-errno` (`DRZENGINE_OPTIMIZE`), l'app reçoit `-O2` de
  `PLATFORM_CXX_FLAGS`. Correct. (Le `build.pifb/compile_commands.json` de
  l'utilisateur date d'avant tout cela — `-g` seul, pas de `gfx3d.cpp` — ne
  pas s'y fier.)
- `BUILDROOT` : `Release`, `-O2` du toolchainfile Buildroot
  (`BR2_OPTIMIZE_2`, `-mcpu=arm1176jzf-s`), plus `-fno-math-errno`. Correct.
- Pas de LTO : la frontière C/C++ avec fbgraphics n'est jamais inlinée (sans
  objet après 1.1). `PixelGameEngineApp` n'est pas `final`, donc `pge->Draw()`
  n'est jamais dévirtualisé alors que sa définition est dans la même unité
  (`OLC_PGE_APPLICATION` dans `DrzEngine_PGE.cpp`).

### 2.7 Autres postes par frame, mineurs

- `StartSystemEventLoop` : le thread principal se réveille toutes les 10 ms
  pour tester `olc_IsRunning()` (`FramebufferPlatform.h:86-91`). Négligeable.
- `fbg_computeFramerate` : un `gettimeofday` par `fbg_flip`. Disparaît avec 1.1.
- `SetWindowTitle` : un `std::cout << ... << std::endl` par seconde, redirigé
  vers `/dev/null` par le script de lancement. Négligeable — mais c'est le seul
  compteur de FPS disponible aujourd'hui, et il est perdu.
- `DrzEngine_PGE::DrawPixel` reconstruit un `olc::Pixel` à partir des quatre
  composantes d'un `Color` de même disposition mémoire. Micro.

### 2.8 Côté système : le Pi tourne à 700 MHz et sur le chemin fb le plus lent

- **Gouverneur** : `CONFIG_CPU_FREQ_DEFAULT_GOV_POWERSAVE=y` dans le noyau de
  l'image, `raspberrypi-cpufreq` intégré, et ni `S01a_vanassistant` ni
  `post-build.sh` ne changent le gouverneur ; `config.txt` n'a pas de
  `force_turbo`. Sur l'image Buildroot **l'app tourne donc à la fréquence
  minimale (700 MHz)**, soit 30 % de perdu partout. Sur Raspberry Pi OS
  (`pizerodev`) le gouverneur par défaut est `ondemand` : les deux systèmes ne
  mesurent pas la même chose tant que ce n'est pas fixé.
- **Profondeur du fb** : 16 bpp par défaut → chemin RGB24 + conversion de
  fbgraphics (§2.1). 32 bpp (`framebuffer_depth=32`,
  `framebuffer_ignore_alpha=1`) donnerait le `memcpy`, au prix du double de
  trafic vers la mémoire GPU (307 Ko contre 153 Ko par frame). Après 1.1 la
  conversion RGB565 coûte ~8 instructions par pixel : le choix se mesure (4.2).
- **Deux systèmes** : `pizerodev` (Raspberry Pi OS, sysroot crosspigcc, X11 et
  GL disponibles) sert au développement ; l'image Buildroot est la production.
  Même CPU, mais gouverneur, driver fb (firmware ou DRM selon
  `dtoverlay=vc4-kms-v3d`), profondeur et glibc peuvent différer : **les
  chiffres du chemin de présentation se prennent sur les deux**, ceux du
  rendu applicatif (bancs) se transfèrent une fois le gouverneur fixé.

---

## 3. Principes

1. **Mesurer sur la cible avant de toucher au code.** Le lot 0 livre la
   baseline ; sans elle, aucun des lots suivants n'est ordonnable.
2. **Retirer du travail plutôt qu'échanger de la précision contre de la
   vitesse.** Tout ce qui est proposé ici supprime des passes, des appels ou des
   tests par pixel ; rien ne réduit la qualité du rendu. Seule exception
   documentée : 1.1 supprime un assombrissement d'un LSB qui était un défaut.
3. **Une modification = une mesure**, `--compare` contre la baseline, seuil de
   bruit du Pi établi au lot 0, trois répétitions.
4. **Image identique** prouvée par `--verify` (x86) pour tout changement dans
   le tracé ; capture de `/dev/fb0` pour la présentation.
5. **Rien dans le code vendored.** Si un chemin de PGE est trop lent, on le
   contourne dans `DrzEngine_PGE` en reproduisant exactement son arithmétique.
6. **Le pointeur direct reste réservé au mode `NORMAL`** : 2.0 le garantit
   par construction au lieu de le demander par une règle.

---

## 4. Lot 0 — Mesurer

### 0.1 Instrumentation de frame dans le moteur

- **Quoi** : option CMake `DRZENGINE_FRAME_STATS` (OFF par défaut, aucun coût
  quand elle est OFF) qui chronomètre dans `PixelGameEngineApp::OnUserUpdate`
  le temps de `DrzEngine::Loop` (application) et, dans
  `LinuxFBGRenderer::DisplayFrame`, la conversion, l'attente vsync et la
  copie séparément. Impression sur `stderr` toutes les 5 s :
  `app 3.2 ms | convert 5.1 | vsync 8.0 | copy 0.3 | 60 fps`, moyennes et p95.
- **Pourquoi d'abord** : c'est la seule mesure de bout en bout sur la vraie
  app, avec le vrai fb, et elle sépare ce qui est CPU de ce qui est attente.
- **Sur le Pi** : lancer à la main par ssh (`ssh pizerodev`, stderr dans un
  fichier), page par page (rester 30 s sur chacune), gouverneur fixé (0.4).

### 0.2 `widgetbench` et `gfx3dbench` cross-compilés pour le Pi

- **Quoi** : configurer `vanassistant/tools/widget-bench` et `gfx3d-bench` avec
  `-DCMAKE_TOOLCHAIN_FILE=~/sdk/crosspigcc/toolchain.cmake` (le sysroot a
  X11, GL et libpng, donc `drzenginepge` se lie ; les bancs n'appellent jamais
  `Start()` et n'ouvrent rien), copier sur `pizerodev`, exécuter avec `--json`.
  Baselines datées conservées dans `docs/` de ce plan (§11), pas dans le dépôt
  de code.
- **En place (2026-09-15)** : plutôt que la saveur X11, les deux bancs ont une
  option CMake `BENCH_FB=ON` qui lie `drzenginepgefb` — aucune dépendance
  X11/GL, et c'est le code que l'app exécute sur la cible — et
  `BENCH_OUTPUT_DIR` pour ne pas écraser le binaire x86. `va_qemu.sh
  build-bench` (vanassistant) les cross-compile avec la **toolchain Buildroot**
  (v6KZ / VFPv2 propres, exécutables sur l'image de prod), `va_qemu.sh bench`
  les fait tourner sous QEMU avec `--verify` contre des enregistrements x86 :
  `menu`, `road`, `park` et `J7_body.obj` sont **bit-identiques entre x86
  (SSE) et ARM (VFPv2 émulé)**, 30 frames hashées et 8 frames entières
  comparées. À confirmer sur le vrai VFP (mode IEEE identique attendu, pas de
  flush-to-zero sous Linux), mais la promesse « bit-identique ou 1 LSB » du
  lot 3 a désormais un outil. La même config avec la toolchain `crosspigcc`
  compile aussi (pour `pizerodev`) ; ses binaires, comme `vanassistant.pi_fb`,
  portent l'attribut ELF `Tag_CPU_arch: v7` hérité du `crtbegin.o` du
  gcc-cross Debian (défaut `armv7-a+fp`) alors que tout le code est compilé
  `-march=armv6` — aucune instruction v7 dans le binaire (vérifié par
  désassemblage) ; sans effet à l'exécution, mais 4.4 ne le changera pas.
- **Livre** : le coût par page et par widget **sur ARM11**, hors présentation,
  et le seuil de bruit réel du Pi (`--frames 1000`, trois passes).
- **Limite** : ne mesure pas `DisplayFrame()` — c'est l'objet de 0.3.

### 0.3 Micro-banc `fb-present-bench`

- **Quoi** : `vanassistant/tools/fb-present-bench/`, sur le modèle des deux
  autres (réutilise `tools/common/bench_common.h`), lié à `drzenginepgefb`.
  Remplit un `olc::Sprite` 320×240 d'une mire (dégradés + texte figé),
  présente N frames par le chemin courant (`DisplayFrame()` tel quel) puis par
  chaque candidat de 1.1/1.3, avec et sans attente vsync (`--no-vsync`), et
  imprime ms/frame. Tourne uniquement sur le Pi ; se compile aussi sur x86
  contre `/dev/fb0` (LINUX_FB) pour vérifier qu'il se lance.
- **Livre** : la part réelle de 2.1 dans la frame, et une comparaison A/B
  propre pour les décisions 1.3 et 4.2.
- **En place (2026-09-15)** : `vanassistant/tools/fb-present-bench`
  (`fbpresentbench`), six passes sur une mire fixe — `convert-ram`
  (conversion seule, RAM cachée), `convert-fb` (conversion directe dans le fb
  mappé, sans vsync : le chemin actuel moins l'attente), `memcpy-fb` (bande
  passante brute vers le fb), `current` (`LinuxFBGRenderer::DisplayFrame()`
  tel quel, vsync inclus sauf `--no-vsync`), `ram+memcpy` (candidat (b)),
  `flip` (candidat (a) : `yres_virtual` doublé, `FBIOPAN_DISPLAY` ; en
  dernier car `FBIOPUT_VSCREENINFO` fait réallouer le fb par `bcm2708_fb`,
  écran noir et anciens mappings périmés). `--json` / `--compare` comme les
  autres bancs, `--hold N` garde la mire à l'écran. Instancie
  `LinuxFBGPlatform` / `LinuxFBGRenderer` lui-même : les `olc::platform` /
  `olc::renderer` de PGE sont `static` à portée de namespace, donc privés à
  l'unité de compilation de la bibliothèque. Sous QEMU les six passes
  tournent (le fb émulé accepte le flip) et la mire est juste
  (`build.qemu/bench_shot.png`) ; aucun chiffre n'en sort.

### 0.5 Harnais QEMU `raspi0` — en place

Sans le Pi, la version framebuffer se teste fonctionnellement sous
`qemu-system-arm -M raspi0` : l'image Buildroot complète démarre, le vrai
pilote `bcm2708_fb` du noyau expose un fb 320×240 16 bpp RGB565 identique à
celui du Pi, et l'écran émulé se capture en PNG par le moniteur QEMU.
Côté vanassistant : `.claude/scripts/va_qemu.sh` (`build | image | headless |
run | all`) et la skill `vanassistant-qemu`, qui liste les pièges de `raspi0`
(pas de firmware donc `config.txt` ignoré, oops `bcm2835-power` à
blacklister, console sur `ttyAMA1`, tick timer perdu sans `-icount`).
**Aucune valeur de performance** n'en sort : émulation TCG à horloge
synthétique. Ce que ça prouve : que le device s'ouvre, quelle disposition le
convertisseur choisit, que l'image est juste et que l'app vit.

### 0.4 Relevé système sur cible

À exécuter sur `pizerodev` **et** sur l'image Buildroot, et consigner au §11 :

```sh
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor scaling_cur_freq   # 2.8
vcgencmd measure_clock arm ; vcgencmd get_config int | grep -i 'freq\|turbo'
fbset -i                                   # bpp, line_length, yres_virtual
grep -i "fb\|vc4" /proc/fb /proc/modules   # bcm2708_fb ou vc4drmfb ?
tvservice -s                               # mode et taux de rafraîchissement
/opt/vanassistant/vanassistant 2>&1 | head # ligne fbg_fbdevSetup : bpp, "16 bpp detected", page flipping
```

Le FPS de la ligne `SetWindowTitle` (visible si l'on ne redirige pas stdout)
confirme le vsync : constant à 60/50 = actif ; libre et plus haut = inactif.

---

## 5. Lot 1 — Présentation (`DisplayFrame`)

Gain attendu le plus important, commun à toutes les pages. Un seul
checkpoint pour le lot ; 1.1 et 1.2 vont ensemble, 1.3 et 1.4 sur décision.

### 1.1 Conversion directe du draw target vers le framebuffer

- **Où** : `include/FramebufferPlatform.h`, `LinuxFBGRenderer::DisplayFrame`.
- **Correctif** : lire `ptrPGE->GetDrawTarget()->GetData()` ligne par ligne
  (`uint32_t` RGBA, `r` en octet bas) et écrire directement dans le fb mappé
  (`fbdev_context->buffer`, `finfo.line_length`, `vinfo.yoffset`), avec un
  convertisseur choisi une fois à `CreateDevice()` d'après
  `vinfo.bits_per_pixel` et les `offset` de canaux :
  - 16 bpp RGB565 : `(r >> 3) << 11 | (g >> 2) << 5 | b >> 3`, deux pixels par
    écriture 32 bits ;
  - 32 bpp XRGB8888 : `r << 16 | g << 8 | b`, une écriture par pixel ;
  - autre disposition : chemin générique par décalages lus dans `vinfo`.
  Plus de `GetPixel`, plus de `fbg_pixela`, plus de tampon RGB24, plus de
  blend : ~8 instructions par pixel, une passe. **Jamais de lecture du fb**
  (write-combine).
  Le draw target peut être plus petit que le fb (`Construct` plus petit que
  `framebuffer_width`) : garder le clipping et le noircissement initial de
  `PrepareDevice()`.
- **Décal** : `DrawDecal` écrit aussi par `fbg_pixela` ; l'app n'utilise aucun
  décal et le chemin est déjà faux (il ne survit pas à `fbg_draw`). Le rendre
  no-op, commenté, plutôt que de le réécrire. *(Révisé depuis : la console PGE
  (F1) ne se dessine qu'en décals, `DrawDecal` rastérise donc en logiciel les
  quads alignés sur les axes ; voir `CHANGELOG.md`.)*
- **Latence** : présenter la frame que l'on vient de convertir (l'ordre
  draw/flip de fbg imposait une frame de retard).
- **Validation** : `fb-present-bench` avant/après ; capture
  `cat /dev/fb0 > page.raw` sur la page `park` (statique) avant et après, diff
  par script : chaque canal égal ou **+1 LSB (8 bits)** — la disparition de
  l'assombrissement, rien d'autre. `widgetbench --verify` inchangé par
  construction (le draw target n'est pas touché). Contrôle visuel des quatre
  pages sur le Pi.
- **Estimation** : 5-7 ms → < 1 ms par frame (§2.1), à confirmer.

### 1.2 Vsync explicite

- **Correctif** : l'`ioctl(FBIO_WAITFORVSYNC)` sort de fbg pour être appelé
  par `DisplayFrame` lui-même, chronométré par 0.1, et débrayable
  (`DRZENGINE_FB_NO_VSYNC=1` dans l'environnement, pour les bancs et pour
  mesurer le temps CPU réel sans quantification). S'il échoue (`ENOTTY` sur un
  fb DRM), le noter une fois et ne plus l'appeler.
- **Ordre** : rendu app → conversion → **attente vsync → écriture dans le fb**
  si l'on passe par un tampon intermédiaire (1.3 b), pour que l'attente
  n'absorbe pas la conversion ; en page flipping (1.3 a) l'attente précède le
  `FBIOPAN_DISPLAY`.

### 1.3 Page flipping ou tampon intermédiaire — décision D2

Deux implémentations de 1.1, à départager par `fb-present-bench` :

- **(a) Page flipping** : `yres_virtual = 2 × yres` (`FBIOPUT_VSCREENINFO`),
  conversion directement dans la page cachée, `FBIOPAN_DISPLAY` au vsync.
  Zéro copie, pas de tearing. `bcm2708_fb` le supporte, y compris en 16 bpp
  (c'est fbgraphics qui le refusait). À vérifier : que le pan soit bien
  synchronisé par le firmware, et le comportement d'un fb DRM.
- **(b) Tampon intermédiaire** : conversion dans 153 Ko de RAM cachée, puis
  `memcpy` vers le fb après le vsync. Une copie de plus (~0,3 ms), mais
  aucune dépendance à `yres_virtual`, et la fenêtre de tearing se réduit à la
  durée du `memcpy`.

Recommandation : viser (a), garder (b) comme repli automatique si
`FBIOPUT_VSCREENINFO` échoue.

**En place depuis le 2026-09-15 : variante (c)**, la plus simple — attendre le
vsync, puis convertir directement dans l'unique page visible, du haut vers le
bas. Les lignes sont écrites plus vite que le balayage ne les lit (< 1 ms
estimée pour 153 Ko contre 16 ms de balayage), donc pas de déchirure
attendue sur une seule page ; à confirmer à l'œil sur le Pi. (a) et (b)
restent des candidats si (c) déchire ou si le fb DRM de `pizerodev` ne
supporte pas le vsync.

### 1.4 Retrait de `lib/fb` — décision D1

Après 1.1, fbgraphics ne sert plus qu'à ouvrir `/dev/fb0`, lire `vinfo`/`finfo`
et mapper la mémoire : une soixantaine de lignes dans `FramebufferPlatform.h`
remplacent 2 600 lignes de C vendored, les définitions `WITHOUT_PNG/JPEG/
STB_IMAGE`, le `file(GLOB FBG_SOURCES)` et l'include path `lib/fb/include`
que vanassistant ajoute encore (aucune source de l'app n'inclut
`fbgraphics.h` — vérifié le 2026-09-14). Pas de gain de performance en soi ;
c'est une réduction de surface. À décider par l'utilisateur, séparément de
1.1.

---

## 6. Lot 2 — Primitives 2D dans `DrzEngine_PGE`

Tous bit-identiques par construction : chaque chemin rapide reproduit
l'arithmétique de PGE (copie en `NORMAL`, test `a == 255` en `MASK`, la
formule flottante de `Draw()` en `ALPHA`) en supprimant seulement l'appel
virtuel, les tests de bornes redondants et le parcours en colonnes.
Prouvé par `widgetbench --verify` sur `menu | road | park` (x86), mesuré sur
le Pi par 0.2. Un checkpoint pour le lot ; appliquer 2.0 puis un point à la
fois, mesure entre chaque.

### 2.0 `GetPixelBuffer()` nul hors mode `NORMAL`

- **Où** : `include/DrzEngine_PGE.h:120`.
- **Correctif** : retourner `nullptr` aussi quand `pge->GetPixelMode() !=
  olc::Pixel::NORMAL`. Le rasteriseur 3D retombe alors sur `DrawPixel` (qui
  honore le mode) au lieu d'ignorer silencieusement `SetPaintMode` ; le
  pointeur devient utilisable par le texte (2.3) sans exception à la règle.
  Mettre à jour le paragraphe correspondant de `CLAUDE.md` et du changelog
  (`GetPixelBuffer`).
- **Validation** : `--verify` inchangé — aucune page ne rend de 3D hors mode
  `NORMAL` : les trois widgets qui changent de mode repassent en `NORMAL`
  avant de rendre la main (`RoadWidget.h:132`, `SimpleGaugeWidget.h:56`,
  `DistanceWidget.h:149`). Un widget qui l'oublierait ne casserait pas
  l'image, il rendrait sa 3D par le chemin lent.

### 2.1 `FillRect`

- **Correctif** : clipper une fois, puis par ligne : `NORMAL` →
  `std::fill_n` sur `GetData()` ; `MASK` → `NORMAL` si `a == 255`, rien sinon ;
  `ALPHA` → boucle ligne par ligne avec la formule de `Draw()`. `CUSTOM` →
  PGE. Les spans `h = 1` de `RoadWidget` en profitent directement.

### 2.2 `DrawSprite` / `DrawPartialSprite`

- **Correctif** : clipper le rectangle source contre la cible, puis par ligne :
  `NORMAL` → `memcpy` ; `MASK` → copie conditionnelle par pixel, sans appel ;
  `ALPHA` → formule de `Draw()`. Le sprite J7 (`MASK`), les chiffres, la
  boussole, les icônes.
- **Attention** : la conversion `drz::graphics::Sprite*` → `olc::Sprite*`
  repose sur la disposition mémoire commune (CLAUDE.md, *Gotchas*) ; le chemin
  rapide lit `sprite->pColData` directement et dépend de la même hypothèse.

### 2.3 Texte par le tampon de pixels

- **Où** : `src/DrzGraphics.cpp:116`, `_drawChar`.
- **Correctif** : prendre `instance->GetPixelBuffer()` une fois par
  `DrawText` ; s'il est non nul, écrire `buf[y * w + x] = fg` avec clipping
  local, sinon `DrawPixel` comme aujourd'hui. Zéro appel virtuel par pixel.
  Dépend de 2.0.

### 2.4 `DrawLine` / `DrawRect`

- Segments horizontaux et verticaux → spans (2.1). Les obliques restent à PGE.
  13 + 4 appels dans l'app, gain modeste : à mesurer avant de le garder.

### 2.5 Micro

- `class PixelGameEngineApp final` : dévirtualise `pge->Draw()` dans les
  chemins restants (même unité de traduction). `DrawPixel` : `olc::Pixel`
  construit depuis `color.n` au lieu des quatre composantes. À ne garder que
  si le Pi le voit.

---

## 7. Lot 3 — 3D sur ARM (page `menu`)

### 3.1 Baseline

`gfx3dbench` cross-compilé (0.2), `--direct`, J7 à 320×240 puis aux
résolutions du protocole x86 pour séparer géométrie et remplissage. Si la
géométrie domine (attendu sur VFPv2), 3.2 ; sinon le remplissage passe déjà
par le pointeur direct et il reste peu à gagner sans changer d'algorithme.

### 3.2 Divisions et racines dans le chemin par triangle

- Compter les `/` et `sqrtf` par triangle survivant (projection, normalisation
  pour l'éclairage, interpolation) et n'en garder qu'un réciproque par
  triangle là où c'est possible. Bit-identique ou 1 LSB documenté par
  `--verify`, comme les optimisations précédentes.
- **Écarté** : `-ffast-math` (change les résultats sans contrôle), le
  point fixe (réécriture, pas d'identité possible).

### 3.3 Côté application — décision D3

- Rendre la scène J7 du menu à cadence réduite (une frame sur deux) ou
  seulement quand le modèle bouge ; `ClearDepth` limité au rectangle du
  widget (tampon de profondeur de la taille du widget, pas de l'écran). Les
  deux sont des changements vanassistant + une petite API drzengine
  (`ClearDepth(rect)`) : à décider avec 3.1 en main.

---

## 8. Lot 4 — Système et build (vanassistant / Buildroot)

Hors de ce dépôt mais dans le périmètre de la plateforme ; se journalise dans
le `CHANGELOG.md` de vanassistant.

### 4.1 Gouverneur CPU — une ligne, tout de suite

- `echo performance > /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor`
  dans `S01a_vanassistant` avant de lancer l'app (ou `force_turbo=1` dans
  `config.txt`, qui fige aussi les horloges GPU). Vérifier par
  `scaling_cur_freq` = 1 000 000. Le Pi Zero n'a pas de contrainte thermique à
  1 GHz. **+43 % de fréquence sur tout ce qui est CPU**, sans code.
  Faire la même chose sur `pizerodev` pendant les mesures.

### 4.2 16 ou 32 bpp — décision D4

Après 1.1, comparer avec `fb-present-bench` : RGB565 (conversion, 153 Ko
écrits) contre XRGB8888 (`framebuffer_depth=32` + `framebuffer_ignore_alpha=1`,
copie de mots, 307 Ko écrits). Garder le plus rapide ; le convertisseur gère
les deux.

### 4.3 Cadence cible et budget pour la voix — décision D3 bis

Avec le vsync, l'app fait 60 FPS ou tombe à 30. Une fois SAM audible
(`docs/audio-pi.md` côté vanassistant), le callback miniaudio partage le seul
cœur avec le rendu : un 30 FPS stable (présenter une frame sur deux, ou
attendre deux vsyncs) peut être préférable à un 60/30 oscillant, et libère la
moitié du CPU. À trancher avec les chiffres du lot 1 ; l'engine peut exposer
un `SetTargetFPS()` si l'app le demande.

### 4.4 Drapeaux ARM

- `-mcpu=arm1176jzf-s` dans `crosspigcc/toolchain.cmake` au lieu de
  `-march=armv6` (même jeu d'instructions, meilleur ordonnancement — Buildroot
  le fait déjà).
- LTO (`-flto`) entre l'app et la bibliothèque : à mesurer une fois, gain
  probablement faible après le lot 2.
- **Écarté** : `-O3` (I-cache de 16 Ko, le déroulage coûte plus qu'il ne
  rapporte sur ARM11), `-Os` sur les chemins chauds.

### 4.5 Notes sans effet sur la vitesse

- `gpu_mem_512=100` : 100 Mo réservés au GPU pour un fb de 153 Ko ; 32 Mo
  suffisent et rendent 68 Mo à Linux.
- Le FPS de PGE part dans `/dev/null` : 0.1 le remplace par une trace
  utilisable.

---

## 9. Écarté, et pourquoi

- **Rectangles sales dans `DisplayFrame`** (ne convertir que les lignes
  modifiées) : la comparaison avec la frame précédente coûte une passe
  mémoire de 307 Ko, du même ordre que la conversion de 1.1, et `Starfield`
  touche presque toutes les lignes sur `menu` et `road`. À reconsidérer
  seulement si, après 1.1, la présentation pèse encore et qu'une page
  statique domine l'usage.
- **Présentation par le GPU** (dispmanx, GLES) : l'écran fait 320×240, le CPU
  convertit ça en moins d'une milliseconde après 1.1 ; la dépendance à
  `/opt/vc/lib` n'est pas dans l'image Buildroot.
- **NEON** : ARMv6, pas de NEON. **Point fixe pour la 3D** : réécriture sans
  identité d'image possible.
- **Modifier `olcPixelGameEngine.h` ou `lib/fb`** : code vendored, deux copies
  de PGE entre les dépôts ; tout se fait par contournement dans le moteur.

---

## 10. Décisions en attente

| #  | Question                                                           | Quand                     |
| -- | ------------------------------------------------------------------ | ------------------------- |
| D1 | Retirer `lib/fb` (fbgraphics) après 1.1 ?                          | après validation du lot 1 |
| D2 | Page flipping (a) ou tampon intermédiaire (b) pour 1.3 ?           | résultats `fb-present-bench` |
| D3 | Scène 3D du menu à cadence réduite / profondeur locale (3.3) ?     | après 3.1                 |
| D3b| Cadence cible 60 ou 30 FPS, budget CPU pour la voix (4.3) ?        | après lot 1               |
| D4 | `framebuffer_depth` 16 ou 32 (4.2) ?                               | après 1.1                 |

---

## 11. Mesures

Temps CPU par frame, ms, hors attente vsync. Pi : gouverneur `performance`,
`--frames 1000`, médiane de trois passes. Colonnes à remplir au fil des lots.

| Étape                       | x86 `-O2` (2026-09-14) | Pi baseline (lot 0) | après lot 1 | après lot 2 | après lot 3 |
| --------------------------- | ---------------------- | ------------------- | ----------- | ----------- | ----------- |
| `DisplayFrame` (mire)       | —                      |                     |             |             |             |
| page `menu` (app)           | 0,33                   |                     |             |             |             |
| page `road` (app)           | 0,23                   |                     |             |             |             |
| page `assistant` (app)      | 0,11                   |                     |             |             |             |
| page `park` (app)           | 0,005                  |                     |             |             |             |
| `gfx3dbench` J7 `--direct`  | 0,211                  |                     |             |             |             |
| frame complète `menu` (0.1) | —                      |                     |             |             |             |

Relevé système (0.4) :

| Système       | Gouverneur / fréquence | Driver fb | bpp | vsync (`FBIO_WAITFORVSYNC`) | pan (`yres_virtual`) | rafraîchissement |
| ------------- | ---------------------- | --------- | --- | --------------------------- | -------------------- | ---------------- |
| `pizerodev`   |                        |           |     |                             |                      |                  |
| image Buildroot |                      |           |     |                             |                      |                  |

---

## 12. Journal

- **2026-12-30 (suite 2)** — 1.5 et 1.6 essayés sur la uConsole (`dd4dbfe`,
  CM4, à distance, bureau X affiché, d'autres compilations possibles) :
  l'image relue dans `/dev/fb0` est tournée dans le bon sens avec 90.
  `present` : 0,12 ms par défaut, 5,3 ms tourné et agrandi 3 fois, 9,5 à
  10,8 ms avec la limite à 60 (58 images par seconde, un cœur à 66 %).
  `memcpy-fb` : 0,116 ms pour 345 600 octets, donc environ 0,5 ms pour une
  image agrandie : l'écriture ne domine pas. D'où l'optimisation de
  `PresentTransformed` : une conversion par pixel source, lecture par blocs de
  16 colonnes. x86 : 0,283 → 0,161 ms, mêmes octets. À remesurer sur la CM4.
  Non expliqué : `present` double quand la limite est active (fréquence du
  processeur pendant les pauses ?).
- **2026-12-30 (suite)** — 1.6 : limite de cadence facultative. Sur la
  uConsole, depuis une console texte, `FBIO_WAITFORVSYNC` réussit sans
  attendre (593 à 911 images par seconde) ; avec le bureau X affiché, il
  échoue. La limite compte donc le temps elle-même. Banc x86 de la session
  vanassistant sur 1.5 : `DisplayFrame` 0,063 ms par défaut, 0,274 ms tourné
  et agrandi 3 fois, images identiques à une référence indépendante. Piste
  mesurée là-bas (x86, 16 bpp) : convertir avant de répéter les pixels, 0,164
  au lieu de 0,289 ms ; à décider après la mesure sur la CM4.
- **2026-12-30** — 1.5, hors optimisation : rotation et agrandissement de
  l'image, demandés pour la uConsole (CM4, `/dev/fb0` 720×1280 RGB565, écran
  physiquement en hauteur). Chemin séparé (`PresentTransformed`), la boucle
  par défaut est inchangée. Preuves x86, sur un fichier à la place de
  `/dev/fb0` : sortie par défaut identique à l'octet à `10ab397`, 60
  combinaisons identiques à une référence indépendante, sans erreur ASan ni
  UBSan. Coût x86 `-O2` en RAM : 0,066 ms par défaut, 0,127 ms tourné,
  0,27 ms tourné et agrandi 3 fois. Rien de mesuré sur ARM.
- **2026-09-15** — Premier lot appliqué sans le Pi (hors réseau), état
  précédent taggé `checkpoint-beforefbplan` (drzengine `e55ff0c`, vanassistant
  `0dc75f6`). Baselines x86 (`widgetbench --dump/--json`, `gfx3dbench`)
  prises sur le binaire reconstruit au checkpoint. Appliqué : 0.1
  (`DRZENGINE_FRAME_STATS`, `include/DrzFrameStats.h`), 1.1 + 1.2
  (`FramebufferPlatform.h` : conversion directe, vsync explicite,
  `DRZENGINE_FB_NO_VSYNC`, décals no-op, clear initial déplacé dans
  `CreateDevice` car PGE n'appelle jamais `PrepareDevice` sur une plateforme
  custom), 2.0-2.5 (`DrzEngine_PGE.cpp`, `DrzGraphics.cpp`). Preuves :
  `widgetbench --verify` identique sur `menu | road | park` ; programme
  d'équivalence 4000 cas (FillRect, sprites partiels/entiers, lignes, rects ×
  NORMAL/MASK/ALPHA, coordonnées débordant chaque bord) contre les routines
  PGE d'origine : 0 écart ; convertisseur fb testé contre une référence par
  canal sur 7 dispositions (RGB565, ARGB/XRGB8888, BGR565, RGB888, RGBX/RGBA)
  alignées ou non, largeurs paires/impaires : 0 écart ; `Pack565` identique à
  l'empaquetage de `fbg_fbdevDraw`. Compile : lib FB x86 avec/sans stats,
  `test_drzengine_pgefb`, vanassistant `LINUX_X11`, `LINUX_FB`, et `PI_FB`
  cross-compilé (ARM, `-O2 -march=armv6 -mfpu=vfp`, define des stats vu par
  l'app). Chiffres x86 (contrôle seulement, pas la cible) : `road`
  0,197 → 0,063 ms, `menu`/`park` bruit, `assistant` −3,9 %. Rien de mesuré
  sur ARM. Constat de lecture : `PrepareDevice()` n'a jamais été appelé sur
  cette plateforme, le « clear des deux pages » de `48ae37e` ne tournait pas
  (le `memset` de `fbg_fbdevSetup` faisait le travail).
- **2026-09-15 (suite 2)** — Lot 0 préparé sans le Pi : 0.2 (bancs en
  saveur framebuffer, cross-compilés Buildroot, `va_qemu.sh build-bench`) et
  0.3 (`fb-present-bench` écrit, six passes). `va_qemu.sh bench` exécute les
  trois bancs dans l'image émulée : rendu ARM **bit-identique à x86** sur
  `menu | road | park` et `J7_body.obj` (`--verify`), six passes du micro-banc
  exécutées sur `bcm2708_fb`, mire capturée. Au passage, le harnais QEMU a
  gagné un clavier USB émulé (`-device usb-kbd` + `dwc_otg.fiq_*=0`) et la
  plateforme framebuffer une lecture evdev (changelog *Added*) : toutes les
  pages se testent maintenant sous QEMU, pas seulement `road`. Reste pour le
  Pi : exécuter les trois bancs (chiffres, §11), 0.4 relevé système, et
  la validation visuelle du vsync / de la variante (c).
- **2026-09-15 (suite)** — Harnais QEMU (0.5). L'image Buildroot démarre
  sous `raspi0` après trois réglages (fb 320×240 par paramètres noyau,
  `initcall_blacklist=bcm2835_power_driver_init`, `console=ttyAMA1`) ; le
  binaire BUILDROOT du jour (stats ON) injecté par `debugfs` s'exécute :
  `PGE Framebuffer: 320x240 16 bpp, RGB565, line 640 bytes, vsync on`, page
  `road` correcte à l'écran (route `ALPHA`, J7 `MASK`, boussole, chiffres,
  texte), animation vivante. Un gel intermittent (invité endormi dans
  `cpu_v6_do_idle`, IRQ masquées) a été attribué à l'émulateur, pas au code :
  l'ancien binaire d'août gèle de même (2 runs sur 3) ; `-icount shift=auto`
  le supprime (3/3 runs complets). 1.1 passe donc de « device non testé » à
  « validé sous émulation » ; il reste le Pi réel pour le vsync bloquant, la
  déchirure éventuelle (§5.3) et toute mesure. Lecture du chemin de présentation
  (`FramebufferPlatform.h`, `fbgraphics.c`, `fbg_fbdev.c`), des primitives PGE,
  de la configuration Buildroot et du noyau ; `widgetbench --frames 500` sur
  x86 pour la répartition par page. Constats non mesurés mais établis par
  lecture : fb 16 bpp par défaut, gouverneur `powersave` par défaut sans
  bascule, vsync bloquant implémenté par `bcm2708_fb`, `DisplayFrame` en trois
  passes par pixel avec une frame de retard. L'entrée *Known issues*
  « `PipeLine::Render` allocates per frame » est obsolète (§2.5).
