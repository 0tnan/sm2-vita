# Spider-Man 2 sur PS Vita

Portage de la version **PS2** de *Spider-Man 2* (2004, disque européen SLES-52372) sur PS Vita.
Le jeu se joue du début à la fin : l'histoire principale a été terminée sur la console avec la version 0.59.

**Le jeu n'est pas fourni.** Il faut son propre disque PS2. Ce dépôt ne contient ni l'image du disque, ni les
fichiers du jeu, ni le code qui en est traduit.

*In English: a PS Vita port of the PS2 version of Spider-Man 2 (European disc). The game's MIPS code is translated to C
ahead of time, its VU1 programs are rewritten in NEON or moved to the GPU, and the rest of the console comes from the
[Play!](https://github.com/jpd002/Play-) emulator. You need your own disc; no game data is included. Texts can be in English;
English voices also need your own American disc (SLUS-20776). The notes are in French.*

## Où ça en est

| | |
|---|---|
| Version | 1.1 |
| Vitesse en ville | environ 22 images/s en moyenne sur une vraie partie de 2 h. Le jeu européen plafonne à 25 |
| Vitesse du jeu | 100 % de celle de la PS2 : quand la console ne suit pas, des images sautent, le jeu ne ralentit pas |
| Affichage | 960 × 544, anticrénelage ×4 |
| Son, vidéos, sauvegardes | fonctionnent |

En plus du jeu d'origine : une page de réglages graphiques dans le menu pause (foule, circulation, détail, distance,
ombres, anticrénelage, rythme des images), le choix séparé de la langue des textes (français, anglais, allemand, espagnol,
italien) et des voix (les mêmes sauf l'italien ; l'anglais demande aussi le disque américain) et, en option, les lieux de
la grande carte sur la mini-carte. Sans y toucher, le jeu fait exactement les mêmes calculs que sur PS2.

## Jouer

Il faut une PS Vita avec HENkaku, le plugin CapUnlocker (conseillé) et `libshacccg.suprx`.

1. Installer le VPK avec VitaShell.
2. Copier l'ISO européen dans `ux0:data/sm2vita/`.
3. Lancer « Spider-Man 2 ».

Le détail, les commandes et tous les réglages sont dans [le manuel](a-installer/LISEZMOI.md). Le VPK n'est pas dans ce
dépôt : il contient du code traduit du jeu.

## Comment ça marche

La Vita est trop lente pour émuler une PS2 de façon classique. Ce portage part de Play!, puis remplace une à une les
parties lentes par du code fait pour ce jeu.

- **Le code du jeu** (processeur principal, 14 031 fonctions) est traduit en C à l'avance par
  [`ee2c.py`](ps2/eerecomp/ee2c.py), puis compilé pour la Vita. Plus rien n'est traduit pendant la partie, sauf de rares restes.
- **La géométrie** (programmes de l'unité vectorielle VU1) : les plus lourds sont réécrits à la main en NEON
  ([`hand*.c`](ps2/port/vu1)). Les immeubles, le sol, les passants et la fumée sont calculés par la puce graphique.
- **Le dessin** passe par un moteur écrit pour la puce de la Vita ([`GSH_Gxm.cpp`](ps2/port/src/GSH_Gxm.cpp)).
- **Le son et le disque** (second processeur de la PS2) sont aussi traduits à l'avance.
- **Le travail est réparti sur quatre cœurs** : le jeu, la géométrie en deux moitiés, le dessin avec le son.
- **Quelques fonctions du jeu sont raccourcies** sans changer leur résultat : les toiles qui cherchent les murs
  ([`ee_webs.h`](ps2/eerecomp/ee_webs.h)), les animations déjà décompressées ([`anims.cpp`](ps2/port/src/anims.cpp)).

## Organisation

| Dossier | Contenu |
|---|---|
| `a-installer/` | le manuel (et le VPK, hors dépôt) |
| `ps2/eerecomp/` | le traducteur du code PS2 vers C |
| `ps2/port/` | le programme pour la Vita, sa construction et ses bancs d'essai |
| `ps2/port/src/` | le code propre au portage : dessin, son, fils, réglages, mini-carte |
| `ps2/port/recette/` | ce qui refait, à partir du disque, tout ce que le portage utilise du jeu |
| `ps2/port/sim/` | simulateur : lance le programme Vita sur un Mac ou sous Linux |
| `ps2/port/maccheck/` | compare les images du portage à celles de Play! |
| `ps2/patches/play-vita/` | les changements faits à Play!, avec les versions de départ |
| `ps2/vu/`, `ps2/gpu/` | étude des programmes VU1, versions NEON et puce graphique |
| `ps2/NOTES.md` | le journal complet : mesures, pistes abandonnées, erreurs et corrections |
| `ETUDE.md`, `sm2recomp/`, `bench/` | la première piste, la version Xbox, abandonnée car trop lente |

## Construire

Il faut l'image de **son propre** disque européen `SLES-52372` (voix françaises, allemandes et espagnoles ; le portage démarre en
français), environ 2 Go de libre et une connexion à internet.

