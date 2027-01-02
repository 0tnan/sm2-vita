# Spider-Man 2 PS2 (PAL, SLES-52372) — mesure pour la Vita

Disque : `../iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso` (copie du
disque de l'utilisateur). Fichiers extraits dans `disc/` (exécutable, IRX,
`SYSTEM.CNF`, `GAME.INI`), jamais redistribués.

## Ce que contient l'exécutable (analyse statique)

- `SLES_523.72` : ELF MIPS R5900, **sans symboles**. Il reste des chaînes
  utiles : noms de fonctions C++ dans des assertions, et la liste des
  options de debug lues dans `game.ini` (`[flags]`, `[ints]`, `[strings]`) :
  `SHOW_PERF_INFO`, `ENABLE_FRAME_RATE_LOGGING`, `FRAME_LOCK`,
  `COMBAT_DISPLAY`… (`strings.txt`).
- `.text` : 1,21 M instructions EE, 7 263 cibles de `jal` (≈ fonctions).
  Statique : entier 32 bits 24 %, FPU 20 %, mémoire 32 bits 20 %, branches
  15 %, 64 bits 17 % (surtout `daddu` = `move` et `ld`/`sd` de sauvegarde
  de registres), VU0 macro 1,4 %, 128 bits/MMI 0,5 % (`tools/ee_stats.py`).
- `.vutext` : **35 microprogrammes VU, 31 110 paires d'instructions**
  (overlays `.DVP.overlay..*`, de 50 à 1 900 paires chacun ; un seul tient
  dans la mémoire du VU0, les autres sont pour le VU1).
- IOP : modules Sony standard (`LIBSD`, `SDRDRV` pour le son,
  `PADMAN`/`SIO2MAN`, `MCMAN`/`MCSERV`) + `LIQUID_F.IRX` : streaming disque
  maison de Treyarch (moteur issu de NFL Fever).

## Sonde dynamique : Play! instrumenté

Play! (émulateur PS2 libre, BSD-2, sans BIOS) compilé comme cœur libretro
(`../upstream/Play`, `build-retro/`), piloté par `probe/sm2probe` : un
lanceur sans fenêtre (contexte OpenGL 4.1 CGL hors écran, manette lue dans
un fichier, captures BMP, compteurs).

```sh
cd ../upstream/Play && git apply ../../ps2/patches/0001-play-sm2probe-counters.patch
cp ../../ps2/patches/Sm2Probe.h Source/
(cd deps/Framework && git apply ../../../../ps2/patches/0002-framework-play-data-path.patch)
cmake -S . -B build-retro -DCMAKE_BUILD_TYPE=Release -DBUILD_LIBRETRO_CORE=ON \
      -DBUILD_PLAY=OFF -DBUILD_TESTS=OFF -DENABLE_AMAZON_S3=OFF
cmake --build build-retro -j10                                   # ~35 s
cd ../../ps2/probe && clang++ -std=c++17 -O2 -DGL_SILENCE_DEPRECATION \
   -I../../upstream/Play/Source/ui_libretro/ext sm2probe.cpp -framework OpenGL -o sm2probe
SM2_SHOT_MS=0 ./run.sh 2400 runs/x &       # données Play! dans probe/playdata/
./waittitle.sh runs/x                       # attend l'écran titre
printf 'start:600\nwait:3000\ncircle:300\nwait:3000\ncross:300\nwait:5000\nstart:300\nwait:4000\ncross:300\n' >> runs/x/pad.txt
```

Manette : une action par ligne (`bouton[+bouton]:ms`, `wait:ms`, `shot`
= capture, `bb` = instantané des compteurs par bloc). Chemin : Start
(titre) → Rond (nom « JOUEUR 1 ») → Croix (balancement normal) → Start et
Croix pour passer les cinématiques (Croix plusieurs fois si la cinématique
temps réel « ✕ POUR PASSER » tourne encore). Les menus reviennent à la démo
si on attend trop : l'émulation va ~3,5× plus vite que le temps réel dans
les menus, d'où les séquences enchaînées.

Compteurs du cœur (`patches/Sm2Probe.h`) : instructions EE (taille des blocs
JIT, inactivité à part), instructions VU0/VU1 (**2 par paire**), vblanks,
changements de `DISPFB` (= images du jeu), triangles/sprites GS, IOP,
lectures manette ; plus un compteur d'exécutions par bloc EE
(`sm2_ee_block`, appelé à la fin de chaque bloc). `probe/rates.py` donne
les taux, `tools/ee_profile.py` croise deux instantanés `bb.*.bin` avec le
code de l'ELF et sépare les boucles d'attente.

Corrections nécessaires dans Play! :
1. Le jeu charge ses propres `MCMAN`/`MCSERV` depuis le disque ; la carte
   mémoire bas niveau de Play! (SIO2) n'est qu'une ébauche et l'écran titre
   ignorait Start. Les noms de module `mcman`/`mcserv` sont maintenant servis
   par le module HLE de Play!.
2. `PLAY_DATA_PATH` : Play! écrivait dans `~/Documents/Play Data Files`.

## Résultats (2026-11-25, tutoriel sur le toit, Lower West Side)

| par image du jeu | immobile | en mouvement |
|---|---|---|
| EE, total exécuté | 5,90 M | 5,90 M |
| dont boucle d'attente (0x00504798, attend un drapeau) | 4,72 M (80 %) | 4,62 M (78 %) |
| **EE, travail réel** | **1,18 M** | **1,28 M** |
| VU1 (paires d'instructions) | 1,44 M | 1,56 M |
| GS | 13–15 K triangles, ~1 000 sprites | 19–21 K triangles, ~1 100 sprites |
| IOP | ~33 K instructions par vblank | idem |

Mélange EE exécuté (attente exclue) : entier 32 bits 27 %, mémoire 32 bits
19 %, FPU 15 %, branches 13 %, `ld`/`sd` 9 %, 64 bits 7 %, VU0 macro 4,5 %,
128 bits/MMI 1,4 %.

Dans Play!, une instruction EE = un cycle : le jeu y tourne à 50 images/s
(un changement de `DISPFB` par vblank). Sur une vraie PS2 il est plus lent ;
les chiffres par image restent valables.

Projection Vita (30 images/s, 14,8 M cycles par cœur et par image) :
- EE recompilé tel quel (E ≈ 3 à 6 instructions ARM par MIPS) : 3,8 à 7,7 M
  instructions, **30 à 75 % d'un cœur**. Avec un recompilateur soigné
  (E ≈ 1,5 à 2,5) : 15 à 30 %.
- VU1 sur le CPU (recompilateur VU → NEON, 4 à 10 cycles A9 par paire) :
  6 à 16 M cycles, **40 à 105 % d'un deuxième cœur**. Sinon, réécrire les
  35 microprogrammes en shaders GXM.
- GS → GXM : non mesuré (appels de dessin, changements d'état, effets qui
  relisent l'image).

## Étape 2 : le graphisme (2026-11-25)

Compteurs ajoutés au cœur (même patch) : appels de dessin après le
regroupement de Play!, changements d'état GS, changements de cible de rendu,
pixels couverts (découpés au scissor), textures à palette, mélanges (formule
`ALPHA`), tests alpha/DATE, brouillard, textures lues dans un framebuffer,
transferts, et le travail VU1 par microprogramme (adresse + deux premières
paires, rattachées aux overlays par `.DVP.ovlytab`). Un instantané `bb`
écrit aussi `gs.<ms>.txt` ; `tools/gs_profile.py a.txt b.txt` fait le bilan.

Scène plus chargée : `disc-mod/sm2-story3.iso` (clone APFS de l'ISO,
`tools/patch_gameini.py`) avec `[Ints] STORY_MISSION=3` dans `GAME.INI` :
le jeu saute le tutoriel et part d'un toit qui domine une rue
(`captures/4-ville-vue-rue.png`). Le balancement piloté à l'aveugle n'a pas
marché (Spider-Man bute contre un mur) : la vue sur la rue est la mesure
retenue.

| par image | tutoriel (toit) | ville, vue sur la rue | ville, contre un mur |
|---|---|---|---|
| EE, travail réel | 1,18–1,28 M | 1,18 M | 1,14 M |
| VU1, paires | 1,44–1,56 M | 1,96 M | 1,67 M |
| triangles / sprites | 13–21 K / ~1 000 | 30,8 K / 1 135 | 25,4 K / 650 |
| appels de dessin (après regroupement) | — | 915 | 787 |
| changements d'état GS | — | 575 | 522 |
| changements de cible de rendu | — | 52 | 32 |
| textures lues dans un framebuffer | — | 21 | 20,5 |
| pixels couverts | — | 9,1 M | 10,4 M |
| textures envoyées au GS | — | 874 Ko | 678 Ko |
| primitives texturées / à palette | — | 79 % / 76 % | 76 % / 74 % |
| primitives mélangées / test alpha | — | 68 % / 14 % | 62 % / 16 % |
| DATE, brouillard, relectures, copies GS→GS | — | 0 | 0 |

Formules de mélange (part des primitives mélangées) : `Cs·FIX` 46 %,
mélange alpha classique `(Cs−Cd)·As+Cd` 27 %, additif `Cs·FIX+Cd` 19 %,
additif `Cs·As+Cd` 7 %, `Cs·Ad+Cd` (alpha destination) 1 %.

VU1 : ~25 microprogrammes actifs, 1 200 à 1 600 lancements par image ;
9 d'entre eux (10 250 paires sur 31 110) font 88 % du travail.

## Lecture pour la Vita (30 images/s)

- EE : ~1,2 M instructions par image dans toutes les scènes. Tient sur un
  cœur même recompilé sans finesse.
- VU1 : 1,7 à 2 M paires par image, plus que l'EE. En NEON sur un cœur
  dédié (4 à 10 cycles A9 par paire) : 7 à 20 M cycles, soit **45 à 135 %
  d'un cœur**. Il faut soit un recompilateur VU très bon, soit réécrire les
  9 microprogrammes chauds (~10 000 paires) en shaders GXM plus du code CPU
  pour le découpage et les paquets.
- GS → GXM :
  - ~900 appels de dessin et ~550 changements d'état par image : de
    l'ordre de 10 à 15 % d'un cœur pour les soumettre.
  - Les formules de mélange passent toutes en GXM (facteur dans le shader).
    Seul le 1 % en alpha destination demande du mélange programmable.
  - Les textures à palette (4 et 8 bits) existent en natif sur la Vita.
  - Risques : 9 à 10 M pixels couverts par image (270 à 310 Mpix/s à
    30 images/s, ~70 % mélangés), dont beaucoup en post-traitement (rendu
    vers texture : 20 lectures de framebuffer et 30 à 50 changements de
    cible par image, coûteux sur un GPU à tuiles). Il faudra sans doute
    réduire la résolution de ces effets.
- Plus de relectures ni de copies GS→GS : rien qui force la synchronisation
  CPU/GPU.

## Suite possible

Réussir un vrai balancement (scène la plus chère en flux de données) ou un
combat ; mesurer la taille des cibles de rendu (petites = bon marché sur
GPU à tuiles) ; prototyper la traduction d'un microprogramme VU1 chaud
(groupe 1584403315, 23 % du VU1) en NEON pour mesurer les cycles par paire.

## Étape 3 (2026-11-25) : cibles de rendu, scène plus lourde, VU1 sur Cortex-A9

### Cibles de rendu (ville, vue sur la rue, par image)

| cible | pixels | part | mélangés | primitives | relue |
|---|---|---|---|---|---|
| fbp 400, 256×256, CT24 (hors écran) | 4,96 M | 54 % | 100 % | 3 036 | 3 fois |
| fbp 128 / 256, 512×512 (affichage, alternés) | 2 × 1,7 M | 2 × 19 % | 69 % | 2 × 11 000 | — |

En se balançant entre les toits : 1,3 M pixels (23 %) dans la 256×256, le
reste sur l'affichage. Ce qu'on dessine dans la 256×256 (lignes `watch` des
dumps, `sm2_gs_watch_fbp`) : à 94 %, des **triangles plats non texturés en
mélange additif** (`(Cs−0)·FIX+Cd`, FIX = 1,0), ~1 600 pixels chacun, puis une
passe qui fond la cible avec elle-même (`(Cd−Cs)·FIX+Cs`, FIX = 0,25 :
traînée temporelle). Probablement des volumes de lumière (cônes de phares,
lampadaires) calculés en basse résolution puis appliqués sur l'image. Les
cibles 404 et 384 ne sont que des zones de textures envoyées par le jeu.

Pour la Vita : une cible de 256×256 tient dans quelques tuiles du GPU, et des
triangles plats additifs coûtent peu par fragment. C'est ~5 M fragments par
image, soit ~150 M/s à 30 images/s : à réduire si besoin (moins de volumes,
cible 128×128), mais pas un mur.

### Scène plus lourde : pas atteinte

- `MONKEY_MODE=1` (int de `game.ini`) : aucun effet visible.
- `STORY_MISSION=3` : on se balance, mais la mission bloque la zone
  (« ZONE NON DISPONIBLE ») dans toutes les directions.
- `STORY_MISSION=6` et `12` : chargement sans fin dans Play! (le jeu dessine
  ~21 000 triangles par image derrière l'écran « CHARGEMENT EN COURS »).

Outils ajoutés à la sonde : `save`/`load` (savestate, `SM2_STATE` ; charger
à l'écran titre amène en ville en 25 s), `vucap`, `fbdump`
(`SM2_FBDUMP=400:1,...`, `SM2_FBDUMP_MODE`), `SM2_PLAYDATA` dans `run.sh`,
`runmission.sh <n>`.

### VU1 → C/NEON sur Cortex-A9 (`vu/`)

- `vudis.py` : désassembleur VU. `vu2c.py` : traducteur statique (paires →
  C + intrinsèques NEON ; pipeline résolu à la traduction : blocages FMAC
  4 cycles, drapeaux MAC/CLIP lus 4 cycles plus tard, Q 7/13, P avec les
  latences de Play!). `vu_rt.h` : aides (MAX/MINI comparés en entiers comme
  le VU, masques constants). `check.c` : rejoue les captures sur le Mac.
  `a9run.py` : rejoue le binaire **compilé pour la Vita** (vitasdk, Thumb-2,
  NEON) dans Unicorn (Cortex-A9), vérifie et compte les instructions.
  `build.sh` refait tout ; résultat dans `a9-result.txt`.
- Captures : le cœur copie l'état VU1 complet (registres, mémoire, microcode)
  au lancement d'un programme choisi et à sa fin, plus les XGKICK
  (`SM2_VU1_CAP=298:10071000:40:7` + action `vucap`). `caps-0298.bin` :
  40 exécutions réelles en ville.
- Programme 0x0298 (874 paires atteignables, 13 % du travail VU1 en ville) :
  **36/40 exécutions identiques à Play!** sur Mac comme sur ARMv7 (mots
  identiques ou à l'arrondi près). Les 4 autres diffèrent de 3 à 11 mots,
  tous issus de la même séquence (ERCPR, ERCPR, MFP vers 0x0dc0–0x0e30), qui
  dépend du détail du pipeline P de Play!. Non élucidé.
- Coût mesuré sur le binaire Vita : **7,1 instructions ARM par paire VU**
  (le flag `-funsafe-math-optimizations` est indispensable : sans lui, gcc
  transforme les comparaisons NEON en comparaisons VFP scalaires, 9,5
  instructions par paire). Mélange : NEON quad 31 %, chargements/rangements
  NEON 28 % (débordements : 32 registres VF pour 16 registres Q), entier 30 %,
  transferts NEON→cœur 4,5 %.
- Estimation Cortex-A9 (modèle de coût par classe, pas une mesure sur
  console) : **7 à 18 cycles par paire**. À 1,7–2 M paires VU1 par image et
  30 images/s : **0,85 à 2,4 cœurs**.
- Plancher : 76 % des paires exécutées ont une instruction haute utile, 23 %
  un chargement/rangement vectoriel, 51 % une instruction basse vide. Un
  recompilateur VU dédié (allocation de registres par bloc, drapeaux calculés
  seulement s'ils sont lus, champs isolés en VFP scalaire) devrait viser 2,5 à
  4 cycles par paire, soit 0,3 à 0,55 cœur.

## Étape 4 (2026-11-25) : réécriture à la main des microprogrammes VU1

Choix : plutôt qu'un recompilateur VU optimisé, réécrire à la main en C +
NEON les ~9 microprogrammes qui font 88 % du VU1 (par ordre de poids : groupe
1584403315 23 %, 3588958067 13 %, 1471149491 11 %, 3589195635 8 %,
4119119731 7 %, 4118736755 7 %, 3589057395 6 %, 4120048499 6 %,
2941249395 5 %).

### Méthode (`vu/`)

1. Compter les exécutions par paire sur les captures (`check`, `VU_PCCOUNT`)
   et lire la liste annotée : boucles, chemins, branchements.
2. `vusym.py` : exécution symbolique d'un chemin (expressions par composante,
   Q/P/drapeaux résolus avec le minutage de `vu2c.py`) → pour chaque mot du
   paquet GIF, la formule qui le produit.
3. Écrire un modèle de ce que fait le programme et le confronter aux chemins
   (`ident0298.py` : évaluation numérique avec des entrées aléatoires).
4. Écrire la version C + NEON en gardant l'ordre des opérations du VU
   (mêmes bits), vérifier sur les captures (`check_hand`), compiler pour la
   Vita, mesurer (`a9run.py`, `A9_ANNOT=` pour l'assembleur annoté).
   `build.sh` refait tout pour les deux versions ; résultats dans
   `a9-result.txt`. `./build.sh check` ne fait que les vérifications Mac
   (quelques minutes), en arrondi au plus près puis vers zéro.
5. Arrondi : Play!, comme le VU, arrondit vers zéro ; `check.c` le fait
   avec `VU_RTZ=1` (bits 22–23 du FPCR) et doit alors donner les bits de
   Play!. Le NEON ARMv7 n'arrondit qu'au plus près : sur la Vita, des
   derniers bits différeront (surtout les z de XYZ2, issus de différences
   de grands nombres). Sans effet tant que les passes qui redessinent la
   même géométrie passent par le même code ; à surveiller si le jeu compare
   des profondeurs venues de deux programmes différents.
6. Bornage : Play! borne les flottants trop grands ; `VU2C_PLAY_CLAMP=1`
   le reproduit dans `vu2c.py` (programmes à découpeur).

### Programme 0x0298 (groupe 3588958067) : `hand0298.c`

Ce qu'il fait : des boîtes verticales orientées (sans doute des éléments de
façade ou de mobilier urbain). Pour chaque boîte assez loin de la caméra :
les deux faces latérales tournées vers la caméra (couleur = dégradé en
hauteur + lumières directionnelles sur la normale, brouillard sur la face +a)
et le dessus (couleur constante), 12 sommets en 3 bandes, ADC si un des 8
coins sort du volume de découpage. Les 874 paires du microcode sont 4 copies
du même calcul (une par quadrant de vue) ; la version à la main fait le
calcul une fois et range selon le quadrant (spécialisé à la compilation).

| | traduction auto | à la main |
|---|---|---|
| exécutions identiques à Play! | 36/40 | 36/40 (les mêmes 4 écarts) |
| instructions ARM par paire VU | 7,12 | 2,32 |
| cycles A9 par paire VU (modèle) | 7,4 à 17,8 | 2,2 à 3,9 |
| VU1 entier à ce rythme (2 M paires) | 1,0 à 2,4 cœurs | 0,29 à 0,53 cœur |

- Les 4 écarts : une coordonnée de texture de la face b dans le quadrant
  (+a, −b), où Play! lit P (ERCPR/MFP) une instruction trop tôt et prend le
  1/w d'un autre coin. La version à la main calcule le 1/w du bon coin.
  Depuis le 2026-11-26, `vu2c.py` reproduit le pipeline P de Play! (une
  seule valeur en attente, qu'un nouvel ERCPR écrase) : la traduction
  automatique donne 40/40 en arrondi vers zéro, la version à la main reste
  à 36/40. On ne sait pas laquelle des deux suit la vraie PS2.
- Pièges : la constante d'échelle de l'orientation vaut 0x38000080, pas
  2^-15 ; sur le Mac il faut `-ffp-contract=off` (sinon clang fusionne les
  multiplications-additions) ; pour la Vita, ne pas passer de tableaux
  indexés à l'exécution ni de scalaires entre NEON et le cœur (débordements,
  transferts lents), et `-fno-schedule-insns` réduit les débordements.
- `HAND_FAST_RCP=1` (défaut retenu pour la Vita) : 1/w par estimation NEON
  + 2 itérations de Newton au lieu de la division VFP (15 cycles) ; 44 mots
  passent d'identiques à « au dernier bit près ».
- Reste ~30 % de chargements/rangements NEON : les ~40 rangements du paquet
  par boîte, les constantes rechargées et quelques débordements. Dans le
  vrai portage, le code écrirait directement des sommets pour le GPU (pas de
  paquet GIF à virgule fixe), ce qui en supprime une partie.

### Captures VU1

`SM2_VU1_CAP=addr:code0:count[:every[:waddr:wval]]` (hex, hex, déc, déc,
hex, hex) arme `count` captures au bouton `vucap` : exécutions qui démarrent
à `addr` avec `code0` comme premier mot, une sur `every`, et (depuis le
2026-11-25) dont le mot de mémoire micro à l'octet `waddr` vaut `wval`, pour
distinguer les programmes qui démarrent tous en 0 par un mot nul (ex.
1471149491 : `0:0:40:1:18:10030013`, 2941249395 : `0:0:40:1:18:10020013`).
Procédure : `run.sh` avec l'état `runs/city2/state.bin` et le disque
`disc-mod/sm2-story3.iso`, `waittitle.sh`, puis `load`, `vucap`, `bb` dans
`pad.txt` (une copie de `playdata/` par émulateur lancé en parallèle).

### Groupe 1584403315 (entrées 0x0288, 0x0308, 0x0338) : `hand0338.c`

Le plus lourd : 22 % du VU1 en ville. Captures : `SM2_VU1_CAP` sur chacune
des trois entrées (`caps-0338/0288/0308.bin`, 40 exécutions chacune) ; c'est
le même microcode (overlay de 0x6c8 octets à l'adresse 0), la fin de la
mémoire micro change d'une capture à l'autre (autres overlays).

Ce qu'il fait : des bandes de triangles éclairées (sans doute le décor
courant de la ville). L'EE envoie jusqu'à 3 lots par série (VF18 = leurs
adresses, tournée après chaque lot) ; 0x0288 démarre une série de mem[1].x
lots, 0x0308/0x0338 traitent le suivant. Un lot à B = un GIF tag (NLOOP
sommets, 3 à 48 vus) puis 3 qwords par sommet remplis sur place, plus une
zone de positions à P = B + 1 + mem[1].y (= B + 154 dans toutes les
captures). Par sommet : position entière × vf11.w (réécrite en flottants),
normale en octets / 124 − 1, matrice des normales (vf02..04), 4 lumières
directionnelles (m30..32, max 0), dégradé en hauteur (vf15..17, bornes
vf13), couleur = (dégradé + lumières m34..37 + m33) × couleur du sommet,
bornée à vf02.w ; projection vf06..09, ST × q, XYZ2 en 12.4 avec z × vf10.x.
La boucle VU fait un sommet en 41 paires, déjà bien remplies : moins de
marge que pour 0x0298.

| | traduction auto | à la main |
|---|---|---|
| exécutions identiques à Play! (×3 entrées) | 40/40 | 40/40 |
| instructions ARM par paire VU | 6,35 à 6,90 | 2,15 à 2,24 |
| cycles A9 par paire VU (modèle) | 6,5 à 16,1 | 2,0 à 3,6 |

- Mêmes bits que la traduction automatique compilée sans multiplication-
  addition fusionnée (comme sur la Vita) sur les 120 exécutions, VF01/10/18
  compris. Les mots « au dernier bit près » face à Play! viennent de
  l'arrondi : Play! arrondit vers zéro comme le VU (correction du
  2026-11-26, voir le bilan de l'étape 4 ; avec `VU_RTZ=1`, 0 mot différent).
- Ce qui a payé, au-delà du calcul par sommet direct (2,6 à 4,8 cycles) :
  deux sommets par tour (chaque constante chargée une fois pour les deux,
  boucles déroulées avec `#pragma GCC unroll 2`, sinon gcc -O2 les garde et
  met les vecteurs sur la pile) ; une table de constantes lue dans l'ordre
  par `vld1 …!` en assembleur en ligne (gcc faisait `add` + `vld1` pour
  chacune) ; pointeurs qui avancent au lieu du masque d'adresse VU par accès.
- Hypothèses vérifiées sur les captures, pas garanties : NLOOP ≥ 2 (sinon le
  microcode boucle 65536 fois), lots qui ne débordent pas la fin de la
  mémoire VU, zones paquet et positions disjointes (sinon un sommet à la
  fois). Les entrées 0x02c8, 0x0348 et 0x0378 du même groupe (0,6 %) sont un
  autre overlay : laissées à la traduction automatique.

### Groupes réécrits par quatre agents en parallèle (2026-11-26)

Les 7 groupes restants ont été réécrits en parallèle ; chaque groupe a ses
notes dans `vu/` (ce qu'il dessine, assomptions, ce qui a payé) :

| groupe (part du VU1) | ce qu'il dessine | fichier | notes |
|---|---|---|---|
| 1471149491 (11,1 %) | bâtiments procéduraux | `hand0000a.c` (hybride, crochets dans `prog0000a.c`) | `notes-1471149491.md` |
| 3589195635 (8,3 %) | bandes unies + 2e passe qui rejette hors volume | `hand13b0.c` + `slow13b0.c` | `notes-3589195635.md` |
| 4119119731 (7,2 %) | sol en deux passes (texture, puis brouillard en alpha) | `hand0de8.c` | `notes-4119119731.md` |
| 4118736755 (6,8 %) | sol/plan avec brouillard, bande de garde, découpeur | `hand0f58.c` + `clip0f58.c` | `notes-4118736755.md` |
| 3589057395 (6,2 %) | maillages articulés éclairés (personnages), spéculaire | `hand02a8.c` (0x01d8 : auto) | `notes-3589057395.md` |
| 4120048499 (6,2 %) | eau translucide qui défile, découpeur | `hand10f8.c` + `clip10f8.c` | `notes-4120048499.md` |
| 2941249395 (5,3 %) | volumes d'ombre des boîtes | `hand0000b.c` + `slow0000b.c` (hybride) | `notes-2941249395.md` |

Outils ajoutés en route (fusionnés dans `vu/`) : dans `vu2c.py`, FSAND/
FSOR/FSEQ, OPMULA/OPMSUB, ELENG, cibles de `jr` données (`VU2C_JR`), fin
anticipée (`VU2C_END`), crochets vers du code à la main (`--hooks=`), bornage
(`VU2C_PLAY_CLAMP`) et pipelines Q/P de Play! ; `vu2c_stops.py` (traduction
qui rend la main à des têtes de bloc, pour les versions hybrides) ;
`vulive.py` (registres vivants) ; `diffstate.c` / `diff0000a.c` (version à
la main contre traduction automatique, entrées perturbées) ; dans
`check.c`, `VU_RTZ`, `VU_WATCH`, le plafond de 60 XGKICK de la capture et
une tolérance corrigée (avec le flush-to-zero, deux petits entiers
passaient pour « égaux à l'arrondi près ») ; `vu_clip` en assembleur NEON
dans `vu_rt.h`.

### Bilan de l'étape 4

Vérification (`./build.sh check`, 40 exécutions capturées par entrée) :
en arrondi vers zéro, **toutes les traductions automatiques et toutes les
versions à la main donnent les bits de Play! sur 40/40 exécutions**, sauf
la version à la main de 0x0298 (36/40, pipeline P ci-dessus). En arrondi au
plus près (ce que calculera la Vita), de 0 à 40/40 selon le programme, les
écarts étant toujours de derniers bits.

Coût sur Cortex-A9 (modèle, 1/w estimé par NEON, `a9-result.txt`) :

| entrée (part du VU1) | auto | à la main |
|---|---|---|
| 0x0298 (12,7 %) | 6,6 à 16,4 | 2,2 à 3,9 |
| 0x0338/0x0288/0x0308 (22,3 %) | 6,3 à 15,1 | 2,0 à 3,6 |
| 0x0000, « 0000a » (11,1 %) | 5,3 à 13,2 | 2,5 à 5,2 |
| 0x13b0/0x03e8/0x0418/0x2138 (8,3 %) | 5,3 à 12,5 | 1,9 à 4,0 |
| 0x0de8/0x1260 (6,8 %) | 8,1 à 24,4 | 1,5 à 3,5 |
| 0x02a8 (5,4 %) | 8,3 à 18,9 | 1,8 à 3,4 |
| 0x0f58/0x0f88/0x0ed8 (6,8 %) | 6,2 à 18,4 | 1,4 à 5,4 |
| 0x10f8/0x1128/0x0f40 (6,1 %) | 7,8 à 19,5 | 1,6 à 2,6 |
| 0x0000, « 0000b » (5,3 %) | 6,5 à 15,6 | 3,0 à 6,0 |

85 % du VU1 en ville est réécrit à la main, à **2,1 à 3,9 cycles A9 par
paire VU** en moyenne pondérée (contre ~6,5 à 16 en traduction
automatique). Avec les 15 % restants en traduction automatique, le VU1
entier coûte 2,8 à 5,6 cycles par paire : **32 à 76 % d'un cœur à 444 MHz**
(1,7 à 2 M paires par image, 30 images/s). Si le reste était réécrit au
même rythme : 24 à 52 %. Les points chers restants : les découpeurs, restés
en traduction automatique (0x0ed8, « 0000b »), et la partie automatique de
« 0000a » (42 % de ses instructions ARM).

## Étape 5 (2026-11-26) : recompilateur EE (`eerecomp/`)

Profil EE en ville (`tools/ee_profile.py`, 1 118 images) : hors boucle
d'attente, 1,17 M instructions par image, et **aucun point chaud** : le
bloc le plus lourd fait 0,6 % du travail, la page de code de 4 Ko la plus
lourde 3,9 %. Pas de réécriture à la main possible comme pour le VU1 : il
faut un recompilateur qui traite bien tout le programme.

### Choix

- **Recompilation statique de tout `.text` en C** (`ee2c.py`, même
  démarche que `vu2c.py`), compilé par gcc (vitasdk) pour la Vita. Écarté :
  porter tel quel le JIT ARM de Play! (traduction instruction par
  instruction, E ≈ 3 à 6 instructions ARM par MIPS) ; PS2Recomp (projet
  libre, expérimental, pensé pour PC, GPL-3).
- **Hôte : Play!** (BSD-2). Il garde le noyau PS2 simulé (appels système,
  threads, interruptions), l'IOP, le DMA, le GIF/VIF, les timers. Notre code
  remplace son JIT EE : un bloc Play! qui commence à une adresse connue
  appelle la fonction C au lieu de code JIT ; ce qui n'est pas trouvé
  statiquement retombe sur le JIT (sur la Vita : interpréteur ou JIT, qui
  est possible avec HENkaku).
- **Fonctions** : entrées = cibles de `jal`, pointeurs vers `.text` dans les
  données (tables virtuelles C++), tables de `switch`, plus toutes les
  adresses de début de bloc que Play! a exécutées (`bb.*.bin`). Une fonction C
  par fonction MIPS, sauts internes en `goto`, `jal` = appel C direct.
- **Retour et déroulement** : `jr ra` rend la main à l'appelant C, qui
  vérifie que `pc` vaut bien l'adresse de retour ; sinon (quota épuisé,
  appel système, thread qui change), chaque niveau rend la main jusqu'à
  Play!. Pour reprendre, chaque fonction a des points de reprise (après
  chaque appel, têtes de boucle) choisis par un `switch` à l'entrée.
- **Registres** : état au format `MIPSSTATE` de Play! (aucune conversion à
  l'hôte) ; dans une fonction, les registres utiles vivent dans des
  variables locales C 64 bits, rangés avant les appels et les sorties,
  rechargés après les appels s'ils sont lus ensuite (liveness). Les 64 bits
  hauts (`lq`/`sq`, MMI) restent dans l'état.
- **Mémoire** : table de pages de 4 Ko comme Play! (RAM et ses miroirs,
  scratchpad) ; chemin lent vers les registres matériels de Play!.
- **FPU** : comme Play! (arrondi vers zéro, dénormaux à zéro, bornage des
  opérandes, division par zéro → ±max). Sur la Vita, le VFP scalaire sait
  arrondir vers zéro (FPSCR), contrairement au NEON : la FPU EE peut être
  exacte au bit près.

### Vérification et mesure

1. Captures de fonctions dans Play! (`SM2_EE_CAP`) : état + RAM à l'entrée,
   état + mots de RAM modifiés au retour. `check` exécute la version C sur
   le Mac (arrondi vers zéro) et compare.
2. Coût : la même version compilée pour la Vita, exécutée dans le modèle
   A9 (Unicorn) sur les captures → E (instructions ARM par instruction MIPS)
   et cycles. Cible : E ≈ 1,5 à 2,5, soit 15 à 30 % d'un cœur.
3. Ensuite : brancher le code dans Play! et faire tourner le jeu entier avec
   (images comparées à celles du JIT).

### Avancement (2026-11-26 au soir)

Outils (`eerecomp/`) :

- `eedis.py` : décodeur R5900 complet (aucun mot inconnu dans `.text`,
  recensement dans `census.txt`).
- `eecfg.py` : fonctions et blocs. 14 042 entrées (cibles de `jal`,
  pointeurs vers `.text` dans les données, constantes `lui`+`addiu`, débuts
  de blocs exécutés par Play! dans `dynblocks.txt`), 174 tables de `switch`,
  99,8 % des mots de `.text` couverts.
- `ee2c.py` → C ; `ee_rt.h` (état, mémoire, FPU), `ee_ops.h` (MMI, VU0 en
  mode macro). Tout le programme se génère en 12 s et compile sans
  avertissement (clang, gcc vitasdk).
- `eecheck.c` : vérificateur Mac (`macbuild.sh <dossier>`) ; `funcprof.py` :
  profil par fonction ; `a9rt.c` + `a9ee.py` : modèle A9 (`a9build.sh
  <dossier>`, `A9_FUNCS=fichier` donne le coût ARM par fonction) ;
  `funcmips.py` (instructions MIPS par fonction, depuis les traces de blocs
  de `eecheck` compilé avec `-DEE_TRACE`) et `a9weigh.py` (E pondéré par le
  profil d'une image).
- Play! : `SM2_EE_CAP=adr[,adr...][:n[:tous_les]]` (jusqu'à 128 fonctions),
  `SM2_EE_CAPDIR`, `SM2_EE_CAPTRACE=1` (suite des blocs exécutés), action de
  manette `eecap` dans la sonde. Une capture = en-tête, `MIPSSTATE`, RAM,
  scratchpad, à l'entrée (`.in.gz`) et au retour (`.out.gz`, avec le nombre
  d'instructions EE exécutées). Elle est abandonnée si une exception
  (appel système) ou du code hors `.text` (gestionnaire d'interruption du
  BIOS simulé) passe pendant l'appel.

Registres dans une fonction : un registre MIPS ne vit dans une variable C
que tant qu'il est « sale » (écrit depuis le dernier rangement dans l'état) ;
un registre propre est lu directement dans l'état là où il sert. Les
registres sales sont rangés sur les arcs dont la cible ne les attend pas,
avant les appels et aux sorties ; aux jonctions de boucle ils restent dans
des variables (pas de rangement à chaque tour). Charger tous les registres
vivants à l'entrée, comme au début, faisait que gcc les recopiait aussitôt
sur la pile dans les grosses fonctions : un chargement plus un rangement
pour une valeur déjà en mémoire.

**Vérification : 130 captures sur 131 identiques au bit près** (registres
64/128 bits, FPU, VU0, 64 Mo de RAM, scratchpad) : les 60 fonctions les
plus lourdes du profil en ville plus 12 autres, de 16 à 281 482
instructions par appel. La dernière lit des registres matériels (DMA) :
non comparable hors de Play!.

Pièges trouvés en route :

1. Play! partage le code compilé des blocs dont les mots sont identiques
   (ses branchements sont relatifs à `nPC`) : l'adresse du bloc compilé
   n'est pas celle du bloc exécuté. Le crochet prend `nPC`. Les profils par
   bloc d'avant attribuaient donc parfois le travail à l'autre copie (sans
   effet sur les totaux).
2. La RAM EE de Play! fait 64 Mo (`EE_RAM_SIZE`, prévu pour l'arcade) ; le
   jeu n'en utilise que 32.
3. Contraction FMA : clang comme gcc fusionnent `a + b*c` ; Play! arrondit
   le produit avant l'addition. `-ffp-contract=off` est obligatoire, sur le
   Mac comme pour la Vita.
4. VU0 en mode macro (Play!, `VUShared.cpp`) : écrêtage des opérandes selon
   l'opération (même table que `vu2c.py`), drapeaux MAC de la dernière
   opération (côté EE, le temps de pipeline n'avance jamais), Q écrit tout
   de suite, cas particuliers (`vaddbc` avec vf0, `vsub` d'un registre avec
   lui-même, `vaddi` sans écrêtage, `vopmula` sans masque ni drapeaux).
5. `beql ...` suivi de `break` (contrôle de division par zéro) : la case de
   retard ne s'exécute que si le branchement est pris.
6. `mfc0 $9` (compteur Count) : Play! l'incrémente à chaque lecture.
7. FPU `max.s`/`min.s` : FMAX/FMIN d'ARM64 (+0 plus grand que −0).
8. Le jeu passe parfois une structure de deux mots dans un seul registre
   64 bits (`01B5BD00 014893C0`) et tient des compteurs 64 bits
   (`daddu s1, s1, v1` puis `dsrl32`) : on ne peut pas supposer que tous
   les registres sont des 32 bits signés (essai : plantage dès la 3e
   capture).

### Coût mesuré dans le modèle A9 (2026-11-26, nuit)

Mesure : `a9build.sh <dossier généré>` compile pour la Vita (gcc vitasdk,
Thumb-2, `-O2`), `a9ee.py` exécute les 131 captures dans Unicorn (même
résultat que Play! exigé : 130/131, comme sur le Mac), `funcmips.py` et
`a9weigh.py` pondèrent chaque fonction par sa part réelle dans une image en
ville (profil `funcprof.py`, boucle d'attente exclue ; les captures
couvrent 67 % du travail utile).

| étape | E captures | E pondéré | cycles A9 / instr. MIPS |
|---|---|---|---|
| premier jet (après correction de la recherche de fonction et de `memcpy` du modèle) | 8,14 | 8,05 | 6,4 – 10,1 |
| + paires `lwl`/`lwr` fusionnées, écrêtage FPU sauté sur les valeurs finies | 8,0 | 8,05 | |
| + base de table de pages cachée à gcc, valeurs 32 bits signées | 7,77 | 7,92 | |
| + registres propres lus dans l'état | 7,52 | 7,68 | |
| + VU0 : écrêtage et drapeaux en NEON, drapeaux morts sautés | 6,88 | 6,48 | |
| + base de la table de pages dans r9 | **6,48** | **6,10** | **5,2 – 7,5** |

E = instructions ARM exécutées par instruction MIPS. **EE à 30 images/s :
41 à 59 % d'un cœur à 444 MHz** sur le mélange des captures, environ 39 à
55 % pondéré. Le bilan d'avant prévoyait 0,3 à 0,75 cœur : on est dans le
haut de la fourchette, loin de la cible E ≈ 1,5 à 2,5.

Où passe le coût :

- Code entier ordinaire : E ≈ 4,5 à 6. Un accès mémoire MIPS coûte 4 à 5
  instructions ARM (décalage, lecture de la table, test, accès) ; les
  grosses fonctions (centaines de blocs, points de reprise) déversent
  encore beaucoup de registres sur la pile ; les pointeurs dérivés d'un
  argument non vérifié restent en 64 bits.
- Code vectoriel VU0 (mode macro) : E ≈ 10 à 30 avant, ≈ 10 à 12 après le
  passage au NEON ; 14 % du travail mais encore un quart du coût. L'arithmétique
  reste en VFP scalaire (le NEON arrondit au plus proche, Play! vers zéro).

Pistes, par gain attendu :

1. VU0 : opérations entières (`pextlw`, `pcpyld`, `qmtc2`) et `lqc2/sqc2`
   sans passer par l'état ; si l'exactitude au bit près vis-à-vis de Play!
   peut être relâchée pour le VU0, arithmétique NEON (4 voies d'un coup).
2. Accès relatifs à `sp` : la pile est toujours en RAM, accès direct sans
   table (vérifié une fois à l'entrée).
3. Découper les très grosses fonctions ou limiter les points de reprise
   pour soulager l'allocateur de gcc.
4. Brancher le code dans Play! (`ee_bail`, quota, pipelines Q et drapeaux
   cohérents au passage de main) et mesurer sur la vraie Vita.

## Étape 6 (2026-11-26, nuit) : le code natif dans Play!, banc d'essai Vita

### Branchement (`patches/0003-play-ee-native.patch`)

```sh
cd ../upstream/Play && git apply ../../ps2/patches/0003-play-ee-native.patch
cp ../../ps2/eerecomp/ee_native.h Source/ee/ && cmake --build build-retro -j10
cd ../../ps2/eerecomp && python3 -I ee2c.py ../disc/SLES_523.72 <gen> --files 64   # 1 min
./hostbuild.sh <gen>                                                  # 50 s, <gen>/libsm2ee.dylib
SM2_EE_NATIVE=<gen>/libsm2ee.dylib ../probe/run.sh ...
```

- Interface : `eerecomp/ee_native.h` (C pur) ; `ee_host.c` + le code généré
  forment une bibliothèque chargée par `dlopen`. Play! lui passe ses
  fonctions d'accès mémoire lent (`MemoryUtils_*Proxy`, comme son JIT) et
  remplit la table de pages depuis sa propre `m_pageLookup`.
- `CEeExecutor::Execute` : si l'adresse suivante est une entrée native
  (début de fonction ou point de reprise), la fonction C tourne ; sinon le
  bloc JIT de Play!. Aucun bloc JIT n'est jamais créé à une entrée native,
  donc aucun ne s'y chaîne. Si le code natif refuse (garde) ou s'arrête tout
  de suite (instruction laissée à l'émulateur), un bloc JIT privé, hors de
  la table de Play!, exécute ce bout-là une fois.
- Le code natif ne s'active que si le `.text` en RAM a l'empreinte du
  `.text` traduit (FNV-1a, `ee_text_hash_expected` dans `ee_table.c`). Les
  pages du `.text` sont ensuite protégées en écriture : une écriture
  (faute) ou un rechargement d'état fait comparer le code ; s'il a changé,
  le code natif s'arrête et Play! reprend tout.
- Sorties vers l'émulateur (quota, instruction non traduite, garde) : le
  code généré range `pc | 1` pendant que la pile C se déroule, pour
  qu'aucun appelant ne prenne cette sortie pour le retour de son appel (une
  fonction récursive dont le point de reprise est aussi l'adresse de retour
  de son propre appel) ; `run()` enlève le bit.
- Drapeaux MAC du VU0 : avant et après le code natif, le pipeline de
  drapeaux de Play! et `nCOP2MF` sont mis d'accord.
- FPU : arrondi vers zéro et dénormaux à zéro le temps du code natif
  (FPCR/FPSCR remis ensuite).

Limites connues : une interruption demandée par une écriture matérielle
n'est prise qu'au retour du code natif dans la boucle (fin de quota au
plus tard ; Play! la prend à la fin du bloc) ; les drapeaux d'état et de
découpage du VU0 (`cfc2` 16 et 18, `vclip`) restent à Play!.

Ajouts à la sonde : `SM2_SHOT_FRAMES=N` (image `fb/n<trame>.bmp` toutes
les N trames), `SM2_FRAMES=M` (arrêt), `SM2_VCLOCK=1` (20 ms par trame :
manette et arrêt tombent sur les mêmes trames d'une partie à l'autre),
`SM2_PAD=<fichier>` (script de manette fixe).

### Résultats

| scénario | trames | images comparées | identiques au JIT | part native |
|---|---|---|---|---|
| démarrage → écran titre (deux JIT identiques entre eux) | 4 000 | 16 | 16 | 99,9 % |
| ville : état `runs/city2`, disque story3, course + balancement (script fixe) | 3 000 | 60 | 60 | 99,9 % |

Au bit près. En ville : environ 13 refus de garde par image (premier :
retour d'un appel indirect en 0x003D5C74 dont la fonction appelée rend une
valeur 64 bits dans v0) ; Play! exécute alors un bloc, sans erreur. Piste :
ne pas supposer les registres de retour 32 bits après un appel indirect.

### Banc d'essai Vita (`eerecomp/vita/`, mode d'emploi : `LISEZMOI.md`)

- `vitapack.py` : les 131 captures en un paquet de 57 Mo (RAM de 32 Mo,
  différences par suites de mots).
- `eebench.c` : exécute chaque capture (une fois à froid, puis répétée
  ~20 ms, coût de la remise en état soustrait), compare à Play!, écrit
  `ux0:data/sm2ee/result.txt` et affiche le résumé (police Menlo
  12×24 tirée par `mkfont.swift`), CPU à 444 MHz.
- `build.sh` : sous-programme utile (2 472 fonctions), compilé comme pour
  le modèle A9 (Thumb-2, `-O2`, r9) mais avec l'ABI de la Vita (`softfp` :
  aucune fonction ici ne passe de flottant, même code), puis `.vpk`.
  `build.sh mac` : même test sur le Mac, 130/131.
- Ces objets Vita, liés au runtime du modèle A9 : 130/131 dans Unicorn,
  E = 6,48 (comme le modèle).

Premier passage sur la console de l'utilisateur (2026-11-26, envoi et
installation par le FTP de VitaShell : `curl -T`, puis la commande `PROM
ux0:/eebench.vpk` qui installe le `.vpk`), résultats dans
`vita/result-vita-2026-11-26.txt` :

- **130/131 identiques à Play! sur la vraie Vita** (la 131e lit le
  matériel), CPU à 444 MHz : le code traduit est exact sur le Cortex-A9
  réel (VFP en arrondi vers zéro).
- Temps : **9,2 cycles par instruction MIPS** sur l'ensemble des captures
  (caches chauds ; 13,0 à la première exécution), contre 5,2 à 7,5 prévus.
  Le nombre d'instructions ARM est bien celui du modèle (E = 6,48) ; c'est
  le coût par instruction ARM qui est plus élevé : **1,46 cycle** en
  moyenne (0,9 à 1,9 selon la fonction ; la capture 0x001114A0, 70 % des
  instructions mesurées, est à 1,52), contre 0,8 à 1,15 dans le modèle.
- Pour le mélange d'une image en ville (E pondéré 6,10) : 1,15 à 1,46
  cycle par instruction ARM, soit **7 à 9 cycles par instruction MIPS,
  55 à 70 % d'un cœur à 30 images/s** avec les caches chauds (46 à 59 % à
  25 images/s), plus si le code du jeu déborde des caches à chaque image
  (première exécution : ×1,4).

Conséquences : l'EE prend plus de la moitié d'un cœur ; les estimations du
VU1 (même modèle) sont probablement trop basses dans le même rapport et
doivent être mesurées sur la console. Leviers : optimisation guidée par
profil (gcc `-fprofile-generate` exécuté sur la Vita), moins de code
chaud (cache d'instructions de 32 Ko pour ~10 Mo de code), et les pistes
de l'étape 5 (accès mémoire, VU0).

## Étape 7 (2026-11-27) : le VU1 sur la vraie Vita (`vu/vita/`)

`vu/vita/vubench.c` : les 20 traductions automatiques et les 9 versions à
la main (avec l'estimation NEON de 1/w, comme `a9-result.txt`), chacune
renommée `vu_<label>` (`-Dvu_prog=`), exécutées sur les 800 captures
`vu/caps-*.bin` (envoyées telles quelles dans `ux0:data/sm2vu/`). Chaque
exécution est vérifiée comme `check.c`, puis répétée ≥ 4 ms avec remise en
état (seulement les quadruples mots modifiés) moins la même boucle sans le
programme : données et code dans les caches. `./build.sh mac` vérifie la
logique sur le Mac (le Mac calcule 1/x un peu autrement : 0000a et 1128 y
diffèrent du modèle), `./build.sh` fait `vubench.vpk` (TITLE_ID
SM2V00001). L'ABI `softfp` donne le même code que `hard` (vérifié dans le
modèle : mêmes comptes d'instructions).

Résultats sur la console, 444 MHz (`vu/vita/result-vita-2026-11-27.txt`) :

- **Mêmes exécutions justes que le modèle A9** pour les 39 couples
  programme/entrée : le code NEON calcule sur la Vita exactement ce que
  calcule Unicorn.
- **Versions à la main : 5,6 cycles par paire VU** (pondéré par la part
  de chaque groupe, 84,8 % du VU1), contre 2,1 à 3,9 dans le modèle.
  Automatiques : 14,2 (modèle 6,5 à 16). VU1 entier (les 15 % restants en
  automatique) : **6,9 cycles par paire, 79 à 93 % d'un cœur à
  30 images/s** (1,7 à 2 M paires par image), 66 à 78 % à 25 images/s.
- Le nombre d'instructions ARM est celui du modèle ; chacune coûte **2 à
  3 cycles** (1,7 à 3,1 selon le programme), contre 1,46 pour le code
  entier de l'EE. Le modèle ne comptait que l'émission des instructions,
  pas les latences : l'unité NEON du Cortex-A9 est dans l'ordre (latence
  d'une multiplication flottante ~5 cycles, multiplication-addition ~9) et
  les versions à la main enchaînent des calculs dépendants (compilées avec
  `-fno-schedule-insns`). Mesures stables d'une exécution à l'autre
  (médiane par exécution ≈ moyenne).

Budget à 444 MHz, ville, 30 images/s : EE 0,55 à 0,7 cœur + VU1 0,8 à
0,93 cœur sur deux cœurs séparés ; le troisième pour le graphisme, le son
et l'IOP. Le VU1 est le poste le plus long : 30 images/s est à la limite,
25 tient. Leviers, du plus sûr au plus lourd :

1. Réordonner les versions à la main pour cacher les latences NEON (deux
   sommets à la fois, pas de transfert NEON → registres entiers au milieu
   des calculs). Le modèle optimiste (2,1 à 3,9) est la borne visée.
2. Confier au GPU (shaders de sommets GXM) la transformation et
   l'éclairage, le CPU gardant le découpage et les paquets.
3. Réglages graphiques qui réduisent la géométrie (distance d'affichage,
   modèles simplifiés : voir « Paramètres graphiques »).
4. 500 MHz pour les joueurs qui l'activent.

### Levier 1 essayé sur la console (2026-11-27, `vu/vita/result-vita-2026-11-27b.txt`)

Variantes mesurées dans le même passage (mêmes exécutions justes que le
modèle pour toutes) :

- `vu/hand0338b.c` : `hand0338.c` réordonné à la main (chaînes position →
  clip → 1/w et normale → lumières entrelacées étape par étape, 4 chaînes en
  vol au lieu de 2 ; mêmes bits, ordre des constantes vérifié avec
  `HAND_CHECK_ORDER`) : 5,84 cycles par paire contre 5,67 (6 % d'instructions
  en plus), 5,47 avec l'ordonnancement de gcc. Quatre sommets à la fois
  (`HAND_NV=4`) : 7,3 (24 % d'instructions en plus : registres NEON
  débordés sur la pile).
- Les 9 versions à la main compilées sans `-fno-schedule-insns` (gcc
  ordonne) : 0 à 11 % de mieux selon le programme (0338 : ×1,11, 13b0 :
  ×1,09, 02a8 : ×1,06), aucune perte notable ; témoin sans changement
  (0000a) : ×1,00, mesures reproductibles à 1 % près. En prenant la
  meilleure des deux par programme : 5,30 cycles par paire à la main, VU1
  entier 6,65, **76 à 90 % d'un cœur à 30 images/s, 64 à 75 % à 25**.

Lecture : entrelacer davantage n'aide pas, donc le code n'est pas d'abord
limité par l'attente des résultats mais par le débit de l'unité NEON du
Cortex-A9 (64 bits de large : une opération sur 4 flottants occupe 2 cycles,
chargements et rangements NEON compris). Le gain par réordonnancement est
donc faible (~5 % sur tout le VU1) ; le gros levier restant pour le VU1 est
de faire calculer les sommets par le GPU (0338, bandes de triangles
éclairés, est exactement un shader de sommets). Un micro-banc des
instructions NEON sur la console donnerait la vraie table de coûts à mettre
dans `a9run.py` à la place des hypothèses.

Défaut trouvé au passage : `hand0000b.c` (`g_t1..g_t4`) et `hand13b0.c`
(`g_c`) lisaient des tableaux statiques `float32x4_t` avec `vld1 … :128`,
mais ce type n'est aligné que sur 8 octets en ARMv7 : faute d'alignement
sur la console (vidage `psp2core`, `vld1.32 {d16-d17}, [r3 :128]!` sur une
adresse en …8) dès que l'édition de liens les plaçait autrement. Alignés
sur 16 octets. Lecture d'un vidage : `gzip -d`, notes `THREAD_REG_INFO`
(r0..r15, pc) et `MODULE_INFO` (base du module ; adresse dans l'ELF = pc −
base + 0x81000000).

## Étape 8 (2026-11-27, nuit) : levier 2, le groupe 0338 sur le GPU (`gpu/`)

Le groupe 0338 (entrées 0x0288/0x0308/0x0338, 22 % du VU1 en ville) fait
exactement le travail d'un shader de sommets : position × matrice, normale
→ 4 lumières, dégradé de hauteur, couleur bornée, ST. Idée : le CPU ne
fait plus que préparer les sommets à partir des entrées de la mémoire VU
et envoyer un appel de dessin par lot ; le GPU calcule.

Ce que disent les captures (`gpu/stats.py`, `adc.py`) : 120 exécutions,
75 lots, 2 801 sommets, 42 paires VU par sommet, 37 sommets par lot en
moyenne (4 à 48), ≤ 1 lot par exécution. Une image de la ville : 9 000 à
10 600 sommets et ~270 lots pour ce groupe. Les constantes changent presque
à chaque lot (73 jeux distincts pour 75 lots) : un appel de dessin par
lot. **Le bit ADC** (bit 15 de XYZ2.w, recopié de l'entrée) est mis sur la
moitié des sommets : les « bandes » mêlent vraies bandes, quadrilatères
isolés (motif 1100) et triangles isolés (110) ; côté GPU, liste de
triangles indexée, un triangle par sommet sans ADC (1 355 triangles).
Plages : ST −211..200, normale 0..248, couleur 0..128 (tiennent sur 16 ou
8 bits) ; position x jusqu'à 38 499 (ne tient pas sur 16 bits signés :
sans doute le décalage des registres ROW du VIF), envoyée en flottants.

Fichiers :

- `pack.h` : liste des lots d'une exécution (même déroulé que
  `hand0338.c`), 22 constantes par lot, sommets GPU de 24 octets (position
  F32×3, ST S16×2, normale U8×4, couleur U8×4, conversion NEON), indices,
  et pour la voie CPU le paquet GIF converti en sommets (X, Y, Z, STQ,
  RGBA).
- `vs_light.inc` (shader de sommets du 0338, Cg), `vs_copy.inc` (voie
  CPU : le paquet tel quel), `fs.cg` (couleur × motif lisse de S/Q, T/Q à
  la place de la texture). Les corps des deux shaders de sommets sont
  compilés aussi en C++ sur le Mac.
- `refcheck.cpp` (Mac) : les shaders, nourris exactement comme sur la Vita,
  comparés à Play! sur les 2 801 sommets : **X, Y à 1/16 de pixel près
  (arrondi du 12.4), Z, S×q, T×q, q et RGB identiques** ; voie CPU contre
  voie GPU : 0,09 pixel au plus à 960×544, couleurs identiques.
- `cg_cpu.h` : les types et fonctions Cg dont ont besoin les corps des
  shaders compilés en C++ (partagé par `refcheck.cpp` et `rastcheck.cpp`).
- `rastcheck.cpp` (Mac, ajouté après les résultats de la console) : rejoue
  la comparaison d'images du banc avec un rastériseur logiciel (voir plus
  bas).
- `gpubench.c` + `build.sh` → `gpubench.vpk` (TITLE_ID SM2G00001, « SM2 GPU
  bench »). Captures lues dans `ux0:data/sm2vu/` (déjà là), résultats dans
  `ux0:data/sm2gpu/result.txt`. Shaders compilés sur la console par le
  compilateur du système (`ur0:data/libshacccg.suprx`, chargé avec
  `sceKernelLoadStartModule`, appelé directement : pas besoin de vitaShaRK
  ni de SceShaccCgExt). Horloges des portages : CPU 444, bus 222, GPU 222,
  crossbar 166 MHz.

Ce que le banc mesure : `hand0338` sur le CPU (vérifié contre Play!) donne
les sommets de la voie CPU ; les mêmes lots dessinés par les deux voies à
960×544 et comparés pixel par pixel (TRIANGLE / CARRÉ montrent les deux
images) ; puis, pour une image de banc (les captures 4 fois : 11 204
sommets, 300 appels, 1,05 à 1,24 image de la ville pour ce groupe) et aux
4 résolutions de NFS MW : temps CPU de préparation et d'envoi, temps GPU
avec et sans pixels (découpe de région « tout »), scène vide, une couche
plein écran opaque, 4 couches mélangées.

Attendu (à confirmer) : sur le CPU, la voie CPU coûte le microprogramme
(4 × 117 595 paires × 5,13 cycles = 5,4 ms à 444 MHz) plus la conversion et
l'envoi ; la voie GPU, la préparation (quelques centaines de µs) plus
l'envoi de 300 appels (de l'ordre de 1 ms). Le GPU (SGX543MP4+ à 222 MHz)
devrait traiter 11 000 sommets de ~40 instructions en bien moins d'1 ms.
Dans le vrai portage, la préparation pourrait même disparaître : GXM lit
jusqu'à 16 flux de sommets, chacun avec son adresse et son pas ; il
pourrait lire les données des paquets DMA de l'EE (avant le VIF), à
condition de mapper la mémoire de l'EE pour le GPU.

### Résultats sur la console (2026-11-27, `gpu/result-vita-2026-11-27.txt`)

Horloges effectives : CPU 444, bus 222, GPU 222, crossbar 166 MHz (rien ne
les a changées). `hand0338` sur le CPU : 120/120 exécutions identiques à
Play!. Shaders compilés sur la console en 0,1 à 0,4 s chacun (vs_light :
824 octets).

**CPU, par image de banc** (300 appels, 11 204 sommets, 1,05 à 1,24 image de
la ville pour ce groupe) :

| | voie CPU | voie GPU |
|---|---|---|
| microprogramme 0338 (`hand0338`) | 5 435 µs | — |
| préparation (constantes, sommets, indices) | — | 3 169 µs |
| paquet GIF → sommets GPU | 2 336 µs | — |
| envoi à GXM | 364 µs | 633 µs |
| **total** | **8 135 µs** | **3 802 µs** |

Gain : 4,3 ms par image de banc, **3,5 à 4,1 ms par image de la ville**,
10 à 12 % d'un cœur à 30 images/s. La moitié vient du VU1 (microprogramme
4,4 à 5,2 ms par image de la ville remplacé par 2,6 à 3,0 ms de
préparation : le VU1 passerait de 79–93 % à environ 73–87 % d'un cœur),
l'autre moitié de la traduction GS → GXM (1,7 à 2,0 ms en moins), une
charge qui n'était pas encore comptée. La préparation est 5 à 10 fois plus
lente que prévu : 283 ns (126 cycles) par sommet. Les sommets, les indices
(écrits par 16 bits) et les sommets de la voie CPU sont écrits directement
dans de la mémoire GPU non cachée (`USER_RW_UNCACHE`), par petits
morceaux. Suspect principal, à vérifier : préparer dans un tampon caché
puis copier par blocs NEON, ou faire lire au GPU les données DMA de l'EE.

**GPU** (`serial` = une image envoyée puis attendue, `piped` = 30 images à
la suite, par image ; µs) :

| 960×544 | envoi | serial | piped |
|---|---|---|---|
| scène vide | 88 | 793 | 546 |
| voie CPU (vs_copy) | 364 | 2 130 | 1 424 |
| voie GPU (vs_light) | 633 | 2 484 | 1 541 |
| voie GPU, sommets seuls | 622 | 2 478 | 1 557 |

Dessiner les 300 lots coûte au GPU environ 0,9 ms (voie CPU) ou 1,0 ms (voie
GPU) au-delà de la scène vide. Le calcul du 0338 sur le GPU ajoute **87 à
116 µs** par image de banc. Avec ou sans pixels, c'est pareil : le coût tient
aux appels et aux sommets, environ 3 µs par appel, pas aux pixels (petits
triangles). Pour une image de la ville, comptez 0,8 à 1 ms de GPU pour ce
groupe, quelle que soit la voie. Aux autres résolutions, à 0,1–0,2 ms près,
c'est la même chose.

**Remplissage** (un quad plein écran ; `fill1` − `empty`, en `serial`) :
480×272 1,66 ms ; 640×368 2,86 ms ; 720×408 3,55 ms ; 960×544 5,96 ms, soit
79 à 88 Mpixels/s. Avec 4 couches mélangées : 6,1 ms par couche à 960×544,
le mélange est gratuit (GPU à tuiles). **Attention** : le shader de pixels du
banc (`fs.cg`) fait deux sinus et une division par pixel, il est limité
par le calcul. Ces chiffres sont donc un plancher pessimiste, pas le coût
d'un vrai shader de PS2 (lecture de texture × couleur). Une mesure avec ce
shader-là reste à faire avant de chiffrer le GS → GXM.

**Comparaison des images** : la Vita l'affiche en rouge, 4,46 % des pixels
couverts diffèrent de plus de 8 niveaux. Ce n'est pas une erreur. Le
critère (< 1 %) était trop strict pour cette scène, comme le montre
`gpu/rastcheck.cpp` sur le Mac (rejoue la vérification avec un
rastériseur logiciel, mêmes lots, même ordre, D16 GEQUAL, même shader de
pixels) :

| | couverts (CPU / GPU) | 1–2 | 3–8 | 9–32 | > 32 | max |
|---|---|---|---|---|---|---|
| Vita (GXM) | 19 443 / 19 437 | 5 072 | 1 355 | 617 | 250 | 223 |
| Mac (logiciel) | 19 450 / 19 439 | 4 901 | 1 619 | 545 | 249 | 223 |

Le GPU de la Vita fait donc ce qu'on attend des deux voies. Avec la seule
couleur des sommets, sans le motif (`RASTCHECK_FLAT=1`), il ne reste que 278
pixels à plus de 8 niveaux : 168 bords de triangles (la voie CPU arrondit
les positions au 1/16 de pixel PS2 comme le GS, la voie GPU non), environ
70 égalités de profondeur entre lots superposés (les captures viennent
d'images différentes : le même décor est dessiné plusieurs fois au même
endroit), et 9 autres. Le reste vient du motif de test : il varie vite
dans de petits triangles, et le seul arrondi au 1/16 de pixel suffit à le
décaler. Pour une identité au pixel près des bords, arrondir X, Y au 1/16
dans `vs_light` (facile).

Bilan de l'étape 8 : le levier 2 marche. Sur le GPU, les calculs du 0338
sont justes et ne coûtent presque rien (+0,1 ms). Le CPU gagne 3,5 à
4,1 ms par image de la ville, avant toute optimisation de la préparation.
Prochaines mesures utiles :

1. Préparation dans un tampon caché, ou lecture directe des paquets DMA.
2. Remplissage avec un vrai shader texture × couleur.
3. Mêmes résultats pour les autres groupes VU1 en forme de shader de
   sommets.

### Version 2 du banc (2026-11-27)

- `vs_light` arrondit X, Y, Z comme le microprogramme (12.4 tronqué), puis
  remultiplie par w. `refcheck` : X et Y identiques au 1/16 près pour 2 775
  sommets sur 2 801, Z pour 2 798. Le rejeu `rastcheck` ne trouve plus que
  4 pixels à plus de 8 niveaux, contre 794 avant (motif de la v1 : 7).
- La comparaison stricte se fait en couleurs seules (`fs_flat.cg`, seuil
  0,5 %). Elle est suivie d'une comparaison avec texture, pour l'œil
  (boutons TRIANGLE et CARRÉ).
- La préparation est chronométrée de plusieurs façons : directement dans
  la mémoire GPU comme en v1, dans de la mémoire cachée puis copiée par
  blocs NEON de 64 octets, partie par partie (constantes, sommets,
  indices), et avec la mémoire VU déjà chaude. La meilleure façon compte.
- Le shader de pixels réaliste est `fs_tex.cg` : texture × couleur × 2,
  comme le MODULATE du GS. Texture de 256×256 en mémoire CDRAM, palette
  8 bits (comme la plupart de celles du jeu) ou 32 bits, filtrage
  bilinéaire, 1 texel par pixel PS2. Remplissages mesurés : 1 couche
  opaque ; 4 couches opaques de plus en plus proches, pour voir si le GPU
  à tuiles élimine les surfaces cachées ; 4 couches mélangées en palette
  8 bits, puis en 32 bits ; 4 couches additives sans texture (comme les
  volumes de lumière).
- `fs.cg` (motif à deux sinus) est retiré. `rastcheck` le garde, avec
  `RASTCHECK_PATTERN=1`.

Résultats sur la console (`gpu/result-vita-2026-11-27b.txt`), même horloges.

**Préparation (CPU, par image de banc).** Le suspect de la v1 est
innocenté. Écrire directement dans la mémoire GPU non cachée prend
2 794 µs. Écrire dans de la mémoire cachée prend autant (2 887 µs), et la
copie ajoute 779 µs. Le coût est ailleurs :

| partie (mémoire cachée) | µs |
|---|---|
| constantes (300 appels) | 300 |
| sommets | 2 004 |
| sommets, mémoire VU déjà chaude | 1 031 |
| indices (bit ADC) | 897 |

La moitié du temps des sommets vient de la lecture de la mémoire VU,
froide ici : les 120 exécutions occupent 1,9 Mo. Dans le vrai portage,
cette mémoire vient d'être remplie par le VIF, donc elle est chaude. C'est
aussi le cas dans le banc VU1, qui donne les 5,13 cycles par paire du
microprogramme : la comparaison juste prend donc ~1 ms pour les sommets.
Les listes d'indices ne dépendent que des données du modèle (bits ADC) :
on pourrait les garder d'une image à l'autre (idée, pas mesurée).

Bilan CPU v2 : voie CPU 8 287 µs (microprogramme 5 435 + paquet → sommets
2 487 + envoi 365), voie GPU 3 430 µs (préparation 2 794 + envoi 636). Gain
4,9 ms par image de banc (4,3 ms en v1), soit **3,5 à 4,6 ms par image de
la ville** selon les passages, 11 à 14 % d'un cœur à 30 images/s.

**Sommets sur le GPU.** L'arrondi 12.4 coûte un peu : le calcul du 0338
ajoute 183 µs par image de banc (87 µs en v1). En `piped`, la voie GPU
prend 1 493 µs et la voie CPU 1 302 µs.

**Remplissage, vrai shader** (texture 256×256 × couleur, bilinéaire ; µs
par couche plein écran, `serial` − scène vide) :

| | texture opaque | 4 opaques avec profondeur, par couche | texture mélangée, palette 8 bits | idem 32 bits | plat additif |
|---|---|---|---|---|---|
| 480×272 | 376 | 98 | 412 | 415 | 227 |
| 640×368 | 636 | 168 | 720 | 718 | 399 |
| 720×408 | 790 | 211 | 892 | 892 | 496 |
| 960×544 | 1 301 | 346 | 1 506 | 1 501 | 835 |

- Débits : texture opaque 350–400 Mpixels/s, texture mélangée 320–350,
  plat additif 575–625. C'est 4 à 4,6 fois mieux que le motif de la v1.
- Palette 8 bits et 32 bits vont aussi vite.
- **Le GPU à tuiles élimine bien les surfaces cachées** : 4 couches
  opaques coûtent à peine plus qu'une (+80 µs pour 3 couches cachées à
  960×544).

**Ce que ça donne pour une image de la ville** (vue sur la rue,
9,1 M pixels comptés au nombre de pixels de la PS2) :

- la cible 256×256, 4,96 M pixels presque tous plats additifs : ~8 ms ;
- le reste, ~4,1 M pixels texturés et mélangés à 68 % : 10 à 12,5 ms au
  plus, moins si le décor opaque se recouvre (surfaces cachées
  éliminées) ;
- total ~18 à 21 ms de GPU pour les pixels, sur 33 ms à 30 images/s ;
- en plus : les ~915 appels de dessin (~3 µs chacun d'après le banc, soit
  ~2,7 ms) et les 52 changements de cible de rendu, pas encore mesurés.

À une résolution proche de la PS2 (640×368 ou 720×408), ça tient. À
960×544, l'image affichée coûte 1,8 fois plus de pixels : ~25 ms, trop
juste. Réserves :

- les triangles additifs du jeu sont petits (~1 600 pixels), le banc
  mesure des quads plein écran ;
- les changements de cible de rendu restent la prochaine inconnue.

**Comparaison des images.**

- Couleurs seules : **0,03 %** de pixels à plus de 8 niveaux (1 + 4 sur
  19 443). Le rejeu Mac en prévoyait 0,02 %. Bords et profondeurs sont
  donc identiques entre les deux voies.
- Avec texture : 5,56 % sur la Vita, contre 0,62 % prévus par le rejeu
  Mac (`RASTCHECK_TEX=1`, même texture, bilinéaire). Ce n'est pas le
  filtrage : avec le texel le plus proche (`RASTCHECK_POINT=1`), le Mac
  donne 0,56 %. Hypothèse : la voie GPU confiait (S, T) à la correction de
  perspective du GPU (w réel), la voie CPU passe (S·q, T·q, q) avec w = 1 et
  divise par pixel, comme le GS. La correction du GPU serait moins précise
  que le calcul en fp32 du modèle.

### Version 3 du banc (2026-11-27)

- `vs_light` donne au GPU ce que le microprogramme donne au GS : S·q, T·q,
  q, avec w = 1. Plus aucune correction de perspective par le GPU : les
  deux voies interpolent de la même façon. `refcheck` compare S·q, T·q, q
  quelle que soit la forme. Rejeu Mac : couleurs seules 4 pixels, avec
  texture 0,62 % (inchangé : le modèle ne simule pas la correction du
  GPU).
- Les deux images texturées sont enregistrées
  (`ux0:data/sm2gpu/cpu_tex.raw`, `gpu_tex.raw`, 960×544 A8B8G8R8) pour
  les comparer pixel par pixel au rejeu Mac si l'écart reste.
- La texture du banc est dans `gpu/facade.h`, partagée avec `rastcheck`.

Résultats sur la console (`gpu/result-vita-2026-11-27c.txt`) : **hypothèse
confirmée.**

- Couleurs seules : 0,00 % (36 pixels à 1–3 niveaux), couverture identique
  (19 443 pixels des deux côtés).
- Avec texture : **0,52 %** de pixels à plus de 8 niveaux, au lieu de
  5,56 %. Le rejeu Mac prévoyait 0,62 %. Les 101 pixels restants sont
  groupés dans 6 carrés de 32×32 (`gpu/image-v3-diff.png`, en rouge) : des
  surfaces très inclinées, où les petites différences d'arrondi entre S·q
  de Play! et celui du shader déplacent la texture. Images :
  `gpu/image-v3-gpu.png`, `gpu/image-v3-cpu.png`.

Leçon pour le GS → GXM : il faut passer S·q, T·q, q avec w = 1 et diviser
par pixel, comme le GS, plutôt que confier la perspective au GPU. Ça vaut
aussi pour la voie CPU, qui le faisait déjà.

Le reste ne bouge pas par rapport à la v2 :

- voie CPU 8 279 µs, voie GPU 3 417 µs (préparation 2 784 + envoi 633) ;
  gain 4,9 ms par image de banc ;
- le GPU ajoute 212 µs pour le calcul du 0338 (le calcul de 1/w et de STQ
  coûte un peu plus que la v2) ;
- remplissage identique à la v2 au pour cent près.

## Étape 9 (2026-11-27) : programme 0x0298 sur le GPU, image de ville synthétique

Deux questions restées ouvertes après l'étape 8 : les autres programmes VU1
peuvent-ils passer sur le GPU de la même façon, et combien coûtent les
52 changements de cible de rendu d'une image de ville sur un GPU à tuiles ?

### Programme 0x0298 (boîtes verticales, 12,7 % du VU1)

- `gpu/pack0298.h` : un dessin instancié par exécution
  (`sceGxmDrawInstanced`). Flux 0 : un gabarit de 12 sommets (quel coin,
  quelle face, quel S). Flux 1 : la liste des boîtes lue telle quelle dans
  la mémoire VU (4 qwords par boîte, pas de 64 octets). Tous les champs
  utiles tiennent dans les 16 bits bas, lus en U16. Le CPU n'écrit que
  23 constantes par exécution.
- `gpu/vs_box.inc` (+ `vs_box_fn.inc`) : le shader refait par sommet ce que
  le microprogramme fait par boîte : rejet des boîtes trop proches,
  faces tournées vers la caméra, coin, projection en 12.4, couleur
  (lumières sur la normale de la face, dégradé de hauteur, brouillard sur
  la face +a), S·q/T·q/q, et le test des 8 coins (une boîte qui dépasse
  n'est pas dessinée, comme l'ADC du microprogramme).
- Vérification Mac `gpu/refcheck0298.cpp` : `hand0298` tourne avec un
  crochet après chaque XGKICK (`HAND_ON_KICK`), le paquet de chaque boîte
  est comparé au shader. 40 exécutions, 344 boîtes, 329 dessinées,
  **3 948 sommets identiques** (même valeur 12.4, Z, STQ, RGB) ; mêmes
  boîtes dessinées ou non.
- Sur la Vita (`gpubench.c` v4) : voie CPU = `hand0298` (1/w exact) et ses
  paquets ; voie GPU = le shader. Images comparées (couleurs, texture),
  temps CPU et GPU à 960×544 sur 3 copies des captures (120 dessins,
  1 032 boîtes, environ une image de ville). Le temps CPU du microprogramme
  vient du banc VU1 (s0298 : 6,29 cycles par paire).

### Image de ville synthétique (coût des changements de cible)

Reproduit le travail du GS d'une image de ville (étapes 2–3) avec des
quadrilatères :

- 26 × (cible 256×256, puis affichage) = 52 changements, 910 dessins ;
- affichage : 3,3 M pixels à la taille PS2 (31 % opaques texturés avec
  profondeur, 69 % mélangés, dont 3 recopies plein écran de la cible
  256×256) ; mis à l'échelle de la résolution Vita ;
- cible 256×256 : 5 M pixels de carrés 40×40 additifs sans texture ;
- profondeur de l'affichage gardée d'une scène à l'autre (chargement et
  enregistrement forcés) ;
- cibles créées avec plusieurs scènes par image (8 si le pilote accepte).

Mesuré aux 4 résolutions : avec les 52 changements, avec les mêmes dessins
en 2 scènes, et les 52 changements seuls (scènes vides).

### Résultats sur la console (2026-11-27, `gpu/result-vita-2026-11-27d.txt`)

**Programme 0x0298 sur le GPU : juste, gros gain CPU, mais trop cher pour le GPU tel quel.**

- `vs_box` compilé par la console : 3 732 octets (4× `vs_light`), 2,9 s
  de compilation (à faire une fois, hors jeu).
- Images : couleurs seules 0,00 % (8 pixels), avec texture **0,07 %**
  (143 pixels, presque tous à un même endroit à gauche :
  `gpu/image-v4-box-diff.png`). Couverture identique : 191 593 pixels des
  deux côtés. Images : `gpu/image-v4-box-gpu.png`, `-cpu.png`.
- CPU par image de banc (1 032 boîtes, 1,02–1,20 image de ville) :
  - voie CPU 6 240 µs = microprogramme 3 673 + paquets → sommets 2 366 +
    envoi 200 ;
  - voie GPU **568 µs** = constantes 132 + envoi 436 (les boîtes sont lues
    telles quelles dans la mémoire VU) ;
  - gain 5,7 ms, soit **4,7 à 5,6 ms par image de ville** (14–17 % d'un
    cœur à 30 images/s), plus que le 0338 (3,5–4,6 ms).
- GPU : **+6,8 ms** par image de banc (voie GPU 8,17 ms contre 1,41 ms),
  entièrement dans les sommets (sans pixels, même temps), soit 5,7 à
  6,7 ms par image de ville. Cause : le shader refait pour chacun des 12
  sommets tout le travail de la boîte (rejet, faces, test des 8 coins,
  deux éclairages, brouillard). Il faut l'alléger avant de l'adopter.

**Changements de cible : le vrai problème.**

Temps GPU par image, images enchaînées (ms) :

| résolution | 52 changements | mêmes dessins en 2 scènes | 52 changements seuls (scènes vides) |
|---|---|---|---|
| 480×272 | 40,7 | 18,8 | 25,5 |
| 640×368 | 48,9 | 21,9 | 25,9 |
| 720×408 | 52,8 | 23,3 | 26,0 |
| 960×544 | 68,1 | 29,3 | 25,6 |

- Une scène coûte **~0,5 ms de GPU quoi qu'elle contienne** et quelle que
  soit la taille de la cible (la scène vide seule du banc mesurait déjà
  0,54 ms depuis la v1). Avec du contenu, le rechargement et
  l'enregistrement de l'image et de la profondeur à chaque scène
  s'ajoutent (coût qui grandit avec la résolution : 0,42 ms par changement
  à 480×272, 0,75 ms à 960×544).
- CPU : envoyer l'image coûte 7,3 ms avec 52 changements contre 1,1 ms en
  2 scènes (~120 µs de CPU par changement).
- Cibles créées avec 8 scènes par image (accepté par le pilote).
- Conclusion : traduire le GS tel quel (une scène par changement de cible)
  est impossible : 41 à 68 ms. Il faut regrouper. La cible 256×256 n'est
  relue que 3 fois par image (étape 3) : ses dessins peuvent être
  regroupés avant chaque relecture, soit ~8 scènes au lieu de 52, si
  l'ordre réel du jeu le permet (à vérifier dans les dumps GS).
- En 2 scènes, le travail de pixels tient : 21,9 ms à 640×368, 23,3 à
  720×408 ; 29,3 ms à 960×544 (trop juste). La cible 256×256 (5 M pixels
  additifs) en pèse une bonne part : la faire en 128×128 serait un bon
  réglage graphique.

## Étape 10 (2026-11-27) : ordre des dessins d'une image, et correction de la cadence

### Enregistreur d'ordre des dessins (`patches/0004-play-gs-sequence.patch`)

Appliqué après 0001 (et `Sm2Probe.h` recopié). Quand la sonde reçoit
l'action `gsseq`, le cœur note chaque primitive (dans
`Sm2CoveredPixels`) : cible (`FRAME`), Z (`ZBUF`), `TEST`, texture (`TEX0`
: base, format, taille), mélange, type de primitive, framebuffer trouvé
par Play! pour la texture ; les primitives consécutives de même état sont
fusionnées (nombre, pixels). `SM2_GSSEQ_FRAMES` (12 par défaut) appels de
`retro_run`, ou 16 384 entrées au plus ; fichier `gsseq.<ms>.txt`. La
sonde note aussi vblanks, changements de `DISPFB`, triangles et sprites
pendant l'enregistrement.

```sh
SM2_ISO=../disc-mod/sm2-story3.iso SM2_STATE=$PWD/runs/city2/state.bin SM2_SHOT_MS=0 \
  SM2_GSSEQ_FRAMES=40 ./run.sh 300 runs/gsseq2 &
./waittitle.sh runs/gsseq2 && printf 'load\nwait:4000\ngsseq\nwait:6000\n' >> runs/gsseq2/pad.txt
python3 -I ../tools/gs_seq.py runs/gsseq2/gsseq.*.txt [-v]
```

`tools/gs_seq.py` découpe les images (le dessin passe à l'autre tampon
d'affichage), compte les changements de cible, met à part les petites
conversions, et regroupe les dessins en scènes GXM en respectant les
dépendances (lecture d'une cible comme texture, Z partagé, écritures sur la
même base ; modèle par page de base, les recouvrements partiels ne sont pas
vus).

### Correction : une image du jeu = 2 vblanks (25 images/s en PAL)

Vue de la ville (`captures/4-ville-vue-rue.png`) :

- `DISPFB` change 1,00 fois par vblank ; par vblank : EE 5,90 M
  instructions (dont ~1,2 M de travail réel), VU1 1,97 M paires (les
  chiffres de l'étape 2, qui étaient donc **par vblank**) ;
- le jeu lui-même affiche **25.00 FPS** (`SHOW_PERF_INFO=1` dans
  `[Flags]` de `GAME.INI`, profileur NGL à l'écran) ; entre deux relevés
  `bb`, 6 002 blocs EE s'exécutent exactement 108 fois en 216 vblanks ;
- donc une image du jeu = **2 vblanks** : EE réel 2,41 M instructions, VU1
  3,95 M paires, 52,7 K triangles, 18,2 M pixels.
- Première estimation (fausse) : 0,6 image par vblank, tirée du compteur de
  triangles de la sonde (31 500 par vblank contre 52 700 par image) ; ce
  compteur ne colle pas aux images (cause non cherchée), ne plus s'en
  servir pour compter les images.

Toutes les mesures « par image » des étapes 2 à 9 sont par vblank. Les
coûts unitaires restent justes ; à 30 images/s sur la Vita, il faut 2 fois
le travail compté (voir `../ETUDE.md`, « Correction »).

### Une image de la ville, dans l'ordre (moyenne sur 15 images)

- 18,15 M pixels (taille PS2) : affichage 512 de large 7,1 M, tampon de
  lumières 256×256 (fbp 400) **10,3 M** (6 072 triangles plats additifs,
  testés contre une profondeur réduite), le reste petit.
- **116 changements de cible**, dont **98 petites conversions** : 32 sprites
  texturés (PSMT8 à travers une palette) écrits dans une cible de 2 048 de
  large posée sur la zone des textures (fbp 400 à 501), 2 048 pixels
  chacune, intercalées dans le dessin de la scène. Leur source est une
  texture envoyée par le jeu : le CPU peut les faire (~150 K pixels par
  image) sans scène GPU.
- Sans elles, 15 changements ; regroupées : **17 scènes** au minimum :
  1. fbp 384 (128 de large, 637 primitives avec son propre Z), relue par
     la scène principale ;
  2. affichage (45 000 primitives) ;
  3. profondeur de l'affichage réduite en 256×256 (Z24 lu comme texture,
     écrit dans fbp 400 puis recopié dans fbp 0 en Z24, 256 de large) ;
  4. tampon d'ombres (volumes d'ombre des immeubles) : effacement, 6 072 triangles testés contre cette
     profondeur, puis 4 passes qui relisent le tampon lui-même (CT32,
     CT24, PSMT8H = alpha comme index de palette, CT16) : 5 scènes, avec
     copie ou double tampon ;
  5. application sur l'affichage (16 sprites plein écran), effacement de la
     zone Z (fbp 0), HUD ;
  6. fbp 404 (128×128, relu par la scène principale de l'image suivante),
     avec une passe CT16 sur lui-même, puis une réduction 64 → 32 → 16
     (fbp 402, 401, 400).
- 5 dessins par image relisent leur propre cible.
- Au coût mesuré à l'étape 9 (~0,5 ms par scène), 17 scènes = ~8,5 ms de
  GPU par image, avant les pixels.

## Étape 11 (2026-11-27) : ce qu'on peut couper pour viser 30 images/s

### Réglages du moteur dans `GAME.INI`

Le moteur (NGL 2.2 de Treyarch) lit dans `GAME.INI` des dizaines de
réglages de développement (liste : chaînes autour de `STORY_MISSION` dans
l'ELF). `[Flags]` : `NOM=1` ; `[Ints]` : `NOM=valeur`. Beaucoup sont
inactifs dans la version commerciale. `probe/runcfg.sh <nom> [CLÉ=1 |
I:CLÉ=n ...]` démarre le disque story3 avec ces réglages, va sur le toit
(même vue que `captures/4-ville-vue-rue.png`), prend deux relevés `bb` à
10 s d'écart, une séquence GS et des captures ; plusieurs en parallèle.
`tools/cfg_report.py runs/cfg-*` compare, par image du jeu (images
comptées par les blocs EE exécutés une fois par image).

| run | img/s Play! | EE M/img | VU1 Mpaires | K tri | sprites | M px | affich. | autres | chgts | conv. | scenes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| cfg-base | 25.0 | 2.41 | 3.95 | 52.7 | 2378 | 18.21 | 7.13 | 11.09 | 111 | 94 | 17.0 |
| cfg-nostencil | 25.0 | 2.27 (-6 %) | 3.70 (-6 %) | 45.1 (-15 %) | 2533 | 7.32 (-60 %) | 6.86 (-4 %) | 0.46 (-96 %) | 116 | 102 | 10.0 (-41 %) |
| cfg-noshadow | 25.0 | 2.41 (+0 %) | 3.95 (+0 %) | 52.8 (+0 %) | 2361 | 18.23 (+0 %) | 7.13 (-0 %) | 11.10 (+0 %) | 110 | 93 | 17.0 (+0 %) |
| cfg-ents | 25.0 | 2.11 (-13 %) | 3.46 (-12 %) | 40.9 (-23 %) | 1613 | 17.98 (-1 %) | 6.88 (-3 %) | 11.09 (+0 %) | 76 | 65 | 16.0 (-6 %) |
| cfg-rgns | 25.0 | 1.58 (-34 %) | 0.82 (-79 %) | 15.6 (-70 %) | 630 | 11.99 (-34 %) | 0.88 (-88 %) | 11.10 (+0 %) | 34 | 18 | 17.0 (+0 %) |
| cfg-floor | 25.0 | 1.25 (-48 %) | 0.25 (-94 %) | 1.2 (-98 %) | 190 | 0.90 (-95 %) | 0.61 (-91 %) | 0.29 (-97 %) | 14 | 4 | 9.0 (-47 %) |
| cfg-fc150 | 25.0 | 2.37 (-2 %) | 3.55 (-10 %) | 37.8 (-28 %) | 2555 | 17.39 (-4 %) | 6.26 (-12 %) | 11.13 (+0 %) | 118 | 99 | 17.0 (+0 %) |
| cfg-fc300 | 25.0 | 2.40 (-0 %) | 3.72 (-6 %) | 42.9 (-19 %) | 2357 | 17.75 (-3 %) | 6.71 (-6 %) | 11.04 (-0 %) | 110 | 93 | 17.0 (+0 %) |
| cfg-fc600 | 25.0 | 2.38 (-1 %) | 3.74 (-5 %) | 46.5 (-12 %) | 2357 | 18.00 (-1 %) | 6.96 (-2 %) | 11.04 (-0 %) | 110 | 93 | 17.0 (+0 %) |
| cfg-combo | 25.0 | 2.26 (-6 %) | 3.47 (-12 %) | 34.9 (-34 %) | 2245 | 6.89 (-62 %) | 6.44 (-10 %) | 0.44 (-96 %) | 105 | 93 | 10.0 (-41 %) |
| cfg-lowlods | 25.0 | 2.41 (-0 %) | 3.95 (-0 %) | 52.7 (+0 %) | 2357 | 18.17 (-0 %) | 7.12 (-0 %) | 11.04 (-0 %) | 110 | 93 | 17.0 (+0 %) |
| cfg-passes | 25.0 | 2.41 (+0 %) | 3.95 (-0 %) | 52.8 (+0 %) | 2357 | 18.17 (-0 %) | 7.13 (+0 %) | 11.05 (-0 %) | 110 | 93 | 17.0 (+0 %) |
| cfg-noparts | 25.0 | 2.41 (+0 %) | 3.96 (+0 %) | 52.5 (-0 %) | 2421 | 18.24 (+0 %) | 7.13 (+0 %) | 11.12 (+0 %) | 113 | 95 | 17.0 (+0 %) |
| cfg-noblur | 25.0 | 2.41 (-0 %) | 3.96 (+0 %) | 52.6 (-0 %) | 2447 | 18.25 (+0 %) | 7.13 (+0 %) | 11.12 (+0 %) | 114 | 96 | 17.0 (+0 %) |
| cfg-perf | 25.0 | 2.51 (+4 %) | 3.95 (+0 %) | 52.8 (+0 %) | 2548 | 18.30 (+0 %) | 7.20 (+1 %) | 11.10 (+0 %) | 110 | 93 | 17.0 (+0 %) |

Lecture (« affich. » : pixels de l'image ; « autres » : surtout le tampon
d'ombres 256×256) :

- `DISABLE_STENCIL_SHADOWS` : **les volumes d'ombre** (l'ancien « tampon de
  lumières » : ombres des immeubles projetées sur toute la ville, la zone
  à l'ombre est assombrie). Sans eux : pixels −60 %, scènes 17 → 10, EE et
  VU1 −6 %. L'image devient uniformément éclairée ; l'ombre portée de
  Spider-Man (autre effet) reste.
- `DISABLE_RENDER_ENTS` : retire Spider-Man et les voitures : EE −13 %,
  VU1 −12 %, conversions 94 → 65 (une partie sert aux couleurs des
  véhicules). Vue du toit : presque pas de piétons.
- `DISABLE_RENDER_RGNS` : retire la ville : VU1 −79 %, EE −34 %. Le décor
  proche fait l'essentiel du VU1.
- `floor` (ville, entités et ombres retirées) : il reste **1,25 M
  instructions EE** par image (logique du jeu, ciel, HUD) : incompressible
  par des réglages.
- `FAR_CLIP_PLANE` (Int) : 150 coupe les immeubles lointains (visible),
  VU1 −10 % ; 300 : −6 %, presque invisible ; 600 : −5 %.
- Sans effet : `DISABLE_SHADOWS`, `RENDER_LOWLODS`, `DISABLE_ENV_PASS`,
  `DISABLE_DECAL_PASS`, `DISABLE_DETAIL_PASS`, `NO_PARTICLES`,
  `NO_BILLBOARDS` (pas de particules dans cette vue),
  `DISABLE_FULLSCREEN_BLUR`. `FOG_OVERRIDE` + `FOG_DISTANCE=150` : image
  grise, inutilisable.
- `SHOW_PERF_INFO=1` : profileur NGL à l'écran (FPS, temps de soumission,
  sommets, polygones, téléchargements de textures).
- Foule et circulation : paramètres des scripts (`CIVILIAN_HANDLER` :
  `MAX_ONSCREEN`, `MIN_ONSCREEN`, `MAX_PEDS_ALLOWED_TO_PROCESS`, distances
  caméra ; `TRAFFIC_HANDLER`), pas dans `GAME.INI`. À mesurer dans une vue
  de rue avec des piétons.

### EE : profil plat, sauf le rendu de la ville

`eerecomp/funcprof.py` sur `cfg-base` : la fonction la plus chère fait
3,6 % du travail réel. Base contre `rgns` : le travail EE qui disparaît
sans la ville (0,61 M par image, attribué par fonction) tient dans peu de
fonctions : 10 fonctions = 56 %, 25 = 77 % (`00499710`, `0049F1DC`,
`003E11C4`, `0051F448`, `00515004`, ...). Candidates à une réécriture à la
main.

### Budget à 30 images/s (444 MHz, 33,3 ms par cœur et par image)

Coûts unitaires mesurés sur la console : EE 6,5 à 8,3 cycles par
instruction MIPS (étape 7), VU1 ~6,6 cycles par paire (versions à la main),
GPU 320 à 400 Mpx/s texturé, 0,5 ms par scène.

| | tel quel | ombres coupées, `FAR_CLIP_PLANE=300` | + leviers techniques |
|---|---|---|---|
| EE (un seul cœur) | 35 à 45 ms | 33 à 42 ms | ~21 à 26 ms (code traduit à ~5 cycles/instruction, fonctions de la ville à la main) |
| VU1 sur CPU | 59 ms | 52 ms | ~39 ms sur 2 cœurs (0338 et 0298 sur le GPU) |
| traduction GS, envoi | ? | ~5 ms si le VU1 écrit directement des sommets GXM (sinon +15 à 20 ms de conversion des paquets) | ~5 ms |
| GPU | ~45 ms | ~23 à 28 ms (avec un `vs_box` allégé) | idem |

Sur le papier, 30 images/s tient avec : ombres coupées, distance 300, EE
mieux traduit (−25 à 40 %) et fonctions de rendu de la ville à la main, VU1
en partie sur le GPU et le reste réparti sur 2 cœurs, sommets GXM écrits
directement par le VU1. Marges restantes : foule et circulation (à
mesurer), `FAR_CLIP_PLANE=150` (VU1 −10 %), d'autres programmes VU1 sur le
GPU, 500 MHz (+12,6 %), résolution.

## Étape 12 (2026-11-27) : jouer sur le Mac, options changées en pleine partie

Dossier `../jouer/` (mode d'emploi : `../jouer/LISEZMOI.md`) : `Spider-Man
2.app` lance RetroArch (cask `retroarch-metal`, universel ; le cask
`retroarch` est x86_64 seul et n'a pas `glcore`) avec un cœur Play! propre
(`upstream/Play-jouer` : Play! d'origine + correctif MCMAN + `0002` +
`patches/0005-play-sm2-options.patch`), disque européen d'origine, en
français, carte mémoire dans `jouer/donnees/`.

Options du moteur en mémoire (exécutable PAL) :

- l'objet des options est pointé par le mot en `0x608CC0` ; drapeaux
  (entiers) à `+4 + 4 × i` (145, noms en `0x6086A0`), chaînes à `+584`,
  entiers à `+728 + 4 × i` (38, noms en `0x608B90`, valeurs par défaut en
  `0x608C28`) ; accès par `0x432688` (drapeau) et `0x4326A8` (entier) ;
- `DISABLE_STENCIL_SHADOWS` (83) est relu à chaque image (`0x3AEF90`,
  108 fois en 108 images) : modifiable en direct ;
- `FAR_CLIP_PLANE` (entier 15, 10 000 par défaut) n'est lu qu'au
  chargement d'un niveau (`0x3F4A54`), vers des flottants que le rendu
  relit à chaque image : `0x5E57CC` = plan proche (0,1), `0x5E57D0` = plan
  lointain, `0x5E57D8` = 1 / lointain ; on les écrit directement.

Le cœur (`Sm2ApplyOptions`, à chaque `retro_run`) écrit ces valeurs selon
deux options RetroArch (`sm2_ombres`, `sm2_distance`). La sonde peut les
changer : action `opt=<clé>=<valeur>` dans `pad.txt` ou `SM2_OPT_<clé>`.
Vérifié en pleine partie (`runs/opts-live`) : ombres coupées 18,3 → 7,3 M
pixels et 17 → 10 scènes ; distance 150 : 44,8 → 31,4 K triangles ; tout
rétabli : identique au départ.

Vitesse de Play! sur ce Mac (M1 Pro), sans limiteur, état `runs/city2` :
**~35 vblanks/s en ville au lieu de 50** (70 %), avec le cœur instrumenté
comme avec le cœur propre, et ombres coupées ou non : l'émulation du
processeur (EE + VU1 sur un seul fil) est le frein, pas le GPU. Le jeu est
donc au ralenti en ville sur le Mac. Sans limiteur, RetroArch laisse les
scènes légères filer à ~90 vblanks/s : le lanceur met
`PLAY_LIMIT_FRAMERATE=1` (limiteur de Play!, plafond à 50). Pour des essais
automatiques : `--max-frames`, et `pause_nonactive = "false"` sinon
RetroArch se met en pause quand sa fenêtre n'a pas la main. `SM2_SPEEDLOG=1`
affiche les vblanks par seconde.

## Étape 13 (2026-12-23) : premier VPK jouable (`port/`)

`port/` = Play! porté sur la Vita, sans RetroArch : tout le code EE traduit
en C et lié dans le programme, les programmes VU1 écrits à la main, le JIT
AArch32 de Play! pour le reste (IOP, VU0, VU1 rares), le GS rendu par GXM
(`src/GSH_Gxm.cpp`). VPK livré : `sm2-vita/a-installer/sm2vita.vpk` (avec
`LISEZMOI.md`), TITLE_ID PSTV00002, sans donnée du jeu.

Construire : `./corebuild.sh 8` (si Play! change), `./vpk.sh link`,
`sim/cache.sh 5` (refait `jit.bin`), `./vpk.sh`. Si `vpk.sh` affiche
WARNING, `jit.bin` ne correspond plus au programme : refaire le cache.

**Cache du JIT** (`src/block_cache.cpp`) : 3092 blocs précompilés dans
`app0:jit.bin`, les nouveaux ajoutés à `ux0:data/sm2vita/jit.bin`. Lié à un
identifiant de construction, adresses relatives (le noyau peut charger le
programme ailleurs).

**Banc ARM** (`sim/run.sh`) : le vrai `sm2vita.elf` dans Unicorn, GXM
logiciel de `maccheck`. Environ 1 vblank/s : montre les plantages et les
images fausses, pas la vitesse.

Défauts trouvés et corrigés grâce au banc :

- Tampon d'écriture du GS trop petit pour la mission 3 : la suite était
  perdue sans message. Agrandi à 0x80000, et vidé quand il est plein.
- NEON arrondit au plus proche, la PS2 tronque : mauvais numéros de page de
  texture (programme VU1 0x33E8). Additions, soustractions et
  multiplications du JIT passées en VFP scalaire avec troncature.

**Mélange de repli** : les shaders lisent la cible par `FRAGCOLOR`, que le
compilateur de la console refusera peut-être (aucun homebrew lu ne
l'emploie). Au premier refus, passage définitif au mélange fixe du GXM
(`GetFixedBlend`) ; `melange=2` dans `options.txt` le force. Vérifié sur le
Mac avec `NOFRAGCOLOR=1` et sur le banc avec `melange=2` : à l'œil, seules
de petites différences (reflets des voitures). Approché quand C = alpha de
la cible, et l'alpha écrit n'est pas toujours celui du GS.

Vérifié : ville et mission 3 depuis un état sauvegardé (premières images
seulement), démarrage depuis le disque jusqu'à la vidéo Activision,
relogement du `.velf` (`sim/velfcheck.py`), absence d'ISO et de libshacccg.

**Pas vérifié : rien n'a tourné sur la console.** Restent ouverts la
compilation des shaders, la mémoire réelle, le son, les menus et la vitesse
(attendue nettement sous 25 images/s en ville : EE 35 à 45 ms et VU1
~59 ms de CPU par image à 444 MHz). Pas encore de choix de résolution ni
de fréquence.

### Premier lancement sur la console (2026-12-23), puis version 0.11

La 0.10 démarre, trouve l'ISO, crée la machine, puis s'arrête : GXM ne peut
pas réserver 104 Mo de mémoire vidéo (80024309,
`NO_FREE_PHYSICAL_PAGE_CDRAM`). Journaux : `port/vita-logs/2026-12-23a/`.
La 0.11 mesure la place libre (`sceKernelGetFreeMemorySize`) et réduit au
besoin ; sur le Mac, 48 Mo donnent les mêmes images.

**Compilateur de shaders de la console sur le Mac** (`port/shacc/`) :
`libshacccg.suprx` de la Vita de l'utilisateur, exécuté dans Unicorn (27
fonctions importées). Ne jamais le distribuer. Résultats : `FRAGCOLOR` est
refusé (erreur 6413), les 355 variantes de `keys.txt` compilent.
`shacc/build.sh` remplit `port/shaders/`, emballé dans le VPK.

Le mélange fixe du GXM est donc le chemin normal (`melange=1` force
`FRAGCOLOR`, pour le Mac seulement). Comparé aux formules exactes : au plus 1
niveau d'écart en ville ; mission 3, ~390 pixels sur 522 240 (voitures), et
~5000 avec les ombres.

### Version 0.12 : vitesse (2026-12-23)

Constat de l'utilisateur sur la 0.11 : 2 images/s même dans les logos. Le
journal (`port/vita-logs/2026-12-23c/`) : écran noir du démarrage 5 vblanks/s,
écran légal 17, vidéos 4, 3D 2,4 à 4 (50 = pleine vitesse). L'ISO n'est pas la
cause : le banc, qui ne compte aucun temps de disque, retrouve ces chiffres à
17 % près (202 ms par vblank dans les vidéos, environ 235 sur la console).

Banc (`sim/prof.sh`, `sim/profv.sh`), ms par vblank à 444 MHz, fil « emu » :

| Scène | 0.11 | 0.12 |
|---|---|---|
| démarrage (écran noir) | 122 | 44 |
| écran légal | 48 | 10 |
| vidéo des logos | 202 | 20 |
| ville | 198 | 68 |
| mission 3 | 207 | 63 |

Fil « gs » : ville 217 → 30, mission 3 253 → 30. Rien de la 0.12 n'est encore
mesuré sur la console.

Ce qui a changé :

- Envois et décodages GS en NEON (`gs_swizzle.h`, `gs_textures.h`), VIF et GIF
  en NEON.
- Tout le VU1 en natif : les 98 programmes restants sont traduits par
  `vu/vuauto.py` (contrôle sur captures, puis `vu/armcheck.py` : le code ARM
  dans Unicorn contre le Mac). Cinq programmes gardent l'arrondi vers zéro
  (`VU_PRECISE`, VFP) : NEON arrondit au plus proche et décalait des petites
  copies de textures. Les captures (`vu/live`) ont été effacées ;
  `maccheck/build-unpack.sh` et `check-unpack.sh` (`SM2_VU_DUMP`) les refont.
- Attentes : `NAPS` et `YIELDS` dans `ee2c.py` (mise à jour du son appelée 490
  fois par vblank pendant les vidéos ; boucles qui ne font que céder la main).
- IOP : les appels entre modules sont reliés directement au premier passage
  (`IopBios.cpp`), au lieu d'une recherche par nom à chaque appel.
- Vidéo (IPU) : `IpuFast.h` (déquantification, IDCT et couleurs en NEON),
  codes courts lus par table. Contrôles : `port/checks/ipucheck.cpp`, et
  `-DSM2_CHECK_DCT` (3 M de blocs de vraies vidéos relus par l'ancien lecteur,
  aucun écart).
- Son : `CSpuBase::Render` traite les voix l'une après l'autre ;
  `port/checks/spucheck.sh` : mêmes échantillons et mêmes états que l'ancien.
- Rectangles noirs dans les vidéos : un envoi identique à la mémoire GS était
  ignoré alors que le GPU avait dessiné par-dessus (`IsDrawn`).
- Disque : 4 tampons de 128 Ko, et une ligne `[STAT] disc` dans `log.txt`.

Reste pour la ville (68 ms, il en faut 20), en millions de cycles par vblank :
VIF 7, GIF et divers 6, EE 5,4, VU1 5, son 1, tout sur un seul cœur. Prochain
levier : VU1 + VIF sur le cœur 2, presque libre.

### Version 0.12 sur la console, puis version 0.13 (2026-12-23)

Journal de la 0.12 (`port/vita-logs/2026-12-23d/`, CPU à 500 MHz), en vblanks
par seconde (50 = pleine vitesse), entre parenthèses la 0.11 à 444 MHz :
démarrage 12–17 (5), écran légal 47–49 (17), vidéos 23,5–28 (4), menus 49,5
(17), ville 8,7–9,2 soit 4,4 images/s (2,4–3,2), autres lieux 6,6–13,5.
Attente du disque : 0 à 4 % en jeu, 1,3 à 3,1 % dans les vidéos. L'ISO est hors
de cause. Les prévisions du banc étaient deux fois trop optimistes dans la
ville : il ne comptait ni les défauts de cache ni les réveils entre cœurs.
`SM2_CACHE=1` compte maintenant les défauts de cache (ville : 69 M de cycles
par vblank pour le fil emu de la 0.12, environ 57 M sur la console).

Ce qui a changé dans la 0.13 :

- **Géométrie sur le cœur 2** (`WorkerThread.h`, `Ee_SubSystem.cpp`, `DMAC`,
  `Vif`) : VIF1, VU1 et GIF tournent sur leur propre fil. Le jeu envoie une
  liste par image, coupée en ~37 morceaux par des interruptions, et n'attend
  jamais. `vif1_fil` : 0 sur place, 1 sur place avec effets retardés, 2 fil
  avec délai fixe (résultats reproductibles), 3 fil avec effets dès que prêts
  (défaut). Sur Mac : `SM2_VIF1`, `SM2_VIF1_WINDOW`.
- **File de commandes GS sans verrou** (`GsCommandQueue.h`), contrôle
  `checks/queuecheck.sh`.
- **Tampons d'écriture GS de 64 Ko** repris du dernier rendu au premier
  (`NextWriteBuffer`), au lieu de 2 × 8 Mo : −1,6 M de cycles sur vif1.
- **`horloge=N`** (`g_eeClockDivider`, Mac : `SM2_CLOCK`) : l'EE exécute N fois
  moins d'instructions par seconde de jeu, ses compteurs avancent comme avant.
  Le jeu saute des images et garde sa vitesse. Jusqu'à 5, aucun effet. À 8,
  vidéos identiques. À 14, vidéos en retard. Aucune image incomplète vue sur 16
  captures de suite (mission) à 8 et à 14.
- `log.txt` : `[STAT] cores` (part du temps de chaque fil par activité) et
  `[STAT] threads`.

Banc avec cache, M de cycles par vblank (÷ 0,444 = µs à 444 MHz) :

| Scène | emu | vif1 | gs |
|---|---|---|---|
| écran légal | 5,7 | 0 | 0,2 |
| vidéo | 10,5 | 0 | 6,0 |
| ville | 23,9 | 22,7 | 23,5 |
| mission | 24,3 | 20,0 | 24,5 |
| ville, `horloge=8` | 17,4 | 17,1 | 17,6 |
| ville, `horloge=14` | 11,3 | 10,0 | 10,8 |

Contrôles : `maccheck/threads.sh` (mode 2 = mode 1), mode 0 identique aux
images `good-city` et `good-story`. Rien de la 0.13 n'est encore mesuré sur la
console.

Pièges :

- Les variables de condition du pthread de vitasdk perdent un réveil si deux
  fils attendent sur la même : un nouveau venu vole le jeton. Un seul fil par
  variable.
- `sim/run.sh` refait `sym.txt` après une édition de liens : lancer un premier
  essai (ou `cache.sh`) avant d'en lancer plusieurs en parallèle.

### Version 0.13 sur la console, puis version 0.14 (2026-12-23)

Journaux : `port/vita-logs/2026-12-23e/` (`log-precedent.txt` : `horloge=1`,
`log.txt` : `horloge=8`), CPU à 500 MHz. Aucun plantage.

| | 0.12 | 0.13 | 0.13, `horloge=8` |
|---|---|---|---|
| menus, écran légal (vblank/s, 50 = pleine vitesse) | 47–50 | 49–50 | |
| vidéos | 23,5–28 | 22–25 | 26 |
| ville | ~9 | 12,6 | 28–30 |
| ville, images/s réelles | 4,4 | 6,3 | ~6,2 |

L'estimation (7 à 10 images/s en ville, vidéos plus rapides) était trop
optimiste. Le banc sous-estime la console de ~1,5× sur les cœurs « vif1 » et
« gs », de ~1,2× sur « emu ». Une image de ville durait ~158 ms : vif1 133,
gs 137, emu 110. Avec `horloge` > 1, « images/s » du journal comptait des
images montrées deux fois (corrigé en 0.14).

Changements de la 0.14 :

- **Textures par contenu** (`GSH_Gxm.cpp`, `TransferContent`…) : 98 % des
  envois de la ville ramènent un contenu déjà vu (751 contenus, 2 Mo). Une
  texture utilisée telle quelle est lue par le GPU depuis son contenu et ne
  passe plus par la mémoire du GS. Cette mémoire n'est écrite que bloc par
  bloc, quand quelqu'un la lit (`TouchBlock`/`TouchRange`/`TouchPixels` : à
  appeler avant toute lecture ou écriture de `m_pRAM`). Ville : 93 Mo
  écrits → 23.
- **Bandes de triangles** (`PackedStrip`) : 120 000 sommets par image, presque
  tous en bandes de 12 à 60 sommets, boucle NEON dédiée.
- Palettes en NEON (`ReadCLUT8`, `MakeLinearCLUT`), conversions 8×8 par table
  (`ConvertBlock`).
- **UNPACK directs** (`ee/VifFast.h`, `CVif1::ProcessBlock`) : WL vaut toujours
  1 et huit couples type/masque font 97 % des éléments ; boucles entières
  simples, commandes lues droit dans la mémoire.
- Registres du VU1 gardés entre deux programmes natifs (`HostVu1Sync` avant
  toute lecture de `m_VU1.m_State`), pas de recherche de blocs JIT quand il
  n'y en a aucun.
- Trois trames d'avance au lieu de deux (`MAX_INFLIGHT_FRAMES`, arbre Vita
  seulement : sur le Mac, cela décale l'instant des captures). Dans les
  vidéos, le fil principal attendait le GS 12 % du temps.

Banc avec caches, M cycles par vblank :

| | ville 0.13 | ville 0.14 | mission 0.13 | mission 0.14 |
|---|---|---|---|---|
| emu | 23,9 | 22,5 | 24,3 | 22,1 |
| vif1 | 22,7 | 15,7 | 20,0 | 13,8 |
| gs | 23,5 | 15,2 | 24,5 | 14,2 |

Le fil « emu » (code du jeu, IOP, son) est maintenant le plus long : c'est le
prochain mur. Essayé sans effet : code EE compilé en `-Os` (−15 % de taille,
mêmes défauts de cache). Vérifié : `maccheck/imgs.sh` (ville 4/4, mission
4/4), `threads.sh` (4/4, 4/4), UNPACK sur 42 000 essais aléatoires.

Les vidéos sont limitées par « emu » : IPU ~50 % du temps, ~42 ms par image.

### Version 0.14 sur la console, puis version 0.15 : le HUD (2026-12-23)

Journaux : `port/vita-logs/2026-12-23f/` (`log-precedent.txt` : `horloge=1`,
`log.txt` : `horloge=8`), 500 MHz, aucun plantage en 286 et 180 s. En jeu :
7 à 11 images/s réelles (`horloge=1`, 14 à 21 vblank/s), 6 à 12 avec
`horloge=8` (20 à 31 vblank/s). Écran de vidéo : 26 à 38 vblank/s. En ville les
trois cœurs sont presque à égalité : emu ~82 % (attend vif 11 à 17 %), vif1
~75 %, gs ~75 %. Gagner sur un seul ne rapporte donc plus que ~10 %.

**Défaut signalé : jauge de vie cachée par le décor.** Avant le HUD, le jeu
efface la profondeur (adresse 000000, 512×512, Z24) deux fois plus vite que la
normale : FRAME = 000000 et ZBUF = 080000, soit la première moitié du tampon
vue comme une couleur et la seconde comme une profondeur. L'afficheur y voyait
deux tampons sans rapport et la vraie profondeur gardait la ville. Même astuce
en 300000/308000 pour la texture de l'ombre de Spider-Man (moitié basse jamais
effacée).

`CGSH_Gxm::ClearRectangle` : un lot de sprites unis qui couvre la largeur est un
effacement, dessiné en un rectangle. Si ZBUF = FRAME + largeur × lignes × 4, les
deux moitiés sont un seul tampon : la profondeur s'il est utilisé ainsi en
dernier, sinon l'image (`usedAt`, qui compte aussi les copies et l'affichage :
pendant les vidéos, 000000 est l'image affichée, remplie par copies). La
profondeur s'efface dans la scène en cours, programme de couleur coupé
(`sceGxmSetFrontFragmentProgramEnable`, comme vitaGL) : deux scènes de moins par
image. Au passage, la dernière colonne et la dernière ligne sont enfin effacées
(les sprites du jeu finissent à 511,06).

Pourquoi les contrôles ne l'avaient pas vu : `good-*` venait de cet afficheur.
Nouveau : `probe/sm2probe` charge les états de `maccheck` (`SM2_STATE=…zip`,
action `load`) et donne les images de l'afficheur de référence. Les noms de
l'intro coupés par les immeubles y sont aussi. (Conclusion d'alors, « voulu par
le jeu » : **fausse**, voir la version 0.17, c'est un défaut du JIT VU1.)
Écart connu : la référence assombrit tout l'écran avec les ombres des immeubles
(`ombres=1`), le port seulement la zone à l'ombre. **Éclairci dans la 0.55** :
défaut de Play! (registre P du VU1), les deux étaient faux ; voir « 0.55 ».

Outils : `X=-DDRAWLOG maccheck/build.sh` puis `log:<ms>` dans un script écrit
chaque dessin (tampons, tests, boîte, profondeur, couleur). `check2.sh` =
`check.sh` avec `PROG=` pour comparer deux programmes.

### Version 0.15 sur la console, puis version 0.16 (2026-12-23)

Journal : `port/vita-logs/2026-12-23g/log.txt`. HUD toujours caché : GXM a refusé
les 1 297 effacements de la profondeur (`[GS] clear: 805B0011`,
UNIFORM_BUFFER_NOT_RESERVED). L'espace des uniformes était réservé **avant**
`sceGxmSetVertexProgram`, or choisir un programme annule la réservation : toujours
programmes d'abord, réservations ensuite. Corrigé en 0.16, avec un repli
(`m_clearMethod` : 0 = programme de couleur coupé, 1 = programme qui n'écrit
aucun canal) ; le journal dit laquelle sert (`the depth is cleared (method N)`).

`maccheck/fakegxm.cpp` (Mac et banc) refuse maintenant un dessin dans ce cas,
avec la même erreur que la console (vérifié avec le code de la 0.15), et
`check.sh`/`check2.sh` comptent les erreurs 805B : il doit y en avoir 0.

### Version 0.16 sur la console, puis version 0.17 : le plantage (2026-12-23)

Journal : `port/vita-logs/2026-12-23h/log.txt`. HUD confirmé bon par
l'utilisateur. Plantage en passant le didacticiel (« data abort » sur le fil
vif1, dans la copie de code de `CMemoryFunction`).

Cause : le droit d'écrire dans la mémoire de code appartient à **un seul fil**.
Dans le rapport, un seul fil a le domaine ouvert (DACR 15455571, le fil emu),
les autres non (15455551), vif1 compris, alors qu'il venait d'appeler
`sceKernelOpenVMDomain`. Tant que tous les programmes VU1 avaient une version
native, vif1 ne compilait rien ; au premier programme inconnu, il plantait.

Correction (`deps/CodeGen/src/VitaCodeArena.cpp`) : un fil « code » fait toutes
les écritures (`VitaCodeArena::Write`), les autres attendent ; plus de
`BeginModify` sur la Vita, `CMemoryFunction::Patch` à la place. Le banc
applique la même règle : la 0.16 y plante par le même chemin, la 0.17 non, même
avec tous les programmes VU1 au JIT (`vu1_natif=0`). `SM2_VMFREE=1` lève la
règle.

Programme en cause : entrée 03B8 d'un module jamais capturé, à 4A5504 dans
`SLES_523.72`. La section `.vutext` contient les **40 modules VU1** du jeu
(paquets MPG à la suite) ; 8 n'ont aucune version native : fichier 4A5504,
4AC5F4, 4B6AA4, 4BB3D4, 4C32A4, 4CE9E4, 4D5834, 4DEAA4. Un programme inconnu est
maintenant signalé (`[VU1] no native program for…`) et enregistré avec ses
entrées dans `ux0:data/sm2vita/vu1-<entrée>-<code>.bin` (10 passages au plus,
enregistrements de 33 408 octets : 16 mots d'en-tête, VF, VI, microcode,
mémoire), pour écrire sa version native et la vérifier. `vu1_natif=4999` cache
les trois premiers programmes, pour l'essayer.

Le didacticiel passé n'a pas été rejoué : l'endroit où le jeu pose la question
(« VEUX-TU PASSER LE DIDACTICIEL ? ») n'a pas été trouvé.
`maccheck/st-tuto/tuto.zip` = début du didacticiel.

Défaut trouvé au passage : le **JIT VU1 de Play!** étire des toits en longues
bandes rayées (Mac, et Vita avec `vu1_natif=0`) ; les programmes natifs ne le
font pas. `maccheck` et `sm2probe` passent toujours par ce JIT : leurs images de
ville ont ces bandes, celles du banc sont justes. Cause non cherchée. Les
références `good-*` se refont avec `ref.txt` (story : ombres 0).

### Version 0.17 sur la console, puis version 0.18 : moins d'attentes, 15 programmes VU1 (2026-12-23)

Journal : `port/vita-logs/2026-12-23i/`. 468 s de jeu, plus de plantage
(confirmé par l'utilisateur, qui est allé plus loin). `horloge=8` : 21–35
vblank/s et 5–14 images/s en jeu, vidéos ~30 vblank/s ; chute à 12–20 vblank/s
là où tournent des programmes VU1 inconnus (15, enregistrés). Ailleurs aucun
cœur n'est saturé : emu attend la géométrie 11–33 % du temps, vif1 est inactif
16–54 %.

**Pourquoi ces attentes.** La liste d'affichage d'une image est coupée en 30 à
40 morceaux par des interruptions VIF1. Le gestionnaire du jeu (517AF8) appelle
la fonction suivante d'une liste chaînée (nœud à [612338] : fonction, argument,
suivant ; faits [61231C], total [612320]), puis relance VIF1 (FBRST=8). Mesuré
sur trois scènes : 85 % des coupures appellent 516970, qui envoie des textures
au GS par le canal 2. Restent 519AC4 (copie de 8 octets) et 517A3C (fin
d'image). À chaque coupure, vif1 s'arrêtait jusqu'à ce qu'emu passe par là.

**Correction** (`Ee_SubSystem.cpp`, les deux arbres) :
- `RunVif1Interrupt` : le fil vif1 fait lui-même 516970 et 519AC4 (il vérifie le
  code du jeu avant) et continue. 37 travaux par image → 2.
- `TakeVBlank` : à la trame, si vif1 ou le GS travaille et que l'adresse
  affichée n'a pas changé, pas d'échange d'image, donc pas d'attente. L'image
  finie est montrée au départ de la liste suivante (`CGSHandler::ShowImage`,
  GS en retard d'une image au plus).
- `GIF_MODE`, écrit une fois par image, ne fait plus attendre.
- L'échéance vaut pour toute la liste (9 M de cycles), et non plus 0x80000 par
  morceau.
- `log.txt` : nouvelle ligne `[STAT] geometry` (listes/s, interruptions faites
  par vif1, attentes par cause : late, vblank, register, other).

Le gain de vitesse n'est **pas mesuré** : le banc ne reproduit pas les attentes
entre fils. D'après le journal de la 0.17 (80 ms par image en ville : emu 64 ms
de travail, vif1 63, gs 48), le plafond serait vers 14–15 images/s au lieu de
12,5 à cet endroit. Au-delà, il faut réduire le travail lui-même.

**15 programmes VU1** de plus (153 entrées dans `vu1/table.h`) :
`vu/vureplay.sh <dossier de vu1-*.bin> <sortie>` rejoue les enregistrements de la
console dans le VU1 de Play!, puis `vuauto.py` et `vu1gen.py`. 15/15 identiques
au bit près à Play! sur 137 passages. Avec l'arrondi au plus proche de NEON,
07e8, 1648, 0e40, 0148, 01c8 et 01f8 diffèrent un peu, comme d'autres déjà en
service ; liste `PRECISE` de `vu1gen.py` si une image a un défaut.

Vérifié : images Mac 8/8 identiques aux références (mode 0) ; mode fil (3) sur
ville, histoire, didacticiel, logos : mêmes scènes, à un instant un peu
différent ; banc : ville, histoire, didacticiel, vidéo, mentions, démarrage à
froid, JIT, `horloge=1` et 8 : 0 plantage, 0 erreur graphique.

### Version 0.18 sur la console, puis version 0.19 : la géométrie sur deux cœurs (2026-12-23)

Journaux : `port/vita-logs/2026-12-23j/` (`log.txt` : `horloge=1`,
`log-precedent.txt` : `horloge=8`). Pas de plantage, 0 erreur GXM, attentes du
fil de géométrie à peu près nulles.

| sommets par image (`horloge=8`) | 0.17 | 0.18 |
|---|---|---|
| < 60 000 | 8,7 images/s | 9,8 |
| 60 000 à 90 000 | 7,1 | 9,0 |
| > 90 000 | 6,0 | 6,9 |

Vitesse du jeu 24–27 → 40–44 vblank/s. Avec `horloge=1`, 13,7–20,3 vblank/s :
ralenti fort, donc `horloge=8` devient le défaut. Vidéos ~31–35 vblank/s.
Scènes lourdes : fil de géométrie occupé à 92–94 % (le goulot), EE ~90 % (dont
un quart dans la boucle d'attente du jeu, 0051786C), GS 60–70 %.

**Le quatrième cœur.** Réservé au système, ouvert aux programmes par le plugin
CapUnlocker (déjà sur la console de l'utilisateur). Le système en prendrait
10–15 % (chiffre lu sur le web, pas mesuré ici). `HasFourthCore()` l'essaie dans
un fil à part au démarrage et mesure sa vitesse ; refus ou silence → trois cœurs.

**Pourquoi on peut couper une liste en deux.** Expérience sur le Mac (ville,
cinématique, tuto) : effacer à chaque changement de microcode VF, VI, ACC, Q, I,
P, clip, MASK, ROW, COL et les quadwords 0, 1, 20, 42–1023 ne change aucune
image. Seuls comptent les quadwords 2–19 et 21–41, CYCLE et MODE. Un second
VIF1+VU1+GIF peut donc sauter la première moitié en ne lisant que ces
quadwords, et en n'exécutant que le programme 0x2D50 (il écrit le 21).

**Fonctionnement** (`CSubSystem::VIF1_TWIN`, les deux arbres de Play!) : le fil
`vif2` parcourt la liste jusqu'au groupe de coupe, puis dessine la suite dans un
flux GS retenu ; `vif1` fait le début, compare son état à celui d'où le second
est parti (`IsTwinRight`), puis transmet le flux. État différent → tout est
jeté et refait (`wrong starts`, jamais vu). La coupe est choisie d'après les
temps de la liste précédente. `vu1_native.cpp` a un état par unité ; deux
programmes avec des données statiques sont compilés en double (`_2`).

**Textures reconnues par les fils de géométrie** : leur empreinte y est calculée
(`HashImage`), et une texture déjà connue part sans copie de ses données. Cela
rend au fil GS ce que la coupe lui coûtait.

Banc, mêmes images, millions de cycles par vblank :

| | géométrie | second fil | GS | EE |
|---|---|---|---|---|
| ville, 3 cœurs | 16,4 | – | 14,7 | 15,5 |
| ville, 4 cœurs | 11,2 | 10,2 | 13,8 | 15,6 |
| cinématique, 3 cœurs | 14,3 | – | 13,7 | 17,4 |
| cinématique, 4 cœurs | 8,9 | 9,5 | 13,4 | 17,6 |

La géométrie n'est plus le goulot : c'est l'EE, puis le GS. Le banc ne modélise
ni les attentes entre fils ni la part du système sur le quatrième cœur : le gain
réel est à mesurer sur la console (`[STAT] two halves`).

Contrôles : images identiques à l'octet avec et sans coupe (banc : ville,
cinématique, tuto ; Mac : les mêmes, plus la ville avec ombres) ; repli à trois
cœurs, `coeurs=3`, `horloge=1`, `ombres=1`, JIT (`vu1_natif=0` et 4999), vidéo,
écran légal, démarrage à froid, jeu et saut du tuto sur Mac : 0 plantage, 0
erreur graphique, 0 mauvais départ.

### Version 0.19 sur la console, puis version 0.20 : le cœur principal (2026-12-23)

Journal : `port/vita-logs/2026-12-23k/`. La 0.19 fonctionne (aucun plantage,
aucune erreur GXM, quatrième cœur utilisable, aucun mauvais départ de seconde
moitié), mais **le gain est plus petit que prévu** : il n'existe que dans les
scènes lourdes. À charge égale, 9,07 images/s au lieu de 8,67 ; au-delà de
90 000 sommets, 8 à 8,6 au lieu de 6,9. La géométrie n'est plus saturée (vif1
49 à 78 %, vif2 39 à 64 %) ; c'est le thread principal (« emu », 82 à 98 %)
qui limite. Par image, en ms, 0.18 → 0.19 : EE 57,3 → 56,8 ; IOP
14,5 → 12,6 ; SPU 9,9 → 7,2 ; attente du GS 1,6 → 8,5. Le nombre
d'instructions EE par image a pourtant baissé de 3,44 à 2,66 M : c'était la
boucle d'attente du jeu, qui ne coûtait presque rien.

Trois changements dans la 0.20, tous sur ce thread.

**1. Une seule recherche d'adresse par pointeur (`eerecomp/ee2c.py`,
`FuncGen.hosts()`).** 43 % des instructions EE exécutées sont des accès mémoire,
et chacun refaisait la recherche dans la table des pages (8 instructions ARM).
Maintenant `h<n>` est l'adresse hôte du registre `r<n>`, cherchée une fois et
gardée tant que le registre ne change pas (un `addiu` ou un `move` la fait
suivre) :

- pile (`r29`) : adresse calculée à l'entrée de la fonction, sans test ;
- adresses connues à la traduction : directement `ee_ram() + adresse` ;
- boucles : la recherche est faite avant d'entrer ;
- `KEPT` = r16 à r23, r29, r30 gardés au travers des appels (ABI MIPS), sauf
  vers les 5 fonctions de `NOT_ABI`, qui ne la respectent pas ;
- pointeur hors de la RAM : `ee_bail`, l'émulateur reprend à cette
  instruction. `MMIO` = 10 blocs qui visent surtout du matériel et gardent
  l'ancien accès (sans eux, 4 fois plus de reprises).

Vérification : compiler avec `-DEE_SHARE_CHECK` compare chaque raccourci à la
table des pages (lignes `[SHARE]`) et compte les reprises (`[BAIL]`). Résultat :
130 captures sur 131 identiques (la même exception qu'avant), 6 scènes du vrai
jeu sur Mac, 4,2 milliards d'instructions EE, 0 adresse fausse.

Piste abandonnée : ranger le code traduit selon un profil. Le code exécuté est
déjà dense à 90 % dans ses lignes de cache ; c'est son volume (2 Mo pour 3
vblanks) qui fait les défauts de cache L1I, pas sa dispersion.

**2. Pas d'attente pour une image vide (`CSubSystem::TakeVBlank`).** À chaque
vblank sans rien de nouveau, le thread principal envoyait quand même une fin
d'image au GS. Elle comptait dans `m_framesInFlight`, et le `ShowImage` suivant
attendait alors l'image *en cours* au lieu de la précédente. Cette fin vide n'est
plus envoyée tant que le GS a du retard (`HasNews`, compteur `with nothing new`
dans `[STAT] geometry`). Quand le GS est à jour elle part toujours : c'est elle
qui montre les écrans dessinés sans changer de tampon.

**3. Le son mixé sur le cœur du GS (`CPS2VM::UpdateSpu`, thread « spu »).**
45 échantillons par tâche, environ 1000 tâches par seconde de jeu, priorité 0x90.
Tout accès de l'IOP au SPU (registres, DMA, sauvegarde d'état) attend d'abord la
fin de la tâche (`SyncSpu`). L'interruption du SPU n'est relevée qu'à la demande
du bloc suivant : elle arrive donc toujours au même instant pour l'IOP, que le
son soit mixé à part ou non. Vérifié sur Mac avec `SM2_SOUND=0/1` et
`SM2_SOUND_FILE=<fichier>` : échantillons identiques en ville, dans l'histoire et
dans le tutoriel (deux lancements ne démarrent pas toujours au même vblank : ne
comparer que ceux qui partent ensemble). `son_fil=0` dans `options.txt`
revient en arrière.

**Banc** (cycles par vblank, caches modélisés, thread « emu ») :

| | 0.19 | + son à part | + nouveau traducteur |
|---|---|---|---|
| ville | 15,6 M | 14,0 M | **12,0 M** (−23 %) |
| histoire | 17,6 M | 16,2 M | **13,8 M** (−22 %) |
| code EE seul, ville | 9,77 M | 9,75 M | 7,89 M |
| code EE seul, histoire | 10,98 M | 11,00 M | 8,86 M |

Le thread « spu » coûte 1,4 à 1,5 M de cycles sur le cœur du GS. Le code EE
traduit passe de 39,6 à 32,0 Mo. Le banc ne modélise pas les attentes : l'effet du
point 2 ne se verra que sur la console (`wait gs` dans `[STAT] cores`).

Images du banc, ancien contre nouveau code EE (ville, histoire, tutoriel, vidéo,
4 images chacune) : 15 sur 16 identiques, la seizième décalée d'une image
(les deux se retrouvent dans la même rafale). 0 plantage et 0 erreur GXM aussi avec
trois cœurs, `ombres=1`, `son_fil=0`, écran légal et démarrage à froid.

Livré : `a-installer/sm2vita.vpk` = `ux0:/sm2vita-0.20.vpk`, sha1
`a6d21fa528a1272045dd3f2f4deac4933b8ccceb`. Références gardées : `sim/v20-*`
(profils), `sim/img20-*` (images) ; `gen-19/` et `obj-ee-19/` (code de la 0.19,
avec son traducteur) pour comparer si la console montre un défaut, à effacer
ensuite. Lier avec l'ancien code : mettre `gen-19` à la place de `gen`, puis
`EE=obj-ee-19 ./vpk.sh link`.

### Version 0.20 sur la console, puis version 0.21 : la vraie attente du GS (2026-12-23)

Journaux : `port/vita-logs/2026-12-23l/`. Deux parties de la 0.20 (8 min 30 et
7 min) : aucun plantage, aucune erreur GXM. `log-precedent.txt` = son à part ;
`log.txt` = son sur le thread principal (`son_fil=0` d'après les threads, l'option
n'était pas écrite dans le journal ; elle l'est maintenant).

| moyenne au-delà de 30 000 sommets | 0.19 | 0.20 son à part | 0.20 `son_fil=0` |
|---|---|---|---|
| images/s | 9,0 | 9,2 | 9,5 |
| ms par image : EE | 65,7 | 55,1 | 50,7 |
| ms par image : SPU sur « emu » | 8,2 | 2,1 | 7,9 |
| ms par image : attente du GS | 9,7 | 22,7 | 20,9 |

À charge égale : 9,78 images/s contre 8,96. L'allègement de la 0.20 est donc réel,
mais il s'est presque entièrement changé en attente. **Deux erreurs de la 0.20** :

- « pas d'attente pour une image vide » visait la mauvaise cause (0,2 cas par
  seconde) : retiré.
- Le cœur du GS était le plus mauvais choix pour le son : 15 % de ce cœur, le plus
  chargé dans les scènes lourdes.

**La vraie cause**, vue avec la chronologie `HostEvent` (reproduite sur Mac) :
le jeu change d'écran affiché un vblank après la fin de son image. Chaque image
envoyait donc deux `Finish` : un au vblank, un à `ShowImage` pour le changement
d'écran, sans rien de nouveau. `m_framesInFlight` passait à 2 et le thread principal
attendait la fin de l'image qu'il venait de donner : jeu et GS l'un après l'autre.
Modèle du pipeline (E = emu, T = géométrie, G = GS) : période
= T + G/2 au lieu de max(E, T, G) ; 108 ms calculés pour 108 vus, 140 pour 143.

Changements de la 0.21 :

- `CGSHandler::EndImage()` : `Finish` seulement s'il y a du nouveau (`HasNews`),
  `Flip` toujours. Le GS a maintenant une image de retard au plus, comme prévu.
  Contrepartie : jusqu'à une image de délai de plus entre la manette et l'écran.
- Tampons d'écriture : 128 → 320 au plus (64 Ko chacun), 80 → 160 pour la moitié
  retenue. Avec une image d'avance il en faut 186 à 206 (mesuré) ; à 128 la
  géométrie les attendait des centaines de fois. Tas newlib 176 → 192 Mo ; 96 Mo
  utilisés au banc.
- Thread « spu » sur le quatrième cœur (celui de vif1 s'il n'y en a que trois).
- 4 programmes VU1 enregistrés par la console (0000, 0220, 02a0, 02d0) :
  157 entrées. `vureplay.sh` demande `upstream/Play/build-check` (cmake avec les
  options de `build-retro` et `-DCMAKE_CXX_FLAGS=-DSM2_CHECK_UNPACK`, 30 s) ;
  traduire à part avec `VUAUTO_LIVE` / `VUAUTO_OUT`, puis ajouter à `auto/`.
- Journal : `[EVENTS]` (0,4 s de chronologie toutes les 30 s ; le nombre après
  `SHOW`/`vblank` = images en retard), nombre de tampons et attentes dans
  `[STAT] threads`, `[STAT] memory`, `son_fil` dans les options.
- Mac : `MAX_INFLIGHT_FRAMES` valait 2 contre 3 sur la console ; égalisé.
  `SM2_SLOW_GS=n` ralentit le GS, commande de script `events:n`.

Vérifié : banc 12 images sur 12 identiques à la 0.20 ; trois cœurs, `ombres=1`,
mentions, démarrage à froid : 0 plantage, 0 erreur GXM ; Mac : jeu, logos, tutoriel,
vidéo. **Le gain n'est pas mesuré** : le modèle donne 87 à 100 ms par image
(10 à 11,5 images/s) avec les temps de la 0.20.

Ensuite : « emu » et le GS seront presque à égalité (80 à 90 ms par image). Le plus
gros morceau du GS est `PackedStrip` (27 %) : le faire faire aux threads de
géométrie, qui ont de la place, donnerait le prochain gain.

Livré : `a-installer/sm2vita.vpk` = `ux0:/sm2vita-0.21.vpk`, sha1
`46441baa83f819874bf6620e67b137e27cdb0c4a`.

**Son saccadé en jeu** (retour de l'utilisateur sur la 0.20, pareil avec
`son_fil=0` ; bon dans le menu où l'on tape son nom). Ce n'est pas le thread du son :
le son est produit au rythme du jeu, soit 35 à 43 vblank/s sur 50 en ville. La
réserve (`CSH_Vita`, `START` = 4096 échantillons) se vide, puis il y a un silence le
temps de la remplir : par calcul, à 37 vblank/s, environ 0,1 s de silence deux fois
par seconde. À faire dans la prochaine version : étirer le son à la vitesse réelle du
jeu sans changer la hauteur (WSOLA, sur le thread « sound »), au lieu des silences.

### Version 0.21 sur la console, puis version 0.22 : le chargement sans fin (2026-12-23)

Journal : `port/vita-logs/2026-12-23m/log.txt` (1050 s, aucun plantage, 0 erreur GXM).

| moyenne au-delà de 30 000 sommets | 0.19 | 0.20 | 0.21 |
|---|---|---|---|
| images/s | 9,0 | 9,4 | 9,35 |
| vitesse du jeu (vblank/s, 50 = normale) | 34,7 | 37,3 | **41,9** |
| ms par image : EE | 65,7 | 52,6 | 63,2 |
| ms par image : attente du GS | 9,7 | 21 à 23 | **0,0** |

L'attente du GS a bien disparu, mais **la prévision (10 à 11,5 images/s) n'est pas
atteinte** : le gain est passé dans la vitesse du jeu (75 % → 84 %), pas dans le
nombre d'images. Occupation : emu 87 %, gs 85 %, vif1 71 %, vif2 47 %, spu 15 % du
quatrième cœur. Tas : 102 Mo sur 192.

**Chargement sans fin** (retour de l'utilisateur : première mission du chapitre 3,
Dr Connors, « SE CHANGER »). Cause : `Iop_SpuBase.cpp`, héritée de Play!. Tous les
sons du jeu finissent par un bloc ADPCM silencieux marqué `07` (fin + répétition +
début). La vraie puce lève ENDX et boucle sur ce bloc, enveloppe non nulle ; Play!
coupait la voix (« Xenogears requires that »), enveloppe à 0. Or la bibliothèque du
jeu (0x5741C0) ne prend une voix pour finie que si ENDX est levé **et** l'enveloppe
non nulle : aucune voix à usage unique n'était rendue (18 à 24 occupées sur 48 au
bout de quelques minutes, 3 à 6 maintenant). Le script `unshazam()`, qui change
Spider-Man en Peter Parker, attend que le héros ait fini de parler (0x12A874). S'il
avait dit une phrase lue sur le disque avant, il « parlait » encore : attente sans
fin. Correction : seule l'absence du bit de répétition (0x02) coupe la voix.
Reproduit puis corrigé sur le Mac (`maccheck/st-docteur/`) ; la mission va jusqu'à
la scène avec Peter sur le Mac et avec le programme de la Vita au banc. Pas encore
essayé sur la console.

**Textures abîmées de temps en temps** : défaut de la 0.18, à moi. Les
interruptions de la liste d'affichage traitées par vif1 pouvaient annoncer la fin de
la liste au jeu avant que les dernières textures soient envoyées ; le jeu réutilisait
alors la mémoire. `RunVif1Interrupt` reconnaît maintenant « liste finie »
(0x517A3C), continue jusqu'au bout, puis `TellListFinished()` le dit au jeu.

**Son étiré** (`src/stretch.h`, WSOLA, thread « sound ») : morceaux de 512
échantillons, recherche sur ±384, réserve visée 6144 (140 ms). À pleine vitesse le son
passe inchangé. Essais : `checks/stretch/stretchtest.cpp` (0 trou de 0,4 à 1, paquets
de 23 à 110 ms, 440 Hz conservés) ; environ 1 % d'un cœur. `son_etire=0` dans
`options.txt` revient aux coupures.

Aussi : 134 blocs de plus dans `jit.bin` ; ligne `[STAT] sound` dans le journal
(rythme du son, trous, voix occupées, héros qui parle) ; `SM2_WAV=fichier` écrit le
son du jeu dans maccheck ; `son_etire` ajouté une fois aux `options.txt` existants.

**Sauvegarde** : `vfs/mc0` était vide sur la console. Elle marche au banc avec le
programme de la Vita (« SAUVEGARDE REUSSIE », fichiers écrits). L'onglet
SAUV./CHARG. du menu pause ne s'atteint que par L1/R1 = coins hauts de l'écran tactile.

Vérifié : banc ville, histoire, tutoriel (0 plantage, images saines) ; cycles par
vblank inchangés cache chaud (emu 13,4 M). À froid, +10 % sur « emu » le temps de
compiler les blocs nouveaux.

Livré : `a-installer/sm2vita.vpk` = `ux0:/sm2vita-0.22.vpk`, sha1
`2d766925e5f7e7d5247c612ce1435964c0393a72`.

Outils : `tools/etat/` lit un état enregistré (`speak.py` : le héros parle-t-il ;
`ends.py`, `nsl.py` : voix côté jeu et côté module IOP ; `thr2.py`, `sdis.py` :
scripts du jeu ; `irx.py` : désassembleur IOP). `maccheck/st-docteur/mission.sh`
rejoue la mission.

Repères utiles : voix du jeu 0x61B588 + 168·n (+132 état, +134 type, +135 genre) ;
rapport de l'IOP 0x61E4A0 (+8 ENDX, +28 + 28·n enveloppe) ; instances
[0x5E3C70] + 80·n ; parole du héros [[[0x5E2A90]+456]+144]+56 (+44 poignée, +60 occupé).

Ensuite (vitesse) : temps de géométrie (53 à 58 ms par image à deux threads),
`PackedStrip` fait par les threads de géométrie, géométrie sur le GPU (0338), IOP
(15 à 20 ms par image), fonctions EE écrites à la main.

### Version 0.22 sur la console, puis version 0.23 : sauvegardes et scène de la pizza (2026-12-24)

Journal : `port/vita-logs/2026-12-24a/` (31 min 30, aucun plantage, 0 erreur GXM ;
`mc0/` = copie de la sauvegarde de l'utilisateur, `vu1/` = programmes enregistrés).
La mission du Dr Connors (chargement sans fin de la 0.21) passe avec la 0.22 :
confirmé par l'utilisateur sur la console.

| images/s, moyenne | 0.21 | 0.22 |
|---|---|---|
| 30 000 à 60 000 sommets | 11,7 | 10,2 |
| 60 000 à 90 000 | 9,2 | 9,1 |
| > 90 000 | 7,7 | 7,4 |
| vitesse du jeu (vblank/s) | 41,8 | 42,8 |

Pas de gain, comme prévu, et une légère baisse. 31 relevés sur 343 sous
6 images/s, dont une bonne part après l'arrivée d'un programme VU1 sans version native
(564 s et 1280 s dans le journal).

**Sauvegardes « disparues »** (signalé par l'utilisateur). Les fichiers étaient bien écrits
sur la carte ; c'est la relecture qui échouait. `CMcServ::GetDir` passe le chemin à
`fs::absolute`, qui ne connaît pas `ux0:` : il cherchait
`app0:/ux0:data/sm2vita/vfs/mc0` et la carte semblait vide. Un chemin avec un
appareil (`:`) est maintenant laissé tel quel (`Iop_McServ.cpp`, les deux arbres).
J'avais testé l'enregistrement, jamais le chargement. Avec la 0.22, le jeu croyant la carte
vide, chaque sauvegarde réécrit les trois emplacements.

**Fin de la mission pizza qui ne se termine pas** (signalé par l'utilisateur). Le
script `hero_goto` fait marcher Peter jusqu'au comptoir :
`tant que distance(héros, point) > 0,3 : attendre une image`. Le personnage ne
s'arrête pas de lui-même. À 25 images/s un pas fait une vingtaine de centimètres ; à 5
images/s il peut enjamber toute la zone. Peter marche alors jusqu'au mur (z = -735,9 au lieu
de -743,0) et la scène attend sans fin. Bloqué 2 fois sur 10 au Mac ralenti ; c'est un
tirage au sort. Correction : `distance_walk` dans `eerecomp/ee_host.c` remplace la
fonction native `distance` (0048712C) *pour cette boucle seulement*, reconnue par les mots
de script qui suivent l'appel ; la distance est prise sur le trajet depuis l'image
précédente. 15 essais sur 15 arrivent, dont 2 grâce à la correction, qui
écrit `[WALK] stepped over…` dans `stderr.txt`.
**À retenir** : d'autres attentes du jeu peuvent souffrir de la faible cadence ; penser
à ce mécanisme devant tout blocage de scène.

**8 programmes VU1** de plus (0000, 0140, 0300, 1078 ×2, 11f0, 1378, 13a8 ; 165 entrées) :
78 passages sur 78 identiques au bit près à Play! ; avec l'arrondi de NEON, 0140 et 0300
diffèrent un peu, dans la fourchette des programmes déjà en service.

Vérifié : banc ville, histoire, didacticiel 15 images sur 15 identiques à la 0.22 ;
sauvegarder, recharger, écraser, relire à froid ; mission du Dr Connors (`mission.sh`) ;
fin de la pizza.

Outils : `maccheck/st-pizza/` (états de la mission ; `marche.sh` = la marche jusqu'au
comptoir), `tools/etat/parole.py` (qui parle), `tools/etat/heros.py` (où est le
personnage), `SM2_FILES=1` au banc (appels de fichiers). Piège : sur Mac tous les essais
partagent la carte mémoire `probe/playdata/Play Data Files/vfs/mc0`.

### Version 0.23 sur la console, puis version 0.24 : première étape d'optimisation (2026-12-24)

0.23 (717 s de jeu) : aucun plantage, 0 erreur GXM, **sauvegardes confirmées** (rechargée
puis réenregistrée). Scène de fin de la pizza non vue dans le journal, donc pas
confirmée. Images/s : 10,7 (30 000 à 60 000 sommets), 8,9 (60 000 à 90 000), 7,3 (au-delà).
Une image chargée dure 137 ms : emu 112, vif1 102, vif2 75 (+ 46 perdus en
préemptions), gs 122 dont ~105 de travail, spu 25. La géométrie donne la cadence, le fil
gs vient juste derrière.

**Deux régressions de ma part, corrigées ici :**
- depuis la 0.22, l'étirement du son coûtait ~16 % du cœur 2, celui de la géométrie ;
- depuis la 0.21, le fil « spu » faisait attendre le fil principal (~10 à 12 ms par image
  chargée) et prenait du temps à vif2.

**Ce qui change** (M cycles par vblank au banc, modèle de caches) :

| | avant | après |
|---|---|---|
| fil « sound » (`stretch.h`, recherche en NEON par paquets de 4) | 2,04 | 0,5 à 0,7 |
| fil « spu » (`Iop_SpuBase.cpp`, voix muettes calculées à la demande) | 1,51 | 0,2 à 0,3 |
| empreintes des textures (`HashImage`, partielles pour une image déjà vue) | 2,67 | 0,17 |
| fil « gs », scène d'histoire (bandes, ci-dessous) | 15,8 | 11,1 |

**Bandes lues sur place** (`GS_REG_GPU_STRIP`). Les fils de géométrie écrivent les sommets
(`GPU_VERTEX`, 32 octets) directement dans une mémoire que la puce graphique lit ; le fil
gs ne fait plus que les indices. 448 zones de 64 Ko (28 Mo, réserve commune portée à
52 Mo), rendues quand la puce a fini l'image. S'il n'y en a plus : ancien chemin. 256
zones ne suffisaient pas en ville. Concerne les bandes et les éventails qui commencent
avec leur paquet : 95 à 100 % des sommets. Le jeu se sert surtout de bandes, et d'éventails de 4.
`bandes=0` dans `options.txt` revient à l'ancien chemin. `log.txt` : `[STAT] strips`.
Un `dsb` avant chaque remise au fil gs vide les écritures en attente du cœur : aucun
banc ne peut montrer si c'est nécessaire.

**Essayé, écarté :** code traduit en `-Os` (4,4 Mo de moins) : moins de 1 % de gain, autant
d'instructions manquées en cache. Et le profil du code traduit est très plat (aucune
fonction au-dessus de 1,6 %) : réécrire à la main « les 25 plus lourdes »,
annoncé plus tôt comme étape vers 16-17 images/s, n'apporterait presque rien.

Vérifié : `SM2_PICTURES=<fichier>` écrit l'empreinte de chaque image présentée ; histoire et
didacticiel, 184 et 201 images de suite identiques avec et sans les bandes, VIF1 en place
ou sur son fil ; démarrage à froid 319 sur 319. Banc : 15 images, un niveau de couleur
d'écart au plus avec la 0.22. Son identique à l'octet près dans les trois modes. Pizza 6 sur
6 ; Dr Connors jusqu'à la scène avec Peter (chargement final refait 3 fois). **Pièges** : `shot` prend la dernière image *présentée*, une de plus ou de
moins selon la machine ; avec `SM2_SPLIT=1` deux essais du même programme divergent
au bout de quelques images.

### Version 0.24 sur la console, puis version 0.25 : deuxième étape d'optimisation (2026-12-24)

0.24 (162 s de jeu) : aucun plantage, 0 erreur GXM. **À charge égale, 19 % plus rapide que
la 0.23** (118 ms par image au lieu de 140). Images/s : 10,2 (60 000 à 90 000 sommets), 8,2
(au-delà). Jeu à 92 % de sa vitesse (84 % avant). Occupation : emu 82-88 %, vif1 ~80 %,
vif2 ~60 %, gs 67-76 %, spu 8 %. Géométrie (~105 ms) et fil principal (~100 ms) à égalité :
il faut alléger les deux. Scène de fin de la pizza : absente des journaux, mais l'utilisateur
pense l'avoir vue se terminer dès la 0.23 (dit le 2026-12-24) ; plus à redemander.

**Limiteur de vitesse** (`FrameLimiter`) : il perdait le temps des vblanks en retard au lieu
de le rattraper. Échéancier fixe maintenant (rattrapage de 120 ms au plus). Essai à charge
irrégulière : 41,9 → 49,3 vblank/s.

**Programmes du VU0 traduits** (`eerecomp/vu0gen.py` → `vu0.c`). La mémoire de programme du
VU0 est la même dans les 34 états : trois entrées (0x0000, 0x0800, 0x08B0). `vcallms`
appelle le C directement, plus de JIT ni d'aller-retour de registres. Si cette mémoire change
(`Vpu.cpp`), retour au JIT. Contrôle : 262 144 appels exécutés des deux façons sur Mac
(`libcheck`), 0 différence. L'interface passe en version 2 (`EE_NATIVE_VERSION`) : une
ancienne `libcheck.dylib` est refusée.

**Condition des bandes corrigée** : quand PRMODE remplace les attributs de PRIM, c'est lui qu'il
faut lire (`m_oddVertices` dans `GIF.cpp`). 96 à 99 % des sommets lus sur place, 0 copie.

**Nouveau format de sommet** (`GPU_VERTEX`) : la position est recopiée telle que le GS la
reçoit, le shader de sommets la décode. `WriteGpuStrip` en assembleur pour 8 sommets alignés :
~75 instructions au lieu de ~255. Seul : 20 000 bandes au hasard sur Mac et 20 000 sur ARM
(Unicorn), 0 fausse. Images : 195 et 224 de suite identiques (histoire, didacticiel).

**Compilation guidée par profil** (`eeprof.sh`, `sim/train.sh`, `pgo/`). Le fil principal passait
~30 % de son temps à aller chercher du code en mémoire (1,25 Mo de code différent par
vblank pour 2 Mo de cache partagé). Une version instrumentée (`./eeprof.sh build`,
`PROF=1 ./corebuild.sh`, `./vpk.sh prof`) joue 14 scènes au banc ; `sim/train.txt` est en
**millisecondes** (÷ 20 = vblanks) et `poke ee_profile_want` écrit les compteurs. `./eeprof.sh merge`
en fait `pgo/`, que `eebuild.sh`, `corebuild.sh` et `vpk.sh` utilisent s'il existe (`obj-ee-pgo/`,
`build-core-pgo/` ; `NOPGO=1` pour s'en passer). Compter ~18 min pour l'EE instrumenté, ~7 min pour
l'EE avec profil, ~3 min pour le cœur. `-fprofile-correction` est nécessaire pour le cœur (deux
fils comptent au même endroit). Après une grosse modification du cœur, refaire le profil : un
profil périmé est ignoré fonction par fonction, sans erreur.
Gain : ~6 % du fil principal, programme plus petit de 1,9 Mo. Résultat inchangé : 144 images de
suite identiques au bit près sur le banc ARM, avec et sans profil.

**Piège rencontré : arrondi du VU0.** Le contrôle sur Mac ne suffisait pas. Sur ARM, NEON
arrondit au plus proche alors que la PS2 (et l'ancien JIT, par le VFP) tronque : 98 % des
appels donnaient un accumulateur différent, et vf3 parfois. Corrigé avec `VU_PRECISE` avant
livraison : 0 écart sur 20 480 appels **sur le banc ARM**. À refaire après tout changement :
`HOSTF=-DEE_VU0_CHECK ELF=sm2vita-chk.elf ./vpk.sh link`, puis supprimer `obj-host/ee_host.o`.

M cycles par vblank au banc (histoire / ville) :

| fil | 0.24 | 0.25 |
|---|---|---|
| principal | 13,4 / 12,5 | 11,0 / 11,1 |
| géométrie 1 | 9,9 / 5,4 | 8,8 / 4,8 |
| géométrie 2 | 10,3 / 6,0 | 9,2 / 5,5 |
| gs | 11,1 / 6,9 | 9,8 / 7,1 |

Trois shaders manquaient au paquet (`02909`, `12c89`, `1b489`, ajoutés à `keys.txt`) : chercher « NOT IN THE PACKAGE » dans les journaux du banc.

Vérifié : `SM2_PICTURES` marche aussi sur le banc (`MarkPicture`) ; démarrage à froid avec la
sauvegarde de l'utilisateur, 9 captures sur 9 identiques à la 0.24 ; `bandes=0` et 1, 49 images
identiques ; pizza 6 sur 6 ; Dr Connors jusqu'à la scène avec Peter, deux fois ; options de la
console sur trois scènes. Avec `horloge=8` les captures `shot` ne tombent plus au même instant
que dans la 0.24 (le jeu avance plus vite) : comparer les suites, pas les captures. Pas
vérifiable ici : le nouveau shader de sommets sur la vraie puce.

### Version 0.25 sur la console, puis version 0.26 (2026-12-24)

Journal : `port/vita-logs/2026-12-24d/` (596 s, 500 MHz). 0 erreur GXM, 49,9 à 50 synchros/s partout (0.24 : 44 à 46),
le jeu est donc à 100 % de sa vitesse. Images/s à charge égale : 60-90 k sommets 10,2 → 11,1 ; 90-110 k 8,8 → 10,2 ;
plus de 110 k 7,9 → 8,6. La géométrie reste la limite (80 ms pour 100 k sommets).

L'utilisateur signale **un gel « au moment de charger une partie de la map »**. Le journal ne montre aucun arrêt de
5 s et s'interrompt net à 596 s. Précision de l'utilisateur ensuite : l'image est **revenue toute seule**, le temps de
charger les bâtiments et les textures. C'est donc un chargement trop long, pas un plantage (sans doute un des trous de
1,3 à 2,3 s vus vers 157, 372 et 438 s ; à confirmer avec `[GAP]` dans le journal de la 0.26). Trouvé en cherchant :

- Le chargeur de la ville (`3B36F8`, appelé à chaque image par `432244`) a **2 ms par image** (constante `0x65C0B4`) ;
  `492CB8` y ajoute sur PS2 le temps libre avant la synchro, qui n'existe presque plus ici. À 25 images/s cela va ;
  à 10 images/s les quartiers mettent 2,5 fois plus longtemps, et le héros va aussi vite que sur PS2.
  États d'un quartier (partition + 28) : 2 = lecture, 3 = traitement, 4 = retrait.
- Mesuré sur Mac (`maccheck`, commande `fly`, héros à 35 m/s, `horloge=8`) : chargement le plus long 163 à 468 synchros
  avec 2 ms ; 80 à 123 avec 6 ms ; 48 avec les réglages de la 0.26.
- Chargements bloquants du jeu : `3B4EE4` (boucle sans dessin), appelée par des scripts et au changement de mission.
  « ZONE NON DISPONIBLE » est un message du jeu (ville fermée au début de l'histoire), pas un défaut.

La 0.26 :

- `HostStreamer` (PS2VM.cpp) : 2 ms par synchro écoulée depuis l'image d'avant, 16 ms au plus. `quartiers=0` pour l'ôter.
- Disque simulé à 10 Mo/s au lieu de 4 (`COMMAND_READ_SECTOR_DELAY` 200 µs), lecture d'avance par un autre fil
  (`disc_stream.cpp`, 6 tampons de 128 Ko) : 46 blocs sur 51 lus sans attente au démarrage sur le banc. `lecture=0`.
- `CFrameLimiter::EndEarly` : quand la liste d'affichage est finie, la synchro n'attend plus son heure ; les échéances
  restent absolues, une synchro d'avance au plus. Sur Mac, géométrie ralentie exprès (`SM2_SLOW`, `SM2_LIMIT`,
  `SM2_NODRAW`, commande `rate`) : 65 ms 12,4 → 13,6 images/s ; 85 ms 10,0 → 11,4 ; 95 ms 9,4 → 10,1 ; 110 ms
  7,9 → 8,9. `avance=0`.
- Le fil « spu » passe du cœur 3 (vif2) au cœur 1 (gs). Effet non mesurable sur le banc.
- Journal : `[GAP]` (plus de 25 synchros sans image, avec ce que faisait le jeu), `[HANG]` (3 s sans image),
  `[STAT] longest time without a new image`.

Contrôles : images Mac identiques à la 0.25 (195 et 224, nouveautés coupées), pizza 6/6 et scène suivie jusqu'au retour
en ville, scène du Dr Connors, vidéos de lancement, démarrage à froid avec la sauvegarde, trois scènes au banc.
Pour le banc, mesurer 20 synchros (`one-opt.sh`, 30,50) : sur 5, une image de plus ou de moins double le chiffre.

### Version 0.26 sur la console, puis version 0.27 (2026-12-24)

Journal : `port/vita-logs/2026-12-24e/` (742 s, 500 MHz). 0 erreur GXM, 49,6 à 50 synchros/s. **Le gel est corrigé** : plus
long temps sans nouvelle image 469 ms. Images/s 0.25 → 0.26 selon la charge : 40-60 k sommets 11,5 → 13,0 ;
60-75 k 11,4 → 13,2 ; 75-90 k 10,9 → 10,7 ; 90-110 k 10,2 → 10,2 ; plus de 110 k 8,6 → 9,2. Les « +9 % » annoncés
étaient trop optimistes. Par image : géométrie 78 ms, 4,6 ms d'attente de synchro, 7,0 ms où le jeu n'est pas prêt ;
5 à 8 ms de la géométrie restent inexpliquées (écart entre les moitiés ? passage de la seconde ? la 0.27 les mesure).

La 0.27 :

- Rythme (`FrameLimiter`, `PS2VM::UseSpareTime`, `HurryVBlank`) : `bonus=1` donne à l'EE le temps qu'il passait à
  attendre quand il est en avance ; `avance=2` avance la synchro pour une image finie. `bonus=0`, `avance=1` = la 0.26.
- Programmes VU1 automatiques (`vu/vu2c.py`) : durée de vie des registres par champ, registres inutiles ni lus ni
  écrits, bornes seulement là où les captures en ont besoin (`clampsites.py`, dans les deux arrondis). −25 à −40 % (modèle A9).
  **Limite connue** : en fin de programme vf21-24, 26, 28, 29, vf30.yzw, acc, Q, P et I ne sont plus gardés. Sur 1177
  départs dans 67 images du microcode, seuls ~30, à des adresses impossibles, les liraient. Tout garder coûterait 12 %.
  Un défaut nouveau dans la géométrie : regarder là d'abord.
- `HostVu1Run` : recherche du programme par une somme du contenu, 5,7 → 2,3 % du fil.
- Second fil de géométrie (`Vif1.cpp`, `SkipKnownPiece`) : il retient l'effet des morceaux de liste déjà vus au lieu de les
  relire pour trouver son départ ; les microcodes sont retenus et écrits une seule fois, à la fin (`WriteHeldMicro`). ~80 % du
  volume est sauté. `SM2_SCANCHECK=1` (Mac) relit et compare : 0 faux sur trois scènes, mais il ne relit pas les
  morceaux qui portent un microcode ; ceux-là sont couverts par `IsTwinRight` (0 mauvais départ) et par les images.
- Banc, M cycles/synchro, deux fils, 0.26 → 0.27 : ville 6,07+6,47 → 5,30+5,49 (−14 %) ; histoire 7,93+7,85 → 6,93+7,00 (−12 %).
- Modèle Mac, géométrie supposée à 78 ms puis 68 ms : histoire 10,8/11,6 → 12,4/13,6 images/s, ville 10,1/11,8 → 12,6/13,8.
  Ces modèles ont toujours été trop optimistes : attendre le journal.
- Journal : `[STAT] rhythm`, `[STAT] vu1 programs`, et `two halves` dit l'écart entre moitiés et la fin de liste.

Contrôles : images identiques à la 0.26, sur le banc avec le binaire livré (ville 52, histoire 39, tuto 47) et sur Mac
(336 et 381), nouveautés de rythme coupées ; pizza 6/6 ; Dr Connors jusqu'à « Mission terminée » ; vidéos de lancement ;
démarrage à froid avec la sauvegarde ; trois scènes avec les réglages par défaut. Le son n'a pas été écouté.
Piège du banc : `vpk.sh` relie l'exécutable, `sym.txt` devient plus vieux que lui, et des `run.sh` lancés ensemble le
réécrivaient en même temps (arrêt immédiat, `map::at`). Corrigé dans `run.sh`.
VPK : sha1 1352e065, `a-installer/sm2vita.vpk` et `ux0:/sm2vita-0.27.vpk`.

### Version 0.27 sur la console, puis version 0.28 : le thread de dessin (2026-12-24)

**La 0.27 à la console** (1033 s, 500 MHz, `port/vita-logs/2026-12-24f`) : aucun bug, mais « toujours à 8 fps ».
La géométrie a bien gagné (moitiés 81/84 → 72/76 ms à 90-110 k sommets), pour rien : le **thread de dessin** (GS,
cœur 1, partagé avec le son) était à saturation 76 % du temps (0.26 : 4 %). 9,78 images/s en moyenne, 40 % du temps
sous 9 images/s. Le coût suit les textures refaites à chaque image (corrélation 0,93) : 45 à 110 par image et 2500 à
8900 blocs convertis. Mes scènes du banc n'en avaient presque pas : j'ai optimisé la mauvaise partie. **À retenir :
profiler aussi `toit`, et lire d'abord dans le journal quel thread attend les autres** (`$S/py/gs.py` : « gs-bound »).

**Comment le jeu envoie ses textures** : index 8 bits comprimés + palette de 256 vecteurs ; il les fait dépiler par le
GS à chaque image, par sprites 8×8 (PSMT8 lu par une palette CT32, écrit en CT32, relu en PSMT8), **sur place, de la fin
vers le début** : les derniers blocs écrasent leur propre source, ce que cache le tampon de texture de la PS2. Chez
nous c'était un défaut (coin de fenêtre noir, 0,4 % des pixels), corrigé (liste `REPLACED`).

**Changements de la 0.28** (`src/GSH_Gxm.cpp/.h`, `src/gs_textures.h`, `src/thread_waits.cpp`) :
- conversions retardées : un bloc converti garde sa source et sa palette ; la texture entière est reconnue par contenu ;
- palettes : un objet par contenu, relues seulement si leurs blocs ont changé et si l'envoi n'est pas connu (1130
  chargements par image, 64 à 143 lus) ; un rechargement qui ne change rien ne coupe plus le lot ;
- la copie du vert dans l'alpha d'une cible (vue en 16 bits) n'est plus faite : rien ne la lit (−2 scènes GXM par
  image, −89 % d'octets recopiés vers les cibles) ;
- cache des textures en tableaux serrés, invalidation en NEON ;
- **réveils** : `pte_osSemaphoreCancellablePend` (bibliothèque de threads de vitasdk) réveille chaque thread endormi
  toutes les 500 µs pour voir s'il est annulé. Remplacée à l'édition de liens (`--wrap`) par une attente simple. Le thread
  du son prenait 8 % du cœur 1 en étant inactif à 98 % ; gain non mesurable au banc, à lire sur la console.
Interrupteurs : `textures=0` (conversions, palettes, copie), `reveils=1`.

Banc, thread de dessin (M cycles par vblank, 0.27 → 0.28) : ville 6,98 → 4,95 (−29 %), toit 8,65 → 5,91 (−32 %).
Thread du jeu inchangé (9,6 et 10,5) : c'est la limite suivante.

Contrôles : images Mac identiques, ancien et nouveau chemin (199, 223, 201) ; banc sur le binaire livré `textures=0` contre 1
(ville 54, histoire 56, toit 74 identiques) ; pizza 6/6 ; Dr Connors jusqu'à « Mission terminée » ; vidéos de lancement ;
démarrage à froid avec la sauvegarde ; tuto et toit avec les options par défaut. Son non écouté. Piège : les références
`pic-*` ne valent que dans les mêmes conditions (avec ou sans `env27.sh`).

Reste au thread de dessin : DrawGpuStrip 0,74, SubmitWriteBufferImpl 0,66 (surtout des défauts de cache), Flush 0,38, blocs
rangés parce qu'une palette CT24 les recouvre en partie (~250 par image). sha1 du VPK :
75bb22df66ba7d8c89043c385fe49c12de550c3d.

### Version 0.28 sur la console (2026-12-24)

355 s en 3D, 500 MHz (`port/vita-logs/2026-12-24g`). L'utilisateur : « je suis même monté à 15 fps en ville, le framerate
chute beaucoup moins ». Journal : **11,41 images/s en moyenne** (0.27 : 9,78), 1 % du temps sous 9 (40 %), jeu à 50 vblank/s
(40 à 46), aucune erreur GXM. Thread de dessin limitant 1 % du temps (76 %) : textures 12-22 → 4-5 ms par image, commandes
64-73 → 36-40 ms. Thread du son 8 → 5-6 % du cœur 1 (réveils supprimés).

Limites suivantes, toutes deux à la fois : cœur 0 (jeu) 94-97 %, dont EE 71-74, IOP 16, autres 7 ; géométrie 55 + 59 ms en
parallèle, écart 6, soit ~66 ms sur une image de 72 ms (70 000 sommets). Cœurs : 97 / 75 / 80 / 65 %. Il faut alléger les deux.

### Version 0.29 : le cœur principal (2026-12-24)

**IOP traduit d'avance** (`port/iop/`) : 2133 blocs relevés (démarrage, ville, histoire, toit, tuto) traduits en C par
`iop2c.py`, pris par `CBasicBlock` à la place du JIT si les mots en mémoire sont ceux du relevé (`g_hostBlockFind`),
enchaînés sans repasser par la boucle (`g_jumps`). `test.sh [tours] [graine]` compare chaque bloc au JIT sur des états au
hasard (registres, mémoire, accès matériels) : 0 différent sur 5582. Interrupteur : `iop=0` (Mac : `SM2_IOP=0`).

**Registres morts** (`eerecomp/eelive.py`) : analyse de tout le programme, qui dit pour chaque appel et chaque retour quels
registres quelqu'un relira. Avant, chaque retour rangeait tous les temporaires (~10) dans `ee_state`. Deux pièges : une
boucle `beq zero, zero` est un saut toujours pris (traité comme un test, tout paraissait vivant partout) ; ~100 fonctions
lisent un registre jamais écrit (champs de bits, `printf`), d'où les trois parties OWN / PASSED / REST.
**Contrôle par empoisonnement** : `hostbuild.sh <gen> -O1 -DEE_POISON` remplit de déchets, à chaque appel et retour, tout
registre jugé mort ; les images doivent rester les mêmes. À refaire après tout changement de `eelive.py`.
**Deuxième contrôle, les captures** (`macbuild.sh`, `eecheck`, puis `livecheck.py`) : sur les 139, la mémoire et les registres
sauvegardés sont identiques à Play! partout sauf `00494D6C` (lit le matériel, différait déjà) ; 1058 différences sur des
registres, toutes sur des registres morts au retour, sauf r15 de `003D9188`, que seules lisent des fonctions à registre jamais écrit.

**Protocole d'appel** (`ee_ret`) : adresse de retour et quota passent par r0:r1 au lieu de `ee_state` (6 accès mémoire de
moins par appel). `ee_call` : une seule table. `sp` et `ra` rangés sur 32 bits (toujours des adresses).

**Accès mémoire** : 88 % sont en RAM (scratchpad 10 %, le reste ~1 %, compté sur Mac) : une comparaison et l'adresse de la
RAM dans r9 (`EE_RAM_REG`), au lieu de la table des pages ; le reste hors ligne (`ee_far.h`). `run()` refuse le natif si `sp`
n'est pas en RAM ; `set_host` vérifie que la RAM est d'un seul tenant.

**Géométrie** : fin des bandes en assembleur (`WriteGpuStrip`) ; le son de sortie et la surveillance passent du cœur 2 au
cœur 1 ; la coupure entre les deux moitiés est choisie sur un coût moyen de chaque morceau (`KeepGroupCosts`), reconnu par sa
quantité de travail. Sur la 0.28 à la console les moitiés finissaient à 10 ms d'écart (médiane 8,8 ; banc : 2 à 3 % seulement),
et le cœur 3 perd ~20 % de son temps pour le système. À lire dans le journal : « apart by ».
Gain attendu faible : rejoué hors ligne sur 139 listes relevées sur Mac (vol au-dessus de la ville), le lissage ramène la
moitié la plus longue de 10,26 à 10,20 ms, une coupure parfaite donnerait 9,18. Ce qui reste est imprévisible d'une liste à
l'autre (un même morceau prend de 1 à 3 fois son temps). **Piste écartée** : 3 à 8 morceaux pris par le premier thread libre,
rejoués sur les mêmes listes, donnent 10,03 ms au mieux (−2 %) : le parcours de la liste en plus mange le gain. La géométrie ne
baissera qu'en faisant moins de travail (programmes VU1 ~50 % de ses threads, VIF 14-24 %, GIF 12-17 %).

**Mesures au banc** (M cycles par vblank, fil principal, 0.28 → 0.29) : ville 9,56 → 7,80 (−18 %), toit 10,49 → 7,76 (−26 %),
vidéo 8,26 → 7,73 (−6 %). Images identiques à la 0.28 : ville 42, toit 40, histoire 50, et 96 avec `iop=0` ; Mac (code
empoisonné) : 623 en scène et 810 au démarrage. Pizzeria 6/6, Connors jusqu'au bout. Pas encore mesuré sur la console.
Piège du démarrage à froid : avec une carte mémoire dans le dossier, le jeu s'arrête sur « Chargement réussi » ; sans, il passe
aux vidéos, bien plus lourdes. Ne comparer que des dossiers semblables.
Le banc met la RAM plus haut quand le programme dépasse 80 Mo (version instrumentée du profil).

**Outils** : `ee2c.py` travaille sur 8 processus (93 → 32 s). `sim/callers.py` : qui appelle une fonction. La scène jouée
`play15.txt` n'est pas répétable à 100 % sur Mac, ancien code compris (écart à l'image 168, ou plus rarement 55) : comparer
plusieurs passes avant de conclure.

### Version 0.29 sur la console, puis version 0.30 (2026-12-24)

Journal `ps2/port/vita-logs/2026-12-24h/` (555 s) : 15,4 images/s en moyenne en 3D (0.28 : 11,4), 50 vblank/s dans
94 blocs sur 107, aucune erreur, 0 raccord refusé. L'utilisateur trouve Spidey trop rapide.

**Vitesse du héros** (Mac, `SM2_TRACK`, état `st-pizza/devant`) : course 7,97 m/s et sprint 11,98 m/s avec `horloge=1` à
25 images/s ; 7,74–7,99 et 11,91–12,34 avec `horloge=8` à 10–25 images/s. Le jeu mesure le temps réel avec COUNT
(0x00432244) : sauter des images ne l'accélère pas. Les versions d'avant la 0.25 tournaient au ralenti (0.24 : 88 %).
`horloge=1` ralentirait tout, images comprises. D'où `vitesse=` (`g_hostSpeed`, `FrameLimiter.cpp` ; `SM2_SPEED` sur le
Mac) : la cadence des vblanks, donc toute la machine. 85 par défaut dans la 0.30 et la 0.31, 100 ensuite (l'utilisateur a choisi 100 le 2026-12-24) : course 6,8,
sprint 9,9 m/s. Swing : pas de signe d'excès, mais mesure trop dispersée pour conclure.

**Coupe de la liste d'affichage aux objets** (`Ee_SubSystem.cpp`, `Vif*.cpp`). Les deux moitiés étaient séparées de 15 ms en
moyenne : un groupe (les personnages, programme `03f0`) pouvait durer plus de 45 ms sans être coupé. On coupe maintenant
aussi à chaque `MSCAL 0`. Banc, scène `fin` : écart 93 ms sur 536 -> 7 sur 324. Le second fil parcourt la liste, puis
« remplit » : il écrit la mémoire depuis le début du groupe visé et exécute les programmes de réglage (2d50 à 3680).
Ce que les essais avec mémoire et registres faussés et coupes au hasard (`SM2_SPLIT_ANYWHERE=3`, `SM2_SPLIT_AT=g.o`) ont appris :
- ces programmes de réglage **envoient** des paquets (XGKICK) : ils sont supprimés pendant le parcours (déjà le cas) ;
- MSCNT après un programme sauté repartait n'importe où : pendant le parcours, plus aucun ;
- les cases 42 à 59 sont les constantes de matière, que le jeu ne renvoie pas si elles n'ont pas changé. Le parcours ne
  gardait que 0 à 41 : **défaut présent dans la 0.29** (coupe au début du groupe 5 de `fin` : grands triangles gris).
  `KEPT_QWORDS` = 60. Les programmes de particules s'en servent aussi de brouillon : pas vérifiées au raccord ;
- les programmes 0138/0350 lisent le registre P de l'objet précédent : groupe jamais coupé (`PLACE::whole`) ;
- `Discard` rendait des tampons que le fil GS lisait encore (plantage seulement après un raccord refusé) : rendus à leur tour.
Vérifié : 1 455 images de six scènes identiques en coupe normale, 810 au démarrage ; environ 1 280 avec coupes au
hasard, une seule différente, où c'est l'image à un seul fil qui a une bande grise parasite (cause non cherchée).

### Version 0.31 : le stick gauche (2026-12-24)

L'utilisateur a du mal à passer les portes : Spidey touche les murs trop vite, manque de précision. Mesuré sur le Mac
(`SM2_TRACK`, `lx=`/`ly=` dans les scripts, `SM2_CLOCK` pour changer le nombre d'images) :
- trois allures : rien sous 40 % d'inclinaison, marche à 2 m/s jusqu'à 90 %, course à 8 m/s au-delà ;
- stick lâché en courant, il continue 1,3-1,6 m à 25 images/s (1,1-1,9 à 17 ; 0,9-2,3 à 9) ; en marchant 8, 10 et 19 cm ;
- premier mouvement après 80-100 ms de jeu à 25 images/s, 80-120 à 17, 180-300 à 9, plus le trajet jusqu'à l'écran (non mesuré) ;
- **le jeu ignore chaque axe sous 0,4, séparément** : tout droit ou à 22° au moins. Deux filtres : `0x004135BC` (flottants
  -50 / +50 en 0x6670C8) puis le seuil propre à chaque axe du héros (objet de 48 octets : +4 contrôle, +8 seuil, +16
  valeur, +45 au repos ; test en `0x00397174`). Contrôles 197 (avant) et 196 (côté), en 0xB2F8BC dans toutes les sauvegardes.
`src/stick.h` baisse les deux (objets cherchés par signature) et filtre le centre en rond (24/127). Résultat : 4,6 degrés
pour 4,5 demandés, 8,9 pour 8,5, 16,6 pour 16,7 ; 0 avant. Images identiques stick au repos. `stick=0` revient à la PS2.
La caméra (contrôles 198 et 199, même seuil) n'est pas touchée. Outils : `SM2_POKE`, `SM2_STICK`.

### Version 0.31 sur la console, puis version 0.32 (2026-12-24)

Journal `ps2/port/vita-logs/2026-12-24i/` (1049 s, `vitesse=100`) : 15,5 images/s en moyenne en 3D, aucune erreur, 0 raccord
refusé. L'utilisateur : « beaucoup mieux », ~12 en moyenne à l'oeil, 25 dans les scènes vides. À charge égale (75-90 000
sommets) 14,3 -> 16,3 images/s ; écart entre les moitiés 15-18 -> 5-7 ms (coupe aux objets de la 0.30). Géométrie 54 + 56 ms,
cœur du jeu occupé à 88 % : toujours deux limites presque à égalité.

**Traducteur VU1 (`vu/vu2c.py`), deuxième version des boucles** (`plan_loop`, `fast_loop` ; `VU2C_FAST=0` pour l'ancien) : 70 à
94 % des instructions sont dans une ou deux boucles d'un seul bloc par programme. Après un tour normal, si un test montre
que toutes les adresses des tours restants tiennent dans la mémoire : pointeurs simples, arrivée de Q et valeur de I connues,
drapeaux MAC calculés seulement où ils sont lus. Partout : produits par un champ en une instruction (`VU_MLAL`), MAX/MINI
avec une constante positive en une au lieu de huit (`VU_SMAX`). 155 boucles dans 130 programmes.
Vérification : `python3 -I vu/fastcheck.py <dossier> [noms]` (18 s), ancien et nouveau sur toutes les captures, arrondi vers
zéro (bits de Play!) et au plus proche : 130/130 identiques. Modèle A9 : 03f0 -35 %, 17a0 -27 %, 0300 -20 %, 03a0 -15 %, 0360 -6 %.
Banc, fils de la géométrie : toit -3 %, rue -4,5 %, `fin` (intérieur, personnages) -8 %. Images identiques : 100 (0.28/0.29) et
236 (0.31, quatre scènes de la pizzeria). Pas encore mesuré sur la console.

**Pistes écartées** : sauter les paquets hors écran (1 à 7 % du temps en jeu ; 21 % dans les captures, trompeuses) ; seize réglages
de gcc sur les nouvelles boucles (`-fno-schedule-insns`, déjà en place, reste le meilleur) ; VIF : coût éparpillé.
`vu1check.sh` donne 26/40 pour 0298 : déjà le cas avant ce changement (version à la main), cause non cherchée.

## Bilan pour la Vita (après étape 4)

- EE : 1,2 M instructions par image ; 0,3 à 0,75 cœur selon la qualité du
  recompilateur. Mesuré avec le recompilateur de l'étape 5 (modèle A9) :
  0,4 à 0,6 cœur ; sur la vraie Vita (étape 6) : 0,55 à 0,7 cœur, caches
  chauds.
- VU1 : 0,85 à 2,4 cœurs avec une traduction directe mesurée ; 0,32 à 0,76
  cœur avec les 9 groupes chauds réécrits à la main (étape 4, 85 % du VU1),
  0,24 à 0,52 si le reste suit. C'est le poste qui décide. Sur la vraie
  Vita (étape 7) : 0,79 à 0,93 cœur, les latences NEON n'étant pas dans le
  modèle.
- GS → GXM : ~900 appels de dessin et ~550 changements d'état par image,
  ~9 M fragments dont 5 M dans une petite cible 256×256 additive.
- Le tout tient sur les 3 cœurs disponibles pour un jeu Vita seulement si le
  VU1 est traité par un vrai recompilateur optimisé ou réécrit à la main.
  Une traduction automatique simple ne suffit pas. Avec la réécriture de
  l'étape 4 : EE 0,3 à 0,75 + VU1 0,32 à 0,76 cœur, le reste (pilote GXM,
  son, IOP) sur le troisième. Tout cela reste mesuré dans un modèle de coût,
  rien ne tourne encore sur la Vita.

### Version 0.33 : l'IOP sur son propre thread (2026-12-25)

Étape 1 du plan (alléger le cœur principal). L'IOP (son, disque, manettes, carte mémoire) prenait 11,5 % du cœur
principal dans le journal de la 0.31. Il tourne maintenant sur le cœur 1 (`HostThreadStart("iop")`, priorité 0x90 comme
le mélange du son), par lots de 2,5 ms de temps PS2, pendant que l'EE exécute les 2,5 ms suivantes.

- `CPS2VM::QueueIop` note les pas (IOP ou son), `HandIop` donne le lot à l'autre thread, `JoinIop` l'attend,
  `SyncIop` finit tout ce qui reste (sur le thread de l'EE).
- Tout ce que l'IOP envoie à l'EE pendant ce temps (`CSIF::m_late`) est gardé et appliqué par l'EE à la fin du lot :
  toujours au même point, donc résultat répétable quelle que soit la vitesse des cœurs.
- L'EE finit le travail de l'IOP avant de lui parler (`HostSyncIop` : `ReceiveDMA6`, registres SIF, `Ioman`, `LibMc2`), à
  chaque vblank, avant la boîte aux lettres, et quand il n'a rien à faire (menus : pas de gain là, pas besoin).
- Modules qui écrivaient directement dans la RAM de l'EE (`Cdvdfsv`, `McServ`, `FileIo` 1000 et 2200) : passent par
  `CSifManPs2::WriteToEe`.
- Actif seulement après la première liste 3D. Option `iop_fil=0` pour revenir en arrière.
- Mac : `SM2_IOP_THREAD` (0 par défaut, 1, 2 = file mais sans thread, doit égaler 0), `SM2_IOP_BATCH`, `SM2_IOP_LATE`
  (retards au hasard, en us).

Vérifié : mode 2 = ancien (images et son, 4 scènes) ; mode 1 répétable, images et son identiques avec des retards au hasard
jusqu'à 3 ms ; mode 1 contre ancien : même volume sonore à 0,1 s près, images décalées de peu dans le temps. Sauvegarder,
recharger, retour en ville. Banc ARM : `iop_fil=0` = 0.28 (140 images), `iop_fil=1` = avec `iop=0` (141 images), démarrage à
froid, réglages par défaut, 0 erreur. Modèle A9, thread principal : toit 8,67 -> 8,05 M cycles par vblank (-7 %), rue
9,16 -> 8,39 (-8 %) ; nouveau thread 0,5 M. **Pas encore mesuré sur la console** ; à surveiller : le cœur 1 porte aussi le
thread `gs` (~70 %). Journal : ligne `sound and disc`, zone `wait iop` du thread `emu`, thread `iop`.

**Sur la console (journal `2026-12-25a`, 458 s) : plus lent.** À charge égale, 60-75k sommets 15,9 -> 14,6 images/s, 75-90k
16,3 -> 15,1, 90-110k 13,8 -> 11,9, 110-130k 11,1 -> 10,4 ; commandes du thread `gs` 24,0 -> 31,4 ms par image. Le cœur 1 porte
déjà `gs`, et le cœur principal attendait déjà ~12 % du temps : c'est la géométrie qui limite. `iop_fil` vaut 0 par défaut
depuis la 0.34. Le classement des programmes VU1 du journal était faussé par le coût de l'horloge elle-même (0000a : 158-230 us
dans le journal, ~86 us au banc) : ce coût est maintenant mesuré et retiré (`HostVu1Costs`).

### Version 0.34 : une partie des immeubles par le GPU, modèles gardés (2026-12-25)

Étape 2 du plan (« essai limité aux immeubles »). Programme VU1 0338 seulement (12 à 20 % des sommets).
- `GS_MESH_VS` (`src/gs_shaders.h`) fait le travail du programme ; `src/vu1_mesh.cpp` lui donne les données d'entrée
  (16 octets par sommet) et 20 constantes. Enregistrements `GS_REG_GPU_MESH` et `GS_REG_MESH_CONSTANTS` du flux.
  Seul, cela ne rend que 2 à 3 % du temps de géométrie : le reste est dans le déballage (VIF) et les paquets.
- **Modèles gardés** (`ee/HostModel.h`, `CVif1::ReceiveModel`, arbre Vita) : chaque modèle 0338 est un morceau de liste DMA à
  adresse fixe qui ne change jamais. Vu une fois : rien ; deux fois : exécuté et enregistré ; ensuite, une seule commande.
  Clé adresse + taille + échantillon, et un morceau de 128 octets revérifié à chaque dessin. 48 zones de 64 Ko au plus par
  moitié (0,3 à 0,6 Mo utilisés), tout est vidé quand c'est plein. Positions trop étendues pour 16 bits : décalées de 16384.
- `immeubles=0` ancien chemin, 2 sans modèles gardés, 3 pour les essais (2 zones, faux changements).
- `comparer=1` (défaut) : coupé 5 s sur 20 ; `vita-logs/comparer.py log.txt` compare chaque période coupée à ses voisines.

Vérifié : `gpu/meshcheck.sh` (vrai texte du shader sur 75 bandes capturées : 0 sommet hors tolérance) ; toit, 42 images
identiques au bit près, y compris quand ça se coupe en route, quand la mémoire est vidée sans cesse et avec 3 cœurs ; ville :
4 pixels d'un niveau sur l'image regardée ; histoire : 87 pixels sur 522 000 ; démarrage à froid et réglages par défaut sur
trois scènes, 0 erreur ; sauvegarde sur Mac. Banc (modèle A9) : géométrie 14,20 -> 12,30 M cycles par vblank sur le toit
(-13 %), 13,86 -> 12,20 dans la rue (-12 %), thread `gs` -4 à -6 %. **Pas encore mesuré sur la console** : le coût pour le vrai
GPU est inconnu (~280 dessins par image avec un programme de sommets plus lourd).
Piège : reconstruire le simulateur change ses arrondis (un niveau sur 0,4 % des pixels) ; refaire les références après.
Suite si le gain est net : 0268/02e8, 13b0, 0108/0380, 0298+0018 et 10f8 ont la même forme (morceaux fixes) ; 0000a est
refait à chaque image par le jeu, donc pas gardable ainsi.

**0.34 sur la console (journal `2026-12-25b`, 738 s, 0 erreur)**, mesurée par elle-même (coupée 5 s sur 20, 8 à 11 périodes
comparables) : géométrie -6,6 % (±3,5), images/s +4 à +5 % (±2 à 2,6), thread `gs` inchangé. Moins qu'au banc : 0338 ne fait
là que 11 % des sommets. Moyenne 13,3 images/s en 3D. À charge égale elle reste sous la 0.31 entre 60 et 110k sommets : les
programmes VU1 coûtent pareil ou moins, mais le jeu calcule plus par image (EE 43 -> 50 ms à 75-90k). Autre moment du jeu ?
Pas prouvé. Donc l'explication donnée pour la 0.33 (le cœur 1) n'était peut-être que partielle.
Dans 65 % des blocs, ni le cœur principal ni la géométrie n'est saturé seul : ils s'attendent l'un l'autre.

### Version 0.35 : un second programme par le GPU, puce son sur le cœur 3 à l'essai (2026-12-25)

- 97 % des données déballées par le VIF sont des morceaux fixes, pas seulement ceux de 0338 (traces Mac toit et ville).
- `vu/vuexpr.py` : rejoue une exécution capturée en gardant d'où vient chaque nombre, et sort la formule d'un sommet pour
  n'importe quel programme VU1. Vu avec lui : 0268/02e8/0318 = 0338 sans lumières (même format, mêmes places en mémoire) ;
  0328, 0348/02c8, 0290, 03a0, 0360, 0370, 0de8, 0f58 ont une seconde matrice et un ADC qui dépend du volume de vue (il faut un
  vrai w pour que le GPU coupe) ; 0de8 = deux passes et des paquets d'état ; 17a0/1720, 03f0, 02a8, 0360_c62a = os.
- `vu/hand0268.c` : 0268/02e8/0318 par `GS_MESH_VS`, avec d'autres constantes ; sinon la traduction automatique.
  `g_meshPrograms` (`src/vu1_mesh.cpp`) : table des programmes dont les modèles se gardent.
  `gpu/meshcheck.sh` : 3 938 sommets capturés, 0 hors tolérance, registres comme la PS2.
- `g_hostIopAsked` : change `iop_fil` en cours de partie, entre deux pas, une fois tout fini (`SM2_IOP_SWITCH=n` sur Mac :
  images et son identiques avec des retards au hasard). Le thread `iop` va maintenant sur le cœur 3 (celui de `vif2`).
- `comparer=1` : cycle de 30 s, 5 s sans les immeubles par le GPU, 5 s avec `iop` sur le cœur 3.
Banc : géométrie -17,7 % (toit) et -16,2 % (ville) contre `immeubles=0`. **Pas encore mesuré sur la console.**

**0.35 sur la console (journal `2026-12-25c`, 765 s, 0 erreur)** : sans les immeubles par le GPU, images/s -5,9 % (±4,2) et
géométrie +12,0 % (±3,2) (11 comparaisons) : ils rapportent environ 6 %. Puce son/disque sur le cœur 3 : images/s -5,1 % (±4,0),
géométrie +7,2 %, thread principal seulement -2,9 % (10 comparaisons) : **abandonné**, comme sur le cœur 1 en 0.33.
13,3 images/s en moyenne en 3D (min 7,8, max 19,0), 49,9 vblank/s.
Budget moyen d'une image (76,4 ms) : thread principal occupé 69,4 ms (EE 52,1, IOP 9,8) ; géométrie 61,0 et 63,5 ms (dont 6,1 de
parcours jusqu'au départ de la seconde moitié), écart 9,7 ms, fin 1,3 ms ; dessin 60,5 ms. **Les quatre cœurs sont presque
pleins** : plus de temps mort à récupérer, seul le travail retiré compte, et le thread principal (91 %) limitera dès que la
géométrie aura encore baissé de 10 à 15 %. Un partage dynamique en trois morceaux ne gagnerait que 2 à 3 ms par image (calculé).

### Version 0.36 : le sol par le GPU (2026-12-25)

- 0de8/0cd0 (sol plat de toute l'île, 12 modèles fixes, 16 à 18 k sommets par image, deux passes : texture puis brume) :
  `vu_ground` garde les sommets (x, 0, z) + ST, `SeenGround` refait sur le CPU le test exact hors du volume de vue, et
  `DrawGround` dessine les deux passes (PRMODE 0x18 puis 0x48). `MESH_CONSTANTS::COUNT` passe de 20 à 22 : la brume est
  alpha = K19.w + floor(clamp((dist(p.xz, K20.xy) - K20.z) * K20.w, 0, K21.x)).
- Ligne `[PARTS]` du journal : temps prévu et réel des deux moitiés, et les neuf morceaux les plus longs.
- `comparer=1` ne fait plus que l'essai sans les modèles du GPU (5 s sur 30).
- Banc : géométrie -21,2 % (toit), -20,3 % (ville), -20,9 % (devant) contre `immeubles=0` (0.35 : -17,7 / -16,2) ; thread du
  dessin -5 à -8 %. `gpu/meshcheck.sh` : 7 362 sommets, 0 hors tolérance (profondeur à 8 pas au plus).
- Images contre `immeubles=0` : toit identique (aussi avec `immeubles=3` et `coeurs=3`), ville 8 pixels d'un niveau, rue
  (`devant`) 83 pixels (9 niveaux au plus), histoire 87 pixels (0,017 %).
- **Piège trouvé** : `maccheck/fakegxm.cpp` (la puce simulée, commune au simulateur et à maccheck) a sa PROPRE copie de
  `GS_MESH_VS`, écrite à la main : tout changement de ce programme doit y être refait, sinon les comparaisons d'images ne
  prouvent rien. Les premières comparaisons de la 0.36 avaient été faites sans la brume. `SM2_NOFADE=1` la coupe (pour voir où
  elle compte), `SM2_WATCH=x,y` écrit les triangles qui couvrent ce point de l'écran. Et comparer seulement des images faites
  avec le MÊME binaire `sim` : recompilé, il arrondit autrement (jusqu'à 30 pixels bien visibles sur un feuillage).
  Tout « is wrong » dans un journal du simulateur est à lire.
**Sur la console** (journal `vita-logs/2026-12-25d`, 470 s, 0 erreur, 0 modèle changé, 0 refait) : sans les modèles du GPU, le jeu
perd 21,0 % d'images/s (±5,7, 5 comparaisons seulement), géométrie +34,8 %, fil principal +18,1 % (0.35 : -5,9 % et
+12,0 %). 14,2 images/s en moyenne en 3D (0.35 : 13,3), 8,5 au moins, 22,2 au plus ; plus de 15 images/s 34 % du temps (19 %),
moins de 9 : 1 %, avec 7 % de sommets de plus par image. À charge égale : 60-75k 15,1 -> 17,1 ; 110-130k 11,4 -> 13,0 ; 130k+
12,2 -> 13,7. L'utilisateur : « très encourageant », pas de défaut d'affichage. Image moyenne (72,2 ms) : fil principal 61,7 (EE 47,0,
IOP 9,4), dessin 57,0, moitiés de la géométrie 55,9 et 58,5, dont programmes du VU1 51,7 en tout et paquets 15,7.

### Version 0.37 : le reste du décor fixe par le GPU (2026-12-25)

Sept programmes du VU1 en plus (départs 0180 deux fois, 02a8, 00b8, 11a8, 0368, 1120 ; suites 03a0, 0328, 0290, 0308, 1420,
13b0), environ 13 des 52 ms de VU1 d'une image moyenne de la 0.36. Même principe que les immeubles (modèle gardé à la seconde
vue), mais ces programmes font plus que des sommets (paquets d'état, plusieurs passes) :
- **Squelettes** (`vu/vuskel.py` -> `port/vu1/skel*.c`) : tout le programme sauf ses boucles de sommets. Il tourne à chaque
  dessin, donc les paquets d'état sont exacts, et rend la main à chaque lot, que `src/vu1_scene.cpp` fait dessiner par le GPU.
- `GS_SCENE_VS` (`gs_shaders.h`) : UN programme de GPU pour les deux passes d'un objet, sinon Z diffère. L'origine du modèle est
  ajoutée par le GPU en nombres entiers (constante 15), pour que deux modèles voisins aient exactement le même bord.
- Faces arrière et lots hors de l'écran écartés par le CPU (NEON), triangles qui traversent un plan découpés par le CPU.
- `GPU_MESH.kind` remplace `isUnsigned`. Copie à la main du programme dans `maccheck/fakegxm.cpp` (kind 5), format dans
  `sim/sim.cpp` (`wants`, et la liste des noms de programmes).
- Contrôle hors ligne `vu/scenecheck.sh <capture>` : 881 objets, 183 000 sommets, 0 triangle manquant, 0 paquet faux, 0 registre
  différent, 0,19 pixel d'écart au plus. 0308 : les objets plus larges que 65000 unités ne sont pas gardés (24 % de ses sommets).
- Images du simulateur contre `immeubles=0` : écarts de 1 sur 255 sur le sol, quelques dizaines de pixels de bord. Banc, scène
  installée : géométrie -25,0 % sur le toit et -23,4 % en ville contre `immeubles=0` (0.36 au même endroit : -19,0 et -21,3 %) ;
  -35,8 % devant la pizzeria (0.36 : -20,9 %). Mesurer après l'enregistrement des modèles (vblanks 75 à 95, pas 30 à 50).
**Sur la console** (`vita-logs/2026-12-25e`, 523 s, 0 erreur) : 13,8 images/s en 3D (0.36 : 14,2, avec 5 % de sommets en moins),
9,3 à 19,5 ; jamais sous 9. À charge égale, pas de gain net. Le décor visé passe pourtant de ~13 à ~3 ms par image (VU1 : 51,7 ->
45,3 ms) et couper les modèles coûte 19 % d'images : c'est le fil principal qui tient tout, 64,5 ms par image de 74,3 (EE 49,2,
IOP 9,9, autre 4,9). Suite : l'alléger.

### Version 0.38 : le code du jeu plus court (2026-12-25)

Le fil principal attendait du code ~30 % de son temps (1,7 à 2,2 Mo de code différent en 15 vblanks). Leviers trouvés en
rattachant chaque instruction ARM à la ligne de C d'où elle vient (compilation `-g1`) :
- **Bornes des nombres** (`ee_cl`, `ee_rt.h`) : deux `vmin` NEON au lieu de 7 instructions et d'un aller-retour vers le cœur. Les
  deux bornes restent dans d14/d15, réservés comme r9 (`-ffixed-s28` à `s31` : `eebuild.sh`, `eeprof.sh`, `vpk.sh`, `a9build.sh`).
  Le JIT de Play! n'utilise pas ces registres.
- **Calcul vectoriel du VU0** (`ee_ops.h`, `vfp4.h`, aussi pour `vu0.c`) : opérations VFP directement sur les quatre champs de
  q0-q7 (macros d'assembleur), sans passer par la pile. VFP et pas NEON, à cause de l'arrondi vers zéro. `opstest.py` compare aux
  versions simples (`-DEE_PLAIN`) : 1700 opérations x 60 tirages, 0 différence, sauf laquelle de deux NaN ressort.
- **Adresse de retour en argument** (`at` pair ; impair : reprise à `at - 1`) : plus rangée dans `ee_state` à chaque appel.
- **Quota** compté une fois par suite de blocs (`owing`, `quota`) : 229 000 -> 100 000 soustractions, mêmes totaux aux 131 captures.
- **Nombres sur 32 bits prouvés sur tout le programme** (`eenarrow.py`) : 17 125 -> 4 918 tests après appel ou à l'entrée. Contrôle
  `-DEE_NAR_CHECK` dans Play! sur Mac. Il a trouvé une erreur : 191 blocs appartiennent à plusieurs fonctions et l'émulateur peut
  y reprendre dans n'importe laquelle ; ils ne gardent que ce qui est vrai pour toutes. Seule alerte restante, attendue :
  `0059E488` (division 64 bits, a0 large), que l'analyse sait large.
Profil refait (`eeprof.sh`, 14 scènes), cœur compris : tout changement d'`ee2c.py` ou des en-têtes le périme en partie. Les en-têtes ne
sont pas suivis par `cc.sh` : forcer la reconstruction (toucher `gen/*.c`).
Contrôles : 131 captures identiques sur Mac et sur le code ARM livré (`a9real.sh` + `a9ee.py`, remis à jour), sauf `00494D6C` et r15 de
`003D9188` comme avant ; empoisonnement sur trois scènes ; images 0.37 contre 0.38 sur neuf scènes : 441 comparées, 2 différentes
(l'une vue : 43 pixels à un niveau près, qui arrive aussi avec la 0.37, course à l'enregistrement d'un modèle ; l'autre pas regardée) ;
sauvegarde, pizza 6/6, Connors jusqu'à « mission terminée ».
Banc, fil principal, M cycles par vblank : ville 7,78 -> 6,77 (-13,1 %), toit 8,24 -> 7,18 (-12,9 %) ; programme plus petit de 3,2 Mo.
`comparer` passe à 0 par défaut (les 5 s sur 30 sans modèles coûtaient ~3 % en moyenne). 
Console (`2026-12-25f/log-precedent.txt`, 673 s, aucune erreur, missions secondaires jouées sans souci de logique) : 14,7 images/s en
moyenne en 3D (0.37 : 13,8), de 10,2 à 22,8, et 24,4 dans une scène du moteur à moins de 40 000 sommets. À charge égale +5 à +7 %, dont
~3 % sans doute dus à `comparer=0`. Image moyenne 69,4 ms : fil principal 58,9 (EE 44,5, IOP 9,1, autre 4,8, SPU 1,5), gs 51,3,
moitiés 49,1/51,4. Le fil principal reste le plafond.
Reste à prendre au même endroit : les moitiés hautes rangées pour des nombres sur 32 bits (6 % du code du jeu ; il faut savoir les
refaire quand l'émulateur reprend la main), les registres sauvegardés rangés deux fois.

### Version 0.39 : ce qui entoure le jeu sur le cœur principal (2026-12-25)

But : les compteurs, la puce son/disque (IOP) et les reprises du code du jeu, avec exactement les mêmes résultats. Dans les deux
arbres de Play!.

- **Compteurs de l'EE et de l'IOP** (`ee/Timer`, `iop/Iop_RootCounters`) : les tics sont mis de côté jusqu'à la prochaine
  échéance (comparaison ou dépassement), et comptés d'un coup, ou dès qu'un registre est lu. Piège : le jeu laisse le compteur 5 de
  l'IOP avec une cible à 0, donc une interruption à chaque pas (`m_always`) ; sans ce cas, le raccourci ne servait jamais.
- **IOP au repos** : `CIopBios::SkipIdle` fait un tour de la fonction d'attente sans passer par le processeur ; tables du système
  parcourues jusqu'au dernier élément valide seulement (`OsStructManager`, `Rescan` après un chargement d'état) ; les appels aux
  modules de l'émulateur gardent leur destination (`m_imports`, vidé à chaque chargement ou retrait de module).
- **Registres du son** : les blocs traduits lisent le SPU2 directement (`g_hostIopReadSpu2`, 380 lectures par trame).
- **`ee_host.c`, `run()`** : enchaîne les fonctions elle-même (environ 512 allers-retours par trame avant). Interface version 3
  (`stop`, `skip_pc`) : les bibliothèques Mac de version 2 sont refusées ; `st-docteur/libcheck.dylib` est à jour.
- **Mémoire de données du VU0** dans la table des pages (500 écritures par trame passaient par le chemin lent).
- **`ee_call`** en assembleur (4 900 par trame) : 10 instructions au lieu de 19.
- Profil du compilateur refait pour l'émulateur seulement (`pgo/core`).

Banc, fil principal, millions de cycles par trame, 0.38 → 0.39 : ville 6,77 → 6,33 (−6,5 %), toit 7,18 → 6,69 (−6,8 %).

**Défaut trouvé à la relecture, avant livraison** : quand `run()` refusait une fonction pourtant traduite (pile hors de la RAM, par
exemple), la nouvelle boucle de `CEeExecutor::Execute` la redemandait sans fin. Aucune scène ne passait par là. Corrigé
(`m_nativeSkipPc`), et `-DEE_REFUSE_CHECK` force des refus : blocage immédiat avant, quatre scènes normales après.

**Nouveaux contrôles** (`port/sim/verif/`) : `old-new.sh` (empreintes des images, ancien programme contre nouveau), `pic8.sh` (la
même image huit fois : dit si un écart est une course entre fils), `snd.sh` (son envoyé et 32 Mo du jeu, `SM2_SOUND` du
simulateur), `py/ramdif.py`, `py/calls39.py` (coût par appel hors du jeu), `tick/` (anciens compteurs contre nouveaux). Résultats :
images identiques à la 0.38 sur neuf scènes, sauf quelques-unes (`city` 5, `toit` 7, `story` 9, `livraison` 3, `nanto` 7) que la
0.38 varie elle-même d'un passage à l'autre ; son identique (899 paquets) ; 393 images de démarrage identiques. La mémoire du jeu,
elle, varie d'un passage à l'autre avec le même programme : le compteur d'images dépend de la vitesse des fils de dessin. Pizza
6/6, sauvegarde, mission Connors jusqu'à « mission terminée ».

- Le banc Mac montre de grands triangles étirés (`toit`, parfois `story`) : aussi sans code traduit et en 0.38 ; pas dans le simulateur.
- Alertes `[NAR] 003BE105 r4` au démarrage : fausses, cette fonction n'a pas d'argument.
- Optimisation à l'édition des liens (`-flto`) : gcc 15.2 plante dedans, abandonné.

Reste au même endroit : enchaîner les blocs de l'IOP par fonctions (1 à 2,5 % du fil), le découpage en pas de l'EE, le mélange des voix.

Sur la console (journal `port/vita-logs/2026-12-25g/`, 876 s, 161 blocs en 3D) : **15,7 images/s en moyenne** (0.38 : 14,7), de 10,1 à
23,4 ; plus de 15 images/s pendant 60 % du temps (39 %). Image moyenne 65,4 ms (69,4) ; fil principal 54,8 ms (58,9), moitiés de la
géométrie 49,2 et 51,6, fil GS 49 à 51,6. Étape la plus longue : géométrie 84 blocs, principal 56, GS 21. Aucune erreur.

### Version 0.40 : les boîtes par le GPU, les paquets vides sautés (2026-12-25)

Le journal de la 0.39 montre la géométrie en tête plus souvent que le fil principal : la suite prévue (alléger l'IOP) attend.

- **Boîtes** (programme `0298` : façades lointaines, mobilier urbain). Lues directement dans le morceau de liste, sans passer par le VU1
  (`src/vu1_box.cpp`), une description de 20 octets par boîte (`vu1_box.h`), gardée comme les autres modèles. Le processeur choisit
  seulement ce que chaque boîte montre (4 bits), quatre à la fois ; `GS_BOX_VS` calcule les sommets (`sceGxmDrawInstanced`, 18
  indices par boîte). Un dessin par groupe de texture : environ 5 % de dessins en plus par image. Option `boites=0`.
- Dans `Vif1.cpp`, `ReadPiece` ne garde que les écritures sous `KEPT_QWORDS`, la dernière à chaque place : les morceaux de boîtes sont
  eux aussi sautés par le parcours du second fil.
- **Paquets vides** (NLOOP 0, EOP, sans PRE) : `vu_kick` s'arrête tout de suite.
- `shacc/build.sh` ne compile plus que les shaders manquants.
- **Mesure au démarrage** (`src/memory_test.cpp`, ligne `[HOST] memory` du journal, moins d'une demi-seconde) : latence de la mémoire, lignes de code
  lues à la suite ou espacées, avec et sans demande d'avance (PLD). Sur le banc, un quart du temps du fil principal est l'attente du
  code ; ces chiffres diront si le demander d'avance peut aider. Ceux du simulateur ne veulent rien dire.

Banc, 0.39 → 0.40, millions de cycles par trame : géométrie ville 8,89 → 7,36 (−17 %, plutôt −14 % : l'ancien passage enregistrait un
modèle à ce moment), toit 11,17 → 10,35 (−7 %) ; fil GS ville 4,83 → 4,43, toit 5,12 → 4,75. Fil principal inchangé. Coût pour le GPU
non mesuré (un premier shader de boîtes, plus lourd, coûtait 6,8 ms par image en novembre).

Différences voulues : quand la dernière boîte d'une série est trop proche, le programme d'origine redessine d'anciennes boîtes (27 dans les
trois captures), pas nous ; l'alpha des faces de côté vaut 128.

Contrôles :
- `../vu/boxcheck.sh` (21 133 boîtes, 243 300 sommets, contre `hand0298.c`) : aucune boîte montrée ou cachée à tort, places à 1/16 de pixel ;
- images contre la 0.39 : `story`, `intro`, `tuto` identiques, `toit`, `livraison`, `nanto` aussi sauf 1 à 4 images (trois refaites : identiques au second passage) ; `city` et `mission` diffèrent de 90 à 680 pixels par image, au bord de boîtes
  lointaines ou de moins de 8 niveaux. Avec `boites=0`, celles de la 0.39 (sauf `city` 5, que la 0.38 varie déjà d'elle-même) ;
- coupes au hasard (`SM2_SPLIT=1 SM2_SPLIT_ANYWHERE=3`, **sans** changer `SM2_VIF1`, sinon la cadence change et rien n'est comparable) : 1 043
  images de sept scènes identiques ; `SM2_SCANCHECK=1` : 0 faux sur 118 000 morceaux ;
- son identique (352 paquets), démarrage à froid, `immeubles=0/3`, trois cœurs ; pizza 6/6 ; sauvegarde relue par le jeu ; mission Connors jusqu'à « mission terminée ».

Pistes pour le code du jeu, chiffrées sur `city` : entrée et sortie des fonctions = 14 % des instructions (14 500 appels par trame, dont 6 000
de moins de 40 instructions : les recopier chez l'appelant) ; registres remis en mémoire avant de rendre la main 6 %.

### Version 0.41 : les boîtes de la 0.40 réparées (2026-12-25)

**La 0.40 était fausse sur la console** (journal et capture `port/vita-logs/2026-12-25h/`) : boîtes géantes, façades et toits gris qui
apparaissent quand on se déplace. Cause : avec `sceGxmDrawInstanced`, la puce **relit les mêmes `indexWrap` indices pour chaque
instance** ; la 0.40 donnait 18 indices par boîte, donc toutes prenaient ceux de la première du dessin : mauvaises faces, et boîtes
cachées (trop proches, derrière la caméra) dessinées. Le banc de novembre (`gpu/gpubench.c`, 18 indices en tout, juste sur la console) le
prouvait déjà. `maccheck/fakegxm.cpp` lisait les indices à la suite : aucun contrôle ne pouvait le voir. Corrigé : la 0.40 y montre
le même défaut que la console.

Réparation : 12 coins et 18 indices communs, plus un troisième flux de 4 octets par boîte et par image (`BOX_SIDES` : côté de a, côté de b,
proche, montrée), écrit à la place des indices. Une boîte cachée devient un point. Moins à écrire qu'avant (4 octets au lieu de 36).

**Leçons** :
- toute fonction de la puce nouvelle pour le jeu doit d'abord être comparée à un essai fait sur la console, pas à mon idée de son effet ;
- les scènes de contrôle étaient presque immobiles. `maccheck/st-move/` : 24 états pris pendant des balancements ;
  `sim/verif/move41.sh` + `py/pixall.py` comparent **toutes** les images de deux programmes, pixel par pixel (`SM2_PICTURE=all`).

Contrôles contre la 0.39 : 380 images en mouvement (12 endroits), au pire 83 pixels écartés de plus de 24 niveaux ; la 0.40 au même
contrôle : jusqu'à 441 000. `boxcheck.sh` sur 27 700 boîtes de plus prises en mouvement : 0 erreur. Démarrage à froid, `immeubles=0/3`,
trois cœurs : bons. Banc : géométrie −17 % / −7 % contre la 0.39, comme la 0.40.

Vitesse de la 0.40 sur la console : 15,9 images/s sur 110 s en 3D, à peu près la 0.39 à charge égale ; à refaire, le défaut fausse la mesure.

**Mémoire de la console** (ligne `[HOST] memory`, cycles à 500 MHz) : donnée lointaine 103 (deux à la fois 113), second cache 29, données à la
suite 57 par ligne (32 en demandant d'avance). Code : 31 par ligne à la suite (34 en demandant d'avance : inutile), une ligne sur
trois 151 (**83** en demandant d'avance). Le code du jeu est surtout lu à la suite : son attente coûte sans doute moins que sur le banc,
et le gain est à chercher dans le nombre d'instructions.

### Version 0.42 : le plantage des longues parties (2026-12-25)

**La 0.41 sur la console** (journal `port/vita-logs/2026-12-25i/`, 905 s) : l'utilisateur ne signale pas de défaut d'affichage, mais **un plantage au bout
de 15 minutes**. Vitesse : 16,0 images/s en moyenne (0.39 : 15,7), à charge égale à peu près pareil. La géométrie a bien baissé (49/52 → 42/44 ms par
image) ; les étapes les plus longues sont maintenant le cœur principal (54 ms) et le dessin (51 ms).

Cause, lue dans le vidage `psp2core` : fil du GS, `CGSH_Gxm::Forget`, fiche n° 1 vide. `m_records` contenait **65 538** fiches, et leur numéro est
rangé sur 16 bits dans `m_owner` : la n° 65 537 est devenue la n° 1. Fuite dans `TransferContent` : une image envoyée au même endroit que
la précédente reprenait aussi les blocs pris entre-temps par d'autres fiches (surtout les conversions), sans les leur retirer (`Detach`). Ces fiches n'étaient
donc jamais rendues, ni leurs textures. Le code est le même depuis la 0.26 au moins ; il fallait une partie assez longue.

Réparation : ces blocs passent par `TouchPixels` comme les autres. Filet : s'il y a plus de fiches que de blocs, `CollectRecords` recompte et
rend les perdues (`[GS] n records of textures were lost`, à ne jamais voir). Le journal donne maintenant `kept as sent: … in N places` (quelques centaines en jeu).

Contrôles : ancien code avec la liste presque pleine (`SM2_OLD_RECORDS`, `SM2_FIRST_RECORD`) : le plantage se reproduit dans 3 scènes sur 3. Nouveau
code recompté à chaque image (`SM2_CHECK_RECORDS`) : 0 faux, 160 à 210 fiches. Filet essayé seul : il rend les fiches et le jeu continue. Images contre la 0.41 dans
8 scènes : mêmes images à 25 niveaux près. Démarrage à froid, modes, son : bons.

Lire un vidage : `gzip -dc x.psp2dmp > core.elf`, puis `sim/verif/py/core41.py core.elf`, `core41b.py core.elf` (fils, registres, modules), `core41c.py core.elf <adresse> <taille>`.

### Version 0.43 : version de mesure (2026-12-25)

**Pourquoi** : de la 0.36 à la 0.41, 14,2 → 16,0 images/s seulement, l'étape la plus longue change à chaque fois. L'utilisateur demande d'arrêter de
tâtonner et de viser quelque chose de vraiment jouable. Cible proposée : 20 images/s **régulières** (tout sous 50 ms par image). Par image dans la 0.41 (moyenne ; quart
le plus lent) : cœur principal 54 ; 64 ms, dessin 48 ; 60, géométrie 44 ; 53. 1 % les plus lentes : 6,7 images/s au mieux. Piste : écrire
l'affichage de la ville directement pour la Vita. Avant de l'écrire, mesurer sur la console **ce qu'on gagnerait si la ville ne coûtait rien**.

- `mesure=1` (défaut dans la 0.43) : 5 s sur 30 sans la ville, drapeau 85 `DISABLE_RENDER_RGNS`, relu à chaque image (`0x3AD4A4`). Le héros, les voitures,
  le ciel, le HUD et le jeu continuent. `mesure=0` : jamais.
- `src/images.cpp` : le fil qui observe note pour chaque image sa durée, ce que faisait chaque fil (à la milliseconde), si la puce graphique avait du
  travail (chaque scène signale sa fin : place 1 de la zone de notification), et **où en est le jeu** : pile du jeu, registre 29 rangé à chaque appel par le code
  traduit, adresses de retour vérifiées une à une avec la taille de cadre de chaque fonction.
- Journal : `[IMAGES]` (depuis le début, avec et sans la ville : moyenne, 1 % et 5 % les plus lentes, ms par étape, laquelle est la plus longue), `[SLOW]` (les 3 pires
  de chaque tranche de 5 s, au-dessus de 100 ms), `[GAME]` toutes les 30 s (part de chaque fonction du jeu ; images lentes à part). Seules les images de la ville comptent.
- Dans le simulateur, la charge de la puce graphique n'a pas de sens (toujours 100 %) ; les temps non plus.

Contrôles : la ville disparaît et revient à l'identique (3 scènes) ; `mesure=0` : mêmes images que la 0.42 (4 scènes) ; démarrage à froid et modes : 0 erreur.

### La 0.43 sur la console, et version 0.44 : le journal ne bloque plus le jeu (2026-12-25)

**Journal** `port/vita-logs/2026-12-25j/` (628 s, 112 blocs, ni plantage ni erreur).

*Sans la ville* : 16 tranches de 5 s sans la ville, chacune comparée à ses deux voisines (`sim/verif/py/pair43.py`) : **15,6 → 21,4 images/s**
(20 ou plus dans 13 des 16 ; deux à 16,7). Cœur principal 56,0 → 43,9 ms par image (EE 44,6 → 34,4), géométrie 49 → 23, dessin 58 → 18,5, puce graphique
42 → 30 (au plus : temps où elle a du travail). Sans la ville, le cœur principal est l'étape la plus longue dans 94 % des images. Donc : écrire l'affichage
de la ville pour la Vita vaut la peine, mais 21,4 est un **plafond** (elle ne sera pas gratuite), et 20 régulières demandent aussi
d'alléger le cœur principal (piste : la puce du son et du disque, 6 à 7 ms, sur un cœur que la ville aura libéré).

*Erreur de mesure de la 0.43* : le fil qui observe est celui qui écrit le journal. Pendant l'écriture (0,25 s toutes les 5 s) il ne voyait plus les images : 3 à 5
images comptées pour une. Les « 1 % les plus lentes : 3,5 » de `[IMAGES]` sont faux. Refait avec la plus longue attente de chaque tranche (mesurée par le fil du dessin,
exacte ; `py/true43.py`) : **5,1 images/s** avec la ville. Les moyennes de `[STAT]` sont justes.

*Cause des pires attentes* : le journal lui-même. Une écriture prend 10 à 16 ms sur la carte ; `HostLog` écrivait sous un verrou. Le fil du dessin y écrit aussi (`[GS] new
target`, 1 229 fois, 2 par seconde et par rafales) : 10 ms perdues à chaque fois, et si le fil qui observe écrivait son bilan (29 lignes), il attendait la fin. Sur 32
tranches où une ligne a attendu plus de 50 ms, 28 ont une attente de plus de 200 ms ; de même dans la 0.41 (14 sur 30) (`py/lock43.py`).

**0.44** : `HostLog` écrit en mémoire (2 × 192 Ko) ; un fil « log » envoie le tout d'une seule écriture toutes les 0,5 s ; `stderr` par paquets de 8 Ko. Avant
« booting » et dans `Stop()`, écriture directe. Après un plantage il peut manquer la dernière demi-seconde (le texte est dans `g_logText`, dans le vidage). Nouvelle ligne `[STAT] log: a
thread spent N us in it at most, the card took N ms at most`. `PictureShown` range l'heure de chaque image dans un anneau : plus d'images fondues ensemble. `mesure=0` par défaut.

Contrôles : simulateur avec une carte lente (`SM2_SLOWCARD=12000`, `card44.sh`) : 285 écritures par les fils du jeu dans la 0.43, 0 dans la 0.44 (17 par le fil « log ») ; images contre la 0.43
dans 3 scènes en mouvement : 0 pixel écarté de plus de 24 niveaux ; son identique (213 paquets) ; démarrage à froid, modes, `mesure=1` : 0 erreur. À vérifier sur la console :
la plus longue attente de chaque tranche (152 ms en moyenne dans la 0.43, 106 dans les tranches sans attente du journal).

**Leçon** : vérifier que l'outil de mesure ne crée pas ce qu'il mesure ; aucun fil du jeu ne doit écrire sur la carte.

## La 0.44 jouée, la console en autonomie, et la 0.45

**La 0.44 sur la console** (275 s de jeu) : aucune erreur, 15,4 images/s, 1 % les plus lentes à 7,0.

**Mesurer sans personne** : vitacompanion est installé sur la console (FTP 1337, commandes 1338).
`port/banc.sh` pousse l'exécutable, lance une scène (`depart.zip` = état du bench), appuie sur les
touches d'un fichier, ramène journaux, photos et profil dans `port/vita-bench/<nom>/`. Les parties du
joueur (`ux0:/data/sm2vita/`) ne sont jamais touchées : tout se passe dans `ux0:/data/sm2vita/banc/`.
- **`alterner=n`** : deux réglages à tour de rôle *dans la même partie* (pas de 2 s, motif 0110), images
  comptées à part. Indispensable : deux lancements séparés diffèrent de plus que les gains cherchés.
- **Profileur** (`src/profile.cpp`, `PROFILE=1`) : un échantillon de `pc` et de la pile par ms et par
  fil. Il lui faut l'attribut de fil 0x04000000, donc l'`eboot` « safe » (`vita-make-fself -s`), à ne
  mettre que pour cela. Lecture : `prof45.py`, `cat45.py`, `fun45.py`, `tree45.py` (`sim/verif/py/`).

**Ce que le profil a montré** : le fil principal n'est pas limité par les calculs du jeu mais par la
*plomberie* du code traduit. Un tiers de son temps : registres recopiés dans `ee_state` (15 %), entrées
et sorties de fonctions (8 %), registres sauvés dans la pile du jeu (4 %), appels (4 %), relectures (3 %).

**Nouvelle convention d'appel du traducteur** (`eerecomp/`). Avant, tout passait par `ee_state` à chaque
appel. Maintenant :
- s0-s7, fp, ra, f20-f31 restent dans des variables C d'un bout à l'autre de la fonction ; les
  `sd`/`ld` qui les rangent dans la pile du jeu disparaissent (personne n'y relit ces valeurs :
  `eesaved.py` le vérifie fonction par fonction, 10 fonctions irrégulières restent à l'émulateur) ;
- `ee_state` et ce qui reste de la tranche de temps sont dans deux registres fixes (r6, r8) ;
- a0 (toutes les fonctions), a1, a2 (celles que l'on n'appelle que par leur nom) et v0 voyagent dans
  les registres d'ARM, quand `eenarrow.py` prouve que ce sont des nombres de 32 bits (`conventions()`) ;
- une variable qui ne contient jamais que 32 bits est `int32_t` (sinon gcc entretient la moitié haute) ;
- les appels indirects sautent sur place (`ee_dir`) : un saut commun était toujours mal prédit ;
- **quitter au milieu** (fin de tranche, instruction pour l'émulateur) : `ee_go()` met `ee_quota` sous
  `EE_OUT`, chaque fonction en cours laisse une note (`struct ee_left` : ce qu'elle avait en registres,
  où sa pile a la place de ceux de son appelant) et rend la main ; `ee_unwind()` (`ee_left.h`) remet alors
  registres et pile exactement comme le MIPS les aurait. On rentre par un point de reprise.

Modèle A9 sur la mise à jour principale (`001114A0`) : 1 093 011 → 710 313 instructions (−35 %),
2,0 à 2,9 cycles par instruction MIPS au lieu de 3,0 à 4,4. Essayé et abandonné : sp du jeu dans un registre
fixe (r11) — un registre de moins pour gcc coûte plus (+8 % en moyenne) que ce que cela rapporte.

**Contrôles du traducteur** (à refaire après toute modification) : 131 captures, dont 130 comparables
(`00494D6C_0` touche le matériel).
- `gen48.sh <dir> --all-stores --leave --` puis `caps.sh <dir>` : tous les registres et la mémoire
  identiques ; `EE_SLICE=1,3,7…` coupe à n'importe quel endroit ; `EE_LEAVE=2,10,100` quitte à un point de
  reprise sur n ;
- `gen48.sh <dir> --leave -- -DEE_POISON` puis `caps.sh <dir> EE_TEMPS=1` : ce qui est déclaré mort est rempli de
  déchets. 129 : l'écart restant (`001114A0_0`, r9 en 003D786C) est une lecture sans valeur dans le jeu lui-même ;
- sur le Mac, suites d'images comparées à l'ancien code : 338 et 232 de suite, identiques au bit près.

**Sur la console, cette convention seule n'a rien gagné** : −35 % d'instructions, mais nanto-a est passée de 17,7–18,3 à
16,9 images/s et livraison-a de 22,3 à 19,5. D'après le profil, la fin de chaque tranche de temps
faisait sortir de toutes les fonctions en cours puis y rentrer (`run`, `ee_unwind`, `ee_back` : 10 % du fil). **Leçon** : le nombre
d'instructions ne prédit pas le temps ; ne rien garder sans mesure sur la console.

**Tranches sur place** (`ee_over_all`, `ee_ask` ; `CPS2VM::NextSlice`, `DoInPlace`, `StepStart`, `StepEnd`) : quand la tranche
est finie, le code traduit appelle l'émulateur, qui fait ce que faisait sa boucle (horloge, IOP, son, lignes d'écran) dans le même
ordre, et le code continue sans sortir. De même pour `di`, `ei` et les appels système qui ne changent pas de fil. On ne sort plus que pour une
interruption, un changement de fil ou une image. `SM2_NEXT_SLICE=0/1/2/3` sur le Mac (3 par défaut) : rien, tranches, appels système, les deux.
Contrôle : captures avec `EE_OVER=3`, `EE_OVER=1000`, `EE_SLICE=300`, `4800`, `EE_LEAVE=5` : 130 sur 130 ; batteries `bat37.sh` : 0 erreur.
Simulateur, par vblank dans nanto-a : 3,03 M → 2,45 M instructions, lignes de code manquées en L1 33 150 → 28 110 ; toit-d 4,46 → 2,92 M.

**Entraînement (PGO) refait** sur 17 scènes. `eeprof.sh` recompile avec `-fno-reorder-blocks` un fichier que gcc refuse
(« conditional branch out of range », ee_code037). Un `gcda.bin` dont la taille est un multiple de 65536 est coupé : ne pas le fusionner.

**Fil de dessin** (`GSH_Gxm.cpp`, `key_map.h`), −27 à −28 % de cycles estimés dans le simulateur, images identiques sur le Mac dans dix scènes :
- `CKeyMap` (adressage ouvert, sans division) à la place de `unordered_map` pour les palettes, contenus et programmes ;
- une palette ne range que les blocs qu'elle lit (1 au lieu de 4 pour 16 couleurs) ; les palettes 24 bits passent par les contenus connus ;
- un bloc recouvert avant d'avoir été lu n'est plus rangé (`TouchPixels(…, replace)`, `TouchBlock`, `LoseBlocks`) ;
- les textures 8 bits envoyées comme des images 32 bits sont reconnues par leur contenu ;
- `ConvertRun` n'avait **jamais servi** : elle attendait XYZ2, le jeu envoie XYZF2.
Compter avec les ombres coupées (4e argument de `check2.sh` à 0), comme sur la console : sinon une passe qui n'y existe pas paraît coûteuse.

**Puce son/disque** : `iop_fil=1`, `iop_coeur=1` par défaut. Sur le cœur du dessin allégé, +8 à +10 % d'images (essai alterné) ; c'était plus lent dans la 0.33.

**Ce qui reste au fil principal** (simulateur avec modèle de caches, nanto-a) : 87 % dans le code du jeu, réparti sur des centaines de
fonctions (logique `3A8778` 24–30 %, affichage `432244` 15–22 %, dont la ville `3D2C54` 9–13 % et NGL `51932C` 6–10 %) ; hors du jeu, plus rien au-dessus de 1,6 %.
Le tri de ses attentes : code absent du L2 9 400 lignes par vblank (16 % des cycles estimés, voir plus bas), données 6 700. Le jeu touche 40 800 lignes de code différentes
par image (1,3 Mo) ; les autres fils remplissent plus de la moitié du L2 partagé. Avec un L2 pour lui seul : 9 400 → 6 000 lignes de code manquées.
Ces cycles estimés comptent 90 par ligne manquée, trop pour le code : mesuré sur la console (0.41), une ligne à la suite coûte 31 cycles, la Vita la charge d'elle-même,
et la demander d'avance ne sert à rien (34). Il reste donc à réduire le nombre d'instructions.

**Banc à travail constant** (2026-12-26, `src/bench.*`, `FIXED="250 1750"` de `banc.sh`) : du vblank 250 au vblank 1750 du jeu, sans images sautées ni limite,
donc toujours le même travail (la somme de contrôle le vérifie) ; deux passages donnent le même temps à 0,3 % près, contre ±5 à 8 % en jeu libre.
- `vita-bench/fix.sh <nom> [option=n…]` (`SC="scènes"`, `WARM=1` après un envoi) : une ligne par scène, ms par image au total et par fil ; 45 s par scène.
- `vita-bench/tour.sh <nom>` : les 24 scènes (`maccheck/st-move/mv-*.zip`), 18 min ; les lignes ne sortent qu'à la fin.
- options de mesure : `ville=0` (jamais la ville), `liste=n`, `spu_coeur`, `iop_coeur`, `reprises`, `reprises_us`.

| ms par image | nanto-a | livraison-a | toit-b | toit-d |
|---|---|---|---|---|
| g69 | 50,30 | 45,27 | 50,42 | 41,56 |
| g72 (attentes refaites, zones notées) | 50,16 | 45,28 | 49,34 | 41,59 |
| sans la ville (g70) | 38,29 | 35,96 | 36,13 | 37,65 |

Tour des 24 scènes avec g72 : de 36,5 à 55,9 ms, 46,8 en moyenne (21 images/s), 0 erreur. En jeu libre, g67 contre g55 : nanto-a 16,9 → 18,7 images/s, toit-d 19,9 → 23,9.
**Ce qui limite** : le fil principal (40 à 45 ms dans la ville, 35 à 37 sans elle), puis l'attente de la géométrie (2 à 7 ms).

**Blocage vu une fois** (g70, profileur en marche) : `vif1` attendait `vif2`, endormi. Cause probable, pas prise sur le fait : un réveil perdu par les variables de condition de
la bibliothèque pthread de la Vita. Les fils de travail et la file du GS utilisent maintenant un sémaphore du noyau (`Source/Sleeper.h`, `CSleeper`) avec une attente de 20 ms au plus :
un réveil perdu coûte 20 ms au lieu de tout bloquer, et il est compté (`lost signs` dans le journal ; 0 dans tous les essais).

**Fil de dessin, suite** (−3 ms dans toit-b) : une écriture du jeu dans la mémoire du GS n'est plus comparée tout de suite à chaque cible, elle est notée et n'est regardée que lorsqu'une cible
sert (`LookAtNotes`) ; une image déjà connue voyage parmi les registres (`GS_REG_KNOWN_IMAGE`) ; les constantes des programmes sont écrites directement dans le tampon de GXM (`UNIFORM`) et
seul ce qui change est redit à GXM (`TOLD`). Les deux derniers (g73) : 0,2 à 0,5 ms.

**Reprise de travail entre les deux moitiés de la géométrie** (g74, `reprises=n`, 0 = sans) : elles finissaient à 5–10 ms l'une de l'autre. La coupe est placée plus loin que le milieu
(`g_vif1SpareUs`) ; en allant à son départ, `vif2` garde l'état au début des derniers groupes de la première moitié (`SaveSpare`). Sa moitié finie, il les fait en partant du dernier, tant que `vif1` n'y
est pas (`m_spareOwner`) ; `vif1` s'arrête au premier déjà pris, vérifie l'état comme pour la seconde moitié (`IsTwinRight`, `IsPartRight`), et transmet le tout dans l'ordre. Si un état ne colle
pas, le reste est jeté et `vif1` continue seul. Contrôle : `sim/verif/spare74.sh` (coupes au hasard, mémoire faussée, un refus forcé sur 7).

**Reprise : défaut trouvé, puis coupée** (`g_vif1Spares = 0` par défaut). Dans la g74 chaque reprise avait sa propre table de modèles gardés et les refaisait tous au processeur : 6 images avec
`vif2` à plus de 80 ms dans nanto-a. La table est maintenant partagée (`CVif1::ShareModels`, `std::shared_ptr`). Même ainsi (g76) : nanto-a −0,3 ms, toit-b +0,3 ms, donc rien. Simulation hors ligne
(`listes=1` dans les options, `listes.bin`, `sim/verif/py/sched75.py`, juste à 0,1 ms près) : la meilleure coupe possible gagnerait 2,5 à 3 ms sur la fin de la géométrie, une coupe choisie en
parcourant la vraie liste 0,2 à 1,2 ms seulement. Le temps d'un même morceau varie trop d'une image à l'autre.

**Programmes 0288 et 0308 (reflet) par le GPU** (g76) : −0,4 ms dans nanto-a, −0,8 ms dans toit-b. Contrôle : `vu/scenecheck.sh`, 0 écart sur 9 000 objets.

**Boucle d'attente `0051786C`** (g79) : la fonction `5177EC` ne calcule rien, elle attend la fin de l'image précédente (drapeau `0x612308`, lu en boucle avec le compteur COP0). Elle prenait jusqu'à 6 % du
fil principal en jeu. `SPINS` dans `ee2c.py` fait d'un coup tous les tours d'une tranche sauf le dernier ; compteur et tranche ont exactement la même valeur. 995 images identiques sur le Mac.

| ms par image | nanto-a | livraison-a | toit-b | toit-d |
|---|---|---|---|---|
| g73 | 49,93 | 44,74 | 48,95 | 41,47 |
| g77, `reprises=0` | 49,52 | – | 48,12 | – |
| g79 | 49,21 | 44,22 | 47,48 | 40,42 |

**Longue partie sur la console** (g78, `vita-bench/pad-long.txt`, 17 min dans la ville, limiteur en marche) : 0 erreur, 20,4 images/s en moyenne, 1 % les plus lentes à 11,4 (0.44 : 15,4 et 7,0).

**Entrées de reprise mises à part** (`split` dans `ee2c.py`, `--apart`, éteint). Une fonction traduite pouvait être reprise à chaque retour d'appel et chaque début de boucle : 86 000 entrées au
milieu de 14 031 fonctions, qui interdisaient au compilateur de rien supposer après elles. La version courante `f_X` n'a plus que son début ; `r_X` (`gen/ee_coderNNN.c`, `-Os`, sans profil) garde les
entrées, et la table y envoie ce qui repart du milieu. Code courant −35 % (six fichiers, sans profil). Mémoire : environ +14 Mo, il en reste 49 à la fin du démarrage.
Tout refaire après un changement du traducteur : `sim/verif/pgo80.sh`.

**Résultat sur la console (g80) : aucun gain, −0,3 à −0,5 ms dans le mauvais sens** dans cinq scènes (nanto-a 48,95 → 49,41 ms, nanto-e 54,32 → 54,87), avec un profil refait sur 17 scènes, malgré 37 % de code courant en moins
(31,3 → 19,6 Mo) ; le programme, lui, grossit de 8 Mo. Abandonné : `ee2c.py` rend de nouveau le code d'un seul tenant, `--apart` pour l'autre forme (essai gardé dans `port/split80/`). La taille du code n'est pas la limite.

**Outils ajoutés** : `py/hot79.py` (échantillons d'une fonction, instruction par instruction), `py/pool79.py` (plusieurs profils ensemble), `OLDP=` pour `cmp62.sh`, `EXTRA=` pour `snd.sh`. Avec `iop_fil=1` le
son n'est pas comparable d'un passage à l'autre : `EXTRA='iop_fil=0\n'`. La mémoire du jeu diffère toujours, même entre deux passages du même programme.

**Les petits écarts d'images entre deux passages du même programme** au simulateur (toit-b, nanto-a) viennent des modèles gardés pour le GPU : chaque moitié a les siens, et un objet qui change de moitié est
redessiné une fois par le processeur, à 1/16 de pixel près. Avec `immeubles=0` des deux côtés (`IMM=0 sim/verif/move74.sh`), aucune différence.

**Sans effet, mesuré** : pages mémoire et TLB, autre répartition des fils sur les cœurs, code rangé autrement ou `-Os`.

**Coût de la ville dans toit-b** (profil, ms sur les deux fils de géométrie, avec / sans la ville) : programmes VU1 au processeur 30,9 / 14,5 ; DMA et VIF 15,9 / 6,3 ; GIF et bandes 10,6 / 3,4 ;
modèles pour le GPU 10,4 / 1,9 ; textures 4,2 / 0,9. Deux programmes n'apparaissent qu'avec elle : `0308_2b867260` (116 × 28 µs par image) et `0288_5a0258a7` (77 × 24 µs).

**Impasses** : compteurs matériels (ScePerf) refusés sur une console du commerce ; gcc ne sait pas séparer le chaud du froid à l'intérieur d'une fonction sur ARM Thumb ;
le jeu trie des objets transparents avec un champ jamais rempli (nanto-a, toit-a) : deux versions peuvent y différer sans erreur.

**Nouveaux outils** (`sim/verif/`, dossier de travail `sim/verif/travail/` ou `TRAVAIL=`) : `cmp62.sh` (images avant/après sur le Mac), `pc.sh` (simulateur et
caches), `ch.sh` avec `SM2_CHAINS=6000` (en plus, la pile des appels : `py/tree45.py … all`), `pv.sh` avec `SM2_L2PRIVATE=1` (un L2 par fil), `py/thr62.py` (un fil par
fonction), `py/lines62.py` (par ligne de source), `py/l2who.py` (qui remplit le L2), `py/miss62.py`, `py/util62.py`, `why/` (copie du rendu qui dit pourquoi chaque conversion a lieu).

**Comment le jeu envoie ses images** (relevé dans le code, 2026-12-26). `51932C` construit la liste N et la termine par `519FBC` (nœuds `517A3C` « liste finie » puis `519AC4` « compteurs »). Puis `504984` →
`50476C` : à `504774`, appel de `5177EC`, qui attend la fin de la liste N−1 (drapeau `0x612308`) ; ensuite l'échange d'affichage fait par le vblank (`504898` → `5047BC`, `[61AD1C]`) ; enfin le canal DMA1 est lancé
pour N (`519A38`–`519A80`). La logique et la construction de N+1 viennent après. Mémoire des listes : nœuds `[61AD94]`/`[61AD90]` (deux zones en alternance), tampons VU `612244`–`50`, anneau `6122E4`–`F8`.

**Liste en réserve** (`g_hostQueue`, option `reserve=0|1|2`, `Ee_SubSystem.cpp`) : le jeu attendait la fin de la géométrie de N−1 avant de lancer N, 5 à 14 % du temps dans les scènes lourdes. Maintenant, s'il attend,
on lui dit tout de suite que N−1 est finie (`TellListEarly`), et le lancement de N est gardé (`KeepForNextList`) jusqu'à la vraie fin. Il peut donc construire une image d'avance, jamais deux. Conditions :
rien que des nœuds connus dans la liste, et la mémoire de l'image d'après pas encore entamée. Avant de reprendre cette mémoire, le jeu attend la vraie fin : `ee_list_end`, placé par `ee2c.py` (`HOOKS`) à chaque
lecture de `0x61AD90` et à l'entrée de `5177EC` et `51932C`. `reserve=2` attend comme avant, avec les mêmes temps émulés que 1 : c'est pour comparer. Interface version 4 (`EE_NATIVE_VERSION`).

**Contrôle de la mémoire** (`SM2_HAZARD=1`, Mac) : la mémoire que lit une liste est comparée entre le moment où le jeu la croit finie et sa vraie fin. Six scènes, listes toujours tenues jusqu'au dernier moment
(`SM2_SLOW=60`) : 1 400 listes, 0 octet changé sous une liste sans que la suivante ne le lise aussi (la vraie PS2 a la même course sur ces données). La mémoire d'une liste n'est reprise qu'aux trois quarts de l'image suivante.

**Piège** : la dernière interruption du VIF (compteurs) peut tomber sur le tout dernier mot de la liste ; il reste alors une fonction « à appeler » et le VIF arrêté, sans que rien soit faux. `FinishVif1` l'accepte
(`isLastLeft`) si c'est `519AC4`, et libère le VIF. **Autre piège** : sur le Mac, des attentes d'une seconde en mode jeu viennent du JIT du VU1 qui compile au début de l'essai. Sur la Vita ces programmes sont prêts.
Ne pas mesurer la vitesse sur le Mac.

**Une image de retard, depuis toujours** (g82, `CGSHandler::Flip`, `CGSH_Gxm::FlipImpl`). Au début d'une liste, le jeu a déjà changé la place affichée : `ShowImage` devait montrer l'image qui vient d'être finie.
Mais `Flip` ne faisait rien si aucun registre n'avait été écrit depuis le dernier (et le vblank de fin de liste venait d'en faire un), et `FlipImpl` refusait une place où rien n'avait été dessiné depuis la dernière
image montrée. L'image N n'apparaissait donc qu'à la fin de N+1, 45 à 50 ms trop tard. Avec la liste en réserve, passer d'un ordre à l'autre en perdait (443 montrées pour 461 listes). Maintenant `Flip` compte un
changement de place comme une nouveauté, et chaque cible sait si elle a été montrée (`isNews`). Mêmes images dans le même ordre (huit scènes, menus et vidéos), une par liste. Outils : `HostEvent` autour des flips,
script « events:n » de `maccheck`.

**Tests de visibilité du VU0** (`eerecomp/vu0_fast.h`, sur la console seulement) : ces trois programmes (`0000`, `0800`, `08b0`) ne rendent au jeu que des signes (`vi15`, `vi1`, `vi1` et `vi5`). Ils sont faits en NEON avec
une borne d'erreur (2⁻¹⁹ de la somme des valeurs absolues) ; un signe trop près de zéro est refait par le programme exact. 30 millions de cas : 0 faux, 1 à 2 % refaits (cas construits pour être difficiles).
Contrôle sur ARM : `-DEE_VU0_COMPARE`. `vu0.c` se refait avec `python3 -I vu0gen.py <micromem0>` (fichier `micromem0` d'un état).

**Puce graphique : lecture directe des textures** (g84, `gs_shaders.h`, `GSH_Gxm.cpp`). Sur les toits elle travaillait 43 ms sur 45 : le halo du jeu (écran réduit de 512 à 256, quatre passes de 4 lectures, puis posé sur
l'écran : 1,4 M pixels). Un shader qui calcule ses coordonnées fait des lectures « dépendantes », lentes. Maintenant Q est la **quatrième** composante (le brouillard la troisième) et le shader fait `tex2Dproj(tex, v.xyw)` : la
division est faite par le matériel et la lecture lancée d'avance. `v.xyz` ne marche pas, il est compilé en lecture dépendante. Les limites de région égales aux bords de la texture passent à l'unité de texture (une cible est déclarée
à la hauteur de la texture, `sceGxmTextureSetHeight`). Toit : 43 → 34 ms ; −20 % en moyenne. Le temps d'une image ne bouge pas (il est limité par le processeur), mais la console a de la marge pour des options.
Mac : 934 images, 0 différente. Console, mêmes images dans les deux versions (`IMAGES`) : 95 à 98,7 % des pixels identiques, 0,17 % au plus à 3 niveaux ou davantage.

**Outils de cette étape** : ligne `[GPU]` du journal (part de chaque passe) ; `SM2_PIXELS=1` (Mac : pixels par scène et par shader) ; `IMAGES="60 120" ./banc.sh run …` (photo de la énième image : avec `FIXED` et `reserve=0`, la même
dans deux versions), à comparer avec `py/pngdiff.py`. Les lignes `[GAME]` du journal attribuent mal le temps du jeu : croire `py/tree45.py` (pile des appels).

**toit3 contre toit0** (`bat37.sh … modes`) : 0 à 6 images y diffèrent au hasard, dans toutes les versions depuis g64. C'est l'arrondi de la puce graphique contre celui du processeur, selon le moment où un modèle commence à être gardé :
le plus souvent 1 niveau sur 255 sur 44 à 80 pixels. Rien à corriger.

**Puce son/disque vraiment à part** (g86, `iop_fil=3`, `PS2VM.cpp`). Même sur son fil, elle coûtait 11 % du fil principal (5 ms par image) : il l'attendait à chaque début et fin de vblank, et à chaque pas où le jeu n'avait rien à
faire (jusqu'à 3 000 fois par seconde). Maintenant les vblanks passent par sa file (`IOP_VBLANK`, `IOP_VBLANK_END`), et le jeu inoccupé ne l'attend que dans les 10 ms (`IOP_TALK_TICKS`) qui suivent une demande qu'il lui a faite.
Compteurs : `[STAT] sound and disc: … by the EE's (steps): asked, blanks, nothing to do`. Fil principal : −2 à −2,5 ms par image, mais +3 ms sur le cœur du dessin, qui devenait le plus chargé. D'où la suite :
- `SyncSpu` ne fait plus rien quand rien n'est en cours de mixage (`m_spuSettled`) ; avant, chaque lecture d'un registre du son passait par là ;
- le son est mixé par le fil de la puce (`son_fil=2`) : les deux fils étaient sur le même cœur, et l'un attendait l'autre en tournant à vide. −1,4 ms par image en moyenne, gagnant dans les quatre scènes ;
- mettre cette puce ailleurs (`iop_coeur=3`, `10`, priorités `iop_prio`, `spu_prio`) est plus lent partout : 47 → 50 à 55 ms.
Contrôles : retards au hasard jusqu'à 3 ms (`SM2_IOP_LATE`), 0 image et 0 échantillon de différence ; contre l'ancien mode, même volume, voix décalées de quelques ms ; pizza 6/6, Connors jusqu'au bout, sauvegarde puis relecture.

**Conversions en 4 bits** (g89, `ConvertSprite`). Le jeu convertit aussi des textures de 4 bits par tuiles de 8 × 8, et elles passaient par la boucle générale, pixel par pixel : 3,4 ms par image dans nanto-e, autant dans livraison-d,
rien dans d'autres scènes. Même chemin rapide que pour les 8 bits. 298 images sur le Mac, 0 différente. **Leçon** : le simulateur n'avait montré que des scènes sans ces tuiles ; le profil de la console les a montrées tout de suite.
`py/inst88.py` donne les instructions et les lignes d'une fonction où tombent les échantillons, `py/thr88.py` un fil du simulateur par fonction.

**Tests rapides du VU0, contrôle sur ARM** : fait dans le simulateur sur quatre scènes, 0 faux. Le drapeau `-DEE_VU0_COMPARE` n'arrivait pas à `vu0.c` (corrigé dans `vpk.sh`) : si aucune ligne `[VU0]` n'apparaît, rien n'a été comparé.

**Écritures de registres du GS** (g92) : `g_writeKinds` range d'avance chaque registre (à garder, nouvel état, PRIM, autre) ; 833 images, 0 différente.

**Façades envoyées ensemble** (g95, `facades=1`, `vu_quad_kick` dans `vu1_native.cpp`). Le programme `0000a` fabrique un immeuble à partir de quelques paramètres : ~22 rectangles, un paquet chacun, et le même réglage de texture
répété entre deux groupes. C'était plus de la moitié des bandes d'une image. Les réglages identiques sont laissés de côté et les rectangles partent ensemble (`CGIF::WriteQuads`, `GPU_STRIP::fan == 2` : éventails de 4 sommets) : mêmes triangles,
même ordre, 7 paquets par immeuble au lieu de 27 à 45. Simulateur, `immeubles=0` : 308 images, 0 différente. Console, quatre scènes : dessin −1,5 ms, géométrie −0,8 et −0,7, image 47,3 → 46,5 ms, gagnant partout.
**Leçon** : la première comparaison (« 0 différente ») ne prouvait rien, le code n'était pas actif : `vpk.sh` ne refait pas `obj-host/vu_*.o` quand seules ses options changent (`rm` le fichier). Toujours vérifier au journal que le nouveau chemin sert.
La ligne `[STAT] vu1 packets` dit quels programmes envoient le plus de paquets.

**0.45 livrée le 2026-12-26** (g95, `ux0:/sm2vita-0.45.vpk`). Batteries : 0 erreur. Longue partie sur la console (`long95`, 17 min, de nanto-a) : 0 erreur, **22,3 images/s en moyenne**, la moitié des images en moins de 41 ms (le jeu n'en fait jamais
plus de 25 par seconde), 5 % les plus lentes à 13,5, 1 % à 10,9. La 0.44 : 15,4 et 7,0. Tour des 24 scènes (`vita-bench/tours.sh t82 t90`, g82 → g90) : 44,2 → 43,9 ms, fil principal 39,7 → 38,3.
`TransferContent`, `ConvertRun`, `Flush` : profil du fil de dessin plat, rien au-dessus de 4 ms.

**Images lentes** (à suivre). Sur 36 images de plus de 100 ms, 19 ont une moitié de la géométrie à ~105 ms et l'autre à ~45, et des modèles nouveaux ; les autres viennent surtout du fil de dessin (110 ms et plus). Aucun fil n'est arrêté longtemps par le système
(`py/frozen95.py` ; `vif2` perd 11 % par coupures de 2 à 5 ms). `[PARTS]` décrit depuis g96 la liste la plus longue de chaque tranche de 5 s, et ce qui y dépasse le temps prévu. `[STAT]` : `lent=n` règle ce qu'est une image lente.
Le second fil passe 3 à 8 ms par image à rejoindre son départ (`py/scan93.py`) : `SkipKnownPiece` 1,1, comparaisons 0,6, le reste réparti.

### Vers la 0.46 : la coupe choisie d'après la nouvelle liste (2026-12-26, builds g97 à g99)

**Idée** : avant de couper, parcourir seulement les étiquettes DMA de la nouvelle liste (environ 1 000 à 1 200 blocs,
`upstream/Play-vita/Source/ee/ListWalk.h`, `ChooseWalkPlace` et `LearnWalk` dans `Ee_SubSystem.cpp`). La durée de chaque bloc, et
les groupes et objets qui y commencent, sont appris d'une liste à l'autre. Option `coupe=0|1` (1 par défaut, 0 = d'après la liste
d'avant), `alterner=6` pour alterner les deux. Le parcours coûte 0,35 à 0,8 ms sur la console (`ms to look at the list before`).

**Fiches** : un bloc rangé ailleurs est reconnu par (adresse, taille) ; un bloc dans la chaîne elle-même (83 % des débuts de partie)
par (bloc d'avant, taille). Par la taille seule, la moyenne rejouée passe de 42,8 à 43,3 ms.

**Erreur corrigée** (g98 → g99) : un bloc présent n fois dans une liste recevait n fois la correction, multipliée ; le total prévu
partait à 105 ms, voire 4 124, pour 40 réels. On apprend maintenant la moyenne sur la liste, à la fin (`LearnAll`).

**Rejoué hors ligne** (`sim/verif/py/emul98.py`, 3 scènes, 1 400 listes, sans le coût du parcours ; fin de la liste en ms,
moyenne / 95 % / 99 %) : avant 45,0 / 69,3 / 81,2 ; g98 44,1 / 65,7 / 77,0 ; g99 42,8 / 63,4 / 73,5 ; coupe parfaite 41,8 / 61,9 / 73,1.

**Vérifié dans le simulateur** : 422 images de 3 scènes, 0 différence avec la 0.45, 0 mauvais départ ; batteries `modes` et `cold` sans erreur.
**Pas encore mesuré sur la console** : g99 n'y a jamais tourné (console absente du réseau depuis 20 h environ). g98 y a tourné, sans gain net.

**Pièges de cette étape** :
- `move74.sh` avec un nom de scène faux (`livraison-b` au lieu de `mv-livraison-b`) partait d'un démarrage à froid et annonçait « 0 differ » ;
  il s'arrête maintenant. Toujours regarder `two halves` dans le journal.
- au banc fixe, comparer d'abord `check` et le nombre d'images : livraison-b et nanto-f ont divergé (458 contre 487 images), ce n'est pas le même travail.
- un écart entre les moitiés peut venir d'un seul objet trop long (`longest part`), que rien ne peut couper.

Outils : `walk97.py`, `emul98.py`, `drift98.py` (numéros de groupe d'un parcours), `whole99.py` (ce qui ne se coupe pas), `bias98.py` (prévu et réel).

### Les passants : coupe à chaque passant, boucle à la main (2026-12-26, builds g101 et g102)

- `StartsObject` (`Vif1.cpp`) : un passant commence à MSCAL 13B8 (`PEOPLE_START`). La liste peut être coupée là, plus seulement aux objets MSCAL 0.
- `ps2/vu/loop1b48.h` : la boucle principale (1B48 à 1C78) des programmes `17a0_4f459d70` et `1720_2c72fdef`, deux sommets à la fois en
  NEON : ~112 instructions par sommet au lieu de ~145. `vu1gen.py` l'insère dans les programmes traduits (`LOOP1B48_HERE`, `LOOP1B48_OFF`
  pour l'enlever). Vérifiée par `ps2/vu/peoplecheck.c` : 63 004 tours réels, 0 différence.

### Le plantage du 2026-12-26 : un bloc de texture libéré trop tôt (corrigé dans g103)

**Symptôme** : deux plantages de g101 sur la console (`psp2core-1798317346`, `psp2core-1798318588`), thread du GS, pointeur absurde dans un
tampon de commandes. **La 0.45 a le même défaut** (il date de la liste en réserve, g82) ; il est rare, il dépend du moment.

**Lecture du vidage** (`sim/verif/py/dec.py`) : après des envois de textures normaux, le GIF lit un bloc dont l'en-tête dit 361h (864 octets), qui
commence par `01BFA978 00697E7C`, puis la suite intacte d'une chaîne d'envoi (TRXREG, TRXDIR, REF, RET). Or l'état de l'allocateur
du jeu (dlmalloc) est en `697D20` : `697E7C` est une de ses listes de blocs libres, et ces deux mots sont le chaînage écrit par `free`.
Pris pour une étiquette DMA, ils font envoyer au GS des centaines de Ko de n'importe quoi.

**Cause** : la liste en réserve annonce au jeu la fin d'une liste avant sa vraie fin. Le jeu peut alors libérer une texture qu'elle lit encore.
Les crochets `ee_list_end` ne protégeaient que la mémoire des listes elles-mêmes.

**Correction** :
- crochet dans `free` (`410EB4`, posé en `410ECC` par `ee2c.py`) → `ee_list_free` → `CSubSystem::FreeToldMemory` : si le bloc est lu par la
  liste annoncée (`ListMemory.h`, parcours de la chaîne et des fonctions `SEND_TEXTURES`), le jeu attend sa vraie fin ;
- même chose avant ce que le disque écrit (`HostIopWrites` dans `SIF.cpp` → `WriteToldMemory`) ;
- filet : un numéro de registre au-dessus de LABEL (62h) venu des données du jeu n'atteint plus nos commandes internes (78h à 7Dh, `GIF.cpp`).

**Filtres, pour que ce soit gratuit** : le tas est un bloc de 21,8 Mo jamais libéré (`794830`, la ville) puis des petits blocs ; dans ceux-ci les
listes ne lisent que les textures, qui commencent par `10000005` (8 listes relevées, 0 exception). Le disque écrit la ville au-dessus de
`700000` ; dessous, ce sont deux tampons du son, à chaque image.

**Vérifié** : suivi de la mémoire égal à celui de `SM2_HAZARD` (0 morceau en trop, 0 manquant) ; cas provoqué exprès 688 fois
(`SM2_HAZARD_FREE=1`), 0 erreur ; simulateur 295 images, 0 différence. Le cas réel n'a pas été revu sur le Mac : les textures y sont libérées
16 listes ou plus après leur dernière lecture, le disque réécrit une zone plus de 7 listes après.

**Sur la console** : le cas réel arrive vite (`textures freed meanwhile 3 (1 still read)` en 20 s sur devant-a, ligne `[STAT] list in reserve`) ;
le plantage demandait en plus que la lecture n'ait pas encore eu lieu.

**Second plantage, à moi** (g102, g103, `loop1b48`) : `vld1.32 {..}, [r3 :128]` sur des constantes rangées dans la pile, alignée sur 8 seulement.
La console s'arrête (0x30004), **le simulateur ne le voit pas**. Corrigé en `:64` (g104). Contrôle à passer après tout code NEON à la main :
`python3 -I sim/verif/py/align.py <ancien.elf> <nouveau.elf>` (accès `:128` en plus, ou sur la pile).

**Attention aux comparaisons** : attendre à un `free` décale le temps du jeu, la scène diverge (devant-a : check 59D27835 au lieu de 59C8ABDA, trois fois
moins de passants). Ne comparer qu'entre versions ayant toutes deux la protection.

**`gr-1130` au simulateur** : une image sur ~100 diffère (95 466 pixels, 342 visibles) : le reflet animé d'une vitrine, dont la palette (`E9E780`) est
changée par le jeu pendant que la liste annoncée est lue. Un cran d'avance sur le reflet, rien d'autre.

Outils : `sim/verif/haz102.sh` (Mac, `SM2_HAZARD=1`), `py/texblocks.py` (blocs de textures d'un état), `py/heapread.py` (ce que les listes lisent du
tas, `SM2_HAZARD_DUMP=préfixe`). Interface du code natif : version 5 (`ee_native.h`, **une copie dans chaque arbre Play!**) ; `libcheck.dylib` refaite.

### 0.46 livrée (2026-12-26, build g104)

`a-installer/sm2vita.vpk`, sha1 b6989a4a…, aussi sur la console en
`ux0:/sm2vita-0.46.vpk`. Partie de 17 min sans joueur (`long104`) : entière,
0 erreur, 20,2 images/s, 1 % à 11,1, 5 % à 13,1, 17 images de plus de 100 ms.
Tournée des 24 scènes (`t104`, `vita-bench/tour.sh`) : 43,6 ms par image en
moyenne, emu 38,4, vif1 36,4, vif2 28,4, gs 26,7.

Images lentes : quand un quartier arrive, une moitié de la géométrie prend
~106 ms et l'autre ~42. 100 à 350 morceaux nouveaux coûtent 40 à 100 ms ;
coût par quadword au premier passage 1,09 µs, au deuxième 1,47 (enregistrement
du modèle), puis 0,74, 0,63, 0,53.

### Les passants par le GPU (g105)

Programme de GPU `gs_people_vs` : les sommets suivent leurs os (`src/vu1_people.cpp`),
option `passants=0|1`. Contrôle sur Mac `vu/peoplegpu.sh` : 135 morceaux sur
135, 0 triangle faux. Tournée `t105` contre `t104` : **43,6 → 42,2 ms** par
image, vif1 36,4 → 34,7, vif2 28,4 → 26,7, 1 % 14,0 → 14,3, 0 erreur.

### La coupe retrouvée par sa position (g106)

La place de la coupe est désignée par le rang du bloc dans la liste
(`PLACE::tags`) et non plus par un numéro de groupe et d'objet : avec un bloc
jamais vu avant elle, le numéro tombait ailleurs. Rejeu hors ligne
(`sim/verif/py/emul106.py`, listes d'une traversée de la ville `arr106`) : la
coupe est à 0,5 ms de la coupe parfaite (42,8 contre 42,3), et prévoir le coût
d'un bloc d'après son âge n'apporte rien. **Piste close.**

### Les immeubles « à paramètres » par le GPU (g107)

Le programme VU1 `0000a` fabrique un immeuble à partir d'une trentaine de
nombres (centre, deux axes, hauteur, découpe des murs), les mêmes à chaque
image. `src/vu1_building.cpp` : les quatre faces sont faites une fois, gardées
sous la clé de ces nombres (pas de leur adresse : ils sont écrits dans la liste
à chaque image), puis seules les faces visibles et les constantes partent au
GPU (`GS_BUILDING_VS`, `GS_MIRROR_VS` pour les vitres qui reflètent le ciel).
Option `murs=0|1`. Restent au programme : les immeubles qui passent derrière la
caméra ou très larges à l'écran (~5 %).

Contrôle sur Mac `vu/buildinggpu.sh` (enregistrements SM2_PIECES) : 662
immeubles, 16 262 faces, aucune manquante, aucune de trop hors celles qui sont
hors de l'écran, couleurs identiques, places à 1/16 de pixel près.

Sur la console (g107, travail fixe) : programme `0000a` 27 % → 5 % d'un cœur
dans nanto-b, soit −1,6 ms sur chaque moitié de la géométrie, mais seulement
−0,3 ms par image : le fil principal (42 ms) et le cœur du dessin (41,5 ms)
sont devenus aussi longs que la géométrie. **Alléger une seule étape ne suffit
plus.**

### Les saccades : des fichiers lus en plein jeu (g108, 2026-12-27)

Les images de plus de 100 ms avaient `gs` à 110-130 ms pour un nombre d'ordres
ordinaire. Profil du fil de dessin avec sa pile (`PROFILE=3`, `py/window107.py`,
`py/stuck108.py`) : il dormait 60 à 120 ms dans `fopen`, appelé par
`LoadShader` : chaque programme de pixels était lu sur la carte la première
fois qu'il servait. Maintenant les 364 programmes sont dans un seul fichier
(`shaders.bin`, 238 Ko, `shacc/pack.py`), lu au démarrage. Le VPK passe de 370
fichiers à 9.

Six scènes, travail fixe, 1 % / 5 % les plus lents en images/s :

| scène | avant | après |
|---|---|---|
| livraison-a | 11,7 / 16,3 | 13,9 / 17,9 |
| livraison-b | 9,8 / 13,8 | 12,8 / 15,4 |
| livraison-c | 12,9 / 16,9 | 16,9 / 18,5 |
| livraison-f | 13,6 / 17,6 | 16,2 / 18,7 |
| nanto-b | 11,6 / 13,9 | 14,5 / 15,7 |
| nanto-d | 11,3 / 13,4 | 12,9 / 15,0 |

Plus aucune image au-dessus de 100 ms dans ces six scènes (8 avant).

Le profileur demande un `eboot` « safe » : `tools/vitasdk/bin/vita-make-fself
-c -s sm2vita.velf <sortie>` ; sans lui, 0 échantillon et `errors 113735`.
`PROFILE=n` garde maintenant la pile du fil n − 1 (1 emu, 2 vif1, 3 gs, 4 vif2).

**Deuxième cause : du code compilé en plein jeu.** ~150 petits blocs du jeu que
la traduction laisse au compilateur à la volée : ~6 ms chacun, 10 d'un coup =
60 ms. Le programme note ceux qui manquent (`blocs-neufs.bin`, à côté du
journal) ; `blocs/merge.py` les ajoute à `blocs/blocs.bin` (type 3 : EE, avec
`GetCacheExtra() << 4`), et `jit.bin` les contient compilés.

**Troisième cause : la réserve de modèles qui se vidait d'un coup** (g110). J'ai
d'abord cru à un quartier qui arrive (blocs neufs, 2,1 puis 2,7 fois leur coût
habituel : `CListWalk` compte depuis g109 l'âge des blocs, `ages=0|1`, et les
lignes `[CUT]` du journal donnent le prévu et le réel des listes de plus de
75 ms). Le journal a montré autre chose : 47 et 114 ms pour 47 et 48 prévus,
avec 35 blocs neufs seulement, aux moments exacts de « stores emptied »
(~45 fois en 700 s). Pleine, la réserve rendait ses 48 zones et des centaines
de modèles étaient refaits dans la même image. Maintenant elle ne rend qu'une
zone de 64 Ko à la fois, la moins utile (sommets dessinés dans les deux
dernières listes, puis la plus ancienne) ; chaque zone a son numéro, gardé dans
`model.store` (et `PART::store` pour les sols en plusieurs morceaux) ; 64 zones
par unité au lieu de 48. `[CUT]` : 28 listes trop longues en 700 s → 1, au
chargement. Essai de fatigue : `immeubles=3` (2 zones seulement).

### Le fil principal était endormi en plein travail (g111-g113, 2026-12-27)

« wait time » : 16 % du fil principal, soit ~8 ms par image, alors qu'il est
l'étape la plus longue. La ligne « waited for the time at » (`HostTimeWaits`,
`PS2VM.cpp`) dit à quel endroit du jeu : partout dans sa logique, pas dans une
attente. Avec `horloge=8` le jeu reçoit 1/8 des cycles de la PS2 par vblank ;
`UseSpareTime` lui en donnait au plus autant en plus (`bonus=1`), puis
attendait l'heure. Le code étant devenu assez rapide pour tout consommer, ce
plafond le freinait. `bonus=7` (défaut) : jusqu'aux cycles de la vraie console.
Et plus de sommeil de moins de 0,4 ms au milieu d'un calcul (`SPARE_SLICE`,
l'échéance suivante rattrape).

En alternance dans la même partie (`alterner=7`) : 17,6 → 19,0 images/s. Même
parcours de 240 s, `bonus=8` seul : 23,0 images/s, 1 % 15,1, 5 % 16,6, une
image sur deux sous 41 ms (le jeu n'en fait pas plus de 25/s), 1 image de plus
de 75 ms. Le banc à travail fixe n'a pas de limiteur : il ne voit pas ce gain.

Logique du jeu, sur le Mac au rythme de la console (`SM2_LIMIT=1 SM2_EARLY=2
SM2_SPARE=7 SM2_EE_NS=5|10|14 SM2_SLOW=…`) : pizza 4/4, Dr Connors jusqu'à la
scène avec Peter.

Tour des 24 scènes (`t112` contre `t105`, travail fixe) : 42,2 → 41,1 ms, 1 %
14,3 → 16,1, 5 % 17,0 → 18,3, 0 erreur.

**Place sur le disque du Mac** : `move74.sh` ne supprimait pas ses images brutes
(`$z[on]` est un indice en zsh ; corrigé en `${z}[on]`) : 45 Go. Ménage fait
le 2026-12-27 à la demande de l'utilisateur (~100 Go) : images brutes, sorties
de `sim/` et `maccheck/` (`v-*`, `w-*`, …), versions compilées sauf 0.44, g95
(0.45), g104 (0.46), g109, g112, g113 (0.47), `split80/`, `obj-ee-{g1,g79,Os,dbg}`.
Gardés : états `st-*`, références `good-*`/`ref-*`, `sim/train-*`, `vita-bench/`.

### 0.47 livrée (2026-12-27, build g113)

17 min sur la console (`long113`) : 22,2 images/s (0.46 : 20,2), 1 % 13,4 (11,1),
5 % 15,2 (13,1), 1 image de plus de 100 ms (17), 0 erreur, aucun vidage.

### Scènes chargées et régularité (g114-g125, 2026-12-27, version 0.48)

Demande de l'utilisateur : un rythme **stable**, surtout quand la scène est
chargée (« jusqu'à 15 fps »). Trois causes, trouvées dans cet ordre.

**1. Le cœur 3 partagé avec le système.** Le second fil de la géométrie passait
80 % du temps dans son code mais ne recevait que 37 ms de processeur sur 47 :
des fils du système, de priorité 40 à 4F, lui en prenaient un cinquième
(priorités 80, 70, 60, 50 : aucun effet ; 40 : tout). Il passe à la priorité 40
(`vif2_prio=40` par défaut, en hexadécimal ; le fil de la manette aussi). Même
travail : toit-f 46,3 → 44,6 ms, son moment lourd 53,9 → 51,3 ms (vif1 53,5 →
48,4), livraison-b 48,7 → 47,5, nanto-b 49,6 → 48,1. `iop_coeur=13` n'apporte
rien, `iop_coeur=3` est catastrophique (81 ms).

**2. Le trajet du second fil jusqu'à son départ** (3 à 10 ms) : ce n'est ni son
réveil (0,2-0,3 ms) ni sa préparation, mais les morceaux relus. La table des
morceaux connus n'avait qu'une place par case : 500 morceaux sur 1000 étaient à
relire. Deux places, les morceaux de passage ne chassent plus ceux qui reviennent,
et tout morceau est décrit dès la première fois (`morceaux=2` ; 1 = avant) :
9,6 → 7,5 ms. Un groupe sauté se compare à la cible par sa position dans la
liste (`IsBefore`), comme dans `OnTwinGroup` : par son numéro, 9 départs ratés en
5 s. Essayé sans gain : demander la mémoire du morceau suivant à l'avance.
`py/scan93.py` perdait la plupart des échantillons (marque dans `lr`) : elle est
maintenant dans l'adresse. Ligne `[STAT] pieces gone through` : pourquoi.

**3. Le mouvement et l'écran n'allaient pas au même pas.** Le jeu avance d'un
nombre entier de blancs verticaux PAL (40 ou 60 ms), l'écran montre une image 2, 3
ou 4 rafraîchissements de 16,7 ms, sans rapport : écart moyen 11,5 ms pour une image
de 46 ms, durée différente de la précédente pour 60 % des images. Cela se voit comme
des saccades même quand la vitesse est bonne.
`ee/HostPace.h` (dans les deux arbres) : juste avant que la boucle principale prenne
le temps écoulé (crochet `ee_main_step` à 43235C, `HOOKS` de `ee2c.py`, interface
version 6), l'heure de l'image d'avant ([[608688]+80]) est changée pour que le
pas soit un nombre entier de rafraîchissements, le même le plus longtemps
possible ; le reste est gardé pour les pas suivants, le jeu ne va donc ni plus
vite ni plus lentement. L'image est ensuite tenue à l'écran exactement ce
temps (`HoldImage`, `gxm_core.cpp`, 2 rafraîchissements d'attente au plus).
Option `pas=` : 1 (défaut), 0 (pas du jeu, comme avant), 3 (20 images/s au
plus, toutes de 3 rafraîchissements : l'intervalle du jeu lui-même, [60AD20],
passe de 2 à 3 blancs quand il est en avance).

| essai libre, 60 s | images/s | écart rms | durée changée | écart > 12 ms |
|---|---|---|---|---|
| toit-f, pas=0 / 1 | 21,6 / 24,9 | 11,5 / 2,7 ms | 59 / 29 % | 21 / 2 % |
| livraison-b, pas=0 / 1 / 3 | 20,0 / 23,4 / 19,6 | 10,7 / 4,0 / 5,1 ms | 48 / 48 / 15 % | 19 / 5 / 8 % |

Les images/s ne se comparent pas entre elles : le héros ne passe pas au même endroit
d'un pas à l'autre. Mesure : `PACE=1 ./banc.sh run …` puis `py/pace119.py`
(`pas.bin` : image demandée, donnée, vue) ; `py/pacesim121.py` essaie un autre
réglage sur des temps enregistrés. Travail fixe (`FIXED`) : `pas=0`.

Contrôles : `SM2_SCANCHECK=1` 0 faux sur 513 000 morceaux ; images de cinq scènes
contre g113 (`pas=0`) : 15 points visibles au plus ; `SM2_PACE=1` sur le Mac :
pizza 5/5, Dr Connors jusqu'à la scène avec Peter ; démarrages à froid 0 erreur.

**0.48 livrée** (build g125, 17 min sur la console, `long125`, même parcours que `long113`) :

| | 0.47 | 0.48 |
|---|---|---|
| images/s | 22,2 | 23,0 |
| 1 % / 5 % les plus lentes | 13,4 / 15,2 | 14,6 / 16,4 |
| tranches de 5 s sous 18 / à 24 et plus (sur 200) | 9 / 59 | 2 / 98 |
| la plus lente | 16,4 | 17,8 |
| écart mouvement/écran (rms) | ~11 ms | 4,0 ms |

0 erreur, 0 départ raté, aucun nouveau vidage. Étape la plus longue : fil principal
64 %, dessin 30 %, GPU 4 %, géométrie 0 % : elle ne limite plus. La suite
est donc le fil principal et le fil du dessin dans les scènes chargées.
### Le fil du dessin allégé (g126-g136, 2026-12-27, version 0.49)

Tournée t125 (la 0.48, 24 scènes, 0 erreur) : 41,0 ms par image en moyenne (t105 : 42,2), 1 % les plus lentes à 16,7 images/s
(14,3), 5 % à 19,0 (17,0). Dans les scènes chargées, trois fils sont pleins à la fois ; on allège donc le fil du dessin et ce
que le cœur 1 porte en plus.

- **Le fil de surveillance** (journal) regardait 1000 fois par seconde : 1,1 ms par image du cœur 1. Il regarde toutes les 5 ms
  (`guet=n` µs) : 0,36 ms. Pas plus long : à 20 ms, les petits temps du GPU ne sont plus comptés dans le journal.
- **Le son** (`CSampleReader::GetSamples`, les deux arbres Play!) : interpolation en NEON, quatre à la fois ; 13,6 millions
  d'échantillons identiques, le fil « iop » passe de 8,5 à 8,2 ms.
- **Les listes de triangles des modèles gardés** (`FindIndexList`) : une liste est nommée par ses bits et reste dans la mémoire du
  GPU à partir de la deuxième fois (6 zones de 512 Ko, reprises en tournant). Sur la console, 66 500 retrouvées pour 800
  nouvelles en 5 s. Avant, chaque liste était réécrite à chaque image. `listes_tri=0` : comme avant.
- **L'état du dernier dessin** (`LAST_DRAW`, 64 places) : ce que donnent les registres (programme, masque, profondeur) est
  retrouvé au lieu d'être recalculé. `memoire=0` : comme avant.
- **Les palettes** gardent leur place dans la mémoire du GPU toute leur vie (4096 de 16 couleurs, 1280 de 256) : 15 à 190
  envoyées en 5 s au lieu de toutes à chaque image.
- `TransferContent` par suites de blocs ; `IsSame` en NEON.
- **À retenir** : la mémoire partagée avec le GPU n'a pas de cache. Écrire 8 triangles d'un coup quand il en faut 5 coûte plus que
  le calcul gagné (g128 : +1,4 à +1,9 ms). On prépare en mémoire ordinaire et on copie juste ce qu'il faut (g129).
- Le profil annonce toujours plus que ce que la console rend. On mesure chaque étape.

Banc à travail égal, ms par image (0.48 → g129 → g130 → g132 → g133) : livraison-b 48,23 → 48,10 → 47,88 → 46,26 → 45,89 ;
nanto-b 46,00 → 45,50 → 45,55 → 44,59 → 44,43 ; toit-b 46,17 → 45,85 → 45,70 → 44,42 → 44,13. Fil du dessin : 34,8 → 32,9,
31,7 → 30,3, 31,8 → 30,2. Le fil principal ne bouge pas (41 à 43 ms) : c'est lui qui limite partout maintenant.

Pistes closes sur le fil principal (livraison-b, 38,6 ms de code du jeu sur 43) :
- copie d'octets `0058BB4C` (memcpy du jeu) groupée par `memmove` (g134-g135) : 43,2 contre 43,1 ms. Retirée. La console la
  faisait déjà en 0,6 ms, et ce sont surtout de petites copies ;
- instructions `pref` du jeu, que le traducteur ignore : 6 en tout, dans des fonctions qui pèsent 1,2 ms ensemble ;
- dessin des voitures au loin (`003AF740` → `003FFDBC` → `003FF220` → `0051F448`) : 4 % en moyenne, un cinquième du code dans les
  pires endroits de la longue partie (t = 404 à 429 s). C'est du code du jeu sans boucle à grouper : un calcul de boîte et un
  appel au moteur par voiture ;
- l'émulateur lui-même ne prend plus que 3 ms, en 40 petits morceaux ;
- **les bornes des nombres** (vmin/vmax, 8 % des instructions du code du jeu, `mix136.py`) : sans elles (`-DEE_NO_CLAMP`), le fil
  principal gagne 1,4 à 2,2 ms, l'image seulement 0,4 à 0,9, parce que la géométrie et le cœur 1 sont pleins aussi. Et elles
  servent : bibliothèque Mac qui les compte, 53 à 76 endroits par scène où une valeur est changée, des millions de fois en 80 s
  (des `FFFFFFFF` laissés dans les vecteurs). Sans elles toit-b se déroule autrement. Gardées.

Outils : `top125.py`, `hot125.py`, `part125.py`, `calls125.py`, `wait125.py` (instructions où le fil attend), `pref136.py`,
`mix136.py` (part de chaque sorte d'instruction dans le code du jeu).

Simulateur : dans devant-d, l'image 5 a deux formes possibles (37 659 pixels, très peu différents), selon qu'un modèle passe au GPU
une image plus tôt ou plus tard. La 0.48 donne les deux aussi : ce n'est pas un défaut nouveau.

**0.49 livrée** (build g136 = g133 + 2 blocs vus dans long125). Tournée t136, 24 scènes, 0 erreur : 39,8 ms par image en moyenne
(t125 : 41,0), toutes les scènes gagnent, les chargées 1,5 à 2,4 ms ; 1 % à 17,0 images/s, 5 % à 19,5. Fil du dessin 26,4 → 25,0,
cœur 1 35,1 → 33,1, fil principal 37,8 → 37,6. Longue partie de 17 min (`long136`) : 23,9 images/s (23,0), 1 % à 15,1 (14,6), 5 % à
17,6 (16,4), retard d'affichage 102 ms (119), 0 erreur, aucun nouveau vidage (le parcours n'est pas identique à la seconde près :
la tournée est la mesure sûre). Mac : pizza 5/5, mission du Dr Connors jusqu'au bout. Images du simulateur : au plus 763 pixels
très peu différents, comme la 0.48 avec elle-même.

Dans livraison-b, trois cœurs portent maintenant 39 à 43 ms chacun (fil principal, géométrie, dessin + son) : passer sous 40 ms
demande de les alléger tous les trois.

### Les à-coups : deux attentes inutiles (g137-g140, 2026-12-27, version 0.50)

Méthode : `lent=58` au banc (une ligne `[SLOW]` par image de plus de 58 ms) puis `slow110.py` ; et un profil où chaque tour de la
boucle principale est marqué (`banc/marques.bin`, `profile.cpp`), lu par **`spikes137.py <elf> <sym> <run> [ms] [n]`** : ce que le
fil principal fait *de plus* dans les images lentes que dans les autres, fonction par fonction. C'est l'outil qui manquait : les
profils moyens cachaient les deux causes (0,5 ms par image en moyenne, 10 à 29 ms quand elles frappent).

**1. Le disque** (9 des 28 images lentes de nanto-d, nanto-b, livraison-b). `CCdvdman::CdRead` lisait la carte au moment de la
demande (~14 ms pour 128 Ko) puis annonçait la fin 200 µs par secteur plus tard ; le fil principal attendait le fil « iop ». Maintenant la
lecture part en arrière-plan à la demande (`g_hostDiscSoon` → `CDiscStream::Soon`, `disc_stream.cpp` réécrit : 8 tampons, file
d'attente, un fil de lecture) et les données arrivent dans la mémoire de l'IOP à la fin de la lecture émulée, comme sur la vraie
console (`CopyRead`). Le moment de la fin ne change pas. `lecture=2` : comme avant ; `lecture=0` : aucune lecture d'avance.
Contrôles : Mac sans toucher aux commandes, 284 et 244 images identiques (`SM2_DISC_SOON=1`) ; console avec `reserve=0`, même somme de
contrôle du travail du jeu avec les deux façons dans trois scènes. Avec la réserve, cette somme varie d'une partie à l'autre (déjà
avant) : elle dépend de la vitesse réelle des fils. Ne la comparer strictement qu'avec `reserve=0`.

**2. L'anneau des listes de dessin** (`00519AE4`). Le jeu construit ses listes dans un anneau (`6122E4` base, `6122E8` taille, `6122F0`/`F4`
tour et place, `6122F8`/`FC` place de la dernière liste finie). Scène chargée : la liste en préparation et celle en cours n'y tiennent
plus ensemble, il tourne en rond en `519BF4` jusqu'à la fin de l'autre (drapeau `612308`), montre COP0 en main. 0 ms d'ordinaire, 10 à
29 ms d'un coup dans les images lentes, et comme la boucle consomme du temps émulé, des vblanks passaient en plus. Deux remèdes :
- `SPINS[0x519BF4]` (`ee2c.py`) : tous les tours d'une tranche d'un coup, sauf le dernier de chaque sorte. Comparé au code d'origine
  sur 3 millions de cas tirés au hasard (registres, mémoire, pile, compteurs) : 0 différence, 273 millions de tours → 3,2 ;
- `ee_list_wait(2)` : le jeu attend la *mémoire* de la liste d'avant ; sa fin est donnée dès qu'elle est réelle, sans annonce en avance.
Banc : nanto-d 477 → 496 images pour les mêmes 1500 vblanks ; pire image de nanto-b 91 → 59 ms.

Mesuré aussi : `alterner=9` (liste en réserve ou non, 9 min) : 24,2 contre 24,0 images/s, 1 % 16,6/16,7, 5 % 18,6/18,4. Équivalent, gardée.

**Contrôles de la 0.50** (g140 ; g141 = g140 + 15 blocs + numéro) :
- tour de 24 scènes, t136 → t140 : 39,8 → 39,5 ms, 1 % 17,0 → 18,8 images/s, 5 % 19,5 → 20,4 ; 0 erreur. Le 1 % monte ou ne bouge pas partout
  sauf devant-a (16,0 → 15,4, avec plus de travail à l'image cette fois : 37,5 → 39,0 ms) ;
- long140 (17 min) : 23,4 images/s (long136 : 23,9), 1 % 15,9 (15,1), 5 % 17,8 (17,6), 0 erreur, pas de nouveau psp2core. Le trajet change
  d'une partie à l'autre : la moyenne des longues parties ne se compare pas à 0,5 près, c'est le tour qui tranche ;
- **les trous de 400–500 ms des longues parties viennent des photos du banc** : l'écriture de 2 Mo sur la carte retient la lecture du disque en
  cours (fin du trou à moins de 20 ms de la fin de la photo, trois fois sur trois). Rien de tel en jouant. Sans photos, pire trou ~100 ms ;
- long141 (fichiers livrés, sans photos) : 0 erreur, 23,3 images/s, 1 % 15,1, 5 % 16,9, pire trou 87 ms. **À charge égale** (`load141.py` : loi ms = f(tracés,
  sommets, conversions, scènes) ajustée sur long136, fenêtres de 5 s) : long140 −0,08 ± 0,34 ms, long141 −0,32 ± 0,43 ms. Donc même moyenne que
  la 0.49, trajets plus chargés ; le gain sur les images lentes est montré par le tour, **pas** par les parties libres. Disque : 1,2 → 0,4 % du temps ;
- `reserve=0` avec g141 : nanto-d 5ED4595B, nanto-b 5A45CD76 = références ;
- Mac avec `SM2_DISC_SOON=1` : pizza 5/5, Connors jusqu'à la scène avec Peter, sauvegarde écrasée puis rechargée (`v-save2.txt`, `v-load2.txt`).

Pièges trouvés en contrôlant :
- `v-save.txt` ne sauvegarde pas : au message « Écraser ce fichier ? » le curseur est sur NON. `v-save2.txt` choisit OUI et vérifie « Écrasement réussi » ;
- `libcheck.v3/v4/v5.dylib` sont refusées (« not a native EE library of this version », interface 6) et l'essai continue **sans rien dire d'autre** en
  émulation simple : lire la ligne `[EENATIVE]` avant de comparer. `libcheck.g139.dylib` = même interface, sans le raccourci de 519BF4 ;
- `SM2_VIF1_WINDOW=65536` (dans env27.sh) avec `SM2_VIF1=3` rallonge un chargement de ~130 à ~270 vblanks. La console n'a pas ce réglage : avec le sien
  (`unset SM2_VIF1_WINDOW`, `SM2_LISTTICKS=3000000 SM2_QUEUE=1`) le chargement est aussi court qu'en émulation simple.

**Objet flottant de la scène Peter/Connors : pas dû au portage.** Un grand carré gris ajouré (rayons et anneaux) tourne près de Peter. Présent en
émulation simple, et surtout avec le Play! d'origine et son propre rendu OpenGL (`jouer/play_libretro.dylib` dans `probe/sm2probe`, état
`st-docteur/se-changer.zip`) : mêmes endroits, mêmes moments. Vient donc du jeu ou de Play! ; non départagé, faute de vraie PS2. **C'est le bon arbitre
pour tout défaut d'image** : `SM2_STATE=<état .zip> SM2_CORE=../../jouer/play_libretro.dylib SM2_PLAYDATA=<copie> ./run.sh 45 runs/<nom>`, puis `load`,
`wait:…`, `shot` dans `pad.txt` (les états de maccheck se chargent tels quels). Ce rendu abîme lui-même des textures (blouson de Peter, vitres).

## Le jeu se fige après 18 min 13 s (0.48 à 0.50) : corrigé en g142-g143 (2026-12-27, version 0.51)

L'utilisateur : « le jeu a freeze mais sans crash » (0.50). Journal : `port/vita-logs/2026-12-27a/`. Dernière image à 1093,2 s ; ensuite tous
les fils attendent « gs », lui-même arrêté dans « present » (`sceGxmDisplayQueueAddEntry`, file pleine), le journal continue.

**Cause : `sceDisplayGetVcount` compte sur 16 bits.** 65536 / 59,94 = 1093,4 s. `HoldImage` (`gxm_core.cpp`, depuis g114, version 0.48) attendait
« le rafraîchissement n° X » : le compteur revient à 0, X n'arrive jamais. Se produit **à chaque partie**, au même moment, avec tous les
réglages de `pas=`. Mes parties longues duraient 17 min : 73 s de trop peu.
- `Refreshes()` : total sur 32 bits, fait des différences sur 16 bits ; et l'attente ne fait jamais plus de 4 tours, quoi que dise le compteur.
- Option de test **`compteurs=<secondes>`** : les compteurs partent comme si le jeu tournait depuis ce temps (`ClockAhead` dans `clock.cpp`,
  `Gxm::g_refreshAhead`). `1060` : compteur d'écran à zéro après ~33 s ; `2110` : moitié de l'horloge en µs (35,8 min) après 37 s ;
  `4262` : tour complet de l'horloge (71,6 min) après 33 s. Les trois passent, `pas=3` aussi. `[STAT] screen … its count went round n times`.
- Revue des autres compteurs : temps en µs sur 32 bits toujours comparés par différence ; `clock.cpp` prolonge l'horloge à 64 bits.
- **Règle : une version n'est livrée qu'après les trois essais `compteurs=` et une partie de plus de 36 min** (depuis la 0.55 : `vita-bench/tour-ville.txt`, à travers la ville ; `pad-heure.txt` finissait dans l'eau).

**Mémoire qui montait sans fin** (trouvée en cherchant ce qui d'autre casse dans la durée) : 98 → 128 Mo en 18 min chez l'utilisateur (1,3 Mo/min),
sur 192. Pas une fuite : les modèles gardés pour la carte graphique (`CVif1::MODELS`, 2 × 4096 places, ~5 Ko chacun avec leurs plans, leurs
sommes et leurs triangles) n'étaient jamais rendus. `ForgetModels` : ceux qui n'ont pas servi depuis 300 000 modèles (60 à 150 s) partent, un
regardé à chaque modèle dessiné. Le reste est borné (textures 10 Mo, couleurs 2048, listes, tampons).
Outil : `port/tas/build.sh` → `eboot-tas.bin` (note qui a demandé chaque bloc), puis `tas/lire.py <log>`. `[STAT] memory` donne maintenant aussi ce
qui est réellement occupé : **à regarder dans chaque longue partie, il doit se stabiliser**.

**Contrôles de la 0.51 (build g143)** : `reserve=0` identique aux trois références (nanto-d 5ED4595B, livraison-b 5C32EDCF, nanto-b 5A45CD76) ;
`compteurs=1060` et `4262` refaits avec g143 (`2110` et `pas=3` avec g142, même code pour les compteurs). **long143, 42 min 30** (`pad-heure.txt`) :
58 014 images, 23,3 images/s, 1 % 15,7, 5 % 17,4, 0 erreur, 0 arrêt, compteur d'écran passé deux fois par zéro, pas de nouveau psp2core. Mémoire occupée : 95 Mo
au début, puis entre 99 et 107 Mo jusqu'à la fin ; 32 733 modèles rendus. Même vitesse que la 0.50 : cette version ne vise que la durée.
Partie de l'utilisateur en 0.50 (18 min, tranches de 5 s) : 22,6 images/s, 86 % du temps à 20 ou plus, 97 % à 18 ou plus, pire tranche 16,7.
Il trouve la fluidité « déjà assez bonne » : proposer ensuite les réglages graphiques, puis un mode « ville allégée » en option.

## Anticrénelage (g144-g147, 2026-12-27, version 0.52)

Demandé par l'utilisateur (« un anti aliasing ne serait pas de refus »). Le jeu est dessiné en 512 de large comme sur PS2 puis agrandi à 960.
Option **`lissage=`** 2 (défaut, ×4), 1 (×2), 0 (aucun) : `g_hostSmooth`, `Smooth(largeur)` dans `GSH_Gxm.cpp`. Seulement pour les cibles de 512 et
plus ; ombres et halos restent simples. Couleur : `SCALE_MSAA_DOWNSCALE` (la moyenne est faite à l'écriture). Profondeur gardée par échantillon
(×4 : pas doublé, 4 Mo). Le mode fait partie de la clé des programmes de pixels (`GetFragmentProgram`).

- **Lecture au centre du triangle** : sans elle, points jaunes sur les poteaux de feux (au bord, le milieu du pixel est hors du triangle, la texture y
  donne le morceau voisin). `COLOR_CENTROID` et `TEXCOORD0_CENTROID` dans `GsFragmentSource` : les 364 programmes recompilés (3 min 20). Avec
  `lissage=0`, image identique au bit près à celle de g143.
- **Profondeur d'avant plus relue quand l'image commence par l'effacer** (`BeginScene(…, clearedRows)`, `DEPTH::rows`) : 1 Mo de moins à lire, 4 en ×4.
  `[STAT] strips … old depth read for n scenes, not for n`.
- Coût, `reserve=0`, même travail, deux fois chacun : toit-a 40,73 → 40,83 ms, nanto-e 42,92 → 43,09, livraison-b 44,4 → 44,1. Puce graphique : +4,1, +3,4,
  +3,4 ms (toit-a, la pire : 35,5 → 39,7). **Avec la réserve, une paire isolée peut montrer 2,7 ms d'écart qui n'est que du bruit** : comparer avec `reserve=0`.
- Écrans vus sur la console (`vita-bench/ecr-*`) : sauvegarde, saisie du nom, vidéo, textes légaux, scène de Peter, pizzeria, pause, rue. Le trait clair
  au bord des panneaux du menu existe aussi sans lissage.
- Ne lisse que les bords : textures lointaines et feuillages (découpés par transparence) changent peu. Piste si besoin : garder les 4 échantillons
  (cible 1024 × 1024, sans moyenne) et réduire vers 960 à l'affichage ; plus de mémoire à écrire, `RefreshTarget` et `FillTarget` à adapter.

**0.52 livrée** (g147, sha1 8007fed3) : `reserve=0` identique aux trois références, `compteurs=` 1060, 2110, 4262 passés, long147 de 42 min 30 : 61 817 images,
24,3 images/s, 1 % 16,1, 5 % 18,5, 0 erreur, 0 blocage, mémoire 96 à 107 Mo puis stable à 100, 84 psp2core inchangés.

## Page GRAPHISMES et réglages de la ville (g148-g150, 2026-12-27, version 0.53 en cours)

Demandé par l'utilisateur (« des paramètres graphiques similaires aux options du jeu […] comme sur un jeu PC »).

Dans le jeu (exécutable PAL), tout est relu en direct, écrit par `src/settings.cpp` à chaque lecture de la manette :

- `0x5DFCD0` voitures présentes, `+4` maximum (15), `+8` minimum (10) : `MAX_ONSCREEN` et `MIN_ONSCREEN` de `TRAFFIC_HANDLER`. `0x5DFD50`, `+4` (35), `+8` (20) :
  les mêmes pour les piétons. Les scripts peuvent les changer : une valeur qui n'est pas la nôtre devient la nouvelle base du pourcentage.
- `0x5E5C30` : 5 distances de fondu selon la taille (≤ 1 : 20 m, ≤ 3 : 55, ≤ 7 : 80, ≤ 12 : 120, plus : 280), puis à `0x5E5CA8` 16 groupes ; 24 octets chacun :
  taille, début, fin, début², fin², 1 / (fin² − début²). Lues par `0x3ACC98` (personnages, objets), `0x3E11E8` et `0x3FD3B4`.
- `0x5E5E7C` (3000²) et `0x5E5E80` (1700², sous 50 m de haut) : distance² des quartiers lointains simplifiés (`0x3FFDBC`). Avec le plan lointain `0x5E57D0`.
- Fausse piste : `0x5E2CBC` (0,8) multiplie l'angle de la caméra, pas une distance.
- Menu pause : objet en `*(0x5E2444)`, classe `+0x3C` = 0x657538, `+0x14` page affichée (−1 fermé, 0 missions, 1 statut, 2 options, 3 sauvegarde).
  Attention, `+0x5E` reste à 1 après la fermeture.

`src/menu.cpp` : SELECT sur la page OPTIONS. Le fil du jeu dessine dans deux images de 720 × 432 en mémoire de la puce graphique, `DrawMenu` les pose sur l'image
finale (`MENU_FS`). Le jeu ne reçoit aucune touche tant que la page est ouverte. L et R valent L1 et R1 dans le menu pause. Choix gardés dans `graphismes.txt`, lu après
`options.txt`. Lettres : `police/atlas.swift` (Michroma, licence OFL, dans `police/`). Simulateur : `sim/menu.txt`, `menu2.txt`, `menu3.txt`.

**Mesures** (g150, console, `reserve=0`, ms par image, vblanks 1500 à 3000, héros immobile, `fix.sh` accepte maintenant `SC=st-pizza/livraison`) :

| réglage | livraison (14 voitures, 8 piétons à l'écran) | devant-b (10 et 3) |
|---|---|---|
| tout complet | 46,85 et 46,63 | 43,86 |
| foule 40 % | 46,69 (au plus 12 piétons présents : la limite de 14 ne joue pas) | |
| circulation 40 % | 46,79 (13 voitures, puis 9 : elles partent lentement) | |
| foule et circulation 40 % | | 41,29 |
| détail 50 % | 44,99 | |
| distance 300 | 45,63 | |
| tout au plus bas | 43,46 | 35,81 |

`0x5DFCD0` et `0x5DFD50` ne comptent que ce qui est à l'écran : 0 dans une scène face à un mur (toit-e, nanto-a), où ces réglages ne changent rien (32,05 → 31,31 ms).
En se balançant (nanto-e, livraison-d) : 41,0 et 40,9 → 40,0 et 39,4. `ombres=1` : 70,7 et 63,9 ms, très lent, donc coupées par défaut (jusqu'à la 0.54 ; voir « 0.55 »).
D'où les niveaux de la page : foule et circulation 100, 50, 25 % ; détail 100, 75, 50 % ; distance complète, 600, 300 m. `page=1` : un essai du banc lit `graphismes.txt`.

### Les lieux fermés (g152-g154, 2026-12-27)

Long test de la g152 : 42 min 30, 0 erreur, 0 blocage, mémoire stable à 107 Mo, compteur passé deux fois par zéro.

**Reconnaître un lieu fermé.** Ce sont des quartiers à part, chargés seuls : `F48I01` (pizzeria ; quatrième lettre I, environ
130) ou première lettre X (XA palais des miroirs, XB arène de Beck, XC théâtre, XD Shocker, XF banque, XH final d'Octopus).
Liste des quartiers : `*(*(*(0x5E3B70))+32)`, de +4 à +8, nom au début de l'objet, état en +32. `FindClosed` de `settings.cpp`
y remet la foule, la circulation, le détail et la distance du jeu.

**Détail.** La table des fondus range les gens dans la taille 1 à 3 m (55 m). À 50 %, un ennemi armé disparaissait à 27 m.
Qui utilise quelle distance (lu dans le code) : sans groupe, la taille (gens et ennemis 55 m) ; `0x3FD390` donne le groupe le plus proche d'une distance :
piétons 80 m (constante `0x62B520`), voitures 100 m (`0x62AFE8`, `0x62B028`), scripts (`0x478A48`) 100, 400, 500, 1000 m ou jamais ; décor (`0x3E11E8`)
les groupes choisis par les auteurs, 220 m par défaut. Règle depuis la g158 (`Scenery` dans `settings.cpp`) : seules sont réduites les tailles de plus de
7 m et les groupes 220, 70, 90, 150, 200 et 280 m, jamais sous 60 m. Les tailles jusqu'à 7 m et les groupes 80, 100 et 500 m ne bougent pas. (La g153
excluait tous les groupes : le réglage ne gagnait plus rien. La g157 ramenait piétons et voitures à 60 m.)

**Mesures g158** (console, `reserve=0`, vblanks 1500 à 3000, héros immobile, ms par image) : devant-b complet 43,52 ; détail bas 38,24 ; moyen partout
(foule et circulation 50, détail 75, distance 600) 37,94 ; tout au plus bas 35,71, avec autant de piétons et de voitures à l'écran quand seul le détail
baisse. Livraison : 46,50 complet, 46,14 détail bas (g157 : 45,57 tout au plus bas). Le gain dépend donc beaucoup de la scène : de 1 à 8 ms.

**Validation de la 0.53** (27/12/2026, `eboot`/`jit` g158) : références identiques (livraison-b 5C32EDCF 44,70 ms ; nanto-d 5ED4595B 44,64 ; nanto-b
5A45CD76 39,33) ; compteurs 1060/2110/4262 : 22,3 / 24,6 / 21,0 images/s, 0 blocage ; ville la plus légère, 5 min : 22,9 images/s, 1 % 16,0 ;
entrée du théâtre deux fois, cinématique visible (« after 0 ») ; théâtre, palais des glaces et banque avec les réglages au plus bas : lieu fermé
reconnu, limites du jeu. Partie de 42 min 30 : 23,2 images/s, 1 % 15,4, 5 % 17,4, 3 images de plus de 100 ms, 0 erreur, 0 blocage, 0 trou, compteur
passé 2 fois par zéro, mémoire à 108 Mo de 1722 s à la fin, 84 psp2core comme avant.

**Shaders des ombres** : `00813`, `00913` et `0081b` ne servent qu'avec `ombres=1` et manquaient au paquet. Une console avec libshacccg les compile sur
place, une autre n'aurait pas eu les ombres. Ajoutés à `shacc/keys.txt` après l'essai long : seul `shaders.bin` change (365 programmes identiques à
l'octet près, 3 de plus), d'où un second passage court (`ombres158.sh`). Le filtre « errors » de `banc.sh` ne voit pas « is not in the package » en
minuscules : le chercher à part.

Passage court avec le paquet final : 0 shader manquant, 0 erreur, références identiques ; `ombres=1` en ville 14 à 17 images/s (selon le trajet),
Rhino 24,9, Shocker 23,3.

**0.53 livrée** (g158 + shaders, sha1 7148ed5e, 9 fichiers, relue sur la console ; 0.52 supprimée de `ux0:`). `banc.sh` compte maintenant aussi « is not in
the package ». Pour la prochaine version : `blocs/avec-17-1.bin` (1 bloc de plus).

**États de boss** : `maccheck/st-boss/*.zip`. Pour entrer proprement dans une mission depuis l'écran du nom, il faut les deux
options de développeur : `poke:187D328=<numéro>` et `poke:187D324=1`. Avec la première seule, l'écran de chargement du
démarrage ne part jamais pour certaines missions (6, 13, 17…) : défaut de la méthode, pas du portage. Une fois en ville :
`story_checkpoint`, `g_mission_status=8`, `ll_current=2`, `poke:5E3E34=C`.

**Cinématique cachée derrière « CHARGEMENT EN COURS » (théâtre).** Course dans les scripts du jeu : `lay_our_scene` lève
l'écran (0x38C0FC, objet `*(0x5E244C)`, +1E affiché, +1F enlevé seulement sur demande) ; la scène démarre quand son flux
sonore est prêt (0x4841A8, drapeau 0x609264) et enlève l'écran (0x484220) seulement si `g_movie_fade` vaut encore 1. Or
`set_g_movie_fade_to_false_god_this_is_retarded()` la met à 0 une seconde après. Si le son arrive plus tard, les 40 s de
scène restent cachées. Sur le Mac : visible 2 fois sur 2 avec le Play! d'origine, cachée 3 fois sur 3 avec tous les
réglages du port ensemble, visible avec chacun d'eux seul : question de vitesse, pas de calcul faux. `scene.cpp` garde
la variable à 1 jusqu'au départ de la scène, puis la remet à 0 (option `scenes=0` : comportement du jeu). Le journal
dit `[SCENE] … the game would have left it there after N` (0 : le jeu aurait enlevé l'écran seul).

Table des variables : `g_movie_fade` et `g_movie_playing` sont dans `*(0x6075BC)` (l'autre table, 0x6075B8, ne les a pas ; la
g154 cherchait dans la mauvaise et ne faisait rien). Vérifié sur le Mac (`hook.dylib` qui appelle `SceneApply`) : sans, cachée
2 fois sur 2 ; avec, visible 2 fois sur 2. Sur la console, un essai sans la correction : visible.

**Programme VU1 inconnu** : entrée 1458 (`auto_1458_39d3dee5`), employé par le théâtre et le palais des miroirs ; tournait au JIT.
22/22 passages identiques à Play! (arrondi vers zéro). `vureplay.sh` a besoin de `upstream/Play/build-check` (options de
`build-retro` et `-DCMAKE_CXX_FLAGS=-DSM2_CHECK_UNPACK`, cibles PlayCore, Framework, app_shared, Framework_Http ; 35 s).
`jit.bin` : 3801 blocs (59 de plus, trouvés dans les niveaux de boss).

**Vitesse des boss sur la console** (g154, réglages complets, 50 vblank/s partout, 0 erreur), images/s : arène de Beck 18-21
(82 000 sommets par image), théâtre 20-22, miroirs 25, Shocker 21-25, banque 19-21, final d'Octopus 16-18 puis 15-25,
Rhino 25.

**Toutes les missions de l'histoire** (`maccheck/st-tour/`, 34 numéros × points de reprise 1 et 2 × 2 instants = 136 états) : entrées sur le Mac, puis 35 s
chacune avec le programme Vita dans le simulateur : 0 erreur, aucun programme VU1 inconnu, un seul bloc de code nouveau (17-1, gardé dans
`port/blocs/avec-17-1.bin`, à prendre à la prochaine version). Pas parcourues en entier : seulement l'entrée. Niveaux fermés vus : XA à XF, XH, et des intérieurs
(A04I01, C21I01, D27I04, E39I02, G92I01). Les rayures en travers de l'image avec `maccheck` sont un défaut de cet outil : le programme Vita dessine
la même scène sans elles (état 32-1-b).

### 0.54 : les vidéos et le démarrage à pleine vitesse (g159-g160, 2026-12-27)

Demande : « le chargement de l'animation Activision et Treyarch rame toujours beaucoup aussi ». Journal de la 0.53 : 14,4 images/s, 28,7 vblank/s, son
fait à 57 %, ~70 ms par image dont 41 d'IPU (fil principal, seul) et 14 à attendre la puce son.

**1. Les films** (8 dans `MOVIESP.PAK`, 512×512, 25 images/s, 14 620 images, tout en IDEC intra, ~150 bits par macrobloc). `ee/IpuPicture.cpp` : le fil
de l'EE lit seulement les codes (table de 10 bits), les macroblocs (déquantification, IDCT, couleurs, écriture directe en mémoire) sont faits par lui et
par « video1 » (cœur 2) et « video2 » (quatrième cœur), qui n'ont rien à faire pendant un film. `CIDECCommand::ReadMacroblocks` prend tout ce qu'il
peut depuis `STATE_READMBTYPE` et laisse le reste aux états d'avant (fin de bande, code sur deux transferts, erreur). `CDMAC::PlaceDMA3` réserve la place
comme `ResumeDMA3` ; `FinishPicture` à la sortie de `ExecuteIpu` : l'EE et le GIF ne voient jamais une image à moitié faite. Le jeu demande des bandes de
32 macroblocs (`QWC` 0x800), avec le GIF accroché derrière (`D_CTRL` = B1, stall FROM_IPU → GIF). Option `video_fils=2|1|0|-1` (-1 : comme avant).
Vérification : `port/checks/filmcheck.sh [fils] [une image sur n]`, toutes les images des 8 films, bandes du jeu, puis transferts coupés au hasard et
RGBA16 : 0 pixel différent, même place dans les données ; rien avec les contrôles de mémoire et d'accès concurrents (`SAN="-fsanitize=thread -g"`).

**2. Le son du démarrage** : 40 à 50 % d'un cœur du lancement aux premiers menus, invisible depuis un état sauvegardé (il faut un démarrage à froid).
La bibliothèque de Sony lance puis arrête aussitôt les 48 voix (bloc muet `00 07 00…` en 0x5000, hauteur 3FFF). Les 24 du second cœur restaient « arrêtées »
avec un niveau de 0x3800 : donc décodées en entier, à 4 fois la vitesse, volume nul. `CSampleReader::IsQuiet` : bloc muet qui se répète et tampon à zéro,
seule la place avance (`SkipVoice`). Niveaux, places et drapeaux que lit le jeu : inchangés. `spucheck` comprend maintenant ce cas (et des blocs presque
muets, et de la mémoire qui change) : mêmes échantillons et mêmes registres que la 0.53 ; deux versions fausses exprès sont bien vues.

**Mesures sur la console** (g160, démarrage à froid : `banc.sh run <nom> - <manette> 50`, le tiret à la place de l'état), pendant les logos :

| | images/s | vblank/s | son | fil principal occupé | dont IPU |
|---|---|---|---|---|---|
| 0.53 (partie du joueur) | 14,4 | 28,7 | 57 % | 80 % + 21 % d'attente du son | 58-60 % |
| `video_fils=-1` (son corrigé seul) | 18,7-20 | 37,5-42 | 75-83 % | 90-96 % | 72-78 % |
| `video_fils=0` | 23-25 | 46-50 | 93-100 % | 75-85 % | 52-57 % |
| `video_fils=1` | 25 | 50 | 100 % | 57-62 % | 29-34 % |
| `video_fils=2` (défaut) | 25 | 50 | 100 % | 54-57 % | 24-29 % |

Le fil principal ne fait plus que 9 à 14 % des macroblocs. Écran légal : le fil du son passe de 43-46 % à 5-6 %, l'attente du son de 41-46 % à 4-6 %.

**Validation de g160** : références identiques (44,96 / 44,61 / 39,30 ms), compteurs 1060/2110/4262 : 0 blocage ; ville la plus légère 23,0 images/s, 1 % 15,0 ;
pizzeria, théâtre, miroirs, banque, page : 0 erreur. Partie longue 42 min 30 : 57 596 images, 22,8 images/s (0.53 : 23,2), 1 % 14,2, 5 % 16,3, 2 images de plus
de 100 ms, 0 erreur, 0 blocage, compteur revenu deux fois, mémoire 109 Mo, 84 psp2core. Vidéos passées avec START et croix (`passe160`), `coeurs=3`, `son_fil=1` :
0 erreur, pleine vitesse.

**Reste à faire : les vidéos de démonstration** (écran titre laissé seul, du jeu filmé, `long-film160`) : 21 images/s, 84-90 %. Le décodage suit (IPU 27-29 %),
c'est le fil `gs` qui sature : 2 % de libre, ordres 55 %, envois 26 %, affichage 16 %, soit ~47 ms par image. Le jeu envoie chaque image en 1024 carrés de 16×16 ;
dans les logos presque tous sont inchangés (noirs), là aucun (1503 sur 119 538). ~46 µs pour 1 Ko : à regrouper.

**Ombres** (`ombres=1`, `omville`) : même fil saturé, 33-35 % de son temps en « texture » (1 à 4 % sans), ~2 textures et ~100 Ko refaits par image, fil principal 21 %
à attendre. À vérifier : la relecture du tampon d'ombres 256×256 par l'alpha comme index de palette (PSMT8H), que `SetupTexture` ne prend pas sur la cible du GPU.

### 0.55 : les ombres des immeubles, justes et par le GPU (g161-g165, 2026-12-27)

**Ce sont celles du jeu** : des volumes d'ombre. Le programme VU1 `0000b` étire chaque boîte d'immeuble à l'opposé du soleil, le jeu compte dans l'alpha
d'un tampon 256×256 les faces avant (+1) et arrière (−1), et assombrit là où le compte n'est pas nul, avec un adoucissement.

**Elles étaient fausses jusqu'à la 0.54** : toute l'image s'assombrissait, sans dessin des ombres. Cause : Play! rend P (résultat de l'EFU) trop tôt. Une
deuxième instruction de l'EFU attend la fin de la première, et P ne prend la valeur de la première qu'à ce moment. Corrigé dans `vu/vu2c.py` (`VU2C_PLAY_EFU=1` :
l'ancien) et dans `MA_VU_Lower.cpp` des deux arbres de Play!. Le programme a été réécrit avec la règle juste (`hand0000b.c`, `slow0000b.c`).

**Preuve** : `vu/geo-ombres.sh` recalcule l'ombre par la géométrie seule (un point est à l'ombre si la droite vers le soleil coupe la boîte) et la compare au
compte des triangles du programme : 1 111 086 points sur 1 111 086 (936 269 à l'ombre, 174 817 au soleil). Avec le programme de la 0.54 : 38 995 faux sur
418 205. Pièges du test : le jeu ne trace rien hors de |x|·4 > w ni pour les boîtes jamais à l'écran.

**Par le GPU** (`GSH_Gxm` : `InitShadows`, `ShadowPass`, `OpenShadows`, `CloseShadows`, `ShadowQuad`) : la passe entière est reconnue et refaite avec un
stencil (INCR_WRAP devant, DECR_WRAP derrière) sur la profondeur de la scène, puis adoucie par un shader. Avant : chaque triangle deux fois, tampon relu par le
processeur, ~100 Ko de textures refaites par image.

**Chemin direct** (g165) : `vu_volume_kick` lit les quatre sortes de paquets du programme (`0x9` 8 sommets, `0x51`×8 éventail, `0x51`×14 bande, `0x512` éventails
coupés) et envoie des triangles tout faits (`GPU_MESH::VOLUMES`, 8 octets par sommet) ; le signe devient le sens du triangle, un seul dessin à deux faces.
`facades=0` rend l'ancien chemin, qui reste le secours et celui du Mac.

| ms par image, travail fixe | 0.54 | GPU (g164) | direct (g165) | sans ombres |
|---|---|---|---|---|
| nanto-a | 65,13 | 46,89 | 45,82 | 42,32 à 42,46 |
| livraison-b | 69,47 | 49,88 | 48,54 | 43,91 à 45,44 |
| devant-c | 55,58 | 39,62 | 39,46 | 33,90 à 34,00 |

Le surcoût passe de 22-26 ms à 3-5 ms par image. À devant-c : fil de géométrie +5,7 ms (programme `0000b` 5,2 % d'un cœur, `0000a` 1,2 %, le reste en listes DMA
plus longues), fil principal +3,5 ms (le jeu choisit les boîtes), GPU +4,7.

Contrôles : simulateur `SM2_SHADOWCHECK=1` (compte refait au processeur, pixel par pixel) : 0 pixel d'écart avant l'adoucissement, 9 niveaux au plus après ;
triangles du chemin direct et de l'ancien identiques, signe compris (4 902, 5 898, 4 507) ; photos de la console. Des scènes à 0 % d'ombre sont normales : la caméra
est entre deux murs et tous les volumes sont derrière (`fil.py` dessine leurs arêtes).

Pièges : `vpk.sh` ne refaisait pas un objet VU dont seules les options changeaient (fichiers `.flags` maintenant) ; `build37.sh` ne compilait pas un nouveau shader sans
`travail/shacc.log`. Le paquet compte 374 programmes de dessin.

### 0.55 : les vidéos de l'écran titre à pleine vitesse (g166-g167, 2026-12-27)

Profil du fil `gs` pendant une vidéo de démonstration : la moitié du temps à garder chaque carré de 16×16 comme une texture (clé, copie, fiche, puis `StoreBlock`), alors
qu'il ne revient jamais.

- **`IsFilmPiece`** (g166) : après 32 carrés CT32 de 16×16 de suite au même endroit et qui se déplacent, les suivants vont droit en mémoire GS. Pas ceux dont seul le nom
  arrive (`m_imageShared`) : leurs données ont pu changer. En ville : 0 carré concerné sur 20 000 envois.
- **Demander la mémoire d'avance** (g167) : 16 lignes de cache par bloc, toutes ratées (97 cycles chacune, 33 demandées d'avance). `C32::WriteAhead` et `Decode` demandent le
  bloc suivant ; pour le dernier d'un carré, celui du carré suivant, deviné (même pas de déplacement, données à la suite dans la file).

| ms par image, travail fixe | g165 | g166 | g167 |
|---|---|---|---|
| demo3 | 43,54 (gs 28,6) | 36,99 (21,4) | **30,10** (13,4) |
| demo6 | 51,81 (gs 38,8) | 42,28 (30,1) | **32,92** (18,5) |

Huit photos de la console identiques à l'octet près entre g165, g166 et g167. À retenir : **un code qui attend la mémoire peut aller trois fois plus vite sans rien
calculer de moins**. Cherché ailleurs aussitôt (`py/hotpc.py` : les instructions les plus chères, toutes fonctions ensemble, à devant-c) : **rien de tel en ville**. Fil
principal : 4,7 % dans l'attente de `Join`, aucune autre instruction au-dessus de 0,9 %, 5 000 instructions pour 60 % du temps ; fils de géométrie et de dessin : pareil,
0,3 à 0,7 % pour les pires. Le temps y est étalé, il n'y a plus de goulot à déboucher d'un coup.

### Les essais longs ne montraient pas la ville (vu par l'utilisateur, 2026-12-27) : un parcours piloté

`pad-heure.txt` appuie à l'aveugle : le héros part de la livraison, arrive sur la rive et saute dans l'eau en boucle. Dans `long160`, 40 % des relevés sans une voiture ni un
passant à l'écran (58 % au début de `long167-1`). Ces essais gardent leur valeur pour ce qui dépend du temps (compteurs à 18 et 36 min, mémoire, blocages) ; **leur moyenne
d'images/s (22,8 pour la 0.54) n'est pas celle d'une ville chargée** et ne doit plus être citée comme telle.

Remplacé (g168-g169) par `BenchTour` (`src/bench.cpp`) : des lignes `but=x z` dans le script (`vita-bench/tour-ville.txt`, 14 lieux de `-1560` à `-190`, aller et retour) ;
le stick vise le lieu suivant d'après la position du héros (`[[[0x5E2A90]+456]+48]+48`) et la caméra (matrice `[[0x5E2A90]+472]+12` : ligne 0 le côté, ligne 2 l'avant,
+48 la place). Deux trajets sur trois en se balançant, un à pied ; bloqué 4 s : de côté. Journal : `[TOUR]` toutes les 5 s (place, lieux atteints, arrêts, secondes dans
l'eau). `py/monde.py <journal>` résume ce qu'un essai a vraiment montré : **à regarder avant de conclure**. Essai de 4 min : 900 m, 0 s dans l'eau.

### Des chutes à 3 images/s : un modèle refait sans fin (vu par l'utilisateur, 2026-12-28, corrigé dans g170)

Pendant la traversée de la ville (`long169-0`, à 686 s) : 450 à 537 ms par image par moments, `30 000 models made, 326 areas of the store taken back` dans **une** image, tout
sur le fil vif1. La même chose était dans `long152` (0.53, à 1 161 s, 90 s de suite, 51 images de plus de 100 ms) et **n'avait pas été vue**, cachée par la moyenne. La 0.53
et la 0.54 livrées l'ont donc.

**Cause** : `CVif1::GetModel` réutilise la case la plus ancienne. `HostModelStart` vide `parts` (les morceaux d'un modèle de sol), `HostModelRead` (les boîtes) ne le faisait pas.
Un modèle de boîtes dans la case d'un ancien sol gardait ses `parts` ; une fois la zone de ce sol reprise, `HostModelIsGone` répondait toujours « perdu », et `ReceiveModel`
refaisait le modèle puis se rappelait lui-même, jusqu'à ce qu'il n'y ait plus de zone libre. À chaque image, tant que le modèle était à l'écran. Il faut une réserve pleine et une
case de sol reprise : plusieurs minutes de trajet à travers la ville.

**Correction** : `HostModelRead` vide `parts`, `places`, `triangles` ; et `ReceiveModel(…, justMade)` ne refait jamais deux fois le même modèle pour un même dessin.

**Preuve** : `immeubles=5` (nouveau, pour les essais) : 64 cases au lieu de 2 048 et 12 zones au lieu de 64, le défaut vient en quelques secondes. Même trajet de 60 s : avant,
65 000 à 193 000 modèles par 5 s et 2,8 à 5 images/s ; après, 650 à 2 750 et 14 à 25 images/s, plus une seule image de plus de 100 ms.

`monde.py` donne maintenant les creux (images de plus de 100 ms, tranches de 5 s sous 15 images/s, modèles refaits) et crie si un modèle est refait sans fin.

### 0.55 livrée (g170, 2026-12-28)

sha1 b8274e84, 9 fichiers, 374 programmes de dessin, relue sur la console (`ux0:/sm2vita-0.55.vpk`, 0.54 supprimée). Nom « Spider-Man 2 », jaquette sur la bulle, image de titre
sans texte pour la page.

- Travail fixe, ombres coupées : vérifications identiques à la 0.54 (livraison-b 44,65 ms, nanto-d 44,23, nanto-b 39,00, nanto-a 42,11). Avec ombres : nanto-a 43,47, devant-c 37,23.
- Photo 400 de livraison-b : 31 pixels de feuillage d'écart avec la 0.54, mais 19 entre deux passages de la **même** version : l'image varie d'elle-même à cet endroit.
- Huit lieux fermés avec et sans ombres (g167), fin de la pizzeria, théâtre, page GRAPHISMES, films, `coeurs=3`, trois essais `compteurs=` : 0 erreur, 0 blocage.
- `long169-1` (avec ombres, 42 min 30) : 22,0 images/s, 0 blocage. `long170-0` (sans, version livrée) : 22,8 images/s, 1 % 14,3, 5 % 15,8, 2 images de plus de 100 ms (155 et
  140, code du jeu, vers 688 s), 949 modèles refaits par 5 s au plus, mémoire 107 Mo, 13,8 km parcourus, 0 s dans l'eau, 84 psp2core. Limite : 32 % du temps le héros piétine
  au même endroit (contre un mur, dans un bar). À améliorer : le parcours devrait suivre les rues.

**Pistes** : les 155 ms de 688 s ; un parcours qui suit les rues ; les gens lointains animés une image sur deux (option seulement) ; les boss lourds après la 1.0.

### 0.56 : « fixe à 20, mais 17 en libre pour la même scène » (question de l'utilisateur, 2026-12-28, g171)

Vu dans ses deux journaux : après un passage de FIXE à VARIABLE, 16,6 à 16,8 images/s sans varier (50/3), l'EE endormi 20 à 50 % du temps. 3 bascules sur 4 ; la quatrième
(0.53, 880 s) repart à 21,6. `pas=3` écrit 2 ou 3 dans [60AD20], le nombre de blancs verticaux que le jeu laisse au moins entre deux images (lu à 504928), et rien ne remettait
le 2 : si la bascule tombait sur un 3, 60 ms par image jusqu'au redémarrage. `HostPace.h` (deux arbres) : `m_raised`, le 2 est remis au premier tour en variable.
Modèle sur le Mac (200 instants de bascule, travail de 35 / 44 / 47 ms) : 100 / 75 / 46 bascules collées avant, 0 après. Option d'essai `bascule=<s>` : change de rythme toutes
les n secondes. Mes essais longs n'avaient jamais changé de rythme en cours de partie ; `sim/verif/py/rythme.py` du journal d'un joueur donne les images/s entre deux réglages.

### À faire : la cinématique d'entrée de Quentin Beck (signalée par l'utilisateur, 2026-12-28)

Son journal de la 0.55 (`port/vita-logs/beck-055/log.txt`, 781 à 926 s, lieu XB05, ombres et lissage ×4) : 15 à 21 images/s et 36 à 45 vblank/s au lieu de 50 : le jeu ralentit aussi.
- **781-806 et 831-856 s : la géométrie.** vif1 et vif2 à 95-100 %, 56 ms chacun. Le public des gradins : un seul objet de 300 à 426 morceaux, 14 à 24 ms.
- **856-926 s, gros plans de Beck : la puce graphique.** `gs … present 72-83`, l'EE l'attend 20 à 42 % du temps ; vif1 à 60 % seulement. Au combat (`bo167-beck`) elle fait 11,5 ms par image.
- Les programmes VU1 `auto_21b8` (100 paquets par image) et `auto_18c0` y tournent. Aucun essai de `vita-bench` n'a jamais eu `21b8` parmi ses premiers : ce sont sans doute les particules qu'il a vues.
**Rejeu** : `STATE=ll-13-1/e.zip`, puis `story_checkpoint=1`, `g_mission_status=8`, `ll_current=2`, `poke:5E3E34=C` ; états `st-boss/beck-scene-4/20/28/40/44.zip`. Même public, mêmes
comptes à l'unité près, mais **sans les deux programmes de particules**, et 2,1 M pixels par image seulement (`SM2_PIXELS=1`, `py/pixels.py`) : le rejeu ne montre pas la surcharge. Aucune passe
d'ombre. Pistes : refaire l'entrée avec la sauvegarde du joueur ; sur la console, `lissage=0/1/2` sur la vraie scène (le mélange est-il payé 4 fois en ×4 ?) ; le public en NEON.

**0.56 livrée** (g171, sha1 f5e559dc, 0.55 effacée de `ux0:`) : `bascule=30`, 250 s : 21,1 à 23,2 images/s en libre, 0 % du temps entre 16,5 et 16,9. Références identiques,
ombres comprises ; `compteurs=` 1060, 2110, 4262 passés. `long171-1` (42 min 30, `bascule=200`) : 55 684 images, 0 erreur, 0 blocage, 0 [GAP], mémoire 97 à 110 Mo,
84 psp2core ; six passages en libre de 21,5 à 24,3 images/s, sept en fixe à 19,6-20,0 (le premier passage en libre part du début : 22,8). Trois images de plus de 100 ms (150, 143, 101).

## 0.57 : le décor des lieux fermés par la puce graphique (g172-g173, 2026-12-28)

Signalé par l'utilisateur : arène de Beck, théâtre en feu de Mysterio, mission de la statue. `py/creux.py` sur sa partie de 7 040 s (0.55) : ms de VU1 par image,
deux cœurs ensemble, moitié la plus lente. Théâtre 61,0 dont **`0380_39b7` 25,2 (1 125 tours) et `0300_8e91` 17,2 (413)** ; Beck 51,3 dont 0380 21,3 et `1420_a8de` 13,0 ;
début de la statue 51,7 dont 0380 13,7 ; F49I02 : 0300 12,0. En ville 0380 ne coûte qu'1 ms : jamais regardé avant.

- `0108`/`0380` : même code (0108 est l'entrée). Une matrice (vf3-6, position × 0,02), texture × 0,01, couleurs de la liste, z × vf7.z. Coupe : le programme repart de
  la place à l'écran, (place − vf8) × vf9 × w : `VolumeOfScreen` refait la matrice vers ce volume. **`1420` fait pareil** (vf13, vf14, vf10.z) : il n'est plus laissé au programme.
- `0140`/`0300` : position et texture × 0,01, volume par sa propre matrice (vf8-11), puis une seconde passe (la lumière) avec sa texture à elle, rangée après chaque
  position, et une seule couleur (vf12). `second` : ses sommets suivent les premiers, dans la même zone.
- Un seul tour du théâtre : 95 objets 0380 + 66 objets 0300 par image, 118 différents, aucun ne change. Jusqu'à 111 tours et 333 lots par objet : `order` et `crossing`
  en 16 bits, 512 lots au plus, et **plusieurs parties** (`ScenePart`, comme le sol) au-dessus de 4 096 sommets.
- Cinq objets ont une texture à ±72 500 sur quelques sommets : `farSt`, `farTriangles`, ces triangles-là partent en polygones comme ceux que l'on coupe.
- `vu/scenecheck.sh` sur théâtre, Beck (deux moments), miroirs : 0 refusé, 0,000 px, couleurs identiques, 0 paquet ni registre faux, 0 triangle manquant. `ROOM=700` : en
  plusieurs parties. Enregistrer : `SM2_VU1_TABLE=vu1table.txt SM2_PIECES=f SM2_PIECES_OF=noms`, commande `pieces:1` (l'enregistreur a maintenant un tampon par fil).
- Simulateur, même travail : images identiques à l'arrondi près (écarts < 4/255), 908 modèles dessinés au lieu de 200 dans le théâtre, 92 000 sommets par image au lieu de 26 000.
- Console, même travail (`fix.sh`, 250 à 1000/1250, contrôles identiques), 0.56 → g174 : **Beck, début de l'entrée 40,1 → 25,1 ms par image** (vif1 38,0 → 17,3, vif2 36,3 → 20,1) ;
  théâtre 41,9 → 41,8 (cet état-là est limité par le cœur principal, vif1 29,9 → 23,4, vif2 29,9 → 22,8) ; miroirs 41,2 → 41,4 (gs, vif1 32,7 → 26,4). GPU : pas plus chargé.
- Option de test **`couches=n`** : ce qui est mélangé est dessiné n fois, comme beaucoup de fumée.
- Dans ses pires images de l'entrée de Beck, la puce graphique met 100 ms, 75 % dans les deux cibles de 512 : environ 100 couches plein écran.

### La fumée, et tous les programmes de pixels (g174-g176)

- **Banc du GPU** `src/gpu_bench.inl` (compilé avec `-DGPUBENCH` seulement : `HOSTX=-DGPUBENCH ./vpk.sh link`), 60 carrés de 512×448 mélangés, µs pour un carré :
  30 instructions (13409, l'ancien programme de la fumée) 2 050 ; 21 (10c09) 1 530 ; 7 : 645 ; **3 : 378** ; texture seule 285 ; couleur seule 250.
  **Un pixel coûte la longueur du programme, et rien d'autre** : lissage ×4/×2/aucun à 4 % près, texture 8 ou 32 bits, rangée ou non, filtrée ou non : pareil
  (sauf avec 3 instructions et une texture réduite : 550 à 750). Un `discard` ne coûte que ses instructions.
- **Faux départ** : retirer le seul test alpha (g174, 30 → 21 instructions) ne se voyait pas avec `couches=30`, mesure trop grossière (les images dessinées diffèrent
  d'un passage à l'autre). Baisser le lissage tout seul quand le GPU est en retard ne servirait à rien.
- `GS_SMOKE_FS` (3 instructions) : texture × couleur, (Cs − Cd ou 0) × As + Cd, demi-précision, `SRC_ALPHA` laissé à GXM, pas de `saturate` (la couleur est bornée en
  devenant 8 bits). Pas de test « alpha > 0 » : un pixel d'alpha 0 mélangé ne change rien, tant qu'on n'écrit ni profondeur ni alpha ; sinon `GS_SMOKE_TEST_FS` (7).
  Option de test `fumee=0`. Même scène, `couches=30` : **335 → 161 ms** de GPU par image. Photos de la console avec et sans : identiques à l'arrondi (< 8/255, 39 pixels à plus).
- Les autres programmes : demi-précision s'il n'y a pas de mélange, `saturate` seulement si quelque chose suit, test alpha sur c.a lui-même (`GsAlphaLimit`) :
  00801 8 → 3 instructions, 00809 12 → 3, 03009 22 → 11, avec brouillard 12 → 9. Avec mélange, la demi-précision les allongeait : laissés en précision simple.
- Console, `mes176.sh`, 0.56 → g176, `fix.sh` 250 à 1250, contrôles identiques, lissage ×4 : théâtre 47,6 → 43,8 ms par image, **son passage lent 17,5 → 23,3 images/s**, 1 % des images
  les plus lentes 2,0 → 20,8 ; Beck 40,7 → 26,1 ; ville nanto-b 40,5 → 40,6, nanto-d 45,7 → 46,3, devant-c 35,4 → 35,6. GPU : ville 26,3 → 21,2, 28,7 → 24,9, 22,8 → 18,6 ms ; théâtre 20,7 → 11,8.
  Photos 60 et 200 de chaque scène : les mêmes à l'arrondi près (le seul grand écart est la fenêtre du plugin reVita au lancement).
- `fin57.sh 176` : références identiques (5C32EDCF 5ED4595B 5A45CD76 5B87F028, ombres 5D1EFED4 59A2433D), ville à égalité avec la 0.56 en alternant (44,9 / 45,1 et 39,4 / 39,2 ms),
  sept scènes de boss, départ à froid, `compteurs=` : 0 erreur, 0 blocage en jeu. `long176-1` (42 min 30, `bascule=200`) : 55 680 images, 0 erreur, 0 blocage, 0 [GAP], mémoire 97 à 111 Mo,
  libre 22,7 à 24,3 images/s, fixe 19,7 à 19,9 ; les 5 s les plus lentes 17,5 (14,8 en 0.56), une image à 100 ms (trois en 0.56).
- **Piège** : l'état `theatre` rate la mission au bout d'environ 30 s ; après, c'est l'écran d'échec, à 25 images/s. `pad-combat.txt` se bat et recommence la mission (croix).
- Lieux fermés joués (`rond57.sh`, `pad-combat.txt`, `ombres=1` ; pas le même parcours d'une version à l'autre), 0.56 → 0.57, images/s : **théâtre 19,5 → 22,4 en moyenne, 5 s les plus
  lentes 14,3 → 20,7** ; arène de Beck 21,0 → 21,4 (16,6 → 17,8) ; miroirs 24,2 → 24,2 (21,3 → 21,7). 0 erreur. Le fil le plus long est maintenant le cœur principal : 95, 99 et 78 % des images.
- **0.57 livrée** : g176, sha1 c4d115e8, relue sur la console, 0.56 effacée de `ux0:`. Jamais rejoués, faute de sauvegarde : gros plans du jetpack de Beck, départ vers la statue.
- Simulateur : ses programmes sont reconnus à leur nom (`sim.cpp` standIn, `fakegxm.cpp` LoadShader) : un nouveau doit y être ajouté, sinon il ne dessine rien.

- Autre creux, ville, 2 822 s : 11 images/s pendant 5 s, 214 dessins seulement, cœur principal à 98 % (3,4 M d'instructions par image au lieu de 1,2) : la logique du jeu. Une fois en 2 h.

## Paramètres graphiques (idée de l'utilisateur, 2026-11-26)

Modèle : le portage Vita de *NFS Most Wanted* PS2 (github
germanalvarez15/nfsmw-vita, copie locale `~/Documents/Projects/PS VIta`,
dépôt de versions sans les sources). C'est une décompilation rendue avec
vitaGL. Il a un menu Options > Vidéo enregistré dans
`ux0:data/nfsmw/config.ini` : résolution 480×272 / 640×368 (par défaut) /
720×408 / 960×544 (agrandie par le matériel, sans coût) après
redémarrage, 30/60 images/s, MSAA, filtrage, niveau de détail, reflets,
ombres, filtre de couleur. Ses chiffres publiés : 15 à 21 images/s en course
à 444 MHz, 20 à 26 à 500 MHz (overclock) ; un jeu PS2 recompilé en code
natif reste donc limité par le CPU de la Vita.

Pour SM2, deux familles de réglages :

- Ceux qui ne changent que le dessin (couche GS → GXM, sous notre
  contrôle) : résolution, MSAA, filtrage, résolution de la cible 256×256
  des volumes de lumière (ou leur retrait), passes de post-traitement
  (lectures du framebuffer), limite 25/30 images/s. Faciles ; ils
  soulagent le GPU, pas le CPU.
- Ceux qui changent ce que le jeu calcule (variables du jeu à trouver et
  à modifier dans le code traduit) : distance d'affichage, niveau de
  détail, densité de passants et de voitures, 16:9 avec champ de vision
  élargi. Ici le VU1 tourne sur le CPU : moins de géométrie, c'est aussi
  moins de CPU. Ce sont les réglages qui comptent le plus pour la
  fréquence d'images.

Réglages laissés par Treyarch dans le moteur (noms trouvés dans
`strings.txt`, lus depuis `game.ini` sections `[flags]` / `[ints]` ;
effet et lecture dans la version commerciale non vérifiés) :
`DISABLE_SHADOWS`, `DISABLE_STENCIL_SHADOWS`, `DISABLE_DETAIL_PASS`,
`NO_PARTICLES`, `RENDER_BLUR_TRAIL`, `RENDER_LOWLODS`, `FAKE_POINT_LIGHTS`,
`FAR_CLIP_PLANE`, `FOG_DISTANCE`, `FOG_OVERRIDE`, `DISTANCE_FADING`,
`ANIMATION_CULL_DIST`, `MAX_PEDS_ALLOWED_TO_PROCESS`, `FRAME_LOCK`,
`SHOW_PERF_INFO`. Moteur maison de Treyarch : couche graphique « NGL »
(`nglSysFont`, `NGLBACKBUF`, `NGLZBUF`…), couche son « NSL »
(`NSL_MASTER`…). Pas de sources ni de décompilation connues.

Autres idées à reprendre : script qui prépare les données depuis le disque
de l'utilisateur (aucune donnée du jeu distribuée), journal et vidage
après plantage (L + R + Select), import des sauvegardes PS2.

### 0.58 : les lieux de la grande carte sur la mini-carte (2026-12-29, demandé par l'utilisateur ; option `lieux=1`, coupée par défaut)

**Ce que le jeu a déjà.** HUD = `[0x5E2440]` ; mini-carte `[HUD+12]`, grande carte `[HUD+80]`.
- Mini-carte : liste de pointeurs en +8 (début) et +12 (fin). Un point = 36 octets : +0 icône, +4/+8/+12 flèches de hauteur (0 : aucune), +16 position, +28 type,
  +32 visible, +33 dans la carte (calculé), +34 collé au bord quand il est trop loin, +35 caché. Zoom en +188 : rayon = 1/zoom, ~100 m dans la rue.
- Grande carte : table en +4, 500 entrées de 40 octets : +4 position, +24 sorte (3 = lieu), +28 icône (3 Bugle, 4 pizzeria, 5 MJ, 6 Peter, 7 boutique, 8 théâtre, 10 spécial), +36 connu.
  Lieux 0 à 13 : pizzeria, MJ, Bugle, 9 boutiques, Peter, théâtre (ces deux derniers cachés au début). Icônes : `[+0]` +16 + 12·icône + 4·taille (3 tailles, 32 de large).
- Icône (128 octets) : +76 classe, +92 pièce de 168 octets (+144 profondeur), +116 échelle qu'elle a (le jeu applique l'écart avec celle qu'il demande), +120 montrée.

**Ce qui est ajouté.** `src/map_places.cpp`, appelé par deux crochets d'`ee2c.py` (`HOOKS`) dans `379B98` : en `379D5C`, la liste de la mini-carte est remplacée par une liste
en 0xE0000 (vide dans les 146 états enregistrés) : les lieux connus à moins de 500 m, puis les points du jeu ; en `379DC0`, la vraie liste revient. Aucun objet du jeu n'est modifié.
Une seule boutique est collée au bord : la plus proche. Ligne « LIEUX SUR LA MINI-CARTE » dans la page GRAPHISMES (neuf lignes, pas de 34).

**Contrôles au simulateur** : sans l'option, cinq scènes identiques à la 0.57 au pixel près ; avec, seule la mini-carte change (la scène `17-1-b` varie d'elle-même d'un essai à l'autre).
Après un changement d'`ee2c.py`, `eebuild.sh` doit être lancé à la main (2 min) : `vpk.sh link` ne le fait pas.

**Fumée du jetpack de Beck absente des essais (vu par l'utilisateur sur la console, 2026-12-29).** Les états `beck-scene-*` sont fabriqués en écrivant les variables de l'histoire : le jeu n'y lance
jamais les particules (`21b8`, `18c0` : 0 relevé, en 0.55, 0.56, 0.57 et 0.58, alors qu'elles tournent dans la vraie scène, `beck-055`). Image 200 de `beck-scene-28` : la même en 0.56 et en 0.57.
Donc pas un effet de la 0.57, mais **ces essais ne prouvent rien sur cette fumée, ni sur la vitesse de ces gros plans**. En 0.57, fumée et flammes visibles au théâtre (`rd176-theatre/photo-90.png`).
Les photos `p175-0/1` (avec et sans `fumee`) identiques ne montrent presque pas de fumée : à refaire sur un moment où elle remplit l'écran.

**0.58 livrée** (g178, 0.57 effacée de `ux0:`). `fin58.sh 178` : références identiques, `lieux=1` dans sept scènes de boss et `long178-1` (42 min 30, `bascule=200`) : 55 209 images,
0 erreur, 0 blocage, 0 [GAP], mémoire 97 à 110 Mo, 21,6 images/s en tout (21,7 pour `long176-1`), deux images de plus de 100 ms. Icônes vues sur la console (`long178-1/photo-1100.png`).
**Fumée, vraie comparaison** (`fumee58.sh`, console, même travail, contrôles identiques) : théâtre et miroirs, images 100, 200, 300, flammes et nuages plein l'écran (`port/images/fumee-0.58.png`) :
écart d'au plus 15/255 entre `fumee=0` et 1. GPU par image : théâtre 31,6 → 21,6 ms, miroirs 23,9 → 13,9. Seul le jetpack de Beck reste jamais rejoué.

**Pourquoi le rejeu de Beck est sans fumée (cherché le 2026-12-29).** Dans la vraie partie (`vita-logs/partie-055`, 780 à 1 290 s), `21b8` et `18c0` tournent pendant toute la mission, combat compris ; dans les
rejeux (`story_checkpoint` 1 et 3, héros dans la zone XB03 au lieu de XB05), jamais. XB01 à XB08 sont les zones du même stade. Le départ normal de la mission (`story_checkpoint=0`, `bk-0`) reste sur
« CHARGEMENT EN COURS » au Mac. Piste non essayée : jouer l'entrée normale depuis la ville (`move:` jusqu'au stade) à partir d'un état d'avant la mission.

### Parties de l'utilisateur en 0.58 (2026-12-29, `vita-logs/partie-058`, 1 308 s puis 1 448 s)

0 erreur, 22,0 et 22,4 images/s, `lieux=1`. Shocker (XD01, 301 s) : 23,7 images/s, la plus lente mesure 16,0. À partir de 362 s il baisse foule et circulation à 50 %, juste après une chute à 9,2 images/s.
**Chute à comprendre : la logique du jeu, cœur principal seul.** `log-precedent` 340-350 s (images de 138 à 166 ms) et `log` 465-475 s (108 à 116 ms, avant d'entrer dans C21I01) : 60 à 70 % des relevés dans
`102D68` (appelé en 3A8994) → `22DDD4` → `236040` → `2B6320` → `235A10` → `3C2204` → `3D1B10`, `3D680C`, `3D8CB4`, `3E29C0`. Avec 0 voiture et 4 ou 5 piétons : ce n'est pas le nombre. Un objet qui avance et cherche
ce qu'il touche ? À vérifier. Jamais vu dans `joue57`, `partie-055` ni aucun essai de `vita-bench`. La mini-carte (379B98) n'est pas dans cette chaîne.

**Corrigé dans la 0.59 (voir plus bas)** : ce n'est pas un objet qui avance, c'est la toile, simulée comme une corde.

## 0.59 : les toiles cherchent les murs point par point

L'utilisateur, sur les chutes de ses parties en 0.58 : « je me balançais juste hyper vite à travers la ville et ça chutait drastiquement ».

- **Le jeu** : `3C2204(corde, dt)`. Corde = {+0 vecteur de points de 56 octets (**6 points**), +8 frottement, +12 longueur d'un maillon, +16 poids, +28 tours de relaxation, +32 contacts oui/non} ; point = {+4 position,
  +16 ancienne, +28 vitesse, +40 accélération, +52 fixé}. Quatre cordes réservées en `1B971A8` (pointeurs en `B2E610`, tous les 16 octets) ; dans les états de la ville, trois servent à tour de rôle (la quatrième toile remplace la première),
  la quatrième place reste vide.
- **Le coût** : une seule recherche du décor dans la sphère qui entoure toute la toile (`3D0948`), puis `3D1B10` essaie chaque point contre toute la liste, alors qu'il ne retient que ce qui est à moins de 10 cm (rayon en `65C7DC`).
  Mesuré sur la console, par toile : 0,2 à 0,9 ms pour une sphère de 7 à 22 m, 6 ms à 80 m, 32 ms à 200 m.
- **La correction** (`eerecomp/ee_webs.h`, appels détournés par `CALLS` dans `ee2c.py`) : à partir de 12 m, une recherche de 50 cm autour de chaque point, puis le test du jeu lui-même. 0,2 à 0,6 ms par toile quelle que soit la sphère.
- **Reproduit** : `toiles_min=200` (sphère forcée) sans la correction donne 9,2 images/s au pire et 94 images de plus de 100 ms en 40 s, comme dans le journal de l'utilisateur (9,2) ; avec, 19,4 à 24,9 et aucune. **La taille réelle de la sphère chez lui
  n'a pas été vue** : elle est déduite du coût. La ligne `[WEBS]` du journal la donne désormais.
- **Comparé** (`toiles_controle=1`, les deux méthodes à la suite) : 3 555 points sur la console, 668 contacts, 0 différence.
- **Pièges** : pas de fin de tranche ni d'appel système au milieu d'un point (personne ne saurait y revenir) : `ee_quota` est gonflé puis rendu, et si la réserve de cases (`5E4028`, blocs de 128) a moins de 64 cases libres, la toile suit la méthode du jeu.
  `3D1B10` lit s0 avant de s'en servir : il faut y remettre une adresse. Sans cela, sorties au milieu et plantage dans le simulateur (g180, g181).
- Options d'essai : `toiles=<m>` (0 : jamais), `toiles_min=<m>`, `toiles_controle=1`.
- **Références** : cinq des six mots de contrôle changent, parce que le jeu finit ses calculs plus tôt (la suite se décale). Preuve (g186) : `toiles=0` redonne les quatre anciens mots, et `toiles_controle=2` aussi
  (la nouvelle recherche tourne, comparée, mais seul le temps de l'ancienne est compté ; 2 640 points, 0 différence). **Nouveaux mots** (`reserve=0`, ombres=0) : nanto-d 5B36BECC, livraison-b 5C331B79, nanto-b 5C8A57E6, nanto-a 5B8B3972 ;
  ombres=1 : nanto-a 5CAAFFC9, devant-c 59A2433D (inchangé). Avec `toiles=0`, les anciens.
- **Tests de la 0.59 (g185)** : sept lieux fermés, démarrage à froid, `compteurs` 1060/2110/4262, 0 erreur ; 42 min 30 : 55 545 images, 21,7 images/s, 1 % les plus lentes à 15,0, 0 blocage, mémoire 98 à 108 Mo ;
  toiles : 8 ms au pire, sphère de 36,5 m au plus.
- **Piste** : une seule image de 138 ms dans cette partie (2 137 s), cœur principal, sans toile : `422764` → `4216AC` → `41FE4C` → `41EB30` → `41D5A0`. La même famille apparaît dans une des images lentes de l'utilisateur en 0.58.

### La 0.59 jouée par l'utilisateur (2026-12-30, 2 h 09, puis 2027-01-01, 40 min)

Histoire principale terminée. 165 993 puis 52 773 images, 21,9 et 22,3 images/s en ville, 1 % les plus lentes à 11,1 et 13,9, aucun plantage.
Toiles jusqu'à 694 m, puis 1 725 m, sans chute : la correction de la 0.59 est confirmée en jeu. Journaux : `vita-logs/partie-059/`.
Restait : deux passages à 10 images/s (2 591-2 637 s et 4 392-4 397 s), et un programme graphique absent du paquet.

## 1.0 : les mouvements déjà ouverts restent en mémoire (g187-g193, 2027-01-01)

**Ce que fait le jeu.** Les animations sont compressées (environ 1 Ko pour 50 images) et ouvertes par blocs de 50 images au plus (5 à 20 Ko, `4FED08`, appelé
par `4FF30C`) dans une réserve de **180 Ko** (`60A8E8` : allocateur, le plus ancien, le plus récent ; taille `2D000` dans l'objet `686F80`). Elle est pleine
dans les 37 états enregistrés (10 à 26 blocs). Quand il faut de la place, le bloc utilisé il y a le plus longtemps part. Si les personnages présents en demandent
un peu plus, chaque bloc part juste avant de resservir, et tous sont rouverts à chaque image : 2 à 5 ms chacun sur la console, jusqu'à 150 ms par image.

**Ce qui change** (`src/anims.cpp`, crochets en `4FED98` et `4FF194`) : 6 Mo de blocs ouverts restent dans la mémoire de la Vita. Le jeu prend toujours sa place
dans sa réserve, puis le contenu est recopié (0,06 ms). Un bloc n'est rendu que si tout ce qui a servi à le faire est resté le même, octet pour octet : en-tête
et valeurs de base du mouvement, squelette, valeurs par défaut, données compressées. Leur fin est lue sur la pile du jeu (`sp+28`, `+16`/`+20` ou `+44`/`+48`).
Le temps PS2 qu'aurait pris l'ouverture est compté comme avant (`ee_added` dans `ee_host.c`), même quand des interruptions ont coupé l'ouverture : mesuré à 3 instructions près
(132 617 et 132 620). Le mot `clip + 60` est laissé de côté : c'est le nombre de personnages qui s'en servent, il change sans arrêt (g189 rouvrait pour rien).

**Preuve.** `mouvements=0` : mot de contrôle de la 0.59 (nanto-d 5B36BECC). Réserve du jeu réduite à 90 Ko (`mouvements_place=90`) : le même mot, 5B44FA7F, que
les blocs soient recopiés (`mouvements=1`) ou rouverts et comparés (`=2`). Le jeu laisse dans les blocs des trous qu'il n'écrit jamais (quatrième nombre de
certains vecteurs) : pour les reconnaître, `=2` remplit la mémoire de travail de A5 puis de 5A, un octet n'est un trou que s'il a pris les deux valeurs. Sur la
console avec 64 Ko (ville, théâtre, deux combats d'Octopus) : **6 027 blocs comparés, 0 différence** (g193).

**Gain**, embouteillage provoqué (64 Ko, 60 s en ville, nanto-b) : les 5 % d'images les plus lentes passent de 14,8 à 17,5 images/s, les 1 % de 13,3 à 15,8 ;
presque plus rien n'est rouvert. Sans embouteillage, rien ne change.

**Programmes graphiques** : `10c1f`, `13489` et `13549` ajoutés à `shacc/keys.txt` (trouvés dans `ux0:data/sm2vita/shaders/` et le journal : la console avait dû
les compiler). 379 programmes.

**Outils** : `construis.sh <nom>` (tout le paquet, copies dans `versions/`), `essais-finaux.sh <nom>`, `patches/exporte.sh` (changements de Play!).

**Essais de la 1.0** (g193, `essais-finaux.sh`) : six scènes de référence, sept lieux fermés, départ à froid, trois horloges avancées : 0 erreur. Mots de contrôle :
nanto-d 5B36BECC, nanto-a 5CAAFFC9 et devant-c 59A2433D (ombres) inchangés ; livraison-b 5C3319FE, nanto-b 5C8A5896, nanto-a 5B8B396B : ce mot est un nombre
d'instructions, l'écart avec la 0.59 est de 379, 176 et 7 sur 1,5 milliard (l'arrondi du temps des blocs coupés par une interruption). Avec `mouvements=3`, qui ne
garde que les autres, ou `=0`, les anciens mots reviennent. Partie de 42 min 30 : 55 435 images, 21,7 images/s, 1 % à 14,2, aucun blocage, mémoire à 117 Mo au plus,
206 mouvements ouverts et 2 637 recopiés. 10 images de plus de 100 ms (2 en 0.59) : lectures de la carte mémoire de 438, 363 et 258 ms, et quatrième cœur pris par le
système vers 857 s ; aux mêmes moments les recopies prennent moins de 1 ms.

**Pistes après la 1.0** : `422764` (images de 120 à 140 ms, rares) ; préparation de l'affichage par le jeu (15 à 22 % du fil principal) ; coupures de 0,5 à 0,86 s quand un
combat d'Octopus recommence ; délai entre les boutons et l'écran, à mesurer.

### Après la 1.0 : tout refaire depuis le disque, en une commande (`fabrique.sh`, 2027-01-01)

**But** : que chacun puisse fabriquer son VPK avec son propre disque, sans rien distribuer du jeu. Il fallait se passer des captures faites à la main.

**Les programmes VU1 sont dans l'exécutable** : section `.vutext`, 140 paquets VIF `MPG` (adresse dans la mémoire de programme, longueur, code) qui se suivent en
40 ensembles. Les 165 programmes capturés y sont tous, à l'octet près ; 4 ensembles n'ont aucune traduction automatique (18, 21, 28, 33 ; le 21 est celui des ombres,
écrit à la main). Les sections `.DVP.overlay` donnent les mêmes adresses mais sont vides.

**Le second processeur** : ses blocs viennent de cinq modules du disque, déplacés au chargement (`LIBSD` 12700, `SDRDRV` 1C100, `SIO2MAN` 1E600 et 153400, `LIQUID_F` 1FE00,
`PADMAN` 154C00). En refaisant les relocations : 2 154 blocs sur 2 201. Les 47 autres : le petit système écrit par Play! (28) et des sauts vers les fonctions d'un autre
module (19, deux instructions).

**`ps2/port/recette/`** : `disque.py` (lit l'ISO, l'exécutable, les modules), `releve.py` (captures -> `recette.json`, à relancer quand on en ajoute), `applique.py` (ISO ->
tous les fichiers tirés du jeu, avec contrôle du disque par SHA-1), `profil.tar.xz` (compteurs du compilateur, `pgo/`), `compare.py` (deux constructions sont-elles
le même programme ?).

**Trouvé au passage** : dans mon dossier, `slow0000b.c` (chemin lent des volumes d'ombre) datait d'avant une correction de `vu1gen.py` : il ne notait pas l'adresse de
reprise (`pad[0] = 1460`). Sans effet connu : le jeu relance toujours ce programme à l'adresse 0. C'est le seul écart de source avec la 1.0 (g193).

**Vérifié dans une copie neuve** (seulement ce que git prend, et l'ISO) : `fabrique.sh` donne un programme identique, octet pour octet, à celui du projet (36 Mo chargés en
mémoire, `compare.py`), au numéro de construction près (une empreinte des fichiers objets, qui contiennent les chemins). Durées sur ce Mac (10 cœurs) : code du jeu
884 s (un seul fichier, `ee_code037.c`, prend plus de 10 min), émulateur 160 s, cache et VPK 131 à 143 s, le reste moins d'une minute : ~20 min.

**Le profil dépendait du dossier** : GCC nomme les fonctions non publiques (lambdas surtout) par une empreinte du chemin complet de leur fichier. Ailleurs que dans mon
dossier, 19 fichiers de l'émulateur sur 191 (`GSHandler`, `Vif`, `IPU`...) perdaient une partie de leur profil. `profil_cc.py` compile tout sous `/sm2vita`, et `pgo/core` a été
converti à ces noms (228 fonctions) : 191 fichiers sur 191 identiques à la 1.0.

**Pas encore fait** : Windows, et une appli autour. `ee_code037.c` décide du temps total : à couper si on veut aller plus vite (le code changerait, donc tests à refaire).
Trois ensembles VU1 jamais vus en jeu (18, 28, 33) pourraient être traduits d'avance.

**Essais sur la console du paquet fait depuis le disque** (`disque`, 2027-01-01) : six scènes de référence identiques, sept lieux fermés, départ à froid, trois horloges avancées :
0 erreur. Pas de partie de plus de 36 min avec ce paquet-là (celle de 42 min 30 a été faite avec g193, même code).

### La fumée du jetpack de Beck absente de mes essais (vu par l'utilisateur, 2027-01-01) : c'était ma scène, pas le portage

`beck-scene-4` était une scène forcée (mission lancée par ses variables). Beck y vole sans fumée, sur la console comme sur le Mac, et aussi avec Play! d'origine sans aucune de
mes traductions. Les deux effets (`PS_XBJETHOVER`, `PS_XBJETTRAIL`) existent, sont à la bonne place et avancent à chaque image, mais ne sont attachés à aucune zone du décor
(`+0x70` = 0) : le jeu ne dessine que ce qui est dans une zone. Quand Beck bouge, le jeu recalcule sa zone mais pas celle de ses effets (`343B44` répond toujours 0) : ils
gardent celle de leur création. Pourquoi ils n'en reçoivent pas au départ forcé : pas trouvé (le lieu y est XB03, et XB05 dans la vraie partie).

**Scène réparée** : `zone:<nom>` dans `maccheck` met ces effets dans la file du jeu des objets dont la zone est à chercher (`5E48F8`, nombre `5E5300`) ; le jeu leur trouve la zone
1B629C0 et dessine halo, traînées et fumée. État gardé : `maccheck/st-boss/beck-fumee.zip` (script `bk-fum.txt`, à partir de `st-boss/beck-vol.zip`), qui remplace `beck-scene-4` dans `essais-finaux.sh`.

**Sur la console**, 0 erreur. `21b8` 50/s et `18c0` 126/s, comme dans l'arène de la vraie partie de l'utilisateur en 0.55 (environ 50 et 125) : elle y était donc bien dessinée.
Même travail, `fumee=1` 32,1 ms par image et `fumee=0` 35,9 ; image 180 identique à 7/255 près. En jeu normal : 25 images/s, 1 % à 14,9 (12 s mesurées seulement).

**Piège de `banc.sh`** : une photo demandée après la fin de la mesure rendait celle d'un essai plus ancien. Les photos demandées sont maintenant effacées avant chaque essai.

### La fabrication sous Linux et sous Windows (demandé par l'utilisateur, 2027-01-01)

`fabrique.sh` marche maintenant sur Mac et sous Linux (PC et ARM). Windows passe par son Linux intégré (WSL) : on glisse l'ISO sur `fabrique.cmd`, qui appelle
`recette/windows.sh` deux fois (`outils`, en root, installe les paquets qui manquent ; `fabrique` copie le projet dans `~/sm2-vita`, lance `fabrique.sh` et rapporte le VPK).

**Ce qui n'allait que sur Mac** :
- VitaSDK : même version et même jour pour chaque système, avec son SHA-256 (`sdk()` dans `fabrique.sh`).
- Play! prenait la Vita pour un PC (`-msse2`) : `-DTARGET_PLATFORM_UNIX_ARM=ON` dans `corebuild.sh`.
- L'ordre des fichiers donnés à l'éditeur de liens venait de `find` et de la langue du système : mêmes fonctions, mêmes tailles, mais pas aux mêmes adresses. `vpk.sh` donne
  maintenant la liste dans l'ordre de la 1.0.
- `xargs` de Linux lance sa commande même sans rien à faire ; `dispatch_apply` et `arc4random_buf` dans le simulateur ; 170 s au plus pour le cache (3 600 maintenant, il
  s'arrête tout seul).
- Un compilateur prend jusqu'à 1 Go : `fabrique.sh` en lance moins si la mémoire libre est petite.


**Essais** (dossiers neufs, avec seulement ce que git contient et l'ISO) : Ubuntu 24.04 ARM sous Docker, programme, `jit.bin` et `shaders.bin` identiques au paquet `disque` du Mac,
~17 min. Ubuntu 24.04 x86-64 (Rosetta, M1 Pro, 6 compilations à la fois), par `recette/windows.sh` et depuis un dossier dont le nom a une espace : 36 min, `jit.bin` et `shaders.bin`
identiques, 4 instructions différentes sur 36 Mo, dans `f_003CCC7C` : GCC pour PC échange deux cases de la pile (`sp+152` et `sp+156`, deux écritures et deux lectures), le
calcul est le même. ~1,3 Go sur le disque. Mac refait après les changements : identique.

**Pas essayé** : `fabrique.cmd` lui-même sur un vrai Windows (glisser l'ISO, recherche de WSL, chemin traduit par `WSLENV`), et le VPK du PC sur la console.

### Les langues du disque (question de l'utilisateur, 2027-01-01)

`38D458` choisit la langue au démarrage, d'après `SKU` dans `GAME.INI` : `SLUS-20776` et `SLES-52493` -> anglais (0), `SLES-52447` -> italien (5), `SLES-52372` (notre disque) -> la
langue de la console PS2, mais seulement espagnol (3 -> 4) ou allemand (4 -> 3) ; tout le reste, anglais et italien compris, donne le français (2). Langue du jeu : `5E27CC`
(`5E2610` = déjà choisie). Le portage ne règle pas `system.language` (0, japonais) : donc toujours le français, sans question, même sur une carte mémoire vide.

Essais sur le Mac (carte vide) : `system.language` = 3 -> espagnol, 4 -> allemand, 1, 2 et 5 -> français. `5E2610=1` et `5E27CC=0` au démarrage -> menus en anglais.
**Textes** : les cinq langues sont sur le disque. **Voix** : français, allemand et espagnol seulement (`STREAMS_VOICE_FR/_DE/_ES`, 330, 318 et 314 Mo ; 44 banques de voix
chacune, aucune en anglais ni en italien). Forcer l'anglais donnerait donc un jeu sans voix, sauf à garder celles d'une autre langue : pas essayé. Les voix anglaises sont sur
`SLES-52493` ou `SLUS-20776`, que `fabrique.sh` refuse pour l'instant.

**Le disque US comme source des voix anglaises (comparé le 2027-01-01, ISO de l'utilisateur, `SLUS-20776`)** : `SOUNDS.PAK` y a le même format. Ses 59 banques communes sont
identiques octet pour octet à celles du disque européen ; 46 banques `_EN` prennent la place des 46 `_FR`, `_DE`, `_ES` (614 Mo). Les 8 092 répliques françaises y sont toutes, sous le
même nom (31 en plus). Cinématiques (`STREAMS_SCENE`, 72) : 58 de même durée à 0,1 s près, 8 avec plus de 1 s d'écart, 2,9 s au plus (`SA09_MISSPLAY`).
Format d'une banque : `WAVEBK11`, +16 taille de l'en-tête, +64 nombre, +68 table (40 octets : nom, drapeaux, taille, échantillons, ..., position, fréquence), +96 taille des noms,
+100 noms. Les positions des banques comptent après l'en-tête du PAK (`+24`).

**Essai sur le Mac** : ISO européenne avec le `SOUNDS.PAK` US à la place du sien, `5E2610=1`, `5E27CC=0` : menus, chapitre et tutoriel en anglais ; `NATUT001_EN` puis
`NATUT002_EN` reconnus dans le son enregistré (110,4 s et 125,9 s). Le suffixe des voix vient de `3BACBC` (EN, PL, FR, DE, ES, IT), celui des textes de `3BAD30` : deux réglages
séparés sont possibles.

### 1.1 : la langue des textes et celle des voix (2027-01-02)

`src/languages.cpp`. Options `textes` et `voix` (0 anglais, 2 français, 3 allemand, 4 espagnol, 5 italien), deux lignes de la page RÉGLAGES (ex-GRAPHISMES), lues au démarrage.
- **Textes** : entre le chargement du programme et sa première instruction, `5E27CC` = la langue et `5E2610` = 1 (déjà choisie). **Voix** : les deux lettres de `65C3A0 + 8 × langue` (EN, PL,
  FR, DE, ES, IT) sont remplacées par celles des voix ; rien d'autre que `3BACBC` ne les lit. Aucun code du jeu n'est changé. Français + français : rien n'est écrit du tout.
- **Voix anglaises** : `disc_stream.cpp` lit `SOUNDS.PAK` par morceaux, comme s'il était celui du disque US : son en-tête et ses 46 banques `_EN` viennent d'un autre fichier, les 59 autres
  banques de l'ISO européenne. Ce fichier : `voix-anglaises.bin` (614 Mo, `recette/voix.py`, ou `fabrique.sh` avec les deux ISO), ou l'ISO US entière dans `us/`. `maccheck/voix-essai.cpp`
  compare les 1 041 152 000 octets vus par le jeu à ceux du disque US (identiques, dans les deux cas) et vérifie que les fichiers coupés ou étrangers sont refusés.
- **Piège des sauvegardes** : le titre écrit dans `icon.sys` est « Spider-Man 2 » en anglais (`661CB8`), « Spider-Man 2(tm) » ailleurs (`661CC8`), et le jeu refuse une carte dont le titre
  n'est pas le sien (LOAD FAILED). Le même titre partout : une sauvegarde française se charge en anglais, et l'inverse (`maccheck/langues-carte.txt`, `langues-ecrire.txt`).
- **Cinématiques** : là où l'anglais et le français diffèrent le plus (`SA09`, `SA15`, `SA18`, `REACTOR`), la durée anglaise est exactement l'allemande et l'espagnole. Hors logo Treyarch
  (-2,7 s), il reste 1,6 s au plus (`SA98_CATFUN`).
- Mac, nouvelle partie jusqu'au narrateur, onde sonore reconnue : textes FR + voix EN, EN + FR, IT + ES, et sans option (FR + FR). `maccheck/voix.sh` fait l'ISO d'essai, `langues.txt` le scénario.
- **Piège de maccheck** : sans `SM2_LIMIT=1`, un appui de 200 ms dure plusieurs fois plus longtemps dans le jeu, et le héros peut rester dans une pose (bras levés). À vitesse réelle, le code
  d'origine, celui de la 1.0 et celui-ci font pareil. Juger les mouvements seulement avec `SM2_LIMIT=1`.
- **Console** (`vita-bench/langues.sh`, build `v11b`, `son_fichier=1` garde le son sorti dans `banc/son.raw`) : démarrage complet textes EN + voix EN, 24,8 images/s sur 200 s, `NATUT001_EN` et
  `NATUT002_EN` reconnus (66 et 65 fois le hasard, 15 au plus pour une autre langue) ; départ d'un état, EN + EN : 36 et 40 fois ; FR + EN : 31 et 41 fois. Aucune erreur. Le journal donne les Ko
  lus dans le second fichier. Premier envoi des 614 Mo coupé en route (Wi-Fi) et fichier perdu : vérifier la taille après la copie (613 689 344 octets).
- **Essais de livraison sur la console** (`essais-finaux.sh v11b tout`, 2027-01-02) : les six mots de référence sont les mêmes que ceux de la 1.0, sept lieux fermés sans erreur, trois
  passages `compteurs=` sans erreur. Démarrage à froid : seulement l'attente de 3,6 s déjà présente dans la 1.0. Passage long de 42 min 54 s (`long-v11b`) : 0 erreur, 55 873 images en ville,
  21,8 images/s en moyenne, 1 % les plus lentes à 14,8. Sur les photos, le pilote automatique est dans le même restaurant à 25 et 31 min : la ville n'a pas été parcourue tout du long.
- **Voix anglaises, parties plus longues sur la console** : 10 min dans le tutoriel (`anglais-v11b`), puis 8 min en ville ouverte (`anglais-ville-v11b`, 4,4 Mo de voix lus en 61 tranches de
  5 s sur 96, en partie dans l'eau) : 0 erreur, aucune attente de plus de 16 ms sur la carte. Le départ en ville vient d'une copie de la sauvegarde de l'utilisateur, faite en français, chargée en
  anglais par le menu (`maccheck/langues-ville2.txt`, état `st-langues/ville-en.zip`, hors git). Piège : le dossier de la carte mémoire de `maccheck` est écrit en entier dans
  `playdata-*/Play Data Files/config.xml` ; une copie du dossier continue de lire l'ancienne carte tant que ce chemin n'est pas changé.
- **Livrée le 2027-01-02** : `v11b`, sha1 `ae7a46f0`, `a-installer/sm2vita.vpk` et `ux0:/sm2vita-1.1.vpk`. Pas vérifié : une cinématique entière regardée jusqu'au bout avec les voix anglaises,
  la fabrication sur un vrai Windows.
- **Sonde** (`ps2/probe`) : un état est maintenant pris ou remis par le fil de l'émulateur (`patches/0006-play-libretro-state.patch`, après les autres ; `build-retro` à refaire). Avant,
  `retro_serialize` travaillait pendant que ce fil tournait, et l'état pouvait planter au chargement. `SM2_SHOT_VBL=1` met les balayages écoulés dans le nom des captures.
