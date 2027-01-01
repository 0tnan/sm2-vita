# sm2recomp — Spider-Man 2 (Xbox) recompilé pour macOS

Projet de jeu XboxRecomp (v0.18.0, MIT) pour l'exécutable de ton disque
(`../iso/`). Les fichiers du jeu (`game/`) restent en local et ne sont jamais
redistribués.

## Construire et lancer

```sh
./regen.sh                          # XBE -> C dans src/recomp/gen (~70 s, cache disasm)
cmake --build build -j10            # -O0, ~10 s
cmake --build build-rel -j10        # -O2
RECOMP_AC97_READY=1 RECOMP_PB_EXEC=1 RECOMP_VBLANK=paced ./build/sm2recomp
```

Utile : `RECOMP_FB_DUMP=runs/fb/f RECOMP_PB_REPORT_MS=3000` (une image BMP
toutes les 3 s), `RECOMP_WATCHDOG_SECS=N`, `RECOMP_USB=1` +
`RECOMP_PAD_LIVE=fichier` (manette pilotée en ajoutant des lignes `start`,
`a`, `down`… au fichier).

Session pilotée : `./live.sh [secondes] [build]` (images dans
`runs/live/fb/`, manette via `runs/live/pad.txt`). Chemin jusqu'à la ville,
en attendant quelques images entre chaque appui : `start` (écran titre),
`y` (nom PLAYER 1), `a` (balancement normal), puis `a` deux ou trois fois
pour passer les cinématiques. `rt+lup:20000` = se balancer tout droit.

## Mesure du coût CPU (build-icount)

```sh
../.venv/bin/python -I tools/icount_instrument.py \
    ../upstream/XboxRecomp/tools/disasm/output/asm src/recomp/gen src/recomp/gen_icount
cmake -S . -B build-icount -DCMAKE_BUILD_TYPE=Release -DSM2_GEN_DIR=$PWD/src/recomp/gen_icount
cmake --build build-icount -j10
SM2_ICOUNT_MS=1000 SM2_NODRAW_FILE=runs/live/nodraw SM2_PACE_FILE=runs/live/pace \
SM2_BBDUMP_FILE=runs/live/bb ./live.sh 2400 build-icount
```

Chaque bloc de base compte ses instructions x86 (par thread, boucles
d'attente à part), et une ligne `[ICOUNT]` par seconde donne les compteurs
et les flips. En ville : `touch runs/live/nodraw runs/live/pace` coupe le
rastériseur et cale les flips sur la vblank comme D3D (le jeu tourne alors
à sa vraie cadence, 30 images/s). `touch runs/live/bb` écrit un instantané
des compteurs par bloc. Puis :

- `python3 tools/icount_delta.py runs/live/err.txt last 20` : instructions
  par image et par seconde, par thread.
- `tools/build_vita_arm.sh` (≈10 min) compile le C généré pour le Cortex-A9
  (vitasdk, Thumb-2, -O2, sans TLS), et `tools/vita_ratio.py` croise deux
  instantanés avec ce code ARM.

La synchro vblank activée dès le démarrage (`RECOMP_FLIP_PACING=edge`)
empêche l'écran titre de prendre Start : on navigue sans, puis on l'active
à chaud.

## Chiffres (2026-11-25)

- XBE : XDK 5849, 13 sections, 120 imports noyau, point d'entrée 0x00390910.
- 25 831 fonctions, toutes traduites (0 échec) ; 2,8 M lignes de C (110 Mo).
- 10 instructions système non traduites (cli/sti/sgdt/ljmp dans le code bas
  niveau de l'XDK, insb, aas), jamais atteintes jusqu'ici.

## État

Démarre → bibliothèque C, threads, sauvegardes → Direct3D → DirectSound (APU
émulée) → streaming de `AMALGA_XB.PAK` et des banques de son → vidéos
Activision / Treyarch → écran titre → saisie du nom → choix du balancement →
cinématique (statue de la Liberté) → **en jeu dans la ville** (HUD, tutoriel,
balancement entre les immeubles). Captures dans `captures/`.

Avec le rendu : ~1 image/s en ville (rastériseur logiciel). Sans rendu, le
jeu lui-même tourne à ~290 images/s sur le Mac.

Défauts visibles : Spider-Man n'est pas dessiné (modèles skinnés), textes du
tutoriel vides, `TUTORIAL_00*.WBK` absents du disque.

## Corrections apportées

1. `seeds/manual_seeds.json` : 0x00444620 (XPP, code après des tables de
   données ; le balayage linéaire s'était décalé). Avec une graine, le
   désassemblage prend ~30 min au lieu de 75 s : `regen.sh` garde le cache.
2. `src/recomp_manual.c` : habillage de `sub_003C46B0` (D3D_BlockOnTime) qui
   donne à l'exécuteur l'adresse du sémaphore GPU (`*(device+0x30)`, device à
   `[0x003CF198]`). Sans ça : attente infinie au premier Present.
3. `src/main_posix.c` : `xbox_SetDeferredIoApc(1)`. Les routines de fin de
   lecture tournaient dans NtReadFile, avant que le streamer ait marqué la
   requête « en cours » → attente infinie sur la première lecture du pack.
4. `patches/0001-…` (appliqué à `../upstream/XboxRecomp`) : le parcours du
   pushbuffer suivait des JUMP/CALL hors des 64 Mo de RAM et faisait planter
   l'hôte après les vidéos d'intro.
5. `src/main_posix.c` : appel de `xbox_OhciInit()`. Le pilote manette (XPP)
   est lié statiquement et parle directement aux contrôleurs USB OHCI : sans
   eux, pas de manette.
6. `patches/0002-…` : hooks de mesure dans l'exécuteur (compteur de flips,
   draws sautés, synchro vblank changeable à chaud).

## Résultat de la mesure (2026-11-25)

En ville, tutoriel, en se balançant, synchro vblank (30 images/s) :

- Thread de jeu : 3,6 M d'instructions x86 par image (3,3 M à l'arrêt).
  Autres threads : 0,02 à 0,3 M (son, DPC). Le coût par image est à peu près le même
  à 4, 30 ou 290 images/s (à 10 % près).
- Répartition : code du jeu 84 %, Direct3D 16 %, son/manette < 1 %.
- Mélange dynamique : entier 77 %, SSE 21 %, x87 2 %.
- Sur Xbox, ~110 M instructions/s, soit 15 à 21 % du Pentium III 733 MHz.
- Code ARM produit pour la Vita : 6,2 instructions par instruction x86
  (pondéré par l'exécution, statique). Calibré sur les micro-bancs, le vrai
  rapport dynamique est plutôt de 4 à 6.
- Vita, recompilation telle quelle : 14 à 22 M instructions ARM par image,
  soit 1,1 à 2,1 cœurs Cortex-A9 à 444 MHz (IPC 0,7 à 0,9) pour le seul thread de jeu.
  **Pas viable à 30 images/s.**
- Avec un recompilateur taillé pour ARM (registres x86 en registres ARM,
  drapeaux éliminés, XMM en NEON, E ≈ 1,5 à 2) : 40 à 70 % d’un cœur.
  Plausible côté CPU, mais c'est un compilateur à écrire, et il reste le GPU
  (NV2A → GXM) et le son.

Données : `runs/profile-city/` (instantanés `bb.*.bin`), `runs/icount-*`.

## Prochaine étape

Rien n'est lancé. Pistes : scènes plus lourdes (combat, rues chargées) pour
la marge ; corriger les modèles skinnés et les textes ; ou prototyper un
lifter ARM sur les 25 fonctions les plus chaudes (`tools/vita_ratio.py`).