**Windows 10 ou 11** : glisser le fichier `.iso` sur `fabrique.cmd`. La première fois, il demande d'installer le Linux
de Windows (WSL) : dans un terminal administrateur, `wsl --install -d Ubuntu`, puis redémarrer. Le reste s'installe tout
seul, et `sm2vita.vpk` arrive à côté de `fabrique.cmd`.

**Linux** (Ubuntu ou Debian ; PC ou ARM) :

```sh
sudo apt install zsh clang cmake make git curl python3-venv bzip2 xz-utils binutils
./fabrique.sh "Spider-Man 2 (Europe).iso"
```

**Mac** : les outils de développement d'Apple (`xcode-select --install`) et CMake (`brew install cmake`), puis la même
commande `./fabrique.sh "Spider-Man 2 (Europe).iso"`.

La commande vérifie que c'est le bon disque, télécharge une fois ce qui manque (VitaSDK, Play! à la bonne version, le
simulateur), traduit et compile le jeu, puis donne `ps2/port/sm2vita.vpk`. Relancée après une erreur, elle reprend où
elle s'était arrêtée. Le chemin du projet ne doit pas contenir d'espace (sous Windows, peu importe).

**Voix anglaises** (facultatif) : donner aussi le disque américain, `./fabrique.sh <jeu européen.iso> <jeu américain.iso>`.
`voix-anglaises.bin` (614 Mo) arrive à côté de `fabrique.sh` ; il se copie dans `ux0:data/sm2vita/`. Sans cette commande (sous
Windows par exemple), copier l'ISO américain entier dans `ux0:data/sm2vita/us/` donne le même résultat.

Tout ce qui vient du jeu est lu sur le disque. [`recette.json`](ps2/port/recette/recette.json) dit où : des adresses,
des tailles et des listes de registres, pas de code du jeu. Le profil du compilateur (`profil.tar.xz`) ne contient que
des compteurs.

Sans jaquette ni écran titre dans `ps2/port/images/`, la bulle a des images simples faites avec la police du menu.

Les étapes se lancent aussi une par une depuis `ps2/port/` : `vu1gen.py` (programmes graphiques), `iop/iop2c.py` (second
processeur), `eebuild.sh` (code du jeu), `corebuild.sh` (Play!), `sim/build.sh` (simulateur), `construis.sh <nom>` (VPK).
Les programmes de la puce graphique sont déjà compilés dans `shaders/` ; `shacc/build.sh` les refait, avec la
`libshacccg.suprx` de sa propre console.

## Essais

- `ps2/port/banc.sh` lance le jeu sur la console par le réseau (plugin vitacompanion) et rapporte les mesures.
  `VITA=<adresse>` choisit la console.
- `ps2/port/vita-bench/fix.sh` rejoue la même scène avec exactement le même travail, et donne un mot de contrôle :
  s'il change, le jeu n'a pas fait la même chose.
- Avant chaque version : scènes de référence, lieux fermés, démarrage à froid, puis une partie d'au moins 36 minutes.

## Licences et remerciements

- [Play!](https://github.com/jpd002/Play-) de Jean-Philip Desjardins, licence BSD à deux clauses. Les patchs de
  `ps2/patches/` en modifient le code et restent sous cette licence.
- Police Michroma, © 2011 The Michroma Project Authors, [SIL Open Font License 1.1](ps2/port/police/OFL.txt).
- [XboxRecomp](https://github.com/sp00nznet/XboxRecomp), licence MIT, pour l'étude de la version Xbox.
- VitaSDK, vitaGL et la communauté Vita pour la documentation.

*Spider-Man* est une marque de Marvel. *Spider-Man 2* a été développé par Treyarch et édité par Activision.
Ce projet n'est lié à aucun d'eux.
