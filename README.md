# Spider-Man 2 sur PS Vita

Portage de la version **PS2** de *Spider-Man 2* (2004, disque européen SLES-52372) sur PS Vita.
Le jeu se joue du début à la fin : l'histoire principale a été terminée sur la console avec la version 0.59.

**Le jeu n'est pas fourni.** Il faut son propre disque PS2. Ce dépôt ne contient ni l'image du disque, ni les
fichiers du jeu, ni le code qui en est traduit.

*In English: a PS Vita port of the PS2 version of Spider-Man 2 (European disc). The game's MIPS code is translated to C
ahead of time, its VU1 programs are rewritten in NEON or moved to the GPU, and the rest of the console comes from the
[Play!](https://github.com/jpd002/Play-) emulator. You need your own disc; no game data is included. The notes are in French.*

## Où ça en est

| | |
|---|---|
| Version | 1.0 |
| Vitesse en ville | environ 22 images/s en moyenne sur une vraie partie de 2 h. Le jeu européen plafonne à 25 |
| Vitesse du jeu | 100 % de celle de la PS2 : quand la console ne suit pas, des images sautent, le jeu ne ralentit pas |
| Affichage | 960 × 544, anticrénelage ×4 |
| Son, vidéos, sauvegardes | fonctionnent |

En plus du jeu d'origine : une page de réglages graphiques dans le menu pause (foule, circulation, détail, distance,
ombres, anticrénelage, rythme des images) et, en option, les lieux de la grande carte sur la mini-carte. Sans y toucher,
le jeu fait exactement les mêmes calculs que sur PS2.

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
| `ps2/port/sim/` | simulateur : lance le programme Vita sur un Mac |
| `ps2/port/maccheck/` | compare les images du portage à celles de Play! |
| `ps2/patches/play-vita/` | les changements faits à Play!, avec les versions de départ |
| `ps2/vu/`, `ps2/gpu/` | étude des programmes VU1, versions NEON et puce graphique |
| `ps2/NOTES.md` | le journal complet : mesures, pistes abandonnées, erreurs et corrections |
| `ETUDE.md`, `sm2recomp/`, `bench/` | la première piste, la version Xbox, abandonnée car trop lente |

## Construire

Fait et testé sur un Mac à puce Apple. **Un simple clone ne suffit pas** : les fichiers tirés du jeu sont à refaire
avec son propre disque, et la partie VU1 demande des captures qui ne sont pas automatisées (voir `ps2/NOTES.md`).

Il faut [VitaSDK](https://vitasdk.org) dans `tools/vitasdk/`, CMake, Python 3 (`unicorn` et `capstone` dans `.venv/`
pour le simulateur) et `libshacccg.suprx`, prise sur sa propre console, dans `ps2/port/shacc/`.

1. **Play!** : le cloner avec ses sous-modules dans `upstream/Play-vita`, aux versions de
   `ps2/patches/play-vita/BASE.txt`, puis `ps2/patches/exporte.sh applique upstream/Play-vita`.
2. **Le disque** : extraire `SLES_523.72` et les fichiers `.IRX` dans `ps2/disc/`, et mettre l'ISO dans `iso/`.
3. **Les programmes VU1 et le second processeur** : `ps2/vu/vuauto.py` et `ps2/port/vu1gen.py`, puis `ps2/port/iop/iop2c.py`.
4. **Le reste**, depuis `ps2/port/` :

```sh
./corebuild.sh        # Play! pour la Vita
./eebuild.sh          # le code du jeu : traduction en C, puis compilation
./shacc/build.sh      # les programmes de la puce graphique
./sim/build.sh        # le simulateur
./images/build.sh     # les images de la bulle (à partir de la jaquette et de l'écran titre)
./construis.sh essai  # le VPK
```

Deux fichiers accélèrent le résultat et se refont aussi chez soi : le profil du compilateur (`eeprof.sh`, sans lui le jeu
tourne mais moins vite) et la liste des restes de code traduits d'avance (`blocs/blocs.bin`, sans elle le premier
lancement est lent).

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
